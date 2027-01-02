// A room link that waits on the title screen, against a player who keeps
// pressing Cross. The menu runner, the main menu, the title transitions, the
// new-file chain, the profile page and the AP entry are the game's own. The
// link store, sound, drawing and the level loader are doubles.
#include <platform/music/native_music_catalog.h>
#include <platform/music/music_job.h>
#include <platform/music/music_stream.h>
#include <platform/music/xa/native_music_xa.h>
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/config/native_profile.h>
#include <platform/config/native_controls.h>
#include <platform/custom-tracks/native_track_preview.h>
#include <platform/native_assets.h>
#include <platform/native_audio.h>
#include <platform/native_bench.h>
#include <platform/native_build_info.h>
#include <platform/native_log.h>
#include <platform/archipelago_link.h>
#include <platform/archipelago_update.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/RECTMENU.c>
#include <game/230.c>

struct sData sdata_static;
struct sData *sdata = &sdata_static;
struct Data data;
NativeConfig g_config;
static struct GameTracker game;
static struct GamepadSystem pads;
static struct Title title;
static struct Thread thread;
static struct DB buffer;
static char *strings[2048];
static u32 ot[4096];

// The link store.
static bool waiting;
static int taken;
bool ArchipelagoLink_Waiting(void) { return waiting; }
bool ArchipelagoLink_Take(char address[AP_CARD_ADDRESS], char player[AP_CARD_PLAYER])
{
	if (!waiting) { return false; }
	waiting = false;
	++taken;
	strcpy(address, "example.invalid:1");
	strcpy(player, "TEST");
	return true;
}
int NativeBench_DemoPlayers(void) { return 1; }
void APSeedRequirements_Reset(void) {}
bool APCard_Active(void) { return false; }
enum ArchipelagoUpdateState ArchipelagoUpdate_State(void) { return AP_UPDATE_QUIET; }
void ArchipelagoUpdate_Frame(bool atMenu) { (void)atMenu; }

// The profile file.
static NativeProfileStartupStatus startup;
static int profiles;
static ConfigProfile chosen;
NativeProfileStartupStatus NativeProfile_GetStartupStatus(void) { return startup; }
ConfigLoadResult NativeProfile_GetStartupConfigResult(void) { return CONFIG_LOAD_NOT_FOUND; }
ConfigLoadResult NativeProfile_Select(ConfigProfile profile, bool apply)
{
	(void)apply;
	++profiles;
	chosen = profile;
	return CONFIG_LOAD_OK;
}
int NativeLanguageDisc_HasAnyText(void) { return true; }
void NativeConfig_Save(void) {}

// The rest of the game.
void NativeControls_CancelCapture(void) {}
s32 DecalFont_DrawMultiLine(char *str, s16 x, s16 y, s16 width, s16 font, s16 flags) { (void)str; (void)x; (void)y; (void)width; (void)font; (void)flags; return 0; }
void NativeCharacterModels_Free(struct NativeCharacterModels *models) { (void)models; }
bool APCard_Open(void) { return false; }
void LOAD_ReleaseCharacterModelCandidate(void) {}
int Widescreen_ScaleWidth(int width) { return width; }
static int loaded;
void MainRaceTrack_RequestLoad(s16 level) { loaded = level; }
void GAMEPROG_NewProfile_InsideAdv(struct AdvProgress *progress) { (void)progress; }
void GAMEPROG_ResetChaosSettings(struct ChaosSettings *settings) { (void)settings; }
b32 MainFrame_HaveAllPads(s16 players) { return players == 1; }
void CustomCupRace_Clear(struct CustomCupRaceState *state) { (void)state; }
bool NativeBench_Active(void) { return false; }
int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }
s32 RngDeadCoed(struct RngDeadCoedState *state) { (void)state; return 0; }
void RenderHistory_CameraCut(void) {}
void MainStats_ClearBattleVS(void) {}
void INSTANCE_Death(struct Instance *instance) { (void)instance; }
s32 RaceFlag_GetCanDraw(void) { return 1; }
const char *LANG_GetString(s32 id) { (void)id; return ""; }
s32 DecalFont_GetLineWidth(char *text, s16 font) { (void)text; (void)font; return 0; }
void DecalFont_DrawLineOT(char *text, s16 x, s16 y, s16 font, s16 flags, u32 *list) { (void)text; (void)x; (void)y; (void)font; (void)flags; (void)list; }
void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags) { (void)text; (void)x; (void)y; (void)font; (void)flags; }
void CTR_Box_DrawClearBox(const RECT *r, const Color *c, s32 t, u32 *list, struct PrimMem *m) { (void)r; (void)c; (void)t; (void)list; (void)m; }
void CTR_Box_DrawSolidBox(RECT *r, const Color *c, u32 *list, struct PrimMem *m) { (void)r; (void)c; (void)list; (void)m; }

