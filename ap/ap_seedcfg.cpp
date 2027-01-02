// Per-seed slot_data parser for CTR-Native (Phase 2-MVP).
//
// Compiled in the same isolated C++17 static lib as ap_net.cpp (see the CTR_AP
// block in CMakeLists.txt), so nlohmann/json never leaks into the C unity build.
// ap_net.cpp's slot-connected handler calls ap_seedcfg_parse_json(); the C gate
// sites read the resulting ctr_cfg through the C API in ap_seedcfg.h.
//
// CONTRACT (§0): apclientpp surfaces slot_data as nlohmann::json. Integer object
// keys round-trip as JSON *strings*, so warp_pad_map / warp_pad_unlock keys are
// parsed with std::stoi. All type/mode/count values are RESOLVED integers
// (the apworld did all mode logic) -- native never re-derives. schema_version is
// written LAST so a partial parse never flips ctr_cfg_active() true.

#include "ap_seedcfg.h"
#include "ap_relic_perfect.h"
#include "ap_win_logic.h"
#include "ap_trap_items.h"
#include "ap_named_blocks.h"
#include "ap_hit_boss_shuffle.h"
#include "ap_roster_swap.h"

#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

extern "C"
{
	ctr_seed_config ctr_cfg = {0};
	AP_CrystalChecks ctr_crystal_checks = {0};
    AP_CupSweepConfig ctr_cup_sweeps = {0};
    AP_WumpaShopConfig ctr_wumpa_shop = {0};
}

// Cached vanilla Gem Cup leg table (issue #166), pushed in once at boot by the C
// side via ctr_cfg_set_vanilla_cup_legs (this isolated C++ lib has no access to
// `data`). ctr_cfg.gem_cup_legs is reset FROM this cache on every parse (the
// identity default), and ctr_cfg_cup_leg falls back to it directly when
// slot_data is inactive. s_ready guards the pre-boot-call window defensively;
// in practice ap_hooks.c seeds this on frame 1, long before a connect (and
// therefore a parse) is possible.
// The last slot_data a parse accepted, with every value it produced. A server
// sends the same block on each reconnect, and reading it takes about two frames
// of time. The values are copied rather than left in place because play writes
// into them: a replayed time crate upgrade counts up from this state again.
struct AcceptedSlot
{
	nlohmann::json slot_data;
	ctr_seed_config cfg;
	AP_CrystalChecks crystal_checks;
	AP_CupSweepConfig cup_sweeps;
	AP_WumpaShopConfig wumpa_shop;
	AP_TrapIdentityTable trap_identities;
	AP_BossEncounters boss_encounters;
};
static std::unique_ptr<AcceptedSlot> s_accepted;

static int s_vanilla_cup_legs[5][4];
static int s_vanilla_cup_legs_ready = 0;

extern "C" void ctr_cfg_set_vanilla_cup_legs(const int *legs)
{
	for (int c = 0; c < 5; c++)
		for (int l = 0; l < 4; l++)
			s_vanilla_cup_legs[c][l] = legs[c * 4 + l];
	s_vanilla_cup_legs_ready = 1;
	s_accepted.reset(); // the parse starts from this table
}

extern "C" void AP_LogLine(const char *msg);

// [AP CFG] output channel: stderr for a live/redirected capture AND ctr-ap.log
// so a support bundle from a normally-launched game (no stderr anywhere) still
// carries the seed's parsed tables and parse warnings. Format strings must end
// in \n, matching AP_LogLine's convention.
static void ap_cfg_log(const char *fmt, ...)
{
	char buf[320];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	std::fputs(buf, stderr);
	AP_LogLine(buf);
}

// The placement table is owned by the C game side and may be replaced by an
// external file after slot_data is parsed. Remember the wire counts here and
// compare only when that table is read. -1 means this LevelID has no guard.
static int s_box_warned_count[CTR_CFG_BOX_TRACK_COUNT];
static unsigned int s_seedcfg_parse_revision;
// Diagnostic labels only; LevelID remains the wire identity used for policy.
static const char *const s_box_track_names[CTR_CFG_BOX_TRACK_COUNT] = {
	"DINGO_CANYON", "DRAGON_MINES", "BLIZZARD_BLUFF", "CRASH_COVE",
	"TIGER_TEMPLE", "PAPU_PYRAMID", "ROO_TUBES", "HOT_AIR_SKYWAY",
	"SEWER_SPEEDWAY", "MYSTERY_CAVES", "CORTEX_CASTLE", "N_GIN_LABS",
	"POLAR_PASS", "OXIDE_STATION", "COCO_PARK", "TINY_ARENA",
	"SLIDE_COLISEUM", "TURBO_TRACK"
};

extern "C" unsigned int ctr_cfg_parse_revision(void)
{
	return s_seedcfg_parse_revision;
}

// Contract 7e: each retail track has at most 15 authored boxes (AP_BOX_SLOTS_PER_TRACK).
#define CTR_CFG_BOX_COUNT_MAX 15

extern "C" int ctr_cfg_box_placement_valid(int levelID, int nativeCount)
{
	if (levelID < 0 || levelID >= CTR_CFG_BOX_TRACK_COUNT)
		return 0;
	if (ctr_cfg.box_placement_state < 0)
		return 0;
	int expected = ctr_cfg.box_placement_counts[levelID];
	if (expected < 0 || expected == nativeCount)
		return 1;
	ctr_cfg.box_placement_refused = 1;
	if (s_box_warned_count[levelID] != nativeCount)
	{
		ap_cfg_log("[AP CFG] item_box_checks: %s (LevelID %d) placement count mismatch (seed %d, native %d); item-box checks disabled on this track\n",
		           s_box_track_names[levelID], levelID, expected, nativeCount);
		s_box_warned_count[levelID] = nativeCount;
	}
	return 0;
}

// §0 available-items bound table, indexed by type code (0..5). Defensive clamp
// so a malformed/oversized count can never make a pad unsolvable native-side,
// even though the apworld already bounds these. Index 0 (none) is unused.
static const int CTR_REQ_AVAIL[6] = {
    0,  // 0 none
    16, // 1 trophies
    4,  // 2 keys
    4,  // 3 tokens (per colour)
    18, // 4 sapphire
    1   // 5 gems (per colour)
};

// A warp_pad_map / gem_cup_map VALUE is a destination LevelID. slot_data v3 opens
// the destination shuffle to the full ID space in BOTH directions, so the legal
// set is the dense pads 0..27 PLUS the five cup LevelIDs 100..104. A value outside
// this set is a malformed/forward-incompatible entry and is dropped (the pad keeps
// its identity destination), never clamped into a wrong track.
static int ctr_valid_dest(int v)
{
	return (v >= 0 && v < CTR_CFG_PAD_COUNT) || (v >= 100 && v <= 104);
}

// Schema 15: the Cortex Vortex pad track is the virtual destination 110. It is
// a legal map/leg value only while ctr_options.cortex_vortex_track is on. When
// the option is on but the block is refused, 110 is still stored: the pad that
// hosts it then refuses entry, which is the fail-closed answer. Dropping 110
// back to identity would load the dropped destination, whose checks this seed
// removed.
static int ctr_valid_dest_or_cortex(int v)
{
	return ctr_valid_dest(v) ||
	       (v == CTR_CFG_CORTEX_DEST && ctr_cfg.cortex_track.option);
}

static int json_int(const nlohmann::json &j, const char *key, int dflt)
{
	auto it = j.find(key);
	if (it == j.end() || it->is_null())
		return dflt;
	try
	{
		if (it->is_boolean())
			return it->get<bool>() ? 1 : 0;
		return it->get<int>();
	}
	catch (...)
	{
		return dflt;
	}
}

// ── hit_character_encounters strict admission (schema 16, ticket 05) ────────
//
// Unlike the tolerant additive blocks above, this block is REQUIRED when
// ctr_options.hit_character is true: a client that cannot fully honour it must
// refuse the seed rather than run 16 live checks it cannot dispatch. Every
// field is type-exact (a JSON boolean is never an integer, and vice versa),
// every list is bounded and duplicate-free, and every identity is canonical.
//
// Refusal is reported through ctr_cfg.seed_rejected + the bounded reason; the
// caller leaves schema_version at 0 (whole config inactive) and the network
// layer refuses admission. A disabled scalar or a legacy seed with neither the
// scalar nor the block is inert, never a rejection.
static void hit_reject(const char *fmt, ...)
{
	ctr_cfg.seed_rejected = 1;
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(ctr_cfg.seed_reject_reason, sizeof ctr_cfg.seed_reject_reason, fmt, ap);
	va_end(ap);
	ap_cfg_log("[AP CFG] *** seed rejected: %s ***\n", ctr_cfg.seed_reject_reason);
}

// Exact integer. nlohmann's is_number_integer() is false for a boolean, so a
// bool is rejected here without a special case (the brief's "bool invalid").
static int hit_int(const nlohmann::json &v, long long *out)
{
	if (!v.is_number_integer())
		return 0;
	if (v.is_number_unsigned())
	{
		const unsigned long long u = v.get<unsigned long long>();
		if (u > 0x7FFFFFFFull)
			return 0;
		*out = (long long)u;
		return 1;
	}
	*out = v.get<long long>();
	return 1;
}

static int hit_int_eq(const nlohmann::json &v, long long want)
{
	long long got;
	return hit_int(v, &got) && got == want;
}

static int hit_u32(const nlohmann::json &v, unsigned int *out)
{
	if (!v.is_number_integer())
		return 0;
	if (v.is_number_unsigned())
	{
		const unsigned long long u = v.get<unsigned long long>();
		if (u > 0xFFFFFFFFull)
			return 0;
		*out = (unsigned int)u;
		return 1;
	}
	const long long s = v.get<long long>();
	if (s < 0 || s > 0xFFFFFFFFll)
		return 0;
	*out = (unsigned int)s;
	return 1;
}

static int hit_engine_id(const nlohmann::json &v, int *out)
{
	long long got;
	if (!hit_int(v, &got) || got < 0 || got > 15)
		return 0;
	*out = (int)got;
	return 1;
}

static int hit_positive_code(const nlohmann::json &v, long *out)
{
	long long got;
	if (!hit_int(v, &got) || got <= 0 || got > 0x7FFFFFFFll)
		return 0;
	*out = (long)got;
	return 1;
}

// Canonical decimal object key: no sign, no leading zero, value in [lo,hi].
static int hit_key(const std::string &key, int lo, int hi, int *out)
{
	if (key.empty() || (key.size() > 1 && key[0] == '0'))
		return 0;
	long long v = 0;
	for (char c : key)
	{
		if (c < '0' || c > '9')
			return 0;
		v = v * 10 + (c - '0');
		if (v > hi)
			return 0;
	}
	if (v < lo)
		return 0;
	*out = (int)v;
	return 1;
}

