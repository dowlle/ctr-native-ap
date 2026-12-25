#ifndef AP_VERIFY_LOGIC_H
#define AP_VERIFY_LOGIC_H
#include "ap_relic_ranks.h"
#include "ap_boost_tree.h"

// Pure 0.2.0 seed-verifier rules. Runtime ap_verify.c and the focused host
// harness share this file so character/capability/weapon gates are not tested
// through a second implementation.

#define AP_VF_ITEM_COUNT 267
#define AP_VF_BOOST_SHARED 27
#define AP_VF_PC_FIRST 31
#define AP_VF_WEAPON_FIRST 95
#define AP_VF_CHARACTER_FIRST 123
#define AP_VF_SLIDES_SHARED 233 // then one row per racer
#define AP_VF_FIRE_SHARED 250
// Custom racers follow the retail items: their numbers per racer, without spares.
#define AP_VF_CUSTOM_STRIDE 8
#define AP_VF_ITEM_TOTAL (AP_VF_ITEM_COUNT + AP_CUSTOM_RACER_MAX * AP_VF_CUSTOM_STRIDE)

typedef struct
{
	int boost_mode;
	int stats_mode;
	int character_unlocks;
	int starting_character;
	int itemsanity;
	int logic_difficulty;
	int shortcut_knowledge;
	int boost_blue_fire;    // Blue Fire rank above USF (Platinum floor on easy)
	AP_BoostTree boost_tree;
	unsigned racer_team;    // ctr_cfg.racer_team
	const unsigned char (*start_rank)[3]; // ctr_cfg.start_rank, or NULL
	int custom_racers;      // racers 16 and up; `items` then holds AP_VF_ITEM_TOTAL
	int oxide_final_cortex; // 1 when the Final Challenge is raced on Cortex Vortex
} AP_VerifyOptions;

// Wire roster slot -> engine character id. Mirrors AP_CAP_ROSTER_CHARACTER.
static const unsigned char AP_VF_ROSTER_CHARACTER[16] =
	{0, 3, 6, 7, 1, 12, 10, 9, 11, 8, 5, 2, 4, 14, 15, 13};

static int AP_VerifyRosterSlot(int character)
{
	int i;
	for (i = 0; i < 16; i++)
		if (AP_VF_ROSTER_CHARACTER[i] == character)
			return i;
	return -1;
}

static int AP_VerifyRacers(const AP_VerifyOptions *o)
{
	return AP_CUSTOM_RACER_FIRST + o->custom_racers;
}

static int AP_VerifyCustomRow(int character)
{
	return AP_VF_ITEM_COUNT + (character - AP_CUSTOM_RACER_FIRST) * AP_VF_CUSTOM_STRIDE;
}

static int AP_VerifyCharacterUnlocked(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int character)
{
	int slot;
	if (character < 0 || character >= AP_VerifyRacers(o) || AP_RacerOutsideTeam(o->racer_team, character))
		return 0;
	if (!o->character_unlocks || character == o->starting_character)
		return 1;
	if (character >= AP_CUSTOM_RACER_FIRST)
		return items[AP_VerifyCustomRow(character) + AP_CUSTOM_RACER_ITEM_UNLOCK] > 0;
	slot = AP_VerifyRosterSlot(character);
	return slot >= 0 && items[AP_VF_CHARACTER_FIRST + slot] > 0;
}

// A racer's row of a line that is shared or per racer.
static int AP_VerifyTreeCount(const int items[AP_VF_ITEM_COUNT], int mode, int shared,
	int character, int customOffset)
{
	if (mode != AP_BT_PER_RACER)
		return items[shared];
	return character >= AP_CUSTOM_RACER_FIRST ? items[AP_VerifyCustomRow(character) + customOffset]
		: items[shared + 1 + AP_VerifyRosterSlot(character)];
}

static int AP_VerifyBoostMeets(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int character, int perRacerRow, int rank)
{
	const AP_BoostTree *t = &o->boost_tree;
	return AP_BoostStateMeets(t, AP_BoostTreeState(t, o->boost_mode, 1,
		items[o->boost_mode == 1 ? AP_VF_BOOST_SHARED : perRacerRow],
		AP_VerifyTreeCount(items, t->slides, AP_VF_SLIDES_SHARED, character, AP_CUSTOM_RACER_ITEM_SLIDES),
		AP_VerifyTreeCount(items, t->fire_tree, AP_VF_FIRE_SHARED, character, AP_CUSTOM_RACER_ITEM_FIRE)), rank);
}

