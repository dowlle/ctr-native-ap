#include <platform/native_menu.h>
/* Custom pages at the normal track selector. Arcade and Time Trial in every
   client with packages (MM_CUSTOM_TIME_TRIAL).
   Included by MM_TrackSelect.c inside CTR_CUSTOM_PACKAGES. Custom pages use owned library metadata, never indices
   into retail track/ghost tables.

   One custom track at a time: Cross prepares the chosen installed package,
   the second Cross hands it to the offline loader (native_custom_offline.h)
   and starts a one-player Arcade single race or a Time Trial under the track's
   own identity, CTR_CUSTOM_LEVEL_ID (native_custom_identity.h). The engine
   reads the package's LEV and VRM through one arcade BIGFILE subfile group;
   which group that is, is a loading detail below and never the track's
   identity. Leaving the race ends the custom runtime; Retry keeps it.

   Every listed revision shows, Ready or not. One that cannot race in this mode
   is drawn dimmed and says why (CustomTrackLibrary_Admission). In a room a
   race runs under AP_ArcadeHoldsRoom: its checks and items stay out of the
   room, and it never touches the room's pins. A Time Trial reads
   and writes its best times and ghost in custom-records/
   (native_custom_records.h), never the memory card. */
#include <platform/native_custom_track_library.h>
#include <platform/native_custom_track_visibility.h>
#include <platform/native_custom_offline.h>
#include <platform/native_assets.h>
#include <platform/native_custom_revision.h>
#include <platform/native_track_credit.h>
#include <platform/native_input.h> // Platform_InputRawGamepadButtons

#include <platform/native_custom_identity.h>
#include <platform/native_custom_records.h>

/* The BIGFILE subfile group the package's bytes are served through (arcade
   group 6). A loading mechanism only: difficulty, music, sound, banner, high
   scores, AI recordings, logs and box keys all use the custom identity, see
   the audit in native_custom_identity.h and tools/test-custom-identity.c. */
#define MM_CUSTOM_ARCADE_HOST_LEVEL 6

/* Every client with packages has the Time Trial pages: the player client got
   them on the ruling of 2026-11-02 (the plan's "Single Race and Time Trial
   both"). Best times and the ghost live in custom-records/ there as in the
   authoring builds. 0 would close the Time Trial pages again. */
#define MM_CUSTOM_TIME_TRIAL 1

static struct CustomTrackLibrary s_arcadeLibrary;
static size_t s_arcadePage;
static size_t s_arcadeRows[CTR_LIBRARY_MAX / CTR_LIBRARY_PAGE_ROWS + 1];
/* The scan the page's rows were built from. A menu entry reuses them, so only
   a scan that really ran costs a rebuild. */
static unsigned int s_arcadeGeneration = ~0u;
static int s_arcadeSearching, s_arcadeSearchPadPrev;
static char s_arcadeQuery[CTR_LIBRARY_QUERY_MAX + 1], s_arcadeQueryBackup[CTR_LIBRARY_QUERY_MAX + 1];
static int s_arcadePrepareBusy;
static int s_arcadeConfirm;
static int s_arcadePrepareMode;
static struct CustomTrackLibraryEntry s_arcadeRelicSelection;
static int s_arcadeMotion, s_arcadeMotionDirection;
static struct CustomOfflineRequest *s_arcadeRequest;
static char s_arcadeMessage[512];
static int s_customTimeTrialPending;
/* Best race time of the highlighted track (Time Trial), cached per row. */
static char s_recordsPin[65];
static char s_recordsLine[32];

/* CTR_OFFLINE_MODE_ARCADE or _TIME_TRIAL, 0 where custom pages do not show. */
static int MM_CustomTrackSelect_Mode(void)
{
    u32 mode1 = sdata->gGT->gameMode1;
    if ((mode1 & (BATTLE_MODE | ADVENTURE_MODE | ADVENTURE_CUP)) || (sdata->gGT->gameMode2 & CUP_ANY_KIND)) return 0;
    if ((mode1 & (ARCADE_MODE | TIME_TRIAL)) == ARCADE_MODE) return CTR_OFFLINE_MODE_ARCADE;
    if (MM_CUSTOM_TIME_TRIAL && (mode1 & (ARCADE_MODE | TIME_TRIAL)) == TIME_TRIAL) return CTR_OFFLINE_MODE_TIME_TRIAL;
    return 0;
}

