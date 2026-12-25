#ifndef AP_WIN_LOGIC_H
#define AP_WIN_LOGIC_H
#include "ap_relic_ranks.h"
#include "ap_boost_tree.h"

// Race-loss DeathLink stakes (native #449, 0.2.4): the freestanding half.
//
// With the race_loss send trigger on, a loss, a lost Gem Cup, or RESTART / EXIT
// TO MAP from the pause menu sends a DeathLink only when the race has STAKES:
// at least one of its win checks is not yet collected and is in logic. The
// apworld owns logic and exports it in the slot_data block `win_logic` (spec:
// ctr-artifacts/win-logic/SCHEMA.md, block version 1). Native parses that block
// once per connection (ap_seedcfg.cpp) into the flat tables below and only
// INTERPRETS the exported terms here; it never re-derives logic from options
// and never reads ap_verify.c's own mirror.
//
// Everything in this header is engine-free C that also compiles as C++, so the
// parser (C++ lib), the production glue (ap_win_logic.c, C unity build) and the
// host harnesses (tools/test-win-logic-*.cpp) share these exact functions.
//
// Fallback: a seed without the block, with a newer block version, or with an
// invalid block keeps 0.2.3 behaviour, where every loss sends.

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP_WL_VERSION_KNOWN 2

// Pool sizes. Version 1 retains its historical 32 KiB export budget. Version 2
// includes hint-only checks and may exceed that budget; generated all-family
// and wide-pool graphs are verified against these tables by native roundtrip.
// A block that does not fit is refused as a whole, never partially evaluated.
// Sanity rules in wide cup rooms can exceed 16,384 nodes and child indices.
#define AP_WL_MAX_NODES    65536
#define AP_WL_MAX_KIDS     65536
#define AP_WL_MAX_IDS      16384
#define AP_WL_MAX_CHECKS   16384 // content-plan check bound, including sanity hint-only checks
#define AP_WL_MAX_REGIONS  1024
#define AP_WL_MAX_FAMILIES 256
#define AP_WL_MAX_START    512 // distinct precollected progression ids
// Recursion guard for one term while parsing. The apworld promises at most 16
// levels including ref expansion; this guard is looser on purpose so a shape
// the apworld counts differently is not refused, while still bounding the stack.
#define AP_WL_MAX_DEPTH    40
#define AP_WL_PROBLEM_CAP  160

enum
{
	AP_WL_ABSENT  = 0, // no block (seed predates the feature)
	AP_WL_VALID   = 1,
	AP_WL_INVALID = 2, // malformed: treated as absent
	AP_WL_NEWER   = 3  // version > AP_WL_VERSION_KNOWN: treated as absent
};

enum
{
	AP_WL_T_FALSE = 0,
	AP_WL_T_TRUE,
	AP_WL_T_ALL,            // a = first index into kids[], b = child count
	AP_WL_T_ANY,            // same
	AP_WL_T_REQ,            // a = type, b = count, c = colour
	AP_WL_T_TOKENS_NO_PURPLE, // a = count
	AP_WL_T_ITEMS_SUM,      // a = count, b = first index into ids[], c = id count
	AP_WL_T_ITEMS_DISTINCT, // same
	AP_WL_T_CAP,            // a = boost, b = racer (-1 = no racer bound)
	AP_WL_T_BOSSES,         // a = count
	AP_WL_T_FAMILIES,       // a = count
	AP_WL_T_REF,            // a = location code; b = resolved check index
	AP_WL_T_STATCAP         // a = boost, b = racer, c = stats mode (1 shared, 2 per-racer)
};

enum
{
	AP_WL_KIND_TROPHY = 1,
	AP_WL_KIND_SAPPHIRE,
	AP_WL_KIND_GOLD,
	AP_WL_KIND_PLATINUM,
	AP_WL_KIND_CTR,
	AP_WL_KIND_BOSS,
	AP_WL_KIND_GEM,
	AP_WL_KIND_CRYSTAL,
	AP_WL_KIND_OXIDE,
	AP_WL_KIND_OXIDE_FINAL,
	AP_WL_KIND_HINT // non-win location (every seed since A3-37b; before, Pad Approach Hints only)
};

typedef struct
{
	int tag;
	long a, b, c;
} AP_WinLogicNode;

typedef struct
{
	long code;
	int kind;
	int region;
	int rule; // node index
} AP_WinLogicCheck;

typedef struct
{
	int state;
	int version;
	int node_count;
	int kid_count;
	int id_count;
	int family_count;
	int region_count;
	int check_count;
	int start_count;
	AP_WinLogicNode nodes[AP_WL_MAX_NODES];
	int kids[AP_WL_MAX_KIDS];
	long ids[AP_WL_MAX_IDS];
	int family_first[AP_WL_MAX_FAMILIES]; // into ids[]
	int family_len[AP_WL_MAX_FAMILIES];
	int region_root[AP_WL_MAX_REGIONS];   // node index
	AP_WinLogicCheck checks[AP_WL_MAX_CHECKS]; // sorted by code once VALID
	// The block's `start` table: precollected copies Archipelago's logic counts,
	// by AP item id (start inventory, start_inventory_from_pool, the apworld's
	// tight-fill backstop). Added to the received tally in every leaf.
	long start_id[AP_WL_MAX_START];
	int start_n[AP_WL_MAX_START];
	char problem[AP_WL_PROBLEM_CAP];      // first problem, for the one log line
} AP_WinLogic;

