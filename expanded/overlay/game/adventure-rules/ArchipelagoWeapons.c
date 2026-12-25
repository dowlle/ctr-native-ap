// Included by ArchipelagoSession.c. The AP transport owns received items,
// location membership and the journal of sent but unconfirmed checks.
#include "ArchipelagoWeapons.h"

static void APWeapons_Replay(void)
{
	memset(s_ap.weapons.owned, 0, sizeof s_ap.weapons.owned);
	s_ap.weapons.enabled = ap_net_location_exists(AP_ItemsanityLocationCode(HELD_ITEM_TURBO, 0));
}

static void APWeapons_Receive(long long item)
{
	const long long first = AP_ITEM_BASE + AP_ITEMSANITY_ITEM_FIRST_INDEX;
	if (item >= first && item < first + AP_ITEMSANITY_WEAPON_COUNT)
	{
		s_ap.weapons.owned[item - first] = 1;
	}
}

bool APWeapons_Filter(const struct Driver *driver)
{
	if (!s_ap.attached || !s_ap.weapons.enabled || !driver) { return false; }
	const struct GameTracker *g = GAME_TRACKER;
	return g && g->numPlyrCurrGame == 1 && !(g->gameMode1 & (ARCADE_MODE | TIME_TRIAL)) &&
	    !(driver->actionsFlagSet & ACTION_BOT) && AP_ItemsanityShouldFilter(true, driver == g->drivers[0],
	    (g->gameMode1 & ADVENTURE_MODE) != 0, (g->gameMode1 & BATTLE_MODE) != 0,
	    (g->gameMode1 & CRYSTAL_CHALLENGE) != 0);
}

static int APWeapons_Classic(int rolled, unsigned rng)
{
	const u32 mode = GAME_TRACKER->gameMode1;
	const unsigned excluded = mode & CRYSTAL_CHALLENGE ? AP_ITEMSANITY_CRYSTAL_EXCLUDED_IDS : 0;
	if ((mode & (CRYSTAL_CHALLENGE | ADVENTURE_BOSS)) ||
	    AP_ItemsanityWeaponIndex(AP_ItemsanityCanonicalWeapon(rolled)) < 0)
	{
		return AP_ItemsanitySelectOwned(rng, excluded, AP_ITEMSANITY_FULL_POOL, AP_ITEMSANITY_FULL_POOL_SIZE,
		                                s_ap.weapons.owned);
	}
	return AP_ItemsanitySubstituteRoll(rolled, rng, NULL, 0, s_ap.weapons.owned);
}

// Explicit grants still obey ownership and caps. Only a roulette draw can
// prefer a pending use check.
int APWeapons_Grant(struct Driver *driver, int requested)
{
	return APWeapons_Filter(driver) ? APWeapons_Classic(requested, (unsigned)requested) : requested;
}

int APWeapons_Cap(struct Driver *driver, int proposed, unsigned rng)
{
	if (!APWeapons_Filter(driver)) { return proposed; }
	const unsigned excluded = GAME_TRACKER->gameMode1 & CRYSTAL_CHALLENGE ? AP_ITEMSANITY_CRYSTAL_EXCLUDED_IDS : 0;
	return AP_ItemsanitySubstituteDownstreamMasked(proposed, rng, excluded, s_ap.weapons.owned);
}

static bool APWeapons_LiveRoute(const struct GameTracker *game)
{
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	if ((game->gameMode1 & (ADVENTURE_ARENA | ARCADE_MODE | TIME_TRIAL | CRYSTAL_CHALLENGE |
	                        GAME_CUTSCENE | END_OF_RACE | LOADING | MAIN_MENU)) ||
	    !route->attempt || route->host_level != game->levelID || s_ap.session.leg_taken ||
	    !ap_xroute_is_live(&s_ap.session, route)) { return false; }
	const u32 race = game->gameMode1 & (ADVENTURE_CUP | ADVENTURE_BOSS);
	if (route->kind == AP_XROUTE_STANDALONE)
	{
		if (race) { return false; }
		if (route->mode != AP_CONTENT_MODE_TROPHY)
		{
			return !s_ap.challengeFinished && HostChallengeIssue(ArchipelagoSession_Challenge(), false) == NULL;
		}
		return !(game->gameMode1 & RELIC_RACE) && !(game->gameMode2 & TOKEN_RACE);
	}
	if ((game->gameMode1 & RELIC_RACE) || (game->gameMode2 & TOKEN_RACE)) { return false; }
	if (route->kind == AP_XROUTE_BOSS) { return race == ADVENTURE_BOSS && ap_xroute_boss_id(route) == game->bossID; }
	return route->kind == AP_XROUTE_CUP_LEG && HostCupMode(game, route) && s_ap.cup.armed &&
	       s_ap.cup.started && !s_ap.cup.finished && !s_ap.cup.result_taken && !s_ap.cup.aborted &&
	       !s_ap.cup.returning && route->leg == game->cup.trackIndex;
}

