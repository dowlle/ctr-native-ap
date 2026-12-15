#include <platform/native_menu.h>
/* Custom Tracks (0.3.0-alpha2, A2-4): Options > Custom Tracks in the player
   client, one screen with three tabs. It replaces the old Custom Content page
   (Current Seed tab and package page) and the Track Library page; every
   action of those pages is reachable here (migration table in the One Custom
   Tracks screen proposal, 2026-11-03).

     Library    every track in the shared track store, plus the Project Saphi
                catalogue. Filter All / Installed / Browse, Search, Refresh
                catalogue, Rescan local files. Confirm on a track opens its
                actions: download, update or recheck, versions, source page,
                Export YAML, and for a track with a release profile also
                Verify / Finish setup and Relic times.
     This Seed  the tracks the connected room or Play Solo seed needs, Ready,
                Missing, File mismatch and so on, against the same store.
                Review download, Rescan files, Room details and Next issue.
                Per track, check local copies, verify files and view sources.
     Import     hosts the xdelta importer (MM_CustomImport.c) unchanged; a
                drop on the window opens it here.

   The screen opens on This Seed only when the loaded seed misses tracks,
   otherwise on Library (ruled 2026-11-04 19:38 CET). Two panels as on the
   Track Manager: list (20,64,268,108) with seven rows, details (297,64,190,
   108). Navigation (controller map in the proposal): Left / Right or L1 / R1
   change tabs on the tab strip, Down or Confirm enters the tab. In a list,
   Back goes to the tab's page controls, then to the tab strip, then to
   Options. Back is never an install or delete. Included by MM_ConfigMenu.c
   after MM_CustomManager.c; tools/test-custom-tracks-screen.c drives it. */

#include "../../ap/ap_net.h" // ap_net_seed_name, ap_net_slot_name: Seed identity
#include "../../ap/ap_track_consent.h" // the track author permission check (A4-74)
#include "../../ap/ap_track_registry.h"
#include "../../ap/ap_solo.h"
#include "../../ap/ap_track_collections.h"
#include "../../ap/ap_content_plan.h"
#include <platform/native_track_credit.h>

enum { CT_TAB_LIBRARY, CT_TAB_SEED, CT_TAB_IMPORT, CT_TAB_COUNT };
enum { CT_FOCUS_TABS, CT_FOCUS_LIST, CT_FOCUS_CONTROLS, CT_FOCUS_ACTIONS, CT_FOCUS_SUB };
enum { CT_SUB_NONE, CT_SUB_VERSIONS, CT_SUB_EXPORT, CT_SUB_RELIC, CT_SUB_INFO, CT_SUB_INSTALL, CT_SUB_IMPORT_DONE };
enum { CT_FILTER_ALL, CT_FILTER_INSTALLED, CT_FILTER_BROWSE, CT_FILTER_COUNT };
enum { CT_MODE_ALL, CT_MODE_ARCADE, CT_MODE_TT, CT_MODE_RELIC, CT_MODE_COUNT };
enum { CT_COLLECTION_LIST = 50, CT_COLLECTION_ACTIONS, CT_COLLECTION_EDIT, CT_COLLECTION_FILES,
       CT_COLLECTION_REVIEW, CT_COLLECTION_NAME };
static const char *const s_ctModes[] = {"All", "Arcade", "Time Trial", "Relic Race"};
static int s_ctMode;
static void CT_LibraryResetMode(void) { s_ctMode = CT_MODE_ALL; }
enum { CT_ITEM_INSTALLED, CT_ITEM_CATALOGUE, CT_ITEM_PACKAGE };

#define CT_LIST_X 32
#define CT_LIST_W 244
#define CT_ROW_Y0 68
#define CT_ROW_H 15
#define CT_ROWS 7
#define CT_DETAIL_X 305
#define CT_DETAIL_W 176
#define CT_LINE_H 12
#define CT_TAB_Y 52
#define CT_STATUS_Y 180
#define CT_HINT_Y 196
#define CT_PAGE_FRAMES 150 /* a detail text longer than its lines turns a page every 2.5 s */
#define CT_TEXT_MAX 1024
/* Manual install help includes the permission note, revision, URL and folder. */
#define CT_INSTRUCTION_MAX 384
#define CT_ACTIONS_MAX 8

static const char *const s_ctTabNames[CT_TAB_COUNT] = {"Library", "This Seed", "Import"};
static const char *const s_ctFilterNames[CT_FILTER_COUNT] = {"All", "Installed", "Browse"};

static int s_ctTab, s_ctFocus, s_ctSub, s_ctFilter;
static int s_ctListSel[CT_TAB_COUNT], s_ctControlSel[CT_TAB_COUNT], s_ctActionSel, s_ctSubSel;
static int s_ctInfoTop, s_ctClearArmed;
static unsigned int s_ctLastFrame;
static int s_ctEntering;
static uint64_t s_ctHubEpoch;

/* Pausing can freeze the game timer. A menu entry is authoritative even
   when no timer ticks separate two visits or two Adventure saves. */
static void CT_EnterPage(void)
{
    s_ctEntering = 1;
}
static char s_ctMessage[512];
static char s_ctInfoTitle[160], s_ctInfo[CT_TEXT_MAX];
static int s_ctLegacyDownload; /* the release-profile package download (old package page) runs */
static int s_ctInfoReturn; /* focus an info view returns to */
static unsigned int s_ctPageClock; /* frames since the last button: long texts start on page 1 */

/* ---- text --------------------------------------------------------------- */

/* Wrap plain text into lines of `width` pixels, breaking at spaces, and long
   words where they must. Returns the line count (at most max). */
static int CT_Wrap(const char *text, int width, char lines[][128], int max)
{
    char plain[CT_TEXT_MAX];
    const char *p = plain;
    int count = 0;
    ap_seed_plain_text(text ? text : "", plain, sizeof plain);
    while (*p && count < max)
    {
        size_t n = 0, cut = 0;
        char *line = lines[count];
        if (*p == ' ') { p++; continue; }
        while (p[n] && n + 1 < 128)
        {
            line[n] = p[n];
            line[n + 1] = 0;
            if (DecalFont_GetLineWidth(line, FONT_SMALL) > width) break;
            if (p[n] == ' ') cut = n;
            n++;
        }
        if (p[n] && cut > 0) n = cut;
        if (n == 0) n = 1;
        line[n] = 0;
        while (n > 0 && line[n - 1] == ' ') line[--n] = 0;
        p += strlen(line);
        count++;
    }
    return count;
}

/* Up to `lines` lines at (x, y). Longer text turns pages on the frame clock,
   so a full name or a long message is readable without a button. */
static void CT_DrawPaged(const char *text, int x, int y, int width, int lines, int flags, uint32_t *ot)
{
    static char wrapped[40][128];
    int total = CT_Wrap(text, width, wrapped, 40), pages, page, i;
    if (lines <= 0 || total == 0) return;
    pages = (total + lines - 1) / lines;
    page = pages > 1 ? (int)(s_ctPageClock / CT_PAGE_FRAMES) % pages : 0;
    for (i = 0; i < lines && page * lines + i < total; i++)
        DecalFont_DrawLineOT(wrapped[page * lines + i], x, y + i * CT_LINE_H, FONT_SMALL, flags, ot);
}

/* Cut one line to `width` pixels at any character, ending in "...". */
static void CT_Fit(const char *text, char *out, size_t size, int width)
{
    size_t n;
    ap_seed_plain_text(text, out, size);
    n = strlen(out);
    while (n > 0 && DecalFont_GetLineWidth(out, FONT_SMALL) > width)
    {
        n--;
        if (n + 4 > size) continue;
        memcpy(out + n, "...", 4);
    }
}

static void CT_SetMessage(const char *text)
{
    snprintf(s_ctMessage, sizeof s_ctMessage, "%s", text ? text : "");
}

static void CT_Row(int row, const char *text, int selected, int flags, uint32_t *ot)
{
    RECT box = {24, CT_ROW_Y0 + row * CT_ROW_H, 260, 14};
    char plain[640];
    ap_seed_plain_text(text, plain, sizeof plain);
    DecalFont_DrawLineBox(plain, CT_LIST_X, box.y + 2, CT_LIST_W, FONT_SMALL,
        selected ? ORANGE : flags, selected ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_LIBRARY, ot);
    if (selected) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
}

/* A row with a right-hand state column, the title cut to the space left. */
static void CT_RowState(int row, const char *title, const char *state, int selected, int stateFlags, uint32_t *ot)
{
    RECT box = {24, CT_ROW_Y0 + row * CT_ROW_H, 260, 14};
    char plain[640];
    int stateW = DecalFont_GetLineWidth((char *)state, FONT_SMALL);
    ap_seed_plain_text(title, plain, sizeof plain);
    DecalFont_DrawLineBox(plain, CT_LIST_X, box.y + 2, CT_LIST_W - stateW - 10, FONT_SMALL,
        selected ? ORANGE : WHITE, selected ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_LIBRARY, ot);
    DecalFont_DrawLineOT((char *)state, CT_LIST_X + CT_LIST_W, box.y + 2, FONT_SMALL, JUSTIFY_RIGHT | stateFlags, ot);
    if (selected) CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
}

static void CT_Footer(const char *status, const char *hint, uint32_t *ot)
{
    char busy[80];
    if (hint && ap_custom_track_download_busy(busy, sizeof busy)) hint = busy;
    if (status && *status) MM_CustomText_Draw(status, 256, CT_STATUS_Y, 456, 1, JUSTIFY_CENTER | WHITE, ot);
    if (hint && *hint) MM_CustomText_Draw(hint, 256, CT_HINT_Y, 456, 1, JUSTIFY_CENTER | WHITE, ot);
}

/* Rows 0..count-1 shown seven at a time around `selected`. */
static int CT_First(int selected) { return selected < 0 ? 0 : (selected / CT_ROWS) * CT_ROWS; }

/* The slim scroll bar of a list with more than CT_ROWS rows (A4-36): right of
   the row highlight, inside the list panel. These lists show a whole page of
   seven rows at a time, so the thumb follows the page and the rows it draws
   (a last page can hold fewer than seven). */
static void CT_ScrollBar(int total, int first, uint32_t *ot)
{
    const int shown = total - first < CT_ROWS ? total - first : CT_ROWS;
    CTR_MenuDrawScrollBar(284, CT_ROW_Y0 - 2, CT_ROWS * CT_ROW_H, total, shown, first, ot);
}

static int CT_Step(int value, int count, int tapped)
{
    if (count <= 0) return 0;
    int next = value < count ? value : count - 1;
    if (tapped & BTN_UP) { OtherFX_Play(0, 1); next = (value + count - 1) % count; }
    else if (tapped & BTN_DOWN) { OtherFX_Play(0, 1); next = (value + 1) % count; }
    if (next != value) DecalFont_ResetLineBox(TEXT_SLOT_LIBRARY);
    return next;
}

/* ---- the release-profile package (old package page) --------------------- */

/* The Saphi track id at the end of a release profile's source URL
   (".../tracks/101"), 0 when there is none. */
static int CT_PackageTrackID(void)
{
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    const char *slash;
    if (!package || !package->sourceUrl) return 0;
    slash = strrchr(package->sourceUrl, '/');
    return slash ? atoi(slash + 1) : 0;
}

/* ---- Library ------------------------------------------------------------ */

struct CT_LibItem { int kind; size_t index; };
static struct CT_LibItem s_ctItems[CTR_LIBRARY_MAX + 1];
static const char *s_ctImportFocusPin;
static int s_ctItemCount;

struct CT_LibView
{
    const struct CustomTrackLibraryEntry *installed; /* the installed revision shown */
    const struct CustomSaphiRevision *source;        /* the preferred catalogue revision */
    const struct CustomTrackLibraryEntry *exact;     /* installed copy of exactly that revision */
    int older;      /* an older revision is installed: Update */
    int trackID;    /* Saphi track id, 0 when unknown */
    int package;    /* the track has the release profile (setup, relic times) */
    int allowed;    /* A4-74: its author allowed in-game download (Download, Update, Versions) */
    const char *title, *version, *author;
};

/* A4-74: catalogue tracks the Library leaves out because their author has
   not allowed in-game download (counted per Saphi track, not installed). */
static int s_ctNotAllowed;

static int CT_RevisionAllowed(const struct CustomSaphiRevision *r)
{
    return r && ap_track_permission(r->trackID, r->authorID, r->saphiPermission, NULL) == AP_TRACK_PERMISSION_ALLOW;
}

/* The permission list's state for the page controls, "" when it is loaded
   and nothing is left out. */
static void CT_PermissionLine(char *out, size_t size)
{
    int source = AP_TRACK_CONSENT_SOURCE_NONE;
    const int state = ap_track_consent_status(&source, NULL, 0);
    out[0] = 0;
    if (source == AP_TRACK_CONSENT_SOURCE_NONE)
        snprintf(out, size, "%s", state == AP_TRACK_CONSENT_LOADING || state == AP_TRACK_CONSENT_IDLE ?
                 "Checking which authors allow in-game download..." :
                 "The permission list could not be loaded, so no track is offered for download.");
    else if (s_ctNotAllowed)
        snprintf(out, size, "%d track%s not listed: %s author%s not allowed in-game download%s.", s_ctNotAllowed,
                 s_ctNotAllowed == 1 ? "" : "s", s_ctNotAllowed == 1 ? "its" : "their",
                 s_ctNotAllowed == 1 ? " has" : "s have", source == AP_TRACK_CONSENT_SOURCE_CACHED ? " (saved list)" : "");
}

/* The two-line status slot of the Library detail: short, so it fits
   without paging. The actions say it in full. */
static const char *CT_PermissionShort(void)
{
    int source = AP_TRACK_CONSENT_SOURCE_NONE;
    const int state = ap_track_consent_status(&source, NULL, 0);
    if (source != AP_TRACK_CONSENT_SOURCE_NONE) return "Not allowed by author";
    return state == AP_TRACK_CONSENT_LOADING || state == AP_TRACK_CONSENT_IDLE ? "Checking permission..." : "Download off: no list";
}

/* Browse with every catalogue track left out: why, instead of an empty page. */
static const char *CT_PermissionEmpty(void)
{
    int source = AP_TRACK_CONSENT_SOURCE_NONE;
    const int state = ap_track_consent_status(&source, NULL, 0);
    if (source != AP_TRACK_CONSENT_SOURCE_NONE)
        return "Only author-allowed tracks are listed.";
    return state == AP_TRACK_CONSENT_LOADING || state == AP_TRACK_CONSENT_IDLE ?
           "Checking which authors allow in-game download..." :
           "Permission list not loaded: no downloads.";
}

/* A refresh can replace the selected revision without changing its title or
   row index. Copy its identity before the catalogue/store can be replaced. */
static void CT_LibraryMarqueeOwner(const struct CT_LibItem *item, const struct CT_LibView *view)
{
    static char previous[1024];
    char owner[1024];
    owner[0] = 0;
    if (item && item->kind == CT_ITEM_INSTALLED && view->installed)
        snprintf(owner, sizeof owner, "installed:%s", view->installed->manifestSha256);
    else if (item && item->kind == CT_ITEM_CATALOGUE && view->source)
    {
        const struct CustomSaphiRevision *r = view->source;
        snprintf(owner, sizeof owner, "source:%d:%s:%d:%u:%u:%s:%d:%u:%u:%s:%d:%u:%u:%s",
                 r->trackID, r->version, r->lev.id, r->lev.bytes, r->lev.crc32, r->lev.path,
                 r->vrm.id, r->vrm.bytes, r->vrm.crc32, r->vrm.path,
                 r->sca.id, r->sca.bytes, r->sca.crc32, r->sca.path);
    }
    else if (item && item->kind == CT_ITEM_PACKAGE)
    {
        const struct CustomTrackManagerPackage *p = AP_CustomContentPackage();
        snprintf(owner, sizeof owner, "package:%s:%s:%s:%s", p->packageUuid,
                 p->version, p->levSha256, p->vrmSha256);
    }
    if (!strcmp(previous, owner)) return;
    snprintf(previous, sizeof previous, "%s", owner);
    DecalFont_ResetLineBox(TEXT_SLOT_LIBRARY);
}

static int CT_SourcePreferred(const struct CustomSaphiRevision *a, const struct CustomSaphiRevision *b)
{
    if (a->current == b->current && ((a->modeTags ^ b->modeTags) & 1) &&
        ((a->modeTags | b->modeTags) & 4) && !a->disabledReason[0] && !b->disabledReason[0])
    {
        const int aPaired = CustomSaphi_FindRelicCompanion(s_saphiCatalogue, a) != NULL;
        const int bPaired = CustomSaphi_FindRelicCompanion(s_saphiCatalogue, b) != NULL;
        if (aPaired != bPaired) return aPaired;
    }
    return MM_CustomSourcePreferred(a, b);
}

