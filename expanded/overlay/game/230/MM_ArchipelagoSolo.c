// Play Solo: make, keep and play rooms on this machine. The room list, the
// generator and the private server are ap_solo.cpp. This file only has the
// pages, and hands a chosen room to the AP slots menu to play.
#include <platform/archipelago_solo.h>
#include <game/custom-characters/character_policy.h>
#include <ap_solo.h>
#include <ap_solo_expanded.h>
#include <ap_net.h>
#include <stdarg.h>

enum SoloPage { SOLO_HOME, SOLO_ROOM, SOLO_START, SOLO_GROUPS, SOLO_OPTIONS, SOLO_ITEMS, SOLO_TRACKS, SOLO_REVIEW,
                SOLO_TEXT, SOLO_BUSY, SOLO_PRESET, SOLO_SPACE, SOLO_PAGES };
enum SoloPresetRow { SOLO_P_PLAY, SOLO_P_CUSTOMIZE, SOLO_P_LIBRARY, SOLO_P_ROSTER, SOLO_P_COUNT };
enum SoloJob { SOLO_JOB_LIST, SOLO_JOB_DESCRIBE, SOLO_JOB_TRACKS, SOLO_JOB_GENERATE, SOLO_JOB_REGENERATE, SOLO_JOB_IMPORT_ROOM,
               SOLO_JOB_IMPORT_YAML, SOLO_JOB_SAVE_YAML, SOLO_JOB_PADS, SOLO_JOB_POOL, SOLO_JOB_FILES, SOLO_JOB_CHECK };
enum SoloResult { SOLO_STAY, SOLO_LEAVE, SOLO_PLAY };
enum { SOLO_GROUP_MAX = 24, SOLO_OPTION_MAX = 160, SOLO_LINES = 80, SOLO_LINE = 64, SOLO_NAME = 64 };
enum { SOLO_ROOM_ACTIONS = 3, SOLO_ROOM_FACTS = 4 };

static struct
{
	enum SoloPage page, back; // back: where a text page or a stopped job returns to
	enum SoloJob job;
	s16 row[SOLO_PAGES];
	struct FullScreenMenu_Scroll scroll[SOLO_PAGES];
	char notice[192];
	bool deleting;
	struct APSoloRoomInfo room;
	char openRoom[20]; // shown once the list is loaded again
	struct APSoloStartInfo start;
	enum SoloPage tracksBack, reviewBack;
	enum SoloJob afterCheck;
	bool rosterShortcut, editingTracks, tracksLoaded;
	int shortage, shortagePlayer, detailCount;
	char details[5][SOLO_LINE];
	int players, sources[AP_SOLO_MAX_PLAYERS];
	char names[AP_SOLO_MAX_PLAYERS][SOLO_NAME], ownName[SOLO_NAME], password[SOLO_NAME];
	char group[32];
	int map[SOLO_OPTION_MAX], mapped, option;
	bool editing, picking, pickRoom;
	char title[48], lines[SOLO_LINES][SOLO_LINE];
	int lineCount, previewPlayer;
	char play[20], playAs[SOLO_NAME];
} s_solo230;

static void Solo_Go(enum SoloPage page)
{
	s_solo230.page = page;
	s_solo230.deleting = false;
	*s_solo230.notice = 0;
	RECTMENU_ClearInputAndTaps();
}

static void Solo_Enter(enum SoloPage page, int row)
{
	s_solo230.row[page] = (s16)row;
	s_solo230.scroll[page] = (struct FullScreenMenu_Scroll){0};
	Solo_Go(page);
}

// ---- plain text pages ----

static void Solo_AddLine(const char *text, int length)
{
	if (s_solo230.lineCount < SOLO_LINES) { snprintf(s_solo230.lines[s_solo230.lineCount++], SOLO_LINE, "%.*s", length, text); }
}

enum { SOLO_WIDTH = FULLSCREEN_MENU_CONTENT_W - 2 * FULLSCREEN_MENU_ROW_PADDING };

// How much of the line fits on the page, up to a space when there is one.
static int Solo_FitWords(const char *line)
{
	char part[SOLO_LINE], safe[SOLO_LINE];
	int fit = 0, cut = 0;
	for (int n = 1; line[n - 1] && n < SOLO_LINE; n++)
	{
		if (((unsigned char)line[n] & 0xc0) == 0x80) { continue; } // never inside a character
		snprintf(part, sizeof(part), "%.*s", n, line);
		ContentText_Copy(safe, sizeof(safe), part);
		if (DecalFont_GetLineWidth(safe, FONT_SMALL) > SOLO_WIDTH) { break; }
		fit = n;
		if (!line[n] || line[n] == ' ') { cut = n; }
	}
	return cut ? cut : fit ? fit : (int)strlen(line);
}

// Breaks at spaces to the width of the page, and at the line ends in the text.
static void Solo_Wrap(const char *source)
{
	char text[4096];
	size_t used = 0;
	for (const char *p = source; *p && used + 1 < sizeof(text); p++) { text[used++] = *p == '\t' || *p == '\r' ? ' ' : *p; }
	text[used] = 0;
	for (char *line = text; *line;)
	{
		char *end = line + strcspn(line, "\n");
		const bool more = *end == '\n';
		*end = 0;
		do
		{
			const int cut = Solo_FitWords(line);
			Solo_AddLine(line, cut);
			line += cut;
			while (*line == ' ') { line++; }
		} while (*line);
		line = more ? end + 1 : end;
	}
}

static void Solo_Text(const char *title, const char *text, enum SoloPage back)
{
	s_solo230.lineCount = 0;
	Solo_Wrap(text);
	snprintf(s_solo230.title, sizeof(s_solo230.title), "%s", title);
	s_solo230.back = back;
	s_solo230.previewPlayer = 0;
	Solo_Enter(SOLO_TEXT, 0);
}

static void Solo_Notice(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	vsnprintf(s_solo230.notice, sizeof(s_solo230.notice), format, args);
	va_end(args);
}

// ---- jobs ----

static bool Solo_Busy(int started, enum SoloJob job, enum SoloPage back)
{
	if (!started)
	{
		Solo_Notice("THE SOLO RUNTIME IS BUSY. TRY AGAIN.");
		return false;
	}
	Solo_Go(SOLO_BUSY);
	s_solo230.job = job;
	s_solo230.back = back;
	return true;
}

static void Solo_List(void)
{
	Solo_Busy(AP_Solo_ListStart(), SOLO_JOB_LIST, SOLO_HOME);
}

static const char *Solo_Begin(const char *player)
{
	const char *problem = ap_net_dial_blocked() ? "Box Author Mode is on." : AP_Solo_RuntimeProblem();
	if (problem) { return problem; }
	memset(&s_solo230, 0, sizeof(s_solo230));
	snprintf(s_solo230.ownName, sizeof(s_solo230.ownName), "%s", *player ? player : "Player");
	Solo_List();
	return NULL;
}

// ---- the new seed ----

// Imported YAML can contain a roster, private overrides and special roles.
// Leave those intact instead of replacing them with this machine's library.
static void Solo_OfferCharacters(void)
{
	if (!s_solo230.start.isPreset) { return; }
	NativeCharacterLibrary_PrepareActive(CustomCharacter_GetBaseID);
	const size_t count = NativeCharacterLibrary_ActiveCount();
	int skipped = 0;
	for (size_t i = 0; i < count; ++i)
	{
		const struct NativeCharacterMetadata *entry = NativeCharacterLibrary_GetActive(i);
		if (!entry) { continue; }
		const struct NativeCharacterMetadata *parent = NULL;
		int retail = -1;
		const bool skin = NativeCharacterLibrary_SkinParent(entry, &retail, &parent);
		if (!AP_Solo_OfferCharacter(entry->identity, entry->name, CustomCharacter_GetBaseID(entry->base),
		                            CustomCharacter_GetEngine(entry), skin ? (parent ? parent->identity : "") : NULL))
		{
			++skipped;
		}
	}
	if (skipped) { Solo_Notice("SKIPPED %d UNSUPPORTED CHARACTER ENTRIES", skipped); }
}

