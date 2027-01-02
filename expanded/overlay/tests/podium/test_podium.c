// Who stands on the podium. The finishing order, both loading stages, the scene and
// its threads are the real ones. Only the disc and the world around them are doubled.
#include <shared/ctr_test.h>
#include <common.h>

struct sData sdata_static;
struct Data data;
struct rData rdata;
NativeConfig g_config;
u8 *gCTRNativeScratchpadBase;

// The game build sees these from the files included before the loader.
void RenderHistory_Forget(const struct Instance *inst);
void LOAD_ResetModels(void);
void LOAD_BorrowArenaIcons(struct GameTracker *gGT, struct BigHeader *bigfile);
void LOAD_PrepareBorrowedModels(struct BigHeader *bigfile);
void LOAD_StoreHubModels(struct GameTracker *gGT, struct Level *level);

#include <game/LIST.c>
#include <game/JitPool.c>
#include <game/PROC.c>
#include <game/INSTANCE.c>
#include <game/Podium.c>
#include <game/LOAD/LOAD_Callbacks.c>
#include <game/LOAD/LOAD_Audio.c>
#include <game/LOAD/LOAD_TenStages.c>
#include <game/233/R233.c>
#include <game/233/D233.c>
#include <game/233/CS_Instance.c>
#include <game/233/CS_ScriptCmd.c>
#include <game/233/CS_Thread.c>
#include <game/233/CS_Podium.c>

enum { POOL_ITEMS = 16, PLAYERS = 2, INSTANCE_BYTES = sizeof(struct Instance) + PLAYERS * sizeof(struct InstDrawPerPlayer), RACERS = 16, VARIANTS = 2 };
enum { FILE_FIRST = BI_DANCEMODELWIN, FILE_COUNT = BI_PODIUM + VARIANTS - BI_DANCEMODELWIN };

// A model file as the disc stores it: the pointer map offset, then the model.
struct ModelFile
{
	u32 mapOffset;
	struct Model model;
};

static struct GameTracker s_game;
static struct Level s_level;
static struct SpawnType2 s_spawns[2];
static struct SpawnPosRot s_podiumSpot;
static struct Driver s_drivers[4];
static struct Instance s_kart;
static struct Thread s_kartThread;
static struct Model s_animatedModel;
static struct ModelHeader s_header;
static struct ModelFile s_files[FILE_COUNT];
static struct ModelFile s_customFile;
static struct Thread s_threads[POOL_ITEMS];
static _Alignas(8) u8 s_instances[POOL_ITEMS][INSTANCE_BYTES];
static _Alignas(8) u8 s_mediumStacks[POOL_ITEMS][THREAD_MEDIUM_STACK_SIZE];
static _Alignas(8) u8 s_smallStacks[POOL_ITEMS][THREAD_SMALL_STACK_SIZE];
static struct AdventureAward s_award;
static struct UiElement2D s_hud[64];
static s16 s_vector[4];
static int s_requests[16], s_requestCount, s_emptyRequests, s_music;
static bool s_customLoads;
static struct ModelFile s_winFiles[2];
static struct ModelHeader s_winHeader;
static struct ModelAnim s_winAnimation, *s_winAnimations[] = {&s_winAnimation};
// How many of Oxide's winning dances load from the assets, and how often one was asked for.
static int s_winLoads, s_winRequests;

// The retail NTSC-U disc: every dance exists in both variants, except Oxide's winning one.
static bool DiscHas(int file)
{
	return file < BI_DANCEMODELWIN + NITROS_OXIDE * VARIANTS || file >= BI_DANCEMODELLOSE;
}