static struct OverlayDATA_230 fresh;

static void Boot(NativeProfileStartupStatus status, bool link)
{
	D230 = fresh;
	memset(&sdata_static, 0, sizeof(sdata_static));
	memset(&game, 0, sizeof(game));
	memset(&pads, 0, sizeof(pads));
	memset(&g_config, 0, sizeof(g_config));
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	sdata->gGamepads = &pads;
	sdata->lngStrings = strings;
	game.backBuffer = &buffer;
	game.pushBuffer[0].ptrOT = ot;
	game.gameMode1 = MAIN_MENU;
	game.numPlyrNextGame = 1;
	game.demoCountdownTimer = TITLE_DEMO_IDLE_FRAMES;
	startup = status;
	s_profileStartupSeen = false;
	waiting = link;
	taken = profiles = 0;
	loaded = -1;
	MM_JumpTo_Title_FirstTime();
	title.t = &thread;
	D230.titleObj = &title;
	// Nothing here looks at the boxes themselves.
	MM_MENU_MAIN.state |= INVISIBLE;
}

static void Frame(u32 tap)
{
	if (sdata->frameCounter >= 1400) {
		fprintf(stderr,"stalled title state=%d menu=%d intro=%d active=%d\n",MM_TITLE_MENU_STATE, MM_MENU_MAIN.state,MM_TITLE_INTRO_FRAME,sdata->ptrActiveMenu==&MM_MENU_MAIN);
		exit(98);
	}
	pads.gamepad[0].buttonsTapped = pads.gamepad[0].buttonsHeldCurrFrame = tap;
	pads.anyoneHeldCurr = tap;
	// The title thread: a button skips the intro and is used up by that.
	if (sdata->ptrActiveMenu == &MM_MENU_MAIN && MM_TITLE_INTRO_FRAME <= TITLE_INTRO_END_FRAME)
	{
		if (tap) { pads.gamepad[0].buttonsTapped = 0; MM_Title_SkipIntro(); }
		else { MM_TITLE_INTRO_FRAME++; }
	}
	RECTMENU_RunTick(&game);
	sdata->frameCounter++;
}
static bool AtSlots(void) { return sdata->ptrDesiredMenu == &s_apMenu || sdata->ptrActiveMenu == &s_apMenu; }
// Another way out of the title was taken.
static bool Elsewhere(void) { return MM_TITLE_MENU_STATE == TITLE_MENU_STATE_EXITING && MM_DESIRED_MENU_INDEX != MM_EXIT_ROUTE_ARCHIPELAGO; }
static bool Left(void) { return AtSlots() || loaded >= 0 || (sdata->ptrDesiredMenu && sdata->ptrDesiredMenu != &MM_MENU_MAIN && sdata->ptrDesiredMenu != &s_profileMenu); }

static void Until(enum TitleMenuState state)
{
	for (int i = 0; i < 400 && MM_TITLE_MENU_STATE != state; ++i) { Frame(0); }
	CTR_TEST_CHECK_EQ(MM_TITLE_MENU_STATE, state, "the title reached the state under test");
}

