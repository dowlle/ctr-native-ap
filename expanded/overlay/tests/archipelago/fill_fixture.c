// One room track whose files have no letters and no crates: the room adds all of
// them, and every added weapon crate has a check.
#include "../../game/adventure-rules/ArchipelagoFill.h"

// The engine side of these crates has its own tests (test_ap_fill.c, test_ap_crates.c).
int RB_CrateTime_LInC(struct Instance *crate, struct Thread *driver, struct ScratchpadStruct *sps) { abort(); }
void COLL_FIXED_BSPLEAF_TestInstance(struct BSP *leaf, struct ScratchpadStruct *sps) { abort(); }
void COLL_FIXED_BSPLEAF_TestQuadblocks(struct BSP *leaf, struct ScratchpadStruct *sps) { abort(); }
void COLL_MOVED_BSPLEAF_TestQuadblocks(struct BSP *leaf, struct ScratchpadStruct *sps) { abort(); }
void PROC_PerBspLeaf_CheckInstances(struct BSP *leaf, struct ScratchpadStruct *sps) { abort(); }
void RB_Burst_CollLevInst(struct ScratchpadStruct *sps, void *hit) { abort(); }

static struct Instance *added[128];

static void fill_spawn(int count)
{
	static struct Model models[5];
	static const int ids[] = {STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03, PU_RANDOM_CRATE, PU_FRUIT_CRATE};
	for (int i = 0; i < len(models); ++i)
	{
		models[i].id = ids[i];
		game.modelPtr[ids[i]] = &models[i];
	}
	bool before[POOL];
	memcpy(before, s_used, sizeof before);
	game.timeCratesInLEV = 0;
	ArchipelagoSession_SpawnFill();
	int births = 0;
	game.JitPools.instance.taken.first = NULL;
	for (int i = 0; i < POOL; ++i)
	{
		if (!s_used[i] || before[i]) { continue; }
		s_inst[i].next = births ? added[births - 1] : NULL;
		game.JitPools.instance.taken.first = (void *)&s_inst[i];
		added[births++] = &s_inst[i];
	}
	REQUIRE(!ArchipelagoSession_FillFailed() && births == count);
}

// The room's one custom track, once every key and letter is in.
static const ctr_content_pad *fill_ready(void)
{
	const ctr_content_pad *pad = NULL;
	printf("ready");
	for (int id = 0; id < AP_CONTENT_GARAGE_CUP_PAD; ++id)
	{
		const ctr_content_pad *p = ap_content_plan_pad(id);
		for (int i = 0; p && i < 3; ++i) { if (p->letter_items[i] > 0) { printf(" %d", (int)p->letter_items[i]); } }
		if (p && p->occupied && !p->cup && !p->crystal && p->retail_id < 0) { pad = p; }
	}
	puts("");
	struct AdventureRewardTotals totals = {0};
	for (int i = 0; i < 2500 && totals.keys < 4; ++i) { poll(); totals = AdventureSession_Totals(); }
	REQUIRE(totals.keys >= 4 && pad && pad->hub == N_SANITY_BEACH);
	return pad;
}

static void run_fill(void)
{
	const ctr_content_pad *pad = fill_ready();
	const ctr_content_package *package = ap_content_plan_package(pad->package_index);
	const ctr_content_sanity *row = ap_content_plan_sanity(pad->track_id);
	REQUIRE(package && row && package->fill_weapon_count && package->fill_fruit_count && package->fill_crate_count);

	int level = warp(pad->hub, pad->physical);
	tracks_level(level, ap_xvenue_pad_source(pad, AP_CONTENT_MODE_TROPHY));
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	REQUIRE(ArchipelagoSession_Fill(level) == AP_FILL_PICKUPS);
	fill_spawn(package->fill_weapon_count + package->fill_fruit_count);
	AP_SanityLevelInstances(NULL, 0);
	AP_SanityTick(&game);
	int checks = 0;
	for (int i = 0; i < package->fill_weapon_count; ++i)
	{
		AP_SanityPickup(added[i], &drivers[0]);
		if (row->locations[0][i] > 0) { wait_for((int)row->locations[0][i]); ++checks; }
	}
	REQUIRE(checks);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)pad->trophy_location);
	return_to(pad->hub, pad->physical, level);

	challenge_at(AP_CONTENT_MODE_CTR, false, level, pad->physical);
	REQUIRE(ArchipelagoSession_ReplacesLetters(level) && ArchipelagoSession_BorrowsLetters(level));
	fill_spawn(package->fill_weapon_count + package->fill_fruit_count);
	return_to(pad->hub, pad->physical, level);

	challenge_at(AP_CONTENT_MODE_RELIC, false, level, pad->physical);
	REQUIRE(ArchipelagoSession_Fill(level) == AP_FILL_TIME_CRATES);
	fill_spawn(package->fill_crate_count);
	REQUIRE(game.timeCratesInLEV == package->fill_crate_count);
	drivers[0].timeElapsedInRace = ArchipelagoSession_RelicTarget(level, 0);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)pad->relic_locations[0]);
	return_to(pad->hub, pad->physical, level);
	printf("raced %d %d %d\n", checks, package->fill_fruit_count, package->fill_crate_count);
}

// A custom track without authored spots: its boxes stand on its weapon crates,
// in all three races, and breaking one sends its check.
static void seats_race(const ctr_content_pad *pad, bool stand)
{
	enum { CRATES = 64 };
	static struct Level level;
	static struct Model crate = {.id = PU_RANDOM_CRATE};
	static struct InstDef defs[CRATES];
	REQUIRE(pad->box_crates > 0 && pad->box_crates <= CRATES);
	for (int i = 0; i < pad->box_crates; ++i) { defs[i] = (struct InstDef){.model = &crate, .pos = {500 * i, 0, 0}}; }
	for (int i = 0; i < pad->box_excluded_count && !pad->box_excluded_ordinals_only; ++i)
	{
		memcpy(&defs[pad->box_excluded[i] - 1].pos, pad->box_excluded_pos[i], sizeof(pad->box_excluded_pos[i]));
	}
	level.ptrInstDefs = defs;
	level.numInstances = pad->box_crates - !stand;
	game.level1 = &level;
	ArchipelagoSession_SeatBoxes();
	REQUIRE(ArchipelagoSession_BoxCount() == (stand ? pad->box_count : 0));
}

static void run_seats(void)
{
	const ctr_content_pad *pad = fill_ready();
	REQUIRE(!pad->box_spots && pad->box_count > 0);
	const int level = warp(pad->hub, pad->physical);
	tracks_level(level, ap_xvenue_pad_source(pad, AP_CONTENT_MODE_TROPHY));
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	seats_race(pad, false);
	seats_race(pad, true);
	int last = -1;
	for (int i = 0; i < pad->box_count; ++i)
	{
		struct APBoxSpot spot;
		REQUIRE(ArchipelagoSession_Box(i, &spot) && spot.number == i + 1 && !spot.ghost);
		if (pad->box_seat_spots & (1u << i)) { REQUIRE(spot.x == pad->box_pos[i][0]); }
		else
		{
			REQUIRE(spot.x > last);
			last = spot.x;
		}
		REQUIRE(ArchipelagoSession_BreakBox(i, spot.code) && !ArchipelagoSession_Box(i, &spot));
		wait_for((int)pad->box_locations[i]);
	}
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)pad->trophy_location);
	return_to(pad->hub, pad->physical, level);
	printf("broke %d of %d, %d on their own spot\n", pad->box_count, pad->box_crates, __builtin_popcount(pad->box_seat_spots));
}
