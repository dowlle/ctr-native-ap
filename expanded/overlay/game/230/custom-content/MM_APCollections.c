// Child of Manage Content. A single verified Play Solo scan backs all pickers.
// Keep its cursor private so Back returns to the same Manage row.
#include <ap_solo.h>
#include <ap_track_collections.h>

enum APListsPage
{
	APLIST_HOME, APLIST_GROUP, APLIST_ONE, APLIST_EDIT, APLIST_FILES, APLIST_REVIEW, APLIST_LAPS
};

enum APListsAction
{
	APLIST_SINGLE, APLIST_ALL, APLIST_NEW, APLIST_IMPORT, APLIST_SET_LAPS, APLIST_ACTIONS
};

static const char *const s_apListActions[] = {
	"EXPORT ONE TRACK", "EXPORT ALL READY", "NEW COLLECTION", "IMPORT COLLECTION", "CHECK LAP COUNTS"
};
static const char *const s_apGroupActions[] = {
	"EDIT TRACKS", "EXPORT YAML", "SAVE FOR PLAY SOLO", "SHARE COLLECTION"
};

static struct
{
	bool active, editing, scanning, exporting;
	enum APListsPage page;
	struct FullScreenMenu_Scroll scroll;
	s16 row;
	int rows, group, groups, available;
	char notice[CONTENT_MENU_NOTICE_BYTES];
	const struct CustomTrackLibrary *library;
} s_apLists;

static void APLists_Close(void)
{
	if (!s_apLists.active) { return; }
	if (s_apLists.editing) { NativeTextEdit_Close(); }
	if (s_apLists.scanning || s_apLists.exporting)
	{
		AP_Solo_JobCancel();
		AP_Solo_JobClear();
	}
	if (s_apLists.library) { AP_Solo_TracksClear(); }
	AP_CollectionClose();
	memset(&s_apLists, 0, sizeof(s_apLists));
}

static void APLists_Notice(const char *text)
{
	snprintf(s_apLists.notice, sizeof(s_apLists.notice), "%s", text);
}

static void APLists_Go(enum APListsPage page, int count, int selected)
{
	s_apLists.page = page;
	s_apLists.row = (s16)selected;
	s_apLists.rows = count;
	s_apLists.scroll.offset = 0;
	s_apLists.notice[0] = '\0';
}

static void APLists_Open(void)
{
	s_apLists.active = true;
	APLists_Go(APLIST_HOME, 0, 0);
	const char *problem = AP_Solo_RuntimeProblem();
	if (problem || AP_Solo_JobState() == AP_SOLO_JOB_RUNNING)
	{
		APLists_Notice(problem ? problem : "Play Solo is busy. Try again shortly.");
		return;
	}
	AP_Solo_TracksClear();
	s_apLists.scanning = AP_Solo_TracksStart(NULL);
	if (!s_apLists.scanning) { APLists_Notice("Could not check installed tracks. Reopen to retry."); }
}

static void APLists_Wait(struct GamepadBuffer *pad, struct GameTracker *gGT, uint32_t *ot)
{
	const int state = AP_Solo_JobState();
	FullScreenMenu_DrawMessage("AP TRACKS AND YAML", s_apLists.scanning ? "CHECKING TRACKS" : "SAVING YAML", gGT, ot);
	if (state == AP_SOLO_JOB_RUNNING)
	{
		if (FullScreenMenu_Back((u32)pad->buttonsTapped)) { APLists_Close(); }
		return;
	}
	if (state != AP_SOLO_JOB_DONE)
	{
		APLists_Notice(AP_Solo_JobErrorText());
	}
	else if (s_apLists.exporting)
	{
		AP_Solo_ExportReadyYamlResult(s_apLists.notice, sizeof(s_apLists.notice));
	}
	else
	{
		s_apLists.library = AP_CollectionSnapshot();
		int groups = AP_CollectionOpen();
		if (!s_apLists.library) { APLists_Notice("Could not read the track list."); }
		else
		{
			s_apLists.available = 0;
			while (AP_CollectionAvailable(s_apLists.available)) { ++s_apLists.available; }
			s_apLists.groups = groups < 0 ? 0 : groups;
			APLists_Go(APLIST_HOME, APLIST_ACTIONS + s_apLists.groups, 0);
			if (groups < 0) { APLists_Notice(AP_CollectionError()); }
		}
	}
	AP_Solo_JobClear();
	s_apLists.scanning = s_apLists.exporting = false;
}