static bool Clean(void)
{
	return AtSlots() && taken == 1 && loaded < 0 && !(game.gameMode1 & (ADVENTURE_MODE | TIME_TRIAL | ARCADE_MODE | BATTLE_MODE)) &&
	       !(MM_MENU_MAIN.state & (ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY));
}

// Cross every `period` frames from a cold start.
static bool Mash(NativeProfileStartupStatus status, int period, int phase)
{
	Boot(status, true);
	for (int i = 0; i < 900 && !Left(); ++i) { Frame(i % period == phase ? BTN_CROSS_one : 0); }
	return Clean();
}

static void Mashing(void)
{
	int lost = 0, lostSaved = 0, runs = 0, unchosen = 0;
	for (int period = 2; period <= 12; ++period)
	{
		for (int phase = 0; phase < period; ++phase, ++runs)
		{
			lost += !Mash(PROFILE_STARTUP_NO_PROFILE, period, phase);
			unchosen += profiles != 1 || chosen != CONFIG_PROFILE_VANILLA;
			lostSaved += !Mash(PROFILE_STARTUP_READY, period, phase);
		}
	}
	printf("  %d rhythms: %d lost without a profile, %d with one\n", runs, lost, lostSaved);
	CTR_TEST_CHECK_EQ(lost, 0, "first boot: Cross never replaces the waiting link");
	CTR_TEST_CHECK_EQ(lostSaved, 0, "later boot: Cross never replaces the waiting link");
	CTR_TEST_CHECK_EQ(unchosen, 0, "the profile page still takes the player's choice, once");
}

// One row confirmed on one frame of a transition, then Cross again.
static void Window(const char *name, enum TitleMenuState state)
{
	int lost = 0, tries = 0;
	for (int row = 0; row < 9; ++row)
	{
		for (int frame = 0; frame < MM_TITLE_TRANSITION_DURATION; ++frame, ++tries)
		{
			Boot(PROFILE_STARTUP_READY, true);
			Frame(0);
			Frame(BTN_CROSS_one); // Skip the logo before testing a menu press.
			Until(state == TITLE_MENU_STATE_INTRO ? TITLE_MENU_STATE_INTRO : TITLE_MENU_STATE_EXITING);
			if (state == TITLE_MENU_STATE_INTRO) { while (MM_MENU_MAIN.state & DISABLE_INPUT_ALLOW_FUNCPTRS) { Frame(0); } }
			if (state == TITLE_MENU_STATE_RETURNING)
			{
				MM_JumpTo_Title_Returning();
				MM_MENU_MAIN.state |= INVISIBLE;
			}
			for (int i = 0; i < frame; ++i) { Frame(0); }
			MM_MENU_MAIN.rowSelected = (s16)row;
			Frame(BTN_CROSS_one);
			// Stop at any other choice: the next Cross on QUIT would end this test.
			for (int i = 0; i < 200 && !Left() && !Elsewhere() && !(MM_MENU_MAIN.state & DRAW_NEXT_MENU_IN_HIERARCHY); ++i) { Frame(i % 3 ? 0 : BTN_CROSS_one); }
			lost += !Clean();
		}
	}
	printf("  %s: %d of %d confirms lost the link\n", name, lost, tries);
	CTR_TEST_CHECK_EQ(lost, 0, name);
}

