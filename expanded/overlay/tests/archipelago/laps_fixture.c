// First laps and ten Wumpa Fruit on Roo's Tubes, a custom track, the Purple Gem
// Cup and Ripper Roo's garage. Codes come from the bound plan, and the handler
// compares the server's list with the room's own records.
static void lap(int driver) { PlayLevel_CrossFinishLine(&drivers[driver], driver == 0, false); }

static void track_checks(const ctr_content_pad *pad)
{
	const int before = ap_net_send_attempts();
	// Garden Speedway has no route to ten fruit, so its package mints no check.
	const int fruit = pad->wumpa_location > 0;
	REQUIRE(pad->lap_location > 0 && fruit == (pad->physical == 6));
	drivers[RIVAL].actionsFlagSet = ACTION_BOT;
	lap(RIVAL);
	REQUIRE(drivers[RIVAL].lapIndex == 1);
	ArchipelagoSession_TenWumpa(&drivers[RIVAL]);
	drivers[0].actionsFlagSet |= ACTION_BEHIND_START_LINE; // driven back over the line
	lap(0);
	REQUIRE(ap_net_send_attempts() == before);
	lap(0);
	REQUIRE(ap_net_send_attempts() == before + 1);
	wait_for(pad->lap_location);
	REQUIRE(!fruit || !ap_net_location_checked(pad->wumpa_location));
	ArchipelagoSession_TenWumpa(&drivers[0]);
	if (fruit) { wait_for(pad->wumpa_location); }
	lap(0);
	ArchipelagoSession_TenWumpa(&drivers[0]);
	REQUIRE(ap_net_send_attempts() == before + 1 + fruit);
}

static void run_laps(void)
{
	wait_live();
	int level = warp(N_SANITY_BEACH, 6);
	REQUIRE(level == 6);
	ArchipelagoSession_TenWumpa(&drivers[0]); // still in the hub
	REQUIRE(!ap_net_send_attempts());
	trophy_start();
	track_checks(ap_content_plan_pad(6));
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(!ap_net_location_checked(35011001));
	return_to(N_SANITY_BEACH, 6, 6);
	puts("track");

	level = warp(N_SANITY_BEACH, 3);
	REQUIRE(level == NATIVE_TRACK_CUSTOM_ID_BASE);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	track_checks(ap_content_plan_pad(3));
	return_to(N_SANITY_BEACH, 3, level);
	puts("custom");
	run_cup(9);
	run_boss();
}
