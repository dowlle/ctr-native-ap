// Hidden Mode in rooms the generator made. This side races and prints every name
// a player could read. The harness compares them with the room's own plan.

static void hidden_say(const char *what, int node, long long code, const char *text) { printf("@%s\t%d\t%lld\t%s\n", what, node, code, text); }

static void hidden_look(const char *moment)
{
	for (int hub = 0; hub < 5; ++hub)
	{
		int nodes[AP_HUB_NODES];
		const int count = APHub_Nodes(hub, nodes);
		for (int i = 0; i < count; ++i)
		{
			const bool garage = nodes[i] == AP_HUB_GARAGE;
			struct APHubRow row;
			if (garage && !hub) { continue; }
			REQUIRE(APHub_Row(hub, nodes[i], 0, &row));
			const int node = garage ? AP_CONTENT_GARAGE_CUP_PAD + hub - 1 : nodes[i];
			if (!garage)
			{
				const ctr_content_pad *plan = ap_content_plan_pad(node);
				hidden_say("pad", node, 0, row.title);
				REQUIRE(!strcmp(AH_WarpPad_Title(node), "??????") == !strcmp(row.title, "??????"));
				hidden_say("name", node, 0, plan->room_title[0] ? plan->room_title : plan->display_name);
			}
			int checks;
			const int64_t *codes = ap_content_plan_tracker_locations(node, &checks);
			for (int c = 0; c < checks; ++c)
			{
				bool done;
				const char *title = APHub_Check(hub, nodes[i], c, &done);
				REQUIRE(title);
				hidden_say("check", node, codes[c], title);
			}
			if (!garage) { continue; }
			const int level = GAME_TRACKER->levelID;
			GAME_TRACKER->levelID = N_SANITY_BEACH + node - AP_CONTENT_GARAGE_CUP_PAD;
			hidden_say("garage", node, 0, APHub_GarageTitle() ? APHub_GarageTitle() : "");
			// The door keeps quiet exactly as long as the title does.
			REQUIRE(APHub_GarageSecret() == (APHub_GarageTitle() && !strcmp(APHub_GarageTitle(), "??????")));
			hidden_say("kit", node, 0, APHub_GarageLine(true) ? APHub_GarageLine(true) : "");
			GAME_TRACKER->levelID = level;
			char label[160], value[96];
			REQUIRE(APHub_Summary(0, 7 + node - AP_CONTENT_GARAGE_CUP_PAD, label, sizeof(label), value, sizeof(value)) >= 11);
			hidden_say("goal", node, ap_content_plan_bosses()->opponent[node - AP_CONTENT_GARAGE_CUP_PAD], label);
			hidden_say("racer", node, 0, ArchipelagoKart_RacerName(ap_content_plan_bosses()->opponent[node - AP_CONTENT_GARAGE_CUP_PAD]));
		}
	}
	for (int i = 0; i < APHub_Hints(); ++i)
	{
		APNetHint hint;
		enum APHubCheckState state;
		char line[200];
		REQUIRE(ap_net_hint(i, &hint));
		int count;
		const ctr_tracker_route *routes = ap_content_plan_routes(hint.location, &count);
		REQUIRE(hint.local_check && APHub_Route(AP_ROUTES_HINTS, i, 0, line, sizeof(line), &state) == count);
		for (int r = 0; r < count; ++r)
		{
			REQUIRE(APHub_Route(AP_ROUTES_HINTS, i, r, line, sizeof(line), &state) == count);
			hidden_say("route", routes[r].node, 10 * hint.location + routes[r].leg, line);
		}
	}
	puts(moment);
}

// Two legs of a cup, and out.
static void hidden_cup(int node)
{
	int level;
	if (node >= AP_CONTENT_GARAGE_CUP_PAD)
	{
		const int garage = node - AP_CONTENT_GARAGE_CUP_PAD;
		bosscup_garage(garage);
		pick_event(garage + 1, AP_HUB_GARAGE);
		APHub_Tick();
		REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(N_SANITY_BEACH + garage));
		level = AdventureSession_EnterGarage(N_SANITY_BEACH + garage);
		MainRaceTrack_RequestLoad(level);
	}
	else { level = warp(ap_content_plan_pad(node)->hub, node); }
	const ctr_content_leg *leg = ap_content_plan_pad(node)->legs;
	const bool boss = node >= AP_CONTENT_GARAGE_CUP_PAD;
	if (leg->retail_id < 0) { tracks_level(level, ap_xvenue_leg_source(leg)); }
	StartRace(ADVENTURE_CUP | (boss ? ADVENTURE_BOSS : 0), 1);
	if (boss) { game.bossID = node - AP_CONTENT_GARAGE_CUP_PAD; }
	game.levelID = level;
	game.cup.trackIndex = 0;
	game.numBotsNextGame = 1;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	drivers[1].actionsFlagSet = ACTION_BOT;
	drivers[0].driverID = 0;
	drivers[1].driverID = 1;
	const int next = bosscup_finish(true);
	REQUIRE(leg[1].retail_id < 0 || next == leg[1].retail_id);
	MainRaceTrack_RequestLoad(ArchipelagoSession_CupExit());
	sdata->Loading.OnBegin.AddBitsConfig8 = 0;
	pad_world_reset(node >= AP_CONTENT_GARAGE_CUP_PAD ? N_SANITY_BEACH + node - AP_CONTENT_GARAGE_CUP_PAD : ap_content_plan_pad(node)->hub, 0);
	printf("@found\t%d\t2\t\n", node);
}

