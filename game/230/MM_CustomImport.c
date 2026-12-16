#include <platform/native_menu.h>
/* "Import track files" (xdelta importer, 0.3.0). Included once: by
   MM_ConfigMenu.c in the player client (MM_IMPORT_PLAYER), hosted by the
   Custom Tracks Import tab,
   by MM_CustomManager.c in the authoring builds (decision 35, 2026-10-28).
   Select opens it on Options > Custom Content (authoring builds) or Custom
   Tracks (player client). The player picks a patch through the
   system dialog, from assets/tracks/import/ (Steam Deck Game Mode), or drops
   it on the client window; the patch is read on a worker against the mounted
   disc, and the review list shows one line per found item. Confirm installs
   the selected race tracks in the shared package store. Rooms, Play Solo
   and Arcade resolve that same installed revision. */
#include <platform/native_xdelta_import.h>
#include <platform/native_xdelta_review_layout.h>
#include <platform/native_xdelta_pick.h>
#include <platform/native_disc_image.h>
#include "../../ap/ap_custom_track_download.h"

#ifndef MM_IMPORT_PLAYER
#define IMPORT_WHERE CTR_XDELTA_INSTALL_PACKAGES
#define IMPORT_HINT "Pick or drop an xdelta patch. Its race tracks become packages."
#else
#define IMPORT_WHERE CTR_XDELTA_INSTALL_PACKAGES
#define IMPORT_HINT "Pick or drop a patch."
#endif

#ifdef MM_IMPORT_PLAYER
/* The importer's Play Solo descriptors (ruling of 2026-11-02): each installed
   track with one goes into solo/tracks, so the Play Solo Custom Tracks page
   lists it at once. A track without laps goes into solo/needs-laps: the page
   lists it too and asks the player for its laps first. */
/* The package uuid in a descriptor's JSON ("uuid":"<36 characters>"), or "". */
static void MM_CustomImport_DescriptorUuid(const char *json, char out[37])
{
    const char *at = strstr(json, "\"uuid\":\"");
    out[0] = '\0';
    if (at && strlen(at + 8) >= 37 && at[8 + 36] == '"')
        snprintf(out, 37, "%.36s", at + 8);
}

static int MM_CustomImport_KeepSoloDescriptors(void)
{
    static char json[16384];
    char contentId[65], revision[65];
    /* PS2: what was recorded, by key, version and package uuid: two slots
       may share a key and version, and only the one that published may
       retire its old copy's entry. */
    static struct { char key[65], revision[65], uuid[37]; } kept[CTR_XDELTA_ITEM_MAX];
    int i, j, needsLaps, count = XdeltaImport_InstalledDescriptorCount(), ok = 1, keptCount = 0;
    for (i = 0; i < count; i++)
        if (XdeltaImport_InstalledDescriptor(i, contentId, revision, json, sizeof json, &needsLaps))
        {
            int recorded = AP_Solo_RecordImportedTrack(contentId, revision, json, needsLaps);
            ok &= recorded;
            if (recorded && keptCount < CTR_XDELTA_ITEM_MAX)
            {
                snprintf(kept[keptCount].key, sizeof kept[keptCount].key, "%s", contentId);
                snprintf(kept[keptCount].revision, sizeof kept[keptCount].revision, "%s", revision);
                MM_CustomImport_DescriptorUuid(json, kept[keptCount].uuid);
                keptCount++;
            }
        }
        else ok = 0;
    /* An old slot-titled copy the install replaced (A3-20) stops listing its track. */
    count = XdeltaImport_ReplacedCount();
    for (i = 0; i < count; i++)
    {
        char oldKey[65], newKey[65], newRevision[65], uuid[37];
        if (!XdeltaImport_ReplacedCopy(i, oldKey, revision, uuid, newKey, newRevision)) continue;
        /* The old key lists the track until the new copy (same package) does. */
        for (j = 0; j < keptCount; j++)
            if (!strcmp(kept[j].key, newKey) && !strcmp(kept[j].revision, newRevision) &&
                (!kept[j].uuid[0] || !strcmp(kept[j].uuid, uuid)))
            { ok &= AP_Solo_RetireReplacedTrack(oldKey, revision, uuid, newKey, newRevision); break; }
        if (j == keptCount) ok = 0;
    }
    return ok && XdeltaImport_InstalledDescriptorCount() > 0;
}
#endif

enum { IMPORT_CHOOSE, IMPORT_PICKING, IMPORT_SCANNING, IMPORT_REVIEW, IMPORT_CONFIRM, IMPORT_INSTALLING, IMPORT_RESULT };
static int s_importOpen, s_importStage, s_importFileCount, s_importProgress;
static size_t s_importRow;
static char s_importFiles[CTR_XDELTA_FOLDER_MAX][CTR_XDELTA_NAME_MAX];
static struct XdeltaImportSummary s_importSummary;
static unsigned char s_importSelected[CTR_XDELTA_ITEM_MAX];
#ifdef MM_CUSTOM_TRACKS_SCREEN
/* Compare only exact verified manifests. Metadata in the review is a snapshot,
   never authority to bypass the install worker's full checks. */