static void Solo_ChooseStart(void)
{
	if (!AP_Solo_StartGet(s_solo230.row[SOLO_START], &s_solo230.start)) { return; }
	if (*s_solo230.start.error)
	{
		Solo_Text("NEW SEED", s_solo230.start.error, SOLO_START);
		return;
	}
	s_solo230.players = 1;
	for (int i = 0; i < AP_SOLO_MAX_PLAYERS; i++)
	{
		s_solo230.sources[i] = s_solo230.row[SOLO_START];
		*s_solo230.names[i] = 0;
	}
	snprintf(s_solo230.names[0], SOLO_NAME, "%.63s", !s_solo230.start.isPreset && *s_solo230.start.name ? s_solo230.start.name : s_solo230.ownName);
	AP_Solo_TracksClear();
	s_solo230.rosterShortcut = s_solo230.tracksLoaded = false;
	s_solo230.row[SOLO_GROUPS] = s_solo230.row[SOLO_TRACKS] = s_solo230.row[SOLO_REVIEW] = 0;
	s_solo230.scroll[SOLO_GROUPS] = s_solo230.scroll[SOLO_TRACKS] = (struct FullScreenMenu_Scroll){0};
	Solo_Busy(AP_Solo_DescribeStart(s_solo230.start.path), SOLO_JOB_DESCRIBE, SOLO_START);
}

static int Solo_Groups(char names[][32])
{
	int count = 0;
	struct APSoloOptionInfo info;
	for (int i = 0; i < AP_Solo_OptionCount() && count < SOLO_GROUP_MAX; i++)
	{
		int known = 0;
		if (!AP_Solo_OptionGet(i, &info)) { continue; }
		while (known < count && strcmp(names[known], info.group)) { known++; }
		if (known == count) { snprintf(names[count++], 32, "%s", info.group); }
	}
	return count;
}

// The visible options of the open group. Changing one can show or hide others.
static void Solo_MapOptions(void)
{
	struct APSoloOptionInfo info;
	s_solo230.mapped = 0;
	for (int i = 0; i < AP_Solo_OptionCount() && s_solo230.mapped < SOLO_OPTION_MAX; i++)
	{
		if (AP_Solo_OptionGet(i, &info) && info.visible && !strcmp(info.group, s_solo230.group)) { s_solo230.map[s_solo230.mapped++] = i; }
	}
}

static void Solo_ShowOption(int option)
{
	s_solo230.rosterShortcut = false;
	struct APSoloOptionInfo info;
	if (!AP_Solo_OptionGet(option, &info)) { return; }
	snprintf(s_solo230.group, sizeof(s_solo230.group), "%s", info.group);
	Solo_MapOptions();
	int row = 0;
	for (int i = 0; i < s_solo230.mapped; i++) { row = s_solo230.map[i] == option ? i : row; }
	Solo_Enter(SOLO_OPTIONS, row);
	Solo_Notice("%s", info.note);
}

// Starts a job with the reviewed setup. Two players need two names.
static int Solo_Setup(enum SoloJob job)
{
	struct APSoloStartInfo sources[AP_SOLO_MAX_PLAYERS];
	const char *yamls[AP_SOLO_MAX_PLAYERS], *names[AP_SOLO_MAX_PLAYERS];
	const char *preset = s_solo230.start.isPreset ? s_solo230.start.presetId : "";
	if (job == SOLO_JOB_CHECK) { job = SOLO_JOB_POOL; }
	if (s_solo230.players == 1)
	{
		// An untouched name leaves the YAML's own, which may be made by a template.
		const bool own = !s_solo230.start.isPreset && !strncmp(s_solo230.names[0], s_solo230.start.name, SOLO_NAME - 1);
		yamls[0] = s_solo230.start.path;
		names[0] = own ? "" : s_solo230.names[0];
		if (job == SOLO_JOB_POOL) { return AP_Solo_PoolPreviewStart(yamls, names, 1, preset, 1); }
		return job == SOLO_JOB_PADS ? AP_Solo_PadPreviewStart(yamls, names, 1, preset, 1) :
		       job == SOLO_JOB_SAVE_YAML ? AP_Solo_SaveRoomYamlStart(yamls[0], names[0], preset, 1) :
		                                   AP_Solo_GenerateStart(yamls[0], names[0], preset, 1);
	}
	for (int i = 0; i < s_solo230.players; i++)
	{
		if (!AP_Solo_StartGet(s_solo230.sources[i], &sources[i])) { return 0; }
		yamls[i] = sources[i].path;
		names[i] = s_solo230.names[i];
	}
	if (job == SOLO_JOB_POOL) { return AP_Solo_PoolPreviewStart(yamls, names, s_solo230.players, "", 1); }
	return job == SOLO_JOB_PADS ? AP_Solo_PadPreviewStart(yamls, names, s_solo230.players, "", 1) :
	                              AP_Solo_PlayersStart(job == SOLO_JOB_SAVE_YAML, yamls, names, s_solo230.players, 1);
}

static bool Solo_NamesReady(void)
{
	struct APSoloStartInfo source;
	if (s_solo230.players > 1 && s_solo230.start.isPreset &&
	    (AP_Solo_OptionItemOnCount(AP_Solo_OptionIndex("custom_racers")) ||
	     AP_Solo_OptionItemOnCount(AP_Solo_OptionIndex("skin_unlocks"))))
	{
		for (int i = 0; i < s_solo230.players; ++i)
		{
			if (!AP_Solo_StartGet(s_solo230.sources[i], &source) || !source.isPreset)
			{
				Solo_Notice("PICK PRESETS FOR ALL PLAYERS OR CLEAR THE CUSTOM ROSTER.");
				return false;
			}
		}
	}
	for (int i = 0; i < s_solo230.players; i++)
	{
		bool usable = *s_solo230.names[i] != 0;
		for (int j = 0; j < i; j++) { usable = usable && strcmp(s_solo230.names[i], s_solo230.names[j]); }
		if (usable) { continue; }
		Solo_Notice("PLAYER %d NEEDS A NAME OF ITS OWN", i + 1);
		return false;
	}
	return true;
}

static int Solo_RosterCount(const char *name)
{
	const int option = AP_Solo_OptionIndex(name);
	return option < 0 ? 0 : AP_Solo_OptionItemOnCount(option);
}

static void Solo_Roster(void)
{
	int index = AP_Solo_OptionIndex("custom_racers");
	if (index < 0 || (!Solo_RosterCount("custom_racers") && Solo_RosterCount("skin_unlocks")))
	{
		index = AP_Solo_OptionIndex("skin_unlocks");
	}
	if (index < 0)
	{
		Solo_Text("CUSTOM ROSTER", "No compatible racers or skins found. Enable them in Custom Content and reopen Play Solo.", s_solo230.page);
		return;
	}
	Solo_ShowOption(index);
	s_solo230.rosterShortcut = true;
}

// Keep player names, local settings, and edits when revisiting this page.
static void Solo_Review(enum SoloPage back)
{
	s_solo230.reviewBack = back;
	Solo_Enter(SOLO_REVIEW, 0);
}

static void Solo_ScanTracks(enum SoloPage back, bool edit)
{
	if (AP_Solo_OptionsBlocked() >= 0) { Solo_ShowOption(AP_Solo_OptionsBlocked()); return; }
	s_solo230.tracksBack = back;
	s_solo230.editingTracks = edit;
	Solo_Busy(AP_Solo_TracksStart(s_solo230.start.path), SOLO_JOB_TRACKS, back);
}

static bool Solo_TrackRequirements(void)
{
	const int minimum = AP_Solo_TrackMinimum();
	if (minimum <= 0 || AP_Solo_TracksPicked() >= minimum) { return true; }
	if (AP_Solo_TrackEligible() < minimum)
	{
		Solo_Notice("%d OF %d TRACKS READY. SET LAPS OR INSTALL MORE IN CUSTOM CONTENT.", AP_Solo_TrackEligible(), minimum);
	}
	else { Solo_Notice("CHOOSE AT LEAST %d TRACKS. %d SELECTED.", minimum, AP_Solo_TracksPicked()); }
	return false;
}

