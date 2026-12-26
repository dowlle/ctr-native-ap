// Every custom race of one room: five library tracks and Cortex Vortex on their
// own pads, in all their modes, as cup legs and as boss venues.
#include <ap_content_modes.h>
#include <ap_expanded_venue.h>

// The level is the source's track, and the loader takes exactly its files.
static void tracks_level(int level, int source)
{
	REQUIRE(source >= 0 && level >= NATIVE_TRACK_CUSTOM_ID_BASE && level == ArchipelagoVenue_Level(source));
	struct LoadQueueSlot lev = {.type_UNUSED = LT_NATIVE_TRACK_LEV, .subfileIndex = level};
	struct LoadQueueSlot vrm = {.type_UNUSED = LT_NATIVE_TRACK_VRM, .subfileIndex = level};
	const int before = uploads + relocations;
	REQUIRE(LOAD_NativeTrackFile(&vrm) && LOAD_NativeTrackFile(&lev) && uploads + relocations == before + 2);
}

static void tracks_trophy(const ctr_content_pad *pad)
{
	const int level = warp(pad->hub, pad->physical);
	tracks_level(level, ap_xvenue_pad_source(pad, AP_CONTENT_MODE_TROPHY));
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == ap_content_mode_laps(pad, AP_CONTENT_MODE_TROPHY));
	sdata->Loading.stage = LOAD_IDLE;
	REQUIRE(pad->lap_location > 0);
	PlayLevel_CrossFinishLine(&drivers[0], true, false);
	wait_for((int)pad->lap_location);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)pad->trophy_location);
	return_to(pad->hub, pad->physical, level);
}

static void tracks_ctr(const ctr_content_pad *pad)
{
	const int level = ArchipelagoVenue_Level(ap_xvenue_pad_source(pad, AP_CONTENT_MODE_CTR));
	challenge_at(AP_CONTENT_MODE_CTR, false, level, pad->physical);
	for (int i = 0; i < 3; ++i)
	{
		REQUIRE(ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C + i));
		if (pad->letter_locations[i] > 0) { wait_for((int)pad->letter_locations[i]); }
	}
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)pad->ctr_location);
	return_to(pad->hub, pad->physical, level);
}

static void tracks_relic(const ctr_content_pad *pad)
{
	const int level = ArchipelagoVenue_Level(ap_xvenue_pad_source(pad, AP_CONTENT_MODE_RELIC));
	challenge_at(AP_CONTENT_MODE_RELIC, false, level, pad->physical);
	int target[3];
	for (int i = 0; i < 3; ++i) { target[i] = ArchipelagoSession_RelicTarget(level, i); }
	REQUIRE(target[0] > target[1] && target[1] > target[2] && target[2] > 0);
	REQUIRE(ArchipelagoSession_RelicTarget(level + 1, 0) < 0 && ArchipelagoSession_RelicTarget(level, 3) < 0);
	game.timeCratesInLEV = 10;
	drivers[0].timeElapsedInRace = target[1];
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(ArchipelagoSession_RelicGrade() == 1);
	wait_for((int)pad->relic_locations[0]);
	wait_for((int)pad->relic_locations[1]);
	REQUIRE(!ap_net_location_checked(pad->relic_locations[2]));
	return_to(pad->hub, pad->physical, level);
}

// Returns the number of custom legs raced.
static int tracks_cup(const ctr_content_pad *cup)
{
	int level = warp(cup->hub, cup->physical), custom = 0;
	for (int i = 0; i < AP_CONTENT_CUP_LEGS; ++i)
	{
		const ctr_content_leg *leg = &cup->legs[i];
		if (leg->retail_id < 0)
		{
			tracks_level(level, ap_xvenue_leg_source(leg));
			++custom;
		}
		else { REQUIRE(level == leg->retail_id); }
		StartRace(ADVENTURE_CUP, 1);
		game.levelID = level;
		game.cup.trackIndex = i;
		game.numBotsNextGame = 1;
		game.numLaps = ArchipelagoSession_RaceLaps(level, i, 1);
		REQUIRE(game.numLaps == leg->laps);
		sdata->Loading.stage = LOAD_IDLE;
		drivers[1].actionsFlagSet = ACTION_BOT;
		drivers[0].driverID = 0;
		drivers[1].driverID = 1;
		level = bosscup_finish(true);
	}
	REQUIRE(level == cup->hub);
	wait_for((int)cup->trophy_location);
	pad_world_reset(cup->hub, 0);
	return custom;
}

