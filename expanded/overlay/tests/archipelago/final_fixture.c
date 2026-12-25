// The Final Challenge with its own field and format: one, two or five rivals, some
// of them a surprise until they stand on the grid, over one race or two.
static struct AdventureGarageView final_garage(bool open)
{
	struct AdventureGarageView garage;
	for (int i = 0; i < 2500; ++i)
	{
		poll();
		garage = oxide_garage();
		if (garage.enterable || (!open && ap_net_boss_won_known())) { break; }
	}
	// Without his Keys the garage still offers the optional first race.
	REQUIRE(garage.enterable == open && garage.final == open);
	return garage;
}

static int final_hidden(void)
{
	const ctr_content_final *final = &ap_content_plan_bosses()->final;
	int hidden = 0;
	for (int i = 0; i < final->rival_count; ++i) { hidden += final->hidden[i] != 0; }
	return hidden;
}

// The door names everybody once they were seen, and only counts them before.
static void final_door(bool seen)
{
	const ctr_content_final *final = &ap_content_plan_bosses()->final;
	const char *line = APHub_GarageLine(true);
	REQUIRE(line && !strncmp(line, "FINAL CHALLENGE: ", 17) && !!strstr(line, ", TWO RACES") == (final->leg_count > 1));
	// This harness has one name for every original racer.
	int named = 0;
	for (int i = 0; i < final->rival_count; ++i)
	{
		const bool shown = seen || !final->hidden[i];
		named += shown && final->rivals[i] < VELO;
		if (final->rivals[i] >= VELO) { REQUIRE(!!strstr(line, ArchipelagoKart_RacerName(final->rivals[i])) == shown); }
	}
	for (const char *next = line; (next = strstr(next, "RACER")); ++next) { --named; }
	REQUIRE(!named);
	char count[24];
	snprintf(count, sizeof(count), "%d SURPRISE", final_hidden());
	REQUIRE(!!strstr(line, "SURPRISE") == (!seen && final_hidden()) && (seen || !final_hidden() || strstr(line, count)));
	const char *title = APHub_GarageTitle();
	REQUIRE(!!title == (final->hidden[0] && AdventureSession_FinaleOffered()));
	if (title) { REQUIRE(seen ? strstr(title, ArchipelagoKart_RacerName(final->rivals[0])) == title : !strcmp(title, "Final Challenge")); }
}

static int final_enter(void)
{
	const struct AdventureGarageView garage = final_garage(true);
	pick_event(0, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(GEM_STONE_VALLEY));
	REQUIRE(AdventureSession_EnterGarage(GEM_STONE_VALLEY) == garage.level);
	return garage.level;
}

static void final_level(int leg, int level)
{
	const ctr_content_venue *venue = &ap_content_plan_bosses()->final.legs[leg];
	if (venue->retail >= 0) { REQUIRE(level == venue->retail); return; }
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
	REQUIRE(track && venue->cortex && strstr(track->levPath, "Cortex Vortex"));
}

