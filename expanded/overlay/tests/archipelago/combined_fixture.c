#include <game/adventure-rules/ArchipelagoWeapons.h>

static void combined_relic_layout(void)
{
	struct Model models[3] = {{.id = STATIC_TIME_CRATE_01}, {.id = STATIC_TIME_CRATE_02}, {.id = STATIC_TIME_CRATE_03}};
	struct InstDef defs[15] = {0};
	struct Instance live[15] = {0};
	const struct Model *rolled[15];
	int differences = 0;
	struct Level list = {.numInstances = 15, .ptrInstDefs = defs};
	for (int i = 0; i < 15; ++i)
	{
		live[i].model = defs[i].model = models + (i % 3);
		defs[i].ptrInstance = live + i;
		live[i].instDef = defs + i;
	}
	game.level1 = &list;
	game.timeCratesInLEV = 15;
	ArchipelagoSession_RelicCrates();
	for (int i = 0; i < 15; ++i)
	{
		REQUIRE(defs[i].model == models + (i % 3));
		rolled[i] = live[i].model;
		// Track balanced draws only the numbers the track has.
		REQUIRE(rolled[i] == AP_RelicArtModel(1, 0) || rolled[i] == AP_RelicArtModel(2, 0) || rolled[i] == AP_RelicArtModel(3, 0));
		differences += rolled[i] != AP_RelicArtModel(i % 3 + 1, 0);
		live[i].model = defs[i].model;
	}
	REQUIRE(differences > 0 && !ArchipelagoSession_ChallengeError());
	REQUIRE(ArchipelagoSession_Restart());
	AP_RelicRuntimeReset();
	ArchipelagoSession_RelicCrates();
	for (int i = 0; i < 15; ++i) { REQUIRE(rolled[i] == live[i].model); }
	AP_RelicRuntimeReset();
	game.level1 = NULL;
}