static int AP_VerifyCapabilityForCharacter(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int character, int boostMin,
	int needsStats)
{
	int boost, stats, chain;
	if (!AP_VerifyCharacterUnlocked(o, items, character))
		return 0;
	if (character >= AP_CUSTOM_RACER_FIRST)
	{
		boost = AP_VerifyCustomRow(character) + AP_CUSTOM_RACER_ITEM_BOOST;
		stats = AP_VerifyCustomRow(character) + AP_CUSTOM_RACER_ITEM_STATS;
	}
	else
	{
		boost = AP_VF_PC_FIRST + AP_VerifyRosterSlot(character) * 4;
		stats = boost + 1;
	}
	if (boostMin > 0 && AP_BoostTreeRanked(&o->boost_tree, o->boost_mode) &&
	    !AP_VerifyBoostMeets(o, items, character, boost, boostMin))
		return 0;
	if (needsStats && o->stats_mode != 0)
		for (chain = 1; chain < 4; chain++)
		{
			int count = o->stats_mode == 1
				? items[AP_VF_BOOST_SHARED + chain]
				: items[stats + chain - 1];
			if (o->start_rank)
				count += o->start_rank[character][chain - 1];
			if (needsStats < 1 || needsStats > 5 || count < AP_StatMinimum(needsStats, chain - 1))
				return 0;
		}
	return 1;
}

// All capability terms must be satisfied by one usable racer. A racer-locked
// pad pins that racer; an unlocked pad may use any currently playable racer.
static int AP_VerifyCapabilityGate(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int requiredCharacter, int boostMin,
	int needsStats)
{
	int character;
	if (requiredCharacter >= 0)
		return AP_VerifyCapabilityForCharacter(o, items, requiredCharacter,
			boostMin, needsStats);
	for (character = 0; character < AP_VerifyRacers(o); character++)
		if (AP_VerifyCapabilityForCharacter(o, items, character,
			boostMin, needsStats))
			return 1;
	return 0;
}

static int AP_VerifyWeaponOwned(const int items[AP_VF_ITEM_COUNT], int weapon)
{
	return weapon >= 0 && weapon < 11 && items[AP_VF_WEAPON_FIRST + weapon] > 0;
}

static int AP_VerifyUsefulWeaponFamilies(const int items[AP_VF_ITEM_COUNT])
{
	int n = 0;
	n += AP_VerifyWeaponOwned(items, 6);                         // Mask
	n += AP_VerifyWeaponOwned(items, 2) || AP_VerifyWeaponOwned(items, 10); // Missile
	n += AP_VerifyWeaponOwned(items, 1) || AP_VerifyWeaponOwned(items, 9);  // Bomb
	n += AP_VerifyWeaponOwned(items, 8);                         // Warpball
	n += AP_VerifyWeaponOwned(items, 7);                         // Clock
	return n;
}

static int AP_VerifyTigerDoorWeapon(const int items[AP_VF_ITEM_COUNT])
{
	static const unsigned char openers[] = {1, 9, 2, 10, 4, 5, 6};
	unsigned i;
	for (i = 0; i < sizeof openers; i++)
		if (AP_VerifyWeaponOwned(items, openers[i]))
			return 1;
	return 0;
}

typedef struct { unsigned char level, slot, boost, stats; } AP_VerifyBoxRule;
static const AP_VerifyBoxRule AP_VF_BOX_RULES[] = {
	{3,4,1,0},{3,9,1,0},{3,10,1,0},{8,2,1,0},{8,3,1,0},
	{5,6,1,0},{5,12,1,0},{5,7,1,1},{5,10,1,1},{1,2,0,0},
	{14,7,0,0},{12,14,1,0},{12,15,1,0},{12,9,1,1},{10,10,1,0},
	{10,11,2,0},{11,4,2,0},{11,5,2,0},{11,6,2,0},{11,7,2,0},
	{11,8,2,0},{11,9,2,0},{11,14,2,0},{11,15,2,0},{13,6,0,1},
	{13,13,2,0},{7,1,2,0},{7,2,2,0},{7,3,2,0},{7,4,2,0},
	{7,5,2,0},{7,6,2,0},{7,7,2,0},{7,8,2,1},{7,9,2,0},
	{7,13,2,0},{7,14,2,0},{7,15,2,0},{15,1,1,0},{4,5,0,0}
};

