// Drawn garage kits and the attackers of the Purple Gem Cup, as the server's room gives them.
#include <ap_boss_venue.h>

static void kits_track(int track)
{
	static struct Level level;
	level.cnt_restart_points = AP_BOSS_VENUE_RESTART_POINTS[track];
	GAME_TRACKER->levelID = track;
	GAME_TRACKER->level1 = &level;
}

static int boss_enter(int garage)
{
	const int hub = N_SANITY_BEACH + garage;
	struct AdventureGarageView view;
	for (int i = 0; i < 2500; ++i)
	{
		poll();
		pad_world_reset(hub, 0);
		sdata->queueReady = 1;
		AdventureSession_ArriveGarage(hub);
		AdventureSession_Garage(hub, &view);
		if (view.enterable && ap_net_doors_ready()) { break; }
	}
	REQUIRE(view.available && view.enterable);
	pick_event(garage + 1, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(hub));
	const int venue = AdventureSession_EnterGarage(hub);
	REQUIRE(venue == view.level);
	return venue;
}

static void kits_garage(int garage)
{
	const int venue = boss_enter(garage);
	const char *line = APHub_GarageLine(true);
	REQUIRE(ctr_boss_encounters.composed[garage] && line && !strncmp(line, "KIT: ", 5) && strlen(line) > 5);
	const int before = ap_net_send_attempts();
	for (int retry = 0; retry <= 1; ++retry)
	{
		StartRace(ADVENTURE_BOSS, 1);
		game.bossID = garage;
		kits_track(venue);
		game.numLaps = ArchipelagoSession_RaceLaps(venue, 0, 1);
		const struct MetaDataBOSS *kit = APBossKit_Start();
		REQUIRE(kit && kit == APBossKit_Schedule() && !APBossKit_Attacker());
		// The room turned the easier race after a loss off.
		REQUIRE(APBossKit_Losses(3) == 0);
		for (int i = 0; i < (int)len(ctr_boss_encounters.schedule[garage]); ++i)
		{
			REQUIRE(kit[i].weaponType == ctr_boss_encounters.schedule[garage][i].weapon);
			REQUIRE(kit[i].trackCheckpoint < game.level1->cnt_restart_points && (!i || kit[i].trackCheckpoint > kit[i - 1].trackCheckpoint));
		}
		if (!retry) { Cross(RIVAL); }
		Cross(0);
		PlayLevel_EndRace(&game, false);
		REQUIRE(ap_net_send_attempts() == before + retry);
	}
	wait_for(35011100 + garage);
}

// Who sits here: a racer of the room by his model's identity, else the character.
static int seat_racer(int slot)
{
	for (int racer = AP_CUSTOM_RACER_FIRST; CustomCharacter_IsSelected(slot) && ArchipelagoKart_Custom(racer); ++racer)
	{
		if (!strcmp(sdata->customCharacters[slot].identity, ArchipelagoKart_Custom(racer)->id)) { return racer; }
	}
	return data.characterIDs[slot];
}

// Returns the legs on which the garage's racer attacked.
static unsigned kits_cup(void)
{
	enum { PURPLE = 104, RACERS = 5 };
	int pad = 0, hub = GEM_STONE_VALLEY;
	struct APHubRow row;
	while (pad < PURPLE && (!ap_content_plan_pad(pad) || ap_content_plan_pad(pad)->gem_cup != PURPLE)) { ++pad; }
	for (; hub <= CITADEL_CITY && !APHub_Row(hub - GEM_STONE_VALLEY, pad, 0, &row); ++hub) {}
	REQUIRE(hub <= CITADEL_CITY);
	pad_world_reset(hub, 0);
	sdata->queueReady = 1;
	int level = warp(hub, pad);
	static struct Driver field[RACERS];
	struct GameTracker *g = GAME_TRACKER;
	g->gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	g->numPlyrCurrGame = 1;
	g->numBotsNextGame = RACERS - 1;
	for (int i = 0; i < RACERS; ++i)
	{
		field[i] = (struct Driver){.driverID = i, .driverRank = i, .actionsFlagSet = i ? ACTION_BOT : 0};
		g->drivers[i] = g->driversInRaceOrder[i] = &field[i];
	}
	int first[RACERS], seated = 0;
	unsigned legs = 0;
	for (int leg = 0; leg < AP_BOSS_GAUNTLET_LEGS; ++leg)
	{
		// A track that cannot carry the garage's attack has no attacker.
		const bool armed = ctr_boss_encounters.gauntletComposed[leg];
		REQUIRE(!armed || level == ctr_boss_encounters.gauntletTrack[leg]);
		legs |= (unsigned)armed << leg;
		kits_track(level);
		sdata->Loading.stage = LOAD_IDLE;
		REQUIRE(load_hosted_grid() == RACERS);
		g->numLaps = ArchipelagoSession_RaceLaps(level, leg, 1);
		REQUIRE(!!APBossKit_Start() == armed);
		const struct Driver *boss = APBossKit_Attacker();
		const int racer = ctr_boss_encounters.gauntletAttacker[leg];
		REQUIRE(!!boss == armed && boss != &field[0]);
		REQUIRE(!armed || seat_racer(boss->driverID) == racer || data.characterIDs[0] == racer);
		seated += armed && seat_racer(boss->driverID) == racer;
		// Only the attacker's seat may differ between two legs.
		int changed = 0;
		for (int i = 1; i < RACERS; ++i)
		{
			changed += leg && first[i] != data.characterIDs[i];
			if (!leg) { first[i] = data.characterIDs[i]; }
			for (int j = 0; j < i; ++j) { REQUIRE(data.characterIDs[i] != data.characterIDs[j]); }
		}
		REQUIRE(changed <= 2);
		field[0].lapIndex = 1;
		struct CupStandingsFrame page = {.timer = UI_CUP_STANDINGS_DONE_FRAME, .numDrivers = RACERS, .cupID = 4, .trackCount = 4};
		UI_CupStandings_Finish(&page);
		page.totals = true;
		UI_CupStandings_Finish(&page);
		REQUIRE(sdata->Loading.stage == LOAD_REQUESTED);
		level = sdata->Loading.Lev_ID_To_Load;
	}
	REQUIRE(level == hub && seated);
	wait_for((int)ap_content_plan_pad(pad)->trophy_location);
	return legs;
}

static void run_kits(void)
{
	wait_live();
	const AP_BossEncounters *plan = &ctr_boss_encounters;
	REQUIRE(plan->state == AP_BOSS_ENC_VALID && plan->finalComposed && plan->gauntletOn && !plan->lossEasing);
	puts("ready");
	for (int garage = 0; garage < AP_BOSS_VENUE_GARAGES; ++garage) { kits_garage(garage); }
	puts("garages");
	data.cupPointsPerPosition[0] = 9;
	data.cupPointsPerPosition[1] = 6;
	data.cupPointsPerPosition[2] = 3;
	data.cupPointsPerPosition[3] = 1;
	REQUIRE(kits_cup() == 15);
	puts("gauntlet");
	const int level = oxide_enter(false);
	StartRace(ADVENTURE_BOSS, 1);
	game.bossID = ADV_BOSS_ID_OXIDE;
	kits_track(level);
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	const struct MetaDataBOSS *kit = APBossKit_Start();
	REQUIRE(kit && APBossKit_Losses(3) == 3);
	for (int i = 0; i < AP_BOSS_FINAL_SEGMENTS; ++i) { REQUIRE(kit[i].weaponType == plan->finalSchedule[i].weapon); }
	puts("oxide");
}
