// Included by ArchipelagoSession.c. Use the same order, unlocks, cursor
// rotation and damage rules as ctr-native-ap's ap_hit_encounter.c.
#include <game/LOAD/LOAD_Roster.h>

static bool HostHitGuest(const ctr_hit_encounters *hit, int id, unsigned bossWins)
{
	if (id < AP_ROSTER_FIRST_GUEST || ctr_cfg.opener_racers & (1u << id))
	{
		return AP_RosterDefaultEligible(hit->boss_identity, id, bossWins);
	}
	const ctr_hit_trigger *trigger = &hit->triggers[id - AP_ROSTER_FIRST_GUEST];
	if (!trigger->count && !trigger->fallback_keys) { return true; }
	for (int i = 0; i < trigger->count; i++)
	{
		if (HostChecked(trigger->any_of[i])) { return true; }
	}
	return AP_HitGuestFallbackEligiblePure(0, trigger->fallback_keys, s_ap.counts[AP_IDX_KEY]);
}

// The live leg of the running cup, or NULL.
static const ap_xroute *HostCupLeg(const struct GameTracker *g)
{
	const ap_xroute *route = &s_ap.cup.route;
	return s_ap.cup.armed && route->kind == AP_XROUTE_CUP_LEG && !s_ap.cup.finished && !s_ap.cup.aborted &&
	               !s_ap.cup.returning && !s_ap.cup.result_taken && route->leg == g->cup.trackIndex &&
	               route->host_level == g->levelID && HostCupMode(g, route) && ap_xroute_is_live(&s_ap.session, route)
	           ? route : NULL;
}

// A garage's race: his single race or a leg of his cup.
static const ap_xroute *HostBossRoute(const struct GameTracker *g)
{
	if (!s_ap.attached || !(g->gameMode1 & ADVENTURE_BOSS)) { return NULL; }
	if (g->gameMode1 & ADVENTURE_CUP) { return HostCupLeg(g); }
	const ap_xroute *route = &s_ap.attempt;
	if (route->kind != AP_XROUTE_BOSS || route->host_level != g->levelID || !ap_xroute_is_live(&s_ap.session, route)) { return NULL; }
	const bool oxide = g->bossID == ADV_BOSS_ID_OXIDE || g->bossID == ADV_BOSS_ID_OXIDE_FINAL;
	return route->garage == (oxide ? AP_XROUTE_OXIDE : g->bossID) ? route : NULL;
}

static const ap_xroute *HostHitRoute(const struct GameTracker *g)
{
	if (!s_ap.attached || !g || g->numPlyrCurrGame != 1 || s_ap.session.leg_taken ||
	    (g->gameMode1 & (ADVENTURE_ARENA | MAIN_MENU | GAME_CUTSCENE))) { return NULL; }
	const u32 mode = g->gameMode1;
	const bool boss = (mode & ADVENTURE_BOSS) != 0;
	const bool cup = (mode & ADVENTURE_CUP) != 0;
	const bool token = (g->gameMode2 & TOKEN_RACE) != 0;
	if (!AP_HitRaceSupportedPure(mode & ADVENTURE_MODE, boss, cup, mode & TIME_TRIAL, mode & ARCADE_MODE,
	                             mode & BATTLE_MODE, mode & RELIC_RACE, token, mode & CRYSTAL_CHALLENGE)) { return NULL; }
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	if (!route->attempt || route->host_level != g->levelID || !ap_xroute_is_live(&s_ap.session, route)) { return NULL; }
	if (boss)
	{
		return !token ? HostBossRoute(g) : NULL;
	}
	if (cup)
	{
		return !token ? HostCupLeg(g) : NULL;
	}
	return route->kind == AP_XROUTE_STANDALONE &&
	               route->mode == (token ? AP_CONTENT_MODE_CTR : AP_CONTENT_MODE_TROPHY) ? route : NULL;
}

