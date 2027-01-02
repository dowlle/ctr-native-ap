#pragma once

#include <character_icon.h>
#include <ap_custom_racers.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include <text/content_text.h>
#include "character-select/character_select_list.h"
#include "menu-helpers/MM_FullScreenMenu.c"

enum
{
	AP_RACER_COLUMNS = 8,
	AP_RACER_VISIBLE_ROWS = 2,
	AP_RACER_TOP = 45,
	AP_RACER_NAME_Y = 118,
	AP_RACER_CLASS_Y = 132,
	AP_RACER_STATS_Y = 148,
	AP_RACER_FRAME_ROWS = 11,
};

// The team's order stays fixed through driver changes, unlocks and skin selection.
// Always use the room ID, even when two drivers share an engine racer.
struct APRacerPicker
{
	int count;
	int ids[AP_RACER_MAX];
};

static int APRacer_Open(struct APRacerPicker *picker, int focus)
{
	picker->count = 0;
	const int starter = ArchipelagoKart_TeamStarter();
	const int count = ArchipelagoKart_RosterCount();
	if (starter < 0 || starter >= count || count > AP_RACER_MAX) { return focus; }
	picker->ids[picker->count++] = starter;
	int cursor = 0;
	for (int racer = 0; racer < count; ++racer)
	{
		if (racer == starter) { continue; }
		const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
		if (state != AP_RACER_LOCKED && state != AP_RACER_AVAILABLE) { continue; }
		if (racer == focus) { cursor = picker->count; }
		picker->ids[picker->count++] = racer;
	}
	return cursor;
}

static int APRacer_Unlocked(const struct APRacerPicker *picker)
{
	int unlocked = 0;
	for (int i = 0; i < picker->count; ++i)
	{
		unlocked += ArchipelagoKart_RacerState(picker->ids[i]) == AP_RACER_AVAILABLE;
	}
	return unlocked;
}

// Locked racers may be inspected. FullScreenMenu refuses confirmation
// when the selected name row is disabled.
static bool APRacer_Browsable(int entry, void *context)
{
	(void)entry;
	(void)context;
	return true;
}

static struct CharacterSelectList APRacer_List(int count, bool team)
{
	const int columns = team && count < AP_RACER_COLUMNS ? count : AP_RACER_COLUMNS;
	return (struct CharacterSelectList){
		.count = count, .columns = columns, .visibleRows = team && count <= columns ? 1 : AP_RACER_VISIBLE_ROWS,
		.selectable = APRacer_Browsable,
	};
}

static void APRacer_Navigate(const struct GamepadBuffer *pad, s16 *cursor, int count, int *firstRow, bool team)
{
	if (count <= 0) { *cursor = 0; *firstRow = 0; return; }
	const struct CharacterSelectList list = APRacer_List(count, team);
	const u32 directions = BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN;
	const u32 tap = pad->buttonsTapped | FullScreenMenu_HeldRepeat(pad->buttonsHeldCurrFrame, directions | BTN_L2 | BTN_R2);
	*cursor = (s16)FullScreenMenu_ClampRow(*cursor, count);
	// The full-screen menu's page step is measured in entries.
	struct FullScreenMenu_Scroll page = {.visibleRows = list.columns * list.visibleRows};
	if (tap & directions)
	{
		const int direction = tap & BTN_LEFT ? CHARACTER_SELECT_DIR_LEFT : tap & BTN_RIGHT ? CHARACTER_SELECT_DIR_RIGHT :
		                      tap & BTN_UP ? CHARACTER_SELECT_DIR_UP : CHARACTER_SELECT_DIR_DOWN;
		const int next = CharacterSelectList_Move(&list, *cursor, direction);
		if (next != *cursor)
		{
			*cursor = (s16)next;
			FullScreenMenu_PlayMoveSound();
		}
	}
	else
	{
		FullScreenMenu_NavTapped(tap & (BTN_L2 | BTN_R2 | BTN_CROSS | BTN_CIRCLE), &page, cursor, count);
	}
	*firstRow = CharacterSelectList_ScrollTo(&list, *firstRow, *cursor);
}

// Primitives draw in reverse order. A gold lock stays visible on dimmed
// teammates, and the green stripe follows the driver, independent of focus.
static void APRacer_Badge(const RECT *cell, bool driving, bool locked)
{
	if (!driving && !locked) { return; }
	struct DB *buffer = GAME_TRACKER->backBuffer;
	u32 *ot = buffer->otMem.uiOT;
	const Color dark = MakeColor(18, 19, 33), gold = MakeColor(255, 202, 58), green = MakeColor(94, 255, 134);
	const int x = cell->x + cell->w - 13, y = cell->y + cell->h - 9;
	if (locked)
	{
		RECT key = {x + 4, y + 2, 2, 3}, body = {x, y, 10, 7};
		RECT hole = {x + 3, y - 3, 4, 3}, shackle = {x + 1, y - 5, 8, 6};
		RECT edge = {x - 1, y - 6, 12, 14};
		CTR_Box_DrawSolidBox(&key, &dark, ot, &buffer->primMem);
		CTR_Box_DrawSolidBox(&body, &gold, ot, &buffer->primMem);
		CTR_Box_DrawSolidBox(&hole, &dark, ot, &buffer->primMem);
		CTR_Box_DrawSolidBox(&shackle, &gold, ot, &buffer->primMem);
		CTR_Box_DrawSolidBox(&edge, &dark, ot, &buffer->primMem);
	}
	else
	{
		RECT stripe = {cell->x + 4, y + 4, cell->w - 8, 3}, edge = {cell->x + 3, y + 3, cell->w - 6, 5};
		CTR_Box_DrawSolidBox(&stripe, &green, ot, &buffer->primMem);
		CTR_Box_DrawSolidBox(&edge, &dark, ot, &buffer->primMem);
	}
}

