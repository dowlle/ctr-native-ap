// The timed boosts of one drift, with the game's own meter: 0 to 5 in an AP room,
// and never a higher fire level than the third one's.
#include <shared/ctr_test.h>
#include <common.h>
enum { ITEMSET_ACQUIRED_NORMAL_FX, ITEMSET_ACQUIRED_JUICED_FX }; // the game's one file has them earlier
#include <game/Vehicle/VehPhysProc.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
static struct GameTracker game;
static struct GamepadSystem pads;
static int limit, boosts, levels[8];

int ArchipelagoKart_SlideLimit(const struct Driver *driver) { (void)driver; return limit; }
void Chaos_ApplyInputRules(const struct Driver *driver, struct GamepadBuffer *pad) { (void)driver; (void)pad; }
static bool wrongKartGame;
bool Chaos_ChargeDrift(struct Driver *driver)
{
	if (!wrongKartGame) { return false; }
	driver->turbo_MeterRoomLeft = 0;
	driver->KartStates.Drifting.numBoostsSuccess = 1;
	return true;
}
int AP_TrapNoDrift(struct Driver *driver) { (void)driver; return 0; }
void OtherFX_Play_Echo(u32 sfx, int a, int b) { (void)sfx; (void)a; (void)b; }
int VehCalc_MapToRange(int value, int a, int b, int c, int d) { (void)value; (void)a; (void)b; (void)c; return d + 1; }
void VehFire_Increment(struct Driver *driver, int reserves, u32 type, int level)
{
	(void)driver; (void)reserves;
	CTR_TEST_CHECK_EQ(type, POWER_SLIDE_HANG_TIME, "a slide boost");
	if (boosts < (int)len(levels)) { levels[boosts] = level; }
	boosts++;
}

enum { PERFECT, FIRST_TOO_EARLY, FIRST_MISSED };

static struct Driver Drift(int allowed, int how)
{
	struct Driver driver = {.speedApprox = 0x3000, .speed = 0x3000, .const_Speed_ClassStat = 0x3000, .buttonUsedToStartDrift = BTN_L1,
	                        .const_turboMaxRoom = 20, .const_turboLowRoomWarning = 8, .const_turboFullBarReserveGain = 30,
	                        .const_DriftBoostDurationFrames = 10, .const_Drifting_FramesTillSpinout = 100};
	limit = allowed;
	boosts = 0;
	VehPhysProc_PowerSlide_Init(NULL, &driver);
	pads.gamepad[0].buttonsHeldCurrFrame = BTN_L1;
	bool first = true;
	for (int frame = 0; frame < 400; ++frame)
	{
		const int left = driver.turbo_MeterRoomLeft, low = driver.const_turboLowRoomWarning << 5;
		bool press = left && left < low;
		if (first && how == FIRST_TOO_EARLY) { press = left > low; first = !press; }
		if (first && how == FIRST_MISSED && left) { press = false; }
		pads.gamepad[0].buttonsTapped = press ? BTN_R1 : 0;
		VehPhysProc_PowerSlide_Update(NULL, &driver);
		if (first && how == FIRST_MISSED && !driver.turbo_MeterRoomLeft) { first = false; }
	}
	return driver;
}

int main(void)
{
	sdata->gGT = &game;
	sdata->gGamepads = &pads;
	game.elapsedTimeMS = 32;
	game.gameMode1 = ADVENTURE_MODE;
	g_config.arcadeDriftBoosts = 5;
	for (int allowed = 0; allowed <= 5; ++allowed)
	{
		const struct Driver driver = Drift(allowed, PERFECT);
		CTR_TEST_CHECK_EQ(boosts, allowed, "every allowed boost");
		CTR_TEST_CHECK_EQ(driver.turbo_MeterRoomLeft, 0, "then no meter");
		CTR_TEST_CHECK_EQ(driver.KartStates.Drifting.numBoostsSuccess, allowed, "counted");
		for (int i = 0; i < allowed; ++i) { CTR_TEST_CHECK_EQ(levels[i], (i < 2 ? i : 2) << 6, "fire level"); }
		Drift(allowed, FIRST_TOO_EARLY);
		CTR_TEST_CHECK_EQ(boosts, allowed ? allowed - 1 : 0, "a press too early costs one");
		Drift(allowed, FIRST_MISSED);
		CTR_TEST_CHECK_EQ(boosts, 0, "a full meter ends the chain");
	}
	game.gameMode1 = ARCADE_MODE;
	for (int allowed = 1; allowed <= 5; ++allowed)
	{
		g_config.arcadeDriftBoosts = allowed;
		Drift(3, PERFECT);
		CTR_TEST_CHECK_EQ(boosts, allowed, "local Arcade uses the setting outside a room");
		Drift(3, FIRST_TOO_EARLY);
		CTR_TEST_CHECK_EQ(boosts, allowed - 1, "an early press costs one Arcade attempt");
		Drift(3, FIRST_MISSED);
		CTR_TEST_CHECK_EQ(boosts, 0, "missing the window ends the Arcade chain");
		wrongKartGame = true;
		Drift(3, PERFECT);
		CTR_TEST_CHECK_EQ(boosts, 0, "Wrong Kart Game replaces the timed meter at every Arcade setting");
		wrongKartGame = false;
	}
	game.gameMode1 = TIME_TRIAL;
	Drift(3, PERFECT);
	CTR_TEST_CHECK_EQ(boosts, 3, "Time Trial keeps ordinary boosts");
	game.gameMode1 = ARCADE_MODE | RELIC_RACE;
	Drift(3, PERFECT);
	CTR_TEST_CHECK_EQ(boosts, 3, "Relic Race keeps ordinary boosts");
	return CtrTest_Summary();
}
