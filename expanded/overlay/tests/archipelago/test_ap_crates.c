// The numbered time crates: the native rules on this engine's level list and
// collision, the painted faces in the VRAM extension, and, with the disc, the
// models themselves. Usage: test_ap_crates [BIGFILE.BIG]
#define _GNU_SOURCE
#include <shared/ctr_test.h>
#include <common.h>
#include <unistd.h>
#include <ap_relic_runtime.h>
#include <platform/native_renderer_types.h>
#include <platform/graphics/native_vram_extension.h>
#include <ap_relic_host.h>
#include <game/231/RB_Crate.c>
#include <game/231/RB_CrateCollision.c>
#include <game/LOAD/LOAD_File.c>
#include <game/LOAD/LOAD_BorrowedModels.c>
#include <game/LOAD/LOAD_NumberedCrates.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Level level;
static struct Driver racer;
static struct Instance kart, placed[3];
static struct InstDef defs[3];
static struct Model trackModels[3];
static struct Thread kartThread, threads[8];
static struct Crate crates[8];
static int threadCount, voices, pagesUploaded;
static bool numbered = true, live = true, reports;
static u16 vramExtension[512][1024];
static FILE *disc;

bool ArchipelagoSession_NumbersCrates(void) { return numbered; }
const AP_RelicRaceContext *AP_RelicHostRace(const struct GameTracker *g)
{
	static const ctr_content_pad pad = {.retail_id = 6};
	static AP_RelicRaceContext race = {.trackID = "retail/6", .seedEpoch = 5, .laps = 3, .racer = 7, .targets = {90000, 80000, 70000}};
	race.pad = reports ? &pad : NULL;
	CTR_TEST_CHECK(g == &game, "the race belongs to the tracker");
	return live ? &race : NULL;
}
uint64_t ap_content_plan_epoch(void) { return 5; }
static bool added;
static int addedTouches;
int AP_TrackFillRaceActive(const struct GameTracker *g) { (void)g; return added; }
int AP_RelicArtIsFill(const struct Instance *inst) { return added && inst != &kart; }
void AP_TrackFillCollide(struct GameTracker *g) { (void)g; addedTouches++; }
static enum APFill fill;
enum APFill ArchipelagoSession_Fill(int levelID) { (void)levelID; return fill; }
bool apShareRelics;
static char report[8192];
static int reportCount;
void AP_ContributeRelic(const char *text, size_t size) { reportCount++; memcpy(report, text, size); report[size] = 0; }
int AP_RelicHostRank(int chain) { return chain ? chain : 2; }
int AP_TrapWeakenedActive(struct Driver *driver) { (void)driver; return 0; }
int ctr_cfg_active(void) { return 1; }
const ctr_content_package *ap_content_plan_package(int index) { (void)index; return NULL; }
void AP_LogLine(const char *msg) { (void)msg; }
void Platform_LogWarn(const char *format, ...) { (void)format; }

int LoadImage(RECT16 *rect, void *pixels)
{
	CTR_TEST_CHECK(rect->y >= NATIVE_VRAM_EXTENSION_BANK_Y, "the crates never overwrite PS1 textures");
	for (int y = 0; y < rect->h; y++)
	{
		memcpy(&vramExtension[rect->y - NATIVE_VRAM_EXTENSION_BANK_Y + y][rect->x], (u16 *)pixels + y * rect->w, rect->w * sizeof(u16));
	}
	pagesUploaded++;
	return 0;
}
static u8 arena[64 * 1024];
static int arenaUsed;
void *Platform_ModelArenaAlloc(int size)
{
	void *result = &arena[arenaUsed];
	arenaUsed += (size + 15) & ~15;
	CTR_TEST_CHECK(arenaUsed <= (int)sizeof(arena), "three crates fit a small part of the model arena");
	return result;
}
void LOAD_RunPtrMap(char *body, int *slots, int count)
{
	for (int i = 0; i < count; ++i) { *(u32 *)(body + slots[i]) += (u32)(uintptr_t)body; }
}
int LOAD_GetBigfileIndex(u32 levelID, int lod, int file)
{
	CTR_TEST_CHECK_EQ(levelID, DINGO_CANYON, "donor track");
	return (lod == LOAD_LEVEL_LOD_RELIC ? 6 : 0) + file;
}
// A destination is always given, so the level memory stays out of it.
void *MEMPACK_AllocMem(int size, const char *name) { (void)size; (void)name; abort(); }
void *MEMPACK_ReallocMem(int size) { (void)size; abort(); }
static long discAt;
void CDSYS_SetMode_StreamData(void) {}
CdlLOC *CdIntToPos(int position, CdlLOC *at) { discAt = position; return at; }
int CdControl(u8 command, u8 *at, u8 *result) { (void)command; (void)at; (void)result; return 1; }
CdlCB CdReadCallback(CdlCB callback) { (void)callback; return NULL; }
int CdReadSync(int mode, u8 *result) { (void)mode; (void)result; return 0; }
int CdRead(int sectors, u32 *to, int mode)
{
	(void)mode;
	return !fseek(disc, discAt * LOAD_CD_DATA_SECTOR_SIZE, SEEK_SET) && fread(to, LOAD_CD_DATA_SECTOR_SIZE, sectors, disc) == (size_t)sectors;
}