static const struct CustomSaphiRevision *CT_PreferredSource(int trackID)
{
    const struct CustomSaphiRevision *best = NULL;
    size_t i;
    if (trackID <= 0) return NULL;
    for (i = 0; i < CustomSaphi_Count(s_saphiCatalogue); i++)
    {
        const struct CustomSaphiRevision *r = CustomSaphi_Row(s_saphiCatalogue, i);
        if (r->trackID != trackID) continue;
        if (!best || CT_SourcePreferred(r, best)) best = r;
    }
    return best;
}

static void CT_View(const struct CT_LibItem *item, struct CT_LibView *v)
{
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    memset(v, 0, sizeof *v);
    if (item->kind == CT_ITEM_INSTALLED)
    {
        v->installed = &s_contentLibrary.entries[item->index];
        v->trackID = v->installed->local.trackID;
        v->source = CT_PreferredSource(v->trackID);
    }
    else if (item->kind == CT_ITEM_CATALOGUE)
    {
        v->source = CustomSaphi_Row(s_saphiCatalogue, item->index);
        v->trackID = v->source->trackID;
    }
    if (v->source) v->exact = MM_CustomSourceInstalled(v->source, &v->older);
    if (!v->installed) v->installed = v->exact;
    else if (v->exact && !strcmp(v->exact->version, v->installed->version) &&
             v->exact->local.levID == v->installed->local.levID &&
             v->exact->local.vrmID == v->installed->local.vrmID)
        v->installed = v->exact;
    v->package = item->kind == CT_ITEM_PACKAGE || (v->trackID > 0 && v->trackID == CT_PackageTrackID());
    if (v->source) v->allowed = CT_RevisionAllowed(v->source);
    else if (item->kind == CT_ITEM_PACKAGE)
        v->allowed = ap_track_permission(CT_PackageTrackID(), 0, AP_TRACK_PERMISSION_UNKNOWN, NULL) == AP_TRACK_PERMISSION_ALLOW;
    else if (v->installed)
        v->allowed = ap_track_permission(v->installed->local.permissionTrackID, v->installed->local.authorID,
                                         AP_TRACK_PERMISSION_UNKNOWN, v->installed->local.trackKey) == AP_TRACK_PERMISSION_ALLOW;
    if (item->kind == CT_ITEM_PACKAGE)
    {
        v->title = package->title; v->version = package->version; v->author = package->author;
    }
    else if (item->kind == CT_ITEM_INSTALLED)
    {
        v->title = v->installed->title; v->version = v->installed->version;
        v->author = v->installed->author[0] ? v->installed->author : v->installed->local.author;
    }
    else
    {
        v->title = v->source->title; v->version = v->source->version; v->author = v->source->author;
    }
}

static const char *CT_ItemTitle(const struct CT_LibItem *item)
{
    if (item->kind == CT_ITEM_INSTALLED) return s_contentLibrary.entries[item->index].title;
    if (item->kind == CT_ITEM_CATALOGUE) return CustomSaphi_Row(s_saphiCatalogue, item->index)->title;
    return AP_CustomContentPackage()->title;
}

static int CT_ItemCompare(const void *a, const void *b)
{
    const char *x = CT_ItemTitle((const struct CT_LibItem *)a), *y = CT_ItemTitle((const struct CT_LibItem *)b);
    for (; *x && *y; x++, y++)
    {
        int cx = *x >= 'A' && *x <= 'Z' ? *x + 32 : (unsigned char)*x;
        int cy = *y >= 'A' && *y <= 'Z' ? *y + 32 : (unsigned char)*y;
        if (cx != cy) return cx - cy;
    }
    return (unsigned char)*x - (unsigned char)*y;
}

static const char *CT_InstalledRelicReason(const struct CT_LibView *v);
static int CT_LocalMode(const struct CustomTrackLibraryEntry *e)
{
    if (!s_ctMode) return 1;
    if (!e->installed || e->scanFailed) return 0;
    if (s_ctMode == CT_MODE_ARCADE) return e->local.arcade;
    if (s_ctMode == CT_MODE_TT) return e->local.timeTrial;
    if (e->local.relic) return 1;
    if (!e->local.arcade || e->local.trackID <= 0) return 0;
    struct CT_LibView view = {0};
    view.installed = e;
    view.source = CT_PreferredSource(e->local.trackID);
    return !CT_InstalledRelicReason(&view)[0];
}

static int CT_AdvertisedMode(const struct CustomSaphiRevision *r)
{
    if (!s_ctMode || (r->modeTags & (1u << (s_ctMode - 1)))) return 1;
    if (s_ctMode != CT_MODE_RELIC || !(r->modeTags & 1)) return 0;
    const struct CustomSaphiRevision *other = CustomSaphi_FindRelicCompanion(s_saphiCatalogue, r);
    return other && CT_RevisionAllowed(other);
}

/* The Library rows for the filter and search: installed revisions folded by
   package uuid (newest shown), catalogue tracks folded by Saphi track id
   (preferred revision), and the release-profile package when neither lists
   it, so its download, setup, export and relic times stay reachable. */
static void CT_BuildLibrary(void)
{
    size_t i;
    int n = 0, packageListed = 0, packageID = CT_PackageTrackID();
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    if (s_ctFilter != CT_FILTER_BROWSE)
        for (i = 0; i < s_contentLibrary.count && n < CTR_LIBRARY_MAX; i++)
        {
            const struct CustomTrackLibraryEntry *r = &s_contentLibrary.entries[i];
            int at;
            if ((!r->installed && !r->scanFailed) || !CT_LocalMode(r)) continue;
            if (!(MM_CustomSearchMatch(r->title, s_saphiQuery) || MM_CustomSearchMatch(r->author, s_saphiQuery) ||
                  MM_CustomSearchMatch(r->version, s_saphiQuery))) continue;
            for (at = 0; at < n; at++)
                if (r->local.uuid[0] && !strcmp(r->local.uuid, s_contentLibrary.entries[s_ctItems[at].index].local.uuid)) break;
            if (at == n) { s_ctItems[n].kind = CT_ITEM_INSTALLED; s_ctItems[n++].index = i; }
            else
            {
                const struct CustomTrackLibraryEntry *previous = &s_contentLibrary.entries[s_ctItems[at].index];
                const int sameSaphi = r->local.trackID > 0 && r->local.trackID == previous->local.trackID;
                const int split = sameSaphi && r->local.arcade != previous->local.arcade &&
                    (r->local.relic || previous->local.relic);
                const int newer = CustomRevision_Compare(r->version, previous->version);
                if (split ? r->local.arcade : (newer > 0 || (!newer && MM_CustomInstalledMetadataPreferred(r, previous))))
                    s_ctItems[at].index = i;
            }
        }
    s_ctNotAllowed = 0;
    {
        const int installedRows = n;
        int hidden[CTR_LIBRARY_MAX], hiddenCount = 0;
        if (s_ctFilter != CT_FILTER_INSTALLED)
            for (i = 0; i < CustomSaphi_Count(s_saphiCatalogue) && n < CTR_LIBRARY_MAX; i++)
            {
                const struct CustomSaphiRevision *r = CustomSaphi_Row(s_saphiCatalogue, i);
                int at, shown = 0;
                if (!CT_AdvertisedMode(r)) continue;
                if (!(MM_CustomSearchMatch(r->title, s_saphiQuery) || MM_CustomSearchMatch(r->author, s_saphiQuery))) continue;
                /* A4-74: only tracks whose author said yes are offered. An
                   installed copy is still listed above, from the store. */
                if (!CT_RevisionAllowed(r))
                {
                    for (at = 0; at < hiddenCount && hidden[at] != r->trackID; at++) {}
                    if (at == hiddenCount && hiddenCount < CTR_LIBRARY_MAX) hidden[hiddenCount++] = r->trackID;
                    continue;
                }
                /* All: a track already listed as installed is not listed twice. */
                for (at = 0; at < installedRows && r->trackID > 0; at++)
                    if (s_contentLibrary.entries[s_ctItems[at].index].local.trackID == r->trackID) shown = 1;
                if (shown) continue;
                for (at = installedRows; at < n; at++)
                    if (CustomSaphi_Row(s_saphiCatalogue, s_ctItems[at].index)->trackID == r->trackID) break;
                if (at == n) { s_ctItems[n].kind = CT_ITEM_CATALOGUE; s_ctItems[n++].index = i; }
                else if (CT_SourcePreferred(r, CustomSaphi_Row(s_saphiCatalogue, s_ctItems[at].index)))
                    s_ctItems[at].index = i;
            }
        /* A hidden track with an allowed revision listed, or installed, is not counted. */
        for (int h = 0; h < hiddenCount; h++)
        {
            int at, listed = 0;
            for (at = 0; at < n && !listed; at++)
                listed = (s_ctItems[at].kind == CT_ITEM_CATALOGUE &&
                          CustomSaphi_Row(s_saphiCatalogue, s_ctItems[at].index)->trackID == hidden[h]) ||
                         (s_ctItems[at].kind == CT_ITEM_INSTALLED &&
                          s_contentLibrary.entries[s_ctItems[at].index].local.trackID == hidden[h]);
            if (!listed) s_ctNotAllowed++;
        }
    }
    /* No need to search the catalogue and store for each row just to match an ID. */
    for (i = 0; !s_ctMode && packageID > 0 && !packageListed && i < (size_t)n; i++)
    {
        const struct CT_LibItem *row = &s_ctItems[i];
        packageListed = packageID == (row->kind == CT_ITEM_INSTALLED ?
            s_contentLibrary.entries[row->index].local.trackID :
            CustomSaphi_Row(s_saphiCatalogue, row->index)->trackID);
    }
    /* A4-74: the release-profile row offers a download only when allowed;
       without one it is listed only when its files are already there. */
    if (!s_ctMode && !packageListed && packageID > 0 && s_ctFilter != CT_FILTER_BROWSE && package &&
        (ap_track_permission(packageID, 0, AP_TRACK_PERMISSION_UNKNOWN, NULL) == AP_TRACK_PERMISSION_ALLOW ||
         AP_CustomContentStatus()->state != CTR_CT_MANAGER_NOT_INSTALLED) &&
        (s_ctFilter == CT_FILTER_ALL || AP_CustomContentStatus()->state == CTR_CT_MANAGER_READY) &&
        MM_CustomSearchMatch(package->title, s_saphiQuery))
    {
        s_ctItems[n].kind = CT_ITEM_PACKAGE; s_ctItems[n++].index = 0;
    }
    if (n > 1) qsort(s_ctItems, (size_t)n, sizeof s_ctItems[0], CT_ItemCompare);
    s_ctItemCount = n;
}

static const struct CustomTrackLibraryEntry *CT_InstalledGameplayFiles(const struct CustomSaphiRevision *source)
{
    if (!source) return NULL;
    struct CustomSaphiRevision raceFiles = *source;
    raceFiles.sca.id = 0;
    int older;
    return MM_CustomSourceInstalled(&raceFiles, &older);
}

static int CT_NeedsRelicFiles(const struct CustomSaphiRevision *race, const struct CustomSaphiRevision *companion)
{
    if (!companion || !CT_RevisionAllowed(companion)) return 0;
    const struct CustomTrackLibraryEntry *installed = CT_InstalledGameplayFiles(companion);
    return !installed || MM_CustomSourceNeedsRelicUpdate(companion, installed) ||
        (!installed->local.relic && race->current && race->sourceLaps >= 1 && race->sourceLaps <= 7 &&
         strcmp(installed->local.relicReason, "No time crates"));
}

static int CT_NeedsRelicUpdate(const struct CustomSaphiRevision *source, const struct CustomTrackLibraryEntry *exact)
{
    return MM_CustomSourceNeedsRelicUpdate(source, exact ? exact : CT_InstalledGameplayFiles(source)) ||
        CT_NeedsRelicFiles(source, CustomSaphi_FindRelicCompanion(s_saphiCatalogue, source));
}

static const char *CT_InstalledRelicReason(const struct CT_LibView *v)
{
    const struct CustomPackageLocalInfo *local = &v->installed->local;
    if (local->relic) return "";
    if (v->source && !strcmp(v->source->lev.sha256, local->levSha256) &&
                     !strcmp(v->source->vrm.sha256, local->vrmSha256))
    {
        const struct CustomSaphiRevision *companion = CustomSaphi_FindRelicCompanion(s_saphiCatalogue, v->source);
        if (companion)
        {
            const struct CustomTrackLibraryEntry *installed = CT_InstalledGameplayFiles(companion);
            unsigned int reviewedLaps = 0;
            if (companion->reviewedRaceData) reviewedLaps = companion->sourceLaps;
            else if (installed && installed->local.reviewedRaceData) reviewedLaps = installed->local.laps;
            if (reviewedLaps && local->laps != reviewedLaps)
                return local->laps ? "Relic lap count differs" : "No verified lap count";
            return installed && installed->local.relic ? "" :
                installed && installed->local.relicReason[0] ? installed->local.relicReason :
                CT_RevisionAllowed(companion) ? "Relic files need download" : "Relic download unavailable";
        }
    }
    return local->relicReason[0] ? local->relicReason : "Relic times not verified";
}

static void CT_ModesText(const struct CT_LibView *v, char *out, size_t size)
{
    if (v->installed && v->installed->installed)
    {
        const struct CustomPackageLocalInfo *local = &v->installed->local;
        const char *races = local->arcade ? (local->timeTrial ? "Arcade, Time Trial" : "Arcade") :
                            local->timeTrial ? "Time Trial" : "No races";
        const char *reason = CT_InstalledRelicReason(v);
        const char *raceReason = local->arcade ? "" : local->timeTrial ? local->arcadeReason : local->timeTrialReason;
        snprintf(out, size, "%s. %s%s%s%s", races, *reason ? "Relic unavailable: " : "Relic Race", reason,
                 *raceReason ? ". " : "", raceReason);
        return;
    }
    if (v->source)
    {
        const unsigned modes = v->source->modeTags;
        const struct CustomSaphiRevision *other = (modes & 1) ?
            CustomSaphi_FindRelicCompanion(s_saphiCatalogue, v->source) : NULL;
        snprintf(out, size, "Saphi lists: %s%s%s%s%s", modes & 1 ? "Arcade" : "",
                 (modes & 3) == 3 ? ", " : "", modes & 2 ? "Time Trial" : "",
                 modes & 4 ? (modes & 3 ? ", Relic Race" : "Relic Race") :
                 other && CT_RevisionAllowed(other) ? ", separate Relic Race" : "",
                 modes & 7 ? "" : "No race modes");
        return;
    }
    snprintf(out, size, "%s", AP_CustomContentStatus()->state == CTR_CT_MANAGER_READY ? "Files verified" : "");
}

/* Where the shown copy comes from, for the detail panel. */
static void CT_Badges(const struct CT_LibView *v, int kind, char *out, size_t size)
{
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    if ((!v->installed || !v->installed->installed) && v->package &&
        !strcmp(v->version, AP_CustomContentPackage()->version) &&
        status->state == CTR_CT_MANAGER_MANIFEST_MISSING)
        snprintf(out, size, "Needs setup");
    else if (kind == CT_ITEM_PACKAGE)
        snprintf(out, size, "%s", CustomTrackManager_StateText(status->state));
    else if (v->installed && v->installed->installed)
        snprintf(out, size, "%s", v->installed->local.xdelta ? "Imported" : "Installed");
    else if (v->installed && v->installed->scanFailed)
        snprintf(out, size, "Failed checks");
    else
        snprintf(out, size, "Not installed");
}

enum { CT_ACT_INSTALL, CT_ACT_VERSIONS, CT_ACT_SOURCE, CT_ACT_VERIFY, CT_ACT_EXPORT, CT_ACT_RELIC,
       CT_ACT_RESOLVE, CT_ACT_SEED_VERIFY, CT_ACT_FILES, CT_ACT_COPIES, CT_ACT_MODES, CT_ACT_COLLECTIONS };
struct CT_Action { int id; char label[48]; char reason[200]; };