static void AP_VerifyBoxRequirement(int level, int slot, int *boost, int *stats)
{
	unsigned i;
	*boost = 0; *stats = 0;
	for (i = 0; i < sizeof AP_VF_BOX_RULES / sizeof AP_VF_BOX_RULES[0]; i++)
		if (AP_VF_BOX_RULES[i].level == level && AP_VF_BOX_RULES[i].slot == slot)
		{
			*boost = AP_VF_BOX_RULES[i].boost;
			*stats = AP_VF_BOX_RULES[i].stats;
			return;
		}
}

static int AP_VerifyBoxGate(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int slot, int requiredCharacter)
{
	int boost, stats;
	AP_VerifyBoxRequirement(level, slot, &boost, &stats);
	if (!AP_VerifyCapabilityGate(o, items, requiredCharacter, boost, stats))
		return 0;
	return !(o->itemsanity && level == 4 && slot == 5) ||
		AP_VerifyTigerDoorWeapon(items);
}

// The boost-rank term every capability rule is built from (apworld
// usf_finish.boost_term): vacuous while the boost chain is not randomized,
// otherwise the racer-aware capability gate at `boostMin`. The guard matters
// wherever no pad gate precedes the call to absorb the gate's racer-unlock
// check: the apworld term is unconditionally True in that case.
static int AP_VerifyBoostTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int requiredCharacter, int boostMin)
{
	if (!AP_BoostTreeRanked(&o->boost_tree, o->boost_mode) || boostMin <= 0)
		return 1;
	return AP_VerifyCapabilityGate(o, items, requiredCharacter, boostMin, 0);
}

// Tracks whose finish line needs USF (apworld capability_contract finish
// records): Hot Air Skyway and Cortex Castle always, Oxide Station unless the
// seed declared hard shortcut knowledge. Cortex Vortex has no level id here;
// its venue term is AP_VerifyOxideWinTerm's.
static int AP_VerifyFinishNeedsUSF(const AP_VerifyOptions *o, int level)
{
	return level == 7 || level == 10 ||
		(level == 13 && o->shortcut_knowledge != 2);
}

// apworld usf_finish.track_finish_term: the USF rank on a finish-gated track.
static int AP_VerifyFinishTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter)
{
	if (!AP_VerifyFinishNeedsUSF(o, level))
		return 1;
	return AP_VerifyBoostTerm(o, items, requiredCharacter, 2);
}

// Held 1st carries the track's finish term on Oxide Station (2026-08-14) and
// on Hot Air Skyway (issue #329, ruling 2026-09-27) -- capability_contract
// gate_held_first. Hot Air Skyway has no hard-knowledge escape; Oxide keeps
// its own. Held 3rd and Held 5th stay free on both.
static int AP_VerifyHeldFirstTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter)
{
	if (level != 7 && level != 13)
		return 1;
	return AP_VerifyFinishTerm(o, items, level, requiredCharacter);
}

// capability_contract.difficulty_gated_tracks(): the measured easy group
// (Crash Cove, Roo's Tubes, Tiger Temple, Coco Park, Mystery Caves, Blizzard
// Bluff, Sewer Speedway) and the ruled group (Papu's Pyramid, Dingo Canyon,
// Dragon Mines, Polar Pass, Tiny Arena, N. Gin Labs, Slide Coliseum, Turbo
// Track). Custom-track slots are gated too (CUSTOM_TRACK_SLOTS_RULED); their
// callers apply AP_VerifyDifficultyTerm directly because a slot has no level.
static int AP_VerifyDifficultyTrack(int level)
{
	static const unsigned char tracks[] =
		{3,6,4,14,9,2,8,5,0,1,12,15,11,16,17};
	unsigned i;
	for (i = 0; i < sizeof tracks; i++)
		if (tracks[i] == level) return 1;
	return 0;
}