// Approved unlock triggers, keyed by guest engine id 8..15: kind + exact win
// set. A trigger for any other guest, a different kind, a missing/duplicate win
// code, or an empty list is refused.
typedef struct
{
	int  kind;
	int  count;
	long wins[2];
} hit_approved_trigger;
static const hit_approved_trigger kHitTriggers[CTR_CFG_HIT_TRIGGER_COUNT] = {
	{CTR_CFG_HIT_KIND_BOSS,  1, {35011103, 0}},        // guest 8  Pinstripe
	{CTR_CFG_HIT_KIND_BOSS,  1, {35011101, 0}},        // guest 9  Papu Papu
	{CTR_CFG_HIT_KIND_BOSS,  1, {35011100, 0}},        // guest 10 Ripper Roo
	{CTR_CFG_HIT_KIND_BOSS,  1, {35011102, 0}},        // guest 11 Komodo Joe
	{CTR_CFG_HIT_KIND_TRACK, 2, {35016200, 35016201}}, // guest 12 N. Tropy
	{CTR_CFG_HIT_KIND_TRACK, 2, {35011008, 35011010}}, // guest 13 Penta Penguin
	{CTR_CFG_HIT_KIND_TRACK, 2, {35011000, 35011003}}, // guest 14 Fake Crash
	{CTR_CFG_HIT_KIND_BOSS,  2, {35011104, 35011105}}, // guest 15 Nitros Oxide
};

// The fixed Key fallback count per guest (block schema 3, index guest - 8). The
// counts are a frozen table, not a per-seed roll: an entry that disagrees means
// the apworld and this client do not share one ruling, which is refused rather
// than silently seated at the wrong Key count. The four boss guests (8..11)
// always have their own boss race and must never carry a fallback, so their
// entry is 0 and any `fallback_keys` on them is refused.
static const int kHitFallbackKeys[CTR_CFG_HIT_TRIGGER_COUNT] = {
	0, // guest 8  Pinstripe     (boss race)
	0, // guest 9  Papu Papu     (boss race)
	0, // guest 10 Ripper Roo    (boss race)
	0, // guest 11 Komodo Joe    (boss race)
	3, // guest 12 N. Tropy
	2, // guest 13 Penta Penguin
	1, // guest 14 Fake Crash
	4, // guest 15 Nitros Oxide
};

// The Key fallback on a content-plan room (#133 PR 4d, apworld
// hit_character.CONTENT_PLAN_FALLBACK_KEYS). A content plan has no boss
// encounters yet (#133 PR 6), so the four boss guests have no boss race and
// join through Keys too, in the retail boss order. The other four keep the
// normal table.
static const int kHitContentFallbackKeys[CTR_CFG_HIT_TRIGGER_COUNT] = {
	4, // guest 8  Pinstripe
	2, // guest 9  Papu Papu
	1, // guest 10 Ripper Roo
	3, // guest 11 Komodo Joe
	3, // guest 12 N. Tropy
	2, // guest 13 Penta Penguin
	1, // guest 14 Fake Crash
	4, // guest 15 Nitros Oxide
};

// Canonical boss-win keys, in the order boss_identity[] stores them.
static const long kHitBossKeys[CTR_CFG_HIT_BOSS_COUNT] = {
	35011100, 35011101, 35011102, 35011103, 35011104, 35011105,
};

// The retail encounter identity for each canonical boss-win key. The contract
// (Wire fields, `bosses`) says "Current native retail encounters must match it";
// a future randomized-boss ticket may substitute a resolved identity, but today
// a mismatch is refused rather than run with apworld logic and native dispatch
// disagreeing about who appears. Engine ids from namespace_Vehicle.h:
// PINSTRIPE 8, PAPU_PAPU 9, RIPPER_ROO 10, KOMODO_JOE 11, NITROS_OXIDE 15.
static const int kHitBossIdentity[CTR_CFG_HIT_BOSS_COUNT] = {
	10, // RIPPER_ROO,   35011100 Ripper Roo Garage: Boss Race
	9,  // PAPU_PAPU,    35011101 Papu Papu Garage: Boss Race
	11, // KOMODO_JOE,   35011102 Komodo Joe Garage: Boss Race
	8,  // PINSTRIPE,    35011103 Pinstripe Garage: Boss Race
	15, // NITROS_OXIDE, 35011104 N. Oxide's Challenge: Boss Race
	15, // NITROS_OXIDE, 35011105 N. Oxide's Final Challenge: Boss Race
};

// One destination's {"order": [16 ids]} object: exactly the one key, and the
// order a permutation of all sixteen engine ids, kept in wire order verbatim.
static int hit_parse_order(const nlohmann::json &v, ctr_hit_order *out)
{
	if (!v.is_object() || v.size() != 1)
		return 0;
	auto o = v.find("order");
	if (o == v.end() || !o->is_array() || o->size() != CTR_CFG_HIT_CHARACTER_COUNT)
		return 0;
	int seen[CTR_CFG_HIT_CHARACTER_COUNT] = {0};
	int n = 0;
	for (const auto &e : *o)
	{
		int id;
		if (!hit_engine_id(e, &id) || seen[id])
			return 0;
		seen[id] = 1;
		out->ids[n++] = id;
	}
	return n == CTR_CFG_HIT_CHARACTER_COUNT;
}

