#include <common.h>
#include <stdio.h>
#include <ctr_menu_scrollbar.h>
#include <ctr_menu_ux.h>
#include <platform/native_menu.h>
#include <ctr_menu_pages.h>
#include <ctr_options_help.h>
#include <platform/native_renderer.h> // NativeRenderer_CaptureWindowGeometry, ahead of the NativeConfig_Save calls below
#include <platform/native_controls.h> // the Controls page (MM_ControlsConfig.c)
#ifdef CTR_AP_LAP_UPLOAD
#include "../../ap/ap_lap_upload.h"
#include "../../ap/ap_logic_reports.h"
#endif
#ifdef CTR_AP
// Platform_InputRawGamepadButtons: physical-pad-only button mask, used by the
// connection manager's controller commit / cancel (not in common.h's platform set).
#include <platform/native_input.h>
#include "../../ap/ap_race_attempt_logic.h"
#include "../../ap/ap_net.h"
#if !defined(CTR_AP_AUTHORING)
#include "../../ap/ap_save_room.h"
static int s_settingsRoomRow = -1;
static struct RectMenu *s_roomReturn;
static int s_roomEditing;
static int s_roomDraftOnly;
static void SaveRoom_PickSolo(const char *id, const char *name, const char *seed);
#endif
#include "../../ap/ap_boxes.h"             // AP_Boxes_ColourRowState: the Item Box Colours row
#include "../../ap/ap_box_colour_logic.h"  // AP_BOX_COLOUR_ROW_SEED_OFF
#include "../../ap/ap_looks.h"            // Joe Look row (character looks, JL2)
#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_assets.h>
#include <platform/native_custom_track_manager.h>
#include "../../ap/ap_seed_content.h" // Current Seed (#133 PR 7)
#ifndef CTR_AP_AUTHORING
// The player client: its xdelta importer opens on the Custom Tracks Import tab
// and installs into the shared track store.
#define MM_IMPORT_PLAYER
#endif
#if defined(CTR_CUSTOM_PACKAGES) && !defined(CTR_AP_AUTHORING)
// The player client: one Custom Tracks page (Library, This Seed, Import) in
// place of Custom Content and Track Library (0.3.0-alpha2, MM_CustomTracks.c).
#define MM_CUSTOM_TRACKS_SCREEN
#endif
#ifdef CTR_CUSTOM_PACKAGES
// The package library: the Track Manager on the Custom Content page of the
// box authoring download, the Custom Tracks page in the player client.
#include <stdlib.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_custom_package.h>
#include <platform/native_custom_offline.h>
#include <platform/native_saphi_catalogue.h>
#include "MM_CustomText.c"
#endif
#endif
#elif defined(CTR_CUSTOM_PACKAGES)
// The authoring client without Archipelago: the same package library and
// Saphi Track Manager as the box authoring download, on a Custom Content page.
#include <stdlib.h>
#include <platform/native_input.h> // Platform_InputRawGamepadButtons
#include <platform/native_assets.h>
#include <platform/native_custom_track_manager.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_custom_package.h>
#include <platform/native_custom_offline.h>
#include <platform/native_saphi_catalogue.h>
#include "MM_CustomText.c"
#endif

// Controller commit / cancel for text entry, on physical pads only: the
// connection manager (AP) and the Track Manager search box (packages). Why the
// pad buffer cannot be used is explained above MM_ConfigProc_Connection.
#if defined(CTR_AP) || defined(CTR_CUSTOM_PACKAGES)
#define CONN_PAD_COMMIT (RAW_BTN_CROSS | RAW_BTN_CIRCLE)
#define CONN_PAD_CANCEL (RAW_BTN_TRIANGLE | RAW_BTN_START)
#endif

// In-game options menu. Ported from thecodingbob/ctr-native (branch
// modularize-improve-config): a two-level RectMenu proc -- a section selector,
// then the entries within the chosen section. Reads/writes g_config; persists to
// config.ini on exit via NativeConfig_Save. The row arrays below extend the main
// menu with an OPTIONS row (string 0x0E == LNG_OPTIONS) and are pointed at by
// MM_MenuProc_Main.

// Row arrays with CONFIG entry at bottom, used by MM_MenuProc_Main. QUIT (#211)
// is appended last, after OPTIONS, reusing LNG_QUIT (0x003) -- already proven as
// a MenuRow stringIndex elsewhere (e.g. game/225.c's battle pause row) rather
// than a title-only string -- so no new label is minted.
//
// The AP player client adds PLAY SOLO (#89, decision 30) just above OPTIONS,
// with its own string slot (AP_LNG_PLAY_SOLO). It opens the same Play Solo
// pages as Options > Connection > Play Solo. The box authoring download and
// the build without Archipelago keep the rows below.
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
struct MenuRow s_rowsMainMenuBasicConfig[] = {
	{0x4C, 0, 1, 0, 0},
	{0x4D, 0, 2, 1, 1},
	{0x4E, 1, 3, 2, 2},
	{0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4},
	{0x51, 4, 6, 5, 5},
	{AP_LNG_PLAY_SOLO, 5, 7, 6, 6},
	{0x0E, 6, 8, 7, 7},
	{LNG_QUIT, 7, 8, 8, 8},
	{-1},
};

struct MenuRow s_rowsMainMenuWithSBConfig[] = {
	{0x4C, 0, 1, 0, 0},
	{0x4D, 0, 2, 1, 1},
	{0x4E, 1, 3, 2, 2},
	{0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4},
	{0x51, 4, 6, 5, 5},
	{0x234, 5, 7, 6, 6},
	{AP_LNG_PLAY_SOLO, 6, 8, 7, 7},
	{0x0E, 7, 9, 8, 8},
	{LNG_QUIT, 8, 9, 9, 9},
	{-1},
};
#else
struct MenuRow s_rowsMainMenuBasicConfig[] = {
	{0x4C, 0, 1, 0, 0},
	{0x4D, 0, 2, 1, 1},
	{0x4E, 1, 3, 2, 2},
	{0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4},
	{0x51, 4, 6, 5, 5},
	{0x0E, 5, 7, 6, 6},
	{LNG_QUIT, 6, 7, 7, 7},
	{-1},
};

struct MenuRow s_rowsMainMenuWithSBConfig[] = {
	{0x4C, 0, 1, 0, 0},
	{0x4D, 0, 2, 1, 1},
	{0x4E, 1, 3, 2, 2},
	{0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4},
	{0x51, 4, 6, 5, 5},
	{0x234, 5, 7, 6, 6},
	{0x0E, 6, 8, 7, 7},
	{LNG_QUIT, 7, 8, 8, 8},
	{-1},
};
#endif

static void MM_MenuProc_Config(struct RectMenu *menu);

// Page lookup built from g_configEntries at first use. A "section" in this menu
// is a page from include/ctr_menu_pages.h, not a config.ini [section]: the page
// table decides where a row is shown, the entry's section where it is saved.
// Audio and State stay config-file-only (see CTR_MenuSectionHidden).
static int s_sectionRows[CTR_MENU_PAGE_CAP][CTR_MENU_PAGE_ROW_CAP];
static int s_sectionCount[CTR_MENU_PAGE_CAP];
static const char *s_sectionName[CTR_MENU_PAGE_CAP];
static int s_numSections = 0;
#if (defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)) || defined(CTR_CUSTOM_PACKAGES)
static int s_customContentSection = -1;
#endif
#ifdef CTR_CUSTOM_PACKAGES
static int s_trackLibrarySection = -1;
#endif

static void BuildSectionMap(void)
{
	s_numSections = CTR_MenuBuildPages(g_configEntries, g_numConfigEntries,
		s_sectionName, s_sectionRows, s_sectionCount);
#if (defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)) || defined(CTR_CUSTOM_PACKAGES)
	s_customContentSection = s_numSections;
	s_sectionCount[s_numSections] = 0;
#ifdef MM_CUSTOM_TRACKS_SCREEN
	s_sectionName[s_numSections] = "Custom Tracks";
#else
	s_sectionName[s_numSections] = "Custom Content";
#endif
	s_numSections++;
#endif
#ifdef MM_CUSTOM_TRACKS_SCREEN
	// The player client: the Custom Tracks page owns the library too.
	s_trackLibrarySection = -1;
#elif defined(CTR_CUSTOM_PACKAGES)
	s_trackLibrarySection = s_customContentSection;
#endif
}

// Row `row` of page `sec`.
static const ConfigEntry *Section_Entry(int sec, int row)
{
	return &g_configEntries[s_sectionRows[sec][row]];
}

static int s_currentSection = -1; // -1 = section selector, 0+ = submenu

// Compact spacing keeps all current options visible above the help footer.
#define CONFIG_PAGE_WINDOW CTR_MENU_PAGE_VISIBLE_ROWS
static int s_configTop;
static void Config_KeepInView(int selected, int pageRows)
{
	if (selected < s_configTop)
		s_configTop = selected;
	if (selected >= s_configTop + CONFIG_PAGE_WINDOW)
		s_configTop = selected - CONFIG_PAGE_WINDOW + 1;
	if (s_configTop > pageRows - CONFIG_PAGE_WINDOW)
		s_configTop = pageRows - CONFIG_PAGE_WINDOW;
	if (s_configTop < 0)
		s_configTop = 0;
}

