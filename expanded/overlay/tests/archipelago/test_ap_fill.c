// The crates a room adds to a custom track without any: which race gets which,
// all or none, the time crates' pickup and the hit boxes of the others.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
enum { TRACK = NATIVE_TRACK_CUSTOM_ID_BASE + 4, POOL = 8 };
static struct GameTracker game;
static struct Driver player;
static struct Instance kart, pool[POOL];
static struct Thread kartThread;
static struct Model models[5];
static struct mesh_info mesh;
static struct Level level = {.ptr_mesh_info = &mesh};
static struct BSP root;
static int births, room = POOL, touched, leaves;
static struct BSP seen[FILL_PICKUPS + 1];

static const ctr_content_fill_crate timeCrates[] = {{{100, 0, 0}, 1, {0, 5, 0}}, {{600, 0, 0}, 3, {0, 0, 0}}};
static const ctr_content_fill_weapon weapons[] = {{{0, 0, 1000}, {0, 7, 0}}, {{32700, 0, 0}, {0, 0, 0}}};
static ctr_content_package package = {.fill_crate_count = 2, .fill_crates = timeCrates, .fill_weapon_count = 2, .fill_weapons = weapons,
                                      .fill_fruit_count = 1, .fill_fruit = {{{0, 0, -1000}, {0, 9, 0}}}};
static const ctr_content_package no_package;
const ctr_content_package *ap_content_plan_package(int i) { return i == 1 ? &package : i == 0 ? &no_package : NULL; }
int ArchipelagoVenue_Level(int source) { return source == ap_xvenue_source(1, 0) ? TRACK : -1; }

static void Link(void)
{
	game.JitPools.instance.taken.first = NULL;
	for (int i = 0; i < births; ++i)
	{
		if (!pool[i].model) { continue; }
		pool[i].next = (struct Instance *)game.JitPools.instance.taken.first;
		game.JitPools.instance.taken.first = (void *)&pool[i];
	}
}
struct Instance *INSTANCE_Birth3D(struct Model *model, const char *name, struct Thread *th)
{
	(void)th;
	if (births == room) { return NULL; }
	struct Instance *inst = &pool[births++];
	*inst = (struct Instance){.model = model, .scale = {0x1000, 0x1000, 0x1000}, .flags = DRAW_COLLISION_MASK};
	strncpy(inst->name, name, sizeof inst->name - 1);
	Link();
	return inst;
}
void INSTANCE_Death(struct Instance *inst) { inst->model = NULL; }
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { memset(m, 0, sizeof *m); m->m[1][1] = 0x1000; m->m[0][0] = rot->y; }
void AP_LogLine(const char *line) { (void)line; }
int AP_RelicRuntimeActive(void) { return 0; }
int RB_CrateTime_LInC(struct Instance *crate, struct Thread *driver, struct ScratchpadStruct *sps)
{
	CTR_TEST_CHECK(driver == &kartThread && sps->Input1.modelID == DYNAMIC_PLAYER, "the player touches it");
	crate->scale.x = 0;
	touched++;
	return 1;
}
static void Leaf(struct BSP *leaf)
{
	leaves++;
	memset(seen, 0, sizeof seen);
	for (int i = 0; leaf->data.leaf.bspHitboxArray[i].flag; ++i) { seen[i] = leaf->data.leaf.bspHitboxArray[i]; }
}
void COLL_FIXED_BSPLEAF_TestInstance(struct BSP *leaf, struct ScratchpadStruct *sps) { (void)sps; Leaf(leaf); }
void PROC_PerBspLeaf_CheckInstances(struct BSP *leaf, struct ScratchpadStruct *sps) { (void)sps; Leaf(leaf); }
void COLL_FIXED_BSPLEAF_TestQuadblocks(struct BSP *leaf, struct ScratchpadStruct *sps) { (void)leaf; (void)sps; }
void COLL_MOVED_BSPLEAF_TestQuadblocks(struct BSP *leaf, struct ScratchpadStruct *sps) { (void)leaf; (void)sps; }
void RB_Burst_CollLevInst(struct ScratchpadStruct *sps, void *hit) { (void)sps; (void)hit; }

