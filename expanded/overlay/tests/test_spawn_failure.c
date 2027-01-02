// Spawns that run while a native pool is full. The pools, thread lists and
// instance births are the real ones; only the world around them is doubled.
#include <shared/ctr_test.h>
#include <common.h>

#include <sys/wait.h>
#include <unistd.h>

struct sData sdata_static;
struct Data data;
struct rData rdata;
NativeConfig g_config;
u8 *gCTRNativeScratchpadBase;
struct OverlayDATA_232 D232;
struct OverlayRDATA_232 R232;

void RenderHistory_Forget(const struct Instance *inst);
#include <game/LIST.c>
#include <game/JitPool.c>
#include <game/PROC.c>
#include <game/INSTANCE.c>
#include <game/231/R231.c>
#include <game/231/D231.c>
#include <game/231/RB_MinePool.c>
#include <game/231/RB_GenericMine.c>
#include <game/231/RB_Explosion.c>
#include <game/Vehicle/VehTalkMask.c>
#include <game/232/AH_MaskHint.c>
#include <game/232/AH_HintMenu.c>

enum { POOL_ITEMS = 6, INSTANCE_BYTES = sizeof(struct Instance) + sizeof(struct InstDrawPerPlayer) };
enum FullPool { FULL_NONE, FULL_INSTANCE, FULL_THREAD, FULL_STACK, FULL_COUNT };
static const char *const s_poolNames[FULL_COUNT] = {"free pools", "full instance pool", "full thread pool", "full stack pool"};

static struct GameTracker s_game;
static struct GamepadSystem s_pads;
static struct Thread s_threadItems[POOL_ITEMS];
static _Alignas(8) u8 s_instanceItems[POOL_ITEMS][INSTANCE_BYTES];
static _Alignas(8) u8 s_stackItems[POOL_ITEMS][THREAD_SMALL_STACK_SIZE];
static struct Item *s_held[POOL_ITEMS];
static struct LinkedList *s_heldFrom;
static struct Driver s_driver;
static struct Instance s_kart;
static struct Thread s_kartThread;
static struct Model s_models[3];
static struct ModelHeader s_header;
static struct Particle s_particles[8];
static struct DB s_buffer;
static char *s_strings[2048];
static int s_particleCount, s_teethSearches, s_voices, s_bounces, s_drivingInits, s_textDraws, s_deferredBlowups;

