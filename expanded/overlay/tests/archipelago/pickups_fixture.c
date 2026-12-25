// Every weapon crate, Wumpa crate and loose fruit check of a race on Roo's
// Tubes, a custom track and the Purple Gem Cup. The level
// lists have the room's own counts; the handler compares the server's list.
#include <ap_content_plan.h>
#include "../../game/adventure-rules/ArchipelagoSanity.h"

static struct Instance placedPickups[128];

static int pickups_drive(const ctr_content_sanity *row, struct Driver *driver)
{
	int index = 0, open = 0;
	for (int f = 0; f < 3; f++)
	{
		for (int i = 0; i < row->counts[f]; i++, index++)
		{
			const long code = (long)row->locations[f][i];
			const bool tinted = ArchipelagoSanity_Tint(&placedPickups[index]) != 0;
			REQUIRE(tinted == (code > 0 && !ap_net_location_checked(code)));
			open += tinted;
			REQUIRE(AP_SanityPickup(&placedPickups[index], driver) == !(tinted && f == 2 && driver->driverID));
		}
	}
	return open;
}

static void pickups_place(const ctr_content_sanity *row)
{
	static struct Model models[3] = {{.id = PU_RANDOM_CRATE}, {.id = PU_FRUIT_CRATE}, {.id = PU_WUMPA_FRUIT}};
	static struct InstDef defs[128];
	int count = 0;
	REQUIRE(row);
	for (int f = 0; f < 3; f++)
	{
		for (int i = 0; i < row->counts[f]; i++, count++)
		{
			REQUIRE(count < len(defs));
			placedPickups[count] = (struct Instance){.model = &models[f]};
			defs[count] = (struct InstDef){.model = &models[f], .ptrInstance = &placedPickups[count]};
		}
	}
	AP_SanityLevelInstances(defs, count);
	AP_SanityTick(GAME_TRACKER);
}

static void pickups_row(const ctr_content_sanity *row, bool open)
{
	struct GameTracker *g = GAME_TRACKER;
	pickups_place(row);
	const int before = ap_net_send_attempts();
	g->drivers[RIVAL]->actionsFlagSet |= ACTION_BOT;
	const int left = pickups_drive(row, g->drivers[RIVAL]);
	REQUIRE(ap_net_send_attempts() == before && (left > 0) == open);
	pickups_drive(row, g->drivers[0]);
	REQUIRE(ap_net_send_attempts() == before + left);
	pickups_drive(row, g->drivers[0]);
	REQUIRE(ap_net_send_attempts() == before + left);
	for (int f = 0; f < 3; f++)
	{
		for (int i = 0; i < row->counts[f]; i++) { if (row->locations[f][i] > 0) { wait_for(row->locations[f][i]); } }
	}
	AP_SanityTick(g);
	REQUIRE(!pickups_drive(row, g->drivers[0]));
}

static void pickups_race(const char *track, bool open) { pickups_row(ap_content_plan_sanity(track), open); }

static void run_pickups(void)
{
	wait_live();
	struct APHubRow row;
	int level = warp(N_SANITY_BEACH, 6);
	REQUIRE(level == 6);
	trophy_start();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);
	// The Trophy is won, but the race still has its pickups: the menu starts on it.
	const int selector = APHub_Selector(false);
	while (APHub_Selector(false) != AP_RS_SELECTOR_PRODUCTIVE) { APHub_Selector(true); }
	REQUIRE(APHub_AtPad(N_SANITY_BEACH - GEM_STONE_VALLEY, 6, 0, &row) && row.mode == AP_CONTENT_MODE_TROPHY && row.choose && !row.preferred);
	while (APHub_Selector(false) != selector) { APHub_Selector(true); }
	level = warp(N_SANITY_BEACH, 6);
	REQUIRE(level == 6);
	trophy_start();
	pickups_race(ap_content_plan_pad(6)->track_id, true);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);
	puts("track");

	level = warp(N_SANITY_BEACH, 3);
	REQUIRE(level == NATIVE_TRACK_CUSTOM_ID_BASE);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	pickups_race(ap_content_plan_pad(3)->track_id, true);
	return_to(N_SANITY_BEACH, 3, level);
	puts("custom");
	run_cup(10);
	run_boss();
}
