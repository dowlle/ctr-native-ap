// A racer the room adds: locked until its item arrives, then driven, tuned and
// remembered like the retail ones. Its art comes from the library when it is
// there, and from its base racer when it is not.
#include <game/adventure-rules/AdventureBosses.c>

enum { VELO = AP_CUSTOM_RACER_FIRST };

static void velo_seated(bool art)
{
	REQUIRE(ArchipelagoKart_Racer() == VELO && data.characterIDs[0] == NITROS_OXIDE);
	REQUIRE(sdata->advProgress.characterID == NITROS_OXIDE && CustomCharacter_IsSelected(0) == art);
	REQUIRE(ArchipelagoKart_DriverClass(0) == ArchipelagoKart_Class(VELO) && ArchipelagoKart_Class(VELO) == 2);
	if (art) { REQUIRE(!strcmp(sdata->customCharacters[0].modelPaths[0], "velo.ctr")); }
}

static void velo_art(bool installed)
{
	GAME_CHARACTER_METADATA[NITROS_OXIDE].name_Debug = "oxide";
	s_apSkins[0] = (struct NativeCharacterMetadata){
		.identity = "ctr-ap:emperor-velo-xvii", .name = "VELO", .base = "oxide", .active = true, .models = {"velo.ctr"},
	};
	s_apSkins[1] = (struct NativeCharacterMetadata){
		.identity = "velo-gold", .name = "GOLD", .base = "oxide", .skinOf = "ctr-ap:emperor-velo-xvii", .active = true,
	};
	s_apSkinCount = installed ? 2 : 0;
}

static void velo_known(void)
{
	REQUIRE(ArchipelagoKart_RosterCount() == VELO + 1);
	REQUIRE(!strcmp(ArchipelagoKart_RacerName(VELO), "Emperor Velo XVII") && !ArchipelagoKart_RacerName(VELO + 1));
	REQUIRE(ArchipelagoKart_RacerState(VELO + 1) == AP_RACER_INVALID && ArchipelagoKart_EngineRacer(VELO) == NITROS_OXIDE);
}