static void run_combined(void)
{
	for (int i = 0; i < 2500 && !APHub_Live(); ++i) { poll(); }
	REQUIRE(APHub_Live() && ArchipelagoKart_Racer() == CRASH_BANDICOOT);
	data.RelicTime[30] = 96000;
	data.RelicTime[31] = 86400;
	data.RelicTime[32] = 76800;
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->queueReady = 1;
	struct Thread *portal = pad_birth(3, 0, 1);
	REQUIRE(portal);
	pick_activity(1, 3, 0);
	APHub_Tick();
	REQUIRE(pad_tick(portal, 61) == CORTEX_CASTLE);
	StartRace(0, 1);
	game.levelID = CORTEX_CASTLE;
	game.numLaps = ArchipelagoSession_RaceLaps(CORTEX_CASTLE, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	int fuel = 1, fire = 0;
	struct Driver *local = drivers;
	REQUIRE(ArchipelagoKart_Boost(0) == 0 && ArchipelagoKart_SlideLimit(local) == 0);
	REQUIRE(!ArchipelagoKart_FireGrant(local, &fuel, 0, &fire));
	REQUIRE(APWeapons_Filter(local) && !APWeapons_Filter(&drivers[1]));
	REQUIRE(APWeapons_Roll(local, 0, 0) == 15);
	APWeapons_Use(local, 0);
	puts("no-boost");
	for (int i = 0; i < 2500 && !ArchipelagoKart_Boost(0); ++i) { poll(); }
	REQUIRE(ArchipelagoKart_Boost(0) == 1 && ArchipelagoKart_SlideLimit(local) == 3);
	fire = 0x7fff;
	REQUIRE(ArchipelagoKart_FireGrant(local, &fuel, 0, &fire) && fire < 0x7fff);
	puts("normal");
	for (int i = 0; i < 2500 && ArchipelagoKart_Boost(0) != 2; ++i) { poll(); }
	fire = 0x7fff;
	REQUIRE(ArchipelagoKart_Boost(0) == 2 && ArchipelagoKart_FireGrant(local, &fuel, 0, &fire) && fire == 0x7fff);
	for (int id = 0; id <= 11; ++id)
	{
		if (id == 5) { continue; }
		REQUIRE(APWeapons_Roll(local, id, 1) == id);
		local->numWumpas = 10;
		APWeapons_Use(local, id);
	}
	for (int id = 0; id < 22; ++id) { wait_for(35016000 + id); }
	puts("weapons");
	data.characterIDs[0] = CRASH_BANDICOOT;
	REQUIRE(load_hosted_grid() == 8);
	int rival = data.characterIDs[1];
	REQUIRE(rival > 0 && rival <= 15);
	REQUIRE(!ArchipelagoSession_Hit(&drivers[1], 1, local, 1));
	REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, local, 0));
	wait_for(35025000 + rival);
	REQUIRE(!ArchipelagoSession_Hit(&drivers[1], 2, local, 0));
	puts("hit");
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011013);
	return_to(N_SANITY_BEACH, 3, CORTEX_CASTLE);
	challenge_at(AP_CONTENT_MODE_CTR, true, CORTEX_CASTLE, 3);
	REQUIRE(!ArchipelagoSession_CollectLetter(local, STATIC_C));
	char progress[96];
	game.gameMode1 |= PAUSE_1;
	REQUIRE(ArchipelagoSession_PauseProgress(progress, sizeof(progress)) && strstr(progress, "C NEED ITEM"));
	game.gameMode1 &= ~PAUSE_1;
	puts("letters-locked");
	for (int i = 0; i < 2500 && !ArchipelagoSession_LetterAvailable(STATIC_R); ++i) { poll(); }
	REQUIRE(!ArchipelagoSession_CollectLetter(&drivers[1], STATIC_C));
	REQUIRE(ArchipelagoSession_CollectLetter(local, STATIC_C));
	REQUIRE(ArchipelagoSession_PauseProgress(progress, sizeof(progress)) && strstr(progress, "C GOT") && strstr(progress, "R READY"));
	REQUIRE(!ArchipelagoSession_CollectLetter(local, STATIC_C));
	wait_for(35012539);
	REQUIRE(!ap_net_location_checked(35012313));
	REQUIRE(ArchipelagoSession_Restart());
	for (int i = 0; i < 3; ++i)
	{
		REQUIRE(ArchipelagoSession_CollectLetter(local, STATIC_C + i));
		wait_for(35012539 + i);
	}
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012313);
	return_to(N_SANITY_BEACH, 3, CORTEX_CASTLE);
	puts("letters");
	challenge_at(AP_CONTENT_MODE_RELIC, false, CORTEX_CASTLE, 3);
	combined_relic_layout();
	local->numTimeCrates = 15;
	local->timeElapsedInRace = 84000;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012213);
	REQUIRE(ArchipelagoSession_RelicGrade() == 2);
	return_to(N_SANITY_BEACH, 3, CORTEX_CASTLE);
	// Everything of the pad's own is paid, but the other racers' Hit checks still have a route.
	const ctr_content_pad *plan = ap_content_plan_pad(3);
	for (int i = 0; i < plan->box_count; ++i) { ap_net_send_location(plan->box_locations[i]); }
	for (int i = 0; i < plan->box_count; ++i) { wait_for(plan->box_locations[i]); }
	struct AdventurePadView hits;
	AdventureSession_PadView(N_SANITY_BEACH, 3, &hits);
	REQUIRE(hits.enterable && !hits.complete);
	struct APPadDisplay display;
	APHub_PadDisplay(3, hits.complete, &display);
	REQUIRE(display.count == 0 && !display.trophyPending && !display.challengePending);
	char line[64];
	int color;
	REQUIRE(APHub_PadStage2(3, line, sizeof(line), &color) && !strncmp(line, "Stage 2 done: ", 14) && color == GRAY);
	puts("relic");
	run_boss();
}
