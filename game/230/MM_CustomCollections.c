/* Included from MM_CustomTracks.c. The Store and Solo backend own the files;
   this menu only displays a snapshot and edits a private selection. */
static char s_ctCollectionName[25];
static int s_ctGroup, s_ctGroups, s_ctDraftCount, s_ctDraftPicks, s_ctGroupRow;
static int s_ctAdding;
static char s_ctAddPin[65];
static int s_ctFiles, s_ctFile, s_ctReviewCount, s_ctReviewMissing;
static char s_ctSavedList[96];

static int CT_InCollections(void)
{
    return s_ctFocus == CT_FOCUS_SUB && s_ctSub >= CT_COLLECTION_LIST && s_ctSub <= CT_COLLECTION_NAME;
}

static void CT_CollectionsOpen(const struct CustomTrackLibraryEntry *add)
{
    s_ctGroups = AP_CollectionOpen();
    if (s_ctGroups < 0) { CT_Info("Collections", AP_CollectionError()); return; }
    s_ctAdding = add != NULL;
    snprintf(s_ctAddPin, sizeof s_ctAddPin, "%s", add ? add->manifestSha256 : "");
    s_ctGroup = s_ctGroupRow = 0;
    s_ctSavedList[0] = 0;
    s_ctSub = CT_COLLECTION_LIST;
    s_ctFocus = CT_FOCUS_SUB;
    CT_SetMessage("");
}

static void CT_CollectionStartEdit(int group)
{
    s_ctDraftCount = AP_CollectionEdit(group, s_ctCollectionName, &s_contentLibrary);
    if (s_ctDraftCount < 0)
    {
        s_ctSub = CT_COLLECTION_LIST;
        CT_SetMessage(AP_CollectionError());
        return;
    }
    s_ctDraftPicks = AP_CollectionSize(group);
    s_ctGroupRow = 0;
    s_ctSub = CT_COLLECTION_EDIT;
    if (s_ctAdding)
    {
        for (int i = 0; i < s_ctDraftCount; ++i)
        {
            const struct AP_CollectionRow *r = AP_CollectionTrack(i);
            if (!r->missing && !strcmp(r->pin, s_ctAddPin))
            {
                s_ctGroupRow = i;
                if (!r->picked) { AP_CollectionToggle(i); s_ctDraftPicks++; }
                CT_SetMessage("Track selected. Save to keep it.");
                return;
            }
        }
        CT_SetMessage("Track unavailable. Check laps or choose the main version.");
    }
}

static void CT_CollectionFiles(void)
{
    if (CT_JobsBusy()) { CT_SetMessage("Wait for the current job."); return; }
    int files = AP_CollectionFiles();
    if (files < 0) { CT_SetMessage(AP_CollectionError()); return; }
    s_ctFiles = files;
    s_ctFile = 0;
    s_ctSub = CT_COLLECTION_FILES;
}