static void run_racer(char **args, unsigned long long room)
{
	wait_live();
	velo_known();
	velo_art(true);
	REQUIRE(ArchipelagoKart_Racer() == CRASH_BANDICOOT && ArchipelagoKart_RacerState(VELO) == AP_RACER_LOCKED);
	REQUIRE(ArchipelagoKart_Check(VELO) == AP_KART_BAD_RACER && ArchipelagoKart_LookCount(VELO) == 1);
	int hub = GEM_STONE_VALLEY, pad = 0;
	struct APHubRow row;
	for (; pad < 18 && (!ap_content_plan_pad(pad)->occupied || ap_content_plan_pad(pad)->racer_lock != VELO); ++pad) {}
	REQUIRE(pad < 18);
	for (; hub <= CITADEL_CITY && !APHub_Row(hub - GEM_STONE_VALLEY, pad, 0, &row); ++hub) {}
	REQUIRE(hub <= CITADEL_CITY);
	bool ready = true;
	const char *line = APHub_PadRacer(pad, &ready);
	REQUIRE(line && !ready && !strcmp(line, "REQUIRES EMPEROR VELO XVII"));
	puts("locked");

	for (int i = 0; i < 2500 && ArchipelagoKart_RacerState(VELO) != AP_RACER_AVAILABLE; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(ArchipelagoKart_RacerState(VELO) == AP_RACER_AVAILABLE && ArchipelagoKart_RacerState(NITROS_OXIDE) == AP_RACER_LOCKED);
	REQUIRE(ArchipelagoKart_LookCount(VELO) == 2);

	// The pad lends him first, while the player still drives Crash.
	line = APHub_PadRacer(pad, &ready);
	REQUIRE(ready && !strcmp(line, "YOU RACE AS EMPEROR VELO XVII"));
	const int level = warp(hub, pad);
	REQUIRE(level == ap_content_plan_pad(pad)->retail_id);
	REQUIRE(ArchipelagoKart_Racer() == VELO && data.characterIDs[0] == NITROS_OXIDE && CustomCharacter_IsSelected(0));
	REQUIRE(sdata->advProgress.characterID == CRASH_BANDICOOT);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	lights();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)ap_content_plan_pad(pad)->trophy_location);
	MainRaceTrack_RequestLoad(hub);
	REQUIRE(ArchipelagoKart_Racer() == CRASH_BANDICOOT && data.characterIDs[0] == CRASH_BANDICOOT && !CustomCharacter_IsSelected(0));
	return_to(hub, pad, level);
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->queueReady = 1;

	// Chosen in the menu, with his own class, Boost and ranks.
	REQUIRE(APHub_Select(VELO));
	pad_world_reset(N_SANITY_BEACH, 0);
	velo_seated(true);
	REQUIRE(ArchipelagoKart_Boost(0) == 1 && ArchipelagoKart_Stat(0, 0) == 2);
	REQUIRE(ArchipelagoKart_Stat(1, 0) == 1 && ArchipelagoKart_Stat(2, 0) == 0);
	REQUIRE(ArchipelagoKart_Stat(0, -1) == 1);
	sdata->queueReady = 1;
	REQUIRE(ArchipelagoKart_ApplyLook(VELO, 1) == AP_KART_RELOAD && !strcmp(sdata->customCharacterAdventure.identity[0], "velo-gold"));
	REQUIRE(ArchipelagoKart_ApplyLook(VELO, 0) == AP_KART_RELOAD);
	velo_seated(true);

	// Without his files the room plays on with his base's look.
	velo_art(false);
	REQUIRE(ArchipelagoKart_Apply(VELO) == AP_KART_RELOAD || ArchipelagoKart_Apply(VELO) == AP_KART_UNCHANGED);
	ArchipelagoKart_Seat();
	velo_seated(false);
	for (int i = 0; i < 100; ++i) { poll(); }
	puts("driven");

	ArchipelagoSession_Close();
	velo_art(true);
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_live();
	velo_known();
	REQUIRE(ArchipelagoKart_ResumeRacer(-1) == CRASH_BANDICOOT); // a profile that knows nothing
	for (int i = 0; i < 2500 && ArchipelagoKart_PendingRacer() != VELO; ++i) { poll(); }
	REQUIRE(ArchipelagoKart_PendingRacer() == VELO);
	REQUIRE(ArchipelagoKart_ResumeRacer(VELO) == VELO && ArchipelagoKart_PendingRacer() < 0);
	ArchipelagoKart_Seat();
	REQUIRE(ArchipelagoKart_Racer() == VELO && data.characterIDs[0] == NITROS_OXIDE && CustomCharacter_IsSelected(0));
	for (int i = 0; i < 2500 && ArchipelagoKart_Stat(0, 0) != 1; ++i) { poll(); }
	REQUIRE(ArchipelagoKart_Stat(0, 0) == 1 && ArchipelagoKart_Stat(1, 0) == 1);
	puts("resumed");
}

static void run_racer_starter(void)
{
	wait_live();
	velo_known();
	velo_art(true);
	REQUIRE(ArchipelagoKart_RacerState(VELO) == AP_RACER_AVAILABLE && ArchipelagoKart_RacerState(CRASH_BANDICOOT) == AP_RACER_LOCKED);
	REQUIRE(ArchipelagoKart_ResumeRacer(-1) == VELO);
	ArchipelagoKart_Seat();
	REQUIRE(ArchipelagoKart_Racer() == VELO && data.characterIDs[0] == NITROS_OXIDE && CustomCharacter_IsSelected(0));
	REQUIRE(ArchipelagoKart_Boost(0) == 0 && ArchipelagoKart_Stat(0, 0) == 0);
	puts("started");
}

