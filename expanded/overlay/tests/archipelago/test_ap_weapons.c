#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

enum { ITEMSET_ACQUIRED_NORMAL_FX = 0x5e, ITEMSET_ACQUIRED_JUICED_FX = 0x41 };
#include <game/Vehicle/VehPhysProc_Items.c>

struct sData sdata_static;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Driver local, bot;
static bool enabled, live;
static unsigned sent;
static unsigned absent;
static int fruit;

int ap_net_location_exists(long long code)
{
	return enabled && code >= 35016000 && code <= 35016021 && !(absent & (1u << (code - 35016000)));
}
int ap_net_location_checked(long long code) { return (sent & (1u << (code - 35016000))) != 0; }
void ap_net_send_location(long long code)
{
	CTR_TEST_CHECK(ap_net_location_exists(code) && !ap_net_location_checked(code), "guard duplicate and absent checks");
	sent |= 1u << (code - 35016000);
}
// No scout here, so a sent check has no recipient to announce.
int ap_net_self_slot(void) { return 1; }
int ap_net_player_is_ctr(int player) { (void)player; return 0; }
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m) { (void)code; (void)item; (void)n; (void)owner; (void)m; return 0; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags) { (void)code; (void)item; (void)player; (void)flags; return 0; }
int ap_xroute_boss_id(const ap_xroute *route) { return route->garage == 4 && route->route_code == 35011105 ? 5 : route->garage; }
int ap_xroute_is_live(ap_xroute_session *s, const ap_xroute *route)
{
	return live && s == &s_ap.session && route == &s_ap.attempt;
}
void RB_Player_ModifyWumpa(struct Driver *driver, int amount)
{
	CTR_TEST_CHECK(driver == &local && amount == 1, "empty grants use the local driver's normal fruit path");
	fruit += amount;
}

static void TestRollBehavior(void)
{
	const unsigned turbo = 1u, missiles = 1u << 20;
	game.gameMode1 = ADVENTURE_MODE;
	local.numWumpas = 9;
	APWeapons_Replay();
	APWeapons_Receive(35010095); // Turbo
	APWeapons_Receive(35010105); // Missile x3
	sent = turbo;
	ctr_cfg.itemsanity_roll_behavior = AP_ITEMSANITY_ROLL_CLASSIC;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 77), HELD_ITEM_TURBO, "Classic retains a checked roll");
	ctr_cfg.itemsanity_roll_behavior = AP_ITEMSANITY_ROLL_WEIGHTED;
	int stacks = 0;
	for (int roll = 0; roll < 200; ++roll)
	{
		const int weapon = APWeapons_Roll(&local, HELD_ITEM_TURBO, roll);
		CTR_TEST_CHECK(weapon == HELD_ITEM_TURBO || weapon == HELD_ITEM_MISSILE_3X, "Weighted draws from eligible weapons only");
		stacks += weapon == HELD_ITEM_MISSILE_3X;
	}
	CTR_TEST_CHECK_EQ(stacks, 150, "three chances for open versus one for completed");
	ctr_cfg.itemsanity_roll_behavior = AP_ITEMSANITY_ROLL_PRIORITY;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 0), HELD_ITEM_MISSILE_3X, "Priority finds the sole open check");
	CTR_TEST_CHECK_EQ(sent, turbo, "rolling never pays a check");
	VehPhysProc_AssignHeldItem(&local, HELD_ITEM_TURBO);
	CTR_TEST_CHECK_EQ(local.heldItemID, HELD_ITEM_TURBO, "explicit grant is not a roulette draw");
	live = false;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 0), HELD_ITEM_TURBO, "no bias on stale race");
	live = true;
	absent = missiles;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 0), HELD_ITEM_TURBO, "missing check cannot bias a roll");
	absent = 0;
	APWeapons_Use(&local, HELD_ITEM_MISSILE_3X);
	CTR_TEST_CHECK_EQ(sent, turbo | missiles, "using the stack earns its own check");
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 1), HELD_ITEM_TURBO, "nine fruit cannot earn juiced checks");
	sent |= turbo << 1;
	local.numWumpas = 10;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 0), HELD_ITEM_MISSILE_3X, "ten fruit opens juiced priority");
	APWeapons_Use(&local, HELD_ITEM_MISSILE_3X);
	APWeapons_Receive(35010103); // Warpball
	game.gameMode1 |= WARPBALL_HELD;
	for (int mode = AP_ITEMSANITY_ROLL_WEIGHTED; mode <= AP_ITEMSANITY_ROLL_PRIORITY; ++mode)
	{
		ctr_cfg.itemsanity_roll_behavior = mode;
		CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 2), HELD_ITEM_TURBO, "capped orb alone cannot displace Classic");
		game.gameMode1 &= ~WARPBALL_HELD;
		CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TURBO, 1), HELD_ITEM_WARPBALL, "orb eligible again");
		game.gameMode1 |= WARPBALL_HELD;
	}
	game.gameMode1 = ADVENTURE_MODE;
	sent = 0;
	ctr_cfg.itemsanity_roll_behavior = AP_ITEMSANITY_ROLL_WEIGHTED;
	int counts[12] = {0};
	for (int i = 0; i < 9; ++i)
	{
		const int weapon = APWeapons_Roll(&local, HELD_ITEM_TURBO, i);
		if ((unsigned)weapon < 12) { ++counts[weapon]; }
	}
	CTR_TEST_CHECK(counts[0] == 3 && counts[9] == 3 && counts[11] == 3, "normal and juiced checks count once per weapon");
}