// Returns 1 when the seed is admissible (feature on under a valid global schema
// with a valid block; or feature data absent/disabled = legacy). Returns 0 with
// ctr_cfg.seed_rejected set when a present REQUIRED feature cannot be honoured.
// Never writes schema_version.
//
// Runs BEFORE any legacy early return: a present top-level block is feature data
// and must be validated even when ctr_options is absent or carries
// schema_version 0. "Compatible legacy" means the feature data is ABSENT, never
// that a present required block is bypassed by the legacy path.
// `contentPlan` selects the content-plan fallback table (#133 PR 4d); the
// content-plan parser calls this after the plan itself is admitted.
static int parse_hit_character(const nlohmann::json &j, bool contentPlan = false)
{
	// J03 (decision 9): with boss opponent shuffle, the boss-win identities and
	// guest unlock wins follow the drawn racers, and every guest may fall back
	// to Keys (the content-plan table). The boss record is parsed first; on a
	// content plan (J11) the plan's encounters fill it before this runs.
	const int bossShuffled = AP_HitBossShuffleActive(&ctr_boss_encounters);
	int bossIdent[AP_HIT_BOSS_CODES];
	int bossSeats[AP_HIT_BOSS_CODES];
	for (int i = 0; i < AP_HIT_BOSS_CODES; i++)
		bossIdent[i] = kHitBossIdentity[i];
	if (bossShuffled)
		AP_HitBossIdentity(&ctr_boss_encounters, bossIdent);
	// The triggers follow who a code seats: N. Oxide's codes seat nobody on a
	// shuffled seed without his races (fixes 2026-11-02).
	for (int i = 0; i < AP_HIT_BOSS_CODES; i++)
		bossSeats[i] = bossIdent[i];
	if (bossShuffled)
		AP_HitBossSeats(&ctr_boss_encounters, bossSeats);
	const int *fallbackTable = (contentPlan || bossShuffled) ? kHitContentFallbackKeys : kHitFallbackKeys;
	// The scalar only exists inside a real ctr_options object, so an absent
	// ctr_options means an absent scalar (legacy), not a malformed one.
	const nlohmann::json *opt = NULL;
	if (j.is_object())
	{
		auto optIt = j.find("ctr_options");
		if (optIt != j.end() && optIt->is_object())
			opt = &(*optIt);
	}

	int enabled = 0;
	if (opt != NULL)
	{
		auto sc = opt->find("hit_character");
		if (sc != opt->end())
		{
			if (!sc->is_boolean())
			{
				hit_reject("ctr_options.hit_character is present but not a boolean");
				return 0;
			}
			enabled = sc->get<bool>() ? 1 : 0;
		}
	}
	ctr_cfg.hit.enabled = enabled;

	int seen = 0;
	const nlohmann::json *blk = NULL;
	if (j.is_object())
	{
		auto blkIt = j.find("hit_character_encounters");
		if (blkIt != j.end())
		{
			seen = 1;
			blk = &(*blkIt);
		}
	}
	ctr_cfg.hit.seen = seen;

	if (!seen)
	{
		if (enabled)
		{
			hit_reject("hit_character is enabled but hit_character_encounters is absent");
			return 0;
		}
		return 1; // disabled or legacy absence -> feature inert
	}

	// The block is present. The scalar must have enabled it -- a present block
	// with the scalar false/absent is contradictory, and a present null block is
	// malformed rather than absent.
	if (!enabled)
	{
		hit_reject("hit_character_encounters is present but hit_character is not true");
		return 0;
	}

	// An ENABLED feature requires an actual integer global schema >= 16 (the
	// emitter's global boundary). Absent / bool / non-integer / pre-16 global
	// schema refuses, so a valid block can never stay active under schema 0. A
	// future global schema >= 16 is allowed when the block schema is known.
	{
		int globalSchema = 0;
		int haveSchema = 0;
		if (opt != NULL)
		{
			auto sc = opt->find("schema_version");
			if (sc != opt->end() && sc->is_number_integer())
			{
				long long v = 0;
				if (hit_int(*sc, &v) && v >= 0 && v <= 0x7FFFFFFFll)
				{
					globalSchema = (int)v;
					haveSchema = 1;
				}
			}
		}
		if (!haveSchema || globalSchema < 16)
		{
			hit_reject("hit_character is enabled but the global schema is not an integer >= 16");
			return 0;
		}
	}

	if (blk->is_null())
	{
		hit_reject("hit_character_encounters is null");
		return 0;
	}
	if (!blk->is_object())
	{
		hit_reject("hit_character_encounters is not an object");
		return 0;
	}
	const nlohmann::json &b = *blk;
	// A content-plan room may carry `content_cups` (#133 PR 5b): one order per
	// cup of the plan. The content-plan parser checks its keys against the
	// plan's cups; a normal room never carries it.
	const int hasContentCups = (contentPlan && b.is_object() && b.contains("content_cups")) ? 1 : 0;
	if ((int)b.size() != 7 + hasContentCups)
	{
		hit_reject("hit_character_encounters has %d keys, expected 7", (int)b.size() - hasContentCups);
		return 0;
	}
	static const char *kTopKeys[7] = {"schema",     "locations", "policy", "tracks",
	                                  "cups",       "unlock_triggers", "bosses"};
	for (int i = 0; i < 7; i++)
		if (b.find(kTopKeys[i]) == b.end())
		{
			hit_reject("hit_character_encounters is missing '%s'", kTopKeys[i]);
			return 0;
		}

	ctr_hit_encounters h;
	std::memset(&h, 0, sizeof h);
	h.enabled = enabled;
	h.seen = 1;

	// Two block schemas are admissible: 2 (alpha2 rooms, no Key fallback) and 3
	// (the fallback shape). Anything else, schema 1 included, refuses the seed.
	{
		long long bs = 0;
		if (!hit_int(b["schema"], &bs) || bs < CTR_CFG_HIT_BLOCK_SCHEMA_MIN ||
		    bs > CTR_CFG_HIT_BLOCK_SCHEMA_KNOWN)
		{
			hit_reject("hit_character_encounters.schema is not a known block schema "
			           "(%d or %d)",
			           CTR_CFG_HIT_BLOCK_SCHEMA_MIN, CTR_CFG_HIT_BLOCK_SCHEMA_KNOWN);
			return 0;
		}
		h.schema = (int)bs;
	}

	// locations: exactly 16 canonical engine-id keys -> 35025000+id
	{
		const auto &locs = b["locations"];
		if (!locs.is_object() || locs.size() != CTR_CFG_HIT_CHARACTER_COUNT)
		{
			hit_reject("locations must map exactly %d engine ids",
			           CTR_CFG_HIT_CHARACTER_COUNT);
			return 0;
		}
		int got[CTR_CFG_HIT_CHARACTER_COUNT] = {0};
		for (auto it = locs.begin(); it != locs.end(); ++it)
		{
			int id;
			long code;
			if (!hit_key(it.key(), 0, CTR_CFG_HIT_CHARACTER_COUNT - 1, &id) || got[id])
			{
				hit_reject("locations key '%s' is not a distinct canonical engine id",
				           it.key().c_str());
				return 0;
			}
			if (!hit_positive_code(it.value(), &code) || code != 35025000L + id)
			{
				hit_reject("locations[%d] is not the canonical code %ld", id, 35025000L + id);
				return 0;
			}
			got[id] = 1;
			h.locations[id] = code;
		}
	}

	// policy (block schema 2): seed, self_character, draw, max_guests
	{
		const auto &pol = b["policy"];
		if (!pol.is_object() || pol.size() != 4)
		{
			hit_reject("policy must have exactly seed, self_character, draw and max_guests");
			return 0;
		}
		auto seedIt = pol.find("seed");
		if (seedIt == pol.end() || !seedIt->is_number_integer() || !hit_u32(*seedIt, &h.seed))
		{
			hit_reject("policy.seed is not a uint32 integer");
			return 0;
		}
		auto selfIt = pol.find("self_character");
		if (selfIt == pol.end() || !selfIt->is_string() ||
		    selfIt->get<std::string>() != "never_seat_player")
		{
			hit_reject("policy.self_character is not never_seat_player");
			return 0;
		}
		auto drawIt = pol.find("draw");
		if (drawIt == pol.end() || !drawIt->is_string() ||
		    drawIt->get<std::string>() != "unhit_first_rotation")
		{
			hit_reject("policy.draw is not unhit_first_rotation");
			return 0;
		}
		auto mgIt = pol.find("max_guests");
		if (mgIt == pol.end() || !hit_int_eq(*mgIt, CTR_CFG_HIT_MAX_GUESTS))
		{
			hit_reject("policy.max_guests is not %d", CTR_CFG_HIT_MAX_GUESTS);
			return 0;
		}
		h.max_guests = CTR_CFG_HIT_MAX_GUESTS;
	}

	// tracks: exactly the 18 ordinary destinations 0..17
	{
		const auto &tr = b["tracks"];
		if (!tr.is_object() || tr.size() != CTR_CFG_HIT_TRACK_COUNT)
		{
			hit_reject("tracks must have exactly %d keys", CTR_CFG_HIT_TRACK_COUNT);
			return 0;
		}
		int got[CTR_CFG_HIT_TRACK_COUNT] = {0};
		for (auto it = tr.begin(); it != tr.end(); ++it)
		{
			int lid;
			if (!hit_key(it.key(), 0, CTR_CFG_HIT_TRACK_COUNT - 1, &lid) || got[lid])
			{
				hit_reject("tracks key '%s' is not a distinct canonical destination id",
				           it.key().c_str());
				return 0;
			}
			if (!hit_parse_order(it.value(), &h.tracks[lid]))
			{
				hit_reject("tracks[%d] is not {order: a permutation of 0..15}", lid);
				return 0;
			}
			got[lid] = 1;
		}
	}

	// cups: exactly the 5 cup destinations 100..104
	{
		const auto &cu = b["cups"];
		if (!cu.is_object() || cu.size() != CTR_CFG_HIT_CUP_COUNT)
		{
			hit_reject("cups must have exactly %d keys", CTR_CFG_HIT_CUP_COUNT);
			return 0;
		}
		int got[CTR_CFG_HIT_CUP_COUNT] = {0};
		for (auto it = cu.begin(); it != cu.end(); ++it)
		{
			int lid;
			if (!hit_key(it.key(), 100, 100 + CTR_CFG_HIT_CUP_COUNT - 1, &lid) || got[lid - 100])
			{
				hit_reject("cups key '%s' is not a distinct canonical cup id", it.key().c_str());
				return 0;
			}
			if (!hit_parse_order(it.value(), &h.cups[lid - 100]))
			{
				hit_reject("cups[%d] is not {order: a permutation of 0..15}", lid);
				return 0;
			}
			got[lid - 100] = 1;
		}
	}

	// content_cups (#133 PR 5b, content plans only): distinct cup name indices
	// 0..43, each {order: a permutation of 0..15}, at least one.
	if (hasContentCups)
	{
		const auto &cc = b["content_cups"];
		if (!cc.is_object() || cc.empty() || cc.size() > CTR_CFG_HIT_CONTENT_CUP_COUNT)
		{
			hit_reject("content_cups must map 1..%d cup name indices", CTR_CFG_HIT_CONTENT_CUP_COUNT);
			return 0;
		}
		for (auto it = cc.begin(); it != cc.end(); ++it)
		{
			int index;
			if (!hit_key(it.key(), 0, CTR_CFG_HIT_CONTENT_CUP_COUNT - 1, &index) ||
			    h.content_cup_present[index])
			{
				hit_reject("content_cups key '%s' is not a distinct cup name index", it.key().c_str());
				return 0;
			}
			if (!hit_parse_order(it.value(), &h.content_cups[index]))
			{
				hit_reject("content_cups[%d] is not {order: a permutation of 0..15}", index);
				return 0;
			}
			h.content_cup_present[index] = 1;
		}
	}

	// unlock_triggers: exactly guests 8..15, approved kind + exact win set, and
	// in a block schema 3 entry the optional fixed-table `fallback_keys`
	{
		const auto &ug = b["unlock_triggers"];
		if (!ug.is_object() || ug.size() != CTR_CFG_HIT_TRIGGER_COUNT)
		{
			hit_reject("unlock_triggers must have exactly %d guest keys",
			           CTR_CFG_HIT_TRIGGER_COUNT);
			return 0;
		}
		int got[CTR_CFG_HIT_TRIGGER_COUNT] = {0};
		for (auto it = ug.begin(); it != ug.end(); ++it)
		{
			int guest;
			if (!hit_key(it.key(), 8, 15, &guest) || got[guest - 8])
			{
				hit_reject("unlock_triggers key '%s' is not a distinct guest engine id 8..15",
				           it.key().c_str());
				return 0;
			}
			const nlohmann::json &t = it.value();
			// Block schema 2: exactly kind and any_of, so `fallback_keys` is an
			// unknown key and refuses the seed. Block schema 3: the same pair, or
			// that pair plus `fallback_keys` and nothing else.
			const int hasFallback = (h.schema >= 3 && t.is_object() && t.size() == 3 &&
			                         t.contains("fallback_keys"))
			                            ? 1
			                            : 0;
			const int wantKeys = hasFallback ? 3 : 2;
			if (!t.is_object() || (int)t.size() != wantKeys || !t.contains("kind") ||
			    !t.contains("any_of"))
			{
				if (h.schema >= 3)
					hit_reject("unlock_triggers[%d] must have exactly kind and any_of, "
					           "optionally with fallback_keys",
					           guest);
				else
					hit_reject("unlock_triggers[%d] must have exactly kind and any_of", guest);
				return 0;
			}
			struct
			{
				int kind;
				int count;
				long wins[CTR_CFG_HIT_TRIGGER_MAX];
			} ap;
			ap.kind = kHitTriggers[guest - 8].kind;
			ap.count = kHitTriggers[guest - 8].count;
			for (int k = 0; k < ap.count; k++)
				ap.wins[k] = kHitTriggers[guest - 8].wins[k];
			if (bossShuffled)
			{
				int kindBoss = 1;
				ap.count = AP_HitBossGuestTrigger(bossSeats, guest, ap.wins, &kindBoss);
				ap.kind = kindBoss ? CTR_CFG_HIT_KIND_BOSS : CTR_CFG_HIT_KIND_TRACK;
			}
			const char *wantKind = ap.kind == CTR_CFG_HIT_KIND_BOSS ? "boss" : "track";
			if (!t["kind"].is_string() || t["kind"].get<std::string>() != wantKind)
			{
				hit_reject("unlock_triggers[%d].kind is not '%s'", guest, wantKind);
				return 0;
			}
			const auto &any = t["any_of"];
			if (!any.is_array() || (int)any.size() != ap.count)
			{
				hit_reject("unlock_triggers[%d].any_of is not the approved win set", guest);
				return 0;
			}
			ctr_hit_trigger trig;
			std::memset(&trig, 0, sizeof trig);
			trig.kind = ap.kind;
			int used[CTR_CFG_HIT_TRIGGER_MAX] = {0};
			int n = 0;
			for (const auto &w : any)
			{
				long code;
				if (!hit_positive_code(w, &code))
				{
					hit_reject("unlock_triggers[%d].any_of carries a non-code", guest);
					return 0;
				}
				int found = -1;
				for (int k = 0; k < ap.count; k++)
					if (ap.wins[k] == code)
					{
						found = k;
						break;
					}
				if (found < 0 || used[found])
				{
					hit_reject("unlock_triggers[%d].any_of is not the approved win set", guest);
					return 0;
				}
				used[found] = 1;
				trig.any_of[n++] = code; // preserve wire order verbatim
			}
			trig.count = n;
			if (hasFallback)
			{
				long long fb = 0;
				if (fallbackTable[guest - 8] == 0)
				{
					hit_reject("unlock_triggers[%d].fallback_keys is set, but this guest "
					           "always has its own boss race",
					           guest);
					return 0;
				}
				if (!hit_int(t["fallback_keys"], &fb) || fb < 1 || fb > 4)
				{
					hit_reject("unlock_triggers[%d].fallback_keys is not an integer 1..4",
					           guest);
					return 0;
				}
				if ((int)fb != fallbackTable[guest - 8])
				{
					hit_reject("unlock_triggers[%d].fallback_keys is %d, but this guest's "
					           "fixed fallback is %d",
					           guest, (int)fb, fallbackTable[guest - 8]);
					return 0;
				}
				trig.fallback_keys = (int)fb;
			}
			// The roster swap: an original boss drawn for no encounter has no
			// unlock win and no Keys, and races from the start.
			if (trig.count == 0 && trig.fallback_keys != 0)
			{
				hit_reject("unlock_triggers[%d] has fallback_keys with no unlock win", guest);
				return 0;
			}
			if (trig.count == 0 && !(bossShuffled && AP_RosterOriginalBoss(guest)))
			{
				hit_reject("unlock_triggers[%d] has no unlock win and no fallback_keys", guest);
				return 0;
			}
			h.triggers[guest - 8] = trig;
			got[guest - 8] = 1;
		}
	}

	// bosses: exactly the six canonical boss-win keys -> racer number (16 and
	// up for a custom racer drawn on a content plan).
	// The identity VALUE must match the retail encounter for each key today (the
	// contract's shared appearance identity); a future boss randomizer may relax
	// this, but a present mismatch is refused rather than run with logic and
	// dispatch disagreeing.
	{
		const auto &bo = b["bosses"];
		if (!bo.is_object() || bo.size() != CTR_CFG_HIT_BOSS_COUNT)
		{
			hit_reject("bosses must have exactly %d keys", CTR_CFG_HIT_BOSS_COUNT);
			return 0;
		}
		for (int i = 0; i < CTR_CFG_HIT_BOSS_COUNT; i++)
		{
			auto it = bo.find(std::to_string(kHitBossKeys[i]));
			long long id;
			if (it == bo.end() || !hit_int(it.value(), &id))
			{
				hit_reject("bosses[%ld] is missing or not a racer number",
				           kHitBossKeys[i]);
				return 0;
			}
			if (id != bossIdent[i])
			{
				hit_reject("bosses[%ld] is racer %lld, but the %s encounter is %d",
				           kHitBossKeys[i], id, bossShuffled ? "drawn" : "retail", bossIdent[i]);
				return 0;
			}
			h.boss_identity[i] = bossIdent[i];
		}
	}

	h.valid = 1;
	ctr_cfg.hit = h;
	return 1;
}

