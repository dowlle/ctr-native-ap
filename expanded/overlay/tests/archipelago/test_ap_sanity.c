// Weapon crate, Wumpa crate and loose fruit checks: the native pickup rules on
// this engine's level list and collision, and the crate tint.
// Usage: test_ap_sanity [BIGFILE.BIG [counts]] compares each retail race level
// with the counts a room carries ("16,2,16 16,2,0 ...", in level order).
#include <shared/ctr_test.h>
#include <common.h>
#include <ap_sanity_host.h>
#include <ap_sanity_colour.h>
#include <platform/graphics/native_tint.h>
#include <game/231/RB_Crate.c>
#include <game/231/RB_CrateCollision.c>
#include <game/231/RB_Fruit.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
static struct GameTracker game;
static ctr_content_sanity row;
static uint64_t epoch = 1;
static unsigned generation = 1;
static int logic = 1, live = 1, sent, emptyCrates;
static long last, checked[8];

const ctr_content_sanity *AP_SanityHostRoute(const struct GameTracker *g) { return g && live ? &row : NULL; }
int AP_SanityHostSend(long code)
{
	if (ap_net_location_checked(code)) { return 0; }
	last = code;
	checked[sent++] = code;
	return 1;
}
unsigned AP_PadRedrawGen(void) { return generation; }
int AP_LocationLogicState(long long code) { (void)code; return logic; }
int ap_net_location_checked(int64_t code)
{
	for (int i = 0; i < sent; i++) { if (checked[i] == code) { return 1; } }
	return 0;
}
uint64_t ap_content_plan_epoch(void) { return epoch; }
static int added;
static struct Instance *addedCrate;
int AP_TrackFillWeaponCount(struct GameTracker *g) { (void)g; return added; }
struct Instance *AP_TrackFillWeaponOrdinal(struct GameTracker *g, int index) { (void)g; return index < added ? addedCrate : NULL; }
void AP_LogLine(const char *msg) { (void)msg; }
int AP_TrapSuppressCrateReward(struct Driver *driver) { (void)driver; return emptyCrates; }

static int roulettes;
static struct Instance shards;
struct Instance *INSTANCE_BirthWithThread_Stack(const struct InstanceBirthParams *params) { (void)params; return &shards; }
void INSTANCE_Death(struct Instance *inst) { (void)inst; }
s32 INSTANCE_GetNumAnimFrames(struct Instance *inst, s32 index) { (void)inst; (void)index; return 0; }
void ThTick_FastRET(struct Thread *t) { (void)t; }
void PlaySound3D(u32 id, struct Instance *inst) { (void)id; (void)inst; }
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { (void)m; (void)rot; }
void MatrixRotate(void *to, MATRIX *from, MATRIX *rot) { (void)to; (void)from; (void)rot; }
int MixRNG_Scramble(void) { return 0; }
void VehPhysProc_StartItemRoulette(struct Driver *driver) { (void)driver; roulettes++; }
void APHelpers_WeaponBoxHit(struct Driver *driver, struct Instance *crate) { (void)driver; (void)crate; }
int Chaos_HardCrateResponse(const struct Instance *inst, const struct Thread *t, const struct ScratchpadStruct *sps) { (void)inst; (void)t; (void)sps; return CHAOS_HARD_CRATE_NONE; }
bool Chaos_OnPickup(struct Driver *driver) { (void)driver; return false; }
void Chaos_ApplyCrateRules(struct Driver *driver, struct Instance *inst) { (void)driver; (void)inst; }
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) { (void)key; (void)rotation; (void)translation; (void)bank; }
void MTC2(unsigned int value, int reg) { (void)value; (void)reg; }
void CTC2(unsigned int value, int reg) { (void)value; (void)reg; }
int MFC2_S(int reg) { (void)reg; return 0; }
int doCOP2(int op) { (void)op; return 0; }
static struct Thread threads[32];
static union { struct Crate crate; struct Fruit fruit; } objects[32];
static int threadCount;
struct Thread *PROC_BirthWithObject(u32 flags, void *tick, const char *name, struct Thread *parent)
{
	(void)flags; (void)name; (void)parent;
	threads[threadCount] = (struct Thread){.funcThTick = tick, .object = &objects[threadCount]};
	return &threads[threadCount++];
}

