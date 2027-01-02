// The fourth slot of a level texture group holds either an inline layout or a
// pointer to mosaic tiles. Runs the production loader, allocator and selection
// over a level image whose packed UV words are also valid arena addresses.

#include <shared/ctr_test.h>
#include <common.h>
#include <render_bucket_scratch.h>
#include <platform/native_memory.h>
#include <platform/native_memtrack.h>
#include <platform/native_checkpoint_slots.h>
#include <game/226/R226.c>
#include <game/226/226_00_DrawLevelOvr1P.c>
#include <game/LOAD/LOAD_BotModels.c>
#include <game/LOAD/LOAD_Assets.c>

static void RenderHistory_Reset(void) {}
void LOAD_ResetOxideWinDance(void) {}
void CTR_ErrorScreen(u8 r, u8 g, u8 b)
{
	(void)r; (void)g; (void)b;
	CtrTest_Bail("a level image must fit the test pack");
}
#include <game/MEMPACK.c>

struct sData sdata_static;
struct Data data;
u8 *gCTRNativeScratchpadBase;
static union
{
	u32 words[RENDER_BUCKET_SCRATCH_END / sizeof(u32)];
} s_scratchpad;
static struct GameTracker s_tracker;

enum
{
	TEST_PACK_BYTES = 0x60000,
	TEST_MOSAIC_OFFSET = 0x400,
	TEST_NEAR_DEPTH = 700,
	TEST_INLINE_LAYOUT = 3,
	TEST_NEAR_LAYOUT = 2,
};

static union
{
	struct IconGroup4 align;
	u8 bytes[2 * TEST_PACK_BYTES];
} s_arena;
static u32 s_slotBits[NATIVE_CHECKPOINT_SLOT_BIT_WORDS(sizeof(s_arena))];
static struct NativeCheckpointSlotMap s_slots = {0, &s_arena, sizeof(s_arena), s_slotBits};

void NativeCheckpoint_RegisterPointerSlot(void *slot)
{
	NativeCheckpointSlots_Insert(&s_slots, slot);
}

void NativeCheckpoint_ForgetPointerSlots(const void *start, u32 size)
{
	NativeCheckpointSlots_Forget(&s_slots, start, size);
}

bool NativeCheckpoint_IsPointerSlot(const void *slot)
{
	return NativeCheckpointSlots_Contains(&s_slots, slot);
}

static u32 CountSlots(void)
{
	u32 count = 0;
	for (size_t i = 0; i < sizeof(s_arena.bytes); i += 4)
	{
		count += NativeCheckpoint_IsPointerSlot(&s_arena.bytes[i]);
	}
	return count;
}

static struct IconGroup4 *LoadLevel(s32 bytes)
{
	void *level = MEMPACK_AllocMem(bytes, NULL);
	memset(level, 0, (size_t)bytes);
	return level;
}

static void SetSlot(struct IconGroup4 *group, u32 word)
{
	memcpy(&group->mosaic, &word, sizeof(word));
}

static int SelectNear(struct IconGroup4 *group)
{
	return (int)(DrawLevelOvr1P_SelectMidLod(&group->far, TEST_NEAR_DEPTH - 1) - &group->far);
}

static bool SelectedMosaic(void)
{
	return DrawLevelOvr1P_IsNativeLevelTexturePointer(DrawLevelOvr1P_Scratch()->mosaicTextureWord);
}

static void CheckInline(struct IconGroup4 *group, const char *what)
{
	CTR_TEST_CHECK_EQ(SelectNear(group), TEST_INLINE_LAYOUT, what);
	CTR_TEST_CHECK(!SelectedMosaic() && DrawLevelOvr1P_InlineDetail(&group->far), what);
}

static void CheckMosaic(struct IconGroup4 *group, const char *what)
{
	CTR_TEST_CHECK_EQ(SelectNear(group), TEST_NEAR_LAYOUT, what);
	CTR_TEST_CHECK(SelectedMosaic() && !DrawLevelOvr1P_InlineDetail(&group->far), what);
}

