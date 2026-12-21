// cc -m32 -ffunction-sections -fdata-sections -Wl,--gc-sections -DCTR_AP -DCTR_NATIVE -DBUILD=926 -I include -I . -I ap tools/test-solo-layout.c -o /tmp/test-solo-layout
/* Play Solo layout bounds (Deck menu scan, 2026-11-03). Drives the production
   pages of game/230/MM_Solo.c with stub data and the retail font widths, and
   checks every text and box:
     1. stays inside the menu frame (x 0x18 to 0x1E8, above the frame bottom),
     2. never overlaps another text, and nothing but the title sits above the
        title rule (0x2D),
     3. on the options screens: the full name and value of every overlay
        option is drawn, never cut ("PROGRESSIVE BO..." against
        "PROGRESSIVE ST..."), scrolling through every row,
     4. the inbox path is shortened from the left and keeps its end,
     5. every page draws the dimmed panel behind its text,
     6. a set option's checklist (A2-41): every row name drawn in full with
        its "default" mark and On / Off, Cross toggles, help and back return
        to the right level, and a guard holds Continue and opens its row. */
#include <stdio.h>
#include "menu-label-stub.h"
#include <string.h>
#include <common.h>
#include <platform/native_input.h>
#include "ap_solo.h"
#include "../ap/ap_save_room.h"
struct sData sdata_static;
struct Data data;
NativeConfig g_config;
#define DecalFont_DrawLineOT UnusedDraw
#include "../game/DecalFont.c"
#undef DecalFont_DrawLineOT

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
#define CHECKM(x, m) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s (%s)\n", __LINE__, #x, m); } } while (0)

/* ---- drawing stubs: record each text box ---- */
struct Box { int x, y, w, h; char text[200]; };
static struct Box boxes[64];
static int nboxes, panels, page;
static char drawn[8192];
void DecalFont_DrawLineOT(char *s, int x, int y, s16 f, int flags, uint32_t *ot)
{
	int w = DecalFont_GetLineWidth(s, f);
	(void)ot;
	CHECK(panels == 0); /* Later OT insertion puts the panel behind text. */
	if (flags & JUSTIFY_CENTER) x -= w / 2;
	else if (flags & JUSTIFY_RIGHT) x -= w;
	CHECKM(x >= 0x18 && x + w <= 0x1E8, s);
	CHECKM(y + (f == FONT_BIG ? 17 : 8) <= 0xCE, s);
	CHECKM(f == FONT_BIG || y == 0x1C || y >= 0x2F, s); /* below the title rule */
	if (nboxes < 64)
	{
		struct Box *b = &boxes[nboxes++];
		b->x = x; b->y = y; b->w = w; b->h = f == FONT_BIG ? 17 : 8;
		snprintf(b->text, sizeof b->text, "%s", s);
	}
	if (strlen(drawn) + strlen(s) + 2 < sizeof drawn) { strcat(drawn, s); strcat(drawn, "\n"); }
}
void RECTMENU_DrawInnerRect(RECT *r, int t, uint32_t *ot)
{
	(void)ot;
	CHECK(t == 0); /* Alpha2 dimmed list and help panel. */
	CHECK(r->x == 0x14 && r->y == 0x32 && r->w == 0x1D8 && r->h == 0x8E);
	panels++;
}
void CTR_Box_DrawClearBox(const RECT *r, const Color *c, int t, uint32_t *ot)
{
	(void)c; (void)t; (void)ot;
	CHECK(panels == 0); /* Highlights also remain in front of the panel. */
	CHECK(r->x >= 0x18 && r->x + r->w <= 0x1E8 && r->y >= 0x30 && r->y + r->h <= 0xC2);
}

#include "../include/ctr_menu_scrollbar.h"
/* The scroll bar (A4-36): the real thumb geometry, drawn through the highlight stub above so its bounds checks apply. */
static int scrollBars;
void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot)
{
	int ty, th;
	if (!CTR_ScrollBarThumb(total, visible, top, h, 8, &ty, &th))
		return;
	scrollBars++;
	RECT track = {x, y, 4, h}, thumb = {x, y + ty, 4, th};
	CTR_Box_DrawClearBox(&track, NULL, 0, ot);
	CTR_Box_DrawClearBox(&thumb, NULL, 0, ot);
}
int OtherFX_Play(u32 a, int b) { (void)a; (void)b; return 0; }
int Platform_OpenURL(const char *u) { (void)u; return 1; }
int Platform_InputRawGamepadButtons(void) { return 0; }
static int textResult, textCap;
int NativeText_Result(void) { return textResult; }
void NativeText_Resolve(int r) { textResult = r; }
void NativeText_End(void) { textResult = 0; }
void NativeText_Begin(char *b, int c, int x, int y, int w, int h, int p)
{ (void)b; textCap = c; (void)w; (void)h; (void)p; CHECK(x >= 0x20 && y >= 0x30); }
#define CONN_PAD_COMMIT (RAW_BTN_CROSS | RAW_BTN_CIRCLE)
#define CONN_PAD_CANCEL (RAW_BTN_TRIANGLE | RAW_BTN_START)
#define CONN_ROW_X 0x30
#define CONN_ROW_W 0x1B0
#define CONN_ROW_H 0x0C

/* ---- Solo runtime stubs ---- */
/* The overlay's options (worlds/ctr/tools/solo/options-overlay.json) with their
   display names and longest values. */
static const char *const optLabel[] = {
	"Oxide Goal", "Bosses Required Goal", "Gems Required Goal", "Oxide's Final Challenge Unlock",
	"Shuffle Keys", "Shuffle Gems", "Warp Pad Unlock Requirements", "Two-Stage Gate Density",
	"Racer-Locked Warp Pads", "Character Unlocks", "Progressive Boost", "Progressive Stats",
	"Logic Difficulty", "Itemsanity", "Lettersanity", "Item Box Locations", "Trap Fill Percentage",
	"One-Lap Cup Races",
	/* Alpha2: every option is a row; this group has more rows than the list holds. */
	"Final Challenge Relic Count", "Wumpa Shop Prices", "Boss Attack Intensity", "Cup Custom Legs",
	"Goal Wumpa", "Starting Stat Class", "Warp Pad Item Display", "Pad Approach Hints", "Race Type Selector",
	"Progressive Starting Wumpa", "Shortcut Knowledge", "Garage Requirement Level", "Wumpa Check",
	"Editable Stats",
	/* A2-41: a set option, a checklist row. A3-22: a weights option, a number
	   page with one row per trap. */
	"Crystal Arenas", "Trap Weights"};
static const char *const optValue[] = {
	"101_percent", "4", "5", "18_sapphire_relics", "true", "false", "random_without_4_keys", "standard",
	"16", "false", "shared_global", "per_character", "medium", "false", "locations_and_items", "false",
	"100", "true",
	"54", "400", "very_strong_attacks", "4", "5000", "per_character_ranking", "one_pile", "false", "always",
	"10", "easy", "very_high", "per_track", "per_character", "4 of 7", "2 custom"};
#define OPTS ((int)(sizeof optLabel / sizeof optLabel[0]))
#define SET_OPT (OPTS - 2)
#define WEIGHTS_OPT (OPTS - 1)
/* The longest checklist labels of the overlay, and more rows than the list
   holds (Boss Track Pool has 19). The trap rows reuse them. */