// Without Hit Character there is no seeded order, only the racers in turn.
static const int *HostHitOrder(const ctr_hit_encounters *hit, const ctr_content_pad *pad, int *key)
{
	static const int turn[CTR_CFG_HIT_CHARACTER_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
	if (!pad->cup)
	{
		// Native uses the package's retail host order for a custom track.
		const int track = ap_content_pad_host(pad);
		if ((unsigned)track >= CTR_CFG_HIT_TRACK_COUNT) { return NULL; }
		*key = track;
		return hit->enabled ? hit->tracks[track].ids : turn;
	}
	const int gem = pad->gem_cup - 100;
	if ((unsigned)gem < CTR_CFG_HIT_CUP_COUNT)
	{
		*key = CTR_CFG_HIT_TRACK_COUNT + gem;
		return hit->enabled ? hit->cups[gem].ids : turn;
	}
	if ((unsigned)pad->cup_index >= CTR_CFG_HIT_CONTENT_CUP_COUNT || (hit->enabled && !hit->content_cup_present[pad->cup_index])) { return NULL; }
	*key = CTR_CFG_HIT_TRACK_COUNT + CTR_CFG_HIT_CUP_COUNT + pad->cup_index;
	return hit->enabled ? hit->content_cups[pad->cup_index].ids : turn;
}

static struct CharacterReference HostOpponent(int racer)
{
	const struct ctr_custom_racer *custom = racer >= AP_CUSTOM_RACER_FIRST ? ArchipelagoKart_Custom(racer) : NULL;
	return (struct CharacterReference){.baseID = custom ? custom->base : racer, .identity = custom ? custom->id : NULL};
}

// The player's racer leaves the final a seat. A racer outside the team who is not
// in it yet takes that seat, and without one the first of the usual racers keeps it.
static void HostStandIn(int seat, int player)
{
	for (int id = 0; id < AP_ROSTER_CHARACTERS; id++)
	{
		bool used = id == player || !AP_RacerOutsideTeam(ctr_cfg.racer_team, id);
		for (int i = 0; i < s_ap.hit.rivals && !used; i++) { used = i != seat && ArchipelagoKart_EngineRacer(s_ap.hit.grid[i]) == id; }
		if (!used) { s_ap.hit.grid[seat] = id; return; }
	}
}

// The Final Challenge's rivals. One who is the player's racer gives the seat to a
// stand-in. The racer of the garage alone is seated by the garage, as in any boss race.
static int HostRivalGrid(const ap_xroute *route)
{
	if (route->garage != AP_XROUTE_OXIDE || GAME_TRACKER->bossID != ADV_BOSS_ID_OXIDE_FINAL) { return 0; }
	const ctr_content_bosses *bosses = ap_content_plan_bosses();
	const ctr_content_final *final = &bosses->final;
	if (final->rival_count < 1 || (final->rival_count == 1 && final->rivals[0] == bosses->final_opponent)) { return 0; }
	int lineup[AP_ROSTER_CHAOS_RIVALS];
	for (int i = 0; i < AP_ROSTER_CHAOS_RIVALS; i++) { lineup[i] = i < final->rival_count ? final->rivals[i] : -1; }
	const int racer = ArchipelagoKart_Racer();
	const int seat = AP_RosterChaosSeat(lineup, racer < AP_CUSTOM_RACER_FIRST ? data.characterIDs[0] : racer, AP_HitInStockPure, s_ap.hit.grid);
	s_ap.hit.rivals = final->rival_count;
	if (seat >= 0) { HostStandIn(seat, data.characterIDs[0]); }
	return final->rival_count;
}

static unsigned HostBossWins(void)
{
	unsigned wins = 0;
	for (int i = 0; i < AP_HIT_BOSS_CODES; i++)
	{
		if (HostChecked(AP_HIT_BOSS_WIN_CODES[i])) { wins |= 1u << i; }
	}
	return wins;
}

static bool HostHitOpen(const ctr_hit_encounters *hit, int id)
{
	const long code = hit->locations[id];
	return hit->enabled && code > 0 && ap_net_location_exists(code) && !HostChecked(code) && !(s_ap.hit.sent & (1u << id));
}

// Racers a race at this destination can still seat for an open Hit check.
static unsigned AP_HitEncounterPendingMask(int destination, int player)
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	const int cup = destination - CTR_CFG_HIT_CONTENT_CUP_DEST, gem = destination - 100;
	if (!hit || !hit->enabled ||
	    !((unsigned)destination < CTR_CFG_HIT_TRACK_COUNT || (unsigned)gem < CTR_CFG_HIT_CUP_COUNT ||
	      ((unsigned)cup < CTR_CFG_HIT_CONTENT_CUP_COUNT && hit->content_cup_present[cup]))) { return 0; }
	const unsigned wins = HostBossWins();
	unsigned pending = 0;
	for (int id = 0; id < CTR_CFG_HIT_CHARACTER_COUNT; id++)
	{
		if (id != player && HostHitOpen(hit, id) && HostHitGuest(hit, id, wins)) { pending |= 1u << id; }
	}
	return pending;
}