static void CT_CollectionFrame(int tapped, uint32_t *ot)
{
    int confirm = tapped & (BTN_CROSS | BTN_CIRCLE), back = tapped & (BTN_TRIANGLE | BTN_START);
    const char *hint = "*: Open   ^: Back";
    char line[180] = "", status[100] = "Collections";
    if (tapped) { CT_SetMessage(""); s_ctSavedList[0] = 0; }
    if (s_ctSub == CT_COLLECTION_LIST)
    {
        s_ctGroup = CT_Step(s_ctGroup, s_ctGroups + (s_ctAdding ? 1 : 2), tapped);
        if (back)
        {
            s_ctSub = CT_SUB_NONE;
            s_ctFocus = s_ctAdding ? CT_FOCUS_ACTIONS : CT_FOCUS_CONTROLS;
            return;
        }
        if (confirm && !s_ctAdding && s_ctGroup == s_ctGroups + 1)
            CT_CollectionFiles();
        else if (confirm && s_ctGroup == s_ctGroups)
        {
            s_ctSub = CT_COLLECTION_NAME;
            s_ctCollectionName[0] = 0;
            NativeText_Begin(s_ctCollectionName, sizeof s_ctCollectionName, 28, CT_STATUS_Y, 456, 12, 0);
            s_contentSearchEditing = 1;
        }
        else if (s_ctGroup < s_ctGroups)
        {
            if ((confirm && s_ctAdding) || (tapped & BTN_SQUARE)) CT_CollectionStartEdit(s_ctGroup);
            else if (confirm) { s_ctSub = CT_COLLECTION_ACTIONS; s_ctGroupRow = 0; }
        }
    }
    else if (s_ctSub == CT_COLLECTION_ACTIONS)
    {
        s_ctGroupRow = CT_Step(s_ctGroupRow, 4, tapped);
        if (back) s_ctSub = CT_COLLECTION_LIST;
        else if (confirm && s_ctGroupRow == 0) CT_CollectionStartEdit(s_ctGroup);
        else if (confirm && s_ctGroupRow == 3)
        {
            if (CT_JobsBusy()) CT_SetMessage("Wait for the current job.");
            else if (AP_CollectionShareFile(s_ctGroup, s_ctSavedList, sizeof s_ctSavedList) < 0)
                CT_SetMessage(AP_CollectionError());
            else CT_SetMessage("List saved. Share this JSON file.");
        }
        else if (confirm)
        {
            if (!AP_CollectionSize(s_ctGroup)) CT_SetMessage("Select tracks first.");
            else if (CT_JobsBusy() || !AP_CollectionExport(s_ctGroup, s_ctGroupRow == 1))
                CT_SetMessage("Check the Play Solo runtime and retry.");
            else
            {
                s_ctExporting = s_ctGroupRow == 1 ? 2 : 1;
                s_ctFocus = CT_FOCUS_CONTROLS;
                s_ctControlSel[CT_TAB_LIBRARY] = 6;
                s_ctSub = CT_SUB_NONE;
                CT_SetMessage("Checking versions and saving YAML...");
                return;
            }
        }
    }
    else if (s_ctSub == CT_COLLECTION_FILES)
    {
        s_ctFile = CT_Step(s_ctFile, s_ctFiles, tapped);
        if (back) s_ctSub = CT_COLLECTION_LIST;
        else if (tapped & BTN_SQUARE) CT_CollectionFiles();
        else if (confirm && s_ctFiles)
        {
            if (CT_JobsBusy()) CT_SetMessage("Wait for the current job.");
            else
            {
                s_ctReviewCount = AP_CollectionReviewFile(s_ctFile, &s_contentLibrary);
                if (s_ctReviewCount < 1) CT_SetMessage(AP_CollectionError());
                else
                {
                    s_ctReviewMissing = s_ctGroupRow = 0;
                    for (int i = 0; i < s_ctReviewCount; ++i)
                    {
                        const struct AP_CollectionRow *r = AP_CollectionReviewTrack(i);
                        if (r->missing || r->missingRelic) ++s_ctReviewMissing;
                    }
                    s_ctSub = CT_COLLECTION_REVIEW;
                }
            }
        }
    }
    else if (s_ctSub == CT_COLLECTION_REVIEW)
    {
        s_ctGroupRow = CT_Step(s_ctGroupRow, s_ctReviewCount, tapped);
        if (back)
        {
            AP_CollectionCancel();
            s_ctSub = CT_COLLECTION_FILES;
            CT_SetMessage("Nothing imported.");
        }
        else if (tapped & BTN_SQUARE)
        {
            if (CT_JobsBusy()) CT_SetMessage("Wait for the current job.");
            else
            {
                int saved = AP_CollectionAccept();
                if (saved < 0) CT_SetMessage(AP_CollectionError());
                else
                {
                    s_ctGroup = saved;
                    s_ctGroups = saved + 1;
                    s_ctSub = CT_COLLECTION_LIST;
                    CT_SetMessage("List saved. No tracks downloaded.");
                }
            }
        }
    }
    else if (s_ctSub == CT_COLLECTION_EDIT)
    {
        s_ctGroupRow = CT_Step(s_ctGroupRow, s_ctDraftCount, tapped);
        if (back) s_ctSub = CT_COLLECTION_LIST;
        else if (tapped & BTN_SQUARE)
        {
            int saved = AP_CollectionSave();
            if (saved < 0) CT_SetMessage(AP_CollectionError());
            else
            {
                s_ctGroup = saved;
                s_ctAdding = 0;
                if (saved >= s_ctGroups) s_ctGroups = saved + 1;
                s_ctSub = CT_COLLECTION_LIST;
                CT_SetMessage("Versions saved.");
            }
        }
        else if (confirm && s_ctDraftCount)
        {
            const int picked = AP_CollectionToggle(s_ctGroupRow);
            if (picked >= 0) s_ctDraftPicks += picked ? 1 : -1;
        }
    }
    if (s_ctSub == CT_COLLECTION_NAME)
    {
        CT_Row(0, "Collection name", 0, ORANGE, ot);
        CT_Footer(NULL, NativeMenu_Labels("*: Accept   ^: Cancel"), ot);
        return;
    }
    if (s_ctSub == CT_COLLECTION_LIST)
    {
        int first = CT_First(s_ctGroup);
        int total = s_ctGroups + (s_ctAdding ? 1 : 2);
        for (int i = first; i < total && i < first + CT_ROWS; i++)
            CT_Row(i - first, i > s_ctGroups ? "Import collection" :
                   i == s_ctGroups ? "New collection" : AP_CollectionName(i), i == s_ctGroup, WHITE, ot);
        CT_ScrollBar(total, first, ot);
        if (s_ctGroup > s_ctGroups)
            snprintf(line, sizeof line, "Review a JSON list in solo/collections. No settings or track files.");
        else if (s_ctGroup == s_ctGroups)
            snprintf(line, sizeof line, "Name a local list of installed tracks.");
        else
        {
            snprintf(line, sizeof line, "%d selected. %s", AP_CollectionSize(s_ctGroup),
                     s_ctAdding ? "Open to add this track." : "Open to export or edit.");
            hint = "*: Open   [: Edit   ^: Back";
        }
    }
    else if (s_ctSub == CT_COLLECTION_ACTIONS)
    {
        static const char *const labels[] = {"Edit tracks", "Save for Play Solo", "Export YAML", "Export collection"};
        static const char *const help[] = {"Pick tracks. Save to keep changes.",
            "Save a player YAML in Play Solo. No room changes.", "Save settings for sharing. No track files.",
            "Save exact versions in solo/collections as JSON. No settings or assets."};
        for (int i = 0; i < 4; i++) CT_Row(i, labels[i], s_ctGroupRow == i, WHITE, ot);
        ap_seed_plain_text(s_ctSavedList[0] ? s_ctSavedList : AP_CollectionName(s_ctGroup), status, sizeof status);
        snprintf(line, sizeof line, "%d selected. %s", AP_CollectionSize(s_ctGroup), help[s_ctGroupRow]);
        hint = "*: Select   ^: Back";
    }
    else if (s_ctSub == CT_COLLECTION_FILES)
    {
        int first = CT_First(s_ctFile);
        for (int i = first; i < s_ctFiles && i < first + CT_ROWS; ++i)
            CT_Row(i - first, AP_CollectionFileName(i), i == s_ctFile, WHITE, ot);
        CT_ScrollBar(s_ctFiles, first, ot);
        if (!s_ctFiles) CT_Row(0, "No JSON files", 0, WHITE, ot);
        snprintf(line, sizeof line, "Copy a collection JSON to solo/collections and refresh. Review before saving.");
        snprintf(status, sizeof status, "solo/collections   %d/%d", s_ctFiles ? s_ctFile + 1 : 0, s_ctFiles);
        hint = s_ctFiles ? "*: Review   [: Refresh   ^: Back" : "[: Refresh   ^: Back";
    }
    else if (s_ctSub == CT_COLLECTION_REVIEW)
    {
        int first = CT_First(s_ctGroupRow);
        for (int i = first; i < s_ctReviewCount && i < first + CT_ROWS; ++i)
        {
            const struct AP_CollectionRow *r = AP_CollectionReviewTrack(i);
            CT_RowState(i - first, r->title, r->missing ? "Missing" : r->missingRelic ? "No Relic" : "Installed",
                        i == s_ctGroupRow, r->missing || r->missingRelic ? RED : WHITE, ot);
        }
        CT_ScrollBar(s_ctReviewCount, first, ot);
        const struct AP_CollectionRow *r = AP_CollectionReviewTrack(s_ctGroupRow);
        const char *pins = AP_CollectionReviewFiles(s_ctGroupRow);
        char name[25];
        ap_seed_plain_text(AP_CollectionReviewName(), name, sizeof name);
        snprintf(status, sizeof status, "%s  %d/%d", name, s_ctGroupRow + 1, s_ctReviewCount);
        if (!s_ctMessage[0])
        {
            CT_DrawPaged(r->title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
            snprintf(line, sizeof line, "v%.64s   Main %.8s%s%.8s",
                     r->revision, pins, strlen(pins) == 259 ? "   Relic " : "", strlen(pins) == 259 ? pins + 130 : "");
            CT_DrawPaged(line, CT_DETAIL_X, 94, CT_DETAIL_W, 4, WHITE, ot);
            snprintf(line, sizeof line, "%d missing", s_ctReviewMissing);
            CT_DrawPaged(line, CT_DETAIL_X, 142, CT_DETAIL_W, 1, s_ctReviewMissing ? RED : WHITE, ot);
            CT_DrawPaged("No downloads", CT_DETAIL_X, 154, CT_DETAIL_W, 1, WHITE, ot);
            line[0] = 0;
        }
        hint = "[: Import list   ^: Cancel";
    }
    else
    {
        int first = CT_First(s_ctGroupRow);
        for (int i = first; i < s_ctDraftCount && i < first + CT_ROWS; ++i)
        {
            const struct AP_CollectionRow *r = AP_CollectionTrack(i);
            CT_RowState(i - first, r->title, r->picked ? "Yes" : "No", i == s_ctGroupRow, r->picked ? ORANGE : WHITE, ot);
        }
        CT_ScrollBar(s_ctDraftCount, first, ot);
        if (s_ctDraftCount)
        {
            const struct AP_CollectionRow *r = AP_CollectionTrack(s_ctGroupRow);
            char title[160];
            ap_seed_plain_text(r->title, title, sizeof title);
            if (!s_ctMessage[0])
            {
                CT_DrawPaged(title, CT_DETAIL_X, 70, CT_DETAIL_W, 2, ORANGE, ot);
                snprintf(line, sizeof line, "v%.64s", r->revision);
                CT_DrawPaged(line, CT_DETAIL_X, 98, CT_DETAIL_W, 2, WHITE, ot);
                CT_DrawPaged(r->missing ? "Missing copy" : r->missingRelic ? "Relic files missing" : "Installed",
                             CT_DETAIL_X, 126, CT_DETAIL_W, 2, r->missing || r->missingRelic ? RED : WHITE, ot);
                line[0] = 0;
            }
        }
        else snprintf(line, sizeof line, "Install tracks and check their laps first.");
        snprintf(status, sizeof status, "%d selected   %d/%d", s_ctDraftPicks, s_ctDraftCount ? s_ctGroupRow + 1 : 0, s_ctDraftCount);
        hint = "*: Toggle   [: Save   ^: Cancel";
    }
    if (s_ctMessage[0] || line[0])
        CT_DrawPaged(s_ctMessage[0] ? s_ctMessage : line, CT_DETAIL_X, 70, CT_DETAIL_W, 8, WHITE, ot);
    CT_Footer(status, NativeMenu_Labels(hint), ot);
}
