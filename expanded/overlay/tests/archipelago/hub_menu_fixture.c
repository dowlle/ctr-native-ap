// Run Expanded's pause controller and list navigation. No GPU or game loop.
#include <game/230/menu-helpers/MM_FullScreenMenu.c>
static struct GamepadSystem hubPads;
static struct DB hubBuffer;
void RECTMENU_ClearInputAndTaps(void) { hubPads.gamepad[0].buttonsTapped = 0; }
void MM_ConfigMenu_Open(struct RectMenu *menu, enum ConfigMenuContext context) { abort(); }
void ElimBG_Deactivate(struct GameTracker *g) {}
void ElimBG_Activate(struct GameTracker *g) {}
s32 DecalFont_GetLineWidth(char *str, s16 font) { return strlen(str) * (font == FONT_SMALL ? 8 : 13); }
#include <game/RECTMENU_Text.c>
static char selectedHubLabel[56];
#define FullScreenMenu_DrawRowLabelEnabled(label,on,y,ot) do { \
	REQUIRE(strlen(label) < sizeof(selectedHubLabel)); \
	if (selected) { strcpy(selectedHubLabel, label); s_selectedRowDisabled = !(on); } \
} while (0)
#define FullScreenMenu_DrawValueTextColored(value,y,color,ot) REQUIRE(strlen(value) < 21)
#define FullScreenMenu_DrawPrompt(text,ot) REQUIRE(strlen(text) < 50)
#define FullScreenMenu_DrawPromptLines(text,above,ot) REQUIRE(strlen(text) < 50 && strlen(above) < 50)
#define FullScreenMenu_DrawMessage(title,message,gt,ot) REQUIRE(strlen(message) < 50)
#define FullScreenMenu_DrawScreen(title,dy,scroll,n,i,draw,ctx,gt,ot) do { \
	s_drawnSelectedRow = (i); s_drawnFrame = sdata->frameCounter; \
	for (int k = 0; k < (n); ++k) { draw(ctx,k,0,k == (i),ot); } \
} while (0)
#include <character_icon.h>
#include <game/230/character-select/character_select_list.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include "hub_map_fixture.c"
static int portraitDraws;
static int badgeBoxes;
static struct Icon testPortrait;
struct Icon *LOAD_GetCharacterIcon(struct CharacterReference character)
{
	REQUIRE(character.baseID >= 0 && character.baseID <= NITROS_OXIDE && !character.identity);
	return character.baseID == NITROS_OXIDE ? NULL : &testPortrait;
}
static void MM_CharactersExpanded_DrawRoster(const struct CharacterSelectList *list, int cursor, int firstRow, int top,
                                             const int *ids, struct Icon *(*portrait)(int, bool *, const RECT *))
{
	REQUIRE(list->columns == (ids && list->count < 8 ? list->count : 8));
	REQUIRE(list->visibleRows == (ids && list->count <= 8 ? 1 : 2) && top > 0);
	REQUIRE(cursor >= 0 && cursor < list->count && firstRow == CharacterSelectList_ScrollTo(list, firstRow, cursor));
	const int first = firstRow * list->columns;
	for (int i = first; i < first + list->columns * list->visibleRows && i < list->count; ++i)
	{
		bool dimmed;
		const int racer = ids ? ids[i] : i;
		const RECT cell = {0, 0, 44, 26};
		const int before = badgeBoxes;
		struct Icon *icon = portrait(racer, &dimmed, ids ? &cell : NULL);
		REQUIRE(dimmed == (ArchipelagoKart_RacerState(racer) != AP_RACER_AVAILABLE));
		REQUIRE(badgeBoxes - before == (!ids ? 0 : dimmed ? 5 : racer == ArchipelagoKart_Racer() ? 2 : 0));
		REQUIRE(icon == (ArchipelagoKart_EngineRacer(racer) != NITROS_OXIDE ? &testPortrait : NULL));
		if (icon) { ++portraitDraws; }
	}
}
void UI_EngineStats_DrawRank(int x, int y, int axis, int rank, u32 *ot)
{
	REQUIRE(axis >= 0 && axis < 3 && rank >= -1 && rank < 5);
}
bool APCard_RememberHub(int slot, unsigned long long room, int hub) { return room != 0; }
#define FullScreenMenu_DrawTitle(...) ((void)0)
#define FullScreenMenu_DrawFrame(...) ((void)0)
#define DecalFont_DrawLineOT(text,x,y,font,flags,ot) do { REQUIRE(strlen(text) < 70); (void)(y); } while (0)
#define DecalFont_DrawLineScaledOT(text,x,y,font,flags,scale,ot) do { \
	REQUIRE((scale) >= FP(0.75) && (scale) <= FP(1)); \
	REQUIRE(DecalFont_GetLineWidth((text), (font)) * (scale) / FP(1) <= 424); \
	(void)(y); \
} while (0)
#define CTR_Box_DrawClearBox(box,...) REQUIRE((box)->w > 0)
#define RECTMENU_DrawInnerRect(box,style,ot) REQUIRE((box)->w > 0 && (box)->h > 0 && (style) == 4)
#define FullScreenMenu_DrawGroupedScreenSized(title,rows,h,n,i,draw,ctx,gt,ot) FullScreenMenu_DrawScreen(title,0,NULL,n,i,draw,ctx,gt,ot)
#define CTR_Box_DrawSolidBox(box,...) do { REQUIRE((box)->w > 0 && (box)->h > 0); ++badgeBoxes; } while (0)
// The Solo clients link the real one over this.
__attribute__((weak)) int ArchipelagoSolo_Port(void) { return 0; }
#include <game/230/MM_ArchipelagoHub.c>
#undef CTR_Box_DrawSolidBox
#undef RECTMENU_DrawInnerRect
#undef DecalFont_DrawLineOT
#undef DecalFont_DrawLineScaledOT
#undef CTR_Box_DrawClearBox

