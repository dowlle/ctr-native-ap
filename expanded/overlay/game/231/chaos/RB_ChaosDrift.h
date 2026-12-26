#ifndef CTR_NATIVE_RB_CHAOS_DRIFT_H
#define CTR_NATIVE_RB_CHAOS_DRIFT_H

#include <common.h>

enum { CHAOS_DRIFT_LEVELS = 3 };

// Automatic charging can take over partway through a manual slide.
static inline int Chaos_RemainingDriftLevels(const struct Driver *driver, int limit)
{
	if (limit <= 0 || !driver || driver->kartState != KS_DRIFTING)
	{
		return 0;
	}
	const int used = driver->KartStates.Drifting.numBoostsAttempted;
	if (used >= limit)
	{
		return 0;
	}
	const int remaining = limit - used;
	return remaining < CHAOS_DRIFT_LEVELS ? remaining : CHAOS_DRIFT_LEVELS;
}

// A timed effect may end before button release, even between physics ticks.
static inline void Chaos_SyncDriftCharge(int player, const struct Driver *driver, int limit)
{
	if ((unsigned)player < CHAOS_MAX_HUMAN_PLAYERS && !Chaos_RemainingDriftLevels(driver, limit))
	{
		sdata->chaosRuntime.driftChargeMS[player] = 0;
	}
}

#endif
