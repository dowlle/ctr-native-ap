// Shop room, two shelves per hub. The menu and AP protocol are real.
// Simulate one driver's fruit pickups and finish, then reconnect cold.
#include "kart_limits_fixture.c"
static void test_roster_scroll(void)
{
	struct GamepadBuffer pad = {0};
	const int teams[] = {4, 8, 16, 24, 32};
	for (int k = 0; k < (int)len(teams); ++k)
	{
		const int size = teams[k];
		const struct CharacterSelectList list = APRacer_List(size, true);
		REQUIRE(list.columns == (size == 4 ? 4 : 8) && list.visibleRows == (size <= 8 ? 1 : 2));
		s16 selected = 0;
		int row = 0;
		for (int i = 0; i < size; ++i)
		{
			REQUIRE(selected == i && row <= i / list.columns && i / list.columns < row + list.visibleRows);
			pad.buttonsTapped = BTN_RIGHT;
			APRacer_Navigate(&pad, &selected, size, &row, true);
			if ((i + 1) % list.columns == 0)
			{
				pad.buttonsTapped = BTN_DOWN;
				APRacer_Navigate(&pad, &selected, size, &row, true);
			}
		}
		REQUIRE(!selected && !row);
	}
	int first = 0;
	s16 cursor = 7;
	pad.buttonsTapped = BTN_DOWN;
	APRacer_Navigate(&pad, &cursor, 17, &first, false);
	REQUIRE(cursor == 15 && first == 0);
	APRacer_Navigate(&pad, &cursor, 17, &first, false);
	REQUIRE(cursor == 16 && first == 1);
	APRacer_Navigate(&pad, &cursor, 17, &first, false);
	REQUIRE(cursor == 0 && first == 0);
	pad.buttonsTapped = BTN_R2;
	APRacer_Navigate(&pad, &cursor, 35, &first, false);
	REQUIRE(cursor == 16 && first == 1);
	APRacer_Navigate(&pad, &cursor, 35, &first, false);
	REQUIRE(cursor == 32 && first == 3);
	APRacer_Navigate(&pad, &cursor, 35, &first, false);
	REQUIRE(cursor == 34 && first == 3);
	pad.buttonsTapped = BTN_L2;
	APRacer_Navigate(&pad, &cursor, 35, &first, false);
	REQUIRE(cursor == 18 && first == 2);
	for (int n = 1; n <= 97; ++n)
	{
		cursor = 0;
		first = 0;
		pad.buttonsTapped = BTN_DOWN;
		for (int row = 0; row < (n + 7) / 8; ++row)
		{
			REQUIRE(cursor == 8 * row && first <= row && row - first < 2);
			APRacer_Navigate(&pad, &cursor, n, &first, false);
		}
		REQUIRE(cursor == 0 && first == 0);
	}
}

