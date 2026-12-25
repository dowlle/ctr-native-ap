#pragma once

#include <platform/native_cd.h>
#include <ap_box_colour_logic.h>
#include <ap_box_logo_mask_data.h>
#include <ap_box_texture_data.h>

void AP_LogLine(const char *msg);

// Like native AP, always read the 1P Dingo Canyon pair. Its question-crate
// wood and Wumpa slats are shared by all tracks, including custom tracks
// that have neither retail model loaded. Positional reads leave queued loads
// alone. Keep only the finished texture pages after this first request.
static u8 *BoxReadFile(int kind, int *size)
{
	const struct BigHeader *big = sdata->ptrBigfile1;
	if (!big || sdata->Loading.stage != LOAD_IDLE) { return NULL; }
	const int index = BI_ARCADETRACKS + kind;
	const int bytes = LOAD_GetBigfileEntryBytes(big, index);
	if (bytes <= 0 || bytes > 1024 * 1024) { return NULL; }
	const struct BigEntry *entry = BIG_GETENTRY(big) + index;
	if (entry->offset < 0) { return NULL; }
	u8 *file = malloc((size_t)bytes);
	if (!file) { return NULL; }
	CdlLOC base;
	CdIntToPos(big->cdpos, &base);
	if (!NativeCD_ReadSectorsAt(&base, entry->offset, bytes / LOAD_CD_DATA_SECTOR_SIZE, file))
	{
		free(file);
		return NULL;
	}
	*size = entry->size;
	return file;
}

// Follow only the offsets needed for the near LOD, as in LOAD_BorrowedModels.
// The LEV stays unrelocated. The pointer map starts immediately after body.
static bool BoxFindTile(const u8 *file, int size, int id, AP_BoxEdgeRect *tile)
{
	if (!file || size < 4) { return false; }
	const u8 *lev = file + 4;
	const u32 end = CTR_ReadU32LE(file);
	if (end < sizeof(struct Level) || end > (u32)size - 4) { return false; }
	const u32 count = CTR_ReadU32LE(lev + offsetof(struct Level, numModels));
	const u32 table = CTR_ReadU32LE(lev + offsetof(struct Level, ptrModelsPtrArray));
	if (count > 512 || table > end || count > (end - table) / sizeof(u32)) { return false; }
	for (u32 i = 0; i < count; ++i)
	{
		const u32 m = CTR_ReadU32LE(lev + table + i * sizeof(u32));
		if (!m || m > end - sizeof(struct Model)) { return false; }
		if (CTR_ReadU16LE(lev + m + offsetof(struct Model, id)) != id) { continue; }
		const u32 h = CTR_ReadU32LE(lev + m + offsetof(struct Model, headers));
		if (!h || h > end - sizeof(struct ModelHeader) ||
		    !CTR_ReadU16LE(lev + m + offsetof(struct Model, numHeaders))) { return false; }
		const u32 cmd = CTR_ReadU32LE(lev + h + offsetof(struct ModelHeader, ptrCommandList));
		const u32 refs = CTR_ReadU32LE(lev + h + offsetof(struct ModelHeader, ptrTexLayout));
		if (!cmd || !refs || cmd >= end || refs >= end) { return false; }
		// Command zero is a colour count. The low nine bits on each
		// following vertex select a one-based texture reference.
		for (u32 j = 1; j < (end - cmd) / sizeof(u32) && j < 4096; ++j)
		{
			const u32 word = CTR_ReadU32LE(lev + cmd + j * sizeof(u32));
			if (word == 0xffffffffu) { break; }
			const u32 index = word & 0x1ff;
			if (!(word >> 16) || !index) { continue; }
			if (index > (end - refs) / sizeof(u32)) { return false; }
			const u32 offset = CTR_ReadU32LE(lev + refs + (index - 1) * sizeof(u32));
			struct TextureLayout t;
			if (!offset || offset > end - sizeof t) { return false; }
			memcpy(&t, lev + offset, sizeof t);
			const u8 uv[] = {t.u0, t.v0, t.u1, t.v1, t.u2, t.v2, t.u3, t.v3};
			if (AP_BoxEdge_RectFromLayout(uv, t.tpage, t.clut, tile) &&
			    (id == PU_RANDOM_CRATE ? AP_BoxEdge_IsWoodRect(tile) : AP_BoxEdge_IsFaceRect(tile)))
				return true;
		}
		break;
	}
	return false;
}

static void BoxBuildAtlas(u8 *atlas)
{
	AP_BoxEdgeRect wood, face;
	u8 border[16 * 16 * 4], slats[64 * 64 * 4];
	int size = 0;
	u8 *file = BoxReadFile(LVI_LEV, &size);
	bool haveWood = BoxFindTile(file, size, PU_RANDOM_CRATE, &wood);
	bool haveFace = BoxFindTile(file, size, PU_FRUIT_CRATE, &face);
	free(file);
	file = (haveWood || haveFace) ? BoxReadFile(LVI_VRAM, &size) : NULL;
	haveWood = haveWood && file && AP_BoxEdge_Decode4bpp(file, size, &wood, border, 16);
	haveFace = haveFace && file && AP_BoxEdge_Decode4bpp(file, size, &face, slats, 64);
	free(file);
	AP_LogLine(haveWood && haveFace ? "[AP BOX] Retail wood and Wumpa slats with AP logo\n"
	                               : "[AP BOX] Missing disc tiles use the built-in artwork\n");
	for (int c = 0; c < AP_BOX_COLOUR_COUNT; ++c)
	{
		AP_BoxColour_BuildSlot(atlas, c, haveWood ? border : NULL, haveFace ? slats : NULL,
		    &s_apBoxTextureAtlas[(AP_BOX_TEXTURE_WOOD_Y * AP_BOX_TEXTURE_ATLAS_W + AP_BOX_TEXTURE_WOOD_X) * 4],
		    &s_apBoxTextureAtlas[(AP_BOX_TEXTURE_FACE_Y * AP_BOX_TEXTURE_ATLAS_W + AP_BOX_TEXTURE_FACE_X) * 4],
		    AP_BOX_TEXTURE_ATLAS_W, s_apBoxLogoMask);
	}
}
