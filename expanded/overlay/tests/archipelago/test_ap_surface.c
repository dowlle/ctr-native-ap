// Ignore Grass, Dirt, Snow, Water and Ice change the player's terrain only.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Driver player, rival;
int AP_TrapMudSeason(struct Driver *driver) { (void)driver; return 0; }

int main(void)
{
	sdata->gGT = &game;
	game.drivers[0] = &player;
	game.drivers[1] = &rival;
	CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, TERRAIN_GRASS, true), TERRAIN_GRASS, "no item");
	static const int natural[][2] = {
		{TERRAIN_GRASS, 0}, {TERRAIN_SLOWGRASS, 0}, {TERRAIN_DIRT, 1}, {TERRAIN_SLOWDIRT, 1}, {TERRAIN_MUD, 1},
		{TERRAIN_SNOW, 2}, {TERRAIN_WATER, 3}, {TERRAIN_ICE, 4}, {TERRAIN_ICY_ROAD, 4},
	};
	for (int item = 0; item < AP_SURFACE_ITEM_COUNT; ++item)
	{
		memset(s_ap.surfaces, 0, sizeof(s_ap.surfaces));
		HostSurfaceReceive(35010021 + item);
		s_ap.attached = true;
		for (size_t i = 0; i < len(natural); ++i)
		{
			const int terrain = natural[i][0];
			CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, terrain, true),
			                  natural[i][1] == item ? TERRAIN_ASPHALT : terrain, "only the matching surface");
			CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, terrain, false), terrain, "weapon ice stays");
			CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&rival, terrain, true), terrain, "rivals keep the surface");
		}
		s_ap.attached = false;
		CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, natural[0][0], true), natural[0][0], "local play");
	}
	memset(s_ap.surfaces, 0, sizeof(s_ap.surfaces));
	HostSurfaceReceive(35010020);
	HostSurfaceReceive(35010026);
	for (int i = 0; i < AP_SURFACE_ITEM_COUNT; ++i) { CTR_TEST_CHECK_EQ(s_ap.surfaces[i], 0, "neighbour items"); }
	return CtrTest_Summary();
}