static int MM_CustomTrackSelect_Enabled(void)
{
    return MM_CustomTrackSelect_Mode() != 0;
}

static const struct CustomTrackLibraryEntry *MM_CustomTrackSelect_RelicRevision(const struct CustomTrackLibraryEntry *entry)
{
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
    if (!entry || MM_CustomTrackSelect_Mode() != CTR_OFFLINE_MODE_ARCADE) return NULL;
    const struct CustomTrackLibraryEntry *best = NULL;
    if (CustomTrackLibrary_Admission(entry, 1) == CTR_ADMISSION_READY &&
        ap_content_track_fill_available(entry->local.levSha256, entry->local.vrmSha256, entry->local.laps))
        best = entry;
    if (!entry->local.uuid[0]) return best;
    for (size_t i = 0; i < s_contentLibrary.count; ++i)
    {
        const struct CustomTrackLibraryEntry *revision = &s_contentLibrary.entries[i];
        if (strcmp(revision->local.uuid, entry->local.uuid) ||
            CustomTrack_IsHiddenLev(revision->local.levSha256) ||
            CustomTrackLibrary_Admission(revision, 1) != CTR_ADMISSION_READY ||
            !ap_content_track_fill_available(revision->local.levSha256, revision->local.vrmSha256, revision->local.laps))
            continue;
        if (!best || CustomRevision_Compare(revision->version, best->version) > 0)
            best = revision;
    }
    return best;
#else
    (void)entry;
    return NULL;
#endif
}

/* Whether a listed revision is Ready for this page's mode, and if not, a
   sentence for the detail panel (three 13-character lines at most). */
static int MM_CustomTrackSelect_Eligible(const struct CustomTrackLibraryEntry *entry, char *why, size_t whySize)
{
    int timeTrial = MM_CustomTrackSelect_Mode() == CTR_OFFLINE_MODE_TIME_TRIAL;
    enum CustomTrackAdmission admission = CustomTrackLibrary_Admission(entry, timeTrial);
    if (why && whySize) why[0] = 0;
    if (!entry) return 0;
    if (admission == CTR_ADMISSION_READY) return 1;
    if (why && whySize)
    {
        if (admission == CTR_ADMISSION_DISCOVERED)
            snprintf(why, whySize, "%s", entry->disabledReason[0] ? entry->disabledReason : "Not installed");
        else if (MM_CustomTrackSelect_RelicRevision(entry))
            snprintf(why, whySize, "%s. Use Relic Race.", entry->local.arcadeReason);
        else if (!timeTrial && entry->local.timeTrial && MM_CUSTOM_TIME_TRIAL)
            snprintf(why, whySize, "%s. Use Time Trial.", entry->local.arcadeReason);
        else
            snprintf(why, whySize, "%s", timeTrial ? entry->local.timeTrialReason : entry->local.arcadeReason);
    }
    return 0;
}

/* "Best 1:23.45" for the highlighted track in Time Trial, read from
   custom-records/ once per highlighted revision. */
static const char *MM_CustomTrackSelect_BestTime(const struct CustomTrackLibraryEntry *entry)
{
    struct CustomRecordKey key;
    struct CustomRecordTimes times;
    if (!entry || MM_CustomTrackSelect_Mode() != CTR_OFFLINE_MODE_TIME_TRIAL) return "";
    if (strcmp(s_recordsPin, entry->manifestSha256))
    {
        memcpy(s_recordsPin, entry->manifestSha256, sizeof s_recordsPin);
        s_recordsLine[0] = 0;
        if (CustomRecords_MakeKey(&key, entry->local.uuid, entry->local.levSha256, entry->local.vrmSha256,
                                  entry->local.laps) &&
            CustomRecords_LoadTimes(CTR_RECORDS_DIR, &key, &times) && times.entry[1].time < 0x8c640)
            snprintf(s_recordsLine, sizeof s_recordsLine, "Best %s", RECTMENU_DrawTime(times.entry[1].time));
    }
    return s_recordsLine;
}

/* MM_TrackSelect.c, leaving the menu with a Time Trial chosen: a custom
   track loads its saved ghost from custom-records/ into the retail playing
   buffer and goes straight to the load, skipping the memory card's ghost
   selection. Returns 0 for retail tracks. */
