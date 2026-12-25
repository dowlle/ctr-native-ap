// Team classes, starting ranks, one item line per racer, slide boosts and Blue
// Fire stages, in rooms from the generator. The server hands out the items in rounds.
static void progress_racers(int copies, int stats)
{
	for (int racer = 0; racer < VELO + ctr_cfg.custom_racer_count; ++racer)
	{
		if (!team_has(racer)) { continue; }
		const bool starter = racer == ctr_cfg.starting_character;
		const bool open = starter || !ctr_cfg.character_unlocks || copies;
		REQUIRE(ArchipelagoKart_RacerState(racer) == (open ? AP_RACER_AVAILABLE : AP_RACER_LOCKED));
		struct ArchipelagoKartPreview kart;
		ArchipelagoKart_Preview(racer, &kart);
		const int boost = ctr_cfg.combined_racers && !starter && copies ? copies - 1 : copies;
		const AP_BoostState state = AP_BoostTreeState(&ctr_cfg.boost_tree, ctr_cfg.boost_mode, ctr_cfg.boost_blue_fire, boost, copies, copies);
		REQUIRE(kart.boost == AP_BoostStateTier(state) && kart.slides == state.slides);
		for (int stat = 0; stat < 3 && ctr_cfg.stats_mode; ++stat)
		{
			const int rank = ctr_cfg.start_rank[racer][stat] + stats;
			REQUIRE(kart.ranks[stat] == (rank > 4 ? 4 : rank));
		}
	}
}

static void run_progress(void)
{
	wait_live();
	velo_art(true);
	const AP_BoostTree *tree = &ctr_cfg.boost_tree;
	const bool trees = tree->max_slides || tree->slides || tree->blue_fire || tree->fire_tree;
	REQUIRE(ctr_cfg.combined_racers || ctr_cfg.racer_team || trees);
	REQUIRE(ArchipelagoKart_ResumeRacer(-1) == ctr_cfg.starting_character);
	ArchipelagoKart_Seat();
	progress_racers(0, 0);
	int classes = 0, ranks = 0;
	for (int racer = 0; racer < VELO + ctr_cfg.custom_racer_count; ++racer)
	{
		if (ctr_cfg.team_class[racer]) { ++classes; REQUIRE(ArchipelagoKart_Class(racer) == ctr_cfg.team_class[racer] - 1); }
		for (int stat = 0; stat < 3; ++stat) { ranks += ctr_cfg.start_rank[racer][stat]; }
	}
	for (int round = 1; round <= (trees ? 9 : 4); ++round)
	{
		printf("round%d\n", round);
		for (int i = 0; i < 2500 && APHub_ItemCount(14) < round; ++i) { poll(); }
		REQUIRE(APHub_ItemCount(14) == round);
		for (int i = 0; i < 50; ++i) { poll(); }
		progress_racers(round, round);
	}
	if (trees)
	{
		// The tracker names what is held, and everything has arrived.
		int rows = 0;
		char label[64], value[64];
		enum APHubCheckState state;
		for (int i = 0; i < APHub_ItemRow(-1, label, sizeof(label), value, sizeof(value), &state); ++i)
		{
			APHub_ItemRow(i, label, sizeof(label), value, sizeof(value), &state);
			rows += !strncmp(label, "SLIDE BOOSTS", 12) || !strncmp(label, "BLUE FIRE", 9);
			REQUIRE(!strstr(value, "NEEDS"));
		}
		REQUIRE(rows == (tree->slides != 0) + (tree->fire_tree != 0));
		struct ArchipelagoKartPreview kart;
		ArchipelagoKart_Preview(ArchipelagoKart_Racer(), &kart);
		REQUIRE(kart.slides == AP_BoostTreeSlides(tree) && kart.boost == AP_BR_USF + (ctr_cfg.boost_mode ? AP_BoostTreeStages(tree, ctr_cfg.boost_blue_fire) : 0));
		printf("tree %d %d %d %d\n", kart.slides, tree->slides, kart.boost, tree->fire_tree);
	}
	printf("progress %d %d\n", classes, ranks);
}