void LOAD_AppendQueue(struct BigHeader *bigfile, int type, int file, void *destination, void (*callback)(struct LoadQueueSlot *))
{
	(void)bigfile;
	if (type != LT_GETADDR) { return; }
	CTR_TEST_CHECK(file >= FILE_FIRST && file < FILE_FIRST + FILE_COUNT, "the podium only asks for podium files");
	s_requests[s_requestCount++] = file;
	s_emptyRequests += !DiscHas(file);
	struct ModelFile *loaded = DiscHas(file) ? &s_files[file - FILE_FIRST] : NULL;
	if (callback == LOAD_QUEUE_CALLBACK_SET_POINTER) { *(void **)destination = loaded; }
	else
	{
		// The stand is a relocated file, so its model has no header left.
		struct LoadQueueSlot slot = {.ptrDestination = loaded ? &loaded->model : NULL};
		callback(&slot);
	}
}
struct Model *LOAD_ReadCustomPodiumModel(const char *path, bool racer)
{
	(void)racer;
	if (path == NULL || !s_customLoads) { return NULL; }
	s_customFile.model = (struct Model){.id = -1, .numHeaders = 1, .headers = &s_header};
	return &s_customFile.model;
}
struct Model *LOAD_ReadOxideWinDance(void)
{
	const int file = s_winRequests++;
	if (file >= s_winLoads) { return NULL; }
	s_winFiles[file].model = (struct Model){.id = STATIC_OXIDEDANCE, .numHeaders = 1, .headers = &s_winHeader};
	return &s_winFiles[file].model;
}
const struct UiElement2D *UI_HudLayout_GetShared(void) { return s_hud; }
int LOAD_GetAdvPackIndex(void) { return s_game.levelID == GEM_STONE_VALLEY || s_game.levelID == GLACIER_PARK ? 2 : 1; }

// The identity transform keeps the positions the scene asks for.
void MTC2(u32 value, s32 reg)
{
	if (reg == 0) { s_vector[0] = (s16)value; s_vector[1] = (s16)(value >> 16); }
	if (reg == 1) { s_vector[2] = (s16)value; }
}
s32 MFC2_S(s32 reg) { return reg >= 25 && reg <= 27 ? s_vector[reg - 25] : 0; }
void CTC2(u32 value, s32 reg) { (void)value; (void)reg; }
s32 doCOP2(s32 op) { (void)op; return 0; }
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) { (void)key; (void)rotation; (void)translation; (void)bank; }
void ConvertRotToMatrix(MATRIX *matrix, const SVec3 *rot) { (void)matrix; (void)rot; }
int MixRNG_Scramble(void) { return 0; }
int CDSYS_XAPlay(int type, int id) { (void)type; s_music = id; return 0; }
s32 howl_VolumeGet(s32 type) { return 100 + type; }
void VehPhysProc_FreezeEndEvent_Init(struct Thread *thread, struct Driver *driver) { (void)thread; (void)driver; }
void CS_Camera_ThTick_Podium(struct Thread *thread) { (void)thread; }
b32 MainGameEnd_PodiumSharesWin(struct GameTracker *gGT) { return gGT->numPlyrCurrGame == 2; }
const struct AdventureAward *AdventureSession_Award(void) { return &s_award; }
int AdventureSession_PodiumReward(void) { return NOFUNC; }
int AdventureSession_PrizeModel(int reward) { (void)reward; return NOFUNC; }
bool Chaos_ShouldFreezeThread(const struct Thread *thread) { (void)thread; return false; }
void Chaos_ClearThreadOwner(struct Thread *thread) { (void)thread; }
void RenderHistory_Forget(const struct Instance *inst) { (void)inst; }
void DrawTires_SetStandIns(struct Thread *threads) { (void)threads; }
void CAM_ResetDemoCamera(void) {}
u32 Music_AsyncParseBanks(void) { return 1; }
void Cutscene_VolumeRestore(void) {}
void LibraryOfModels_Clear(struct GameTracker *gGT) { (void)gGT; }
void Music_Stop(void) {}
void CseqMusic_StopAll(void) {}
void LOAD_GlobalModelPtrs_MPK(void) {}
void DecalGlobal_Clear(struct GameTracker *gGT) { (void)gGT; }
void Music_LoadBanks(void) {}
void MEMPACK_ClearHighMem(void) {}
void MEMPACK_SwapPacks(int index) { (void)index; }
const char *NativeTrackPreview_CaptureDirectory(void) { return NULL; }
void DebugFont_Init(struct GameTracker *gGT) { (void)gGT; }
void UI_CustomMap_Load(int level) { (void)level; }
void LibraryOfModels_Store(struct GameTracker *gGT, u32 count, struct Model **models) { (void)gGT; (void)count; (void)models; }
void DecalGlobal_Store(struct GameTracker *gGT, struct LevTexLookup *lookup) { (void)gGT; (void)lookup; }
struct IconGroup *DecalGlobal_FindInLEV(struct Level *level, const char *name) { (void)level; (void)name; return NULL; }
void LOAD_PrepareBorrowedModels(struct BigHeader *bigfile) { (void)bigfile; }
void LOAD_StoreHubModels(struct GameTracker *gGT, struct Level *level) { (void)gGT; (void)level; }
bool Music_IsPlaying(void) { return true; }
void Audio_SetState_Safe(int state) { (void)state; }

