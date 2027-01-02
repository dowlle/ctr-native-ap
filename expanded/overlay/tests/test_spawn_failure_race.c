// Weapons, crates and hub objects that spawn while a native pool is full or
// nearly full. The pools, thread lists, instance births and the objects are the
// real ones; only the world around them is doubled.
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
#include <game/231/RB_Crate.c>
#include <game/231/RB_CrateCollision.c>
#include <game/231/RB_Burst.c>
#include <game/231/RB_MaskShieldCloud.c>
#include <game/231/RB_Spider.c>
#include <game/Vehicle/VehPickupItem.c>
#include <game/Vehicle/VehFire.c>
#include <game/Vehicle/VehTurbo.c>
#include <game/232/AH_Requirements.c>
#include <game/232/AH_Door.c>
#include <game/232/AH_Garage.c>
#include <game/232/AH_SaveObj.c>

enum
{
	POOL_ITEMS = 8,
	FRAME_MS = 32,
	KART_X = 100,
	INSTANCE_BYTES = sizeof(struct Instance) + sizeof(struct InstDrawPerPlayer),
};
enum PoolKind { POOL_INSTANCE, POOL_THREAD, POOL_SMALL, POOL_MEDIUM, POOL_COUNT };

// `left` slots stay free in one pool. The other pools have room.
struct PoolState { const char *name; enum PoolKind pool; int left; };
static const struct PoolState s_states[] = {
	{"free pools", POOL_INSTANCE, POOL_ITEMS},
	{"no instance", POOL_INSTANCE, 0}, {"one instance", POOL_INSTANCE, 1}, {"two instances", POOL_INSTANCE, 2},
	{"no thread", POOL_THREAD, 0}, {"one thread", POOL_THREAD, 1},
	{"no small stack", POOL_SMALL, 0}, {"one small stack", POOL_SMALL, 1},
	{"no medium stack", POOL_MEDIUM, 0}, {"one medium stack", POOL_MEDIUM, 1},
};

static struct GameTracker s_game;
static struct Level s_level;
static struct mesh_info s_mesh;
static struct Thread s_threadItems[POOL_ITEMS];
static _Alignas(8) u8 s_instanceItems[POOL_ITEMS][INSTANCE_BYTES];
static _Alignas(8) u8 s_smallItems[POOL_ITEMS][THREAD_SMALL_STACK_SIZE];
static _Alignas(8) u8 s_mediumItems[POOL_ITEMS][THREAD_MEDIUM_STACK_SIZE];
static _Alignas(8) u8 s_scratchpad[0x800];
static struct Item *s_held[POOL_ITEMS];
static struct LinkedList *s_heldFrom;
static struct Driver s_driver, s_victim;
static struct Instance s_kart, s_victimKart, s_object;
static struct Thread s_kartThread, s_victimThread;
static struct InstDef s_def;
static struct Model s_model, s_objectModel;
static struct ModelHeader s_headers[2];
static struct ModelAnim s_anim = {.numFrames = 4};
static struct ModelAnim *s_anims[2] = {&s_anim, &s_anim};
static int s_breaks, s_pops, s_maskSounds, s_roulettes, s_hurts, s_levelSearches, s_voices, s_rumbles, s_openedDoors, s_cameraMoves;
static bool s_hosted, s_doorOpen;