enum { WEAPON_1, WEAPON_2, WUMPA, FRUIT_1, FRUIT_2, PLACED };
static const s16 KINDS[PLACED] = {PU_RANDOM_CRATE, PU_RANDOM_CRATE, PU_FRUIT_CRATE, PU_WUMPA_FRUIT, PU_WUMPA_FRUIT};
static struct Model models[PLACED];
static struct Instance placed[PLACED], karts[2];
static struct InstDef defs[PLACED];
static struct Driver racers[2];
static struct Thread kartThreads[2];

// The level again, as after a restart. Checks stay sent.
static void PlaceLevel(void)
{
	threadCount = 0;
	memset(objects, 0, sizeof(objects));
	for (int i = 0; i < PLACED; i++)
	{
		models[i].id = KINDS[i];
		placed[i] = (struct Instance){.model = &models[i], .scale = {0x1000, 0x1000, 0x1000}};
		defs[i] = (struct InstDef){.model = &models[i], .ptrInstance = &placed[i]};
	}
	AP_SanityLevelInstances(defs, PLACED);
	AP_SanityTick(&game);
}

static void Reset(void)
{
	sent = roulettes = emptyCrates = 0;
	logic = live = 1;
	epoch++;
	memset(&row, 0, sizeof(row));
	memcpy(row.counts, (int[]){2, 1, 2}, sizeof(row.counts));
	row.locations[0][1] = 101; // the first weapon crate was not picked for this room
	row.locations[1][0] = 102;
	row.locations[2][0] = 103;
	row.locations[2][1] = 104;
	for (int i = 0; i < 2; i++)
	{
		racers[i] = (struct Driver){.driverID = i, .instSelf = &karts[i], .heldItemID = HELD_ITEM_NONE, .actionsFlagSet = i ? ACTION_BOT : 0};
		kartThreads[i].object = &racers[i];
		karts[i].thread = &kartThreads[i];
		game.drivers[i] = &racers[i];
	}
	PlaceLevel();
}

static int Hit(int i, int model, struct Thread *with)
{
	struct ScratchpadStruct touch = {0};
	touch.Input1.modelID = model;
	return (KINDS[i] == PU_RANDOM_CRATE ? RB_CrateWeapon_LInC : KINDS[i] == PU_FRUIT_CRATE ? RB_CrateFruit_LInC : RB_Fruit_LInC)(&placed[i], with, &touch);
}
static int Drive(int i) { return Hit(i, DYNAMIC_PLAYER, &kartThreads[0]); }

static void TestPickups(void)
{
	Reset();
	Drive(WEAPON_1);
	CTR_TEST_CHECK(!sent && roulettes == 1, "a crate without a check stays ordinary");
	Drive(WEAPON_2);
	CTR_TEST_CHECK(sent == 1 && last == 101 && roulettes == 2, "the second crate pays and still gives its weapon");
	Drive(WEAPON_2);
	CTR_TEST_CHECK_EQ(sent, 1, "a broken crate pays nothing");
	Drive(WUMPA);
	CTR_TEST_CHECK(sent == 2 && last == 102 && racers[0].PickupWumpaHUD.numCollected >= 5, "the Wumpa crate keeps its fruit");
	racers[0].PickupWumpaHUD.numCollected = 0;
	CTR_TEST_CHECK(Drive(FRUIT_1) == 1 && sent == 3 && last == 103 && racers[0].PickupWumpaHUD.numCollected == 1, "loose fruit pays by its own order");
	PlaceLevel();
	for (int i = 0; i < FRUIT_2; i++) { Drive(i); }
	CTR_TEST_CHECK_EQ(sent, 3, "nothing is sent again after a restart");
}

static void TestWeapons(void)
{
	Reset();
	struct TrackerWeapon bomb = {.driverParent = &racers[0]};
	struct Thread shot = {.object = &bomb};
	Hit(WEAPON_2, DYNAMIC_BOMB, &shot);
	Hit(WUMPA, DYNAMIC_ROCKET, &shot);
	CTR_TEST_CHECK_EQ(sent, 2, "the player's own shots count");
	Reset();
	emptyCrates = 1;
	Drive(WEAPON_2);
	Drive(WUMPA);
	CTR_TEST_CHECK(sent == 2 && !roulettes, "Empty Crates takes the reward, not the check");
}

