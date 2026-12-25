// C, T and R on Slide Coliseum and Turbo Track: only in their own hosted CTR
// Challenge, at the authored positions, collected by driving through them.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Driver player;
static struct Instance kart, letters[3];
static struct Thread kartThread, threads[3];
static struct CtrLetter objects[3];
static struct Model models[3];
static int births, touches, lastTouch;

struct Instance *INSTANCE_BirthWithThread(s32 modelID, const char *name, s32 pool, s32 bucket, void *tick, s32 size, struct Thread *parent)
{
	(void)name; (void)pool; (void)bucket; (void)parent;
	const int i = modelID - STATIC_C;
	CTR_TEST_CHECK(i == births && size == (s32)sizeof(struct CtrLetter), "letters are born in order");
	threads[i] = (struct Thread){.inst = &letters[i], .object = &objects[i], .funcThTick = tick};
	letters[i] = (struct Instance){.model = &models[i], .thread = &threads[i]};
	births++;
	return &letters[i];
}
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) {}
void RB_CtrLetter_ThTick(struct Thread *t) { (void)t; }
int RB_CtrLetter_ThCollide(struct Thread *t, struct Thread *driver, void *func, struct ScratchpadStruct *sps)
{
	(void)func;
	CTR_TEST_CHECK(driver == &kartThread && sps->Input1.modelID == DYNAMIC_PLAYER, "the retail pickup sees the player");
	touches++;
	lastTouch = (int)(t - threads);
	return 1;
}

void AP_LogLine(const char *line) { (void)line; }

static void Drive(int x, int y, int z, int toX)
{
	player.posPrev = (Vec3){x << 8, y << 8, z << 8};
	player.posCurr = (Vec3){toX << 8, y << 8, z << 8};
	for (int i = 0; i < 3; ++i) { HostLetterTick(&threads[i]); }
}

static const int16_t placed[3][4] = {{100, 200, 300, 40}, {-100, 200, 300, 50}, {100, 200, -900, 60}};
static ctr_content_pad pad = {.physical = 5, .occupied = 1, .retail_id = -1};
static bool roomPlaces;
const ctr_content_pad *ap_content_plan_pad(int physical) { return physical == 5 ? &pad : NULL; }
const int16_t (*ap_xvenue_letter_anchors(const ctr_content_pad *p))[4] { return p && roomPlaces ? placed : NULL; }

static void TestPlaced(void)
{
	enum { LEVEL = NATIVE_TRACK_CUSTOM_ID_BASE + 2 };
	CTR_TEST_SECTION("a custom track whose letters the room places");
	game.levelID = LEVEL;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_CTR, .physical = 5, .host_level = LEVEL};
	CTR_TEST_CHECK(!ArchipelagoSession_BorrowsLetters(LEVEL) && !ArchipelagoSession_ReplacesLetters(LEVEL), "its own letters stay");
	roomPlaces = true;
	CTR_TEST_CHECK(ArchipelagoSession_BorrowsLetters(LEVEL) && ArchipelagoSession_ReplacesLetters(LEVEL), "placed letters replace them");
	CTR_TEST_CHECK(!ArchipelagoSession_OriginLetters(LEVEL), "as C, T and R");
	pad.letter_glyphs[0] = 'C';
	CTR_TEST_CHECK(ArchipelagoSession_OriginLetters(LEVEL) && !ArchipelagoSession_OriginLetters(CRASH_COVE), "or as C, N and K");
	births = 0;
	ArchipelagoSession_SpawnLetters();
	CTR_TEST_CHECK_EQ(births, 3, "three letters");
	for (int i = 0; i < 3; ++i)
	{
		CTR_TEST_CHECK(letters[i].matrix.t[0] == placed[i][0] && letters[i].matrix.t[2] == placed[i][2] && objects[i].rot.y == placed[i][3], "at the room's place");
		touches = 0;
		Drive(placed[i][0] + 400, placed[i][1], placed[i][2], placed[i][0] - 400);
		CTR_TEST_CHECK(touches >= 1, "driving through collects it");
	}
	s_ap.attempt.mode = AP_CONTENT_MODE_TROPHY;
	CTR_TEST_CHECK(!ArchipelagoSession_ReplacesLetters(LEVEL), "only in the CTR Challenge");
}

int main(void)
{
	sdata->gGT = &game;
	game.numPlyrCurrGame = 1;
	sdata->Loading.stage = LOAD_IDLE;
	game.drivers[0] = &player;
	player.instSelf = &kart;
	kart.thread = &kartThread;
	for (int i = 0; i < 3; ++i) { game.modelPtr[STATIC_C + i] = &models[i]; }
	s_ap.attached = true;
	for (int level = SLIDE_COLISEUM; level <= TURBO_TRACK; ++level)
	{
		CTR_TEST_SECTION(level == SLIDE_COLISEUM ? "Slide Coliseum" : "Turbo Track");
		game.levelID = level;
		s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_TROPHY, .host_level = level};
		births = touches = 0;
		ArchipelagoSession_SpawnLetters();
		CTR_TEST_CHECK_EQ(births, 0, "a Trophy Race has no letters");
		s_ap.attempt.mode = AP_CONTENT_MODE_CTR;
		CTR_TEST_CHECK(!ArchipelagoSession_BorrowsLetters(CRASH_COVE), "another track keeps its own letters");
		ArchipelagoSession_SpawnLetters();
		CTR_TEST_CHECK_EQ(births, 3, "C, T and R");
		for (int i = 0; i < 3; ++i)
		{
			const short *at = AP_TRIAL_LETTER_POS[level - SLIDE_COLISEUM][i];
			CTR_TEST_CHECK(letters[i].matrix.t[0] == at[0] && letters[i].matrix.t[1] == at[1] && letters[i].matrix.t[2] == at[2], "authored position");
			touches = 0;
			Drive(at[0] + 400, at[1], at[2], at[0] + 200);
			CTR_TEST_CHECK_EQ(touches, 0, "passing beside a letter");
			Drive(at[0] + 400, at[1], at[2], at[0] - 400);
			CTR_TEST_CHECK(touches == 1 && lastTouch == i, "driving through at speed collects that letter");
			game.gameMode1 = START_OF_RACE;
			Drive(at[0], at[1], at[2], at[0]);
			game.gameMode1 = 0;
			CTR_TEST_CHECK_EQ(touches, 1, "nothing is collected before the start");
		}
	}
	TestPlaced();
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_CTR, .host_level = TURBO_TRACK};
	game.levelID = TURBO_TRACK;
	game.modelPtr[STATIC_T] = NULL;
	births = 0;
	ArchipelagoSession_SpawnLetters();
	CTR_TEST_CHECK(s_ap.challengeError != NULL, "a missing model is reported");
	return CtrTest_Summary();
}