// Doubles.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define UNUSED_CALL() CtrTest_Bail("unexpected engine call")
bool Chaos_DeferImpact(enum ChaosImpactKind kind, struct Thread *source, struct Thread *target, struct BSP *bsp) { return false; }
bool Chaos_ShouldFreezeThread(const struct Thread *thread) { return false; }
bool Chaos_HasDeferredImpact(const struct Thread *thread) { return false; }
void Chaos_ClearThreadOwner(struct Thread *thread) {}
void Chaos_InheritThreadOwner(struct Thread *thread, const struct Thread *source) { CTR_TEST_CHECK(thread != NULL, "only a born thread gets an owner"); }
void Chaos_InheritParticleOwner(struct Particle *particle, const struct Thread *source) {}
bool Chaos_IsTimeStopped(void) { return false; }
bool Chaos_IsUntargetable(const struct Driver *driver) { return false; }
bool Chaos_OnPickup(struct Driver *driver) { return false; }
void Chaos_ApplyCrateRules(struct Driver *driver, struct Instance *crateInst) {}
int Chaos_HardCrateResponse(const struct Instance *crateInst, const struct Thread *collidingTh, const struct ScratchpadStruct *sps) { return CHAOS_HARD_CRATE_NONE; }
int Chaos_FireLevelForDriver(const struct Driver *driver, int fireLevel) { return fireLevel; }
enum ChaosAudioOwner Chaos_SetAudioOwner(enum ChaosAudioOwner owner) { return owner; }
enum ChaosAudioOwner Chaos_SetDriverAudio(const struct Driver *driver) { return (enum ChaosAudioOwner)0; }
void RenderHistory_Forget(const struct Instance *inst) {}
void RenderBucket_ShareRange(struct Instance *child, struct Instance *owner) {}
void PlaySound3D(u32 sound, struct Instance *inst)
{
	CTR_TEST_CHECK(inst != NULL, "a sound has a source");
	s_breaks += sound == HOWL_SFX_TIME_CRATE_BREAK;
	s_pops += sound == 0x58;
}
int OtherFX_Play(u32 sound, int flags) { return 0; }
int OtherFX_Play_LowLevel(u32 sound, u8 spam, u32 flags) { return 0; }
void OtherFX_Play_Echo(u32 sound, int flags, int echo) { s_maskSounds++; }
void OtherFX_RecycleNew(u32 *slot, u32 sound, u32 flags) {}
void Voiceline_RequestPlayOwned(u32 voice, u32 character, u32 other, const struct Driver *speaker) { s_voices++; }
void GAMEPAD_ShockFreq(struct Driver *driver, s32 frame, s32 value) { s_rumbles++; }
void GAMEPAD_ShockForce1(struct Driver *driver, s32 frame, s32 value) {}
void GAMEPAD_JogCon2(struct Driver *driver, u8 value, s16 time) {}
void GhostTape_WriteBoosts(s32 reserve, u32 type, s32 cap) {}
void VehPhysProc_StartItemRoulette(struct Driver *driver) { s_roulettes++; }
void VehPhysProc_Driving_Init(struct Thread *thread, struct Driver *driver) {}
void VehPhysProc_FreezeEndEvent_Init(struct Thread *thread, struct Driver *driver) {}
int VehPhysForce_ScaleValue(const struct Driver *driver, int value) { return value; }
void VehPhysForce_ScaleMatrix(const struct Driver *driver, MATRIX *matrix) { matrix->m[2][2] ^= 0; }
void LHMatrix_Parent(struct Instance *inst, struct Instance *parent, const SVec3 *offset)
{
	for (int i = 0; i < 3; i++) { inst->matrix.t[i] = parent->matrix.t[i]; }
	inst->matrix.t[1] += offset->y;
}
void MatrixRotate(void *out, MATRIX *matrix, MATRIX *rotation) { memmove(out, matrix, sizeof(matrix->m)); }
void ConvertRotToMatrix(MATRIX *matrix, const SVec3 *rot) { matrix->m[0][0] = rot->y; }
void MATH_HitboxMatrix(MATRIX *out, MATRIX *in) { UNUSED_CALL(); }
int MATH_Sin(u32 angle) { return 0; }
int MATH_Cos(u32 angle) { return FP_ONE; }
s32 MixRNG_Scramble(void) { return 2; }
int RB_Hazard_HurtDriver(struct Driver *victim, int damage, struct Driver *attacker, int reason)
{
	CTR_TEST_CHECK(victim == &s_victim && attacker == &s_driver && damage == 2 && reason == 3, "the missile hurts the other kart");
	s_hurts++;
	return 1;
}
void COLL_SearchBSP_CallbackPARAM(struct BSP *root, struct BoundingBox *box, CollBspLeafCallback callback, struct ScratchpadStruct *sps) { s_levelSearches++; }
struct Instance *LinkedCollide_Radius(struct Instance *inst, struct Thread *thread, struct Thread *bucket, u32 radius) { return NULL; }
void CTC2(u32 value, s32 reg) {}
void MTC2(u32 value, s32 reg) {}
s32 doCOP2(s32 op) { return 0; }
s32 MFC2_S(s32 reg) { return 0; }
u32 MFC2(s32 reg) { return 0; }
u32 CFC2(s32 reg) { return 0; }
void SetRotMatrix(MATRIX *matrix) {}
void SetTransMatrix(MATRIX *matrix) {}
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) {}
int SquareRoot0_stub(int value) { return 0; }
void CAM_SetDesiredPosRot(struct CameraDC *camera, const SVec3 *pos, const SVec3 *rot) { s_cameraMoves++; }
void Vector_SpecLightSpin3D(struct Instance *inst, const SVec3 *rot, const SVec3 *light) {}
u32 UI_AdventurePrizeColor(int reward) { return 0; }
void MainFrame_RequestMaskHint(s16 hint, s16 interrupt) {}
int AdventureRules_GemColor(int kind) { return 0; }
int AdventureRules_GemKind(int color) { return ADV_REWARD_KIND_KEY; }
int AdventureRules_TokenColor(int kind) { return 0; }
int AdventureRules_TokenKind(int color) { return ADV_REWARD_KIND_KEY; }
int AdventureSession_PrizeModel(int kind) { return STATIC_KEY; }
bool AdventureSession_HasPadHost(void) { return s_hosted; }
int AdventureSession_FindDoor(int hub, int id) { return 0; }
bool AdventureSession_DoorOpen(int door) { return s_doorOpen; }
bool AdventureSession_DoorRequirementMet(int door) { return true; }
bool AdventureSession_DoorUnlockProgress(int door, struct AdventureUnlockProgress *result) { result->needed = 1; return true; }
int AdventureSession_ShownDoorRequirements(int door, struct AdventureUnlockProgress results[ADV_RULES_MAX_CLAUSES]) { return 0; }
int AdventureSession_ShownBossRequirements(int hub, struct AdventureUnlockProgress results[ADV_RULES_MAX_CLAUSES]) { return 0; }
void AdventureSession_OpenDoor(int door) { s_openedDoors++; s_doorOpen = true; }
void AdventureSession_ArriveGarage(int hub) {}
int AdventureSession_BossEvent(int hub) { return 0; }
bool AdventureSession_Met(int event) { return false; }

