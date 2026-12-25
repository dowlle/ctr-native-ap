// Pad Approach Hints and Racer-Locked Pads: an open pad hints its checks once,
// a locked one hints nothing until its racer arrives, and then races as them.
static int seat_locked_pad(int *hub)
{
	for (int pad = 0; pad < 18; ++pad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(pad);
		struct APHubRow row;
		if (!plan || !plan->occupied || plan->racer_lock < 0) { continue; }
		for (*hub = GEM_STONE_VALLEY; *hub <= CITADEL_CITY; ++*hub)
		{
			if (APHub_Row(*hub - GEM_STONE_VALLEY, pad, 0, &row)) { return pad; }
		}
	}
	REQUIRE(!"a locked pad");
	return -1;
}

static void seat_is(int racer)
{
	REQUIRE(ArchipelagoKart_Racer() == racer && data.characterIDs[0] == racer);
	REQUIRE(sdata->advProgress.characterID == CRASH_BANDICOOT);
}

static void run_seat(void)
{
	wait_live();
	int hub;
	const int pad = seat_locked_pad(&hub), racer = ap_content_plan_pad(pad)->racer_lock;
	bool ready = false;
	REQUIRE(!APHub_PadRacer(6, &ready));
	for (int i = 0; i < 2500 && !ap_net_pad_hints_ready(); ++i) { poll(); }
	REQUIRE(ap_net_pad_hints_ready());
	const char *line = APHub_PadRacer(pad, &ready);
	REQUIRE(line && !ready && !strncmp(line, "REQUIRES ", 9));
	for (int i = 0; i < 50; ++i) { APHub_PadNamed(pad); APHub_PadNamed(6); poll(); }
	seat_is(CRASH_BANDICOOT);
	ArchipelagoKart_Lend(racer); // refused, nobody owns them yet
	seat_is(CRASH_BANDICOOT);
	printf("hinted %d %d\n", pad, racer);
	fflush(stdout);

	for (int i = 0; i < 2500 && !ready; ++i) { poll(); APHub_PadRacer(pad, &ready); }
	line = APHub_PadRacer(pad, &ready);
	REQUIRE(ready && !strncmp(line, "YOU RACE AS ", 12));
	const int level = warp(hub, pad);
	APHub_PadNamed(pad);
	REQUIRE(level == ap_content_plan_pad(pad)->retail_id);
	seat_is(racer);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	lights();
	poll();
	// A retry keeps the seat.
	REQUIRE(ArchipelagoSession_Restart());
	MainRaceTrack_RequestLoad(level);
	seat_is(racer);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	lights();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)ap_content_plan_pad(pad)->trophy_location);
	seat_is(racer);
	MainRaceTrack_RequestLoad(hub);
	seat_is(CRASH_BANDICOOT);
	return_to(hub, pad, level);
	puts("raced");

	// A locked cup seats its racer for every leg, and gives the seat back on the way out.
	const ctr_content_pad *cup = ap_content_plan_pad(104);
	REQUIRE(cup && cup->racer_lock > 0 && cup->racer_lock != racer);
	int leg = warp(GEM_STONE_VALLEY, 104);
	for (int i = 0; i < 2; ++i)
	{
		seat_is(cup->racer_lock);
		StartRace(ADVENTURE_CUP, 1);
		game.levelID = leg;
		game.cup.trackIndex = i;
		game.numBotsNextGame = 1;
		game.numLaps = ArchipelagoSession_RaceLaps(leg, i, 1);
		sdata->Loading.stage = LOAD_IDLE;
		drivers[1].actionsFlagSet = ACTION_BOT;
		drivers[0].driverID = 0;
		drivers[1].driverID = 1;
		leg = bosscup_finish(true);
		REQUIRE(leg == cup->legs[i + 1].retail_id);
	}
	MainRaceTrack_RequestLoad(ArchipelagoSession_CupExit());
	seat_is(CRASH_BANDICOOT);
	puts("cup");
}
