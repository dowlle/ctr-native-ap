#ifndef AP_ITEMSANITY_LOGIC_H
#define AP_ITEMSANITY_LOGIC_H

// Pure, engine-independent itemsanity rules. Kept in a header so the runtime
// hook and the focused host harness exercise the exact same classification and
// roll-then-substitute algorithm.

#define AP_ITEMSANITY_WEAPON_COUNT 11
#define AP_ITEMSANITY_NO_ITEM 0xF

// Frozen 0.2.0 datapackage append: the weapon items occupy apworld item indexes
// 95..105 in held ID order (0..4, 6..11). It lives here rather than beside the
// receive path in ap_hooks.c so the reward-display policy can classify a weapon
// unlock (#219) without pulling in the runtime.
#define AP_ITEMSANITY_ITEM_FIRST_INDEX 95

// Optional ctr_options.itemsanity_roll_behavior. Zero preserves old rooms.
enum {
	AP_ITEMSANITY_ROLL_CLASSIC = 0,
	AP_ITEMSANITY_ROLL_WEIGHTED = 1,
	AP_ITEMSANITY_ROLL_PRIORITY = 2,
};

static int AP_ItemsanityWeaponIndex(int heldItemID)
{
	if (heldItemID >= 0 && heldItemID <= 4)
		return heldItemID;
	if (heldItemID >= 6 && heldItemID <= 11)
		return heldItemID - 1;
	return -1;
}

static int AP_ItemsanityCanonicalWeapon(int heldItemID)
{
	// Spring is rewritten to Turbo by vanilla immediately after the roll.
	return heldItemID == 5 ? 0 : heldItemID;
}

static long AP_ItemsanityLocationCode(int heldItemID, int juiced)
{
	int index = AP_ItemsanityWeaponIndex(heldItemID);
	return index < 0 ? -1 : 35016000L + index * 2 + (juiced != 0);
}

// RULED 2026-08-20: "The weapon should not arrive in the arenas at all,
// itemsanity also applies to arenas."
//
// That ruling removed the Crystal Challenge ownership exception outright. This
// predicate used to carry a `!isCrystal` term and was its single enforcement
// point. The parameter is retained and every call site still passes the real
// mode bit, so the harness can pin that a Crystal Challenge is now filtered like
// any other Adventure context, and so a future exception has an obvious home. Do
// not reintroduce the term without a ruling that supersedes the one above.
//
// Two consequences worth naming here, because neither is visible from this
// function. The arena hardcode in VehPhysGeneral_SetHeldItem does not route
// through any filter, so it carries a gate of its own,
// AP_ItemsanityFilterCrystalGrant. And the check-mint site keeps its separate
// ownership test, AP_ItemsanityUseIsOwned, which is now defence in depth rather
// than the only thing standing between an arena and an unearned check.
static int AP_ItemsanityShouldFilter(int featureActive, int isLocal,
	int isAdventure, int isBattle, int isCrystal)
{
	(void)isCrystal;
	return featureActive && isLocal && isAdventure && !isBattle;
}

// Check fan-out for one committed weapon use. `heldItemID` must be the id the
// player actually held. It is NOT the id the fire path receives: the shared
// Bomb/Missile code in VehPickupItem_ShootOnCirclePress rewrites 1 (Bomb),
// 10 (Bomb x3) and 11 (Missile x3) to 2 (Missile) before ShootNow runs, so a
// hook reading the fire-time weapon id would mint Missile checks for four
// different weapons. Writes -1 for an id that mints nothing (Spring and the two
// battle-only ids). Returns 1 when the juiced companion is earned as well.
static int AP_ItemsanityUseCodes(int heldItemID, int numWumpas,
	long *plain, long *juiced)
{
	int isJuiced = numWumpas >= 10;
	*plain = AP_ItemsanityLocationCode(heldItemID, 0);
	*juiced = isJuiced ? AP_ItemsanityLocationCode(heldItemID, 1) : -1;
	return isJuiced;
}

// True when `heldItemID` needs no ownership substitution: either it is not one
// of the 11 gated weapons at all (nothing to gate, so vanilla wins) or the
// player has received it.
static int AP_ItemsanityRollAllowed(int heldItemID,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	int index = AP_ItemsanityWeaponIndex(AP_ItemsanityCanonicalWeapon(heldItemID));
	return index < 0 || owned[index] != 0;
}