void PlaySound3D(u32 id, struct Instance *inst) { (void)id; (void)inst; }
void Voiceline_RequestPlayOwned(u32 id, u32 who, u32 arg, const struct Driver *owner) { (void)id; (void)who; (void)arg; (void)owner; voices++; }
struct Thread *PROC_BirthWithObject(u32 flags, void *tick, const char *name, struct Thread *parent)
{
	(void)flags; (void)name; (void)parent;
	struct Thread *t = &threads[threadCount];
	*t = (struct Thread){.funcThTick = tick, .object = &crates[threadCount++]};
	return t;
}

NativeConfig g_config;
static struct Instance shards;
struct Instance *INSTANCE_BirthWithThread_Stack(const struct InstanceBirthParams *params)
{
	CTR_TEST_CHECK_EQ(params->modelID, STATIC_CRATE_EXPLOSION, "the retail shatter");
	return &shards;
}
int Chaos_HardCrateResponse(const struct Instance *inst, const struct Thread *t, const struct ScratchpadStruct *sps) { (void)inst; (void)t; (void)sps; return CHAOS_HARD_CRATE_NONE; }
bool Chaos_OnPickup(struct Driver *driver) { (void)driver; return false; }
void Chaos_ApplyCrateRules(struct Driver *driver, struct Instance *inst) { (void)driver; (void)inst; }
void INSTANCE_Death(struct Instance *inst) { (void)inst; }
s32 INSTANCE_GetNumAnimFrames(struct Instance *inst, s32 index) { (void)inst; (void)index; return 0; }
void ThTick_FastRET(struct Thread *t) { (void)t; }
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { (void)m; (void)rot; }
void MatrixRotate(void *to, MATRIX *from, MATRIX *rot) { (void)to; (void)from; (void)rot; }
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) { (void)key; (void)rotation; (void)translation; (void)bank; }
void MTC2(unsigned int value, int reg) { (void)value; (void)reg; }
void CTC2(unsigned int value, int reg) { (void)value; (void)reg; }
int MFC2_S(int reg) { (void)reg; return 0; }
int doCOP2(int op) { (void)op; return 0; }

static void Attempt(void)
{
	AP_RelicRuntimeReset();
	threadCount = 0;
	memset(crates, 0, sizeof(crates));
	memset(&racer, 0, sizeof(racer));
	racer.instSelf = &kart;
	kart.thread = &kartThread;
	kartThread.object = &racer;
	memset(&game, 0, sizeof(game));
	game.gameMode1 = ADVENTURE_MODE | RELIC_RACE;
	game.numPlyrCurrGame = 1;
	game.drivers[0] = &racer;
	game.level1 = &level;
	game.elapsedTimeMS = 32;
	game.timeCratesInLEV = 3;
	level.numInstances = 3;
	level.ptrInstDefs = defs;
	for (int i = 0; i < 3; i++)
	{
		trackModels[i].id = (s16[]){STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03}[i];
		placed[i] = (struct Instance){.model = &trackModels[i], .instDef = &defs[i], .scale = {0x1000, 0x1000, 0x1000}};
		defs[i] = (struct InstDef){.model = &trackModels[i], .modelID = trackModels[i].id, .ptrInstance = &placed[i]};
	}
	CTR_TEST_CHECK(AP_RelicRuntimePrepare(), "the models are ready");
	AP_RelicRuntimeStart(&game);
}