static void run_shop(char **args, unsigned long long room)
{
	for (int i = 0; i < 2500 && (!ap_net_doors_ready() || !ap_net_wumpa_ready() || !ap_net_scouts_ready()); ++i) { poll(); }
	REQUIRE(ap_net_doors_ready() && ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_READY);
	REQUIRE(ArchipelagoShop_CurrentHub() == 0 && ArchipelagoShop_Count(0) == 2);
	REQUIRE(!APHub_Travel(4));
	sdata->queueReady = 1;
	test_roster_scroll();
	pause_at(HUB_OPEN_TRAVEL);
	REQUIRE(s_hubUI.page == HUB_TRAVEL && s_hubUI.cursor == 0 && s_travelHub[0] == 1 && s_travelHub[1] == 0);
	tap(BTN_TRIANGLE);
	tap(BTN_SQUARE);
	tap(0);
	REQUIRE(s_hubUI.page == HUB_TRACKER && s_hubUI.hub == 1);
	REQUIRE(HubPage_Tab() == 0);
	tap(BTN_L1);
	REQUIRE(s_hubUI.page == HUB_REMAINING && HubPage_Count() > 0);
	tap(BTN_L1);
	REQUIRE(s_hubUI.page == HUB_GOALS && HubPage_Count() > 0);
	tap(BTN_R1); tap(BTN_R1);
	for (int i = 0; i < 5; i++)
	{
		REQUIRE(s_hubUI.page == HUB_TRACKER && s_hubUI.hub == s_travelHub[i] && HubPage_Tab() == i);
		tap(BTN_R1); tap(0);
	}
	REQUIRE(s_hubUI.page == HUB_LETTERS && !s_hubUI.readyOnly);
	const int tracks = HubPage_Count();
	tap(BTN_SQUARE);
	REQUIRE(s_hubUI.readyOnly && HubPage_Count() <= tracks);
	tap(BTN_SQUARE);
	REQUIRE(!s_hubUI.readyOnly && HubPage_Count() == tracks);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_RELICS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_WEAPONS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_ITEMS && APHub_ItemCount(0) >= 4 && HubPage_Count() >= 15);
	portraitDraws = 0;
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_ROSTER && portraitDraws > 0);
	int focus = s_hubUI.cursor;
	tap(BTN_RIGHT);
	REQUIRE(s_hubUI.page == HUB_ROSTER && focus != s_hubUI.cursor);
	tap(BTN_L1);
	tap(BTN_LEFT);
	REQUIRE(s_hubUI.page == HUB_ITEMS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_ROSTER);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_RIVALS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_WUMPA && HubPage_Count() > 0);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_HINTS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_GOALS);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_REMAINING);
	tap(BTN_R1);
	REQUIRE(s_hubUI.page == HUB_TRACKER && s_hubUI.hub == 1);
	tap(BTN_TRIANGLE);
	tap(0);
	REQUIRE(s_hubUI.page == HUB_ROOT && s_hubUI.cursor == HUB_OPEN_TRAVEL);
	tap(BTN_CROSS);
	tap(0);
	tap(BTN_CROSS);
	APHub_Tick();
	REQUIRE(sdata->Loading.stage == LOAD_REQUESTED && sdata->Loading.Lev_ID_To_Load == N_SANITY_BEACH);
	struct InstDef save = {.modelID = STATIC_SAVEOBJ};
	struct Level level = {.numInstances = 1, .ptrInstDefs = &save};
	SVec3 position;
	s16 heading;
	REQUIRE(APHub_Spawn(&level, N_SANITY_BEACH, &position, &heading) && !APHub_Pending());
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->queueReady = 1;
	int starter = ArchipelagoKart_Racer();
	int other = starter == 0 ? 1 : 0;
	s_driver.posCurr.x = 0x12300;
	s_driver.rotCurr.y = 42;
	pause_at(HUB_OPEN_RACER);
	REQUIRE(s_hubUI.page == HUB_RACER && s_hubUI.cursor == starter);
	for (int i = 0; i < 16 && s_hubUI.cursor != other; ++i) { tap(BTN_RIGHT); }
	sdata->queueReady = 0;
	tap(BTN_CROSS);
	REQUIRE(ArchipelagoKart_Racer() == starter && !APHub_Pending());
	sdata->queueReady = 1;
	tap(BTN_CROSS);
	REQUIRE(data.characterIDs[0] == other && sdata->advProgress.characterID == other);
	REQUIRE(sdata->Loading.stage == LOAD_REQUESTED && sdata->Loading.Lev_ID_To_Load == N_SANITY_BEACH);
	REQUIRE(APHub_Spawn(&level, N_SANITY_BEACH, &position, &heading) && position.x == 0x123 && heading == 42);
	pad_world_reset(N_SANITY_BEACH, 0);
	struct MetaPhys *speed = &data.metaPhys[0];
	*speed = (struct MetaPhys){.offset = SPEED_CLASS_STAT_OFFSET, .value = {100, 110, 120, 130, 999}};
	REQUIRE(ArchipelagoKart_Rule() == AP_KART_CHOICE && ArchipelagoKart_Stat(0, 0) == 0);
	test_kart_limits();
	pause_at(HUB_OPEN_SETUP);
	REQUIRE(HubPage_Count() == 5);
	tap(BTN_CROSS);
	REQUIRE(s_hubUI.page == HUB_SETUP);
	tap(BTN_RIGHT);
	REQUIRE(ArchipelagoKart_Stat(0, 0) == 1);
	REQUIRE(ArchipelagoKart_Physics(0, speed, 100) == 110 && ArchipelagoKart_Physics(1, speed, 100) == 100);
	tap(BTN_TRIANGLE);
	tap(BTN_START);
	REQUIRE(!(s_gt.gameMode1 & PAUSE_1));
	check_race_setup(1, -1);
	puts("travel-racer-stats");
	struct ArchipelagoShopRow offer;
	REQUIRE(ArchipelagoShop_Row(0, 0, &offer) && offer.code == 35028600 && offer.price > 0);
	REQUIRE(offer.state != ARCHIPELAGO_SHOP_ROW_FOR_SALE);
	s_gt.gameMode1 = ADVENTURE_MODE;
	s_gt.levelID = ROO_TUBES;
	s_gt.trafficLightsTimer = 50;
	poll();
	s_gt.trafficLightsTimer = 0;
	poll();
	RB_Player_ModifyWumpa(&s_driver, 9);
	RB_Player_ModifyWumpa(&s_driver, 7);
	s_driver.actionsFlagSet |= ACTION_RACE_FINISHED;
	poll();
	pad_world_reset(N_SANITY_BEACH, 0);
	for (int i = 0; i < 2000 && ap_net_wumpa_balance() < 16; ++i) { poll(); }
	REQUIRE(ap_net_wumpa_balance() == 16 && ap_net_wumpa_lifetime() == 16);
	REQUIRE(!ArchipelagoSession_FeedLine(0, NULL));
	REQUIRE(APHub_CanSave() && !(s_gt.gameMode1 & PAUSE_1));
	s_gt.backBuffer = &hubBuffer;
	sdata->gGamepads = &hubPads;
	g_config.saveAnywhere = false;
	pause_at(HUB_OPEN_SHOP);
	REQUIRE(s_hubUI.page == HUB_ROOT && s_hubUI.message && strstr(s_hubUI.message, "SAVE POINT"));
	tap(BTN_START);
	g_config.saveAnywhere = true;
	sdata->AkuHint_RequestedHint = -1;
	s_gt.podiumRewardID = NOFUNC;
	pause_at(HUB_OPEN_SHOP);
	REQUIRE(s_hubUI.page == HUB_SHOP && s_hubUI.pauseShop && HubPage_Count() == 2);
	tap(BTN_TRIANGLE);
	REQUIRE(s_hubUI.page == HUB_ROOT && s_hubUI.cursor == HUB_OPEN_SHOP);
	tap(BTN_START);
	g_config.saveAnywhere = false;
	pause_at(HUB_SAVE);
	REQUIRE(s_hubUI.page == HUB_ROOT && s_hubUI.message && !strcmp(s_hubUI.message, "AP HUB SAVED"));
	tap(BTN_START);
	MM_APHub_Save();
	tap(0);
	REQUIRE(s_hubUI.page == HUB_SHOP && HubPage_Count() == 2);
	tap(BTN_CROSS);
	REQUIRE(ArchipelagoShop_Buying() && s_hubUI.page == HUB_SHOP);
	tap(BTN_CROSS);
	REQUIRE(s_hubUI.page == HUB_SHOP);
	wait_for(35028600);
	for (int i = 0; i < 2000 && ArchipelagoShop_Buying(); ++i) { poll(); }
	tap(0);
	REQUIRE(s_hubUI.message && !strcmp(s_hubUI.message, "PURCHASE COMPLETE"));
	REQUIRE(ArchipelagoShop_Row(0, 0, &offer) && offer.state == ARCHIPELAGO_SHOP_ROW_SOLD);
	long long balance = ap_net_wumpa_balance();
	REQUIRE(balance == ap_net_wumpa_lifetime() - offer.price);
	for (int i = 0; i < 180 && !ArchipelagoSession_FeedLine(0, NULL); ++i) { poll(); ++sdata->frameCounter; }
	REQUIRE(ArchipelagoSession_FeedLine(0, NULL));
	ArchipelagoSession_SetFeedEnabled(0);
	REQUIRE(!ArchipelagoSession_FeedLine(0, NULL));
	ArchipelagoSession_SetFeedEnabled(1);
	tap(BTN_TRIANGLE);
	REQUIRE(!(s_gt.gameMode1 & PAUSE_1));
	puts("bought");
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_for(35028600);
	for (int i = 0; i < 2500 && (!ap_net_wumpa_ready() || ArchipelagoKart_PendingRacer() != other || !ap_net_editstats_revision()); ++i) { poll(); }
	REQUIRE(ap_net_wumpa_balance() == balance && ap_net_wumpa_bought(35028600));
	REQUIRE(!ArchipelagoSession_FeedLine(0, NULL));
	REQUIRE(ArchipelagoKart_PendingRacer() == other);
	REQUIRE(ArchipelagoKart_Stat(0, 0) == 0 && ArchipelagoKart_ResumeRacer(other) == other && ArchipelagoKart_Stat(0, 0) == 1);
	REQUIRE(ArchipelagoShop_Row(0, 0, &offer) && offer.state == ARCHIPELAGO_SHOP_ROW_SOLD);
	puts("shop-resumed");
}
