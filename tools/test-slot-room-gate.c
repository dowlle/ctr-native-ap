// cc -std=c99 tools/test-slot-room-gate.c -o /tmp/test-slot-room-gate
#include "../ap/ap_slot_room_logic.h"
#include <assert.h>

int main(void)
{
	assert(!AP_SlotStartAtBeach(0, "", "first", 0));
	assert(!AP_SlotStartAtBeach(0, "same", "same", 0));
	assert(AP_SlotStartAtBeach(0, "old", "new", 0));
	assert(AP_SlotStartAtBeach(1, "new", "new", 0));
	assert(!AP_SlotStartAtBeach(1, "old", "new", 1));
	for (int failed = 0; failed <= 1; ++failed)
	for (int synced = 0; synced <= 1; ++synced)
	for (int haveSeed = 0; haveSeed <= 1; ++haveSeed)
	for (int previous = 0; previous < 3; ++previous)
	for (int isNew = 0; isNew <= 1; ++isNew)
	for (int fingerprint = 0; fingerprint < 3; ++fingerprint)
	{
		const enum APSlotRoomSync expected = failed ? AP_SLOT_FAILED :
			(!synced || !haveSeed) ? AP_SLOT_WAIT :
			(previous == 2 || (!isNew && fingerprint == 2)) ? AP_SLOT_CONFIRM : AP_SLOT_APPLY;
		assert(AP_SlotRoomSyncDecision(failed, synced, haveSeed ? "seed" : "",
			previous == 0 ? "" : previous == 1 ? "seed" : "old", isNew, "profile",
			fingerprint == 0 ? "" : fingerprint == 1 ? "profile" : "different") == expected);
	}
}