static void Drive(int i)
{
	struct ScratchpadStruct touch = {0};
	touch.Input1.modelID = DYNAMIC_PLAYER;
	RB_CrateTime_LInC(&placed[i], &kartThread, &touch);
}

static void TestValues(void)
{
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	*cfg = (ctr_relic_config){.mode = CTR_RELIC_STATIC, .seed = 7};
	for (int v = -10; v <= 10; v++)
	{
		memset(cfg->weights, 0, sizeof(cfg->weights));
		cfg->weights[v + 10] = 1;
		Attempt();
		CTR_TEST_CHECK(AP_RelicRuntimeActive() && !AP_RelicRuntimeFailed(), "a numbered layout stands");
		game.frozenTimeRemaining = 96;
		game.elapsedEventTime = racer.timeElapsedInRace = 320;
		voices = 0;
		for (int i = 0; i < 3; i++)
		{
			CTR_TEST_CHECK(placed[i].model == AP_RelicArtModel(v, 0) && defs[i].model == &trackModels[i], "the level's own list stays clean");
			Drive(i);
			Drive(i);
		}
		CTR_TEST_CHECK_EQ(racer.numTimeCrates, 3, "every crate counts once toward Perfect");
		CTR_TEST_CHECK_EQ(game.elapsedEventTime, 320 + (v < 0 ? -v * 2880 : 0), "a penalty is added at once");
		CTR_TEST_CHECK_EQ(racer.timeElapsedInRace, game.elapsedEventTime, "the racer's clock agrees");
		CTR_TEST_CHECK_EQ(game.frozenTimeRemaining, 96 + (v > 0 ? v * 2880 : 0), "freezes add up");
		CTR_TEST_CHECK_EQ(voices, v >= 3 ? 3 : 0, "the racer cheers from three seconds");
		CTR_TEST_CHECK(racer.PickupTimeboxHUD.cooldown == 10 && game.timeCrateTypeSmashed == v, "the pickup shows its number");
	}
}

static void TestCycling(void)
{
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	*cfg = (ctr_relic_config){.mode = CTR_RELIC_CYCLING, .behavior = CTR_RELIC_SIMULTANEOUS_INDIVIDUAL, .interval_ms = 2000, .seed = 99};
	for (int i = 0; i < 21; i++) { cfg->weights[i] = 1; }
	struct Model *history[2][300];
	int changes = 0, lit = 0;
	for (int attempt = 0; attempt < 2; attempt++)
	{
		Attempt();
		struct Model *start = placed[0].model;
		game.trafficLightsTimer = 1;
		AP_RelicRuntimeTick(&game);
		game.trafficLightsTimer = 0;
		game.gameMode1 |= PAUSE_1;
		for (int i = 0; i < 200; i++) { AP_RelicRuntimeTick(&game); }
		game.gameMode1 &= ~PAUSE_1;
		CTR_TEST_CHECK(placed[0].model == start, "neither the lights nor a pause cycle a crate");
		for (int i = 0; i < 300; i++)
		{
			AP_RelicRuntimeTick(&game);
			history[attempt][i] = placed[0].model;
			if (!attempt && i && history[0][i] != history[0][i - 1]) { changes++; }
			for (int v = 0; v < CRATE_VALUES; v++) { lit += !attempt && placed[0].model == &s_numberedCrates[v][1].model; }
		}
	}
	CTR_TEST_CHECK(changes >= 6 && lit > 30, "faces change and light up first");
	CTR_TEST_CHECK(memcmp(history[0], history[1], sizeof(history[0])) == 0, "a retry repeats the schedule");
}