static void SetPool(struct JitPool *pool, void *items, int size)
{
	pool->maxItems = POOL_ITEMS;
	pool->itemSize = size;
	pool->ptrPoolData = items;
	JitPool_Clear(pool);
}

static void Reset(void)
{
	memset(&s_game, 0, sizeof(s_game));
	memset(&sdata_static, 0, sizeof(sdata_static));
	memset(&data.podiumModel_firstPlace, 0, LOAD_PODIUM_MODEL_SLOT_COUNT * sizeof(struct Model *));
	memset(s_drivers, 0, sizeof(s_drivers));
	s_requestCount = s_emptyRequests = 0;
	s_winLoads = s_winRequests = 0;
	s_music = -1;
	s_customLoads = true;
	sdata->gGT = &s_game;
	sdata->ptrLevelFile = &s_level;
	s_spawns[1].coords.posRot = &s_podiumSpot;
	s_level.ptrSpawnType2_PosRot = s_spawns;
	s_header.numAnimations = 1;
	for (int i = 0; i < FILE_COUNT; i++)
	{
		int id = STATIC_PODIUM;
		int file = FILE_FIRST + i;
		if (file < BI_DANCETAWNAGIRL) { id = STATIC_CRASHDANCE + i / VARIANTS % RACERS; }
		else if (file < BI_UKAHEAD) { id = STATIC_TAWNA1 + (file - BI_DANCETAWNAGIRL) / VARIANTS; }
		else if (file >= BI_DINGOFIRE && file < BI_PODIUM) { id = STATIC_DINGOFIRE; }
		s_files[i].model = (struct Model){.id = (s16)id, .numHeaders = 1, .headers = &s_header};
	}
	// The empty prize keeps an instance of its own.
	s_animatedModel = (struct Model){.id = STATIC_BIG1, .numHeaders = 1, .headers = &s_header};
	s_game.modelPtr[STATIC_BIG1] = &s_animatedModel;
	SetPool(&s_game.JitPools.instance, s_instances, INSTANCE_BYTES);
	SetPool(&s_game.JitPools.thread, s_threads, sizeof(struct Thread));
	SetPool(&s_game.JitPools.mediumStack, s_mediumStacks, THREAD_MEDIUM_STACK_SIZE);
	SetPool(&s_game.JitPools.smallStack, s_smallStacks, THREAD_SMALL_STACK_SIZE);
}

// Finishes a race in this order, loads the hub and opens its podium.
static void Podium(int first, int second, int third, int players, int hub)
{
	const int order[] = {first, second, third};
	s_game.numPlyrCurrGame = (u8)players;
	s_game.gameMode1 = ADVENTURE_MODE;
	for (int i = 0; i < (int)len(order); i++)
	{
		if (order[i] < 0) { continue; }
		data.characterIDs[i] = (s16)order[i];
		s_drivers[i].driverID = (u8)i;
		s_drivers[i].driverRank = (s16)i;
		s_game.drivers[i] = &s_drivers[i];
	}
	Podium_InitModels(&s_game);
	memset(s_game.drivers, 0, sizeof(s_game.drivers));

	s_game.gameMode1 |= ADVENTURE_ARENA;
	s_game.levelID = hub;
	s_kart.thread = &s_kartThread;
	s_drivers[0].instSelf = &s_kart;
	s_game.drivers[0] = &s_drivers[0];
	LOAD_TenStages(&s_game, 5, NULL);
	LOAD_TenStages(&s_game, 7, NULL);
	LOAD_TenStages(&s_game, 8, NULL);
	if (s_game.podiumRewardID != NOFUNC) { CS_Podium_FullScene_Init(); }
}

static struct Thread *Racer(int rank)
{
	static const s16 positions[] = {PODIUM_FIRST_POS_X, PODIUM_SECOND_POS_X, PODIUM_THIRD_POS_X};
	for (struct Thread *t = s_game.threadBuckets[OTHER].thread; t != NULL; t = t->siblingThread)
	{
		u32 dance = (u32)(t->modelIndex - STATIC_CRASHDANCE);
		const bool custom = t->inst->model == &s_customFile.model;
		if ((dance < RACERS || custom) && t->inst->matrix.t[0] == positions[rank]) { return t; }
	}
	return NULL;
}