static const char *const itemLabel[] = {
	"Rocky Road", "Rampage Ruins", "Skull Rock", "Nitro Court", "Parking Lot", "The North Bowl", "Lab Basement",
	"Finish on Podium", "Finish Any Place", "Crash Bandicoot", "Penta Penguin", "Hot Air Skyway",
	"Papu's Pyramid", "Sewer Speedway", "Slide Coliseum", "Invisibility", "Super Engine", "Nitros Oxide",
	"Cortex Vortex"};
#define ITEMS ((int)(sizeof itemLabel / sizeof itemLabel[0]))
static int itemOn[ITEMS] = {1, 1, 1, 1};
static int itemWeight[ITEMS] = {5, 0, 3, 4, 2, 6, 5, 3, 2, 0, 4, 3, 5, 4, 3, 2, 3, 1, 2};
static int itemDefaultWeight[ITEMS] = {5, 5, 2, 4, 3, 6, 4, 5, 4, 3, 3, 3, 2, 5, 4, 3, 0, 3, 3};
static int blockedOpt = -1;
static const char *const guardReason =
	"Signature profiles need TNT, Potion and Bomb checked."; /* the longest guard reason */
static char note[AP_SOLO_TEXT];
static int rooms, tracks, needsLaps, picked, jobState = AP_SOLO_JOB_IDLE, cancels, describes;
static char generatedName[AP_SOLO_TEXT];
static int itemGets;
static int shortLetters;
static char inbox[512];
static const char *runtimeProblem; /* NULL: every file is there (PS1) */
int AP_Solo_RuntimePresent(void) { return 1; }
const char *AP_Solo_RuntimeProblem(void) { return runtimeProblem; }
int ap_net_dial_blocked(void) { return 0; } // Box Author Mode off (ap/ap_author_gate.h)
static int listStarts;
int AP_Solo_ListStart(void) { return listStarts; }
int AP_Solo_DescribeStart(const char *y) { (void)y; describes++; return 1; }
int AP_Solo_ImportRoomStart(const char *p) { (void)p; return 0; }
int AP_Solo_ImportYamlStart(const char *p) { (void)p; return 0; }
int AP_Solo_TracksStart(const char *y) { (void)y; return 0; }
static int yamlStarts;
static int regenerations;
int AP_Solo_RegenerateStart(const char *id)
{
	CHECK(id && id[0]);
	regenerations++;
	return 1;
}
int AP_Solo_SaveRoomYamlStart(const char *path, const char *name, const char *preset, int useOptions)
{
	(void)path; (void)name; (void)preset; (void)useOptions;
	yamlStarts++;
	return 0;
}
const char *AP_Solo_JobResultYaml(void) { return ""; }
int AP_Solo_GenerateStart(const char *a, const char *b, const char *c, int d) { (void)a; (void)c; (void)d; snprintf(generatedName, sizeof generatedName, "%s", b); return 0; }
static int generatedPlayers, assignedRows[4], assignments;
static int padRequests, padReads;
int AP_Solo_PadPreviewStart(const char *const *yamls, const char *const *names, int count, const char *preset, int options)
{
	(void)options;
	CHECK(!strcmp(yamls[0], "source2") && !preset[0]);
	if (count == 1) CHECK(!names[0][0]);
	else CHECK(count == 2 && !strcmp(names[1], "Polar") && !strcmp(yamls[1], "source0"));
	padRequests++;
	return 1;
}
void AP_Solo_PadPreviewResult(int player, int count, char *out, size_t size)
{
	CHECK(player >= 0 && player < count && jobState == AP_SOLO_JOB_DONE);
	padReads++;
	snprintf(out, size, "%s", player ? "Decided at generation." :
	         "Fixed tracks   27 of 27 pads\nOriginal 18   Custom 8\nCortex Vortex   1\n"
	         "Cups   0 of 27 requested\nCrystals   0 of 27 requested\n"
	         "Counts shared by weight.\nRemaining track slots   0\nOptional tracks   999");
}
int AP_Solo_PlayersStart(int saveYaml, const char *const *yamls, const char *const *names, int count, int options)
{
	(void)options;
	CHECK(!strcmp(names[0], "RenamedPlayer") && !strcmp(names[1], "Polar"));
	CHECK(!strcmp(yamls[0], "source2") && !strcmp(yamls[1], "source0"));
	if (saveYaml) yamlStarts++;
	generatedPlayers = count; return 1;
}
int AP_Solo_JobState(void) { return jobState; }
const char *AP_Solo_JobPhase(void) { return "Filling the multiworld with items, this takes a few seconds"; }
const char *AP_Solo_JobErrorText(void) { return ""; }
const char *AP_Solo_JobErrorOption(void) { return ""; }
static const char *jobRoom = "";
const char *AP_Solo_JobResultRoom(void) { return jobRoom; }
void AP_Solo_JobCancel(void) { cancels++; }
void AP_Solo_JobClear(void) {}
int AP_Solo_RoomCount(void) { return rooms; }
static int previewStatus;
int AP_Solo_PreviewStart(const char *id) { return id != NULL; }
int AP_Solo_PreviewPoll(struct APSoloPreview *p) {
	memset(p,0,sizeof *p);
	p->count=132; p->verified=130;
	for (int i=0;i<132;i++) snprintf(p->rows[i].name,sizeof p->rows[i].name,"Long track name with a very long suffix %d",i);
	p->rows[0].mainMissing=1;
	p->rows[1].relicMissing=1;
	return previewStatus;
}
int AP_Solo_RoomGet(int i, struct APSoloRoomInfo *o)
{
	memset(o, 0, sizeof *o);
	snprintf(o->roomId, sizeof o->roomId, "room%d", i);
	snprintf(o->slot, sizeof o->slot, "AppieCTR with a long slot name %d", i);
	snprintf(o->seedName, sizeof o->seedName, "AP_12345678901234567890123456789");
	snprintf(o->source, sizeof o->source, "full_adventure");
	snprintf(o->created, sizeof o->created, "2026-11-03 00:01");
	snprintf(o->worldVersion, sizeof o->worldVersion, "0.3.0-rc1-deck-1");
	o->checksDone = 12; o->checksTotal = 452; o->versionMatches = i != 1;
	return 1;
}
int AP_Solo_StartCount(void) { return 3; }
int AP_Solo_StartGet(int i, struct APSoloStartInfo *o)
{
	memset(o, 0, sizeof *o);
	snprintf(o->label, sizeof o->label, "%s", i == 0 ? "Full Adventure" : i == 1 ? "Standard" : "my-imported-yaml-with-a-long-name.yaml");
	o->isPreset = i < 2;
	snprintf(o->path, sizeof o->path, "source%d", i);
	if (!o->isPreset) snprintf(o->name, sizeof o->name, "ImportedPlayer");
	return 1;
}
const char *AP_Solo_InboxPath(void) { return inbox; }
int AP_Solo_RoomDelete(const char *r) { (void)r; return 1; }
static int boundRow = -1, playRow = -1;
int AP_SaveRoom_Read(int row, APSaveRoom *room) { (void)row; memset(room, 0, sizeof *room); return 1; }
int AP_SaveRoom_BindSoloMany(const int *rows, const char *const *players, int count, const char *roomId)
{
	(void)roomId;
	CHECK((count == 2 || count == 4) && !strcmp(players[0], "Coco") && !strcmp(players[1], "Polar"));
	memcpy(assignedRows, rows, count * sizeof(int)); assignments++; return 1;
}
int AP_SaveRoom_FindSolo(const char *room, const char *player) { (void)room; (void)player; return boundRow; }
int AP_SaveRoom_RequestPlay(int row) { playRow = row; return 1; }
int AP_SaveRoom_BindSolo(int row, const char *room, const char *player) { (void)room; (void)player; boundRow = row; return 1; }
void AP_SaveRoom_Describe(int row, char *out, int capacity) { (void)row; snprintf(out, capacity, "No room"); }
int AP_Solo_OptionCount(void) { return OPTS; }
int AP_Solo_OptionGet(int i, struct APSoloOptionInfo *o)
{
	memset(o, 0, sizeof *o);
	if (i < 0 || i >= OPTS) return 0;
	snprintf(o->label, sizeof o->label, "%s", optLabel[i]);
	snprintf(o->value, sizeof o->value, "%s", optValue[i]);
	if (i == 12 && shortLetters) snprintf(o->value, sizeof o->value, "low");
	o->changed = i == 12 && shortLetters;
	snprintf(o->group, sizeof o->group, "%s", i < 4 ? "Goal" : i < 13 ? "Progression" : i < 18 ? "Extras" : "More Options");
	if (i == 1) snprintf(o->note, sizeof o->note, "%s", note);
	if (i == SET_OPT) o->kind = AP_SOLO_OPT_SET;
	if (i == WEIGHTS_OPT) o->kind = AP_SOLO_OPT_WEIGHTS;
	if (i == blockedOpt)
	{
		o->blocked = 1;
		snprintf(o->note, sizeof o->note, "%s", guardReason);
	}
	o->visible = 1;
	return 1;
}
int AP_Solo_OptionItemCount(int i) { return i == SET_OPT || i == WEIGHTS_OPT ? ITEMS : 0; }
int AP_Solo_OptionItemOnCount(int i)
{
	int n = 0;
	for (int k = 0; k < ITEMS; k++) n += i == WEIGHTS_OPT ? itemWeight[k] > 0 : itemOn[k] != 0;
	return n;
}
int AP_Solo_OptionItemGet(int i, int k, struct APSoloItemInfo *o)
{
	itemGets++;
	memset(o, 0, sizeof *o);
	if ((i != SET_OPT && i != WEIGHTS_OPT) || k < 0 || k >= ITEMS) return 0;
	snprintf(o->label, sizeof o->label, "%s", itemLabel[k]);
	if (i == WEIGHTS_OPT)
	{
		o->weight = itemWeight[k];
		o->defaultWeight = itemDefaultWeight[k];
		o->on = itemWeight[k] > 0;
		o->isDefault = itemWeight[k] == itemDefaultWeight[k];
		return 1;
	}
	o->on = itemOn[k];
	o->isDefault = k < 4;
	return 1;
}
void AP_Solo_OptionItemToggle(int i, int k) { if (i == SET_OPT && k >= 0 && k < ITEMS) itemOn[k] = !itemOn[k]; }
void AP_Solo_OptionItemStep(int i, int k, int d)
{
	if (i != WEIGHTS_OPT || k < 0 || k >= ITEMS) return;
	itemWeight[k] += d > 0 ? 1 : -1;
	if (itemWeight[k] < 0) itemWeight[k] = 100;
	if (itemWeight[k] > 100) itemWeight[k] = 0;
}
void AP_Solo_OptionItemReset(int i, int k)
{
	if (i == WEIGHTS_OPT && k >= 0 && k < ITEMS) itemWeight[k] = itemDefaultWeight[k];
}
int AP_Solo_OptionsBlocked(void) { return blockedOpt; }
void AP_Solo_OptionStep(int i, int d) { (void)d; if (i == 12) shortLetters = !shortLetters; }
const char *AP_Solo_OptionHelp(int i)
{
	if (i == 5)
		return "One. Two sentences that wrap. Three has more words to fill the page. Four goes on and on. "
		       "Five keeps writing until the help text is longer than the page holds. Six. Seven is a long "
		       "line again with plenty of words. Eight and nine and ten. Eleven goes on for a while as well, "
		       "with more and more words. Then the next sentence adds yet more words so that it needs many lines. "
		       "Twelve is the end of it.";
	return "Which relics open Oxide's Final Challenge. A long help text wraps over several lines and stays "
	       "inside the screen, however long it gets, because the page wraps it by width.";
}
int AP_Solo_OptionIndex(const char *n) { (void)n; return -1; }
void AP_Solo_OptionsReset(void) {}
int AP_Solo_TrackCount(void) { return tracks; }
int AP_Solo_TrackGet(int i, struct APSoloTrackInfo *o)
{
	memset(o, 0, sizeof *o);
	if (i < 0 || i >= tracks) return 0;
	snprintf(o->title, sizeof o->title, "Arabian Heights Extended Remix %d", i);
	snprintf(o->revision, sizeof o->revision, "1.0.2");
	snprintf(o->author, sizeof o->author, "A very long author display name");
	snprintf(o->modes, sizeof o->modes, "Trophy, CTR, Relic");
	o->pick = i % 3;
	o->needsLaps = needsLaps && i == 0;
	o->laps = 7;
	return 1;
}
void AP_Solo_TrackCycle(int i) { (void)i; }
int AP_Solo_TracksPicked(void) { return picked; }
void AP_Solo_TracksClear(void) {}
int AP_Solo_TracksViaOptions(int p) { (void)p; return 1; }
void AP_Solo_TrackStepLaps(int i, int d) { (void)i; (void)d; }
int AP_Solo_TrackKeepLaps(int i) { (void)i; return 1; }
int AP_Solo_PickStart(int r) { (void)r; return 0; }
int AP_Solo_PickTake(char *p, int n) { (void)p; (void)n; return 0; }
int AP_Solo_SessionStart(const char *r) { (void)r; return 1; }
void AP_Solo_SessionStop(void) {}
static int sessionActive;
int AP_Solo_SessionActive(void) { return sessionActive; }
static char testPassword[64];
const char *AP_Solo_Password(void) { return testPassword; }
int AP_Solo_SetPassword(const char *p)
{
	snprintf(testPassword, sizeof testPassword, "%s", p);
	return 1;
}
const char *AP_Solo_SessionRoom(void) { return ""; }
int AP_Solo_SessionState(void) { return AP_SOLO_SESSION_FAILED; }
const char *AP_Solo_SessionError(void)
{ return "The solo server stopped before it was ready. See solo/logs/server.log for the reason."; }