static bool HostCustomOpen(int custom)
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	const long code = ctr_cfg.custom_racer_item[custom];
	return hit && hit->enabled && ap_net_location_exists(code) && !HostChecked(code) && !s_ap.hit.customSent[custom];
}

// Who each garage check seats. No garage counts without a drawn boss and Hit Character.
static void HostBossSeats(int seats[AP_HIT_BOSS_CODES])
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	if (hit && hit->enabled) { memcpy(seats, hit->boss_identity, sizeof(hit->boss_identity)); }
	else if (AP_HitBossShuffleActive(&ctr_boss_encounters)) { AP_HitBossSeats(&ctr_boss_encounters, seats); }
	else { memset(seats, 0xff, AP_HIT_BOSS_CODES * sizeof(seats[0])); }
}

// He has joined, and is no boss who still waits in his garage.
static bool HostCustomReady(int custom)
{
	int seats[AP_HIT_BOSS_CODES];
	HostBossSeats(seats);
	return ArchipelagoKart_RivalJoined(AP_CUSTOM_RACER_FIRST + custom) && !AP_RosterHeld(seats, AP_CUSTOM_RACER_FIRST + custom, HostBossWins());
}

// Two racers with one base never race together, and the player's counts too.
static int AP_HitCustomPending(int player, int custom)
{
	return ctr_cfg.custom_racer_base[custom] != player && HostCustomOpen(custom) && HostCustomReady(custom);
}

// The room's own racers for a new field, at most half of it. Those with an open
// Hit check go first and take their base's seat. The others wait while their
// base still has one.
static int HostDrawCustoms(int aiSeats, unsigned char *eligible, unsigned char *held, const unsigned char *pending)
{
	const int count = ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count;
	const int player = ArchipelagoKart_EngineRacer(ArchipelagoKart_Racer());
	const int cursor = s_ap.hit.customCursor;
	int seated = 0;
	for (int step = 0; step < 2 * count && seated < aiSeats / 2; step++)
	{
		const bool open = step < count;
		const int custom = (cursor + step) % count, base = ctr_cfg.custom_racer_base[custom];
		if (base == player || HostCustomOpen(custom) != open || !HostCustomReady(custom) ||
		    (!open && eligible[base] && pending[base])) { continue; }
		bool taken = false;
		for (int i = 0; i < seated; i++) { taken |= ctr_cfg.custom_racer_base[s_ap.hit.customs[i]] == base; }
		if (taken) { continue; }
		if (!seated) { s_ap.hit.customCursor = (custom + 1) % count; }
		s_ap.hit.customs[seated++] = custom;
	}
	for (int i = 0; i < seated; i++) { eligible[ctr_cfg.custom_racer_base[s_ap.hit.customs[i]]] = held[ctr_cfg.custom_racer_base[s_ap.hit.customs[i]]] = 0; }
	return seated;
}