// ── relic_perfect_checks (issue #49) ─────────────────────────────────────
//
//   "relic_perfect_checks": {"enabled": true,
//                            "locations": {"<LevelID 0..17>": [code], ...}}
//
// The shared location-class family shape (Contract 7a): one partition per
// retail relic race, keyed by canonical decimal LevelID, each a one-slot code
// array. The block is present only when the seed has the option on. Every row
// must be exact: canonical key, a one-element array, an integer (never a
// Boolean) equal to the frozen code for that LevelID. ANY bad row refuses the
// whole block with one log line: a malformed room must not produce a subset the
// tracker cannot reproduce. Missing rows are allowed and simply mean that relic
// race has no perfect check this seed (the Cortex Vortex dropped destination).
static_assert(CTR_CFG_RELIC_PERFECT_COUNT == AP_RELIC_PERFECT_TRACK_COUNT,
              "relic perfect table sizes must agree");

// ── win_logic (race-loss DeathLink stakes, native #449, block version 1) ─────
//
// SCHEMA.md (ctr-artifacts/win-logic) is the contract. The block is parsed into
// the flat ctr_win_logic tables that ap_win_logic.h evaluates. Validation is
// strict and all-or-nothing: the first problem refuses the whole block with one
// log line naming it, and native keeps the 0.2.3 rule (every loss sends). A
// newer block version is treated as absent. Native only interprets the
// exported terms; it never re-derives logic from options.
extern "C"
{
	AP_WinLogic ctr_win_logic;
}

namespace
{
struct WlParser
{
	AP_WinLogic *wl;
	std::string why;

	bool fail(const std::string &w)
	{
		if (why.empty())
			why = w;
		return false;
	}

	// Exact integer within [lo, hi]. nlohmann's is_number_integer() is false for
	// a boolean and for a float, so neither passes as an int.
	static bool exact_int(const nlohmann::json &v, long long lo, long long hi, long long *out)
	{
		if (!v.is_number_integer())
			return false;
		long long x;
		if (v.is_number_unsigned())
		{
			unsigned long long u = v.get<unsigned long long>();
			if (u > 0x7fffffffffffffffULL)
				return false;
			x = (long long)u;
		}
		else
			x = v.get<long long>();
		if (x < lo || x > hi)
			return false;
		*out = x;
		return true;
	}

	// Canonical decimal location key: digits only, no sign, no leading zero,
	// no whitespace, positive and within long range.
	static bool canonical_key(const std::string &k, long *out)
	{
		if (k.empty() || k.size() > 10 || k[0] == '0')
			return false;
		long long v = 0;
		for (char ch : k)
		{
			if (ch < '0' || ch > '9')
				return false;
			v = v * 10 + (ch - '0');
		}
		if (v <= 0 || v > 0x7fffffffLL)
			return false;
		*out = (long)v;
		return true;
	}

	int new_node(int tag, long a, long b, long c)
	{
		if (wl->node_count >= AP_WL_MAX_NODES)
		{
			fail("too many terms for this client");
			return -1;
		}
		AP_WinLogicNode &n = wl->nodes[wl->node_count];
		n.tag = tag;
		n.a = a;
		n.b = b;
		n.c = c;
		return wl->node_count++;
	}

	bool count_field(const nlohmann::json &v, const char *tag, long *out)
	{
		long long x;
		if (!exact_int(v, 0, 0x7fffffffLL, &x))
			return fail(std::string(tag) + " count is not a non-negative integer");
		*out = (long)x;
		return true;
	}

	// Returns the node index, or -1 with `why` set.
	int term(const nlohmann::json &t, int depth)
	{
		if (depth > AP_WL_MAX_DEPTH)
		{
			fail("term nested too deeply");
			return -1;
		}
		if (t.is_boolean())
			return new_node(t.get<bool>() ? AP_WL_T_TRUE : AP_WL_T_FALSE, 0, 0, 0);
		if (!t.is_array() || t.empty() || !t[0].is_string())
		{
			fail("term is not true, false or a tagged array");
			return -1;
		}
		const std::string tag = t[0].get<std::string>();
		const size_t arity = t.size() - 1;
		long long x, y, z;

		if (tag == "all" || tag == "any")
		{
			// Children first, so their own kids[] runs never interleave ours.
			std::vector<int> kids;
			kids.reserve(arity);
			for (size_t i = 1; i < t.size(); i++)
			{
				int k = term(t[i], depth + 1);
				if (k < 0)
					return -1;
				kids.push_back(k);
			}
			if (wl->kid_count + (int)kids.size() > AP_WL_MAX_KIDS)
			{
				fail("too many terms for this client");
				return -1;
			}
			int first = wl->kid_count;
			for (int k : kids)
				wl->kids[wl->kid_count++] = k;
			return new_node(tag == "all" ? AP_WL_T_ALL : AP_WL_T_ANY, first,
			                (long)kids.size(), 0);
		}
		if (tag == "req")
		{
			if (arity != 3)
				return fail("req has wrong arity"), -1;
			if (!exact_int(t[1], 1, 8, &x))
				return fail("req type is not an integer 1..8"), -1;
			if (!exact_int(t[2], 0, 0x7fffffffLL, &y))
				return fail("req count is not a non-negative integer"), -1;
			if (!exact_int(t[3], -1, 4, &z))
				return fail("req colour is not an integer -1..4"), -1;
			// SCHEMA.md: types 3 and 5 name one colour 0..4; type 4 one tier
			// 0..2 or the legacy -1 (Sapphire). Anything else is ambiguous.
			if ((x == 3 || x == 5) && z < 0)
				return fail("req type " + std::to_string(x) + " has colour -1"), -1;
			if (x == 4 && z > 2)
				return fail("req type 4 tier is not -1..2"), -1;
			return new_node(AP_WL_T_REQ, (long)x, (long)y, (long)z);
		}
		if (tag == "tokens_no_purple" || tag == "bosses" || tag == "families")
		{
			long c;
			if (arity != 1)
				return fail(tag + " has wrong arity"), -1;
			if (!count_field(t[1], tag.c_str(), &c))
				return -1;
			int tg = tag == "tokens_no_purple" ? AP_WL_T_TOKENS_NO_PURPLE
			       : tag == "bosses"           ? AP_WL_T_BOSSES
			                                   : AP_WL_T_FAMILIES;
			return new_node(tg, c, 0, 0);
		}
		if (tag == "items")
		{
			long c;
			if (arity != 3)
				return fail("items has wrong arity"), -1;
			if (!t[1].is_string() ||
			    (t[1].get<std::string>() != "sum" && t[1].get<std::string>() != "distinct"))
				return fail("items mode is not \"sum\" or \"distinct\""), -1;
			if (!count_field(t[2], "items", &c))
				return -1;
			const nlohmann::json &ids = t[3];
			if (!ids.is_array() || ids.empty())
				return fail("items id list is not a non-empty array"), -1;
			if (wl->id_count + (int)ids.size() > AP_WL_MAX_IDS)
				return fail("too many item ids for this client"), -1;
			int first = wl->id_count;
			for (const auto &id : ids)
			{
				if (!exact_int(id, 1, 0x7fffffffLL, &x))
					return fail("items id is not a positive integer"), -1;
				for (int k = first; k < wl->id_count; k++)
					if (wl->ids[k] == (long)x)
						return fail("items id list has a duplicate"), -1;
				wl->ids[wl->id_count++] = (long)x;
			}
			return new_node(t[1].get<std::string>() == "sum" ? AP_WL_T_ITEMS_SUM
			                                                 : AP_WL_T_ITEMS_DISTINCT,
			                c, first, (long)ids.size());
		}
		if (tag == "cap")
		{
			if (arity < 2 || arity > 4)
				return fail("cap has wrong arity"), -1;
			if (!exact_int(t[1], 0, 3, &x))
				return fail("cap boost is not an integer 0..3"), -1;
			// A racer above the room's own count never satisfies the rule.
			if (!exact_int(t[2], -1, AP_RACER_MAX - 1, &y))
				return fail("cap racer is not a racer number"), -1;
			if (arity >= 3)
			{
				if (wl->version < 2)
					return fail("cap stats requires version 2"), -1;
				long long stats;
				if (!exact_int(t[3], 0, 2, &stats))
					return fail("cap stats mode is not an integer 0..2"), -1;
				if (arity == 4) {
					long long profile;
					if (!stats || !exact_int(t[4], 2, 5, &profile))
						return fail("invalid Relic stat profile"), -1;
					stats += (profile - 1) * 4;
				}
				return new_node(AP_WL_T_STATCAP, (long)x, (long)y, (long)stats);
			}
			return new_node(AP_WL_T_CAP, (long)x, (long)y, 0);
		}
		if (tag == "ref")
		{
			if (arity != 1)
				return fail("ref has wrong arity"), -1;
			if (!exact_int(t[1], 1, 0x7fffffffLL, &x))
				return fail("ref location is not a positive integer"), -1;
			return new_node(AP_WL_T_REF, (long)x, -1, 0); // b resolved after checks
		}
		fail("unknown term tag \"" + tag + "\"");
		return -1;
	}