void MainFrame_TogglePauseAudio(b32 pause)
{
	REQUIRE(!s_hubUI.atPad);
}

static int selectorDraws;
void RECTMENU_DrawSelf(struct RectMenu *menu, s16 x, s16 y, s16 width)
{
	static const int labels[] = {LNG_TROPHY_RACE, LNG_CTR_CHALLENGE_TITLE, LNG_RELIC_RACE};
	REQUIRE(s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS);
	REQUIRE(!x && !y && width > 0 && menu->posX_curr == 256 && menu->posY_curr == 108);
	REQUIRE(menu->stringIndexTitle == LNG_CHOOSE_RACE_TYPE && menu->state == RECTMENU_STATE_CENTERED);
	REQUIRE(menu->drawStyle == 4 && menu->rowSelected == s_hubUI.cursor);
	int count = HubPage_Count();
	REQUIRE(count >= 1 && count <= 3 && menu->rows[count].stringIndex == RECTMENU_STRING_NONE);
	for (int i = 0; i < count; ++i)
	{
		struct APHubRow row;
		REQUIRE(APHub_AtPad(s_hubUI.hub, s_hubUI.physical, i, &row) && (unsigned)row.mode < len(labels));
		REQUIRE((menu->rows[i].stringIndex & MENU_ROW_LNG_MASK) == labels[row.mode]);
		REQUIRE(!!(menu->rows[i].stringIndex & MENU_ROW_LOCKED) == (row.complete || !row.launch));
	}
	menu->height = (s16)((count + 1) * (data.font_charPixHeight[FONT_BIG] + 3) + 6);
	++selectorDraws;
}

static void tap(u32 key)
{
	sdata->frameCounter++;
	hubPads.gamepad[0].buttonsTapped = key;
	MM_APHub_Update(s_hubUI.racePause ? &s_raceSetup :
	                s_hubUI.page == HUB_SHOP && !s_hubUI.pauseShop ? &s_hubSave : &s_hubPause);
}