static bool Requested(int file)
{
	for (int i = 0; i < s_requestCount; i++)
	{
		if (s_requests[i] == file) { return true; }
	}
	return false;
}

static void CheckRacer(int rank, int racer, bool wins, const char *who)
{
	char what[128];
	int variant = LOAD_GetAdvPackIndex() - 1;
	int file = (wins ? BI_DANCEMODELWIN : BI_DANCEMODELLOSE) + racer * VARIANTS + variant;
	struct Thread *t = Racer(rank);
	snprintf(what, sizeof(what), "%s %d on step %d is visible", who, racer, rank + 1);
	CTR_TEST_CHECK(t != NULL && (t->inst->flags & HIDE_MODEL) == 0, what);
	snprintf(what, sizeof(what), "%s %d on step %d loads its %s dance", who, racer, rank + 1, wins ? "winning" : "other");
	CTR_TEST_CHECK(Requested(file), what);
	if (t == NULL) { return; }
	snprintf(what, sizeof(what), "%s %d on step %d shows that file and its script", who, racer, rank + 1);
	const struct CutsceneObj *cs = t->object;
	char *script = (wins ? D233.danceFirstScripts : D233.danceOtherScripts)[racer];
	CTR_TEST_CHECK(t->inst->model == &s_files[file - FILE_FIRST].model && cs->currOpcode[0] == script, what);
}

static void TestEveryRacer(void)
{
	CTR_TEST_SECTION("every racer shows on every step in both hub variants");
	for (int racer = 0; racer < RACERS; racer++)
	{
		for (int hub = GEM_STONE_VALLEY; hub <= N_SANITY_BEACH; hub++)
		{
			for (int rank = 0; rank < PODIUM_RANK_COUNT; rank++)
			{
				int order[] = {CRASH_BANDICOOT, TINY_TIGER, PAPU_PAPU};
				order[rank] = racer;
				Reset();
				s_game.podiumRewardID = STATIC_TROPHY;
				s_game.modelPtr[STATIC_TROPHY] = &s_animatedModel;
				Podium(order[0], order[1], order[2], 1, hub);
				CTR_TEST_CHECK_EQ(s_emptyRequests, 0, "no step asks for a file the disc leaves empty");
				for (int i = 0; i < PODIUM_RANK_COUNT; i++) { CheckRacer(i, order[i], i == 0 && order[i] != NITROS_OXIDE, "racer"); }
			}
		}
	}
}

static void TestOxideEnding(void)
{
	CTR_TEST_SECTION("the podium before Oxide's ending");
	// Oxide can also win against a shuffled opponent. Without his own file he only showed
	// against himself, through the model loaded for the boss.
	const int pairs[][2] = {{NITROS_OXIDE, NITROS_OXIDE}, {NITROS_OXIDE, TINY_TIGER}, {CRASH_BANDICOOT, NITROS_OXIDE}};
	for (int i = 0; i < (int)len(pairs); i++)
	{
		const int winner = pairs[i][0], boss = pairs[i][1];
		Reset();
		s_game.podiumRewardID = STATIC_BIG1;
		Podium(winner, boss, -1, 1, GEM_STONE_VALLEY);
		CheckRacer(PODIUM_RANK_FIRST, winner, winner != NITROS_OXIDE, "the winner");
		CheckRacer(PODIUM_RANK_SECOND, boss, false, "the boss");
		CTR_TEST_CHECK(Racer(PODIUM_RANK_THIRD) == NULL && s_requestCount == 4, "an empty step stays empty and loads nothing");
		CTR_TEST_CHECK(s_game.podiumRewardID == STATIC_BIG1, "the empty reward still leads to the ending");
		CTR_TEST_CHECK_EQ(s_music, winner == NITROS_OXIDE ? PODIUM_MUSIC_TINY : PODIUM_MUSIC_CRASH, "the winner's music is unchanged");
	}

	Reset();
	s_game.podiumRewardID = NOFUNC;
	Podium(NITROS_OXIDE, CRASH_BANDICOOT, TINY_TIGER, 1, GEM_STONE_VALLEY);
	CTR_TEST_CHECK(s_requestCount == 0 && s_game.threadBuckets[OTHER].thread == NULL, "a return without a reward loads no podium");
}