static int CT_ImportInstalled(const char *pin);
static unsigned char s_importDuplicate[CTR_XDELTA_ITEM_MAX];
static int s_importCancel, s_importFailed;
#endif
static char s_importMessage[256], s_importPath[4096];
/* The picker's per-file states (hashed on a worker) and the name edit. */
static struct XdeltaPatchState s_importStates[CTR_XDELTA_FOLDER_MAX];
static int s_importStatesWait, s_importEditing, s_importPadPrev;
/* Name-edit cursor (A3-24): the held direction and its repeat counter, so a
   tap steps one character and a hold scrolls after a short settle. */
static int s_importCursorDir, s_importCursorHold;
static char s_importEditText[129], s_importEditBackup[129];

static int MM_CustomImport_Active(void) { return s_importOpen; }

static void MM_CustomImport_Rescan(void)
{
    s_importFileCount = XdeltaImport_ListFolder(NativeAssets_GetAssetDir(), s_importFiles, CTR_XDELTA_FOLDER_MAX);
    if (s_importRow > (size_t)s_importFileCount) s_importRow = 0;
    memset(s_importStates, 0, sizeof s_importStates);
    s_importStatesWait = s_importFileCount > 0 &&
                         XdeltaImport_StartPatchStates(NativeAssets_GetAssetDir(), s_importFiles, s_importFileCount);
}

/* What a folder file has done before, for the list tag and the detail panel. */
static const char *MM_CustomImport_StateTag(int row)
{
    if (row < 0 || row >= s_importFileCount || s_importStatesWait) return "";
    switch (s_importStates[row].state)
    {
    case XDELTA_STATE_IMPORTED: return "Done";
    case XDELTA_STATE_PARTLY: return "Part";
    case XDELTA_STATE_FAILED: return "Fail";
    }
    return "";
}

static void MM_CustomImport_StateText(int row, char *out, size_t size)
{
    const struct XdeltaPatchState *st;
    if (row < 0 || row >= s_importFileCount) { out[0] = 0; return; }
    st = &s_importStates[row];
    if (s_importStatesWait) snprintf(out, size, "Checking past imports...");
    else if (st->state == XDELTA_STATE_IMPORTED)
        snprintf(out, size, "Imported: %d track%s.", st->imported, st->imported == 1 ? "" : "s");
    else if (st->state == XDELTA_STATE_PARTLY)
        snprintf(out, size, "Partly imported: %d of %d tracks.%s%s", st->imported, st->offered, st->reason[0] ? " Last error: " : "", st->reason);
    else if (st->state == XDELTA_STATE_FAILED)
        snprintf(out, size, "Failed: %s", st->reason[0] ? st->reason : "unknown reason");
    else snprintf(out, size, "Not imported yet.");
}

static void MM_CustomImport_Open(void)
{
    s_importOpen = 1;
    s_importStage = IMPORT_CHOOSE;
    s_importRow = 0;
    s_importMessage[0] = 0;
    MM_CustomImport_Rescan();
}

static void MM_CustomImport_StartScan(const char *path);

/* A patch dropped on the window opens the import with it, from the page
   that calls this (Custom Content), and starts it on the choose step. The
   caller leaves a drop waiting while another content job runs. A drop while
   this import is busy (dialog, scan, review, install) is turned away with a
   note, so Back never starts a patch dropped meanwhile. */
static int MM_CustomImport_TakeDrop(void)
{
    char path[4096];
    int state;
    state = XdeltaPick_TakeDrop(path, sizeof path);
    if (!state) return 0;
    if (s_importOpen && s_importStage != IMPORT_CHOOSE)
    {
        if (s_importStage != IMPORT_RESULT)
            snprintf(s_importMessage, sizeof s_importMessage, "Finish or cancel this import first.");
        return 0;
    }
    if (!s_importOpen) MM_CustomImport_Open();
    if (state == 1) MM_CustomImport_StartScan(path);
    else snprintf(s_importMessage, sizeof s_importMessage, "Drop an .xdelta or .vcdiff patch.");
    OtherFX_Play(1, 1);
    return 1;
}

static void MM_CustomImport_StartScan(const char *path)
{
    const char *disc = NativeDiscImage_GetPath();
    snprintf(s_importPath, sizeof s_importPath, "%s", path);
    if (!disc || !*disc) { s_importStage = IMPORT_CHOOSE; snprintf(s_importMessage, sizeof s_importMessage, "No disc mounted."); return; }
    {
        char solo[4200];
        snprintf(solo, sizeof solo, "%s/solo", NativeAssets_GetBaseDir());
        XdeltaImport_SetSoloRoot(solo);
    }
    if (XdeltaImport_StartScan(s_importPath, disc, NativeAssets_GetAssetDir()))
    {
        s_importStage = IMPORT_SCANNING;
        s_importProgress = 0;
        s_importMessage[0] = 0;
    }
    else { s_importStage = IMPORT_CHOOSE; snprintf(s_importMessage, sizeof s_importMessage, "Import unavailable."); }
}