// itemsanity.DIFFICULTY_WEAPON_FAMILY_MIN (ruling 2026-09-20).
#define AP_VF_DIFFICULTY_WEAPON_FAMILY_MIN 3

// The logic_difficulty term (apworld add_capability_difficulty_rules). It
// applies whenever Progressive Boost is on. With Itemsanity on it is "first
// boost rank OR three useful weapon families"; with Itemsanity off there are no
// weapon items, so the first boost rank alone (issue #329, 2026-09-27). Hard
// adds nothing.
static int AP_VerifyDifficultyTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int requiredCharacter)
{
	if (o->logic_difficulty == 2 || !AP_BoostTreeRanked(&o->boost_tree, o->boost_mode))
		return 1;
	if (AP_VerifyCapabilityGate(o, items, requiredCharacter, 1, 0))
		return 1;
	return o->itemsanity &&
		AP_VerifyUsefulWeaponFamilies(items) >= AP_VF_DIFFICULTY_WEAPON_FAMILY_MIN;
}

// Which locations on a difficulty-gated track take that term. `rung` is -1
// for the Trophy Race, otherwise the podium rung index (0 Held 1st, 1 Held
// 3rd, 2 Held 5th, 3 Finish on Podium, 4 Finish Any). Medium gates the Trophy
// Race only; easy also Finish on Podium and Held 1st.
static int AP_VerifyDifficultyGates(const AP_VerifyOptions *o, int rung)
{
	if (rung < 0)
		return o->logic_difficulty != 2;
	return o->logic_difficulty == 0 && (rung == 0 || rung == 3);
}

static int AP_VerifyDifficultyRungTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int rung, int requiredCharacter)
{
	if (!AP_VerifyDifficultyGates(o, rung))
		return 1;
	return AP_VerifyDifficultyTerm(o, items, requiredCharacter);
}

// One podium rung (apworld add_podium_placement_rules and _rung_rule). The
// rung is reachable from the track's own pad (`ownOpen`) or from a Gem Cup that
// legs the track (`cupOpen`, which the caller computes with the cup's own
// finish term, for held rungs too). The track branch of a finish rung (index 3
// and 4) also crosses the finish line; held rungs fire mid-race and need only
// the pad. Two terms then sit on the WHOLE rung, cup branch included: Held 1st
// takes the track's held-first USF term, and on easy Finish on Podium and Held
// 1st take the difficulty term. The difficulty term is not inherited through
// the track branch, so Finish (Any Position) and medium Finish on Podium stay
// free of it. Every term uses the track pad's racer.
static int AP_VerifyPodiumRung(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int rung,
	int requiredCharacter, int ownOpen, int cupOpen)
{
	int ok = ownOpen &&
		(rung < 3 || AP_VerifyFinishTerm(o, items, level, requiredCharacter));
	if (!ok && !cupOpen)
		return 0;
	if (rung == 0 && !AP_VerifyHeldFirstTerm(o, items, level, requiredCharacter))
		return 0;
	if (AP_VerifyDifficultyTrack(level) &&
		!AP_VerifyDifficultyRungTerm(o, items, rung, requiredCharacter))
		return 0;
	return 1;
}

// A retail (or trial) Trophy Race: the finish term plus, on a difficulty-gated
// track, the logic_difficulty term. Time Trials, CTR Token Challenges and
// letters inherit this through the apworld's can_reach of the Trophy Race.
static int AP_VerifyTrophyCapabilityGate(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter)
{
	if (!AP_VerifyFinishTerm(o, items, level, requiredCharacter))
		return 0;
	if (AP_VerifyDifficultyTrack(level) &&
		!AP_VerifyDifficultyRungTerm(o, items, -1, requiredCharacter))
		return 0;
	return 1;
}

// The win term of an Oxide encounter (apworld add_oxide_access_contract
// first_win_rule / final_win_rule): the first boost rank plus the venue's
// finish term, both unbound from any pad's racer lock because the race starts
// in the garage. The first challenge is raced on Oxide Station (USF or hard
// knowledge); the Final Challenge on the seed's venue, where Cortex Vortex
// needs USF with no escape. Applied to both Oxide LOCATIONS, and so to the
// goal that reads them.
static int AP_VerifyOxideWinTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int finalChallenge)
{
	if (!AP_VerifyBoostTerm(o, items, -1, 1))
		return 0;
	if (finalChallenge && o->oxide_final_cortex)
		return AP_VerifyBoostTerm(o, items, -1, 2);
	return AP_VerifyFinishTerm(o, items, 13, -1);
}