static void Solo_TracksLoaded(void)
{
	s_solo230.tracksLoaded = true;
	if (!AP_Solo_TrackCount() && s_solo230.editingTracks && s_solo230.tracksBack == SOLO_PRESET)
	{
		Solo_Text("TRACK LIBRARY", "No installed tracks found. Add tracks in Custom Content and reopen Play Solo.", SOLO_PRESET);
		return;
	}
	if (AP_Solo_TracksPicked() < AP_Solo_TrackMinimum() || (AP_Solo_TrackCount() && s_solo230.editingTracks))
	{
		if (!AP_Solo_TrackCount())
		{
			Solo_Go(s_solo230.tracksBack);
			Solo_TrackRequirements();
			return;
		}
		Solo_Go(SOLO_TRACKS);
		Solo_TrackRequirements();
		return;
	}
	Solo_Review(s_solo230.tracksBack);
}

// A custom roster can add progression items. Check the actual edited setup
// for every player before generating or exporting. Never silently drop racers.
static void Solo_Submit(enum SoloJob job)
{
	if (!Solo_NamesReady()) { return; }
	if (s_solo230.start.isPreset && (Solo_RosterCount("custom_racers") || Solo_RosterCount("skin_unlocks")))
	{
		s_solo230.afterCheck = job;
		job = SOLO_JOB_CHECK;
	}
	Solo_Busy(Solo_Setup(job), job, SOLO_REVIEW);
}

static void Solo_CheckDone(void)
{
	for (int i = 0; i < s_solo230.players; i++)
	{
		const int shortage = AP_Solo_PoolShortfall(i, s_solo230.players);
		if (shortage < 0)
		{
			char text[640];
			AP_Solo_PoolPreviewResult(i, s_solo230.players, text, sizeof(text));
			AP_Solo_JobClear();
			Solo_Text("CHECK ROSTER", text, SOLO_REVIEW);
			return;
		}
		if (shortage > 0)
		{
			s_solo230.shortage = shortage;
			s_solo230.shortagePlayer = i + 1;
			AP_Solo_JobClear();
			Solo_Enter(SOLO_SPACE, 0);
			return;
		}
	}
	AP_Solo_JobClear();
	Solo_Go(SOLO_REVIEW);
	Solo_Busy(Solo_Setup(s_solo230.afterCheck), s_solo230.afterCheck, SOLO_REVIEW);
}

static void Solo_PreviewPage(int player)
{
	char text[640], title[48];
	const bool pool = s_solo230.job == SOLO_JOB_POOL;
	if (pool) { AP_Solo_PoolPreviewResult(player, s_solo230.players, text, sizeof(text)); }
	else { AP_Solo_PadPreviewResult(player, s_solo230.players, text, sizeof(text)); }
	snprintf(title, sizeof(title), s_solo230.players > 1 ? "%s  PLAYER %d" : "%s", pool ? "ITEMS AND LOCATIONS" : "WARP PADS", player + 1);
	Solo_Text(title, text, SOLO_REVIEW);
	s_solo230.previewPlayer = player + 1;
}

static void Solo_FilesPage(void)
{
	static struct APSoloPreview preview; // 132 rows
	const int state = AP_Solo_PreviewPoll(&preview);
	if (!state) { return; }
	if (state < 0) { Solo_Text("ROOM TRACKS", "The tracks of this room could not be checked.", SOLO_ROOM); return; }
	Solo_Text("ROOM TRACKS", preview.count ? "" : "No custom tracks listed. This Seed checks the final room.", SOLO_ROOM);
	for (int i = 0; i < preview.count; i++)
	{
		char line[AP_SOLO_TEXT + 24];
		const struct APSoloPreviewRow *row = &preview.rows[i];
		snprintf(line, sizeof(line), "%s: %s", row->mainMissing ? "MISSING" : row->relicMissing ? "NO RELIC FILE" : "READY", row->name);
		Solo_AddLine(line, SOLO_LINE - 1);
	}
}

static void Solo_JobDone(void)
{
	const enum SoloJob job = s_solo230.job;
	if (job == SOLO_JOB_CHECK) { Solo_CheckDone(); return; }
	if (job == SOLO_JOB_PADS || job == SOLO_JOB_POOL) { Solo_PreviewPage(0); return; }
	char text[1200] = "";
	if (job == SOLO_JOB_SAVE_YAML) { snprintf(text, sizeof(text), "Saved for a hosted room:\n%s", AP_Solo_JobResultYaml()); }
	if (job == SOLO_JOB_GENERATE || job == SOLO_JOB_REGENERATE || job == SOLO_JOB_IMPORT_ROOM)
	{
		snprintf(s_solo230.openRoom, sizeof(s_solo230.openRoom), "%s", AP_Solo_JobResultRoom());
	}
	AP_Solo_JobClear();
	switch (job)
	{
	case SOLO_JOB_LIST:
		Solo_Go(SOLO_HOME);
		for (int i = 0; *s_solo230.openRoom && i < AP_Solo_RoomCount(); i++)
		{
			if (!AP_Solo_RoomGet(i, &s_solo230.room) || strcmp(s_solo230.room.roomId, s_solo230.openRoom)) { continue; }
			s_solo230.row[SOLO_HOME] = (s16)(i + 1);
			Solo_Enter(SOLO_ROOM, 0);
			break;
		}
		*s_solo230.openRoom = 0;
		break;
	case SOLO_JOB_DESCRIBE:
		Solo_Enter(s_solo230.start.isPreset ? SOLO_PRESET : SOLO_GROUPS, 0);
		s_solo230.lineCount = 0;
		if (s_solo230.start.isPreset)
		{
			const struct APSoloStartInfo *start = &s_solo230.start;
			Solo_Wrap(*start->detail ? start->detail : start->summary);
			Solo_Wrap(start->requirements);
			s_solo230.detailCount = s_solo230.lineCount < 5 ? s_solo230.lineCount : 5;
			memcpy(s_solo230.details, s_solo230.lines, sizeof(s_solo230.details));
		}
		Solo_OfferCharacters();
		break;
	case SOLO_JOB_TRACKS: Solo_TracksLoaded(); break;
	case SOLO_JOB_SAVE_YAML: Solo_Text("YAML SAVED", text, SOLO_REVIEW); break;
	default: Solo_List(); break;
	}
}

static void Solo_JobFailed(void)
{
	char text[1024];
	const int option = *AP_Solo_JobErrorOption() ? AP_Solo_OptionIndex(AP_Solo_JobErrorOption()) : -1;
	snprintf(text, sizeof(text), "%s", AP_Solo_JobErrorText());
	AP_Solo_JobClear();
	*s_solo230.openRoom = 0;
	// The page behind the message is the option that was refused.
	if (option >= 0 && s_solo230.back == SOLO_REVIEW)
	{
		Solo_ShowOption(option);
		s_solo230.back = SOLO_OPTIONS;
	}
	Solo_Text("PLAY SOLO", text, s_solo230.back);
}

static void Solo_BusyPage(u32 tapped)
{
	if (s_solo230.job == SOLO_JOB_FILES) { Solo_FilesPage(); return; }
	const int state = AP_Solo_JobState();
	if (state == AP_SOLO_JOB_FAILED) { Solo_JobFailed(); return; }
	if (state != AP_SOLO_JOB_RUNNING) { Solo_JobDone(); return; }
	if (s_solo230.job != SOLO_JOB_LIST && FullScreenMenu_Back(tapped))
	{
		AP_Solo_JobCancel();
		Solo_Go(s_solo230.back);
	}
}

// ---- rows ----

struct SoloRow { char label[160], value[160]; bool enabled; int color; };

static int Solo_RoomPlayers(void) { return s_solo230.room.playerCount > 1 ? s_solo230.room.playerCount : 1; }