// Ownership precondition for MINTING a check from a committed use.
//
// Ruled 2026-08-20, reversing the 2026-08-10 "over-permissive slack" ruling for
// the same reason the boss-race half was reversed on 08-19: a tester rolled and
// fired the arena's Turbo in a Crystal Challenge without owning the `Turbo`
// weapon item and banked location 35016000, which races correctly refuse.
//
// Since the 2026-08-20 arena ruling this is DEFENCE IN DEPTH, not the only gate:
// AP_ItemsanityFilterCrystalGrant now refuses the arena grant itself, so an
// unowned weapon should never reach a fire in the first place. This stays because
// the mint site is the one place every committed use passes through, whatever
// granted the weapon, and because a grant path that forgets its own gate should
// fail closed rather than pay out a check.
//
// Every path into the mint site holds an owned weapon once the filters above have
// run, so this is a no-op for ADVENTURE races, for boss assistance and for a
// correctly gated arena. Outside Adventure nothing is filtered at all, so there
// it is a real gate rather than a no-op; the call site in ap_hooks.c carries the
// reasoning. It is deliberately the same predicate the draw filter uses, so the
// two can never disagree about what "owned" means. Ids that mint nothing anyway
// (the two battle-only ids) stay allowed here and are dropped by the -1 codes.
static int AP_ItemsanityUseIsOwned(int heldItemID,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	return AP_ItemsanityRollAllowed(heldItemID, owned);
}

// Held-id bit, for the substitution exclusion masks below.
#define AP_ITEMSANITY_ID_BIT(id) (1u << (id))

// Vanilla keeps two engine-wide invariants by rewriting an already-settled item:
// at most one Warpball in play (WARPBALL_HELD), and at most two drivers holding
// 3 Missiles (numPlayersWith3Missiles). A substitution that could hand either of
// those back would break the very rule it is standing inside, and neither cap
// site does the flag/counter bookkeeping for a fresh grant. Both stay out of
// every downstream substitution pool.
#define AP_ITEMSANITY_CAPPED_IDS \
	(AP_ITEMSANITY_ID_BIT(0x9) | AP_ITEMSANITY_ID_BIT(0xb))

// Shared eligibility walk. Selects the roll-th received entry of the same
// rank-weighted table, skipping any canonical id whose bit is set in
// `excludedMask` (0 excludes nothing). Reusing the original roll value keeps the
// choice deterministic and consumes no extra RNG draw. Callers with no weighted
// table in scope (the undecided-rank roll) fall back to the frozen 11-weapon
// list, which still preserves ownership. Returns the canonical id, so a Spring
// table entry resolves to Turbo directly: downstream substitutions run after
// vanilla's own Spring rewrite, so returning the raw entry there would leave a
// live Spring in Adventure. Returns the no-item sentinel when nothing is
// eligible.
static int AP_ItemsanitySelectOwned(unsigned roll, unsigned excludedMask,
	const unsigned char *table, int tableCount,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	static const unsigned char allWeapons[AP_ITEMSANITY_WEAPON_COUNT] =
		{0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11};
	int eligible = 0;
	int selected;
	int canonical;
	int index;
	int i;

	if (table == 0 || tableCount <= 0)
	{
		table = allWeapons;
		tableCount = AP_ITEMSANITY_WEAPON_COUNT;
	}

	for (i = 0; i < tableCount; i++)
	{
		canonical = AP_ItemsanityCanonicalWeapon(table[i]);
		index = AP_ItemsanityWeaponIndex(canonical);
		if (index >= 0 && owned[index] &&
		    !(excludedMask & AP_ITEMSANITY_ID_BIT(canonical)))
			eligible++;
	}
	if (eligible == 0)
		return AP_ITEMSANITY_NO_ITEM;

	selected = (int)(roll % (unsigned)eligible);
	for (i = 0; i < tableCount; i++)
	{
		canonical = AP_ItemsanityCanonicalWeapon(table[i]);
		index = AP_ItemsanityWeaponIndex(canonical);
		if (index >= 0 && owned[index] &&
		    !(excludedMask & AP_ITEMSANITY_ID_BIT(canonical)) && selected-- == 0)
			return canonical;
	}
	return AP_ITEMSANITY_NO_ITEM;
}

// Substitution pool for a filtered roll: the FULL weapon list, never the
// position-weighted table the roll came from.
//
// Ruled 2026-08-17. Substituting only from the rank-weighted table left an
// unlocked weapon unusable purely because of race position: vanilla offers Mask
// in back-of-pack tables only, so a player who owned Mask and nothing else drew
// Empty Crates on every roll while leading, and itemsanity read as broken rather
// than restrictive. Unlocking a weapon has to mean it can actually appear.
//
// Rank weighting is NOT discarded: both filters below honour the vanilla roll
// first whenever it is a weapon the player owns, so ordinary position weighting
// still decides every roll it can pay out. This pool governs only the case that
// previously fell through to Wumpa.
//
// A null table is the documented "no weighted table in scope" path in
// AP_ItemsanitySelectOwned, which is exactly the semantics wanted here, so this
// reuses it rather than adding a second walk.
#define AP_ITEMSANITY_FULL_POOL      0
#define AP_ITEMSANITY_FULL_POOL_SIZE 0