// Reached by linked code, never by these cases.
s32 RB_Hazard_CollLevInst(struct ScratchpadStruct *sps, struct Thread *thread) { UNUSED_CALL(); return 0; }
struct MetaDataMODEL *COLL_LevModelMeta(u32 id) { UNUSED_CALL(); return NULL; }
void COLL_SearchBSP_CallbackQUADBLK(const SVec3 *top, const SVec3 *bottom, struct ScratchpadStruct *sps, s32 radius) { UNUSED_CALL(); }
void CTR_MatrixToRot(SVECTOR *rot, MATRIX *matrix, u32 flags) { UNUSED_CALL(); }
void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags) { UNUSED_CALL(); }
struct Particle *Particle_Init(u32 flags, struct IconGroup *icons, struct ParticleEmitter *emitter) { UNUSED_CALL(); return NULL; }
void RB_Teeth_OpenDoor(struct Instance *inst) { UNUSED_CALL(); }
void RB_MovingExplosive_ThTick(struct Thread *thread) { UNUSED_CALL(); }
void RB_Follower_Init(struct Driver *driver, struct Thread *thread) { UNUSED_CALL(); }
void RB_GenericMine_ThDestroy(struct Thread *thread, struct Instance *inst, struct MineWeapon *mine) { UNUSED_CALL(); }
void RB_GenericMine_ThTick(struct Thread *thread) { UNUSED_CALL(); }
struct Thread *RB_GetThread_ClosestTracker(struct Driver *driver) { UNUSED_CALL(); return NULL; }
int RB_Hazard_ThCollide_Generic(struct Thread *thread, struct Thread *other, void *collide, struct ScratchpadStruct *sps) { UNUSED_CALL(); return 0; }
int RB_Hazard_ThCollide_Missile(struct Thread *thread, struct Thread *other, void *collide, struct ScratchpadStruct *sps) { UNUSED_CALL(); return 0; }
void RB_MakeInstanceReflective(struct ScratchpadStruct *sps, struct Instance *inst) { UNUSED_CALL(); }
void RB_MinePool_Add(struct MineWeapon *mine) { UNUSED_CALL(); }
void RB_Warpball_Death(struct Thread *thread) { UNUSED_CALL(); }
struct Driver *RB_Warpball_GetDriverTarget(struct TrackerWeapon *weapon, struct Instance *inst) { UNUSED_CALL(); return NULL; }
struct CheckpointNode *RB_Warpball_NewPathNode(struct CheckpointNode *node, struct Driver *driver) { UNUSED_CALL(); return NULL; }
void RB_Warpball_SeekDriver(struct TrackerWeapon *weapon, u32 checkpoint, struct Driver *driver) { UNUSED_CALL(); }
void RB_Warpball_SetTargetDriver(struct TrackerWeapon *weapon) { UNUSED_CALL(); }
void RB_Warpball_Start(struct TrackerWeapon *weapon) { UNUSED_CALL(); }
void RB_Warpball_ThTick(struct Thread *thread) { UNUSED_CALL(); }
s32 RngDeadCoed(struct RngDeadCoedState *state) { UNUSED_CALL(); return 0; }
void VehPhysForce_RotAxisAngle(MATRIX *matrix, s16 *normal, s32 angle) { UNUSED_CALL(); }
int VehCalc_MapToRange(int value, int oldMin, int oldMax, int newMin, int newMax) { UNUSED_CALL(); return 0; }
void VehBirth_NullThread(struct Thread *thread) { UNUSED_CALL(); }
b32 AH_MaskHint_boolCanSpawn(void) { UNUSED_CALL(); return false; }
void SelectProfile_ShowSaveMenu(b32 green) { UNUSED_CALL(); }
const char *AdventureBosses_Challenge(int boss, char *buffer, size_t capacity) { UNUSED_CALL(); return NULL; }
void AdventureBosses_Field(int boss, int driver) { UNUSED_CALL(); }
int AdventureRules_OriginalBoss(const struct AdventureBoss *boss) { UNUSED_CALL(); return 0; }
bool AdventureSession_BeginGarage(int hub) { UNUSED_CALL(); return false; }
int AdventureSession_EnterGarage(int hub) { UNUSED_CALL(); return 0; }
bool AdventureSession_FinaleOffered(void) { UNUSED_CALL(); return false; }
void AdventureSession_Garage(int hub, struct AdventureGarageView *view) { UNUSED_CALL(); }
bool AdventureSession_GarageBegun(void) { UNUSED_CALL(); return false; }
const struct AdventureBoss *AdventureSession_HostedBoss(int hub) { UNUSED_CALL(); return NULL; }
int LOAD_AdventureBossDriverSlot(void) { UNUSED_CALL(); return 0; }
struct Icon *LOAD_GetCharacterIcon(struct CharacterReference character) { UNUSED_CALL(); return NULL; }
b32 LOAD_IsOpen_RacingOrBattle(void) { return true; }
void MainRaceTrack_RequestLoad(s16 level) { UNUSED_CALL(); }
void RaceFlag_SetDrawOrder(b32 after) { UNUSED_CALL(); }
#pragma GCC diagnostic pop