#include "../game/230/MM_CustomText.c"
#include "text-box-layout-stub.h"
static int s_roomDraftOnly, draftPicks;
static char draftPlayer[64];
static void SaveRoom_PickSolo(const char *id, const char *name, const char *seed)
{
	CHECK(id && *id && seed);
	snprintf(draftPlayer,sizeof draftPlayer,"%s",name);
	draftPicks++;
}
#include "../game/230/MM_Solo.c"

/* No two texts overlap. */
static void no_overlap(const char *where)
{
	for (int i = 0; i < nboxes; i++)
		for (int j = i + 1; j < nboxes; j++)
		{
			const struct Box *a = &boxes[i], *b = &boxes[j];
			const int hit = a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
			if (hit) printf("  %s: \"%s\" overlaps \"%s\"\n", where, a->text, b->text);
			CHECKM(!hit, where);
		}
}

static void frame(int buttons, const char *where)
{
	struct GamepadBuffer pad = {0};
	pad.buttonsTapped = buttons;
	nboxes = 0; panels = 0; drawn[0] = '\n'; drawn[1] = 0;
	MM_Solo_Frame(NULL, &pad);
	no_overlap(where);
	CHECKM(panels == 1, where);
	CHECKM(s_soloPage == SOLO_BUSY || strstr(drawn, "BACK") || strstr(drawn, "OK") || strstr(drawn, "CANCEL"), where);
	/* Same draw-record format as the Custom Tracks screen harness. */
	if (getenv("CT_SHOT_DIR") && (!strcmp(where, "home empty") || !strcmp(where, "missing apworld") ||
	                            !strcmp(where, "review save room yaml") || !strcmp(where, "pad preview")))
	{
		char path[1024];
		const char *file = !strcmp(where, "home empty") ? "solo-home.txt" :
		                   !strcmp(where, "pad preview") ? "solo-pad-preview.txt" :
		                   !strcmp(where, "missing apworld") ? "solo-missing-apworld.txt" : "solo-save-room-yaml.txt";
		snprintf(path, sizeof path, "%s/%s", getenv("CT_SHOT_DIR"), file);
		FILE *f = fopen(path, "w");
		if (f)
		{
			for (int i = 0; i < nboxes; i++)
				fprintf(f, "T\t%d\t%d\t%d\t%d\twhite\t%s\n", boxes[i].x, boxes[i].y, boxes[i].w, boxes[i].h, boxes[i].text);
			fclose(f);
		}
	}
}

