#pragma once
#include <common.h>

// The rescue mask can set a kart down on the very corner where two floor pieces
// meet (Blizzard Bluff, checkpoint 45). Contact there pushes the kart back by 64
// units of speed for each unit of distance from the corner. With accelerate held
// the engine cancels that push, what is left rounds to no movement, and the next
// frame starts from the same place. The kart then stays put until the player lets
// go or another kart hits it.
//
// After a rescue, a kart that has not moved at all for half a second while its
// engine works against that push is spared the push until it moves. The watch ends
// once the kart is under way, so ordinary driving never reaches this.
// Included by VehPhysForce.c alone: the state below has one copy.
#if defined(CTR_EXPANDED_AP)
enum { AP_RESCUE_STILL_MS = 500 };

static struct
{
	bool watching;
	int stillMs;
	Vec3 pos;
} s_apRescue;

static inline bool APRescue_Watches(const struct Driver *driver)
{
	return GAME_TRACKER->numPlyrCurrGame == 1 && driver == GAME_TRACKER->drivers[0];
}

// Once per frame, after the kart has moved.
static inline void APRescue_Frame(const struct Driver *driver)
{
	if (!APRescue_Watches(driver)) { return; }
	const Vec3 last = s_apRescue.pos;
	s_apRescue.pos = driver->posCurr;
	if (driver->kartState == KS_MASK_GRABBED)
	{
		s_apRescue.watching = true;
		s_apRescue.stillMs = 0;
		return;
	}
	if (GAME_TRACKER->trafficLightsTimer > 0 || abs(driver->speedApprox) > driver->const_Speed_ClassStat / 2)
	{
		s_apRescue.watching = false;
	}
	const bool still = last.x == driver->posCurr.x && last.y == driver->posCurr.y && last.z == driver->posCurr.z;
	if (!s_apRescue.watching || !still || driver->kartState != KS_NORMAL || driver->baseSpeed == 0)
	{
		s_apRescue.stillMs = 0;
	}
	else if (s_apRescue.stillMs < AP_RESCUE_STILL_MS)
	{
		s_apRescue.stillMs += GAME_TRACKER->elapsedTimeMS;
	}
}

// Whether to leave out this frame's push, given its direction.
static inline bool APRescue_Pinned(const struct Driver *driver, int pushX, int pushY, int pushZ)
{
	return APRescue_Watches(driver) && s_apRescue.stillMs >= AP_RESCUE_STILL_MS &&
	       pushX * driver->forwardAccelVector.x + pushY * driver->forwardAccelVector.y + pushZ * driver->forwardAccelVector.z < 0;
}
#else
static inline void APRescue_Frame(const struct Driver *driver) { (void)driver; }
static inline bool APRescue_Pinned(const struct Driver *driver, int x, int y, int z) { (void)driver; (void)x; (void)y; (void)z; return false; }
#endif
