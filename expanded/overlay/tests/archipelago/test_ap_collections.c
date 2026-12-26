// Exercise the Expanded menu with an in-memory library. No data folders, game
// assets or interpreter needed. Confirm and Back still use the shared controls.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/230/menu-helpers/MM_ContentMenu.c>

static int state, groups, saved, shares, imports, exports, solo, single, cancelled;
static bool typing;
static struct GameTracker game;
static struct GamepadBuffer pad;
struct Data data;
struct sData sdata_static;
int OtherFX_Play(u32 id, int mode) { (void)id; (void)mode; return 0; }

#define FullScreenMenu_DrawMessage(title, text, gt, ot) ((void)(gt), (void)(ot))
#define FullScreenMenu_DrawScreen(title, dy, scroll, n, selected, draw, ctx, gt, ot) \
	do { (void)(title); for (int i = 0; i < (n); i++) { draw(ctx, i, 0, i == (selected), ot); } } while (0)
#define FullScreenMenu_DrawRowLabel(label, y, ot) ((void)(label), (void)(y), (void)(ot))
#define ContentMenu_DrawTextValue(text, edit, y, ot) ((void)(text))
#define ContentMenu_DrawNotice(notice, ot) CTR_TEST_CHECK((notice) != NULL, "notice valid")
#define ContentText_Fit(safe, cap, label, width, font) CTR_TEST_CHECK((label) != NULL && (width) > 0, "row has a label")
#define ContentMenu_BeginTextEdit(value, size) (typing = true)
#define ContentMenu_PollTextEdit(edit, value, cap) (typing = *(edit) = false, snprintf(value, cap, "Winter") > 0)
#define NativeTextEdit_Close() ((void)(typing = false))
#include <game/230/custom-content/MM_APCollections.c>

static struct AP_CollectionRow track = {.title = "Cortex Vortex", .revision = "1.1.5"};
struct CustomTrackLibrary { int count; };
static struct CustomTrackLibrary library = {1};

const char *AP_Solo_RuntimeProblem(void) { return NULL; }
int AP_Solo_TracksStart(const char *path) { (void)path; state = AP_SOLO_JOB_RUNNING; return 1; }
void AP_Solo_TracksClear(void) {}
int AP_Solo_JobState(void) { return state; }
void AP_Solo_JobClear(void) { state = AP_SOLO_JOB_IDLE; }
void AP_Solo_JobCancel(void) { cancelled++; }
const char *AP_Solo_JobErrorText(void) { return "Check the track."; }
void AP_Solo_ExportReadyYamlResult(char *out, size_t size) { snprintf(out, size, "Saved."); }
int AP_Solo_ExportReadyYamlStart(void) { exports++; state = AP_SOLO_JOB_RUNNING; return 1; }
int AP_Solo_TrackCount(void) { return 0; }
int AP_Solo_TrackGet(int row, struct APSoloTrackInfo *info) { (void)row; (void)info; return 0; }
void AP_Solo_TrackStepLaps(int row, int dir) { (void)row; (void)dir; }
int AP_Solo_TrackKeepLaps(int row) { (void)row; return 0; }

const struct CustomTrackLibrary *AP_CollectionSnapshot(void)
{
	CTR_TEST_CHECK_EQ(state, AP_SOLO_JOB_DONE, "snapshot before job clear");
	return &library;
}
int AP_CollectionOpen(void) { return groups; }
void AP_CollectionClose(void) {}
const char *AP_CollectionError(void) { return "Failed."; }
const char *AP_CollectionName(int index) { return index >= 0 && index < groups ? "Winter" : NULL; }
int AP_CollectionSize(int index) { (void)index; return saved; }
const struct AP_CollectionRow *AP_CollectionAvailable(int row) { return row == 0 ? &track : NULL; }
const struct AP_CollectionRow *AP_CollectionTrack(int row) { return AP_CollectionAvailable(row); }
int AP_CollectionEdit(int index, const char *name, const struct CustomTrackLibrary *snapshot)
{
	CTR_TEST_CHECK(snapshot == &library && (index == 0 || !strcmp(name, "Winter")), "draft uses verified library");
	track.picked = saved;
	return 1;
}
int AP_CollectionToggle(int row) { (void)row; return track.picked = !track.picked; }
int AP_CollectionSave(void) { groups = 1; saved = track.picked; return 0; }
int AP_CollectionExport(int index, int asSolo) { (void)index; solo += asSolo; return AP_Solo_ExportReadyYamlStart(); }
int AP_CollectionExportOne(int row, int asSolo)
{
	CTR_TEST_CHECK(!asSolo && row == 0, "one track to exports");
	single++;
	return AP_Solo_ExportReadyYamlStart();
}
int AP_CollectionFiles(void) { return 1; }
const char *AP_CollectionFileName(int file) { (void)file; return "list-001.json"; }
int AP_CollectionReviewFile(int file, const struct CustomTrackLibrary *snapshot)
{
	CTR_TEST_CHECK(!file && snapshot == &library, "review requested");
	return 1;
}
const char *AP_CollectionReviewName(void) { return "Friends"; }
const struct AP_CollectionRow *AP_CollectionReviewTrack(int row) { return AP_CollectionAvailable(row); }
int AP_CollectionAccept(void) { imports++; return groups++; }
void AP_CollectionCancel(void) {}
int AP_CollectionShareFile(int index, char *out, size_t size)
{
	(void)index;
	snprintf(out, size, "solo/collections/list-001.json");
	shares++;
	return 1;
}

static void press(int row, u32 buttons)
{
	s_apLists.row = (s16)row;
	pad.buttonsTapped = buttons;
	APLists_Update(&pad, &game, NULL);
}

static void finish(void)
{
	state = AP_SOLO_JOB_DONE;
	press(s_apLists.row, 0);
}

int main(void)
{
	sdata->gGT = &game;
	APLists_Open();
	finish();
	press(APLIST_NEW, BTN_CROSS);
	CTR_TEST_CHECK(typing, "begin name");
	press(APLIST_NEW, 0);
	press(1, BTN_CROSS);
	press(0, BTN_CROSS);
	CTR_TEST_CHECK(saved && groups == 1 && s_apLists.row == APLIST_ACTIONS, "save and select collection");
	press(APLIST_ACTIONS, BTN_CROSS);
	press(0, BTN_CROSS);
	press(1, BTN_CROSS);
	press(1, BTN_TRIANGLE);
	CTR_TEST_CHECK(saved && s_apLists.page == APLIST_GROUP, "back cancels edit");
	press(3, BTN_CROSS);
	press(2, BTN_CROSS);
	finish();
	press(1, BTN_CROSS);
	finish();
	CTR_TEST_CHECK(shares == 1 && solo == 1 && exports == 2, "share, solo and hosted exports");
	press(0, BTN_TRIANGLE);
	press(APLIST_IMPORT, BTN_CROSS);
	press(0, BTN_CROSS);
	CTR_TEST_CHECK(imports == 0 && s_apLists.page == APLIST_REVIEW, "review before writing");
	press(0, BTN_CROSS);
	CTR_TEST_CHECK(imports == 1 && groups == 2, "confirmed import");
	press(APLIST_ALL, BTN_CROSS);
	finish();
	press(APLIST_SINGLE, BTN_CROSS);
	press(0, BTN_CROSS);
	CTR_TEST_CHECK(single == 1 && exports == 4, "one and all jobs");
	press(0, BTN_TRIANGLE);
	CTR_TEST_CHECK(cancelled == 1 && !s_apLists.active, "back during export cancels the job");
	return CtrTest_Summary();
}