static void TestRivals(void)
{
	Reset();
	struct TrackerWeapon bomb = {.driverParent = &racers[1]};
	struct Thread shot = {.object = &bomb};
	Hit(WEAPON_2, DYNAMIC_BOMB, &shot);
	Hit(WUMPA, DYNAMIC_ROCKET, &shot);
	CTR_TEST_CHECK_EQ(sent, 0, "a rival's shots do not");
	CTR_TEST_CHECK(!Hit(FRUIT_1, DYNAMIC_ROBOT_CAR, &kartThreads[1]) && placed[FRUIT_1].scale.x == 0x1000, "a rival leaves an open fruit");
	Drive(FRUIT_1);
	PlaceLevel();
	CTR_TEST_CHECK(Hit(FRUIT_1, DYNAMIC_ROBOT_CAR, &kartThreads[1]) == 1 && !placed[FRUIT_1].scale.x, "and takes a checked one");
	CTR_TEST_CHECK_EQ(sent, 1, "one check");
	live = 0;
	PlaceLevel();
	CTR_TEST_CHECK(Hit(FRUIT_2, DYNAMIC_ROBOT_CAR, &kartThreads[1]) == 1, "outside the room's race every fruit is ordinary");
	Drive(WEAPON_2);
	CTR_TEST_CHECK_EQ(sent, 1, "and pays nothing");
}

static void TestColours(void)
{
	Reset();
	const unsigned green = AP_SanityTag(AP_PAD_LOOK_OPEN, AP_SANITY_VISIBILITY), red = AP_SanityTag(AP_PAD_LOOK_CLOSED, AP_SANITY_VISIBILITY);
	CTR_TEST_CHECK(NativeSanityDecodeTag(green) == NATIVE_TINT_GREEN_TAG && NativeSanityDecodeTag(red) == NATIVE_TINT_RED_TAG, "the native tags");
	CTR_TEST_CHECK(!AP_SanityCode(&placed[WEAPON_1]) && AP_SanityCode(&placed[WEAPON_2]) > 0, "only an open check has a code");
	CTR_TEST_CHECK(!AP_SanityRecolourTag(&placed[WEAPON_1]) && AP_SanityRecolourTag(&placed[WEAPON_2]) == green, "an open check is green");
	logic = 0;
	generation++;
	AP_SanityTick(&game);
	CTR_TEST_CHECK_EQ(AP_SanityRecolourTag(&placed[FRUIT_1]), red, "out of logic is red");
	Drive(WEAPON_2);
	CTR_TEST_CHECK(!AP_SanityRecolourTag(&placed[WEAPON_2]), "a checked crate has its own colours at once");
	row.counts[0] = 3;
	PlaceLevel();
	Drive(WUMPA);
	CTR_TEST_CHECK(sent == 1 && !AP_SanityRecolourTag(&placed[WUMPA]), "another edition of the level pays nothing");

	CTR_TEST_CHECK(NativeTint_FromPage(NativeTint_Page(0x9ff, NATIVE_TINT_RED)) == NATIVE_TINT_RED && NativeTint_FromPage(0x9ff) == NATIVE_TINT_NONE, "the page carries the tint");
	bool carried = true, distinct = true, shader = true;
	for (int tint = NATIVE_TINT_GREEN; tint < NATIVE_TINT_COUNT; tint++)
	{
		carried = carried && NativeTint_FromPage(NativeTint_Page(0x9ff, tint)) == tint && (NativeTint_Page(0x9ff, tint) & 0x8fff) == 0x9ff;
		for (int other = tint + 1; other < NATIVE_TINT_COUNT; other++) { distinct = distinct && NativeTint_Color(0x808080, tint) != NativeTint_Color(0x808080, other); }
		// Light 164 at full strength would be the hue itself.
		const u32 lit = NativeTint_Color(0x808080, tint);
		int hue[3];
		const char *at = NATIVE_TINT_GLSL;
		for (int i = 0; i < tint; i++) { at = strstr(at, "vec3(") + 5; if (!i) { at = strstr(NATIVE_TINT_GLSL, "? vec3(") + 7; } }
		shader = shader && sscanf(at, "%d.0, %d.0, %d.0", &hue[0], &hue[1], &hue[2]) == 3;
		for (int i = 0; i < 3; i++) { shader = shader && (int)(lit >> (i * 8) & 0xff) == (128 * 15 + 128 * hue[i] * 85 / 164) / 100; }
	}
	CTR_TEST_CHECK(carried, "the page carries every tint beside its own bits");
	CTR_TEST_CHECK(distinct, "no two tints look the same");
	CTR_TEST_CHECK(shader, "the shader has the same colours");
	CTR_TEST_CHECK(NativeTint_FromPage(0x7000) == NATIVE_TINT_NONE, "an unknown tint is none");
	CTR_TEST_CHECK_EQ(NativeTint_Color(0x30806040, NATIVE_TINT_NONE), 0x30806040, "no tint, no change");
	const u32 tinted = NativeTint_Color(0x30808080, NATIVE_TINT_GREEN);
	CTR_TEST_CHECK((tinted >> 24) == 0x30 && (tinted >> 8 & 0xff) > (tinted & 0xff) && (tinted >> 8 & 0xff) > (tinted >> 16 & 0xff), "green, with its primitive code");
}