// Doubles.
bool Chaos_DeferImpact(enum ChaosImpactKind kind, struct Thread *source, struct Thread *target, struct BSP *bsp) { (void)kind; (void)source; (void)target; (void)bsp; return false; }
bool Chaos_ShouldFreezeThread(const struct Thread *thread) { (void)thread; return false; }
bool Chaos_HasDeferredImpact(const struct Thread *thread) { (void)thread; return false; }
void Chaos_ClearThreadOwner(struct Thread *thread) { (void)thread; }
void Chaos_InheritThreadOwner(struct Thread *thread, const struct Thread *source) { (void)thread; (void)source; }
void Chaos_InheritParticleOwner(struct Particle *particle, const struct Thread *source) { (void)particle; (void)source; }
void RenderHistory_Forget(const struct Instance *inst) { (void)inst; }
void PlaySound3D(u32 sound, struct Instance *inst) { (void)inst; s_bounces += sound == 0x50; }
int RB_Hazard_HurtDriver(struct Driver *victim, int damage, struct Driver *attacker, int reason)
{
	(void)attacker; (void)reason;
	CTR_TEST_CHECK(victim == &s_driver && damage == 0, "TNT contact asks for no damage of its own");
	return 1;
}
void RB_Blowup_Init(struct Instance *inst) { (void)inst; s_deferredBlowups++; }
void RB_RainCloud_Init(struct Driver *driver) { (void)driver; }
void RB_TNT_ThTick_ThrowOnHead(struct Thread *thread) { (void)thread; }
void RB_Potion_OnShatter_TeethSearch(struct Instance *inst) { (void)inst; s_teethSearches++; }
struct Particle *Particle_Init(u32 flags, struct IconGroup *icons, struct ParticleEmitter *emitter)
{
	(void)flags; (void)icons; (void)emitter;
	struct Particle *p = &s_particles[s_particleCount++ % (int)len(s_particles)];
	memset(p, 0, sizeof(*p));
	return p;
}
b32 VehPickupItem_MaskBoolGoodGuy(struct Driver *driver) { (void)driver; return true; }
int CDSYS_XAPlay(int type, int id) { (void)type; (void)id; s_voices++; return 0; }
void CDSYS_XAPauseRequest(void) {}
s32 howl_VolumeGet(s32 type) { return 100 + type; }
void howl_VolumeSet(s32 type, u8 volume) { (void)type; (void)volume; }
int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }
int OtherFX_Play_LowLevel(u32 sound, u8 spam, u32 flags) { (void)sound; (void)spam; (void)flags; return 0; }
void CTR_MatrixToRot(SVECTOR *rot, MATRIX *matrix, u32 flags) { (void)matrix; (void)flags; memset(rot, 0, sizeof(*rot)); }
void ConvertRotToMatrix(MATRIX *matrix, const SVec3 *rot) { (void)matrix; (void)rot; }
void CAM_ProcessTransition(SVec3 *pos, SVec3 *rot, SVec3 *startPos, SVec3 *startRot, SVec3 *endPos, SVec3 *endRot, s32 frame)
{
	(void)startPos; (void)startRot; (void)endPos; (void)endRot; (void)frame;
	*pos = (SVec3){10, 20, 30};
	*rot = (SVec3){0, 0, 0};
}
void VehPhysProc_Driving_Init(struct Thread *thread, struct Driver *driver) { (void)thread; (void)driver; s_drivingInits++; }
void CTC2(u32 value, s32 reg) { (void)value; (void)reg; }
void MTC2(u32 value, s32 reg) { (void)value; (void)reg; }
s32 doCOP2(s32 op) { (void)op; return 0; }
s32 MFC2_S(s32 reg) { (void)reg; return 0; }
u32 MFC2(s32 reg) { (void)reg; return 0; }
u32 CFC2(s32 reg) { (void)reg; return 0; }
void RECTMENU_ClearInput(void) { AH_PAUSE_BUTTON_TAP = 0; }
void RECTMENU_DrawInnerRect(RECT *rect, int type, u32 *ot) { (void)rect; (void)type; (void)ot; }
void RECTMENU_DrawOuterRect_Edge(RECT *rect, const Color *color, u32 type, u32 *ot) { (void)rect; (void)color; (void)type; (void)ot; }
void CTR_Box_DrawClearBox(const RECT *rect, const Color *color, s32 mode, u32 *ot, struct PrimMem *mem) { (void)rect; (void)color; (void)mode; (void)ot; (void)mem; }
void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags) { (void)text; (void)x; (void)y; (void)font; (void)flags; }
s32 DecalFont_DrawMultiLine(char *text, s16 x, s16 y, s16 width, s16 font, s16 flags) { (void)text; (void)x; (void)y; (void)width; (void)font; (void)flags; s_textDraws++; return 8; }
s32 DecalFont_GetLineWidth(char *text, s16 font) { (void)text; (void)font; return 8; }
void AH_Map_HubArrow(s32 x, s32 y, const SVec2 *vertices, char *color, s16 scale, s32 angle) { (void)x; (void)y; (void)vertices; (void)color; (void)scale; (void)angle; }
void MainFreeze_SafeAdvDestroy(void) {}
struct RectMenu *MainFreeze_GetMenuPtr(void) { return NULL; }