static int Solo_Rows(enum SoloPage page)
{
	char groups[SOLO_GROUP_MAX][32];
	switch (page)
	{
	case SOLO_HOME: return AP_Solo_RoomCount() + 3;
	case SOLO_ROOM: return Solo_RoomPlayers() + SOLO_ROOM_ACTIONS + SOLO_ROOM_FACTS;
	case SOLO_START: return AP_Solo_StartCount();
	case SOLO_PRESET: return SOLO_P_COUNT;
	case SOLO_SPACE: return 3;
	case SOLO_GROUPS: return Solo_Groups(groups) + 1;
	case SOLO_OPTIONS: return s_solo230.mapped;
	case SOLO_ITEMS: return AP_Solo_OptionItemCount(s_solo230.option);
	case SOLO_TRACKS: return AP_Solo_TrackCount() + 1;
	case SOLO_REVIEW: return s_solo230.players * (s_solo230.players > 1 ? 2 : 1) + 6;
	case SOLO_TEXT: return s_solo230.lineCount;
	default: return 1;
	}
}

static void Solo_RoomRow(int row, struct SoloRow *r)
{
	const struct APSoloRoomInfo *room = &s_solo230.room;
	const int players = Solo_RoomPlayers();
	if (row < players)
	{
		const char *name = room->playerCount > 1 ? room->players[row].name : room->slot;
		const int done = room->playerCount > 1 ? room->players[row].checksDone : room->checksDone;
		const int total = room->playerCount > 1 ? room->players[row].checksTotal : room->checksTotal;
		snprintf(r->label, sizeof(r->label), "PLAY AS %s", name);
		if (done >= 0) { snprintf(r->value, sizeof(r->value), "%d/%d", done, total); }
		return;
	}
	row -= players;
	switch (row)
	{
	case 0: strcpy(r->label, "NEW SEED, SAME SETTINGS"); r->enabled = !*room->regenerationProblem; break;
	case 1: strcpy(r->label, "CHECK ITS TRACKS"); break;
	case 2: strcpy(r->label, s_solo230.deleting ? "PRESS AGAIN TO DELETE" : "DELETE"); break;
	case 3: strcpy(r->label, "SEED"); snprintf(r->value, sizeof(r->value), "%s", room->seedName); break;
	case 4: strcpy(r->label, "MADE"); snprintf(r->value, sizeof(r->value), "%s", room->created); break;
	case 5: strcpy(r->label, "FROM"); snprintf(r->value, sizeof(r->value), "%s", room->source); break;
	case 6:
		strcpy(r->label, "WORLD VERSION");
		snprintf(r->value, sizeof(r->value), "%s", room->worldVersion);
		r->color = room->versionMatches ? WHITE : RED;
		break;
	}
}

static void Solo_GroupRow(int row, struct SoloRow *r)
{
	char groups[SOLO_GROUP_MAX][32];
	const int count = Solo_Groups(groups);
	if (row >= count) { strcpy(r->label, "CONTINUE"); return; }
	int shown = 0, changed = 0, blocked = 0;
	struct APSoloOptionInfo info;
	for (int i = 0; i < AP_Solo_OptionCount(); i++)
	{
		if (!AP_Solo_OptionGet(i, &info) || strcmp(info.group, groups[row])) { continue; }
		blocked += info.blocked;
		shown += info.visible;
		changed += info.visible && info.changed;
	}
	snprintf(r->label, sizeof(r->label), "%s", groups[row]);
	snprintf(r->value, sizeof(r->value), blocked ? "%d TO FIX" : changed ? "%d CHANGED" : "%d", blocked ? blocked : changed ? changed : shown);
	r->color = blocked ? RED : WHITE;
	r->enabled = shown > 0;
}

static void Solo_TrackRow(int row, struct SoloRow *r)
{
	static const char *const picks[] = {"-", "IN POOL", "OWN PAD"};
	struct APSoloTrackInfo track;
	if (!AP_Solo_TrackGet(row, &track))
	{
		strcpy(r->label, s_solo230.editingTracks && s_solo230.tracksBack == SOLO_PRESET ? "DONE" : "CONTINUE");
		snprintf(r->value, sizeof(r->value), "%d SELECTED", AP_Solo_TracksPicked());
		return;
	}
	snprintf(r->label, sizeof(r->label), "%s", track.title);
	if (track.needsLaps)
	{
		snprintf(r->value, sizeof(r->value), "< %d LAP%s >", track.laps, track.laps == 1 ? "" : "S");
		r->color = RED;
	}
	else
	{
		r->enabled = *track.modes || track.pick;
		snprintf(r->value, sizeof(r->value), "%s", *track.modes ? picks[(unsigned)track.pick < len(picks) ? track.pick : 0] : "NO PAD RACES");
	}
}

// Asterisks are Cross icons in DecalFont. One X per typed character gives
// feedback without copying any part of the password into the display buffer.
static void APUI_Password(char *out, size_t capacity, const char *input)
{
	size_t used = 0;
	for (const unsigned char *p = (const unsigned char *)input; *p && used + 1 < capacity; ++p)
	{
		if ((*p & 0xc0) != 0x80) { out[used++] = 'X'; }
	}
	if (capacity) { out[used] = 0; }
}

// The review's rows: each player, then the rest.
enum SoloReviewRow { SOLO_R_NAME, SOLO_R_SOURCE, SOLO_R_PLAYERS, SOLO_R_PASSWORD, SOLO_R_PADS, SOLO_R_POOL, SOLO_R_YAML, SOLO_R_GENERATE };
static enum SoloReviewRow Solo_ReviewRow(int row, int *player)
{
	const int each = s_solo230.players > 1 ? 2 : 1;
	*player = row / each;
	if (*player < s_solo230.players) { return row % each ? SOLO_R_SOURCE : SOLO_R_NAME; }
	return SOLO_R_PLAYERS + (row - s_solo230.players * each);
}

static void Solo_ReviewRowText(int row, struct SoloRow *r)
{
	int player;
	struct APSoloStartInfo source;
	switch (Solo_ReviewRow(row, &player))
	{
	case SOLO_R_NAME:
		snprintf(r->label, sizeof(r->label), s_solo230.players > 1 ? "PLAYER %d" : "PLAYER", player + 1);
		snprintf(r->value, sizeof(r->value), "%s", *s_solo230.names[player] ? s_solo230.names[player] : "ENTER A NAME");
		break;
	case SOLO_R_SOURCE:
		strcpy(r->label, "  SETTINGS");
		if (AP_Solo_StartGet(s_solo230.sources[player], &source)) { snprintf(r->value, sizeof(r->value), "< %.150s >", source.label); }
		break;
	case SOLO_R_PLAYERS: strcpy(r->label, "LOCAL PLAYERS"); snprintf(r->value, sizeof(r->value), "< %d >", s_solo230.players); break;
	case SOLO_R_PASSWORD: strcpy(r->label, "PASSWORD"); strcpy(r->value, *s_solo230.password ? "SET" : "NONE"); break;
	case SOLO_R_PADS: strcpy(r->label, "PREVIEW WARP PADS"); break;
	case SOLO_R_POOL: strcpy(r->label, "COUNT ITEMS AND LOCATIONS"); break;
	case SOLO_R_YAML: strcpy(r->label, "SAVE YAML FOR A HOSTED ROOM"); break;
	case SOLO_R_GENERATE: strcpy(r->label, "GENERATE"); break;
	}
}

static int Solo_CategoryColor(const char *category)
{
	if (!strcmp(category, "Core")) { return LIGHT_GREEN; }
	if (!strcmp(category, "Special")) { return POLAR_CYAN; }
	if (!strcmp(category, "Expert")) { return ORANGE; }
	return WHITE;
}

static void Solo_PresetRow(int row, struct SoloRow *r)
{
	switch (row)
	{
	case SOLO_P_PLAY:
		strcpy(r->label, "PLAY");
		snprintf(r->value, sizeof(r->value), "%.63s", s_solo230.names[0]);
		r->color = LIGHT_GREEN;
		break;
	case SOLO_P_CUSTOMIZE: strcpy(r->label, "CUSTOMIZE"); break;
	case SOLO_P_LIBRARY:
		strcpy(r->label, "TRACK LIBRARY");
		if (s_solo230.tracksLoaded) { snprintf(r->value, sizeof(r->value), "%d SELECTED", AP_Solo_TracksPicked()); }
		else { strcpy(r->value, "CHOOSE TRACKS"); }
		break;
	case SOLO_P_ROSTER:
	{
		const int racers = Solo_RosterCount("custom_racers");
		const int skins = Solo_RosterCount("skin_unlocks");
		strcpy(r->label, "CUSTOM ROSTER");
		snprintf(r->value, sizeof(r->value), "%d RACER%s  %d SKIN%s", racers, racers == 1 ? "" : "S", skins, skins == 1 ? "" : "S");
		break;
	}
	}
}