static struct JitPool *Pool(enum PoolKind kind)
{
	return kind == POOL_INSTANCE ? &s_game.JitPools.instance : kind == POOL_THREAD ? &s_game.JitPools.thread :
	       kind == POOL_SMALL ? &s_game.JitPools.smallStack : &s_game.JitPools.mediumStack;
}

static int Free(enum PoolKind kind) { return Pool(kind)->free.count; }

static void SetPool(enum PoolKind kind, void *items, int size)
{
	struct JitPool *pool = Pool(kind);
	pool->maxItems = POOL_ITEMS;
	pool->itemSize = size;
	pool->ptrPoolData = items;
	JitPool_Clear(pool);
}

static void Fill(const struct PoolState *state)
{
	s_heldFrom = &Pool(state->pool)->free;
	for (int i = 0; s_heldFrom->count > state->left; i++) { s_held[i] = LIST_RemoveFront(s_heldFrom); }
}

static void Release(void)
{
	for (int i = 0; i < POOL_ITEMS; i++)
	{
		if (s_held[i] != NULL) { LIST_AddFront(s_heldFrom, s_held[i]); }
		s_held[i] = NULL;
	}
}

static void CheckAllFree(const char *what)
{
	PROC_CheckAllForDead();
	for (int kind = 0; kind < POOL_COUNT; kind++) { CTR_TEST_CHECK_EQ(Free((enum PoolKind)kind), POOL_ITEMS, what); }
}

static int CountThreads(const struct Thread *thread)
{
	int count = 0;
	for (; thread != NULL; thread = thread->siblingThread) { count++; }
	return count;
}

static void PlaceKart(struct Driver *driver, struct Instance *inst, struct Thread *thread, int x)
{
	driver->instSelf = inst;
	inst->thread = thread;
	inst->model = &s_model;
	inst->matrix.t[0] = x;
	inst->scale.x = inst->scale.y = inst->scale.z = FP_ONE;
	thread->object = driver;
	thread->inst = inst;
	thread->modelIndex = DYNAMIC_PLAYER;
}

static void Reset(void)
{
	// Stale bytes from earlier objects, as in a race.
	memset(s_smallItems, 0xa5, sizeof(s_smallItems));
	memset(s_mediumItems, 0xa5, sizeof(s_mediumItems));
	sdata->gGT = &s_game;
	gCTRNativeScratchpadBase = s_scratchpad;
	g_config.crateRespawnHalfSeconds = 4;
	g_config.maskDurationMultiplier = 100;
	g_config.bombExplosionRadiusMultiplier = 100;
	s_game.numPlyrCurrGame = 1;
	s_game.elapsedTimeMS = FRAME_MS;
	s_game.level1 = &s_level;
	s_level.ptr_mesh_info = &s_mesh;
	s_headers[0].numAnimations = len(s_anims);
	s_headers[0].ptrAnimations = s_anims;
	s_model.numHeaders = s_objectModel.numHeaders = len(s_headers);
	s_model.headers = s_objectModel.headers = s_headers;
	for (int i = 0; i < (int)len(s_game.modelPtr); i++) { s_game.modelPtr[i] = &s_model; }

	s_game.drivers[0] = &s_driver;
	s_driver.const_SacredFireSpeed = 0x400;
	s_driver.heldItemID = HELD_ITEM_NONE;
	PlaceKart(&s_driver, &s_kart, &s_kartThread, KART_X);
	PlaceKart(&s_victim, &s_victimKart, &s_victimThread, KART_X + 10);
	s_kartThread.siblingThread = &s_victimThread;
	s_game.threadBuckets[PLAYER].thread = &s_kartThread;

	s_object.model = &s_objectModel;
	s_object.instDef = &s_def;
	s_object.scale.x = s_object.scale.y = s_object.scale.z = FP_ONE;
	s_object.matrix.t[0] = KART_X;

	SetPool(POOL_INSTANCE, s_instanceItems, INSTANCE_BYTES);
	SetPool(POOL_THREAD, s_threadItems, sizeof(struct Thread));
	SetPool(POOL_SMALL, s_smallItems, THREAD_SMALL_STACK_SIZE);
	SetPool(POOL_MEDIUM, s_mediumItems, THREAD_MEDIUM_STACK_SIZE);
}

