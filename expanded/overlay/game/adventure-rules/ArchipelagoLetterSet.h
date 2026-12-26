#pragma once

#include <common.h>

// Whether a letter of the running level gives way to one the room placed.
#if defined(CTR_EXPANDED_AP)
#include "ArchipelagoSession.h"
static inline bool APLetters_Replaced(int modelID)
{
	return modelID >= STATIC_C && modelID <= STATIC_R && ArchipelagoSession_ReplacesLetters(GAME_TRACKER->levelID);
}
#else
static inline bool APLetters_Replaced(int modelID)
{
	(void)modelID;
	return false;
}
#endif