// Roulette draw filter: preserve the original weighted roll when it is received,
// otherwise substitute from the full owned pool. Nothing is excluded here: this
// runs upstream of every vanilla cap, so a substituted Warpball or Missile x3
// still passes through the caps' own bookkeeping exactly like a natural roll.
//
// `table`/`tableCount` stay in the signature: the caller's table is still the
// thing `rolled` came from, and keeping the parameters means a future ruling can
// re-narrow the pool without touching every call site.
static int AP_ItemsanitySubstituteRoll(int rolled, unsigned roll,
	const unsigned char *table, int tableCount,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	(void)table;
	(void)tableCount;
	if (AP_ItemsanityRollAllowed(rolled, owned))
		return rolled;
	return AP_ItemsanitySelectOwned(roll, 0, AP_ITEMSANITY_FULL_POOL,
	                                AP_ITEMSANITY_FULL_POOL_SIZE, owned);
}

// Downstream substitution filter. Vanilla's single-warpball rule and its
// two-holders-of-3-missiles cap rewrite the settled item AFTER the draw filter
// has run, so on their own they can hand out a weapon that was never received.
// Every ordinary substitution goes through here; the Crystal Challenge hardcode
// is the only remaining ruled bypass. Both capped ids are always excluded, per
// AP_ITEMSANITY_CAPPED_IDS.
static int AP_ItemsanitySubstituteDownstreamMasked(int proposed, unsigned roll,
	unsigned extraExcluded, const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	int canonical = AP_ItemsanityCanonicalWeapon(proposed);
	if (AP_ItemsanityRollAllowed(proposed, owned) &&
	    !(canonical >= 0 && canonical < 32 &&
	      (extraExcluded & AP_ITEMSANITY_ID_BIT(canonical))))
		return proposed;
	return AP_ItemsanitySelectOwned(roll, AP_ITEMSANITY_CAPPED_IDS | extraExcluded,
	                                AP_ITEMSANITY_FULL_POOL,
	                                AP_ITEMSANITY_FULL_POOL_SIZE, owned);
}

// Unmasked form (boss races, ordinary rolls): the full unlocked pool.
static inline int AP_ItemsanitySubstituteDownstream(int proposed, unsigned roll,
	const unsigned char *table, int tableCount,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	(void)table;
	(void)tableCount;
	return AP_ItemsanitySubstituteDownstreamMasked(proposed, roll, 0, owned);
}

// A4-46: Warp Ball steers along the track's restart-point path. A Crystal
// Challenge arena has no such path (or a custom arena may ship a stub), so a
// Warp Ball fired there walks off a null or empty node table and crashes. The
// arena grant therefore never hands one out. The retail arena pool is only Bomb
// and Turbo, so excluding it loses nothing retail ever offered.
#define AP_ITEMSANITY_WARPBALL_ID 0x9

// Path gate shared by the fire-site safety net. Retail tracks always have far
// more than three restart points (CAM.c treats more than two as a fly-in
// track), so a count below that or a null table means "no path to follow".
// Battle and Crystal Challenge modes never use one whatever the data says.
static inline int AP_WarpballPathUsable(int battleOrCrystal, int restartCount,
	int hasRestartTable)
{
	return !battleOrCrystal && hasRestartTable && restartCount >= 3;
}

// Crystal Challenge weapon pool mask (A5-8). Ruled 2026-11-15: a
// Crystal Challenge with Itemsanity draws only from the useful weapons the
// player has unlocked. Allowed held ids: 0 Turbo, 1 Bomb, 2 Missile, 6 Shield
// Bubble, 7 Mask, 10 Bomb x3, 11 Missile x3 (Spring, id 5, canonicalises to
// Turbo). Excluded: 3 TNT/Nitro, 4 Beaker, 8 N. Tropy Clock and 9 Warp Ball.
// Warp Ball was already excluded by A4-46 (no restart-point path in an arena),
// so a lone excluded unlock leaves the slot empty, the same ruled shape as no
// unlocks at all. Boss races keep the full unlocked pool.
#define AP_ITEMSANITY_CRYSTAL_EXCLUDED_IDS \
	(AP_ITEMSANITY_ID_BIT(3) | AP_ITEMSANITY_ID_BIT(4) | \
	 AP_ITEMSANITY_ID_BIT(8) | AP_ITEMSANITY_ID_BIT(AP_ITEMSANITY_WARPBALL_ID))