/* What an available action does, for the detail panel. */
static const char *CT_ActionHelp(const struct CT_Action *a)
{
    switch (a->id)
    {
    case CT_ACT_INSTALL:
        return !strncmp(a->label, "Recheck", 7) ? "Check the installed files again." :
               !strncmp(a->label, "Update Relic", 12) ? "Download verified Relic laps and targets for this version." :
               !strncmp(a->label, "Update", 6) ? "Download the update. Older rooms keep their version." :
               "Download this version. Rooms, Play Solo and Arcade all use it.";
    case CT_ACT_VERSIONS: return "Compare versions on Project Saphi.";
    case CT_ACT_MODES: return "Check race modes for this version.";
    case CT_ACT_COLLECTIONS: return "Add this track to a saved list.";
    case CT_ACT_SOURCE: return "Open the track's Project Saphi page.";
    case CT_ACT_VERIFY: return "Check the files again and finish the local setup.";
    case CT_ACT_EXPORT: return "Copy or save the verified custom_tracks YAML.";
    case CT_ACT_RELIC: return "Set the Sapphire, Gold and Platinum times. Export YAML uses them.";
    case CT_ACT_RESOLVE: return !strcmp(a->label, "Review download") ?
        "Check local files, then review all downloads for this seed." :
        "Check local files, then show what is missing.";
    case CT_ACT_SEED_VERIFY: return "Check this track's files again.";
    case CT_ACT_FILES: return "Which files the seed needs and where they go.";
    case CT_ACT_COPIES: return "Installed versions of this track.";
    default: return "";
    }
}

/* The Saphi page of the shown track. A Current Seed install keeps trackID
   zero (no catalogue updates) but records its Saphi id for the permission
   check (A4-74); its page is known too. */
static int CT_SourceTrackID(const struct CT_LibView *v)
{
    if (v->trackID > 0) return v->trackID;
    return v->installed ? v->installed->local.permissionTrackID : 0;
}

static void CT_Add(struct CT_Action *a, int *n, int id, const char *label, const char *reason)
{
    if (*n >= CT_ACTIONS_MAX) return;
    a[*n].id = id;
    snprintf(a[*n].label, sizeof a[*n].label, "%s", label);
    snprintf(a[*n].reason, sizeof a[*n].reason, "%s", reason ? reason : "");
    (*n)++;
}

static int CT_IsManagedRevision(const struct CT_LibItem *item, const struct CT_LibView *v)
{
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    return item->kind == CT_ITEM_PACKAGE ||
           (v->package && v->installed && v->installed->installed &&
            !strcmp(v->installed->version, package->version) &&
            !strcmp(v->installed->local.uuid, package->packageUuid) &&
            !strcmp(v->installed->local.levSha256, package->levSha256) &&
            !strcmp(v->installed->local.vrmSha256, package->vrmSha256));
}

static int CT_ManagedReady(void)
{
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    return status->state == CTR_CT_MANAGER_READY && status->verifiedPackageSha256[0];
}

static const char *CT_RelicReason(const struct CT_LibItem *item, const struct CT_LibView *v)
{
    if (v->installed && v->installed->installed && !CT_IsManagedRevision(item, v))
    {
        const char *reason = CT_InstalledRelicReason(v);
        if (*reason) return reason;
    }
    if (!CT_IsManagedRevision(item, v)) return "Relic times are edited in the track package.";
    if (!CT_ManagedReady()) return "Use Verify / Setup to make this track Ready.";
    return AP_CustomContentPackage()->flagRelicCrates ? "" : "This track has no relic crates.";
}

static const char *CT_ExportReason(const struct CT_LibItem *item, const struct CT_LibView *v)
{
    if (item->kind == CT_ITEM_PACKAGE)
        return CT_ManagedReady() ? "" : "Use Verify / Setup to make this track Ready.";
    if (!v->installed || !v->installed->installed)
        return "Install and verify this track before exporting.";
    if (v->installed->local.laps && !v->installed->local.arcade && !v->installed->local.timeTrial)
        return "This track needs a verified race mode before exporting.";
    if (CT_SourceTrackID(v) <= 0 &&
        !(v->installed->local.sourceUrl[0] && v->installed->local.bigfileIndex <= 4095))
        return "This track has no known public source.";
    return "";
}

static int CT_LibraryActions(const struct CT_LibItem *item, const struct CT_LibView *v, struct CT_Action *a)
{
    int n = 0;
    char label[48], reason[200];
    reason[0] = 0;
    if (s_saphiDownloading || s_ctLegacyDownload)
    {
        snprintf(label, sizeof label, "Downloading...");
        snprintf(reason, sizeof reason, "A download is running. Wait for it to finish.");
    }
    else if (!v->allowed && (v->installed || (item->kind == CT_ITEM_PACKAGE &&
             AP_CustomContentStatus()->state != CTR_CT_MANAGER_NOT_INSTALLED)))
        snprintf(label, sizeof label, "Recheck files"); /* A4-74: an installed copy keeps working, no Update */
    else if (!v->allowed)
    {
        snprintf(label, sizeof label, "Download");
        snprintf(reason, sizeof reason, "%s", ap_track_permission_text());
    }
    else if (item->kind == CT_ITEM_PACKAGE)
        snprintf(label, sizeof label, "Download v%.24s", v->version);
    else if (v->source && v->installed && CT_NeedsRelicUpdate(v->source, v->exact))
        snprintf(label, sizeof label, "Update Relic data");
    else if (v->source && v->exact)
        snprintf(label, sizeof label, "Recheck files");
    else if (v->source)
    {
        snprintf(label, sizeof label, "%s v%.24s", v->older ? "Update to" : "Download", v->source->version);
        if (v->source->disabledReason[0]) snprintf(reason, sizeof reason, "%s", v->source->disabledReason);
    }
    else snprintf(label, sizeof label, "Recheck files");
    CT_Add(a, &n, CT_ACT_INSTALL, label, reason);
    CT_Add(a, &n, CT_ACT_VERSIONS, "Versions", !v->source ? "Not in the Project Saphi catalogue." :
           !v->allowed ? ap_track_permission_text() : "");
    CT_Add(a, &n, CT_ACT_SOURCE, "Track website",
           CT_SourceTrackID(v) > 0 || item->kind == CT_ITEM_PACKAGE ||
           (v->installed && v->installed->local.sourceUrl[0]) ? "" :
           v->installed && v->installed->local.xdelta ? "Imported from a patch. No source page is known." :
           "No source page is known for this track.");
    if (v->package)
        CT_Add(a, &n, CT_ACT_VERIFY, "Verify / Setup", s_ctLegacyDownload ? "A download is running." : "");
    const char *exportReason = CT_ExportReason(item, v);
    CT_Add(a, &n, CT_ACT_EXPORT, *exportReason ? "Why YAML is unavailable" : "Export YAML", exportReason);
    CT_Add(a, &n, CT_ACT_RELIC, "Relic times", CT_RelicReason(item, v));
    CT_Add(a, &n, CT_ACT_MODES, "Race modes", "");
    if (v->installed && v->installed->installed)
        CT_Add(a, &n, CT_ACT_COLLECTIONS, "Add to collection", "");
    return n;
}

static void CT_OpenURL(const char *url)
{
    CT_SetMessage(Platform_OpenURL(url) ? "Opened the source page." : "Could not open the source page.");
}

static void CT_OpenTrackSource(int trackID)
{
    char url[96];
    snprintf(url, sizeof url, "https://www.projectsaphi.com/tracks/%d", trackID);
    CT_OpenURL(url);
}

static void CT_StartSaphiInstall(const struct CustomSaphiRevision *r, const struct CustomTrackLibraryEntry *exact)
{
    const struct CustomSaphiRevision *companion = CustomSaphi_FindRelicCompanion(s_saphiCatalogue, r);
    const int needsCompanion = CT_NeedsRelicFiles(r, companion);
    const struct CustomTrackLibraryEntry *race = !exact && needsCompanion ? CT_InstalledGameplayFiles(r) : exact;
    const int needsRace = !race || MM_CustomSourceNeedsRelicUpdate(r, race);
    if (!needsRace && !needsCompanion)
    {
        s_contentStoreWanted = 1;
        snprintf(s_saphiMessage, sizeof s_saphiMessage, "Checking installed files...");
        CT_SetMessage("Checking the installed files again.");
        return;
    }
    if (r->disabledReason[0]) { CT_SetMessage(r->disabledReason); return; }
    if (!CT_RevisionAllowed(r)) { CT_SetMessage(ap_track_permission_text()); return; }
    if (MM_CustomLibrary_Busy() || AP_SeedContentInstallBusy())
    {
        CT_SetMessage("Another track job is running. Try again when it finishes.");
        return;
    }
    s_saphiDownloading = CustomSaphi_StartInstall(r, needsCompanion ? companion : NULL,
        NativeAssets_GetAssetDir(), needsRace ? NULL : race->manifestSha256);
    snprintf(s_saphiMessage, sizeof s_saphiMessage, "%s",
             s_saphiDownloading ? "Downloading and checking the selected revision..." : "Could not start the download.");
    CT_SetMessage(s_saphiMessage);
}

static void CT_LegacyDownload(void)
{
    char detail[128];
    if (AP_CustomContentDownloadStart())
    {
        s_ctLegacyDownload = 1;
        CT_SetMessage("Starting verified download from Project Saphi...");
    }
    else
    {
        AP_CustomContentDownloadStatus(detail, sizeof detail);
        CT_SetMessage(detail[0] ? detail : "Could not start the download.");
    }
}

/* ---- relic times (row 10j, now inside a track's details) ----------------- */

#define CT_RELIC_DIGITS 6 /* M M : S S . C C */
#define CT_RELIC_SAVE (3 * CT_RELIC_DIGITS)
#define CT_RELIC_CANCEL (CT_RELIC_SAVE + 1)
#define CT_RELIC_CLEAR (CT_RELIC_SAVE + 2)
#define CT_RELIC_POSITIONS (CT_RELIC_SAVE + 3)
static const char *const s_ctRelicTiers[3] = {"Sapphire", "Gold", "Platinum"};
static int s_ctRelicCentis[3], s_ctRelicSet;
static char s_ctRelicFor[NATIVE_SHA256_HEX_BYTES];

static int CT_RelicDigit(int centis, int d)
{
    static const int place[CT_RELIC_DIGITS] = {60000, 6000, 1000, 100, 10, 1};
    int minutes = centis / 6000, rest = centis % 6000;
    if (d < 2) return d == 0 ? minutes / 10 : minutes % 10;
    return (rest / place[d]) % (d == 2 ? 6 : 10);
}

static int CT_RelicStep(int centis, int d, int up)
{
    static const int limit[CT_RELIC_DIGITS] = {6, 10, 6, 10, 10, 10};
    int digits[CT_RELIC_DIGITS], i;
    for (i = 0; i < CT_RELIC_DIGITS; i++) digits[i] = CT_RelicDigit(centis, i);
    digits[d] = (digits[d] + (up ? 1 : limit[d] - 1)) % limit[d];
    return (digits[0] * 10 + digits[1]) * 6000 + (digits[2] * 10 + digits[3]) * 100 + digits[4] * 10 + digits[5];
}

static void CT_RelicFormat(int centis, char *out, size_t size)
{
    snprintf(out, size, "%d%d:%d%d.%d%d", CT_RelicDigit(centis, 0), CT_RelicDigit(centis, 1), CT_RelicDigit(centis, 2),
             CT_RelicDigit(centis, 3), CT_RelicDigit(centis, 4), CT_RelicDigit(centis, 5));
}

static void CT_RelicLoad(void)
{
    struct CustomTrackRelicTimes relic;
    int t;
    CustomTrackManager_LoadRelicTimes(NativeAssets_GetAssetDir(), AP_CustomContentPackage(), AP_CustomContentStatus(), &relic);
    s_ctRelicSet = relic.set;
    for (t = 0; t < 3; t++) s_ctRelicCentis[t] = relic.set ? CustomTrackManager_RelicCentisFromTicks(relic.ticks[t]) : 0;
}

static void CT_RelicOpen(void)
{
    snprintf(s_ctRelicFor, sizeof s_ctRelicFor, "%s", AP_CustomContentStatus()->verifiedPackageSha256);
    CT_RelicLoad();
    s_ctSubSel = 0;
    s_ctClearArmed = 0;
    CT_SetMessage(s_ctRelicSet ? "Left/Right: move. Up/Down: change the digit." :
                  "No relic times yet. Export writes no Relic Race until they are saved.");
}

static void CT_RelicSave(void)
{
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    int ticks[3], t;
    for (t = 0; t < 3; t++)
    {
        ticks[t] = CustomTrackManager_RelicTicksFromCentis(s_ctRelicCentis[t]);
        if (ticks[t] < 0) { CT_SetMessage("Enter all three times, 0:00.01 or longer."); return; }
    }
    if (!CustomTrackManager_RelicTimesValid(ticks))
        CT_SetMessage("Sapphire must be slower than Gold, Gold slower than Platinum.");
    else if (!CustomTrackManager_SaveRelicTimes(NativeAssets_GetAssetDir(), package, status, ticks))
        CT_SetMessage("Could not save the relic times.");
    else
    {
        s_ctRelicSet = 1;
        CT_SetMessage("Relic times saved. Export YAML includes them.");
    }
}

/* The editor owns the pad. Returns 1 when it closed. */
static int CT_RelicInput(int tapped)
{
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    int pos = s_ctSubSel;
    if (status->state != CTR_CT_MANAGER_READY || strcmp(status->verifiedPackageSha256, s_ctRelicFor) != 0)
    {
        /* Times typed for other bytes are never saved. */
        CT_SetMessage("The package changed. Relic times not saved.");
        return 1;
    }
    if (tapped & (BTN_TRIANGLE | BTN_START))
    {
        OtherFX_Play(2, 1);
        CT_SetMessage("Relic times not changed.");
        return 1;
    }
    if (tapped & BTN_LEFT) { s_ctSubSel = (pos + CT_RELIC_POSITIONS - 1) % CT_RELIC_POSITIONS; s_ctClearArmed = 0; OtherFX_Play(0, 1); }
    if (tapped & BTN_RIGHT) { s_ctSubSel = (pos + 1) % CT_RELIC_POSITIONS; s_ctClearArmed = 0; OtherFX_Play(0, 1); }
    if ((tapped & (BTN_UP | BTN_DOWN)) && pos < CT_RELIC_SAVE)
    {
        s_ctRelicCentis[pos / CT_RELIC_DIGITS] = CT_RelicStep(s_ctRelicCentis[pos / CT_RELIC_DIGITS], pos % CT_RELIC_DIGITS,
                                                              (tapped & BTN_UP) != 0);
        OtherFX_Play(0, 1);
    }
    if (tapped & (BTN_CROSS | BTN_CIRCLE))
    {
        OtherFX_Play(1, 1);
        if (pos < CT_RELIC_SAVE) { s_ctSubSel = CT_RELIC_SAVE; CT_SetMessage("Confirm again on Save to keep these times."); }
        else if (pos == CT_RELIC_SAVE) CT_RelicSave();
        else if (pos == CT_RELIC_CANCEL) { CT_SetMessage("Relic times not changed."); return 1; }
        else if (!s_ctClearArmed)
        {
            s_ctClearArmed = 1;
            CT_SetMessage("Confirm again to clear. Export YAML then writes no Relic Race.");
        }
        else
        {
            s_ctClearArmed = 0;
            if (CustomTrackManager_ClearRelicTimes(NativeAssets_GetAssetDir(), AP_CustomContentPackage()))
            {
                CT_RelicLoad();
                CT_SetMessage("Relic times cleared. Export YAML writes no Relic Race.");
            }
            else CT_SetMessage("Could not clear the relic times.");
        }
    }
    return 0;
}