static bool HostCustomsJoined(void)
{
	for (int i = 0; i < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count; i++)
	{
		if (HostCustomReady(i)) { return true; }
	}
	return false;
}

// Who else may take a seat past the seventh. Without Hit Character a boss joins
// after his garage race, and a racer without a garage races from the start.
static bool HostExtraJoined(const ctr_hit_encounters *hit, int id, unsigned wins)
{
	if ((ctr_cfg.surprise_racers | ctr_cfg.racer_team) & (1u << id)) { return false; }
	if (hit->enabled) { return HostHitGuest(hit, id, wins); }
	const bool moved = AP_HitBossShuffleActive(&ctr_boss_encounters);
	int seats[AP_HIT_BOSS_CODES];
	HostBossSeats(seats);
	return AP_RosterDefaultEligible(moved ? seats : AP_HIT_BOSS_RETAIL_IDENTITY, id, wins);
}

// The seats of a larger grid. The usual field is drawn first and stays as it is,
// so every Hit check keeps its chances. The grid is smaller until enough racers have joined.
static void HostDrawExtras(const ctr_hit_encounters *hit, const ctr_content_pad *pad, const int *order)
{
	const ap_hit_field *field = &s_ap.hit.field;
	const int karts = pad->karts < RACE_FIELD_CONFIG_MAX_RACERS ? pad->karts : RACE_FIELD_CONFIG_MAX_RACERS;
	const int freeSeats = karts - 1 - s_ap.hit.customCount - field->count;
	const int seats = freeSeats < (int)len(s_ap.hit.extras) ? freeSeats : (int)len(s_ap.hit.extras);
	const int customs = ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count;
	const unsigned wins = HostBossWins();
	unsigned used = 1u << data.characterIDs[0] | 1u << ArchipelagoKart_EngineRacer(ArchipelagoKart_Racer());
	for (int i = 0; i < field->count; i++) { used |= 1u << field->ids[i]; }
	for (int i = 0; i < s_ap.hit.customCount; i++) { used |= 1u << ctr_cfg.custom_racer_base[s_ap.hit.customs[i]]; }
	s_ap.hit.extraCount = 0;
	int most = (karts - 1) / 2 - s_ap.hit.customCount;
	for (int step = 0; step < 2 * customs && s_ap.hit.extraCount < seats && most > 0; step++)
	{
		const bool open = step < customs;
		const int custom = (s_ap.hit.customCursor + step) % customs, base = ctr_cfg.custom_racer_base[custom];
		if (used & (1u << base) || HostCustomOpen(custom) != open || !HostCustomReady(custom) ||
		    (!open && HostHitOpen(hit, base) && HostExtraJoined(hit, base, wins))) { continue; }
		used |= 1u << base;
		s_ap.hit.extras[s_ap.hit.extraCount++] = AP_CUSTOM_RACER_FIRST + custom;
		most--;
	}
	for (int i = 0; i < CTR_CFG_HIT_CHARACTER_COUNT && s_ap.hit.extraCount < seats; i++)
	{
		const int id = order[i];
		if (used & (1u << id) || !HostExtraJoined(hit, id, wins)) { continue; }
		used |= 1u << id;
		s_ap.hit.extras[s_ap.hit.extraCount++] = id;
	}
}

// A met racer lock replaces the chosen racer when the race loads.
static int AP_HitEffectivePlayer(int physical)
{
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	return pad && pad->racer_lock >= 0 && HostRacer(pad->racer_lock) ? ArchipelagoKart_EngineRacer(pad->racer_lock) : data.characterIDs[0];
}