// Boss race win term (apworld add_boss_garage_rules): the first boost rank,
// plus the finish term of a USF boss track -- Pinstripe races Hot Air Skyway
// (boss index 3). Unbound from racer locks, like the Oxide encounters.
static int AP_VerifyBossWinTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int boss)
{
	if (!AP_VerifyBoostTerm(o, items, -1, 1))
		return 0;
	return boss != 3 || AP_VerifyFinishTerm(o, items, 7, -1);
}

// Relic tier boost gates, keyed by AP location code (ruling 2026-08-21,
// posting-pack fixing-pass session; supersedes the narrow 2026-08-19
// Labs-Platinum entry, which is subsumed by the Platinum USF row below).
// Mirrors apworld usf_finish.relic_tier_boost_min: every Gold and Platinum
// Time Trial requires the FIRST boost rank, and the USF-class tracks require
// the full two-boost rank -- Hot Air Skyway (row 12) and Oxide Station
// (row 15) on both tiers, N. Gin Labs (row 14) on Platinum only. Since the
// 2026-09-17 review every Platinum needs rank 2 on easy and medium, and rank
// 3 on easy with Blue Fire; hard keeps the per-track minima. Sapphire
// (35012000 block) carries no gate. Rows are the apworld's canonical relic
// track order (35012000 + tier*100 + row, tier 1 = Gold, 2 = Platinum),
// NOT game level ids -- keying by code sidesteps that identity space.
#define AP_VF_LOC_LABS_PLATINUM 35012214L

static int AP_VerifyLocationBoostMin(const AP_VerifyOptions *o, long code)
{
	long tier, row;
	if (code < 35012100L || code > 35012217L)
		return 0;
	tier = (code - 35012000L) / 100L; /* 1 Gold, 2 Platinum */
	row = (code - 35012000L) % 100L;
	if (row > 17L)
		return 0;
	if (tier == 1L)
		return (row == 12L || row == 15L) ? 2 : 1;
	if (o->logic_difficulty <= 1)
		return (o->logic_difficulty == 0 && o->boost_blue_fire) ? 3 : 2;
	return (row == 12L || row == 14L || row == 15L) ? 2 : 1;
}

// The per-location boost term: the bare capability at the tier's rank,
// racer-aware, and vacuous when the boost chain is not randomized. Not the
// finish term -- tier gates have no hard-knowledge escape, because route
// knowledge does not substitute for boost reserves on a relic pace (and for
// N. Gin Labs does not restore the unreachable boxes).
static int AP_VerifyLocationCapabilityGate(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], long code, int requiredCharacter)
{
	return AP_VerifyBoostTerm(o, items, requiredCharacter,
		AP_VerifyLocationBoostMin(o, code));
}

// Relic Race Perfect crate term (#49, apworld usf_finish.relic_perfect_boost_
// min). A perfect check takes its track's Relic Race entry rule, which is what
// the Sapphire Time Trial gets, and no relic-time tier term. The only per-track
// crate term is N. Gin Labs (level 11): two of its time crates need USF.
#define AP_VF_LEVEL_N_GIN_LABS 11

static int AP_VerifyRelicPerfectBoostMin(int level)
{
	return level == AP_VF_LEVEL_N_GIN_LABS ? 2 : 0;
}

// `<track>: Relic Race Perfect` (apworld add_time_trial_and_ctr_requirements).
// With the track's Trophy Race in the seed: that Trophy Race (its finish and
// difficulty terms), any stage 2 and the crate term. Without one (a trial
// track whose race option is off) the apworld installs no rule, so pad access
// alone. `padOpen` and `stage2Met` are the caller's route inputs.
static int AP_VerifyRelicPerfect(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter,
	int padOpen, int trophyExists, int stage2Met)
{
	if (!padOpen)
		return 0;
	if (!trophyExists)
		return 1;
	return AP_VerifyTrophyCapabilityGate(o, items, level, requiredCharacter) &&
		stage2Met &&
		AP_VerifyBoostTerm(o, items, requiredCharacter,
			AP_VerifyRelicPerfectBoostMin(level));
}

