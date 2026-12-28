// The physical CTR location is the only source of a hosted challenge prize.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/AdventureProgress.c>
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/UI/UI_Instance.c>
#include <game/UI/UI_Reward.c>
#include <game/UI/UI_AdventureCounters.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static bool known = true, hosted = true;
static int recipient = 1;
static long long scouted = AP_ITEM_BASE + AP_IDX_GOLD;

int ap_net_self_slot(void) { return 1; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	*item = scouted;
	*player = recipient;
	*flags = 0;
	return known && code == 23;
}
static const ctr_content_pad arena = {.occupied = 1, .crystal = 1};
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 5; }
static ctr_content_reveal reveal;
const ctr_content_reveal *ap_content_plan_reveal(void) { return &reveal; }
const ctr_content_pad *ap_content_plan_pad(int id) { return id == 21 ? &arena : NULL; }
bool AdventureSession_HasPadHost(void) { return hosted; }
int AdventureSession_PadOfLevel(int level) { return level; }
int AdventureSession_ChallengeReward(int pad) { return ADV_REWARD_KIND_TOKEN_BLUE; }
int AdventureRules_TokenColor(int kind) { return kind - ADV_REWARD_KIND_TOKEN_RED; }
int AdventureRules_GemColor(int kind) { return kind - ADV_REWARD_KIND_GEM_RED; }

int main(void)
{
	sdata->gGT = &game;
	game.gameMode2 = TOKEN_RACE;
	s_ap.attached = s_ap.ready = true;
	s_ap.counts[AP_IDX_TROPHY] = 4;
	s_ap.counts[AP_IDX_TOKEN_RED] = 1;
	s_ap.counts[AP_IDX_TOKEN_RED + 4] = 3;
	s_ap.counts[AP_IDX_GEM_RED + 2] = 2;
	game.currAdvProfile.numTrophies = 13;
	const struct AdventureRewardTotals totals = HostTotals();
	CTR_TEST_CHECK(totals.trophies == 4 && game.currAdvProfile.numTrophies == 13, "room totals leave a different local profile intact");
	CTR_TEST_CHECK(totals.tokensByColor[4] == 3 && totals.tokensTotal == 4 && totals.gems == 2, "room counts include purple tokens and gems");
	CTR_TEST_CHECK_EQ(UI_AdventureCounters_Count(UI_ADVENTURE_COUNTER_TROPHY, 0, &totals), 4, "the trophy HUD uses the room count");
	CTR_TEST_CHECK_EQ(UI_AdventureCounters_Count(UI_ADVENTURE_COUNTER_TOKEN, 4, &totals), 3, "the HUD selects the requested token color");
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_CTR};
	ap_xroute_award award = {.token = 23, .trophy = 13, .count = 2, .codes = {13, 23}};
	s_ap.ctrPrize = HostPrize(&award, award.token);
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_NONE, "no prize before settlement");
	s_ap.challengeFinished = true;
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_NONE, "a loss cannot display the scouted prize");
	s_ap.ctrWon = true;
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_RELIC_GOLD, "CTR check resolves the Gold Relic instead of a retail token");
	CTR_TEST_CHECK_EQ(UI_AdventurePrizeColor(UI_ChallengePrize()), INST_COLOR_GOLD_RELIC, "uses Expanded gold lighting");
	award.count = 1;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_NONE, "a paired Trophy or checked CTR location is not a new token check");
	award.count = 2;
	recipient = 2;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_NONE, "another slot's item is not a local prize");
	recipient = 1;
	known = false;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_NONE, "unscouted item stays neutral");
	known = true;
	ctr_cfg.spoiler_items = 1;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_NONE, "hidden rewards stay neutral");
	s_ap.padPreview = true;
	scouted = AP_ITEM_BASE + AP_IDX_TOKEN_RED + 1;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_TOKEN_GREEN, "known token colour follows the AP item");
	// A room's own reveal setting decides instead of the older option.
	const int green = ADV_REWARD_KIND_TOKEN_GREEN, none = ADV_REWARD_KIND_NONE;
	reveal = (ctr_content_reveal){.present = 1, .pads = AP_REVEAL_NEVER};
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), none, "a room that never reveals keeps the prize secret");
	reveal.pads = AP_REVEAL_AFTER_UNLOCK;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), green, "the preview item reveals it");
	s_ap.padPreview = false;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), none, "and not before that item");
	reveal.pads = AP_REVEAL_ALWAYS;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), green, "always needs no item, also when boxes wait for theirs");
	reveal.present = 0;
	s_ap.padPreview = true;
	scouted = AP_ITEM_BASE + 15;
	CTR_TEST_CHECK_EQ(HostPrize(&award, award.token), ADV_REWARD_KIND_NONE, "no invented retail reward for filler");
	scouted = AP_ITEM_BASE + AP_IDX_GOLD;
	game.gameMode1 = CRYSTAL_CHALLENGE;
	game.gameMode2 = 0;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_ARENA, .attempt = 2, .physical = 21, .plan_epoch = 5};
	HostArenaReset();
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_NONE, "a Crystal Challenge has no prize before its win");
	award = (ap_xroute_award){.crystal = 23, .count = 1, .codes = {23}};
	s_arena.prize = HostPrize(&award, award.crystal);
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_RELIC_GOLD, "a won Crystal Challenge shows its own item");
	s_ap.attempt.plan_epoch = 4;
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_NONE, "another room's result shows nothing");
	hosted = false;
	CTR_TEST_CHECK_EQ(UI_ChallengePrize(), ADV_REWARD_KIND_TOKEN_BLUE, "local Adventure still uses its own prize");
	return CtrTest_Summary();
}
