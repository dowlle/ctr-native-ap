// Roo's Tubes' CTR Challenge in a room that uses other letter settings than all
// three as checks and items. What it needs comes from the bound plan.
static void letters_row(const char *text)
{
	struct APHubRow row;
	REQUIRE(APHub_Row(1, 6, 1, &row) && row.mode == AP_CONTENT_MODE_CTR);
	if (strcmp(row.activity, text)) { fprintf(stderr, "row: %s, not %s\n", row.activity, text); }
	REQUIRE(!strcmp(row.activity, text));
}

static bool letters_ready(unsigned needed)
{
	struct APHubRow row;
	int have = 0, need = 0;
	REQUIRE(APHub_Row(1, 6, 1, &row));
	return sscanf(row.activity, "CTR CHALLENGE  %d/%d", &have, &need) == 2 && have == need && need == __builtin_popcount(needed);
}

static bool letters_win(void)
{
	const int before = ap_net_send_attempts();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	const bool won = ArchipelagoSession_CTRWon();
	REQUIRE(ap_net_send_attempts() == before + won);
	return won;
}

static void run_letters(void)
{
	wait_live();
	REQUIRE(warp(N_SANITY_BEACH, 6) == 6);
	trophy_start();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);

	const ctr_content_pad *pad = ap_content_plan_pad(6);
	const int mode = ap_content_plan_checks()->lettersanity;
	unsigned drawn = 0, needed = 0;
	for (int i = 0; i < 3; i++)
	{
		drawn |= (unsigned)(pad->letter_locations[i] > 0) << i;
		needed |= (unsigned)(mode != 2 || pad->letter_locations[i] > 0) << i;
	}
	char text[48] = "CTR CHALLENGE";
	const int count = (needed & 1) + (needed >> 1 & 1) + (needed >> 2 & 1);
	if (mode >= 2)
	{
		snprintf(text, sizeof(text), "CTR CHALLENGE  0/%d ITEMS", count);
		letters_row(text);
		challenge_start(AP_CONTENT_MODE_CTR, true, 6);
		for (int i = 0; i < 3; i++) { REQUIRE(!ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C + i)); }
		REQUIRE(!letters_win());
		return_to(N_SANITY_BEACH, 6, 6);
		puts("locked");
		// The server sends all three, also the ones this room did not draw.
		for (int i = 0; i < 2500 && !letters_ready(needed); ++i) { poll(); }
		REQUIRE(letters_ready(needed));
		snprintf(text, sizeof(text), "CTR CHALLENGE  %d/%d ITEMS", count, count);
	}
	letters_row(text);
	for (int full = 0; full < 2; full++)
	{
		challenge_start(AP_CONTENT_MODE_CTR, full != 0, 6);
		const unsigned skip = full ? 0 : needed & -needed;
		for (int i = 0; i < 3; i++)
		{
			const int before = ap_net_send_attempts();
			if (skip >> i & 1) { continue; }
			REQUIRE(ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C + i) == (needed >> i & 1));
			const bool check = drawn >> i & 1 && (!full || needed & -needed & 1u << i);
			REQUIRE(ap_net_send_attempts() == before + check);
			if (check) { wait_for(pad->letter_locations[i]); }
		}
		REQUIRE(letters_win() == (full != 0));
		if (full) { wait_for(pad->ctr_location); }
		return_to(N_SANITY_BEACH, 6, 6);
	}
	puts("token");
}