/* Start the install of what is selected. Returns 0 with the reason in the message. */
static int MM_CustomImport_StartInstallSelected(void)
{
    unsigned i, chosen = 0;
    for (i = 0; i < s_importSummary.count; i++) chosen += s_importSelected[i] != 0;
    if (!chosen) { snprintf(s_importMessage, sizeof s_importMessage, "Nothing selected."); return 0; }
    if (XdeltaImport_StartInstall(s_importSelected, s_importSummary.count, NativeAssets_GetAssetDir(), IMPORT_WHERE))
    {
        s_importStage = IMPORT_INSTALLING;
        return 1;
    }
    snprintf(s_importMessage, sizeof s_importMessage, "Could not start the install.");
    return 0;
}

/* Tracks the scan listed but could not offer (not a race track, same track
   twice, failed checks); the review list names each reason. */
static unsigned MM_CustomImport_SkippedTracks(void)
{
    unsigned i, n = 0;
    for (i = 0; i < s_importSummary.count; i++) n += s_importSummary.items[i].bigfileIndex >= 0 && !s_importSelected[i];
    return n;
}

#ifdef MM_CUSTOM_TRACKS_SCREEN
static unsigned char s_importBeforeReview[CTR_XDELTA_ITEM_MAX];

/* Collect the review counts from the exact list that will be submitted.
   The last row may select every eligible track, but Back restores the
   player's personal selection. Skip warnings about non-track patch data. */
struct ImportChanges { unsigned selected, skipped, recheck, replace, keep, renamed; };
static struct ImportChanges MM_CustomImport_Changes(void)
{
    struct ImportChanges changes = {0};
    for (unsigned i = 0; i < s_importSummary.count; i++)
    {
        const struct XdeltaImportItem *item = &s_importSummary.items[i];
        if (!s_importSelected[i])
        {
            changes.skipped += item->bigfileIndex >= 0;
            continue;
        }
        ++changes.selected;
        changes.recheck += s_importDuplicate[i];
        changes.replace += item->oldCopy == XDELTA_OLD_REPLACE;
        changes.keep += item->oldCopy == XDELTA_OLD_KEEP;
        changes.renamed += item->nameSource == XDELTA_NAME_EDITED;
    }
    return changes;
}

static void MM_CustomImport_DrawConfirm(uint32_t *ot)
{
    char line[64];
    struct ImportChanges changes = MM_CustomImport_Changes();
    RECT box = {24, s_importCancel ? 83 : 68, 260, 14};
    snprintf(line, sizeof line, "Install %u track%s", changes.selected, changes.selected == 1 ? "" : "s");
    MM_CustomText_Draw(line, 32, 70, 244, 1, s_importCancel ? WHITE : ORANGE, ot);
    MM_CustomText_Draw("Back to review", 32, 85, 244, 1, s_importCancel ? ORANGE : WHITE, ot);
    CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
    if (changes.replace)
    {
        snprintf(line, sizeof line, "Replace %u old cop%s", changes.replace, changes.replace == 1 ? "y" : "ies");
        MM_CustomText_Draw(line, 32, 112, 244, 2, ORANGE, ot);
    }
    if (changes.renamed)
        MM_CustomText_Draw("Renaming may replace a copy.", 32, 138, 244, 2, WHITE, ot);
    MM_CustomText_Draw("File review", 305, 70, 176, 1, ORANGE, ot);
    snprintf(line, sizeof line, "Import %u", changes.selected - changes.recheck);
    MM_CustomText_Draw(line, 305, 90, 176, 1, WHITE, ot);
    snprintf(line, sizeof line, "Recheck %u", changes.recheck);
    MM_CustomText_Draw(line, 305, 104, 176, 1, WHITE, ot);
    snprintf(line, sizeof line, "Skip %u", changes.skipped);
    MM_CustomText_Draw(line, 305, 118, 176, 1, WHITE, ot);
    if (changes.keep) MM_CustomText_Draw("Keep copies used by rooms", 305, 135, 176, 3, WHITE, ot);
    if (s_importMessage[0]) MM_CustomText_Draw(s_importMessage, 256, 180, 456, 1, JUSTIFY_CENTER | ORANGE, ot);
}
#endif

/* The slim scroll bar of the seven-row file and track lists (A4-36), beside the
   row highlight: the thumb follows the page and the rows it draws. */
static void MM_CustomImport_ScrollBar(size_t count, size_t first, uint32_t *ot)
{
    CTR_MenuDrawScrollBar(284, 66, 7 * 15, (int)count, count - first < 7 ? (int)(count - first) : 7, (int)first, ot);
}