	bool contains_ref(int node, int depth) const
	{
		if (depth > AP_WL_MAX_DEPTH + 1)
			return true;
		const AP_WinLogicNode &n = wl->nodes[node];
		if (n.tag == AP_WL_T_REF)
			return true;
		if (n.tag == AP_WL_T_ALL || n.tag == AP_WL_T_ANY)
			for (long i = 0; i < n.b; i++)
				if (contains_ref(wl->kids[n.a + i], depth + 1))
					return true;
		return false;
	}

	static int kind_from(const std::string &s)
	{
		static const char *names[] = {"trophy", "sapphire", "gold", "platinum", "ctr",
		                              "boss", "gem", "crystal", "oxide", "oxide_final", "hint"};
		for (int i = 0; i < 11; i++)
			if (s == names[i])
				return AP_WL_KIND_TROPHY + i;
		return 0;
	}

	bool block(const nlohmann::json &b)
	{
		if (!b.is_object())
			return fail("block is not an object");

		// families
		auto fam = b.find("families");
		if (fam == b.end() || !fam->is_array())
			return fail("families is missing or not an array");
		if (fam->size() > AP_WL_MAX_FAMILIES)
			return fail("too many families for this client");
		for (const auto &f : *fam)
		{
			if (!f.is_array())
				return fail("a family is not an array");
			if (wl->id_count + (int)f.size() > AP_WL_MAX_IDS)
				return fail("too many item ids for this client");
			int first = wl->id_count;
			for (const auto &id : f)
			{
				long long x;
				if (!exact_int(id, 1, 0x7fffffffLL, &x))
					return fail("a family id is not a positive integer");
				wl->ids[wl->id_count++] = (long)x;
			}
			wl->family_first[wl->family_count] = first;
			wl->family_len[wl->family_count] = (int)f.size();
			wl->family_count++;
		}

		// regions
		auto reg = b.find("regions");
		if (reg == b.end() || !reg->is_array())
			return fail("regions is missing or not an array");
		if (reg->size() > AP_WL_MAX_REGIONS)
			return fail("too many regions for this client");
		for (size_t i = 0; i < reg->size(); i++)
		{
			int root = term((*reg)[i], 0);
			if (root < 0)
			{
				why = "region " + std::to_string(i) + ": " + why;
				return false;
			}
			wl->region_root[wl->region_count++] = root;
		}

		// checks
		auto chk = b.find("checks");
		if (chk == b.end() || !chk->is_object())
			return fail("checks is missing or not an object");
		if (chk->size() > AP_WL_MAX_CHECKS)
			return fail("too many checks for this client");
		for (auto it = chk->begin(); it != chk->end(); ++it)
		{
			long code;
			if (!canonical_key(it.key(), &code))
				return fail("check key \"" + it.key() + "\" is not a canonical location id");
			const nlohmann::json &c = it.value();
			if (!c.is_object())
				return fail("check " + it.key() + " is not an object");
			auto kind = c.find("kind");
			auto region = c.find("region");
			auto rule = c.find("rule");
			if (kind == c.end() || !kind->is_string() || kind_from(kind->get<std::string>()) == 0)
				return fail("check " + it.key() + " kind is missing or unknown");
			if (kind->get<std::string>() == "hint" && wl->version < 2)
				return fail("hint kind requires version 2");
			long long r;
			if (region == c.end() || !exact_int(*region, 0, (long long)wl->region_count - 1, &r))
				return fail("check " + it.key() + " region is missing or out of range");
			if (rule == c.end())
				return fail("check " + it.key() + " rule is missing");
			int root = term(*rule, 0);
			if (root < 0)
			{
				why = "check " + it.key() + ": " + why;
				return false;
			}
			AP_WinLogicCheck &e = wl->checks[wl->check_count++];
			e.code = code;
			e.kind = kind_from(kind->get<std::string>());
			e.region = (int)r;
			e.rule = root;
		}

		// start: precollected copies Archipelago's logic counts, by item id.
		auto st = b.find("start");
		if (st == b.end() || !st->is_object())
			return fail("start is missing or not an object");
		if (st->size() > AP_WL_MAX_START)
			return fail("too many start items for this client");
		for (auto it = st->begin(); it != st->end(); ++it)
		{
			long id;
			long long n;
			if (!canonical_key(it.key(), &id))
				return fail("start key \"" + it.key() + "\" is not a canonical item id");
			if (!exact_int(it.value(), 1, 0x7fffffffLL, &n))
				return fail("start " + it.key() + " count is not a positive integer");
			wl->start_id[wl->start_count] = id;
			wl->start_n[wl->start_count] = (int)n;
			wl->start_count++;
		}

		// Sort by code (keys are unique: nlohmann objects cannot repeat a key,
		// and canonical keys map one-to-one onto codes).
		std::sort(wl->checks, wl->checks + wl->check_count,
		          [](const AP_WinLogicCheck &x, const AP_WinLogicCheck &y) { return x.code < y.code; });

		// Resolve refs and hold the spec's depth-1 promise: a ref target's own
		// region and rule never contain a ref, so evaluation cannot cycle.
		for (int i = 0; i < wl->node_count; i++)
		{
			AP_WinLogicNode &n = wl->nodes[i];
			if (n.tag != AP_WL_T_REF)
				continue;
			int idx = AP_WinLogicFindCheck(wl, n.a);
			if (idx < 0)
				return fail("ref to location " + std::to_string(n.a) + " that is not in checks");
			const AP_WinLogicCheck &tgt = wl->checks[idx];
			if (contains_ref(wl->region_root[tgt.region], 0) || contains_ref(tgt.rule, 0))
				return fail("ref target " + std::to_string(n.a) + " itself contains a ref");
			n.b = idx;
		}
		return true;
	}
};
} // namespace

static void ap_seedcfg_parse_win_logic(const nlohmann::json &j)
{
	AP_WinLogic *wl = &ctr_win_logic;

	auto it = j.find("win_logic");
	if (it == j.end())
	{
		ap_cfg_log("[AP CFG] win_logic absent: every race loss sends (0.2.3 rule)\n");
		return;
	}

	// The version decides first: a newer block may change any other field.
	const nlohmann::json &b = *it;
	if (b.is_object())
	{
		auto v = b.find("version");
		long long ver;
		if (v != b.end() && WlParser::exact_int(*v, AP_WL_VERSION_KNOWN + 1, 0x7fffffffLL, &ver))
		{
			wl->state = AP_WL_NEWER;
			wl->version = (int)ver;
			ap_cfg_log("[AP CFG] win_logic version %lld is newer than this client (%d): "
			           "every race loss sends (0.2.3 rule)\n", ver, AP_WL_VERSION_KNOWN);
			return;
		}
		if (v == b.end() || !WlParser::exact_int(*v, 1, AP_WL_VERSION_KNOWN, &ver))
		{
			wl->state = AP_WL_INVALID;
			std::snprintf(wl->problem, sizeof wl->problem, "%s", "version is missing or not 1..2");
			ap_cfg_log("[AP CFG] win_logic refused (%s): every race loss sends (0.2.3 rule)\n",
			           wl->problem);
			return;
		}
		wl->version = (int)ver;
	}

	WlParser p;
	p.wl = wl;
	bool ok = false;
	try
	{
		ok = p.block(b);
	}
	catch (...)
	{
		p.fail("unexpected JSON shape");
		ok = false;
	}
	if (!ok)
	{
		std::string problem = p.why.empty() ? std::string("unknown problem") : p.why;
		// Never partially use a block: drop every table, keep only the reason.
		std::memset(wl, 0, sizeof *wl);
		wl->state = AP_WL_INVALID;
		std::snprintf(wl->problem, sizeof wl->problem, "%s", problem.c_str());
		ap_cfg_log("[AP CFG] win_logic refused (%s): every race loss sends (0.2.3 rule)\n",
		           wl->problem);
		return;
	}
	wl->state = AP_WL_VALID;
	ap_cfg_log("[AP CFG] win_logic v%d: %d win check(s), %d region(s), %d famil%s, %d term(s), "
	           "%d start item id(s)\n",
	           wl->version, wl->check_count, wl->region_count, wl->family_count,
	           wl->family_count == 1 ? "y" : "ies", wl->node_count, wl->start_count);
}
// ── trap_identities (#307, schema 18) ─────────────────────────────────────
//
// The seed names which trap effect each trap item id means, by the effect's
// stable key (ap_trap_items.h). A seed from before schema 18 never carries the
// block and keeps the frozen item table, which is what a 0.2.x client applied.
// From schema 18 the block is required: missing or malformed refuses every trap
// with one log line; an entry this build cannot honour is refused on its own,
// also with one log line, and only that trap stays silent.
extern "C"
{
	AP_TrapIdentityTable ctr_trap_identities;
}

static const char *ap_trap_entry_reason(int rc)
{
	switch (rc)
	{
	case AP_TRAP_ENTRY_NOT_A_TRAP: return "item id is not a trap in this build";
	case AP_TRAP_ENTRY_UNKNOWN_KEY: return "effect key unknown to this build";
	case AP_TRAP_ENTRY_CONTRADICTION: return "this build has a different effect for the item";
	default: return "malformed entry";
	}
}