static void RunCrate(const struct PoolState *state, int model, int (*hit)(struct Instance *, struct Thread *, struct ScratchpadStruct *), bool usesRand)
{
	struct ScratchpadStruct sps = {0};
	sps.Input1.modelID = DYNAMIC_PLAYER;
	s_objectModel.id = model;
	srand(7);
	(void)rand();
	const int afterOne = rand();
	srand(7);

	Fill(state);
	const int threads = Free(POOL_THREAD) < Free(POOL_SMALL) ? Free(POOL_THREAD) : Free(POOL_SMALL);
	const bool breaks = threads >= 1;
	const bool visual = threads >= 2 && Free(POOL_INSTANCE) >= 1;
	CTR_TEST_CHECK_EQ(hit(&s_object, &s_kartThread, &sps), breaks, "a hit crate reports its break");
	CTR_TEST_CHECK_EQ(s_object.scale.x, breaks ? 0 : FP_ONE, "a crate with a thread disappears");
	CTR_TEST_CHECK_EQ(s_breaks, breaks, "the break is heard");
	CTR_TEST_CHECK_EQ(CountThreads(s_game.threadBuckets[OTHER].thread), visual, "the break-up shows when there is room");
	if (breaks && usesRand) { CTR_TEST_CHECK_EQ(rand(), afterOne, "random numbers do not depend on the visual"); }
	if (model == PU_RANDOM_CRATE) { CTR_TEST_CHECK(s_roulettes == breaks && s_driver.numTimesHitWeaponBox == breaks, "the weapon is paid out"); }
	if (model == PU_FRUIT_CRATE) { CTR_TEST_CHECK_EQ(s_driver.PickupWumpaHUD.numCollected, breaks ? 7 : 0, "the fruit is paid out"); }
	if (model == STATIC_TIME_CRATE_01) { CTR_TEST_CHECK(s_game.frozenTimeRemaining == (breaks ? 0x3C0 : 0) && s_driver.numTimeCrates == breaks, "the time is paid out"); }
	if (visual)
	{
		const struct Instance *debris = s_game.threadBuckets[OTHER].thread->inst;
		CTR_TEST_CHECK(debris->matrix.t[0] == KART_X && debris->alphaScale == 0x1000 && debris->colorRGBA != 0, "the break-up sits on the crate");
	}
	Release();

	if (!breaks)
	{
		CTR_TEST_CHECK_EQ(hit(&s_object, &s_kartThread, &sps), 1, "the crate breaks once there is room");
	}
	else
	{
		((struct Crate *)s_object.thread->object)->cooldown = 0;
		s_object.scale.x = FP_ONE;
		CTR_TEST_CHECK_EQ(hit(&s_object, &s_kartThread, &sps), 1, "a regrown crate breaks again");
	}
	CTR_TEST_CHECK_EQ(CountThreads(s_game.threadBuckets[OTHER].thread), visual + 1, "the next break-up shows");
	for (int i = 0; i < s_anim.numFrames; i++)
	{
		for (struct Thread *t = s_game.threadBuckets[OTHER].thread; t != NULL; t = t->siblingThread) { t->funcThTick(t); }
	}
	s_object.thread->flags |= THREAD_FLAG_DEAD;
	CheckAllFree("crates return every slot");
}
static void TestWeaponCrate(const struct PoolState *state) { RunCrate(state, PU_RANDOM_CRATE, RB_CrateWeapon_LInC, true); }
static void TestFruitCrate(const struct PoolState *state) { RunCrate(state, PU_FRUIT_CRATE, RB_CrateFruit_LInC, false); }
static void TestTimeCrate(const struct PoolState *state) { RunCrate(state, STATIC_TIME_CRATE_01, RB_CrateTime_LInC, true); }

static void TestBurst(const struct PoolState *state)
{
	struct TrackerWeapon missile = {.driverParent = &s_driver, .instParent = &s_kart, .timeAlive = 9};
	struct Thread weapon = {.object = &missile, .inst = &s_object, .modelIndex = DYNAMIC_ROCKET};
	s_object.thread = &weapon;
	s_objectModel.id = DYNAMIC_ROCKET;
	Fill(state);
	const bool born = Free(POOL_INSTANCE) >= 1 && Free(POOL_THREAD) >= 1 && Free(POOL_SMALL) >= 1;
	const bool rotated = born && Free(POOL_INSTANCE) >= 2;
	const bool shockwave = born && Free(POOL_INSTANCE) >= 3;
	RB_Burst_Init(&s_object);
	CTR_TEST_CHECK(s_hurts == 1 && s_levelSearches == 1, "the blast always does its damage");
	CTR_TEST_CHECK(s_victim.damageColorTimer == 0x1e && s_driver.longestShot == 9, "the hit is recorded");
	struct Thread *thread = s_game.threadBuckets[BURST].thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "the burst shows when there is room");
	if (thread != NULL)
	{
		struct Burst *burst = thread->object;
		CTR_TEST_CHECK(burst->explosion == thread->inst && (burst->rotatedExplosion != NULL) == rotated && (burst->shockwave != NULL) == shockwave, "each layer shows when there is room");
		CTR_TEST_CHECK_EQ(burst->explosion->matrix.t[1], -0x30, "the burst sits under the weapon");
	}
	Release();
	int frames = 0;
	for (; thread != NULL && !(thread->flags & THREAD_FLAG_DEAD) && frames < 100; frames++)
	{
		RB_Burst_ProcessBucket(thread);
		RB_Burst_DrawAll(&s_game);
		thread->funcThTick(thread);
	}
	CTR_TEST_CHECK_EQ(frames, born ? s_anim.numFrames : 0, "the burst lasts one animation");
	CheckAllFree("a burst returns every slot");
	RB_Burst_Init(&s_object);
	CTR_TEST_CHECK(s_hurts == 2 && s_game.threadBuckets[BURST].thread != NULL, "the next burst shows");
}

