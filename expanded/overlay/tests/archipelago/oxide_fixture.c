// N. Oxide's garage in a default room: what it still asks for, his first race, the
// Final Challenge on Cortex Vortex and the win that plays the ending.
#include "../../game/adventure-rules/ArchipelagoBossKit.h"

static void oxide_goal_row(int row, const char *title, const char *expected)
{
	char label[64], value[64];
	REQUIRE(APHub_Summary(0, row, label, sizeof(label), value, sizeof(value)) == 11);
	if (!strstr(label, title) || strcmp(value, expected)) { fprintf(stderr, "Goal got %s = %s, expected %s = %s\n", label, value, title, expected); }
	REQUIRE(strstr(label, title) && !strcmp(value, expected));
}

static struct AdventureGarageView oxide_garage(void)
{
	struct AdventureGarageView garage;
	pad_world_reset(GEM_STONE_VALLEY, 0);
	sdata->queueReady = 1;
	AdventureSession_ArriveGarage(GEM_STONE_VALLEY);
	AdventureSession_Garage(GEM_STONE_VALLEY, &garage);
	REQUIRE(garage.available && AdventureSession_FinaleOffered() == garage.final);
	return garage;
}

static void oxide_closed(bool final, const char *activity, const char *missing)
{
	for (int i = 0; i < 2500 && !ap_net_boss_won_known(); ++i) { poll(); }
	struct AdventureGarageView garage = oxide_garage();
	REQUIRE(!garage.enterable && garage.final == final);
	struct APHubRow row;
	REQUIRE(APHub_Row(0, AP_HUB_GARAGE, 0, &row) && !row.launch && !strcmp(row.activity, activity));
	if (!strstr(row.reason, missing)) { fprintf(stderr, "reason: %s\n", row.reason); }
	REQUIRE(strstr(row.reason, missing));
	REQUIRE(APHub_OxideLocked() && strstr(APHub_OxideLocked(), missing));
	REQUIRE(!APHub_Launch(0, AP_HUB_GARAGE, 0));
}

static int oxide_enter(bool final)
{
	struct AdventureGarageView garage;
	for (int i = 0; i < 2500; ++i)
	{
		poll();
		garage = oxide_garage();
		if (garage.enterable) { break; }
	}
	REQUIRE(garage.enterable && garage.final == final && garage.boss.weapons == ADV_BOSS_NITROS_OXIDE);
	oxide_goal_row(4, "KEYS 4/4", final ? "WON" : "OPEN");
	oxide_goal_row(5, "OXIDE FINAL", ap_net_final_won() ? "WON" : final ? "OPEN" : "LOCKED");
	REQUIRE(garage.boss.character == ap_content_plan_bosses()->final_opponent && !APHub_OxideLocked());
	pick_event(0, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(GEM_STONE_VALLEY));
	REQUIRE(AdventureSession_FinaleOffered() == final);
	REQUIRE(AdventureSession_EnterGarage(GEM_STONE_VALLEY) == garage.level);
	return garage.level;
}

static bool s_fiveRivals;
static void oxide_race(bool final, int level, bool win, bool ending)
{
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = level;
	game.bossID = final ? ADV_BOSS_ID_OXIDE_FINAL : ADV_BOSS_ID_OXIDE;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == 3);
	const int *rivals = ctr_cfg.oxide_final_venue.chaos_lineup;
	REQUIRE(load_hosted_grid() == (final && s_fiveRivals ? 6 : 0) && APBossKit_FiveRivals() == (final && s_fiveRivals));
	for (int i = 0; APBossKit_FiveRivals() && i < 5; ++i)
	{
		REQUIRE(data.characterIDs[i + 1] == rivals[i] || rivals[i] == data.characterIDs[0]);
		REQUIRE(data.characterIDs[i + 1] != data.characterIDs[0]);
	}
	if (!win) { Cross(RIVAL); }
	Cross(0);
	PlayLevel_EndRace(&game, false);
	if (!win) { return; }
	// The end screen in 222.c asks this once to choose between the ending and the hub.
	REQUIRE(ArchipelagoSession_TakeOxideEnding() == ending && !ArchipelagoSession_TakeOxideEnding());
	wait_for(final ? 35011105 : 35011104);
	for (int i = 0; i < 50; ++i) { poll(); }
	char status[64], bank[64];
	ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
	// A goal met in an earlier session stays met.
	REQUIRE(!!strstr(status, "GOAL MET") == (ending || ap_content_plan_bosses()->oxide_goal == 1));
}

static void run_oxide(bool finalGoal, char **args, unsigned long long room)
{
	oxide_closed(false, "OXIDE'S CHALLENGE", "KEYS 0/4");
	oxide_goal_row(4, "KEYS 0/4", "LOCKED");
	oxide_goal_row(5, "OXIDE FINAL", "LOCKED");
	oxide_goal_row(6, "SAPPHIRE", "0/18");
	puts("locked");
	int level = oxide_enter(false);
	REQUIRE(level == OXIDE_STATION);
	const int sent = ap_net_send_attempts();
	oxide_race(false, level, false, false);
	REQUIRE(ap_net_send_attempts() == sent && !ap_net_location_checked(35011104));
	oxide_race(false, level, true, !finalGoal);
	puts("first");

	// The server remembers the first win. A fresh connection goes on to the Final Challenge.
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_for(35011104);
	s_fiveRivals = ap_content_plan_bosses()->final_chaos;
	oxide_closed(true, s_fiveRivals ? "FINAL CHALLENGE, 5 RIVALS" : "FINAL CHALLENGE", "SAPPHIRE 0/18");
	REQUIRE(!s_fiveRivals || strstr(APHub_GarageLine(false), "5 RIVALS   "));
	puts("final-locked");
	level = oxide_enter(true);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
	REQUIRE(track && strstr(track->levPath, "Cortex Vortex"));
	struct LoadQueueSlot lev = {.type_UNUSED = LT_NATIVE_TRACK_LEV, .subfileIndex = level};
	struct LoadQueueSlot vrm = {.type_UNUSED = LT_NATIVE_TRACK_VRM, .subfileIndex = level};
	REQUIRE(LOAD_NativeTrackFile(&vrm) && LOAD_NativeTrackFile(&lev) && uploads == 1 && relocations == 1);
	oxide_race(true, level, true, finalGoal);
	REQUIRE(ap_net_final_won());
	oxide_goal_row(5, "OXIDE FINAL", "WON");
	REQUIRE(oxide_garage().complete);
	// A fresh client recovers both AP status and the separate personal win.
	// In particular, the previous race ending must not play again.
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_for(35011105);
	for (int i = 0; i < 2500 && (ap_net_slot_goal() != 1 || !ap_net_final_won() || !APHub_Live()); ++i) { poll(); }
	REQUIRE(ap_net_slot_goal() == 1 && ap_net_final_won() && !ArchipelagoSession_TakeOxideEnding());
	oxide_goal_row(0, "ROOM GOAL", "MET");
	oxide_goal_row(5, "OXIDE FINAL", "WON");
	// A rematch pays nothing and never repeats the ending.
	level = oxide_enter(true);
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = level;
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	game.numLaps = 3;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(!ArchipelagoSession_TakeOxideEnding());
	puts("final");
}