static void Solo_RowText(int row, struct SoloRow *r)
{
	struct APSoloRoomInfo room;
	struct APSoloStartInfo start;
	struct APSoloOptionInfo option;
	struct APSoloItemInfo item;
	switch (s_solo230.page)
	{
	case SOLO_HOME:
		if (row == 0) { strcpy(r->label, "NEW SEED"); }
		else if (AP_Solo_RoomGet(row - 1, &room))
		{
			snprintf(r->label, sizeof(r->label), "%s  %s", room.playerCount > 1 ? "CO-OP" : room.slot, room.created);
			if (room.done) { strcpy(r->value, "DONE"); }
			else if (room.checksDone >= 0) { snprintf(r->value, sizeof(r->value), "%d/%d", room.checksDone, room.checksTotal); }
		}
		else { strcpy(r->label, row == AP_Solo_RoomCount() + 1 ? "IMPORT A ROOM FILE" : "IMPORT A YAML"); }
		break;
	case SOLO_ROOM: Solo_RoomRow(row, r); break;
	case SOLO_START:
		if (!AP_Solo_StartGet(row, &start)) { break; }
		snprintf(r->label, sizeof(r->label), "%s", start.label);
		if (*start.error) { strcpy(r->value, "CANNOT BE USED"); r->color = RED; }
		else if (start.isPreset)
		{
			strcpy(r->value, *start.category ? start.category : "PRESET");
			r->color = Solo_CategoryColor(start.category);
		}
		else { strcpy(r->value, "YAML"); }
		break;
	case SOLO_PRESET: Solo_PresetRow(row, r); break;
	case SOLO_SPACE:
		if (row == 0) { strcpy(r->label, "REDUCE CUSTOM ROSTER"); }
		else if (row == 1) { strcpy(r->label, "ADD CHECKS IN OPTIONS"); }
		else { strcpy(r->label, "RETURN TO REVIEW"); }
		break;
	case SOLO_GROUPS: Solo_GroupRow(row, r); break;
	case SOLO_OPTIONS:
		if (!AP_Solo_OptionGet(s_solo230.map[row], &option)) { break; }
		snprintf(r->label, sizeof(r->label), "%s", option.label);
		snprintf(r->value, sizeof(r->value), "%s", option.value);
		r->enabled = !option.forced;
		r->color = option.blocked ? RED : WHITE;
		break;
	case SOLO_ITEMS:
		if (!AP_Solo_OptionGet(s_solo230.option, &option) || !AP_Solo_OptionItemGet(s_solo230.option, row, &item)) { break; }
		snprintf(r->label, sizeof(r->label), "%.159s", item.label);
		if (option.kind == AP_SOLO_OPT_WEIGHTS) { snprintf(r->value, sizeof(r->value), "< %d >", item.weight); }
		else { strcpy(r->value, item.on ? "ON" : "OFF"); }
		break;
	case SOLO_TRACKS: Solo_TrackRow(row, r); break;
	case SOLO_REVIEW: Solo_ReviewRowText(row, r); break;
	case SOLO_TEXT: snprintf(r->label, sizeof(r->label), "%s", s_solo230.lines[row]); break;
	case SOLO_BUSY: snprintf(r->label, sizeof(r->label), "%s", s_solo230.job == SOLO_JOB_FILES ? "Checking installed files" : AP_Solo_JobPhase()); break;
	default: break;
	}
}

static void Solo_DrawRow(const void *context, int row, int y, bool selected, u32 *ot)
{
	(void)context;
	enum { GAP = 12, INNER = SOLO_WIDTH };
	struct SoloRow r = {.enabled = true, .color = WHITE};
	char label[160], value[160];
	Solo_RowText(row, &r);
	const bool editing = selected && s_solo230.editing;
	int player;
	if (editing && s_solo230.page == SOLO_REVIEW && Solo_ReviewRow(row, &player) == SOLO_R_PASSWORD)
	{
		APUI_Password(value, sizeof(value), NativeTextEdit_Value());
	}
	else { ContentText_Copy(value, sizeof(value), editing ? NativeTextEdit_Value() : r.value); }
	ContentText_Copy(label, sizeof(label), r.label);
	if (editing) { FullScreenMenu_DrawEditableValue(value, INNER / 2, y, ot); }
	else if (*value)
	{
		// The value gets half the row, or all that a short label leaves. A long value of the selected row scrolls.
		const int beside = INNER - GAP - DecalFont_GetLineWidth(label, FONT_SMALL);
		const int space = beside > INNER / 2 ? beside : INNER / 2;
		if (selected) { ContentText_Scroll(value, space, FONT_SMALL, sdata->frameCounter); }
		else { ContentText_Trim(value, space, FONT_SMALL); }
		FullScreenMenu_DrawValueTextColored(value, y, JUSTIFY_RIGHT | r.color, ot);
	}
	const int room = *value ? INNER - GAP - DecalFont_GetLineWidth(value, FONT_SMALL) : INNER;
	if (selected) { ContentText_Scroll(label, room, FONT_SMALL, sdata->frameCounter); }
	else { ContentText_Trim(label, room, FONT_SMALL); }
	FullScreenMenu_DrawRowLabelEnabled(label, r.enabled, y, ot);
}

static const char *Solo_Title(void)
{
	static const char *const titles[SOLO_PAGES] = {"PLAY SOLO", "SOLO ROOM", "NEW SEED", "OPTIONS", s_solo230.group, NULL, "CUSTOM TRACKS", "REVIEW", s_solo230.title, "PLAY SOLO"};
	static char safe[64];
	struct APSoloOptionInfo option;
	const char *title = titles[s_solo230.page];
	if (s_solo230.page == SOLO_PRESET) { title = s_solo230.start.label; }
	if (s_solo230.page == SOLO_SPACE) { title = "MORE LOCATIONS NEEDED"; }
	if (s_solo230.page == SOLO_TRACKS && AP_Solo_TrackMinimum() > 0)
	{
		snprintf(safe, sizeof(safe), "TRACKS  %d PICKED  MIN %d", AP_Solo_TracksPicked(), AP_Solo_TrackMinimum());
		return safe;
	}
	if (s_solo230.page == SOLO_ITEMS && AP_Solo_OptionGet(s_solo230.option, &option)) { title = option.label; }
	ContentText_Fit(safe, sizeof(safe), title, FULLSCREEN_MENU_CONTENT_W - 2 * FULLSCREEN_MENU_ROW_PADDING, FONT_BIG);
	return safe;
}

