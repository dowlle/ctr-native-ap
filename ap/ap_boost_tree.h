#ifndef AP_BOOST_TREE_H
#define AP_BOOST_TREE_H

#include "ap_custom_racers.h"

// How a room hands out Boost, timed slide boosts and Blue Fire. One reading of
// the item counts for the kart, the logic and the checks of a room's plan.
// All zero is a room without these settings: three slide boosts for everybody
// who has Boost, and Blue Fire as the last copy of the Boost line.
typedef struct
{
	int max_slides; // 1 to 5, 0 reads as 3
	int slides;     // 0 no items, 1 shared, 2 per racer, 3 in the Boost line
	int blue_fire;  // 0 on every pad, 1 on super pads only, 2 first those and then every pad
	int fire_tree;  // 0 in the Boost line, 1 shared, 2 per racer
} AP_BoostTree;

enum { AP_BT_SHARED = 1, AP_BT_PER_RACER = 2, AP_BT_WITH_BOOST = 3 };
enum { AP_BT_SUPER_PADS = 1, AP_BT_STAGES = 2 };
enum { AP_BT_DEFAULT_SLIDES = 3, AP_BT_MAX_SLIDES = 5 };

// What a check can ask of one racer, and what a kart drives with.
enum
{
	AP_BR_NONE,
	AP_BR_BOOST,
	AP_BR_USF,
	AP_BR_FIRE,      // Blue Fire, with two stages only from super pads
	AP_BR_FIRE_PADS, // the second stage: from every pad
};

#define AP_SLIDE_ITEM_SHARED 35010233L
#define AP_SLIDE_ITEM_FIRST 35010234L // in the AP world's roster order
#define AP_FIRE_ITEM_SHARED 35010250L
#define AP_FIRE_ITEM_FIRST 35010251L

typedef struct { int level, slides, stage; } AP_BoostState;

static inline int AP_BoostTreeSlides(const AP_BoostTree *t)
{
	return t->max_slides ? t->max_slides : AP_BT_DEFAULT_SLIDES;
}

static inline int AP_BoostTreeStages(const AP_BoostTree *t, int blueFire)
{
	return !blueFire ? 0 : t->blue_fire == AP_BT_STAGES ? 2 : 1;
}

static inline int AP_BoostTreeHasSlideItems(const AP_BoostTree *t)
{
	return t->slides == AP_BT_SHARED || t->slides == AP_BT_PER_RACER;
}

// Do checks carry boost ranks at all?
static inline int AP_BoostTreeRanked(const AP_BoostTree *t, int boostMode)
{
	return boostMode != 0 || AP_BoostTreeHasSlideItems(t);
}

static inline int AP_BoostTreeTopRank(const AP_BoostTree *t, int boostMode, int blueFire)
{
	if (!boostMode) { return AP_BoostTreeHasSlideItems(t) ? AP_BR_USF : AP_BR_NONE; }
	return AP_BR_USF + AP_BoostTreeStages(t, blueFire);
}

// Slide boosts a rank asks for, the number the Boost line would have given.
static inline int AP_BoostTreeRankSlides(const AP_BoostTree *t, int rank)
{
	const int most = AP_BoostTreeSlides(t), need = rank < 3 ? rank : 3;
	return need < most ? need : most;
}

// Copies of the Boost line up to a rank: Boost with the first slide, the second
// slide, USF, the other slides, Blue Fire.
static inline int AP_BoostTreeCopies(const AP_BoostTree *t, int rank)
{
	const int extra = t->slides == AP_BT_WITH_BOOST ? AP_BoostTreeSlides(t) - 1 : 0;
	if (rank <= AP_BR_BOOST) { return rank; }
	if (rank == AP_BR_USF) { return AP_BR_USF + (extra > 0); }
	return AP_BR_USF + extra + (t->fire_tree ? 0 : rank - AP_BR_USF);
}

static inline int AP_BoostTreeLine(const AP_BoostTree *t, int blueFire)
{
	const int stages = AP_BoostTreeStages(t, blueFire);
	return AP_BoostTreeCopies(t, stages ? AP_BR_USF + stages : AP_BR_USF) +
	       (!stages && t->slides == AP_BT_WITH_BOOST && AP_BoostTreeSlides(t) > 2 ? AP_BoostTreeSlides(t) - 2 : 0);
}

// The three counts are the copies this racer may use. Without Progressive Boost
// everybody has USF.
static inline AP_BoostState AP_BoostTreeState(const AP_BoostTree *t, int boostMode, int blueFire,
                                              int boost, int slides, int fire)
{
	const int most = AP_BoostTreeSlides(t), stages = boostMode ? AP_BoostTreeStages(t, blueFire) : 0;
	const int usf = AP_BoostTreeCopies(t, AP_BR_USF);
	AP_BoostState s = {AP_BR_USF, most, 0};
	if (boostMode) { s.level = boost >= usf ? AP_BR_USF : boost >= AP_BR_BOOST ? AP_BR_BOOST : AP_BR_NONE; }
	if (AP_BoostTreeHasSlideItems(t)) { s.slides = slides < most ? slides : most; }
	else if (t->slides == AP_BT_WITH_BOOST)
	{
		s.slides = boost >= usf ? boost - 1 : boost; // one copy of the line is USF
		if (s.slides > most) { s.slides = most; }
	}
	if (s.level == AP_BR_NONE) { s.slides = 0; }
	if (!t->fire_tree) { fire = boost - AP_BoostTreeCopies(t, AP_BR_FIRE) + 1; }
	if (s.level == AP_BR_USF && fire > 0) { s.stage = fire < stages ? fire : stages; }
	return s;
}

static inline int AP_BoostStateTier(AP_BoostState s)
{
	return s.level + s.stage;
}

static inline int AP_BoostStateMeets(const AP_BoostTree *t, AP_BoostState s, int rank)
{
	return AP_BoostStateTier(s) >= rank && s.slides >= AP_BoostTreeRankSlides(t, rank);
}

// Does a kart on this tier start Blue Fire on a pad that is no super pad?
static inline int AP_BoostTierEveryPad(const AP_BoostTree *t, int tier)
{
	return tier >= AP_BR_FIRE && (!t->blue_fire || tier >= AP_BR_FIRE_PADS);
}

// Short enough for a row's value. A room can give Blue Fire on super turbo pads
// first, or only there, so those tiers name their pads.
static inline const char *AP_BoostTierName(const AP_BoostTree *t, int tier)
{
	static const char *const names[] = {"NONE", "BOOST", "USF"};
	if (tier < AP_BR_NONE || tier > AP_BR_FIRE_PADS) { return "UNAVAILABLE"; }
	if (tier < AP_BR_FIRE) { return names[tier]; }
	if (!t->blue_fire) { return "BLUE FIRE"; }
	return AP_BoostTierEveryPad(t, tier) ? "ALL PAD FIRE" : "SUPER PAD FIRE";
}

#endif
