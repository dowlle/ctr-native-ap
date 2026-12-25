#pragma once
#include <ap_tracker_assets.h>
#include <ap_tracker_checks.h>
#include <platform/native_cd.h>

// Cache the retail path silhouette in UI coordinates. No game VRAM or LEV
// pointers survive a read. Leave space around the map for the focused pin.
enum
{
	AP_MAP_CENTER_X = 120, AP_MAP_CENTER_Y = 110,
	AP_MAP_WIDTH = 142, AP_MAP_HEIGHT = 104,
	AP_MAP_MAX_RUNS = 512,
	AP_MAP_MAX_FILE_BYTES = 8 * 1024 * 1024,
};
struct APHubMap
{
	AP_TrackerHubAsset asset;
	RECT area;
	RECT runs[AP_MAP_MAX_RUNS];
	int count;
};
static struct APHubMap s_apMaps[AP_TRACKER_HUBS];

static u8 *APHubMap_Read(int hub, int file, int *size)
{
	const struct BigHeader *big = sdata->ptrBigfile1;
	if (!big) { return NULL; }
	const int index = LOAD_GetBigfileIndex(GEM_STONE_VALLEY + hub, LOAD_LEVEL_LOD_1P, file);
	const int bytes = LOAD_GetBigfileEntryBytes(big, index);
	if (bytes <= 0 || bytes > AP_MAP_MAX_FILE_BYTES) { return NULL; }
	const struct BigEntry *entry = BIG_GETENTRY(big) + index;
	if (entry->offset < 0) { return NULL; }
	u8 *buffer = malloc((size_t)bytes);
	if (!buffer) { return NULL; }
	CdlLOC base;
	CdIntToPos(big->cdpos, &base);
	// Positional reads preserve the active stream, including background hub loads.
	if (!NativeCD_ReadSectorsAt(&base, entry->offset, bytes / LOAD_CD_DATA_SECTOR_SIZE, buffer))
	{
		free(buffer);
		return NULL;
	}
	*size = entry->size;
	return buffer;
}

static int APHubMap_Runs(struct APHubMap *map)
{
	const AP_TrackerHubAsset *h = &map->asset;
	int w = AP_MAP_WIDTH, height = h->height * w / h->width;
	if (height > AP_MAP_HEIGHT)
	{
		height = AP_MAP_HEIGHT;
		w = h->width * height / h->height;
	}
	if (!w || !height) { return 0; }
	map->area = (RECT){AP_MAP_CENTER_X - w / 2, AP_MAP_CENTER_Y - height / 2, w, height};
	int count = 0;
	for (int y = 0; y < height; ++y)
	{
		const uint32_t *pixels = h->pixels + (y * h->height / height) * h->width;
		int start = -1;
		for (int x = 0; x <= w; ++x)
		{
			// The retail texture includes opaque black around the paths.
			if (x < w && (pixels[x * h->width / w] & 0x00e0e0e0u))
			{
				if (start < 0) { start = x; }
			}
			else if (start >= 0)
			{
				if (count == AP_MAP_MAX_RUNS) { return 0; }
				map->runs[count++] = (RECT){map->area.x + start, map->area.y + y, x - start, 1};
				start = -1;
			}
		}
	}
	return count;
}

static void APHubMap_Prepare(int hub)
{
	if (hub < 0 || hub >= AP_TRACKER_HUBS || s_apMaps[hub].count) { return; }
	struct APHubMap *map = &s_apMaps[hub];
	uint16_t *vram = malloc(AP_TRACKER_VRAM_WORDS * sizeof(*vram));
	if (!vram) { return; }
	int size = 0;
	u8 *file = APHubMap_Read(hub, LVI_VRAM, &size);
	bool decoded = file && AP_TrackerDecodeVram(vram, file, size);
	free(file);
	if (decoded)
	{
		file = APHubMap_Read(hub, LVI_LEV, &size);
		if (file && AP_TrackerParseHub(&map->asset, file, size, vram))
		{
			// Keep the marker math bounded even with a malformed extracted map.
			if (abs(map->asset.map[4]) <= 4096 && abs(map->asset.map[5]) <= 2048)
			{
				map->count = APHubMap_Runs(map);
			}
			free(map->asset.pixels);
			map->asset.pixels = NULL;
		}
		free(file);
	}
	free(vram);
}

static bool APHubMap_Position(int hub, int physical, int *x, int *y)
{
	const AP_TrackerHubAsset *h = &s_apMaps[hub].asset;
	if (physical == AP_HUB_GARAGE)
	{
		const struct HubItem *item = AH_MAP_HUB_ITEMS[hub];
		for (; item && item->posX != AH_HUB_ITEM_LIST_END_POS_X; ++item)
		{
			if (item->iconType >= AH_HUB_ITEM_RIPPER_ROO_GARAGE && item->iconType <= AH_HUB_ITEM_OXIDE_WARPPAD)
			{
				*x = item->posX;
				*y = item->posY;
				return true;
			}
		}
		return false;
	}
	for (int i = 0; i < h->pad_count; ++i)
	{
		if (h->pads[i].physical == physical)
		{
			*x = h->pads[i].world_x;
			*y = h->pads[i].world_z;
			return true;
		}
	}
	return false;
}

