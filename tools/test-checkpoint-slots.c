// cc -Wall -Wextra -I platform -o /tmp/test-checkpoint-slots tools/test-checkpoint-slots.c && /tmp/test-checkpoint-slots
//
// Out-of-engine assertions for the checkpoint pointer slot registry in
// platform/native_checkpoint_slots.h: the hash that replaced the linear
// duplicate scan in NativeCheckpoint_RegisterPointerSlot. Ported from the
// registry test in CTR Native Expanded by thecodingbob
// (https://github.com/thecodingbob/ctr-native, tests/test_checkpoint_slots.c,
// commit 4b5a4736dc), rewritten for this repository's harness style.
//
// Covers:
//   * NULL is ignored and the registry stops at its capacity
//   * Forget removes exactly the requested address range and keeps the
//     registration order of the slots that remain (capture output order)
//   * the lookup still deduplicates after Forget, and a forgotten slot can be
//     registered again, once
//   * Reset clears both the lookup and the registration order
//
// Exit 0 = every assertion held; failing cases are printed otherwise.

#include <stdio.h>

#include "native_checkpoint_slots.h"

static int failures;

static void expect(int condition, const char *name)
{
	printf("%s  %s\n", condition ? "ok  " : "FAIL", name);
	if (!condition)
		failures++;
}

static struct NativeCheckpointSlots slots;
static uint32_t values[NATIVE_CHECKPOINT_POINTER_SLOT_CAP + 1];

int main(void)
{
	NativeCheckpointSlots_Reset(&slots);
	NativeCheckpointSlots_Insert(&slots, NULL);
	expect(slots.count == 0, "NULL is not registered");

	for (uint32_t i = 0; i < NATIVE_CHECKPOINT_POINTER_SLOT_CAP; i++)
	{
		NativeCheckpointSlots_Insert(&slots, &values[i]);
	}
	NativeCheckpointSlots_Insert(&slots, &values[NATIVE_CHECKPOINT_POINTER_SLOT_CAP]);
	expect(slots.count == NATIVE_CHECKPOINT_POINTER_SLOT_CAP, "registry respects its capacity");

	int ordered = 1;
	for (uint32_t i = 0; i < NATIVE_CHECKPOINT_POINTER_SLOT_CAP; i++)
	{
		if (slots.ordered[i] != &values[i])
			ordered = 0;
	}
	expect(ordered, "slots are kept in registration order");

	NativeCheckpointSlots_Forget(&slots, &values[10], 20 * sizeof(values[0]));
	expect(slots.count == NATIVE_CHECKPOINT_POINTER_SLOT_CAP - 20, "forget removes the requested address range");
	expect(slots.ordered[9] == &values[9] && slots.ordered[10] == &values[30], "forget preserves registration order");

	NativeCheckpointSlots_Insert(&slots, &values[30]);
	expect(slots.count == NATIVE_CHECKPOINT_POINTER_SLOT_CAP - 20, "remaining slots are still deduplicated");

	NativeCheckpointSlots_Insert(&slots, &values[10]);
	NativeCheckpointSlots_Insert(&slots, &values[10]);
	expect(slots.count == NATIVE_CHECKPOINT_POINTER_SLOT_CAP - 19, "forgotten slots can be registered again once");
	expect(slots.ordered[NATIVE_CHECKPOINT_POINTER_SLOT_CAP - 20] == &values[10], "a re-registered slot goes to the end");

	NativeCheckpointSlots_Reset(&slots);
	NativeCheckpointSlots_Insert(&slots, &values[30]);
	expect(slots.count == 1 && slots.ordered[0] == &values[30], "reset clears the lookup and registration order");

	if (failures)
	{
		printf("%d FAILED\n", failures);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