// Row geometry and option-row helpers shared with the Controls page
// (MM_ControlsConfig.c, ported from CTR Native Expanded by thecodingbob, PR 54
// and PR 70). The values are the ones every page of this menu already uses.
#define CONFIG_TITLE_Y     0x18
#define CONFIG_ROW_START_Y 0x3C
#define CONFIG_ROW_SPACING 0x0E
#define CONFIG_LABEL_X     0x38
#define CONFIG_VALUE_X     0x1DC
// Visible rows on a scrolling Controls screen, using its own spacing.
#define CONFIG_MAX_VISIBLE_ROWS 10
// The slim scroll bar every scrolling menu list draws on its right edge (A4-36).
// The track is the row highlight's blue, the thumb the white of the volume
// slider's bar, both from the existing menu palette. Nothing is drawn unless
// `total` rows do not fit in `visible`; `top` is the first row shown.
#define CTR_SCROLLBAR_W 4
#define CTR_SCROLLBAR_MIN_THUMB 8
static void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot)
{
	int thumbY, thumbH;
	if (!CTR_ScrollBarThumb(total, visible, top, h, CTR_SCROLLBAR_MIN_THUMB, &thumbY, &thumbH))
		return;
	RECT track = {x, y, CTR_SCROLLBAR_W, h};
	CTR_Box_DrawClearBox(&track, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
	RECT thumb = {x, y + thumbY, CTR_SCROLLBAR_W, thumbH};
	CTR_Box_DrawSolidBox(&thumb, *(Color *)(data.Options_VolumeSlider_Colors + 0xc), ot);
}

// The Options page: beside the nine rows, right of the row highlight.
static void Config_DrawScrollBar(int top, int pageRows, uint32_t *ot)
{
	CTR_MenuDrawScrollBar(0x1EA, CTR_MenuOptionRowY(pageRows, 0) - 2,
	                      CONFIG_PAGE_WINDOW * CTR_MenuOptionRowSpacing(pageRows), pageRows,
	                      CONFIG_PAGE_WINDOW, top, ot);
}

// Frames a held Left/Right waits before it steps again (Config_UpdateSlider's cadence).
#define CONFIG_STEP_REPEAT_FRAMES 3

static void Config_DrawOptionHighlight(uint32_t *ot, int y)
{
	RECT sel = {0x24, y - 2, 0x1C8, 0x0C};
	CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
}

static void Config_DrawRowHighlight(uint32_t *ot, int y)
{
	RECT sel = {0x30, y - 2, 0x1B0, 0x0C};
	CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
}

// True when a held direction should step this frame. Takes the button mask rather than a
// pad, because a screen may answer for more than one player and each has its own mask.
static bool Config_OptionStepDue(int held, int direction)
{
	const int button = (direction < 0) ? BTN_LEFT : BTN_RIGHT;

	if ((held & button) == 0)
		return false;

	return (sdata->frameCounter % CONFIG_STEP_REPEAT_FRAMES) == 0;
}

// Applies one clamped step. Reports whether the value moved, so a caller can commit only on
// a real change instead of once per frame while a direction is held.
static bool Config_OptionStep(int *value, int direction, int min, int max, int step)
{
	const int before = *value;
	int wanted = before + (direction * step);

	if (wanted < min)
		wanted = min;
	else if (wanted > max)
		wanted = max;

	*value = wanted;
	return *value != before;
}

// A numeric option's value in the shared value column, as a percentage.
static void Config_DrawPercent(int percent, int y, uint32_t *ot)
{
	char text[8];

	snprintf(text, sizeof(text), "%d%%", percent);
	DecalFont_DrawLineOT(text, CONFIG_VALUE_X, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
}

static int Config_IsControlsSection(int sec)
{
	return sec >= 0 && sec < s_numSections && strcmp(s_sectionName[sec], CTR_MENU_PAGE_CONTROLS) == 0;
}

static void Config_DrawHelpLines(const char *first, const char *second, uint32_t *ot)
{
	DecalFont_DrawLineOT((char *)first, 0x100, 0xB8, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
	if (second && second[0])
		DecalFont_DrawLineOT((char *)second, 0x100, 0xC6, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
}

static void Config_DrawHelp(const char *key, uint32_t *ot)
{
	const CtrOptionsHelp *help = CTR_OptionsHelpFor(key);
	if (help)
		Config_DrawHelpLines(help->first, help->second, ot);
}

#include "MM_ControlsConfig.c"

struct RectMenu g_configMenu = {
	.stringIndexTitle = -1,
	.state = EXECUTE_FUNCPTR | DISABLE_INPUT_ALLOW_FUNCPTRS,
	.funcPtr = MM_MenuProc_Config,
};

static struct RectMenu *s_configParent;
static struct RectMenu *s_configChild;
#ifdef CTR_AP
static int s_configDifficultyEdited;
#endif

static int Config_FromHub(void)
{
	return s_configParent == &data.menuAdvHub;
}

static int Config_HubSectionLocked(int sec)
{
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS) && !defined(MM_CUSTOM_TRACKS_SCREEN)
	return Config_FromHub() && sec == s_customContentSection;
#else
	(void)sec;
	return 0;
#endif
}

void MM_ConfigOpen(struct RectMenu *parent)
{
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	s_settingsRoomRow = -1;
	s_roomReturn = NULL;
	s_roomDraftOnly = 0;
#endif
	s_configParent = parent;
	s_configChild = NULL;
#ifdef CTR_AP
	s_configDifficultyEdited = 0;
#endif
	s_currentSection = -1;
	s_configTop = 0;
	g_configMenu.rowSelected = 0;
	sdata->ptrDesiredMenu = &g_configMenu;
}

static void Config_OpenChild(struct RectMenu *child)
{
	s_configChild = child;
	sdata->ptrDesiredMenu = child;
}

int MM_ConfigIsChild(const struct RectMenu *child)
{
	return s_configChild != NULL && s_configChild == child;
}

int MM_ConfigReturnFromChild(struct RectMenu *child)
{
	if (s_configChild != child)
		return 0;
	s_configChild = NULL;
	sdata->ptrDesiredMenu = &g_configMenu;
	return 1;
}

int MM_ConfigOwnsPauseInput(void)
{
	return sdata->ptrActiveMenu == &g_configMenu || sdata->ptrDesiredMenu == &g_configMenu;
}

static void Config_Close(void)
{
#ifdef CTR_AP_LAP_UPLOAD
	AP_LapUpload_AbandonSelection();
#endif
	NativeRenderer_CaptureWindowGeometry();
	NativeConfig_Save();
	NativeControls_Save();
#ifdef CTR_AP
	if (!Config_FromHub() || s_configDifficultyEdited)
		AP_AiDifficultyCommit();
#endif
	sdata->ptrDesiredMenu = Config_FromHub() ? MainFreeze_GetMenuPtr() : &D230.menuMainMenu;
	s_configParent = NULL;
	RECTMENU_ClearInput();
}

static void Config_UpdateSlider(const struct GamepadBuffer *pad, const int rowSelected,
                              const int localRow, int *value, const int min, const int max, const int step)
{
	if (rowSelected != localRow)
		return;
	const int held = pad->buttonsHeldCurrFrame;
	if ((held & BTN_LEFT) != 0 && (sdata->frameCounter % 3) == 0)
	{
		*value -= step;
		if (*value < min) *value = min;
	}
	if ((held & BTN_RIGHT) != 0 && (sdata->frameCounter % 3) == 0)
	{
		*value += step;
		if (*value > max) *value = max;
	}
}

// AI-difficulty preset ladder (CFG_ENUM). The values are the engine's internal
// difficulty scale: 0 keeps vanilla dynamic (trophy-based) scaling; the rest are
// the fixed presets from the reference difficulty menu. The raw value is what gets
// stored + synced, so an out-of-ladder value from slot_data still applies as-is;
// the menu only snaps to the nearest entry for display and left/right stepping.
#include "../../ap/ap_ai_difficulty.h"

// Aspect-ratio preset ladder (CFG_ENUM), ported from thecodingbob/ctr-native
// (branch widescreen-option). 0 = 4:3 (vanilla), 1 = 16:9, 2 = 16:10,
// 3 = 21:9. The raw value is what gets stored; the menu snaps out-of-ladder
// values to the nearest preset for display and stepping, same as AI difficulty.
static const int   s_aspectValues[] = {0, 1, 2, 3};
static const char *s_aspectNames[]  = {"4:3", "16:9", "16:10", "21:9"};
#define ASPECT_COUNT ((int)(sizeof(s_aspectValues) / sizeof(s_aspectValues[0])))

// Render-scale ladder (CFG_ENUM). Values are the raw modes the renderer
// consumes (include/platform/native_render_scale.h): 1 = shipped PSX raster
// and VRAM presentation, 2/3/4 = fixed multiples, 0 = window-sized raster.
// Ladder order runs ORIGINAL -> 4X -> NATIVE so stepping right means
// "sharper"; the raw value is what gets stored, and out-of-ladder hand edits
// render and step as ORIGINAL (the renderer clamps them the same way).
static const int   s_renderScaleValues[] = {1, 2, 3, 4, 0};
static const char *s_renderScaleNames[]  = {"ORIGINAL", "2X", "3X", "4X", "NATIVE"};
#define RENDER_SCALE_COUNT ((int)(sizeof(s_renderScaleValues) / sizeof(s_renderScaleValues[0])))

// VSync ladder (CFG_ENUM), see include/platform/native_vsync.h for the raw
// values (NATIVE_VSYNC_OFF/ON/ADAPTIVE) and how they map to the SDL swap
// interval. Stored as the raw option value; an out-of-ladder hand edit
// renders and steps as Off, the safe default.
static const int   s_vsyncValues[] = {0, 1, 2};
static const char *s_vsyncNames[]  = {"OFF", "ON", "ADAPTIVE"};
#define VSYNC_COUNT ((int)(sizeof(s_vsyncValues) / sizeof(s_vsyncValues[0])))

static int Vsync_Index(int value)
{
	for (int i = 0; i < VSYNC_COUNT; i++)
		if (s_vsyncValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as OFF
}

static int RenderScale_Index(int value)
{
	for (int i = 0; i < RENDER_SCALE_COUNT; i++)
		if (s_renderScaleValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as ORIGINAL
}

static int Aspect_Index(int value)
{
	for (int i = 0; i < ASPECT_COUNT; i++)
		if (s_aspectValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as 4:3
}

#ifdef CTR_AP
// Leave a saved legacy ANY HIT value intact until the player edits it,
// because it still selects the legacy fall-and-hit send mask.
static const int s_dlinkValues[] = {-1, CTR_DL_OFF, CTR_DL_MASK_RESET, CTR_DL_RACE_LOSS, CTR_DL_WEAPON_HIT};
static const char *const s_dlinkNames[] = {"SEED", "OFF", "MASK RESET", "RACE LOSS", "WEAPON HIT"};
#define DLINK_COUNT ((int)(sizeof(s_dlinkValues) / sizeof(s_dlinkValues[0])))

// DeathLink send trigger rows (CFG_ENUM): follow the seed / force off / force on.
static const int   s_dlSendValues[] = {-1, 0, 1};
static const char *s_dlSendNames[]  = {"SEED", "OFF", "ON"};
#define DLSEND_COUNT ((int)(sizeof(s_dlSendValues) / sizeof(s_dlSendValues[0])))

// Race type menu (#208, decision 15): follow the seed / always / productive.
// 1 and 0 are the AP_RS_SELECTOR_ALWAYS / AP_RS_SELECTOR_PRODUCTIVE values;
// AP_RaceTypeSelectorSetting reads the row at every plan pad entry.
static const int   s_raceMenuValues[] = {-1, 1, 0};
static const char *s_raceMenuNames[]  = {"SEED", "ALWAYS", "ONLY IF USEFUL"};
#define RACEMENU_COUNT ((int)(sizeof(s_raceMenuValues) / sizeof(s_raceMenuValues[0])))

// Boss Music (A4-61): the boss banks / the venue's own music in boss races and
// boss cup legs. 0 and 1 are AP_BOSS_MUSIC_BOSS_THEME / AP_BOSS_MUSIC_TRACK
// (ap/ap_boss_music_logic.h); Music_AsyncParseBanks reads the row at every
// level load, so a change applies to the next race.
static const int   s_bossMusicValues[] = {0, 1};
static const char *s_bossMusicNames[]  = {"BOSS THEME", "TRACK"};
#define BOSSMUSIC_COUNT ((int)(sizeof(s_bossMusicValues) / sizeof(s_bossMusicValues[0])))

static int BossMusic_Index(int value)
{
	for (int i = 0; i < BOSSMUSIC_COUNT; i++)
		if (s_bossMusicValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as BOSS THEME
}

static int RaceMenu_Index(int value)
{
	for (int i = 0; i < RACEMENU_COUNT; i++)
		if (s_raceMenuValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as SEED
}

// Sustained-trap comfort window. Zero is stored for Full race so config.ini
// remains readable and the scheduler does not need a magic large duration.
static const int   s_trapDurationValues[] = {10, 15, 20, 25, 30, 45, 60, 90, 0};
static const char *s_trapDurationNames[]  = {"10 SEC", "15 SEC", "20 SEC", "25 SEC",
	"30 SEC", "45 SEC", "60 SEC", "90 SEC", "FULL RACE"};
#define TRAP_DURATION_COUNT ((int)(sizeof(s_trapDurationValues) / sizeof(s_trapDurationValues[0])))

static int Dlink_Index(int value)
{
	if (value == CTR_DL_ANY_HIT)
		value = CTR_DL_MASK_RESET;
	for (int i = 0; i < DLINK_COUNT; i++)
		if (s_dlinkValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as SEED
}

static int DlSend_Index(int value)
{
	for (int i = 0; i < DLSEND_COUNT; i++)
		if (s_dlSendValues[i] == value)
			return i;
	return 0; // out-of-range persisted value renders and steps as SEED
}

static int IsDlSendField(const int *p)
{
	return p == &g_config.dlSendFall || p == &g_config.dlSendHit || p == &g_config.dlSendLoss;
}

static int TrapDuration_Index(int value)
{
	int i;
	for (i = 0; i < TRAP_DURATION_COUNT; i++)
		if (s_trapDurationValues[i] == value)
			return i;
	return 1; // invalid hand-edited values render and step from recommended 15 s
}
#endif

// CFG_ENUM dispatch: each enum entry owns a ladder; picked by the field the
// entry edits (pointer identity, no string compare).
#ifdef CTR_AP
static const int s_itemFeedValues[] = { AP_ITEM_FEED_ALL, AP_ITEM_FEED_IMPORTANT, AP_ITEM_FEED_OFF };
static const char *const s_itemFeedNames[] = { "ALL", "IMPORTANT", "OFF" };

static int ItemFeed_Index(int value)
{
	for (int i = 0; i < 3; ++i)
		if (s_itemFeedValues[i] == value)
			return i;
	return 0;
}
#endif

#ifdef CTR_AP
static int Config_IsSeedRow(const ConfigEntry *e)
{
	return e->valuePtr == &g_config.deathLink || e->valuePtr == &g_config.raceTypeSelector
	       || IsDlSendField(e->valuePtr);
}

static APDeathLinkState Config_SeedDeathLink(void)
{
	return AP_DeathLinkResolve(ctr_cfg.death_link, ctr_cfg.death_link_send, -1, -1, -1, -1);
}

static const char *Config_SeedValue(const ConfigEntry *e)
{
	if (e->valuePtr == &g_config.raceTypeSelector)
		return s_raceMenuNames[RaceMenu_Index(AP_RaceTypeSelectorSetting())];

	const APDeathLinkState seed = Config_SeedDeathLink();
	if (e->valuePtr == &g_config.deathLink)
		return s_dlinkNames[Dlink_Index(seed.recv)];
	const int trigger = e->valuePtr == &g_config.dlSendFall ? AP_DL_TRIG_FALL
	                  : e->valuePtr == &g_config.dlSendHit ? AP_DL_TRIG_HIT : AP_DL_TRIG_LOSS;
	return (seed.send & trigger) ? "ON" : "OFF";
}
#endif

static const char *Enum_Label(const ConfigEntry *e, char *buf, size_t bufSize)
{
	if (e->valuePtr == &g_config.aspectRatio)
		return s_aspectNames[Aspect_Index(*(int *)e->valuePtr)];
	if (e->valuePtr == &g_config.renderScale)
		return s_renderScaleNames[RenderScale_Index(*(int *)e->valuePtr)];
	if (e->valuePtr == &g_config.vsync)
		return s_vsyncNames[Vsync_Index(*(int *)e->valuePtr)];
#ifdef CTR_AP
	if (e->valuePtr == &g_config.itemFeed)
		return s_itemFeedNames[ItemFeed_Index(*(int *)e->valuePtr)];
	if (Config_IsSeedRow(e) && *(const int *)e->valuePtr == -1 && ctr_cfg_active())
	{
		if (e->valuePtr == &g_config.deathLink && Config_SeedDeathLink().recv == CTR_DL_OFF)
		{
			// A local send override can force receiving even in a room with DeathLink off.
			const int effective = AP_DeathLinkRowValue(-1);
			if (effective != -1)
				return s_dlinkNames[Dlink_Index(effective)];
		}
		snprintf(buf, bufSize, "SEED: %s", Config_SeedValue(e));
		return buf;
	}
	if (e->valuePtr == &g_config.deathLink)
		return s_dlinkNames[Dlink_Index(*(int *)e->valuePtr)];
	if (IsDlSendField((const int *)e->valuePtr))
		return s_dlSendNames[DlSend_Index(*(int *)e->valuePtr)];
	if (e->valuePtr == &g_config.trapDuration)
		return s_trapDurationNames[TrapDuration_Index(*(int *)e->valuePtr)];
	if (e->valuePtr == &g_config.raceTypeSelector)
		return s_raceMenuNames[RaceMenu_Index(*(int *)e->valuePtr)];
	if (e->valuePtr == &g_config.bossMusic)
		return s_bossMusicNames[BossMusic_Index(*(int *)e->valuePtr)];
	if (AP_LooksIsRowValue((const int *)e->valuePtr))
		return AP_LooksRowLabel((const int *)e->valuePtr);
#endif
	(void)buf;
	(void)bufSize;
	const char *difficulty = AiDiff_Label(*(int *)e->valuePtr);
	return strcmp(difficulty, "VANILLA") == 0 ? "ORIGINAL" : difficulty;
}

static void Enum_Step(const ConfigEntry *e, int dir)
{
	if (e->valuePtr == &g_config.aspectRatio)
	{
		int i = Aspect_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > ASPECT_COUNT - 1)
			i = ASPECT_COUNT - 1;
		*(int *)e->valuePtr = s_aspectValues[i];
		return;
	}
	if (e->valuePtr == &g_config.renderScale)
	{
		int i = RenderScale_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > RENDER_SCALE_COUNT - 1)
			i = RENDER_SCALE_COUNT - 1;
		*(int *)e->valuePtr = s_renderScaleValues[i];
		return;
	}
	if (e->valuePtr == &g_config.vsync)
	{
		int i = Vsync_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > VSYNC_COUNT - 1)
			i = VSYNC_COUNT - 1;
		*(int *)e->valuePtr = s_vsyncValues[i];
		return;
	}
#ifdef CTR_AP
	if (e->valuePtr == &g_config.itemFeed)
	{
		const int before = *(int *)e->valuePtr;
		int index = ItemFeed_Index(*(int *)e->valuePtr) + dir;
		if (index < 0) index = 0;
		if (index > 2) index = 2;
		*(int *)e->valuePtr = s_itemFeedValues[index];
		if (before != AP_ITEM_FEED_IMPORTANT && s_itemFeedValues[index] == AP_ITEM_FEED_IMPORTANT)
			AP_FeedDiscardUnimportant();
		return;
	}
	if (e->valuePtr == &g_config.deathLink)
	{
		int i = Dlink_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > DLINK_COUNT - 1)
			i = DLINK_COUNT - 1;
		*(int *)e->valuePtr = s_dlinkValues[i];
		return;
	}
	if (IsDlSendField((const int *)e->valuePtr))
	{
		int i = DlSend_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > DLSEND_COUNT - 1)
			i = DLSEND_COUNT - 1;
		*(int *)e->valuePtr = s_dlSendValues[i];
		return;
	}
	if (e->valuePtr == &g_config.raceTypeSelector)
	{
		int i = RaceMenu_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > RACEMENU_COUNT - 1)
			i = RACEMENU_COUNT - 1;
		*(int *)e->valuePtr = s_raceMenuValues[i];
		return;
	}
	if (e->valuePtr == &g_config.trapDuration)
	{
		int i = TrapDuration_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > TRAP_DURATION_COUNT - 1)
			i = TRAP_DURATION_COUNT - 1;
		*(int *)e->valuePtr = s_trapDurationValues[i];
		return;
	}
	if (e->valuePtr == &g_config.bossMusic)
	{
		int i = BossMusic_Index(*(int *)e->valuePtr) + dir;
		if (i < 0)
			i = 0;
		if (i > BOSSMUSIC_COUNT - 1)
			i = BOSSMUSIC_COUNT - 1;
		*(int *)e->valuePtr = s_bossMusicValues[i];
		return;
	}
	// Joe Look: ORIGINAL, then the looks this seed delivered (ap/ap_looks.c).
	if (AP_LooksIsRowValue((const int *)e->valuePtr))
	{
		AP_LooksRowStep((int *)e->valuePtr, dir);
		return;
	}
#endif
	int *difficulty = (int *)e->valuePtr;
#ifdef CTR_AP
	int before = *difficulty;
#endif
	AiDiff_Step(difficulty, dir);
#ifdef CTR_AP
	s_configDifficultyEdited |= *difficulty != before;
#endif
}

// Cross/Circle on an enum row: the next value, wrapping from the last back to
// the first, so every row on a page answers the confirm button (rc1 testing:
// A did nothing on VSync). Left/right keep their clamped stepping.
static void Enum_Advance(const ConfigEntry *e)
{
	const int before = *(int *)e->valuePtr;
	Enum_Step(e, +1);
	if (*(int *)e->valuePtr == before)
		Enum_Step(e, -64); // already at the end: every ladder clamps to its first value
}

// Characters of a CFG_STRING value that fit between a row label and the right
// edge of the value column at FONT_SMALL (13 px per character). The label column
// starts at 0x38 and values are right-justified at 0x1DC, which leaves 420 px;
// a label of a dozen characters takes about 155 of them. 20 keeps a long value
// clear of the longest label this menu has.
#define CFG_STRING_INLINE_MAX 20

#ifdef CTR_AP
static int Config_BoxColourState(const ConfigEntry *e)
{
	return e->valuePtr == &g_config.itemBoxColours ? AP_Boxes_ColourRowState() : AP_BOX_COLOUR_ROW_PLAYER;
}

static int Config_BoxColourUnavailable(const ConfigEntry *e)
{
	const int state = Config_BoxColourState(e);
	return state == AP_BOX_COLOUR_ROW_SEED_OFF || state == AP_BOX_COLOUR_ROW_NO_BOXES;
}

// A Play Solo session has no other players: the DeathLink rows read "OFF IN SOLO" in
// grey and take no input. Their saved values stay for multiworld rooms.
static int Config_RowLockedBySolo(const ConfigEntry *e)
{
	return (e->valuePtr == &g_config.deathLink || IsDlSendField((const int *)e->valuePtr)) && AP_Solo_SessionOwnsConnection();
}

static int Config_RowLockedByHub(const ConfigEntry *e)
{
	return Config_FromHub() && e->valuePtr == &g_config.boxAuthor;
}

#endif

static void Config_DrawRowHelp(const ConfigEntry *e, uint32_t *ot)
{
	const char *key = e->key;
	const char *status = NULL;
#ifdef CTR_AP
	switch (Config_BoxColourState(e))
	{
		case AP_BOX_COLOUR_ROW_SEED_OFF: key = "box_seed_off"; break;
		case AP_BOX_COLOUR_ROW_NO_BOXES: key = "box_no_boxes"; break;
		case AP_BOX_COLOUR_ROW_ITEM_LOCKED: key = "box_item_locked"; break;
	}
	if (AP_LooksIsRowValue((const int *)e->valuePtr) &&
	    !AP_LooksRowHasChoice((const int *)e->valuePtr))
		key = "look_joe_no_choice";
	if (Config_RowLockedByHub(e))
		key = "box_author_hub";
	if (e->valuePtr == &g_config.itemFeed && g_config.itemFeed == AP_ITEM_FEED_OFF)
		key = "feed_off";
	if (Config_RowLockedBySolo(e))
		key = "dl_solo";
	else if (Config_IsSeedRow(e))
	{
		const int followsSeed = *(const int *)e->valuePtr == -1;
		if (followsSeed && !ctr_cfg_active())
			key = "seed_prompt";
		else if (followsSeed && e->valuePtr == &g_config.deathLink &&
		         AP_DeathLinkRowValue(-1) != -1 && Config_SeedDeathLink().recv == CTR_DL_OFF)
			status = "dl_forced_receive";
		else if (IsDlSendField(e->valuePtr))
		{
			if (g_config.deathLink == CTR_DL_OFF)
				status = "dl_send_master_off";
			else if (followsSeed && g_config.deathLink > CTR_DL_OFF && g_config.deathLink <= CTR_DL_WEAPON_HIT)
				status = "dl_send_local_mode";
		}
	}
#endif
	const CtrOptionsHelp *help = CTR_OptionsHelpFor(key);
	if (help)
		Config_DrawHelpLines(help->first, status ? CTR_OptionsHelpFor(status)->first : help->second, ot);
}

#ifdef CTR_AP
// Room links (issue #334): which program opens ctr-ap:// links from a room
// page. An action row after the Archipelago page's config rows, where
// registration exists (Windows only for 0.2.1; never in the box authoring
// build). It is not a config entry: the state lives in the registry.
static int Config_LinkRow(int sec, int numRows)
{
	if (strcmp(s_sectionName[sec], "Archipelago") != 0 || !AP_LinkRegRowAvailable())
		return -1;
	return numRows;
}

static void Config_DrawLinkRow(int y, int labelX, int valueX, uint32_t *ot)
{
	DecalFont_DrawLineOT("Open Room Links", labelX, y, FONT_SMALL, Config_FromHub() ? GRAY : ORANGE, ot);
	DecalFont_DrawLineOT((char *)AP_LinkRegStatusText(), valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
}

// Box Author Mode in the player client (ap/ap_author_gate.h): an action row
// after the Authoring page's config rows. Not a config entry: it is a switch
// for this session only, and turning it on can be refused.
static int Config_AuthorRow(int sec, int numRows)
{
#ifdef AP_AUTHOR_SESSION_SWITCH
	if (strcmp(s_sectionName[sec], "Authoring") == 0)
		return numRows;
#endif
	(void)sec;
	(void)numRows;
	return -1;
}

static void Config_DrawAuthorRow(int y, int labelX, int valueX, uint32_t *ot)
{
	DecalFont_DrawLineOT("Box Author Mode", labelX, y, FONT_SMALL, Config_FromHub() ? GRAY : ORANGE, ot);
	DecalFont_DrawLineOT(AP_Author_Enabled() ? "ON" : "OFF", valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
}
#endif

static void Config_DrawValue(const ConfigEntry *e, const int valueX, int y, uint32_t *ot, char *buf, size_t bufSize, int editing)
{
#ifdef CTR_AP
	const int boxState = Config_BoxColourState(e);
	if (Config_BoxColourUnavailable(e))
	{
		DecalFont_DrawLineOT(boxState == AP_BOX_COLOUR_ROW_NO_BOXES ? "NO AP BOXES" : "OFF BY SEED",
		                    valueX, y, FONT_SMALL, JUSTIFY_RIGHT | GRAY, ot);
		return;
	}
	if (Config_RowLockedBySolo(e))
	{
		DecalFont_DrawLineOT("OFF IN SOLO", valueX, y, FONT_SMALL, JUSTIFY_RIGHT | GRAY, ot);
		return;
	}
	if (boxState == AP_BOX_COLOUR_ROW_ITEM_LOCKED)
	{
		DecalFont_DrawLineOT(*(bool *)e->valuePtr ? "ON UNTIL ITEM" : "OFF", valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
		return;
	}
#endif
	if (e->type == CFG_BOOL)
	{
		const int on = *(bool *)e->valuePtr;
		const char *value = on ? "ON" : "OFF";
#ifdef CTR_AP
		if (e->valuePtr == &g_config.deviceAwareLabels)
			value = on ? "MATCH PAD" : "PLAYSTATION";
#endif
		DecalFont_DrawLineOT((char *)value, valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
	}
	else if (e->type == CFG_ENUM)
	{
		DecalFont_DrawLineOT((char *)Enum_Label(e, buf, bufSize),
			valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
	}
	else if (e->type == CFG_STRING)
	{
		// Cross opens the row in the shared text editor (TextEdit_Begin, AP
		// builds); outside an edit the value is shown up to the inline limit.
		// While editing, the tail is shown instead so the typed end stays in
		// view, with the same blinking cursor as the Connection page. Empty
		// renders as "-", matching the connection manager.
		const char *src = (const char *)e->valuePtr;
		const int len = (int)strlen(src);
		int start = 0;
		int n = 0;

		if (editing && len > CFG_STRING_INLINE_MAX)
			start = len - CFG_STRING_INLINE_MAX;
		while ((src[start + n] != '\0') && (n < CFG_STRING_INLINE_MAX))
		{
			buf[n] = src[start + n];
			n++;
		}
		if (editing && (sdata->frameCounter & 0x10)) // ~2 Hz blink
			buf[n++] = '_';
		if (n == 0 && !editing)
		{
			DecalFont_DrawLineOT("SLOT NAME", valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
			return;
		}
		buf[n] = '\0';

		DecalFont_DrawLineOT(buf, valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
	}
	else
	{
		sprintf(buf, "%d%%", *(int *)e->valuePtr);
		DecalFont_DrawLineOT(buf, valueX, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
	}
}

#ifdef CTR_AP
// ── Archipelago connection manager ──────────────────────────────────────────
// The "Connection" section is not a plain toggle/slider group: it has three
// editable text rows (Server / Slot / Password), a Connect action row, and a
// read-only status row. It gets its own submenu proc (MM_ConfigProc_Connection)
// so the generic section renderer above stays untouched. The three CFG_STRING
// entries are the section's rows in g_configEntries (before Archipelago); the
// Connect + Status rows are appended here and are not config entries.
//
// Selecting a text row starts a NativeText session (platform keyboard capture,
// see platform/native_platform.c). While it is active the platform layer owns the
// keyboard and this proc suppresses its own navigation; Enter commits + saves,
// Escape restores the pre-edit value.
//
// Controller escape hatch: Enter and Escape are unreachable on a pad-only device
// such as a Steam Deck, which used to leave an edit with no way out. X or START
// now commits and TRIANGLE cancels, doing exactly what the two keys do. X is the
// button that opened the row, START mirrors Enter (the keyboard maps Enter onto
// START), and TRIANGLE is this menu's own back button, so nothing new has to be
// learned. Row-to-row navigation stays suppressed for the whole edit -- only the
// two exits become reachable.
//
// The pad buffer cannot be used for this. The host keyboard is mapped onto a pad
// slot and polled live, so while typing, "z" reads as TRIANGLE, "c" as CROSS,
// space as SELECT and Enter as START -- a slot name would cancel itself halfway
// through. Platform_InputRawGamepadButtons() reads physical pads only and is
// therefore blind to typing; edges are taken here against the previous frame.

static int  s_connEditing = 0;   // 1 while a text row is being edited
static int  s_connEditRow = 0;   // which row of the current page is being edited
static const ConfigEntry *s_connEditEntry = NULL; // the entry being edited
static char s_connBackup[128];   // pre-edit value, restored on cancel
static int  s_connPadPrev = 0;   // previous frame's physical-pad mask, for edges

// CONN_PAD_COMMIT / CONN_PAD_CANCEL are defined at the top of this file, shared
// with the Track Manager.

// Row geometry in display-space coordinates, shared by the draw pass below and
// by the rectangle handed to the platform text-input layer when an edit starts
// (an on-screen keyboard positions itself around that rectangle). The values
// match the highlight box drawn on the selected row.
#define CONN_ROW_X       0x30
#define CONN_ROW_W       0x1B0
#define CONN_ROW_H       0x0C
#define CONN_ROW_START_Y 0x3C
#define CONN_ROW_SPACING 0x0E
// Characters that still fit between the Status label and the right edge of the
// panel at FONT_SMALL (13 px per character). Longer status text is moved to its
// own centred line below the row.
#define CONN_STATUS_INLINE_MAX 24
#define CONN_STATUS_LINE_WIDTH 0x1B0

// Render a CFG_STRING value into out: masked (one '*' per char) for the password,
// plain otherwise, with a blinking trailing cursor while this row is being edited.
static void Conn_FormatValue(const char *src, int masked, int editing, char *out, int outCap)
{
	int n = 0;

	if (src[0] == '\0' && !editing)
	{
		out[0] = '-';
		out[1] = '\0';
		return;
	}

	while (src[n] != '\0' && n < outCap - 2)
	{
		out[n] = masked ? '*' : src[n];
		n++;
	}
	if (editing && (sdata->frameCounter & 0x10)) // ~2 Hz blink
		out[n++] = '_';
	out[n] = '\0';
}

// The retail decal font maps lowercase and uppercase ASCII to the same glyph.
// For the case-sensitive AP slot only, draw a direct white line beneath each
// byte that is actually uppercase, backed by a three-pixel black rectangle.
// This mirrors the font's white fill / black outline contrast and stays visible
// across both the yellow selection bar and the menu background art. Do not use
// the font's `_` glyph: its baseline is not visible on this small-font row.
static void Conn_DrawSlotCaseMarks(const char *slot, int valueX, int y, int shift, int visibleWidth, uint32_t *ot)
{
	struct GameTracker *gGT = sdata->gGT;
	const int charWidth = data.font_charPixWidth[FONT_SMALL];
	int marks = 0;
	for (int i = 0; slot[i]; i++)
	{
		if (!CTR_MenuSlotCharNeedsCaseMark((unsigned char)slot[i])) continue;
		int x = valueX + DecalFont_GetLineWidthStrlen((char *)slot, i, FONT_SMALL) - shift;
		int left = x < valueX ? valueX : x;
		int right = x + charWidth - 1 > valueX + visibleWidth ? valueX + visibleWidth : x + charWidth - 1;
		if (right > left) marks++;
	}
	uintptr_t cursor = (uintptr_t)gGT->backBuffer->primMem.cursor;
	uintptr_t guard = (uintptr_t)gGT->backBuffer->primMem.guardEnd;
	size_t bytes = (size_t)marks * (sizeof(LINE_F2) + sizeof(POLY_F4));
	if (cursor > guard || bytes > guard - cursor) return;

	for (int i = 0; slot[i] != '\0'; i++)
	{
		if (CTR_MenuSlotCharNeedsCaseMark((unsigned char)slot[i]))
		{
			int x = valueX + DecalFont_GetLineWidthStrlen((char *)slot, i, FONT_SMALL) - shift;
			int left = x < valueX ? valueX : x;
			int right = x + charWidth - 1 > valueX + visibleWidth ? valueX + visibleWidth : x + charWidth - 1;
			if (right <= left) continue;
			LINE_F2 *line = gGT->backBuffer->primMem.cursor;
			POLY_F4 *stroke = (POLY_F4 *)(line + 1);

			// Link the white center first. OT insertion is LIFO, so the black backing
			// linked afterward is drawn first and the white line lands on top.
			CtrGpu_WriteColorCode(&line->r0, *data.ptrColor[WHITE]);
			line->x0 = left;
			line->y0 = y + 9;
			line->x1 = right;
			line->y1 = y + 9;
			addLineF2(ot, line);

			CtrGpu_WriteColorCode(&stroke->r0, 0);
			setPolyF4(stroke);
			stroke->x0 = left;
			stroke->y0 = y + 8;
			stroke->x1 = right;
			stroke->y1 = y + 8;
			stroke->x2 = left;
			stroke->y2 = y + 11;
			stroke->x3 = right;
			stroke->y3 = y + 11;
			AddPrim(ot, stroke);

			gGT->backBuffer->primMem.cursor = (void *)(stroke + 1);
		}
	}
}

// Shared text-row editing, used by the Connection page and by a CFG_STRING row
// on any other page (Driver Name on Authoring; before this it was read-only).
// Call once every frame the page is shown: it tracks the physical-pad edges
// and resolves a finished edit. Returns 1 on the frame an edit resolved; the
// caller suppresses all navigation on that frame and while s_connEditing.
static int TextEdit_Update(void)
{
	// Pad-driven commit / cancel, folded into the same result codes the keyboard
	// produces so the resolve block below stays the single exit path. Tracked
	// every frame, editing or not, so the press that opened the row is already
	// held when the first editing frame runs and cannot re-trigger as a fresh tap.
	{
		const int padNow = Platform_InputRawGamepadButtons();
		const int padTapped = padNow & ~s_connPadPrev;
		s_connPadPrev = padNow;

		if (s_connEditing && NativeText_Result() == 0)
		{
			if ((padTapped & CONN_PAD_CANCEL) != 0)
				NativeText_Resolve(2);
			else if ((padTapped & CONN_PAD_COMMIT) != 0)
				NativeText_Resolve(1);
		}
	}

	// Resolve a finished edit first. The platform layer keeps the session active
	// (NativeText_Active == 1) until we call NativeText_End here, so the commit /
	// cancel frame still reads as "editing" to the parent proc's back handler --
	// avoiding a one-frame nav race (pad state is polled from the live keyboard).
	if (s_connEditing && NativeText_Result() != 0)
	{
		const ConfigEntry *e = s_connEditEntry;
		if (NativeText_Result() == 2) // Escape -> restore the pre-edit value
		{
			strncpy((char *)e->valuePtr, s_connBackup, e->max - 1);
			((char *)e->valuePtr)[e->max - 1] = '\0';
		}
		else // Enter -> persist the edited value
		{
#if !defined(CTR_AP_AUTHORING)
			if (!s_roomEditing)
#endif
			{
			NativeRenderer_CaptureWindowGeometry();
			NativeConfig_Save();
			}
		}
		NativeText_End();
		s_connEditing = 0;
		return 1;
	}
	return 0;
}

// Enter edit mode on a text row: back up the current value, hand the buffer to
// the platform keyboard capture (editing continues from the current text). The
// row's own rectangle goes with it, so a host on-screen keyboard (Steam Deck)
// can place itself clear of the field.
static void TextEdit_Begin(const ConfigEntry *e, int row, int rowY)
{
	s_connEditEntry = e;
	s_connEditRow = row;
	strncpy(s_connBackup, (char *)e->valuePtr, sizeof s_connBackup - 1);
	s_connBackup[sizeof s_connBackup - 1] = '\0';
	const int rowMasked = (strcmp(e->key, "password") == 0);
	NativeText_Begin((char *)e->valuePtr, e->max,
		CONN_ROW_X, rowY, CONN_ROW_W, CONN_ROW_H, rowMasked);
	s_connEditing = 1;
}

// A long status: "Error:" stays beside the label and the reason takes up to two
// centred rows, broken at spaces (the v0.2.x room refusal needs both). A word too
// wide for the panel is cut, and text past the last row ends in "...". The second
// row is the edit hint's while a row is being edited.
static const char *Conn_RoomVersionDivider(const char *status)
{
	if (strncmp(status, "Error: GENERATED WITH ", 22) == 0 || strncmp(status, "Error: ROOM BUILD ", 18) == 0)
		return strstr(status, ". THIS BUILD ");
	return NULL;
}

static void Conn_DrawVersionLine(const char *start, int length, const char *shortLabel, int y, uint32_t *ot)
{
	char line[128], shorter[64];
	char *text = line;
	snprintf(line, sizeof line, "%.*s", length, start);
	if (DecalFont_GetLineWidth(line, FONT_SMALL) > CONN_STATUS_LINE_WIDTH)
	{
		char *version = strrchr(line, ' ');
		if (version)
		{
			snprintf(shorter, sizeof shorter, "%s%s", shortLabel, version + 1);
			text = DecalFont_GetLineWidth(shorter, FONT_SMALL) <= CONN_STATUS_LINE_WIDTH ? shorter : version + 1;
		}
	}
	DecalFont_DrawLineOT(text, 0x100, y, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
}

static void Conn_DrawLongStatus(const char *status, int labelY, int valueX, int rowSpacing, int rows,
	const char *versionDivider, uint32_t *ot)
{
	int row;

	if (strncmp(status, "Error: ", 7) == 0)
	{
		DecalFont_DrawLineOT((char *)"Error:", valueX, labelY, FONT_SMALL, WHITE, ot);
		status += 7;
	}
	if (versionDivider)
	{
		const char *reader = versionDivider + 2;
		Conn_DrawVersionLine(status, (int)(versionDivider - status + 1), "ROOM ", labelY + rowSpacing, ot);
		Conn_DrawVersionLine(reader, (int)strlen(reader), "CLIENT ", labelY + 2 * rowSpacing, ot);
		return;
	}
	for (row = 0; row < rows && *status != '\0'; row++)
	{
		char line[128];
		int end = 0;
		int i;

		for (i = 0; status[i] != '\0' && i < (int)sizeof line - 4; i++)
		{
			line[i] = status[i];
			line[i + 1] = '\0';
			if (DecalFont_GetLineWidth(line, FONT_SMALL) > CONN_STATUS_LINE_WIDTH)
			{
				if (end == 0)
					end = i;
				break;
			}
			if (status[i + 1] == ' ' || status[i + 1] == '\0')
				end = i + 1;
		}
		line[end] = '\0';
		status += end;
		while (*status == ' ')
			status++;
		if (row == rows - 1 && *status != '\0')
			memcpy(line + (end >= 3 ? end - 3 : end), "...", 4);
		DecalFont_DrawLineOT(line, 0x100, labelY + (row + 1) * rowSpacing, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
	}
}

// Pad hint while a row is being edited, so the controller exits are
// discoverable. '*' and '^' are the font's own PSX face button glyphs (see
// game/DecalFont.c).
static void TextEdit_DrawHint(int y, uint32_t *ot)
{
	DecalFont_DrawLineOT(NativeMenu_Labels("*: SAVE   ^: CANCEL"),
		0x100, y, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
}

#if !defined(CTR_AP_AUTHORING)
#include "MM_Solo.c" // #89 Play Solo pages, opened from the Connection page
#define CONN_SOLO_ROWS 1
#include "MM_SaveRoomSettings.c"

// Play Solo opened from the title screen's PLAY SOLO row (decision 30): the
// options menu opens on the Connection page with Play Solo already open, and
// leaving Play Solo goes straight back to the title screen.
static int s_soloFromTitle;

void MM_Solo_OpenFromTitle(void)
{
	int sec;
	MM_ConfigOpen(&D230.menuMainMenu);
	if (s_numSections == 0)
		BuildSectionMap();
	for (sec = 0; sec < s_numSections; sec++)
		if (strcmp(s_sectionName[sec], "Connection") == 0)
			break;
	if (sec == s_numSections)
		return; // no Connection page: the options menu opens as usual
	s_currentSection = sec;
	g_configMenu.rowSelected = s_sectionCount[sec] + 1; // the Play Solo row
	s_soloFromTitle = 1;
	MM_Solo_Open();
}

// Leaving the options menu the way Back does on the page list.
static void MM_Solo_ReturnToTitle(struct RectMenu *menu)
{
	s_soloFromTitle = 0;
	menu->rowSelected = 0;
	s_currentSection = -1;
	Config_Close();
}
#else
#define CONN_SOLO_ROWS 0
static int MM_Solo_ConsumesBack(void) { return 0; }
#endif

static void MM_ConfigProc_Connection(struct RectMenu *menu, uint32_t *ot, struct GamepadBuffer *pad)
{
	int soloClosed = 0;
#if !defined(CTR_AP_AUTHORING)
	// Play Solo owns the whole page while one of its pages is open.
	{
		const int solo = MM_Solo_Frame(ot, pad);
		const int requestedRow = AP_SaveRoom_TakePlayRequest();
		if (requestedRow >= 0)
		{
			s_soloFromTitle = 0;
			s_roomReturn = NULL;
			SelectProfile_OpenBound(requestedRow);
			return;
		}
		if (solo == 1)
			return;
		soloClosed = (solo == 2);
		// Opened from the title screen: closing Play Solo, by Back or after a
		// message, goes back there instead of to this page.
		if (s_soloFromTitle && s_soloPage == SOLO_OFF)
		{
			MM_Solo_ReturnToTitle(menu);
			return;
		}
	}
	if (!Config_FromHub()) AP_LinkRegNoticeFrame();
	SaveRoom_Frame(menu, ot, pad, soloClosed);
#else
	char buf[160];
	const int sec = s_currentSection;
	const int numStrings = s_sectionCount[sec];
	const int numRows = numStrings + 1;
	const char *helpKey = NULL;
	const int canConnect = !Config_FromHub() && g_config.uri[0] && g_config.slot[0];

	// The Room links row lives on Options > Archipelago; this page only keeps
	// the one-time notice for when another program owns room links (#334).
	if (!Config_FromHub())
		AP_LinkRegNoticeFrame();

	const int justResolved = TextEdit_Update();

	// While editing (or on the frame we just resolved) all menu navigation is
	// suppressed: text mode owns input.
	if (!s_connEditing && !justResolved && !soloClosed)
	{
		if (pad->buttonsTapped & (BTN_UP | BTN_DOWN))
			DecalFont_ResetLineBox(TEXT_SLOT_CONNECTION);
		if ((pad->buttonsTapped & BTN_UP) != 0)
		{
			menu->rowSelected = (menu->rowSelected > 0) ? menu->rowSelected - 1 : numRows - 1;
			OtherFX_Play(0, 1);
		}
		if ((pad->buttonsTapped & BTN_DOWN) != 0)
		{
			menu->rowSelected = (menu->rowSelected < numRows - 1) ? menu->rowSelected + 1 : 0;
			OtherFX_Play(0, 1);
		}
		if (!Config_FromHub() && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
		{
			OtherFX_Play(1, 1);
			if (menu->rowSelected < numStrings)
			{
				TextEdit_Begin(Section_Entry(sec, menu->rowSelected), menu->rowSelected,
					CONN_ROW_START_Y + menu->rowSelected * CONN_ROW_SPACING - 2);
			}
			else if (menu->rowSelected == numStrings)
			{
				// Connect action: re-dial with the saved connection settings.
				// A running solo session ends first (AP_Net_Reconnect).
				if (canConnect)
					AP_Net_Reconnect(g_config.uri, g_config.slot, g_config.password);
			}
#if !defined(CTR_AP_AUTHORING)
			else
			{
				MM_Solo_Open(); // #89
				return;
			}
#endif
		}
	}

	DecalFont_DrawLineOT((char *)s_sectionName[sec],
		0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);

	int labelX = 0x38;
	int valueX = 0xB0;  // text values are left-justified (they grow rightward as typed)
	int startY = CONN_ROW_START_Y;
	int rowSpacing = CONN_ROW_SPACING;

	for (int j = 0; j < numStrings; j++)
	{
		const ConfigEntry *e = Section_Entry(sec, j);
		int y = startY + j * rowSpacing;
		int masked = (strcmp(e->key, "password") == 0);
		int editing = (s_connEditing && s_connEditRow == j);

		DecalFont_DrawLineOT((char *)e->label, labelX, y, FONT_SMALL, Config_FromHub() ? GRAY : ORANGE, ot);
		const int isSlot = e->valuePtr == g_config.slot;
		const char *source = (const char *)e->valuePtr;
		Conn_FormatValue(source, masked, editing, buf, sizeof buf);
		const int width = CONN_ROW_X + CONN_ROW_W - valueX - 8;
		const int selected = j == menu->rowSelected;
		int start = 0;
		/* While typing, keep the cursor visible at the end. */
		while (editing && buf[start] && DecalFont_GetLineWidthStrlen(buf + start, -1, FONT_SMALL) > width)
			start++;
		void *valueBegin = sdata->gGT->backBuffer->primMem.cursor;
		DecalFont_DrawLineBox(buf + start, valueX, y, width, FONT_SMALL, WHITE,
		    selected && !editing ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_CONNECTION, ot);
		if (isSlot && sdata->gGT->backBuffer->primMem.cursor != valueBegin)
		{
			int shift = selected && !editing ? DecalFont_LineBoxOffset(buf, width, FONT_SMALL, TEXT_SLOT_CONNECTION) : 0;
			int markWidth = width;
			if (!selected && DecalFont_GetLineWidth(buf, FONT_SMALL) > width)
				markWidth = DecalFont_GetLineWidthStrlen(buf,
				    DecalFont_LineBoxPrefixLen(buf, width, FONT_SMALL), FONT_SMALL);
			Conn_DrawSlotCaseMarks(source + start, valueX, y, shift, markWidth, ot);
		}

		if (j == menu->rowSelected)
		{
			helpKey = e->key;
			RECT sel = {CONN_ROW_X, y - 2, CONN_ROW_W, CONN_ROW_H};
			CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
		}
	}

	// Connect action row.
	{
		int y = startY + numStrings * rowSpacing;
		DecalFont_DrawLineOT("Connect", labelX, y, FONT_SMALL, canConnect ? ORANGE : GRAY, ot);
		if (menu->rowSelected == numStrings)
		{
			helpKey = canConnect ? "connect" : "connect_missing_settings";
			RECT sel = {0x30, y - 2, 0x1B0, 0x0C};
			CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
		}
	}

#if !defined(CTR_AP_AUTHORING)
	// Play Solo row (#89), in the spare line between Connect and Status.
	{
		int y = startY + (numStrings + 1) * rowSpacing;
		DecalFont_DrawLineOT(AP_Solo_SessionState() == AP_SOLO_SESSION_LIVE ? "Play Solo - Connected" : "Play Solo",
			labelX, y, FONT_SMALL, Config_FromHub() ? GRAY : ORANGE, ot);
		if (menu->rowSelected == numStrings + 1)
		{
			helpKey = "play_solo";
			RECT sel = {0x30, y - 2, 0x1B0, 0x0C};
			CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
		}
	}
#endif

	// Read-only status row (one line below the Connect row). Short states sit
	// beside the label; anything longer than fits there (the unreachable-host
	// line, a wordy slot refusal) is centred on the next line instead, where the
	// full panel width is available, rather than running off the right edge.
	const char *status = AP_Net_StatusLine();
	const char *versionDivider = Conn_RoomVersionDivider(status);
	const int editWithRoomVersions = s_connEditing && versionDivider != NULL;
	{
		int y = startY + (numStrings + 2) * rowSpacing;
		DecalFont_DrawLineOT("Status", labelX, y, FONT_SMALL, ORANGE, ot);
		if ((int)strlen(status) > CONN_STATUS_INLINE_MAX)
			Conn_DrawLongStatus(status, y, valueX, rowSpacing, s_connEditing && !editWithRoomVersions ? 1 : 2,
				versionDivider, ot);
		else
			DecalFont_DrawLineOT((char *)status, valueX, y, FONT_SMALL, WHITE, ot);
	}

	// A room launched from a link or ap-config.txt can be connected without
	// saved settings. Keep the editable fields honest and show the live room
	// separately. The two lines are above the edit hints and version notice.
	if (!s_connEditing && (!g_config.uri[0] || !g_config.slot[0]) &&
	    ap_net_is_connected() && (int)strlen(status) <= CONN_STATUS_INLINE_MAX)
	{
		const int liveValueX = 0xD8;
		const int liveWidth = CONN_ROW_X + CONN_ROW_W - liveValueX - 8;
		int y = startY + (numStrings + 3) * rowSpacing;
		if (ap_net_room_endpoint(buf, sizeof buf))
		{
			DecalFont_DrawLineOT("Live Server", labelX, y, FONT_SMALL, ORANGE, ot);
			DecalFont_DrawLineBox(buf, liveValueX, y, liveWidth, FONT_SMALL, WHITE,
			                     TEXT_ELLIPSIS, TEXT_SLOT_CONNECTION, ot);
		}
		y += rowSpacing;
		if (ap_net_slot_name(buf, sizeof buf))
		{
			DecalFont_DrawLineOT("Live Slot", labelX, y, FONT_SMALL, ORANGE, ot);
			DecalFont_DrawLineBox(buf, liveValueX, y, liveWidth, FONT_SMALL, WHITE,
			                     TEXT_ELLIPSIS, TEXT_SLOT_CONNECTION, ot);
			const int visible = DecalFont_GetLineWidth(buf, FONT_SMALL) <= liveWidth ? liveWidth
			                    : DecalFont_GetLineWidthStrlen(buf,
			                        DecalFont_LineBoxPrefixLen(buf, liveWidth, FONT_SMALL), FONT_SMALL);
			Conn_DrawSlotCaseMarks(buf, liveValueX, y, 0, visible, ot);
		}
	}

	// Pair-version update notice (issue #150) -- the persistent surface, below the
	// status block. Rows 8-10 of this section's grid: clear of the status overflow
	// line (row 6) and of the edit hint below (row 7), and the last line lands on
	// 0xC8, still inside the panel. Self-gates: nothing is drawn and no space is
	// taken unless the connected seed was built by a newer pair.
	if (Config_FromHub())
		Config_DrawHelp("connection_hub", ot);
	else if (!editWithRoomVersions)
		AP_DrawConnUpdateNotice(ot, 0x100, startY + (numStrings + 5) * rowSpacing, rowSpacing);

	// Notices take priority over help when they share the page footer.
	if (!Config_FromHub() && !AP_ConnUpdateNoticeActive() && !editWithRoomVersions)
	{
		const char *noticeFirst;
		const char *noticeSecond;

		// One-time notice when another program owns ctr-ap:// links: they are
		// never taken over silently, and the notice points at the Room links row
		// on the Archipelago page. Same rows the update notice would use, and
		// like it, it owns the footer while shown.
		if (!s_connEditing && AP_LinkRegNotice(&noticeFirst, &noticeSecond))
		{
			DecalFont_DrawLineOT((char *)noticeFirst, 0x100, startY + (numStrings + 5) * rowSpacing,
				FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
			DecalFont_DrawLineOT((char *)noticeSecond, 0x100, startY + (numStrings + 6) * rowSpacing,
				FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
		}
		else if (!s_connEditing && helpKey)
			Config_DrawHelp(helpKey, ot);
	}

	// Drawn as a footer rather than on the row itself: the text value is
	// left-justified and grows rightward as it is typed, so there is no space
	// left on the row to put it.
	if (s_connEditing)
		TextEdit_DrawHint(startY + (numStrings + (editWithRoomVersions ? 5 : 4)) * rowSpacing, ot);
#endif
}

#if defined(CTR_CUSTOM_TRACKS) && !defined(CTR_AP_AUTHORING)
#include "MM_CustomImport.c" // xdelta importer, hosted by the Custom Tracks Import tab
#endif
#endif // CTR_AP

// The package library and Track Manager: the AP clients and the authoring
// client without Archipelago.
#ifdef CTR_CUSTOM_PACKAGES
static struct CustomTrackLibrary s_contentLibrary;
static int s_contentLibraryLoaded;
static int s_contentLibraryTab;
static int s_contentSearchEditing;
static int s_contentSearchPadPrev;
static char s_contentSearchBackup[CTR_LIBRARY_QUERY_MAX + 1];
static int s_contentInstallBusy;
static char s_contentInstallPin[65];
static char s_contentInstallMessage[512];
static int s_contentStoreBusy, s_contentStoreWanted;
static int s_contentPublishBusy; /* Play Solo publication after a store scan, on a worker */
static unsigned int s_contentStoreGeneration; /* Bumped by every finished scan. */
static char s_contentStoreMessage[512];
static struct CustomSaphiCatalogue *s_saphiCatalogue;
static int s_saphiRefreshBusy, s_saphiLoaded, s_saphiDownloading;
static char s_saphiMessage[512], s_saphiQuery[CTR_LIBRARY_QUERY_MAX + 1];
static size_t s_saphiSelection[2];

/* Shared metadata/store projection for Options and Arcade. The UI that starts
   a worker drains it before leaving; neither screen takes ownership of the
   other screen's search or selection. */
static void MM_CustomLibrary_Tick(int reload)
{
    char path[CTR_CT_MANAGER_PATH_MAX];
    if (reload) s_contentLibraryLoaded = 0;
    if (!s_contentLibraryLoaded)
    {
        int length = snprintf(path, sizeof path, "%s/tracks/library.catalog", NativeAssets_GetAssetDir());
        if (length > 0 && (size_t)length < sizeof path)
            CustomTrackLibrary_ReadCatalogue(&s_contentLibrary, path);
        s_contentLibraryLoaded = 1;
        s_contentStoreWanted = 1;
    }
    if (s_contentInstallBusy)
    {
        int result;
        if (CustomPackage_PollInboxInstall(&result, s_contentInstallPin,
            s_contentInstallMessage, sizeof s_contentInstallMessage) == 1)
        {
            s_contentInstallBusy = 0;
            if (result)
            {
                CustomTrackLibrary_MarkInstalled(&s_contentLibrary, s_contentInstallPin);
                s_contentStoreWanted = 1;
#ifdef CTR_AP
                char publicationError[256];
                if (!AP_Solo_PublishInstalledStore(s_contentInstallPin, publicationError, sizeof publicationError))
                    snprintf(s_contentInstallMessage, sizeof s_contentInstallMessage,
                             "Files installed, but Play Solo publication failed: %.170s", publicationError);
                else
#endif
                snprintf(s_contentInstallMessage, sizeof s_contentInstallMessage,
                         "Installed. Listed in Play Solo and Arcade.");
            }
        }
    }
    if (s_contentStoreBusy)
    {
        int result = CustomPackage_PollStoreScan(&s_contentLibrary, s_contentStoreMessage, sizeof s_contentStoreMessage);
        if (result == 1 || result == -2)
        {
            s_contentStoreBusy = 0;
            s_contentStoreGeneration++;
        }
        if (result == 1)
        {
#ifdef CTR_AP
            /* Verified on a worker, one descriptor per frame (A3-46): with 100+
               packages a synchronous run froze the screen for over a second. */
            s_contentPublishBusy = AP_Solo_PublishInstalledStoreStart();
#endif
            s_contentInstallPin[0] = 0; /* Fresh store evidence supersedes an old action message. */
        }
    }
#ifdef CTR_AP
    if (s_contentPublishBusy)
    {
        char publicationError[256];
        int published = AP_Solo_PublishInstalledStorePoll(publicationError, sizeof publicationError);
        if (published != 0) s_contentPublishBusy = 0;
        if (published == -2 && !s_contentStoreMessage[0])
            snprintf(s_contentStoreMessage, sizeof s_contentStoreMessage,
                     "Play Solo publication failed: %.170s", publicationError);
    }
#endif
    if (s_contentStoreWanted && !s_contentStoreBusy && !s_contentInstallBusy)
    {
        int length = snprintf(path, sizeof path, "%s/tracks/packages", NativeAssets_GetAssetDir());
        s_contentStoreMessage[0] = 0;
        if (length > 0 && (size_t)length < sizeof path)
            s_contentStoreBusy = CustomPackage_StartStoreScan(path);
        s_contentStoreWanted = 0;
        if (!s_contentStoreBusy)
            snprintf(s_contentStoreMessage, sizeof s_contentStoreMessage, "Could not start package store scan");
    }
}

static int MM_CustomLibrary_Busy(void)
{
    return s_contentInstallBusy || s_contentStoreBusy || s_contentStoreWanted || s_saphiDownloading;
}

#include "MM_CustomManager.c"
#ifdef MM_CUSTOM_TRACKS_SCREEN
#include "MM_CustomTracks.c"
#endif
#endif // CTR_CUSTOM_PACKAGES

static void MM_MenuProc_Config(struct RectMenu *menu)
{
	struct GameTracker *gGT = sdata->gGT;
	uint32_t *ot = gGT->backBuffer->otMem.uiOT;
	struct GamepadBuffer *pad = &sdata->gGamepads->gamepad[0];
	char buf[32];

	if (s_numSections == 0)
		BuildSectionMap();

	// On the Controls page the back button also answers to the selected player's
	// own device (MM_Controls_MenuTapped). The device picker consumes back itself,
	// and back while a rebind is listening only cancels the rebind.
	const int inControls = Config_IsControlsSection(s_currentSection);
	const u32 backTapped = inControls ? MM_Controls_MenuTapped() : (u32)pad->buttonsTapped;
	int backHandled = 0;

	if (inControls && (backTapped & (BTN_TRIANGLE | BTN_START)) != 0)
	{
		if (MM_Controls_IsPickerOpen())
		{
			backHandled = 1;
		}
		else if (NativeControls_IsCapturing())
		{
			NativeControls_CancelCapture();
			OtherFX_Play(2, 1);
			backHandled = 1;
		}
		else if (MM_Controls_ScreenOpen())
		{
			MM_Controls_CloseScreen(menu);
			OtherFX_Play(2, 1);
			backHandled = 1;
		}
	}

	// Back / exit -- but not while a text-entry session owns the keyboard (there
	// Escape is the cancel key, handled in the platform layer). NativeText_Active
	// is always 0 outside an edit, so this is a no-op change for the toggle sections.
	if (!backHandled && (backTapped & (BTN_TRIANGLE | BTN_START)) != 0 && !NativeText_Active()
#ifdef CTR_CUSTOM_PACKAGES
	    // Drain a package or Saphi worker before leaving; Back first leaves
	    // the Versions list of one track or the xdelta import screen.
	    && !MM_CustomLibrary_Busy() && !s_saphiVersionTrack && !MM_CustomImport_Active()
#endif
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS) && !defined(CTR_AP_AUTHORING)
	    // Back first steps out of a Custom Tracks list, action list or
	    // view; it leaves Options only from the tab strip.
	    && !MM_CustomTracks_ConsumesBack(s_currentSection)
#endif
#ifdef CTR_AP
	    // Back first steps out of the Play Solo pages (#89).
	    && !MM_Solo_ConsumesBack()
#endif
	)
	{
		OtherFX_Play(2, 1);
		if (s_currentSection >= 0)
		{
#ifdef CTR_AP_LAP_UPLOAD
			AP_LapUpload_AbandonSelection();
#endif
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
			if (s_roomReturn)
			{
				if (s_roomDraftOnly)
				{
					SaveRoom_FinishDraft(NULL);
					return;
				}
				sdata->ptrDesiredMenu = s_roomReturn;
				s_roomReturn = NULL;
				RECTMENU_ClearInput();
				return;
			}
			s_settingsRoomRow = -1;
#endif
			if (inControls)
				NativeControls_Save();
			menu->rowSelected = s_currentSection;
			s_currentSection = -1;
			return;
		}
		else
		{
			Config_Close();
			return;
		}
	}

	if (Config_IsControlsSection(s_currentSection))
	{
		// Controls draws and edits everything itself, including its own input.
		MM_ConfigProc_Controls(menu, ot);
	}
	else if (s_currentSection >= 0)
	{
		const int sec = s_currentSection;
		const int numRows = s_sectionCount[sec];

#ifdef CTR_AP
		// Connection and Custom Content have bespoke action/state surfaces.
#ifdef CTR_CUSTOM_TRACKS
#ifndef MM_CUSTOM_TRACKS_SCREEN
		if (sec == s_trackLibrarySection)
		{
			MM_ConfigProc_TrackLibrary(menu, ot, pad);
		}
		else
#endif
#ifndef CTR_AP_AUTHORING
		if (sec == s_customContentSection)
		{
			MM_ConfigProc_CustomTracks(menu, ot, pad);
		}
		else
#endif
#endif
		if (strcmp(s_sectionName[sec], "Connection") == 0)
		{
			MM_ConfigProc_Connection(menu, ot, pad);
		}
		else
		{
		// A text row on this page (Driver Name) uses the shared editor. While it
		// owns input, and on the frame it resolves, the page ignores the pad: the
		// host keyboard is mapped onto a pad slot, so typing would navigate.
		const int textBusy = TextEdit_Update() || s_connEditing;
		const int linkRow = Config_LinkRow(sec, numRows);
		const int authorRow = Config_AuthorRow(sec, numRows);
#ifdef CTR_AP_LAP_UPLOAD
		const int uploadRow = !Config_FromHub() && strcmp(s_sectionName[sec], "Authoring") == 0
			? numRows + (authorRow >= 0) : -1;
		if (uploadRow >= 0 && AP_LapUpload_Frame())
			return;
#endif
		const int hintsRow = Config_FromHub() && strcmp(s_sectionName[sec], "Gameplay") == 0 ? numRows : -1;
		if (linkRow >= 0 && !Config_FromHub())
			AP_LinkRegPageFrame();
#else
#ifdef CTR_CUSTOM_PACKAGES
		// The authoring client without Archipelago: Custom Content is the only
		// bespoke page.
		if (sec == s_trackLibrarySection)
		{
			MM_ConfigProc_TrackLibrary(menu, ot, pad);
		}
		else
		{
#endif
		const int textBusy = 0;
		const int linkRow = -1;
		const int authorRow = -1;
		const int hintsRow = -1;
#endif
		const int pageRows = numRows + (linkRow >= 0) + (authorRow >= 0) + (hintsRow >= 0)
#ifdef CTR_AP_LAP_UPLOAD
			+ (uploadRow >= 0)
#endif
			;

		if (!textBusy)
		{
		if ((pad->buttonsTapped & BTN_UP) != 0)
		{
			menu->rowSelected = (menu->rowSelected > 0) ? menu->rowSelected - 1 : pageRows - 1;
			OtherFX_Play(0, 1);
		}
		if ((pad->buttonsTapped & BTN_DOWN) != 0)
		{
			menu->rowSelected = (menu->rowSelected < pageRows - 1) ? menu->rowSelected + 1 : 0;
			OtherFX_Play(0, 1);
		}

		Config_KeepInView(menu->rowSelected, pageRows);

		// The selected config entry; NULL on the Room links and Box Author Mode
		// action rows.
		const ConfigEntry *selEntry = (menu->rowSelected < numRows) ? Section_Entry(sec, menu->rowSelected) : NULL;
#ifdef AP_AUTHOR_SESSION_SWITCH
		// A refusal on the Box Author Mode row lasts while the row keeps focus.
		if (menu->rowSelected != authorRow)
			AP_Author_MenuLeave();
		// One action per frame on the row: Cross (below) wins over Left/Right,
		// so a single frame can never be the refusal and the second press.
		if (!Config_FromHub() && menu->rowSelected == authorRow && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) == 0)
		{
			if ((pad->buttonsTapped & BTN_LEFT) != 0)
			{
				AP_Author_MenuPress(0);
				OtherFX_Play(0, 1);
			}
			else if ((pad->buttonsTapped & BTN_RIGHT) != 0)
			{
				AP_Author_MenuPress(1);
				OtherFX_Play(0, 1);
			}
		}
#endif

		// Cross/Circle acts on every row type: a boolean toggles, an enum moves to
		// its next value (wrapping), a text row opens the editor.
		if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
		{
			OtherFX_Play(1, 1);
			const ConfigEntry *e = selEntry;
#ifdef CTR_AP
#ifdef CTR_AP_LAP_UPLOAD
			if (menu->rowSelected == uploadRow)
			{
				AP_LapUpload_Pick();
				return;
			}
#endif
			if (menu->rowSelected == hintsRow)
			{
				Config_OpenChild(&D232.menuHintMenu);
				return;
			}
#ifdef AP_AUTHOR_SESSION_SWITCH
			if (e == NULL && menu->rowSelected == authorRow)
			{
				if (!Config_FromHub())
					AP_Author_MenuPress(!AP_Author_Enabled());
			}
			else
#endif
			if (e == NULL)
			{
				if (!Config_FromHub())
					AP_LinkRegAction();
			}
			else if (Config_BoxColourUnavailable(e) || Config_RowLockedByHub(e))
				; // this room cannot use the row
			else if (Config_RowLockedBySolo(e))
				; // no DeathLink in a solo session: nothing to toggle
			else
#endif
			if (e->type == CFG_BOOL)
				*(bool *)e->valuePtr ^= 1;
			else if (e->type == CFG_ENUM)
				Enum_Advance(e);
#ifdef CTR_AP
			else if (e->type == CFG_STRING)
				TextEdit_Begin(e, menu->rowSelected,
					CTR_MenuOptionRowY(pageRows, menu->rowSelected - s_configTop) - 2);
#endif
		}

		// Boolean rows now follow the same left/right value-editing convention as
		// enums and sliders: left is OFF, right is ON. Cross/Circle still toggles.
		{
			const ConfigEntry *e = selEntry;
#ifdef CTR_AP
			if (e != NULL && e->type == CFG_BOOL && !Config_BoxColourUnavailable(e) && !Config_RowLockedByHub(e))
#else
			if (e != NULL && e->type == CFG_BOOL)
#endif
			{
				if ((pad->buttonsTapped & BTN_LEFT) != 0)
				{
					CTR_MenuBoolStep((bool *)e->valuePtr, -1);
					OtherFX_Play(0, 1);
				}
				if ((pad->buttonsTapped & BTN_RIGHT) != 0)
				{
					CTR_MenuBoolStep((bool *)e->valuePtr, +1);
					OtherFX_Play(0, 1);
				}
			}
		}

#ifdef CTR_AP_LAP_UPLOAD
		if (selEntry && (selEntry->valuePtr == &apShareAI || selEntry->valuePtr == &apShareRelics))
			AP_ContributionChange((bool *)selEntry->valuePtr, g_config.navDriverName);
		if (selEntry && (selEntry->valuePtr == &apShareLogic || selEntry->valuePtr == &apResetLogic))
			AP_LogicChange();
#endif
		// enum entries: tap left/right to step through the preset ladder
		{
			const ConfigEntry *e = selEntry;
#ifdef CTR_AP
			if (e != NULL && e->type == CFG_ENUM && !Config_RowLockedBySolo(e))
#else
			if (e != NULL && e->type == CFG_ENUM)
#endif
			{
				if ((pad->buttonsTapped & BTN_LEFT) != 0)
				{
					Enum_Step(e, -1);
					OtherFX_Play(0, 1);
				}
				if ((pad->buttonsTapped & BTN_RIGHT) != 0)
				{
					Enum_Step(e, +1);
					OtherFX_Play(0, 1);
				}
			}
		}

		// slider update for int entries
		for (int j = 0; j < numRows; j++)
		{
			const ConfigEntry *e = Section_Entry(sec, j);
			if (e->type == CFG_INT)
				Config_UpdateSlider(pad, menu->rowSelected, j, (int *)e->valuePtr, e->min, e->max, e->step);
		}
		} // !textBusy
#ifdef CTR_AP_LAP_UPLOAD
		const ConfigEntry *selEntry = menu->rowSelected < numRows ? Section_Entry(sec, menu->rowSelected) : NULL;
#endif

		DecalFont_DrawLineOT((char *)s_sectionName[sec],
			0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);

		const int labelX = CTR_MENU_OPTION_LABEL_X;
		const int valueX = CTR_MENU_OPTION_VALUE_X;
		const int startY = CTR_MenuOptionRowY(pageRows, 0);
		const int rowSpacing = CTR_MenuOptionRowSpacing(pageRows);

		Config_DrawScrollBar(s_configTop, pageRows, ot);

		for (int j = s_configTop; j < numRows && j < s_configTop + CONFIG_PAGE_WINDOW; j++)
		{
			const ConfigEntry *e = Section_Entry(sec, j);
			int y = startY + (j - s_configTop) * rowSpacing;
#ifdef CTR_AP
			const int editing = s_connEditing && s_connEditEntry == e;
#else
			const int editing = 0;
#endif

#ifdef CTR_AP
			const int locked = Config_RowLockedBySolo(e) || Config_RowLockedByHub(e) || Config_BoxColourUnavailable(e);
			DecalFont_DrawLineOT((char *)e->label, labelX, y, FONT_SMALL, locked ? GRAY : ORANGE, ot);
#else
			DecalFont_DrawLineOT((char *)e->label, labelX, y, FONT_SMALL, ORANGE, ot);
#endif
			Config_DrawValue(e, valueX, y, ot, buf, sizeof buf, editing);

			if (j == menu->rowSelected)
				Config_DrawOptionHighlight(ot, y);
		}
#ifdef CTR_AP
		if (hintsRow >= 0 && hintsRow < s_configTop + CONFIG_PAGE_WINDOW)
		{
			int y = startY + (hintsRow - s_configTop) * rowSpacing;
			DecalFont_DrawLineOT("Replay Aku Aku Hints", labelX, y, FONT_SMALL, ORANGE, ot);
			if (menu->rowSelected == hintsRow)
				Config_DrawOptionHighlight(ot, y);
		}
		if (linkRow >= 0 && linkRow >= s_configTop && linkRow < s_configTop + CONFIG_PAGE_WINDOW)
		{
			int y = startY + (linkRow - s_configTop) * rowSpacing;
			Config_DrawLinkRow(y, labelX, valueX, ot);
			if (menu->rowSelected == linkRow)
				Config_DrawOptionHighlight(ot, y);
		}

		if (authorRow >= 0 && authorRow >= s_configTop && authorRow < s_configTop + CONFIG_PAGE_WINDOW)
		{
			int y = startY + (authorRow - s_configTop) * rowSpacing;
			Config_DrawAuthorRow(y, labelX, valueX, ot);
			if (menu->rowSelected == authorRow)
				Config_DrawOptionHighlight(ot, y);
		}

		if (s_connEditing)
			TextEdit_DrawHint(0xC0, ot);
#ifdef CTR_AP_LAP_UPLOAD
		else if (selEntry && (selEntry->valuePtr == &apShareAI || selEntry->valuePtr == &apShareRelics))
			Config_DrawHelpLines(AP_ContributionStatus(selEntry->valuePtr == &apShareRelics),
			                     "Opt in separately. Off clears pending.", ot);
		else if (selEntry && selEntry->valuePtr == &apShareLogic)
			Config_DrawHelpLines(AP_LogicStatus(), "Auto-share new pickup checks.", ot);
		else if (selEntry && selEntry->valuePtr == &apResetLogic)
			Config_DrawHelpLines("Change your logic report ID.", "Clears pending logic reports.", ot);
		else if (uploadRow >= 0 && menu->rowSelected == uploadRow)
			Config_DrawHelpLines(AP_LapUpload_Status(), "Choose recordings from one track.", ot);
#endif
#ifdef AP_AUTHOR_SESSION_SWITCH
		else if (menu->rowSelected == authorRow)
		{
			if (Config_FromHub())
				Config_DrawHelp("box_author_hub", ot);
			else
			{
				const char *first, *second;
				AP_Author_MenuHelp(&first, &second);
				Config_DrawHelpLines(first, second, ot);
			}
		}
#endif
		else if (menu->rowSelected == linkRow)
		{
			if (Config_FromHub())
				Config_DrawHelp("room_links_hub", ot);
			else
				Config_DrawHelpLines(CTR_OptionsHelpFor("room_links")->first, AP_LinkRegActionHint(), ot);
		}
		else if (menu->rowSelected == hintsRow)
			Config_DrawHelp("replay_hints", ot);
		else
#endif
		if (numRows > 0 && menu->rowSelected < numRows)
			Config_DrawRowHelp(Section_Entry(sec, menu->rowSelected), ot);
#ifdef CTR_AP_LAP_UPLOAD
		if (uploadRow >= s_configTop && uploadRow < s_configTop + CONFIG_PAGE_WINDOW)
		{
			const int y = startY + (uploadRow - s_configTop) * rowSpacing;
			DecalFont_DrawLineOT("Upload AI Laps", labelX, y, FONT_SMALL, ORANGE, ot);
			if (menu->rowSelected == uploadRow)
				Config_DrawOptionHighlight(ot, y);
		}
#endif
#ifdef CTR_AP
		if (strcmp(s_sectionName[sec], "DeathLink and Traps") == 0)
		{
			const CtrOptionsHelp *help = CTR_OptionsHelpFor("deathlink_page");
			DecalFont_DrawLineOT((char *)help->first, 0x100, 0x92, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
			DecalFont_DrawLineOT((char *)help->second, 0x100, 0xA0, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
		}
		} // end generic (non-Connection) section
#elif defined(CTR_CUSTOM_PACKAGES)
		} // end generic (non-Custom Content) section
#endif
	}
	else
	{
		if ((pad->buttonsTapped & BTN_UP) != 0)
		{
			menu->rowSelected = (menu->rowSelected > 0) ? menu->rowSelected - 1 : s_numSections - 1;
			OtherFX_Play(0, 1);
		}
		if ((pad->buttonsTapped & BTN_DOWN) != 0)
		{
			menu->rowSelected = (menu->rowSelected < s_numSections - 1) ? menu->rowSelected + 1 : 0;
			OtherFX_Play(0, 1);
		}

		if (!Config_HubSectionLocked(menu->rowSelected) && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
		{
			OtherFX_Play(1, 1);
			if (strcmp(s_sectionName[menu->rowSelected], CTR_MENU_PAGE_SOUND) == 0)
			{
				data.menuRacingWheelConfig.rowSelected = 8;
				Config_OpenChild(&data.menuRacingWheelConfig);
				return;
			}
			s_currentSection = menu->rowSelected;
#ifdef MM_CUSTOM_TRACKS_SCREEN
			if (s_currentSection == s_customContentSection)
				CT_EnterPage();
#endif
			menu->rowSelected = 0;
#ifdef AP_AUTHOR_SESSION_SWITCH
			AP_Author_MenuLeave(); // a refusal from an earlier visit never carries over
#endif
		}

		DecalFont_DrawLineOT(sdata->lngStrings[LNG_OPTIONS],
			0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);

		int labelX = 0x38;
		int startY = 0x3C;
		int spacing = 0x0E;

		for (int i = 0; i < s_numSections; i++)
		{
			int y = startY + i * spacing;
			int color = Config_HubSectionLocked(i) ? GRAY : ORANGE;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
			if (color != GRAY && i == s_customContentSection && AP_CustomContentRequired())
				color = RED;
#endif
			DecalFont_DrawLineOT((char *)s_sectionName[i], labelX, y, FONT_SMALL, color, ot);
			if (i == menu->rowSelected)
			{
				RECT sel = {0x30, y - 2, 0x1B0, 0x0C};
				CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
			}
		}

#ifdef CTR_AP
		// Keep the tester-visible pair identity available in-game, without using a
		// main-menu row or colliding with the denser section submenus.
#ifdef MM_CUSTOM_TRACKS_SCREEN
		if (Config_FromHub() && menu->rowSelected == s_customContentSection)
			Config_DrawHelpLines("This Seed", "Manage tracks for this save.", ot);
		else
#endif
		if (Config_HubSectionLocked(menu->rowSelected))
			Config_DrawHelpLines("Return to the main menu", "to manage custom tracks.", ot);
		else
			DecalFont_DrawLineOT("CTR-AP " CTR_AP_VERSION,
				0x100, 0xC0, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
#endif
	}

	{
		RECT sep = {0x20, 0x2C, 0x1C0, 2};
		Color sepColor;
		sepColor.self = sdata->battleSetup_Color_UI_1;
		RECTMENU_DrawOuterRect_Edge(&sep, sepColor, 0x20, ot);
	}

	RECT bg = {0x10, 4, 0x1E0, 0xCE};
	RECTMENU_DrawInnerRect(&bg, 4, ot);
}