// One racer from the bundled list with a changed class, one only this room knows.
static void run_racer_two(void)
{
	wait_live();
	velo_art(true);
	const int own = VELO + 1;
	REQUIRE(ArchipelagoKart_RosterCount() == VELO + 2 && ArchipelagoKart_Class(VELO) == 3);
	REQUIRE(!strcmp(ArchipelagoKart_RacerName(own), "Test Racer") && ArchipelagoKart_EngineRacer(own) == TINY_TIGER);
	REQUIRE(ap_content_plan_pad(100)->racer_lock == VELO && ap_content_plan_pad(12)->racer_lock == own);
	bool ready = true;
	REQUIRE(!strcmp(APHub_PadRacer(12, &ready), "REQUIRES TEST RACER") && !ready);
	puts("locked");
	for (int i = 0; i < 2500 && ArchipelagoKart_RacerState(own) != AP_RACER_AVAILABLE; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(ArchipelagoKart_RacerState(own) == AP_RACER_AVAILABLE && ArchipelagoKart_RacerState(VELO) == AP_RACER_LOCKED);
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->queueReady = 1;
	REQUIRE(APHub_Select(own));
	REQUIRE(data.characterIDs[0] == TINY_TIGER && !CustomCharacter_IsSelected(0)); // nobody installed him
	REQUIRE(ArchipelagoKart_DriverClass(0) == ArchipelagoKart_Class(own) && ArchipelagoKart_Boost(0) == 1);
	puts("driven");
}

// One Trophy Race on a normal pad. `meet` looks at the grid at the lights.
static int s_karts;
static bool race_pad(int pad, void (*meet)(void))
{
	const ctr_content_pad *plan = ap_content_plan_pad(pad);
	struct APHubRow row;
	int hub = GEM_STONE_VALLEY;
	if (!plan->occupied || plan->cup || plan->crystal || plan->racer_lock >= 0 || ap_net_location_checked(plan->trophy_location)) { return false; }
	for (; hub <= CITADEL_CITY && !APHub_Row(hub - GEM_STONE_VALLEY, pad, 0, &row); ++hub) {}
	if (hub > CITADEL_CITY || !row.launch || row.mode != AP_CONTENT_MODE_TROPHY) { return false; }
	pad_world_reset(hub, 0);
	sdata->queueReady = 1;
	const int level = warp(hub, pad);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	s_karts = load_hosted_grid();
	if (plan->karts) { REQUIRE(s_karts >= 8 && s_karts <= plan->karts); }
	else { REQUIRE(s_karts == 8 || (!s_karts && !ap_seedcfg_hit_encounters())); }
	lights();
	if (meet) { meet(); }
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for((int)plan->trophy_location);
	return_to(hub, pad, level);
	return true;
}

static unsigned s_met;

static void meet_velo(void)
{
	REQUIRE(ArchipelagoKart_Racer() == VELO && data.characterIDs[0] == NITROS_OXIDE);
	for (int i = 1; i < 8; ++i)
	{
		REQUIRE(data.characterIDs[i] != NITROS_OXIDE && !CustomCharacter_IsSelected(i));
		s_met |= 1u << data.characterIDs[i];
	}
	const int rival = data.characterIDs[1];
	if (!ap_net_location_checked(35025000 + rival))
	{
		REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0));
		wait_for(35025000 + rival);
	}
}