static int HostDrawGrid(void)
{
	// The transport has no hit data at all while Hit Character is off.
	static const ctr_hit_encounters off;
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	if (!hit) { hit = &off; }
	const ap_xroute *route = HostHitRoute(GAME_TRACKER);
	s_ap.hit.rivals = 0;
	if (!route) { return 0; }
	if (route->garage >= 0) { return HostRivalGrid(route); }
	// Racers that moved into or out of a garage change every field. The Purple
	// Gem Cup's attackers change only that cup's.
	int seats[AP_HIT_BOSS_CODES];
	const unsigned openers = ctr_cfg.opener_racers;
	const bool moved = AP_HitBossShuffleActive(&ctr_boss_encounters);
	const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
	if (!pad || !pad->occupied) { return 0; }
	if (!hit->enabled && !moved && !HostGauntletCup(route) && !HostCustomsJoined() && !ctr_cfg.surprise_racers && !ctr_cfg.racer_team && !openers && !pad->karts) { return 0; }
	HostBossSeats(seats);
	ap_hit_field *field = &s_ap.hit.field;
	// Each pad entry starts a draw. Repeated loader requests, retries and all
	// cup legs reuse the same AI identities so standings remain meaningful.
	if (!field->count)
	{
		int key;
		const int *order = HostHitOrder(hit, pad, &key);
		if (!order) { return 0; }
		if (!s_ap.hit.initialized)
		{
			for (unsigned i = 0; i < len(s_ap.hit.cursors); i++) { AP_HitCursorsResetPure(&s_ap.hit.cursors[i]); }
			s_ap.hit.initialized = true;
		}
		const unsigned wins = HostBossWins();
		unsigned char eligible[CTR_CFG_HIT_CHARACTER_COUNT], pending[CTR_CFG_HIT_CHARACTER_COUNT];
		unsigned char held[CTR_CFG_HIT_CHARACTER_COUNT];
		for (int id = 0; id < CTR_CFG_HIT_CHARACTER_COUNT; id++)
		{
			eligible[id] = hit->enabled                                 ? HostHitGuest(hit, id, wins)
			               : openers & (1u << id)                      ? AP_RosterDefaultEligible(seats, id, wins)
			               : moved                                      ? AP_RosterEligibleNoHit(seats, id, wins)
			                                                            : id < AP_ROSTER_FIRST_GUEST;
			held[id] = AP_RosterHeld(seats, id, wins);
			pending[id] = HostHitOpen(hit, id);
			// Kept for the Final Challenge, or never a teammate's opponent.
			if ((ctr_cfg.surprise_racers | ctr_cfg.racer_team) & (1u << id)) { eligible[id] = pending[id] = held[id] = 0; }
		}
		int size = pad->cup ? AP_HitCupFieldSizePure(route->engine_cup) : AP_HIT_FIELD_MAX;
		s_ap.hit.customCount = HostDrawCustoms(size, eligible, held, pending);
		size -= s_ap.hit.customCount;
		AP_HitDrawFieldPure(order, eligible, pending, data.characterIDs[0], size, &s_ap.hit.cursors[key], field);
		field->count = AP_RosterFillField(field->ids, field->count, size, order, eligible, held,
		                                 data.characterIDs[0], openers ? AP_HIT_FIELD_MAX : CTR_CFG_HIT_MAX_GUESTS, AP_HitInStockPure);
		HostDrawExtras(hit, pad, order);
	}
	// The attacker sits in for this leg only, so the cup keeps its field. The
	// racer with his base makes room for him.
	const int attacker = HostGauntletRacer(route), customs = s_ap.hit.customCount;
	const int base = ArchipelagoKart_EngineRacer(attacker);
	bool seated = attacker < 0;
	for (int i = 0; i < customs; i++)
	{
		const bool same = attacker >= 0 && ctr_cfg.custom_racer_base[s_ap.hit.customs[i]] == base;
		s_ap.hit.grid[i] = same ? attacker : AP_CUSTOM_RACER_FIRST + s_ap.hit.customs[i];
		seated |= same;
	}
	int *grid = s_ap.hit.grid + customs;
	memcpy(grid, field->ids, field->count * sizeof(grid[0]));
	if (!seated)
	{
		AP_RosterSeatAttacker(grid, field->count, base, data.characterIDs[0], CTR_CFG_HIT_MAX_GUESTS, AP_HitInStockPure);
		for (int i = 0; i < field->count; i++) { if (grid[i] == base) { grid[i] = attacker; } }
	}
	memcpy(grid + field->count, s_ap.hit.extras, s_ap.hit.extraCount * sizeof(grid[0]));
	return customs + field->count + s_ap.hit.extraCount;
}