static void ap_seedcfg_parse_trap_identities(const nlohmann::json &j, int schema)
{
	AP_TrapIdentityTable *t = &ctr_trap_identities;
	std::memset(t, 0, sizeof *t);
	for (int i = 0; i < AP_TRAP_ITEM_MAP_COUNT; i++)
		t->effect[i] = -1;
	if (schema < AP_TRAP_IDENTITIES_SCHEMA)
		return; // legacy seed: the frozen item table decides
	t->required = 1;

	const char *problem = nullptr;
	const nlohmann::json *items = nullptr;
	auto it = j.find("trap_identities");
	if (it == j.end())
		problem = "block missing";
	else if (!it->is_object())
		problem = "block is not an object";
	else
	{
		auto v = it->find("version");
		auto m = it->find("items");
		if (v == it->end() || !v->is_number_integer() || v->get<long long>() != AP_TRAP_IDENTITIES_VERSION)
			problem = "version is missing or not 1";
		else if (m == it->end() || !m->is_object())
			problem = "items is missing or not an object";
		else
			items = &*m;
	}
	if (problem)
	{
		t->state = AP_TRAP_IDS_INVALID;
		ap_cfg_log("[AP CFG] trap_identities refused (%s): no trap will fire this seed\n", problem);
		return;
	}

	int agreed = 0, refused = 0;
	for (auto e = items->begin(); e != items->end(); ++e)
	{
		const std::string &idText = e.key();
		char *end = nullptr;
		long long id = std::strtoll(idText.c_str(), &end, 10);
		int rc = -1, row = -1, effect = -1;
		if (!idText.empty() && end && *end == '\0' && e.value().is_string())
			rc = AP_TrapCheckEntry(id, e.value().get_ref<const std::string &>().c_str(), &row, &effect);
		if (rc != AP_TRAP_ENTRY_OK)
		{
			refused++;
			ap_cfg_log("[AP CFG] trap_identities: refused item %.24s -> %.40s (%s); that trap will not fire\n",
			           idText.c_str(), e.value().is_string() ? e.value().get_ref<const std::string &>().c_str() : "?",
			           ap_trap_entry_reason(rc));
			continue;
		}
		t->effect[row] = (signed char)effect;
		agreed++;
	}
	t->state = AP_TRAP_IDS_VALID;
	ap_cfg_log("[AP CFG] trap_identities v%d: %d trap(s) agreed, %d refused\n",
	           AP_TRAP_IDENTITIES_VERSION, agreed, refused);
}

// ── boss_encounters (#169 tier 1, schema 18) ──────────────────────────────
//
// The four ordinary garages' drawn venues. ctr_options.boss_track_shuffle is
// the switch and the block is its record: both absent (or the switch false
// with no block) is a retail seed. Any disagreement, unknown version, missing
// or extra garage, or a row this build cannot race (wrong check code, an
// opponent, AI, kit or package this build does not implement, a track that
// cannot carry the boss's inherited attack) refuses ALL four encounters: the
// garages stay shut with the reason on their panel. Never a silent fallback
// to the retail venue (design 2026-10-13).
extern "C"
{
	AP_BossEncounters ctr_boss_encounters;
}

// One schedule list: up to `cap` segments of six integers, each in range.
// Returns the segment count, or -1 when it is not such a list.
static int ap_boss_parse_schedule(const nlohmann::json &sc, AP_BossKitSegment *out, int cap)
{
	int n = 0;
	if (!sc.is_array() || (int)sc.size() > cap)
		return -1;
	for (const auto &seg : sc)
	{
		long long f[6];
		if (!seg.is_array() || seg.size() != 6)
			return -1;
		for (int k = 0; k < 6; k++)
		{
			if (!seg[k].is_number_integer())
				return -1;
			f[k] = seg[k].get<long long>();
			if (f[k] < 0 || f[k] > 0xffff || (k < 4 && f[k] > 0xff))
				return -1;
		}
		out[n].checkpoint = (unsigned char)f[0];
		out[n].throwFlag = (unsigned char)f[1];
		out[n].weapon = (unsigned char)f[2];
		out[n].pathDisabled = (unsigned char)f[3];
		out[n].cooldown = (unsigned short)f[4];
		out[n].juice = (unsigned short)f[5];
		n++;
	}
	return n;
}

// The content-plan parser fills the Wumpa Shop configuration through this
// block parser, so it is included first.
#include "ap_wumpa_shop_parser.hpp"
#include "ap_content_plan_impl.hpp"
#include "ap_content_verify.hpp"

extern "C" const char *ctr_cfg_custom_track_title(void)
{
	return ctr_cfg.custom_tracks_ok && ctr_cfg.custom_track.title[0] ? ctr_cfg.custom_track.title : nullptr;
}

// In-game text: the room title folded to plain ASCII (the game font has no
// accents); the full title stays available above for logs and trackers.
extern "C" const char *ctr_cfg_custom_track_title_ascii(void)
{
	static char folded[AP_ROOM_TITLE_CAP];
	const char *full = ctr_cfg_custom_track_title();
	if (!full)
		return nullptr;
	ap_room_title_fold_ascii(full, folded, sizeof folded);
	return folded;
}

#include "ap_cup_sweep_parser.hpp"

// nlohmann's == lets 1 equal 1.0, which the parser tells apart.
static bool same_json(const nlohmann::json &a, const nlohmann::json &b)
{
	if (a.type() != b.type() || a.size() != b.size())
		return false;
	if (!a.is_structured())
		return a == b;
	for (auto x = a.begin(), y = b.begin(); x != a.end(); ++x, ++y)
		if ((a.is_object() && x.key() != y.key()) || !same_json(*x, *y))
			return false;
	return true;
}

// Leaves exactly what parsing `j` again would: unbound, with nothing received.
static bool reuse_accepted_slot(const nlohmann::json &j)
{
	if (!s_accepted || !ap_content_plan_present() || !same_json(s_accepted->slot_data, j))
		return false;
	ctr_cfg = s_accepted->cfg;
	ctr_crystal_checks = s_accepted->crystal_checks;
	ctr_cup_sweeps = s_accepted->cup_sweeps;
	ctr_wumpa_shop = s_accepted->wumpa_shop;
	ctr_trap_identities = s_accepted->trap_identities;
	ctr_boss_encounters = s_accepted->boss_encounters;
	for (int level = 0; level < CTR_CFG_BOX_TRACK_COUNT; level++)
		s_box_warned_count[level] = -1;
	content_plan::state.bound = false;
	content_plan::state.room_identity = 0;
	ap_cfg_log("[AP CFG] slot_data is unchanged since the last connection; keeping its settings\n");
	return true;
}