static void Race(int mode)
{
	births = 0;
	memset(pool, 0, sizeof pool);
	Link();
	game.timeCratesInLEV = 0;
	game.levelID = TRACK;
	s_ap.attached = true;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = mode, .host_level = TRACK};
	ArchipelagoSession_SpawnFill();
}

static void TestTimeCrates(void)
{
	CTR_TEST_SECTION("time crates in the Relic Race");
	Race(AP_CONTENT_MODE_RELIC);
	CTR_TEST_CHECK(births == 2 && game.timeCratesInLEV == 2 && !ArchipelagoSession_FillFailed(), "both stand and count");
	CTR_TEST_CHECK(pool[1].model == game.modelPtr[STATIC_TIME_CRATE_03] && pool[1].matrix.t[0] == 600 && pool[0].matrix.m[0][0] == 5, "kind, place and turn");
	CTR_TEST_CHECK(AP_TrackFillRaceActive(&game) && AP_RelicArtIsFill(&pool[0]) && !AP_RelicArtIsFill(&kart), "the numbers find them");
	CTR_TEST_CHECK_EQ(AP_TrackFillWeaponCount(&game), 0, "no weapon crates");
	player.posPrev = (Vec3){-900 << 8, 0, 0};
	player.posCurr = (Vec3){300 << 8, 0, 0};
	AP_TrackFillTick(&game);
	AP_TrackFillTick(&game);
	CTR_TEST_CHECK_EQ(touched, 1, "driving through takes one crate once");
	game.gameMode1 |= PAUSE_1;
	player.posCurr.x = 900 << 8;
	AP_TrackFillTick(&game);
	game.gameMode1 &= ~PAUSE_1;
	CTR_TEST_CHECK_EQ(touched, 1, "not in a pause");
	room = 1;
	Race(AP_CONTENT_MODE_RELIC);
	CTR_TEST_CHECK(ArchipelagoSession_FillFailed() && !pool[0].model && !game.timeCratesInLEV && !AP_TrackFillRaceActive(&game), "all or none");
	room = POOL;
}

static void Search(CollBspLeafCallback callback, int x, int z, struct ScratchpadStruct *sps)
{
	sps->bbox = (struct BoundingBox){.min = {x - 10, 0, z - 10}, .max = {x + 10, 10, z + 10}};
	leaves = 0;
	ArchipelagoSession_SearchFill(&root, callback, sps);
}