static void check_pad_selector(void)
{
	struct APHubRow row;
	REQUIRE(APHub_AtPad(s_hubUI.hub, s_hubUI.physical, 0, &row));
	const int draws = selectorDraws;
	// A Start press rejected during loading can leave this timer set.
	const int savedCooldown = s_gt.cooldownfromPauseUntilUnpause;
	s_gt.cooldownfromPauseUntilUnpause = 5;
	tap(0);
	REQUIRE(selectorDraws == draws + 1 && s_hubUI.cursor == row.preferred);
	tap(BTN_SQUARE);
	REQUIRE(s_hubUI.page == HUB_CHECKS && HubPage_Count() > 0);
	tap(BTN_TRIANGLE);
	REQUIRE(selectorDraws == draws + 2 && s_hubUI.page == HUB_ACTIONS && s_hubUI.cursor == row.preferred);
	REQUIRE(s_gt.cooldownfromPauseUntilUnpause == 5);
	s_gt.cooldownfromPauseUntilUnpause = savedCooldown;
}

// Exercise the real pause page without loading a new venue or changing racers.
static void check_race_setup(int initialSpeed, int direction)
{
	struct GameTracker *g = GAME_TRACKER;
	const u32 mode = g->gameMode1;
	struct GamepadSystem *pads = sdata->gGamepads;
	struct DB *buffer = g->backBuffer;
	struct RectMenu *active = sdata->ptrActiveMenu, *desired = sdata->ptrDesiredMenu;
	const int cooldown = g->cooldownfromPauseUntilUnpause;
	const int racer = ArchipelagoKart_Racer();
	struct Driver *driver = g->drivers[0];
	const int reserves = driver->reserves;
	struct MenuRow base[] = {{.stringIndex = LNG_RESUME}, {.stringIndex = 1}, {.stringIndex = 13},
	                         {.stringIndex = LNG_OPTIONS}, {.stringIndex = LNG_EXPANDED_CHAOS_RULES}, {.stringIndex = RECTMENU_STRING_NONE}};
	struct RectMenu pause = {.rows = base, .rowSelected = 1};
	sdata->gGamepads = &hubPads;
	g->backBuffer = &hubBuffer;
	g->cooldownfromPauseUntilUnpause = 0;
	const u32 excluded[] = {ARCADE_MODE, TIME_TRIAL, BATTLE_MODE, ADVENTURE_ARENA, END_OF_RACE, GAME_CUTSCENE};
	for (int i = 0; i < (int)len(excluded); ++i)
	{
		g->gameMode1 = PAUSE_1 | ADVENTURE_MODE | excluded[i];
		REQUIRE(MM_APHub_RacePause(&pause)->rows == base);
	}
	g->gameMode1 = PAUSE_1 | ADVENTURE_MODE;
	g->numPlyrCurrGame = 2;
	REQUIRE(MM_APHub_RacePause(&pause)->rows == base);
	g->numPlyrCurrGame = 1;
	const u32 races[] = {ADVENTURE_MODE, ADVENTURE_MODE | ADVENTURE_CUP, ADVENTURE_MODE | ADVENTURE_BOSS, RELIC_RACE, CRYSTAL_CHALLENGE};
	for (int i = 0; i < (int)len(races); ++i)
	{
		g->gameMode1 = PAUSE_1 | races[i];
		pause.rows = base;
		REQUIRE(MM_APHub_RacePause(&pause)->rows != base);
		REQUIRE(pause.rows[1].stringIndex == LNG_EXPANDED_AP_KART_SETUP);
		REQUIRE(pause.rows[0].rowOnPressUp == 5 && pause.rows[5].rowOnPressDown == 0);
		for (int j = 1; j <= 5; ++j)
		{
			REQUIRE(pause.rows[j].rowOnPressUp == j - 1 && pause.rows[j - 1].rowOnPressDown == j);
			REQUIRE(pause.rows[j + 1].stringIndex == base[j].stringIndex);
		}
	}
	g->gameMode1 = PAUSE_1 | ADVENTURE_MODE;
	for (int i = 0; i < 2; ++i)
	{
		sdata->ptrActiveMenu = &pause;
		MM_APHub_OpenKartSetup(&pause);
		REQUIRE(MM_APHub_InKartSetup() && sdata->ptrDesiredMenu == &s_raceSetup);
		sdata->ptrActiveMenu = sdata->ptrDesiredMenu;
		sdata->ptrDesiredMenu = NULL;
		REQUIRE(s_hubUI.page == HUB_SETUP && HubPage_Count() == 5);
		char detail[96];
		HubPage_SetupDetail(0, detail, sizeof(detail));
		REQUIRE(strstr(detail, "ON RESUME"));
		const int step = i ? -direction : direction;
		tap(step < 0 ? BTN_LEFT : BTN_RIGHT);
		const int rank = initialSpeed + (i ? 0 : direction);
		REQUIRE(ArchipelagoKart_Stat(0, 0) == rank);
		REQUIRE(s_speedWritten == 100 + 10 * rank);
		for (int j = 0; j < 3; ++j) { tap(BTN_DOWN); }
		const int boost = ArchipelagoKart_Boost(0);
		REQUIRE(s_hubUI.cursor == 3 && boost > 0);
		tap(BTN_LEFT);
		REQUIRE(ArchipelagoKart_Boost(0) == boost - 1);
		tap(BTN_RIGHT);
		REQUIRE(ArchipelagoKart_Boost(0) == boost);
		tap(BTN_DOWN);
		const int slides = ArchipelagoKart_SlideLimit(driver);
		REQUIRE(s_hubUI.cursor == 4 && slides > 0);
		tap(BTN_LEFT);
		REQUIRE(ArchipelagoKart_SlideLimit(driver) == slides - 1);
		tap(BTN_RIGHT);
		REQUIRE(ArchipelagoKart_SlideLimit(driver) == slides);
		tap(i ? BTN_START : BTN_TRIANGLE);
		REQUIRE(sdata->ptrDesiredMenu == &pause && pause.rowSelected == 1 && (g->gameMode1 & PAUSE_1));
		REQUIRE(g->drivers[0] == driver && driver->reserves == reserves && ArchipelagoKart_Racer() == racer);
	}
	// If the driver disappears, return to pause and ignore a pending edit.
	sdata->ptrActiveMenu = &pause;
	MM_APHub_OpenKartSetup(&pause);
	sdata->ptrActiveMenu = sdata->ptrDesiredMenu;
	sdata->ptrDesiredMenu = NULL;
	g->drivers[0] = NULL;
	tap(BTN_RIGHT);
	REQUIRE(sdata->ptrDesiredMenu == &pause && (g->gameMode1 & PAUSE_1));
	g->drivers[0] = driver;
	REQUIRE(ArchipelagoKart_Stat(0, 0) == initialSpeed);
	sdata->ptrActiveMenu = active;
	sdata->ptrDesiredMenu = desired;
	sdata->gGamepads = pads;
	g->gameMode1 = mode;
	g->backBuffer = buffer;
	g->cooldownfromPauseUntilUnpause = cooldown;
}

