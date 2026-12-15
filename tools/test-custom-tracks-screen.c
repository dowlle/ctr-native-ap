// cc -m32 -ffunction-sections -fdata-sections -Wl,--gc-sections -DCTR_NATIVE -DCTR_AP -DCTR_CUSTOM_TRACKS -DCTR_CUSTOM_PACKAGES -DMM_IMPORT_PLAYER -DMM_CUSTOM_TRACKS_SCREEN -DBUILD=926 -I include -I . tools/test-custom-tracks-screen.c -o /tmp/test-custom-tracks-screen
/* Options > Custom Tracks (0.3.0-alpha2, game/230/MM_CustomTracks.c), the
   production screen driven frame by frame with stub workers, stub room and
   the retail font widths.

   Checks: the landing tab (This Seed only when the seed misses tracks), the
   controller map (tab strip, list, page controls, actions, views; Back never
   installs), every action of the old Custom Content and Track Library pages
   reachable (the proposal's migration table), Library union and filters,
   versions, search cancel, export and relic times only inside a track's
   details, This Seed rows and download review, the hosted importer
   and its follow-up, a dropped patch, and that every frame's text stays in
   its panel, inside the menu, without overlaps, also with 640-character
   names and long errors.

   With CT_SHOT_DIR set, named frames are written there as text records for
   the screenshot renderer (draw position, width, colour, text). */
#include <stdio.h>
#include "menu-label-stub.h"
#include <stdlib.h>
#include <string.h>
#include <common.h>
#include <platform/native_input.h>
#include <platform/native_assets.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_custom_track_manager.h>
#include <platform/native_saphi_catalogue.h>
#include <platform/native_custom_revision.h>
#include "../ap/ap_solo.h"
#include "../ap/ap_seed_content.h"
#include "../ap/ap_content_plan.h"
#include "../ap/ap_custom_track_download.h"
#include "../include/platform/native_text_edit_logic.h"
struct sData sdata_static;
struct Data data;
#define DecalFont_DrawLineOT UnusedDraw
#include "../game/DecalFont.c"
#undef DecalFont_DrawLineOT
#include "../game/230/MM_CustomText.c"
#define CONN_PAD_COMMIT (RAW_BTN_CROSS | RAW_BTN_CIRCLE)
#define CONN_PAD_CANCEL (RAW_BTN_TRIANGLE | RAW_BTN_START)

static int checks, failures;
static int saphiBusy;
int ap_custom_track_download_busy(char *text, int size)
{
    if (text && size > 0) snprintf(text, size, "%s", saphiBusy ? "Project Saphi is busy, waiting 60s" : "");
    return saphiBusy;
}
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
#define CHECKM(x, m) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s (%s)\n", __LINE__, #x, m); } } while (0)

/* ---- Options menu state the screen shares (MM_ConfigMenu.c) ---- */
static int s_customContentSection = 7;
static struct CustomTrackLibrary s_contentLibrary;
static int s_contentSearchEditing, s_contentSearchPadPrev, s_contentStoreWanted, s_contentLibraryTab;
static char s_contentSearchBackup[CTR_LIBRARY_QUERY_MAX + 1], s_contentInstallPin[65], s_contentStoreMessage[512];
static struct CustomSaphiCatalogue *s_saphiCatalogue;
static int s_saphiRefreshBusy, s_saphiLoaded, s_saphiDownloading;
static char s_saphiMessage[512], s_saphiQuery[CTR_LIBRARY_QUERY_MAX + 1];
static size_t s_saphiSelection[2];
static int libraryBusy;
static void MM_CustomLibrary_Tick(int reload) { (void)reload; }
static int MM_CustomLibrary_Busy(void) { return libraryBusy || s_saphiDownloading; }

/* ---- platform ---- */
static struct GameTracker gt;
static int textResult, textBegins, clipboardSets, urlOpens;
static char lastURL[160];
/* The text-entry stub mirrors the platform contract: Begin opens the cursor
   at the end of the starting text, MoveCursor walks whole codepoints through
   the same pure rules the platform uses. rawPadMask is the physical pad. */
static char *textBuf;
static int textCap, textLen, textCursor, rawPadMask;
int Platform_InputRawGamepadButtons(void) { return rawPadMask; }
int NativeText_Result(void) { return textResult; }
void NativeText_Resolve(int result) { textResult = result; }
void NativeText_End(void) { textResult = 0; textBuf = 0; }
int NativeText_Cursor(void) { return textCursor; }
void NativeText_EnableCursor(void) { }
void NativeText_MoveCursor(int dir)
{
    if (!textBuf || textResult) return;
    if (dir < 0) textCursor = NativeTextEdit_CursorLeft(textBuf, textCursor);
    else if (dir > 0) textCursor = NativeTextEdit_CursorRight(textBuf, textLen, textCursor);
}
void NativeText_Begin(char *b, int c, int x, int y, int w, int h, int p)
{
    (void)x; (void)y; (void)w; (void)h; (void)p;
    textBuf = b; textCap = c; textLen = (int)strlen(b); textCursor = textLen; textBegins++;
}
/* What SDL_EVENT_TEXT_INPUT does on the platform side: insert at the cursor. */
static void text_type(const char *s)
{
    while (*s) textLen = NativeTextEdit_Insert(textBuf, textCap, textLen, &textCursor, *s++);
}
const char *NativeAssets_GetAssetDir(void) { return "/test"; }
const char *NativeAssets_GetBaseDir(void) { return "/test"; }
int OtherFX_Play(u32 a, int b) { (void)a; (void)b; return 0; }
int Platform_OpenURL(const char *url) { urlOpens++; snprintf(lastURL, sizeof lastURL, "%s", url); return 1; }
int Platform_SetClipboardText(const char *text) { (void)text; clipboardSets++; return 1; }

/* ---- Saphi catalogue ---- */
#define CAT_ROWS 12
static struct CustomSaphiRevision cat[CAT_ROWS];
static int catCount, refreshResult = -1, refreshStarts, installResult = -1, installStarts;
static const struct CustomSaphiRevision *testCompanion;
static const char *repairedRacePin;
int CustomSaphi_StartRefresh(const char *assets) { (void)assets; refreshStarts++; return 1; }
int CustomSaphi_PollRefresh(struct CustomSaphiCatalogue **out, char *error, size_t n)
{ if (refreshResult == 1) *out = (void *)2; if (refreshResult == -2) snprintf(error, n, "Offline"); return refreshResult; }
void CustomSaphi_Free(struct CustomSaphiCatalogue **p) { *p = NULL; }
size_t CustomSaphi_Count(const struct CustomSaphiCatalogue *p) { return p ? (size_t)catCount : 0; }
const struct CustomSaphiRevision *CustomSaphi_Row(const struct CustomSaphiCatalogue *p, size_t i) { (void)p; return &cat[i]; }
const struct CustomSaphiRevision *CustomSaphi_FindRelicCompanion(const struct CustomSaphiCatalogue *c,
    const struct CustomSaphiRevision *r) { (void)c; (void)r; return testCompanion; }
int CustomSaphi_StartInstall(const struct CustomSaphiRevision *r, const struct CustomSaphiRevision *companion,
    const char *a, const char *pin) { (void)r; (void)companion; (void)a; repairedRacePin = pin; installStarts++; return 1; }
int CustomSaphi_StartMusicRepair(const struct CustomSaphiCatalogue *c, const char *a) { (void)c; (void)a; return 1; }
int CustomSaphi_PollMusicRepair(int *repaired) { (void)repaired; return -1; }
int CustomSaphi_PollInstall(char pin[65], char *e, size_t n)
{ if (installResult == 1) { strcpy(pin, "fixture"); if (e && n) e[0] = 0; } return installResult; }

/* ---- the track author permission check (A4-74) ----
   The real resolver is ap/ap_track_consent.cpp (tools/test-track-consent.cpp);
   here a deny list per Saphi track id and the list's state stand in for it. */
#include "../ap/ap_track_consent.h"
static int permDeny[8], permDenyCount, permSource = AP_TRACK_CONSENT_SOURCE_LIVE, permState = AP_TRACK_CONSENT_DONE;
static int consentRefreshes;
int ap_track_permission(int track, int author, int saphi, const char *key)
{
    int i;
    (void)author; (void)saphi; (void)key;
    if (permSource == AP_TRACK_CONSENT_SOURCE_NONE || track <= 0) return AP_TRACK_PERMISSION_UNKNOWN;
    for (i = 0; i < permDenyCount; i++) if (permDeny[i] == track) return AP_TRACK_PERMISSION_DENY;
    return AP_TRACK_PERMISSION_ALLOW;
}
int ap_track_consent_status(int *source, char *d, int n) { if (source) *source = permSource; if (d && n > 0) d[0] = 0; return permState; }
int ap_track_consent_refresh_assets(const char *a) { (void)a; consentRefreshes++; return 1; }
const char *ap_track_permission_text(void)
{
    if (permSource != AP_TRACK_CONSENT_SOURCE_NONE) return "The author has not allowed in-game download.";
    if (permState == AP_TRACK_CONSENT_LOADING || permState == AP_TRACK_CONSENT_IDLE) return "Checking which authors allow in-game download...";
    return "Permission list not loaded, so download is off.";
}