static int MM_CustomTrackSelect_TimeTrialStart(void)
{
    if (!s_customTimeTrialPending) return 0;
    s_customTimeTrialPending = 0;
    if (CustomOffline_RuntimeMode() != CTR_OFFLINE_MODE_TIME_TRIAL) return 0;
    sdata->ptrGhostTapePlaying = MEMPACK_AllocHighMem(0x3e00);
    memset(sdata->ptrGhostTapePlaying, 0, 0x28);
    sdata->boolReplayHumanGhost = MainRaceTrack_CustomLoadGhost(sdata->ptrGhostTapePlaying);
    /* The ghost's character is P2 (the Time Trial pack loads its model). */
    data.characterIDs[1] = sdata->ptrGhostTapePlaying->characterID;
    sdata->ptrDesiredMenu = &data.menuQueueLoadTrack;
    sdata->errorMessagePosIndex = 0;
    return 1;
}

static void MM_CustomTrackSelect_Init(void)
{
    if (!MM_CustomTrackSelect_Enabled()) return;
    /* Vanilla always opens first; row positions on custom pages survive Back. */
    s_arcadePage = 0;
    s_arcadeMotion = 0;
    s_arcadeConfirm = 0;
    s_arcadeMessage[0] = 0;
    s_recordsPin[0] = 0;
    s_customTimeTrialPending = 0;
    s_arcadeSearching = 0;
    s_arcadeQuery[0] = 0;
    CustomTrackLibrary_Filter(&s_arcadeLibrary, s_arcadeQuery, 0, 0);
    CustomOffline_Free(&s_arcadeRequest);
    /* The first entry loads and scans; later ones keep the cached rows. An
       install or the page's own L2 asks for a new scan. */
    MM_CustomLibrary_Tick(0);
}

/* After new rows or a new filter: the remembered revision's page and row, by
   pin. A revision that left the list leaves the page as it was. */
static void MM_CustomTrackSelect_FollowPin(void)
{
    const struct CustomTrackLibraryEntry *held = CustomTrackLibrary_Selected(&s_arcadeLibrary);
    size_t at = s_arcadeLibrary.selected;
    if (!held || strcmp(held->manifestSha256, s_arcadeLibrary.rememberedPin)) return;
    s_arcadeRows[at / CTR_LIBRARY_PAGE_ROWS] = at % CTR_LIBRARY_PAGE_ROWS;
    if (s_arcadePage) s_arcadePage = at / CTR_LIBRARY_PAGE_ROWS + 1;
}

/* The search box: the same keyboard entry and pad exits as the Track Manager. */
static void MM_CustomTrackSelect_SearchTick(void)
{
    int rawPad = Platform_InputRawGamepadButtons();
    int rawTapped = rawPad & ~s_arcadeSearchPadPrev;
    s_arcadeSearchPadPrev = rawPad;
    if (!s_arcadeSearching) return;
    if (!NativeText_Result())
    {
        if (rawTapped & (RAW_BTN_TRIANGLE | RAW_BTN_START)) NativeText_Resolve(2);
        else if (rawTapped & (RAW_BTN_CROSS | RAW_BTN_CIRCLE)) NativeText_Resolve(1);
    }
    if (NativeText_Result())
    {
        if (NativeText_Result() == 2) strcpy(s_arcadeQuery, s_arcadeQueryBackup);
        NativeText_End();
        s_arcadeSearching = 0;
    }
    if (strcmp(s_arcadeQuery, s_arcadeLibrary.query))
    {
        CustomTrackLibrary_Filter(&s_arcadeLibrary, s_arcadeQuery, 0, 0);
        MM_CustomTrackSelect_FollowPin();
    }
}

static void MM_CustomTrackSelect_Text(const char *text, int x, int y, size_t width,
                                     size_t lines, int color, uint32_t *ot)
{
    MM_CustomText_Draw(text, x, y, (int)width, lines, color, ot);
}

/* Called after the retail transition state advances, before retail indexing.
   Returning 1 owns this frame; Vanilla returns to the unchanged retail proc. */
static void MM_CustomTrackSelect_MarqueePin(const char *pin)
{
    static char previous[65];
    if (!pin) pin = "";
    if (!strcmp(previous, pin)) return;
    snprintf(previous, sizeof previous, "%s", pin);
    DecalFont_ResetLineBox(TEXT_SLOT_ARCADE);
    DecalFont_ResetLineBox(TEXT_SLOT_ARCADE_DETAIL);
}