// Reached by linked code, never by these cases.
#define UNUSED_CALL() CtrTest_Bail("unexpected engine call")
void Particle_FuncPtr_PotionShatter(struct Particle *p) { (void)p; UNUSED_CALL(); }
struct Instance *RB_Hazard_CollideWithDrivers(struct Instance *inst, s16 safety, int radius, struct Instance *parent) { (void)inst; (void)safety; (void)radius; (void)parent; UNUSED_CALL(); return NULL; }
int RB_Hazard_ThCollide_Generic(struct Thread *thread, struct Thread *other, void *collide, struct ScratchpadStruct *sps) { (void)thread; (void)other; (void)collide; (void)sps; UNUSED_CALL(); return 0; }
void RB_Potion_ThTick_InAir(struct Thread *thread) { (void)thread; UNUSED_CALL(); }
void RB_TNT_ThTick_ThrowOffHead(struct Thread *thread) { (void)thread; UNUSED_CALL(); }
const struct AdventureBoss *AdventureSession_Boss(int boss) { (void)boss; UNUSED_CALL(); return NULL; }
void CAM_FollowDriver_AngleAxis(struct CameraDC *camera, struct Driver *driver, struct CameraAngleAxisScratch *work, SVec3 *pos, SVec3 *rot) { (void)camera; (void)driver; (void)work; (void)pos; (void)rot; UNUSED_CALL(); }
void CAM_SetDesiredPosRot(struct CameraDC *camera, const SVec3 *pos, const SVec3 *rot) { (void)camera; (void)pos; (void)rot; UNUSED_CALL(); }
u32 VehFrameInst_GetNumAnimFrames(struct Instance *inst, int anim) { (void)inst; (void)anim; UNUSED_CALL(); return 0; }
int EngineSound_VolumeAdjust(int desired, int current, int step) { (void)desired; (void)current; (void)step; UNUSED_CALL(); return 0; }
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) { (void)key; (void)rotation; (void)translation; (void)bank; }
static void SetPool(struct JitPool *pool, void *items, int size)
{
	pool->maxItems = POOL_ITEMS;
	pool->itemSize = size;
	pool->ptrPoolData = items;
	JitPool_Clear(pool);
}

static struct LinkedList *FreeList(enum FullPool full)
{
	return full == FULL_INSTANCE ? &s_game.JitPools.instance.free : full == FULL_THREAD ? &s_game.JitPools.thread.free : &s_game.JitPools.smallStack.free;
}

static void Fill(enum FullPool full)
{
	s_heldFrom = full == FULL_NONE ? NULL : FreeList(full);
	for (int i = 0; s_heldFrom != NULL && i < POOL_ITEMS; i++) { s_held[i] = LIST_RemoveFront(s_heldFrom); }
}

static void Release(void)
{
	for (int i = 0; i < POOL_ITEMS; i++)
	{
		if (s_held[i] != NULL) { LIST_AddFront(s_heldFrom, s_held[i]); }
		s_held[i] = NULL;
	}
}

static void CheckFree(int instances, int threads, const char *what)
{
	CTR_TEST_CHECK_EQ(s_game.JitPools.instance.free.count, instances, what);
	CTR_TEST_CHECK_EQ(s_game.JitPools.thread.free.count, threads, what);
	CTR_TEST_CHECK_EQ(s_game.JitPools.smallStack.free.count, threads, what);
}

static void Reset(void)
{
	memset(&s_game, 0, sizeof(s_game));
	memset(&sdata_static, 0, sizeof(sdata_static));
	memset(&D232, 0, sizeof(D232));
	memset(&s_driver, 0, sizeof(s_driver));
	memset(&s_kart, 0, sizeof(s_kart));
	memset(&s_kartThread, 0, sizeof(s_kartThread));
	// Stale bytes from earlier objects, as in a race.
	memset(s_stackItems, 0xa5, sizeof(s_stackItems));
	memset(s_held, 0, sizeof(s_held));
	s_particleCount = s_teethSearches = s_voices = s_bounces = s_drivingInits = s_textDraws = s_deferredBlowups = 0;

	sdata->gGT = &s_game;
	sdata->gGamepads = &s_pads;
	sdata->lngStrings = s_strings;
	s_game.numPlyrCurrGame = 1;
	s_game.elapsedTimeMS = 32;
	s_game.backBuffer = &s_buffer;
	s_game.drivers[0] = &s_driver;
	s_driver.instSelf = &s_kart;
	s_kart.thread = &s_kartThread;
	s_kartThread.object = &s_driver;
	s_kartThread.inst = &s_kart;
	for (int i = 0; i < (int)len(s_game.modelPtr); i++) { s_game.modelPtr[i] = &s_models[0]; }
	s_models[1].id = STATIC_CRATE_TNT;
	s_models[2].id = STATIC_BEAKER_RED;
	s_models[0].headers = s_models[1].headers = s_models[2].headers = &s_header;

	SetPool(&s_game.JitPools.instance, s_instanceItems, INSTANCE_BYTES);
	SetPool(&s_game.JitPools.thread, s_threadItems, sizeof(struct Thread));
	SetPool(&s_game.JitPools.smallStack, s_stackItems, THREAD_SMALL_STACK_SIZE);
	RB_MinePool_Init();
}

