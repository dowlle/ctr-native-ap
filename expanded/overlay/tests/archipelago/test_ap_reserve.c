#include <shared/ctr_test.h>
#include <common.h>
#include <string.h>
#include <game/adventure-rules/ArchipelagoReserve.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;

static struct GameTracker game;
static struct Driver kart;
static struct ArchipelagoReserve reserve;
static int state, writes;
static long long server, lastWrite;
static const char *operation;
static bool active = true;
static bool racing = true;
static const long long topUp = AP_ITEM_BASE + AP_RESERVE_TOP_UP_ITEM_INDEX;

int ctr_cfg_active(void) { return active; }
b32 LOAD_IsOpen_RacingOrBattle(void) { return racing; }
int ap_net_fx_store(int which, long long *value, unsigned *revision)
{
	if (which != AP_NET_FX_RESERVE_SPENT) { return AP_FXM_STORE_PENDING; }
	if (value) { *value = server; }
	if (revision) { *revision = 0; }
	return state;
}

void ap_net_fx_store_write(int which, long long value, const char *op)
{
	CTR_TEST_CHECK_EQ(which, AP_NET_FX_RESERVE_SPENT, "Reserve uses a separate spent marker");
	lastWrite = value;
	operation = op;
	writes++;
}

static void Frame(void)
{
	APReserve_Frame(&reserve, &game, true);
}

static void Countdown(void)
{
	game.trafficLightsTimer = 1;
	Frame();
	game.trafficLightsTimer = 0;
}

int main(void)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE;
	game.drivers[0] = &kart;
	kart.reserves = 1;
	kart.fireSpeedCap = 1234;
	ctr_cfg.reserve_top_up = 1;
	APReserve_Replay(&reserve);
	APReserve_Receive(&reserve, topUp, 0);
	APReserve_Receive(&reserve, AP_ITEM_BASE, 1);
	APReserve_Receive(&reserve, topUp, 2);
	APReserve_Receive(&reserve, topUp, 2);
	CTR_TEST_CHECK_EQ(reserve.received, 2, "mixed receipts count each top-up index once including index zero");
	state = AP_FXM_STORE_PENDING;
	Countdown();
	Frame();
	CTR_TEST_CHECK(!writes && kart.reserves == 1, "unknown room marker holds copies");
	state = AP_FXM_STORE_ABSENT;
	APReserve_Frame(&reserve, &game, false);
	ctr_cfg.reserve_top_up = 0;
	Frame();
	ctr_cfg.reserve_top_up = 1;
	active = false;
	Frame();
	active = true;
	CTR_TEST_CHECK(!writes && kart.reserves == 1, "disconnected, disabled or unconfigured rooms cannot spend");
	const unsigned blocked[] = {START_OF_RACE, GAME_CUTSCENE, PAUSE_1, PAUSE_4};
	for (unsigned i = 0; i < len(blocked); i++)
	{
		game.gameMode1 = ADVENTURE_MODE | blocked[i];
		Frame();
		CTR_TEST_CHECK(!writes && kart.reserves == 1, "start, cutscene and pause leave the grant queued");
	}
	game.gameMode1 = ADVENTURE_MODE;
	kart.actionsFlagSet = ACTION_BOT;
	Frame();
	kart.actionsFlagSet = ACTION_RACE_FINISHED;
	Frame();
	kart.actionsFlagSet = 0;
	kart.reserves = 0;
	Frame();
	kart.reserves = -20;
	Frame();
	CTR_TEST_CHECK(!writes && kart.reserves == -20, "bots, finishers, empty reserves and Saffi do not spend");
	kart.reserves = 1;
	Frame();
	CTR_TEST_CHECK(writes == 1 && lastWrite == 1 && !strcmp(operation, "max") && kart.reserves == 8193,
	               "one positive-reserve grant per frame adds exactly 8192");
	APReserve_Replay(&reserve);
	APReserve_Replay(&reserve);
	APReserve_Receive(&reserve, topUp, 0);
	Frame();
	CTR_TEST_CHECK(writes == 2 && lastWrite == 1 && kart.reserves == 8193, "lost acknowledgement repairs marker without replaying the copy");
	APReserve_Receive(&reserve, topUp, 2);
	kart.reserves = INT16_MAX;
	Frame();
	CTR_TEST_CHECK(lastWrite == 2 && writes == 3 && kart.reserves == -24577, "top-up wraps at the signed 16-bit rail");
	reserve = (struct ArchipelagoReserve){0};
	state = AP_FXM_STORE_VALID;
	server = 2;
	APReserve_Replay(&reserve);
	APReserve_Receive(&reserve, topUp, 0);
	APReserve_Receive(&reserve, topUp, 2);
	kart.reserves = 5;
	Countdown();
	Frame();
	CTR_TEST_CHECK(writes == 3 && kart.reserves == 5, "a fresh client honours the server's spent copies");
	APReserve_Receive(&reserve, topUp, 3);
	const unsigned leave[] = {END_OF_RACE, MAIN_MENU, LOADING, ADVENTURE_ARENA, TIME_TRIAL, ARCADE_MODE, BATTLE_MODE, CRYSTAL_CHALLENGE};
	for (unsigned i = 0; i < len(leave); i++)
	{
		Countdown();
		game.gameMode1 = ADVENTURE_MODE | leave[i];
		Frame();
		game.gameMode1 = ADVENTURE_MODE;
		Frame();
		CTR_TEST_CHECK(writes == 3 && kart.reserves == 5, "invalid mode and return without countdown cannot spend");
	}
	game.numPlyrCurrGame = 2;
	Countdown();
	Frame();
	game.numPlyrCurrGame = 1;
	racing = false;
	Countdown();
	Frame();
	racing = true;
	Frame();
	CTR_TEST_CHECK(writes == 3, "split screen and non-race overlays cannot arm a grant");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	Countdown();
	Frame();
	CTR_TEST_CHECK(writes == 4 && lastWrite == 3 && kart.reserves == 8197, "the next copy remains available for a live hosted cup");
	server = 4;
	APReserve_Receive(&reserve, topUp, 4);
	Frame();
	server = 2;
	Frame();
	CTR_TEST_CHECK(writes == 4 && kart.reserves == 8197, "later server progress and stale echoes never double-grant");
	reserve = (struct ArchipelagoReserve){0};
	state = AP_FXM_STORE_INVALID;
	APReserve_Replay(&reserve);
	APReserve_Receive(&reserve, topUp, 0);
	game.gameMode1 = ADVENTURE_MODE | RELIC_RACE;
	kart.reserves = 24576;
	Countdown();
	Frame();
	CTR_TEST_CHECK(writes == 5 && lastWrite == 1 && !strcmp(operation, "replace") && kart.reserves == INT16_MIN,
	               "a separate slot repairs an invalid marker and preserves the exact Saffi boundary");
	CTR_TEST_CHECK_EQ(kart.fireSpeedCap, 1234, "grants never increase the fire tier");
	return CtrTest_Summary();
}