void ap_seedcfg_parse_json(const nlohmann::json &j)
{
	s_seedcfg_parse_revision++;
	if (reuse_accepted_slot(j))
		return;
	s_accepted.reset();
    std::memset(&ctr_crystal_checks, 0, sizeof ctr_crystal_checks);
    std::memset(&ctr_cup_sweeps, 0, sizeof ctr_cup_sweeps);
    std::memset(&ctr_wumpa_shop, 0, sizeof ctr_wumpa_shop);
	// A parse that stops early (no ctr_options, schema < 1) leaves this legacy.
	std::memset(&ctr_trap_identities, 0, sizeof ctr_trap_identities);
	std::memset(&ctr_boss_encounters, 0, sizeof ctr_boss_encounters);
	// win_logic belongs to this parse only: a seed without the block (or a
	// refused config) must never inherit the previous connection's tables.
	std::memset(&ctr_win_logic, 0, sizeof ctr_win_logic);
	ctr_win_logic.state = AP_WL_ABSENT;

	// Reset to a clean state; identity warp map; type:0 reqs (= native vanilla).
	ctr_cfg.schema_version = 0;
	ctr_cfg.relic_boxes = ctr_relic_config{};
	ctr_cfg.schema_newer = 0;
	ctr_cfg.box_placement_state = 0;
	ctr_cfg.box_placement_refused = 0;
	for (int level = 0; level < CTR_CFG_BOX_TRACK_COUNT; level++)
	{
		ctr_cfg.box_placement_counts[level] = -1;
		s_box_warned_count[level] = -1;
	}
	ctr_cfg.include_battle_arenas = 1;
	// Oxide-final gate defaults: mode 0 (Sapphire) + count 18 = the pre-v0.1.1
	// behaviour, applied when a seed omits the fields (schema < 5 or Phase-1).
	ctr_cfg.oxide_final_unlock = OXIDE_FINAL_MODE_SAPPHIRE;
	ctr_cfg.oxide_final_count = 18;
	for (int i = 0; i < CTR_CFG_PAD_COUNT; i++)
	{
		ctr_cfg.warp_pad_map[i] = i;
		ctr_cfg.warp_pad_unlock[i].stage1.type = 0;
		ctr_cfg.warp_pad_unlock[i].stage1.count = 0;
		ctr_cfg.warp_pad_unlock[i].stage1.colour = -1;
		ctr_cfg.warp_pad_unlock[i].stage2.type = 0;
		ctr_cfg.warp_pad_unlock[i].stage2.count = 0;
		ctr_cfg.warp_pad_unlock[i].stage2.colour = -1;
		// -1 = no racer lock on this pad (#54/#209).
		ctr_cfg.racer_lock[i] = -1;
	}
	// Gem cups (LevelID 100..104) -> gem_cup_unlock[0..4] by colour; type 0 = vanilla.
	// gem_cup_map is the destination-shuffle counterpart to warp_pad_map: identity
	// (cup pad 100+i loads cup 100+i) until warp_pad_map overlays a "100".."104" key.
	for (int i = 0; i < 5; i++)
	{
		ctr_cfg.gem_cup_unlock[i].stage1.type = 0;
		ctr_cfg.gem_cup_unlock[i].stage1.count = 0;
		ctr_cfg.gem_cup_unlock[i].stage1.colour = -1;
		ctr_cfg.gem_cup_unlock[i].stage2.type = 0;
		ctr_cfg.gem_cup_unlock[i].stage2.count = 0;
		ctr_cfg.gem_cup_unlock[i].stage2.colour = -1;
		ctr_cfg.gem_cup_map[i] = 100 + i; // identity
	}
	// gem_cup_legs (#166) identity default = the cached vanilla data.advCupTrackIDs
	// table (see ctr_cfg_set_vanilla_cup_legs), not a formula -- there is no trivial
	// identity for a leg track. Re-seeded from the cache on every parse so a
	// pre-#166 seed (no wire block) and an option-off #166 seed both keep the real
	// vanilla legs. -1 only if the cache was never primed (should not happen; see
	// the loud log below).
	for (int c = 0; c < 5; c++)
		for (int l = 0; l < 4; l++)
			ctr_cfg.gem_cup_legs[c][l] =
			    s_vanilla_cup_legs_ready ? s_vanilla_cup_legs[c][l] : -1;
	if (!s_vanilla_cup_legs_ready)
		ap_cfg_log(
		             "[AP CFG] *** gem_cup_legs vanilla table not seeded yet "
		             "(ctr_cfg_set_vanilla_cup_legs never ran before this parse) -- "
		             "gem cup leg loads default to -1 until the next connect ***\n");
	for (int i = 0; i < CTR_CFG_BOSS_COUNT; i++)
	{
		ctr_cfg.boss_req[i].type = 0;
		ctr_cfg.boss_req[i].count = 0;
		ctr_cfg.boss_req[i].colour = -1;
		ctr_cfg.boss_n_tracks[i] = 0;
		for (int k = 0; k < 4; k++)
			ctr_cfg.boss_tracks[i][k] = -1;
	}
	// AI-difficulty slot_data default: -1 = unset (absent from ctr_options, or no
	// slot_data at all) so the connect-time pull leaves the local value untouched.
	ctr_cfg.ai_difficulty_default = -1;
	// DeathLink defaults: off, amnesty 1 (every death). Additive keys, so an old
	// seed without them degrades to the disabled state.
	ctr_cfg.death_link = 0;
	ctr_cfg.deathlink_amnesty = 1;
	ctr_cfg.death_link_send = -1; // absent: legacy coupling from death_link
	// Capability packs (#12/#13) default to OFF, i.e. the vanilla kart. Same
	// additive-key reasoning as death_link above: a pre-spine-1 seed carries none
	// of these keys and must leave boost and stats exactly as the engine has them.
	ctr_cfg.boost_mode = 0;
	ctr_cfg.boost_blue_fire = 0;
	memset(&ctr_cfg.boost_tree, 0, sizeof ctr_cfg.boost_tree);
	ctr_cfg.stats_mode = 0;
	ctr_cfg.logic_difficulty = 1;
	ctr_cfg.itemsanity = 0;
	ctr_cfg.itemsanity_roll_behavior = 0;
	ctr_cfg.shortcut_knowledge = 0;
	for (int t = 0; t < CTR_CFG_TRIAL_TRACK_COUNT; t++)
	{
		ctr_cfg.trial_track_mode[t] = 0;
		ctr_cfg.trial_track_valid[t] = 0;
		for (int c = 0; c < CTR_CFG_TRIAL_CHECK_COUNT; c++)
			ctr_cfg.trial_track_locations[t][c] = -1;
	}
	// Character phase (#54/#209). These defaults ARE the pre-character-phase
	// behaviour: you drive Crash in his own class, no racer is an item, no pad
	// demands one, and the stat table is the engine's. A seed that predates the
	// feature therefore plays exactly as it does on a pre-0.2.0 client.
	ctr_cfg.starting_character = 0; // CRASH_BANDICOOT
	ctr_cfg.custom_racer_count = ctr_cfg.custom_rival_count = 0;
	ctr_cfg.surprise_racers = ctr_cfg.racer_team = ctr_cfg.opener_racers = 0;
	ctr_cfg.combined_racers = 0;
	memset(ctr_cfg.team_class, 0, sizeof ctr_cfg.team_class);
	memset(ctr_cfg.start_rank, 0, sizeof ctr_cfg.start_rank);
	ctr_cfg.starting_stat_class = 0;
	ctr_cfg.character_unlocks = 0;
	ctr_cfg.racer_locked_pads = 0;
	ctr_cfg.penta_stats = 0;
	ctr_cfg.editable_stats = 0;
	ctr_cfg.stat_source = 0;
	ctr_cfg.stat_owner = 0;
	ctr_cfg.stat_editing_allowed = 0;
	ctr_cfg.character_phase_present = 0;
	for (int i = 0; i < 5; i++)
		ctr_cfg.gem_cup_racer_lock[i] = -1;
	// Pair version of the generating apworld (#150): unknown until parsed, and an
	// unknown version is one the update notice must say nothing about.
	ctr_cfg.world_version[0] = '\0';
	ctr_cfg.build_version[0] = '\0';

	// custom_tracks: absent is the overwhelmingly common case and means the
	// feature is entirely off, so the cleared state IS the default.
	ctr_cfg.custom_tracks_seen = 0;
	ctr_cfg.custom_tracks_ok = 0;
	std::memset(&ctr_cfg.custom_track, 0, sizeof ctr_cfg.custom_track);
	ctr_cfg.custom_track.named_block = -1; // #133: generic until an entry names a block
	std::memset(&ctr_cfg.oxide_final_venue, 0, sizeof ctr_cfg.oxide_final_venue);
	std::memset(&ctr_cfg.cortex_track, 0, sizeof ctr_cfg.cortex_track);
	ctr_cfg.cortex_track.dropped_destination = -1;
	ctr_cfg.cortex_track.trophy = -1;
	ctr_cfg.cortex_track.ctr_token = -1;
	ctr_cfg.cortex_track.wumpa = -1;
	ctr_cfg.cortex_track.podium.held_1st = ctr_cfg.cortex_track.podium.held_3rd = -1;
	ctr_cfg.cortex_track.podium.held_5th = ctr_cfg.cortex_track.podium.finish_podium = -1;
	ctr_cfg.cortex_track.podium.finish_any = -1;
	for (int k = 0; k < 3; k++)
		ctr_cfg.cortex_track.relic[k] = ctr_cfg.cortex_track.letters[k] =
			ctr_cfg.cortex_track.letter_items[k] = -1;
	ctr_cfg.oxide_final_venue.track = CTR_CFG_OXIDE_FINAL_CORTEX_VORTEX;
	ctr_cfg.oxide_final_venue.host_level_id = -1;
	ctr_cfg.oxide_final_venue.location = -1;
	ctr_cfg.oxide_final_venue.wumpa_location = -1;
	// wumpa_checks: an absent block is the option being off, so the cleared state
	// IS the default -- except that every CODE clears to -1 rather than 0, because
	// 0 is a plausible-looking location code while -1 is the absent sentinel every
	// other block in this file already uses.
	std::memset(&ctr_cfg.wumpa, 0, sizeof ctr_cfg.wumpa);
	ctr_cfg.wumpa.mode = CTR_CFG_WUMPA_OFF;
	ctr_cfg.wumpa.global_code = -1;
	for (int t = 0; t < CTR_CFG_WUMPA_TRACK_COUNT; t++)
		ctr_cfg.wumpa.tracks[t] = -1;
	for (int c = 0; c < CTR_CFG_WUMPA_CUSTOM_MAX; c++)
	{
		ctr_cfg.wumpa.custom[c].cup_level_id = -1;
		ctr_cfg.wumpa.custom[c].code = -1;
	}
	// Seed admission (ticket 05): every parse starts admissible and clears the
	// previous reason. A malformed REQUIRED block re-raises it below; a later
	// valid or absent block therefore clears a prior rejection (valid-to-invalid
	// AND valid-to-absent both wipe old state, never merge with it).
	ctr_cfg.seed_rejected = 0;
	ctr_cfg.seed_reject_reason[0] = '\0';
	// hit_character_encounters: absent/disabled is the common case and means the
	// whole feature is off. Zero the owned tables so no stale encounter survives
	// a parse that omits or refuses the block.
	std::memset(&ctr_cfg.hit, 0, sizeof ctr_cfg.hit);
	for (int i = 0; i < CTR_CFG_HIT_CHARACTER_COUNT; i++)
		ctr_cfg.hit.locations[i] = -1;
	// relic_perfect_checks (#49): absent is off. Codes clear to -1, the
	// absent sentinel, never 0.
	ctr_cfg.relic_perfect_enabled = 0;
	for (int i = 0; i < CTR_CFG_RELIC_PERFECT_COUNT; i++)
		ctr_cfg.relic_perfect[i] = -1;
	// Warp-pad glow layout: the pile, i.e. the shipped behaviour, until parsed.
	ctr_cfg.warp_pad_item_display = WARP_PAD_DISPLAY_ONE_PILE;
	// AP-item type colours (#212): ON until a seed says otherwise. This reset runs
	// for EVERY parse, including one that finds no ctr_options at all, so a seed
	// that predates the apworld half glows exactly the way it does today.
	ctr_cfg.ap_item_type_colors = 1;
	// AP item box colours (R11): pink until a seed asks for item colours.
	ctr_cfg.color_boxes_by_item = 0;
	ctr_cfg.reserve_top_up = 0;
	ctr_cfg.spoiler_items = 0;
	ctr_cfg.pad_approach_hints = 0;
	ctr_cfg.pad_hints_wait_for_spoiler = 0;
	ctr_cfg.pad_hints_progression_only = 0;
	ctr_cfg.shop_hints_progression_only = 0;
	ctr_cfg.trap_display = 0;
	ctr_cfg.trap_display_salt = 0;
	ctr_cfg.shop_trap_items = 0;
	ctr_cfg.shop_trap_items_salt = 0;
	ctr_cfg.seed_box_locations = 0;
	// Podium checks -> disabled + all rungs absent (-1) until parsed below.
	ctr_cfg.podium_enabled = 0;
	ctr_cfg.lettersanity_mode = 0;
	ctr_cfg.custom_ctr_enabled = 0;
	ctr_cfg.custom_ctr_location = -1;
	ctr_cfg.custom_lettersanity_mode = 0;
	for (int l = 0; l < CTR_CFG_LETTER_COUNT; ++l)
		ctr_cfg.custom_letter_locations[l] = ctr_cfg.custom_letter_items[l] = -1;
	for (int t = 0; t < CTR_CFG_LETTER_TRACK_COUNT; t++)
		for (int l = 0; l < CTR_CFG_LETTER_COUNT; l++)
			ctr_cfg.lettersanity_locations[t][l] = -1;
	ctr_cfg.podium_any_position = 0;
	for (int i = 0; i < CTR_CFG_PODIUM_STORAGE_COUNT; i++)
	{
		ctr_cfg.podium[i].held_1st = -1;
		ctr_cfg.podium[i].held_3rd = -1;
		ctr_cfg.podium[i].held_5th = -1;
		ctr_cfg.podium[i].finish_podium = -1;
		ctr_cfg.podium[i].finish_any = -1;
	}

	// Required-feature admission FIRST (ticket 05 review). A present
	// hit_character_encounters block is feature data and must be validated even
	// when ctr_options is absent or declares schema_version 0: "compatible
	// legacy" means the feature data is ABSENT, never that a present required
	// block is bypassed by the legacy early returns below. On refusal the whole
	// config stays inactive (schema_version remains 0) and every other block is
	// skipped; an enabled feature under a pre-16 global schema also refuses.
	// The new plan owns its complete profile. Never interpret its physical
	// identities or item ledger through the legacy pad/cup fallback parser.
	// #451 and #459 own these additive envelope fields. Keep the content-plan
	// validator's closed option set intact by removing only our Boolean fields
	// from its input, then apply them only after that plan was admitted. A
	// non-Boolean value stays in and the validator refuses it as before.
	// Legacy options are read below.
	// #124 adds "pad_approach_hints" the same way.
	static const char *const kAdditiveContentFields[] = {"reserve_top_up", "spoiler_items", "pad_hints_wait_for_spoiler",
	                                                    "pad_hints_progression_only", "shop_hints_progression_only",
	                                                    "pad_approach_hints"};
	static const char *const kAdditiveIntFields[] = {"trap_display", "trap_display_salt",
	                                                "shop_trap_items", "shop_trap_items_salt"};
	// Character looks (JL2) add one list of item names, present only when the
	// YAML allows a look. Native reads nothing from it: looks are driven by
	// received items. It is metadata for trackers and the [AP CFG] log.
	static const char *const kAdditiveListFields[] = {"character_looks"};
	auto additive_list = [](const nlohmann::json &v) {
		if (!v.is_array())
			return false;
		for (const auto &e : v)
			if (!e.is_string())
				return false;
		return true;
	};
	bool strip_additive = false;
	if (j.is_object() && j.contains("content_plan") && j.contains("ctr_options") && j["ctr_options"].is_object())
	{
		for (const char *key : kAdditiveContentFields)
			strip_additive |= j["ctr_options"].contains(key) && j["ctr_options"][key].is_boolean();
		for (const char *key : kAdditiveIntFields)
			strip_additive |= j["ctr_options"].contains(key) && j["ctr_options"][key].is_number_integer();
		for (const char *key : kAdditiveListFields)
			strip_additive |= j["ctr_options"].contains(key) && additive_list(j["ctr_options"][key]);
	}
	int content_result;
	if (strip_additive)
	{
		nlohmann::json content_input = j;
		for (const char *key : kAdditiveContentFields)
			if (content_input["ctr_options"].contains(key) && content_input["ctr_options"][key].is_boolean())
				content_input["ctr_options"].erase(key);
		for (const char *key : kAdditiveIntFields)
			if (content_input["ctr_options"].contains(key) && content_input["ctr_options"][key].is_number_integer())
				content_input["ctr_options"].erase(key);
		for (const char *key : kAdditiveListFields)
			if (content_input["ctr_options"].contains(key) && additive_list(content_input["ctr_options"][key]))
				content_input["ctr_options"].erase(key);
		// The stripped flag still has to agree with the plan's reveal items.
		content_plan::envelope_spoiler_items =
		    j["ctr_options"].contains("spoiler_items") && j["ctr_options"]["spoiler_items"].is_boolean() &&
		    j["ctr_options"]["spoiler_items"].get<bool>();
		content_result = parse_content_plan(content_input);
		content_plan::envelope_spoiler_items = false;
		if (content_result == 2)
		{
			ctr_cfg.reserve_top_up = json_int(j["ctr_options"], "reserve_top_up", 0) != 0;
			ctr_cfg.spoiler_items = json_int(j["ctr_options"], "spoiler_items", 0) != 0;
			ctr_cfg.pad_approach_hints = json_int(j["ctr_options"], "pad_approach_hints", 0) != 0;
			ctr_cfg.pad_hints_wait_for_spoiler = json_int(j["ctr_options"], "pad_hints_wait_for_spoiler", 0) != 0;
			ctr_cfg.pad_hints_progression_only = json_int(j["ctr_options"], "pad_hints_progression_only", 0) != 0;
			ctr_cfg.shop_hints_progression_only = json_int(j["ctr_options"], "shop_hints_progression_only", 0) != 0;
			if (ctr_cfg.pad_hints_wait_for_spoiler || ctr_cfg.pad_hints_progression_only ||
			    ctr_cfg.shop_hints_progression_only)
				ap_cfg_log("[AP CFG] hint filters: pad_wait_spoiler=%d pad_progression_only=%d shop_progression_only=%d\n",
				           ctr_cfg.pad_hints_wait_for_spoiler, ctr_cfg.pad_hints_progression_only,
				           ctr_cfg.shop_hints_progression_only);
			if (ctr_cfg.pad_approach_hints)
				ap_cfg_log("[AP CFG] pad_approach_hints=1 -> approaching an open pad hints its open checks once\n");
			if (j["ctr_options"].contains("character_looks") && j["ctr_options"]["character_looks"].is_array())
				ap_cfg_log("[AP CFG] character_looks: %d look(s) allowed in the item pool\n",
				           (int)j["ctr_options"]["character_looks"].size());
			{
				const auto &options = j["ctr_options"];
				auto modeField = options.find("shop_trap_items");
				auto saltField = options.find("shop_trap_items_salt");
				long long mode, salt;
				if (modeField != options.end() && saltField != options.end() &&
				    hit_int(*modeField, &mode) && mode >= 1 && mode <= 3 &&
				    hit_int(*saltField, &salt) && salt >= 0 && salt <= 0x7fffffffLL)
				{
					ctr_cfg.shop_trap_items = (int)mode;
					ctr_cfg.shop_trap_items_salt = (unsigned)salt;
					ap_cfg_log("[AP CFG] shop_trap_items=%d\n", ctr_cfg.shop_trap_items);
				}
			}
			{
				// Display only, so a value this build does not know shows traps
				// as traps instead of refusing the room.
				long long mode = json_int(j["ctr_options"], "trap_display", 0);
				long long salt = json_int(j["ctr_options"], "trap_display_salt", -1);
				if (mode == 1 || (mode == 2 && salt >= 0 && salt <= 0x7fffffffLL))
				{
					ctr_cfg.trap_display = (int)mode;
					ctr_cfg.trap_display_salt = mode == 2 ? (unsigned)salt : 0u;
					ap_cfg_log("[AP CFG] trap_display=%d -> trap locations look like %s\n", ctr_cfg.trap_display,
					           mode == 1 ? "progression" : "progression or filler");
				}
				else if (mode != 0)
					ap_cfg_log("[AP CFG] trap_display=%lld not understood -> traps look like traps\n", mode);
			}
		}
	}
	else
		content_result = parse_content_plan(j);
	// #459: an admitted content plan's envelope says whether it has AP boxes.
	if (content_result == 2)
		ctr_cfg.seed_box_locations = json_int(j["ctr_options"], "box_locations", 0) != 0;
	// One generator row 6: a plan room's race-loss stakes read the exported logic.
	if (content_result == 2)
		ap_seedcfg_parse_win_logic(j);
	if (content_result == 2 && !content_verify::markerless_finish_matches())
		ap_seedcfg_reject_late("content_plan: markerless finish differs from the exported rules");
	if (content_result == 2 && ap_content_plan_present())
		s_accepted.reset(new AcceptedSlot{j, ctr_cfg, ctr_crystal_checks, ctr_cup_sweeps, ctr_wumpa_shop,
		                                  ctr_trap_identities, ctr_boss_encounters});
	// One generator row 12: content_result 1 is a room without a content
	// plan. It comes from v0.2.x, whose reader was deleted with the original
	// generator. The config stays inactive (schema_version 0) and the slot
	// connected handler refuses the room with the v0.2.4 sentence (ap_net.cpp).
}