static bool APWeapons_OpenUse(long code)
{
	return code > 0 && ap_net_location_exists(code) && !HostChecked(code);
}

int APWeapons_Roll(struct Driver *driver, int rolled, unsigned rng)
{
	if (!APWeapons_Filter(driver)) { return rolled; }
	const int behavior = ctr_cfg.itemsanity_roll_behavior;
	const struct GameTracker *game = GAME_TRACKER;
	if (behavior == AP_ITEMSANITY_ROLL_CLASSIC || (driver->actionsFlagSet & ACTION_RACE_FINISHED) ||
	    !APWeapons_LiveRoute(game))
	{
		return APWeapons_Classic(rolled, rng);
	}

	// Use the original roulette value once. A weapon gets one weight even
	// when firing it at ten fruit could complete both of its checks.
	enum { OPEN_WEIGHT = 3 };
	unsigned char pool[AP_ITEMSANITY_WEAPON_COUNT * OPEN_WEIGHT];
	unsigned count = 0;
	bool anyOpen = false;
	for (int i = 0; i < AP_ITEMSANITY_WEAPON_COUNT; i++)
	{
		if (!s_ap.weapons.owned[i]) { continue; }
		const int weapon = i <= 4 ? i : i + 1;
		// A second Warpball would be rewritten after selection. The
		// multiplayer missile cap never applies to this single-player filter.
		if (weapon == HELD_ITEM_WARPBALL && (game->gameMode1 & WARPBALL_HELD)) { continue; }
		long plain, juiced;
		AP_ItemsanityUseCodes(weapon, driver->numWumpas, &plain, &juiced);
		const bool open = APWeapons_OpenUse(plain) || APWeapons_OpenUse(juiced);
		anyOpen |= open;
		if (behavior == AP_ITEMSANITY_ROLL_PRIORITY && !open) { continue; }
		const int weight = open && behavior == AP_ITEMSANITY_ROLL_WEIGHTED ? OPEN_WEIGHT : 1;
		for (int j = 0; j < weight; ++j) { pool[count++] = (unsigned char)weapon; }
	}
	return anyOpen ? pool[rng % count] : APWeapons_Classic(rolled, rng);
}

void APWeapons_Use(struct Driver *driver, int heldItemID)
{
	if (!APWeapons_Filter(driver) || (driver->actionsFlagSet & ACTION_RACE_FINISHED) ||
	    !AP_ItemsanityUseIsOwned(heldItemID, s_ap.weapons.owned) || !APWeapons_LiveRoute(GAME_TRACKER)) { return; }
	long codes[2];
	AP_ItemsanityUseCodes(heldItemID, driver->numWumpas, &codes[0], &codes[1]);
	for (int i = 0; i < 2; ++i)
	{
		if (APWeapons_OpenUse(codes[i]))
		{
			HostSentAdd(codes[i]);
			ap_net_send_location(codes[i]);
		}
	}
}

// The open use checks of the weapons this player has received.
static int AP_ItemsanityPendingUseChecks(long *out)
{
	int count = 0;
	for (int i = 0; s_ap.weapons.enabled && i < AP_ITEMSANITY_WEAPON_COUNT; i++)
	{
		const int weapon = i <= 4 ? i : i + 1; // inverse of AP_ItemsanityWeaponIndex
		if (!s_ap.weapons.owned[i]) { continue; }
		for (int juiced = 0; juiced <= 1; juiced++)
		{
			const long code = AP_ItemsanityLocationCode(weapon, juiced);
			if (!APWeapons_OpenUse(code)) { continue; }
			if (out) { out[count] = code; }
			++count;
		}
	}
	return count;
}