#define AP_ITEMSANITY_ARENA_EXCLUDED_IDS AP_ITEMSANITY_CRYSTAL_EXCLUDED_IDS

// Boss-race catch-up ladder, strongest rung first. Retail's block names only
// two of these ids itself (Missile x3 as the escalation target, single Missile
// as the Komodo Joe cap); Bomb x3 and Bomb are a RULING by analogy, chosen as
// the closest owned firepower when missiles are locked, not a derivation from
// retail data. Mask, Clock and Warpball are the draws the rewrite REPLACES, so
// no rung may hand one back. (Warpball's one-at-a-time flag is not the reason:
// the boss block runs before the claim, so a Warpball leaving this block is
// claimed normally.)
#define AP_ITEMSANITY_BOSS_ASSIST_LADDER       {0xb, 0xa, 0x2, 0x1}
#define AP_ITEMSANITY_BOSS_ASSIST_LADDER_COUNT 4

// Ownership guard for the whole boss-race rewrite block.
//
// Ruled 2026-08-19: boss assistance is preserved but stops being an ownership
// bypass. `rolled` is the already draw-filtered item the block started from and
// `proposed` is what vanilla settled on. The result is, in order: `proposed`
// when the block rewrote nothing or the player owns it; otherwise the strongest
// owned rung strictly below `proposed`; otherwise `rolled`. A rung is never
// selected ABOVE `proposed`, which is what keeps the Komodo Joe cap intact:
// that line rewrites an owned Missile x3 DOWN, so handing the draw back there
// would undo the cap, and the no-item sentinel applies instead.
//
// No roll is consumed. Assistance is a fixed ladder rather than a draw, so
// taking the strongest owned rung preserves its "you are losing, here is your
// best weapon" meaning and stays deterministic for a given owned set.
static int AP_ItemsanityBossAssistWeapon(int rolled, int proposed,
	const unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT])
{
	static const unsigned char ladder[AP_ITEMSANITY_BOSS_ASSIST_LADDER_COUNT] =
		AP_ITEMSANITY_BOSS_ASSIST_LADDER;
	int proposedRung = -1;
	int rolledRung = -1;
	int i;

	// Self-enforced precondition: `rolled` must already have passed the draw
	// filter. Today every path into the boss block does (the two-driver boss
	// itemsets are both filtered), but the undecided-rank default arm is not,
	// so if a future config ever routes it here the guard fails closed to the
	// sentinel instead of handing the unfiltered draw back.
	if (rolled != AP_ITEMSANITY_NO_ITEM &&
	    !AP_ItemsanityRollAllowed(rolled, owned))
		return AP_ITEMSANITY_NO_ITEM;

	if (proposed == rolled)
		return proposed;

	if (AP_ItemsanityRollAllowed(proposed, owned))
		return proposed;

	for (i = 0; i < AP_ITEMSANITY_BOSS_ASSIST_LADDER_COUNT; i++)
	{
		if (ladder[i] == proposed)
			proposedRung = i;
		if (ladder[i] == rolled)
			rolledRung = i;
	}

	// Every rewrite the block performs today lands on a ladder rung. An
	// unrecognised target means the vanilla chain grew a case this ladder does
	// not describe, so keep the draw rather than invent a replacement for it.
	if (proposedRung < 0)
		return rolled;

	for (i = proposedRung + 1; i < AP_ITEMSANITY_BOSS_ASSIST_LADDER_COUNT; i++)
		if (AP_ItemsanityRollAllowed((int)ladder[i], owned))
			return (int)ladder[i];

	// Nothing at or below the proposed rung is owned. Keeping the draw is only
	// legal when the draw is not a STRONGER rung than the one vanilla settled
	// on, which is the Komodo Joe case: handing that draw back would undo the
	// cap, so the ruled no-item sentinel applies instead.
	if (rolledRung >= 0 && rolledRung < proposedRung)
		return AP_ITEMSANITY_NO_ITEM;

	return rolled;
}

// #452: does any received weapon still have an unchecked use check? Logic puts
// every itemsanity location in the Menu region behind its weapon item alone, so
// it assumes some race is always open to fire in. Native closes a pad once its
// own locations are checked, which stranded a weapon received after every open
// pad was done. A true here keeps retail race pads raceable (AP_PadState).
// useLeft[i] is 1 while weapon index i has a plain or juiced check this seed
// carries that the server has not checked.
static inline int AP_ItemsanityUseLeftPure(const unsigned char *owned,
	const unsigned char *useLeft)
{
	int i;

	for (i = 0; i < AP_ITEMSANITY_WEAPON_COUNT; i++)
	{
		if (owned[i] && useLeft[i])
			return 1;
	}
	return 0;
}

#endif