extern "C" int ctr_cfg_active(void)
{
	return ctr_cfg.schema_version >= 1;
}

// J03 (decision 7): the racer the N. Oxide garage loads as P2 for both Oxide
// races, or -1 for N. Oxide himself.
extern "C" int AP_BossFinalGarageOpponent(void)
{
	if (!ctr_cfg_active())
		return -1;
	return AP_BossEncounterFinalOpponent(&ctr_boss_encounters);
}

extern "C" const ctr_req *ctr_cfg_slide_coliseum_req(void)
{
	const ctr_req *r;
	if (ctr_cfg.schema_version < 1)
		return 0;
	r = &ctr_cfg.warp_pad_unlock[CTR_CFG_SLIDE_COLISEUM_PAD].stage1;
	return r->type != 0 ? r : 0;
}

extern "C" int ctr_cfg_warp_dest(int physPadLevelID)
{
	if (ctr_cfg.schema_version < 1)
		return physPadLevelID;
	// Dense pads 0..27 in warp_pad_map; cup pads 100..104 in gem_cup_map. Any other
	// LevelID has no map entry -> identity (safe to call unconditionally).
	if (physPadLevelID >= 0 && physPadLevelID < CTR_CFG_PAD_COUNT)
		return ctr_cfg.warp_pad_map[physPadLevelID];
	if (physPadLevelID >= 100 && physPadLevelID <= 104)
		return ctr_cfg.gem_cup_map[physPadLevelID - 100];
	return physPadLevelID;
}

extern "C" int ctr_cfg_warp_phys(int destTrackLevelID)
{
	if (ctr_cfg.schema_version < 1 || !ctr_valid_dest_or_cortex(destTrackLevelID))
		return destTrackLevelID;
	// Linear scan for the physical pad whose destination is destTrackLevelID, over
	// BOTH maps. The union of warp_pad_map (0..27) and gem_cup_map (100..104) is a
	// permutation over the participating pool (identity for non-shuffled pads), so
	// at most one physical pad maps here. If none does, return identity.
	for (int phys = 0; phys < CTR_CFG_PAD_COUNT; phys++)
		if (ctr_cfg.warp_pad_map[phys] == destTrackLevelID)
			return phys;
	for (int c = 0; c < 5; c++)
		if (ctr_cfg.gem_cup_map[c] == destTrackLevelID)
			return 100 + c;
	return destTrackLevelID;
}

extern "C" int ctr_cfg_cup_displaced(int cup)
{
	if (cup < 0 || cup >= 5)
		return 0;
	if (ctr_cfg.schema_version < 1 || !ctr_cfg.custom_tracks_ok)
		return 0;
	return (ctr_cfg.custom_track.replaces_cup_level_id - 100) == cup ? 1 : 0;
}

extern "C" int ctr_cfg_cup_leg(int cup, int leg)
{
	if (cup < 0 || cup >= 5 || leg < 0 || leg >= 4)
		return -1; // caller error -- no sane fallback
	if (ctr_cfg.schema_version >= 1)
		return ctr_cfg.gem_cup_legs[cup][leg];
	// Inactive (no slot_data / pre-connect): go straight to the cached vanilla
	// table rather than the zero-initialized ctr_cfg.gem_cup_legs, which a parse
	// may never have touched this session.
	return s_vanilla_cup_legs_ready ? s_vanilla_cup_legs[cup][leg] : -1;
}

extern "C" void ap_seedcfg_reject_late(const char *reason)
{
	content_plan::forget();
	// A later admission stage refuses an already-parsed seed (the block schema 3
	// fallback consistency check in ap/ap_net.cpp needs the room's location
	// union, which slot_data alone does not carry). Leave exactly what a parse
	// rejection leaves: the whole config inactive, no encounter data reachable,
	// the flag raised and the reason visible.
	ctr_cfg.schema_version = 0;
	ctr_cfg.relic_boxes = ctr_relic_config{};
	ctr_cfg.schema_newer = 0; // a refused room shows its reason, not the update banner
	ctr_cfg.hit.valid = 0;
	hit_reject("%s", (reason != NULL && reason[0] != '\0')
	                     ? reason
	                     : "seed refused at admission");
}

extern "C" int ap_seedcfg_rejected(void)
{
	return ctr_cfg.seed_rejected ? 1 : 0;
}

extern "C" const char *ap_seedcfg_reject_reason(void)
{
	return ctr_cfg.seed_reject_reason;
}

extern "C" const ctr_hit_encounters *ap_seedcfg_hit_encounters(void)
{
	if (ctr_cfg.schema_version < 1 || !ctr_cfg.hit.valid)
		return NULL;
	return &ctr_cfg.hit;
}