static void pause_at(int index)
{
	sdata->gGamepads = &hubPads;
	s_gt.backBuffer = &hubBuffer;
	s_gt.gameMode1 |= PAUSE_1;
	REQUIRE(MM_APHub_Pause() == &s_hubPause);
	s_gt.cooldownfromPauseUntilUnpause = 5;
	tap(BTN_DOWN);
	REQUIRE(s_hubUI.cursor == 0);
	s_gt.cooldownfromPauseUntilUnpause = 0;
	tap(0);
	for (int i = 0; i < index; ++i) { tap(BTN_DOWN); }
	REQUIRE(s_hubUI.cursor == index);
	tap(BTN_CROSS);
	tap(0);
}

// Exercise the actual controller, including the scroll position on return.
static void check_shared_group(int group, enum HubPage page, int count)
{
	REQUIRE(HubPage_Local(group) == -1);
	s_hubUI.cursor = group;
	s_hubUI.focusCheck = -1;
	tap(0);
	REQUIRE(!s_hubUI.reportable);
	REQUIRE(!strcmp(selectedHubLabel, page == HUB_HITS ? "SHARED HIT CHECKS" : "SHARED WEAPON CHECKS"));
	tap(BTN_CROSS);
	REQUIRE(s_hubUI.page == page && HubPage_Count() == count && s_hubUI.cursor == 0);
	tap(0);
	if (page == HUB_HITS)
	{
		char route[240];
		const int routes = HubPage_Route(0, route, sizeof(route));
		REQUIRE(routes > 0 && *route);
		if (routes > 1)
		{
			tap(BTN_RIGHT);
			REQUIRE(s_hubUI.route == 1 && s_hubUI.cursor == 0);
			tap(BTN_LEFT);
			REQUIRE(!s_hubUI.route && !s_hubUI.cursor);
		}
	}
	if (count > s_hubUI.scroll.visibleRows)
	{
		tap(BTN_R2);
		REQUIRE(s_hubUI.cursor > 0 && s_hubUI.scroll.offset > 0);
	}
	tap(BTN_TRIANGLE);
	tap(0);
	REQUIRE(s_hubUI.page == HUB_CHECKS && s_hubUI.cursor == group);
	REQUIRE(group >= s_hubUI.scroll.offset && group < s_hubUI.scroll.offset + s_hubUI.scroll.visibleRows);
}

