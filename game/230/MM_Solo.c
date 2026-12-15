#include <platform/native_menu.h>
#include "../../ap/ap_save_room.h"
#ifdef CTR_CUSTOM_PACKAGES
#include <platform/native_track_credit.h>
#include <platform/native_assets.h>
#endif
/* Play Solo (#89): Options > Connection > Play Solo, and the title screen's
   PLAY SOLO row (decision 30), which opens the same pages.
   Included by MM_ConfigMenu.c in the AP player client (CTR_AP, not
   CTR_AP_AUTHORING), ahead of MM_ConfigProc_Connection.

   Pages:
     Home     your solo seeds (Cross resumes, Square opens Details), then
              New solo seed, Import room file, Import YAML file, and the
              AP-Pie YAML builder. Triangle leaves Play Solo.
     New      bundled presets, saved YAMLs, then YAMLs in solo/inbox.
     Options  every option of the world (alpha2), in groups. The first level
              lists the groups with how many options each has changed from
              the preset; Cross opens one and Triangle returns. Inside a
              group Left / Right change a value, Square shows the help text. A row is one line when the full name and
              value fit, otherwise the value takes a second line, right
              aligned: names and values are never cut (Deck menu scan,
              2026-11-03). DeathLink is off in solo and has no row.
              A set option (Crystal Arenas, the boss pools, Podium Rungs) is
              a row with "4 of 7"; Cross opens its checklist, one row per
              entry: Cross checks or unchecks, the option's default rows are
              marked. Trap Weights is a row with "Defaults" or "2 custom";
              Cross opens its page, one number row per trap from the world's
              trap registry (A3-22): Left / Right move a weight from 0 to the
              option's maximum, Square resets a row after two presses and
              the grey number shows what that default is. A guard the world
              would refuse (more Crystal
              Challenges than arenas checked, a pool too small) shows its
              reason in red, and Continue opens that row instead (A2-41).
     Tracks   installed custom tracks for a preset (decision 32) or an
              imported or inbox YAML (round 2 decision 5), shown only
              when there are any: Cross cycles off, in the pool, own pad.
              An imported track without laps asks for them first: Left /
              Right pick 1 to 7, Cross keeps them (ruling of 2026-11-02).
     Review   slot name (Cross edits it) and Generate.
     Busy     a runtime job with its phase; Triangle/Start cancels generation.
     Session  starting, connecting, connected or the reason it failed.
   The runtime, jobs and session live in ap/ap_solo.cpp; the option rules in
   ap/ap_solo_logic.hpp.

   Layout (512 x 216, FONT_SMALL advances 13 pixels): every text stays between
   SOLO_EDGE_L and SOLO_EDGE_R, inside the menu frame. The list holds nine lines
   from SOLO_LIST_Y, two help lines follow at SOLO_HELP_Y and the footer at
   SOLO_FOOTER_Y. A dimmed panel sits behind the list and help, as on the Track
   Manager, so the logo does not show through. tools/test-solo-layout.c checks
   the bounds. */

#define SOLO_ROWS 9
#define SOLO_LIST_Y 0x38
#define SOLO_ROW_H 0x0C
#define SOLO_EDGE_L 0x18
#define SOLO_EDGE_R 0x1E8
#define SOLO_TEXT_W (SOLO_EDGE_R - SOLO_EDGE_L) /* centred lines */
#define SOLO_ROW_X 0x38
#define SOLO_ROW_R 0x1C8                         /* right edge of a row's value */
#define SOLO_ROW_W (SOLO_ROW_R - SOLO_ROW_X)
#define SOLO_HELP_Y 0xA8
#define SOLO_FOOTER_Y 0xC4
/* The slim scroll bar of a list that has more rows than fit (A4-36): `lines`
   text lines from y, of which `shown` rows are on screen starting at row `top`
   out of `total`. Right of the row highlight, inside the menu frame. */
#define SOLO_BAR_X 0x1E0
static void MM_Solo_ScrollBarAt(int y, int lines, int total, int shown, int top, uint32_t *ot)
{
	CTR_MenuDrawScrollBar(SOLO_BAR_X, y - 2, lines * SOLO_ROW_H, total, shown, top, ot);
}
#define SOLO_AP_PIE_URL "https://ap-pie.com/yaml-builder/ctr"

enum SoloPage
{
	SOLO_OFF = 0,
	SOLO_HOME,
	SOLO_DETAILS,
	SOLO_PREVIEW,
	SOLO_BIND,
	SOLO_ROSTER,
	SOLO_PLAYERS,
	SOLO_NEW,
	SOLO_OPTIONS,
	SOLO_TRACKS,
	SOLO_HELP,
	SOLO_REVIEW,
	SOLO_PAD_PREVIEW,
	SOLO_BUSY,
	SOLO_SESSION,
	SOLO_GENERATION_ERROR,
	SOLO_MESSAGE,
};

enum SoloBusyJob
{
	SOLO_JOB_LIST = 0,
	SOLO_JOB_DESCRIBE,
	SOLO_JOB_GENERATE,
	SOLO_JOB_IMPORT_ROOM,
	SOLO_JOB_IMPORT_YAML,
	SOLO_JOB_TRACKS,
	SOLO_JOB_SAVE_ROOM_YAML,
	SOLO_JOB_PAD_PREVIEW,
	SOLO_JOB_REGENERATE,
};

static int s_soloPage;
static char s_soloPadPreview[AP_SOLO_MAX_PLAYERS][768];
static int s_soloSel;
static int s_soloTop;
static int s_soloBusyJob;
static int s_soloDeleteArmed;
static int s_soloFromOptions;   /* the Review page came from the Options page */
static int s_soloYamlReturnPage;
static int s_soloFromTracks;    /* ... by way of the Tracks page */
static int s_soloHighlight = -1; /* option row to highlight after an option error */
static int s_soloHelpRow;
static int s_soloHelpTop;       /* first help line shown (Up / Down scroll) */
static int s_soloGroup = -1;    /* open option group, -1 the group list */
static int s_soloGroupSel;      /* the group list's selection, kept while a group is open */
static int s_soloGroupTop;
static int s_soloResetRow = -1;
static int s_soloList = -1;     /* open checklist or weights page: the option's index, -1 none */
static int s_soloListSel;       /* the group page's selection, kept while a checklist is open */
static int s_soloListTop;
static int s_soloEditing;
static int s_soloEditJustEnded;  /* the frame an edit resolved: no navigation */
static int s_soloPadPrev;
static struct APSoloRoomInfo s_soloRoom;
static char s_soloOpenAfterList[sizeof s_soloRoom.roomId];
static int s_soloShowNewDetails;
static int s_soloConfirmRow = -1;
static int s_soloSettingsTarget = -1;
static int s_soloCount = 1, s_soloSources[4], s_soloFirstSource, s_soloEditingPlayer;
static char s_soloExtraNames[3][64];
static int s_soloNameError = -1;
static int s_soloRows[4], s_soloBindPlayer, s_soloBindAll;
static struct APSoloStartInfo s_soloStart;
static char s_soloName[AP_SOLO_TEXT];
static char s_soloNameBackup[AP_SOLO_TEXT];
static char s_soloNameInitial[AP_SOLO_TEXT];
static char s_soloPassword[64];
static char s_soloPasswordBackup[64];
static char s_soloMsg[256];

static int s_soloPickKind;       /* SOLO_JOB_IMPORT_ROOM or SOLO_JOB_IMPORT_YAML */
static int s_soloLapsFailed;     /* the Tracks page could not keep a track's laps */

/* Word-wrapped FONT_SMALL text: lines `skip` to `skip + lines - 1` are drawn
   (none when `lines` is 0, which only counts); with `ellipsis`, text that does not fit ends the
   last drawn line with "...". `flags` is the colour, optionally
   with JUSTIFY_CENTER (x is then the centre). Returns how many lines the whole
   text wraps to. */
static int MM_Solo_WrapLines(const char *text, int x, int y, int width, int lines, int skip, int ellipsis, int flags,
                              uint32_t *ot)
{
	char line[200];
	const char *cursor = text;
	int i;
	for (i = 0; *cursor; i++)
	{
		size_t n = 0, cut = 0;
		while (cursor[n] && cursor[n] != '\n' && n + 4 < sizeof line)
		{
			line[n] = cursor[n];
			line[n + 1] = '\0';
			if (DecalFont_GetLineWidth(line, FONT_SMALL) > width) break;
			if (cursor[n] == ' ') cut = n;
			n++;
		}
		/* Break at the last space, unless that leaves most of the line empty
		   (a long file name): then break inside the word. */
		if (cursor[n] && cursor[n] != '\n' && cut > 0 && cut >= n / 2) n = cut;
		if (n == 0 && *cursor != '\n' && *cursor != ' ') n = 1; /* a glyph wider than the line still advances */
		line[n] = '\0';
		cursor += n;
		while (*cursor == ' ' || *cursor == '\n') cursor++;
		if (lines > 0 && i >= skip && i < skip + lines)
		{
			if (ellipsis && *cursor && i + 1 == skip + lines)
			{
				for (;;)
				{
					memcpy(line + n, "...", 4);
					if (DecalFont_GetLineWidth(line, FONT_SMALL) <= width || n == 0) break;
					n--;
				}
			}
			DecalFont_DrawLineOT(line, x, y + (i - skip) * SOLO_ROW_H, FONT_SMALL, flags, ot);
		}
	}
	return i;
}

static void MM_Solo_DrawWrapped(const char *text, int x, int y, int width, int lines, int flags, uint32_t *ot)
{
	MM_Solo_WrapLines(text, x, y, width, lines, 0, 1, flags, ot);
}

static void MM_Solo_FitFont(const char *text, char *out, size_t size, int width, int font)
{
	size_t n;
	snprintf(out, size, "%s", text);
	n = strlen(out);
	if (DecalFont_GetLineWidth(out, font) <= width) return;
	while (n > 0)
	{
		n--;
		if (n + 4 > size) continue;
		memcpy(out + n, "...", 4);
		if (DecalFont_GetLineWidth(out, font) <= width) return;
	}
	out[0] = '\0';
}

static void MM_Solo_Fit(const char *text, char *out, size_t size, int width)
{
	MM_Solo_FitFont(text, out, size, width, FONT_SMALL);
}

/* `prefix` then as much of the end of `text` as fits, "..." in front of a
   shortened end: a path keeps its last folders (the inbox line). */
static void MM_Solo_FitLeft(const char *prefix, const char *text, char *out, size_t size, int width)
{
	const char *tail = text;
	snprintf(out, size, "%s%s", prefix, text);
	while (*tail && DecalFont_GetLineWidth(out, FONT_SMALL) > width)
	{
		tail++;
		snprintf(out, size, "%s...%s", prefix, tail);
	}
}

/* The page title in the big font; a name too long for it (an option's help
   page) is drawn in the small font instead of being cut. */