// The grid of one race. Nobody who came for this race alone has a Hit check.
static void final_start(int leg, int level)
{
	const ctr_content_bosses *bosses = ap_content_plan_bosses();
	const ctr_content_final *final = &bosses->final;
	static struct Level track;
	final_level(leg, level);
	StartRace(ADVENTURE_BOSS, 1);
	track.cnt_restart_points = 24;
	game.level1 = &track;
	game.levelID = level;
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == 3);
	const bool garage = final->rival_count == 1 && final->rivals[0] == bosses->final_opponent;
	REQUIRE(load_hosted_grid() == (garage ? 0 : 1 + final->rival_count));
	for (int i = 0; i < final->rival_count && !garage; ++i) { REQUIRE(seat_racer(i + 1) == final->rivals[i]); }
	lights();
	APBossKit_Start();
	REQUIRE(APBossKit_Rivals() == (garage ? 0 : final->rival_count));
	const char *title = ArchipelagoSession_FinalTitle("Plain");
	char race[24];
	snprintf(race, sizeof(race), "%d/%d", leg + 1, final->leg_count);
	REQUIRE(!!strstr(title, race) == (final->leg_count > 1));
	if (!leg && !ap_seedcfg_hit_encounters())
	{
		const int sent = ap_net_send_attempts();
		drivers[1].driverID = 1;
		ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0);
		REQUIRE(ap_net_send_attempts() == sent);
	}
	for (int i = 0; ap_seedcfg_hit_encounters() && i < final->rival_count; ++i)
	{
		// This harness has fewer karts than the grid, so one takes each seat in turn.
		const int racer = final->rivals[i], sent = ap_net_send_attempts();
		const bool pays = !final->hidden[i] && !ap_net_location_checked(35025000 + racer);
		game.drivers[i + 1] = &drivers[1];
		drivers[1].driverID = i + 1;
		ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0);
		REQUIRE((ap_net_send_attempts() > sent) == pays);
		if (pays) { wait_for(35025000 + racer); }
	}
	for (int i = 1; i <= final->rival_count; ++i) { game.drivers[i] = i == 1 ? &drivers[1] : NULL; }
	drivers[1].driverID = 1;
}

static void final_finish(bool win)
{
	if (!win) { Cross(RIVAL); }
	Cross(0);
	PlayLevel_EndRace(&game, false);
}

static void run_final(char **args, unsigned long long room)
{
	enum { WON = 35011105 };
	const ctr_content_final *final = &ap_content_plan_bosses()->final;
	wait_live();
	velo_art(true);
	final_garage(false);
	final_door(false);
	for (int i = 0; i < final->rival_count; ++i)
	{
		const int racer = final->rivals[i];
		if (final->hidden[i]) { REQUIRE(ArchipelagoKart_RacerState(racer) != AP_RACER_AVAILABLE); }
	}
	puts("locked");

	final_garage(true);
	final_door(false);
	int level = final_enter();
	const int sent = ap_net_send_attempts();
	final_start(0, level);
	const int hits = ap_net_send_attempts() - sent;
	// Seen once, they stay known, also after a lost race and in a new session.
	for (int i = 0; i < 100; ++i) { poll(); }
	REQUIRE(!!(ap_net_boss_won_bits() & AP_BOSS_WON_FINAL_SEEN) == (final_hidden() > 0));
	final_finish(false);
	REQUIRE(ArchipelagoSession_FinalNext() < 0 && ArchipelagoSession_Restart() && ArchipelagoSession_RestartLevel() < 0);
	MainRaceTrack_RequestLoad(GEM_STONE_VALLEY);
	final_garage(true);
	final_door(true);
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_live();
	velo_art(true);
	final_garage(true);
	final_door(true);
	printf("seen %d\n", hits);

	level = final_enter();
	final_start(0, level);
	if (final->leg_count > 1)
	{
		const int first = level, before = ap_net_send_attempts();
		for (int attempt = 0; attempt < 2; ++attempt)
		{
			final_finish(true);
			level = ArchipelagoSession_FinalNext();
			REQUIRE(level >= 0 && level != first && ArchipelagoSession_KeepsReturn(level));
			REQUIRE(!ap_net_location_checked(WON) && !ArchipelagoSession_TakeOxideEnding());
			MainRaceTrack_RequestLoad(level);
			final_start(1, level);
			if (attempt) { break; }
			// Losing the second race costs the first as well.
			final_finish(false);
			REQUIRE(ArchipelagoSession_FinalNext() < 0);
			REQUIRE(ArchipelagoSession_Restart() && ArchipelagoSession_RestartLevel() == first);
			REQUIRE(ArchipelagoSession_KeepsReturn(first));
			MainRaceTrack_RequestLoad(first);
			final_start(0, first);
		}
		REQUIRE(ap_net_send_attempts() == before);
		puts("second");
	}
	final_finish(true);
	REQUIRE(ArchipelagoSession_FinalNext() < 0 && ArchipelagoSession_TakeOxideEnding());
	wait_for(WON);
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(oxide_garage().complete);
	puts("won");
}
