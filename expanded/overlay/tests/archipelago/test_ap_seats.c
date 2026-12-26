// Item boxes that replace weapon crates on a custom track: which crates, what a
// disagreement does, and where the boxes stand.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
enum { TRACK = NATIVE_TRACK_CUSTOM_ID_BASE + 1, CRATES = 20, PAD = 5, CUP = 100 };
static struct GameTracker game;
static struct Level level;
static struct Model weapon = {.id = PU_RANDOM_CRATE}, fruit = {.id = PU_FRUIT_CRATE};
static struct InstDef defs[CRATES * 2];
static struct Instance pool[CRATES * 2];
static ctr_content_pad pad, cup;
static ctr_content_package package = {.weapon_crates = CRATES};
static int logged;
const ctr_content_pad *ap_content_plan_pad(int i) { return i == PAD ? &pad : i == CUP ? &cup : NULL; }
const ctr_content_package *ap_content_plan_package(int i) { return i == 0 ? &package : NULL; }
void AP_LogLine(const char *line) { (void)line; logged++; }
int ArchipelagoVenue_Level(int source) { return source == 0 ? TRACK + 1 : -1; }
static struct NativeTrackMetadata installed = {.levPath = "main.lev", .vrmPath = "main.vrm"};
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return NULL; }
const struct NativeTrackMetadata *NativeTrackRegistry_Get(const struct NativeTrackRegistry *r, int id) { (void)r; return id == TRACK + 1 ? &installed : NULL; }
long ap_xvenue_weapon_crates(int source, const char *lev, const char *vrm, short (*rows)[4], long max)
{
	CTR_TEST_CHECK(source == 0 && !strcmp(lev, "main.lev") && !strcmp(vrm, "main.vrm") && max >= CRATES, "the main files");
	for (int i = 0; i < CRATES; ++i) { memcpy(rows[i], (short[]){1000 + i, 1, 2, 3}, sizeof rows[i]); }
	return CRATES;
}

// Each weapon crate is followed by a Wumpa crate that must not count.
static void Start(int kind)
{
	for (int i = 0; i < CRATES * 2; ++i)
	{
		defs[i] = (struct InstDef){.model = i % 2 ? &fruit : &weapon, .ptrInstance = &pool[i], .pos = {i / 2, 10, 20}, .rot = {0, 30 + i / 2, 0}};
		pool[i] = (struct Instance){.instDef = &defs[i], .flags = DRAW_COLLISION_MASK};
	}
	game.JitPools.instance.ptrPoolData = pool;
	game.JitPools.instance.maxItems = CRATES * 2;
	game.JitPools.instance.itemSize = sizeof pool[0];
	level.ptrInstDefs = defs;
	level.numInstances = CRATES * 2;
	game.level1 = &level;
	game.levelID = TRACK;
	s_ap.attached = true;
	s_ap.attempt = (ap_xroute){.kind = kind, .attempt = 3, .physical = kind == AP_XROUTE_CUP_LEG ? CUP : PAD, .leg = 1, .host_level = TRACK};
	cup = (ctr_content_pad){.occupied = 1, .cup = 1};
	cup.legs[1].track_pad = PAD;
	logged = 0;
	ArchipelagoSession_SeatBoxes();
}

static struct APBoxSpot Spot(int i)
{
	struct APBoxSpot spot = {0};
	BoxPlace(&pad, i, &spot);
	return spot;
}

static bool Ready(void) { return BoxSeatsReady(&s_ap.attempt, &pad); }

static void TestSpread(void)
{
	CTR_TEST_SECTION("a spread over the track's own crates");
	pad = (ctr_content_pad){.physical = PAD, .occupied = 1, .retail_id = -1, .box_count = 5, .box_crates = CRATES};
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Ready() && Spot(0).crate == &pool[0] && Spot(1).crate == &pool[8] && Spot(4).crate == &pool[32], "every fourth crate");
	CTR_TEST_CHECK(Spot(4).x == 16 && Spot(4).y == 10 && Spot(4).z == 20 && Spot(4).yaw == 46, "at the crate's place and angle");
	Start(AP_XROUTE_CUP_LEG);
	CTR_TEST_CHECK(Ready() && Spot(4).crate == &pool[32], "a cup leg uses the boxes of the track's own pad");
	Start(AP_XROUTE_BOSS);
	CTR_TEST_CHECK(!s_seats.count, "a boss venue keeps all its crates");
	pad.box_excluded_count = 2;
	pad.box_excluded[0] = 1;
	pad.box_excluded[1] = 19;
	pad.box_excluded_ordinals_only = 1;
	pad.box_reviewed_crates = 16;
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Ready() && Spot(0).crate == &pool[2] && Spot(1).crate == &pool[8] && Spot(4).crate == &pool[26], "skipped crates and the checked part of the list");
	pad.box_seat_spots = 1u << 1;
	memcpy(pad.box_pos[1], (short[]){7, 8, 9}, sizeof pad.box_pos[1]);
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Spot(1).x == 7 && !Spot(1).crate && Spot(0).crate == &pool[2], "a box with its own spot hides no crate");
	game.JitPools.instance.maxItems = 2;
	ArchipelagoSession_SeatBoxes();
	CTR_TEST_CHECK(Ready() && !Spot(4).crate, "a crate that was never born is not touched");
}

static void TestRefusals(void)
{
	CTR_TEST_SECTION("a different crate list");
	pad = (ctr_content_pad){.physical = PAD, .occupied = 1, .retail_id = -1, .box_count = 5, .box_crates = CRATES - 1};
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(!Ready() && logged == 1, "another count stands no box");
	pad.box_crates = CRATES;
	pad.box_excluded_count = 1;
	pad.box_excluded[0] = 2;
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(!Ready(), "nor does a skipped crate at another place");
	memcpy(pad.box_excluded_pos[0], (short[]){1, 10, 20}, sizeof pad.box_excluded_pos[0]);
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Ready(), "the exact place is fine");
	s_ap.attempt.attempt++;
	CTR_TEST_CHECK(!Ready(), "seats belong to one attempt");
}

static void TestRelicFiles(void)
{
	CTR_TEST_SECTION("a Relic Race on files of its own");
	pad = (ctr_content_pad){.physical = PAD, .occupied = 1, .retail_id = -1, .box_count = 5, .box_crates = CRATES};
	package.has_relic_files = 1;
	game.gameMode1 = RELIC_RACE;
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Ready() && Spot(4).x == 1016 && !Spot(4).crate, "the main files say where");
	game.gameMode1 = 0;
	package.has_relic_files = 0;
}

static void TestAuthored(void)
{
	pad = (ctr_content_pad){.physical = PAD, .occupied = 1, .retail_id = -1, .box_count = 1, .box_spots = 1};
	pad.box_pos[0][0] = 77;
	Start(AP_XROUTE_STANDALONE);
	CTR_TEST_CHECK(Ready() && Spot(0).x == 77 && !Spot(0).crate, "authored spots stay as they are");
	memset(&s_seats, 0, sizeof s_seats);
	CTR_TEST_CHECK(Ready() && Spot(0).x == 77, "also on a retail track");
}

int main(void)
{
	sdata->gGT = &game;
	TestSpread();
	TestRefusals();
	TestRelicFiles();
	TestAuthored();
	return CtrTest_Summary();
}