static u32 Word(FILE *disc, long at)
{
	u32 value = 0;
	if (fseek(disc, at, SEEK_SET) || fread(&value, sizeof(value), 1, disc) != 1) { CtrTest_Bail("cannot read BIGFILE.BIG"); }
	return value;
}

static void TestDisc(const char *path, const char *counts)
{
	FILE *disc = fopen(path, "rb");
	if (!disc) { CtrTest_Bail("cannot open BIGFILE.BIG"); }
	for (int track = 0; track < 18; track++)
	{
		int want[3], got[3] = {0}, used = 0;
		if (sscanf(counts, "%d,%d,%d %n", &want[0], &want[1], &want[2], &used) != 3) { CtrTest_Bail("18 counts are needed"); }
		counts += used;
		// The one-player level follows its VRAM; its body starts after the pointer map offset.
		const long lev = (long)Word(disc, 8 + 8 * (track * 8 + 1)) * 0x800 + 4;
		const u32 total = Word(disc, lev + offsetof(struct Level, numInstances)), list = Word(disc, lev + offsetof(struct Level, ptrInstDefs));
		for (u32 i = 0; i < total; i++)
		{
			const u32 model = Word(disc, lev + list + i * sizeof(struct InstDef) + offsetof(struct InstDef, model));
			const s16 id = model ? (s16)Word(disc, lev + model + offsetof(struct Model, id)) : 0;
			got[0] += id == PU_RANDOM_CRATE;
			got[1] += id == PU_FRUIT_CRATE;
			got[2] += id == PU_WUMPA_FRUIT;
		}
		CTR_TEST_CHECK(!memcmp(got, want, sizeof(got)), "the level has the room's crates and fruit");
	}
	fclose(disc);
}

static void TestAdded(void)
{
	CTR_TEST_SECTION("weapon crates the room adds");
	static struct Instance extra;
	extra = (struct Instance){.model = &models[WEAPON_1], .scale = {0x1000, 0x1000, 0x1000}};
	Reset();
	added = 1;
	addedCrate = &extra;
	row.counts[0] = 3;
	row.locations[0][2] = 105;
	PlaceLevel();
	AP_SanityPickup(&extra, &racers[0]);
	CTR_TEST_CHECK(sent == 1 && last == 105, "their numbers follow the level's own");
	addedCrate = NULL;
	Reset();
	row.counts[0] = 3;
	PlaceLevel();
	AP_SanityPickup(&placed[WEAPON_2], &racers[0]);
	CTR_TEST_CHECK_EQ(sent, 0, "a missing crate turns the track's checks off");
	added = 0;
}

int main(int argc, char **argv)
{
	sdata->gGT = &game;
	game.numPlyrCurrGame = 1;
	TestPickups();
	TestWeapons();
	TestRivals();
	TestColours();
	TestAdded();
	if (argc == 3) { TestDisc(argv[1], argv[2]); }
	return CtrTest_Summary();
}
