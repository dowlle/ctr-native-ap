#ifndef LOAD_ADVENTURE_ROSTER_H
#define LOAD_ADVENTURE_ROSTER_H

#include "LOAD_Roster.h"
#include <game/adventure-rules/AdventureSession.h>

// Hosted fields use the single-player model pack. All other fields keep
// their normal selection and pack, including co-op and unmanaged boss races.
static inline int LOAD_AdventureRoster(int players)
{
	if (players != 1) { return 0; }
	struct CharacterReference lineup[RACE_FIELD_CONFIG_MAX_RACERS - 1];
	const int count = AdventureSession_Opponents(lineup, len(lineup));
	return count ? LOAD_RosterSelectOrdered(players, lineup, count) : 0;
}

#endif