// Velo sits in his base's seat, so no field he drives in can hold N. Oxide.
static void run_racer_hit(void)
{
	wait_live();
	velo_known();
	velo_art(true);
	REQUIRE(ArchipelagoKart_ResumeRacer(VELO) == VELO);
	ArchipelagoKart_Seat();
	puts("ready");
	for (int i = 0; i < 2500 && ArchipelagoKart_RacerState(PENTA_PENGUIN) != AP_RACER_AVAILABLE; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	int raced = 0;
	for (int pad = 0; pad < 16; ++pad) { raced += race_pad(pad, meet_velo); }
	REQUIRE(raced >= 4 && s_met && !ap_net_location_checked(35025000 + NITROS_OXIDE));
	printf("hit %d %d\n", raced, __builtin_popcount(s_met));
}

// The room's own racers as opponents: a playable one once he is unlocked, the
// others with their Rival item, each with a Hit check of his own.
static int rival_seat(int slot)
{
	// Nobody installed the third. He has his base's seat until he is hit.
	const bool third = ctr_cfg.custom_rival_count == 2 && ArchipelagoKart_RivalJoined(VELO + 1) &&
	                   !CustomCharacter_IsSelected(slot) && !ap_net_location_checked(ctr_cfg.custom_racer_item[1]);
	return third && data.characterIDs[slot] == NITROS_OXIDE ? VELO + 1 : seat_racer(slot);
}

static void meet_nobody(void)
{
	for (int i = 1; i < 8; ++i) { REQUIRE(rival_seat(i) < VELO); }
}

static void meet_rivals(void)
{
	unsigned bases = 1u << data.characterIDs[0];
	for (int i = 1; i < 8; ++i)
	{
		const int racer = rival_seat(i);
		REQUIRE(!(bases & 1u << data.characterIDs[i]));
		bases |= 1u << data.characterIDs[i];
		if (racer < VELO) { continue; }
		s_met |= 1u << (racer - VELO);
		const long check = ctr_cfg.custom_racer_item[racer - VELO];
		if (!ap_seedcfg_hit_encounters() || ap_net_location_checked(check)) { continue; }
		REQUIRE(ArchipelagoSession_Hit(&drivers[i], 2, &drivers[0], 0));
		wait_for((int)check);
	}
}

static void tiger_art(void)
{
	velo_art(true);
	s_apSkins[2] = (struct NativeCharacterMetadata){
		.identity = "test:tiger-rival", .name = "INSTALLED NAME", .base = "tiny", .active = true, .models = {"tiger.ctr"},
	};
	s_apSkinCount = 3;
	GAME_CHARACTER_METADATA[TINY_TIGER].name_Debug = "tiny";
}

static void run_racer_rivals(bool hit)
{
	wait_live();
	tiger_art();
	const int rivals = hit ? 2 : 1, last = VELO + ctr_cfg.custom_racer_count + rivals - 1;
	REQUIRE(ctr_cfg.custom_racer_count == hit && ctr_cfg.custom_rival_count == rivals);
	REQUIRE(ArchipelagoKart_RosterCount() == VELO + hit && ArchipelagoKart_RacerState(last) == AP_RACER_INVALID);
	for (int racer = VELO; racer <= last; ++racer) { REQUIRE(!ArchipelagoKart_RivalJoined(racer)); }
	REQUIRE(!ArchipelagoKart_RivalJoined(last + 1));
	int pad = 0;
	if (hit)
	{
		puts("keys");
		for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
		for (int i = 0; i < 50; ++i) { poll(); }
		while (pad < 16 && !race_pad(pad, meet_nobody)) { ++pad; }
		REQUIRE(pad < 16);
	}
	puts("ready");
	for (int i = 0; i < 2500 && !ArchipelagoKart_RivalJoined(last); ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(ArchipelagoKart_RacerState(last) == AP_RACER_INVALID);
	int raced = 0;
	for (pad = 0; pad < 16; ++pad) { raced += race_pad(pad, meet_rivals); }
	REQUIRE(raced >= 3 && s_met == (hit ? 7u : 1u));
	for (int i = 0; i < 3 && hit; ++i) { REQUIRE(ap_net_location_checked(ctr_cfg.custom_racer_item[i])); }
	printf("rivals %d\n", __builtin_popcount(s_met));
}

// Velo and Test Tiger as garage bosses: in a single race or a boss cup, and
// among the attackers of the Purple Gem Cup. Until beaten they stay there.
static void meet_all(void)
{
	for (int i = 1; i < 8; ++i)
	{
		const int racer = seat_racer(i);
		const long check = racer < VELO ? 35025000 + racer : ctr_cfg.custom_racer_item[racer - VELO];
		if (racer >= VELO) { s_met |= 1u << (racer - VELO); }
		if (ap_net_location_checked(check)) { continue; }
		// This harness has fewer karts than the grid, so one takes each seat in turn.
		game.drivers[i] = &drivers[1];
		drivers[1].driverID = i;
		REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0));
		wait_for((int)check);
	}
	game.drivers[1] = &drivers[1];
	drivers[1].driverID = 1;
}

