// The update screen and its settings file, with the updater itself as a double.
// That one has its own tests in the native client (tools/test-update-core.cpp).
#include <shared/ctr_test_scratch.h>
#include <common.h>
#include <unistd.h>
#include <game/230/menu-helpers/MM_FullScreenMenu.c>
s32 DecalFont_GetLineWidth(char *text, s16 font) { (void)font; return (s32)strlen(text) * 8; }
#include <ap_update.h>

static struct GamepadSystem pads;
static struct GameTracker game;
static struct DB buffer;
struct sData sdata_static;
struct Data data;
static char drawnTitle[80], drawnNote[80], checkedTag[40], checkedSkip[40];
static int drawnRows, status, checks, downloads, cancels, applies, relaunches, confirms, released, applyResult = 1;
static bool enabled, soloBusy;
static const char *version = "1.2.0";
void RECTMENU_ClearInputAndTaps(void) { pads.gamepad[0].buttonsTapped = 0; }
int OtherFX_Play(u32 id, int mode) { (void)id; (void)mode; return 0; }
#define FullScreenMenu_DrawSectionScreen(title, rows, scroll, n, i, x, g, ot) \
	do { snprintf(drawnTitle, sizeof(drawnTitle), "%s", title); drawnRows = (n); (void)(rows); (void)(ot); CTR_TEST_CHECK((i) < (n), "a row is selected"); } while (0)
#define FullScreenMenu_DrawPrompt(text, ot) ((void)snprintf(drawnNote, sizeof(drawnNote), "%s", text))
#define exit(code) ((void)++exits)
static int exits;
#include <game/230/MM_ArchipelagoUpdate.c>
#include <platform/archipelago_update.c>
#undef exit

int ap_update_enabled(void) { return enabled; }
void ap_update_set_asset_dir(const char *dir) { (void)dir; }
void ap_update_set_base_dir(const char *dir) { (void)dir; }
static int startup;
int ap_update_startup(const char *tag) { (void)tag; return startup; }
void ap_update_confirm_started(void) { confirms++; }
void ap_update_check_start(const char *tag, const char *skip)
{
	checks++;
	snprintf(checkedTag, sizeof(checkedTag), "%s", tag);
	snprintf(checkedSkip, sizeof(checkedSkip), "%s", skip);
}
int ap_update_status(char *tag, int size, int *permille)
{
	if (tag) { snprintf(tag, size, "v1.3.0"); }
	if (permille) { *permille = 420; }
	return status;
}
void ap_update_detail(char *out, int size) { snprintf(out, size, "test"); }
void ap_update_download_start(void) { downloads++; status = AP_UPD_DOWNLOADING; }
void ap_update_cancel(void) { cancels++; status = AP_UPD_OFFER; }
void ap_update_dismiss(void) { status = AP_UPD_NONE; }
int ap_update_solo_busy(void) { return soloBusy; }
int ap_update_apply(void) { applies++; if (applyResult > 0) { status = AP_UPD_INSTALLED; } return applyResult; }
int ap_update_relaunch(void) { return relaunches++ == 0; }
void ArchipelagoLink_Release(void) { released++; }
static bool secondWindow, otherWindow;
bool ArchipelagoLink_First(void) { return !secondWindow; }
bool ArchipelagoLink_Alone(void) { return !secondWindow && !otherWindow; }
void AP_LogLine(const char *msg) { (void)msg; }
const char *NativeAssets_GetAssetDir(void) { return "assets"; }
const char *NativeAssets_GetBaseDir(void) { return "."; }
const char *NativeBuildInfo_GetVersion(void) { return version; }

static struct RectMenu title;

static void Launch(int found)
{
	memset(&s_update, 0, sizeof(s_update));
	s_updateLater = false;
	checks = 0;
	status = AP_UPD_IDLE;
	startup = found;
	*checkedTag = *checkedSkip = 0;
	ArchipelagoUpdate_Startup();
}

static bool Open(void)
{
	sdata->ptrDesiredMenu = NULL;
	title.rowSelected = 3;
	return MM_APUpdate_Open(&title);
}

static void Press(u32 button)
{
	for (int frame = 0; frame < 2; frame++)
	{
		sdata->frameCounter++;
		pads.gamepad[0].buttonsTapped = frame ? button : 0; // the first frame only draws
		APUpdate_Menu(&s_updateMenu);
	}
	pads.gamepad[0].buttonsTapped = 0;
}

static bool Closed(void) { return sdata->ptrDesiredMenu == &title && title.rowSelected == 3; }