static void APLists_DrawRow(const void *ctx, int row, int y, bool selected, uint32_t *ot)
{
	(void)ctx;
	(void)selected;
	const char *label = "";
	char text[768], value[96] = "", safe[256];
	const struct AP_CollectionRow *track = NULL;
	switch (s_apLists.page)
	{
	case APLIST_HOME:
		if (row < APLIST_ACTIONS) { label = s_apListActions[row]; }
		else
		{
			label = AP_CollectionName(row - APLIST_ACTIONS);
			snprintf(value, sizeof(value), "%d TRACKS", AP_CollectionSize(row - APLIST_ACTIONS));
		}
		break;
	case APLIST_GROUP:
		label = s_apGroupActions[row];
		break;
	case APLIST_ONE:
		track = AP_CollectionAvailable(row);
		break;
	case APLIST_EDIT:
		if (row == 0) { label = "SAVE COLLECTION"; }
		else { track = AP_CollectionTrack(row - 1); }
		break;
	case APLIST_FILES:
		label = AP_CollectionFileName(row);
		break;
	case APLIST_REVIEW:
		if (row == 0)
		{
			label = "IMPORT AS";
			snprintf(value, sizeof(value), "%s", AP_CollectionReviewName());
		}
		else { track = AP_CollectionReviewTrack(row - 1); }
		break;
	case APLIST_LAPS:
	{
		struct APSoloTrackInfo info;
		if (AP_Solo_TrackGet(row, &info))
		{
			snprintf(text, sizeof(text), "%s", info.title);
			label = text;
			if (info.needsLaps) { snprintf(value, sizeof(value), "< %d LAPS >", info.laps); }
			else { snprintf(value, sizeof(value), "SET"); }
		}
		break;
	}
	}
	if (track)
	{
		snprintf(text, sizeof(text), "%s %s", track->title, track->revision);
		label = text;
		const char *status = track->missing ? "MISSING" : track->missingRelic ? "NO RELIC" : "";
		const char *pick = s_apLists.page == APLIST_EDIT ? (track->picked ? "IN " : "OUT ") : "";
		snprintf(value, sizeof(value), "%s%s", pick, status);
	}
	const bool typing = s_apLists.editing && row == APLIST_NEW;
	ContentText_Fit(safe, sizeof(safe), label, (value[0] || typing) ? FULLSCREEN_MENU_CONTENT_W / 2 : FULLSCREEN_MENU_CONTENT_W, FONT_SMALL);
	FullScreenMenu_DrawRowLabel(safe, y, ot);
	ContentMenu_DrawTextValue(value, typing ? NativeTextEdit_Value() : NULL, y, ot);
}

static void APLists_Edit(int group, const char *name)
{
	int count = AP_CollectionEdit(group, name, s_apLists.library);
	if (count < 0) { APLists_Notice(AP_CollectionError()); return; }
	s_apLists.group = group;
	APLists_Go(APLIST_EDIT, count + 1, count ? 1 : 0);
}

static void APLists_Export(int started)
{
	s_apLists.exporting = started != 0;
	if (!started) { APLists_Notice("Select a complete track or a nonempty collection."); }
}

static void APLists_HomeChoice(int row)
{
	switch (row)
	{
	case APLIST_SINGLE:
		if (s_apLists.available) { APLists_Go(APLIST_ONE, s_apLists.available, 0); }
		else { APLists_Notice("No tracks available. Check enabled tracks and lap counts."); }
		break;
	case APLIST_ALL:
		APLists_Export(AP_Solo_ExportReadyYamlStart());
		break;
	case APLIST_NEW:
		s_apLists.editing = ContentMenu_BeginTextEdit("", 25);
		if (!s_apLists.editing) { APLists_Notice("Could not open text entry."); }
		break;
	case APLIST_IMPORT:
	{
		const int files = AP_CollectionFiles();
		if (files > 0) { APLists_Go(APLIST_FILES, files, 0); }
		else { APLists_Notice(files < 0 ? AP_CollectionError() : "Place shared JSON files in solo/collections."); }
		break;
	}
	case APLIST_SET_LAPS:
		if (AP_Solo_TrackCount()) { APLists_Go(APLIST_LAPS, AP_Solo_TrackCount(), 0); }
		else { APLists_Notice("No tracks found."); }
		break;
	default:
		s_apLists.group = row - APLIST_ACTIONS;
		APLists_Go(APLIST_GROUP, len(s_apGroupActions), 0);
		break;
	}
}