// The parsed block of the current connection (defined in ap_seedcfg.cpp,
// rewritten by every ap_seedcfg_parse_json call).
extern AP_WinLogic ctr_win_logic;

static inline const char *AP_WinLogicKindName(int kind)
{
	switch (kind)
	{
	case AP_WL_KIND_TROPHY:      return "trophy";
	case AP_WL_KIND_SAPPHIRE:    return "sapphire";
	case AP_WL_KIND_GOLD:        return "gold";
	case AP_WL_KIND_PLATINUM:    return "platinum";
	case AP_WL_KIND_CTR:         return "ctr";
	case AP_WL_KIND_BOSS:        return "boss";
	case AP_WL_KIND_GEM:         return "gem";
	case AP_WL_KIND_CRYSTAL:     return "crystal";
	case AP_WL_KIND_OXIDE:       return "oxide";
	case AP_WL_KIND_OXIDE_FINAL: return "oxide_final";
	case AP_WL_KIND_HINT:        return "hint";
	}
	return 0;
}

// Binary search over the sorted check table. -1 when the code has no entry.
static inline int AP_WinLogicFindCheck(const AP_WinLogic *wl, long code)
{
	int lo = 0, hi = wl->check_count - 1;
	while (lo <= hi)
	{
		int mid = lo + (hi - lo) / 2;
		long c = wl->checks[mid].code;
		if (c == code)
			return mid;
		if (c < code)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

// ── Received-items-by-id tally ──────────────────────────────────────────────
// "Received count of id X" in the spec (SCHEMA.md, schema changes 2026-10-02
// 20:46 and 21:41): the block's `start` count for X plus the ReceivedItems
// entries for this slot, any sender, whose NetworkItem.flags has bit 0
// (progression) set and whose location is not -2. A copy generated as useful or
// filler never enters Archipelago's or Universal Tracker's logic state, so it
// never counts here either, although the native gate counters (AP_GateCount*)
// count every copy. The server sends start inventory as NetworkItem(id, -2, 0),
// flags 0 whatever logic counts, so those entries are skipped here and the
// block's `start` table supplies them instead (never both). Hence a separate
// count keyed by raw AP item id. Open addressing; an empty slot has count 0.
// Rebuilt from the full resent list on every fresh connect, exactly like the
// gate counters.
#define AP_WL_TALLY_CAP 2048 // power of two; a CTR slot has well under 1000 distinct ids

typedef struct
{
	long long id[AP_WL_TALLY_CAP];
	int count[AP_WL_TALLY_CAP];
	int used;
	int overflow; // a distinct id did not fit: counts are no longer trustworthy
} AP_ItemIdTally;

static inline void AP_ItemIdTallyReset(AP_ItemIdTally *t)
{
	int i;
	for (i = 0; i < AP_WL_TALLY_CAP; i++)
	{
		t->id[i] = 0;
		t->count[i] = 0;
	}
	t->used = 0;
	t->overflow = 0;
}

static inline unsigned AP_ItemIdTallySlot(long long id)
{
	unsigned long long x = (unsigned long long)id * 0x9E3779B97F4A7C15ULL;
	return (unsigned)(x >> 40) & (AP_WL_TALLY_CAP - 1);
}

static inline void AP_ItemIdTallyAdd(AP_ItemIdTally *t, long long id)
{
	unsigned s = AP_ItemIdTallySlot(id);
	int n;
	for (n = 0; n < AP_WL_TALLY_CAP; n++, s = (s + 1) & (AP_WL_TALLY_CAP - 1))
	{
		if (t->count[s] == 0)
		{
			if (t->used >= AP_WL_TALLY_CAP - 1)
			{
				t->overflow = 1;
				return;
			}
			t->id[s] = id;
			t->count[s] = 1;
			t->used++;
			return;
		}
		if (t->id[s] == id)
		{
			if (t->count[s] < 0x7fffffff)
				t->count[s]++;
			return;
		}
	}
	t->overflow = 1;
}

// One ReceivedItems entry: counted only when its flags carry the progression bit
// and it is not a start-inventory entry (location -2, counted through the
// block's `start` table instead).
#define AP_WL_FLAG_PROGRESSION 1u
#define AP_WL_LOCATION_START   (-2LL)
static inline void AP_ItemIdTallyReceive(AP_ItemIdTally *t, long long id, long long location,
                                         unsigned flags)
{
	if (location == AP_WL_LOCATION_START)
		return;
	if (flags & AP_WL_FLAG_PROGRESSION)
		AP_ItemIdTallyAdd(t, id);
}

static inline int AP_ItemIdTallyCount(const AP_ItemIdTally *t, long long id)
{
	unsigned s = AP_ItemIdTallySlot(id);
	int n;
	for (n = 0; n < AP_WL_TALLY_CAP; n++, s = (s + 1) & (AP_WL_TALLY_CAP - 1))
	{
		if (t->count[s] == 0)
			return 0;
		if (t->id[s] == id)
			return t->count[s];
	}
	return 0;
}

// ── Evaluation ──────────────────────────────────────────────────────────────
// The leaf inputs. Production wires these to native state (ap_win_logic.c);
// harnesses wire them to fixtures.
typedef struct
{
	void *user;
	// Received count of one AP item id. By default the evaluator adds the
	// block's `start`. The location display counts the full server replay.
	int (*item_count)(void *user, long id);
	// AP_ComposedBossesWon: boss races this player has personally won.
	int (*bosses_won)(void *user);
	// Location is in the slot's checked set (own sends plus server-reported).
	int (*collected)(void *user, long code);
	// ctr_options inputs of the cap leaf.
	int boost_mode;         // 0 off, 1 shared, 2 per character
	int starting_character; // engine id
	int character_unlocks;  // bool
	unsigned racer_team;    // ctr_cfg.racer_team
	int combined_racers;    // ctr_cfg.combined_racers
	const unsigned char (*start_rank)[3]; // ctr_cfg.start_rank, or NULL
	// 1 when the inputs above cannot be trusted (tally overflow): stakes fall
	// back to 0.2.3 behaviour rather than guess.
	int unreliable;
	int item_count_includes_start;
	// Racers 16 and up: the first item number of each (ap_custom_racers.h).
	const long *custom_racer_item;
	AP_BoostTree boost_tree;
	int custom_racers;
	int custom_rivals; // rivals-only ones, after the playable ones in the same list
} AP_WinLogicEnv;

#define AP_WL_PROGRESSIVE_BOOST_ID 35010027L

// The block's `start` count of one AP item id (0 when absent).
static inline int AP_WinLogicStartCount(const AP_WinLogic *wl, long id)
{
	int i;
	// No block (a content-plan room, #133 PR 4c): the caller's item_count
	// already holds the starting copies.
	if (wl == 0)
		return 0;
	for (i = 0; i < wl->start_count; i++)
		if (wl->start_id[i] == id)
			return wl->start_n[i];
	return 0;
}

// "Received count of id X" (SCHEMA.md): every leaf counts through this.
static inline long AP_WinLogicCount(const AP_WinLogic *wl, const AP_WinLogicEnv *env, long id)
{
	long count = env->item_count(env->user, id);
	return env->item_count_includes_start ? count : count + AP_WinLogicStartCount(wl, id);
}

// Engine id -> character unlock item and per-character Progressive Boost item
// (SCHEMA.md "The cap leaf" table).
static const long AP_WL_UNLOCK_ITEM[16] = {
	35010123L, 35010127L, 35010134L, 35010124L, 35010135L, 35010133L, 35010125L, 35010126L,
	35010132L, 35010130L, 35010129L, 35010131L, 35010128L, 35010138L, 35010136L, 35010137L};
static const long AP_WL_BOOST_ITEM[16] = {
	35010031L, 35010047L, 35010075L, 35010035L, 35010079L, 35010071L, 35010039L, 35010043L,
	35010067L, 35010059L, 35010055L, 35010063L, 35010051L, 35010091L, 35010083L, 35010087L};

static inline int AP_WinLogicRacers(const AP_WinLogicEnv *env)
{
	return AP_CUSTOM_RACER_FIRST + env->custom_racers;
}

static inline long AP_WinLogicUnlockItem(const AP_WinLogicEnv *env, int c)
{
	if (env->combined_racers)
		return c < AP_CUSTOM_RACER_FIRST ? AP_WL_UNLOCK_ITEM[c] - AP_WL_UNLOCK_ITEM[0] + AP_COMBINED_RACER_ITEM_FIRST
			: env->custom_racer_item[c - AP_CUSTOM_RACER_FIRST] + AP_CUSTOM_RACER_ITEM_COMBINED;
	return c < AP_CUSTOM_RACER_FIRST ? AP_WL_UNLOCK_ITEM[c]
	                                 : env->custom_racer_item[c - AP_CUSTOM_RACER_FIRST] + AP_CUSTOM_RACER_ITEM_UNLOCK;
}

static inline int AP_WinLogicDriveable(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int c)
{
	if (AP_RacerOutsideTeam(env->racer_team, c))
		return 0;
	return c == env->starting_character || !env->character_unlocks ||
	       AP_WinLogicCount(wl, env, AP_WinLogicUnlockItem(env, c)) >= 1;
}

// Copies of a slide or Blue Fire line that is shared or per racer.
static inline int AP_WinLogicTreeCount(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int mode,
                                       long shared, int c, int customOffset)
{
	if (mode != AP_BT_SHARED && mode != AP_BT_PER_RACER)
		return 0;
	return (int)AP_WinLogicCount(wl, env, mode == AP_BT_SHARED ? shared
		: c < AP_CUSTOM_RACER_FIRST ? shared + 1 + (AP_WL_UNLOCK_ITEM[c] - AP_WL_UNLOCK_ITEM[0])
		: env->custom_racer_item[c - AP_CUSTOM_RACER_FIRST] + customOffset);
}

static inline AP_BoostState AP_WinLogicBoostState(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int c)
{
	const AP_BoostTree *t = &env->boost_tree;
	long have;
	if (env->boost_mode == 0)
		have = 0;
	else if (env->boost_mode == 1)
		have = AP_WinLogicCount(wl, env, AP_WL_PROGRESSIVE_BOOST_ID);
	else if (env->combined_racers)
		have = AP_CombinedBoost((int)AP_WinLogicCount(wl, env, AP_WinLogicUnlockItem(env, c)), c == env->starting_character);
	else
		have = AP_WinLogicCount(wl, env, c < AP_CUSTOM_RACER_FIRST ? AP_WL_BOOST_ITEM[c]
			: env->custom_racer_item[c - AP_CUSTOM_RACER_FIRST] + AP_CUSTOM_RACER_ITEM_BOOST);
	return AP_BoostTreeState(t, env->boost_mode, 1, (int)have,
		AP_WinLogicTreeCount(wl, env, t->slides, AP_SLIDE_ITEM_SHARED, c, AP_CUSTOM_RACER_ITEM_SLIDES),
		AP_WinLogicTreeCount(wl, env, t->fire_tree, AP_FIRE_ITEM_SHARED, c, AP_CUSTOM_RACER_ITEM_FIRE));
}

static inline int AP_WinLogicBoostOk(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int boost,
                                     int c)
{
	if (boost == 0 || !AP_BoostTreeRanked(&env->boost_tree, env->boost_mode))
		return 1;
	return AP_BoostStateMeets(&env->boost_tree, AP_WinLogicBoostState(wl, env, c), boost);
}

// The cap leaf, exactly as SCHEMA.md defines it. Deliberately NOT built on
// AP_CharacterUnlocked / AP_CapabilityBoostTierForCharacter: the first answers
// "the racer being driven" and pre-character-phase defaults, the second clamps
// to the chain ceiling, and neither is the definition the apworld exports.
static inline int AP_WinLogicCap(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int boost,
                                 int racer)
{
	int c;
	if (racer >= 0)
		return racer < AP_WinLogicRacers(env) && AP_WinLogicDriveable(wl, env, racer) &&
		       AP_WinLogicBoostOk(wl, env, boost, racer);
	if (boost == 0 || !AP_BoostTreeRanked(&env->boost_tree, env->boost_mode))
		return 1;
	for (c = 0; c < AP_WinLogicRacers(env); c++)
		if (AP_WinLogicDriveable(wl, env, c) && AP_WinLogicBoostOk(wl, env, boost, c))
			return 1;
	return 0;
}

static inline unsigned AP_WinLogicStatUpgrades(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                               int racer, int stats_mode)
{
	// Low two bits hold ownership, remaining bits hold profile minus one.
	long first = (stats_mode & 3) == 1 ? AP_WL_PROGRESSIVE_BOOST_ID + 1
		: racer < AP_CUSTOM_RACER_FIRST ? AP_WL_BOOST_ITEM[racer] + 1
		: env->custom_racer_item[racer - AP_CUSTOM_RACER_FIRST] + AP_CUSTOM_RACER_ITEM_STATS;
	unsigned owned = 0;
	for (int axis = 0; axis < 3; ++axis)
		if (AP_WinLogicCount(wl, env, first + axis) + (env->start_rank ? env->start_rank[racer][axis] : 0) >= AP_StatMinimum(1 + (stats_mode >> 2), axis)) owned |= 1u << axis;
	return owned;
}

// Hint-only cap extension: all three stat chains must be held for the same
// driveable racer that satisfies the boost requirement.
static inline int AP_WinLogicStatCap(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                     int boost, int racer, int stats_mode)
{
	int c, first = racer >= 0 ? racer : 0, last = racer >= 0 ? racer + 1 : AP_WinLogicRacers(env);
	if (stats_mode == 0)
		return AP_WinLogicCap(wl, env, boost, racer);
	if (first < 0 || last > AP_WinLogicRacers(env) || stats_mode < 1 || stats_mode > 18 || !(stats_mode & 3) || (stats_mode & 3) == 3)
		return 0;
	for (c = first; c < last; c++)
	{
		if (AP_WinLogicDriveable(wl, env, c) && AP_WinLogicBoostOk(wl, env, boost, c) &&
		    AP_WinLogicStatUpgrades(wl, env, c, stats_mode) == 7u)
			return 1;
	}
	return 0;
}

// The req leaf: the Contract section 2 Req meaning (the same type and colour
// table as AP_ReqMetCounts), counted from the received counts by item id
// rather than the gate counters. Ids: Trophy 35010000, Relics 35010001..3
// (Sapphire, Gold, Platinum), CTR Tokens 35010004..8 (Red, Green, Blue, Yellow,
// Purple), Gems 35010009..13 (same order), Key 35010014. Colour (SCHEMA.md,
// schema change minor 5): types 3 and 5 take 0..4 only, type 4 takes 0..2 or
// the legacy -1 = Sapphire; the parser refuses any other colour for these
// types, so the fallbacks below are unreachable on a VALID block (fail closed).
static inline long AP_WinLogicReqOwned(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                     int type, int colour)
{
	long i, sum = 0;
#define AP_WL_N(id) AP_WinLogicCount(wl, env, (id))
	switch (type)
	{
	case 1: // Trophies
		return AP_WL_N(35010000L);
	case 2: // Keys
		return AP_WL_N(35010014L);
	case 3: // one token colour
		return colour >= 0 && colour <= 4 ? AP_WL_N(35010004L + colour) : -1;
	case 6: // any CTR Token, Purple included
		for (i = 0; i < 5; i++)
			sum += AP_WL_N(35010004L + i);
		return sum;
	case 4: // one relic tier: 0 Sapphire, 1 Gold, 2 Platinum; legacy -1 = Sapphire
		if (colour < -1 || colour > 2)
			return -1;
		i = colour < 0 ? 0 : colour;
		return AP_WL_N(35010001L + i);
	case 5: // one gem colour
		return colour >= 0 && colour <= 4 ? AP_WL_N(35010009L + colour) : -1;
	case 8: // any Gem, Purple included
		for (i = 0; i < 5; i++)
			sum += AP_WL_N(35010009L + i);
		return sum;
	case 7: // any Relic
		return AP_WL_N(35010001L) + AP_WL_N(35010002L) + AP_WL_N(35010003L);
	}
#undef AP_WL_N
	return -1; // type 0 is never emitted and the parser refuses it
}

static inline int AP_WinLogicReq(const AP_WinLogic *wl, const AP_WinLogicEnv *env, int type,
                                 int count, int colour)
{
	long owned = AP_WinLogicReqOwned(wl, env, type, colour);
	return owned >= 0 && owned >= count;
}

static inline int AP_WinLogicInLogic(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                     int checkIndex, int depth);

static inline long AP_WinLogicItemsOwned(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                        const AP_WinLogicNode *node)
{
	long owned = 0;
	for (long i = 0; i < node->c; ++i)
	{
		long count = AP_WinLogicCount(wl, env, wl->ids[node->b + i]);
		owned += node->tag == AP_WL_T_ITEMS_DISTINCT ? count >= 1 : count;
	}
	return owned;
}

static inline int AP_WinLogicEval(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                  int nodeIndex, int depth)
{
	const AP_WinLogicNode *n;
	long i, sum;

	if (nodeIndex < 0 || nodeIndex >= wl->node_count || depth > 2 * AP_WL_MAX_DEPTH + 2)
		return 0; // unreachable on a VALID block; fail closed
	n = &wl->nodes[nodeIndex];
	switch (n->tag)
	{
	case AP_WL_T_FALSE:
		return 0;
	case AP_WL_T_TRUE:
		return 1;
	case AP_WL_T_ALL:
		for (i = 0; i < n->b; i++)
			if (!AP_WinLogicEval(wl, env, wl->kids[n->a + i], depth + 1))
				return 0;
		return 1;
	case AP_WL_T_ANY:
		for (i = 0; i < n->b; i++)
			if (AP_WinLogicEval(wl, env, wl->kids[n->a + i], depth + 1))
				return 1;
		return 0;
	case AP_WL_T_REQ:
		return AP_WinLogicReq(wl, env, (int)n->a, (int)n->b, (int)n->c);
	case AP_WL_T_TOKENS_NO_PURPLE:
		sum = 0;
		for (i = 35010004L; i <= 35010007L; i++)
			sum += AP_WinLogicCount(wl, env, i);
		return sum >= n->a;
	case AP_WL_T_ITEMS_SUM:
	case AP_WL_T_ITEMS_DISTINCT:
		return AP_WinLogicItemsOwned(wl, env, n) >= n->a;
	case AP_WL_T_CAP:
		return AP_WinLogicCap(wl, env, (int)n->a, (int)n->b);
	case AP_WL_T_STATCAP:
		return AP_WinLogicStatCap(wl, env, (int)n->a, (int)n->b, (int)n->c);
	case AP_WL_T_BOSSES:
		return env->bosses_won(env->user) >= n->a;
	case AP_WL_T_FAMILIES:
	{
		long held = 0;
		int f, k;
		for (f = 0; f < wl->family_count; f++)
			for (k = 0; k < wl->family_len[f]; k++)
				if (AP_WinLogicCount(wl, env, wl->ids[wl->family_first[f] + k]) >= 1)
				{
					held++;
					break;
				}
		return held >= n->a;
	}
	case AP_WL_T_REF:
		return AP_WinLogicInLogic(wl, env, (int)n->b, depth + 1);
	}
	return 0;
}

// in_logic(L) = eval(regions[checks[L].region]) AND eval(checks[L].rule)
static inline int AP_WinLogicInLogic(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                     int checkIndex, int depth)
{
	const AP_WinLogicCheck *c;
	if (checkIndex < 0 || checkIndex >= wl->check_count)
		return 0;
	c = &wl->checks[checkIndex];
	return AP_WinLogicEval(wl, env, wl->region_root[c->region], depth) &&
	       AP_WinLogicEval(wl, env, c->rule, depth);
}

// ── The stakes decision ─────────────────────────────────────────────────────
enum
{
	AP_WS_WHY_STAKES = 0,       // an open, in-logic win: the race counts
	AP_WS_WHY_NO_BLOCK,         // no win_logic block: 0.2.3, counts
	AP_WS_WHY_INVALID,          // invalid block: 0.2.3, counts
	AP_WS_WHY_NEWER,            // newer block version: 0.2.3, counts
	AP_WS_WHY_UNRELIABLE,       // inputs untrustworthy: 0.2.3, counts
	AP_WS_WHY_COLLECTED,        // every win entry already collected: exempt
	AP_WS_WHY_OUT_OF_LOGIC,     // every open win entry out of logic: exempt
	AP_WS_WHY_COLLECTED_OR_OUT, // some collected, the rest out of logic: exempt
	AP_WS_WHY_NO_ENTRY          // the race's win set has no entry: exempt
};

typedef struct
{
	int stakes;
	int why;
	long code; // the deciding open in-logic code when stakes via logic, else -1
} AP_WinStakes;

static inline const char *AP_WinStakesWhyText(int why)
{
	switch (why)
	{
	case AP_WS_WHY_STAKES:           return "win open and in logic";
	case AP_WS_WHY_NO_BLOCK:         return "seed has no win_logic block, 0.2.3 rule";
	case AP_WS_WHY_INVALID:          return "win_logic block invalid, 0.2.3 rule";
	case AP_WS_WHY_NEWER:            return "win_logic block newer than this client, 0.2.3 rule";
	case AP_WS_WHY_UNRELIABLE:       return "received-item tally overflowed, 0.2.3 rule";
	case AP_WS_WHY_COLLECTED:        return "win already collected";
	case AP_WS_WHY_OUT_OF_LOGIC:     return "win out of logic";
	case AP_WS_WHY_COLLECTED_OR_OUT: return "wins collected or out of logic";
	case AP_WS_WHY_NO_ENTRY:         return "race has no win check in this seed";
	}
	return "?";
}

static inline AP_WinStakes AP_WinStakesDecide(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
                                              const long *winSet, int n)
{
	AP_WinStakes r;
	int i, entries = 0, collected = 0, outOfLogic = 0;

	r.stakes = 1;
	r.code = -1;
	if (wl == 0 || wl->state != AP_WL_VALID)
	{
		r.why = (wl == 0 || wl->state == AP_WL_ABSENT) ? AP_WS_WHY_NO_BLOCK
		      : wl->state == AP_WL_NEWER                ? AP_WS_WHY_NEWER
		                                                : AP_WS_WHY_INVALID;
		return r;
	}
	if (env->unreliable)
	{
		r.why = AP_WS_WHY_UNRELIABLE;
		return r;
	}
	for (i = 0; i < n; i++)
	{
		int idx = AP_WinLogicFindCheck(wl, winSet[i]);
		// A hint row is never a win (SCHEMA.md 2026-11-03): since A3-37b every
		// seed exports one for every non-win location, and a race whose win
		// code has only a hint row keeps the stakes it had without that row.
		if (idx < 0 || wl->checks[idx].kind == AP_WL_KIND_HINT)
			continue;
		entries++;
		if (env->collected(env->user, winSet[i]))
		{
			collected++;
			continue;
		}
		if (AP_WinLogicInLogic(wl, env, idx, 0))
		{
			r.why = AP_WS_WHY_STAKES;
			r.code = winSet[i];
			return r;
		}
		outOfLogic++;
	}
	r.stakes = 0;
	if (entries == 0)
		r.why = AP_WS_WHY_NO_ENTRY;
	else if (outOfLogic == 0)
		r.why = AP_WS_WHY_COLLECTED;
	else if (collected == 0)
		r.why = AP_WS_WHY_OUT_OF_LOGIC;
	else
		r.why = AP_WS_WHY_COLLECTED_OR_OUT;
	return r;
}

// ── Which locations are "the win" of the race being started ─────────────────
// The codes native itself sends for that race's win (SCHEMA.md "Kinds and race
// modes", ticket 01). Facts are read from the engine by ap_win_logic.c; retail
// AdvProgress bits go through bitCode (AP_LookupLocationCode in production, the
// generated AP_LOCATION_TABLE in harnesses).
enum
{
	AP_WS_MODE_NONE = 0,
	AP_WS_MODE_TROPHY,
	AP_WS_MODE_RELIC,
	AP_WS_MODE_CTR,
	AP_WS_MODE_BOSS,
	AP_WS_MODE_GEM_CUP,
	AP_WS_MODE_CRYSTAL
};

typedef struct
{
	int adventure;
	int boss;       // IS_BOSS_RACE
	int bossID;     // 0..3 key bosses, 4 Oxide first, 5 Oxide final
	int cup;        // ADVENTURE_CUP
	int cupID;      // 0..4
	int cupCustom;  // the cup is redirected to the custom track (one race)
	int relic;      // RELIC_RACE
	int token;      // TOKEN_RACE (CTR Token Challenge)
	int crystal;    // CRYSTAL_CHALLENGE
	int levelID;
	int cortex;     // Cortex Vortex pad track on screen
	int trial;      // AP_TrialTrackConfigured(levelID)
	long trialTrophy, trialCtr;   // trial-track direct codes (-1 absent)
	long cortexCodes[5];          // trophy, sapphire, gold, platinum, CTR (-1 absent)
	long customTrophy, customCtr; // custom-slot direct codes (-1 absent)
	long cupSweep; // #246: an independent four-first-place Cup win check
} AP_WinRaceFacts;

#define AP_WS_WINSET_MAX 3

// AdvProgress bit layout (namespace_Memcard.h), restated so this stays engine-free.
#define AP_WS_BIT_TROPHY    0x06
#define AP_WS_BIT_SAPPHIRE  0x16
#define AP_WS_BIT_RELIC_STRIDE 0x12
#define AP_WS_BIT_CTR_TOKEN 0x4c
#define AP_WS_BIT_BOSS_KEY  0x5e
#define AP_WS_BIT_GEM       0x6a
#define AP_WS_BIT_PURPLE_TOKEN 0x6f
#define AP_WS_BIT_OXIDE_FIRST  115
#define AP_WS_BIT_OXIDE_SECOND 116

// Crystal arena LevelID -> purple-token reward offset (R232.battleTrackArr,
// indexed LevelID - 18): Nitro Court 18 -> 3, Rampage Ruins 19 -> 1, Skull Rock
// 21 -> 0, Rocky Road 23 -> 2.
static inline int AP_WinCrystalOffset(int levelID)
{
	switch (levelID)
	{
	case 18: return 3;
	case 19: return 1;
	case 21: return 0;
	case 23: return 2;
	}
	return -1;
}

static inline int AP_WinSetPush(long *out, int n, long code)
{
	if (code > 0 && n < AP_WS_WINSET_MAX)
		out[n++] = code;
	return n;
}

// Fills out[] with the race's win set and returns its size; *mode names the
// race mode for the log. 0 entries means "no win identified".
static inline int AP_WinSetResolve(const AP_WinRaceFacts *f, long (*bitCode)(int bit),
                                   long *out, int *mode)
{
	int n = 0, t, L = f->levelID;

	*mode = AP_WS_MODE_NONE;
	if (!f->adventure)
		return 0;
	if (f->boss)
	{
		*mode = AP_WS_MODE_BOSS;
		if (f->bossID >= 0 && f->bossID < 4)
			return AP_WinSetPush(out, n, bitCode(AP_WS_BIT_BOSS_KEY + f->bossID));
		if (f->bossID == 4)
			return AP_WinSetPush(out, n, bitCode(AP_WS_BIT_OXIDE_FIRST));
		if (f->bossID == 5)
			return AP_WinSetPush(out, n, bitCode(AP_WS_BIT_OXIDE_SECOND));
		return 0;
	}
	if (f->crystal)
	{
		int off = AP_WinCrystalOffset(L);
		*mode = AP_WS_MODE_CRYSTAL;
		return off < 0 ? 0 : AP_WinSetPush(out, n, bitCode(AP_WS_BIT_PURPLE_TOKEN + off));
	}
	if (f->cup)
	{
		*mode = AP_WS_MODE_GEM_CUP;
		if (f->cupCustom)
			return AP_WinSetPush(out, n, f->token ? f->customCtr : f->customTrophy);
		if (f->cupID < 0 || f->cupID > 4)
			return 0;
		return AP_WinSetPush(out, AP_WinSetPush(out,n,bitCode(AP_WS_BIT_GEM+f->cupID)),f->cupSweep);
	}
	if (f->relic)
	{
		*mode = AP_WS_MODE_RELIC;
		if (f->cortex)
		{
			for (t = 0; t < 3; t++)
				n = AP_WinSetPush(out, n, f->cortexCodes[1 + t]);
			return n;
		}
		if (L < 0 || L > 17)
			return 0;
		for (t = 0; t < 3; t++)
			n = AP_WinSetPush(out, n, bitCode(AP_WS_BIT_SAPPHIRE + AP_WS_BIT_RELIC_STRIDE * t + L));
		return n;
	}
	*mode = f->token ? AP_WS_MODE_CTR : AP_WS_MODE_TROPHY;
	if (f->cortex)
		return AP_WinSetPush(out, n, f->token ? f->cortexCodes[4] : f->cortexCodes[0]);
	if (f->trial)
		return AP_WinSetPush(out, n, f->token ? f->trialCtr : f->trialTrophy);
	if (L < 0 || L > 15)
		return 0;
	return AP_WinSetPush(out, n, bitCode((f->token ? AP_WS_BIT_CTR_TOKEN : AP_WS_BIT_TROPHY) + L));
}

static inline const char *AP_WinModeName(int mode)
{
	switch (mode)
	{
	case AP_WS_MODE_TROPHY:  return "Trophy Race";
	case AP_WS_MODE_RELIC:   return "Relic Race";
	case AP_WS_MODE_CTR:     return "CTR Token Challenge";
	case AP_WS_MODE_BOSS:    return "Boss Race";
	case AP_WS_MODE_GEM_CUP: return "Gem Cup";
	case AP_WS_MODE_CRYSTAL: return "Crystal Challenge";
	}
	return "unidentified race";
}

// ── When stakes are decided (ticket 04: at race start) ──────────────────────
// One decision per race attempt, fixed at its level start. A Gem Cup decides
// once when the cup is entered from the hub (its first leg) and keeps that
// decision for every leg, a leg restart and the cup result. A hub, menu or
// other non-race load forgets both.
enum
{
	AP_WS_NEED_NONE = 0,
	AP_WS_NEED_RACE = 1,
	AP_WS_NEED_CUP  = 2
};

typedef struct
{
	int raceValid;
	AP_WinStakes race;
	int cupValid;
	AP_WinStakes cup;
	int cupArmed; // entered a cup from the hub; its first leg decides
	// Seed and slot the decisions above belong to (AP_WinStakesConnect), as a
	// 64-bit hash of the full names. Names are never truncated for this.
	int identValid;
	unsigned long long ident;
} AP_WinStakesLatch;

static inline void AP_WinStakesLatchReset(AP_WinStakesLatch *l)
{
	l->raceValid = 0;
	l->cupValid = 0;
	l->cupArmed = 0;
}

// A fresh slot connect (the ReceivedItems reset). A reconnect to the same seed
// and slot keeps the race-start decision, so a dropped connection mid-race does
// not change the stakes. Any other connect (another slot, another seed, a
// server switch to another room) or an unknown identity forgets every decision:
// the previous seed's stakes must never apply to this seed's loss. Returns 1
// when the decisions were forgotten.
// FNV-1a over the seed name, a separator no name contains, and the slot name.
// Returns 0 when either name is unknown. Feeds the full strings, so two long
// names that share a prefix still differ.
static inline int AP_WinStakesIdentHash(const char *seed, const char *slot, unsigned long long *out)
{
	unsigned long long h = 14695981039346656037ULL;
	const unsigned char *p;

	if (!seed || !seed[0] || !slot || !slot[0])
		return 0;
	for (p = (const unsigned char *)seed; *p; p++)
		h = (h ^ *p) * 1099511628211ULL;
	h = (h ^ 0x1f) * 1099511628211ULL;
	for (p = (const unsigned char *)slot; *p; p++)
		h = (h ^ *p) * 1099511628211ULL;
	*out = h;
	return 1;
}

// Same as AP_WinStakesConnect for an identity hash already computed from the
// full names (identValid 0 = unknown identity, which always forgets).
static inline int AP_WinStakesConnectHash(AP_WinStakesLatch *l, int identValid, unsigned long long ident)
{
	if (identValid && l->identValid && l->ident == ident)
		return 0;
	AP_WinStakesLatchReset(l);
	l->identValid = identValid;
	l->ident = identValid ? ident : 0;
	return 1;
}

static inline int AP_WinStakesConnect(AP_WinStakesLatch *l, const char *seed, const char *slot)
{
	unsigned long long id = 0;
	int ok = AP_WinStakesIdentHash(seed, slot, &id);
	return AP_WinStakesConnectHash(l, ok, id);
}

static inline void AP_WinStakesCupEntered(AP_WinStakesLatch *l)
{
	l->cupArmed = 1;
	l->cupValid = 0;
}

// Level start. isRace: an adventure racing level (track, arena challenge, boss);
// isCup: a Gem Cup leg. Returns which decision the caller must make now.
static inline int AP_WinStakesLevelStart(AP_WinStakesLatch *l, int isRace, int isCup)
{
	l->raceValid = 0;
	if (!isRace)
	{
		l->cupValid = 0;
		return AP_WS_NEED_NONE;
	}
	if (isCup)
		return (l->cupArmed || !l->cupValid) ? AP_WS_NEED_CUP : AP_WS_NEED_NONE;
	l->cupValid = 0;
	return AP_WS_NEED_RACE;
}

static inline void AP_WinStakesRecord(AP_WinStakesLatch *l, int need, AP_WinStakes s)
{
	if (need == AP_WS_NEED_CUP)
	{
		l->cup = s;
		l->cupValid = 1;
		l->cupArmed = 0;
	}
	else if (need == AP_WS_NEED_RACE)
	{
		l->race = s;
		l->raceValid = 1;
	}
}

// The decision a loss event uses. Returns 0 when none was made at race start
// (for example the slot connected mid-race); the caller then decides late.
static inline int AP_WinStakesCurrent(const AP_WinStakesLatch *l, int inCup, AP_WinStakes *out)
{
	if (inCup ? !l->cupValid : !l->raceValid)
		return 0;
	*out = inCup ? l->cup : l->race;
	return 1;
}

#ifdef __cplusplus
}
#endif

// ── Production glue (ap_win_logic.c, C unity build) ─────────────────────────
#if defined(CTR_AP) && !defined(AP_WIN_LOGIC_FREESTANDING_ONLY)
#ifdef __cplusplus
extern "C" {
#endif
struct GameTracker;
// ReceivedItems drain and its per-connect reset (ap_hooks.c).
// On a fresh connect the tally resets and the stakes latch is checked against
// the connected seed and slot (AP_WinStakesConnect).
void AP_WinLogicTallyReset(void);
void AP_WinLogicTallyItem(long long itemId, long long location, unsigned flags);
// Every receipt, including non-gate items, and the per-connect tally reset.
unsigned AP_LocationTallyRevision(void);
// Current exported reachability, including the region and location rule.
int AP_LocationInLogic(long long code);
// The same question as three answers (AP_PAD_LOGIC_*, ap_pad_logic_look.h): in
// logic, out of logic, or no usable logic entry for the code.
int AP_LocationLogicState(long long code);
AP_WinLogicEnv AP_LocationLogicEnv(void);
// Cup entry from the hub (AP_CupEnterFromHub) arms the cup decision.
void AP_WinStakesOnCupEnter(void);
// Every level start (AP_RaceAttempt_OnLevelStart): decide the race's stakes.
void AP_WinStakesOnLevelStart(struct GameTracker *gGT, int racingLevel);
// A race_loss send is about to go out. Returns 1 to send, 0 when the race is
// exempt (and logs why). inCup: the event belongs to a Gem Cup.
int AP_WinStakesAllowLossSend(struct GameTracker *gGT, int inCup, const char *cause);
#ifdef __cplusplus
}
#endif
#endif

#endif // AP_WIN_LOGIC_H
