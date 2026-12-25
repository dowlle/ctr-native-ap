#include "kart_looks_fixture.c"

// The Shop room permits per-racer edits and starts at retail driving limits.
static void test_kart_limits(void)
{
	struct Driver opponent = {.driverID = 1};
	const int racer = ArchipelagoKart_Racer();
	const int other = racer == CRASH_BANDICOOT ? NEO_CORTEX : CRASH_BANDICOOT;
	const CollStepFlags originalFlags = s_driver.stepFlagSet;
	const int originalMode = s_gt.gameMode1;
	const unsigned pad = TURBO_PAD | FREEZE_RESERVES_ON_TURBO_PAD;
	int reserves = 0x78, level = 0x800;
	s_driver.stepFlagSet = COLL_STEP_TRIGGER_SUPER_TURBO_PAD;

	REQUIRE(ArchipelagoKart_Boost(0) == 2 && ArchipelagoKart_SlideTurbo(0) == 3);
	REQUIRE(ArchipelagoKart_Boost(1) == -1 && ArchipelagoKart_SlideTurbo(1) == -1);
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, pad, &level));
	REQUIRE(reserves == 0x78 && level == 0x800);

	// At BOOST, a super pad has the reserves and fire of a normal pad.
	REQUIRE(ArchipelagoKart_Boost(-1) == 1);
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, pad, &level));
	REQUIRE(reserves == 0x3c0 && level == 0x100);
	for (int n = 2; n >= 0; --n)
	{
		REQUIRE(ArchipelagoKart_SlideTurbo(-1) == n);
		REQUIRE(ArchipelagoKart_SlideLimit(&s_driver) == n);
		REQUIRE(ArchipelagoKart_SlideLimit(&opponent) == 3);
	}
	REQUIRE(ArchipelagoKart_SlideTurbo(-1) == -1);
	// No timed slides still allows start and jump boosts.
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, START_LINE_BOOST, &level));
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, POWER_SLIDE_HANG_TIME, &level));
	REQUIRE(ArchipelagoKart_SlideTurbo(1) == 1);
	REQUIRE(ArchipelagoKart_Boost(-1) == 0);
	REQUIRE(ArchipelagoKart_Boost(-1) == -1 && ArchipelagoKart_SlideTurbo(1) == -1);
	REQUIRE(ArchipelagoKart_SlideLimit(&s_driver) == 0);

	// NONE still allows genuine pads. Super Engine also uses TURBO_PAD.
	reserves = 0x78;
	level = 0x800;
	REQUIRE(!ArchipelagoKart_FireGrant(&s_driver, &reserves, START_LINE_BOOST, &level));
	REQUIRE(!ArchipelagoKart_FireGrant(&s_driver, &reserves, POWER_SLIDE_HANG_TIME, &level));
	REQUIRE(!ArchipelagoKart_FireGrant(&s_driver, &reserves, TURBO_ITEM, &level));
	REQUIRE(!ArchipelagoKart_FireGrant(&s_driver, &reserves, TURBO_PAD | SUPER_ENGINE, &level));
	REQUIRE(ArchipelagoKart_FireGrant(&opponent, &reserves, pad, &level));
	REQUIRE(reserves == 0x78 && level == 0x800);
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, pad, &level));
	REQUIRE(reserves == 0x3c0 && level == 0x100);
	s_driver.stepFlagSet = originalFlags;
	test_kart_looks(racer, other);

	s_gt.gameMode1 = 0;
	REQUIRE(ArchipelagoKart_FireGrant(&s_driver, &reserves, START_LINE_BOOST, &level));
	REQUIRE(ArchipelagoKart_SlideLimit(&s_driver) == 3);
	s_gt.gameMode1 = originalMode;
	REQUIRE(ArchipelagoKart_ResumeRacer(other) == other);
	REQUIRE(ArchipelagoKart_Boost(0) == 2 && ArchipelagoKart_SlideTurbo(0) == 3);
	REQUIRE(ArchipelagoKart_ResumeRacer(racer) == racer);
	REQUIRE(ArchipelagoKart_Boost(0) == 0 && ArchipelagoKart_SlideTurbo(0) == 0);

	// Re-enabling boost recovers this racer's previous slide limit.
	REQUIRE(ArchipelagoKart_Boost(1) == 1 && ArchipelagoKart_SlideTurbo(0) == 1);
	REQUIRE(ArchipelagoKart_SlideTurbo(1) == 2 && ArchipelagoKart_SlideTurbo(1) == 3);
	REQUIRE(ArchipelagoKart_Boost(1) == 2 && ArchipelagoKart_SlideLimit(&s_driver) == 3);
}
