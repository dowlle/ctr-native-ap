#ifndef CTR_NATIVE_CHECKPOINT_SLOTS_H
#define CTR_NATIVE_CHECKPOINT_SLOTS_H

// Registry of the pointer slots the checkpoint code relocates on restore.
// Ported from CTR Native Expanded by thecodingbob
// (https://github.com/thecodingbob/ctr-native, platform/native_checkpoint_slots.h,
// commit 4b5a4736dc, GPL-3.0). The slot list keeps its registration order for
// capture; a hash table beside it makes the duplicate check constant time
// instead of a scan over every slot registered so far.
//
// Freestanding on purpose (no engine headers) so tools/test-checkpoint-slots.c
// can compile it on its own. The functions are static inline so a translation
// unit that does not call Forget does not warn about it.

#include <stdint.h>
#include <string.h>

#define NATIVE_CHECKPOINT_POINTER_SLOT_CAP 65536u
#define NATIVE_CHECKPOINT_SLOT_HASH_CAP (NATIVE_CHECKPOINT_POINTER_SLOT_CAP * 2u)

struct NativeCheckpointSlots
{
	void *ordered[NATIVE_CHECKPOINT_POINTER_SLOT_CAP];
	void *hash[NATIVE_CHECKPOINT_SLOT_HASH_CAP];
	uint32_t count;
};

static inline void NativeCheckpointSlots_Reset(struct NativeCheckpointSlots *slots)
{
	slots->count = 0;
	memset(slots->hash, 0, sizeof(slots->hash));
}

static inline void NativeCheckpointSlots_Insert(struct NativeCheckpointSlots *slots, void *slot)
{
	if (slot == NULL || slots->count >= NATIVE_CHECKPOINT_POINTER_SLOT_CAP)
	{
		return;
	}

	uint32_t index = (uint32_t)(((uintptr_t)slot >> 2) * 2654435761u) & (NATIVE_CHECKPOINT_SLOT_HASH_CAP - 1u);
	while (slots->hash[index] != NULL)
	{
		if (slots->hash[index] == slot)
		{
			return;
		}
		index = (index + 1u) & (NATIVE_CHECKPOINT_SLOT_HASH_CAP - 1u);
	}
	slots->hash[index] = slot;
	slots->ordered[slots->count++] = slot;
}

static inline void NativeCheckpointSlots_Forget(struct NativeCheckpointSlots *slots, const void *start, uint32_t size)
{
	uint32_t count = slots->count;
	uint32_t kept = 0;
	for (uint32_t i = 0; i < count; i++)
	{
		if ((uintptr_t)slots->ordered[i] - (uintptr_t)start >= size)
		{
			slots->ordered[kept++] = slots->ordered[i];
		}
	}
	memset(slots->hash, 0, sizeof(slots->hash));
	slots->count = 0;
	for (uint32_t i = 0; i < kept; i++)
	{
		NativeCheckpointSlots_Insert(slots, slots->ordered[i]);
	}
}

#endif