/* ---- Play Solo ---- */
static int publishOK = 1, soloActive;
int AP_Solo_PublishInstalledStore(const char *pin, char *error, size_t n) { (void)pin; if (!publishOK) snprintf(error, n, "Index unavailable"); return publishOK; }
int AP_Solo_RecordTrackNeedsLaps(const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; return 1; }
int AP_Solo_RetireReplacedTrack(const char *a, const char *b, const char *c, const char *d, const char *e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 1; }
int AP_Solo_RecordTrackDescriptor(const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; return 1; }
int AP_Solo_RecordImportedTrack(const char *a, const char *b, const char *c, int d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int AP_Solo_SessionActive(void) { return soloActive; }

/* ---- the room ---- */
static int seedActive, seedConnected, seedSelected, seedBusy, seedStarts, seedRescans, registryRetries, verifies, legacyStarts;
static int planResult = AP_SEED_PLAN_OK, legacyState = AP_CT_DOWNLOAD_IDLE;
static struct AP_SeedContentRow room[AP_SEED_ROWS_MAX];
static int roomCount;
static int seedRowsBuilt;
static uint32_t consentGen, registryGen;
static uint64_t roomEpoch = 1;
/* Changing the number of tracks means a different room in these fixtures. */
uint64_t ap_content_plan_epoch(void) { return (roomEpoch << 16) | roomCount; }
unsigned AP_StateGen(void) { return seedRescans; }
uint32_t ap_track_consent_generation(void) { return consentGen; }
uint32_t ap_track_registry_generation(void) { return registryGen; }
int ap_track_registry_status(int *source, char *d, int n) { (void)source; (void)d; (void)n; return 0; }
static char seedName[64] = "";
int AP_SeedContentActive(void) { return seedActive; }
const ctr_content_package *ap_content_plan_package(int i) { (void)i; return NULL; }
/* No reviewed Relic fill in these fixtures: details keep the plain installed text. */
int ap_content_track_fill_available(const char *levSha, const char *vrmSha, unsigned int laps) { (void)levSha; (void)vrmSha; (void)laps; return 0; }
enum CustomTrackAdmission CustomTrackLibrary_Admission(const struct CustomTrackLibraryEntry *entry, int timeTrial) { (void)entry; (void)timeTrial; return CTR_ADMISSION_DISCOVERED; }
int ap_net_is_connected(void) { return seedConnected; }
int AP_SeedContentRows(struct AP_SeedContentRow *rows, int max) { int i; seedRowsBuilt++; for (i = 0; i < roomCount && i < max; i++) rows[i] = room[i]; return i; }
int AP_SeedContentPreviewRows(const struct AP_SeedContentRow *rows, int n,
                              int *plan, int *count, uint64_t *bytes, char *reason, size_t reasonSize)
{
    return ap_seed_install_plan(rows, n, seedBusy, plan, count, bytes, reason, reasonSize);
}
int AP_SeedContentInstallPreview(int *plan, int *count, uint64_t *bytes, char *reason, size_t reasonSize)
{
    return ap_seed_install_plan(room, roomCount, seedBusy || planResult == AP_SEED_PLAN_BUSY,
                                plan, count, bytes, reason, reasonSize);
}
int AP_SeedContentInstallStart(char *m, size_t n) { seedStarts++; snprintf(m, n, "Installing 1 track..."); return 1; }
int AP_SeedContentInstallReviewed(const struct AP_SeedReview *review, char *m, size_t n)
{
    int plan[AP_SEED_ROWS_MAX], count = 0;
    uint64_t bytes;
    if (AP_SeedContentInstallPreview(plan, &count, &bytes, m, n) != AP_SEED_PLAN_OK ||
        !ap_seed_review_matches(review, ap_content_plan_epoch(), room, plan, count)) return 0;
    return AP_SeedContentInstallStart(m, n);
}
int AP_SeedContentInstallTick(char *m, size_t n) { (void)m; (void)n; return seedBusy; }
int AP_SeedContentInstallBusy(void) { return seedBusy; }
void AP_SeedContentRegistryRetry(void) { registryRetries++; }
static struct CustomTrackManagerPackage pkg = {"baby-t-park", "11111111-2222-3333-4444-555555555555", "1.0.2", "Baby T Park",
    "Pancho", "https://www.projectsaphi.com/tracks/101", "", "", "", "", "", "", 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1};
static struct CustomTrackManagerStatus pkgStatus;
const struct CustomTrackManagerPackage *AP_CustomContentPackage(void) { return &pkg; }
const struct CustomTrackManagerStatus *AP_CustomContentStatus(void) { return &pkgStatus; }
int AP_CustomContentSeedSelected(void) { return seedSelected; }
int AP_CustomContentRequired(void) { return 0; }
void AP_CustomContentRescan(void) { seedRescans++; }
void AP_CustomContentVerify(void) { verifies++; }
int AP_CustomContentDownloadStart(void) { legacyStarts++; legacyState = AP_CT_DOWNLOAD_RUNNING; return 1; }
int AP_CustomContentDownloadStatus(char *d, int n) { snprintf(d, (size_t)n, "Downloading 40%%"); return legacyState; }
int ap_net_seed_name(char *buf, int n) { snprintf(buf, (size_t)n, "%s", seedName); return 1; }
int ap_net_slot_name(char *buf, int n) { snprintf(buf, (size_t)n, "AppieCTR"); return 1; }

/* ---- release-profile package files ---- */
static int relicSet, relicTicks[3], relicSaves, relicClears, yamlSaves, storeYamlCopies, storeYamlSaves;
static int readyYamlState, readyYamlStarts;
int AP_Solo_ExportReadyYamlStart(void) { readyYamlStarts++; readyYamlState = AP_SOLO_JOB_RUNNING; return 1; }
void AP_Solo_ExportReadyYamlResult(char *out, size_t size)
{
    snprintf(out, size, "Exported 21 tracks, 2 omitted. Saved to: solo/exports/ready-tracks-17ac.yaml");
}
int AP_Solo_JobState(void) { return readyYamlState; }
const char *AP_Solo_JobErrorText(void) { return "Could not save the YAML."; }
void AP_Solo_JobClear(void) { readyYamlState = AP_SOLO_JOB_IDLE; }
void AP_Solo_JobCancel(void) { AP_Solo_JobClear(); }
int AP_Solo_ExportTrackYaml(const struct CustomTrackLibraryEntry *entry, int save, char *out, size_t size)
{
    CHECK(entry && entry->installed);
    storeYamlSaves += save;
    storeYamlCopies += !save;
    snprintf(out, size, "%s", save ? "Saved to: example.yaml" : "Verified custom_tracks YAML copied.");
    return 1;
}
const char *CustomTrackManager_StateText(int s) { return s == CTR_CT_MANAGER_READY ? "Ready" : "Not installed"; }
int CustomTrackManager_RelicTicksFromCentis(int c) { return c < 1 ? -1 : (c * 96 + 9) / 10; }
int CustomTrackManager_RelicCentisFromTicks(int t) { return t * 10 / 96; }
int CustomTrackManager_RelicTimesValid(const int t[3]) { return t[0] > t[1] && t[1] > t[2] && t[2] > 0; }
int CustomTrackManager_LoadRelicTimes(const char *a, const struct CustomTrackManagerPackage *p, const struct CustomTrackManagerStatus *s, struct CustomTrackRelicTimes *o)
{ (void)a; (void)p; (void)s; o->set = relicSet; memcpy(o->ticks, relicTicks, sizeof relicTicks); return relicSet; }
int CustomTrackManager_SaveRelicTimes(const char *a, const struct CustomTrackManagerPackage *p, const struct CustomTrackManagerStatus *s, const int t[3])
{ (void)a; (void)p; (void)s; relicSaves++; relicSet = 1; memcpy(relicTicks, t, sizeof relicTicks); return 1; }
int CustomTrackManager_ClearRelicTimes(const char *a, const struct CustomTrackManagerPackage *p) { (void)a; (void)p; relicClears++; relicSet = 0; return 1; }
int CustomTrackManager_RenderYaml(const struct CustomTrackManagerPackage *p, const struct CustomTrackManagerStatus *s, const struct CustomTrackRelicTimes *r, char *d, size_t n)
{ (void)p; (void)r; if (s->state != CTR_CT_MANAGER_READY) return 0; snprintf(d, n, "custom_tracks: []"); return 1; }
int CustomTrackManager_SaveYaml(const char *a, const struct CustomTrackManagerPackage *p, const struct CustomTrackManagerStatus *s, const struct CustomTrackRelicTimes *r, struct CustomTrackManagerStatus *o)
{ (void)a; (void)p; (void)r; if (s->state != CTR_CT_MANAGER_READY) return 0; yamlSaves++;
  snprintf(o->yamlPath, sizeof o->yamlPath, "/home/deck/CTR-Native-AP-SteamDeck/Testing/client/assets/tracks/custom_tracks.generated.yaml"); return 1; }

/* ---- xdelta importer worker, dialog and disc ---- */
#include <platform/native_xdelta_import.h>
static int pickState = -1, scanState = -1, installState = -1, scanStarts, xdInstallStarts, discards, folderCount, dropState;
static struct XdeltaImportSummary fakeSummary;
int XdeltaImport_ListFolder(const char *a, char names[][CTR_XDELTA_NAME_MAX], int max)
{ (void)a; for (int i = 0; i < folderCount && i < max; i++) snprintf(names[i], CTR_XDELTA_NAME_MAX, i ? "patch-two.xdelta" : "CRASH-30ANNIVERSARY_ADVENTURE_V2.xdelta"); return folderCount < max ? folderCount : max; }
const char *NativeDiscImage_GetPath(void) { return "/disc.bin"; }
int XdeltaPick_Start(void) { pickState = 0; return 1; }
void XdeltaPick_Abandon(void) { pickState = -1; }
int XdeltaPick_Poll(char *path, size_t size) { int s = pickState; if (s == 1) snprintf(path, size, "/patches/Pack.xdelta"); if (s == 1 || s == 2) pickState = -1; return s; }
int XdeltaImport_StartScan(const char *p, const char *d, const char *a) { (void)p; (void)d; (void)a; scanStarts++; scanState = 0; return 1; }
int XdeltaImport_PollScan(int *progress, struct XdeltaImportSummary *s, char *e, size_t n)
{ *progress = 37; if (scanState == 1) *s = fakeSummary; if (scanState == -2) snprintf(e, n, "Patch does not match this disc"); return scanState; }
void XdeltaImport_DiscardScan(void) { discards++; scanState = -1; }
int XdeltaImport_StartInstall(const unsigned char *sel, unsigned count, const char *a, int where) { (void)sel; (void)count; (void)a; (void)where; xdInstallStarts++; installState = 0; return 1; }
int XdeltaPick_TakeDrop(char *path, size_t size) { int s = dropState; if (s == 1) snprintf(path, size, "/drop/LRG2.xdelta"); dropState = 0; return s; }
int XdeltaImport_PollInstall(int *installed, char *e, size_t n) { (void)e; (void)n; int s = installState; if (s == 1) { *installed = 2; installState = -1; } return s; }
static struct XdeltaPatchState fakeStates[CTR_XDELTA_FOLDER_MAX];
static int stateStarts, setTitleCalls, setTitleOk = 1;
static char lastTitle[129];
int XdeltaImport_StartPatchStates(const char *a, char names[][CTR_XDELTA_NAME_MAX], int count) { (void)a; (void)names; (void)count; stateStarts++; return 1; }
int XdeltaImport_PollPatchStates(struct XdeltaPatchState *out, int max) { memcpy(out, fakeStates, sizeof(fakeStates[0]) * (size_t)max); return 1; }
int XdeltaImport_SetItemTitle(unsigned item, const char *title) { (void)item; setTitleCalls++; snprintf(lastTitle, sizeof lastTitle, "%s", title); return setTitleOk; }
int XdeltaImport_InstalledDescriptorCount(void) { return 1; }
int XdeltaImport_InstalledDescriptor(int i, char c[65], char r[65], char *j, size_t n, int *laps) { (void)i; strcpy(c, "x"); strcpy(r, "1"); snprintf(j, n, "{}"); *laps = 0; return 1; }
void XdeltaImport_InstalledDescriptorNote(char *note, size_t size) { snprintf(note, size, "%s", ""); }
void XdeltaImport_SetSoloRoot(const char *dir) { (void)dir; }
int XdeltaImport_ReplacedCount(void) { return 0; }
int XdeltaImport_ReplacedCopy(int i, char a[65], char b[65], char c[37], char d[65], char e[65]) { (void)i; (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
int XdeltaImport_KeptOldCopies(void) { return 0; }

/* ---- drawing, with bounds and overlap checks ---- */
struct Box { int x, y, w, h, flags; char text[200]; };
static struct Box boxes[160];
static int nboxes, npanels, panelsDrawn;
static RECT panels[4], highlights[16];
static int nhigh;
static char drawn[16384];
static const char *frameName = "";
void DecalFont_DrawLineOT(char *s, int x, int y, s16 f, int flags, uint32_t *ot)
{
    int w = DecalFont_GetLineWidth(s, f);
    (void)ot;
    CHECKM(panelsDrawn == 0, s); /* panels are drawn last, behind the text */
    if (flags & JUSTIFY_CENTER) x -= w / 2;
    else if (flags & JUSTIFY_RIGHT) x -= w;
    CHECKM(x >= 24 && x + w <= 488 && y >= 20 && y + 8 <= 206, s);
    if (nboxes < 160)
    {
        struct Box *b = &boxes[nboxes++];
        b->x = x; b->y = y; b->w = w; b->h = f == FONT_BIG ? 17 : 8; b->flags = flags & ~(JUSTIFY_CENTER | JUSTIFY_RIGHT);
        snprintf(b->text, sizeof b->text, "%s", s);
    }
    if (strlen(drawn) + strlen(s) + 2 < sizeof drawn) { strcat(drawn, s); strcat(drawn, "\n"); }
}
void RECTMENU_DrawInnerRect(RECT *r, int t, uint32_t *ot)
{
    (void)t; (void)ot;
    CHECK(r->x >= 0x10 && r->x + r->w <= 0x1F0 && r->y >= 0x2E && r->y + r->h <= 0xD0);
    if (npanels < 4) panels[npanels++] = *r;
    panelsDrawn = 1;
}
void CTR_Box_DrawClearBox(const RECT *r, const Color *c, int t, uint32_t *ot)
{
    (void)c; (void)t; (void)ot;
    CHECK(panelsDrawn == 0);
    CHECK(r->x >= 0x10 && r->x + r->w <= 0x1F0);
    if (nhigh < 16) highlights[nhigh++] = *r;
}

#include "../include/ctr_menu_scrollbar.h"
/* The scroll bar (A4-36): the real thumb geometry, drawn through the highlight stub above so its bounds checks apply. */
static int scrollBars, barVisible, barTop;
void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot)
{
	int ty, th;
	if (!CTR_ScrollBarThumb(total, visible, top, h, 8, &ty, &th))
		return;
	scrollBars++; barVisible = visible; barTop = top;
	RECT track = {x, y, 4, h}, thumb = {x, y + ty, 4, th};
	CTR_Box_DrawClearBox(&track, NULL, 0, ot);
	CTR_Box_DrawClearBox(&thumb, NULL, 0, ot);
}

#include "text-box-layout-stub.h"
void CustomTrackCredit_EnsureRegistry(const char *assets) { (void)assets; }
const char *CustomTrackCredit_PatchSource(const char *name, const char *sha256) { (void)sha256; return name; }
void CustomTrackCredit_Format(char *out, size_t size, const char *lev, const char *vrm,
                              int id, const char *author, const char *source)
{
    (void)lev; (void)vrm; (void)id;
    snprintf(out, size, "%s", author && *author ? author : source && *source ? source : "Local package");
}
void CustomPackage_TrackCredit(const struct CustomPackageLocalInfo *local, const char *fallbackAuthor,
                               char *out, size_t size)
{
    CustomTrackCredit_Format(out, size, NULL, NULL, 0, local->author[0] ? local->author : fallbackAuthor, NULL);
}
void UI_DrawTrackCredit(const char *credit, int x, int y, int width, int mode)
{
    DecalFont_DrawLineBox(credit, x, y, width, FONT_SMALL, JUSTIFY_CENTER | WHITE, mode, 0, NULL);
}
#include "../game/230/MM_CustomImport.c"
#include "../game/230/MM_CustomManager.c"
static int fromHub;
static int Config_FromHub(void) { return fromHub; }
#include "../ap/ap_track_collections.h"
static int savedGroup, savedPicks, groupSolo;
static struct AP_CollectionRow fixtureTrack = {"Coco Park 2025", "1.0", "track", 0, 0, 0};
int AP_CollectionOpen(void) { return savedGroup; }
const char *AP_CollectionError(void) { return "Check collections."; }
const char *AP_CollectionName(int index) { (void)index; return "Favorites"; }
int AP_CollectionSize(int index) { return index < 0 ? 0 : savedPicks; }
int AP_CollectionEdit(int index, const char *name, const struct CustomTrackLibrary *library)
{
    (void)name; (void)library;
    fixtureTrack.picked = AP_CollectionSize(index);
    return 1;
}
const struct AP_CollectionRow *AP_CollectionTrack(int row) { (void)row; return &fixtureTrack; }
int AP_CollectionToggle(int row) { (void)row; return fixtureTrack.picked = !fixtureTrack.picked; }
int AP_CollectionSave(void) { savedGroup = 1; savedPicks = fixtureTrack.picked; return 0; }
static int fileCount, fileExports, fileReads, fileAccepts, fileCancels, fileRefused;
int AP_CollectionFiles(void) { return fileCount; }
const char *AP_CollectionFileName(int file) { return file ? "Other.json" : "Friends.json"; }
int AP_CollectionReviewFile(int file, const struct CustomTrackLibrary *library)
{
    CHECK(file == 0 && library == &s_contentLibrary);
    ++fileReads;
    return fileRefused ? -1 : 9;
}
int AP_CollectionShareFile(int index, char *out, size_t capacity)
{
    CHECK(index == 0);
    ++fileExports;
    snprintf(out, capacity, "solo/collections/list-001.json");
    return 1;
}
const char *AP_CollectionReviewName(void) { return "Weekend racing"; }
const struct AP_CollectionRow *AP_CollectionReviewTrack(int row)
{
    static const struct AP_CollectionRow missing = {"Country Speedway", "1.3.0", "", 1, 0, 1};
    static const struct AP_CollectionRow absent = {"Glazed Desert", "1.0.2", "", 1, 1, 0};
    return !row ? &missing : row == 8 ? &absent : &fixtureTrack;
}
const char *AP_CollectionReviewFiles(int row)
{
    static char files[260];
    memset(files, 'a', 259); files[row ? 129 : 259] = 0;
    return files;
}
void AP_CollectionCancel(void) { ++fileCancels; }
int AP_CollectionAccept(void) { ++fileAccepts; return fileRefused ? -1 : savedGroup++; }
int AP_CollectionExport(int index, int solo)
{
    (void)index;
    groupSolo = solo;
    readyYamlState = AP_SOLO_JOB_RUNNING;
    return 1;
}
#include "../game/230/MM_CustomTracks.c"

static void layout_checks(void)
{
    int i, j;
    for (i = 0; i < nboxes; i++)
    {
        const struct Box *a = &boxes[i];
        /* Text in a panel's band stays inside that panel. */
        for (j = 0; j < npanels && ((!MM_CustomImport_Active() && s_importStage != IMPORT_RESULT) ||
                                     s_importStage == IMPORT_CONFIRM); j++)
        {
            const RECT *p = &panels[j];
            if (a->y >= p->y && a->y < p->y + p->h && a->x >= p->x && a->x < p->x + p->w)
                CHECKM(a->x + a->w <= p->x + p->w - 4 && a->y + a->h <= p->y + p->h, a->text);
        }
        for (j = i + 1; j < nboxes; j++)
        {
            const struct Box *b = &boxes[j];
            const int hit = a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
            if (hit) printf("  %s: \"%s\" overlaps \"%s\"\n", frameName, a->text, b->text);
            CHECKM(!hit, frameName);
        }
    }
}

static void dump(const char *name)
{
    const char *dir = getenv("CT_SHOT_DIR");
    char path[600];
    FILE *f;
    int i;
    if (!dir || !name) return;
    snprintf(path, sizeof path, "%s/%s.txt", dir, name);
    f = fopen(path, "w");
    if (!f) return;
    for (i = 0; i < npanels; i++) fprintf(f, "P\t%d\t%d\t%d\t%d\n", panels[i].x, panels[i].y, panels[i].w, panels[i].h);
    for (i = 0; i < nhigh; i++) fprintf(f, "H\t%d\t%d\t%d\t%d\n", highlights[i].x, highlights[i].y, highlights[i].w, highlights[i].h);
    for (i = 0; i < nboxes; i++)
    {
        const int c = boxes[i].flags;
        fprintf(f, "T\t%d\t%d\t%d\t%d\t%s\t%s\n", boxes[i].x, boxes[i].y, boxes[i].w, boxes[i].h,
                c == ORANGE ? "orange" : c == RED ? "red" : c == GRAY ? "gray" : "white", boxes[i].text);
    }
    fclose(f);
}

static int consumed; /* the Options menu would not leave on this frame's Back */
static void frame(int buttons, const char *name)
{
    struct GamepadBuffer pad = {0};
    pad.buttonsTapped = buttons;
    nboxes = 0; npanels = 0; panelsDrawn = 0; nhigh = 0; drawn[0] = 0;
    frameName = name ? name : "";
    consumed = MM_CustomTracks_ConsumesBack(s_customContentSection);
    gt.timer++;
    MM_ConfigProc_CustomTracks(NULL, NULL, &pad);
    layout_checks();
    dump(name);
}
/* Leave Options and come back: a fresh visit. */
static void revisit(void) { gt.timer += 100; }

static void row(int i, const char *title, const char *rev, int scan, int source)
{
    memset(&room[i], 0, sizeof room[i]);
    snprintf(room[i].title, sizeof room[i].title, "%s", title);
    snprintf(room[i].author, sizeof room[i].author, "Pancho");
    snprintf(room[i].revision, sizeof room[i].revision, "%s", rev);
    snprintf(room[i].folder, sizeof room[i].folder, "track-%d", i);
    room[i].lev_bytes = 1200000; room[i].vrm_bytes = 300000;
    room[i].scan = scan; room[i].source = source; room[i].index = i; room[i].locator.bigfile_index = -1;
}

static struct CustomTrackLibraryEntry lib[8];
static void entry(int i, const char *title, const char *version, int trackID, int arcade, int xdelta)
{
    memset(&lib[i], 0, sizeof lib[i]);
    snprintf(lib[i].title, sizeof lib[i].title, "%s", title);
    snprintf(lib[i].version, sizeof lib[i].version, "%s", version);
    snprintf(lib[i].author, sizeof lib[i].author, "Author %d", i);
    snprintf(lib[i].local.uuid, sizeof lib[i].local.uuid, "uuid-%d", trackID ? trackID : 900 + i);
    lib[i].installed = 1; lib[i].local.trackID = trackID; lib[i].local.arcade = arcade; lib[i].local.timeTrial = 1;
    lib[i].local.laps = 3;
    lib[i].local.hasRaceSettings = 1;
    lib[i].local.permissionTrackID = trackID;
    lib[i].local.xdelta = xdelta; lib[i].local.levID = trackID * 10; lib[i].local.vrmID = trackID * 10 + 1;
    if (!arcade) snprintf(lib[i].local.arcadeReason, sizeof lib[i].local.arcadeReason, "Grid: 3 of 8");
}
static void catrow(int i, const char *title, const char *version, int trackID)
{
    memset(&cat[i], 0, sizeof cat[i]);
    snprintf(cat[i].title, sizeof cat[i].title, "%s", title);
    snprintf(cat[i].author, sizeof cat[i].author, "Saphi author");
    snprintf(cat[i].version, sizeof cat[i].version, "%s", version);
    cat[i].trackID = trackID; cat[i].modeTags = 1; cat[i].lev.id = trackID * 10; cat[i].vrm.id = trackID * 10 + 1;
}
/* Drawn text with line breaks as spaces, so wrapped text still matches. */
static int has(const char *s)
{
    static char flat[sizeof drawn];
    size_t i;
    for (i = 0; drawn[i] && i + 1 < sizeof flat; i++) flat[i] = drawn[i] == '\n' ? ' ' : drawn[i];
    flat[i] = 0;
    return strstr(flat, s) != NULL;
}
/* A detail text longer than its lines turns a page every CT_PAGE_FRAMES
   with no input: look through every page (up to four). */
static int has_paged(const char *s, const char *name)
{
    static char all[4 * sizeof drawn];
    static char flat[4 * sizeof drawn];
    size_t i;
    int page, k;
    all[0] = 0;
    for (page = 0; page < 4; page++)
    {
        frame(0, page ? NULL : name);
        if (strlen(all) + strlen(drawn) + 1 < sizeof all) strcat(all, drawn);
        for (k = 0; k < CT_PAGE_FRAMES; k++) frame(0, NULL);
    }
    for (i = 0; all[i] && i + 1 < sizeof flat; i++) flat[i] = all[i] == '\n' ? ' ' : all[i];
    flat[i] = 0;
    return strstr(flat, s) != NULL;
}
/* Move the action cursor to the action with this label. */
static int select_action(const char *label)
{
    int k;
    for (k = 0; k < CT_ACTIONS_MAX + 1; k++)
    {
        char want[64];
        snprintf(want, sizeof want, "%s\n", label);
        frame(0, NULL);
        /* the selected row is drawn orange; find it by trying each position */
        if (s_ctTab == CT_TAB_LIBRARY && s_ctItemCount)
        {
            struct CT_Action a[CT_ACTIONS_MAX]; struct CT_LibView v;
            int n; CT_View(&s_ctItems[s_ctListSel[CT_TAB_LIBRARY]], &v); n = CT_LibraryActions(&s_ctItems[s_ctListSel[CT_TAB_LIBRARY]], &v, a);
            if (s_ctActionSel < n && !strcmp(a[s_ctActionSel].label, label)) return 1;
        }
        else if (s_ctTab == CT_TAB_SEED && s_ctSeedCount)
        {
            struct CT_Action a[CT_ACTIONS_MAX];
            int n = CT_SeedActions(&s_ctSeedRows[s_ctListSel[CT_TAB_SEED]], a);
            if (s_ctActionSel < n && !strcmp(a[s_ctActionSel].label, label)) return 1;
        }
        frame(BTN_DOWN, NULL);
    }
    return 0;
}
static void select_track(const char *title)
{
    int k;
    for (k = 0; k < 40; k++)
    {
        struct CT_LibView v;
        frame(0, NULL);
        CT_View(&s_ctItems[s_ctListSel[CT_TAB_LIBRARY]], &v);
        if (!strcmp(v.title, title)) return;
        frame(BTN_DOWN, NULL);
    }
    CHECKM(0, title);
}

int main(void)
{
    static char longTitle[641];
    data.font_charPixWidth[FONT_SMALL] = 13; data.font_charPixWidth[FONT_BIG] = 17;
    data.font_puncPixWidth[FONT_SMALL] = 7; data.font_puncPixWidth[FONT_BIG] = 11;
    data.font_buttonPixWidth[FONT_SMALL] = 2; data.font_buttonPixWidth[FONT_BIG] = 16;
    sdata->gGT = &gt;
    pkgStatus.state = CTR_CT_MANAGER_READY;
    strcpy(pkgStatus.verifiedPackageSha256, "abc");
    strcpy(pkgStatus.detail, "Ready. Files verified.");

    /* A store with four tracks (Baby T Park installed twice), a catalogue of five. */
    entry(0, "Baby T Park", "1.0.2", 101, 1, 0);
    entry(1, "Baby T Park", "1.0.0", 101, 1, 0);
    strcpy(lib[0].local.uuid, pkg.packageUuid);
    strcpy(lib[1].local.uuid, pkg.packageUuid);
    entry(2, "Arabian Heights Night", "1.0.0", 120, 0, 0);
    entry(3, "Nightmare Fueled Slot 7", "1.0.0", 0, 1, 1);
    entry(4, "Coco Park 2025", "1.0.0", 130, 1, 0);
    s_contentLibrary.entries = lib; s_contentLibrary.count = 5;
    catrow(0, "Baby T Park", "1.0.2", 101);
    catrow(1, "Coco Park 2025", "1.1.0", 130);
    catrow(2, "Coco Park 2025", "1.0.0", 130);
    catrow(3, "Android Alley Remix", "2.0.0", 140);
    catrow(4, "Arcane Garden", "1.0.0", 150);
    strcpy(cat[4].disabledReason, "Files not hosted on Saphi");
    catCount = 5;

    /* 0. The first visit loads the catalogue once. */
    revisit(); frame(0, NULL); CHECK(refreshStarts == 1 && s_saphiRefreshBusy && s_saphiLoaded);
    refreshResult = 1; frame(0, NULL); CHECK(!s_saphiRefreshBusy && s_saphiCatalogue == (void *)2);
    refreshResult = -1; revisit(); frame(0, NULL); CHECK(refreshStarts == 1);

    /* 1. No seed: lands on Library, tab strip focused; Back there is Options'. */
    revisit(); frame(0, "library-tabs");
    CHECK(s_ctTab == CT_TAB_LIBRARY && s_ctFocus == CT_FOCUS_TABS && !consumed);
    frame(0, NULL); CHECK(!consumed);
    CHECK(has("CUSTOM TRACKS") && has("Library") && has("This Seed") && has("Import"));
    saphiBusy = 60; frame(0, "saphi-busy-library"); CHECK(has("Project Saphi is busy, waiting 60s"));
    frame(BTN_RIGHT, "saphi-busy-seed"); CHECK(has("Project Saphi is busy, waiting 60s"));
    frame(BTN_RIGHT, "saphi-busy-import"); CHECK(has("Project Saphi is busy, waiting 60s"));
    frame(BTN_DOWN, "saphi-busy-import-open"); CHECK(has("Project Saphi is busy, waiting 60s"));
    frame(0, "saphi-busy-import-active"); CHECK(has("Project Saphi is busy, waiting 60s"));
    frame(BTN_TRIANGLE, NULL);
    saphiBusy = 0; frame(0, NULL); CHECK(!has("Project Saphi is busy"));
    revisit(); frame(0, NULL);
    /* Union: Baby T Park once, Coco Park once (installed), Android Alley and Arcane Garden from Saphi. */
    CHECK(s_ctItemCount == 6);
    CHECK(!strcmp(CT_ItemTitle(&s_ctItems[0]), "Android Alley Remix") && has("Nightmare Fueled"));
    frame(BTN_RIGHT, NULL); CHECK(s_ctTab == CT_TAB_SEED);
    frame(BTN_R1, NULL); CHECK(s_ctTab == CT_TAB_IMPORT);
    frame(BTN_RIGHT, NULL); CHECK(s_ctTab == CT_TAB_LIBRARY);
    frame(BTN_L1, NULL); CHECK(s_ctTab == CT_TAB_IMPORT);
    frame(BTN_LEFT, NULL); frame(BTN_LEFT, NULL); CHECK(s_ctTab == CT_TAB_LIBRARY);

    /* 2. Enter the list; Back goes to page controls, then tabs, then Options. */
    frame(BTN_DOWN, "library-list"); CHECK(s_ctFocus == CT_FOCUS_LIST);
    CHECK(has("Filter: All") && has("1/6"));
    frame(BTN_DOWN, NULL); CHECK(s_ctListSel[0] == 1);
    frame(BTN_TRIANGLE, NULL); CHECK(consumed && s_ctFocus == CT_FOCUS_CONTROLS);
    frame(0, "library-controls"); CHECK(has("Refresh catalogue") && has("Rescan local files") && has("Search: none"));
    frame(BTN_TRIANGLE, NULL); CHECK(consumed && s_ctFocus == CT_FOCUS_TABS);
    frame(BTN_TRIANGLE, NULL); CHECK(!consumed);

    /* 3. Filters. */
    frame(BTN_CROSS, NULL); frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_CONTROLS);
    frame(BTN_RIGHT, NULL); frame(0, NULL); CHECK(s_ctFilter == CT_FILTER_INSTALLED && s_ctItemCount == 4);
    CHECK(!has("Android Alley Remix"));
    frame(BTN_RIGHT, NULL); frame(0, "library-browse"); CHECK(s_ctFilter == CT_FILTER_BROWSE && s_ctItemCount == 4);
    CHECK(!has("Nightmare Fueled"));
    frame(BTN_RIGHT, NULL); CHECK(s_ctFilter == CT_FILTER_ALL);
    /* Refresh catalogue and Rescan local files are separate controls. */
    frame(BTN_DOWN, NULL); frame(BTN_DOWN, NULL); CHECK(s_ctControlSel[0] == 2);
    frame(BTN_CROSS, NULL); CHECK(refreshStarts == 2 && s_saphiRefreshBusy);
    refreshResult = -2; frame(0, NULL); CHECK(!s_saphiRefreshBusy && s_saphiCatalogue == (void *)2);
    frame(0, "library-offline"); CHECK(has("offline"));
    refreshResult = -1;
    s_contentStoreWanted = 0;
    frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); CHECK(s_contentStoreWanted == 1 && refreshStarts == 2);
    s_contentStoreWanted = 0; s_ctMessage[0] = 0;
    frame(BTN_DOWN, "library-bulk-export"); CHECK(s_ctControlSel[0] == 4 && has("Export tracks"));
    frame(BTN_CROSS | BTN_SQUARE, NULL);
    CHECK(readyYamlStarts == 1 && s_ctExporting && s_ctFocus == CT_FOCUS_CONTROLS);
    revisit();
    frame(BTN_R1, NULL); CHECK(s_ctTab == CT_TAB_LIBRARY && s_ctExporting);
    readyYamlState = AP_SOLO_JOB_DONE;
    frame(0, NULL); CHECK(!s_ctExporting && s_ctSub == CT_SUB_INFO);
    revisit();
    frame(0, "library-bulk-export-saved"); CHECK(has("Exported 21 tracks") && has("ready-tracks-17ac.yaml"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_CONTROLS);
    frame(BTN_UP, NULL);
    /* Search: the keyboard opens; cancel restores the old query. */
    frame(BTN_UP, NULL); frame(BTN_UP, NULL); CHECK(s_ctControlSel[0] == 1);
    strcpy(s_saphiQuery, "coco");
    frame(BTN_CROSS, NULL); CHECK(s_contentSearchEditing && textBegins == 1);
    frame(0, NULL); CHECK(consumed);
    strcpy(s_saphiQuery, "zzz"); textResult = 2; frame(0, NULL);
    CHECK(!s_contentSearchEditing && !strcmp(s_saphiQuery, "coco"));
    frame(0, NULL); CHECK(s_ctItemCount == 1);
    s_saphiQuery[0] = 0;
    frame(BTN_SQUARE, NULL); CHECK(s_ctFocus == CT_FOCUS_LIST);

    /* Combine mode and source filters. Collection edits commit only on Save. */
    frame(BTN_SQUARE, NULL); s_ctControlSel[0] = 5;
    frame(BTN_RIGHT, NULL); frame(0, "library-mode");
    CHECK(s_ctMode == CT_MODE_ARCADE && has("Mode: Arcade"));
    for (int i = 0; i < s_ctItemCount; ++i)
    {
        struct CT_LibView item;
        CT_View(&s_ctItems[i], &item);
        CHECK(item.installed ? item.installed->local.arcade : (item.source && (item.source->modeTags & 1)));
    }
    frame(BTN_LEFT, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL);
    frame(0, "collections-new"); CHECK(s_ctSub == CT_COLLECTION_LIST && has("New collection"));
    frame(BTN_CROSS, NULL); CHECK(s_contentSearchEditing);
    strcpy(s_ctCollectionName, "Favorites"); textResult = 1; frame(0, NULL);
    frame(BTN_CROSS, "collections-edit"); CHECK(s_ctDraftPicks == 1 && !savedGroup);
    CHECK(has("v1.0") && has("Installed"));
    fixtureTrack.missingRelic = 1;
    frame(0, "collections-missing-relic"); CHECK(has("Relic files missing"));
    fixtureTrack.missingRelic = 0;
    frame(BTN_SQUARE, NULL); CHECK(savedGroup && savedPicks && has("Versions saved"));
    frame(BTN_SQUARE, NULL); frame(BTN_CROSS, NULL); CHECK(!s_ctDraftPicks);
    frame(BTN_TRIANGLE, NULL); CHECK(savedPicks && s_ctSub == CT_COLLECTION_LIST);
    frame(BTN_CROSS, "collections-actions"); CHECK(has("Save for Play Solo"));
    CHECK(has("Export collection"));
    frame(BTN_UP, NULL); frame(BTN_CROSS, "collections-exported");
    CHECK(fileExports == 1 && has("solo/collections") && has("list-001"));
    frame(BTN_TRIANGLE, NULL); frame(BTN_UP, NULL); CHECK(has("Import collection"));
    frame(BTN_CROSS, "collections-empty"); CHECK(has("No JSON files") && !fileReads);
    fileCount = 2; frame(BTN_SQUARE, "collections-files"); CHECK(has("Friends.json") && !fileReads);
    fileRefused = 1; frame(BTN_CROSS, NULL); CHECK(has("Check collections") && !fileAccepts);
    fileRefused = 0; frame(BTN_CROSS, "collections-review");
    CHECK(s_ctSub == CT_COLLECTION_REVIEW && has("No Relic") && has("2 missing") && !fileAccepts);
    frame(BTN_UP, "collections-review-end"); CHECK(has("Glazed Desert") && has("Missing"));
    frame(BTN_CROSS, NULL); CHECK(!fileAccepts && s_ctSub == CT_COLLECTION_REVIEW);
    frame(BTN_TRIANGLE, NULL); CHECK(fileCancels == 1 && !fileAccepts && savedGroup == 1);
    frame(BTN_CROSS, NULL); fileRefused = 1; frame(BTN_SQUARE, NULL);
    CHECK(fileAccepts == 1 && savedGroup == 1 && s_ctSub == CT_COLLECTION_REVIEW);
    fileRefused = 0; frame(BTN_SQUARE, NULL);
    CHECK(fileAccepts == 2 && savedGroup == 2 && s_ctSub == CT_COLLECTION_LIST && s_ctGroup == 1);
    frame(BTN_UP, NULL); frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_COLLECTION_ACTIONS);
    frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); CHECK(groupSolo && s_ctExporting == 2);
    readyYamlState = AP_SOLO_JOB_DONE;
    frame(0, NULL); frame(BTN_TRIANGLE, NULL); frame(BTN_SQUARE, NULL);
    CHECK(s_ctFocus == CT_FOCUS_LIST);

    strcpy(s_saphiQuery, "no match");
    frame(0, "library-no-match"); CHECK(!s_ctItemCount && has("Clear filters") && has("0/0"));
    frame(BTN_CROSS, NULL); CHECK(!s_saphiQuery[0] && s_ctItemCount && s_ctFocus == CT_FOCUS_LIST);

    /* 4. Actions on an installed Saphi track with an update. */
    select_track("Coco Park 2025");
    frame(0, "library-detail-update"); CHECK(has("Update available") || has("update"));
    frame(BTN_CROSS, "library-actions"); CHECK(s_ctFocus == CT_FOCUS_ACTIONS);
    CHECK(has("Update to v1.1.0") && has("Versions") && has("Track website") && has("Export YAML") && has("Relic times"));
    CHECK(select_action("Race modes")); frame(BTN_CROSS, NULL); frame(0, "library-race-modes");
    CHECK(has("Race modes") && has("Author 4") && has("Arcade, Time Trial"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS);
    CHECK(select_action("Update to v1.1.0"));
    frame(BTN_CROSS, NULL); CHECK(installStarts == 1 && s_saphiDownloading);
    frame(0, NULL); CHECK(has("Downloading..."));
    installResult = 1; frame(0, NULL); CHECK(!s_saphiDownloading && s_contentStoreWanted);
    installResult = -1; s_contentStoreWanted = 0;
    /* Versions keeps the place: Back returns to the actions. */
    CHECK(select_action("Versions")); frame(BTN_CROSS, "library-versions");
    CHECK(s_ctSub == CT_SUB_VERSIONS && has("v1.1.0") && has("v1.0.0") && has("Installed"));
    CHECK(has("Available") && has("v1.1.0 Arcade") && has("Keep v1.0.0"));
    frame(BTN_DOWN, NULL); CHECK(s_ctSubSel == 1);
    frame(BTN_CROSS, NULL); CHECK(installStarts == 1); /* 1.0.0 is installed: recheck */
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS && s_ctSub == CT_SUB_NONE && s_ctListSel[0] >= 0);
    CHECK(select_action("Track website")); frame(BTN_CROSS, NULL);
    CHECK(urlOpens == 1 && !strcmp(lastURL, "https://www.projectsaphi.com/tracks/130"));
    /* A Ready installed revision has both export actions. */
    CHECK(select_action("Export YAML")); frame(BTN_CROSS, "library-export-store");
    CHECK(s_ctSub == CT_SUB_EXPORT);
    frame(BTN_CROSS, NULL); CHECK(storeYamlCopies == 1 && has("YAML copied"));
    frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); CHECK(storeYamlSaves == 1 && has("Saved to:"));
    frame(BTN_TRIANGLE, NULL);
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_LIST);

    /* 5. A disabled catalogue revision stays listed with its reason. */
    select_track("Arcane Garden");
    frame(0, "library-disabled"); CHECK(has("Files not hosted"));
    frame(BTN_CROSS, NULL); frame(BTN_CROSS, NULL); CHECK(installStarts == 1 && has("Files not hosted"));
    frame(BTN_TRIANGLE, NULL);

    /* 6. An imported track: no source page, Recheck instead of Download. */
    select_track("Nightmare Fueled Slot 7");
    frame(0, NULL); CHECK(has("Imported"));
    frame(BTN_CROSS, NULL); CHECK(has("Recheck files"));
    CHECK(select_action("Track website")); frame(BTN_CROSS, NULL); CHECK(urlOpens == 1 && has("Imported from a patch"));
    CHECK(select_action("Why YAML is unavailable"));
    frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_NONE && has("no known public source"));
    frame(BTN_TRIANGLE, NULL);

    /* 7. Baby T Park: the release profile. Verify, export, relic times. */
    select_track("Baby T Park");
    frame(BTN_CROSS, "library-package-actions"); CHECK(has("Recheck files") && has("Verify / Setup"));
    CHECK(select_action("Verify / Setup")); frame(BTN_CROSS, NULL); CHECK(verifies == 1);
    CHECK(select_action("Export YAML")); frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_EXPORT && consumed == 1);
    frame(BTN_CROSS, NULL); CHECK(clipboardSets == 1 && has("YAML copied"));
    frame(BTN_DOWN, NULL); frame(BTN_CROSS, "library-export-saved"); CHECK(yamlSaves == 1 && has("Saved to:"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS);
    CHECK(select_action("Relic times")); frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_RELIC);
    frame(BTN_UP, NULL); frame(BTN_RIGHT, NULL); frame(BTN_UP, "library-relic");
    CHECK(has("Sapphire") && has("Save") && has("Cancel") && has("Clear relic times"));
    /* Back cancels: nothing saved. */
    frame(BTN_TRIANGLE, NULL); CHECK(relicSaves == 0 && s_ctFocus == CT_FOCUS_ACTIONS && consumed);
    /* Confirm on a digit only moves to Save; Save then refuses invalid times. */
    frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_RELIC);
    frame(BTN_UP, NULL); frame(BTN_CROSS, NULL); CHECK(relicSaves == 0 && s_ctSubSel == CT_RELIC_SAVE);
    frame(BTN_CROSS, NULL); CHECK(relicSaves == 0 && has("Enter all three"));
    s_ctRelicCentis[0] = 7000; s_ctRelicCentis[1] = 8000; s_ctRelicCentis[2] = 9000;
    frame(BTN_CROSS, NULL); CHECK(relicSaves == 0 && has("slower"));
    s_ctRelicCentis[0] = 9000; s_ctRelicCentis[1] = 8000; s_ctRelicCentis[2] = 7000;
    frame(BTN_CROSS, NULL); CHECK(relicSaves == 1 && relicSet);
    frame(BTN_RIGHT, NULL); frame(BTN_RIGHT, NULL); CHECK(s_ctSubSel == CT_RELIC_CLEAR);
    frame(BTN_CROSS, NULL); CHECK(relicClears == 0 && has("Confirm again"));
    frame(BTN_CROSS, NULL); CHECK(relicClears == 1 && has("no Relic Race"));
    frame(BTN_LEFT, NULL); frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_NONE); /* Cancel row */
    /* A package that changes under the editor never saves. */
    CHECK(select_action("Relic times")); frame(BTN_CROSS, NULL);
    strcpy(pkgStatus.verifiedPackageSha256, "def"); frame(0, NULL);
    CHECK(s_ctSub == CT_SUB_NONE && relicSaves == 1);
    frame(0, NULL); CHECK(has("package changed"));
    strcpy(pkgStatus.verifiedPackageSha256, "abc");
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_TABS);

    /* 8. The release profile when no other row lists it (offline, not installed). */
    s_contentLibrary.count = 0; catCount = 0;
    frame(0, NULL); CHECK(s_ctItemCount == 1 && has("Baby T Park"));
    frame(BTN_CROSS, NULL); frame(BTN_CROSS, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS && has("Download v1.0.2"));
    frame(BTN_CROSS, NULL); CHECK(legacyStarts == 1 && s_ctLegacyDownload);
    legacyState = AP_CT_DOWNLOAD_SUCCEEDED; frame(0, NULL); CHECK(!s_ctLegacyDownload && verifies == 2);
    legacyState = AP_CT_DOWNLOAD_IDLE;
    CHECK(select_action("Track website")); frame(BTN_CROSS, NULL); CHECK(!strcmp(lastURL, pkg.sourceUrl));
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);
    pkgStatus.state = CTR_CT_MANAGER_NOT_INSTALLED; s_ctFilter = CT_FILTER_INSTALLED;
    frame(0, "library-empty"); CHECK(s_ctItemCount == 0 && has("No installed tracks"));
    s_ctFilter = CT_FILTER_ALL; pkgStatus.state = CTR_CT_MANAGER_READY;
    s_contentLibrary.count = 5; catCount = 5;

    /* 9. Long names and long errors stay in their panels. */
    memset(longTitle, 'W', 640); longTitle[300] = ' '; longTitle[640] = 0;
    snprintf(lib[4].title, sizeof lib[4].title, "%s", longTitle);
    strcpy(lib[2].local.arcadeReason, "Grid: 3 of 8");
    frame(BTN_CROSS, NULL);
    s_ctListSel[0] = 0;
    for (int k = 0; k < 6; k++) frame(k ? BTN_DOWN : 0, k == 5 ? "library-long-name" : NULL);
    snprintf(s_saphiMessage, sizeof s_saphiMessage, "Files installed, but Play Solo publication failed: %s",
             "the descriptor index could not be written because the folder is read only on this device");
    frame(0, "library-long-error"); CHECK(has("Files installed"));
    s_saphiMessage[0] = 0;
    snprintf(lib[4].title, sizeof lib[4].title, "Coco Park 2025");
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);

    /* 10. This Seed: no seed loaded. */
    frame(BTN_RIGHT, NULL); frame(0, "seed-none"); CHECK(s_ctTab == CT_TAB_SEED && has("No seed loaded"));
    frame(BTN_DOWN, NULL); CHECK(s_ctFocus == CT_FOCUS_CONTROLS);
    frame(BTN_DOWN, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); frame(0, "seed-none-identity"); CHECK(s_ctSub == CT_SUB_INFO && has("No room"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_CONTROLS);
    frame(BTN_TRIANGLE, NULL); frame(BTN_LEFT, NULL);

    /* A connected retail-only seed is loaded even with no custom rows. */
    strcpy(seedName, "AP_RetailOnly");
    seedConnected = 1;
    s_ctTab = CT_TAB_SEED; s_ctFocus = CT_FOCUS_TABS;
    frame(0, "seed-retail-only");
    CHECK(!has("Ready 0/0"));
    CHECK(!has("No seed loaded") && has("no custom tracks") && has("AP_RetailOnly") && has("seed."));
    soloActive = 1; seedName[0] = 0; seedConnected = 0;
    frame(0, "seed-solo-starting");
    CHECK(has("Waiting for seed data") && !has("no custom tracks") && !has("Ready 0/0"));
    strcpy(seedName, "AP_SoloPending"); /* RoomInfo precedes admitted slot data. */
    frame(0, "seed-solo-connecting");
    CHECK(has("Waiting for seed data") && !has("no custom tracks") && !has("Ready 0/0"));
    CT_SeedIdentity(); CHECK(strstr(s_ctInfo, "not loaded yet"));
    s_ctSub = CT_SUB_NONE; s_ctFocus = CT_FOCUS_TABS;
    seedConnected = 1;
    frame(0, "seed-solo-retail-only");
    CHECK(!has("No seed loaded") && has("Play Solo"));
    soloActive = 0;

    /* Refresh failure stays visible with local/package rows present. */
    s_ctTab = CT_TAB_LIBRARY; s_ctFocus = CT_FOCUS_TABS;
    s_saphiRefreshFailed = 1;
    frame(0, "library-offline"); CHECK(has("Could not refresh catalogue.") && has("refresh."));
    s_ctFocus = CT_FOCUS_LIST;
    frame(0, NULL); CHECK(has("Could not refresh catalogue."));
    s_saphiRefreshFailed = 0;
    s_ctFocus = CT_FOCUS_TABS; s_saphiDownloading = 1;
    strcpy(s_saphiMessage, "Downloading 40%");
    frame(0, "library-downloading"); CHECK(has("Downloading 40%"));
    s_saphiDownloading = 0; s_saphiMessage[0] = 0;
    s_ctFocus = CT_FOCUS_LIST;
    pkgStatus.state = CTR_CT_MANAGER_MANIFEST_MISSING;
    select_track("Baby T Park");
    frame(0, NULL); CHECK(has("Installed") && !has("Needs setup"));
    lib[0].installed = lib[1].installed = 0;
    select_track("Baby T Park");
    frame(0, "library-needs-setup"); CHECK(has("Needs setup"));
    lib[0].installed = lib[1].installed = 1;
    pkgStatus.state = CTR_CT_MANAGER_READY;
    s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS;
    frame(0, "import-help"); CHECK(!has("...") && has("Open to choose") && has("review."));
    s_ctTab = CT_TAB_LIBRARY; s_ctFocus = CT_FOCUS_TABS;

    /* 11. A room that misses tracks: the screen opens on This Seed. */
    seedActive = 1; strcpy(seedName, "AP_93412345678901234567");
    row(0, "Baby T Park", "1.0.2", AP_SEED_SCAN_READY, AP_SEED_SOURCE_SAPHI);
    row(1, "Android Alley Remix", "2.0.0", AP_SEED_SCAN_NOT_INSTALLED, AP_SEED_SOURCE_SAPHI);
    row(2, "Coco Park 2025", "1.1.0", AP_SEED_SCAN_MISMATCH, AP_SEED_SOURCE_SAPHI);
    row(3, "Nightmare Fueled Slot 7", "1.0.0", AP_SEED_SCAN_NOT_INSTALLED, AP_SEED_SOURCE_MANUAL);
    strcpy(room[3].locator.patch_name, "nightmarefueled.xdelta"); strcpy(room[3].locator.patch_sha256, "0123456789abcdef");
    room[3].locator.bigfile_index = 57; room[3].registry = AP_SEED_REGISTRY_NOT_LISTED;
    row(4, "Cortex Vortex", "", AP_SEED_SCAN_READY, AP_SEED_SOURCE_BUNDLED); room[4].index = -1;
    roomCount = 5;
    revisit(); frame(0, "seed-tabs"); CHECK(s_ctTab == CT_TAB_SEED && s_ctFocus == CT_FOCUS_CONTROLS && s_ctControlSel[CT_TAB_SEED] == 0);
    /* A6-25: a seed with missing tracks lands on the page controls with
       Review download under the cursor. One press opens the overview. */
    CHECK(has("Review download") && has("Ready 2/5"));
    frame(BTN_CROSS, NULL);
    CHECK(s_ctSub == CT_SUB_INSTALL && seedStarts == 0 && has("2 more need attention"));
    {
        int built = seedRowsBuilt;
        frame(0, NULL); frame(0, NULL);
        CHECK(seedRowsBuilt == built && s_ctSub == CT_SUB_INSTALL);
        consentGen++; frame(0, NULL); CHECK(seedRowsBuilt == ++built);
        registryGen++; frame(0, NULL); CHECK(seedRowsBuilt == ++built);
        roomEpoch++; frame(0, NULL); CHECK(seedRowsBuilt == ++built);
        CHECK(s_ctSub == CT_SUB_NONE && seedStarts == 0);
        seedRescans++; frame(0, NULL); CHECK(seedRowsBuilt == ++built);
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INSTALL && seedStarts == 0);
    }
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_CONTROLS && has("Nothing was installed"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_TABS);
    frame(BTN_DOWN, NULL); CHECK(s_ctFocus == CT_FOCUS_LIST);
    CHECK(has("Missing") && has("Mismatch") && has("Ready 2/5"));
    frame(BTN_DOWN, "seed-missing"); CHECK(has("Needs v2.0.0"));
    frame(BTN_DOWN, NULL); frame(BTN_DOWN, "seed-manual"); CHECK(has("No download"));
    frame(BTN_DOWN, "seed-bundled"); CHECK(has("Comes with the client"));
    /* Track actions. */
    frame(BTN_UP, NULL); frame(BTN_CROSS, "seed-actions");
    CHECK(has("Find local files") && has("Verify files") && has("Track website") && has("Required files") && has("Installed copies"));
    CHECK(select_action("Required files")); frame(BTN_CROSS, NULL); frame(0, "seed-required-files");
    CHECK(s_ctSub == CT_SUB_INFO && has("nightmarefueled") && has("slot 57"));
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS);
    CHECK(select_action("Installed copies")); frame(BTN_CROSS, NULL); frame(0, "seed-copies");
    CHECK(has("imported") && has("seed's version"));
    frame(BTN_TRIANGLE, NULL);
    /* Resolve a manual track: a rescan, then the instructions. */
    CHECK(select_action("Find local files")); { int before = seedRescans; frame(BTN_CROSS, NULL); CHECK(seedRescans == before + 1 && s_ctSub == CT_SUB_INFO); }
    frame(BTN_TRIANGLE, NULL);
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_LIST);
    /* A downloadable track opens the review. */
    s_ctListSel[1] = 1; frame(BTN_CROSS, NULL);
    CHECK(select_action("Review download")); frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INSTALL);
    frame(BTN_TRIANGLE, NULL); frame(0, NULL); CHECK(seedStarts == 0 && s_ctFocus == CT_FOCUS_CONTROLS && has("Nothing was installed"));
    /* The page controls also open the review. Confirm installs once. */
    s_ctControlSel[1] = 0;
    frame(BTN_CROSS, "seed-install-overview");
    CHECK(s_ctSub == CT_SUB_INSTALL && has("Android") && has("1 track") &&
          has("2 more need attention"));
    frame(BTN_CROSS, NULL); CHECK(seedStarts == 1 && s_ctSub == CT_SUB_NONE);
    seedBusy = 1; frame(0, "seed-installing"); CHECK(has("Installing..."));
    { int before = registryRetries; frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); frame(0, NULL); CHECK(registryRetries == before && has("Wait for the install")); }
    frame(BTN_TRIANGLE, NULL); CHECK(s_ctFocus == CT_FOCUS_TABS);
    frame(BTN_RIGHT, NULL); frame(BTN_CROSS, NULL); CHECK(!MM_CustomImport_Active()); /* no import during an install */
    seedBusy = 0; frame(BTN_LEFT, NULL); CHECK(s_ctTab == CT_TAB_SEED);
    frame(BTN_CROSS, NULL); frame(BTN_TRIANGLE, NULL); s_ctControlSel[1] = 1;
    { int before = registryRetries; frame(BTN_CROSS, NULL); frame(0, NULL); CHECK(registryRetries == before + 1 && has("Rescanned. Ready: 2 / 5.")); }
    frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); frame(0, "seed-identity"); CHECK(has("Seed AP_934") && has("Slot AppieCTR"));
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);
    /* All ready: the screen opens on Library. */
    for (int k = 0; k < roomCount; k++) room[k].scan = AP_SEED_SCAN_READY;
    revisit(); frame(0, NULL); CHECK(s_ctTab == CT_TAB_LIBRARY);
    room[1].scan = AP_SEED_SCAN_NOT_INSTALLED; room[2].scan = AP_SEED_SCAN_MISMATCH;
    /* A long permission note must not hide the rest of the manual repair path. */
    {
        struct AP_SeedContentRow manual = room[3];
        manual.scan = AP_SEED_SCAN_NOT_INSTALLED;
        manual.source = AP_SEED_SOURCE_NOT_ALLOWED;
        manual.saphi_track_id = 123;
        memset(manual.permission, 'p', sizeof manual.permission - 1);
        manual.permission[sizeof manual.permission - 1] = 0;
        memset(manual.folder, 'a', sizeof manual.folder - 1);
        manual.folder[sizeof manual.folder - 1] = 0;
        memset(manual.relic_revision, '1', sizeof manual.relic_revision - 1);
        manual.relic_revision[sizeof manual.relic_revision - 1] = 0;
        manual.main_present = 1;
        manual.relic_present = 0;
        CT_RequiredFiles(&manual);
        CHECK(strstr(s_ctInfo, "projectsaphi.com/tracks/123"));
        CHECK(strstr(s_ctInfo, "/original, then Rescan."));
        frame(BTN_TRIANGLE, NULL);
    }
    /* A hub visit keeps the active save without exposing the library or importer. */
    {
        int starts = seedStarts;
        fromHub = 1;
        char hint[256];
        struct AP_SeedContentRow manual = room[3];
        manual.scan = AP_SEED_SCAN_NOT_INSTALLED;
        ap_seed_instruction_for_menu(&manual, hint, sizeof hint, fromHub);
        CHECK(strstr(hint, "main menu") && !strstr(hint, "Select:"));
        CT_EnterPage(); frame(0, NULL);
        CHECK(s_ctTab == CT_TAB_SEED && s_ctFocus == CT_FOCUS_CONTROLS && has("Review download"));
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INSTALL);
        roomEpoch++; frame(BTN_CROSS, NULL);
        CHECK(seedStarts == starts && s_ctSub == CT_SUB_NONE);
        frame(BTN_CROSS, NULL); frame(BTN_CROSS, NULL);
        CHECK(seedStarts == starts + 1);
        frame(BTN_TRIANGLE, NULL);
        frame(BTN_R1, NULL); frame(BTN_LEFT, NULL); frame(BTN_SELECT, NULL);
        CHECK(s_ctTab == CT_TAB_SEED && !MM_CustomImport_Active() && !has("Library"));
        room[1].scan = room[2].scan = AP_SEED_SCAN_READY;
        CT_EnterPage(); frame(0, NULL);
        CHECK(s_ctTab == CT_TAB_SEED && has("Ready 5/5") && !consumed);
        frame(BTN_CROSS, NULL); CHECK(s_ctFocus == CT_FOCUS_LIST);
        frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);
        fromHub = 0; CT_EnterPage(); frame(0, NULL);
        CHECK(s_ctTab == CT_TAB_LIBRARY);
        room[1].scan = AP_SEED_SCAN_NOT_INSTALLED; room[2].scan = AP_SEED_SCAN_MISMATCH;
    }

    /* 11b. A4-36: a list longer than seven rows draws the scroll bar, a shorter one does not. */
    {
        int before;
        revisit(); frame(0, NULL); before = scrollBars;
        s_ctFocus = CT_FOCUS_TABS; /* A6-25 lands on the page controls; the scroll bar lives in the list view */
        s_ctTab = CT_TAB_LIBRARY; frame(0, NULL); CHECK(s_ctItemCount <= 7 && scrollBars == before); /* six items fit */
        s_ctTab = CT_TAB_SEED; frame(0, NULL); CHECK(s_ctSeedCount == 5 && scrollBars == before);
        for (int k = 5; k < 12; k++) { row(k, "Extra track", "1.0.0", AP_SEED_SCAN_READY, AP_SEED_SOURCE_BUNDLED); room[k].index = -1; }
        roomCount = 12; frame(0, NULL); CHECK(s_ctSeedCount == 12 && scrollBars == before + 1); /* one bar, track and thumb */
        CHECK(barVisible == 7 && barTop == 0);
        roomCount = 8; s_ctListSel[1] = 7; frame(0, NULL); CHECK(s_ctSeedCount == 8 && barVisible == 1 && barTop == 7); /* last page: one row drawn */
        roomCount = 12; s_ctListSel[1] = 0; frame(0, NULL); CHECK(barVisible == 7 && barTop == 0);
        before = scrollBars; roomCount = 7; frame(0, NULL); CHECK(s_ctSeedCount == 7 && scrollBars == before);   /* exactly seven fit: no bar */
        roomCount = 5;
    }

    /* A split package only asks for the missing Relic pair. If a pair changes
       before approval, the new transfer requires its own review. */
    {
        struct AP_SeedContentRow backup[5];
        int starts = seedStarts;
        memcpy(backup, room, sizeof backup);
        roomCount = 12;
        for (int k = 1; k < roomCount; ++k)
            row(k, "Installed track", "1.0", AP_SEED_SCAN_READY, AP_SEED_SOURCE_SAPHI);
        row(0, "Country Speedway", "1.3.0", AP_SEED_SCAN_MISSING_FILE, AP_SEED_SOURCE_SAPHI);
        room[0].main_present = 1;
        room[0].relic_lev_bytes = 814372; room[0].relic_vrm_bytes = 458808;
        strcpy(room[0].relic_revision, "1.3.1");
        s_ctListSel[1] = 0;
        revisit(); frame(0, "seed-split");
        CHECK(has("Ready 11/12") && has("Relic files needed") && has("Country Speedway"));
        frame(BTN_CROSS, "seed-split-review");
        CHECK(s_ctSub == CT_SUB_INSTALL && has("Relic v1.3.1") && has("1.3 MB"));
        room[0].main_present = 0;
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_NONE && seedStarts == starts);
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INSTALL);
        planResult = AP_SEED_PLAN_BUSY;
        frame(BTN_CROSS, NULL);
        planResult = AP_SEED_PLAN_OK;
        frame(0, "seed-retry");
        CHECK(has("Retry download") && has("Main, Relic needed") && s_ctSub == CT_SUB_NONE && seedStarts == starts);
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INSTALL && seedStarts == starts);
        frame(BTN_TRIANGLE, NULL); CHECK(seedStarts == starts);
        roomEpoch++;

        /* Seven, eight and nine entries cross a page boundary. Exercise the
           largest possible batch as well as a permission change on approval. */
        const int counts[] = {7, 8, 9, 132};
        const char *titles[] = {"Country Speedway", "Toasty Terrace", "Skater's Retreat",
            "Nightmare Fueled", "DK Pass", "Android Alley", "Autumn Hills", "Snow Valley", "Beach Run"};
        for (int j = 0; j < 4; ++j)
        {
            roomCount = counts[j];
            for (int k = 0; k < roomCount; ++k)
                row(k, k < 9 ? titles[k] : "More tracks", "1.0", AP_SEED_SCAN_NOT_INSTALLED, AP_SEED_SOURCE_SAPHI);
            revisit(); frame(0, NULL);
            frame(BTN_UP, NULL); frame(BTN_CROSS, NULL); CHECK(s_ctListSel[1] == 1);
            frame(BTN_DOWN, NULL);
            frame(BTN_CROSS, j == 2 ? "seed-batch" : NULL);
            CHECK(s_ctSub == CT_SUB_INSTALL && has("Country Speedway"));
            for (int k = 6; k < roomCount; k += 6)
            {
                frame(BTN_CROSS, NULL);
                CHECK(s_ctSub == CT_SUB_INSTALL && s_ctSubSel == k && seedStarts == starts);
            }
            if (j == 2) { frame(0, "seed-batch-last"); CHECK(has("Page 2/2") && has("Beach Run")); }
            if (j == 1) room[0].source = AP_SEED_SOURCE_NOT_ALLOWED;
            frame(j == 0 ? BTN_TRIANGLE : BTN_CROSS, NULL);
            if (j >= 2) ++starts;
            CHECK(s_ctSub == CT_SUB_NONE && seedStarts == starts);
            s_ctListSel[1] = 0;
        }
        memcpy(room, backup, sizeof backup);
        roomCount = 5;
    }

    /* 12. A room without a content plan that names the release profile. */
    seedActive = 0; seedSelected = 1; pkgStatus.state = CTR_CT_MANAGER_NOT_INSTALLED;
    revisit(); frame(0, "seed-legacy"); CHECK(s_ctTab == CT_TAB_SEED && s_ctSeedCount == 1 && has("Review download"));
    /* Legacy rooms also review first. */
    frame(BTN_CROSS, NULL); CHECK(!s_ctLegacyDownload && s_ctSub == CT_SUB_INSTALL);
    frame(BTN_CROSS, NULL); CHECK(legacyStarts == 2 && s_ctLegacyDownload);
    legacyState = AP_CT_DOWNLOAD_FAILED; frame(0, NULL); CHECK(!s_ctLegacyDownload);
    legacyState = AP_CT_DOWNLOAD_IDLE;
    frame(BTN_SQUARE, NULL); frame(BTN_CROSS, NULL); CHECK(s_ctFocus == CT_FOCUS_ACTIONS);
    CHECK(select_action("Track website")); frame(BTN_CROSS, NULL); CHECK(!strcmp(lastURL, pkg.sourceUrl));
    seedSelected = 0; seedActive = 1; pkgStatus.state = CTR_CT_MANAGER_READY;
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);

    /* 13. Import: the tab hosts the importer; Back on its first step returns to the tabs. */
    revisit(); frame(0, NULL); s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS;
    folderCount = 2;
    frame(0, "import-tabs"); CHECK(has("xdelta") && !MM_CustomImport_Active());
    frame(BTN_DOWN, NULL); CHECK(MM_CustomImport_Active() && consumed == 0);
    frame(0, "import-choose"); CHECK(consumed && has("Choose a file") && has("CRASH-30"));
    frame(BTN_TRIANGLE, NULL); CHECK(!MM_CustomImport_Active() && s_ctFocus == CT_FOCUS_TABS);
    /* A4-36: nine patch files make ten rows, so the chooser draws a scroll bar; two files do not. */
    {
        int before = scrollBars;
        folderCount = 9; frame(BTN_DOWN, NULL); frame(0, NULL);
        CHECK(MM_CustomImport_Active() && scrollBars > before && barVisible == 7 && barTop == 0);
        frame(BTN_TRIANGLE, NULL); folderCount = 2; before = scrollBars;
        frame(BTN_DOWN, NULL); frame(0, NULL); CHECK(MM_CustomImport_Active() && scrollBars == before);
        frame(BTN_TRIANGLE, NULL); CHECK(!MM_CustomImport_Active() && s_ctFocus == CT_FOCUS_TABS);
    }
    /* A full import, then the follow-up choices. */
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); CHECK(scanStarts == 1);
    fakeSummary.count = 2;
    fakeSummary.items[0].offered = 1; strcpy(fakeSummary.items[0].title, "Lego Adventure track 3"); strcpy(fakeSummary.items[0].tags, "Race TT Arcade");
    fakeSummary.items[1].offered = 0; strcpy(fakeSummary.items[1].title, "Code changes"); strcpy(fakeSummary.items[1].reason, "Not a track");
    scanState = 1; frame(0, NULL); frame(0, "import-review");
    frame(BTN_CROSS, "import-confirm"); CHECK(xdInstallStarts == 0 && has("Install 1 track"));
    frame(BTN_TRIANGLE, NULL); CHECK(xdInstallStarts == 0 && s_importStage == IMPORT_REVIEW);
    frame(BTN_CROSS, NULL); frame(BTN_CROSS, NULL); CHECK(xdInstallStarts == 1);
    installState = 1; frame(0, "import-result"); CHECK(has("Installed 1 track") || has("Installed 2 tracks"));
    frame(BTN_CROSS, NULL); frame(0, "import-done"); CHECK(s_ctSub == CT_SUB_IMPORT_DONE && has("View in Library") && has("Check This Seed"));
    CHECK(s_contentStoreWanted);
    frame(BTN_DOWN, NULL); { int before = seedRescans; frame(BTN_CROSS, NULL); CHECK(s_ctTab == CT_TAB_SEED && seedRescans == before + 1); }
    /* A failed scan reports the error and still offers the next steps. */
    s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS;
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); scanState = -2; frame(0, "import-failed");
    CHECK(has("does not match"));
    frame(BTN_CROSS, NULL); frame(0, NULL); CHECK(has("Import failed"));
    strcpy(s_saphiQuery, "Old filter");
    frame(BTN_CROSS, NULL); CHECK(s_ctTab == CT_TAB_LIBRARY && s_ctFilter == CT_FILTER_INSTALLED && !s_saphiQuery[0]);

    /* 14. A patch dropped on the window opens Import with it; Select is a shortcut. */
    s_ctFilter = CT_FILTER_ALL; s_ctTab = CT_TAB_LIBRARY; s_ctFocus = CT_FOCUS_LIST; scanState = -1;
    dropState = 1; frame(0, NULL); CHECK(s_ctTab == CT_TAB_IMPORT && MM_CustomImport_Active() && scanStarts == 3);
    frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL); CHECK(!MM_CustomImport_Active());
    s_ctTab = CT_TAB_LIBRARY; s_ctFocus = CT_FOCUS_LIST;
    frame(BTN_SELECT, NULL); CHECK(s_ctTab == CT_TAB_IMPORT && MM_CustomImport_Active());
    frame(BTN_TRIANGLE, NULL);


    /* 15. A2-19: the picker shows what each patch did before, names can be typed, Import all is an explicit review row. */
    revisit(); frame(0, NULL); s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS; scanState = -1; installState = -1;
    folderCount = 2;
    fakeStates[0].state = XDELTA_STATE_IMPORTED; fakeStates[0].imported = 14; fakeStates[0].offered = 14;
    fakeStates[1].state = XDELTA_STATE_FAILED; strcpy(fakeStates[1].reason, "Not an xdelta patch");
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL);
    CHECK(stateStarts > 0);
    frame(0, "import-picker-done"); CHECK(has("Done") && has("Fail") && has("Imported: 14 tracks"));
    frame(BTN_DOWN, NULL); frame(0, "import-picker-failed"); CHECK(has("Failed: Not an xdelta patch") && has("patch-two.xdel") && has("Rescan"));
    {
        const int before = xdInstallStarts, scans = scanStarts;
        frame(BTN_R1, NULL); CHECK(scanStarts == scans);
        frame(BTN_CIRCLE, NULL); CHECK(scanStarts == scans + 1);
        fakeSummary.count = 2;
        scanState = 1; frame(0, NULL);
        CHECK(xdInstallStarts == before && s_importStage == IMPORT_REVIEW);
        frame(BTN_SQUARE, NULL); CHECK(!s_importSelected[0]);
        s_importRow = fakeSummary.count; frame(BTN_CIRCLE, NULL);
        CHECK(xdInstallStarts == before && s_importStage == IMPORT_CONFIRM && s_importSelected[0]);
        frame(BTN_START, NULL); CHECK(s_importStage == IMPORT_REVIEW && !s_importSelected[0]);
        frame(BTN_CIRCLE, NULL); frame(BTN_CIRCLE, NULL);
        CHECK(xdInstallStarts == before + 1);
        installState = 1; frame(0, "import-all-result");
        CHECK(has("Installed 2 tracks") && has("Not imported: 1"));
        frame(BTN_CROSS, NULL); frame(BTN_TRIANGLE, NULL);
    }
    /* Start on scan completion cancels before an install can start. */
    s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS; scanState = -1;
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL);
    {
        const int before = xdInstallStarts;
        frame(BTN_CROSS, NULL); scanState = 1; frame(BTN_START, NULL);
        CHECK(xdInstallStarts == before && s_importStage == IMPORT_CHOOSE);
        frame(BTN_TRIANGLE, NULL); frame(BTN_TRIANGLE, NULL);
    }
    /* Back on the frame a normal scan finishes returns to the picker, as before. */
    s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS; scanState = -1;
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL);
    scanState = 1; frame(BTN_TRIANGLE, NULL); CHECK(s_importStage == IMPORT_CHOOSE);
    scanState = -1;
    frame(BTN_TRIANGLE, NULL);
    /* Review: type a name, a refused name, a cancelled name, then Import all. */
    s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS; scanState = -1;
    frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL);
    scanState = 1; frame(0, NULL); frame(0, "import-review-names");
    CHECK(has("Temporary") && has("Rename"));
    {
        const int begins = textBegins, calls = setTitleCalls, before = xdInstallStarts;
        frame(BTN_L1, NULL); CHECK(textBegins == begins);
        frame(BTN_SELECT, NULL); CHECK(textBegins == begins + 1);
        strcpy(s_importEditText, "Sunset Raceway"); textResult = 1; frame(0, "import-name-commit");
        CHECK(setTitleCalls == calls + 1 && !strcmp(lastTitle, "Sunset Raceway") && has("Sunset Raceway") && has("Custom name"));
        setTitleOk = 0; frame(BTN_SELECT, NULL); strcpy(s_importEditText, "Bad"); textResult = 1; frame(0, "import-name-refused");
        CHECK(has("Name refused")); setTitleOk = 1;
        frame(BTN_SELECT, NULL); frame(0, "import-name-editing"); CHECK(has("Name: ") && has("Keep") && has("Cursor"));
        textResult = 2; frame(0, NULL); CHECK(setTitleCalls == calls + 2);
        /* A3-24: Left/Right on the pad move the text cursor, a tap steps one
           character, a hold scrolls; confirm saves the name edited there. */
        frame(BTN_SELECT, NULL);
        {
            const int end = textCursor;
            rawPadMask = RAW_BTN_LEFT; frame(0, "import-name-cursor-left");
            CHECK(textCursor == end - 1);
            { int i; for (i = 0; i < 20; i++) frame(0, NULL); }
            CHECK(textCursor < end - 1); /* holding scrolls */
            rawPadMask = RAW_BTN_RIGHT; frame(0, "import-name-cursor-right");
            { int i; for (i = 0; i < 20; i++) frame(0, NULL); }
            CHECK(textCursor == end); /* back at the end, clamped */
            rawPadMask = 0;
            textResult = 2; frame(0, NULL);
        }
        frame(BTN_SELECT, NULL);
        {
            int i;
            strcpy(s_importEditText, "Sunse Raceway");
            textLen = (int)strlen(s_importEditText); textCursor = textLen;
            for (i = 0; i < 8; i++) { rawPadMask = RAW_BTN_LEFT; frame(0, NULL); rawPadMask = 0; frame(0, NULL); }
            CHECK(textCursor == 5); /* the gap after "Sunse" */
            sdata->frameCounter |= 0x10; frame(0, "import-name-cursor-shown");
            CHECK(has("Sunse_ Raceway")); /* the blink phase draws the cursor */
            sdata->frameCounter &= ~0x10;
            text_type("t"); textResult = 1; frame(0, "import-name-cursor-commit");
            CHECK(setTitleCalls == calls + 3 && !strcmp(lastTitle, "Sunset Raceway"));
        }
        /* A long space-free name keeps the cursor and the text in view at the
           window's left edge too (Codex round 1: word wrap collapsed the line
           to "Name..." with the cursor hidden). */
        frame(BTN_SELECT, NULL);
        {
            int i;
            memset(s_importEditText, 'A', 60); s_importEditText[60] = 0;
            textLen = 60; textCursor = 60;
            for (i = 0; i < 60; i++) { rawPadMask = RAW_BTN_LEFT; frame(0, NULL); rawPadMask = 0; frame(0, NULL); }
            CHECK(textCursor == 0);
            sdata->frameCounter |= 0x10; frame(0, "import-name-cursor-long");
            CHECK(has("Name: _") && !has("Name..."));
            sdata->frameCounter &= ~0x10;
            textResult = 2; frame(0, NULL);
        }
        frame(BTN_R1, NULL); CHECK(xdInstallStarts == before);
        s_importRow = fakeSummary.count; frame(BTN_CROSS, "import-confirm-rename");
        CHECK(xdInstallStarts == before && s_importCancel && has("Renaming may replace a copy."));
        frame(BTN_CROSS, NULL); CHECK(s_importStage == IMPORT_REVIEW && xdInstallStarts == before);
        frame(BTN_CROSS, NULL); frame(BTN_UP, NULL); frame(BTN_CROSS, NULL); CHECK(xdInstallStarts == before + 1);
        installState = 1; frame(0, NULL); frame(BTN_CROSS, NULL); frame(BTN_TRIANGLE, NULL);
    }
    scanState = -1; installState = -1;

    /* Existing manifest, different version with same title and a replaceable
       old copy. The pending selections never touch the worker on Back. */
    {
        int before = xdInstallStarts;
        struct CustomTrackLibraryEntry old = lib[0];
        size_t oldCount = s_contentLibrary.count;
        s_contentLibrary.count = 1;
        lib[0].installed = 1;
        lib[0].scanFailed = 0;
        memset(lib[0].manifestSha256, 'd', 64);
        lib[0].manifestSha256[64] = 0;
        memset(&fakeSummary, 0, sizeof fakeSummary);
        fakeSummary.count = 3;
        for (int i = 0; i < 3; i++)
        {
            fakeSummary.items[i].offered = 1;
            strcpy(fakeSummary.items[i].title, "Glacier");
            memset(fakeSummary.items[i].pin, 'd' + i, 64);
        }
        fakeSummary.items[2].oldCopy = XDELTA_OLD_REPLACE;
        s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_TABS;
        frame(BTN_CROSS, NULL); frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL);
        scanState = 1; frame(0, NULL); frame(0, "import-duplicates");
        CHECK(!s_importSelected[0] && s_importSelected[1] && !s_importSelected[2]);
        CHECK(has("Keep Glacier") && has("Add Glacier") && has("Skip Glacier"));
        frame(BTN_CROSS, "import-confirm-selected"); CHECK(has("Install 1 track") && has("Skip 2"));
        frame(BTN_TRIANGLE, NULL); frame(BTN_UP, NULL);
        frame(BTN_CROSS, "import-confirm-replace");
        CHECK(s_importCancel && has("Replace 1 old") && has("Recheck 1"));
        frame(BTN_CROSS, NULL);
        CHECK(xdInstallStarts == before && s_importStage == IMPORT_REVIEW);
        CHECK(!s_importSelected[0] && s_importSelected[1] && !s_importSelected[2]);
        frame(BTN_DOWN, NULL); frame(BTN_CROSS, NULL); frame(BTN_CROSS, NULL);
        CHECK(xdInstallStarts == before + 1);
        installState = 1; frame(0, NULL); frame(BTN_CROSS, NULL);
        struct CustomTrackLibraryEntry second = lib[1];
        entry(1, "Glacier", "1.0", 999, 1, 0);
        strcpy(lib[1].manifestSha256, fakeSummary.items[1].pin);
        s_contentLibrary.count = 2;
        libraryBusy = 1; frame(BTN_CROSS, NULL); frame(0, NULL);
        CHECK(s_ctTab == CT_TAB_LIBRARY && s_ctImportFocusPin && s_ctListSel[CT_TAB_LIBRARY] == 0);
        libraryBusy = 0; frame(0, "import-library");
        CHECK(!s_ctImportFocusPin && s_ctListSel[CT_TAB_LIBRARY] == 1 && has("Glacier"));
        lib[1] = second;
        scanState = -1; installState = -1;
        lib[0] = old; s_contentLibrary.count = oldCount;
    }

    /* 12. A4-74: only tracks whose author said yes are offered for download. */
    seedActive = 0; seedSelected = 0; roomCount = 0; seedBusy = 0; seedConnected = 0; seedName[0] = 0;
    s_contentLibrary.count = 5; catCount = 5; pkgStatus.state = CTR_CT_MANAGER_READY;
    s_saphiQuery[0] = 0; s_saphiMessage[0] = 0; s_ctMessage[0] = 0; s_contentStoreWanted = 0;
    revisit(); frame(0, NULL);
    s_ctTab = CT_TAB_LIBRARY; s_ctFocus = CT_FOCUS_LIST; s_ctSub = CT_SUB_NONE; s_ctFilter = CT_FILTER_BROWSE;
    frame(0, NULL); CHECK(s_ctItemCount == 4); /* everything allowed: as in section 3 */
    {
        /* The first visit and Refresh catalogue also fetch the permission list. */
        const int before = consentRefreshes;
        s_ctFocus = CT_FOCUS_CONTROLS; s_ctControlSel[CT_TAB_LIBRARY] = 2;
        frame(BTN_CROSS, NULL); CHECK(consentRefreshes == before + 1);
        refreshResult = 1; frame(0, NULL); refreshResult = -1; s_ctMessage[0] = 0;
        s_ctFocus = CT_FOCUS_LIST;
    }
    /* Android Alley Remix's author has not said yes: Browse leaves it out and says so. */
    permDeny[0] = 140; permDenyCount = 1;
    frame(0, "permission-browse");
    CHECK(s_ctItemCount == 3 && !has("Android Alley Remix") && has("Arcane Garden"));
    s_ctFocus = CT_FOCUS_CONTROLS;
    CHECK(has_paged("1 track not listed: its", "permission-browse-controls") && has_paged("author has not allowed in-game download.", NULL));
    s_ctFilter = CT_FILTER_ALL; frame(0, NULL); CHECK(!has("Android Alley Remix"));
    /* Every catalogue track left out: Browse says why, untruncated. */
    {
        int keep = permDenyCount;
        permDeny[1] = 101; permDeny[2] = 130; permDeny[3] = 150; permDenyCount = 4;
        s_ctFilter = CT_FILTER_BROWSE; s_ctFocus = CT_FOCUS_LIST; frame(0, "permission-none-allowed");
        CHECK(s_ctItemCount == 0 && has("Only author-allowed tracks are listed.") && !has("..."));
        permDenyCount = keep; s_ctFilter = CT_FILTER_ALL;
    }
    /* Coco Park 2025 is installed and its author has not said yes: it stays
       listed and racing, loses Update and Versions, keeps its source page. */
    permDeny[1] = 130; permDenyCount = 2;
    s_ctFocus = CT_FOCUS_LIST; s_ctListSel[CT_TAB_LIBRARY] = 0;
    select_track("Coco Park 2025");
    frame(0, "permission-installed"); CHECK(has("Not allowed by author") && !has("Update available"));
    frame(BTN_CROSS, "permission-installed-actions");
    CHECK(s_ctFocus == CT_FOCUS_ACTIONS && has("Recheck files") && !has("Update to"));
    {
        const int before = installStarts;
        frame(BTN_CROSS, NULL); CHECK(installStarts == before && s_contentStoreWanted == 1);
        s_contentStoreWanted = 0;
        CHECK(select_action("Versions")); frame(BTN_CROSS, "permission-versions-refused");
        CHECK(s_ctSub == CT_SUB_NONE && has("has not allowed"));
        /* The Versions list path, called directly: refused, nothing started. */
        CT_StartSaphiInstall(&cat[2], NULL);
        CHECK(installStarts == before && strstr(s_ctMessage, "has not allowed"));
        CHECK(select_action("Track website")); frame(BTN_CROSS, NULL);
        CHECK(!strcmp(lastURL, "https://www.projectsaphi.com/tracks/130"));
    }
    frame(BTN_TRIANGLE, NULL);
    /* Without the catalogue an installed copy is matched by the Saphi track id it recorded. */
    catCount = 0; s_ctListSel[CT_TAB_LIBRARY] = 0;
    select_track("Coco Park 2025");
    frame(0, "permission-installed-offline"); CHECK(has("Not allowed by author"));
    select_track("Arabian Heights Night"); frame(0, NULL); CHECK(!has("Not allowed by author"));
    /* A Current Seed install (trackID zero, Saphi id recorded) keeps its source page. */
    lib[2].local.trackID = 0; lib[2].local.permissionTrackID = 120;
    select_track("Arabian Heights Night"); frame(BTN_CROSS, NULL);
    CHECK(select_action("Track website")); frame(BTN_CROSS, NULL);
    CHECK(!strcmp(lastURL, "https://www.projectsaphi.com/tracks/120"));
    frame(BTN_TRIANGLE, NULL);
    lib[2].local.trackID = 120;
    catCount = 5;
    /* A cached list works like the live one and says so. */
    permSource = AP_TRACK_CONSENT_SOURCE_CACHED; s_ctFilter = CT_FILTER_BROWSE; s_ctFocus = CT_FOCUS_CONTROLS;
    CHECK(has_paged("2 tracks not listed: their", "permission-cached") && has_paged("(saved list).", NULL));
    /* No list (offline without a cache, or consent.json missing or unreadable):
       nothing is offered, and Browse says why instead of looking empty. */
    permSource = AP_TRACK_CONSENT_SOURCE_NONE; permState = AP_TRACK_CONSENT_UNAVAILABLE;
    s_ctFocus = CT_FOCUS_LIST; frame(0, "permission-unavailable");
    CHECK(s_ctItemCount == 0 && has("Permission list not loaded: no downloads.") && !has("..."));
    s_ctFocus = CT_FOCUS_CONTROLS;
    CHECK(has_paged("The permission list could", "permission-unavailable-controls") && has_paged("not be loaded, so no track is offered for", NULL));
    s_ctFilter = CT_FILTER_ALL; s_ctFocus = CT_FOCUS_LIST; frame(0, NULL);
    CHECK(s_ctItemCount == 4 && has("Coco Park 2025") && has("Nightmare Fueled")); /* installed copies stay */
    permState = AP_TRACK_CONSENT_LOADING; s_ctFilter = CT_FILTER_BROWSE;
    frame(0, "permission-loading"); CHECK(s_ctItemCount == 0 && has("Checking which authors allow"));
    /* The release profile: not allowed and not installed is not listed; installed, it rechecks instead of downloading. */
    permSource = AP_TRACK_CONSENT_SOURCE_LIVE; permState = AP_TRACK_CONSENT_DONE; permDeny[2] = 101; permDenyCount = 3;
    s_contentLibrary.count = 0; catCount = 0; s_ctFilter = CT_FILTER_ALL;
    pkgStatus.state = CTR_CT_MANAGER_NOT_INSTALLED; frame(0, NULL); CHECK(s_ctItemCount == 0);
    pkgStatus.state = CTR_CT_MANAGER_READY; frame(0, NULL); CHECK(s_ctItemCount == 1 && has("Baby T Park"));
    {
        const int before = legacyStarts, verified = verifies;
        s_ctListSel[CT_TAB_LIBRARY] = 0; frame(BTN_CROSS, "permission-package-actions");
        CHECK(has("Recheck files") && !has("Download v"));
        frame(BTN_CROSS, NULL); CHECK(legacyStarts == before && verifies == verified + 1);
    }
    frame(BTN_TRIANGLE, NULL);
    /* This Seed: an allowed missing track downloads; a not-allowed one is
       shown with where to get it and is never queued. */
    s_contentLibrary.count = 5; catCount = 5;
    seedActive = 1; seedConnected = 1; strcpy(seedName, "AP_Permission");
    row(0, "Ancient Lake", "1.2.0", AP_SEED_SCAN_NOT_INSTALLED, AP_SEED_SOURCE_SAPHI);
    row(1, "DK Pass", "1.0.0", AP_SEED_SCAN_NOT_INSTALLED, AP_SEED_SOURCE_NOT_ALLOWED);
    room[1].saphi_track_id = 122;
    snprintf(room[1].permission, sizeof room[1].permission, "The author has not allowed in-game download.");
    roomCount = 2;
    revisit(); frame(0, NULL); CHECK(s_ctTab == CT_TAB_SEED && s_ctFocus == CT_FOCUS_CONTROLS); /* A6-25 landing */
    s_ctFocus = CT_FOCUS_LIST; frame(0, "permission-seed"); CHECK(has("DK Pass"));
    {
        int plan[AP_SEED_ROWS_MAX], queued = 0; uint64_t bytes = 0; char reason[200];
        CHECK(AP_SeedContentInstallPreview(plan, &queued, &bytes, reason, sizeof reason) == AP_SEED_PLAN_OK &&
              queued == 1 && plan[0] == 0);
        CT_RequiredFiles(&s_ctSeedRows[1]);
        CHECK(strstr(s_ctInfo, "has not allowed") && strstr(s_ctInfo, "projectsaphi.com/tracks/122") &&
              strstr(s_ctInfo, "tracks/track-1/original"));
        s_ctSub = CT_SUB_NONE; s_ctFocus = CT_FOCUS_LIST; s_ctListSel[CT_TAB_SEED] = 1;
        CHECK(has_paged("(author has not allowed", "permission-seed-not-allowed"));
        frame(BTN_CROSS, NULL); CHECK(select_action("Track website")); frame(BTN_CROSS, NULL);
        CHECK(!strcmp(lastURL, "https://www.projectsaphi.com/tracks/122"));
        frame(BTN_TRIANGLE, NULL);
        /* Author has not allowed downloads. Show instructions instead. */
        room[0].scan = AP_SEED_SCAN_READY;
        CHECK(ap_seed_install_plan(room, roomCount, 0, plan, &queued, &bytes, reason, sizeof reason) == AP_SEED_PLAN_MANUAL_ONLY &&
              strstr(reason, "has not allowed"));
        const int before = seedStarts;
        s_ctListSel[CT_TAB_SEED] = 0;
        revisit(); frame(0, "seed-manual-landing");
        CHECK(s_ctTab == CT_TAB_SEED && s_ctFocus == CT_FOCUS_CONTROLS && s_ctListSel[CT_TAB_SEED] == 1 &&
              has("DK Pass") && has("Required files") && !has("Review download") && seedStarts == before);
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INFO && seedStarts == before);
        frame(BTN_TRIANGLE, NULL);
        room[1].scan = AP_SEED_SCAN_MISMATCH;
        revisit(); frame(0, "seed-mismatch");
        CHECK(has("File mismatch") && has("Required files") && !has("Review download"));
        frame(BTN_CROSS, NULL); CHECK(s_ctSub == CT_SUB_INFO && seedStarts == before);
        frame(BTN_TRIANGLE, NULL);
        room[1].scan = AP_SEED_SCAN_READY;
        seedRescans++;
        s_ctFocus = CT_FOCUS_LIST;
        frame(0, "permission-seed-ready");
        CHECK(has("DK Pass") && ap_seed_row_state(&s_ctSeedRows[1]) == AP_SEED_STATE_READY);
        CHECK(!has("Review download") && CT_SeedReady() == 2 && seedStarts == before);
        CT_RequiredFiles(&s_ctSeedRows[1]);
        CHECK(strstr(s_ctInfo, "Files verified."));
        room[1].scan = AP_SEED_SCAN_LOAD_FAILED;
        revisit(); frame(0, "seed-load-failed");
        CHECK(s_ctFocus == CT_FOCUS_CONTROLS && has("Load failed") && seedStarts == before);
        CT_RequiredFiles(&s_ctSeedRows[1]);
        CHECK(strstr(s_ctInfo, "The race could not load these files."));
        for (int i = 0; i < 12 && !has("could not load"); i++) frame(BTN_DOWN, NULL);
        frame(0, "seed-load-failed-details"); CHECK(has("could not load"));

        room[1].scan = AP_SEED_SCAN_PATH_TOO_LONG;
        revisit(); frame(0, "seed-path-too-long");
        CHECK(s_ctFocus == CT_FOCUS_CONTROLS && has("Path too long"));
        CT_RequiredFiles(&s_ctSeedRows[1]);
        CHECK(strstr(s_ctInfo, "Shorten the install path"));
        for (int i = 0; i < 12 && !has("Shorten the install"); i++) frame(BTN_DOWN, NULL);
        frame(0, "seed-path-too-long-details"); CHECK(has("Shorten the install"));

        room[1].scan = AP_SEED_SCAN_RACE_GRID_UNSUPPORTED;
        revisit(); frame(0, "seed-grid-refused");
        CHECK(s_ctFocus == CT_FOCUS_CONTROLS && has("No race grid"));
        CT_RequiredFiles(&s_ctSeedRows[1]);
        CHECK(strstr(s_ctInfo, "lacks AI paths") && !strstr(s_ctInfo, "install path"));
        for (int i = 0; i < 12 && !has("lacks AI paths"); i++) frame(BTN_DOWN, NULL);
        frame(0, "seed-grid-refused-details"); CHECK(has("lacks AI paths"));

        /* Availability can change after the first visit, while consent loads. */
        room[0].scan = AP_SEED_SCAN_NOT_INSTALLED;
        room[0].source = AP_SEED_SOURCE_NOT_ALLOWED;
        revisit(); frame(0, NULL);
        CHECK(s_ctFocus == CT_FOCUS_TABS && !has("Review download"));
        room[0].source = AP_SEED_SOURCE_SAPHI;
        consentGen++;
        frame(0, "seed-install-shortcut");
        CHECK(s_ctFocus == CT_FOCUS_TABS && has("Review download"));
        frame(BTN_SQUARE, NULL);
        CHECK(s_ctSub == CT_SUB_INSTALL && seedStarts == before && has("1 more needs attention"));
        frame(BTN_TRIANGLE, NULL);
        frame(BTN_TRIANGLE, NULL);
        frame(BTN_CROSS, "seed-install-list-shortcut");
        CHECK(s_ctFocus == CT_FOCUS_LIST && has("Review download"));
        frame(BTN_SQUARE, NULL);
        CHECK(s_ctSub == CT_SUB_INSTALL && seedStarts == before);
        frame(BTN_TRIANGLE, NULL);
    }
    /* The old single-package room (Baby T Park, not allowed): instructions, never the download. */
    seedActive = 0; seedSelected = 1; roomCount = 0;
    pkgStatus.state = CTR_CT_MANAGER_NOT_INSTALLED;
    revisit(); frame(0, "permission-legacy-seed");
    CHECK(s_ctSeedLegacy && s_ctSeedRows[0].source == AP_SEED_SOURCE_NOT_ALLOWED && s_ctSeedRows[0].saphi_track_id == 101);
    {
        const int before = legacyStarts;
        CT_InstallMissing(); CHECK(legacyStarts == before && s_ctSub == CT_SUB_INFO && strstr(s_ctInfo, "tracks/101"));
        s_ctSub = CT_SUB_NONE;
        CT_Resolve(&s_ctSeedRows[0]); CHECK(legacyStarts == before);
    }
    seedSelected = 0; s_ctSub = CT_SUB_NONE; pkgStatus.state = CTR_CT_MANAGER_READY; permDenyCount = 0;

    {
        struct CustomTrackLibraryEntry entry = {0};
        struct CustomSaphiRevision source = {0};
        struct CT_LibView view = {0};
        char modes[128];
        source.sourceLaps = 3;
        source.relicTicks[0] = 62400; source.relicTicks[1] = 48000; source.relicTicks[2] = 36480;
        entry.installed = 1; entry.local.arcade = 1; entry.local.timeTrial = 1; entry.local.laps = 3;
        entry.local.hasRaceSettings = 1;
        strcpy(entry.local.relicReason, "No verified Relic targets");
        view.installed = &entry;
        CHECK(MM_CustomSourceNeedsRelicUpdate(&source, &entry));
        CT_ModesText(&view, modes, sizeof modes);
        CHECK(strstr(modes, "Arcade, Time Trial") && strstr(modes, "No verified Relic targets"));
        memcpy(entry.local.relicTicks, source.relicTicks, sizeof source.relicTicks);
        entry.local.relic = 1;
        CHECK(!MM_CustomSourceNeedsRelicUpdate(&source, &entry));
        CT_ModesText(&view, modes, sizeof modes);
        CHECK(strstr(modes, "Relic Race") && strstr(modes, "Arcade, Time Trial"));
    }
    {
        entry(0, "Sid House", "1.1.0", 59, 1, 0);
        entry(1, "Sid House", "1.1.0", 59, 1, 0);
        lib[0].local.relic = lib[1].local.relic = 1;
        lib[0].local.relicTicks[0] = 62400;
        lib[1].local.relicTicks[0] = 86400;
        lib[1].local.reviewedRaceData = 1;
        s_contentLibrary.entries = lib;
        s_contentLibrary.count = 2;
        s_saphiCatalogue = NULL;
        s_ctFilter = CT_FILTER_INSTALLED;
        s_saphiQuery[0] = 0;
        CT_BuildLibrary();
        int selected = 0;
        for (int i = 0; i < s_ctItemCount; ++i)
        {
            if (s_ctItems[i].kind != CT_ITEM_INSTALLED) continue;
            struct CT_LibView view;
            CT_View(&s_ctItems[i], &view);
            if (view.trackID != 59) continue;
            CHECK(view.installed == &lib[1] && view.installed->local.relicTicks[0] == 86400);
            selected++;
        }
        CHECK(selected == 1 && lib[0].local.relicTicks[0] == 62400);

        entry(0, "Country Speedway", "1.3.0", 24, 1, 0);
        entry(1, "Country Speedway", "1.3.0", 24, 1, 0);
        lib[0].local.laps = 3;
        lib[0].local.reviewedRaceData = 1;
        lib[1].local.laps = 2;
        struct CustomSaphiRevision authored = {0};
        authored.current = 1;
        authored.sourceLaps = 2;
        CHECK(MM_CustomSourceNeedsRelicUpdate(&authored, &lib[0]));
        CHECK(!MM_CustomSourceNeedsRelicUpdate(&authored, &lib[1]));
        CHECK(MM_CustomInstalledMetadataPreferred(&lib[1], &lib[0]));
        CHECK(!MM_CustomInstalledMetadataPreferred(&lib[0], &lib[1]));
        lib[0].local.reviewedRaceData = 0;
        lib[0].local.hasRaceSettings = 0;
        CHECK(MM_CustomSourceNeedsRelicUpdate(&authored, &lib[0]));
        authored.sourceLaps = 3;
        CHECK(MM_CustomSourceNeedsRelicUpdate(&authored, &lib[0]));

        entry(0, "Country Speedway", "1.3.0", 24, 1, 0);
        catrow(0, "Country Speedway", "1.3.0", 24);
        catrow(1, "Country Speedway", "1.3.1", 24);
        cat[0].current = 1;
        cat[0].sourceLaps = 3;
        cat[0].sca.id = 800;
        cat[1].lev.id = 906;
        cat[1].vrm.id = 907;
        memset(lib[0].manifestSha256, 'a', 64);
        s_contentLibrary.count = 1;
        testCompanion = &cat[1];
        libraryBusy = seedBusy = s_saphiDownloading = 0;
        int older = 0;
        CHECK(!MM_CustomSourceInstalled(&cat[0], &older) && older);
        CT_StartSaphiInstall(&cat[0], NULL);
        CHECK(s_saphiDownloading && repairedRacePin == lib[0].manifestSha256);
        testCompanion = NULL;
    }
    CHECK(scrollBars > 0);
    printf("custom tracks screen: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