static void APLists_Confirm(int row)
{
	switch (s_apLists.page)
	{
	case APLIST_HOME:
		APLists_HomeChoice(row);
		break;
	case APLIST_GROUP:
		if (row == 0) { APLists_Edit(s_apLists.group, NULL); }
		else if (row == 3)
		{
			char path[128];
			if (AP_CollectionShareFile(s_apLists.group, path, sizeof(path)) < 0) { APLists_Notice(AP_CollectionError()); }
			else { snprintf(s_apLists.notice, sizeof(s_apLists.notice), "Saved %s", path); }
		}
		else { APLists_Export(AP_CollectionExport(s_apLists.group, row == 2)); }
		break;
	case APLIST_ONE:
		APLists_Export(AP_CollectionExportOne(row, 0));
		break;
	case APLIST_FILES:
	{
		int count = AP_CollectionReviewFile(row, s_apLists.library);
		if (count < 0) { APLists_Notice(AP_CollectionError()); }
		else { APLists_Go(APLIST_REVIEW, count + 1, 0); }
		break;
	}
	case APLIST_EDIT:
	case APLIST_REVIEW:
		if (row == 0)
		{
			int saved = s_apLists.page == APLIST_EDIT ? AP_CollectionSave() : AP_CollectionAccept();
			if (saved < 0) { APLists_Notice(AP_CollectionError()); return; }
			if (saved == s_apLists.groups) { ++s_apLists.groups; }
			APLists_Go(APLIST_HOME, APLIST_ACTIONS + s_apLists.groups, APLIST_ACTIONS + saved);
			APLists_Notice("Collection saved.");
		}
		else if (s_apLists.page == APLIST_EDIT) { AP_CollectionToggle(row - 1); }
		break;
	case APLIST_LAPS:
	{
		struct APSoloTrackInfo info;
		if (AP_Solo_TrackGet(row, &info) && info.needsLaps)
		{
			if (AP_Solo_TrackKeepLaps(row)) { APLists_Open(); }
			else { APLists_Notice("Could not save this lap count."); }
		}
		break;
	}
	}
}

static void APLists_Update(struct GamepadBuffer *pad, struct GameTracker *gGT, uint32_t *ot)
{
	if (s_apLists.scanning || s_apLists.exporting) { APLists_Wait(pad, gGT, ot); return; }
	const u32 tapped = (u32)pad->buttonsTapped;
	if (!s_apLists.rows)
	{
		ContentMenu_DrawNotice(s_apLists.notice, ot);
		FullScreenMenu_DrawMessage("AP TRACKS AND YAML", "TRACK LIST UNAVAILABLE", gGT, ot);
		if (FullScreenMenu_Back(tapped)) { APLists_Close(); }
		return;
	}
	const char *titles[] = {"AP TRACKS AND YAML", "COLLECTION", "EXPORT TRACK", "EDIT COLLECTION",
	                         "IMPORT COLLECTION", "REVIEW COLLECTION", "CHECK LAP COUNTS"};
	const char *hints[] = {"Exports go to solo/exports. Collections appear below.",
	                       AP_CollectionName(s_apLists.group), "Choose a track to save a YAML.",
	                       "Select tracks, then save at the top. Back discards edits.",
	                       "Shared JSON files in solo/collections", "Import saves a list only. Missing tracks stay marked.",
	                       "Left or right to adjust. Confirm to keep."};
	if (!s_apLists.editing)
	{
		FullScreenMenu_NavScroll(pad, &s_apLists.scroll, &s_apLists.row, s_apLists.rows);
		if (s_apLists.page == APLIST_LAPS && (tapped & (BTN_LEFT | BTN_RIGHT)))
		{
			AP_Solo_TrackStepLaps(s_apLists.row, FullScreenMenu_ChoiceDirection(tapped));
		}
	}
	ContentMenu_DrawNotice(s_apLists.notice[0] ? s_apLists.notice : hints[s_apLists.page], ot);
	FullScreenMenu_DrawScreen(titles[s_apLists.page], 0, &s_apLists.scroll, s_apLists.rows, s_apLists.row,
	                          APLists_DrawRow, NULL, gGT, ot);
	if (s_apLists.editing)
	{
		char name[25];
		if (ContentMenu_PollTextEdit(&s_apLists.editing, name, sizeof(name))) { APLists_Edit(-1, name); }
	}
	else if (FullScreenMenu_Back(tapped))
	{
		if (s_apLists.page == APLIST_HOME) { APLists_Close(); }
		else if (s_apLists.page == APLIST_EDIT && s_apLists.group >= 0)
		{
			APLists_Go(APLIST_GROUP, len(s_apGroupActions), 0);
		}
		else
		{
			AP_CollectionCancel();
			int selection = s_apLists.page == APLIST_GROUP ? APLIST_ACTIONS + s_apLists.group : 0;
			APLists_Go(APLIST_HOME, APLIST_ACTIONS + s_apLists.groups, selection);
		}
	}
	else if (FullScreenMenu_Confirm(tapped)) { APLists_Confirm(s_apLists.row); }
}