static void MM_Solo_Title(const char *title, uint32_t *ot)
{
	char fit[160];
	if (DecalFont_GetLineWidth((char *)title, FONT_BIG) <= SOLO_TEXT_W)
	{
		DecalFont_DrawLineOT((char *)title, 0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
		return;
	}
	MM_Solo_Fit(title, fit, sizeof fit, SOLO_TEXT_W);
	DecalFont_DrawLineOT(fit, 0x100, 0x1C, FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
}

static void MM_Solo_Footer(const char *hint, uint32_t *ot)
{
	char fit[160];
	MM_Solo_Fit(hint, fit, sizeof fit, SOLO_TEXT_W);
	DecalFont_DrawLineOT(fit, 0x100, SOLO_FOOTER_Y, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
}

/* Up to two centred help lines above the footer. */
static void MM_Solo_Help(const char *text, int flags, uint32_t *ot)
{
	MM_Solo_DrawWrapped(text, 0x100, SOLO_HELP_Y, SOLO_TEXT_W, 2, JUSTIFY_CENTER | flags, ot);
}

static void MM_Solo_HighlightLines(int y, int lines, uint32_t *ot)
{
	RECT sel = {0x30, y - 2, 0x1A0, SOLO_ROW_H * lines};
	CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
}

static void MM_Solo_Highlight(int y, uint32_t *ot)
{
	MM_Solo_HighlightLines(y, 1, ot);
}

/* The dimmed panel behind the list and help lines, drawn after the text so it
   sits behind it (Track Manager does the same). */
static void MM_Solo_Panel(uint32_t *ot)
{
	RECT panel = {0x14, 0x32, 0x1D8, 0x8E};
	RECTMENU_DrawInnerRect(&panel, 0, ot);
}

static int s_soloRowsShown = SOLO_ROWS; /* list rows of the current page */

/* Up / Down over `count` rows, keeping the selection in view. */
static void MM_Solo_Navigate(struct GamepadBuffer *pad, int count)
{
	const int previous = s_soloSel;
	if (count <= 0)
	{
		s_soloSel = 0;
		return;
	}
	if ((pad->buttonsTapped & BTN_UP) != 0)
	{
		s_soloSel = s_soloSel > 0 ? s_soloSel - 1 : count - 1;
		s_soloDeleteArmed = 0;
		OtherFX_Play(0, 1);
	}
	if ((pad->buttonsTapped & BTN_DOWN) != 0)
	{
		s_soloSel = s_soloSel < count - 1 ? s_soloSel + 1 : 0;
		s_soloDeleteArmed = 0;
		OtherFX_Play(0, 1);
	}
	if (s_soloSel >= count) s_soloSel = count - 1;
	if (s_soloSel != previous)
	{
		DecalFont_ResetLineBox(TEXT_SLOT_SOLO);
		DecalFont_ResetLineBox(TEXT_SLOT_SOLO_VALUE);
	}
	if (s_soloSel < s_soloTop) s_soloTop = s_soloSel;
	if (s_soloSel >= s_soloTop + s_soloRowsShown) s_soloTop = s_soloSel - s_soloRowsShown + 1;
}

static void MM_Solo_Go(int page)
{
	if (s_soloPage == SOLO_PAD_PREVIEW)
		memset(s_soloPadPreview, 0, sizeof s_soloPadPreview);
	s_soloResetRow = -1;
	s_soloYamlReturnPage = 0;
	/* A message that was to return to Options or Custom Tracks is gone once
	   any page is chosen another way (for example Back to the seed list). */
	if (s_soloFromOptions > 1)
		s_soloFromOptions = 1;
	s_soloPage = page;
	s_soloSel = 0;
	s_soloTop = 0;
	s_soloDeleteArmed = 0;
	if (page == SOLO_OPTIONS)
	{
		s_soloGroup = -1;
		s_soloList = -1;
	}
}

static void MM_Solo_Busy(int job);

static int MM_Solo_StartSetup(int job);

static void MM_Solo_SaveRoomYaml(int fromReview)
{
	if (MM_Solo_StartSetup(SOLO_JOB_SAVE_ROOM_YAML))
	{
		s_soloYamlReturnPage = fromReview ? SOLO_REVIEW : SOLO_TRACKS;
		OtherFX_Play(1, 1);
		MM_Solo_Busy(SOLO_JOB_SAVE_ROOM_YAML);
	}
	else
		OtherFX_Play(5, 1);
}

/* 1 while the message on screen stopped Play Solo from opening (a missing
   file, PS1): dismissing it leaves Play Solo whatever the player did meanwhile,
   so Home is never entered without its room list being loaded. */
static int s_soloMsgLeaves;

static void MM_Solo_Message(const char *text)
{
	snprintf(s_soloMsg, sizeof s_soloMsg, "%s", text);
	s_soloMsgLeaves = 0;
	MM_Solo_Go(SOLO_MESSAGE);
}

static void MM_Solo_Busy(int job)
{
	s_soloBusyJob = job;
	s_soloPage = SOLO_BUSY;
}

static void MM_Solo_Refresh(void)
{
	if (AP_Solo_ListStart())
		MM_Solo_Busy(SOLO_JOB_LIST);
	else
	{
		s_soloOpenAfterList[0] = 0;
		MM_Solo_Go(SOLO_HOME);
	}
}

/* Back closes Play Solo's own pages before leaving the Connection page. */
static int MM_Solo_ConsumesBack(void)
{
	return s_soloPage != SOLO_OFF;
}

static void MM_Solo_Open(void)
{
	s_soloSettingsTarget = -1;
	s_soloMsgLeaves = 0;
	// Box Author Mode is on (ap/ap_author_gate.h): no solo room starts. The
	// message and the Connection page status both say why. Every entry, the
	// Connection page row and the title screen's PLAY SOLO, comes through here.
	if (ap_net_dial_blocked())
	{
		MM_Solo_Message("Box Author Mode is on. Turn it off in Options > Authoring.");
		return;
	}
	if (!AP_Solo_RuntimePresent())
	{
		const char *problem = AP_Solo_RuntimeProblem();
		MM_Solo_Message(problem ? problem : "Solo runtime is missing. Reinstall or update the client.");
		s_soloMsgLeaves = 1;
		return;
	}
	if (!AP_Solo_SessionActive())
	{
		/* ctr.apworld beside the game: only listing works without it (PS1). A
		   running session keeps its Home page, where it can be stopped. */
		const char *problem = AP_Solo_RuntimeProblem();
		if (problem)
		{
			MM_Solo_Message(problem);
			s_soloMsgLeaves = 1;
			return;
		}
	}
	if (s_soloName[0] == '\0')
		snprintf(s_soloName, sizeof s_soloName, "%s", g_config.slot[0] ? g_config.slot : "Player");
	MM_Solo_Refresh();
}

static void MM_Solo_Pick(int kind)
{
	if (AP_Solo_PickStart(kind == SOLO_JOB_IMPORT_ROOM))
		s_soloPickKind = kind;
}

static void MM_Solo_OpenForSave(int row)
{
	MM_Solo_Open();
	if (row >= 0 && row < 4) s_soloSettingsTarget = row;
}

static int MM_Solo_BoundRow(const char *roomId, const char *player)
{
	APSaveRoom room;
	if (s_soloSettingsTarget >= 0 && AP_SaveRoom_Read(s_soloSettingsTarget, &room) &&
	    room.kind == AP_SAVE_ROOM_SOLO && !strcmp(room.roomId, roomId) && !strcmp(room.player, player))
		return s_soloSettingsTarget;
	return AP_SaveRoom_FindSolo(roomId, player);
}

static void MM_Solo_PollPick(void)
{
	char path[1024];
	const int took = AP_Solo_PickTake(path, sizeof path);
	if (took == -2)
		MM_Solo_Message("The path of that file is too long. Move it to a shorter folder, or use the inbox.");
	if (took != 1)
		return;
	if (s_soloPickKind == SOLO_JOB_IMPORT_ROOM ? AP_Solo_ImportRoomStart(path) : AP_Solo_ImportYamlStart(path))
		MM_Solo_Busy(s_soloPickKind);
}

static void MM_Solo_PlayBound(int row)
{
	if (AP_SaveRoom_RequestPlay(row))
		MM_Solo_Go(SOLO_OFF);
	else
		MM_Solo_Message("Could not open that Adventure save.");
}

static void MM_Solo_StartSession(const char *roomId)
{
	if (s_soloRoom.playerCount > 1)
	{
		int bound = 0;
		for (int i = 0; i < s_soloRoom.playerCount; i++)
		{
			s_soloRows[i] = MM_Solo_BoundRow(roomId, s_soloRoom.players[i].name);
			bound += s_soloRows[i] >= 0;
		}
		s_soloBindAll = bound == 0 && s_soloSettingsTarget < 0;
		s_soloBindPlayer = 0;
		s_soloConfirmRow = -1;
		MM_Solo_Go(s_soloBindAll ? SOLO_BIND : SOLO_ROSTER);
		return;
	}
	const int row = MM_Solo_BoundRow(roomId, s_soloRoom.slot);
	if (s_roomDraftOnly && (row < 0 || row == s_soloSettingsTarget))
	{
		SaveRoom_PickSolo(roomId, s_soloRoom.slot, s_soloRoom.seedName);
		MM_Solo_Go(SOLO_OFF);
		return;
	}
	if (row >= 0)
	{
		if (s_soloSettingsTarget < 0) MM_Solo_PlayBound(row);
		else if (s_soloSettingsTarget == row) MM_Solo_Go(SOLO_OFF);
		else MM_Solo_Message("Another Adventure save already plays this player.");
	}
	else
	{
		s_soloConfirmRow = -1;
		MM_Solo_Go(SOLO_BIND);
		if (s_soloSettingsTarget >= 0) s_soloSel = s_soloSettingsTarget;
	}
}

static void MM_Solo_PageBind(uint32_t *ot, struct GamepadBuffer *pad)
{
	int i;
	char line[220], room[160];
	const int multi = s_soloRoom.playerCount > 1;
	const char *name = multi ? s_soloRoom.players[s_soloBindPlayer].name : s_soloRoom.slot;
	int occupied = 0;
	if (s_soloSettingsTarget >= 0) s_soloSel = s_soloSettingsTarget;
	else MM_Solo_Navigate(pad, 4);
	for (i = 0; multi && i < s_soloRoom.playerCount; i++)
		if (s_soloSettingsTarget < 0 && s_soloRows[i] == s_soloSel && i != s_soloBindPlayer) occupied = 1;
	if (s_soloSel != s_soloConfirmRow) s_soloConfirmRow = -1;
	if (!occupied && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)))
	{
		if (s_soloConfirmRow == s_soloSel)
		{
			if (multi && s_soloBindAll)
			{
				const char *names[4];
				s_soloRows[s_soloBindPlayer++] = s_soloSel;
				s_soloConfirmRow = -1;
				if (s_soloBindPlayer < s_soloRoom.playerCount)
				{
					MM_Solo_Go(SOLO_BIND);
					return;
				}
				for (i = 0; i < s_soloRoom.playerCount; i++) names[i] = s_soloRoom.players[i].name;
				if (AP_SaveRoom_BindSoloMany(s_soloRows, names, s_soloRoom.playerCount, s_soloRoom.roomId))
					MM_Solo_Go(SOLO_ROSTER);
				else MM_Solo_Message("Could not save those room connections.");
			}
			else if (!AP_SaveRoom_BindSolo(s_soloSel, s_soloRoom.roomId, name))
				MM_Solo_Message("Could not save that room connection.");
			else if (s_soloSettingsTarget >= 0)
				MM_Solo_Go(SOLO_OFF);
			else
				MM_Solo_PlayBound(s_soloSel);
			return;
		}
		s_soloConfirmRow = s_soloSel;
	}
	MM_Solo_Title(s_soloSettingsTarget >= 0 ? "Confirm save connection" : multi ? "Which save slots join?" : "Choose an Adventure save", ot);
	for (i = 0; i < 4; i++)
	{
		AP_SaveRoom_Describe(i, room, sizeof room);
		for (int j = 0; s_soloBindAll && multi && j < s_soloRoom.playerCount; j++)
			if (s_soloRows[j] == i) snprintf(room, sizeof room, "Chosen for %s", s_soloRoom.players[j].name);
		snprintf(line, sizeof line, "Slot %d: %s", i + 1, room);
		DecalFont_DrawLineBox(line, SOLO_ROW_X, SOLO_LIST_Y + i * SOLO_ROW_H, SOLO_ROW_W, FONT_SMALL,
		    WHITE, i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
	}
	MM_Solo_Highlight(SOLO_LIST_Y + s_soloSel * SOLO_ROW_H, ot);
	APSaveRoom current;
	const int replace = s_soloConfirmRow >= 0 && AP_SaveRoom_Read(s_soloSel, &current) &&
	                    current.kind != AP_SAVE_ROOM_NONE;
	snprintf(line, sizeof line, occupied ? "Choose a different save for %.110s." :
	         replace ? "Replace this connection with %.110s? Confirm again." :
	         s_soloConfirmRow >= 0 ? "Use this save for %.110s? Press again to confirm." : "Choose a save for %.110s.", name);
	MM_Solo_Help(line, WHITE, ot);
	MM_Solo_Footer(NativeMenu_Labels("*: SELECT   ^: BACK"), ot);
}

/* ---- pages ---- */
static void MM_Solo_PageRoster(uint32_t *ot, struct GamepadBuffer *pad)
{
	char line[160], progress[48], row[32];
	MM_Solo_Navigate(pad, s_soloRoom.playerCount);
	if (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE))
	{
		s_soloBindPlayer = s_soloSel;
		s_soloBindAll = 0;
		if (s_roomDraftOnly && (s_soloRows[s_soloSel] < 0 || s_soloRows[s_soloSel] == s_soloSettingsTarget))
		{
			SaveRoom_PickSolo(s_soloRoom.roomId, s_soloRoom.players[s_soloSel].name, s_soloRoom.seedName);
			MM_Solo_Go(SOLO_OFF);
		}
		else if (s_soloRows[s_soloSel] >= 0)
		{
			if (s_soloSettingsTarget < 0) MM_Solo_PlayBound(s_soloRows[s_soloSel]);
			else if (s_soloRows[s_soloSel] == s_soloSettingsTarget) MM_Solo_Go(SOLO_OFF);
			else OtherFX_Play(5, 1);
		}
		else { s_soloConfirmRow = -1; MM_Solo_Go(SOLO_BIND); }
		return;
	}
	MM_Solo_Title(s_soloRoom.done ? "Seed complete" : "Choose a player", ot);
	for (int i = 0; i < s_soloRoom.playerCount; i++)
	{
		const struct APSoloPlayer *p = &s_soloRoom.players[i];
		if (s_soloRows[i] >= 0) snprintf(row, sizeof row, "Slot %d", s_soloRows[i] + 1);
		else snprintf(row, sizeof row, "No save");
		if (p->goal) snprintf(progress, sizeof progress, "Goal done");
		else if (p->checksDone >= 0) snprintf(progress, sizeof progress, "%d/%d", p->checksDone, p->checksTotal);
		else snprintf(progress, sizeof progress, "Checks unknown");
		snprintf(line, sizeof line, "%s  %s  %s", p->name, row, progress);
		const int taken = s_soloSettingsTarget >= 0 && s_soloRows[i] >= 0 && s_soloRows[i] != s_soloSettingsTarget;
		DecalFont_DrawLineBox(line, SOLO_ROW_X, SOLO_LIST_Y+i*SOLO_ROW_H, SOLO_ROW_W, FONT_SMALL, taken ? GRAY : WHITE,
		                     i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
	}
	MM_Solo_Highlight(SOLO_LIST_Y+s_soloSel*SOLO_ROW_H, ot);
	MM_Solo_Footer(NativeMenu_Labels("*: SELECT   ^: BACK"), ot);
}

#define SOLO_HOME_ACTIONS 4
static const char *const s_soloHomeActions[SOLO_HOME_ACTIONS] = {
	"New solo seed",
	"Import room file",
	"Import YAML file",
	"Build a YAML on AP-Pie",
};

static void MM_Solo_PageHome(uint32_t *ot, struct GamepadBuffer *pad)
{
	const int rooms = AP_Solo_RoomCount();
	const int stopRow = !s_roomDraftOnly && AP_Solo_SessionActive() ? 1 : 0;
	const int count = stopRow + rooms + SOLO_HOME_ACTIONS;
	char line[160], fit[160];
	int i;

	const int listY = SOLO_LIST_Y + (rooms == 0 ? SOLO_ROW_H : 0); /* below "No solo seeds yet." */

	s_soloRowsShown = rooms == 0 ? SOLO_ROWS - 1 : SOLO_ROWS;
	MM_Solo_Navigate(pad, count);
	if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		const int row = s_soloSel - stopRow;
		OtherFX_Play(1, 1);
		if (stopRow && s_soloSel == 0)
			AP_Solo_SessionStop();
		else if (row < rooms)
		{
			if (AP_Solo_RoomGet(row, &s_soloRoom))
				MM_Solo_StartSession(s_soloRoom.roomId);
		}
		else if (row == rooms)
			MM_Solo_Go(SOLO_NEW);
		else if (row == rooms + 1)
			MM_Solo_Pick(SOLO_JOB_IMPORT_ROOM);
		else if (row == rooms + 2)
			MM_Solo_Pick(SOLO_JOB_IMPORT_YAML);
		else
			Platform_OpenURL(SOLO_AP_PIE_URL);
		return;
	}
	if (!s_roomDraftOnly && (pad->buttonsTapped & BTN_SQUARE) != 0 && s_soloSel >= stopRow && s_soloSel - stopRow < rooms)
	{
		if (AP_Solo_RoomGet(s_soloSel - stopRow, &s_soloRoom))
		{
			OtherFX_Play(1, 1);
			MM_Solo_Go(SOLO_DETAILS);
		}
		return;
	}

	MM_Solo_Title("Play Solo", ot);
	if (rooms == 0)
		DecalFont_DrawLineOT("No solo seeds yet.", SOLO_ROW_X, SOLO_LIST_Y, FONT_SMALL, GRAY, ot);
	for (i = s_soloTop; i < count && i < s_soloTop + s_soloRowsShown; i++)
	{
		const int y = listY + (i - s_soloTop) * SOLO_ROW_H;
		const int row = i - stopRow;
		int color = ORANGE;
		if (stopRow && i == 0)
		{
			snprintf(line, sizeof line, "Stop the solo session");
			color = WHITE;
		}
		else if (row < rooms)
		{
			struct APSoloRoomInfo r;
			AP_Solo_RoomGet(row, &r);
			if (r.playerCount > 1)
				snprintf(line, sizeof line, "%s  %d players%s%s", r.seedName, r.playerCount,
				        r.done ? "  Done" : "", r.versionMatches ? "" : "  OLD VERSION");
			else if (r.checksDone >= 0)
				snprintf(line, sizeof line, "%s  %d/%d  %s%s", r.slot, r.checksDone, r.checksTotal, r.created,
				         r.versionMatches ? "" : "  OLD VERSION");
			else
				snprintf(line, sizeof line, "%s  %s", r.slot, r.created);
			color = r.versionMatches ? WHITE : RED;
			if (s_soloSettingsTarget >= 0 && r.playerCount <= 1)
			{
				int row = MM_Solo_BoundRow(r.roomId, r.slot);
				if (row >= 0 && row != s_soloSettingsTarget)
				{
					snprintf(line, sizeof line, "%.120s  Plays in Slot %d", r.slot, row + 1);
					color = GRAY;
				}
			}
			if (AP_Solo_SessionActive() && strcmp(AP_Solo_SessionRoom(), r.roomId) == 0)
				color = ORANGE;
		}
		else
			snprintf(line, sizeof line, "%s", s_soloHomeActions[row - rooms]);
		DecalFont_DrawLineBox(line, SOLO_ROW_X, y, SOLO_ROW_W, FONT_SMALL, color,
		    i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
		if (i == s_soloSel)
			MM_Solo_Highlight(y, ot);
	}
	MM_Solo_ScrollBarAt(listY, s_soloRowsShown, count, s_soloRowsShown, s_soloTop, ot);
	if (AP_Solo_InboxPath()[0])
	{
		/* A long path keeps its end: "Inbox: ...folder/solo/inbox". */
		MM_Solo_FitLeft("Inbox: ", AP_Solo_InboxPath(), fit, sizeof fit, SOLO_TEXT_W);
		DecalFont_DrawLineOT(fit, 0x100, SOLO_HELP_Y + SOLO_ROW_H, FONT_SMALL, JUSTIFY_CENTER | GRAY, ot);
	}
	const char *footer = s_roomDraftOnly && s_soloSel < rooms ? "*: CHOOSE   ^: BACK"
	                   : s_soloSel < stopRow ? "*: STOP   ^: BACK"
	                   : s_soloSel - stopRow < rooms ? "*: PLAY   [: DETAILS   ^: BACK"
	                                                : "*: OPEN   ^: BACK";
	MM_Solo_Footer(NativeMenu_Labels(footer), ot);
}

static void MM_Solo_EditPassword(int y)
{
	if (AP_Solo_SessionActive())
	{
		MM_Solo_Message("Stop the solo session before changing its password.");
		return;
	}
	snprintf(s_soloPassword, sizeof s_soloPassword, "%s", AP_Solo_Password());
	snprintf(s_soloPasswordBackup, sizeof s_soloPasswordBackup, "%s", s_soloPassword);
	NativeText_Begin(s_soloPassword, sizeof s_soloPassword, CONN_ROW_X, y - 2, CONN_ROW_W, CONN_ROW_H, 0);
	s_soloEditing = 2;
}

static int s_soloPreviewState;
static struct APSoloPreview s_soloPreview;

static void MM_Solo_PagePreview(uint32_t *ot, struct GamepadBuffer *pad)
{
	char line[224];
	if (!s_soloPreviewState)
		s_soloPreviewState = AP_Solo_PreviewPoll(&s_soloPreview);
	MM_Solo_Title("Room track preview", ot);
	if (s_soloPreviewState < 1 || !s_soloPreview.count)
	{
		const char *msg = !s_soloPreviewState ? "Checking installed files..." :
		    s_soloPreviewState < 0 ? "Preview unavailable. Open This Seed after connecting." :
		    "No custom tracks listed. This Seed checks the final room.";
		MM_Solo_DrawWrapped(msg, SOLO_ROW_X, SOLO_LIST_Y, SOLO_ROW_W, 5, WHITE, ot);
	}
	else
	{
		s_soloRowsShown = 7;
		MM_Solo_Navigate(pad, s_soloPreview.count);
		snprintf(line, sizeof line, "Files verified: %d/%d", s_soloPreview.verified, s_soloPreview.count);
		DecalFont_DrawLineOT(line, SOLO_ROW_X, SOLO_LIST_Y, FONT_SMALL, WHITE, ot);
		for (int i = s_soloTop; i < s_soloPreview.count && i < s_soloTop + 7; i++)
		{
			const struct APSoloPreviewRow *row = &s_soloPreview.rows[i];
			const char *state = row->mainMissing ? (row->relicMissing ? "Both missing" : "Main missing") :
			                    row->relicMissing ? "Relic missing" : "Verified";
			snprintf(line, sizeof line, "%s  %.127s", state, row->name);
			DecalFont_DrawLineBox(line, SOLO_ROW_X, SOLO_LIST_Y+(1+i-s_soloTop)*SOLO_ROW_H,
			    SOLO_ROW_W, FONT_SMALL, i==s_soloSel ? ORANGE : WHITE,
			    i==s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
		}
		MM_Solo_Highlight(SOLO_LIST_Y+(1+s_soloSel-s_soloTop)*SOLO_ROW_H,ot);
		MM_Solo_ScrollBarAt(SOLO_LIST_Y+SOLO_ROW_H,7,s_soloPreview.count,7,s_soloTop,ot);
	}
	MM_Solo_Help("All room picks. Your seed may use fewer tracks.", WHITE, ot);
	MM_Solo_Footer(NativeMenu_Labels("^: BACK"),ot);
}

static void MM_Solo_PageDetails(uint32_t *ot, struct GamepadBuffer *pad)
{
	char line[160], fit[160];
	if (!s_soloEditing && !s_soloEditJustEnded && (pad->buttonsTapped & BTN_SQUARE))
	{
		s_soloPreviewState = AP_Solo_PreviewStart(s_soloRoom.roomId) ? 0 : -1;
		MM_Solo_Go(SOLO_PREVIEW);
		return;
	}
	if (!s_soloEditing && !s_soloEditJustEnded) MM_Solo_Navigate(pad, 4);
	if (!s_soloEditing && !s_soloEditJustEnded && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		OtherFX_Play(1, 1);
		if (s_soloSel == 0)
			MM_Solo_StartSession(s_soloRoom.roomId);
		else if (s_soloSel == 1)
		{
			if (s_soloRoom.regenerationProblem[0])
				OtherFX_Play(5, 1);
			else if (AP_Solo_RegenerateStart(s_soloRoom.roomId))
				MM_Solo_Busy(SOLO_JOB_REGENERATE);
			else
				MM_Solo_Message("The solo runtime is busy. Please try again.");
		}
		else if (s_soloSel == 2)
			MM_Solo_EditPassword(0x94);
		else if (!s_soloDeleteArmed)
			s_soloDeleteArmed = 1; /* Delete asks twice */
		else
		{
			if (AP_Solo_RoomDelete(s_soloRoom.roomId))
				MM_Solo_Refresh();
			else
				MM_Solo_Message("This room is in use or could not be deleted.");
		}
		return;
	}
	MM_Solo_Title("Solo Seed", ot);
	snprintf(line, sizeof line, "Slot: %s", s_soloRoom.slot);
	MM_Solo_Fit(line, fit, sizeof fit, SOLO_ROW_W);
	DecalFont_DrawLineOT(fit, SOLO_ROW_X, 0x38, FONT_SMALL, WHITE, ot);
	snprintf(line, sizeof line, "Seed: %s", s_soloRoom.seedName);
	MM_Solo_Fit(line, fit, sizeof fit, SOLO_ROW_W);
	DecalFont_DrawLineOT(fit, SOLO_ROW_X, 0x44, FONT_SMALL, WHITE, ot);
	snprintf(line, sizeof line, "From: %s   Made: %s", s_soloRoom.source, s_soloRoom.created);
	MM_Solo_Fit(line, fit, sizeof fit, SOLO_ROW_W);
	DecalFont_DrawLineOT(fit, SOLO_ROW_X, 0x50, FONT_SMALL, WHITE, ot);
	if (s_soloRoom.checksDone >= 0)
		snprintf(line, sizeof line, "Checks: %d of %d", s_soloRoom.checksDone, s_soloRoom.checksTotal);
	else
		snprintf(line, sizeof line, "Checks: unknown of %d", s_soloRoom.checksTotal);
	DecalFont_DrawLineOT(line, SOLO_ROW_X, 0x5C, FONT_SMALL, WHITE, ot);
	snprintf(line, sizeof line, "World version: %s%s", s_soloRoom.worldVersion,
	         s_soloRoom.versionMatches ? "" : " (not this client's)");
	MM_Solo_DrawWrapped(line, SOLO_ROW_X, 0x68, SOLO_ROW_W, 2, s_soloRoom.versionMatches ? WHITE : RED, ot);
	DecalFont_DrawLineOT("Resume", SOLO_ROW_X, 0x7C, FONT_SMALL, ORANGE, ot);
	DecalFont_DrawLineOT("New seed with same settings", SOLO_ROW_X, 0x88, FONT_SMALL,
	                     s_soloRoom.regenerationProblem[0] ? GRAY : ORANGE, ot);
	snprintf(line, sizeof line, "Password: %s", s_soloEditing == 2 ? s_soloPassword :
	         AP_Solo_Password()[0] ? AP_Solo_Password() : "None");
	MM_Solo_Fit(line, fit, sizeof fit, SOLO_ROW_W);
	DecalFont_DrawLineOT(fit, SOLO_ROW_X, 0x94, FONT_SMALL, WHITE, ot);
	DecalFont_DrawLineOT(s_soloDeleteArmed ? NativeMenu_Labels("Press * again to delete") : "Delete", SOLO_ROW_X, 0xA0, FONT_SMALL,
	                     s_soloDeleteArmed ? RED : ORANGE, ot);
	if (!s_soloEditing) MM_Solo_Highlight(0x7C + s_soloSel * SOLO_ROW_H, ot);
	if (s_soloSel == 1)
		MM_Solo_DrawWrapped(s_soloRoom.regenerationProblem[0] ? s_soloRoom.regenerationProblem :
		    "Keeps this room and save. Random settings roll again.", 0x100, 0xAC, SOLO_TEXT_W, 2, JUSTIFY_CENTER | WHITE, ot);
	MM_Solo_Footer(NativeMenu_Labels("*: SELECT  [: CHECK TRACKS  ^: BACK"), ot);
}

static void MM_Solo_PageNew(uint32_t *ot, struct GamepadBuffer *pad)
{
	const int count = AP_Solo_StartCount();
	int i;
	MM_Solo_Navigate(pad, count);
	if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0 && count > 0)
	{
		if (!AP_Solo_StartGet(s_soloSel, &s_soloStart))
			return;
		if (s_soloStart.error[0])
		{
			OtherFX_Play(5, 1);
			MM_Solo_Message(s_soloStart.error);
			return;
		}
		OtherFX_Play(1, 1);
		/* Presets, saved and inbox YAMLs all start with their own values. */
		if (!s_soloStart.isPreset && s_soloStart.name[0])
			snprintf(s_soloName, sizeof s_soloName, "%s", s_soloStart.name);
		else if (s_soloStart.isPreset)
			snprintf(s_soloName, sizeof s_soloName, "%s", g_config.slot[0] ? g_config.slot : "Player");
		snprintf(s_soloNameInitial, sizeof s_soloNameInitial, "%s", s_soloName);
		s_soloCount = 1;
		s_soloFirstSource = s_soloSel;
		s_soloNameError = -1;
		memset(s_soloExtraNames, 0, sizeof s_soloExtraNames);
		for (int i = 0; i < 4; i++) s_soloSources[i] = s_soloSel;
		s_soloHighlight = -1;
		s_soloFromOptions = 0;
		s_soloFromTracks = 0;
		AP_Solo_TracksClear();
		if (AP_Solo_DescribeStart(s_soloStart.path))
			MM_Solo_Busy(SOLO_JOB_DESCRIBE);
		return;
	}
	MM_Solo_Title("New Solo Seed", ot);
	if (count == 0)
		DecalFont_DrawLineOT("No presets found.", 0x100, SOLO_LIST_Y, FONT_SMALL, JUSTIFY_CENTER | RED, ot);
	for (i = s_soloTop; i < count && i < s_soloTop + SOLO_ROWS; i++)
	{
		struct APSoloStartInfo st;
		const int y = SOLO_LIST_Y + (i - s_soloTop) * SOLO_ROW_H;
		AP_Solo_StartGet(i, &st);
		DecalFont_DrawLineBox(st.label, SOLO_ROW_X, y, SOLO_ROW_W, FONT_SMALL,
		    st.error[0] ? GRAY : (st.isPreset ? ORANGE : WHITE),
		    i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
		if (i == s_soloSel)
			MM_Solo_Highlight(y, ot);
	}
	MM_Solo_ScrollBarAt(SOLO_LIST_Y, SOLO_ROWS, count, SOLO_ROWS, s_soloTop, ot);
	struct APSoloStartInfo focused;
	if (AP_Solo_StartGet(s_soloSel, &focused) && focused.summary[0])
		MM_Solo_Help(focused.summary, WHITE, ot);
	MM_Solo_Footer(NativeMenu_Labels("*: CHOOSE   ^: BACK"), ot);
}

#define SOLO_OPTION_CAP 160
#define SOLO_GROUP_CAP 24

/* The option groups in the order the overlay lists them (a group is the label
   its options carry). Returns how many. */
static int MM_Solo_Groups(char labels[][32], int cap)
{
	int n = 0, i, k;
	struct APSoloOptionInfo info;
	for (i = 0; i < AP_Solo_OptionCount() && n < cap; i++)
	{
		if (!AP_Solo_OptionGet(i, &info))
			continue;
		for (k = 0; k < n; k++)
			if (strcmp(labels[k], info.group) == 0)
				break;
		if (k == n)
			snprintf(labels[n++], 32, "%s", info.group);
	}
	return n;
}

/* Visible option rows of `group` (-1: all groups). */
static int MM_Solo_VisibleOptions(int *map, int cap, const char *group)
{
	int n = 0, i;
	struct APSoloOptionInfo info;
	for (i = 0; i < AP_Solo_OptionCount() && n < cap; i++)
		if (AP_Solo_OptionGet(i, &info) && info.visible && (!group || strcmp(info.group, group) == 0))
			map[n++] = i;
	return n;
}

/* Back on the options screen from Tracks, Review or an error: the group list
   with Continue selected. */
static void MM_Solo_ToOptions(void)
{
	char labels[SOLO_GROUP_CAP][32];
	s_soloPage = SOLO_OPTIONS;
	s_soloGroup = -1;
	s_soloList = -1;
	s_soloSel = MM_Solo_Groups(labels, SOLO_GROUP_CAP);
	s_soloTop = 0;
}

/* Lines an option row takes: one when the full name and value fit side by
   side, two when the value goes under the name. */
#define SOLO_OPTION_GAP 0x10
static int MM_Solo_OptionLines(const struct APSoloOptionInfo *info)
{
	return DecalFont_GetLineWidth((char *)info->label, FONT_SMALL) + SOLO_OPTION_GAP +
	               DecalFont_GetLineWidth((char *)info->value, FONT_SMALL) <= SOLO_ROW_W
	           ? 1
	           : 2;
}

static int MM_Solo_OptionRowLines(const int *map, int rows, int i)
{
	struct APSoloOptionInfo info;
	if (i >= rows || !AP_Solo_OptionGet(map[i], &info))
		return 1;
	return MM_Solo_OptionLines(&info);
}

/* Groups changed from the preset: "3 changed", else "9 options"; a group
   with a refused value: "1 to fix". */
static void MM_Solo_GroupCounts(const char *group, int *shown, int *changed, int *blocked)
{
	int i;
	struct APSoloOptionInfo info;
	*shown = 0;
	*changed = 0;
	*blocked = 0;
	for (i = 0; i < AP_Solo_OptionCount(); i++)
		if (AP_Solo_OptionGet(i, &info) && strcmp(info.group, group) == 0)
		{
			if (info.blocked)
				(*blocked)++;
			if (!info.visible)
				continue;
			(*shown)++;
			if (info.changed)
				(*changed)++;
		}
}

/* First level: the groups, then Continue. */
static void MM_Solo_PageOptionGroups(uint32_t *ot, struct GamepadBuffer *pad)
{
	char labels[SOLO_GROUP_CAP][32];
	const int groups = MM_Solo_Groups(labels, SOLO_GROUP_CAP);
	const int count = groups + 1;
	char line[160], fit[160];
	int i;

	MM_Solo_Navigate(pad, count);
	if (s_soloSel < groups && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		OtherFX_Play(1, 1);
		s_soloGroupSel = s_soloSel;
		s_soloGroupTop = s_soloTop;
		s_soloGroup = s_soloSel;
		s_soloSel = 0;
		s_soloTop = 0;
		return;
	}
	if (s_soloSel == groups && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0 && AP_Solo_OptionsBlocked() >= 0)
	{
		/* The world would refuse a value: open its row, its reason in red. */
		OtherFX_Play(5, 1);
		s_soloHighlight = AP_Solo_OptionsBlocked();
		return;
	}
	if (s_soloSel == groups && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		OtherFX_Play(1, 1);
		s_soloFromOptions = 1;
		s_soloFromTracks = 0;
		/* The custom-track step: list the installed tracks first. */
		if (AP_Solo_TracksStart(s_soloStart.path))
			MM_Solo_Busy(SOLO_JOB_TRACKS);
		else
			MM_Solo_Go(SOLO_REVIEW);
		return;
	}

	snprintf(line, sizeof line, "%s Options", s_soloStart.label);
	MM_Solo_FitFont(line, fit, sizeof fit, SOLO_TEXT_W, FONT_BIG);
	DecalFont_DrawLineOT(fit, 0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
	for (i = s_soloTop; i < count && i - s_soloTop < SOLO_ROWS; i++)
	{
		const int y = SOLO_LIST_Y + (i - s_soloTop) * SOLO_ROW_H;
		if (i == groups)
			DecalFont_DrawLineOT("Continue", SOLO_ROW_X, y, FONT_SMALL, ORANGE, ot);
		else
		{
			int shown, changed, blocked;
			MM_Solo_GroupCounts(labels[i], &shown, &changed, &blocked);
			DecalFont_DrawLineBox(labels[i], SOLO_ROW_X, y, SOLO_ROW_W - 0x90, FONT_SMALL,
			    ORANGE, i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
			if (blocked)
				snprintf(line, sizeof line, "%d to fix", blocked);
			else if (changed)
				snprintf(line, sizeof line, "%d changed", changed);
			else
				snprintf(line, sizeof line, "%d option%s", shown, shown == 1 ? "" : "s");
			DecalFont_DrawLineOT(line, SOLO_ROW_R, y, FONT_SMALL,
			                     JUSTIFY_RIGHT | (blocked ? RED : changed ? WHITE : GRAY), ot);
		}
		if (i == s_soloSel)
			MM_Solo_Highlight(y, ot);
	}
	MM_Solo_ScrollBarAt(SOLO_LIST_Y, SOLO_ROWS, count, SOLO_ROWS, s_soloTop, ot);
	if (s_soloSel < groups)
		MM_Solo_Help("Open a group to change its options.", GRAY, ot);
	else if (AP_Solo_OptionsBlocked() >= 0)
		MM_Solo_Help("A group has a value to fix first. Continue opens it.", RED, ot);
	else
		MM_Solo_Help("Continue to the custom tracks and the review.", GRAY, ot);
	MM_Solo_Footer(s_soloSel < groups ? NativeMenu_Labels("*: OPEN  ^: BACK") : NativeMenu_Labels("*: CONTINUE  ^: BACK"), ot);
}

#define SOLO_CHECK_DEFAULT_R (SOLO_ROW_R - 0x30) /* right edge of the "default" mark */

/* Third level: the checklist of the set option s_soloList, or the number
   page of the weights option s_soloList (A3-22). */
static void MM_Solo_PageChecklist(uint32_t *ot, struct GamepadBuffer *pad)
{
	struct APSoloOptionInfo info;
	struct APSoloItemInfo item;
	const int count = AP_Solo_OptionItemCount(s_soloList);
	const int previousRow = s_soloSel;
	const int labelW = SOLO_CHECK_DEFAULT_R - DecalFont_GetLineWidth((char *)"default", FONT_SMALL) - 0x08 - SOLO_ROW_X;
	char line[160];
	int i, on = 0;

	AP_Solo_OptionGet(s_soloList, &info);
	/* Long hint lists page with the shoulders; directions still select one
	   row or toggle it. Clamp at either end, without changing any check. */
	if (count > SOLO_ROWS && (pad->buttonsTapped & (BTN_L1 | BTN_R1)) != 0)
	{
		s_soloSel += (pad->buttonsTapped & BTN_R1) != 0 ? SOLO_ROWS : -SOLO_ROWS;
		if (s_soloSel < 0) s_soloSel = 0;
		if (s_soloSel >= count) s_soloSel = count - 1;
		OtherFX_Play(0, 1);
	}
	MM_Solo_Navigate(pad, count);
	if (count > 0 && info.kind == AP_SOLO_OPT_WEIGHTS)
	{
		/* Reset requires two utility presses on the same unchanged row. */
		if ((pad->buttonsTapped & (BTN_LEFT | BTN_RIGHT)) != 0)
		{
			AP_Solo_OptionItemStep(s_soloList, s_soloSel, (pad->buttonsTapped & BTN_RIGHT) != 0 ? 1 : -1);
			OtherFX_Play(0, 1);
		}
		if (NativeMenu_ResetPress(&s_soloResetRow, s_soloSel,
		        (pad->buttonsTapped & BTN_SQUARE) != 0,
		        previousRow != s_soloSel || (pad->buttonsTapped & ~BTN_SQUARE) != 0))
		{
			AP_Solo_OptionItemReset(s_soloList, s_soloSel);
			OtherFX_Play(0, 1);
		}
	}
	else if (count > 0 && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE | BTN_LEFT | BTN_RIGHT)) != 0)
	{
		AP_Solo_OptionItemToggle(s_soloList, s_soloSel);
		OtherFX_Play(0, 1);
	}
	if ((pad->buttonsTapped & (info.kind == AP_SOLO_OPT_WEIGHTS ? BTN_SELECT : BTN_SQUARE)) != 0)
	{
		s_soloResetRow = -1;
		s_soloHelpRow = s_soloList;
		s_soloHelpTop = 0;
		OtherFX_Play(1, 1);
		s_soloPage = SOLO_HELP;
		return;
	}
	AP_Solo_OptionGet(s_soloList, &info); /* refresh after an edit: guard notes are current */
	MM_Solo_Title(info.label, ot);
	on = AP_Solo_OptionItemOnCount(s_soloList);
	for (i = s_soloTop; i < count && i < s_soloTop + SOLO_ROWS; i++)
	{
		const int y = SOLO_LIST_Y + (i - s_soloTop) * SOLO_ROW_H;
		AP_Solo_OptionItemGet(s_soloList, i, &item);
		DecalFont_DrawLineBox(item.label, SOLO_ROW_X, y, labelW, FONT_SMALL,
		    ORANGE, i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
		if (info.kind == AP_SOLO_OPT_WEIGHTS)
		{
			/* The grey number is the option's default weight. */
			snprintf(line, sizeof line, "%d", item.defaultWeight);
			DecalFont_DrawLineOT(line, SOLO_CHECK_DEFAULT_R, y, FONT_SMALL, JUSTIFY_RIGHT | GRAY, ot);
			snprintf(line, sizeof line, "%d", item.weight);
			DecalFont_DrawLineOT(line, SOLO_ROW_R, y, FONT_SMALL,
			                     JUSTIFY_RIGHT | (item.weight != item.defaultWeight ? ORANGE : item.weight ? WHITE : GRAY), ot);
		}
		else
		{
			if (item.isDefault)
				DecalFont_DrawLineOT((char *)"default", SOLO_CHECK_DEFAULT_R, y, FONT_SMALL, JUSTIFY_RIGHT | GRAY, ot);
			DecalFont_DrawLineOT((char *)(item.on ? "On" : "Off"), SOLO_ROW_R, y, FONT_SMALL,
			                     JUSTIFY_RIGHT | (item.on ? WHITE : GRAY), ot);
		}
		if (i == s_soloSel)
			MM_Solo_Highlight(y, ot);
	}
	MM_Solo_ScrollBarAt(SOLO_LIST_Y, SOLO_ROWS, count, SOLO_ROWS, s_soloTop, ot);
	if (info.note[0])
		MM_Solo_Help(info.note, RED, ot);
	else if (info.kind == AP_SOLO_OPT_WEIGHTS)
	{
		snprintf(line, sizeof line, "%d of %d above 0. SELECT: help.", on, count);
		MM_Solo_Help(line, GRAY, ot);
	}
	else
	{
		snprintf(line, sizeof line, count > SOLO_ROWS ? "%d of %d on. L1/R1: page. Row %d/%d."
		                                            : "%d of %d on.", on, count, s_soloSel + 1, count);
		MM_Solo_Help(line, GRAY, ot);
	}
	MM_Solo_Footer(s_soloResetRow >= 0 ? NativeMenu_Labels("[: AGAIN TO RESET  ^: BACK") : info.kind == AP_SOLO_OPT_WEIGHTS ? NativeMenu_Labels("LEFT/RIGHT  [: RESET  ^: BACK")
	                                                : NativeMenu_Labels("*: ON/OFF  [: HELP  ^: BACK"),
	               ot);
}

/* Second level: the options of one group. */
static void MM_Solo_PageOptions(uint32_t *ot, struct GamepadBuffer *pad)
{
	char labels[SOLO_GROUP_CAP][32];
	int map[SOLO_OPTION_CAP];
	int rows, count;
	struct APSoloOptionInfo info;
	char fit[160];
	int i;

	if (s_soloHighlight >= 0 && AP_Solo_OptionGet(s_soloHighlight, &info))
	{
		/* An option error: open the group of the refused option. */
		const int groups = MM_Solo_Groups(labels, SOLO_GROUP_CAP);
		s_soloList = -1;
		for (i = 0; i < groups; i++)
			if (strcmp(labels[i], info.group) == 0)
			{
				s_soloGroup = i;
				s_soloGroupSel = i;
				s_soloGroupTop = i >= SOLO_ROWS ? i - SOLO_ROWS + 1 : 0;
			}
	}
	else if (s_soloHighlight >= 0)
		s_soloHighlight = -1;
	if (s_soloGroup < 0)
	{
		MM_Solo_PageOptionGroups(ot, pad);
		return;
	}
	if (s_soloGroup >= MM_Solo_Groups(labels, SOLO_GROUP_CAP))
	{
		s_soloGroup = -1;
		s_soloList = -1;
		return;
	}
	if (s_soloList >= 0)
	{
		MM_Solo_PageChecklist(ot, pad);
		return;
	}
	rows = MM_Solo_VisibleOptions(map, SOLO_OPTION_CAP, labels[s_soloGroup]);
	count = rows;
	if (s_soloHighlight >= 0)
	{
		s_soloSel = 0;
		for (i = 0; i < rows; i++)
			if (map[i] == s_soloHighlight)
				s_soloSel = i;
		s_soloTop = 0;
		s_soloHighlight = -1;
	}
	if (count == 0)
	{
		/* Every row of the group is hidden by another option. */
		MM_Solo_FitFont(labels[s_soloGroup], fit, sizeof fit, SOLO_TEXT_W, FONT_BIG);
		DecalFont_DrawLineOT(fit, 0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
		MM_Solo_Help("Nothing to set here with the current choices.", GRAY, ot);
		MM_Solo_Footer(NativeMenu_Labels("^: BACK"), ot);
		return;
	}
	MM_Solo_Navigate(pad, count);
	AP_Solo_OptionGet(map[s_soloSel], &info);
	if (info.kind != AP_SOLO_OPT_RANGE && info.kind != AP_SOLO_OPT_TOGGLE && info.kind != AP_SOLO_OPT_CHOICE &&
	    !info.forced && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE | BTN_LEFT | BTN_RIGHT)) != 0)
	{
		/* A set opens its checklist, a weights option its number page (A3-22);
		   Triangle comes back to this row. */
		OtherFX_Play(1, 1);
		s_soloList = map[s_soloSel];
		s_soloListSel = s_soloSel;
		s_soloListTop = s_soloTop;
		s_soloSel = 0;
		s_soloTop = 0;
		return;
	}
	if ((pad->buttonsTapped & (BTN_LEFT | BTN_RIGHT)) != 0)
	{
		if (info.forced)
			OtherFX_Play(5, 1);
		else
		{
			AP_Solo_OptionStep(map[s_soloSel], (pad->buttonsTapped & BTN_RIGHT) ? 1 : -1);
			OtherFX_Play(0, 1);
		}
		/* A changed value can show or hide other rows of this group. */
		rows = MM_Solo_VisibleOptions(map, SOLO_OPTION_CAP, labels[s_soloGroup]);
		count = rows;
		if (s_soloSel >= count)
			s_soloSel = count > 0 ? count - 1 : 0;
	}
	{
		/* A changed value can grow its row: measure after stepping so the
		   selection stays visible in the very same frame. */
		int lines;
		do
		{
			lines = 0;
			for (i = s_soloTop; i <= s_soloSel && i < count; i++)
				lines += MM_Solo_OptionRowLines(map, rows, i);
			if (lines > SOLO_ROWS && s_soloTop < s_soloSel)
				s_soloTop++;
		} while (lines > SOLO_ROWS && s_soloTop < s_soloSel);
	}
	if ((pad->buttonsTapped & BTN_SQUARE) != 0)
	{
		s_soloHelpRow = map[s_soloSel];
		s_soloHelpTop = 0;
		OtherFX_Play(1, 1);
		s_soloPage = SOLO_HELP;
		return;
	}

	MM_Solo_FitFont(labels[s_soloGroup], fit, sizeof fit, SOLO_TEXT_W, FONT_BIG);
	DecalFont_DrawLineOT(fit, 0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
	{
		int used = 0; /* list lines drawn */
		int rowsDrawn = 0;
		for (i = s_soloTop; i < count; i++)
		{
			const int y = SOLO_LIST_Y + used * SOLO_ROW_H;
			const int lines = MM_Solo_OptionRowLines(map, rows, i);
			if (used + lines > SOLO_ROWS)
				break;
			AP_Solo_OptionGet(map[i], &info);
			/* Names fit the row or take a second line for the value; the fit
			   only guards a name longer than the row. */
			DecalFont_DrawLineBox(info.label, SOLO_ROW_X, y, SOLO_ROW_W, FONT_SMALL,
			    info.forced ? GRAY : ORANGE, i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
			DecalFont_DrawLineBox(info.value, SOLO_ROW_R, y + (lines - 1) * SOLO_ROW_H,
			    SOLO_ROW_W - SOLO_OPTION_GAP, FONT_SMALL,
			    JUSTIFY_RIGHT | (info.forced ? GRAY : (info.note[0] ? RED : WHITE)),
			    i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO_VALUE, ot);
			if (i == s_soloSel)
				MM_Solo_HighlightLines(y, lines, ot);
			used += lines;
			rowsDrawn++;
		}
		MM_Solo_ScrollBarAt(SOLO_LIST_Y, SOLO_ROWS, count, rowsDrawn, s_soloTop, ot);
	}
	if (AP_Solo_OptionGet(map[s_soloSel], &info))
		/* A forced reason or warning needs both lines; otherwise the hint. */
		MM_Solo_Help(info.note[0] ? info.note : NativeMenu_Labels("[: what this option does."), info.note[0] ? RED : GRAY, ot);
	MM_Solo_Footer(info.kind == AP_SOLO_OPT_SET     ? NativeMenu_Labels("*: LIST  [: HELP  ^: BACK")
	               : info.kind == AP_SOLO_OPT_WEIGHTS ? NativeMenu_Labels("*: OPEN  [: HELP  ^: BACK")
	                                                  : NativeMenu_Labels("LEFT/RIGHT  [: HELP  ^: BACK"),
	               ot);
}

#define SOLO_TRACK_PICK_X 0x150 /* the pick column: "-", "In pool", "Own pad" or laps */

static void MM_Solo_PageTracks(uint32_t *ot, struct GamepadBuffer *pad)
{
	static const char *const picks[] = {"-", "In pool", "Own pad"};
	const int rows = AP_Solo_TrackCount();
	const int count = rows + 2;
	struct APSoloTrackInfo info;
	char line[200], fit[200];
	int i;

	/* Eight rows: three help lines sit under them. */
	s_soloRowsShown = SOLO_ROWS - 1;
	MM_Solo_Navigate(pad, count);
	if ((pad->buttonsTapped & (BTN_UP | BTN_DOWN)) != 0)
		s_soloLapsFailed = 0;
	if (s_soloSel < rows && AP_Solo_TrackGet(s_soloSel, &info) && info.needsLaps)
	{
		/* An imported track without laps: Left / Right pick them, Cross keeps
		   them with its Play Solo entry and lists the tracks again. */
		if ((pad->buttonsTapped & (BTN_LEFT | BTN_RIGHT)) != 0)
		{
			AP_Solo_TrackStepLaps(s_soloSel, (pad->buttonsTapped & BTN_LEFT) != 0 ? -1 : 1);
			OtherFX_Play(0, 1);
		}
		else if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
		{
			if (AP_Solo_TrackKeepLaps(s_soloSel) && AP_Solo_TracksStart(s_soloStart.path))
			{
				OtherFX_Play(1, 1);
				s_soloLapsFailed = 0;
				MM_Solo_Busy(SOLO_JOB_TRACKS);
				return;
			}
			OtherFX_Play(5, 1);
			s_soloLapsFailed = 1;
		}
	}
	else if (s_soloSel < rows && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE | BTN_LEFT | BTN_RIGHT)) != 0)
	{
		/* Left steps back through the cycle: two steps forward of three. */
		AP_Solo_TrackCycle(s_soloSel);
		if ((pad->buttonsTapped & BTN_LEFT) != 0)
			AP_Solo_TrackCycle(s_soloSel);
		OtherFX_Play(0, 1);
	}
	else if (s_soloSel == rows && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		MM_Solo_SaveRoomYaml(0);
		if (s_soloPage != SOLO_TRACKS)
			return;
	}
	else if (s_soloSel == rows + 1 && (pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		OtherFX_Play(1, 1);
		s_soloFromTracks = 1;
		MM_Solo_Go(SOLO_REVIEW);
		return;
	}

	MM_Solo_Title("Custom Tracks", ot);
	for (i = s_soloTop; i < count && i < s_soloTop + s_soloRowsShown; i++)
	{
		const int y = SOLO_LIST_Y + (i - s_soloTop) * SOLO_ROW_H;
		if (i == rows)
			DecalFont_DrawLineOT("Save YAML for a room", SOLO_ROW_X, y, FONT_SMALL, ORANGE, ot);
		else if (i == rows + 1)
			DecalFont_DrawLineOT("Continue", SOLO_ROW_X, y, FONT_SMALL, ORANGE, ot);
		else
		{
			AP_Solo_TrackGet(i, &info);
			snprintf(line, sizeof line, "%s %s", info.title, info.revision);
			DecalFont_DrawLineBox(line, SOLO_ROW_X, y, SOLO_TRACK_PICK_X - SOLO_ROW_X - 0x08,
			    FONT_SMALL, ORANGE, i == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
			if (info.needsLaps)
			{
				snprintf(line, sizeof line, "< %d lap%s >", info.laps, info.laps == 1 ? "" : "s");
				DecalFont_DrawLineOT(line, SOLO_TRACK_PICK_X, y, FONT_SMALL, RED, ot);
			}
			else if (!info.modes[0])
				DecalFont_DrawLineOT(info.timeTrial ? "TT ONLY" : "No pad races", 0x158, y, FONT_SMALL, GRAY, ot);
			else
				DecalFont_DrawLineOT((char *)picks[info.pick >= 0 && info.pick <= 2 ? info.pick : 0],
				                     SOLO_TRACK_PICK_X, y, FONT_SMALL, info.pick ? WHITE : GRAY, ot);
		}
		if (i == s_soloSel)
			MM_Solo_Highlight(y, ot);
	}
	MM_Solo_ScrollBarAt(SOLO_LIST_Y, s_soloRowsShown, count, s_soloRowsShown, s_soloTop, ot);
	/* Three help lines under the eight rows: what the selected track is, then
	   what the picks mean (that line used to sit on the title rule). */
	{
		const int helpY = SOLO_HELP_Y - SOLO_ROW_H;
		int legendLines = 2;
		const char *legend = "In pool: the seed may use it. Own pad: it gets a pad.";
		if (s_soloSel < rows && AP_Solo_TrackGet(s_soloSel, &info) && info.needsLaps)
		{
			if (s_soloLapsFailed)
				snprintf(line, sizeof line, "Could not keep the laps. See the client log.");
			else
				snprintf(line, sizeof line, "%s", NativeMenu_Labels("Pick its laps, then press * to use it."));
			MM_Solo_DrawWrapped(line, 0x100, helpY, SOLO_TEXT_W, 2, JUSTIFY_CENTER | (s_soloLapsFailed ? RED : GRAY),
			                    ot);
			legendLines = 0;
		}
		else if (s_soloSel < rows && AP_Solo_TrackGet(s_soloSel, &info))
		{
			if (!info.modes[0] && info.timeTrial && info.pick)
				snprintf(line, sizeof line, "%s", NativeMenu_Labels("Time Trial only; press * to remove it from the YAML."));
			else if (!info.modes[0] && info.timeTrial)
				snprintf(line, sizeof line, "Time Trial only. No Adventure pad races.");
			else if (!info.modes[0])
				snprintf(line, sizeof line, "No supported races for Adventure pads.");
			else
				snprintf(line, sizeof line, "Modes: %s%s", info.modes, info.timeTrial ? ", Time Trial" : "");
			MM_Solo_Fit(line, fit, sizeof fit, SOLO_TEXT_W);
			DecalFont_DrawLineOT(fit, 0x100, helpY, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
		}
		else if (s_soloSel == rows)
			MM_Solo_DrawWrapped("Save your selected tracks in a player YAML for a room.", 0x100, helpY,
			                    SOLO_TEXT_W, 1, JUSTIFY_CENTER | WHITE, ot);
		else if (!s_soloStart.isPreset)
			MM_Solo_DrawWrapped("The YAML's own settings stay; the tracks are added.", 0x100, helpY, SOLO_TEXT_W, 1,
			                    JUSTIFY_CENTER | WHITE, ot);
#ifdef CTR_CUSTOM_PACKAGES
		if (s_soloSel < rows && AP_Solo_TrackGet(s_soloSel, &info))
		{
			char credit[CTR_TRACK_CREDIT_MAX] = CTR_CORTEX_CREDIT;
			if (strcmp(info.id, "cortex-vortex"))
			{
				CustomTrackCredit_EnsureRegistry(NativeAssets_GetAssetDir());
				CustomTrackCredit_Format(credit, sizeof credit, info.creditLev, info.creditVrm,
				                         0, info.author, info.creditSource);
			}
			UI_DrawTrackCredit(credit, 0x100, SOLO_HELP_Y + SOLO_ROW_H, SOLO_TEXT_W, TEXT_MARQUEE);
			if (legendLines)
			{
				legend = "In pool: random. Own pad: fixed.";
				legendLines = 1;
			}
		}
#endif
		if (legendLines && s_soloSel < rows && info.modeReason[0])
			MM_Solo_DrawWrapped(info.modeReason, 0x100, SOLO_HELP_Y, SOLO_TEXT_W,
			                    1, JUSTIFY_CENTER | GRAY, ot);
		else if (legendLines)
			MM_Solo_DrawWrapped(legend, 0x100, SOLO_HELP_Y,
			                    SOLO_TEXT_W, legendLines, JUSTIFY_CENTER | GRAY, ot);
	}
	if (s_soloSel < rows && AP_Solo_TrackGet(s_soloSel, &info) && info.needsLaps)
		MM_Solo_Footer(NativeMenu_Labels("LEFT/RIGHT: LAPS  *: KEEP  ^: BACK"), ot);
	else
		MM_Solo_Footer(NativeMenu_Labels("*: CHANGE   ^: BACK"), ot);
}

#define SOLO_HELP_LINES 11

static void MM_Solo_PageHelp(uint32_t *ot, struct GamepadBuffer *pad)
{
	struct APSoloOptionInfo info;
	struct APSoloItemInfo item;
	char checklistHelp[2048];
	const char *text = AP_Solo_OptionHelp(s_soloHelpRow);
	if (s_soloList == s_soloHelpRow && AP_Solo_OptionItemGet(s_soloList, s_soloSel, &item))
	{
		snprintf(checklistHelp, sizeof checklistHelp, "%s\n\n%s", item.label, text);
		text = checklistHelp;
	}
	/* Long help scrolls: Up / Down move by a line. */
	const int total = MM_Solo_WrapLines(text, 0x30, SOLO_LIST_Y, 0x1A0, 0, 0, 0, WHITE, NULL);
	const int last = total > SOLO_HELP_LINES ? total - SOLO_HELP_LINES : 0;
	if ((pad->buttonsTapped & BTN_DOWN) != 0 && s_soloHelpTop < last)
		s_soloHelpTop++;
	if ((pad->buttonsTapped & BTN_UP) != 0 && s_soloHelpTop > 0)
		s_soloHelpTop--;
	if (s_soloHelpTop > last)
		s_soloHelpTop = last;
	AP_Solo_OptionGet(s_soloHelpRow, &info);
	MM_Solo_Title(info.label, ot);
	MM_Solo_WrapLines(text, 0x30, SOLO_LIST_Y, 0x1A0, SOLO_HELP_LINES, s_soloHelpTop, 0, WHITE, ot);
	MM_Solo_ScrollBarAt(SOLO_LIST_Y, SOLO_HELP_LINES, total, SOLO_HELP_LINES, s_soloHelpTop, ot);
	MM_Solo_Footer(last ? NativeMenu_Labels("UP/DOWN: SCROLL  ^: BACK") : NativeMenu_Labels("^: BACK"), ot);
}

/* The slot name text entry, with pad commit / cancel like the Connection page. */
static void MM_Solo_UpdateNameEdit(void)
{
	const int padNow = Platform_InputRawGamepadButtons();
	const int padTapped = padNow & ~s_soloPadPrev;
	s_soloPadPrev = padNow;
	if (!s_soloEditing)
		return;
	if (NativeText_Result() == 0)
	{
		if ((padTapped & CONN_PAD_CANCEL) != 0)
			NativeText_Resolve(2);
		else if ((padTapped & CONN_PAD_COMMIT) != 0)
			NativeText_Resolve(1);
	}
	if (NativeText_Result() != 0)
	{
		if (s_soloEditing == 2)
		{
			if (NativeText_Result() == 2)
				snprintf(s_soloPassword, sizeof s_soloPassword, "%s", s_soloPasswordBackup);
			else
				AP_Solo_SetPassword(s_soloPassword); /* Empty deliberately removes it. */
		}
		else if (s_soloEditing == 3)
		{
			char *name = s_soloEditingPlayer ? s_soloExtraNames[s_soloEditingPlayer - 1] : s_soloName;
			if (NativeText_Result() == 2) snprintf(name, 64, "%.63s", s_soloNameBackup);
		}
		else if (NativeText_Result() == 2 || s_soloName[0] == '\0')
			snprintf(s_soloName, sizeof s_soloName, "%s", s_soloNameBackup);
		NativeText_End();
		s_soloEditing = 0;
	}
}

#define SOLO_REVIEW_NAME_Y 0x6C /* under the start and options lines, two each */

static void MM_Solo_ChangeCount(int direction)
{
	const int count = s_soloCount + direction;
	if (count < 1 || count > AP_SOLO_MAX_PLAYERS) return;
	if (count > s_soloCount && !s_soloExtraNames[count - 2][0])
		s_soloSources[count - 1] = s_soloSources[0];
	if (count == 1) s_soloSources[0] = s_soloFirstSource;
	s_soloCount = count;
}

static void MM_Solo_PagePlayers(uint32_t *ot, struct GamepadBuffer *pad)
{
	char line[320];
	const int accept = pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE);
	const int dir = !!(pad->buttonsTapped & BTN_RIGHT) - !!(pad->buttonsTapped & BTN_LEFT);
	if (!s_soloEditing && !s_soloEditJustEnded)
	{
		MM_Solo_Navigate(pad, s_soloCount + 2);
		if (s_soloSel == 0 && dir)
		{
			MM_Solo_ChangeCount(dir);
		}
		else if (s_soloSel > 0 && s_soloSel <= s_soloCount)
		{
			int player = s_soloSel - 1;
			char *name = player ? s_soloExtraNames[player - 1] : s_soloName;
			if (dir && s_soloCount > 1)
			{
				struct APSoloStartInfo source;
				const int count = AP_Solo_StartCount();
				for (int step = 1; step <= count; step++)
				{
					int index = (s_soloSources[player] + dir * step + count) % count;
					if (AP_Solo_StartGet(index, &source) && !source.error[0])
					{
						s_soloSources[player] = index;
						break;
					}
				}
			}
			if (accept)
			{
				s_soloNameError = -1;
				snprintf(s_soloNameBackup, sizeof s_soloNameBackup, "%s", name);
				s_soloEditingPlayer = player;
				NativeText_Begin(name, 64, CONN_ROW_X, SOLO_LIST_Y + s_soloSel * SOLO_ROW_H - 2, CONN_ROW_W, CONN_ROW_H, 0);
				s_soloEditing = 3;
			}
		}
		else if (accept && s_soloSel == s_soloCount + 1)
		{
			MM_Solo_Go(SOLO_REVIEW);
			return;
		}
	}
	MM_Solo_Title("Local players", ot);
	snprintf(line, sizeof line, "Players  < %d >", s_soloCount);
	DecalFont_DrawLineOT(line, SOLO_ROW_X, SOLO_LIST_Y, FONT_SMALL, ORANGE, ot);
	for (int i = 0; i < s_soloCount; i++)
	{
		struct APSoloStartInfo source;
		const char *name = i ? s_soloExtraNames[i-1] : s_soloName;
		if (!AP_Solo_StartGet(s_soloSources[i], &source)) continue;
		snprintf(line, sizeof line, "%d. %s%s  /  %s", i + 1, *name ? name : "Enter name",
		         s_soloEditing == 3 && s_soloEditingPlayer == i ? "_" : "", source.label);
		DecalFont_DrawLineBox(line, SOLO_ROW_X, SOLO_LIST_Y + (i+1)*SOLO_ROW_H, SOLO_ROW_W,
			FONT_SMALL, WHITE, i+1 == s_soloSel ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_SOLO, ot);
	}
	DecalFont_DrawLineOT("Return to review", SOLO_ROW_X, SOLO_LIST_Y+(s_soloCount+1)*SOLO_ROW_H, FONT_SMALL, ORANGE, ot);
	MM_Solo_Highlight(SOLO_LIST_Y + s_soloSel * SOLO_ROW_H, ot);
	if (s_soloNameError == s_soloSel - 1 && s_soloSel > 0)
		MM_Solo_Help("Enter a distinct name for this player.", RED, ot);
	else if (s_soloCount > 1 && s_soloSel > 0 && s_soloSel <= s_soloCount)
		MM_Solo_Help("Left / Right changes this player's YAML.", GRAY, ot);
	MM_Solo_Footer(s_soloEditing ? NativeMenu_Labels("*: SAVE   ^: CANCEL") :
	              NativeMenu_Labels("*: SELECT   ^: BACK"), ot);
}

static int MM_Solo_StartSetup(int job)
{
	const int saveYaml = job == SOLO_JOB_SAVE_ROOM_YAML;
	if (s_soloCount == 1)
	{
		const char *name = !s_soloStart.isPreset && !strcmp(s_soloName, s_soloNameInitial) ? "" : s_soloName;
		const char *preset = s_soloStart.isPreset ? s_soloStart.presetId : "";
		const char *path = s_soloStart.path;
		if (job == SOLO_JOB_PAD_PREVIEW)
			return AP_Solo_PadPreviewStart(&path, &name, 1, preset, s_soloFromOptions);
		return saveYaml ? AP_Solo_SaveRoomYamlStart(s_soloStart.path, name, preset, s_soloFromOptions)
		                : AP_Solo_GenerateStart(s_soloStart.path, name, preset, s_soloFromOptions);
	}
	struct APSoloStartInfo sources[4];
	const char *yamls[4], *names[4];
	for (int i = 0; i < s_soloCount; i++)
	{
		names[i] = i ? s_soloExtraNames[i-1] : s_soloName;
		if (!AP_Solo_StartGet(s_soloSources[i], &sources[i]) || sources[i].error[0]) return 0;
		yamls[i] = sources[i].path;
		int duplicate = 0;
		for (int j = 0; j < i; j++) duplicate |= !strcmp(names[i], names[j]);
		if (!names[i][0] || duplicate)
		{
			MM_Solo_Go(SOLO_PLAYERS);
			s_soloNameError = i;
			s_soloSel = i + 1;
			return 0;
		}
	}
	if (job == SOLO_JOB_PAD_PREVIEW)
		return AP_Solo_PadPreviewStart(yamls, names, s_soloCount, "", s_soloFromOptions);
	return AP_Solo_PlayersStart(saveYaml, yamls, names, s_soloCount, s_soloFromOptions);
}

static void MM_Solo_PagePadPreview(uint32_t *ot, struct GamepadBuffer *pad)
{
	char title[64];
	if (pad->buttonsTapped & (BTN_LEFT | BTN_RIGHT))
		s_soloSel = (s_soloSel + (pad->buttonsTapped & BTN_LEFT ? s_soloCount - 1 : 1)) % s_soloCount;
	snprintf(title, sizeof title, "Pad preview   Player %d of %d", s_soloSel + 1, s_soloCount);
	MM_Solo_Title(title, ot);
	MM_Solo_DrawWrapped(s_soloPadPreview[s_soloSel], SOLO_ROW_X, SOLO_LIST_Y, SOLO_ROW_W, SOLO_ROWS, WHITE, ot);
	MM_Solo_Help("Capacity only. Generation checks race modes and draws tracks.", GRAY, ot);
	MM_Solo_Footer(NativeMenu_Labels(s_soloCount > 1 ? "LEFT/RIGHT: PLAYER   ^: BACK" : "^: BACK"), ot);
}

static void MM_Solo_PageReview(uint32_t *ot, struct GamepadBuffer *pad)
{
	char line[160], fit[160];
	if (!s_soloEditing && !s_soloEditJustEnded)
	{
		MM_Solo_Navigate(pad, 5);
		if (pad->buttonsTapped & BTN_SQUARE)
		{
			if (MM_Solo_StartSetup(SOLO_JOB_PAD_PREVIEW))
				MM_Solo_Busy(SOLO_JOB_PAD_PREVIEW);
			else if (s_soloPage == SOLO_REVIEW)
			{
				snprintf(s_soloMsg, sizeof s_soloMsg, "Could not start the pad preview. Check the Solo runtime and try again.");
				MM_Solo_Go(SOLO_GENERATION_ERROR);
			}
			return;
		}
		if (s_soloSel == 3 && (pad->buttonsTapped & (BTN_LEFT | BTN_RIGHT)))
		{
			MM_Solo_ChangeCount((pad->buttonsTapped & BTN_RIGHT) ? 1 : -1);
		}
		if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
		{
			if (s_soloSel == 4)
			{
				MM_Solo_SaveRoomYaml(1);
				return;
			}
			OtherFX_Play(1, 1);
			if (s_soloSel == 0)
			{
				snprintf(s_soloNameBackup, sizeof s_soloNameBackup, "%s", s_soloName);
				NativeText_Begin(s_soloName, sizeof s_soloName, CONN_ROW_X, SOLO_REVIEW_NAME_Y - 2, CONN_ROW_W, CONN_ROW_H, 0);
				s_soloEditing = 1;
			}
			else if (s_soloSel == 1)
				MM_Solo_EditPassword(SOLO_REVIEW_NAME_Y + SOLO_ROW_H);
			else if (s_soloSel == 3) MM_Solo_Go(SOLO_PLAYERS);
			else if (MM_Solo_StartSetup(SOLO_JOB_GENERATE))
				MM_Solo_Busy(SOLO_JOB_GENERATE);
			return;
		}
	}
	MM_Solo_Title("Review", ot);
	if (s_soloCount > 1) snprintf(line, sizeof line, "%d local players", s_soloCount);
	else snprintf(line, sizeof line, "Start: %s", s_soloStart.label);
	MM_Solo_DrawWrapped(line, SOLO_ROW_X, 0x38, SOLO_ROW_W, 2, WHITE, ot);
	if (s_soloCount > 1)
		snprintf(line, sizeof line, "Each player's YAML with shared option edits and track picks.");
	else if (AP_Solo_TracksPicked() > 0)
		snprintf(line, sizeof line, "Options: %s, plus %d custom track%s",
		         s_soloFromOptions ? "as set" : "as in the YAML", AP_Solo_TracksPicked(),
		         AP_Solo_TracksPicked() == 1 ? "" : "s");
	else
		snprintf(line, sizeof line, "%s",
		         s_soloFromOptions ? "Options: as set on the previous page" : "Options: as in the YAML");
	MM_Solo_DrawWrapped(line, SOLO_ROW_X, 0x50, SOLO_ROW_W, 2, WHITE, ot);
	DecalFont_DrawLineOT(s_soloCount > 1 ? "Player 1:" : "Slot name:", SOLO_ROW_X, SOLO_REVIEW_NAME_Y, FONT_SMALL, ORANGE, ot);
	MM_Solo_Fit(s_soloName, line, sizeof line,
	            SOLO_ROW_R - 0xC0 - (s_soloEditing == 1 ? DecalFont_GetLineWidth("_", FONT_SMALL) : 0));
	snprintf(fit, sizeof fit, "%s%s", line, s_soloEditing == 1 ? "_" : "");
	DecalFont_DrawLineOT(fit, 0xC0, SOLO_REVIEW_NAME_Y, FONT_SMALL, WHITE, ot);
	snprintf(line, sizeof line, "Password: %s", s_soloEditing == 2 ? s_soloPassword :
	         AP_Solo_Password()[0] ? AP_Solo_Password() : "None");
	MM_Solo_Fit(line, fit, sizeof fit, SOLO_ROW_W);
	DecalFont_DrawLineOT(fit, SOLO_ROW_X, SOLO_REVIEW_NAME_Y + SOLO_ROW_H, FONT_SMALL, WHITE, ot);
	DecalFont_DrawLineOT("Generate", SOLO_ROW_X, SOLO_REVIEW_NAME_Y + 2 * SOLO_ROW_H, FONT_SMALL, ORANGE, ot);
	snprintf(line, sizeof line, "Players  < %d >", s_soloCount);
	DecalFont_DrawLineOT(line, SOLO_ROW_X, SOLO_REVIEW_NAME_Y + 3 * SOLO_ROW_H, FONT_SMALL, ORANGE, ot);
	DecalFont_DrawLineOT("Save YAML for a room", SOLO_ROW_X, SOLO_REVIEW_NAME_Y + 4 * SOLO_ROW_H, FONT_SMALL, ORANGE, ot);
	if (!s_soloEditing)
		MM_Solo_Highlight(SOLO_REVIEW_NAME_Y + s_soloSel * SOLO_ROW_H, ot);
	if (s_soloCount == 1 && !s_soloStart.isPreset)
		MM_Solo_Help("The YAML's own name is used unless you change it here.", GRAY, ot);
	MM_Solo_Footer(s_soloEditing ? NativeMenu_Labels("*: SAVE   ^: CANCEL") : NativeMenu_Labels("*: SELECT  [: PREVIEW PADS  ^: BACK"), ot);
}

static void MM_Solo_PageBusy(uint32_t *ot, struct GamepadBuffer *pad)
{
	const int state = AP_Solo_JobState();
	static const char *const titles[] = {"Loading", "Loading Options", "Generating", "Importing Room",
	                                     "Importing YAML", "Finding Custom Tracks", "Saving YAML", "Checking pads", "Generating new seed"};
	const int canCancel = s_soloBusyJob == SOLO_JOB_GENERATE || s_soloBusyJob == SOLO_JOB_PAD_PREVIEW ||
	                      s_soloBusyJob == SOLO_JOB_REGENERATE;
	if (state == AP_SOLO_JOB_RUNNING)
	{
		if (canCancel && (pad->buttonsTapped & (BTN_TRIANGLE | BTN_START)) != 0)
		{
			OtherFX_Play(2, 1);
			AP_Solo_JobCancel();
			MM_Solo_Go(s_soloBusyJob == SOLO_JOB_REGENERATE ? SOLO_DETAILS : SOLO_REVIEW);
			return;
		}
		MM_Solo_Title(titles[s_soloBusyJob], ot);
		MM_Solo_DrawWrapped(AP_Solo_JobPhase(), 0x100, 0x60, SOLO_TEXT_W, 2, JUSTIFY_CENTER | WHITE, ot);
		if (canCancel)
			MM_Solo_Footer(NativeMenu_Labels("^: CANCEL"), ot);
		return;
	}
	if (state == AP_SOLO_JOB_FAILED)
	{
		if (s_soloBusyJob == SOLO_JOB_LIST) s_soloOpenAfterList[0] = 0;
		const char *option = AP_Solo_JobErrorOption();
		snprintf(s_soloMsg, sizeof s_soloMsg, "%s", AP_Solo_JobErrorText());
		AP_Solo_JobClear();
		if (s_soloBusyJob == SOLO_JOB_REGENERATE)
		{
			MM_Solo_Go(SOLO_MESSAGE);
			s_soloYamlReturnPage = SOLO_DETAILS;
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_PAD_PREVIEW)
		{
			MM_Solo_Go(SOLO_GENERATION_ERROR);
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_GENERATE && s_soloFromOptions && option[0] && AP_Solo_OptionIndex(option) >= 0)
		{
			/* Back to the options screen with the row highlighted. */
			s_soloHighlight = AP_Solo_OptionIndex(option);
			s_soloPage = SOLO_MESSAGE;
			s_soloFromOptions = 2; /* the message returns to Options */
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_TRACKS)
		{
			s_soloPage = SOLO_MESSAGE;
			s_soloFromOptions = 2; /* the message returns to Options, or to the YAML list */
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_SAVE_ROOM_YAML)
		{
			s_soloPage = SOLO_MESSAGE;
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_GENERATE && s_soloCount > 1)
		{
			MM_Solo_Go(SOLO_GENERATION_ERROR);
			return;
		}
		if (s_soloBusyJob == SOLO_JOB_GENERATE && s_soloFromTracks)
		{
			/* For example a picked track was removed: list the tracks again. */
			s_soloPage = SOLO_MESSAGE;
			s_soloFromOptions = 3; /* the message returns to Custom Tracks */
			return;
		}
		MM_Solo_Go(SOLO_MESSAGE);
		return;
	}
	if (s_soloBusyJob == SOLO_JOB_PAD_PREVIEW)
	{
		for (int i = 0; i < s_soloCount; i++)
			AP_Solo_PadPreviewResult(i, s_soloCount, s_soloPadPreview[i], sizeof s_soloPadPreview[i]);
		AP_Solo_JobClear();
		MM_Solo_Go(SOLO_PAD_PREVIEW);
		return;
	}
	AP_Solo_JobClear();
	switch (s_soloBusyJob)
	{
	case SOLO_JOB_LIST:
		if (s_soloOpenAfterList[0])
		{
			int i;
			for (i = 0; i < AP_Solo_RoomCount(); i++)
			{
				if (AP_Solo_RoomGet(i, &s_soloRoom) && !strcmp(s_soloOpenAfterList, s_soloRoom.roomId))
				{
					s_soloOpenAfterList[0] = 0;
					if (s_soloShowNewDetails)
						MM_Solo_Go(SOLO_DETAILS); /* Never bind a save or stop the active session here. */
					else
						MM_Solo_StartSession(s_soloRoom.roomId);
					return;
				}
			}
			s_soloOpenAfterList[0] = 0;
		}
		MM_Solo_Go(SOLO_HOME);
		break;
	case SOLO_JOB_DESCRIBE:
		MM_Solo_Go(SOLO_OPTIONS);
		break;
	case SOLO_JOB_TRACKS:
		/* The step is only shown when there is a track to pick. */
		s_soloFromTracks = AP_Solo_TrackCount() > 0;
		MM_Solo_Go(s_soloFromTracks ? SOLO_TRACKS : SOLO_REVIEW);
		break;
	case SOLO_JOB_SAVE_ROOM_YAML:
		snprintf(s_soloMsg, sizeof s_soloMsg, "Saved to: %.245s", AP_Solo_JobResultYaml());
		s_soloPage = SOLO_MESSAGE;
		break;
	case SOLO_JOB_IMPORT_ROOM:
	case SOLO_JOB_GENERATE:
	case SOLO_JOB_REGENERATE:
	{
		s_soloShowNewDetails = s_soloBusyJob == SOLO_JOB_REGENERATE;
		snprintf(s_soloOpenAfterList, sizeof s_soloOpenAfterList, "%s", AP_Solo_JobResultRoom());
		MM_Solo_Refresh();
		break;
	}
	case SOLO_JOB_IMPORT_YAML:
	default:
		MM_Solo_Refresh();
		break;
	}
}

static void MM_Solo_PageSession(uint32_t *ot, struct GamepadBuffer *pad)
{
	const char *text = "";
	int color = WHITE;
	(void)pad;
	switch (AP_Solo_SessionState())
	{
	case AP_SOLO_SESSION_STARTING: text = "Starting the solo server..."; break;
	case AP_SOLO_SESSION_CONNECTING: text = "Connecting..."; break;
	case AP_SOLO_SESSION_LIVE: text = "Connected. Back out and start Adventure to play."; color = ORANGE; break;
	case AP_SOLO_SESSION_STOPPING: text = "Saving and stopping..."; break;
	case AP_SOLO_SESSION_FAILED: text = AP_Solo_SessionError(); color = RED; break;
	default: text = "The solo session is not running."; break;
	}
	MM_Solo_Title("Play Solo", ot);
	MM_Solo_DrawWrapped(text, 0x40, 0x58, 0x180, 4, color, ot);
	MM_Solo_Footer(NativeMenu_Labels("^: BACK"), ot);
}

static void MM_Solo_PageMessage(uint32_t *ot, struct GamepadBuffer *pad)
{
	if ((pad->buttonsTapped & (BTN_CROSS | BTN_CIRCLE)) != 0)
	{
		OtherFX_Play(2, 1);
		if (s_soloPage == SOLO_GENERATION_ERROR) MM_Solo_Go(SOLO_REVIEW);
		else if (s_soloYamlReturnPage)
			MM_Solo_Go(s_soloYamlReturnPage);
		else if (s_soloFromOptions == 2 && !AP_Solo_TracksViaOptions(s_soloStart.isPreset))
			MM_Solo_Go(SOLO_NEW);
		else if (s_soloFromOptions == 2)
		{
			s_soloFromOptions = 1;
			MM_Solo_ToOptions();
		}
		else if (s_soloFromOptions == 3)
		{
			s_soloFromOptions = AP_Solo_TracksViaOptions(s_soloStart.isPreset);
			if (s_soloBusyJob != SOLO_JOB_SAVE_ROOM_YAML && AP_Solo_TracksStart(s_soloStart.path))
				MM_Solo_Busy(SOLO_JOB_TRACKS);
			else
				MM_Solo_Go(SOLO_TRACKS);
		}
		else
			MM_Solo_Go(!s_soloMsgLeaves && AP_Solo_RuntimePresent() ? SOLO_HOME : SOLO_OFF);
		return;
	}
	MM_Solo_Title("Play Solo", ot);
	MM_Solo_DrawWrapped(s_soloMsg, 0x40, 0x48, 0x180, 7, WHITE, ot);
	MM_Solo_Footer(NativeMenu_Labels("*: OK"), ot);
}

/* Triangle or Start inside Play Solo: one page back. */
static void MM_Solo_Back(void)
{
	s_soloResetRow = -1;
	OtherFX_Play(2, 1);
	switch (s_soloPage)
	{
	case SOLO_HOME: s_soloPage = SOLO_OFF; break;
	case SOLO_PREVIEW: MM_Solo_Go(SOLO_DETAILS); break;
	case SOLO_PAD_PREVIEW: case SOLO_GENERATION_ERROR: case SOLO_PLAYERS: MM_Solo_Go(SOLO_REVIEW); break;
	case SOLO_ROSTER: case SOLO_BIND: case SOLO_DETAILS: case SOLO_NEW: case SOLO_SESSION: MM_Solo_Refresh(); break;
	case SOLO_OPTIONS:
		if (s_soloList >= 0)
		{
			s_soloList = -1;
			s_soloSel = s_soloListSel;
			s_soloTop = s_soloListTop;
		}
		else if (s_soloGroup >= 0)
		{
			s_soloGroup = -1;
			s_soloSel = s_soloGroupSel;
			s_soloTop = s_soloGroupTop;
		}
		else
			MM_Solo_Go(SOLO_NEW);
		break;
	case SOLO_TRACKS:
		if (AP_Solo_TracksViaOptions(s_soloStart.isPreset))
		{
			MM_Solo_ToOptions();
		}
		else
			MM_Solo_Go(SOLO_NEW);
		break;
	case SOLO_HELP: s_soloPage = SOLO_OPTIONS; break;
	case SOLO_REVIEW:
		if (s_soloFromTracks)
			MM_Solo_Go(SOLO_TRACKS);
		else if (s_soloFromOptions)
		{
			MM_Solo_ToOptions();
		}
		else
			MM_Solo_Go(SOLO_NEW);
		break;
	case SOLO_MESSAGE:
		MM_Solo_Go(s_soloYamlReturnPage ? s_soloYamlReturnPage :
		           !s_soloMsgLeaves && AP_Solo_RuntimePresent() ? SOLO_HOME : SOLO_OFF);
		break;
	default: break; /* Busy: Triangle/Start cancels generation. */
	}
}

/* The Connection page calls this first every frame. Returns 1 when Play Solo
   owns the page this frame, 2 when it closed this frame (draw the Connection
   page, but take no input), 0 otherwise. */
static int MM_Solo_Frame(uint32_t *ot, struct GamepadBuffer *pad)
{
	if (s_soloPage == SOLO_OFF)
		return 0;
	/* Track pad edges every frame, editing or not, so the press that opens
	   the slot name edit cannot also commit it. */
	{
		const int wasEditing = s_soloEditing;
		MM_Solo_UpdateNameEdit();
		s_soloEditJustEnded = wasEditing && !s_soloEditing;
	}
	MM_Solo_PollPick();
	if (!s_soloEditing && !s_soloEditJustEnded && (pad->buttonsTapped & (BTN_TRIANGLE | BTN_START)) != 0 &&
	    s_soloPage != SOLO_BUSY)
	{
		MM_Solo_Back();
		/* Back owns this frame: the new page reads input from the next one.
		   On leaving Play Solo the Connection page draws but takes no input
		   this frame (2). */
		if (s_soloPage == SOLO_OFF)
			return 2;
		return 1;
	}
	s_soloRowsShown = SOLO_ROWS;
	switch (s_soloPage)
	{
	case SOLO_HOME: MM_Solo_PageHome(ot, pad); break;
	case SOLO_BIND: MM_Solo_PageBind(ot, pad); break;
	case SOLO_PLAYERS: MM_Solo_PagePlayers(ot, pad); break;
	case SOLO_ROSTER: MM_Solo_PageRoster(ot, pad); break;
	case SOLO_DETAILS: MM_Solo_PageDetails(ot, pad); break;
	case SOLO_PREVIEW: MM_Solo_PagePreview(ot, pad); break;
	case SOLO_NEW: MM_Solo_PageNew(ot, pad); break;
	case SOLO_OPTIONS: MM_Solo_PageOptions(ot, pad); break;
	case SOLO_TRACKS: MM_Solo_PageTracks(ot, pad); break;
	case SOLO_HELP: MM_Solo_PageHelp(ot, pad); break;
	case SOLO_REVIEW: MM_Solo_PageReview(ot, pad); break;
	case SOLO_PAD_PREVIEW: MM_Solo_PagePadPreview(ot, pad); break;
	case SOLO_BUSY: MM_Solo_PageBusy(ot, pad); break;
	case SOLO_SESSION: MM_Solo_PageSession(ot, pad); break;
	case SOLO_GENERATION_ERROR: case SOLO_MESSAGE: MM_Solo_PageMessage(ot, pad); break;
	default: break;
	}
	MM_Solo_Panel(ot);
	return s_soloPage == SOLO_OFF ? 2 : 1;
}
