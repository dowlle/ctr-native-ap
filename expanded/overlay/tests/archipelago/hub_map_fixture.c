// MM_ArchipelagoHub's real map reader and drawing code, synthetic CD and GPU.
// Tiny LEV and VRAM layouts follow native/tools/test-tracker-assets.c.
#include <platform/native_cd.h>
#include <ap_tracker_checks.h>

static int mapReads, mapBoxes;
static Color mapColors[256];
static RECT mapRects[256];

int LOAD_GetBigfileIndex(u32 levelID, int lod, int fileIndexInGroup)
{
	REQUIRE(levelID == N_SANITY_BEACH && lod == LOAD_LEVEL_LOD_1P);
	return fileIndexInGroup;
}
CdlLOC *CdIntToPos(int position, CdlLOC *out)
{
	*out = (CdlLOC){0};
	return out;
}

int NativeCD_ReadSectorsAt(const CdlLOC *base, unsigned int offset, unsigned int count, void *destination)
{
	REQUIRE(count == 1 && offset <= 1);
	++mapReads;
	u8 *file = destination;
	memset(file, 0, LOAD_CD_DATA_SECTOR_SIZE);
	if (offset == LVI_VRAM)
	{
		// 32 x 16 direct-colour. A white path surrounded by opaque black.
		CTR_WriteU16LE(file + 16, 32);
		CTR_WriteU16LE(file + 18, 16);
		for (int i = 0; i < 32 * 16; ++i)
		{
			CTR_WriteU16LE(file + 20 + i * 2, i % 32 >= 8 && i % 32 < 28 ? 0x7fff : 0x8000);
		}
		return 1;
	}
	CTR_WriteU32LE(file, 1024);
	u8 *p = file + 4;
	CTR_WriteU32LE(p + 0x3c, 400);
	CTR_WriteU32LE(p + 400, 2);
	CTR_WriteU32LE(p + 404, 420);
	for (int i = 0; i < 2; ++i)
	{
		u8 *icon = p + 420 + i * 32;
		CTR_WriteU32LE(icon + 16, 3 + i);
		icon[24] = 32;
		CTR_WriteU16LE(icon + 26, 256);
		icon[29] = 16;
	}
	CTR_WriteU32LE(p + 0x134, 500);
	CTR_WriteU32LE(p + 500, 1);
	CTR_WriteU32LE(p + 504, 520);
	const int fields[] = {100, 100, 0, 0, 32, 16, 484, 195, 0};
	for (int i = 0; i < (int)len(fields); ++i) { CTR_WriteU16LE(p + 520 + 2 * i, fields[i]); }
	CTR_WriteU32LE(p + 0xc, 1);
	CTR_WriteU32LE(p + 0x10, 600);
	memcpy(p + 600, "warppad#3", 10);
	CTR_WriteU16LE(p + 600 + 0x30, (u16)-35);
	return 1;
}

static bool mapRow(int hub, int pad, int activity, struct APHubRow *row)
{
	*row = (struct APHubRow){.node = pad == 3 ? AP_TRACKER_NODE_IN : AP_TRACKER_NODE_PARTIAL};
	return true;
}

static void mapBox(RECT *rect, const Color *color, u32 *ot, struct PrimMem *memory)
{
	REQUIRE(mapBoxes < (int)len(mapRects));
	REQUIRE(rect->x >= 42 && rect->x + rect->w <= 198 && rect->y >= 52 && rect->y + rect->h <= 168);
	mapRects[mapBoxes] = *rect;
	mapColors[mapBoxes++] = *color;
	memory->cursor = (POLY_F4 *)memory->cursor + 1;
}

#define APHub_Row mapRow
#define CTR_Box_DrawSolidBox mapBox
#include <game/230/APHubMap.h>
#undef CTR_Box_DrawSolidBox
#undef APHub_Row

static void test_hub_map(void)
{
	struct { struct BigHeader header; struct BigEntry files[2]; } source = {
		.header = {.numEntry = 2}, .files = {{0, 20}, {1, 1028}},
	};
	struct HubItem garage[] = {{.posX = 0, .posY = -30, .iconType = AH_HUB_ITEM_RIPPER_ROO_GARAGE},
	                           {.posX = AH_HUB_ITEM_LIST_END_POS_X}};
	struct DB buffer = {0};
	struct DB *oldBuffer = s_gt.backBuffer;
	struct HubItem *oldItems = AH_MAP_HUB_ITEMS[1];
	struct BigHeader *oldBig = sdata->ptrBigfile1;
	POLY_F4 storage[256];
	const int pads[] = {3, AP_HUB_GARAGE};
	u32 ot = 0;
	sdata->ptrBigfile1 = &source.header;
	AH_MAP_HUB_ITEMS[1] = garage;
	s_gt.backBuffer = &buffer;
	buffer.primMem.cursor = storage;
	buffer.primMem.guardEnd = storage + len(storage);
	mapReads = mapBoxes = 0;
	APHubMap_Prepare(1);
	REQUIRE(!APHubMap_Draw(1, pads, 2, 0, &ot) && mapReads == 1 && !mapBoxes);
	source.files[0].size = 20 + 32 * 16 * 2;
	APHubMap_Prepare(1);
	APHubMap_Prepare(1);
	REQUIRE(mapReads == 3 && !s_apMaps[1].asset.pixels);
	buffer.primMem.guardEnd = storage + 1;
	REQUIRE(!APHubMap_Draw(1, pads, 2, 0, &ot) && !mapBoxes);
	buffer.primMem.guardEnd = storage + len(storage);
	REQUIRE(APHubMap_Draw(1, pads, 2, 0, &ot));
	REQUIRE(mapBoxes == 4 + 3 + 2 + AP_MAP_HEIGHT && mapReads == 3);
	REQUIRE(mapColors[0].r > 200 && mapColors[0].g > 200); // Player cross.
	REQUIRE(mapColors[4].g > mapColors[4].r && mapColors[6].b == 255); // In logic, selected.
	REQUIRE(mapColors[7].r > mapColors[7].g && mapRects[7].x > mapRects[4].x); // Partly in logic.
	REQUIRE(mapRects[9].w == 65 && mapRects[9].h == 1); // Only the white part produced spans.
	s_apMaps[1] = (struct APHubMap){0};
	s_gt.backBuffer = oldBuffer;
	AH_MAP_HUB_ITEMS[1] = oldItems;
	sdata->ptrBigfile1 = oldBig;
}
