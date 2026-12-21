#ifndef AP_SLOT_ROOM_LOGIC_H
#define AP_SLOT_ROOM_LOGIC_H

#include <string.h>

enum APSlotRoomSync { AP_SLOT_WAIT, AP_SLOT_FAILED, AP_SLOT_CONFIRM, AP_SLOT_APPLY };

/* A confirmed seed change reuses the card profile. Ignore its old hub even
   after relaunch until an actual Adventure save records the new location. */
static inline int AP_SlotStartAtBeach(int pending, const char *previousSeed, const char *seed, int isNew)
{
	return !isNew && (pending || (previousSeed[0] && strcmp(previousSeed, seed)));
}

/* A storage response and drained inventory belong to the selected connection.
   Existing character-phase seeds must also restore their saved racer before
   the game decides which garage or name-entry path to open. */
static inline enum APSlotRoomSync AP_SlotRoomSyncDecision(int failed, int synchronized,
	const char *seed, const char *previousSeed, int isNew, const char *fingerprint, const char *previousFingerprint)
{
	if (failed) return AP_SLOT_FAILED;
	if (!synchronized || !seed[0]) return AP_SLOT_WAIT;
	if ((previousSeed[0] && strcmp(previousSeed, seed)) ||
	    (!isNew && previousFingerprint[0] && strcmp(previousFingerprint, fingerprint)))
		return AP_SLOT_CONFIRM;
	return AP_SLOT_APPLY;
}

#endif
