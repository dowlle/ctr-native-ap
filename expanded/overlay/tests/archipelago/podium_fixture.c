// Roo's Tubes on pad 6. In the podium room it opens with the CTR Challenge, then
// Relic, then Trophy. In the ctrfirst room one race is both CTR and Trophy.
enum { RUNG_HELD_1ST = 35015104, RUNG_HELD_3RD, RUNG_HELD_5TH, RUNG_PODIUM, RUNG_ANY = 35015005 };

static void hold(int rank, int ms)
{
	drivers[0].driverRank = rank;
	game.elapsedTimeMS = 50;
	for (int t = 0; t <= ms; t += 50) { poll(); }
}

static void lights(void)
{
	sdata->Loading.stage = LOAD_IDLE;
	game.trafficLightsTimer = 1;
	poll();
	game.trafficLightsTimer = 0;
}

static void collect_letters(int count)
{
	for (int i = 0; i < count; ++i) { REQUIRE(ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C + i)); }
}

static void trophy_start(void)
{
	StartRace(0, 1);
	game.levelID = 6;
	game.numLaps = ArchipelagoSession_RaceLaps(6, 0, 1);
	REQUIRE(game.numLaps == 3);
	lights();
}

static void wait_live(void)
{
	for (int i = 0; i < 2500 && (!ap_net_doors_ready() || !APHub_Live()); ++i) { poll(); }
	REQUIRE(APHub_Live());
}

static void run_podium(void)
{
	wait_live();
	struct APHubRow row;
	REQUIRE(APHub_Row(1, 6, 1, &row) && row.mode == AP_CONTENT_MODE_RELIC && !row.launch);
	REQUIRE(APHub_Row(1, 6, 2, &row) && row.mode == AP_CONTENT_MODE_TROPHY && !row.launch);
	challenge_at(AP_CONTENT_MODE_CTR, false, 6, 6);
	lights();
	hold(0, 700);
	collect_letters(3);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012301);
	// This pad's rungs belong to its Trophy Race.
	REQUIRE(!ap_net_location_checked(RUNG_HELD_5TH) && !ap_net_location_checked(RUNG_ANY));
	return_to(N_SANITY_BEACH, 6, 6);
	puts("ctr-first-race");

	challenge_at(AP_CONTENT_MODE_TROPHY, true, 6, 6);
	hold(2, 700);
	REQUIRE(!ap_net_location_checked(RUNG_HELD_3RD)); // no countdown seen yet
	lights();
	hold(5, 700);
	hold(2, 300);
	hold(5, 300);
	REQUIRE(ap_net_send_attempts() == 1);
	hold(4, 700);
	wait_for(RUNG_HELD_5TH);
	REQUIRE(!ap_net_location_checked(RUNG_HELD_3RD));
	hold(2, 700);
	wait_for(RUNG_HELD_3RD);
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(RUNG_PODIUM);
	wait_for(RUNG_ANY);
	REQUIRE(!ap_net_location_checked(RUNG_HELD_1ST) && !ap_net_location_checked(35011001));
	puts("lost");
	REQUIRE(ArchipelagoSession_Restart());
	trophy_start();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	wait_for(RUNG_HELD_1ST);
	return_to(N_SANITY_BEACH, 6, 6);
	puts("won");
	run_cup(8);
	const ctr_content_pad *cup = ap_content_plan_pad(104);
	for (int leg = 0; leg < 4; ++leg)
	{
		const ctr_content_pad *own = ap_content_plan_pad(cup->legs[leg].track_pad);
		const int64_t *rungs = cup->legs[leg].rungs[0] ? cup->legs[leg].rungs : own ? own->rung_locations : NULL;
		for (int i = 0; rungs && i < 5; ++i) { if (rungs[i]) { wait_for(rungs[i]); } }
	}
	puts("cup-rungs");
}

static void run_ctr_first(void)
{
	wait_live();
	challenge_at(AP_CONTENT_MODE_CTR, true, 6, 6);
	lights();
	hold(2, 700);
	wait_for(RUNG_HELD_3RD);
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(RUNG_ANY);
	REQUIRE(!ap_net_location_checked(35011001) && !ap_net_location_checked(35012301));
	return_to(N_SANITY_BEACH, 6, 6);
	puts("lost");
	challenge_at(AP_CONTENT_MODE_CTR, false, 6, 6);
	collect_letters(2);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	wait_for(RUNG_HELD_1ST);
	REQUIRE(!ap_net_location_checked(35012301));
	return_to(N_SANITY_BEACH, 6, 6);
	puts("trophy");
	challenge_at(AP_CONTENT_MODE_CTR, false, 6, 6);
	collect_letters(3);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012301);
	return_to(N_SANITY_BEACH, 6, 6);
	puts("token");
}