static void RunMask(const struct PoolState *state, int aku, int song)
{
	s_driver.maskIsAku = aku;
	Fill(state);
	const bool born = Free(POOL_INSTANCE) >= 1 && Free(POOL_THREAD) >= 1 && Free(POOL_SMALL) >= 1;
	const bool beam = born && Free(POOL_INSTANCE) >= 2;
	struct MaskHeadWeapon *mask = VehPickupItem_MaskUseWeapon(&s_driver, true);
	CTR_TEST_CHECK_EQ(mask != NULL, born, "a mask is born when there is room for its head");
	CTR_TEST_CHECK_EQ(s_driver.maskIsAku, -1, "the chosen mask is used up");
	CTR_TEST_CHECK(s_maskSounds == born && (s_game.gameMode1 & (AKU_SONG | UKA_SONG)) == (u32)(born ? song : 0), "only a born mask is heard");
	if (mask != NULL)
	{
		struct Thread *thread = s_kartThread.childThread;
		CTR_TEST_CHECK(thread != NULL && thread->object == mask && (mask->maskBeamInst != NULL) == beam, "the beam shows when there is room");
		CTR_TEST_CHECK(VehPickupItem_MaskUseWeapon(&s_driver, true) == mask, "a second mask renews the first");
		int frames = 0;
		for (; !(thread->flags & THREAD_FLAG_DEAD) && frames < 1000; frames++)
		{
			// Every way the kart can hide, mirror or move its mask.
			s_driver.driverID = frames & 1;
			s_driver.invisibleTimer = frames & 2;
			s_kart.flags = frames & 4 ? REFLECTIVE : 0;
			mask->rot.z = frames & 8 ? MASK_HEAD_ROT_WORLD_SPACE : 0;
			thread->funcThTick(thread);
			if (frames == 0) { CTR_TEST_CHECK(!(thread->inst->flags & HIDE_MODEL) && thread->inst->scale.x == mask->scale, "the head is visible"); }
		}
		CTR_TEST_CHECK_EQ(frames, MASK_HEAD_DURATION_NORMAL / FRAME_MS + 0x200 / FRAME_MS + 1, "the mask lasts as long without a beam");
		s_driver.driverID = 0;
	}
	Release();
	CheckAllFree("a mask returns every slot");
	CTR_TEST_CHECK(VehPickupItem_MaskUseWeapon(&s_driver, true) != NULL, "the next mask is born");
}
static void TestAkuMask(const struct PoolState *state) { RunMask(state, 1, AKU_SONG); }
static void TestUkaMask(const struct PoolState *state) { RunMask(state, 0, UKA_SONG); }

static void RunShield(const struct PoolState *state, int fruit)
{
	s_driver.numWumpas = fruit;
	struct Instance *shield = VehPickupItem_BirthShield(&s_driver);
	CTR_TEST_CHECK(shield != NULL, "the shield is born first");
	if (shield == NULL) { return; }
	struct Thread *thread = shield->thread;
	struct Shield *object = thread->object;
	object->flags = SHIELD_FLAG_SHOOT | (fruit >= DRIVER_WUMPA_JUICED_COUNT ? SHIELD_FLAG_BLUE : 0);
	object->animFrame = 0;
	object->duration = 0x1000;
	object->highlightTimer = 0;
	object->highlightRot = (SVec3){0};
	thread->funcThDestroy = PROC_DestroyInstance;
	s_driver.instBubbleHold = shield;

	Fill(state);
	const bool fired = Free(POOL_INSTANCE) >= 1 && Free(POOL_THREAD) >= 1 && Free(POOL_MEDIUM) >= 1;
	thread->funcThTick(thread);
	CTR_TEST_CHECK(s_driver.instBubbleHold == NULL && (thread->flags & THREAD_FLAG_DEAD) != 0, "a fired shield leaves the kart");
	CTR_TEST_CHECK(s_pops == 1 && s_rumbles == 1, "it pops once");
	CTR_TEST_CHECK(s_driver.numTimesMissileLaunched == fired && s_voices == fired, "only a born projectile counts as a shot");
	struct Thread *shot = s_kartThread.childThread;
	CTR_TEST_CHECK_EQ(shot != thread, fired, "the projectile is born when there is room");
	if (shot != thread)
	{
		const struct TrackerWeapon *weapon = shot->object;
		CTR_TEST_CHECK(weapon->driverParent == &s_driver && weapon->instParent == &s_kart && shot->inst->scale.x == 0x400 && shot->funcThDestroy == PROC_DestroyInstance, "the projectile belongs to the kart");
		shot->flags |= THREAD_FLAG_DEAD;
	}
	Release();
	CheckAllFree("a fired shield returns every slot");
	CTR_TEST_CHECK(VehPickupItem_BirthShield(&s_driver) != NULL, "the next shield is born");
}
static void TestGreenShield(const struct PoolState *state) { RunShield(state, 0); }
static void TestBlueShield(const struct PoolState *state) { RunShield(state, DRIVER_WUMPA_JUICED_COUNT); }