static void Reset(void)
{
	NativeCheckpointSlots_Reset(&s_slots);
	memset(sdata_static.mempack, 0, sizeof(sdata_static.mempack));
	MEMPACK_SwapPacks(0);
	MEMPACK_NewPack(s_arena.bytes, sizeof(s_arena.bytes));
	MEMPACK_ACTIVE->endOfAllocator = &s_arena.bytes[sizeof(s_arena.bytes)];
	s_tracker.gameMode2 = 0;
	struct MainRenderLevelGeometryScratch *lod = DrawLevelOvr1P_RenderScratch();
	lod->textureLodDepthThreshold0 = 2400;
	lod->textureLodDepthThreshold1 = 1200;
	lod->topLevelNearDepthThreshold = TEST_NEAR_DEPTH;
}

static void TestSlotKinds(void)
{
	CTR_TEST_SECTION("the relocation record decides what the fourth slot holds");
	Reset();
	struct IconGroup4 *level = LoadLevel(TEST_PACK_BYTES);
	SetSlot(&level[0], TEST_MOSAIC_OFFSET);
	int map[] = {(int)offsetof(struct IconGroup4, mosaic)};
	LOAD_RunPtrMap((char *)level, map, len(map));
	CheckMosaic(&level[0], "a relocated slot is a mosaic pointer");

	SetSlot(&level[1], 0x7fff0000u);
	CheckInline(&level[1], "a packed word outside the arena is an inline layout");
	// Hot Air Skyway: the packed word lands in the arena on zeroed memory, whose
	// tpage is plausible. Classifying by address alone fails here.
	SetSlot(&level[2], (u32)level + TEST_MOSAIC_OFFSET);
	CTR_TEST_CHECK(DrawLevelOvr1P_IsNativeLevelTexturePointer((u32)level + TEST_MOSAIC_OFFSET), "the packed word is a plausible address");
	CheckInline(&level[2], "a packed word inside the arena is still an inline layout");
	SetSlot(&level[3], 0);
	CheckInline(&level[3], "an empty slot has no mosaic");
	SetSlot(&level[4], 1);
	CheckInline(&level[4], "a positive sentinel has no mosaic");
	SetSlot(&level[5], 0xffffffffu);
	CTR_TEST_CHECK_EQ(SelectNear(&level[5]), TEST_NEAR_LAYOUT, "a negative sentinel keeps retail's sign test");
	CTR_TEST_CHECK(!SelectedMosaic(), "a negative sentinel is never followed");
}

static void TestReusedMemory(void)
{
	CTR_TEST_SECTION("a level does not inherit the slots of the one it replaces");
	int map[] = {(int)offsetof(struct IconGroup4, mosaic)};
	for (int release = 0; release < 3; release++)
	{
		Reset();
		const s32 bookmark = MEMPACK_PushState();
		struct IconGroup4 *first = LoadLevel(TEST_PACK_BYTES);
		SetSlot(first, TEST_MOSAIC_OFFSET);
		LOAD_RunPtrMap((char *)first, map, len(map));
		if (release == 0)
		{
			MEMPACK_PopState();
		}
		else if (release == 1)
		{
			MEMPACK_PopToState(bookmark);
		}
		else
		{
			MEMPACK_ClearLowMem();
		}
		struct IconGroup4 *second = LoadLevel(TEST_PACK_BYTES);
		CTR_TEST_CHECK(second == first, "the next level reuses the address");
		SetSlot(second, (u32)second + TEST_MOSAIC_OFFSET);
		CheckInline(second, "its inline slot is not taken for the old pointer");
	}
}

static void TestHubPacks(void)
{
	CTR_TEST_SECTION("replacing one hub keeps the other's pointers");
	Reset();
	s_tracker.gameMode2 = LEV_SWAP;
	int map[] = {(int)offsetof(struct IconGroup4, mosaic)};
	struct IconGroup4 *hubs[2];
	for (int i = 0; i < 2; i++)
	{
		MEMPACK_SwapPacks(i + 1);
		MEMPACK_NewPack(&s_arena.bytes[i * TEST_PACK_BYTES], TEST_PACK_BYTES);
		hubs[i] = LoadLevel(TEST_PACK_BYTES);
		SetSlot(hubs[i], TEST_MOSAIC_OFFSET);
		LOAD_RunPtrMap((char *)hubs[i], map, len(map));
	}
	MEMPACK_ClearLowMem();
	hubs[1] = LoadLevel(TEST_PACK_BYTES);
	SetSlot(hubs[1], (u32)hubs[0] + TEST_MOSAIC_OFFSET);
	CheckMosaic(hubs[0], "the hub in use still draws its mosaics");
	CheckInline(hubs[1], "the replaced hub reads its own slot");
}