static void hidden_approach(void)
{
	const int level = GAME_TRACKER->levelID;
	for (int pad = 0; pad < 105; ++pad)
	{
		if (ap_content_plan_pad(pad)) { APHub_PadNamed(pad); }
	}
	for (int garage = 0; garage < 4; ++garage)
	{
		GAME_TRACKER->levelID = N_SANITY_BEACH + garage;
		APHub_GarageNamed();
	}
	GAME_TRACKER->levelID = level;
	for (int i = 0; i < 100; ++i) { poll(); }
}

static void run_hidden(char **args, unsigned long long room)
{
	wait_live();
	puts("ready");
	for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	data.cupPointsPerPosition[0] = 9;
	data.cupPointsPerPosition[1] = 6;
	hidden_approach();
	puts("approached");
	for (int i = 0; i < 2500 && APHub_Hints() < 1; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	hidden_look("fresh");
	int raced = 0, cups = 0;
	for (int pad = 0; pad < 105 && raced < 3; ++pad)
	{
		if (!ap_content_plan_pad(pad) || !race_pad(pad, NULL)) { continue; }
		printf("@found\t%d\t0\t\n", pad);
		++raced;
	}
	for (int pad = 0; pad < 105 && !cups; ++pad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(pad);
		if (!plan || !plan->occupied || !plan->cup) { continue; }
		hidden_cup(pad);
		++cups;
	}
	for (int garage = 0; garage < 4; ++garage)
	{
		if (!ap_content_plan_bosses()->cup[garage]) { continue; }
		hidden_cup(AP_CONTENT_GARAGE_CUP_PAD + garage);
		++cups;
	}
	for (int garage = 0; garage < 4; ++garage)
	{
		if (ap_content_plan_bosses()->cup[garage]) { continue; }
		boss_enter(garage);
		printf("@found\t%d\t0\t\n", AP_CONTENT_GARAGE_CUP_PAD + garage);
		break;
	}
	REQUIRE(raced == 3 && cups);
	for (int i = 0; i < 100; ++i) { poll(); }
	hidden_look("raced");

	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_live();
	for (int i = 0; i < 2500 && APHub_Hints() < 1; ++i) { poll(); }
	for (int i = 0; i < 100; ++i) { poll(); }
	hidden_look("returned");
	hidden_approach();
	puts("hidden");
}

// Pad prizes and box colours, before and after the items that can bring them.
static int s_revealBoxes, s_revealColored;

static void meet_boxes(void)
{
	struct APBoxSpot spot;
	for (int i = 0; i < 80; ++i)
	{
		if (!ArchipelagoSession_Box(i, &spot) || spot.ghost) { continue; }
		++s_revealBoxes;
		s_revealColored += spot.color != 0;
	}
}

static void reveal_look(const char *moment)
{
	int pads = 0, most = 0;
	for (int pad = 0; pad < 105; ++pad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(pad);
		if (!plan || !plan->occupied || plan->keys > APHub_ItemCount(14)) { continue; }
		struct APPadDisplay display;
		APHub_PadDisplay(pad, false, &display);
		pads += display.count > 0;
		if (display.count > most) { most = display.count; }
	}
	s_revealBoxes = s_revealColored = 0;
	int raced = 0;
	for (int pad = 0; pad < 105 && !raced; ++pad) { raced = ap_content_plan_pad(pad) && race_pad(pad, meet_boxes); }
	REQUIRE(pads && raced && s_revealBoxes);
	printf("%s %d %d\n", moment, most > 1, s_revealColored == s_revealBoxes ? 2 : s_revealColored > 0);
}

static void run_reveal(void)
{
	wait_live();
	for (int i = 0; i < 100; ++i) { poll(); }
	reveal_look("bare");
	for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	reveal_look("given");
}