static void TestTalkMask(enum FullPool full)
{
	Fill(full);
	struct Instance *mask = VehTalkMask_Init();
	CTR_TEST_CHECK((mask == NULL) == (full != FULL_NONE), "a mask is born exactly when the pools have room");
	CTR_TEST_CHECK_EQ(sdata->boolIsMaskThreadAlive, full == FULL_NONE, "the alive flag follows the mask");
	if (mask != NULL)
	{
		CTR_TEST_CHECK(mask->thread->funcThDestroy == PROC_DestroyInstance && ((struct MaskHint *)mask->thread->object)->scale == 0, "mask starts hidden and owns its instance");
		mask->thread->flags |= THREAD_FLAG_DEAD;
		PROC_CheckAllForDead();
	}
	Release();
	CTR_TEST_CHECK(s_game.threadBuckets[AKUAKU].thread == NULL, "no mask thread is left behind");
	CheckFree(POOL_ITEMS, POOL_ITEMS, "mask returns every slot");

	mask = VehTalkMask_Init();
	CTR_TEST_CHECK(mask != NULL && sdata->boolIsMaskThreadAlive == 1, "the next mask spawns once there is room");
}

static void TestSpokenHint(enum FullPool full)
{
	AH_HINT_MODEL = &s_models[0];
	AH_HINT_VISIBLE = 1;
	AH_HINT_STATE = 3;
	AH_HINT_INTERRUPTS_WARPPAD = 1;
	AH_MASK_SPAWN_FRAME = AH_MASKHINT_SHORT_SPAWN_FRAMES;
	AH_MASK_DELAY = AH_MASKHINT_CAMERA_DELAY_FRAMES;
	AH_MASK_HINT_INDICES[0] = -1;
	Fill(full);
	int frames = 0;
	for (; AH_HINT_STATE != 0 && frames < 500; frames++) { AH_MaskHint_Update(); }
	CTR_TEST_CHECK_EQ(AH_HINT_STATE, 0, "the hint ends");
	CTR_TEST_CHECK_EQ(frames, 1 + (AH_MASKHINT_SHORT_SPAWN_FRAMES + 1) + AH_MASKHINT_CAMERA_DELAY_FRAMES + 2 + AH_MASKHINT_INTERRUPT_DONE_DELAY_FRAMES, "hint timing does not depend on the mask");
	CTR_TEST_CHECK_EQ(s_voices, 1, "the hint is spoken once");
	CTR_TEST_CHECK(AH_HINT_VISIBLE == 0 && s_driver.funcPtrs[DRIVER_FUNC_INIT] == VehPhysProc_Driving_Init, "the player can drive again");
	CTR_TEST_CHECK((s_particleCount > 0) == (full == FULL_NONE), "particles only surround a real mask");
	Release();
}