static void APHubMap_Pin(int hub, int kind, int wx, int wz, Color color, bool focus, bool player, u32 *ot)
{
	const struct APHubMap *map = &s_apMaps[hub];
	const AP_TrackerHubAsset *h = &map->asset;
	int x8, y8;
	if (wx < INT16_MIN || wx > INT16_MAX || wz < INT16_MIN || wz > INT16_MAX) { return; }
	AP_TrackerMarkerPoint(h, hub, kind, wx, wz, &x8, &y8);
	if (x8 < 0 || x8 > h->width * 8 || y8 < 0 || y8 > h->height * 8) { return; }
	const int x = map->area.x + (x8 * map->area.w + h->width * 4) / (h->width * 8);
	const int y = map->area.y + (y8 * map->area.h + h->height * 4) / (h->height * 8);
	const Color dark = MakeColor(8, 18, 30), cyan = MakeColor(68, 238, 255);
	struct PrimMem *memory = &GAME_TRACKER->backBuffer->primMem;
	// UI primitives prepend. The player cross sits above the pad and its halo.
	if (player)
	{
		RECT horizontal = {x - 4, y - 1, 9, 3}, vertical = {x - 1, y - 3, 3, 7};
		CTR_Box_DrawSolidBox(&horizontal, &color, ot, memory);
		CTR_Box_DrawSolidBox(&vertical, &color, ot, memory);
		horizontal = (RECT){x - 5, y - 2, 11, 5};
		vertical = (RECT){x - 2, y - 4, 5, 9};
		CTR_Box_DrawSolidBox(&horizontal, &dark, ot, memory);
		CTR_Box_DrawSolidBox(&vertical, &dark, ot, memory);
		return;
	}
	RECT center = {x - 3, y - 2, 7, 5}, border = {x - 4, y - 3, 9, 7}, halo = {x - 6, y - 5, 13, 11};
	CTR_Box_DrawSolidBox(&center, &color, ot, memory);
	CTR_Box_DrawSolidBox(&border, &dark, ot, memory);
	if (focus) { CTR_Box_DrawSolidBox(&halo, &cyan, ot, memory); }
}

static Color APHubMap_NodeColor(int node)
{
	switch (node)
	{
	case AP_TRACKER_NODE_IN: return MakeColor(62, 220, 95);
	case AP_TRACKER_NODE_PARTIAL: return MakeColor(255, 128, 28);
	case AP_TRACKER_NODE_OUT: return MakeColor(255, 57, 43);
	case AP_TRACKER_NODE_UNKNOWN: return MakeColor(90, 150, 255);
	default: return MakeColor(136, 146, 160);
	}
}

static bool APHubMap_Draw(int hub, const int *pads, int count, int selected, u32 *ot)
{
	if (!ot || !GAME_TRACKER || !GAME_TRACKER->backBuffer || !pads || count < 0 || count > AP_HUB_NODES ||
	    hub < 0 || hub >= AP_TRACKER_HUBS || !s_apMaps[hub].count) { return false; }
	struct APHubMap *map = &s_apMaps[hub];
	struct PrimMem *memory = &GAME_TRACKER->backBuffer->primMem;
	const size_t needed = (map->count + count * 2 + 1 + 4) * sizeof(POLY_F4);
	if (!memory->cursor || (uintptr_t)memory->cursor > (uintptr_t)memory->guardEnd ||
	    (uintptr_t)memory->guardEnd - (uintptr_t)memory->cursor < needed) { return false; }

	const struct Driver *driver = GAME_TRACKER->drivers[0];
	if (GAME_TRACKER->levelID == GEM_STONE_VALLEY + hub && driver && driver->instSelf)
	{
		const MATRIX *m = &driver->instSelf->matrix;
		APHubMap_Pin(hub, AP_TRACKER_MARK_WORLD, m->t[0], m->t[2], MakeColor(255, 227, 40), false, true, ot);
	}
	for (int i = 0; i < count; ++i)
	{
		int x, z;
		struct APHubRow row;
		if (!APHubMap_Position(hub, pads[i], &x, &z) || !APHub_Row(hub, pads[i], 0, &row)) { continue; }
		const Color color = APHubMap_NodeColor(row.node);
		const int kind = pads[i] == AP_HUB_GARAGE ? AP_TRACKER_MARK_GARAGE : AP_TRACKER_MARK_WORLD;
		APHubMap_Pin(hub, kind, x, z, color, i == selected, false, ot);
	}
	const Color path = MakeColor(226, 238, 243);
	for (int i = 0; i < map->count; ++i)
	{
		CTR_Box_DrawSolidBox(&map->runs[i], &path, ot, memory);
	}
	return true;
}