static void TestSharedWin(void)
{
	CTR_TEST_SECTION("a shared win");
	Reset();
	s_game.podiumRewardID = STATIC_BIG1;
	Podium(COCO_BANDICOOT, NITROS_OXIDE, TINY_TIGER, 2, N_SANITY_BEACH);
	CTR_TEST_CHECK_EQ(s_emptyRequests, 0, "Oxide's partner step asks for no empty file");
	CheckRacer(PODIUM_RANK_FIRST, COCO_BANDICOOT, true, "the winner");
	CheckRacer(PODIUM_RANK_SECOND, NITROS_OXIDE, false, "the partner");
	Reset();
	s_game.podiumRewardID = STATIC_BIG1;
	Podium(COCO_BANDICOOT, TINY_TIGER, NITROS_OXIDE, 2, N_SANITY_BEACH);
	CheckRacer(PODIUM_RANK_SECOND, TINY_TIGER, true, "the partner");
}

static void TestCustomOxide(void)
{
	CTR_TEST_SECTION("a custom character on Oxide's slot");
	for (int loads = 0; loads < 2; loads++)
	{
		Reset();
		s_customLoads = loads;
		data.characterIDs[0] = NITROS_OXIDE;
		struct CustomCharacterSelection *selection = &sdata->customCharacters[0];
		strcpy(selection->identity, "fixture");
		selection->baseID = NITROS_OXIDE;
		strcpy(selection->modelPaths[NATIVE_CHARACTER_MODEL_PODIUM_WIN], "win.ctr");
		s_game.podiumRewardID = STATIC_BIG1;
		Podium(NITROS_OXIDE, CRASH_BANDICOOT, TINY_TIGER, 1, N_SANITY_BEACH);
		struct Thread *t = Racer(PODIUM_RANK_FIRST);
		CTR_TEST_CHECK(t != NULL, "it is visible");
		if (t == NULL) { continue; }
		const struct CutsceneObj *cs = t->object;
		struct Model *other = &s_files[BI_DANCEMODELLOSE + NITROS_OXIDE * VARIANTS - FILE_FIRST].model;
		CTR_TEST_CHECK(t->inst->model == (loads ? &s_customFile.model : other), "its own pose is shown, or the retail dance when that cannot load");
		CTR_TEST_CHECK(cs->currOpcode[0] == (loads ? CS_SCRIPT(script_default) : D233.danceOtherScripts[NITROS_OXIDE]),
		               "its own still pose needs no dance script, and the retail dance has its own");
	}
}

// An Oxide who celebrates with the file from the assets.
static void CheckOxideWins(int rank, int file)
{
	char what[128];
	struct Thread *t = Racer(rank);
	snprintf(what, sizeof(what), "Oxide on step %d is visible", rank + 1);
	CTR_TEST_CHECK(t != NULL && (t->inst->flags & HIDE_MODEL) == 0, what);
	if (t == NULL) { return; }
	const struct CutsceneObj *cs = t->object;
	snprintf(what, sizeof(what), "Oxide on step %d shows his own winning dance and its script", rank + 1);
	CTR_TEST_CHECK(t->inst->model == &s_winFiles[file].model && cs->currOpcode[0] == D233.danceFirstScripts[NITROS_OXIDE], what);
}

static void OxidePodium(int loads, int first, int second, int third, int players, int hub)
{
	Reset();
	s_winLoads = loads;
	s_game.podiumRewardID = STATIC_BIG1;
	Podium(first, second, third, players, hub);
	CTR_TEST_CHECK_EQ(s_emptyRequests, 0, "nobody asks for the file the disc leaves empty");
}