static int tracks_garage(int garage)
{
	const int hub = N_SANITY_BEACH + garage, source = ap_xvenue_garage_source(garage);
	pad_world_reset(hub, 0);
	sdata->queueReady = 1;
	AdventureSession_ArriveGarage(hub);
	pick_event(garage + 1, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(hub));
	const int level = AdventureSession_EnterGarage(hub);
	if (source >= 0) { tracks_level(level, source); }
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = level;
	game.bossID = garage;
	static struct Level venue;
	venue.cnt_restart_points = source >= 0 ? ctr_boss_encounters.points[garage] : AP_BOSS_VENUE_RESTART_POINTS[level];
	REQUIRE(venue.cnt_restart_points > 0);
	game.level1 = &venue;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	const struct MetaDataBOSS *kit = APBossKit_Start();
	REQUIRE(game.numLaps == 3 && !kit == (source < 0 && level == AP_BOSS_VENUE_GARAGE[garage].homeLevel));
	for (int i = 1; kit && kit[i].throwFlag; ++i) { REQUIRE(kit[i].trackCheckpoint > kit[i - 1].trackCheckpoint); }
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011100 + garage);
	return source >= 0;
}

// The files vanish between two races of a cup: back to the hub, seat and cup returned.
static void tracks_cup_file_lost(const ctr_content_pad *cup)
{
	int level = warp(cup->hub, cup->physical);
	REQUIRE(level >= NATIVE_TRACK_CUSTOM_ID_BASE);
	REQUIRE(ArchipelagoSession_CustomLoadFailed(level) == cup->hub);
	MainRaceTrack_RequestLoad(cup->hub);
	REQUIRE(ArchipelagoSession_CupID() < 0);
	return_to(cup->hub, cup->physical, level);
}

static void run_tracks(void)
{
	// The server hands out exactly the letters the client reads from the plan.
	printf("ready");
	for (int id = 0; id < AP_CONTENT_GARAGE_CUP_PAD; ++id)
	{
		const ctr_content_pad *pad = ap_content_plan_pad(id);
		for (int i = 0; pad && i < 3; ++i) { if (pad->letter_items[i] > 0) { printf(" %d", (int)pad->letter_items[i]); } }
	}
	puts("");
	struct AdventureRewardTotals totals = {0};
	for (int i = 0; i < 2500 && totals.keys < 4; ++i) { poll(); totals = AdventureSession_Totals(); }
	REQUIRE(totals.keys >= 4);
	int races = 0, ctr = 0, relic = 0, cups = 0, bosses = 0;
	const ctr_content_pad *lost = NULL;
	for (int id = 0; id < AP_CONTENT_GARAGE_CUP_PAD; ++id)
	{
		const ctr_content_pad *pad = ap_content_plan_pad(id);
		if (!pad || !pad->occupied || pad->crystal) { continue; }
		if (pad->cup) { if (pad->legs[0].retail_id < 0) { lost = pad; } continue; }
		if (pad->retail_id >= 0) { continue; }
		tracks_trophy(pad);
		++races;
		if (pad->hub != N_SANITY_BEACH) { continue; } // the challenge helper stays in one hub
		if (ap_content_mode_slot(pad, AP_CONTENT_MODE_CTR) >= 0) { tracks_ctr(pad); ++ctr; }
		if (ap_content_mode_slot(pad, AP_CONTENT_MODE_RELIC) >= 0) { tracks_relic(pad); ++relic; }
	}
	printf("pads %d %d %d\n", races, ctr, relic);
	if (lost) { tracks_cup_file_lost(lost); }
	data.cupPointsPerPosition[0] = 9;
	data.cupPointsPerPosition[1] = 6;
	for (int id = 100; id <= 104; ++id) { cups += tracks_cup(ap_content_plan_pad(id)); }
	printf("legs %d %d\n", cups, lost != NULL);
	// Stand-ins for the retail weapon tables, at the segments the venues were certified with.
	static struct MetaDataBOSS own[4][8];
	for (int g = 0; g < 4; ++g)
	{
		data.bossWeaponMetaPtr[g + 1] = own[g];
		for (int i = 0; i < AP_BOSS_VENUE_SEGMENTS; ++i)
		{
			own[g][i] = (struct MetaDataBOSS){.trackCheckpoint = AP_BOSS_VENUE_GARAGE[g].attack[i], .throwFlag = 1};
		}
	}
	for (int garage = 0; garage < 4; ++garage) { bosses += tracks_garage(garage); }
	printf("bosses %d\n", bosses);

	// The Final Challenge is live like any other boss race: its fruit counts.
	int level = oxide_enter(false);
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = level;
	game.bossID = ADV_BOSS_ID_OXIDE;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011104);
	for (int i = 0; i < 50; ++i) { poll(); }
	level = oxide_enter(true);
	tracks_level(level, ap_xvenue_final_source(0));
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = level;
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	REQUIRE(ap_content_plan_checks()->wumpa == 1 && !ap_net_location_checked(ap_content_plan_checks()->wumpa_global));
	ArchipelagoSession_TenWumpa(&drivers[0]);
	wait_for((int)ap_content_plan_checks()->wumpa_global);
	puts("final");
}