static void TestProgressive(void)
{
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	*cfg = (ctr_relic_config){.levels = 5, .upgrade_seed = 3};
	int total = 0;
	for (int rank = 0; rank <= 5; rank++)
	{
		cfg->received = rank;
		Attempt();
		cfg->received = 5;
		for (int i = 0; i < 3; i++) { Drive(i); }
		CTR_TEST_CHECK(game.frozenTimeRemaining >= total && game.frozenTimeRemaining >= 6 * 960, "a level never lowers the freeze");
		if (rank == 3) { CTR_TEST_CHECK_EQ(game.frozenTimeRemaining, 9 * 960, "level three adds a second to every crate"); }
		total = game.frozenTimeRemaining;
	}
}

static void TestRefusals(void)
{
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	*cfg = (ctr_relic_config){0};
	Attempt();
	CTR_TEST_CHECK(!AP_RelicRuntimeActive() && placed[2].model == &trackModels[2], "ordinary crates are untouched");
	Drive(2);
	CTR_TEST_CHECK(game.frozenTimeRemaining == 2880 && game.timeCrateTypeSmashed == 3, "and keep their own seconds");
	cfg->mode = CTR_RELIC_STATIC;
	Attempt();
	CTR_TEST_CHECK(AP_RelicRuntimeFailed() && !AP_RelicRuntimeActive(), "an empty mix is refused");
	cfg->weights[10] = 1;
	live = false;
	Attempt();
	CTR_TEST_CHECK(!AP_RelicRuntimeActive(), "no numbers outside the room's race");
	live = true;
	// Crates under their pickup names: hidden and uncounted until numbered.
	Attempt();
	AP_RelicRuntimeReset();
	for (int i = 0; i < 3; i++) { trackModels[i].id = PU_TIME_CRATE_1 + i; placed[i].model = &trackModels[i]; }
	game.timeCratesInLEV = 0;
	AP_RelicRuntimeStart(&game);
	CTR_TEST_CHECK(AP_RelicRuntimeActive() && game.timeCratesInLEV == 3 && (placed[0].flags & 1), "pickup names count as crates");
	CTR_TEST_CHECK_EQ(placed[0].model->id, STATIC_TIME_CRATE_01, "with a model that has a handler");
}

// The room's own crates on a track without any stand outside the level's list.
static void TestAdded(void)
{
	ctr_cfg.relic_boxes = (ctr_relic_config){.mode = CTR_RELIC_STATIC, .seed = 7};
	ctr_cfg.relic_boxes.weights[12] = 1;
	added = true;
	Attempt();
	AP_RelicRuntimeReset();
	level.numInstances = 0;
	kart.next = &placed[0];
	for (int i = 0; i < 3; i++) { placed[i] = (struct Instance){.model = &trackModels[i], .scale = {0x1000, 0x1000, 0x1000}, .next = i < 2 ? &placed[i + 1] : NULL}; }
	game.JitPools.instance.taken.first = (void *)&kart;
	game.timeCratesInLEV = 3;
	AP_RelicRuntimeStart(&game);
	CTR_TEST_CHECK(AP_RelicRuntimeActive() && !AP_RelicRuntimeFailed(), "added crates take numbers too");
	addedTouches = 0;
	AP_RelicRuntimeTick(&game);
	CTR_TEST_CHECK_EQ(addedTouches, 1, "and are met once a frame");
	Drive(1);
	CTR_TEST_CHECK_EQ(game.frozenTimeRemaining, 2 * 960, "with the number they show");
	added = false;
	kart.next = NULL;
}

static void Clock(int frames)
{
	for (int i = 0; i < frames; i++)
	{
		AP_RelicReportClock(&game);
		game.elapsedEventTime += game.elapsedTimeMS;
		racer.timeElapsedInRace = game.elapsedEventTime;
	}
}