// Hit Character uses weapon item indices, not held IDs. A Turbo squash
// earns credit in a race but cannot be required. Clock gives no credit.
#define AP_VF_HIT_LEVEL_COUNT 18
#define AP_VF_HIT_FIRST_GUEST 8

// Earlier rooms require Bomb, Missile or their triples. New rooms also
// allow TNT, Beaker, Shield Bubble, Mask and Warpball.
#define AP_VF_HIT_LEGACY ((1u << 1) | (1u << 2) | (1u << 9) | (1u << 10))
#define AP_VF_HIT_METHODS (AP_VF_HIT_LEGACY | (1u << 3) | (1u << 4) | (1u << 5) | (1u << 6) | (1u << 8))

static int AP_VerifyHitWeaponSet(const int items[AP_VF_ITEM_COUNT], unsigned methods)
{
	for (int weapon = 0; weapon < 11; ++weapon)
		if ((methods & (1u << weapon)) && AP_VerifyWeaponOwned(items, weapon))
			return 1;
	return 0;
}

static int AP_VerifyHitMethodOwned(const int items[AP_VF_ITEM_COUNT])
{
	return AP_VerifyHitWeaponSet(items, AP_VF_HIT_METHODS);
}

// What the sweep knows about one Hit target, gathered by the caller.
//   route_open[L]   ordinary destination L (0..17) can host a Hit race (a
//                   trial only when its race option is on), a pad loads it,
//                   and that pad is open (hub, pad requirement, racer lock).
//   pad_lock[L]     that pad's locked racer, -1 when the pad is not locked.
//   boss_reached    an enabled boss encounter whose identity is the target is
//                   reachable. Guests only: the apworld builds no boss route
//                   for a default racer.
//   trigger_reached one of the guest's CREATED unlock wins is reachable.
//   fallback_keys   the guest's Key fallback (0 = none). It replaces the
//                   trigger when none of the guest's unlock wins exists.
//   keys_held       Keys in the simulated inventory.
typedef struct
{
	unsigned char route_open[AP_VF_HIT_LEVEL_COUNT];
	signed char pad_lock[AP_VF_HIT_LEVEL_COUNT];
	int boss_reached;
	int trigger_reached;
	int fallback_keys;
	int keys_held;
} AP_VerifyHitInputs;

// One ordinary route (apworld _appearance_players and _ordinary_predicate): a
// pad locked to the target proves nothing, a locked pad seats its own racer,
// and an unlocked pad needs any selectable racer other than the target.
static int AP_VerifyHitOrdinaryRoute(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int target, int lock)
{
	int character;
	if (lock == target)
		return 0;
	if (lock >= 0)
		return AP_VerifyCharacterUnlocked(o, items, lock);
	for (character = 0; character < AP_VerifyRacers(o); character++)
		if (character != target && AP_VerifyCharacterUnlocked(o, items, character))
			return 1;
	return 0;
}

// The Hit <target> rule. Itemsanity needs a hit method item. A guest (engine
// id 8..15) is hit in its own boss encounter, or in an ordinary race once it is
// seated: by a reachable unlock win, or by the Key fallback when no unlock win
// exists in the seed. A default racer (0..7) needs only an ordinary route.
static int AP_VerifyHitTarget(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int target, const AP_VerifyHitInputs *in)
{
	int level;
	if (target < 0 || target >= 16)
		return 0;
	if (o->itemsanity && !AP_VerifyHitMethodOwned(items))
		return 0;
	if (target >= AP_VF_HIT_FIRST_GUEST)
	{
		if (in->boss_reached)
			return 1;
		if (in->fallback_keys > 0)
		{
			if (in->keys_held < in->fallback_keys)
				return 0;
		}
		else if (!in->trigger_reached)
			return 0;
	}
	for (level = 0; level < AP_VF_HIT_LEVEL_COUNT; level++)
		if (in->route_open[level] &&
			AP_VerifyHitOrdinaryRoute(o, items, target, in->pad_lock[level]))
			return 1;
	return 0;
}