static void TestTurbo(const struct PoolState *state)
{
	Fill(state);
	const bool born = Free(POOL_INSTANCE) >= 1 && Free(POOL_THREAD) >= 1 && Free(POOL_SMALL) >= 1;
	const bool second = born && Free(POOL_INSTANCE) >= 2;
	VehFire_Increment(&s_driver, 500, TURBO_ITEM, 0x80);
	CTR_TEST_CHECK(s_driver.reserves == 500 && s_driver.fireSpeedCap == 0x200 && s_driver.numTurbos == 1, "the boost does not depend on its flames");
	struct Thread *thread = s_game.threadBuckets[TURBO].thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "a flame shows when there is room");
	if (thread != NULL)
	{
		struct Turbo *turbo = thread->object;
		CTR_TEST_CHECK_EQ(turbo->inst != NULL, second, "the second flame shows when there is room");
		for (int frame = 0; frame < 16; frame++)
		{
			s_kart.flags = (frame & 1 ? SPLIT_LINE : 0) | (frame & 2 ? REFLECTIVE : 0);
			VehTurbo_ProcessBucket(thread);
			thread->funcThTick(thread);
		}
		CTR_TEST_CHECK(!(thread->flags & THREAD_FLAG_DEAD) && !(thread->inst->flags & HIDE_MODEL), "the flame stays visible");
		VehFire_Increment(&s_driver, 500, TURBO_ITEM, 0x80);
		CTR_TEST_CHECK(s_driver.numTurbos == 2 && s_game.threadBuckets[TURBO].thread == thread && (thread->inst->flags & HIDE_MODEL) != 0, "a second boost renews the flame");
		// A slow fade without reserves, then the fast one.
		s_driver.reserves = 0;
		thread->funcThTick(thread);
		CTR_TEST_CHECK_EQ(thread->inst->alphaScale, 0x40, "the flame fades slowly");
		turbo->fireDisappearCountdown = 0;
		int frames = 0;
		for (; !(thread->flags & THREAD_FLAG_DEAD) && frames < 100; frames++) { thread->funcThTick(thread); }
		CTR_TEST_CHECK_EQ(frames, 17, "then it goes out");
	}
	Release();
	CheckAllFree("a turbo returns every slot");
	VehFire_Increment(&s_driver, 500, TURBO_ITEM, 0x80);
	thread = s_game.threadBuckets[TURBO].thread;
	CTR_TEST_CHECK(thread != NULL && ((struct Turbo *)thread->object)->inst != NULL, "the next boost has both flames");
}

static void TestSpider(const struct PoolState *state)
{
	strcpy(s_object.name, "spider1");
	Fill(state);
	const bool born = Free(POOL_THREAD) >= 1 && Free(POOL_SMALL) >= 1;
	const bool shadow = born && Free(POOL_INSTANCE) >= 1;
	RB_Spider_LInB(&s_object);
	struct Thread *thread = s_object.thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "a spider needs only its thread");
	if (thread == NULL) { return; }
	const struct Spider *spider = thread->object;
	CTR_TEST_CHECK_EQ(spider->shadowInst != NULL, shadow, "its shadow shows when there is room");
	CTR_TEST_CHECK_EQ(s_object.matrix.t[1], 0x4c0, "it starts at the roof");
	int trips = 0;
	for (int frame = 0, roof = 1; frame < 200; frame++)
	{
		thread->funcThTick(thread);
		trips += spider->isNearRoof != roof;
		roof = spider->isNearRoof;
	}
	CTR_TEST_CHECK(trips >= 4, "it keeps climbing up and down");
}

static void TestSavePoint(const struct PoolState *state)
{
	struct SpawnPosRot place = {.pos = {1, 2, 3}};
	struct SpawnType2 spawn = {.numCoords = 1, .coords.posRot = &place};
	s_level.numSpawnType2_PosRot = 1;
	s_level.ptrSpawnType2_PosRot = &spawn;
	s_object.matrix.t[0] = KART_X + 5000;
	Fill(state);
	const bool born = Free(POOL_THREAD) >= 1 && Free(POOL_SMALL) >= 1;
	const bool scan = born && Free(POOL_INSTANCE) >= 1;
	AH_SaveObj_LInB(&s_object);
	struct Thread *thread = s_object.thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "a save point needs only its thread");
	if (thread != NULL)
	{
		const struct SaveObj *save = thread->object;
		CTR_TEST_CHECK_EQ(save->inst != NULL, scan, "its scan lines show when there is room");
		if (scan) { CTR_TEST_CHECK_EQ(save->inst->matrix.t[2], 3, "the scan lines sit on the screen"); }
		for (int frame = 0; frame < 10; frame++) { thread->funcThTick(thread); }
		thread->flags |= THREAD_FLAG_DEAD;
	}
	Release();
	CheckAllFree("a save point returns every slot");
}

static void TestGarage(const struct PoolState *state)
{
	s_objectModel.id = STATIC_ROOGARAGE;
	s_game.levelID = GEM_STONE_VALLEY + 1;
	Fill(state);
	const bool born = Free(POOL_THREAD) >= 1 && Free(POOL_MEDIUM) >= 1;
	const bool top = born && Free(POOL_INSTANCE) >= 1;
	AH_Garage_LInB(&s_object);
	struct Thread *thread = s_object.thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "a garage needs only its thread");
	if (thread != NULL)
	{
		const struct BossGarageDoor *garage = thread->object;
		CTR_TEST_CHECK_EQ(garage->garageTopInst != NULL, top, "its top shows when there is room");
		CTR_TEST_CHECK(thread->modelIndex == 0 && s_object.vertSplit == AH_GARAGE_DOOR_HEIGHT, "the locked garage is set up");
		if (top) { CTR_TEST_CHECK_EQ(garage->garageTopInst->matrix.t[1], AH_GARAGE_DOOR_HEIGHT, "the top sits above the door"); }
		thread->flags |= THREAD_FLAG_DEAD;
	}
	Release();
	CheckAllFree("a garage returns every slot");
}