// What a shared attempt says. The clock runs before the frame it describes.
static void TestReport(void)
{
	char folder[] = "/tmp/ap-relic-XXXXXX", old[1024];
	CTR_TEST_CHECK(getcwd(old, sizeof(old)) && mkdtemp(folder) && !chdir(folder), "a folder for the local copy");
	ctr_cfg.relic_boxes = (ctr_relic_config){0};
	reports = true;
	Attempt();
	Clock(10);
	AP_RelicReportFinish(320);
	CTR_TEST_CHECK_EQ(reportCount, 0, "nothing is shared without consent");
	apShareRelics = true;
	Attempt();
	Clock(10);
	Drive(1);
	Clock(5);
	AP_RelicReportFinish(480);
	CTR_TEST_CHECK_EQ(reportCount, 1, "one report for a finish");
	CTR_TEST_CHECK(strstr(report, "\"status\":\"finish\"") && strstr(report, "\"retail\":6") && strstr(report, "\"racer\":7") &&
	               strstr(report, "\"laps\":3") && strstr(report, "\"ranks\":[2,1,2,3]") && strstr(report, "\"targets\":[90000,80000,70000]"),
	               "with the track, racer, ranks and targets");
	CTR_TEST_CHECK(strstr(report, "\"driving\":480,\"frozen\":160") && strstr(report, "\"broken\":1,\"total\":3") && strstr(report, "\"hits\":[[320,2]]"),
	               "and when each crate was hit");
	Clock(5);
	AP_RelicRuntimeReset();
	CTR_TEST_CHECK_EQ(reportCount, 1, "nothing after the finish");
	Attempt();
	Clock(3);
	AP_RelicReportRestart();
	CTR_TEST_CHECK(reportCount == 2 && strstr(report, "\"status\":\"restart\""), "a restart ends its attempt");
	Clock(3);
	AP_RelicRuntimeReset();
	CTR_TEST_CHECK(reportCount == 3 && strstr(report, "\"status\":\"interrupted\""), "and so does leaving");
	reports = false;
	Attempt();
	Clock(3);
	AP_RelicRuntimeReset();
	CTR_TEST_CHECK_EQ(reportCount, 3, "an attempt a report cannot describe is left out");
	CTR_TEST_CHECK(!chdir(old) && !rmdir(folder), "and no file is left");
	apShareRelics = false;
}

static void TestLabels(void)
{
	char text[24];
	CTR_TEST_CHECK(AP_RelicPickupLabel(text, sizeof(text), -4) == RED && !strcmp(text, "+4"), "a penalty is red");
	CTR_TEST_CHECK(AP_RelicPickupLabel(text, sizeof(text), 10) == PERIWINKLE && !strcmp(text, "-10"), "a freeze is blue");
	CTR_TEST_CHECK(AP_RelicFreezeLabel(text, sizeof(text), 1248) && !strcmp(text, "FREEZE 1.3"), "tenths of a second");
	CTR_TEST_CHECK(!AP_RelicFreezeLabel(text, sizeof(text), 0), "nothing without a freeze");
}

// Every layout must sample its own number and wood through the VRAM it names.
static void TestModels(void)
{
	int wrong = 0, edges = 0, faces = 0, dark = 0;
	static AP_RelicPixel face[CRATE_FACE * CRATE_FACE];
	for (int v = -10; v <= 10; v++)
	{
		AP_RelicPaintFace(face, CRATE_FACE, v);
		int sum[2] = {0};
		for (int lit = 0; lit < 2; lit++)
		{
			const struct Model *m = AP_RelicArtModel(v, lit);
			CTR_TEST_CHECK_EQ(m->id, v == 3 ? STATIC_TIME_CRATE_03 : v == 2 ? STATIC_TIME_CRATE_02 : STATIC_TIME_CRATE_01, "crate kind");
			for (int i = 0; i < CRATE_LAYOUTS; i++)
			{
				const struct TextureLayout *t = m->headers[0].ptrTexLayout[i];
				AP_BoxEdgeRect rect;
				NumberedCrates_Rect(t, &rect);
				if (GetTPageFormat(t->tpage) != TF_16_BIT || !(t->tpage & NATIVE_VRAM_EXTENSION_PAGE_BIT)) { wrong++; }
				const int x = (t->tpage & 15) * 64, y = (t->tpage & 16 ? 256 : 0) + rect.minV;
				if (AP_BoxEdge_IsWoodRect(&(AP_BoxEdgeRect){.w = rect.w, .h = rect.h}))
				{
					edges++;
					for (int j = 0; j < 256; j++) { const u16 p = vramExtension[y + j / 16][x + rect.minU + j % 16]; sum[lit] += (p & 31) + (p >> 5 & 31) + (p >> 10 & 31); }
					continue;
				}
				faces++;
				for (int j = 0; j < CRATE_FACE * CRATE_FACE; j++)
				{
					wrong += vramExtension[y + j / CRATE_FACE][x + rect.minU + j % CRATE_FACE] != NumberedCrates_Texel(face[j]);
				}
			}
		}
		dark += sum[1] <= sum[0];
	}
	CTR_TEST_CHECK_EQ(wrong, 0, "every face texel is the painted number");
	CTR_TEST_CHECK(faces >= 42 && edges >= 42, "each model has faces and wood");
	CTR_TEST_CHECK_EQ(dark, 0, "the warning wood is brighter");
}

