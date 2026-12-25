// Four boss cups in one room: four races on points against each garage's racer, with his kit.
#include <ap_boss_map_star.h>

static struct AdventureGarageView bosscup_garage(int garage)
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
	REQUIRE(view.available && view.enterable && view.cup);
	return view;
}

static int bosscup_enter(int garage)
{
	const int hub = N_SANITY_BEACH + garage;
	const struct AdventureGarageView view = bosscup_garage(garage);
	REQUIRE(APHub_GarageTitle() && strstr(APHub_GarageTitle(), "'s Boss Cup") && APHub_GarageLine(true));
	struct APHubRow row;
	REQUIRE(APHub_Row(garage + 1, AP_HUB_GARAGE, 0, &row) && !strcmp(row.activity, "BOSS CUP, 4 RACES"));
	pick_event(garage + 1, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(hub) && ArchipelagoSession_CupID() == 0);
	const int level = AdventureSession_EnterGarage(hub);
	const ctr_content_pad *cup = ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + garage);
	REQUIRE(level == view.level && level == cup->legs[0].retail_id);
	REQUIRE(ArchipelagoSession_CupTitle(-1) && strstr(ArchipelagoSession_CupTitle(-1), "'s Cup"));
	MainRaceTrack_RequestLoad(level);
	return level;
}

static void bosscup_start(int garage, int level, int leg)
{
	struct GameTracker *g = GAME_TRACKER;
	int points[2] = {g->cup.points[0], g->cup.points[1]};
	StartRace(ADVENTURE_BOSS | ADVENTURE_CUP, 1);
	g = GAME_TRACKER;
	g->bossID = garage;
	g->cup.trackIndex = leg;
	g->numBotsNextGame = 1;
	for (int i = 0; i < 2; ++i)
	{
		g->cup.points[i] = leg ? points[i] : 0;
		drivers[i].driverID = i;
	}
	drivers[1].actionsFlagSet = ACTION_BOT;
	kits_track(level);
	sdata->Loading.stage = LOAD_IDLE;
	const ctr_content_leg *plan = &ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + garage)->legs[leg];
	REQUIRE(level == plan->retail_id);
	g->numLaps = ArchipelagoSession_RaceLaps(level, leg, 1);
	REQUIRE(g->numLaps == plan->laps);
}

// The garage's kit on this leg, at its own places in the lap, and the boss alone on the grid.
static void bosscup_kit(int garage)
{
	const struct GameTracker *g = GAME_TRACKER;
	const struct MetaDataBOSS *kit = APBossKit_Start();
	REQUIRE(g->numLaps == 1);
	REQUIRE(load_hosted_grid() == 0 && kit && !APBossKit_Attacker() && APBossKit_Losses(3) == 0);
	for (int i = 0; i < (int)len(ctr_boss_encounters.schedule[garage]); ++i)
	{
		REQUIRE(kit[i].weaponType == ctr_boss_encounters.schedule[garage][i].weapon);
		REQUIRE(kit[i].trackCheckpoint < g->level1->cnt_restart_points && (!i || kit[i].trackCheckpoint > kit[i - 1].trackCheckpoint));
	}
}

static int bosscup_finish(bool win)
{
	struct GameTracker *g = GAME_TRACKER;
	for (int i = 0; i < 2; ++i)
	{
		drivers[i].driverRank = win ? i : !i;
		drivers[i].lapIndex = g->numLaps;
		g->driversInRaceOrder[drivers[i].driverRank] = &drivers[i];
	}
	struct CupStandingsFrame page = {.timer = UI_CUP_STANDINGS_DONE_FRAME, .numDrivers = 2, .cupID = 0, .trackCount = 4};
	UI_CupStandings_Finish(&page);
	page.totals = true;
	UI_CupStandings_Finish(&page);
	REQUIRE(sdata->Loading.stage == LOAD_REQUESTED);
	return sdata->Loading.Lev_ID_To_Load;
}

static void bosscup_returned(int garage, int level)
{
	const u32 bits = ADVENTURE_BOSS | ADVENTURE_CUP;
	REQUIRE(level == N_SANITY_BEACH + garage && ArchipelagoSession_CupID() < 0 && !GAME_TRACKER->cup.trackIndex);
	REQUIRE((GAME_REMOVE_CONFIG_0 & bits) == bits && (GAME_ADD_CONFIG_0 & ADVENTURE_ARENA));
	REQUIRE(sdata->Loading.OnBegin.AddBitsConfig8 & SPAWN_AT_BOSS);
	REQUIRE(GAME_TRACKER->podiumRewardID == NOFUNC);
	sdata->Loading.OnBegin.AddBitsConfig8 = 0;
}

static void run_bosscup(void)
{
	wait_live();
	puts("ready");
	data.cupPointsPerPosition[0] = 9;
	data.cupPointsPerPosition[1] = 6;
	// Left in the first race. The garage opens again and nothing was paid.
	int level = bosscup_enter(0);
	const int before = ap_net_send_attempts();
	bosscup_start(0, level, 0);
	level = ArchipelagoSession_CupExit();
	MainRaceTrack_RequestLoad(level);
	bosscup_returned(0, level);
	// Lost on points: three seconds and one win.
	level = bosscup_enter(0);
	for (int leg = 0; leg < 4; ++leg)
	{
		bosscup_start(0, level, leg);
		level = bosscup_finish(leg == 3);
	}
	bosscup_returned(0, level);
	REQUIRE(ap_net_send_attempts() == before && !(ap_net_boss_won_bits() & AP_BOSS_WON_BIT(0)));
	puts("lost");
	for (int garage = 0; garage < AP_BOSS_VENUE_GARAGES; ++garage)
	{
		level = bosscup_enter(garage);
		const int sent = ap_net_send_attempts();
		for (int leg = 0; leg < 4; ++leg)
		{
			bosscup_start(garage, level, leg);
			bosscup_kit(garage);
			level = bosscup_finish(leg != 1);
			REQUIRE(ap_net_send_attempts() == sent + (leg == 3));
		}
		bosscup_returned(garage, level);
		REQUIRE(ap_net_boss_won_bits() & AP_BOSS_WON_BIT(garage));
		wait_for(35011100 + garage);
		REQUIRE(bosscup_garage(garage).complete);
	}
	puts("won");
}
