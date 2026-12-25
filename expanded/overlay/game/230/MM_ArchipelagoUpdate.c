// A new version, on Expanded's own full-screen menu. It opens from the title
// menu only, like the first profile choice, and nothing is downloaded or
// installed before the player says so.
#include <common.h>
#include <platform/archipelago_update.h>
#include "menu-helpers/MM_FullScreenMenu.c"

static struct RectMenu s_updateMenu;
static struct RectMenu *s_updateReturn;
static struct FullScreenMenu_Scroll s_updateScroll;
static s16 s_updateRow, s_updateReturnRow;
static enum ArchipelagoUpdateState s_updateShown;
static bool s_updateLater; // not again before the next start of the game

static void APUpdate_Close(void)
{
	RECTMENU_ClearInputAndTaps();
	s_updateReturn->rowSelected = s_updateReturnRow;
	sdata->ptrDesiredMenu = s_updateReturn;
}

static void APUpdate_Menu(struct RectMenu *menu)
{
	static const struct { const char *title, *rows[4]; int count; } pages[] = {
		[AP_UPDATE_OFFER] = {"NEW VERSION %s", {"DOWNLOAD", "LATER", "SKIP THIS VERSION", "STOP CHECKING"}, 4},
		[AP_UPDATE_LOADING] = {"DOWNLOADING %s", {"CANCEL"}, 1},
		[AP_UPDATE_READY] = {"%s IS READY", {"RESTART AND INSTALL", "LATER"}, 2},
		[AP_UPDATE_FAILED] = {"UPDATE FAILED", {"CONTINUE"}, 1},
		[AP_UPDATE_BROKEN] = {"UPDATE FAILED HALFWAY", {"CONTINUE"}, 1},
		[AP_UPDATE_DONE] = {"%s IS INSTALLED", {"QUIT"}, 1},
	};
	(void)menu;
	struct GameTracker *tracker = GAME_TRACKER;
	const enum ArchipelagoUpdateState state = ArchipelagoUpdate_State();
	const u32 tapped = (u32)sdata->gGamepads->gamepad[0].buttonsTapped;
	if (state == AP_UPDATE_QUIET) { APUpdate_Close(); return; }
	if (state != s_updateShown)
	{
		// A press meant for the last page never answers this one.
		s_updateShown = state;
		s_updateRow = 0;
		s_updateScroll.offset = 0;
		RECTMENU_ClearInputAndTaps();
	}
	else if (FullScreenMenu_Back(tapped))
	{
		if (state == AP_UPDATE_LOADING) { ArchipelagoUpdate_Cancel(); }
		else if (state == AP_UPDATE_DONE) { return; }
		else if (state == AP_UPDATE_FAILED || state == AP_UPDATE_BROKEN) { ArchipelagoUpdate_Dismiss(); APUpdate_Close(); }
		else { s_updateLater = true; APUpdate_Close(); }
		return;
	}
	else
	{
		FullScreenMenu_NavTapped(tapped, &s_updateScroll, &s_updateRow, pages[state].count);
		if (FullScreenMenu_Confirm(tapped))
		{
			switch (state)
			{
			case AP_UPDATE_OFFER:
				if (s_updateRow == 0) { ArchipelagoUpdate_Download(); return; }
				if (s_updateRow == 1) { s_updateLater = true; }
				if (s_updateRow == 2) { ArchipelagoUpdate_Skip(); }
				if (s_updateRow == 3) { ArchipelagoUpdate_SetChecks(false); ArchipelagoUpdate_Dismiss(); }
				APUpdate_Close();
				return;
			case AP_UPDATE_LOADING: ArchipelagoUpdate_Cancel(); return;
			case AP_UPDATE_READY:
				if (s_updateRow == 1) { s_updateLater = true; APUpdate_Close(); return; }
				ArchipelagoUpdate_Restart();
				return;
			case AP_UPDATE_DONE: exit(0);
			default: ArchipelagoUpdate_Dismiss(); APUpdate_Close(); return;
			}
		}
	}
	char title[64];
	snprintf(title, sizeof(title), pages[state].title, ArchipelagoUpdate_Version());
	FullScreenMenu_DrawSectionScreen(title, (const char **)pages[state].rows, &s_updateScroll, pages[state].count, s_updateRow,
	                                 FULLSCREEN_MENU_TITLE_X, tracker, tracker->backBuffer->otMem.uiOT);
	const char *blocked = state == AP_UPDATE_READY ? ArchipelagoUpdate_Blocked() : NULL;
	const char *note = state == AP_UPDATE_LOADING ? ArchipelagoUpdate_Progress() :
	                   state == AP_UPDATE_OFFER ? "HOSTS NEED THE NEW APWORLD TOO" :
	                   state == AP_UPDATE_READY ? (blocked ? blocked : "SAVES AND SETTINGS STAY") :
	                   state == AP_UPDATE_FAILED ? "NOTHING WAS CHANGED" :
	                   state == AP_UPDATE_BROKEN ? "COPIES OF YOUR OLD FILES END IN .OLD" : "START THE GAME AGAIN TO USE IT";
	FullScreenMenu_DrawPrompt(note, tracker->backBuffer->otMem.uiOT);
}

// From the title menu, each frame it stands still. True when this screen takes over.
static bool MM_APUpdate_Open(struct RectMenu *title)
{
	const enum ArchipelagoUpdateState state = ArchipelagoUpdate_State();
	ArchipelagoUpdate_Frame(true);
	if (state == AP_UPDATE_QUIET || s_updateLater) { return false; }
	s_updateMenu = FullScreenMenu_Create(APUpdate_Menu);
	s_updateReturn = title;
	s_updateReturnRow = title->rowSelected;
	s_updateShown = AP_UPDATE_QUIET;
	FullScreenMenu_SetShadedFrame(true);
	RECTMENU_ClearInputAndTaps();
	sdata->ptrDesiredMenu = &s_updateMenu;
	return true;
}
