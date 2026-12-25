#include <shared/ctr_test.h>
#include <game/Vehicle/VehDrift.h>

int main(void)
{
	CTR_TEST_SECTION("Only ordinary Arcade races use the selected limit");
	const u32 excluded[] = {TIME_TRIAL, RELIC_RACE, BATTLE_MODE, ADVENTURE_MODE, ADVENTURE_ARENA, CRYSTAL_CHALLENGE,
	                        MAIN_MENU, GAME_CUTSCENE};
	for (int i = 0; i < (int)len(excluded); i++)
	{
		CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(ARCADE_MODE | excluded[i], 5), 3, "mixed flags retain the standard meter");
		CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(excluded[i], 1), 3, "other modes retain the standard meter");
	}
	CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(0, 5), 3, "Versus is unchanged");
	CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(ARCADE_MODE, 0), 3, "a malformed setting cannot lock the meter");
	CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(ARCADE_MODE, 6), 3, "oversized settings fall back to three");

	CTR_TEST_SECTION("Timed drift attempts");
	for (int limit = 1; limit <= 5; limit++)
	{
		CTR_TEST_CHECK_EQ(VehDrift_ArcadeLimit(ARCADE_MODE | P1_VIBRATE, limit), limit, "Arcade accepts the selected count");
		CTR_TEST_CHECK(VehDrift_ExpiredAttempts(limit) >= limit, "a missed window ends the chain");
		for (int i = 0; i < limit; i++)
		{
			CTR_TEST_CHECK_EQ(VehDrift_FireStep(i, limit > VEH_DRIFT_DEFAULT_BOOSTS), i < 2 ? i : 2, "only extra boosts repeat the third fire step");
			CTR_TEST_CHECK_EQ(VehDrift_LatchNext(limit, i + 1, i), i + 1 < limit, "a perfect chain ends at the limit");
		}
	}
	CTR_TEST_CHECK_EQ(VehDrift_FireStep(3, false), 3, "an uncapped drift keeps the original step after Wrong Kart Game");
	CTR_TEST_CHECK_EQ(VehDrift_FireStep(3, true), 2, "a capped drift keeps the third step after Wrong Kart Game");
	CTR_TEST_CHECK(VehDrift_LatchNext(3, 2, 2), "retail latch after one missed press and two successes");
	CTR_TEST_CHECK(!VehDrift_LatchNext(5, 4, 4), "an early press consumes one of five attempts");
	return CtrTest_Summary();
}