static struct Icon *APRacer_Portrait(int racer, bool *dimmed, const RECT *cell)
{
	const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
	*dimmed = state != AP_RACER_AVAILABLE;
	if (cell) { APRacer_Badge(cell, racer == ArchipelagoKart_Racer(), state == AP_RACER_LOCKED); }
	struct CharacterReference look;
	return ArchipelagoKart_Look(racer, 0, &look) ? LOAD_GetCharacterIcon(look) : NULL;
}

static void APRacer_DrawName(const void *context, int racer, int y, bool selected, u32 *ot)
{
	(void)context;
	(void)selected;
	const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
	const bool enabled = state == AP_RACER_AVAILABLE;
	const bool driving = racer == ArchipelagoKart_Racer();
	const char *status = enabled ? (driving ? "DRIVING" : "AVAILABLE") :
	                     state == AP_RACER_LOCKED ? "LOCKED" : state == AP_RACER_OUTSIDE ? "NOT ON YOUR TEAM" : "UNAVAILABLE";
	char name[96];
	ContentText_Fit(name, sizeof(name), ArchipelagoKart_RacerName(racer), 272, FONT_SMALL);
	FullScreenMenu_DrawRowLabelEnabled(name, enabled, y, ot);
	FullScreenMenu_DrawValueTextColored(status, y, driving ? LIGHT_GREEN : enabled ? WHITE : GRAY, ot);
}

static void APRacer_DrawStats(int racer, u32 *ot)
{
	static const char *const ranks[] = {"VERY LOW", "LOW", "MEDIUM", "HIGH", "VERY HIGH"};
	struct ArchipelagoKartPreview p;
	ArchipelagoKart_Preview(racer, &p);
	char engine[64], limit[64] = "UNAVAILABLE";
	if (p.boost == 0) { snprintf(limit, sizeof(limit), "NO BOOST"); }
	else if (p.boost > 0)
	{
		// The class beside it needs the rest of the line.
		snprintf(limit, sizeof(limit), "%s, %d SLIDE%s", ArchipelagoKart_BoostName(p.boost), p.slides, p.slides == 1 ? "" : "S");
	}
	const int width = FULLSCREEN_MENU_VALUE_X - FULLSCREEN_MENU_LABEL_X - 12 - DecalFont_GetLineWidth(limit, FONT_SMALL);
	ContentText_Fit(engine, sizeof(engine), UI_EngineStats_ClassName(ArchipelagoKart_Class(racer)), width, FONT_SMALL);
	DecalFont_DrawLineOT(engine, FULLSCREEN_MENU_LABEL_X, AP_RACER_CLASS_Y, FONT_SMALL, WHITE, ot);
	DecalFont_DrawLineOT(limit, FULLSCREEN_MENU_VALUE_X, AP_RACER_CLASS_Y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, ot);
	for (int axis = 0; axis < (int)len(p.ranks); ++axis)
	{
		const int y = AP_RACER_STATS_Y + FULLSCREEN_MENU_ROW_SPACING * axis;
		const int rank = p.ranks[axis];
		const bool known = (unsigned)rank < len(ranks);
		UI_EngineStats_DrawRank(FULLSCREEN_MENU_LABEL_X, y, axis, rank, ot);
		FullScreenMenu_DrawValueTextColored(known ? ranks[rank] : "UNAVAILABLE", y, known ? WHITE : GRAY, ot);
	}
}

static void APRacer_DrawGrid(const char *title, int count, int cursor, int firstRow, const int *ids, u32 *ot)
{
	if (cursor < 0 || cursor >= count) { return; }
	const struct CharacterSelectList list = APRacer_List(count, ids != NULL);
	const int racer = ids ? ids[cursor] : cursor;
	firstRow = CharacterSelectList_ScrollTo(&list, firstRow, cursor);
	FullScreenMenu_BeginRowDraw(cursor);
	const int top = AP_RACER_TOP + (list.visibleRows == 1 ? 16 : 0);
	MM_CharactersExpanded_DrawRoster(&list, cursor, firstRow, top, ids, APRacer_Portrait);
	FullScreenMenu_CallDrawRow(APRacer_DrawName, NULL, racer, AP_RACER_NAME_Y, true, ot);
	APRacer_DrawStats(racer, ot);
	FullScreenMenu_DrawTitle(title, AP_RACER_FRAME_ROWS, 0, ot);
	FullScreenMenu_DrawFrame(AP_RACER_FRAME_ROWS);
}