static void CT_RelicDraw(uint32_t *ot)
{
    int t;
    char text[32];
    for (t = 0; t < 3; t++)
    {
        const int y = CT_ROW_Y0 + t * CT_ROW_H + 2;
        const int rowSel = s_ctSubSel / CT_RELIC_DIGITS == t && s_ctSubSel < CT_RELIC_SAVE;
        DecalFont_DrawLineOT((char *)s_ctRelicTiers[t], CT_LIST_X, y, FONT_SMALL, rowSel ? ORANGE : WHITE, ot);
        CT_RelicFormat(s_ctRelicCentis[t], text, sizeof text);
        DecalFont_DrawLineOT(text, 160, y, FONT_SMALL, WHITE, ot);
        if (rowSel)
        {
            static const int column[CT_RELIC_DIGITS] = {0, 1, 3, 4, 6, 7};
            const int d = s_ctSubSel % CT_RELIC_DIGITS;
            RECT sel = {160 + DecalFont_GetLineWidthStrlen(text, column[d], FONT_SMALL) - 1, y - 2,
                        DecalFont_GetLineWidthStrlen(text + column[d], 1, FONT_SMALL) + 2, 12};
            CTR_Box_DrawClearBox(&sel, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
        }
    }
    CT_Row(3, "Save", s_ctSubSel == CT_RELIC_SAVE, ORANGE, ot);
    CT_Row(4, "Cancel", s_ctSubSel == CT_RELIC_CANCEL, ORANGE, ot);
    CT_Row(5, "Clear relic times", s_ctSubSel == CT_RELIC_CLEAR, ORANGE, ot);
}

/* ---- export (Copy YAML / Save YAML) ------------------------------------- */

static void CT_Export(const struct CT_LibItem *item, const struct CT_LibView *v, int save)
{
    const char *reason = CT_ExportReason(item, v);
    if (*reason)
    {
        CT_SetMessage(reason);
        return;
    }
    if (!CT_IsManagedRevision(item, v) || !CT_ManagedReady())
    {
        AP_Solo_ExportTrackYaml(v->installed, save, s_ctMessage, sizeof s_ctMessage);
        return;
    }
    const struct CustomTrackManagerPackage *package = AP_CustomContentPackage();
    const struct CustomTrackManagerStatus *status = AP_CustomContentStatus();
    struct CustomTrackRelicTimes relic;
    static char yaml[4096];
    CustomTrackManager_LoadRelicTimes(NativeAssets_GetAssetDir(), package, status, &relic);
    if (!save)
    {
        if (CustomTrackManager_RenderYaml(package, status, &relic, yaml, sizeof yaml) && Platform_SetClipboardText(yaml))
            CT_SetMessage(relic.set ? "Verified custom_tracks YAML copied, with relic times." :
                                      "Verified custom_tracks YAML copied. No relic times, so no Relic Race.");
        else CT_SetMessage("Copy YAML needs a Ready package. Nothing was copied.");
    }
    else
    {
        struct CustomTrackManagerStatus exported;
        if (CustomTrackManager_SaveYaml(NativeAssets_GetAssetDir(), package, status, &relic, &exported))
            snprintf(s_ctMessage, sizeof s_ctMessage, "Saved to: %.480s", exported.yamlPath);
        else CT_SetMessage("Save YAML needs a Ready package. Nothing was saved.");
    }
}

/* ---- This Seed ---------------------------------------------------------- */

static struct AP_SeedContentRow s_ctSeedRows[AP_SEED_ROWS_MAX];
static int s_ctSeedCount, s_ctSeedLegacy;
static struct AP_SeedReview s_ctReview;
static int s_ctReviewLegacy, s_ctRetry;
static char s_ctReviewSeed[256];

/* Preserve the room's ordering and select the next problem without moving a
   row out from under a user who is reviewing a working copy. */
static int CT_NextIssue(int after)
{
    for (int step = 1; step <= s_ctSeedCount; ++step)
    {
        int i = (after + step) % s_ctSeedCount;
        if (ap_seed_row_state(&s_ctSeedRows[i]) != AP_SEED_STATE_READY) return i;
    }
    return -1;
}

static void CT_FocusIssue(void)
{
    int i = CT_NextIssue(-1);
    s_ctListSel[CT_TAB_SEED] = i < 0 ? 0 : i;
}

static int CT_ScanFromStatus(int state)
{
    switch (state)
    {
    case CTR_CT_MANAGER_READY: return AP_SEED_SCAN_READY;
    case CTR_CT_MANAGER_NOT_INSTALLED: return AP_SEED_SCAN_NOT_INSTALLED;
    case CTR_CT_MANAGER_MISSING_FILES: return AP_SEED_SCAN_MISSING_FILE;
    case CTR_CT_MANAGER_HASH_MISMATCH: return AP_SEED_SCAN_MISMATCH;
    case CTR_CT_MANAGER_MANIFEST_MISSING:
    case CTR_CT_MANAGER_MANIFEST_INVALID: return AP_SEED_SCAN_SETUP;
    case CTR_CT_MANAGER_UNSUPPORTED:
    case CTR_CT_MANAGER_INCOMPATIBLE: return AP_SEED_SCAN_REFUSED;
    case CTR_CT_MANAGER_IO_ERROR: return AP_SEED_SCAN_IO_ERROR;
    case CTR_CT_MANAGER_LOAD_FAILED: return AP_SEED_SCAN_LOAD_FAILED;
    case CTR_CT_MANAGER_PATH_TOO_LONG: return AP_SEED_SCAN_PATH_TOO_LONG;
    case CTR_CT_MANAGER_RACE_GRID_UNSUPPORTED: return AP_SEED_SCAN_RACE_GRID_UNSUPPORTED;
    default: return AP_SEED_SCAN_UNKNOWN;
    }
}

/* The loaded seed's tracks: a content-plan room's list, or the one release-
   profile package a room without a plan names (the old package page). */
static void CT_BuildSeed(int force)
{
    /* A non-Ready merged row may verify whole packages on disk. Keep only a
       display snapshot, invalidated by room/scan, registry or permission
       changes. Sample before building so a refresh that completes while the
       rows are being filled triggers another pass next frame. */
    static int valid, registryState, consentState;
    static uint64_t epoch;
    static unsigned stateGen;
    static uint32_t registryGen, consentGen;
    s_ctSeedLegacy = 0;
    if (AP_SeedContentActive())
    {
        const uint64_t room = ap_content_plan_epoch();
        const unsigned state = AP_StateGen();
        const uint32_t registry = ap_track_registry_generation(), consent = ap_track_consent_generation();
        const int rs = ap_track_registry_status(NULL, NULL, 0), cs = ap_track_consent_status(NULL, NULL, 0);
        if (!force && valid && epoch == room && stateGen == state &&
            registryGen == registry && consentGen == consent && registryState == rs && consentState == cs)
            return;
        s_ctSeedCount = AP_SeedContentRows(s_ctSeedRows, AP_SEED_ROWS_MAX);
        valid = 1;
        epoch = room;
        stateGen = state;
        registryGen = registry;
        consentGen = consent;
        registryState = rs;
        consentState = cs;
        return;
    }
    valid = 0;
    if (AP_CustomContentSeedSelected())
    {
        const struct CustomTrackManagerPackage *p = AP_CustomContentPackage();
        struct AP_SeedContentRow *r = &s_ctSeedRows[0];
        memset(r, 0, sizeof *r);
        snprintf(r->title, sizeof r->title, "%s", p->title);
        snprintf(r->author, sizeof r->author, "%s", p->author);
        snprintf(r->revision, sizeof r->revision, "%s", p->version);
        snprintf(r->folder, sizeof r->folder, "%s", p->id);
        r->scan = CT_ScanFromStatus(AP_CustomContentStatus()->state);
        r->source = AP_SEED_SOURCE_SAPHI;
        r->index = -2;
        r->saphi_track_id = CT_PackageTrackID();
        if (ap_track_permission(r->saphi_track_id, 0, AP_TRACK_PERMISSION_UNKNOWN, NULL) != AP_TRACK_PERMISSION_ALLOW)
        {
            r->source = AP_SEED_SOURCE_NOT_ALLOWED; /* A4-74 */
            snprintf(r->permission, sizeof r->permission, "%s", ap_track_permission_text());
        }
        r->locator.bigfile_index = -1;
        s_ctSeedCount = 1;
        s_ctSeedLegacy = 1;
    }
    else s_ctSeedCount = 0;
}

static const char *CT_SeedStateText(const struct AP_SeedContentRow *r)
{
    switch (r->scan)
    {
    case AP_SEED_SCAN_READY: return "Ready";
    case AP_SEED_SCAN_NOT_INSTALLED: return "Missing";
    case AP_SEED_SCAN_MISSING_FILE: return "Incomplete";
    case AP_SEED_SCAN_MISMATCH: return "Mismatch";
    case AP_SEED_SCAN_SETUP: return "Setup";
    case AP_SEED_SCAN_REFUSED: return "Unsupported";
    case AP_SEED_SCAN_IO_ERROR: return "Error";
    case AP_SEED_SCAN_LOAD_FAILED: return "Load failed";
    case AP_SEED_SCAN_PATH_TOO_LONG: return "Path too long";
    case AP_SEED_SCAN_RACE_GRID_UNSUPPORTED: return "No race grid";
    default: return "Unknown";
    }
}

/* The full state for the detail panel; the list uses the short word. */
static const char *CT_SeedStateLong(const struct AP_SeedContentRow *r)
{
    if (ap_seed_row_state(r) == AP_SEED_STATE_MISSING && r->main_present && !r->relic_present)
        return "Relic missing";
    switch (r->scan)
    {
    case AP_SEED_SCAN_MISMATCH: return "File mismatch";
    case AP_SEED_SCAN_SETUP: return "Finish setup";
    case AP_SEED_SCAN_REFUSED: return "Unsupported";
    case AP_SEED_SCAN_IO_ERROR: return "Read error";
    default: return CT_SeedStateText(r);
    }
}

static int CT_SeedReady(void) { return ap_seed_ready_count(s_ctSeedRows, s_ctSeedCount); }

static int CT_SeedInstallAvailable(void)
{
    if (s_ctSeedLegacy) return ap_seed_row_downloadable(&s_ctSeedRows[0]);
    return ap_seed_install_plan(s_ctSeedRows, s_ctSeedCount, 0, NULL, NULL, NULL, NULL, 0) == AP_SEED_PLAN_OK;
}

/* Installed Library revisions with the seed track's title: an explanation,
   never a Ready claim (the seed's pins decide). */
static int CT_CopiesText(const struct AP_SeedContentRow *r, char *out, size_t size)
{
    size_t i, used = 0;
    int found = 0;
    out[0] = 0;
    for (i = 0; i < s_contentLibrary.count && used + 1 < size; i++)
    {
        const struct CustomTrackLibraryEntry *e = &s_contentLibrary.entries[i];
        const char *a = e->title, *b = r->title;
        if (!e->installed && !e->scanFailed) continue;
        for (; *a && *b; a++, b++)
        {
            int ca = *a >= 'A' && *a <= 'Z' ? *a + 32 : (unsigned char)*a;
            int cb = *b >= 'A' && *b <= 'Z' ? *b + 32 : (unsigned char)*b;
            if (ca != cb) break;
        }
        if (*a || *b) continue;
        used += (size_t)snprintf(out + used, size - used, "%sv%.24s %s%s", found ? ". " : "", e->version,
                                 e->installed ? (e->local.xdelta ? "imported" : "installed") : "failed checks",
                                 e->installed && !strcmp(e->version, r->revision) ? ", the seed's version" : "");
        found++;
    }
    if (!found) snprintf(out, size, "No installed copy with this name.");
    else if (used + 1 < size)
        snprintf(out + used, size - used, ". The seed checks the exact files, not the name.");
    return found;
}

static int CT_SeedActions(const struct AP_SeedContentRow *r, struct CT_Action *a)
{
    int n = 0, state = ap_seed_row_state(r);
    const int busy = AP_SeedContentInstallBusy() || s_ctLegacyDownload;
    CT_Add(a, &n, CT_ACT_RESOLVE, ap_seed_row_downloadable(r) ? "Review download" : "Find local files",
           r->source == AP_SEED_SOURCE_BUNDLED && state == AP_SEED_STATE_READY ? "Comes with the client. Nothing to do." :
           busy ? "An install is running. Wait for it to finish." : "");
    CT_Add(a, &n, CT_ACT_SEED_VERIFY, "Verify files", busy ? "An install is running. Wait for it to finish." : "");
    {
        int trackID = r->saphi_track_id;
        size_t i;
        for (i = 0; i < s_contentLibrary.count && !trackID; i++)
            if (!strcmp(s_contentLibrary.entries[i].title, r->title)) trackID = s_contentLibrary.entries[i].local.trackID;
        for (i = 0; i < CustomSaphi_Count(s_saphiCatalogue) && !trackID; i++)
            if (!strcmp(CustomSaphi_Row(s_saphiCatalogue, i)->title, r->title)) trackID = CustomSaphi_Row(s_saphiCatalogue, i)->trackID;
        CT_Add(a, &n, CT_ACT_SOURCE, "Track website",
               r->index == -2 || trackID > 0 ? "" : r->source == AP_SEED_SOURCE_BUNDLED ? "Comes with the client." :
               "No source page is known for this track.");
    }
    CT_Add(a, &n, CT_ACT_FILES, "Required files", "");
    CT_Add(a, &n, CT_ACT_COPIES, "Installed copies", "");
    return n;
}

static void CT_Info(const char *title, const char *text)
{
    snprintf(s_ctInfoTitle, sizeof s_ctInfoTitle, "%s", title);
    snprintf(s_ctInfo, sizeof s_ctInfo, "%s", text);
    s_ctInfoTop = 0;
    s_ctInfoReturn = s_ctFocus;
    s_ctSub = CT_SUB_INFO;
    s_ctFocus = CT_FOCUS_SUB;
}

static void CT_RequiredFiles(const struct AP_SeedContentRow *r)
{
    char text[CT_TEXT_MAX], lev[24], vrm[24], instruction[CT_INSTRUCTION_MAX], locator[160], folder[AP_SEED_ID_MAX];
    ap_seed_format_bytes(r->lev_bytes, lev, sizeof lev);
    ap_seed_format_bytes(r->vrm_bytes, vrm, sizeof vrm);
    ap_seed_instruction_for_menu(r, instruction, sizeof instruction, Config_FromHub());
    ap_seed_locator_line(r, locator, sizeof locator);
    ap_seed_plain_text(r->folder, folder, sizeof folder);
    if (r->source == AP_SEED_SOURCE_BUNDLED)
        snprintf(text, sizeof text, "Comes with the client in tracks/%s. %s", folder, instruction);
    else if (r->lev_bytes || r->vrm_bytes)
        snprintf(text, sizeof text, "Main v%s. Level %s, textures %s. "
                 "Use tracks/%s/original. %s. %s",
                 r->revision, lev, vrm, folder, locator, instruction);
    else
        snprintf(text, sizeof text, "Version %s. The original LEV and VRM go in tracks/%s/original. %s",
                 r->revision, folder, instruction);
    if (r->relic_revision[0])
    {
        char main[CT_TEXT_MAX];
        snprintf(main, sizeof main, "%s", text);
        ap_seed_format_bytes(r->relic_lev_bytes, lev, sizeof lev);
        ap_seed_format_bytes(r->relic_vrm_bytes, vrm, sizeof vrm);
        snprintf(text, sizeof text, "Relic v%s %s. Level %s, textures %s. Main files %s. %.790s",
                 r->relic_revision, r->relic_present ? "verified" : "needed", lev, vrm,
                 r->main_present ? "verified" : "needed", main);
    }
    CT_Info(r->title, text);
}

static void CT_SeedIdentity(void)
{
    char seed[96] = "", slot[64] = "", text[512];
    ap_net_seed_name(seed, sizeof seed);
    ap_net_slot_name(slot, sizeof slot);
    if (!s_ctSeedCount && !ap_net_is_connected())
        snprintf(text, sizeof text, "%s", seed[0] || AP_Solo_SessionActive() ?
                 "Seed data is not loaded yet. Wait for the room connection." :
                 "No room or Play Solo seed is loaded.");
    else
        snprintf(text, sizeof text, "%s. Seed %s. Slot %s. Needs %d custom track%s, %d ready.",
                 AP_Solo_SessionActive() ? "Play Solo seed" : "Connected room", seed[0] ? seed : "unknown",
                 slot[0] ? slot : "unknown", s_ctSeedCount, s_ctSeedCount == 1 ? "" : "s", CT_SeedReady());
    CT_Info("Room details", text);
}

static void CT_SeedRescan(void)
{
    if (AP_SeedContentInstallBusy() || s_ctLegacyDownload)
    {
        CT_SetMessage("Wait for the install to finish, then Rescan.");
        return;
    }
    AP_SeedContentRegistryRetry();
    AP_CustomContentRescan();
    CT_BuildSeed(1);
    if (s_ctFocus == CT_FOCUS_CONTROLS) CT_FocusIssue();
    snprintf(s_ctMessage, sizeof s_ctMessage, "Rescanned. Ready: %d / %d.", CT_SeedReady(), s_ctSeedCount);
}

/* Nothing changes until the final review page is confirmed. */
static void CT_InstallMissing(void)
{
    int plan[AP_SEED_ROWS_MAX], queued = 0;
    uint64_t bytes = 0;
    char reason[200];
    if (s_ctSeedLegacy)
    {
        if (ap_seed_row_state(&s_ctSeedRows[0]) == AP_SEED_STATE_READY) CT_SetMessage("Every track this seed needs is ready.");
        else if (s_ctSeedRows[0].source == AP_SEED_SOURCE_NOT_ALLOWED) CT_RequiredFiles(&s_ctSeedRows[0]);
        else if (ap_seed_row_downloadable(&s_ctSeedRows[0])) { plan[0] = 0; queued = 1; }
        else CT_RequiredFiles(&s_ctSeedRows[0]);
        if (!queued) return;
    }
    if (s_ctSeedLegacy || AP_SeedContentPreviewRows(s_ctSeedRows, s_ctSeedCount, plan, &queued,
                                                    &bytes, reason, sizeof reason) == AP_SEED_PLAN_OK)
    {
        s_ctReviewLegacy = s_ctSeedLegacy;
        s_ctReviewSeed[0] = 0;
        ap_net_seed_name(s_ctReviewSeed, sizeof s_ctReviewSeed);
        ap_seed_review_capture(&s_ctReview, ap_content_plan_epoch(), s_ctSeedRows, plan, queued);
        s_ctSub = CT_SUB_INSTALL;
        s_ctFocus = CT_FOCUS_SUB;
        s_ctSubSel = 0;
        CT_SetMessage("");
    }
    else CT_SetMessage(reason);
}

static void CT_Resolve(const struct AP_SeedContentRow *r)
{
    if (r->index == -2)
    {
        if (ap_seed_row_state(r) == AP_SEED_STATE_READY) CT_SetMessage("Ready. Files verified.");
        else if (r->source == AP_SEED_SOURCE_NOT_ALLOWED) CT_RequiredFiles(r);
        else CT_InstallMissing();
        return;
    }
    /* The shared store first: a rescan finds an installed copy with the
       seed's exact files. Then the seed's download, then the instructions. */
    const uint64_t epoch = ap_content_plan_epoch();
    const int index = r->index;
    if (ap_seed_row_state(r) != AP_SEED_STATE_READY) CT_SeedRescan();
    if (epoch != ap_content_plan_epoch() || s_ctSeedLegacy || !s_ctSeedCount ||
        r >= s_ctSeedRows + s_ctSeedCount || r->index != index)
    {
        CT_SetMessage("Room changed. Check tracks again.");
        return;
    }
    if (ap_seed_row_state(r) == AP_SEED_STATE_READY) CT_SetMessage("Ready. The installed files match this seed.");
    else if (ap_seed_row_downloadable(r)) CT_InstallMissing();
    else CT_RequiredFiles(r);
}

/* ---- per-frame jobs ----------------------------------------------------- */

/* A Saphi install finished since the last frame: its outcome, a failure with
   its HTTP status, replaces "Downloading and checking..." once the frame's
   fresh-visit reset has run. */
static int s_ctSaphiOutcome;
static void CT_Poll(void)
{
    static int saphiWasDownloading;
    char detail[128];
    MM_CustomLibrary_Tick(0);
    MM_CustomManager_Poll();
    if (saphiWasDownloading && !s_saphiDownloading && s_saphiMessage[0]) s_ctSaphiOutcome = 1;
    saphiWasDownloading = s_saphiDownloading;
    /* The catalogue loads once per session on the first visit, as on the
       Track Manager; Refresh catalogue loads it again. */
    if (!s_saphiLoaded && !s_saphiRefreshBusy)
    {
        s_saphiLoaded = 1;
        s_saphiRefreshBusy = CustomSaphi_StartRefresh(NativeAssets_GetAssetDir());
        s_saphiRefreshFailed = !s_saphiRefreshBusy;
        ap_track_consent_refresh_assets(NativeAssets_GetAssetDir()); /* A4-74 */
    }
    const int installing = AP_SeedContentInstallBusy();
    if (!AP_SeedContentInstallTick(s_ctMessage, sizeof s_ctMessage) && installing)
    {
        CT_BuildSeed(1);
        CT_FocusIssue();
        s_ctRetry = s_ctReview.epoch == ap_content_plan_epoch() && CT_SeedInstallAvailable();
    }
    /* A finished refresh: the page controls show the catalogue state instead. */
    if (!s_saphiRefreshBusy && !strncmp(s_ctMessage, "Refreshing", 10)) s_ctMessage[0] = 0;
    if (!MM_CustomLibrary_Busy() && !strncmp(s_ctMessage, "Rescanning", 10))
        CT_SetMessage(s_contentStoreMessage[0] ? s_contentStoreMessage : "Installed track files checked.");
    if (s_ctLegacyDownload)
    {
        int state = AP_CustomContentDownloadStatus(detail, sizeof detail);
        CT_SetMessage(detail);
        if (state == AP_CT_DOWNLOAD_SUCCEEDED)
        {
            s_ctLegacyDownload = 0;
            AP_CustomContentVerify();
            CT_SetMessage(AP_CustomContentStatus()->detail);
        }
        else if (state == AP_CT_DOWNLOAD_FAILED) s_ctLegacyDownload = 0;
    }
}

static int CT_JobsBusy(void)
{
    return MM_CustomLibrary_Busy() || AP_SeedContentInstallBusy() || s_ctLegacyDownload;
}

/* Back belongs to the screen until the tab strip has focus. */
static int MM_CustomTracks_ConsumesBack(int section)
{
    return section == s_customContentSection &&
           (s_ctFocus != CT_FOCUS_TABS || MM_CustomImport_Active() || s_contentSearchEditing);
}

static void CT_GoTab(int tab)
{
    if (Config_FromHub()) return;
    if (tab == s_ctTab) return;
    DecalFont_ResetLineBox(TEXT_SLOT_LIBRARY);
    s_ctTab = tab;
    s_ctSub = CT_SUB_NONE;
    s_ctMessage[0] = 0;
    OtherFX_Play(0, 1);
}

static void CT_OpenImport(void)
{
    if (s_ctLegacyDownload || AP_SeedContentInstallBusy())
    {
        CT_SetMessage("Wait for the install to finish, then import.");
        s_ctTab = CT_TAB_IMPORT;
        s_ctFocus = CT_FOCUS_TABS;
        return;
    }
    s_ctTab = CT_TAB_IMPORT;
    s_ctSub = CT_SUB_NONE;
    s_ctFocus = CT_FOCUS_LIST;
    MM_CustomImport_Open();
}

/* ---- drawing ------------------------------------------------------------ */

static void CT_DrawTabs(uint32_t *ot)
{
    static const int centre[CT_TAB_COUNT] = {140, 256, 372};
    int t;
    const int hub = Config_FromHub();
    if (!hub) MM_CustomText_Draw("L1", 42, CT_TAB_Y, 28, 1, WHITE, ot);
    for (t = 0; t < CT_TAB_COUNT; t++)
    {
        if (hub && t != CT_TAB_SEED) continue;
        DecalFont_DrawLineOT((char *)s_ctTabNames[t], centre[t], CT_TAB_Y, FONT_SMALL,
                             JUSTIFY_CENTER | (t == s_ctTab ? ORANGE : WHITE), ot);
        if (t == s_ctTab && s_ctFocus == CT_FOCUS_TABS)
        {
            int w = DecalFont_GetLineWidth((char *)s_ctTabNames[t], FONT_SMALL);
            RECT box = {centre[t] - w / 2 - 6, CT_TAB_Y - 2, w + 12, 12};
            CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
        }
    }
    if (!hub) MM_CustomText_Draw("R1", 456, CT_TAB_Y, 28, 1, WHITE, ot);
}

static void CT_DrawPanels(uint32_t *ot)
{
    RECT listBox = {20, 64, 268, 108}, detailBox = {297, 64, 190, 108};
    RECTMENU_DrawInnerRect(&listBox, 0, ot);
    RECTMENU_DrawInnerRect(&detailBox, 0, ot);
}

static void CT_DrawActions(const struct CT_Action *a, int n, uint32_t *ot)
{
    int i, first = CT_First(s_ctActionSel);
    for (i = first; i < first + CT_ROWS && i < n; i++)
        CT_Row(i - first, a[i].label, i == s_ctActionSel, a[i].reason[0] && a[i].id != CT_ACT_EXPORT ? GRAY : WHITE, ot);
    CT_ScrollBar(n, first, ot);
}

/* The detail panel under an action list: the title, then what the selected
   action does or why it cannot, then the last result. */
static void CT_DrawActionDetail(const char *title, const struct CT_Action *a, uint32_t *ot)
{
    CT_DrawPaged(title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
    if (s_ctMessage[0]) CT_DrawPaged(s_ctMessage, CT_DETAIL_X, 98, CT_DETAIL_W, 6, WHITE, ot);
    else if (a && a->reason[0]) CT_DrawPaged(a->reason, CT_DETAIL_X, 98, CT_DETAIL_W, 6, GRAY, ot);
    else if (a) CT_DrawPaged(CT_ActionHelp(a), CT_DETAIL_X, 98, CT_DETAIL_W, 6, WHITE, ot);
}

/* ---- Library tab -------------------------------------------------------- */

static void CT_LibraryVersions(int trackID, size_t *rows, int *count)
{
    size_t i;
    *count = 0;
    for (i = 0; i < CustomSaphi_Count(s_saphiCatalogue) && *count < CTR_LIBRARY_MAX; i++)
        if (CustomSaphi_Row(s_saphiCatalogue, i)->trackID == trackID) rows[(*count)++] = i;
}

static int s_ctExporting;
#include "MM_CustomCollections.c"

static void CT_LibraryFrame(int tapped, uint32_t *ot)
{
    static size_t versions[CTR_LIBRARY_MAX];
    struct CT_Action actions[CT_ACTIONS_MAX];
    struct CT_LibView v;
    const struct CT_LibItem *item = NULL;
    int nActions = 0, *sel = &s_ctListSel[CT_TAB_LIBRARY], i, first;
    char line[256], badges[64];

    if (CT_InCollections()) { CT_CollectionFrame(tapped, ot); return; }
    CT_BuildLibrary();
    int filtered = s_ctFilter != CT_FILTER_ALL || s_ctMode || s_saphiQuery[0];
    if (!s_ctItemCount && filtered && s_ctFocus == CT_FOCUS_LIST && (tapped & (BTN_CROSS | BTN_CIRCLE)))
    {
        s_ctFilter = CT_FILTER_ALL;
        CT_LibraryResetMode();
        s_saphiQuery[0] = 0;
        filtered = 0;
        CT_BuildLibrary();
        tapped = 0;
    }
    /* A player who has already moved must keep their selection, even if the
       store scan finishes several frames after leaving the Import tab. */
    if (s_ctImportFocusPin && !MM_CustomLibrary_Busy())
    {
        for (i = 0; i < s_ctItemCount; i++)
            if (s_ctItems[i].kind == CT_ITEM_INSTALLED &&
                !strcmp(s_contentLibrary.entries[s_ctItems[i].index].manifestSha256, s_ctImportFocusPin))
            {
                *sel = i;
                break;
            }
        s_ctImportFocusPin = NULL;
    }
    if (*sel >= s_ctItemCount) *sel = s_ctItemCount ? s_ctItemCount - 1 : 0;
    if (s_ctFocus == CT_FOCUS_LIST)
    {
        *sel = CT_Step(*sel, s_ctItemCount, tapped);
        if ((tapped & (BTN_CROSS | BTN_CIRCLE)) && s_ctItemCount)
        {
            s_ctFocus = CT_FOCUS_ACTIONS; s_ctActionSel = 0; s_ctMessage[0] = 0;
            OtherFX_Play(1, 1); tapped = 0;
        }
        else if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_CONTROLS; OtherFX_Play(2, 1); tapped = 0; }
        else if (tapped & BTN_SQUARE) { s_ctFocus = CT_FOCUS_CONTROLS; tapped = 0; }
    }
    if (s_ctItemCount) { item = &s_ctItems[*sel]; CT_View(item, &v); nActions = CT_LibraryActions(item, &v, actions); }
    else if (s_ctFocus == CT_FOCUS_ACTIONS || s_ctFocus == CT_FOCUS_SUB) { s_ctFocus = CT_FOCUS_LIST; s_ctSub = CT_SUB_NONE; }
    CT_LibraryMarqueeOwner(item, item ? &v : NULL);

    /* Page controls apply to the entire Library, regardless of its filter. */
    if (s_ctFocus == CT_FOCUS_CONTROLS)
    {
        int *c = &s_ctControlSel[CT_TAB_LIBRARY];
        if (s_ctExporting)
        {
            int state = AP_Solo_JobState();
            if (state == AP_SOLO_JOB_RUNNING && (tapped & (BTN_TRIANGLE | BTN_START)))
            {
                AP_Solo_JobCancel();
                CT_SetMessage("Export cancelled.");
                s_ctExporting = 0;
            }
            else if (state != AP_SOLO_JOB_RUNNING)
            {
                char result[CT_TEXT_MAX];
                if (state == AP_SOLO_JOB_DONE)
                {
                    AP_Solo_ExportReadyYamlResult(result, sizeof result);
                    CT_Info(s_ctExporting == 2 ? "Saved for Play Solo" : "Export tracks", result);
                }
                else
                    CT_Info("Could not export YAML", AP_Solo_JobErrorText());
                AP_Solo_JobClear();
                s_ctExporting = 0;
                s_ctMessage[0] = 0;
                return;
            }
            tapped = 0;
        }
        *c = CT_Step(*c, 7, tapped);
        if (*c == 5 && (tapped & (BTN_LEFT | BTN_RIGHT)))
        {
            s_ctMode = (s_ctMode + ((tapped & BTN_LEFT) ? CT_MODE_COUNT - 1 : 1)) % CT_MODE_COUNT;
            *sel = 0;
            OtherFX_Play(0, 1);
            tapped = 0;
        }
        if (*c == 0 && (tapped & (BTN_LEFT | BTN_RIGHT)))
        {
            s_ctFilter = (s_ctFilter + ((tapped & BTN_LEFT) ? CT_FILTER_COUNT - 1 : 1)) % CT_FILTER_COUNT;
            *sel = 0; OtherFX_Play(0, 1);
        }
        if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            OtherFX_Play(1, 1);
            if (*c == 0 || *c == 5) s_ctFocus = CT_FOCUS_LIST;
            else if (*c == 1)
            {
                strcpy(s_contentSearchBackup, s_saphiQuery);
                NativeText_Begin(s_saphiQuery, sizeof s_saphiQuery, 28, CT_STATUS_Y, 456, 12, 0);
                s_contentSearchEditing = 1;
            }
            else if (*c == 2)
            {
                if (s_saphiRefreshBusy) CT_SetMessage("The catalogue is already loading.");
                else
                {
                    s_saphiRefreshBusy = CustomSaphi_StartRefresh(NativeAssets_GetAssetDir());
                    s_saphiRefreshFailed = !s_saphiRefreshBusy;
                    ap_track_consent_refresh_assets(NativeAssets_GetAssetDir()); /* A4-74 */
                    CT_SetMessage(s_saphiRefreshBusy ? "Refreshing the Project Saphi catalogue..." : "Could not refresh the catalogue.");
                }
            }
            else if (*c == 3)
            {
                s_contentStoreWanted = 1;
                CT_SetMessage("Rescanning the installed track files...");
            }
            else if (*c == 6) { CT_CollectionsOpen(NULL); return; }
            else if (CT_JobsBusy()) CT_SetMessage("Wait for the Custom Tracks job to finish, then export.");
            else if (AP_Solo_ExportReadyYamlStart())
            {
                s_ctExporting = 1;
                tapped = 0;
                CT_SetMessage("Verifying installed tracks and writing YAML...");
            }
            else CT_SetMessage("Could not start the export. Check that the Play Solo runtime is installed and idle.");
        }
        if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_TABS; OtherFX_Play(2, 1); }
        else if (tapped & BTN_SQUARE) { s_ctFocus = CT_FOCUS_LIST; OtherFX_Play(0, 1); }
    }
    else if (s_ctFocus == CT_FOCUS_ACTIONS && item)
    {
        const int action = CT_Step(s_ctActionSel, nActions, tapped);
        if (action != s_ctActionSel) s_ctMessage[0] = 0;
        s_ctActionSel = action;
        if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_LIST; s_ctMessage[0] = 0; OtherFX_Play(2, 1); }
        else if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            const struct CT_Action *a = &actions[s_ctActionSel];
            OtherFX_Play(1, 1);
            if (a->reason[0]) CT_SetMessage(a->reason);
            else switch (a->id)
            {
            case CT_ACT_INSTALL:
                if (!v.allowed && item->kind == CT_ITEM_PACKAGE)
                {
                    AP_CustomContentVerify();
                    CT_SetMessage(AP_CustomContentStatus()->detail);
                }
                else if (!v.allowed) { s_contentStoreWanted = 1; CT_SetMessage("Checking the installed files again."); }
                else if (item->kind == CT_ITEM_PACKAGE) CT_LegacyDownload();
                else if (v.source) CT_StartSaphiInstall(v.source, v.exact);
                else { s_contentStoreWanted = 1; CT_SetMessage("Checking the installed files again."); }
                break;
            case CT_ACT_VERSIONS:
                s_ctSub = CT_SUB_VERSIONS; s_ctFocus = CT_FOCUS_SUB; s_ctSubSel = 0; s_ctMessage[0] = 0;
                break;
            case CT_ACT_SOURCE:
                if (item->kind == CT_ITEM_PACKAGE) CT_OpenURL(AP_CustomContentPackage()->sourceUrl);
                else if (CT_SourceTrackID(&v) > 0) CT_OpenTrackSource(CT_SourceTrackID(&v));
                else CT_OpenURL(v.installed->local.sourceUrl);
                break;
            case CT_ACT_VERIFY:
                AP_CustomContentVerify();
                CT_SetMessage(AP_CustomContentStatus()->detail);
                break;
            case CT_ACT_EXPORT:
                s_ctSub = CT_SUB_EXPORT; s_ctFocus = CT_FOCUS_SUB; s_ctSubSel = 0;
                CT_SetMessage("Copy puts the verified custom_tracks YAML on the clipboard. Save writes it to a file.");
                break;
            case CT_ACT_RELIC:
                s_ctSub = CT_SUB_RELIC; s_ctFocus = CT_FOCUS_SUB; CT_RelicOpen();
                break;
            case CT_ACT_COLLECTIONS:
                CT_CollectionsOpen(v.installed);
                return;
            case CT_ACT_MODES:
            {
                char text[CT_TEXT_MAX], modes[320];
                CT_ModesText(&v, modes, sizeof modes);
                snprintf(text, sizeof text, "%.640s by %.80s. v%.64s. %.224s",
                         v.title, v.author[0] ? v.author : "Unknown", v.version, modes);
                CT_Info("Race modes", text);
                return;
            }
            }
        }
    }
    else if (s_ctFocus == CT_FOCUS_SUB && item)
    {
        if (s_ctSub == CT_SUB_VERSIONS)
        {
            int count;
            CT_LibraryVersions(v.trackID, versions, &count);
            s_ctSubSel = CT_Step(s_ctSubSel, count, tapped);
            if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_ACTIONS; s_ctSub = CT_SUB_NONE; s_ctMessage[0] = 0; OtherFX_Play(2, 1); }
            else if ((tapped & (BTN_CROSS | BTN_CIRCLE)) && count)
            {
                const struct CustomSaphiRevision *r = CustomSaphi_Row(s_saphiCatalogue, versions[s_ctSubSel]);
                int older;
                OtherFX_Play(1, 1);
                if (s_saphiDownloading) CT_SetMessage("A download is running. Wait for it to finish.");
                else CT_StartSaphiInstall(r, MM_CustomSourceInstalled(r, &older));
            }
        }
        else if (s_ctSub == CT_SUB_EXPORT)
        {
            s_ctSubSel = CT_Step(s_ctSubSel, 2, tapped);
            if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_ACTIONS; s_ctSub = CT_SUB_NONE; OtherFX_Play(2, 1); }
            else if (tapped & (BTN_CROSS | BTN_CIRCLE)) { OtherFX_Play(1, 1); CT_Export(item, &v, s_ctSubSel); }
        }
        else if (s_ctSub == CT_SUB_RELIC)
        {
            if (CT_RelicInput(tapped)) { s_ctFocus = CT_FOCUS_ACTIONS; s_ctSub = CT_SUB_NONE; }
        }
    }

    /* Draw. */
    if (s_ctFocus == CT_FOCUS_CONTROLS)
    {
        static const char *const help[7] = {
            "Left/Right changes the filter.",
            "Find a title, author or installed version.",
            "Reload the Saphi catalogue.",
            "Check installed files again.",
            "Export all shareable tracks as YAML.",
            "Left/Right changes the race mode.",
            "Save a list for Play Solo or sharing."};
        const int c = s_ctControlSel[CT_TAB_LIBRARY];
        snprintf(line, sizeof line, "Filter: %s", s_ctFilterNames[s_ctFilter]);
        CT_Row(0, line, c == 0, WHITE, ot);
        snprintf(line, sizeof line, "Search: %s", s_saphiQuery[0] ? s_saphiQuery : "none");
        CT_Row(1, line, c == 1, WHITE, ot);
        CT_Row(2, "Refresh catalogue", c == 2, WHITE, ot);
        CT_Row(3, "Rescan local files", c == 3, WHITE, ot);
        CT_Row(4, "Export tracks", c == 4, WHITE, ot);
        snprintf(line, sizeof line, "Mode: %s", s_ctModes[s_ctMode]);
        CT_Row(5, line, c == 5, WHITE, ot);
        CT_Row(6, "Collections", c == 6, WHITE, ot);
        CT_DrawPaged(help[c], CT_DETAIL_X, 70, CT_DETAIL_W, 4, WHITE, ot);
        {
            const char *state = (c == 4 || c == 6) && s_ctMessage[0] ? s_ctMessage :
                s_contentStoreMessage[0] ? s_contentStoreMessage :
                s_ctMessage[0] ? s_ctMessage : s_saphiRefreshBusy ? "Catalogue: loading..." :
                !s_saphiCatalogue ? "Catalogue: unavailable. Installed tracks still listed." :
                s_saphiRefreshFailed ? "Catalogue: offline, showing the last copy loaded." : "Catalogue: loaded.";
            /* A4-74: the permission list's state after the catalogue's. */
            char permission[200], text[CT_TEXT_MAX];
            CT_PermissionLine(permission, sizeof permission);
            snprintf(text, sizeof text, "%s%s%s", state, permission[0] ? " " : "", permission);
            CT_DrawPaged(text, CT_DETAIL_X, 122, CT_DETAIL_W, 4, ORANGE, ot);
        }
    }
    else if (s_ctFocus == CT_FOCUS_ACTIONS && item)
    {
        CT_DrawActions(actions, nActions, ot);
        CT_DrawActionDetail(v.title, &actions[s_ctActionSel], ot);
    }
    else if (s_ctFocus == CT_FOCUS_SUB && item && s_ctSub == CT_SUB_VERSIONS)
    {
        int count;
        CT_LibraryVersions(v.trackID, versions, &count);
        first = CT_First(s_ctSubSel);
        for (i = first; i < first + CT_ROWS && i < count; i++)
        {
            const struct CustomSaphiRevision *r = CustomSaphi_Row(s_saphiCatalogue, versions[i]);
            int older;
            snprintf(line, sizeof line, "v%.64s", r->version);
            CT_RowState(i - first, line, MM_CustomSourceInstalled(r, &older) ? "Installed" : r->disabledReason[0] ? "Off" : "Available",
                        i == s_ctSubSel, WHITE, ot);
        }
        CT_ScrollBar(count, first, ot);
        if (count)
        {
            const struct CustomSaphiRevision *r = CustomSaphi_Row(s_saphiCatalogue, versions[s_ctSubSel]);
            int older;
            const struct CustomTrackLibraryEntry *exact = MM_CustomSourceInstalled(r, &older);
            const int relicFill = exact && !exact->local.relic &&
                CustomTrackLibrary_Admission(exact, 1) == CTR_ADMISSION_READY &&
                ap_content_track_fill_available(exact->local.levSha256, exact->local.vrmSha256, exact->local.laps);
            CT_DrawPaged(r->title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
            snprintf(line, sizeof line, "v%.64s %s", r->version, (r->modeTags & 1) ? "Arcade" :
                     (r->modeTags & 4) ? "Relic" : (r->modeTags & 2) ? "TT" : "Other");
            MM_CustomText_Draw(line, CT_DETAIL_X, 98, CT_DETAIL_W, 1, WHITE, ot);
            if (v.installed && v.installed->installed && strcmp(v.installed->version, r->version))
                snprintf(line, sizeof line, "Add this copy. Keep v%.64s for older rooms.", v.installed->version);
            else snprintf(line, sizeof line, "Download this version. Older rooms keep their version.");
            CT_DrawPaged(s_ctMessage[0] ? s_ctMessage : r->disabledReason[0] ? r->disabledReason :
                         exact ? (CT_NeedsRelicUpdate(r, exact) && CT_RevisionAllowed(r) ?
                         "Installed. Confirm updates its Relic data." : relicFill ?
                         "Installed. Relic Race uses verified crates and times for this edition." :
                         "Installed. Confirm checks the files again.") :
                         line,
                         CT_DETAIL_X, 112, CT_DETAIL_W, 5, WHITE, ot);
        }
    }
    else if (s_ctFocus == CT_FOCUS_SUB && item && s_ctSub == CT_SUB_EXPORT)
    {
        CT_Row(0, "Copy YAML", s_ctSubSel == 0, WHITE, ot);
        CT_Row(1, "Save YAML", s_ctSubSel == 1, WHITE, ot);
        CT_DrawActionDetail(v.title, NULL, ot);
    }
    else if (s_ctFocus == CT_FOCUS_SUB && item && s_ctSub == CT_SUB_RELIC)
    {
        CT_RelicDraw(ot);
        CT_DrawActionDetail("Relic times", NULL, ot);
    }
    else
    {
        first = CT_First(*sel);
        for (i = first; i < first + CT_ROWS && i < s_ctItemCount; i++)
        {
            CT_Row(i - first, CT_ItemTitle(&s_ctItems[i]), i == *sel && s_ctFocus == CT_FOCUS_LIST, WHITE, ot);
        }
        CT_ScrollBar(s_ctItemCount, first, ot);
        if (!s_ctItemCount && filtered)
            CT_Row(0, "Clear filters", s_ctFocus == CT_FOCUS_LIST, WHITE, ot);
        if (!s_ctItemCount)
            MM_CustomText_Draw(s_saphiQuery[0] ? "No search matches" :
                               s_ctMode ? "No matches for this mode." :
                               s_ctFilter == CT_FILTER_INSTALLED ? "No installed tracks. Import or Browse to add some." :
                               s_saphiRefreshBusy ? "Loading Project Saphi..." :
                               s_ctNotAllowed ? CT_PermissionEmpty() :
                               s_ctFilter == CT_FILTER_BROWSE ? "Catalogue unavailable. Refresh it from the page controls." :
                               "No tracks yet. Refresh the catalogue or import a patch.",
                               CT_LIST_X, 90, CT_LIST_W, 4, WHITE, ot);
        if (s_ctFocus == CT_FOCUS_TABS && !s_saphiDownloading && !s_ctLegacyDownload &&
            !strstr(s_saphiMessage, "publication failed"))
        {
            CT_DrawPaged("Local tracks and Saphi catalogue.", CT_DETAIL_X, 70, CT_DETAIL_W, 4, WHITE, ot);
            CT_DrawPaged(s_saphiRefreshBusy ? "Loading Project Saphi..." :
                         s_saphiRefreshFailed ? "Catalogue failed. Use controls to refresh." :
                         "Open for tracks. Controls to browse.",
                         CT_DETAIL_X, 122, CT_DETAIL_W, 4, ORANGE, ot);
        }
        else if (item)
        {
            CT_DrawPaged(v.title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
            snprintf(line, sizeof line, "v%.32s", v.version);
            MM_CustomText_Draw(line, CT_DETAIL_X, 96, CT_DETAIL_W, 1, WHITE, ot);
            char credit[CTR_TRACK_CREDIT_MAX];
            CustomTrackCredit_EnsureRegistry(NativeAssets_GetAssetDir());
            if (item->kind == CT_ITEM_INSTALLED)
                CustomPackage_TrackCredit(&v.installed->local, v.author, credit, sizeof credit);
            else if (item->kind == CT_ITEM_PACKAGE)
            {
                const struct CustomTrackManagerPackage *p = AP_CustomContentPackage();
                CustomTrackCredit_Format(credit, sizeof credit, p->levSha256, p->vrmSha256,
                                         CT_PackageTrackID(), p->author, "Project Saphi");
            }
            else
                CustomTrackCredit_Format(credit, sizeof credit, v.source->lev.sha256, v.source->vrm.sha256,
                                         v.trackID, v.author, "Project Saphi");
            UI_DrawTrackCredit(credit, CT_DETAIL_X + CT_DETAIL_W / 2, 108, CT_DETAIL_W, TEXT_MARQUEE);
            CT_Badges(&v, item->kind, badges, sizeof badges);
            MM_CustomText_Draw(badges, CT_DETAIL_X, 120, CT_DETAIL_W, 1, ORANGE, ot);
            {
                const struct CustomTrackLibraryEntry *e = v.installed;
                const char *status = s_saphiDownloading ? s_saphiMessage :
                    strstr(s_saphiMessage, "publication failed") ? s_saphiMessage :
                    !v.allowed ? CT_PermissionShort() :
                    item->kind == CT_ITEM_PACKAGE ? AP_CustomContentStatus()->detail :
                    v.source && v.source->disabledReason[0] && !e ? v.source->disabledReason :
                    v.older && !v.exact && v.source ? "Update available" : "";
                CT_ModesText(&v, line, sizeof line);
                if (e && !e->installed && e->disabledReason[0])
                    snprintf(line, sizeof line, "%.*s", (int)sizeof line - 1, e->disabledReason);
                const int bad = (v.source && v.source->disabledReason[0] && !e) || strstr(s_saphiMessage, "failed") ||
                                (item->kind == CT_ITEM_PACKAGE && AP_CustomContentStatus()->state != CTR_CT_MANAGER_READY);
                CT_DrawPaged(status[0] ? status : line, CT_DETAIL_X, 132, CT_DETAIL_W, 2, status[0] && bad ? RED : WHITE, ot);
            }
            MM_CustomText_Draw(NativeMenu_Labels("*: Actions"), CT_DETAIL_X, 159 + 2, CT_DETAIL_W, 1, ORANGE, ot);
        }
    }

    if (!s_contentSearchEditing)
    {
        snprintf(line, sizeof line, "Filter: %s   %d/%d%s%.12s", s_ctFilterNames[s_ctFilter],
                 s_ctItemCount ? *sel + 1 : 0, s_ctItemCount, s_saphiQuery[0] ? "   " : "", s_saphiQuery);
        if (s_ctMode) snprintf(line, sizeof line, "%s  %s  %d/%d", s_ctFilterNames[s_ctFilter],
                               s_ctModes[s_ctMode], s_ctItemCount ? *sel + 1 : 0, s_ctItemCount);
        if (s_ctItemCount && s_saphiRefreshBusy) snprintf(line, sizeof line, "Loading Saphi catalogue...");
        else if (s_ctItemCount && s_saphiRefreshFailed) snprintf(line, sizeof line, "Could not refresh catalogue.");
        CT_Footer(line, NULL, ot);
    }
    CT_Footer(NULL, s_ctExporting ? NativeMenu_Labels("^: Cancel") :
                    s_ctFocus == CT_FOCUS_TABS ? NULL :
                    s_ctFocus == CT_FOCUS_LIST && !s_ctItemCount ? NativeMenu_Labels(filtered ? "*: Clear   [: Filter   ^: Back" : "[: Filter   ^: Back") :
                    s_ctFocus == CT_FOCUS_LIST ? NativeMenu_Labels("*: Actions  [: Filter  ^: Back") :
                    s_ctFocus == CT_FOCUS_CONTROLS ? NativeMenu_Labels("*: Select   [: Tracks   ^: Tabs") :
                    s_ctFocus == CT_FOCUS_ACTIONS ? NativeMenu_Labels("*: Select   ^: Tracks") :
                    s_ctSub == CT_SUB_RELIC ? NativeMenu_Labels("Left/Right: Move   ^: Cancel") : NativeMenu_Labels("*: Select   ^: Back"), ot);
}

/* ---- This Seed tab ------------------------------------------------------ */

/* The room contents and permissions may change between reviewing and
   confirming. Revalidate on the very frame of the press, including legacy
   rooms. Never let a change turn a review into an install of another list. */
static int CT_ReviewDownload(int tapped, uint32_t *ot)
{
    int plan[AP_SEED_ROWS_MAX], n = 0, cached = 0;
    uint64_t bytes = 0;
    char reason[200] = "", title[256], line[96], seed[256] = "", size[24];
    ap_net_seed_name(seed, sizeof seed);
    if (s_ctSeedLegacy && CT_SeedInstallAvailable()) { plan[0] = 0; n = 1; }
    else if (!s_ctSeedLegacy)
        AP_SeedContentPreviewRows(s_ctSeedRows, s_ctSeedCount, plan, &n, &bytes, reason, sizeof reason);
    if ((tapped & (BTN_TRIANGLE | BTN_START)) || !n || CT_JobsBusy() ||
        s_ctReviewLegacy != s_ctSeedLegacy || strcmp(seed, s_ctReviewSeed) ||
        !ap_seed_review_matches(&s_ctReview, ap_content_plan_epoch(), s_ctSeedRows, plan, n))
    {
        CT_SetMessage((tapped & (BTN_TRIANGLE | BTN_START)) ? "Nothing was installed." :
                      (reason[0] ? reason : "Track list changed. Review again."));
        s_ctSub = CT_SUB_NONE;
        s_ctFocus = CT_FOCUS_CONTROLS;
        OtherFX_Play(2, 1);
        return 0;
    }
    const int pageSize = CT_ROWS - 1;
    const int pages = (n + pageSize - 1) / pageSize;
    int page = s_ctSubSel / pageSize;
    if (tapped & (BTN_CROSS | BTN_CIRCLE))
    {
        OtherFX_Play(1, 1);
        if (page + 1 == pages)
        {
            s_ctSub = CT_SUB_NONE;
            s_ctFocus = CT_FOCUS_CONTROLS;
            if (s_ctSeedLegacy) CT_LegacyDownload();
            else s_ctRetry = !AP_SeedContentInstallReviewed(&s_ctReview, s_ctMessage, sizeof s_ctMessage);
            return 0;
        }
        s_ctSubSel = (page + 1) * pageSize;
    }
    else if ((tapped & BTN_LEFT) && page) s_ctSubSel = (page - 1) * pageSize;
    else if ((tapped & BTN_RIGHT) && page + 1 < pages) s_ctSubSel = (page + 1) * pageSize;
    else if ((tapped & BTN_UP) && s_ctSubSel > 0) s_ctSubSel--;
    else if ((tapped & BTN_DOWN) && s_ctSubSel + 1 < n) s_ctSubSel++;
    if (tapped) DecalFont_ResetLineBox(TEXT_SLOT_LIBRARY);
    page = s_ctSubSel / pageSize;
    int first = page * pageSize;
    for (int i = first; i < first + pageSize && i < n; ++i)
        CT_Row(i - first, s_ctSeedRows[plan[i]].title, i == s_ctSubSel, WHITE, ot);
    for (int i = 0; i < n; ++i)
        if (s_ctSeedRows[plan[i]].registry == AP_SEED_REGISTRY_CACHED) ++cached;
    const struct AP_SeedContentRow *item = &s_ctSeedRows[plan[s_ctSubSel]];
    const int other = s_ctSeedCount - CT_SeedReady() - n;
    snprintf(line, sizeof line, "Page %d/%d", page + 1, pages);
    ap_seed_format_bytes(bytes, size, sizeof size);
    CT_RowState(6, line, bytes ? size : "Saphi", 0, ORANGE, ot);
    CT_DrawPaged(item->title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
    if (item->relic_revision[0] && !item->relic_present && !item->main_present)
        snprintf(title, sizeof title, "Main v%s Relic v%s", item->revision, item->relic_revision);
    else snprintf(title, sizeof title, "%s v%s", item->main_present ? "Relic" : "Main",
                  item->main_present ? item->relic_revision : item->revision);
    CT_DrawPaged(title, CT_DETAIL_X, 96, CT_DETAIL_W, 3, WHITE, ot);
    if (bytes)
    {
        ap_seed_format_bytes(ap_seed_missing_bytes(item), size, sizeof size);
        MM_CustomText_Draw(size, CT_DETAIL_X, 134, CT_DETAIL_W, 1, WHITE, ot);
    }
    MM_CustomText_Draw(cached ? "Saphi cached" : "Project Saphi", CT_DETAIL_X, 148, CT_DETAIL_W, 1, WHITE, ot);
    snprintf(line, sizeof line, "%d track%s", n, n == 1 ? "" : "s");
    MM_CustomText_Draw(line, CT_DETAIL_X, 161, CT_DETAIL_W, 1, ORANGE, ot);
    if (other) snprintf(line, sizeof line, "%d more need%s attention", other, other == 1 ? "s" : "");
    else snprintf(line, sizeof line, "Leaving pauses the install queue.");
    CT_Footer(line, NativeMenu_Labels(page + 1 == pages ? "*: Install required   ^: Cancel" :
                                                             "*: Next page   ^: Cancel"), ot);
    return 1;
}

static void CT_SeedFrame(int tapped, int installAvailable, uint32_t *ot)
{
    struct CT_Action actions[CT_ACTIONS_MAX];
    const struct AP_SeedContentRow *r = NULL;
    int nActions = 0, *sel = &s_ctListSel[CT_TAB_SEED], i, first;
    char line[256], size[24], seed[96] = "";

    if (*sel >= s_ctSeedCount) *sel = s_ctSeedCount ? s_ctSeedCount - 1 : 0;
    if (s_ctFocus == CT_FOCUS_LIST)
    {
        *sel = CT_Step(*sel, s_ctSeedCount, tapped);
        if ((tapped & (BTN_CROSS | BTN_CIRCLE)) && s_ctSeedCount)
        {
            s_ctFocus = CT_FOCUS_ACTIONS; s_ctActionSel = 0; s_ctMessage[0] = 0;
            OtherFX_Play(1, 1); tapped = 0;
        }
        else if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_CONTROLS; OtherFX_Play(2, 1); tapped = 0; }
    }
    if (s_ctSeedCount) { r = &s_ctSeedRows[*sel]; nActions = CT_SeedActions(r, actions); }
    else if (s_ctFocus == CT_FOCUS_ACTIONS || (s_ctFocus == CT_FOCUS_SUB && s_ctSub != CT_SUB_INFO))
    {
        s_ctFocus = CT_FOCUS_CONTROLS; s_ctSub = CT_SUB_NONE;
    }

    if (s_ctFocus == CT_FOCUS_CONTROLS)
    {
        int *c = &s_ctControlSel[CT_TAB_SEED];
        const int old = *c;
        *c = CT_Step(*c, CT_SeedReady() + 1 < s_ctSeedCount ? 4 : 3, tapped);
        if (*c != old && !AP_SeedContentInstallBusy()) CT_SetMessage("");
        if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            OtherFX_Play(1, 1);
            if (*c == 0)
            {
                if (installAvailable) CT_InstallMissing();
                else if (CT_JobsBusy()) CT_SetMessage("Wait for the install to finish.");
                else if (CT_SeedReady() < s_ctSeedCount)
                {
                    if (!r || ap_seed_row_state(r) == AP_SEED_STATE_READY) CT_FocusIssue();
                    CT_RequiredFiles(&s_ctSeedRows[*sel]);
                }
                else if (s_ctSeedCount) s_ctFocus = CT_FOCUS_LIST;
                else CT_SeedIdentity();
            }
            else if (*c == 1) CT_SeedRescan();
            else if (*c == 2) CT_SeedIdentity();
            else
            {
                const int current = r && ap_seed_row_state(r) != AP_SEED_STATE_READY ? *sel : CT_NextIssue(-1);
                const int next = CT_NextIssue(current);
                if (next >= 0) *sel = next;
                CT_SetMessage("");
            }
        }
        else if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_TABS; OtherFX_Play(2, 1); }
        else if ((tapped & BTN_SQUARE) && s_ctSeedCount) { s_ctFocus = CT_FOCUS_LIST; OtherFX_Play(0, 1); }
    }
    else if (s_ctFocus == CT_FOCUS_ACTIONS && r)
    {
        s_ctActionSel = CT_Step(s_ctActionSel, nActions, tapped);
        if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctFocus = CT_FOCUS_LIST; s_ctMessage[0] = 0; OtherFX_Play(2, 1); }
        else if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            const struct CT_Action *a = &actions[s_ctActionSel];
            OtherFX_Play(1, 1);
            if (a->reason[0]) CT_SetMessage(a->reason);
            else switch (a->id)
            {
            case CT_ACT_RESOLVE: CT_Resolve(r); break;
            case CT_ACT_SEED_VERIFY:
                AP_CustomContentVerify();
                CT_BuildSeed(1);
                if (r->index == -2) CT_SetMessage(AP_CustomContentStatus()->detail);
                else snprintf(s_ctMessage, sizeof s_ctMessage, "Checked. %s: %s.", r->title, CT_SeedStateText(r));
                break;
            case CT_ACT_SOURCE:
                if (r->index == -2) CT_OpenURL(AP_CustomContentPackage()->sourceUrl);
                else
                {
                    int trackID = r->saphi_track_id;
                    size_t k;
                    for (k = 0; k < s_contentLibrary.count && !trackID; k++)
                        if (!strcmp(s_contentLibrary.entries[k].title, r->title)) trackID = s_contentLibrary.entries[k].local.trackID;
                    for (k = 0; k < CustomSaphi_Count(s_saphiCatalogue) && !trackID; k++)
                        if (!strcmp(CustomSaphi_Row(s_saphiCatalogue, k)->title, r->title)) trackID = CustomSaphi_Row(s_saphiCatalogue, k)->trackID;
                    CT_OpenTrackSource(trackID);
                }
                break;
            case CT_ACT_FILES: CT_RequiredFiles(r); break;
            case CT_ACT_COPIES:
            {
                char copies[CT_TEXT_MAX];
                CT_CopiesText(r, copies, sizeof copies);
                CT_Info(r->title, copies);
                break;
            }
            }
        }
    }
    else if (s_ctFocus == CT_FOCUS_SUB && s_ctSub == CT_SUB_INSTALL)
    {
        if (CT_ReviewDownload(tapped, ot)) return;
    }

    /* A review opened by this very press is drawn with no input. */
    if (s_ctFocus == CT_FOCUS_SUB && s_ctSub == CT_SUB_INSTALL && CT_ReviewDownload(0, ot)) return;
    if (s_ctFocus == CT_FOCUS_CONTROLS)
    {
        const int c = s_ctControlSel[CT_TAB_SEED];
        const int issues = s_ctSeedCount - CT_SeedReady();
        const int selected = *sel;
        const int here = selected < s_ctSeedCount && ap_seed_row_state(&s_ctSeedRows[selected]) != AP_SEED_STATE_READY;
        const int index = here ? selected : CT_NextIssue(-1);
        const struct AP_SeedContentRow *issue = index >= 0 ? &s_ctSeedRows[index] : NULL;
        const char *action = installAvailable ? (s_ctRetry ? (issues == 1 ? "Retry download" : "Resume download") : "Review download") :
                             issue ? "Required files" : "Show tracks";
        CT_Row(0, action, c == 0, WHITE, ot);
        CT_Row(1, "Rescan files", c == 1, WHITE, ot);
        CT_Row(2, "Room details", c == 2, WHITE, ot);
        if (issues > 1) CT_Row(3, "Next issue", c == 3, WHITE, ot);
        if (issue)
        {
            MM_CustomText_Draw(issue->title, CT_LIST_X, CT_ROW_Y0 + 4 * CT_ROW_H + 2, CT_LIST_W, 2, WHITE, ot);
            const char *why = CT_SeedStateLong(issue);
            if (ap_seed_row_state(issue) == AP_SEED_STATE_MISSING)
            {
                if (issue->main_present && !issue->relic_present) why = "Relic files needed";
                else if (issue->relic_present && !issue->main_present) why = "Main files needed";
                else if (issue->relic_revision[0]) why = "Main, Relic needed";
            }
            CT_Row(6, why, 0, ORANGE, ot);
        }
        if (s_ctMessage[0]) CT_DrawPaged(s_ctMessage, CT_DETAIL_X, 70, CT_DETAIL_W, 8, ORANGE, ot);
        else if (issue && (c == 0 || c == 3))
        {
            CT_DrawPaged(issue->title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
            const int split = issue->relic_revision[0] != 0;
            snprintf(line, sizeof line, "%s v%s", split ? "Main" : "Needs", issue->revision);
            CT_DrawPaged(line, CT_DETAIL_X, 96, CT_DETAIL_W, 2, WHITE, ot);
            if (split)
            {
                snprintf(line, sizeof line, "Relic v%s", issue->relic_revision);
                CT_DrawPaged(line, CT_DETAIL_X, 120, CT_DETAIL_W, 2, WHITE, ot);
            }
            if (ap_seed_row_downloadable(issue))
            {
                uint64_t needed = ap_seed_missing_bytes(issue);
                ap_seed_format_bytes(needed, size, sizeof size);
                snprintf(line, sizeof line, "Saphi %s", needed ? size : "");
            }
            else snprintf(line, sizeof line, "%s", issue->source == AP_SEED_SOURCE_NOT_ALLOWED ? "Manual import" : "Check files");
            CT_DrawPaged(line, CT_DETAIL_X, 146, CT_DETAIL_W, 2, WHITE, ot);
        }
        else CT_DrawPaged(c == 1 ? "Check local files and refresh download sources." :
                          c == 2 ? "Show room, player and required tracks." :
                          s_ctSeedCount ? "All tracks ready." : "No custom tracks listed.",
                          CT_DETAIL_X, 70, CT_DETAIL_W, 8, WHITE, ot);
    }
    else if (s_ctFocus == CT_FOCUS_ACTIONS && r)
    {
        CT_DrawActions(actions, nActions, ot);
        CT_DrawActionDetail(r->title, &actions[s_ctActionSel], ot);
    }
    else
    {
        first = CT_First(*sel);
        for (i = first; i < first + CT_ROWS && i < s_ctSeedCount; i++)
        {
            const struct AP_SeedContentRow *q = &s_ctSeedRows[i];
            CT_RowState(i - first, q->title, CT_SeedStateText(q), i == *sel && s_ctFocus == CT_FOCUS_LIST,
                        ap_seed_row_state(q) == AP_SEED_STATE_READY ? WHITE : RED, ot);
        }
        CT_ScrollBar(s_ctSeedCount, first, ot);
        if (!s_ctSeedCount)
        {
            ap_net_seed_name(seed, sizeof seed);
            MM_CustomText_Draw(ap_net_is_connected() ?
                               "This seed needs no custom tracks. Retail tracks are ready to play." :
                               seed[0] || AP_Solo_SessionActive() ?
                               "Seed data is not loaded yet. Wait for the room connection." :
                               "No seed loaded. Load an Adventure save, then open Options > Custom Tracks in the hub.",
                               CT_LIST_X, 72, CT_LIST_W, 7, WHITE, ot);
            CT_DrawPaged("Only required custom tracks. Library and Import need no seed.", CT_DETAIL_X, 70, CT_DETAIL_W, 7, WHITE, ot);
        }
        if (r)
        {
            char instruction[CT_INSTRUCTION_MAX], about[CT_INSTRUCTION_MAX + 128];
            const int ready = ap_seed_row_state(r) == AP_SEED_STATE_READY;
            CT_DrawPaged(r->title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
            snprintf(line, sizeof line, "Needs v%.40s", r->revision);
            MM_CustomText_Draw(r->source == AP_SEED_SOURCE_BUNDLED ? "Bundled" : line, CT_DETAIL_X, 96, CT_DETAIL_W, 1, WHITE, ot);
            char credit[CTR_TRACK_CREDIT_MAX] = CTR_CORTEX_CREDIT;
            const ctr_content_package *p = ap_content_plan_package(r->index);
            if (p)
            {
                CustomTrackCredit_EnsureRegistry(NativeAssets_GetAssetDir());
                CustomTrackCredit_Format(credit, sizeof credit, p->lev_sha256, p->vrm_sha256,
                                         0, p->author, CustomTrackCredit_PatchSource(p->locator_name, p->locator_sha256));
            }
            else if (r->source != AP_SEED_SOURCE_BUNDLED)
                CustomTrackCredit_Format(credit, sizeof credit, NULL, NULL, r->saphi_track_id,
                                         r->author, CustomTrackCredit_PatchSource(r->locator.patch_name, r->locator.patch_sha256));
            UI_DrawTrackCredit(credit, CT_DETAIL_X + CT_DETAIL_W / 2, 108, CT_DETAIL_W, TEXT_MARQUEE);
            MM_CustomText_Draw(CT_SeedStateLong(r), CT_DETAIL_X, 120, CT_DETAIL_W, 1, ready ? ORANGE : RED, ot);
            ap_seed_instruction_for_menu(r, instruction, sizeof instruction, Config_FromHub());
            if (r->index == -2 && s_ctLegacyDownload) snprintf(instruction, sizeof instruction, "%.255s", s_ctMessage);
            ap_seed_format_bytes(ap_seed_missing_bytes(r), size, sizeof size);
            if (r->source == AP_SEED_SOURCE_BUNDLED || ready) snprintf(about, sizeof about, "%s", instruction);
            else snprintf(about, sizeof about, "%s%s%s. %s", r->lev_bytes ? size : "", r->lev_bytes ? ", " : "",
                          ap_seed_source_text(r), instruction);
            CT_DrawPaged(about, CT_DETAIL_X, 132, CT_DETAIL_W, 2, WHITE, ot);
            MM_CustomText_Draw(NativeMenu_Labels("*: Actions"), CT_DETAIL_X, 161, CT_DETAIL_W, 1, ORANGE, ot);
        }
    }

    ap_net_seed_name(seed, sizeof seed);
    if (!s_ctSeedCount && !ap_net_is_connected() && (seed[0] || AP_Solo_SessionActive()))
        snprintf(line, sizeof line, "Waiting for seed data");
    else if (!s_ctSeedCount && ap_net_is_connected())
    {
        char full[256];
        snprintf(full, sizeof full, "%s %s", AP_Solo_SessionActive() ? "Play Solo" : "Room",
                 seed[0] ? seed : "connected");
        CT_Fit(full, line, sizeof line, 456);
    }
    else if (s_ctSeedCount)
    {
        char full[256];
        snprintf(full, sizeof full, "Ready %d/%d   %s %s", CT_SeedReady(), s_ctSeedCount,
                 AP_Solo_SessionActive() ? "Play Solo" : "Room", seed[0] ? seed : "connected");
        CT_Fit(full, line, sizeof line, 456);
    }
    else snprintf(line, sizeof line, "No seed loaded");
    if (AP_SeedContentInstallBusy() || s_ctLegacyDownload) snprintf(line, sizeof line, "Installing...");
    CT_Footer(line,
                    s_ctFocus == CT_FOCUS_TABS ? NULL :
                    s_ctFocus == CT_FOCUS_LIST ? NativeMenu_Labels(installAvailable ? "[: Review download   ^: Controls"
                                                                                 : "*: Actions   ^: Page controls") :
                    s_ctFocus == CT_FOCUS_CONTROLS ? (s_ctSeedCount ? NativeMenu_Labels("*: Select   [: Tracks   ^: Tabs") : NativeMenu_Labels("*: Select   ^: Tabs")) :
                    s_ctFocus == CT_FOCUS_ACTIONS ? NativeMenu_Labels("*: Select   ^: Tracks") :
                    NativeMenu_Labels("^: Back"), ot);
}

/* ---- Import tab --------------------------------------------------------- */

static int CT_ImportInstalled(const char *pin)
{
    if (!pin[0]) return 0;
    for (size_t i = 0; i < s_contentLibrary.count; i++)
    {
        const struct CustomTrackLibraryEntry *r = &s_contentLibrary.entries[i];
        if (r->installed && !r->scanFailed && !strcmp(r->manifestSha256, pin)) return 1;
    }
    return 0;
}

static void CT_ImportFrame(int tapped, uint32_t *ot, struct GamepadBuffer *pad)
{
    if (MM_CustomImport_Active())
    {
        /* The importer owns the pad and both panels until it closes; its
           result screen closing leads to the next steps below. */
        const int fromResult = s_importStage == IMPORT_RESULT;
        if (s_importStage == IMPORT_CHOOSE)
            MM_CustomText_Draw(NativeMenu_Labels("^: Tabs"), 256, CT_STATUS_Y, 456, 1, JUSTIFY_CENTER | WHITE, ot);
        MM_CustomImport_Proc(ot, pad);
        if (!MM_CustomImport_Active())
        {
            if (fromResult)
            {
                s_ctSub = CT_SUB_IMPORT_DONE; s_ctFocus = CT_FOCUS_SUB; s_ctSubSel = 0;
                s_contentStoreWanted = 1; /* the Library shows the new tracks */
            }
            else s_ctFocus = CT_FOCUS_TABS;
        }
        return;
    }
    if (s_ctFocus == CT_FOCUS_SUB && s_ctSub == CT_SUB_IMPORT_DONE)
    {
        static const char *const rows[3] = {"View in Library", "Check This Seed", "Import more"};
        s_ctSubSel = CT_Step(s_ctSubSel, 3, tapped);
        if (tapped & (BTN_TRIANGLE | BTN_START)) { s_ctSub = CT_SUB_NONE; s_ctFocus = CT_FOCUS_TABS; OtherFX_Play(2, 1); return; }
        if (tapped & (BTN_CROSS | BTN_CIRCLE))
        {
            OtherFX_Play(1, 1);
            s_ctSub = CT_SUB_NONE;
            if (s_ctSubSel == 0)
            {
                s_ctTab = CT_TAB_LIBRARY; s_ctFilter = CT_FILTER_INSTALLED; s_ctFocus = CT_FOCUS_LIST;
                CT_LibraryResetMode();
                s_saphiQuery[0] = 0;
                s_ctListSel[CT_TAB_LIBRARY] = 0;
                /* The result already requested a refresh. The summary survives
                   until the next import. Renames invalidate the scanned pin. */
                if (!s_importFailed)
                    for (unsigned i = 0; i < s_importSummary.count; i++)
                    {
                        const struct XdeltaImportItem *item = &s_importSummary.items[i];
                        if (s_importSelected[i] && item->pin[0] && item->nameSource != XDELTA_NAME_EDITED)
                        {
                            s_ctImportFocusPin = item->pin;
                            break;
                        }
                    }
            }
            else if (s_ctSubSel == 1)
            {
                s_ctTab = CT_TAB_SEED; s_ctFocus = CT_FOCUS_LIST;
                CT_SeedRescan();
            }
            else CT_OpenImport();
            return;
        }
        for (int i = 0; i < 3; i++) CT_Row(i, rows[i], i == s_ctSubSel, WHITE, ot);
        CT_DrawPaged(s_importFailed ? "Import failed" : "Import done", CT_DETAIL_X, 70, CT_DETAIL_W, 1, ORANGE, ot);
        CT_DrawPaged(s_importMessage, CT_DETAIL_X, 86, CT_DETAIL_W, 7, WHITE, ot);
        CT_Footer(NULL, NativeMenu_Labels("*: Select   ^: Tabs"), ot);
        return;
    }
    if (s_ctFocus == CT_FOCUS_LIST || s_ctFocus == CT_FOCUS_CONTROLS) CT_OpenImport();
    /* The tab strip shows what the tab does. */
    MM_CustomText_Draw("Import tracks from an xdelta patch. Use your own disc. Open to choose a patch.", CT_LIST_X, 72, CT_LIST_W, 7, WHITE, ot);
    CT_DrawPaged(s_ctMessage[0] ? s_ctMessage :
                 "Drop a patch or use assets/tracks/import. Confirm after review.",
                 CT_DETAIL_X, 70, CT_DETAIL_W, 8, WHITE, ot);
}

/* ---- the page ----------------------------------------------------------- */

static void MM_ConfigProc_CustomTracks(struct RectMenu *menu, uint32_t *ot, struct GamepadBuffer *pad)
{
    const unsigned int now = (unsigned int)sdata->gGT->timer;
    const int exportDetails = s_ctTab == CT_TAB_LIBRARY && s_ctSub == CT_SUB_INFO;
    int tapped = pad->buttonsTapped;
    int rawPad = Platform_InputRawGamepadButtons();
    int rawTapped = rawPad & ~s_contentSearchPadPrev;
    (void)menu;
    s_contentSearchPadPrev = rawPad;
    s_ctPageClock = tapped ? 0 : s_ctPageClock + 1;

    const int hub = Config_FromHub();
    const uint64_t epoch = hub ? ap_content_plan_epoch() : 0;
    const int entering = s_ctEntering || (hub ? epoch != s_ctHubEpoch || s_ctTab != CT_TAB_SEED :
                                         now - s_ctLastFrame > 2);
    s_ctEntering = 0;
    if (entering && s_ctSub == CT_COLLECTION_REVIEW) AP_CollectionCancel();
    if (entering || tapped || s_ctTab != CT_TAB_LIBRARY) s_ctImportFocusPin = NULL;
    s_ctHubEpoch = epoch;
    CT_Poll();
    /* A confirmation must recheck the selected room. Library and Import
       presses should never hash split-package files in the background. */
    CT_BuildSeed(entering || (s_ctTab == CT_TAB_SEED && s_ctSub == CT_SUB_INSTALL &&
                              (tapped & (BTN_CROSS | BTN_CIRCLE))));
    if (s_ctRetry && (s_ctReview.epoch != ap_content_plan_epoch() || s_ctSeedLegacy)) s_ctRetry = 0;
    /* A single unresolved track always lands on its next available action. */
    if (entering && !MM_CustomImport_Active() && !s_contentSearchEditing &&
        !s_ctExporting && !exportDetails)
    {
        const int needsTracks = CT_SeedReady() < s_ctSeedCount;
        s_ctTab = hub || needsTracks ? CT_TAB_SEED : CT_TAB_LIBRARY;
        if (hub)
        {
            s_ctListSel[CT_TAB_SEED] = 0;
            s_ctControlSel[CT_TAB_SEED] = 0;
            tapped = 0; /* never confirm a previous room's preview */
        }
        s_ctFocus = CT_FOCUS_TABS;
        if (needsTracks)
        {
            const int single = CT_SeedReady() + 1 == s_ctSeedCount;
            if (single) CT_FocusIssue();
            if (single || CT_SeedInstallAvailable())
            {
                s_ctFocus = CT_FOCUS_CONTROLS;
                s_ctControlSel[CT_TAB_SEED] = 0;
            }
            else
            {
                for (int i = 0; i < s_ctSeedCount; i++)
                {
                    if (ap_seed_row_state(&s_ctSeedRows[i]) == AP_SEED_STATE_READY) continue;
                    s_ctListSel[CT_TAB_SEED] = i;
                    break;
                }
            }
        }
        s_ctSub = CT_SUB_NONE;
        if (!AP_SeedContentInstallBusy() && !s_ctLegacyDownload) s_ctMessage[0] = 0;
    }
    s_ctLastFrame = now;
    if (s_ctSaphiOutcome) { CT_SetMessage(s_saphiMessage); s_ctSaphiOutcome = 0; }

    /* Search text entry (Library page controls): physical-pad commit/cancel,
       the old query back on cancel. */
    if (s_contentSearchEditing)
    {
        if (!NativeText_Result())
        {
            if (rawTapped & CONN_PAD_CANCEL) NativeText_Resolve(2);
            else if (rawTapped & CONN_PAD_COMMIT) NativeText_Resolve(1);
        }
        if (NativeText_Result())
        {
            int cancelled = NativeText_Result() == 2;
            NativeText_End();
            s_contentSearchEditing = 0;
            if (s_ctSub == CT_COLLECTION_NAME)
            {
                if (cancelled) s_ctSub = CT_COLLECTION_LIST;
                else CT_CollectionStartEdit(-1);
            }
            else
            {
                if (cancelled) strcpy(s_saphiQuery, s_contentSearchBackup);
                s_ctListSel[CT_TAB_LIBRARY] = 0;
            }
        }
        tapped = 0;
    }

    /* A patch dropped on the window opens Import with it, unless a job runs. */
    if (s_ctExporting) tapped &= BTN_TRIANGLE | BTN_START;
    if (!hub && !s_ctExporting && !exportDetails && !s_contentSearchEditing && !CT_JobsBusy() &&
        !CT_InCollections() && s_ctSub != CT_SUB_RELIC && MM_CustomImport_TakeDrop())
    {
        s_ctTab = CT_TAB_IMPORT; s_ctFocus = CT_FOCUS_LIST; s_ctSub = CT_SUB_NONE;
        tapped = 0;
    }
    /* Select stays a shortcut to Import (seed instructions name it). */
    if (!hub && !CT_InCollections() && (tapped & BTN_SELECT) && !MM_CustomImport_Active() && s_ctSub != CT_SUB_RELIC && !s_contentSearchEditing)
    {
        CT_OpenImport();
        OtherFX_Play(1, 1);
        tapped = 0;
    }

    const int installAvailable = !CT_JobsBusy() && CT_SeedInstallAvailable();
    if (s_ctTab == CT_TAB_SEED && (s_ctFocus == CT_FOCUS_TABS || s_ctFocus == CT_FOCUS_LIST) &&
        (tapped & BTN_SQUARE) && installAvailable)
    {
        s_ctControlSel[CT_TAB_SEED] = 0;
        CT_InstallMissing();
        OtherFX_Play(1, 1);
        tapped = 0;
    }
    else if (s_ctFocus == CT_FOCUS_TABS && !MM_CustomImport_Active())
    {
        if (tapped & (BTN_LEFT | BTN_L1)) CT_GoTab((s_ctTab + CT_TAB_COUNT - 1) % CT_TAB_COUNT);
        else if (tapped & (BTN_RIGHT | BTN_R1)) CT_GoTab((s_ctTab + 1) % CT_TAB_COUNT);
        else if (tapped & (BTN_DOWN | BTN_CROSS | BTN_CIRCLE))
        {
            s_ctFocus = s_ctTab == CT_TAB_SEED && !s_ctSeedCount ? CT_FOCUS_CONTROLS : CT_FOCUS_LIST;
            OtherFX_Play(1, 1);
        }
        tapped = 0; /* Back on the tab strip is the Options menu's */
    }
    else if ((tapped & (BTN_L1 | BTN_R1)) && !MM_CustomImport_Active() &&
             (s_ctFocus == CT_FOCUS_LIST || s_ctFocus == CT_FOCUS_CONTROLS))
    {
        /* Shoulders change tabs from a list too; never needed. */
        CT_GoTab((s_ctTab + ((tapped & BTN_L1) ? CT_TAB_COUNT - 1 : 1)) % CT_TAB_COUNT);
        s_ctFocus = CT_FOCUS_TABS;
        tapped = 0;
    }

    /* Info views (required files, installed copies, seed identity) scroll
       with Up / Down and close with Back. */
    if (s_ctFocus == CT_FOCUS_SUB && s_ctSub == CT_SUB_INFO)
    {
        static char wrapped[80][128];
        const int lines = CT_Wrap(s_ctInfo, 452, wrapped, 80);
        int i;
        if ((tapped & BTN_DOWN) && s_ctInfoTop + 7 < lines) s_ctInfoTop++;
        if ((tapped & BTN_UP) && s_ctInfoTop > 0) s_ctInfoTop--;
        if (tapped & (BTN_TRIANGLE | BTN_START | BTN_CROSS | BTN_CIRCLE))
        {
            s_ctSub = CT_SUB_NONE;
            s_ctFocus = s_ctInfoReturn == CT_FOCUS_ACTIONS && (s_ctTab == CT_TAB_LIBRARY || s_ctSeedCount) ?
                        CT_FOCUS_ACTIONS : CT_FOCUS_CONTROLS;
            OtherFX_Play(2, 1);
        }
        else
        {
            DecalFont_DrawLineOT("CUSTOM TRACKS", 256, 24, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
            CT_DrawTabs(ot);
            MM_CustomText_Draw(s_ctInfoTitle, 32, 70, 452, 1, ORANGE, ot);
            for (i = 0; i < 7 && s_ctInfoTop + i < lines; i++)
                DecalFont_DrawLineOT(wrapped[s_ctInfoTop + i], 32, 84 + i * CT_LINE_H, FONT_SMALL, WHITE, ot);
            CT_Footer(lines > 7 ? "Up/Down: Scroll" : NULL, NativeMenu_Labels("^: Back"), ot);
            {
                RECT box = {20, 64, 467, 108};
                RECTMENU_DrawInnerRect(&box, 0, ot);
            }
            return;
        }
        tapped = 0;
    }

    if (!(s_ctTab == CT_TAB_IMPORT && MM_CustomImport_Active()))
        DecalFont_DrawLineOT("CUSTOM TRACKS", 256, 24, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
    CT_DrawTabs(ot);
    if (s_ctTab == CT_TAB_LIBRARY) CT_LibraryFrame(tapped, ot);
    else if (s_ctTab == CT_TAB_SEED) CT_SeedFrame(tapped, installAvailable, ot);
    else
    {
        const int importing = MM_CustomImport_Active();
        CT_ImportFrame(tapped, ot, pad);
        if (importing) return; /* the importer draws its own panels */
        if (s_ctFocus == CT_FOCUS_TABS) CT_Footer(NULL, NativeMenu_Labels("*: Open   ^: Options"), ot);
        else if (MM_CustomImport_Active()) CT_Footer(NULL, NativeMenu_Labels("^: Tabs"), ot);
    }
    if (s_ctFocus == CT_FOCUS_TABS && s_ctTab != CT_TAB_IMPORT)
        CT_Footer(NULL, NativeMenu_Labels(CT_JobsBusy() ? "Working...   *: Open" :
                                        s_ctTab == CT_TAB_SEED && installAvailable ? "*: Open [: Review download ^: Back" :
                                        "*: Open   ^: Options"), ot);
    CT_DrawPanels(ot);
}