static int MM_CustomTrackSelect_Tick(struct RectMenu *menu)
{
    struct GameTracker *gGT = sdata->gGT;
    uint32_t *ot = gGT->backBuffer->otMem.uiOT;
    size_t pages, rows, row, first;
    const struct CustomTrackLibraryEntry *entry = NULL;
    int tapped = sdata->buttonTapPerPlayer[0];
    char line[256], label[16];
    if (!MM_CustomTrackSelect_Enabled()) return 0;

    if (!s_arcadePrepareBusy) MM_CustomLibrary_Tick(0);
    if (s_arcadeGeneration != s_contentStoreGeneration && !MM_CustomLibrary_Busy())
    {
        /* Copy entries, not the manager's query/Current Seed filter. One row
           per track: the newest revision that can run in this mode, else the
           newest revision. A revision with no track id keeps its own row, so
           one that failed its checks still shows with its reason. */
        struct CustomTrackLibraryEntry *eligible = calloc(s_contentLibrary.count ? s_contentLibrary.count : 1, sizeof *eligible);
        size_t count = 0;
        if (eligible)
        {
            for (size_t i=0;i<s_contentLibrary.count;i++)
            {
                const struct CustomTrackLibraryEntry *item=&s_contentLibrary.entries[i];
                if (CustomTrack_IsHiddenLev(item->local.levSha256)) continue;
                size_t at=0;
                for (;at<count;at++)
                    if (item->local.uuid[0] && !strcmp(item->local.uuid,eligible[at].local.uuid)) break;
                if (at==count) eligible[count++]=*item;
                else
                {
                    int itemOk = MM_CustomTrackSelect_Eligible(item, NULL, 0);
                    int heldOk = MM_CustomTrackSelect_Eligible(&eligible[at], NULL, 0);
                    if (itemOk != heldOk ? itemOk : CustomRevision_Compare(item->version,eligible[at].version)>0)
                        eligible[at]=*item;
                }
            }
            CustomTrackLibrary_Replace(&s_arcadeLibrary, eligible, count);
            MM_CustomTrackSelect_FollowPin();
            free(eligible);
        }
        s_arcadeGeneration = s_contentStoreGeneration;
    }
    /* The frame that ends the entry belongs to it too: its Cross or Triangle
       must not also pick a track or leave the page. */
    if (s_arcadeSearching) tapped = 0;
    MM_CustomTrackSelect_SearchTick();
    pages = CustomTrackLibrary_PageCount(&s_arcadeLibrary) + 1;
    if (s_arcadePage >= pages) s_arcadePage = pages - 1;
    if (D230.trackSel_transitionState != IN_MENU || D230.trackSel_boolOpenLapBox ||
        D230.trackSel_changeTrack_frameCount || s_arcadeMotion) tapped = 0;

    if (s_arcadePrepareBusy)
    {
        int result = CustomOffline_PollPrepare(&s_arcadeRequest, s_arcadeMessage, sizeof s_arcadeMessage);
        if (result != 0)
        {
            s_arcadePrepareBusy = 0;
            s_arcadeConfirm = result == 1;
            if (result == 1 && !CustomOffline_CheckStructure(s_arcadeRequest, s_arcadePrepareMode,
                                                             s_arcadeMessage, sizeof s_arcadeMessage))
            {
                s_arcadeConfirm = 0;
                CustomOffline_Free(&s_arcadeRequest);
            }
        }
        tapped = 0;
    }
    if (!s_arcadePrepareBusy && !s_arcadeConfirm && (tapped & (BTN_LEFT | BTN_RIGHT)))
    {
        DecalFont_ResetLineBox(TEXT_SLOT_ARCADE);
        DecalFont_ResetLineBox(TEXT_SLOT_ARCADE_DETAIL);
        s_arcadePage = (s_arcadePage + ((tapped & BTN_LEFT) ? pages - 1 : 1)) % pages;
        s_arcadeMessage[0] = 0;
        MM_TrackSelect_Video_State(1);
        OtherFX_Play(0, 1);
        RECTMENU_ClearInput();
        tapped = 0;
    }
    if (!s_arcadePage)
    {
        if (D230.trackSel_transitionState == IN_MENU && !D230.trackSel_boolOpenLapBox)
        {
            DecalFont_DrawLineOT("<  Vanilla  >", 394, 178, FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
            snprintf(line, sizeof line, "Page 1/%u", (unsigned)pages);
            DecalFont_DrawLineOT(line, 394, 190, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
        }
        /* Drain an in-flight store scan before leaving this menu. */
        if (MM_CustomLibrary_Busy()) RECTMENU_ClearInput();
        return 0;
    }

    rows = CustomTrackLibrary_PageRowCount(&s_arcadeLibrary, s_arcadePage - 1);
    row = s_arcadeRows[s_arcadePage - 1];
    if (row >= rows) row = 0;
    first = (s_arcadePage - 1) * CTR_LIBRARY_PAGE_ROWS;
    if (s_arcadeConfirm)
    {
        if (tapped & (BTN_TRIANGLE | BTN_START))
        {
            s_arcadeConfirm = 0;
            CustomOffline_Free(&s_arcadeRequest);
            OtherFX_Play(2, 1);
        }
        else if (tapped & (BTN_CROSS_one | BTN_CIRCLE))
        {
            const int host = MM_CUSTOM_ARCADE_HOST_LEVEL;
            const int mode = s_arcadePrepareMode;
            int ready = 1;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
            if (mode == CTR_OFFLINE_MODE_RELIC)
                ready = AP_TrackFillStageOffline(s_arcadeRequest);
#endif
            if (AP_CustomOfflineLaunchAllowed() && gGT->numPlyrNextGame == 1 &&
                ready && CustomOffline_BeginRuntime(&s_arcadeRequest, host, 0, mode))
            {
                /* Preserve the players, difficulty and characters chosen in
                   Arcade. Only the selected content and authored laps change. */
                gGT->currLEV = host;
                gGT->numLaps = CustomOffline_RuntimeLaps();
                D230.trackSel_StartRaceAfterFadeOut = 1;
                D230.trackSel_transitionState = EXITING_MENU;
                s_customTimeTrialPending = mode == CTR_OFFLINE_MODE_TIME_TRIAL;
                fprintf(stderr, "[CustomSelector] custom track %d (bytes via group %d) mode=%s players=%d difficulty=%d laps=%d\n",
                    CTR_CUSTOM_LEVEL_ID, host, mode == CTR_OFFLINE_MODE_RELIC ? "relic race" :
                    mode == CTR_OFFLINE_MODE_TIME_TRIAL ? "time trial" : "arcade",
                    gGT->numPlyrNextGame, gGT->arcadeDifficulty, gGT->numLaps);
                OtherFX_Play(1, 1);
            }
            else
            {
                snprintf(s_arcadeMessage, sizeof s_arcadeMessage, "Could not start this track.");
                CustomOffline_Free(&s_arcadeRequest);
            }
            s_arcadeConfirm = 0;
        }
    }
    else if (!s_arcadePrepareBusy)
    {
        if (rows && (tapped & (BTN_UP | BTN_DOWN)))
        {
            if (rows > 1)
            {
                DecalFont_ResetLineBox(TEXT_SLOT_ARCADE);
                DecalFont_ResetLineBox(TEXT_SLOT_ARCADE_DETAIL);
            }
            row = (row + ((tapped & BTN_UP) ? rows - 1 : 1)) % rows;
            s_arcadeMotion = rows > 1 ? 3 : 0;
            s_arcadeMotionDirection = (tapped & BTN_UP) ? -1 : 1;
            s_arcadeMessage[0] = 0;
            OtherFX_Play(0, 1);
        }
        if (tapped & BTN_R2)
        {
            strcpy(s_arcadeQueryBackup, s_arcadeQuery);
            NativeText_Begin(s_arcadeQuery, sizeof s_arcadeQuery, 28, 180, 456, 12, 0);
            s_arcadeSearching = 1;
            tapped = 0;
        }
        if ((tapped & BTN_L2) && !MM_CustomLibrary_Busy())
        {
            MM_CustomLibrary_Tick(1);
            s_arcadeMessage[0] = 0;
        }
        if (!MM_CustomLibrary_Busy() && (tapped & (BTN_TRIANGLE | BTN_START)))
        {
            D230.trackSel_StartRaceAfterFadeOut = 0;
            D230.trackSel_transitionState = EXITING_MENU;
            OtherFX_Play(2, 1);
        }
        entry = rows ? CustomTrackLibrary_Row(&s_arcadeLibrary, first + row) : NULL;
        const struct CustomTrackLibraryEntry *relic = (tapped & BTN_SQUARE) ? MM_CustomTrackSelect_RelicRevision(entry) : NULL;
        if (entry && !MM_CustomLibrary_Busy() && (relic || (tapped & (BTN_CROSS_one | BTN_CIRCLE))))
        {
            char why[260];
            if (!relic && !MM_CustomTrackSelect_Eligible(entry, why, sizeof why))
                snprintf(s_arcadeMessage, sizeof s_arcadeMessage, "%s", why);
            else if (!AP_CustomOfflineLaunchAllowed())
                snprintf(s_arcadeMessage, sizeof s_arcadeMessage, "A room race is still loaded. Try again from the hub.");
            else if (gGT->numPlyrNextGame != 1)
                snprintf(s_arcadeMessage, sizeof s_arcadeMessage, "Custom tracks are one player only. Choose one player.");
            else
            {
                s_arcadePrepareMode = relic ? CTR_OFFLINE_MODE_RELIC : MM_CustomTrackSelect_Mode();
                const struct CustomTrackLibraryEntry *chosen = relic ? relic : entry;
                if (relic)
                    s_arcadeRelicSelection = *relic;
                s_arcadePrepareBusy = CustomOffline_StartPrepare(NativeAssets_GetAssetDir(), chosen->manifestSha256);
                snprintf(s_arcadeMessage, sizeof s_arcadeMessage, "%s", s_arcadePrepareBusy ?
                    "Checking selected track..." : "Could not prepare this revision.");
            }
        }
    }
    s_arcadeRows[s_arcadePage - 1] = row;
    entry = rows ? CustomTrackLibrary_Row(&s_arcadeLibrary, first + row) : NULL;
    MM_CustomTrackSelect_MarqueePin(entry ? entry->manifestSha256 : NULL);
    if (entry) memcpy(s_arcadeLibrary.rememberedPin, entry->manifestSha256, sizeof s_arcadeLibrary.rememberedPin);
    RECTMENU_ClearInput();

    /* Match the retail selector: curved big-font rows, translucent boxes,
       three-frame scrolling and the same entrance/exit transition offsets. */
    int dx = D230.transitionMeta_trackSel[1].currX;
    int dy = D230.transitionMeta_trackSel[1].currY;
    CustomTrackLibrary_PageLabel(&s_arcadeLibrary, s_arcadePage - 1, label, sizeof label);
    snprintf(line, sizeof line, "< Custom %s >", label);
    MM_CustomText_Draw(line, 394 + dx, 10 + dy, 192, 1, JUSTIFY_CENTER | ORANGE, ot);
    snprintf(line, sizeof line, "Page %u/%u", (unsigned)s_arcadePage + 1, (unsigned)pages);
    MM_CustomText_Draw(line, 394 + dx, 24 + dy, 192, 1, JUSTIFY_CENTER | WHITE, ot);
    for (size_t i = 0; i < rows; i++)
    {
        const struct CustomTrackLibraryEntry *item = CustomTrackLibrary_Row(&s_arcadeLibrary, first + i);
        int offset = (int)i - (int)row;
        if (offset > (int)rows / 2) offset -= (int)rows;
        if (offset < -(int)rows / 2) offset += (int)rows;
        if (offset == 4) offset = -4;
        int angle = offset * 0x73 + s_arcadeMotionDirection * s_arcadeMotion * 0x73 / 3;
        RECT box = {
            D230.transitionMeta_trackSel[0].currX + (MATH_Cos(angle) * 25 >> 9) - 180,
            D230.transitionMeta_trackSel[0].currY + (MATH_Sin(angle) * 200 >> 12) + 96,
            256, 25
        };
        /* Keep the retail curve, but do not draw a row through the footer. */
        if (box.y + box.h > 176) continue;
        DecalFont_DrawLineBox(item->title, box.x + 8, box.y + 5, 240, FONT_BIG,
            MM_CustomTrackSelect_Eligible(item, NULL, 0) ? ORANGE : ORANGE_DARKENED,
            i == row && !s_arcadeMotion ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_ARCADE, ot);
        if (i == row && !s_arcadeMotion)
        {
            RECT highlight = {box.x + 6, box.y + 4, box.w - 12, box.h - 8};
            CTR_Box_DrawClearBox(&highlight, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
        }
        RECTMENU_DrawInnerRect(&box, 0, ot);
    }
    if (s_arcadeMotion) s_arcadeMotion--;
    DecalFont_DrawLineOT("SELECT", 394 + dx, 43 + dy, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
    DecalFont_DrawLineOT("LEVEL", 394 + dx, 61 + dy, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
    if (s_arcadeConfirm && s_arcadePrepareMode == CTR_OFFLINE_MODE_RELIC)
        entry = &s_arcadeRelicSelection;
    if (entry)
    {
        /* 174 pixels hold 13 small glyphs: title, version, author, measured
           facts, then three lines for the state or the start prompt. */
        const char *note = AP_CustomOfflineRoomNote();
        snprintf(line, sizeof line, "v%.20s", entry->version);
        DecalFont_DrawLineBox(entry->title, 309 + dx, 85 + dy, 174, FONT_SMALL,
            ORANGE, TEXT_MARQUEE, TEXT_SLOT_ARCADE_DETAIL, ot);
        MM_CustomTrackSelect_Text(line, 309 + dx, 98 + dy, 174, 1, WHITE, ot);
        char credit[CTR_TRACK_CREDIT_MAX];
        CustomTrackCredit_EnsureRegistry(NativeAssets_GetAssetDir());
        if (entry->installed)
            CustomPackage_TrackCredit(&entry->local, entry->author, credit, sizeof credit);
        else
            CustomTrackCredit_Format(credit, sizeof credit, NULL, NULL, 0, entry->author, "Project Saphi");
        UI_DrawTrackCredit(credit, 396 + dx, 110 + dy, 174, TEXT_MARQUEE);
        if (entry->installed && entry->local.laps)
        {
            snprintf(line, sizeof line, "%u laps%s", entry->local.laps, entry->local.timeTrial ? " TT" : "");
            MM_CustomTrackSelect_Text(line, 309 + dx, 122 + dy, 174, 1, WHITE, ot);
        }
        if (s_arcadeConfirm)
        {
            if (note[0]) MM_CustomTrackSelect_Text(note, 309 + dx, 134 + dy, 174, 2, WHITE, ot);
            MM_CustomTrackSelect_Text("Start race", 309 + dx, 158 + dy, 174, 1, ORANGE, ot);
        }
        else
        {
            char why[260];
            const char *best = MM_CustomTrackSelect_BestTime(entry);
            int ok = MM_CustomTrackSelect_Eligible(entry, why, sizeof why);
            MM_CustomTrackSelect_Text(s_arcadeMessage[0] ? s_arcadeMessage : !ok ? why : best[0] ? best : "Ready",
                309 + dx, 134 + dy, 174, 3, WHITE, ot);
        }
    }
    else MM_CustomTrackSelect_Text(MM_CustomLibrary_Busy() ? "Loading tracks..." : s_arcadeQuery[0] ? "No search matches" :
        "No tracks. Add them in Options.", 309 + dx, 88 + dy, 174, 5, WHITE, ot);
    RECT details = {301 + dx, 82 + dy, 188, 87};
    RECTMENU_DrawInnerRect(&details, 0, ot);
    if (D230.trackSel_transitionState == IN_MENU)
    {
        MM_CustomText_Draw(s_arcadeConfirm ? NativeMenu_Labels(s_arcadePrepareMode == CTR_OFFLINE_MODE_RELIC ?
            "*: Start Relic Race  ^: Track list" : "*: Start  ^: Track list") :
            "Left/Right: Pages  Up/Down: Tracks", 256, 181, 464, 1, JUSTIFY_CENTER | WHITE, ot);
        if (!s_arcadeConfirm)
        {
            MM_CustomText_Draw(NativeMenu_Labels(MM_CustomTrackSelect_RelicRevision(entry) ?
                "*: Race  [: Relic Race  ^: Back" : "*: Select  ^: Characters"),
                256, 194, 464, 1, JUSTIFY_CENTER | WHITE, ot);
            snprintf(line, sizeof line, "R2 Search: %s%s  L2 Rescan", s_arcadeQuery, s_arcadeSearching ? "_" : "");
            MM_CustomText_Draw(line, 256, 206, 464, 1, JUSTIFY_CENTER | WHITE, ot);
        }
    }
    return 1;
}