int main(int argc, char **argv)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	struct NativeVramExtensionPlace busy;
	const struct NativeVramExtensionImages all = {.pageCount = NATIVE_VRAM_EXTENSION_PAGE_LIMIT};
	if (argc == 2)
	{
		disc = fopen(argv[1], "rb");
		struct BigHeader *big = malloc(LOAD_BIGFILE_HEADER_ALLOC_BYTES);
		if (!disc || fread(big, LOAD_BIGFILE_HEADER_ALLOC_BYTES, 1, disc) != 1) { CtrTest_Bail("cannot open BIGFILE.BIG"); }
		CTR_TEST_CHECK(NativeVramExtension_Place(&busy, &all, LOAD_UploadTexels), "other textures hold every page");
		pagesUploaded = 0;
		LOAD_StoreNumberedCrates(&game, big);
		CTR_TEST_CHECK(!AP_RelicArtPrepare() && !AP_RelicArtModel(1, 0) && !pagesUploaded, "without room the race is refused");
		NativeVramExtension_Free(&busy);
		arenaUsed = 0;
		numbered = false;
		LOAD_StoreNumberedCrates(&game, big);
		CTR_TEST_CHECK(!arenaUsed && !game.modelPtr[STATIC_TIME_CRATE_01], "a room without the options loads nothing");
		numbered = true;
		LOAD_StoreNumberedCrates(&game, big);
		CTR_TEST_CHECK(AP_RelicArtPrepare() && pagesUploaded == CRATE_PAGES, "six pages for 21 values");
		CTR_TEST_CHECK(game.modelPtr[STATIC_TIME_CRATE_01] == AP_RelicArtModel(1, 0), "the counter has a crate on every track");
		LOAD_StoreNumberedCrates(&game, big);
		CTR_TEST_CHECK_EQ(pagesUploaded, CRATE_PAGES, "one load per model arena");
		TestModels();
		pagesUploaded = 0;
		for (fill = AP_FILL_TIME_CRATES; fill <= AP_FILL_PICKUPS; fill++) { LOAD_StoreFill(&game, big); }
		for (int i = 0; i < 5; i++)
		{
			const int id = (int[]){STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03, PU_RANDOM_CRATE, PU_FRUIT_CRATE}[i];
			CTR_TEST_CHECK(game.modelPtr[id] && game.modelPtr[id]->id == id, "the donor has every crate a room can add");
		}
		printf("added crate pages: %d\n", pagesUploaded);
		printf("model arena bytes: %d\n", arenaUsed);
	}
	else
	{
		// Stand in for the disc's models only. The rules and collision are real.
		s_numberedCratesReady = true;
		for (int i = 0; i < CRATE_VALUES * 2; i++) { s_numberedCrates[i / 2][i % 2].model.id = STATIC_TIME_CRATE_01; }
	}
	TestValues();
	TestCycling();
	TestProgressive();
	TestRefusals();
	TestAdded();
	TestLabels();
	TestReport();
	LOAD_ResetNumberedCrates();
	LOAD_ResetBorrowedModels();
	CTR_TEST_CHECK(!AP_RelicArtPrepare() && NativeVramExtension_Place(&busy, &all, LOAD_UploadTexels), "a reset returns every page");
	if (disc) { fclose(disc); }
	return CtrTest_Summary();
}
