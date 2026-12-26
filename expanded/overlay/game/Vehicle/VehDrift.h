#ifndef VEH_DRIFT_H
#define VEH_DRIFT_H

#include <common.h>

enum
{
	VEH_DRIFT_DEFAULT_BOOSTS = 3,
	VEH_DRIFT_MAX_BOOSTS = 5,
};

static inline int VehDrift_ArcadeLimit(u32 mode, int configured)
{
	const u32 modes = ARCADE_MODE | BATTLE_MODE | ADVENTURE_MODE | ADVENTURE_ARENA | TIME_TRIAL | RELIC_RACE |
	                  CRYSTAL_CHALLENGE | GAME_MODE_MENU_OR_CUTSCENE_MASK;
	if ((mode & modes) != ARCADE_MODE || configured < 1 || configured > VEH_DRIFT_MAX_BOOSTS)
	{
		return VEH_DRIFT_DEFAULT_BOOSTS;
	}
	return configured;
}

// Wrong Kart Game can leave a success without consuming an attempt.
// Only cap the fire step when the rules require it.
static inline int VehDrift_FireStep(int successes, bool capFire)
{
	return capFire && successes >= VEH_DRIFT_DEFAULT_BOOSTS ? VEH_DRIFT_DEFAULT_BOOSTS - 1 : successes;
}

static inline bool VehDrift_LatchNext(int limit, int successes, int attempts)
{
	// Retail sets the latch after a successful third attempt if an earlier press failed.
	return successes < limit && (limit == VEH_DRIFT_DEFAULT_BOOSTS || attempts + 1 < limit);
}

static inline int VehDrift_ExpiredAttempts(int limit)
{
	return limit > VEH_DRIFT_DEFAULT_BOOSTS ? limit : VEH_DRIFT_DEFAULT_BOOSTS;
}

#endif