static void Ordinary(void)
{
	Boot(PROFILE_STARTUP_READY, false);
	Frame(0);
	Frame(BTN_CROSS_one);
	while (MM_MENU_MAIN.state & DISABLE_INPUT_ALLOW_FUNCPTRS) { Frame(0); }
	Frame(BTN_CROSS_one);
	CTR_TEST_CHECK(MM_TITLE_MENU_STATE == TITLE_MENU_STATE_INTRO && MM_MENU_MAIN.ptrNextBox_InHierarchy == &MM_MENU_ADVENTURE,
	               "no link: Adventure opens while the menu slides in");
	for (int i = 0; i < 60 && loaded < 0; ++i) { Frame(i % 3 ? 0 : BTN_CROSS_one); }
	CTR_TEST_CHECK_EQ(loaded, ADVENTURE_GARAGE, "no link: New goes to the garage");

	Boot(PROFILE_STARTUP_READY, false);
	Frame(BTN_CROSS_one);
	Until(TITLE_MENU_STATE_IN_MENU);
	MM_MENU_MAIN.rowSelected = 1;
	Frame(BTN_CROSS_one);
	for (int i = 0; i < 60 && !Left(); ++i) { Frame(0); }
	CTR_TEST_CHECK(AtSlots() && !taken, "no link: the Archipelago row opens the slots");

	// A choice made before the link came is finished, and the link stays.
	Boot(PROFILE_STARTUP_READY, false);
	Frame(BTN_CROSS_one);
	Until(TITLE_MENU_STATE_IN_MENU);
	MM_MENU_MAIN.rowSelected = 2;
	Frame(BTN_CROSS_one);
	waiting = true;
	// Character select itself needs the whole roster, so stop just before it.
	for (int i = 0; i < MM_TITLE_TRANSITION_DURATION - 2; ++i) { Frame(i % 3 ? 0 : BTN_CROSS_one); }
	CTR_TEST_CHECK(MM_TITLE_MENU_STATE == TITLE_MENU_STATE_EXITING && MM_DESIRED_MENU_INDEX == MM_EXIT_ROUTE_CHARACTER_SELECT &&
	               (game.gameMode1 & TIME_TRIAL) && waiting && !taken, "Time Trial chosen first keeps its way out, and the link waits");
}

static void Submenu(void)
{
	Boot(PROFILE_STARTUP_READY, false);
	Frame(BTN_CROSS_one);
	Until(TITLE_MENU_STATE_IN_MENU);
	Frame(BTN_CROSS_one);
	waiting = true;
	for (int i = 0; i < 30; ++i) { Frame(0); }
	CTR_TEST_CHECK((MM_MENU_MAIN.state & DRAW_NEXT_MENU_IN_HIERARCHY) && waiting && !Left(), "a link leaves an open submenu alone");
	Frame(BTN_TRIANGLE);
	for (int i = 0; i < 60 && !Left(); ++i) { Frame(0); }
	CTR_TEST_CHECK(AtSlots() && taken == 1, "backing out of the submenu opens the link");
}

static void Cancelled(void)
{
	Boot(PROFILE_STARTUP_READY, true);
	Frame(0);
	Frame(BTN_CROSS_one);
	while (MM_MENU_MAIN.state & DISABLE_INPUT_ALLOW_FUNCPTRS) { Frame(0); }
	Frame(BTN_CROSS_one);
	waiting = false; // expired, or taken back
	Frame(0);
	MM_MENU_MAIN.rowSelected = 0;
	Frame(BTN_CROSS_one);
	CTR_TEST_CHECK(MM_MENU_MAIN.ptrNextBox_InHierarchy == &MM_MENU_ADVENTURE, "a cancelled link gives the menu back at once");

	Boot(PROFILE_STARTUP_READY, true);
	Until(TITLE_MENU_STATE_EXITING);
	waiting = false;
	for (int i = 0; i < 60 && !Left(); ++i) { Frame(i % 3 ? 0 : BTN_CROSS_one); }
	CTR_TEST_CHECK(AtSlots() && !taken && !s_apMenuState.linked, "a link that expires on the way opens the plain slots");
}

int main(void)
{
	setbuf(stdout, NULL);
	fresh = D230;
	for (int i = 0; i < (int)len(strings); ++i) { strings[i] = ""; }
	CTR_TEST_SECTION("room link against Cross");
	Mashing();
	Window("a confirm while the menu slides in keeps the link", TITLE_MENU_STATE_INTRO);
	Window("a confirm while the title leaves for the slots keeps the link", TITLE_MENU_STATE_EXITING);
	Window("a confirm while the menu comes back keeps the link", TITLE_MENU_STATE_RETURNING);
	CTR_TEST_SECTION("everything else");
	Ordinary();
	Submenu();
	Cancelled();
	return CtrTest_Summary();
}