static void RunDoor(const struct PoolState *state, bool hosted, bool openAtBirth)
{
	strcpy(s_object.name, "door#1");
	s_game.levelID = GEM_STONE_VALLEY;
	s_hosted = hosted;
	// The kart waits in the middle of the opening.
	s_object.matrix.t[0] = KART_X - AH_DOOR_PAIR_OFFSET / 2;
	s_doorOpen = openAtBirth;
	Fill(state);
	const bool born = Free(POOL_THREAD) >= 1 && Free(POOL_MEDIUM) >= 1;
	const bool pair = born && Free(POOL_INSTANCE) >= 1;
	AH_Door_LInB(&s_object);
	struct Thread *thread = s_object.thread;
	CTR_TEST_CHECK_EQ(thread != NULL, born, "a door needs only its thread");
	if (thread != NULL)
	{
		const struct WoodDoor *door = thread->object;
		CTR_TEST_CHECK_EQ(door->otherDoor != NULL, pair, "the other half shows when there is room");
		if (pair) { CTR_TEST_CHECK_EQ(door->otherDoor->matrix.t[0], KART_X + AH_DOOR_PAIR_OFFSET / 2, "the other half stands beside the first"); }
		CTR_TEST_CHECK_EQ(door->doorRot.y, openAtBirth ? AH_DOOR_OPEN_ROTATION : 0, "a visited door starts open");
		if (hosted) { s_doorOpen = true; }
		int frames = 0;
		do { thread->funcThTick(thread); } while (++frames < 1000 && !s_doorOpen);
		CTR_TEST_CHECK_EQ(door->doorRot.y, AH_DOOR_OPEN_ROTATION, "the door ends open");
		CTR_TEST_CHECK_EQ(s_openedDoors, !hosted && !openAtBirth, "a door opened by the player is saved once");
		CTR_TEST_CHECK_EQ(s_cameraMoves, s_openedDoors, "the camera shows it");
		thread->funcThTick(thread);
		CTR_TEST_CHECK((GAME_DOOR_ACCESS_FLAGS & AH_DOOR_ACCESS_FLAG) != 0, "the kart can drive through");
		thread->flags |= THREAD_FLAG_DEAD;
	}
	Release();
	CheckAllFree("a door returns every slot");
}
static void TestLockedDoor(const struct PoolState *state) { RunDoor(state, false, false); }
static void TestOpenDoor(const struct PoolState *state) { RunDoor(state, false, true); }
static void TestHostedDoor(const struct PoolState *state) { RunDoor(state, true, false); }

// The beach has no second model for one door, whatever the pools hold.
static void TestDoorWithoutModel(const struct PoolState *state)
{
	strcpy(s_object.name, "door#5");
	s_game.levelID = N_SANITY_BEACH;
	s_game.modelPtr[STATIC_DOOR2] = NULL;
	s_doorOpen = true;
	Fill(state);
	AH_Door_LInB(&s_object);
	if (s_object.thread != NULL)
	{
		const struct WoodDoor *door = s_object.thread->object;
		CTR_TEST_CHECK_EQ(door->doorID, AH_DOOR_BEACH_TO_GEMSTONE_VALLEY, "the beach door is the one without a model");
		CTR_TEST_CHECK(door->otherDoor == NULL && door->doorRot.y == AH_DOOR_OPEN_ROTATION, "one half opens alone");
		s_object.thread->flags |= THREAD_FLAG_DEAD;
	}
	Release();
	CheckAllFree("the single door returns every slot");
}

int main(void)
{
	static const struct { const char *name; void (*run)(const struct PoolState *state); } cases[] = {
		{"weapon crate", TestWeaponCrate}, {"fruit crate", TestFruitCrate}, {"time crate", TestTimeCrate},
		{"burst", TestBurst}, {"Aku mask", TestAkuMask}, {"Uka mask", TestUkaMask}, {"green shield shot", TestGreenShield}, {"blue shield shot", TestBlueShield},
		{"turbo", TestTurbo}, {"spider", TestSpider}, {"save point", TestSavePoint}, {"garage", TestGarage},
		{"locked door", TestLockedDoor}, {"open door", TestOpenDoor}, {"hosted door", TestHostedDoor}, {"door without a model", TestDoorWithoutModel},
	};
	// One process per case, so a null write names its case and the rest still run.
	for (int c = 0; c < (int)len(cases); c++)
	{
		for (int s = 0; s < (int)len(s_states); s++)
		{
			fflush(stdout);
			const pid_t child = fork();
			if (child < 0) { CtrTest_Bail("fork failed"); }
			if (child == 0)
			{
				ctrTestFailures = 0;
				Reset();
				cases[c].run(&s_states[s]);
				fflush(stdout);
				_exit(ctrTestFailures != 0);
			}
			int status = 0;
			if (waitpid(child, &status, 0) != child) { CtrTest_Bail("waitpid failed"); }
			if (WIFSIGNALED(status)) { printf("  %s, %s: signal %d\n", cases[c].name, s_states[s].name, WTERMSIG(status)); }
			else { printf("  %s, %s: %s\n", cases[c].name, s_states[s].name, WEXITSTATUS(status) ? "failed" : "ok"); }
			CTR_TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0, "case passes without a crash");
		}
	}
	return CtrTest_Summary();
}