// Cortex Vortex relocates about 60,600 slots and adds 4,338 per player. Two
// players pass the 65,536 a checkpoint table holds. Hot Air Skyway then loads
// into the same memory in the same process.
static void TestDenseLevelThenInline(void)
{
	CTR_TEST_SECTION("a level with more slots than a checkpoint table leaves nothing behind");
	enum { DENSE_SLOTS = NATIVE_CHECKPOINT_POINTER_SLOT_CAP + 4096 };
	static int map[DENSE_SLOTS];
	for (int release = 0; release < 2; release++)
	{
		Reset();
		const s32 bookmark = MEMPACK_PushState();
		struct IconGroup4 *dense = LoadLevel(TEST_PACK_BYTES);
		const int mosaicSlot = (int)offsetof(struct IconGroup4, mosaic);
		for (int i = 0; i < DENSE_SLOTS; i++)
		{
			map[i] = TEST_PACK_BYTES - 4 * (i + 1);
		}
		// Relocated last, past the size of the table.
		map[DENSE_SLOTS - 1] = mosaicSlot;
		SetSlot(dense, TEST_MOSAIC_OFFSET);
		SetSlot(&dense[1], (u32)dense + TEST_MOSAIC_OFFSET);
		LOAD_RunPtrMap((char *)dense, map, DENSE_SLOTS);
		CTR_TEST_CHECK_EQ(CountSlots(), DENSE_SLOTS, "every slot is recorded");
		CheckMosaic(dense, "the mosaic relocated last is still a pointer");
		CheckInline(&dense[1], "an inline slot of the dense level is still inline");
		if (release == 0)
		{
			MEMPACK_PopToState(bookmark);
		}
		else
		{
			MEMPACK_ClearLowMem();
		}
		CTR_TEST_CHECK_EQ(CountSlots(), 0, "a checkpoint after the release would store none of them");
		struct IconGroup4 *next = LoadLevel(TEST_PACK_BYTES);
		SetSlot(next, (u32)next + TEST_MOSAIC_OFFSET);
		SetSlot(&next[1], TEST_MOSAIC_OFFSET);
		int nextMap[] = {(int)sizeof(*next) + mosaicSlot};
		LOAD_RunPtrMap((char *)next, nextMap, len(nextMap));
		CheckInline(next, "the next level's inline slot is inline");
		CheckMosaic(&next[1], "the next level's mosaic is a pointer");
	}
}

static void TestUnreleasedMemory(void)
{
	CTR_TEST_SECTION("memory given back without a release is clean when handed out again");
	Reset();
	int map[] = {(int)offsetof(struct IconGroup4, mosaic)};
	struct IconGroup4 *high = MEMPACK_AllocHighMem(TEST_PACK_BYTES, NULL);
	LOAD_RunPtrMap((char *)high, map, len(map));
	MEMPACK_ClearHighMem();
	CTR_TEST_CHECK(NativeCheckpoint_IsPointerSlot(&high->mosaic), "clearing high memory releases nothing itself");
	struct IconGroup4 *low = LoadLevel(TEST_PACK_BYTES);
	(void)low;
	CTR_TEST_CHECK(NativeCheckpoint_IsPointerSlot(&high->mosaic), "allocating other memory leaves the slot");
	high = MEMPACK_AllocHighMem(TEST_PACK_BYTES, NULL);
	CTR_TEST_CHECK(!NativeCheckpoint_IsPointerSlot(&high->mosaic), "high memory starts without slots");
	Reset();
	struct IconGroup4 *level = LoadLevel(TEST_PACK_BYTES);
	LOAD_RunPtrMap((char *)level, map, len(map));
	MEMPACK_ReallocMem(0);
	level = LoadLevel(TEST_PACK_BYTES);
	CTR_TEST_CHECK(!NativeCheckpoint_IsPointerSlot(&level->mosaic), "a shrunk allocation leaves no slots to the next one");
}

int main(void)
{
	gCTRNativeScratchpadBase = (u8 *)s_scratchpad.words;
	sdata_static.gGT = &s_tracker;
	TestSlotKinds();
	TestReusedMemory();
	TestHubPacks();
	TestDenseLevelThenInline();
	TestUnreleasedMemory();
	return CtrTest_Summary();
}