static int HostOpponents(struct CharacterReference *out, int capacity)
{
	const int count = HostDrawGrid();
	if (count <= 0 || count > capacity || count > (int)len(s_ap.hit.grid)) { return 0; }
	for (int i = 0; i < count; i++) { out[i] = HostOpponent(s_ap.hit.grid[i]); }
	return count;
}

int ArchipelagoSession_Hit(struct Driver *victim, int damageType, struct Driver *attacker, int wasDamageActive)
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	if (!hit || !hit->enabled || !victim || !AP_HitEffectAppliedPure(damageType, wasDamageActive)) { return 0; }
	const struct GameTracker *g = GAME_TRACKER;
	const ap_xroute *route = HostHitRoute(g);
	if (!route || g->trafficLightsTimer > 0 || sdata->Loading.stage != LOAD_IDLE ||
	    (g->gameMode1 & (LOADING | START_OF_RACE | END_OF_RACE | PAUSE_ALL)) ||
	    (s_ap.cup.armed && !s_ap.cup.started) || !victim->instSelf || !victim->instSelf->thread ||
	    (victim->instSelf->thread->flags & THREAD_FLAG_DEAD) || (victim->actionsFlagSet & ACTION_RACE_FINISHED) ||
	    !attacker || attacker != g->drivers[0] || (attacker->actionsFlagSet & ACTION_RACE_FINISHED)) { return 0; }
	const int slot = victim->driverID;
	if (slot < 1 || slot > (int)len(s_ap.hit.grid)) { return 0; }
	const int id = data.characterIDs[slot];
	if (!AP_HitDamageAcceptedPure(damageType, id, victim->actionsFlagSet & ACTION_BOT, g->drivers[slot] == victim,
	                               victim->instSelf->thread->modelIndex == DYNAMIC_GHOST, victim == g->drivers[0],
	                               true, attacker == g->drivers[0], attacker->actionsFlagSet & ACTION_BOT)) { return 0; }
	int racer;
	if (route->garage >= 0 && !s_ap.hit.rivals)
	{
		// N. Oxide's garage has his own racer for either race.
		const int boss = route->garage < AP_XROUTE_OXIDE ? route->garage : g->bossID;
		if (slot != 1 || (unsigned)boss >= CTR_CFG_HIT_BOSS_COUNT) { return 0; }
		racer = hit->boss_identity[boss];
	}
	else
	{
		// The model queue can admit only a prefix of the requested grid.
		if (slot >= sdata->loadedRaceFieldSize || slot > g->numBotsNextGame) { return 0; }
		if (slot > (s_ap.hit.rivals ? s_ap.hit.rivals : s_ap.hit.customCount + s_ap.hit.field.count + s_ap.hit.extraCount)) { return 0; }
		racer = s_ap.hit.grid[slot - 1];
		if (!LOAD_RosterDriverMatchesReference(slot, HostOpponent(racer))) { return 0; }
	}
	if (racer >= AP_CUSTOM_RACER_FIRST)
	{
		const int custom = racer - AP_CUSTOM_RACER_FIRST;
		if (!HostCustomOpen(custom)) { return 0; }
		HostSentAdd(ctr_cfg.custom_racer_item[custom]);
		ap_net_send_location(ctr_cfg.custom_racer_item[custom]);
		s_ap.hit.customSent[custom] = true;
		return 1;
	}
	if (racer != id) { return 0; }
	const long code = hit->locations[id];
	if (code <= 0 || (s_ap.hit.sent & (1u << id)) || !ap_net_location_exists(code) || HostChecked(code)) { return 0; }
	HostSentAdd(code);
	ap_net_send_location(code);
	s_ap.hit.sent |= 1u << id;
	return 1;
}