static const char *Solo_Help(void)
{
	static char help[320];
	const int row = s_solo230.row[s_solo230.page];
	struct APSoloStartInfo start;
	struct APSoloOptionInfo option;
	struct APSoloTrackInfo track;
	char title[AP_SOLO_TEXT], author[AP_SOLO_TEXT];
	if (s_solo230.editing) { return "* ACCEPT  ^ CANCEL  ENTER/ESC"; }
	if (s_solo230.picking) { return "CHOOSE A FILE    ^ STOP WAITING"; }
	if (*s_solo230.notice) { return s_solo230.notice; }
	switch (s_solo230.page)
	{
	case SOLO_ROOM:
		if (row == Solo_RoomPlayers() && *s_solo230.room.regenerationProblem) { return s_solo230.room.regenerationProblem; }
		if (!s_solo230.room.versionMatches) { return "MADE WITH ANOTHER WORLD VERSION. IT MAY NOT START.  * SELECT  ^ BACK"; }
		return "* SELECT  ^ BACK";
	case SOLO_START:
		if (!AP_Solo_StartGet(row, &start) || !*start.summary) { return "* CHOOSE  ^ BACK"; }
		snprintf(help, sizeof(help), "%s   * CHOOSE  ^ BACK", start.summary);
		return help;
	case SOLO_PRESET:
		if (row == SOLO_P_PLAY) { return "* REVIEW PLAYERS AND GENERATE  ^ BACK"; }
		if (row == SOLO_P_CUSTOMIZE) { return "* EDIT PRESET SETTINGS  ^ BACK"; }
		if (row == SOLO_P_LIBRARY) { return "* CHOOSE INSTALLED TRACKS  ^ BACK"; }
		return "* EDIT RACERS AND SKINS  ^ BACK";
	case SOLO_SPACE: return "* SELECT  ^ REVIEW";
	case SOLO_OPTIONS:
		if (row >= s_solo230.mapped || !AP_Solo_OptionGet(s_solo230.map[row], &option)) { return "^ BACK"; }
		snprintf(help, sizeof(help), "%s%s%s  [ WHAT IT DOES  ^ BACK", option.note, *option.note ? "   " : "",
		         option.kind == AP_SOLO_OPT_SET || option.kind == AP_SOLO_OPT_WEIGHTS ? "* OPEN" : "LEFT/RIGHT CHANGE");
		return help;
	case SOLO_ITEMS:
		AP_Solo_OptionGet(s_solo230.option, &option);
		return option.kind == AP_SOLO_OPT_WEIGHTS ? "LEFT/RIGHT CHANGE  [ DEFAULT  ^ BACK" : "* ON OR OFF  ^ BACK";
	case SOLO_TRACKS:
		if (!AP_Solo_TrackGet(row, &track)) { return "* ACCEPT SELECTION  ^ BACK"; }
		if (track.needsLaps) { return "PICK ITS LAPS ONCE, THEN PRESS *   ^ BACK"; }
		if (!*track.modes && *track.modeReason)
		{
			snprintf(help, sizeof(help), "%s   ^ BACK", track.modeReason);
			return help;
		}
		ContentText_Copy(title, sizeof(title), track.title);
		ContentText_Copy(author, sizeof(author), *track.author ? track.author : "UNKNOWN");
		snprintf(help, sizeof(help), "%s %s BY %s   %s   * CHANGE  ^ BACK", title, track.revision, author, *track.modes ? track.modes : "TIME TRIAL ONLY");
		return help;
	case SOLO_REVIEW:
		if (s_solo230.players > 1 && row < s_solo230.players * 2 && row % 2)
		{
			return "TRACK EDITS APPLY TO MATCHING SETTINGS ONLY.  LEFT/RIGHT CHANGE";
		}
		return "* SELECT  LEFT/RIGHT CHANGE  ^ BACK";
	case SOLO_TEXT: return s_solo230.previewPlayer && s_solo230.players > 1 ? "LEFT/RIGHT PLAYER  ^ BACK" : "^ BACK";
	case SOLO_BUSY: return s_solo230.job == SOLO_JOB_LIST || s_solo230.job == SOLO_JOB_FILES ? "PLEASE WAIT" : "^ CANCEL";
	default: return "* SELECT  ^ BACK";
	}
}

// ---- input ----

static void Solo_BackPage(void)
{
	static const enum SoloPage back[SOLO_PAGES] = {[SOLO_ROOM] = SOLO_HOME, [SOLO_START] = SOLO_HOME, [SOLO_GROUPS] = SOLO_START,
	                                               [SOLO_OPTIONS] = SOLO_GROUPS, [SOLO_ITEMS] = SOLO_OPTIONS, [SOLO_TRACKS] = SOLO_GROUPS};
	enum SoloPage to = back[s_solo230.page];
	if (s_solo230.page == SOLO_PRESET) { to = SOLO_START; }
	if (s_solo230.page == SOLO_GROUPS && s_solo230.start.isPreset) { to = SOLO_PRESET; }
	if (s_solo230.page == SOLO_TRACKS) { to = s_solo230.tracksBack; }
	if (s_solo230.page == SOLO_REVIEW) { to = s_solo230.reviewBack; }
	if (s_solo230.page == SOLO_SPACE) { to = SOLO_REVIEW; }
	if (s_solo230.page == SOLO_OPTIONS && s_solo230.rosterShortcut)
	{
		s_solo230.rosterShortcut = false;
		to = SOLO_PRESET;
	}
	if (s_solo230.page == SOLO_TEXT) { to = s_solo230.back; }
	if (s_solo230.previewPlayer) { AP_Solo_JobClear(); s_solo230.previewPlayer = 0; }
	Solo_Go(to);
}

static enum SoloResult Solo_RoomConfirm(int row)
{
	const int players = Solo_RoomPlayers();
	if (row < players)
	{
		snprintf(s_solo230.play, sizeof(s_solo230.play), "%s", s_solo230.room.roomId);
		snprintf(s_solo230.playAs, sizeof(s_solo230.playAs), "%.63s", s_solo230.room.playerCount > 1 ? s_solo230.room.players[row].name : s_solo230.room.slot);
		return SOLO_PLAY;
	}
	row -= players;
	if (row == 0) { Solo_Busy(AP_Solo_RegenerateStart(s_solo230.room.roomId), SOLO_JOB_REGENERATE, SOLO_ROOM); }
	else if (row == 1)
	{
		if (AP_Solo_PreviewStart(s_solo230.room.roomId)) { Solo_Busy(1, SOLO_JOB_FILES, SOLO_ROOM); }
		else { Solo_Notice("THE TRACKS CANNOT BE CHECKED NOW"); }
	}
	else if (row == 2)
	{
		if (!s_solo230.deleting) { s_solo230.deleting = true; }
		else if (ArchipelagoSolo_UnreadableSlot() >= 0)
		{
			s_solo230.deleting = false;
			Solo_Notice("AN AP SLOT CANNOT BE READ. IT MAY PLAY THIS ROOM.");
		}
		else if (ArchipelagoSolo_FindSlot(s_solo230.room.roomId, NULL) >= 0)
		{
			s_solo230.deleting = false;
			Solo_Notice("AN AP SLOT STILL PLAYS THIS ROOM. CLEAR IT FIRST.");
		}
		else if (AP_Solo_RoomDelete(s_solo230.room.roomId)) { Solo_List(); }
		else { Solo_Text("PLAY SOLO", "This room is in use or could not be deleted.", SOLO_ROOM); }
	}
	return SOLO_STAY;
}

static void Solo_OptionInput(u32 tapped, u32 held, int row)
{
	struct APSoloOptionInfo info;
	if (row >= s_solo230.mapped || !AP_Solo_OptionGet(s_solo230.map[row], &info)) { return; }
	const u32 step = tapped | FullScreenMenu_HeldRepeat(held, BTN_LEFT | BTN_RIGHT);
	if (tapped & BTN_SQUARE)
	{
		const char *help = AP_Solo_OptionHelp(s_solo230.map[row]);
		Solo_Text(info.label, *help ? help : "No description.", SOLO_OPTIONS);
	}
	else if (info.forced) { return; }
	else if (info.kind == AP_SOLO_OPT_SET || info.kind == AP_SOLO_OPT_WEIGHTS)
	{
		if (!FullScreenMenu_Confirm(tapped)) { return; }
		s_solo230.option = s_solo230.map[row];
		Solo_Enter(SOLO_ITEMS, 0);
	}
	else if (step & (BTN_LEFT | BTN_RIGHT))
	{
		FullScreenMenu_PlayMoveSound();
		AP_Solo_OptionStep(s_solo230.map[row], step & BTN_RIGHT ? 1 : -1);
		*s_solo230.notice = 0;
		const int option = s_solo230.map[row];
		Solo_MapOptions();
		for (int i = 0; i < s_solo230.mapped; i++)
		{
			if (s_solo230.map[i] == option) { s_solo230.row[SOLO_OPTIONS] = (s16)i; }
		}
	}
}