static void MM_CustomImport_Proc(uint32_t *ot, struct GamepadBuffer *pad)
{
    int tapped = pad->buttonsTapped;
    int rawPad = Platform_InputRawGamepadButtons();
    int rawTapped = rawPad & ~s_importPadPrev;
    char line[CTR_XDELTA_TITLE_MAX + 16];
    size_t count = 0, first;
    int detailHeight = 108;
    s_importPadPrev = rawPad;
    if (s_importStatesWait && XdeltaImport_PollPatchStates(s_importStates, CTR_XDELTA_FOLDER_MAX) != 0) s_importStatesWait = 0;
    /* Name entry (review list): the physical pad commits or cancels, as on
       the Library search; typing never reaches the pad buffer. Left/Right
       move the text cursor inside the name instead of navigating (the list
       cursor is frozen for the whole edit). */
    if (s_importEditing)
    {
        if (!NativeText_Result())
        {
            int dir = (rawPad & RAW_BTN_LEFT) ? -1 : (rawPad & RAW_BTN_RIGHT) ? 1 : 0;
            if (dir != s_importCursorDir)
            {
                s_importCursorDir = dir;
                s_importCursorHold = 0;
                if (dir) NativeText_MoveCursor(dir);
            }
            else if (dir && ++s_importCursorHold > 15 && (s_importCursorHold % 3) == 0)
                NativeText_MoveCursor(dir);
            if (rawTapped & CONN_PAD_CANCEL) NativeText_Resolve(2);
            else if (rawTapped & CONN_PAD_COMMIT) NativeText_Resolve(1);
        }
        if (NativeText_Result())
        {
            const int committed = NativeText_Result() == 1;
            NativeText_End();
            s_importEditing = 0;
            s_importCursorDir = 0;
            s_importCursorHold = 0;
            if (committed)
            {
                char *text = s_importEditText;
                while (*text == ' ') text++;
                if (!XdeltaImport_SetItemTitle((unsigned)s_importRow, text))
                    snprintf(s_importMessage, sizeof s_importMessage, "Name refused.");
                else
                {
                    snprintf(s_importSummary.items[s_importRow].title, sizeof s_importSummary.items[s_importRow].title, "%s", text);
                    s_importSummary.items[s_importRow].nameSource = XDELTA_NAME_EDITED;
#ifdef MM_CUSTOM_TRACKS_SCREEN
                    /* A renamed package has a new manifest. Keep any earlier
                       replacement warning until the install rechecks it. */
                    s_importDuplicate[s_importRow] = 0;
#else
                    s_importSummary.items[s_importRow].oldCopy = XDELTA_OLD_NONE;
#endif
                    s_importMessage[0] = 0;
                }
            }
        }
        tapped = 0;
    }
    if (s_importStage == IMPORT_PICKING)
    {
        char picked[4096];
        int state = XdeltaPick_Poll(picked, sizeof picked);
        if (state == 1) MM_CustomImport_StartScan(picked);
        else if (state == 2 || state == -1)
        {
            s_importStage = IMPORT_CHOOSE;
            snprintf(s_importMessage, sizeof s_importMessage, "No file chosen.");
        }
        else if (tapped & (BTN_TRIANGLE | BTN_START))
        {
            /* The dialog may never show (Steam Deck Game Mode): stop waiting. */
            XdeltaPick_Abandon();
            s_importStage = IMPORT_CHOOSE;
            snprintf(s_importMessage, sizeof s_importMessage, "No file chosen.");
            OtherFX_Play(2, 1);
        }
        tapped = 0;
    }
    if (s_importStage == IMPORT_SCANNING)
    {
        char error[256] = {0};
        int state = XdeltaImport_PollScan(&s_importProgress, &s_importSummary, error, sizeof error);
        if (state == 1)
        {
            s_importStage = IMPORT_REVIEW;
            s_importRow = 0;
            for (unsigned i = 0; i < CTR_XDELTA_ITEM_MAX; i++)
                s_importSelected[i] = i < s_importSummary.count && s_importSummary.items[i].offered;
#ifdef MM_CUSTOM_TRACKS_SCREEN
            for (unsigned i = 0; i < s_importSummary.count; i++)
            {
                const struct XdeltaImportItem *item = &s_importSummary.items[i];
                s_importDuplicate[i] = item->offered && CT_ImportInstalled(item->pin);
                if (s_importDuplicate[i] || item->oldCopy == XDELTA_OLD_REPLACE) s_importSelected[i] = 0;
            }
#endif
        }
        else if (state == -2)
        {
#ifdef MM_CUSTOM_TRACKS_SCREEN
            s_importFailed = 1;
#endif
            s_importStage = IMPORT_RESULT;
            snprintf(s_importMessage, sizeof s_importMessage, "%s", error);
            XdeltaImport_DiscardScan();
        }
        /* A cancellation on scan completion must still cancel the review. */
        if ((s_importStage == IMPORT_SCANNING || s_importStage == IMPORT_REVIEW) && (tapped & (BTN_TRIANGLE | BTN_START)))
        {
            XdeltaImport_DiscardScan();
            s_importStage = IMPORT_CHOOSE;
            if (state == 1) MM_CustomImport_Rescan();
            snprintf(s_importMessage, sizeof s_importMessage, "Import cancelled.");
            OtherFX_Play(2, 1);
        }
        tapped = 0;
    }
    if (s_importStage == IMPORT_INSTALLING)
    {
        int installed = 0;
        int published = 1;
        char error[512] = {0};
        int state = XdeltaImport_PollInstall(&installed, error, sizeof error);
        if (state == 1 || state == -2)
        {
            s_importStage = IMPORT_RESULT;
#ifdef MM_CUSTOM_TRACKS_SCREEN
            s_importFailed = state == -2;
#endif
#ifndef MM_IMPORT_PLAYER
            s_contentStoreWanted = 1;
#else
            /* Current Seed shows the new files at once, also after a
               failure part way through the list. */
            if (!AP_SeedContentInstallBusy()) AP_CustomContentRescan();
            published = MM_CustomImport_KeepSoloDescriptors();
#endif
            if (state == -2 && installed && !published)
                snprintf(s_importMessage, sizeof s_importMessage, "%.185s Play Solo update failed.", error);
            else if (state == 1 && !published)
                snprintf(s_importMessage, sizeof s_importMessage, "Files installed. Play Solo update failed.");
            else if (state == 1)
            {
                const unsigned skipped = MM_CustomImport_SkippedTracks();
                snprintf(s_importMessage, sizeof s_importMessage, "Installed %d track%s. Files verified.", installed, installed == 1 ? "" : "s");
                if (skipped)
                {
                    size_t used = strlen(s_importMessage);
                    snprintf(s_importMessage + used, sizeof s_importMessage - used, " Not imported: %u.", skipped);
                }
                {
                    const int replaced = XdeltaImport_ReplacedCount(), kept = XdeltaImport_KeptOldCopies();
                    size_t used = strlen(s_importMessage);
                    if (replaced)
                        snprintf(s_importMessage + used, sizeof s_importMessage - used, " Replaced %d old cop%s.", replaced, replaced == 1 ? "y" : "ies");
                    used = strlen(s_importMessage);
                    if (kept)
                        snprintf(s_importMessage + used, sizeof s_importMessage - used, " Kept %d old cop%s a room uses.", kept, kept == 1 ? "y" : "ies");
                }
            }
            else snprintf(s_importMessage, sizeof s_importMessage, "%.255s", error);
#ifdef MM_IMPORT_PLAYER
            if (state == 1)
            {
                char note[160];
                XdeltaImport_InstalledDescriptorNote(note, sizeof note);
                if (note[0])
                {
                    size_t used = strlen(s_importMessage);
                    snprintf(s_importMessage + used, sizeof s_importMessage - used, " %s.", note);
                }
            }
#endif
        }
        tapped = 0;
    }

    if (s_importStage == IMPORT_CHOOSE && MM_CustomImport_TakeDrop()) tapped = 0;
    if (s_importStage == IMPORT_CHOOSE)
    {
        count = 1 + (size_t)s_importFileCount;
        if (tapped & (BTN_TRIANGLE | BTN_START)) { s_importOpen = 0; OtherFX_Play(2, 1); return; }
        if (tapped & BTN_SQUARE) { MM_CustomImport_Rescan(); count = 1 + (size_t)s_importFileCount; s_importMessage[0] = 0; }
        if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            /* Confirm always scans and opens review. */
            if (s_importRow == 0)
            {
                if (XdeltaPick_Start()) s_importStage = IMPORT_PICKING;
                else { snprintf(s_importMessage, sizeof s_importMessage, "No file dialog. Use the folder."); }
            }
            else
            {
                char path[4096];
                snprintf(path, sizeof path, "%s/tracks/import/%s", NativeAssets_GetAssetDir(), s_importFiles[s_importRow - 1]);
                MM_CustomImport_StartScan(path);
            }
            OtherFX_Play(1, 1);
        }
    }
    else if (s_importStage == IMPORT_REVIEW)
    {
        count = s_importSummary.count + 1; /* Last row imports all. */
        if (tapped & (BTN_TRIANGLE | BTN_START))
        {
            XdeltaImport_DiscardScan();
            s_importStage = IMPORT_CHOOSE;
            s_importRow = 0;
            s_importMessage[0] = 0;
            MM_CustomImport_Rescan();
            OtherFX_Play(2, 1);
            return;
        }
        if ((tapped & BTN_SQUARE) && s_importRow < s_importSummary.count && s_importSummary.items[s_importRow].offered)
        {
            s_importSelected[s_importRow] = !s_importSelected[s_importRow];
            OtherFX_Play(0, 1);
        }
        if ((tapped & BTN_SELECT) && s_importStage == IMPORT_REVIEW && s_importRow < s_importSummary.count && s_importSummary.items[s_importRow].offered)
        {
            {
                /* A title over 128 bytes (a pack descriptor allows more) is cut at a character boundary. */
                const char *title = s_importSummary.items[s_importRow].title;
                size_t n = strlen(title);
                if (n > sizeof s_importEditText - 1)
                {
                    n = sizeof s_importEditText - 1;
                    while (n && ((unsigned char)title[n] & 0xC0) == 0x80) n--;
                }
                memcpy(s_importEditText, title, n);
                s_importEditText[n] = 0;
            }
            snprintf(s_importEditBackup, sizeof s_importEditBackup, "%s", s_importEditText);
            NativeText_Begin(s_importEditText, (int)sizeof s_importEditText, 28, 170, 456, 12, 0);
            NativeText_EnableCursor(); /* this screen draws the cursor */
            s_importEditing = 1;
            s_importCursorDir = 0;
            s_importCursorHold = 0;
            s_importMessage[0] = 0;
            OtherFX_Play(1, 1);
        }
#ifdef MM_CUSTOM_TRACKS_SCREEN
        if (!s_importEditing && (tapped & (BTN_CROSS | BTN_CIRCLE)))
        {
            memcpy(s_importBeforeReview, s_importSelected, sizeof s_importSelected);
            if (s_importRow == s_importSummary.count)
                for (unsigned i = 0; i < s_importSummary.count; i++)
                    s_importSelected[i] = s_importSummary.items[i].offered;
            struct ImportChanges changes = MM_CustomImport_Changes();
            if (!changes.selected)
                snprintf(s_importMessage, sizeof s_importMessage, "None selected.");
            else
            {
                s_importStage = IMPORT_CONFIRM;
                s_importCancel = changes.replace || changes.renamed;
                s_importMessage[0] = 0;
                OtherFX_Play(1, 1);
            }
            tapped = 0;
        }
    }
    else if (s_importStage == IMPORT_CONFIRM)
    {
        if (tapped & (BTN_TRIANGLE | BTN_START) || (s_importCancel && (tapped & (BTN_CROSS | BTN_CIRCLE))))
        {
            memcpy(s_importSelected, s_importBeforeReview, sizeof s_importSelected);
            s_importStage = IMPORT_REVIEW;
            s_importMessage[0] = 0;
            count = s_importSummary.count + 1;
            OtherFX_Play(2, 1);
        }
        else if (tapped & (BTN_UP | BTN_DOWN))
        {
            s_importCancel = !s_importCancel;
            OtherFX_Play(0, 1);
        }
        else if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            if (MM_CustomImport_StartInstallSelected()) OtherFX_Play(1, 1);
        }
        tapped = 0;