static void pick_activity(int hub, int pad, int activity)
{
	pause_at(HUB_OPEN_TRACKER);
	REQUIRE(s_hubUI.page == HUB_TRACKER);
	for (int i = 0; i < HUB_TAB_COUNT && (s_hubUI.page != HUB_TRACKER || s_hubUI.hub != hub); ++i) { tap(BTN_R1); tap(0); }
	REQUIRE(s_hubUI.page == HUB_TRACKER && s_hubUI.hub == hub);
	int n = HubPage_Count();
	for (int i = 0; i < n && s_hubUI.pads[s_hubUI.cursor] != pad; ++i) { tap(BTN_DOWN); }
	REQUIRE(n && s_hubUI.pads[s_hubUI.cursor] == pad);
	tap(BTN_SQUARE);
	tap(0);
	REQUIRE(s_hubUI.page == HUB_CHECKS && HubPage_Count() > 0);
	struct APHubRow row;
	REQUIRE(HubPage_Activity(0, &row));
	const int locals = row.total - row.shared;
	const int weapons = row.shared - row.hits;
	REQUIRE(HubPage_Count() == locals + (weapons > 0) + (row.hits > 0));
	int lastGroup = -1, lastRaw = -1;
	for (int i = 0; i < row.total - row.shared; ++i)
	{
		const int raw = HubPage_Local(i);
		REQUIRE(raw >= 0 && raw < row.total);
		const enum APHubCheckState state = APHub_CheckState(hub, pad, raw);
		const int group = state == AP_CHECK_IN ? 0 : state == AP_CHECK_DONE ? 2 : 1;
		REQUIRE(group > lastGroup || (group == lastGroup && raw > lastRaw));
		lastGroup = group;
		lastRaw = raw;
	}
	if (row.total - row.shared > 1)
	{
		s_hubUI.focusCheck = HubPage_Local(1);
		s_hubUI.cursor = 0;
		tap(0);
		REQUIRE(s_hubUI.cursor == 1 && s_hubUI.focusCheck == HubPage_Local(1));
	}

	if (weapons)
	{
		check_shared_group(locals, HUB_SHARED, weapons);
	}
	if (row.hits)
	{
		check_shared_group(locals + (weapons > 0), HUB_HITS, row.hits);
	}
	tap(BTN_TRIANGLE);
	tap(0);
	REQUIRE(s_hubUI.pads[s_hubUI.cursor] == pad);
	tap(BTN_CROSS);
	tap(0);
	REQUIRE(s_hubUI.page == HUB_ACTIONS && s_hubUI.physical == pad);
	for (int i = 0; i < activity; ++i) { tap(BTN_DOWN); }
	REQUIRE(s_hubUI.cursor == activity);
	tap(BTN_CROSS);
	REQUIRE(APHub_Pending() && !(s_gt.gameMode1 & PAUSE_1));
}

static void pick_event(int hub, int pad) { pick_activity(hub, pad, 0); }
