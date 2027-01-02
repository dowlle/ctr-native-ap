// Copies in, slide boosts and Blue Fire out, for every combination of settings.
//   cc -std=c11 -Wall -Wextra -Iap tools/test-boost-tree.c -o /tmp/test-boost-tree && /tmp/test-boost-tree
#include <stdio.h>
#include <string.h>
#include "ap_boost_tree.h"

static int checks, failures;
static void expect(int ok, const char *what, int a, int b)
{
	checks++;
	if (!ok) { failures++; printf("FAIL %s (%d, %d)\n", what, a, b); }
}

// The Boost line written out as the design orders it: B Boost, S slide, U USF, F Blue Fire.
static int line(const AP_BoostTree *t, int blueFire, char *out)
{
	const int most = AP_BoostTreeSlides(t), bundled = t->slides == AP_BT_WITH_BOOST;
	int n = 0;
	out[n++] = 'B';
	if (bundled && most >= 2) { out[n++] = 'S'; }
	out[n++] = 'U';
	for (int i = 3; bundled && i <= most; ++i) { out[n++] = 'S'; }
	for (int i = 0; !t->fire_tree && i < AP_BoostTreeStages(t, blueFire); ++i) { out[n++] = 'F'; }
	out[n] = 0;
	return n;
}

static void walk(const AP_BoostTree *t, int blueFire)
{
	char steps[16];
	const int copies = line(t, blueFire, steps);
	const int most = AP_BoostTreeSlides(t), stages = AP_BoostTreeStages(t, blueFire);
	expect(AP_BoostTreeLine(t, blueFire) == copies, "copies of the line", AP_BoostTreeLine(t, blueFire), copies);
	for (int have = 0; have <= copies + 1; ++have)
		for (int slideItems = 0; slideItems <= most + 1; ++slideItems)
			for (int fireItems = 0; fireItems <= 3; ++fireItems)
			{
				int level = 0, slides = 0, stage = 0;
				for (int i = 0; i < have && i < copies; ++i)
				{
					level += steps[i] != 'S' && steps[i] != 'F';
					slides += steps[i] == 'S' || steps[i] == 'B';
					stage += steps[i] == 'F';
				}
				if (t->slides != AP_BT_WITH_BOOST) { slides = t->slides ? slideItems : most; }
				if (slides > most) { slides = most; }
				if (!level) { slides = 0; }
				if (t->fire_tree) { stage = level == 2 ? fireItems : 0; }
				if (stage > stages) { stage = stages; }
				const AP_BoostState s = AP_BoostTreeState(t, 1, blueFire, have, slideItems, fireItems);
				expect(s.level == level && s.slides == slides && s.stage == stage, "state", have, slideItems);
				for (int rank = 1; rank <= AP_BR_USF + stages; ++rank)
				{
					const int need = rank < 3 ? rank : 3;
					const int ok = level + stage >= rank && slides >= (need < most ? need : most);
					expect(AP_BoostStateMeets(t, s, rank) == ok, "rank", rank, have);
				}
			}
	// A rank of the plain line is met by exactly its own copies.
	if (!t->fire_tree && !AP_BoostTreeHasSlideItems(t))
		for (int rank = 1; rank <= AP_BR_USF + stages; ++rank)
		{
			const int need = AP_BoostTreeCopies(t, rank);
			expect(AP_BoostStateMeets(t, AP_BoostTreeState(t, 1, blueFire, need, 0, 0), rank) &&
			       !AP_BoostStateMeets(t, AP_BoostTreeState(t, 1, blueFire, need - 1, 0, 0), rank), "exact copies", rank, need);
		}
}

int main(void)
{
	for (int most = 0; most <= AP_BT_MAX_SLIDES; ++most)
		for (int slides = 0; slides <= AP_BT_WITH_BOOST; ++slides)
			for (int fire = 0; fire <= AP_BT_STAGES; ++fire)
				for (int own = 0; own <= AP_BT_PER_RACER; ++own)
				{
					const AP_BoostTree t = {most, slides, fire, own};
					walk(&t, 1);
					if (!fire && !own) { walk(&t, 0); }
				}

	// A room without the settings: one rank per copy, three slides from Boost on.
	const AP_BoostTree plain = {0};
	for (int copies = 0; copies <= 4; ++copies)
	{
		const AP_BoostState s = AP_BoostTreeState(&plain, 1, 1, copies, 0, 0);
		expect(AP_BoostStateTier(s) == (copies < 3 ? copies : 3) && s.slides == (copies ? 3 : 0), "today", copies, s.slides);
		for (int rank = 1; rank <= 3; ++rank) { expect(AP_BoostStateMeets(&plain, s, rank) == (copies >= rank), "today's rank", copies, rank); }
	}
	expect(AP_BoostTierEveryPad(&plain, 3) && !AP_BoostTierEveryPad(&plain, 2), "today's Blue Fire", 0, 0);

	// Progressive Boost off: USF for everybody, and only slide items ask something.
	const AP_BoostTree apart = {5, AP_BT_PER_RACER, 0, 0};
	expect(!AP_BoostTreeRanked(&plain, 0) && AP_BoostTreeRanked(&plain, 1) && AP_BoostTreeRanked(&apart, 0), "ranked", 0, 0);
	expect(AP_BoostTreeTopRank(&apart, 0, 0) == 2 && AP_BoostTreeTopRank(&plain, 0, 0) == 0, "highest rank", 0, 0);
	for (int items = 0; items <= 6; ++items)
	{
		const AP_BoostState s = AP_BoostTreeState(&apart, 0, 0, 0, items, 0);
		expect(s.level == 2 && s.slides == (items < 5 ? items : 5) && !s.stage, "without Progressive Boost", items, s.slides);
		expect(AP_BoostStateMeets(&apart, s, 1) == (items >= 1) && AP_BoostStateMeets(&apart, s, 2) == (items >= 2), "its ranks", items, 0);
	}

	const AP_BoostTree super = {0, 0, AP_BT_SUPER_PADS, 0}, both = {0, 0, AP_BT_STAGES, 0};
	expect(!AP_BoostTierEveryPad(&super, 3) && !AP_BoostTierEveryPad(&both, 3) && AP_BoostTierEveryPad(&both, 4), "stages", 0, 0);
	expect(!strcmp(AP_BoostTierName(&both, 3), "SUPER PAD FIRE") && !strcmp(AP_BoostTierName(&both, 4), "ALL PAD FIRE") &&
	       !strcmp(AP_BoostTierName(&super, 3), "SUPER PAD FIRE") &&
	       !strcmp(AP_BoostTierName(&plain, 3), "BLUE FIRE") && !strcmp(AP_BoostTierName(&plain, -1), "UNAVAILABLE"), "names", 0, 0);
	printf("test-boost-tree: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
