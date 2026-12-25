#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <ap_net.h>
#include <ap_content_plan.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include "portal_fixture.c"
#include "finish_fixture.c"

void AP_LogLine(const char *msg)
{
	fputs(msg, stderr);
}

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAILED %d: %s (%s)\n", __LINE__, #x, ap_net_last_error()); return 1; } } while (0)

enum { HUB = 27, PAD = 4, WIN = 35011005 };

static void frame(void)
{
	ArchipelagoSession_Frame();
	struct timespec delay = {0, 2000000};
	nanosleep(&delay, NULL);
}

int main(int argc, char **argv)
{
	REQUIRE(argc == 4);
	setvbuf(stdout, NULL, _IOLBF, 0);
	pad_world_init();
	pad_world_reset(HUB, 0);
	pad_retail();
	int original = pad_randomized(932, PAD);
	REQUIRE(!AdventureSession_HasPadHost());
	REQUIRE(!ArchipelagoSession_Connect("ap-phase-one", argv[1], "AppieCTR", "", argv[2]));
	if (!strcmp(argv[3], "room changed")) { ArchipelagoSession_ExpectRoom(1); }
	REQUIRE(ArchipelagoSession_Connect("second", argv[1], "AppieCTR2", "", argv[2]) != 0);
	pad_unlock_all(1);
	struct AdventureProgress local = *AdventureSession_Progress();
	int losses = AdventureSession_RaceLosses(TIGER_TEMPLE);
	REQUIRE(!AdventureSession_GrantBoss(0));
	pad_grant_trophies(4);
	AdventureSession_OpenDoor(0);
	AdventureSession_RecordRace(TIGER_TEMPLE, false);
	REQUIRE(!memcmp(&local, AdventureSession_Progress(), sizeof(local)));
	REQUIRE(AdventureSession_RaceLosses(TIGER_TEMPLE) == losses);
	struct Thread *portal = pad_birth(PAD, 0, 0);
	REQUIRE(portal && pad_tick(portal, 70) == -1 && !pad_driver_warping());
	for (int i = 0; i < 2500 && !ap_net_is_connected() && ap_net_status() != AP_NET_STATUS_ERROR; ++i)
	{
		frame();
	}
	int offlineWin = !strcmp(argv[3], "offlinewin");
	int duringRace = !strcmp(argv[3], "midrace");
	int quit = !strcmp(argv[3], "quitwarp");
	if (!strcmp(argv[3], "gates"))
	{
		static const int needed[ADV_RULES_DOOR_COUNT] = {
			[ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY] = 1, [ADV_DOOR_GEMSTONE_VALLEY_TO_CUPS] = 2,
			[ADV_DOOR_BEACH_TO_GLACIER_PARK] = 2, [ADV_DOOR_LOST_RUINS_TO_GLACIER_PARK] = 2,
			[ADV_DOOR_GLACIER_PARK_TO_CITADEL_CITY] = 3,
		};
		for (int keys = 0; keys <= 3; keys++)
		{
			struct AdventureUnlockProgress rows[ADV_RULES_MAX_CLAUSES];
			for (int i = 0; i < 1500; ++i)
			{
				frame();
				if (ap_net_doors_ready() && AdventureSession_DoorUnlockProgress(0, rows) && rows[0].owned == keys) { break; }
			}
			REQUIRE(ap_net_doors_ready());
			struct APHubRow inspect;
			REQUIRE(!APHub_LaunchesEnabled() && APHub_Row(1, 3, 0, &inspect) && inspect.total > 0);
			REQUIRE(strstr(inspect.reason, "INSPECT ONLY") && !APHub_Launch(1, 3, 0) && !APHub_Pending());
			for (int door = 0; door < ADV_RULES_DOOR_COUNT; ++door)
			{
				REQUIRE(AdventureSession_Totals().keys == keys);
				REQUIRE(AdventureSession_ShownDoorRequirements(door, rows) == 1);
				REQUIRE(rows[0].counter == ADV_COUNTER_KEYS && rows[0].owned == keys && rows[0].needed == needed[door]);
				REQUIRE(AdventureSession_DoorRequirementMet(door) == (keys >= needed[door]));
				if (door == ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY && keys == 1) { REQUIRE(AdventureSession_DoorOpen(door)); }
				if (door == ADV_DOOR_LOST_RUINS_TO_GLACIER_PARK && keys == 2) { REQUIRE(AdventureSession_DoorOpen(door)); }
				AdventureSession_OpenDoor(door);
				REQUIRE(AdventureSession_DoorOpen(door) == (keys >= needed[door]));
			}
			REQUIRE(!memcmp(&local, AdventureSession_Progress(), sizeof(local)));
			printf("keys%d\n", keys);
		}
		for (int i = 0; i < 100; ++i) { frame(); }
		REQUIRE(!ap_net_send_attempts());
	}
	else if (strcmp(argv[3], "accept") != 0 && strcmp(argv[3], "changed") != 0 && !offlineWin && !duringRace && !quit)
	{
		REQUIRE(!ap_net_is_connected() && !ap_content_plan_active() && ap_net_status() == AP_NET_STATUS_ERROR);
		REQUIRE(!strcmp(argv[3], "invalid") || strstr(ap_net_last_error(), argv[3]));
		if (!strcmp(argv[3], "room changed")) { REQUIRE(ArchipelagoSession_OtherRoom() > 1); }
		REQUIRE(pad_tick(portal, 70) == -1 && !pad_driver_warping() && !ap_net_send_attempts());
		puts("refused");
	}
	else
	{
		REQUIRE(ap_net_is_connected() && ap_content_plan_active() && ap_content_plan_room_identity());
		unsigned long long expected = ArchipelagoSession_Room();
		REQUIRE(expected == ap_content_plan_room_identity() && ArchipelagoSession_Racer() >= 0);
		struct AdventurePadView view;
		for (int i = 0; i < 1000; ++i)
		{
			frame();
			AdventureSession_PadView(HUB, PAD, &view);
			if (view.requirementCount == 2 && view.requirements[1].owned == 4)
			{
				break;
			}
		}
		REQUIRE(view.hosted && !view.enterable && view.requirementCount == 2 && view.requirements[1].owned == 4);
		struct AdventureUnlockProgress garage[ADV_RULES_MAX_CLAUSES];
		REQUIRE(!AdventureSession_ShownBossRequirements(GEM_STONE_VALLEY, garage));
		for (int g = 0; g < 4; g++)
		{
			REQUIRE(AdventureSession_ShownBossRequirements(N_SANITY_BEACH + g, garage) == 1);
			REQUIRE(garage[0].counter == ADV_COUNTER_TROPHIES && garage[0].needed == 4 * (g + 1) && garage[0].owned == 4);
		}
		REQUIRE(!view.requirements[0].owned && pad_tick(portal, 70) == -1 && !pad_driver_warping());
		// Four trophies open the first garage. Its race is committed, misreported and left.
		struct AdventureGarageView bossRace;
		for (int g = 3; g >= 0; g--)
		{
			AdventureSession_Garage(N_SANITY_BEACH + g, &bossRace);
			REQUIRE(bossRace.available && bossRace.enterable == (g == 0) && !bossRace.complete);
			REQUIRE(bossRace.boss.weapons == ADV_BOSS_RIPPER_ROO + g);
		}
		REQUIRE(!AdventureSession_BeginGarage(N_SANITY_BEACH + 1) && AdventureSession_BeginGarage(N_SANITY_BEACH));
		REQUIRE(AdventureSession_EnterGarage(N_SANITY_BEACH) == bossRace.level);
		REQUIRE(AdventureSession_HostedBossWin(1, bossRace.level) && AdventureSession_HostedBossWin(0, OXIDE_STATION));
		REQUIRE(AdventureSession_HostedTrophyWin(bossRace.level) && !ap_net_send_attempts());
		AdventureSession_ArriveGarage(N_SANITY_BEACH);
		REQUIRE(AdventureSession_HostedBossWin(0, bossRace.level) && !ap_net_send_attempts());
		puts("locked");
		for (int i = 0; i < 1000 && !view.enterable; ++i)
		{
			frame();
			AdventureSession_PadView(HUB, PAD, &view);
		}
		REQUIRE(view.enterable && view.requirements[0].owned == 1 && view.destination == TIGER_TEMPLE);
		REQUIRE(!AdventureSession_BeginHostedPad(HUB + 1, PAD));
		if (quit)
		{
			REQUIRE(pad_tick(portal, 10) == -1 && pad_driver_warping());
			ArchipelagoSession_Close();
			REQUIRE(!AdventureSession_HasPadHost() && pad_session_destination(PAD) == original);
			REQUIRE(!ap_content_plan_present() && !ap_net_send_attempts());
			puts("quit");
			pad_world_reset(HUB, 0);
			REQUIRE(!ArchipelagoSession_Connect("ap-phase-one", argv[1], "AppieCTR", "", argv[2]));
			ArchipelagoSession_ExpectRoom(expected);
			portal = pad_birth(PAD, 0, 0);
			REQUIRE(portal);
			for (int i = 0; i < 2500; ++i)
			{
				frame();
				AdventureSession_PadView(HUB, PAD, &view);
				if (view.enterable)
				{
					break;
				}
			}
			REQUIRE(view.hosted && view.enterable && view.destination == TIGER_TEMPLE);
		}
		REQUIRE(pad_tick(portal, 60) == -1 && pad_driver_warping() && pad_tick(portal, 1) == TIGER_TEMPLE);
		REQUIRE(AdventureSession_HostedTrophyWin(MYSTERY_CAVES) && !ap_net_send_attempts());
		// Follow the committed route through an actual loss and a retry.
		// Race loading and kart movement are simulated. The finish line and
		// end-of-race paths use the production Adventure host and transport.
		StartRace(0, 1);
		Cross(RIVAL);
		Cross(0);
		PlayLevel_EndRace(&game, false);
		REQUIRE(drivers[0].driverRank == 1 && !ap_net_send_attempts());
		StartRace(0, 1);
		REQUIRE(!ap_net_send_attempts());
		if (offlineWin || duringRace)
		{
			puts("racing");
			for (int i = 0; i < 1500 && ap_net_is_connected(); ++i)
			{
				frame();
			}
			REQUIRE(!ap_net_is_connected());
			if (duringRace)
			{
				for (int i = 0; i < 5500 && !ap_net_is_connected(); ++i)
				{
					frame();
				}
				REQUIRE(ap_net_is_connected());
			}
		}
		Cross(0);
		PlayLevel_EndRace(&game, false);
		REQUIRE(drivers[0].driverRank == 0 && ap_net_send_attempts() == 1);
		MainGameEnd_Initialize();
		sdata->gGT = &s_gt;
		REQUIRE(AdventureSession_HostedTrophyWin(TIGER_TEMPLE) && ap_net_send_attempts() == 1);
		if (offlineWin)
		{
			REQUIRE(!ap_net_is_connected());
			puts("queued");
			for (int i = 0; i < 5500 && !ap_net_is_connected(); ++i)
			{
				frame();
			}
			REQUIRE(ap_net_is_connected());
		}
		for (int i = 0; i < 1000 && (!ap_net_location_checked(WIN) || ap_net_checks_in_flight()); ++i)
		{
			frame();
		}
		REQUIRE(ap_net_location_checked(WIN) && !ap_net_checks_in_flight());
		pad_world_reset(HUB, 0);
		REQUIRE(pad_birth(PAD, 0, 1) && pad_spawn_after(TIGER_TEMPLE) == PAD);
		puts("awarded");
		for (int i = 0; i < 1500 && ap_net_is_connected(); ++i)
		{
			frame();
		}
		REQUIRE(!ap_net_is_connected());
		AdventureSession_PadView(HUB, PAD, &view);
		REQUIRE(view.hosted && !view.enterable);
		puts("offline");
		char status[48], bank[64];
		ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
		REQUIRE(strstr(status, "RECONNECTING") && !*bank);
		for (int i = 0; i < 5500 && !ap_net_is_connected() && ap_net_status() != AP_NET_STATUS_ERROR; ++i)
		{
			frame();
		}
		if (!strcmp(argv[3], "changed"))
		{
			REQUIRE(!ap_net_is_connected() && !ap_content_plan_active() && strstr(ap_net_last_error(), "room changed"));
			puts("changed");
		}
		else
		{
			REQUIRE(ap_net_is_connected() && ap_net_location_checked(WIN));
			for (int i = 0; i < 1000; ++i)
			{
				frame();
				AdventureSession_PadView(HUB, PAD, &view);
				if (view.requirementCount == 2 && view.requirements[0].owned)
				{
					break;
				}
			}
			REQUIRE(view.requirementCount == 2 && view.requirements[0].owned == 1 && view.requirements[1].owned == 5);
			REQUIRE(AdventureSession_HostedTrophyWin(TIGER_TEMPLE) && ap_net_send_attempts() == 1);
			puts("restored");
		}
	}
	ArchipelagoSession_Close();
	REQUIRE(!ap_content_plan_active() && !ap_content_plan_present() && !AdventureSession_HasPadHost());
	REQUIRE(!ap_net_is_connected() && pad_session_destination(PAD) == original);
	REQUIRE(!AdventureSession_HostedTrophyWin(TIGER_TEMPLE));
	pad_retail();
	REQUIRE(pad_session_destination(PAD) == TIGER_TEMPLE);
	puts("clean");
	return 0;
}
