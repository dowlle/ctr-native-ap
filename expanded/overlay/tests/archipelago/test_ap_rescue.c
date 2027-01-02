// A kart the rescue mask set down on Blizzard Bluff's corner at checkpoint 45, with
// the values the game had there: the push must stop holding it, and only then.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/Vehicle/VehPhysForce.c>

struct sData sdata_static;
struct Data data;
static struct GameTracker game;
static struct Driver kart, rival;

void Chaos_OnTurboPadContact(struct Driver *driver, bool contact) { (void)driver; (void)contact; }

static void Corner(void)
{
	kart = (struct Driver){
	    .kartState = KS_NORMAL, .baseSpeed = 0x3000, .speedApprox = 28, .const_Speed_ClassStat = 0x3000,
	    .posCurr = {2467623, 98249, 3029496}, .quadBlockHeight = 381 << 8,
	    .spsHitPos = {9646, 386, 11831}, .spsNormalVec = {101, 4094, -13},
	    .forwardAccelVector = {454, -12, -154}};
	game = (struct GameTracker){.numPlyrCurrGame = 1, .elapsedTimeMS = 32, .drivers = {&kart, &rival}};
	sdata->gGT = &game;
	s_apRescue.watching = false;
	s_apRescue.stillMs = 0;
}

static void Tick(void)
{
	kart.velocity = (Vec3){0, 5, 0};
	kart.collisionFlags = DRIVER_COLL_FLAG_SURFACE_PUSHBACK | DRIVER_COLL_FLAG_GROUNDED;
	struct Instance instance = {0};
	struct Thread thread = {.inst = &instance, .flags = THREAD_FLAG_DISABLE_COLLISION};
	VehPhysForce_CollideDrivers(&thread, &kart);
}

static bool Pushed(void)
{
	const bool pushed = kart.velocity.x != 0;
	CTR_TEST_CHECK_EQ(kart.velocity.x, pushed ? -448 : 0, "the push along x is whole or absent");
	CTR_TEST_CHECK_EQ(kart.velocity.y, pushed ? 5 - 192 : 5, "the push along y is whole or absent");
	CTR_TEST_CHECK_EQ(kart.velocity.z, pushed ? 128 : 0, "the push along z is whole or absent");
	return pushed;
}

static void Rescue(void)
{
	kart.kartState = KS_MASK_GRABBED;
	Tick();
	kart.kartState = KS_NORMAL;
}

// The frames until the push stops, or 0 when it never does.
static int Frees(void)
{
	for (int frame = 1; frame <= 200; ++frame)
	{
		Tick();
		if (!Pushed()) { return frame; }
	}
	return 0;
}

int main(void)
{
	Corner();
	CTR_TEST_CHECK_EQ(Frees(), 0, "without a rescue the push never changes");

	Corner();
	Rescue();
	CTR_TEST_CHECK_EQ(Frees(), 16, "a rescued kart is freed after half a second");
	Tick();
	CTR_TEST_CHECK(!Pushed(), "and stays free while it has not moved");
	kart.posCurr.x += 1;
	Tick();
	CTR_TEST_CHECK(Pushed(), "the push returns with the first movement");
	CTR_TEST_CHECK_EQ(Frees(), 16, "a second stall is freed as well");

	Corner();
	Rescue();
	for (int frame = 0; frame < 200; ++frame)
	{
		kart.posCurr.x ^= 1;
		Tick();
		CTR_TEST_CHECK(Pushed(), "a kart that moves at all keeps the push");
	}

	Corner();
	Rescue();
	kart.baseSpeed = 0;
	CTR_TEST_CHECK_EQ(Frees(), 0, "a kart without accelerate keeps the push");

	Corner();
	Rescue();
	kart.forwardAccelVector.x = -454;
	kart.forwardAccelVector.z = 154;
	CTR_TEST_CHECK_EQ(Frees(), 0, "a push that helps the engine stays");

	Corner();
	Rescue();
	kart.kartState = KS_SPINNING;
	CTR_TEST_CHECK_EQ(Frees(), 0, "a spinning kart keeps the push");

	Corner();
	Rescue();
	kart.speedApprox = kart.const_Speed_ClassStat / 2 + 1;
	Tick();
	kart.speedApprox = 28;
	CTR_TEST_CHECK_EQ(Frees(), 0, "the watch ends once the kart is under way");

	Corner();
	Rescue();
	game.trafficLightsTimer = 1;
	Tick();
	game.trafficLightsTimer = 0;
	CTR_TEST_CHECK_EQ(Frees(), 0, "a rescue does not carry into the next race");

	Corner();
	game.numPlyrCurrGame = 2;
	Rescue();
	CTR_TEST_CHECK_EQ(Frees(), 0, "split screen is unchanged");

	Corner();
	game.drivers[0] = &rival;
	Rescue();
	CTR_TEST_CHECK_EQ(Frees(), 0, "another driver is unchanged");
	return CtrTest_Summary();
}