#else
        if ((tapped & (BTN_CROSS | BTN_CIRCLE)) && s_importRow == s_importSummary.count)
        {
            /* Import all valid tracks: every offered track, under the names shown. */
            for (unsigned i = 0; i < CTR_XDELTA_ITEM_MAX; i++)
                s_importSelected[i] = i < s_importSummary.count && s_importSummary.items[i].offered;
            MM_CustomImport_StartInstallSelected();
            OtherFX_Play(1, 1);
        }
        else if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            MM_CustomImport_StartInstallSelected();
            OtherFX_Play(1, 1);
        }
#endif
    }
    else if (s_importStage == IMPORT_RESULT)
    {
        if (tapped & (BTN_CROSS | BTN_CIRCLE | BTN_TRIANGLE | BTN_START))
        {
            s_importOpen = 0;
#ifndef MM_IMPORT_PLAYER
            s_contentLibraryTab = 1;
#endif
            OtherFX_Play(2, 1);
            return;
        }
    }
    if (count && (tapped & (BTN_UP | BTN_DOWN)))
    {
        s_importRow = (s_importRow + ((tapped & BTN_UP) ? count - 1 : 1)) % count;
        if (s_importStage == IMPORT_CHOOSE || s_importStage == IMPORT_REVIEW) s_importMessage[0] = 0;
        OtherFX_Play(0, 1);
    }
    if (count && s_importRow >= count) s_importRow = 0;