static void TestHintMenu(enum FullPool full)
{
	struct RectMenu menu = {0};
	AH_MASK_HINT_INDICES[0] = AH_HINTMENU_HINT_LNG_FIRST;
	AH_MASK_HINT_INDICES[1] = -1;
	UNLOCK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_FIRST_HINT);
	Fill(full);
	AH_PAUSE_BUTTON_TAP = BTN_CROSS;
	AH_HintMenu_MenuProc(&menu);
	CTR_TEST_CHECK(AH_HINT_MENU_VIEW, "selecting a hint opens it");
	CTR_TEST_CHECK_EQ(s_voices, 1, "the selected hint is spoken");
	if (full == FULL_NONE)
	{
		CTR_TEST_CHECK(AH_HINT_MASK != NULL && (AH_HINT_MASK->flags & SCREENSPACE_INSTANCE) != 0 &&
		               INST_GETIDPP(AH_HINT_MASK)[0].pushBuffer == &s_game.pushBuffer_UI, "the mask is drawn in the menu viewport");
	}
	AH_HintMenu_MenuProc(&menu);
	CTR_TEST_CHECK_EQ(s_textDraws, 1, "the hint text is shown");
	AH_PAUSE_BUTTON_TAP = BTN_TRIANGLE;
	AH_HintMenu_MenuProc(&menu);
	CTR_TEST_CHECK(!AH_HINT_MENU_VIEW, "the hint closes");
	Release();
}

static struct Thread *BirthMine(struct Instance *inst, struct Model *model, struct InstDef *def)
{
	memset(inst, 0, sizeof(*inst));
	inst->model = model;
	inst->instDef = def;
	inst->scale.x = inst->scale.y = inst->scale.z = 0x1000;
	inst->matrix.t[0] = 5; inst->matrix.t[1] = 6; inst->matrix.t[2] = 7;
	struct Thread *thread = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct MineWeapon), NONE, SMALL, MINE), RB_GenericMine_ThTick, "mine", NULL);
	memset(thread->object, 0, sizeof(struct MineWeapon));
	thread->inst = inst;
	inst->thread = thread;
	((struct MineWeapon *)thread->object)->instParent = &s_kart;
	RB_MinePool_Add(thread->object);
	return thread;
}

static void TestLevelTnt(enum FullPool full)
{
	struct InstDef def = {0};
	struct Instance level;
	struct Thread *thread = BirthMine(&level, &s_models[1], &def);
	struct MineWeapon *mine = thread->object;
	s_game.modelPtr[STATIC_CRATE_TNT] = &s_models[1];

	if (full != FULL_NONE)
	{
		Fill(full);
		for (int tick = 0; tick < 3; tick++) { RB_GenericMine_CollideDriver(thread, &s_kartThread); }
		CTR_TEST_CHECK(s_driver.instTntRecv == NULL && s_bounces == 0, "no TNT lands on the driver");
		CTR_TEST_CHECK(!(thread->flags & THREAD_FLAG_DEAD) && !(level.flags & HIDE_MODEL) && level.scale.x == 0x1000, "the level TNT stays armed and visible");
		CTR_TEST_CHECK(mine->weaponSlot231 != NULL && D231.minePoolTaken.count == 1, "the level TNT keeps its mine slot");

		// The overflow rule must still be able to blow it up.
		mine->boolDestroyed = 1;
		RB_GenericMine_CollideDriver(thread, &s_kartThread);
		CTR_TEST_CHECK(s_deferredBlowups == 1 && (thread->flags & THREAD_FLAG_DEAD) != 0, "a replaced mine still explodes");
		mine->boolDestroyed = 0;
		thread->flags &= ~THREAD_FLAG_DEAD;
		Release();
		CheckFree(POOL_ITEMS, POOL_ITEMS - 1, "failed births leak nothing");
	}

	RB_GenericMine_CollideDriver(thread, &s_kartThread);
	struct Instance *carried = s_driver.instTntRecv;
	CTR_TEST_CHECK(carried != NULL && s_bounces == 1, "with room the TNT jumps on the driver");
	if (carried == NULL) { return; }
	const struct MineWeapon *tnt = carried->thread->object;
	CTR_TEST_CHECK(tnt->driverTarget == &s_driver && tnt->instParent == &s_kart && carried->matrix.t[2] == 7, "the carried TNT belongs to the driver");
	CTR_TEST_CHECK(carried->thread->funcThTick == RB_TNT_ThTick_ThrowOnHead && tnt->velocity.y == 0x30, "the carried TNT flies up");
	CTR_TEST_CHECK((thread->flags & THREAD_FLAG_DEAD) != 0 && (level.flags & HIDE_MODEL) != 0 && level.scale.x == 0, "the level TNT is gone");
	CTR_TEST_CHECK_EQ(D231.minePoolTaken.count, 0, "its mine slot is free");
	carried->thread->flags |= THREAD_FLAG_DEAD;
	PROC_CheckAllForDead();
	CheckFree(POOL_ITEMS, POOL_ITEMS, "both TNT threads return their slots");
}