static void Solo_ItemInput(u32 tapped, u32 held, int row)
{
	struct APSoloOptionInfo info;
	if (!AP_Solo_OptionGet(s_solo230.option, &info)) { return; }
	const u32 step = tapped | FullScreenMenu_HeldRepeat(held, BTN_LEFT | BTN_RIGHT);
	if (info.kind != AP_SOLO_OPT_WEIGHTS)
	{
		if (FullScreenMenu_Confirm(tapped) || (tapped & (BTN_LEFT | BTN_RIGHT))) { AP_Solo_OptionItemToggle(s_solo230.option, row); }
	}
	else if (tapped & BTN_SQUARE) { AP_Solo_OptionItemReset(s_solo230.option, row); }
	else if (step & (BTN_LEFT | BTN_RIGHT)) { AP_Solo_OptionItemStep(s_solo230.option, row, step & BTN_RIGHT ? 1 : -1); }
}

static void Solo_TrackInput(u32 tapped, int row)
{
	struct APSoloTrackInfo track;
	const int direction = tapped & BTN_RIGHT ? 1 : tapped & BTN_LEFT ? -1 : 0;
	const bool confirm = FullScreenMenu_Confirm(tapped);
	if (!AP_Solo_TrackGet(row, &track))
	{
		if (confirm && s_solo230.editingTracks && s_solo230.tracksBack == SOLO_PRESET) { Solo_Go(SOLO_PRESET); }
		else if (confirm && Solo_TrackRequirements()) { Solo_Review(SOLO_TRACKS); }
	}
	else if (track.needsLaps)
	{
		if (direction) { AP_Solo_TrackStepLaps(row, direction); }
		// Its races are measured again, now that it has laps.
		else if (confirm && AP_Solo_TrackKeepLaps(row)) { Solo_Busy(AP_Solo_TracksStart(s_solo230.start.path), SOLO_JOB_TRACKS, s_solo230.tracksBack); }
		else if (confirm) { Solo_Notice("COULD NOT KEEP ITS LAPS"); }
	}
	else if (direction || confirm)
	{
		// Off, in the pool, its own pad: one step back is two forward.
		for (int i = direction < 0 ? 2 : 1; i; i--) { AP_Solo_TrackCycle(row); }
		if (direction) { FullScreenMenu_PlayMoveSound(); }
	}
}

static void Solo_ReviewInput(u32 tapped, int row)
{
	int player;
	const enum SoloReviewRow kind = Solo_ReviewRow(row, &player);
	const int direction = tapped & BTN_RIGHT ? 1 : tapped & BTN_LEFT ? -1 : 0;
	if (direction)
	{
		*s_solo230.notice = 0;
		if (kind == SOLO_R_PLAYERS && s_solo230.players + direction >= 1 && s_solo230.players + direction <= AP_SOLO_MAX_PLAYERS)
		{
			s_solo230.players += direction;
			if (s_solo230.players == 1) { s_solo230.sources[0] = s_solo230.row[SOLO_START]; }
			// Stay on this row while rows appear above it.
			s_solo230.row[SOLO_REVIEW] = (s16)(s_solo230.players * (s_solo230.players > 1 ? 2 : 1));
			FullScreenMenu_PlayMoveSound();
		}
		if (kind == SOLO_R_SOURCE)
		{
			const int count = AP_Solo_StartCount();
			struct APSoloStartInfo source;
			int index = s_solo230.sources[player];
			do { index = (index + direction + count) % count; }
			while (index != s_solo230.sources[player] && (!AP_Solo_StartGet(index, &source) || *source.error));
			s_solo230.sources[player] = index;
			FullScreenMenu_PlayMoveSound();
		}
		return;
	}
	if (!FullScreenMenu_Confirm(tapped)) { return; }
	*s_solo230.notice = 0;
	switch (kind)
	{
	case SOLO_R_NAME: s_solo230.editing = NativeTextEdit_BeginForGame(s_solo230.names[player], SOLO_NAME); break;
	case SOLO_R_PASSWORD: s_solo230.editing = NativeTextEdit_BeginForGame(s_solo230.password, SOLO_NAME); break;
	case SOLO_R_PADS: if (Solo_NamesReady()) { Solo_Busy(Solo_Setup(SOLO_JOB_PADS), SOLO_JOB_PADS, SOLO_REVIEW); } break;
	case SOLO_R_POOL: if (Solo_NamesReady()) { Solo_Busy(Solo_Setup(SOLO_JOB_POOL), SOLO_JOB_POOL, SOLO_REVIEW); } break;
	case SOLO_R_YAML: Solo_Submit(SOLO_JOB_SAVE_YAML); break;
	case SOLO_R_GENERATE: Solo_Submit(SOLO_JOB_GENERATE); break;
	default: break;
	}
}

static void Solo_EditInput(u32 tapped)
{
	int player;
	char *field = Solo_ReviewRow(s_solo230.row[SOLO_REVIEW], &player) == SOLO_R_NAME ? s_solo230.names[player] : s_solo230.password;
	if (tapped & (BTN_TRIANGLE | BTN_START | BTN_CIRCLE | BTN_CROSS))
	{
		if (!(tapped & (BTN_TRIANGLE | BTN_START))) { snprintf(field, SOLO_NAME, "%s", NativeTextEdit_Value()); }
		NativeTextEdit_Close();
		s_solo230.editing = false;
	}
	else { ContentMenu_PollTextEdit(&s_solo230.editing, field, SOLO_NAME); }
	if (!s_solo230.editing) { RECTMENU_ClearInputAndTaps(); }
}

static void Solo_PollPick(void)
{
	char path[1024];
	const int took = s_solo230.picking ? AP_Solo_PickTake(path, sizeof(path)) : 0;
	if (!took) { return; }
	s_solo230.picking = false;
	RECTMENU_ClearInputAndTaps();
	if (took == -3)
	{
		Solo_Text("IMPORT", s_solo230.pickRoom ?
		          "File picker unavailable. Retry from desktop mode and select your room archive." :
		          "File picker unavailable. Put the YAML in solo/yamls next to the game, then reopen Play Solo.", SOLO_HOME);
	}
	if (took == -2) { Solo_Text("PLAY SOLO", "The path of that file is too long. Move it to a shorter folder.", SOLO_HOME); }
	if (took != 1) { return; }
	Solo_Busy(s_solo230.pickRoom ? AP_Solo_ImportRoomStart(path) : AP_Solo_ImportYamlStart(path),
	          s_solo230.pickRoom ? SOLO_JOB_IMPORT_ROOM : SOLO_JOB_IMPORT_YAML, SOLO_HOME);
}

static enum SoloResult Solo_Confirmed(u32 tapped, int row)
{
	char groups[SOLO_GROUP_MAX][32];
	if (!FullScreenMenu_Confirm(tapped)) { return SOLO_STAY; }
	*s_solo230.notice = 0;
	switch (s_solo230.page)
	{
	case SOLO_HOME:
		if (row == 0) { Solo_Enter(SOLO_START, 0); }
		else if (AP_Solo_RoomGet(row - 1, &s_solo230.room)) { Solo_Enter(SOLO_ROOM, 0); }
		else
		{
			s_solo230.pickRoom = row == AP_Solo_RoomCount() + 1;
			s_solo230.picking = AP_Solo_PickStart(s_solo230.pickRoom);
			if (!s_solo230.picking) { Solo_Notice("CLOSE THE OPEN FILE PICKER AND RETRY"); }
		}
		break;
	case SOLO_ROOM: return Solo_RoomConfirm(row);
	case SOLO_START: Solo_ChooseStart(); break;
	case SOLO_PRESET:
		if (row == SOLO_P_PLAY) { Solo_ScanTracks(SOLO_PRESET, false); }
		else if (row == SOLO_P_CUSTOMIZE) { Solo_Enter(SOLO_GROUPS, 0); }
		else if (row == SOLO_P_LIBRARY) { Solo_ScanTracks(SOLO_PRESET, true); }
		else if (row == SOLO_P_ROSTER) { Solo_Roster(); }
		break;
	case SOLO_SPACE:
		if (row == 0) { Solo_Roster(); }
		else if (row == 1) { Solo_Enter(SOLO_GROUPS, 0); }
		else { Solo_Go(SOLO_REVIEW); }
		break;
	case SOLO_GROUPS:
		if (row < Solo_Groups(groups))
		{
			snprintf(s_solo230.group, sizeof(s_solo230.group), "%s", groups[row]);
			Solo_MapOptions();
			Solo_Enter(SOLO_OPTIONS, 0);
		}
		else { Solo_ScanTracks(SOLO_GROUPS, true); }
		break;
	default: break;
	}
	return SOLO_STAY;
}