#ifdef MM_CUSTOM_TRACKS_SCREEN
    DecalFont_DrawLineOT("CUSTOM TRACKS", 256, 24, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
#else
    DecalFont_DrawLineOT("IMPORT TRACK FILES", 256, 24, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
#endif
    if (s_importStage == IMPORT_REVIEW || s_importStage == IMPORT_INSTALLING)
    {
#ifdef MM_CUSTOM_TRACKS_SCREEN
        const struct ImportChanges changes = MM_CustomImport_Changes();
        snprintf(line, sizeof line, s_importStage == IMPORT_REVIEW && !s_importEditing ?
                 "%u selected   SELECT: Rename" : "%u selected", changes.selected);
#else
        unsigned offered = 0;
        for (unsigned i = 0; i < s_importSummary.count; i++) offered += s_importSummary.items[i].offered != 0;
        snprintf(line, sizeof line, s_importStage == IMPORT_REVIEW && !s_importEditing ? "%u track%s   SELECT: Rename" : "%u track%s", offered, offered == 1 ? "" : "s");
#endif
        MM_CustomText_Draw(line, 256, 180, 456, 1, JUSTIFY_CENTER | WHITE, ot);
    }
#ifdef MM_CUSTOM_TRACKS_SCREEN
    if (s_importStage == IMPORT_CONFIRM) MM_CustomImport_DrawConfirm(ot);
    else
#endif
    if (s_importStage == IMPORT_CHOOSE || s_importStage == IMPORT_PICKING)
    {
        first = (s_importRow / 7) * 7;
        for (size_t row = first; row < first + 7 && row < count; row++)
        {
            RECT box = {24, 68 + (int)(row - first) * 15, 260, 14};
            if (row == 0) MM_CustomText_Draw("Choose a file", 32, box.y + 2, 244, 1, row == s_importRow ? ORANGE : WHITE, ot);
            else
            {
                /* A short state tag, then the name (the detail panel shows it whole). */
                MM_CustomText_Draw(MM_CustomImport_StateTag((int)row - 1), 32, box.y + 2, 56, 1, row == s_importRow ? ORANGE : GRAY, ot);
                MM_CustomText_Draw(s_importFiles[row - 1], 92, box.y + 2, 184, 1, row == s_importRow ? ORANGE : WHITE, ot);
            }
            if (row == s_importRow) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
        }
        MM_CustomImport_ScrollBar(count, first, ot);
        if (s_importStage == IMPORT_CHOOSE && s_importRow > 0)
        {
            /* The full file name and what this patch did before. */
            MM_CustomText_Draw(s_importFiles[s_importRow - 1], 305, 68, 176, 3, ORANGE, ot);
            MM_CustomImport_StateText((int)s_importRow - 1, line, sizeof line);
            MM_CustomText_Draw(line, 305, 108, 176, 3, WHITE, ot);
            if (s_importMessage[0]) MM_CustomText_Draw(s_importMessage, 305, 146, 176, 1, WHITE, ot);
        }
        else
            MM_CustomText_Draw(s_importStage == IMPORT_PICKING ? NativeMenu_Labels("Waiting for the file dialog. ^: stop waiting") :
                               s_importMessage[0] ? s_importMessage :
                               IMPORT_HINT " Folder: assets/tracks/import",
                               305, 70, 176, 6, WHITE, ot);
    }
    else if (s_importStage == IMPORT_SCANNING)
    {
        snprintf(line, sizeof line, "%d%%", s_importProgress);
        MM_CustomText_Draw("Reading patch", 32, 84, 244, 1, WHITE, ot);
        MM_CustomText_Draw(line, 32, 99, 244, 1, ORANGE, ot);
    }
    else if (s_importStage == IMPORT_REVIEW || s_importStage == IMPORT_INSTALLING)
    {
        const struct XdeltaImportItem *item = s_importRow < s_importSummary.count ? &s_importSummary.items[s_importRow] : NULL;
        const struct XdeltaReviewLayout layout = XdeltaReview_Layout(!item || item->offered,
            s_importStage == IMPORT_INSTALLING, s_importMessage[0] != 0,
            item && DecalFont_GetLineWidth((char *)item->title, FONT_SMALL) <= 176);
        detailHeight = layout.panelHeight;
        first = (s_importRow / 7) * 7;
        for (size_t row = first; row < first + 7 && row < count; row++)
        {
            RECT box = {24, 68 + (int)(row - first) * 15, 260, 14};
            if (row == s_importSummary.count) {
#ifdef MM_CUSTOM_TRACKS_SCREEN
                MM_CustomText_Draw("Review all tracks", 32, box.y + 2, 244, 1, row == s_importRow ? ORANGE : WHITE, ot);
#else
                MM_CustomText_Draw("Import all tracks", 32, box.y + 2, 244, 1, row == s_importRow ? ORANGE : WHITE, ot);
#endif
                if (row == s_importRow) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
                continue;
            }
            const struct XdeltaImportItem *r = &s_importSummary.items[row];
#ifdef MM_CUSTOM_TRACKS_SCREEN
            const char *action = !s_importSelected[row] ? (s_importDuplicate[row] ? "Keep" : "Skip") :
                s_importDuplicate[row] ? "Check" : r->oldCopy == XDELTA_OLD_REPLACE ? "Replace" : "Add";
            snprintf(line, sizeof line, "%s %s", action, r->title);
            DecalFont_DrawLineBox(line, 32, box.y + 2, 244, FONT_SMALL, row == s_importRow ? ORANGE : r->offered ? WHITE : GRAY,
                                  row == s_importRow ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_LIBRARY, ot);
#else
            snprintf(line, sizeof line, "%s %s", r->offered ? (s_importSelected[row] ? "[x]" : "[ ]") : " - ", r->title);
            MM_CustomText_Draw(line, 32, box.y + 2, 244, 1, row == s_importRow ? ORANGE : r->offered ? WHITE : GRAY, ot);
#endif
            if (row == s_importRow) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
        }
        MM_CustomImport_ScrollBar(count, first, ot);
        if (!count) MM_CustomText_Draw("The patch changes no track files.", 32, 84, 244, 2, WHITE, ot);
        if (item)
        {
            MM_CustomText_Draw(item->title, 305, 70, 176, layout.titleLines, ORANGE, ot);
            MM_CustomText_Draw(item->offered ? item->tags : "Skipped", 305, layout.tagY, 176, 1, WHITE, ot);
            MM_CustomText_Draw(item->offered ? (item->warning[0] ? item->warning :
                                                item->nameSource == XDELTA_NAME_DESCRIPTOR ? "Name from pack" :
                                                item->nameSource == XDELTA_NAME_KNOWN ? "Known name" :
                                                item->nameSource == XDELTA_NAME_TESTER ? "Name from testers" :
                                                item->nameSource == XDELTA_NAME_REGISTRY ? "Registry name" :
                                                item->nameSource == XDELTA_NAME_EDITED ? "Custom name" :
                                                "Temporary name") : item->reason, 305, layout.reasonY, 176,
                               layout.reasonLines, WHITE, ot);
        }
        /* Refusal details can use the hint space when no job or message needs it. */
        if (layout.showStatus) MM_CustomText_Draw(s_importStage == IMPORT_INSTALLING ? "Installing..." :
                           s_importMessage[0] ? s_importMessage :
#ifdef MM_CUSTOM_TRACKS_SCREEN
                           item && s_importDuplicate[s_importRow] ? "Already installed" :
#endif
                           item && item->oldCopy == XDELTA_OLD_REPLACE ? "Replaces old copy" :
                           item && item->oldCopy == XDELTA_OLD_KEEP ? "Room copy kept" :
                           s_importSummary.descriptorNote[0] ? s_importSummary.descriptorNote :
                           s_importSummary.history[0] ? s_importSummary.history :
                           "", 305, 144, 176, 2, ORANGE, ot);
    }
    else
    {
        MM_CustomText_Draw(s_importMessage, 32, 84, 452, 3, WHITE, ot);
    }
    if (s_importEditing)
    {
        /* The cursor is a blinking "_" at its byte offset, the same glyph the
           Connection page shows at the end of the row. A name too long for
           the panel is shown through a window that keeps the cursor in view,
           like the Config string rows show the tail while editing. Both ends
           of the window are trimmed here, whole codepoints at a time: letting
           the draw helper wrap a long space-free run instead would collapse
           the line to "Name..." with the cursor hidden. */
        char name[160];
        size_t tn = strlen(s_importEditText), start = 0, end, at, n;
        int cursor = NativeText_Cursor();
        if (cursor < 0) cursor = 0;
        if ((size_t)cursor > tn) cursor = (int)tn;
        end = tn;
        for (;;)
        {
            n = 6;
            memcpy(name, "Name: ", 6);
            for (at = start; at < end && n + 2 < sizeof name; at++)
            {
                if ((int)at == cursor && (sdata->frameCounter & 0x10)) name[n++] = '_';
                name[n++] = s_importEditText[at];
            }
            if ((int)at == cursor && (sdata->frameCounter & 0x10)) name[n++] = '_';
            name[n] = 0;
            if (DecalFont_GetLineWidth(name, FONT_SMALL) <= 456) break;
            if (start < (size_t)cursor)
            {
                start++;
                while (start < end && ((unsigned char)s_importEditText[start] & 0xC0) == 0x80) start++;
            }
            else
            {
                end--;
                while (end > start && ((unsigned char)s_importEditText[end] & 0xC0) == 0x80) end--;
            }
        }
        MM_CustomText_Draw(name, 28, 172, 456, 1, ORANGE, ot);
        snprintf(line, sizeof line, "%s", NativeMenu_Labels("Left/Right: Cursor   *: Keep   ^: Cancel"));
    }
    else if (s_importStage == IMPORT_INSTALLING)
    {
        snprintf(line, sizeof line, "Installing...");
    }
#ifdef MM_CUSTOM_TRACKS_SCREEN
    else if (s_importStage == IMPORT_CONFIRM)
        snprintf(line, sizeof line, "%s", NativeMenu_Labels("*: Confirm   ^: Cancel"));
    else if (s_importStage == IMPORT_REVIEW)
        snprintf(line, sizeof line, "%s", s_importRow == s_importSummary.count ?
                 NativeMenu_Labels("*: Review all   ^: Back") : NativeMenu_Labels("[: Pick  *: Review  ^: Back"));
#else
    else if (s_importStage == IMPORT_REVIEW)
    {
        snprintf(line, sizeof line, "%s", s_importRow == s_importSummary.count ?
                 NativeMenu_Labels("*: Import all  ^: Back") : NativeMenu_Labels("[: Pick  *: Install  ^: Back"));
    }
#endif
#ifndef MM_IMPORT_PLAYER
#define IMPORT_DONE NativeMenu_Labels("*: Installed tracks")
#else
#define IMPORT_DONE NativeMenu_Labels("*: Done")
#endif
    else snprintf(line, sizeof line, "%s", s_importStage == IMPORT_RESULT ? IMPORT_DONE :
                  s_importStage == IMPORT_SCANNING || s_importStage == IMPORT_PICKING ? NativeMenu_Labels("^: Cancel") : NativeMenu_Labels("*: Open   [: Rescan   ^: Back"));
    {
        char busy[80];
        if (ap_custom_track_download_busy(busy, sizeof busy)) snprintf(line, sizeof line, "%s", busy);
    }
    MM_CustomText_Draw(line, 256, 196, 456, 1, JUSTIFY_CENTER | WHITE, ot);
    {
        RECT listBox = {20, 64, 268, 108}, detailBox = {297, 64, 190, detailHeight};
        RECTMENU_DrawInnerRect(&listBox, 0, ot);
        RECTMENU_DrawInnerRect(&detailBox, 0, ot);
    }
}