int main(void)
{
	sdata->gGT = &game;
	game.drivers[0] = &local;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE;
	game.levelID = TIGER_TEMPLE;
	s_ap.attached = true;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_TROPHY,
	                            .host_level = TIGER_TEMPLE};
	APWeapons_Replay();
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_BOMB_1X, 123), HELD_ITEM_BOMB_1X, "old rooms keep ordinary rolls");
	enabled = true;
	APWeapons_Replay();
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&bot, HELD_ITEM_CLOCK, 5), HELD_ITEM_CLOCK, "bots keep their weapon kits");
	game.gameMode1 = ARCADE_MODE;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_CLOCK, 5), HELD_ITEM_CLOCK, "arcade keeps its own rolls");
	game.gameMode1 = ADVENTURE_MODE;
	VehPhysProc_AssignHeldItem(&local, HELD_ITEM_CLOCK);
	CTR_TEST_CHECK(local.heldItemID == HELD_ITEM_NONE && fruit == 1, "no unlock gives one fruit and no weapon");
	APWeapons_Receive(35010101); // Mask.
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_TNT, 0), HELD_ITEM_MASK, "locked rank draw uses full owned pool");
	APWeapons_Receive(35010095);
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_MASK, 0), HELD_ITEM_MASK, "owned weighted roll survives");
	game.gameMode1 |= ADVENTURE_BOSS;
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_MASK, 0), HELD_ITEM_TURBO, "boss draws the whole owned pool");
	game.gameMode1 &= ~ADVENTURE_BOSS;
	APWeapons_Replay();
	APWeapons_Receive(35010103); // Warpball.
	game.gameMode1 |= CRYSTAL_CHALLENGE;
	VehPhysProc_AssignHeldItem(&local, HELD_ITEM_TURBO);
	CTR_TEST_CHECK(local.heldItemID == HELD_ITEM_NONE && fruit == 1, "arena excludes Warpball without granting fruit");
	game.gameMode1 &= ~CRYSTAL_CHALLENGE;
	game.gameMode1 |= WARPBALL_HELD;
	VehPhysProc_AssignHeldItem(&local, HELD_ITEM_WARPBALL);
	CTR_TEST_CHECK(local.heldItemID == HELD_ITEM_NONE && fruit == 2, "duplicate orb cannot grant unowned missiles");
	APWeapons_Receive(35010104); // Bomb x3.
	VehPhysProc_AssignHeldItem(&local, HELD_ITEM_WARPBALL);
	CTR_TEST_CHECK(local.heldItemID == HELD_ITEM_BOMB_3X && local.numHeldItems == HELD_ITEM_STACK_COUNT,
	               "orb cap can substitute another eligible stack with normal bookkeeping");
	APWeapons_Use(&local, HELD_ITEM_BOMB_3X);
	live = true;
	APWeapons_Use(&local, HELD_ITEM_MISSILE_3X);
	APWeapons_Use(&bot, HELD_ITEM_BOMB_3X);
	game.gameMode1 |= END_OF_RACE;
	APWeapons_Use(&local, HELD_ITEM_BOMB_3X);
	game.gameMode1 &= ~END_OF_RACE;
	game.levelID = CRASH_COVE;
	APWeapons_Use(&local, HELD_ITEM_BOMB_3X);
	game.levelID = TIGER_TEMPLE;
	CTR_TEST_CHECK(!sent, "stale attempt, unowned item, bot or wrong venue pays nothing");
	local.numWumpas = 9;
	APWeapons_Use(&local, HELD_ITEM_BOMB_3X);
	CTR_TEST_CHECK_EQ(sent, 1u << 18, "Bomb x3 pays its own plain check before shared missile handling");
	local.numWumpas = 10;
	for (int i = 0; i < 11; ++i)
	{
		APWeapons_Receive(35010095 + i);
		APWeapons_Use(&local, i < 5 ? i : i + 1);
	}
	CTR_TEST_CHECK_EQ(sent, (1u << 22) - 1, "every normal and juiced ID is reachable");
	APWeapons_Replay();
	CTR_TEST_CHECK_EQ(APWeapons_Roll(&local, HELD_ITEM_CLOCK, 0), HELD_ITEM_NONE, "receipt reset clears all weapon ownership");
	TestRollBehavior();
	return CtrTest_Summary();
}