int main(void)
{
	char folder[] = "/tmp/ap-update-XXXXXX";
	sdata->gGT = &game;
	sdata->gGamepads = &pads;
	game.backBuffer = &buffer;
	CTR_TEST_CHECK(mkdtemp(folder) && !chdir(folder), "an empty game folder");

	Launch(0);
	CTR_TEST_CHECK(!checks && !ArchipelagoUpdate_Enabled() && !Open(), "a build without a release line never asks");
	enabled = true;
	version = "1.2.0-dev";
	Launch(0);
	CTR_TEST_CHECK(!checks, "nor does a build between releases");
	version = "1.2.0+5.abc";
	Launch(0);
	CTR_TEST_CHECK(!checks, "with either suffix");
	version = "1.2.0";
	secondWindow = true;
	Launch(1);
	CTR_TEST_CHECK(!checks && !confirms && !ArchipelagoUpdate_Enabled(), "nor does a second window touch it");
	secondWindow = false;
	Launch(1);
	CTR_TEST_CHECK(checks == 1 && !strcmp(checkedTag, "v1.2.0") && !*checkedSkip, "a release asks once");
	ArchipelagoUpdate_Frame(false);
	CTR_TEST_CHECK_EQ(confirms, 0, "the old copy stays during the first start");
	CTR_TEST_CHECK(!Open() && confirms == 1, "and goes at the title menu");
	Open();
	CTR_TEST_CHECK_EQ(confirms, 1, "once");

	status = AP_UPD_OFFER;
	soloBusy = true;
	CTR_TEST_CHECK(!Open(), "Play Solo is not interrupted");
	soloBusy = false;
	CTR_TEST_CHECK(Open() && sdata->ptrDesiredMenu == &s_updateMenu, "an offer opens the screen");
	pads.gamepad[0].buttonsTapped = BTN_CROSS;
	APUpdate_Menu(&s_updateMenu);
	CTR_TEST_CHECK(!downloads && !strcmp(drawnTitle, "NEW VERSION v1.3.0") && drawnRows == 4, "an old press starts nothing");
	Press(BTN_CROSS);
	CTR_TEST_CHECK_EQ(downloads, 1, "the player starts the download");
	Press(0);
	CTR_TEST_CHECK(!strcmp(drawnTitle, "DOWNLOADING v1.3.0") && !strcmp(drawnNote, "42 PERCENT"), "with its progress");
	Press(BTN_TRIANGLE);
	CTR_TEST_CHECK_EQ(cancels, 1, "and can stop it");
	Press(BTN_DOWN);
	Press(BTN_CROSS);
	CTR_TEST_CHECK(Closed() && !Open(), "later is not again this time");

	Launch(0);
	status = AP_UPD_READY;
	Open();
	soloBusy = true;
	Press(BTN_CROSS);
	CTR_TEST_CHECK(!applies && !strcmp(drawnNote, "STOP PLAY SOLO FIRST"), "no install under Play Solo");
	soloBusy = false;
	otherWindow = true;
	Press(BTN_CROSS);
	CTR_TEST_CHECK(!applies && !strcmp(drawnNote, "CLOSE THE OTHER GAME WINDOW FIRST"), "nor under a second window");
	otherWindow = false;
	applyResult = 0;
	Press(BTN_CROSS);
	CTR_TEST_CHECK(applies == 1 && !relaunches && !exits, "a refused install keeps this game");
	applyResult = 1;
	Press(BTN_CROSS);
	CTR_TEST_CHECK(relaunches == 1 && released == 1 && exits == 1, "an install starts the new build and ends this one");
	setenv("SteamGameId", "1", 1);
	status = AP_UPD_READY;
	Press(BTN_CROSS);
	CTR_TEST_CHECK(relaunches == 1 && exits == 1, "Steam starts the new build itself");
	Press(0);
	CTR_TEST_CHECK(!strcmp(drawnTitle, "v1.3.0 IS INSTALLED") && drawnRows == 1, "the player is told to do that");
	Press(BTN_CROSS);
	CTR_TEST_CHECK_EQ(exits, 2, "and quits here");
	unsetenv("SteamGameId");

	Launch(0);
	status = AP_UPD_FAILED_VERIFY;
	Open();
	Press(0);
	CTR_TEST_CHECK(!strcmp(drawnNote, "NOTHING WAS CHANGED"), "a bad download says so");
	Press(BTN_CROSS);
	CTR_TEST_CHECK(Closed() && status == AP_UPD_NONE, "and is over");

	status = AP_UPD_OFFER;
	Open();
	Press(BTN_DOWN);
	Press(BTN_DOWN);
	Press(BTN_CROSS);
	CTR_TEST_CHECK(Closed(), "a version can be skipped");
	Launch(0);
	CTR_TEST_CHECK(checks == 1 && !strcmp(checkedSkip, "v1.3.0"), "and stays skipped");
	status = AP_UPD_OFFER;
	Open();
	Press(BTN_UP);
	Press(BTN_CROSS);
	CTR_TEST_CHECK(Closed() && !ArchipelagoUpdate_Checks(), "checking can be turned off");
	Launch(0);
	CTR_TEST_CHECK(!checks && ArchipelagoUpdate_Enabled(), "for good");
	CTR_TEST_CHECK(ArchipelagoUpdate_SetChecks(true), "until the option turns it on");
	Launch(0);
	CTR_TEST_CHECK(checks == 1 && !strcmp(checkedSkip, "v1.3.0"), "with the skipped version kept");
	CTR_TEST_CHECK(!unlink("ap-update.txt") && !chdir("/") && !rmdir(folder), "one settings file");
	return CtrTest_Summary();
}