static void boss_named(int garage, int racer)
{
	struct AdventureGarageView view;
	AdventureSession_Garage(N_SANITY_BEACH + garage, &view);
	REQUIRE(view.available && view.boss.character == ArchipelagoKart_EngineRacer(racer));
	REQUIRE(!strcmp(view.boss.custom, ArchipelagoKart_Custom(racer)->id));
	REQUIRE(!strcmp(AdventureBosses_Name(&view.boss), ArchipelagoKart_RacerName(racer)));
}

// The garage seats him with his own model, and he pays his own check there.
static void boss_hit(int garage, int racer)
{
	AdventureBosses_Field(garage, 1);
	REQUIRE(seat_racer(1) == racer && load_hosted_grid() == 0 && seat_racer(1) == racer);
	drivers[1].driverID = 1;
	lights();
	const long check = ctr_cfg.custom_racer_item[racer - VELO];
	if (ap_net_location_checked(check)) { return; }
	REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0));
	wait_for((int)check);
}

static void run_racer_boss(bool cup)
{
	enum { TIGER = VELO + 1 };
	wait_live();
	tiger_art();
	const int own[2] = {2, cup ? 1 : 3}; // the garages of Velo and Test Tiger
	REQUIRE(ap_content_plan_bosses()->opponent[own[0]] == VELO && ap_content_plan_bosses()->opponent[own[1]] == TIGER);
	puts("ready");
	for (int i = 0; i < 2500 && !(ArchipelagoKart_RivalJoined(VELO) && ArchipelagoKart_RivalJoined(TIGER)); ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(!strcmp(ArchipelagoKart_RacerName(TIGER), "Test Tiger") && ArchipelagoKart_RacerState(TIGER) == AP_RACER_INVALID);
	int pad = 0, raced = 0;
	while (pad < 16 && !race_pad(pad, meet_nobody)) { ++pad; }
	REQUIRE(pad < 16);
	puts("waiting");
	if (cup)
	{
		data.cupPointsPerPosition[0] = 9;
		data.cupPointsPerPosition[1] = 6;
		data.cupPointsPerPosition[2] = 3;
		data.cupPointsPerPosition[3] = 1;
		REQUIRE(kits_cup() & 6); // a leg of a custom racer
	}
	for (int i = 0; i < 2; ++i)
	{
		const int garage = own[i], racer = VELO + i;
		if (cup && i)
		{
			int level = bosscup_enter(garage);
			boss_named(garage, racer);
			REQUIRE(!strcmp(APHub_GarageTitle(), "Test Tiger's Boss Cup"));
			for (int leg = 0; leg < 4; ++leg)
			{
				bosscup_start(garage, level, leg);
				boss_hit(garage, racer);
				level = bosscup_finish(true);
			}
		}
		else
		{
			const int level = boss_enter(garage);
			boss_named(garage, racer);
			StartRace(ADVENTURE_BOSS, 1);
			game.bossID = garage;
			kits_track(level);
			game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
			sdata->Loading.stage = LOAD_IDLE;
			boss_hit(garage, racer);
			Cross(0);
			PlayLevel_EndRace(&game, false);
		}
		wait_for(35011100 + garage);
	}
	puts("beaten");
	for (pad = 0; pad < 16; ++pad) { raced += race_pad(pad, meet_all); }
	REQUIRE(raced >= 3 && s_met == 3);
	puts("joined-in");
}