static void TestOxideWinDance(void)
{
	enum { DANCE_FRAMES = 258, REPEATS = 12, FRAME_TIME = 32 };
	CTR_TEST_SECTION("Oxide's winning dance from the assets");
	s_winHeader = (struct ModelHeader){.numAnimations = 1, .ptrAnimations = s_winAnimations};
	s_winAnimation.numFrames = DANCE_FRAMES;
	const int otherFile = BI_DANCEMODELLOSE + NITROS_OXIDE * VARIANTS;
	for (int hub = GEM_STONE_VALLEY; hub <= N_SANITY_BEACH; hub++)
	{
		OxidePodium(2, NITROS_OXIDE, TINY_TIGER, PAPU_PAPU, 1, hub);
		CheckOxideWins(PODIUM_RANK_FIRST, 0);
		CheckRacer(PODIUM_RANK_SECOND, TINY_TIGER, false, "the second");
		CTR_TEST_CHECK(s_winRequests == 1 && !Requested(otherFile) && !Requested(otherFile + 1), "his other dance is not read as well");

		OxidePodium(2, NITROS_OXIDE, NITROS_OXIDE, NITROS_OXIDE, 1, hub);
		CheckOxideWins(PODIUM_RANK_FIRST, 0);
		CheckRacer(PODIUM_RANK_SECOND, NITROS_OXIDE, false, "a losing");
		CheckRacer(PODIUM_RANK_THIRD, NITROS_OXIDE, false, "a losing");
		CTR_TEST_CHECK_EQ(s_winRequests, 1, "only the winner asks for the winning dance");

		OxidePodium(2, TINY_TIGER, NITROS_OXIDE, NITROS_OXIDE, 1, hub);
		CheckRacer(PODIUM_RANK_SECOND, NITROS_OXIDE, false, "a losing");
		CTR_TEST_CHECK_EQ(s_winRequests, 0, "a loss never asks for it");

		OxidePodium(2, COCO_BANDICOOT, NITROS_OXIDE, NITROS_OXIDE, 2, hub);
		CheckRacer(PODIUM_RANK_FIRST, COCO_BANDICOOT, true, "the winner");
		CheckOxideWins(PODIUM_RANK_SECOND, 0);
		CheckRacer(PODIUM_RANK_THIRD, NITROS_OXIDE, false, "a losing");

		OxidePodium(2, NITROS_OXIDE, NITROS_OXIDE, TINY_TIGER, 2, hub);
		CheckOxideWins(PODIUM_RANK_FIRST, 0);
		CheckOxideWins(PODIUM_RANK_SECOND, 1);

		// Each step follows its own model, script and file.
		OxidePodium(1, NITROS_OXIDE, NITROS_OXIDE, TINY_TIGER, 2, hub);
		CheckOxideWins(PODIUM_RANK_FIRST, 0);
		CheckRacer(PODIUM_RANK_SECOND, NITROS_OXIDE, false, "the partner without a file");
		OxidePodium(0, NITROS_OXIDE, NITROS_OXIDE, TINY_TIGER, 2, hub);
		CheckRacer(PODIUM_RANK_FIRST, NITROS_OXIDE, false, "the winner without a file");
		CheckRacer(PODIUM_RANK_SECOND, NITROS_OXIDE, false, "the partner without a file");
	}

	OxidePodium(1, NITROS_OXIDE, CRASH_BANDICOOT, TINY_TIGER, 1, GEM_STONE_VALLEY);
	struct Thread *t = Racer(PODIUM_RANK_FIRST);
	bool whole = t != NULL;
	s_game.elapsedTimeMS = FRAME_TIME;
	for (int tick = 1; whole && tick < DANCE_FRAMES * REPEATS; tick++)
	{
		CS_Thread_UseOpcode(t->inst, t->object);
		whole = t->inst->animIndex == 0 && t->inst->animFrame == tick % DANCE_FRAMES;
	}
	CTR_TEST_CHECK(whole, "the script plays every frame of the dance and starts over");
}

static void TestCustomOxideKeepsHisPose(void)
{
	CTR_TEST_SECTION("a custom character on Oxide's slot ignores the assets");
	for (int loads = 0; loads < 2; loads++)
	{
		Reset();
		s_customLoads = loads;
		s_winLoads = 2;
		data.characterIDs[0] = NITROS_OXIDE;
		strcpy(sdata->customCharacters[0].identity, "fixture");
		sdata->customCharacters[0].baseID = NITROS_OXIDE;
		strcpy(sdata->customCharacters[0].modelPaths[NATIVE_CHARACTER_MODEL_PODIUM_WIN], "win.ctr");
		s_game.podiumRewardID = STATIC_BIG1;
		Podium(NITROS_OXIDE, CRASH_BANDICOOT, TINY_TIGER, 1, N_SANITY_BEACH);
		struct Thread *t = Racer(PODIUM_RANK_FIRST);
		struct Model *other = &s_files[BI_DANCEMODELLOSE + NITROS_OXIDE * VARIANTS - FILE_FIRST].model;
		CTR_TEST_CHECK(t != NULL && s_winRequests == 0 && t->inst->model == (loads ? &s_customFile.model : other), "its podium is unchanged");
	}
}

int main(void)
{
	TestEveryRacer();
	TestOxideEnding();
	TestSharedWin();
	TestCustomOxide();
	TestOxideWinDance();
	TestCustomOxideKeepsHisPose();
	return CtrTest_Summary();
}
