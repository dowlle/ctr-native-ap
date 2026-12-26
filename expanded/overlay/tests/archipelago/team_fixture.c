// A room with a racer team, or with openers alone: only the team is playable, no
// teammate is an opponent, and the openers complete every field from the first race.
static bool team_has(int racer)
{
	return racer < VELO ? !AP_RacerOutsideTeam(ctr_cfg.racer_team, racer) : racer < VELO + ctr_cfg.custom_racer_count;
}

static void team_list(bool received)
{
	for (int racer = 0; racer < VELO + ctr_cfg.custom_racer_count; ++racer)
	{
		const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
		const bool surprise = racer < VELO && ctr_cfg.surprise_racers & (1u << racer);
		if (!team_has(racer)) { REQUIRE(state == AP_RACER_OUTSIDE && ArchipelagoKart_Check(racer) == AP_KART_BAD_RACER); }
		else if (surprise) { REQUIRE(state == AP_RACER_LOCKED); }
		else { REQUIRE(state == (received || !ctr_cfg.character_unlocks || racer == ctr_cfg.starting_character ? AP_RACER_AVAILABLE : AP_RACER_LOCKED)); }
		// A teammate has no Hit check, and everybody else but a surprise has one.
		const long check = racer < VELO ? 35025000 + racer : ctr_cfg.custom_racer_item[racer - VELO];
		REQUIRE(ap_net_location_exists(check) == (ap_seedcfg_hit_encounters() && !surprise && !(ctr_cfg.racer_team && team_has(racer))));
	}
}

static void meet_outsiders(void)
{
	unsigned bases = 1u << data.characterIDs[0];
	for (int i = 1; i < 8; ++i)
	{
		const int racer = seat_racer(i), base = data.characterIDs[i];
		REQUIRE(!(bases & (1u << base)) && !(ctr_cfg.racer_team && team_has(racer)));
		REQUIRE(racer >= VELO || !(ctr_cfg.surprise_racers & (1u << racer)));
		bases |= 1u << base;
		if (racer < VELO) { s_met |= 1u << racer; }
		const long check = racer < VELO ? 35025000 + racer : ctr_cfg.custom_racer_item[racer - VELO];
		if (!ap_seedcfg_hit_encounters() || ap_net_location_checked(check)) { continue; }
		// This harness has fewer karts than the grid, so one takes each seat in turn.
		game.drivers[i] = &drivers[1];
		drivers[1].driverID = i;
		REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0));
		wait_for((int)check);
	}
	game.drivers[1] = &drivers[1];
	drivers[1].driverID = 1;
}

static void run_team(void)
{
	wait_live();
	velo_art(true);
	REQUIRE(ctr_cfg.racer_team || ctr_cfg.opener_racers);
	team_list(false);
	REQUIRE(ArchipelagoKart_ResumeRacer(-1) == ctr_cfg.starting_character);
	ArchipelagoKart_Seat();
	int first = 0;
	for (int pad = 0; pad < 16 && first < 2; ++pad) { first += race_pad(pad, meet_outsiders); }
	REQUIRE(first && (s_met & ctr_cfg.opener_racers) == ctr_cfg.opener_racers);
	puts("ready");
	for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	team_list(true);

	// Everybody in the team drives, each in a full field of outsiders.
	int racer = -1, raced = 0;
	unsigned long long driven = 0;
	for (int pad = 0; pad < 16; ++pad)
	{
		do { racer = (racer + 1) % (VELO + ctr_cfg.custom_racer_count); } while (ArchipelagoKart_RacerState(racer) != AP_RACER_AVAILABLE);
		pad_world_reset(N_SANITY_BEACH, 0);
		sdata->queueReady = 1;
		if (racer != ArchipelagoKart_Racer())
		{
			REQUIRE(APHub_Select(racer));
			pad_world_reset(N_SANITY_BEACH, 0);
			APHub_Tick();
		}
		REQUIRE(ArchipelagoKart_Racer() == racer);
		if (race_pad(pad, meet_outsiders)) { raced++; driven |= 1ull << racer; }
		else { racer--; }
	}
	printf("team %d %d %d\n", first, raced, __builtin_popcountll(driven));
}