// One cup LEG's finish term. The apworld's usf_term is unconditionally True
// when the boost chain is not randomized and never evaluates a racer, while
// AP_VerifyCapabilityGate always checks the pinned racer's unlock. Guarding
// here keeps a legacy seed with a racer-locked USF leg pad from reporting the
// whole cup blocked.
static int AP_VerifyCupLegCapability(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter)
{
	return AP_VerifyFinishTerm(o, items, level, requiredCharacter);
}

// A track's letters as the seed created them. `present` marks a created letter
// location (mode 1 and 2), `item` the item index of that track's letter item,
// -1 when this build has none.
typedef struct
{
	int mode; // lettersanity mode: 0 off, 1 locations, 2 both, 3 items
	int present[3];
	int item[3];
} AP_VerifyLetterSet;

#define AP_VF_WEAPON_TURBO 0
#define AP_VF_WEAPON_MASK 6

// The extra terms a CTR Token Challenge carries on top of its entry rule
// (apworld add_time_trial_and_ctr_requirements and add_lettersanity_rules):
// the first boost rank at every difficulty (ruling 2026-09-20); Oxide
// Station's USF with no escape while a physical T or R has to be taken; the
// Tiger Temple door opener while Itemsanity models weapons and R is needed;
// and in modes 2 and 3 the track's letter items.
static int AP_VerifyTokenTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter,
	const AP_VerifyLetterSet *letters)
{
	int letter;
	if (!AP_VerifyBoostTerm(o, items, requiredCharacter, 1))
		return 0;
	if (level == 13 &&
		(letters->mode != 2 || letters->present[1] || letters->present[2]) &&
		!AP_VerifyBoostTerm(o, items, requiredCharacter, 2))
		return 0;
	if (level == 4 && o->itemsanity &&
		(letters->mode != 2 || letters->present[2]) &&
		!AP_VerifyTigerDoorWeapon(items))
		return 0;
	if (letters->mode == 2 || letters->mode == 3)
		for (letter = 0; letter < 3; letter++)
			if ((letters->mode == 3 || letters->present[letter]) &&
				(letters->item[letter] < 0 || items[letters->item[letter]] <= 0))
				return 0;
	return 1;
}

// A trial CTR Token Challenge (#203, Slide Coliseum or Turbo Track). It exists
// only with its trial Trophy Race and takes the retail token rule: that Trophy
// Race (the ruled-group difficulty term), any stage 2, then the token term
// (first-boost floor and, in lettersanity modes 2 and 3, the letter items).
static int AP_VerifyTrialTokenChallenge(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int requiredCharacter,
	int padOpen, int stage2Met, const AP_VerifyLetterSet *letters)
{
	return padOpen &&
		AP_VerifyTrophyCapabilityGate(o, items, level, requiredCharacter) &&
		stage2Met &&
		AP_VerifyTokenTerm(o, items, level, requiredCharacter, letters);
}

// Per-letter capability terms on top of the shared token-challenge entry rule
// (apworld add_lettersanity_rules): Oxide Station T and R need USF with no
// hard-knowledge escape; Tiger Temple R needs a door opener while Itemsanity
// models weapons; Papu's Pyramid C and T need the first boost rank, or Turbo or
// Mask while Itemsanity is on. `letter` is 0 C, 1 T, 2 R.
static int AP_VerifyLetterTerm(const AP_VerifyOptions *o,
	const int items[AP_VF_ITEM_COUNT], int level, int letter,
	int requiredCharacter)
{
	if (level == 13 && (letter == 1 || letter == 2))
		return AP_VerifyBoostTerm(o, items, requiredCharacter, 2);
	if (level == 4 && letter == 2 && o->itemsanity)
		return AP_VerifyTigerDoorWeapon(items);
	if (level == 5 && (letter == 0 || letter == 1) && AP_BoostTreeRanked(&o->boost_tree, o->boost_mode))
		return AP_VerifyCapabilityGate(o, items, requiredCharacter, 1, 0) ||
			(o->itemsanity && (AP_VerifyWeaponOwned(items, AP_VF_WEAPON_TURBO) ||
				AP_VerifyWeaponOwned(items, AP_VF_WEAPON_MASK)));
	return 1;
}

#endif