static void TestExplosions(enum FullPool full)
{
	struct Instance beaker;
	struct Thread *thread = BirthMine(&beaker, &s_models[2], NULL);
	struct MineWeapon *mine = thread->object;
	Fill(full);
	RB_GenericMine_ThDestroy(thread, &beaker, mine);
	CTR_TEST_CHECK_EQ(s_particleCount, 5, "a beaker always throws its shards");
	CTR_TEST_CHECK(s_particles[4].axis[0].startVal == 5 << 8 && s_particles[4].axis[2].startVal == 7 << 8, "shards start at the beaker");
	CTR_TEST_CHECK_EQ(s_teethSearches, 1, "a beaker always opens the teeth");
	CTR_TEST_CHECK((thread->flags & THREAD_FLAG_DEAD) != 0 && D231.minePoolTaken.count == 0, "the beaker is gone");
	struct Thread *ring = s_game.threadBuckets[OTHER].thread;
	CTR_TEST_CHECK((ring != NULL) == (full == FULL_NONE), "the ring appears when there is room");
	if (ring != NULL) { CTR_TEST_CHECK(ring->inst->scale.x == 0x800 && ring->inst->matrix.t[1] == 6 && ring->funcThDestroy == PROC_DestroyInstance, "the ring sits on the beaker"); }

	beaker.model = &s_models[1];
	RB_Explosion_InitGeneric(&beaker);
	struct Thread *blast = s_game.threadBuckets[OTHER].thread;
	CTR_TEST_CHECK((blast != ring) == (full == FULL_NONE), "the blast appears when there is room");
	if (blast != ring) { CTR_TEST_CHECK(blast->inst->colorRGBA == 0xad10000 && blast->funcThDestroy == PROC_DestroyInstance, "a TNT blast is red"); }
	for (struct Thread *t = blast; t != NULL; t = t->siblingThread) { t->flags |= THREAD_FLAG_DEAD; }
	Release();
	PROC_CheckAllForDead();
	CheckFree(POOL_ITEMS, POOL_ITEMS, "explosions return every slot");
}

int main(void)
{
	(void)AH_MaskHint_DrawRepeatPrompt; // Used by the hub map, not here.
	static const struct { const char *name; void (*run)(enum FullPool full); } cases[] = {
		{"talking mask", TestTalkMask}, {"spoken hint", TestSpokenHint}, {"hint menu", TestHintMenu},
		{"level TNT", TestLevelTnt}, {"explosions", TestExplosions},
	};
	// One process per case, so a null write names its case and the rest still run.
	for (int c = 0; c < (int)len(cases); c++)
	{
		for (int full = FULL_NONE; full < FULL_COUNT; full++)
		{
			fflush(stdout);
			const pid_t child = fork();
			if (child < 0) { CtrTest_Bail("fork failed"); }
			if (child == 0)
			{
				ctrTestFailures = 0;
				Reset();
				cases[c].run((enum FullPool)full);
				fflush(stdout);
				_exit(ctrTestFailures != 0);
			}
			int status = 0;
			if (waitpid(child, &status, 0) != child) { CtrTest_Bail("waitpid failed"); }
			if (WIFSIGNALED(status)) { printf("  %s, %s: signal %d\n", cases[c].name, s_poolNames[full], WTERMSIG(status)); }
			else { printf("  %s, %s: %s\n", cases[c].name, s_poolNames[full], WEXITSTATUS(status) ? "failed" : "ok"); }
			CTR_TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "case passes without a crash");
		}
	}
	return CtrTest_Summary();
}