static enum SoloResult Solo_Input(u32 tapped, u32 held)
{
	const enum SoloPage page = s_solo230.page;
	if (s_solo230.editing) { Solo_EditInput(tapped); return SOLO_STAY; }
	if (page == SOLO_BUSY) { Solo_BusyPage(tapped); return SOLO_STAY; }
	if (page == SOLO_HOME && s_solo230.picking)
	{
		// SDL owns the dialog. A late reply cannot import behind the menu.
		if (FullScreenMenu_Back(tapped))
		{
			s_solo230.picking = false;
			RECTMENU_ClearInputAndTaps();
			return SOLO_STAY;
		}
		Solo_PollPick();
		return SOLO_STAY;
	}
	if (FullScreenMenu_Back(tapped))
	{
		if (page == SOLO_HOME) { return SOLO_LEAVE; }
		Solo_BackPage();
		return SOLO_STAY;
	}
	const s16 before = s_solo230.row[page];
	if (page == SOLO_TEXT)
	{
		// There is no cursor here: each press moves the text itself.
		const int offset = s_solo230.scroll[page].offset;
		const u32 step = FullScreenMenu_NavWithRepeat(tapped, held);
		if (step & (BTN_DOWN | BTN_R2)) { s_solo230.row[page] = (s16)(offset + FULLSCREEN_MENU_MAX_VISIBLE_ROWS); }
		if (step & (BTN_UP | BTN_L2)) { s_solo230.row[page] = (s16)(offset - 1); }
	}
	else { FullScreenMenu_NavTapped(tapped, &s_solo230.scroll[page], &s_solo230.row[page], Solo_Rows(page)); }
	const int row = s_solo230.row[page];
	if (row != before) { s_solo230.deleting = false; *s_solo230.notice = 0; }
	switch (page)
	{
	case SOLO_OPTIONS: Solo_OptionInput(tapped, held, row); break;
	case SOLO_ITEMS: Solo_ItemInput(tapped, held, row); break;
	case SOLO_TRACKS: Solo_TrackInput(tapped, row); break;
	case SOLO_REVIEW: Solo_ReviewInput(tapped, row); break;
	case SOLO_TEXT:
		if (s_solo230.previewPlayer && s_solo230.players > 1 && (tapped & (BTN_LEFT | BTN_RIGHT)))
		{
			Solo_PreviewPage((s_solo230.previewPlayer - 1 + (tapped & BTN_RIGHT ? 1 : s_solo230.players - 1)) % s_solo230.players);
		}
		break;
	default: return Solo_Confirmed(tapped, row);
	}
	return SOLO_STAY;
}

enum { SOLO_PRESET_LINES = FULLSCREEN_MENU_MAX_VISIBLE_ROWS };

// Adds the text to a preset page, on as many lines as the page width needs.
static int Solo_PresetText(char lines[][SOLO_LINE], int count, int limit, const char *text)
{
	while (*text && count < limit)
	{
		const int cut = Solo_FitWords(text);
		snprintf(lines[count++], SOLO_LINE, "%.*s", cut, text);
		text += cut;
		while (*text == ' ') { text++; }
	}
	return count;
}

// Descriptions stay above the cursor. Only actions participate in navigation.
static void Solo_DrawPreset(int rows, u32 *ot)
{
	const struct APSoloStartInfo *start = &s_solo230.start;
	const bool shortage = s_solo230.page == SOLO_SPACE;
	const int selected = s_solo230.row[s_solo230.page];
	const int limit = SOLO_PRESET_LINES - rows;
	char page[SOLO_PRESET_LINES][SOLO_LINE], heading[160], text[160];
	int headings = 0, count;
	if (shortage)
	{
		static const char *const tips[] = {"THIS SAMPLE HAS MORE ITEMS THAN LOCATIONS.",
		                                  "REMOVE SKINS OR RACERS, OR ADD CHECKS.",
		                                  "SHARED UPGRADES CAN ALSO SAVE SPACE."};
		snprintf(heading, sizeof(heading), "PLAYER %d NEEDS %d MORE CHECK%s", s_solo230.shortagePlayer,
		         s_solo230.shortage, s_solo230.shortage == 1 ? "" : "S");
		count = headings = Solo_PresetText(page, 0, limit, heading);
		for (unsigned i = 0; i < len(tips); ++i) { count = Solo_PresetText(page, count, limit, tips[i]); }
	}
	else
	{
		char kind[160], challenge[80];
		snprintf(kind, sizeof(kind), "%s    LENGTH %s", *start->category ? start->category : "PRESET",
		         *start->length ? start->length : "VARIABLE");
		snprintf(challenge, sizeof(challenge), "CHALLENGE %s", *start->difficulty ? start->difficulty : "VARIABLE");
		snprintf(heading, sizeof(heading), "%s    %s", kind, challenge);
		// The challenge moves to its own line when the heading is wider than the page.
		if (Solo_FitWords(heading) == (int)strlen(heading)) { snprintf(page[headings++], SOLO_LINE, "%s", heading); }
		else
		{
			headings = Solo_PresetText(page, 0, limit, kind);
			headings = Solo_PresetText(page, headings, limit, challenge);
		}
		count = headings;
		for (int i = 0; i < s_solo230.detailCount && count < limit; ++i)
		{
			snprintf(page[count++], SOLO_LINE, "%s", s_solo230.details[i]);
		}
	}
	// The empty line above the actions goes first when the page is full.
	const int first = count < limit ? count + 1 : count;
	const int lines = first + rows;
	// A full page moves up half a row, so its frame stays clear of the help below.
	if (lines == SOLO_PRESET_LINES) { FullScreenMenu_SetCenterY(FULLSCREEN_MENU_CENTER_Y - FULLSCREEN_MENU_ROW_SPACING / 2); }
	for (int i = 0; i < count; ++i)
	{
		const int color = i >= headings ? WHITE : shortage ? ORANGE : Solo_CategoryColor(start->category);
		ContentText_Fit(text, sizeof(text), page[i], SOLO_WIDTH, FONT_SMALL);
		DecalFont_DrawLineOT(text, FULLSCREEN_MENU_TITLE_X, FullScreenMenu_RowY(i, lines), FONT_SMALL, JUSTIFY_CENTER | color, ot);
	}
	FullScreenMenu_BeginRowDraw(selected);
	for (int i = 0; i < rows; ++i)
	{
		const int y = FullScreenMenu_RowY(first + i, lines);
		FullScreenMenu_CallDrawRow(Solo_DrawRow, NULL, i, y, i == selected, ot);
		if (i == selected) { FullScreenMenu_DrawRowHighlight(GAME_TRACKER, ot, y, 1); }
	}
	FullScreenMenu_DrawTitle(Solo_Title(), lines, 0, ot);
	FullScreenMenu_DrawFrame(lines);
	FullScreenMenu_SetCenterY(FULLSCREEN_MENU_CENTER_Y);
}

static enum SoloResult Solo_Update(u32 tapped, u32 held, u32 *ot)
{
	const enum SoloResult result = Solo_Input(tapped, held);
	if (result != SOLO_STAY) { return result; }
	const enum SoloPage page = s_solo230.page;
	const int rows = Solo_Rows(page);
	FullScreenMenu_FollowScroll(&s_solo230.scroll[page], &s_solo230.row[page], rows);
	const bool still = page == SOLO_BUSY || page == SOLO_TEXT;
	if (page == SOLO_PRESET || page == SOLO_SPACE)
	{
		Solo_DrawPreset(rows, ot);
		ContentMenu_DrawNotice(Solo_Help(), ot);
		return SOLO_STAY;
	}
	FullScreenMenu_DrawScreen(Solo_Title(), 0, &s_solo230.scroll[page], rows > 0 ? rows : 1, still ? -1 : s_solo230.row[page],
	                          Solo_DrawRow, NULL, GAME_TRACKER, ot);
	ContentMenu_DrawNotice(Solo_Help(), ot);
	return SOLO_STAY;
}