/* A key press that changes the page: the frame draws nothing (Back and page
   changes own their frame), so nothing is checked. */
static void tap(int buttons)
{
	struct GamepadBuffer pad = {0};
	pad.buttonsTapped = buttons;
	MM_Solo_Frame(NULL, &pad);
}

static int full_once(const char *text, const char *all)
{
	/* `text` drawn in full as one line. */
	char needle[200];
	snprintf(needle, sizeof needle, "\n%s\n", text);
	return strstr(all, needle) != NULL;
}

int main(void)
{
	data.font_charPixWidth[FONT_SMALL] = 13; data.font_charPixWidth[FONT_BIG] = 17;
	data.font_puncPixWidth[FONT_SMALL] = 7; data.font_puncPixWidth[FONT_BIG] = 11;
	data.font_buttonPixWidth[FONT_SMALL] = 2; data.font_buttonPixWidth[FONT_BIG] = 16;
	snprintf(g_config.slot, sizeof g_config.slot, "AppieCTR");

	/* Home, no seeds: the line sits under the title rule, not on the title. */
	snprintf(inbox, sizeof inbox, "/home/deck/CTR-0.3.0-deck-1-20261102/client/solo/inbox");
	s_soloPage = SOLO_HOME;
	frame(0, "home empty");
	CHECK(strstr(drawn, "No solo seeds yet.") != NULL);
	CHECK(strstr(drawn, "Inbox: ...") != NULL && strstr(drawn, "/solo/inbox\n") != NULL);
	for (int i = 0; i < 4; i++) frame(BTN_DOWN, "home empty nav");
	rooms = 3;
	frame(0, "home rooms");
	CHECK(strstr(drawn, "New solo seed") && strstr(drawn, "Build a YAML on AP-Pie"));
	frame(BTN_SQUARE, "home action has no details");
	CHECK(s_soloPage == SOLO_HOME);
	s_soloSel = SOLO_HOME_ACTIONS + 1;
	tap(BTN_SQUARE);
	CHECK(s_soloPage == SOLO_DETAILS && !strcmp(s_soloRoom.roomId, "room1"));
	MM_Solo_Go(SOLO_HOME);
	sessionActive = 1;
	s_soloSel = SOLO_HOME_ACTIONS + 1;
	tap(BTN_SQUARE);
	CHECK(s_soloPage == SOLO_DETAILS && !strcmp(s_soloRoom.roomId, "room0"));
	sessionActive = 0;
	MM_Solo_Go(SOLO_HOME);
	for (int i = 0; i < 8; i++) frame(BTN_DOWN, "home rooms nav");

	s_soloRoom.checksDone = 0;
	AP_Solo_RoomGet(1, &s_soloRoom);
	MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(s_soloPage == SOLO_BIND && playRow == -1);
	frame(0, "bind saves");
	frame(BTN_CROSS, "confirm save");
	CHECK(boundRow == -1);
	frame(BTN_DOWN, "change save");
	frame(BTN_CROSS, "confirm other save");
	CHECK(boundRow == -1);
	tap(BTN_CROSS);
	CHECK(boundRow == 1 && playRow == 1 && s_soloPage == SOLO_OFF);
	playRow = -1;
	MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(playRow == 1);
	/* Configuring an inactive save must neither steal a player nor launch it. */
	playRow = -1;
	MM_Solo_OpenForSave(2);
	MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(s_soloPage == SOLO_MESSAGE && boundRow == 1 && playRow == -1);
	boundRow = -1;
	MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(s_soloPage == SOLO_BIND && s_soloSel == 2);
	frame(BTN_DOWN, "configured save stays selected");
	CHECK(s_soloSel == 2);
	frame(BTN_CROSS, "confirm configured save");
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_OFF && boundRow == 2 && playRow == -1);
	s_soloSettingsTarget = -1;
	MM_Solo_Go(SOLO_DETAILS);
	frame(0, "details");
	frame(BTN_DOWN, "new seed with same settings");
	CHECK(s_soloSel == 1 && strstr(drawn, "New seed with same settings"));
	strcpy(s_soloRoom.regenerationProblem, "Imported rooms have no saved settings. Start from the original YAML.");
	frame(0, "unavailable regeneration");
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_DETAILS && !regenerations);
	s_soloRoom.regenerationProblem[0] = 0;
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_BUSY && s_soloBusyJob == SOLO_JOB_REGENERATE && regenerations == 1);
	jobState = AP_SOLO_JOB_RUNNING;
	tap(BTN_TRIANGLE);
	CHECK(s_soloPage == SOLO_DETAILS && cancels == 1);
	cancels = 0;
	frame(BTN_DOWN, "retry new seed"); tap(BTN_CROSS);
	jobState = AP_SOLO_JOB_FAILED;
	tap(0); tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_DETAILS);
	frame(BTN_DOWN, "successful new seed"); tap(BTN_CROSS);
	listStarts = 1; jobRoom = "room0"; jobState = AP_SOLO_JOB_DONE;
	tap(0); tap(0);
	CHECK(s_soloPage == SOLO_DETAILS && !strcmp(s_soloRoom.roomId, "room0") && boundRow == 2 && playRow == -1);
	listStarts = 0; jobRoom = ""; jobState = AP_SOLO_JOB_IDLE;
	tap(BTN_SQUARE);
	CHECK(s_soloPage == SOLO_PREVIEW);
	frame(0, "checking track files");
	previewStatus = 1;
	frame(0, "track preview");
	frame(BTN_UP, "track preview end");
	CHECK(s_soloSel == 131);
	tap(BTN_TRIANGLE);
	CHECK(s_soloPage == SOLO_DETAILS);
	tap(BTN_SQUARE);
	previewStatus = -1;
	frame(0, "track preview unavailable");
	tap(BTN_TRIANGLE);
	CHECK(s_soloPage == SOLO_DETAILS);
	MM_Solo_Go(SOLO_NEW);
	frame(0, "new");
	/* An imported YAML opens describe with its name, just like a preset. */
	s_soloSel = 2;
	tap(BTN_CROSS);
	CHECK(describes == 1 && s_soloPage == SOLO_BUSY && s_soloBusyJob == SOLO_JOB_DESCRIBE);
	CHECK(strcmp(s_soloName, "ImportedPlayer") == 0);
	MM_Solo_Go(SOLO_REVIEW); s_soloSel = 2;
	tap(BTN_CROSS);
	CHECK(generatedName[0] == 0); /* preserve the source name expression */
	s_soloSel = 4;
	frame(0, "review save room yaml");
	CHECK(strstr(drawn, "Save YAML for a room") != NULL);
	CHECK(strstr(drawn, "PREVIEW PADS") != NULL);
	tap(BTN_SQUARE);
	CHECK(padRequests == 1 && s_soloPage == SOLO_BUSY && s_soloBusyJob == SOLO_JOB_PAD_PREVIEW);
	jobState = AP_SOLO_JOB_RUNNING;
	frame(0, "preview running");
	tap(BTN_TRIANGLE);
	CHECK(cancels == 1 && s_soloPage == SOLO_REVIEW && !padReads);
	tap(BTN_SQUARE);
	jobState = AP_SOLO_JOB_FAILED;
	tap(0);
	CHECK(s_soloPage == SOLO_GENERATION_ERROR && !padReads);
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_REVIEW);
	s_soloSel = 4;
	tap(BTN_CROSS);
	CHECK(yamlStarts == 1 && generatedName[0] == 0);
	s_soloSel = 2;
	snprintf(s_soloName, sizeof s_soloName, "RenamedPlayer");
	tap(BTN_CROSS);
	CHECK(strcmp(generatedName, "RenamedPlayer") == 0);
	s_soloSel = 3;
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_PLAYERS);
	frame(BTN_RIGHT, "add player");
	CHECK(s_soloCount == 2 && s_soloSources[1] == s_soloSources[0]);
	s_soloSel = 2;
	frame(BTN_RIGHT, "second yaml");
	MM_Solo_Go(SOLO_REVIEW); s_soloSel = 2; tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_PLAYERS && s_soloSel == 2 && generatedPlayers == 0);
	snprintf(s_soloExtraNames[0], sizeof s_soloExtraNames[0], "Polar");
	MM_Solo_Go(SOLO_REVIEW); tap(BTN_SQUARE);
	jobState = AP_SOLO_JOB_DONE; tap(0);
	CHECK(s_soloPage == SOLO_PAD_PREVIEW && padRequests == 3 && padReads == 2);
	frame(0, "pad preview");
	CHECK(strstr(drawn, "999") && strstr(drawn, "Player 1 of 2"));
	frame(BTN_RIGHT, "second player pads");
	CHECK(strstr(drawn, "Decided at generation.") && !strstr(drawn, "999"));
	frame(BTN_RIGHT, "wrap preview");
	CHECK(strstr(drawn, "999") && padRequests == 3 && padReads == 2);
	tap(BTN_TRIANGLE);
	CHECK(s_soloPage == SOLO_REVIEW && !s_soloPadPreview[0][0] && !s_soloPadPreview[1][0]);
	MM_Solo_Go(SOLO_REVIEW); s_soloSel = 4; tap(BTN_CROSS);
	CHECK(yamlStarts == 2 && s_soloPage == SOLO_BUSY && s_soloBusyJob == SOLO_JOB_SAVE_ROOM_YAML);
	jobState = AP_SOLO_JOB_DONE; tap(0);
	CHECK(s_soloPage == SOLO_MESSAGE);
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_REVIEW);
	MM_Solo_Go(SOLO_REVIEW); s_soloSel = 2; tap(BTN_CROSS);
	CHECK(generatedPlayers == 2 && s_soloPage == SOLO_BUSY);
	jobState = AP_SOLO_JOB_FAILED; tap(0);
	CHECK(s_soloPage == SOLO_GENERATION_ERROR);
	tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_REVIEW && !strcmp(s_soloExtraNames[0], "Polar"));
	jobState = AP_SOLO_JOB_IDLE;
	s_soloCount = 1;
	boundRow = -1;
	s_soloRoom.playerCount = 2;
	strcpy(s_soloRoom.players[0].name, "Coco"); strcpy(s_soloRoom.players[1].name, "Polar");
	MM_Solo_StartSession(s_soloRoom.roomId);
	frame(BTN_CROSS, "assign first");
	tap(BTN_CROSS);
	CHECK(!assignments && s_soloBindPlayer == 1);
	frame(BTN_CROSS, "reject reused save");
	CHECK(!assignments && s_soloConfirmRow == -1);
	frame(BTN_DOWN, "different save"); frame(BTN_CROSS, "assign second"); tap(BTN_CROSS);
	CHECK(assignments == 1 && assignedRows[0] == 0 && assignedRows[1] == 1 && s_soloPage == SOLO_ROSTER);
	s_soloSel = 1; tap(BTN_CROSS);
	CHECK(playRow == 1 && s_soloPage == SOLO_OFF);
	playRow = -1;
	MM_Solo_OpenForSave(3); MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(s_soloPage == SOLO_ROSTER && !s_soloBindAll);
	s_soloRows[0] = 2;
	s_soloSel = 0; tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_ROSTER && playRow == -1);
	s_soloSel = 1; tap(BTN_CROSS);
	CHECK(s_soloPage == SOLO_BIND);
	frame(BTN_UP, "keep requested settings save"); CHECK(s_soloSel == 3);
	frame(BTN_CROSS, "confirm selected settings save"); tap(BTN_CROSS);
	CHECK(boundRow == 3 && playRow == -1 && s_soloPage == SOLO_OFF);
	const struct APSoloRoomInfo beforeDraft=s_soloRoom;
	s_roomDraftOnly = 1;
	MM_Solo_OpenForSave(3); MM_Solo_StartSession(s_soloRoom.roomId);
	s_soloRows[0]=1; s_soloSel=0; tap(BTN_CROSS);
	CHECK(!draftPicks && s_soloPage==SOLO_ROSTER);
	s_soloRows[1]=-1; s_soloSel=1; tap(BTN_CROSS);
	CHECK(draftPicks==1 && !strcmp(draftPlayer,"Polar") && boundRow==3 && assignments==1 && playRow==-1);
	s_soloRoom.playerCount=1; boundRow=-1;
	MM_Solo_OpenForSave(3); MM_Solo_StartSession(s_soloRoom.roomId);
	CHECK(draftPicks==2 && !strcmp(draftPlayer,s_soloRoom.slot) && boundRow==-1 && playRow==-1);
	MM_Solo_OpenForSave(3); sessionActive=1; MM_Solo_Go(SOLO_HOME);
	s_soloSel = SOLO_HOME_ACTIONS;
	frame(BTN_SQUARE,"draft picker cannot open delete or password settings");
	CHECK(s_soloPage==SOLO_HOME && !strstr(drawn,"Stop the solo session") && !strstr(drawn,"DETAILS"));
	tap(BTN_CROSS); CHECK(draftPicks==3 && playRow==-1);
	sessionActive=0;
	listStarts=1; jobRoom="room1"; jobState=AP_SOLO_JOB_DONE;
	for (int i=0; i<2; ++i) {
		s_soloBusyJob=i ? SOLO_JOB_IMPORT_ROOM : SOLO_JOB_GENERATE;
		s_soloPage=SOLO_BUSY; tap(0);
		CHECK(s_soloPage==SOLO_BUSY && s_soloBusyJob==SOLO_JOB_LIST);
		tap(0);
		CHECK(s_soloPage==SOLO_OFF && draftPicks==4+i && boundRow==-1 && playRow==-1);
	}
	listStarts=0; jobRoom=""; jobState=AP_SOLO_JOB_IDLE;
	s_roomDraftOnly = 0;
	s_soloRoom=beforeDraft;
	MM_Solo_Open();
	boundRow = -1;
	s_soloRoom.playerCount = 4;
	strcpy(s_soloRoom.players[2].name, "Pura"); strcpy(s_soloRoom.players[3].name, "Tiny");
	MM_Solo_StartSession(s_soloRoom.roomId);
	frame(BTN_CROSS, "first of four"); tap(BTN_CROSS);
	tap(BTN_TRIANGLE);
	CHECK(assignments == 1);  /* No partial bindings after cancellation. */
	MM_Solo_StartSession(s_soloRoom.roomId);
	for (int i = 0; i < 4; i++)
	{
		s_soloSel = 3-i;
		frame(BTN_CROSS, "assign four independently"); tap(BTN_CROSS);
	}
	CHECK(assignments == 2 && assignedRows[0] == 3 && assignedRows[1] == 2 && assignedRows[2] == 1 && assignedRows[3] == 0);
	CHECK(s_soloPage == SOLO_ROSTER);
	frame(0, "four player progress");
	s_soloRoom.playerCount = 0;
	MM_Solo_Go(SOLO_NEW);

	/* Options, first level: the groups and Continue. */
	{
		static char seen[32768];
		static const char *const groupName[] = {"Goal", "Progression", "Extras", "More Options"};
		static const int groupFirst[] = {0, 4, 13, 18}, groupEnd[] = {4, 13, 18, OPTS};
		AP_Solo_StartGet(0, &s_soloStart);
		MM_Solo_Go(SOLO_OPTIONS);
		frame(0, "option groups");
		CHECK(full_once("Goal", drawn) && full_once("More Options", drawn) && full_once("Continue", drawn));
		CHECK(full_once("4 options", drawn) && full_once("16 options", drawn));
		CHECK(strstr(drawn, "DeathLink") == NULL && strstr(drawn, "...") == NULL);
		for (int g = 0; g < 4; g++)
		{
			const int rowsInGroup = groupEnd[g] - groupFirst[g];
			s_soloPage = SOLO_OPTIONS; s_soloGroup = -1; s_soloSel = g; s_soloTop = 0;
			tap(BTN_CROSS);
			CHECK(s_soloGroup == g);
			seen[0] = '\n'; seen[1] = 0;
			frame(0, "group page");
			CHECK(full_once(groupName[g], drawn)); /* the title */
			strcat(seen, drawn);
			/* Down through the group and past its end (wraps), then up. */
			for (int i = 0; i < rowsInGroup + 1; i++)
			{
				frame(BTN_DOWN, "group down");
				strcat(seen, drawn);
				CHECKM(full_once(optLabel[groupFirst[g] + s_soloSel], drawn), optLabel[groupFirst[g] + s_soloSel]);
			}
			for (int i = 0; i < rowsInGroup + 1; i++)
			{
				frame(BTN_UP, "group up");
				strcat(seen, drawn);
				CHECKM(full_once(optLabel[groupFirst[g] + s_soloSel], drawn), optLabel[groupFirst[g] + s_soloSel]);
			}
			for (int i = groupFirst[g]; i < groupEnd[g]; i++)
			{
				CHECKM(full_once(optLabel[i], seen), optLabel[i]);
				CHECKM(full_once(optValue[i], seen), optValue[i]);
			}
			CHECK(strstr(seen, "...") == NULL); /* no name or value is cut */
			if (strstr(seen, "...")) { const char *c = strstr(seen, "..."); while (c > seen && c[-1] != '\n') c--; printf("  cut: %.60s\n", c); }
			/* Triangle returns to the group list with the group selected. */
			tap(BTN_TRIANGLE);
			CHECK(s_soloGroup == -1 && s_soloSel == g && s_soloPage == SOLO_OPTIONS);
		}
		/* A warning note wraps over the two help lines. */
		snprintf(note, sizeof note, "Without Oxide as the goal, set Bosses or Gems Required above 0");
		s_soloPage = SOLO_OPTIONS; s_soloGroup = 0; s_soloSel = 1; s_soloTop = 0;
		frame(0, "options note");
		CHECK(strstr(drawn, "above 0\n") != NULL);
		note[0] = 0;
		/* Continue (last row of the group list) goes on to the review. */
		s_soloPage = SOLO_OPTIONS; s_soloGroup = -1; s_soloSel = 4; s_soloTop = 0;
		frame(0, "options continue");
		CHECK(strstr(drawn, "Continue to the custom tracks") != NULL);
		tap(BTN_CROSS);
		CHECK(s_soloPage == SOLO_REVIEW && s_soloFromOptions == 1);
		/* Back from the review lands on Continue in the group list. */
		tap(BTN_TRIANGLE);
		CHECK(s_soloPage == SOLO_OPTIONS && s_soloGroup == -1 && s_soloSel == 4);
		/* A changed value shows as "1 changed" in its group. */
		shortLetters = 1;
		frame(0, "changed group");
		CHECK(full_once("1 changed", drawn));
		/* A value that grows from one line to two at the list bottom of
		   Progression (its ninth row). */
		s_soloGroup = 1; s_soloSel = 8; s_soloTop = 3;
		frame(0, "short value at bottom");
		CHECK(full_once(optLabel[12], drawn));
		frame(BTN_RIGHT, "growing selected value");
		CHECK(full_once(optLabel[12], drawn));
		CHECK(full_once(optValue[12], drawn));
		shortLetters = 0;
		/* An option error opens the group of the refused option. */
		s_soloGroup = -1; s_soloSel = 4; s_soloHighlight = 14;
		frame(0, "option error");
		CHECK(s_soloGroup == 2 && full_once(optLabel[14], drawn));

		/* A2-41: the set row opens its checklist. */
		{
			static char seenItems[16384];
			const int setRow = SET_OPT - groupFirst[3];
			s_soloPage = SOLO_OPTIONS; s_soloGroup = 3; s_soloList = -1; s_soloSel = setRow; s_soloTop = 0;
			frame(0, "set row");
			CHECK(full_once("Crystal Arenas", drawn) && full_once("4 of 7", drawn));
			CHECK(strstr(drawn, "*: LIST") != NULL);
			tap(BTN_CROSS);
			CHECK(s_soloList == SET_OPT && s_soloSel == 0 && s_soloTop == 0);
			itemGets = 0;
			frame(0, "checklist");
			CHECK(itemGets <= SOLO_ROWS); /* hidden rows are never queried to count checks */
			CHECK(full_once("Crystal Arenas", drawn)); /* the title */
			CHECK(full_once("default", drawn) && full_once("On", drawn) && full_once("Off", drawn));
			CHECK(strstr(drawn, "4 of 19 on.") != NULL && strstr(drawn, "*: ON/OFF") != NULL);
			frame(BTN_R1, "checklist page down");
			CHECK(s_soloSel == SOLO_ROWS && itemOn[0]);
			frame(BTN_R1, "checklist page down again");
			CHECK(s_soloSel == ITEMS - 1);
			frame(BTN_R1, "checklist page end");
			CHECK(s_soloSel == ITEMS - 1);
			frame(BTN_L1, "checklist page up");
			CHECK(s_soloSel == ITEMS - 1 - SOLO_ROWS);
			s_soloSel = 0; s_soloTop = 0;
			seenItems[0] = '\n'; seenItems[1] = 0;
			strcat(seenItems, drawn);
			for (int i = 0; i < ITEMS + 1; i++)
			{
				frame(BTN_DOWN, "checklist down");
				strcat(seenItems, drawn);
				CHECKM(full_once(itemLabel[s_soloSel], drawn), itemLabel[s_soloSel]);
			}
			for (int i = 0; i < ITEMS; i++)
				CHECKM(full_once(itemLabel[i], seenItems), itemLabel[i]);
			CHECK(strstr(seenItems, "...") == NULL);
			/* Cross toggles the selected row (Down past the end wrapped to row 1). */
			CHECK(s_soloSel == 1 && itemOn[1]);
			frame(BTN_CROSS, "checklist toggle");
			CHECK(!itemOn[1] && strstr(drawn, "3 of 19 on.") != NULL);
			frame(BTN_RIGHT, "checklist toggle right");
			CHECK(itemOn[1]);
			/* Help and back: the checklist again, then the group with the row. */
			tap(BTN_SQUARE);
			CHECK(s_soloPage == SOLO_HELP && s_soloHelpRow == SET_OPT);
			tap(BTN_TRIANGLE);
			CHECK(s_soloPage == SOLO_OPTIONS && s_soloList == SET_OPT);
			frame(0, "checklist after help");
			tap(BTN_TRIANGLE);
			CHECK(s_soloPage == SOLO_OPTIONS && s_soloList == -1 && s_soloGroup == 3 && s_soloSel == setRow);
			/* A guard holds Continue: the group shows "1 to fix" and Continue
			   opens the refused row with its reason in red. */
			blockedOpt = SET_OPT;
			tap(BTN_TRIANGLE);
			s_soloSel = 4; s_soloTop = 0;
			frame(0, "blocked groups");
			CHECK(full_once("1 to fix", drawn) && strstr(drawn, "Continue opens it.") != NULL);
			tap(BTN_CROSS);
			CHECK(s_soloPage == SOLO_OPTIONS && s_soloHighlight == SET_OPT);
			frame(0, "blocked row");
			CHECK(s_soloGroup == 3 && s_soloSel == setRow && s_soloList == -1);
			CHECK(strstr(drawn, "Bomb checked.\n") != NULL);
			tap(BTN_CROSS);
			frame(0, "blocked checklist");
			CHECK(s_soloList == SET_OPT && strstr(drawn, "Bomb checked.\n") != NULL);
			blockedOpt = -1;
			tap(BTN_TRIANGLE);
			tap(BTN_TRIANGLE);
			s_soloSel = 4; s_soloTop = 0;
			tap(BTN_CROSS);
			CHECK(s_soloPage == SOLO_REVIEW);
		}

		/* A3-22: the weights row opens its number page, one row per trap. */
		{
			static char seenWeights[16384];
			const int weightsRow = WEIGHTS_OPT - groupFirst[3];
			s_soloPage = SOLO_OPTIONS; s_soloGroup = 3; s_soloList = -1; s_soloSel = weightsRow; s_soloTop = 0;
			frame(0, "weights row");
			CHECK(full_once("Trap Weights", drawn) && full_once("2 custom", drawn));
			CHECK(strstr(drawn, "*: OPEN") != NULL);
			tap(BTN_CROSS);
			CHECK(s_soloList == WEIGHTS_OPT && s_soloSel == 0 && s_soloTop == 0);
			frame(0, "weights page");
			CHECK(full_once("Trap Weights", drawn)); /* the title */
			CHECK(strstr(drawn, "of 19 above 0. SELECT: help.") != NULL);
			CHECK(strstr(drawn, "LEFT/RIGHT") != NULL && strstr(drawn, "[: RESET") != NULL);
			/* The grey default weight and the row's own weight are drawn. */
			CHECK(full_once("5", drawn) && full_once("0", drawn));
			seenWeights[0] = '\n'; seenWeights[1] = 0;
			strcat(seenWeights, drawn);
			for (int i = 0; i < ITEMS + 1; i++)
			{
				frame(BTN_DOWN, "weights down");
				strcat(seenWeights, drawn);
				CHECKM(full_once(itemLabel[s_soloSel], drawn), itemLabel[s_soloSel]);
			}
			for (int i = 0; i < ITEMS; i++)
				CHECKM(full_once(itemLabel[i], seenWeights), itemLabel[i]);
			CHECK(strstr(seenWeights, "...") == NULL);
			/* Left and Right step the selected weight (Down past the end wrapped to row 1). */
			CHECK(s_soloSel == 1 && itemWeight[1] == 0);
			frame(BTN_LEFT, "weight wraps to the maximum");
			CHECK(itemWeight[1] == 100);
			frame(BTN_RIGHT, "weight wraps to zero");
			CHECK(itemWeight[1] == 0);
			/* Confirm never resets. Square needs two presses on the same row. */
			itemWeight[1] = 77;
			frame(BTN_CROSS, "weight confirm"); CHECK(itemWeight[1] == 77);
			frame(BTN_CIRCLE, "weight confirm alias"); CHECK(itemWeight[1] == 77);
			frame(BTN_SQUARE, "weight reset armed"); CHECK(itemWeight[1] == 77);
			CHECK(strstr(drawn, "AGAIN TO RESET") != NULL);
			frame(0, "weight reset release");
			frame(BTN_SQUARE, "weight reset");
			CHECK(itemWeight[1] == itemDefaultWeight[1]);
			frame(BTN_SQUARE, "arm before change");
			frame(BTN_RIGHT, "disarm on value change");
			int changedWeight = itemWeight[1];
			frame(BTN_SQUARE, "arm again"); CHECK(itemWeight[1] == changedWeight);
			frame(BTN_DOWN, "disarm on row change");
			frame(BTN_UP, "return to row");
			frame(BTN_SQUARE, "arm after navigation"); CHECK(itemWeight[1] == changedWeight);
			/* Help and back: the page again, then the group with the row. */
			tap(BTN_SELECT);
			CHECK(s_soloPage == SOLO_HELP && s_soloHelpRow == WEIGHTS_OPT);
			tap(BTN_TRIANGLE);
			CHECK(s_soloPage == SOLO_OPTIONS && s_soloList == WEIGHTS_OPT);
			frame(0, "weights after help");
			tap(BTN_TRIANGLE);
			CHECK(s_soloPage == SOLO_OPTIONS && s_soloList == -1 && s_soloGroup == 3 && s_soloSel == weightsRow);
		}
	}

	/* An option's help page: a name too long for the big font is not cut. */
	s_soloHelpRow = 3; s_soloPage = SOLO_HELP; s_soloHelpTop = 0;
	frame(0, "help");
	CHECK(strstr(drawn, "Oxide's Final Challenge Unlock\n") != NULL);
	/* A long help text scrolls: the first line goes, the last one arrives. */
	s_soloHelpRow = 5; s_soloHelpTop = 0;
	frame(0, "long help");
	CHECK(strstr(drawn, "UP/DOWN: SCROLL") != NULL && strstr(drawn, "One. Two") != NULL && strstr(drawn, "Twelve") == NULL);
	for (int i = 0; i < 30; i++) frame(BTN_DOWN, "long help down");
	CHECK(strstr(drawn, "of it.") != NULL && strstr(drawn, "One. Two") == NULL);
	CHECK(strstr(drawn, "...") == NULL);
	for (int i = 0; i < 30; i++) frame(BTN_UP, "long help up");
	CHECK(strstr(drawn, "One. Two") != NULL);

	/* Custom Tracks: preset, YAML, a track that needs laps. */
	tracks = 10;
	MM_Solo_Go(SOLO_TRACKS);
	for (int i = 0; i < tracks + 2; i++) frame(BTN_DOWN, "tracks");
	CHECK(strstr(drawn, "Own pad: it gets a pad.") != NULL || strstr(drawn, "it gets a pad.") != NULL);
	needsLaps = 1; s_soloSel = 0; s_soloTop = 0; frame(0, "tracks laps");
	needsLaps = 0;
	AP_Solo_StartGet(2, &s_soloStart);
	s_soloSel = tracks; frame(0, "tracks yaml continue");

	/* Review: "plus 1 custom track" and the YAML name line stay in. */
	picked = 1; s_soloFromOptions = 1;
	MM_Solo_Go(SOLO_REVIEW);
	frame(0, "review");
	CHECK(strstr(drawn, "plus 1 custom") != NULL && strstr(drawn, "track\n") != NULL && !strstr(drawn, "..."));
	AP_Solo_StartGet(0, &s_soloStart); s_soloFromOptions = 0; picked = 3;
	frame(0, "review preset");
	/* A configured name can be longer than the text editor's normal limit. */
	memset(s_soloName, 'W', sizeof s_soloName - 1);
	s_soloName[sizeof s_soloName - 1] = 0;
	frame(0, "review long configured name");
	CHECK(strstr(drawn, "...") != NULL);
	{
		struct GamepadBuffer editPad = {0};
		s_soloSel = 0; s_soloEditJustEnded = 0;
		editPad.buttonsTapped = BTN_CROSS;
		MM_Solo_PageReview(NULL, &editPad);
		CHECK(textCap == sizeof s_soloName);
		CHECK(strlen(s_soloName) == sizeof s_soloName - 1);
	}
	frame(0, "review long editing name");
	CHECK(strstr(drawn, "_\n") != NULL);
	s_soloEditing = 0;
	MM_Solo_EditPassword(SOLO_REVIEW_NAME_Y + SOLO_ROW_H);
	CHECK(textCap == sizeof s_soloPassword && s_soloEditing == 2);
	snprintf(s_soloPassword, sizeof s_soloPassword, "chosen password");
	NativeText_Resolve(1); MM_Solo_UpdateNameEdit();
	CHECK(!s_soloEditing && !strcmp(AP_Solo_Password(), "chosen password"));
	MM_Solo_EditPassword(SOLO_REVIEW_NAME_Y + SOLO_ROW_H);
	snprintf(s_soloPassword, sizeof s_soloPassword, "discarded edit");
	NativeText_Resolve(2); MM_Solo_UpdateNameEdit();
	CHECK(!strcmp(AP_Solo_Password(), "chosen password"));
	MM_Solo_EditPassword(SOLO_REVIEW_NAME_Y + SOLO_ROW_H);
	s_soloPassword[0] = 0;
	NativeText_Resolve(1); MM_Solo_UpdateNameEdit();
	CHECK(!AP_Solo_Password()[0]);

	jobState = AP_SOLO_JOB_RUNNING; s_soloBusyJob = SOLO_JOB_TRACKS; s_soloPage = SOLO_BUSY;
	frame(0, "busy");
	jobState = AP_SOLO_JOB_IDLE;
	for (int i = 0; i < 2; ++i) {
		const int backs[] = {BTN_TRIANGLE, BTN_START};
		jobState = AP_SOLO_JOB_RUNNING; s_soloBusyJob = SOLO_JOB_GENERATE; s_soloPage = SOLO_BUSY;
		int before = cancels;
		frame(BTN_CIRCLE, "busy confirm does not cancel"); CHECK(cancels == before && s_soloPage == SOLO_BUSY);
		tap(backs[i]); CHECK(cancels == before + 1 && s_soloPage == SOLO_REVIEW);
	}
	jobState = AP_SOLO_JOB_IDLE;
	s_soloPage = SOLO_SESSION; frame(0, "session");
	snprintf(s_soloMsg, sizeof s_soloMsg, "The path of that file is too long. Move it to a shorter folder, or use the inbox.");
	s_soloPage = SOLO_MESSAGE; frame(0, "message");

	/* PS1: a missing ctr.apworld stops Play Solo at the door, in plain words
	   that fit the message page, and the page's back returns out of Play Solo. */
	runtimeProblem = "ctr.apworld is missing from the game folder. Put it back next to the game: copy it, do not move it. Lost it? Reinstall or update the client.";
	MM_Solo_Open();
	CHECK(s_soloPage == SOLO_MESSAGE && !strcmp(s_soloMsg, runtimeProblem));
	frame(0, "missing apworld");
	CHECK(strstr(drawn, "ctr.apworld is missing") && strstr(drawn, "not move it."));
	/* Dismissing it (OK or Back) leaves Play Solo; it never opens an unloaded home page. */
	tap(BTN_CROSS); CHECK(s_soloPage == SOLO_OFF);
	MM_Solo_Open(); tap(BTN_TRIANGLE); CHECK(s_soloPage == SOLO_OFF);
	/* Copying the file back while the message is up still leaves, so Home is never entered unloaded. */
	MM_Solo_Open(); runtimeProblem = NULL; tap(BTN_CROSS); CHECK(s_soloPage == SOLO_OFF);
	/* A later job error dismisses to Home as before. */
	MM_Solo_Open(); CHECK(s_soloPage != SOLO_MESSAGE);
	snprintf(s_soloMsg, sizeof s_soloMsg, "x"); s_soloPage = SOLO_MESSAGE; tap(BTN_CROSS); CHECK(s_soloPage == SOLO_HOME);
	runtimeProblem = "ctr.apworld is missing from the game folder. Put it back next to the game: copy it, do not move it. Lost it? Reinstall or update the client.";
	/* A running session keeps its Home page, where it can be stopped. */
	sessionActive = 1; MM_Solo_Open(); CHECK(s_soloPage != SOLO_MESSAGE); sessionActive = 0;
	runtimeProblem = NULL;
	MM_Solo_Open();
	CHECK(s_soloPage != SOLO_MESSAGE);

	menuTestLetters = true;
	MM_Solo_Go(SOLO_HOME); s_soloSel = SOLO_HOME_ACTIONS + sessionActive; frame(0, "Xbox home hints");
	CHECK(strstr(drawn, "A: PLAY") && strstr(drawn, "X: DETAILS") && strstr(drawn, "Y: BACK"));
	CHECKM(scrollBars > 0, "the long Play Solo lists draw a scroll bar");
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