static void TestPickups(void)
{
	CTR_TEST_SECTION("weapon and Wumpa crates in the other races");
	Race(AP_CONTENT_MODE_TROPHY);
	CTR_TEST_CHECK(births == 3 && !game.timeCratesInLEV, "three crates");
	CTR_TEST_CHECK(pool[0].model == game.modelPtr[PU_RANDOM_CRATE] && pool[2].model == game.modelPtr[PU_FRUIT_CRATE], "weapons first");
	CTR_TEST_CHECK(AP_TrackFillWeaponCount(&game) == 2 && AP_TrackFillWeaponOrdinal(&game, 1) == &pool[1] && !AP_TrackFillWeaponOrdinal(&game, 2), "checks follow the room's order");
	struct ScratchpadStruct sps = {0};
	Search(COLL_FIXED_BSPLEAF_TestInstance, 0, 1050, &sps);
	const struct BSP *hit = &seen[0];
	CTR_TEST_CHECK(leaves == 1 && hit->flag == 0x4c0 && hit->data.hitbox.instDef->ptrInstance == &pool[0], "a kart meets the crate");
	CTR_TEST_CHECK(hit->data.hitbox.center.y == 48 && hit->data.hitbox.center.z == 1000 && hit->box.max.x == 76 && hit->box.min.y == -28, "with the retail box");
	CTR_TEST_CHECK(seen[1].flag && !(seen[1].flag & BSP_HITBOX_COLLIDABLE) && seen[1].box.min.x > seen[1].box.max.x && seen[2].flag && !seen[3].flag, "far crates stay in place without a box");
	Search(COLL_FIXED_BSPLEAF_TestInstance, 32700, 0, &sps);
	CTR_TEST_CHECK(leaves == 1 && seen[1].box.max.x == 32767, "the edge of the world does not wrap");
	Search(COLL_FIXED_BSPLEAF_TestInstance, 5000, 0, &sps);
	CTR_TEST_CHECK_EQ(leaves, 0, "nothing near");
	Search(COLL_MOVED_BSPLEAF_TestQuadblocks, 0, 1050, &sps);
	CTR_TEST_CHECK_EQ(leaves, 0, "a ground search ignores them");
	sps.Union.QuadBlockColl.searchFlags = COLL_SEARCH_TEST_INSTANCES;
	Search(COLL_MOVED_BSPLEAF_TestQuadblocks, 0, 1050, &sps);
	CTR_TEST_CHECK_EQ(leaves, 1, "a search for objects does not");
	sps.boolDidTouchHitbox = 1;
	Search(COLL_FIXED_BSPLEAF_TestInstance, 0, 1050, &sps);
	CTR_TEST_CHECK_EQ(leaves, 0, "the level's own object goes first");
	memset(&sps, 0, sizeof sps);
	sps.Union.ThBuckColl.bbox = (struct BoundingBox){.min = {-10, 0, -1010}, .max = {10, 10, -990}};
	leaves = 0;
	ArchipelagoSession_SearchFill(&root, PROC_PerBspLeaf_CheckInstances, &sps);
	CTR_TEST_CHECK_EQ(leaves, 0, "other thread searches ignore them");
	sps.Union.ThBuckColl.funcCallback = RB_Burst_CollLevInst;
	ArchipelagoSession_SearchFill(&root, PROC_PerBspLeaf_CheckInstances, &sps);
	CTR_TEST_CHECK(leaves == 1 && seen[2].data.hitbox.instDef->modelID == PU_FRUIT_CRATE, "an explosion reaches the Wumpa crate");
	ap_content_plan_package(1);
	memset(&s_ap.attempt, 0, sizeof s_ap.attempt);
	Search(COLL_FIXED_BSPLEAF_TestInstance, 0, 1050, &(struct ScratchpadStruct){0});
	CTR_TEST_CHECK_EQ(leaves, 1, "computer racers still meet them after the finish");
	ArchipelagoSession_SpawnFill();
	CTR_TEST_CHECK(!AP_TrackFillWeaponCount(&game), "a race outside the room has none");
}

static void TestTiziMadness(void)
{
	Race(AP_CONTENT_MODE_TROPHY);
	CTR_TEST_CHECK(!AP_TiziMadnessHostTrack(&game), "another track");
	strcpy(package.lev_sha256, TIZI_MADNESS_LEV_SHA256);
	strcpy(package.vrm_sha256, TIZI_MADNESS_VRM_SHA256);
	CTR_TEST_CHECK(AP_TiziMadnessHostTrack(&game), "Tizi Madness by its files");
	game.levelID = 0;
	CTR_TEST_CHECK(!AP_TiziMadnessHostTrack(&game), "not outside its race");
}

int main(void)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.level1 = &level;
	game.numPlyrCurrGame = 1;
	game.drivers[0] = &player;
	mesh.bspRoot = &root;
	player.instSelf = &kart;
	kart.thread = &kartThread;
	static const int ids[] = {STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03, PU_RANDOM_CRATE, PU_FRUIT_CRATE};
	for (int i = 0; i < 5; ++i)
	{
		models[i].id = ids[i];
		game.modelPtr[ids[i]] = &models[i];
	}
	TestTimeCrates();
	TestPickups();
	TestTiziMadness();
	return CtrTest_Summary();
}
