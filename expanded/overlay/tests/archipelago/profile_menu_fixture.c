// Run the actual AP menu controller. The socket, text entry, drawing and
// the final queue are doubles. APCard and file IO use real scratch storage.
#define CTR_CONTENT_MENU_C
#define MM_MENU_MAIN fixtureMain
#define MM_DESIRED_MENU sdata->ptrDesiredMenu
#define FullScreenMenu_SetShadedFrame(...) ((void)0)
#define FullScreenMenu_DrawTitle(title,n,dy,ot) do { (void)(title); (void)(ot); } while (0)
#define FullScreenMenu_DrawRowHighlight(...) ((void)0)
#define FullScreenMenu_BeginRowDraw(selected) ((void)(selected))
#define FullScreenMenu_CallDrawRow(draw,context,row,y,selected,ot) (draw)(context,row,y,selected,ot)
// Every small text drawn, with its row and its ends in the 432 wide page.
static struct { char text[128]; int y, left, right; } drawn[160];
static int drawnCount, letterWidth = 13; // 13 at 4:3 and 11 at 16:10
enum { DRAWN_LEFT, DRAWN_CENTER, DRAWN_RIGHT };
static void Drawn(const char *text, int y, int side);
#define FullScreenMenu_DrawRowLabelEnabled(label,enabled,y,ot) Drawn(label,y,DRAWN_LEFT)
static int frameCenter = 0x6C, frameEnd; // half rows below the middle of the screen
#define FULLSCREEN_MENU_CENTER_Y 0x6C
#define FULLSCREEN_MENU_ROW_SPACING 14
#define FullScreenMenu_SetCenterY(y) ((void)(frameCenter = (y)))
#define FullScreenMenu_DrawFrame(n) ((void)(frameEnd = (n) + (frameCenter - FULLSCREEN_MENU_CENTER_Y) / 7))
#define FULLSCREEN_MENU_CONTENT_W 0x1C0
#define FULLSCREEN_MENU_ROW_PADDING 8
#define FULLSCREEN_MENU_MAX_VISIBLE_ROWS 11
#define FullScreenMenu_DrawValueTextColored(text,y,color,ot) do { (void)(ot); Drawn(text,y,DRAWN_RIGHT); } while (0)
#define FullScreenMenu_HeldRepeat(held,mask) ((void)(held), 0)
#define FullScreenMenu_NavWithRepeat(tapped,held) (tapped)
#define FullScreenMenu_PlayMoveSound() ((void)0)
#define FullScreenMenu_FollowScroll(...) ((void)0)
#define FullScreenMenu_NavTapped(t,scroll,row,count) do { (void)(scroll); *(row) = (s16)((*(row) + (count) + ((t) & BTN_DOWN ? 1 : 0) - ((t) & BTN_UP ? 1 : 0)) % (count)); } while (0)
// Draws every row, so the text of each page is made too.
#define FullScreenMenu_DrawScreen(title,dy,scroll,count,selected,draw,context,gGT,ot) do { (void)(title); (void)(gGT); for (int drawn_ = 0; drawn_ < (count); drawn_++) { (draw)(context, drawn_, 0, drawn_ == (selected), ot); } } while (0)
#define FullScreenMenu_RowY(i,n) (i)
#define FullScreenMenu_Back(t) ((t) & BTN_TRIANGLE)
#define FullScreenMenu_Confirm(t) ((t) & BTN_CROSS)
#define ContentMenu_DrawNotice(notice,ot) do { (void)(notice); (void)(ot); } while (0)
#include <text/content_text.h>
s32 DecalFont_GetLineWidth(char *text, s16 font) { (void)font; return (int)strlen(text) * letterWidth; }
static void Drawn(const char *text, int y, int side)
{
	if (drawnCount == (int)len(drawn)) { return; }
	const int width = DecalFont_GetLineWidth((char *)text, FONT_SMALL);
	const int left = side == DRAWN_LEFT ? 0 : side == DRAWN_RIGHT ? 432 - width : (432 - width) / 2;
	snprintf(drawn[drawnCount].text, sizeof(drawn[0].text), "%s", text);
	drawn[drawnCount].y = y;
	drawn[drawnCount].left = left;
	drawn[drawnCount++].right = left + width;
}
static char editPreview[256];
#define FullScreenMenu_DrawEditableValue(text,w,y,ot) do { snprintf(editPreview,sizeof editPreview,"%s",text); } while (0)
#define FullScreenMenu_DrawValueText(text,y,ot) do { (void)(ot); if ((y)==0) { snprintf(addressText, sizeof(addressText), "%s", text); } } while(0)
#define NativeTextEdit_Close() ((void)0)
#define ContentMenu_PollTextEdit(editing,field,capacity) do { snprintf(field,capacity,"%s",entered); *editing=false; } while(0)
#define NativeTextEdit_BeginForGame(...) 1
#define NativeTextEdit_Value() entered
#define LANG_GetString(index) "ARCHIPELAGO"
#define DecalFont_DrawLineOT(text,x,y,font,color,ot) do { (void)(color); (void)(ot); if ((font) == FONT_SMALL) { Drawn(text,y,DRAWN_CENTER); } } while (0)
#define SelectProfile_DrawAdvProfile(...) ((void)0)
#define SelectProfile_ToggleMode(...) ((void)++profileOpens)
#define SelectProfile_Destroy() ((void)++profileCloses)
#define SelectProfile_InputLogic(...) 0
#define RECTMENU_ClearInputAndTaps() ((void)0)
#define QueueLoadTrack_GetMenuPtr() (&load)
#define MM_JumpTo_Title_Returning() (sdata->ptrDesiredMenu = &fixtureMain)

static struct RectMenu fixtureMain, load;
static const char *entered = "";
static char addressText[256];
static unsigned long long refusedRoom;
static unsigned long long observed, expected;
static int connections;
static bool refused;
static int profileOpens, profileCloses, contentOpens, contentUpdates, contentResets;
static bool contentOpen;
struct NativeContentImportFolder { char path[1024]; const char *title, *author; bool relic; };
static void MM_ContentImport_ReviewSeedFolders(const struct NativeContentImportFolder *folders, int count);
#include <game/230/MM_Archipelago.c>
static bool offerSharing;
static int reviewLaps, reviewRelics;
bool ArchipelagoReports_ShouldOffer(void) { return offerSharing; }
void ArchipelagoReports_DismissOffer(void) { offerSharing = false; }
void ArchipelagoReports_Review(enum APShare share)
{
	if (share == AP_SHARE_AI) { ++reviewLaps; }
	if (share == AP_SHARE_RELICS) { ++reviewRelics; }
}
const char *ArchipelagoReports_Value(enum APShare share)
{
	return share == AP_SHARE_AI && reviewLaps ? "ANONYMOUS" : "OFF";
}
#include "menu_hosts_fixture.c"
static int creditsReaders;
const struct NativeCredits *NativeCredits_LoadText(void)
{
	static struct NativeCreditLine lines[21] = {{"ARCHIPELAGO", true}};
	static const struct NativeCredits page = {.lines=lines,.count=21};
	++creditsReaders;
	return &page;
}
void NativeCredits_Release(void) { --creditsReaders; }


static int seedLookups, seedDownloads, seedReviews, seedBatch, seedStops;
int APSeedImport_Folders(const struct APSeedImport *job, const struct APSeedRequirement *seeds, struct NativeContentImportFolder *folders)
{
	(void)job; (void)seeds; (void)folders;
	return seedBatch;
}
void APSeedImport_Update(struct APSeedImport *job, const struct APSeedRequirement *r, int count, bool lookup, bool confirm, bool cancel)
{
	CTR_TEST_CHECK(r[0].room == 501 && (count < 2 || r[1].relic), "the batch holds this room's own file sets");
	seedBatch = count;
	if (cancel) { ++seedStops; return; }
	if (job->stage == AP_IMPORT_IDLE && lookup) { job->stage = AP_IMPORT_CONFIRM; ++seedLookups; }
	else if (job->stage == AP_IMPORT_CONFIRM && confirm) { job->stage = AP_IMPORT_FETCHING; ++seedDownloads; }
	else if (job->stage == AP_IMPORT_FETCHING) { job->stage = AP_IMPORT_REVIEW; }
}
void APSeedImport_Close(struct APSeedImport *job) { *job = (struct APSeedImport){0}; }
static void MM_ContentImport_ReviewSeedFolders(const struct NativeContentImportFolder *folders, int count)
{
	(void)folders;
	CTR_TEST_CHECK(count == seedBatch, "every staged set reaches the review");
	++seedReviews;
}

static struct APSeedRequirement pendingSeed, secondSeed;
static enum APSeedMatch seedStatus;
static int seedChecks, enables;
static struct APSeedRequirement TestRequirement(void)
{
	return (struct APSeedRequirement){
	    .room = 501, .title = "TEST[TRACK", .author = "BUILDER", .revision = "day-v2",
	    .lev = "1111111111111111111111111111111111111111111111111111111111111111",
	    .vrm = "2222222222222222222222222222222222222222222222222222222222222222",
	    .levBytes = 256, .vrmBytes = 128};
}
void APSeedRequirements_Reset(void) { pendingSeed = secondSeed = (struct APSeedRequirement){0}; }
bool APSeedRequirements_Read(int index, struct APSeedRequirement *out)
{
	if (index < 0 || index > 1) { return false; }
	*out = index ? secondSeed : pendingSeed;
	return out->room != 0;
}
enum APSeedMatch APSeedRequirements_Check(const struct APSeedRequirement *seed, bool enable, char source[128])
{
	CTR_TEST_CHECK(seed->room == 501 && !strcmp(seed->revision, seed->relic ? "relic-v3" : "day-v2"), "review only the current room edition");
	++seedChecks;
	if (enable) { ++enables; seedStatus = AP_SEED_INSTALLED; }
	strcpy(source, "PROJECT SAPHI  #5");
	return seedStatus;
}

// Expanded keeps ownership of input through the Back frame, then returns
// false on the next call. The AP controller must not process either tap.
void MM_CustomContent_ResetNavigation(void)
{
	contentOpen = false;
	++contentResets;
}
void MM_CustomContent_Open(struct RectMenu *menu, b32 allowImport)
{
	CTR_TEST_CHECK(menu == &s_apMenu && allowImport && !contentOpen, "offline content uses its own menu cursor and permits imports");
	CTR_TEST_CHECK(profileOpens == profileCloses, "profile icons released before character library edits");
	menu->rowSelected = 0;
	contentOpen = true;
	++contentOpens;
}
b32 MM_CustomContent_Update(struct RectMenu *menu)
{
	if (!contentOpen) { return false; }
	++contentUpdates;
	menu->rowSelected = 8;
	if (sdata->gGamepads->gamepad[0].buttonsTapped & BTN_TRIANGLE) { contentOpen = false; }
	return true;
}
int ArchipelagoSession_Connect(const char *id, const char *uri, const char *name, const char *password, const char *path)
{
	(void)id;
	(void)uri;
	(void)name;
	(void)password;
	(void)path;
	connections++;
	return 0;
}
void ArchipelagoSession_ExpectRoom(unsigned long long room) { expected = room; }
void ArchipelagoSession_ApplyOptions(struct APOptions p) { (void)p; }
static bool inventoryReady = true;
bool APHub_Live(void) { return inventoryReady; }
unsigned long long ArchipelagoSession_Room(void) { return observed; }
unsigned long long ArchipelagoSession_OtherRoom(void) { return refusedRoom; }
const char *ArchipelagoSession_Error(void) { return refused ? "refused" : NULL; }
int ArchipelagoSession_Racer(void) { return 7; }
int ArchipelagoKart_ResumeRacer(int saved) { return saved >= 0 ? saved : 7; }
int ArchipelagoKart_EngineRacer(int racer) { return racer < 16 ? racer : 3; }
void ArchipelagoKart_Seat(void) { data.characterIDs[0] = sdata->advProgress.characterID; }
void ArchipelagoSession_Close(void) { observed = 0; }

static void Tap(u32 buttons)
{
	sdata->gGamepads->gamepad[0].buttonsTapped = buttons;
	MM_AP_Update(&s_apMenu);
}

static void CheckContentAccess(void)
{
	CTR_TEST_SECTION("Custom Content from AP profiles");
	struct APProfile before, after;
	const void *card = sdata->ptrToMemcardBuffer2;
	const bool reveal = s_apMenuState.reveal;
	const int opened = profileOpens;
	data.menuFourAdvProfiles.rowSelected = 1;
	CTR_TEST_CHECK(APCard_Read(1, &before) == AP_PROFILE_SAVED, "saved room available before opening content");
	observed = before.room;
	Tap(BTN_SQUARE);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && contentOpens == 0, "bound room cannot open the editable library");
	observed = 0;
	Tap(BTN_SQUARE);
	CTR_TEST_CHECK(contentOpen && s_apMenuState.page == AP_SLOT_CONTENT && contentOpens == 1, "Square opens Expanded Custom Content");
	Tap(BTN_SELECT);
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(contentUpdates == 2 && s_apMenuState.page == AP_SLOT_CONTENT, "content owns clear and back taps");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && data.menuFourAdvProfiles.rowSelected == 1 &&
	               profileOpens == opened + 1 && contentResets == 2, "return recreates previews with the original slot focused");
	CTR_TEST_CHECK(!connections && APCard_Active() && card == sdata->ptrToMemcardBuffer2 &&
	               APCard_Read(1, &after) == AP_PROFILE_SAVED && before.room == after.room &&
	               !strcmp(before.player, after.player) && !strcmp(before.address, after.address) &&
	               s_apMenuState.reveal == reveal, "no connection, card switch, room replacement or privacy change");

	Tap(BTN_SQUARE);
	const struct AdventurePadHost host = {0};
	AdventureSession_SetPadHost(&host);
	Tap(BTN_CROSS);
	Tap(BTN_SQUARE);
	CTR_TEST_CHECK(!contentOpen && contentUpdates == 2 && contentOpens == 2 && s_apMenuState.page == AP_SLOTS,
	               "a live pad host blocks edits and reopening before another input is processed");
	AdventureSession_SetPadHost(NULL);
	Tap(BTN_R1);
	CTR_TEST_CHECK(s_apMenuState.page == AP_THIS_SEED && !s_apMenuState.seed.room && !seedChecks,
	               "a pre-existing room without a manifest asks for a connection");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(data.menuFourAdvProfiles.rowSelected == 1, "This Seed returns to the selected profile");
}

static void CheckMissingTrack(void)
{
	CTR_TEST_SECTION("This Seed before admission");
	struct APProfile profile;
	Tap(BTN_CROSS);
	pendingSeed = TestRequirement();
	pendingSeed.count = 2;
	pendingSeed.course = pendingSeed.courses = 1;
	secondSeed = pendingSeed;
	secondSeed.index = 1;
	secondSeed.relic = true;
	strcpy(secondSeed.revision, "relic-v3");
	secondSeed.lev[0] = 'a';
	refused = true;
	Tap(0);
	refused = false;
	CTR_TEST_CHECK(s_apMenuState.page == AP_THIS_SEED && s_apMenuState.seedMatch == AP_SEED_MISSING &&
	               APCard_Read(3, &profile) == AP_PROFILE_EMPTY, "missing venue shows requirements without binding an empty slot");
	Tap(0);
	CTR_TEST_CHECK(!strcmp(addressText, "TEST?TRACK") && seedChecks == 1, "safe title and no hashing on idle frames");
	CTR_TEST_CHECK(!seedLookups && !seedDownloads, "listing requirements does not connect to Saphi");
	Tap(BTN_RIGHT | BTN_CROSS | BTN_R1);
	CTR_TEST_CHECK(s_apMenuState.seed.relic && s_apMenuState.seed.lev[0] == 'a' && seedChecks == 2 &&
	               !seedLookups && !enables, "navigation checks the exact new pair without carrying actions over");
	Tap(BTN_LEFT);
	CTR_TEST_CHECK(!s_apMenuState.seed.relic && seedChecks == 3, "return to the main pair without reconnecting");
	secondSeed.room = 999;
	Tap(BTN_LEFT);
	CTR_TEST_CHECK(!s_apMenuState.seed.relic && seedChecks == 3, "a different room cannot enter a review");
	secondSeed.room = pendingSeed.room;
	Tap(BTN_R1);
	Tap(BTN_RIGHT);
	CTR_TEST_CHECK(!s_apMenuState.seed.relic && seedChecks == 5 && seedBatch == 2, "one lookup covers both missing file sets, and navigation waits for it");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(seedLookups == 1 && !seedDownloads && s_apMenuState.page == AP_THIS_SEED,
	               "cancel after registry lookup without downloading or leaving This Seed");
	Tap(BTN_R1);
	Tap(BTN_CROSS);
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(seedStops == 1 && s_apMenuState.page == AP_THIS_SEED && !seedReviews, "Back during a download only ends the batch");
	Tap(0);
	CTR_TEST_CHECK(contentOpen && s_apMenuState.page == AP_SLOT_CONTENT && seedDownloads == 1 && seedReviews == 1,
	               "only a confirmed download hands its staged folder to Expanded for review");
	seedStatus = AP_SEED_DISABLED;
	Tap(BTN_TRIANGLE);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_THIS_SEED && seedChecks == 8 && enables == 0 &&
	               s_apMenuState.seedMatch == AP_SEED_DISABLED, "return rechecks but never enables automatically");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(enables == 1 && s_apMenuState.seedMatch == AP_SEED_INSTALLED, "explicitly enable the matching edition");
	seedStatus = AP_SEED_MISSING;
	Tap(BTN_LEFT);
	CTR_TEST_CHECK(s_apMenuState.seed.relic && s_apMenuState.seedMatch == AP_SEED_MISSING && enables == 1,
	               "a repaired main pair leaves Relic available for inspection");
	seedStatus = AP_SEED_INSTALLED;
	Tap(BTN_RIGHT);
	CTR_TEST_CHECK(!s_apMenuState.seed.relic && s_apMenuState.seedMatch == AP_SEED_INSTALLED, "wrap and recheck the first pair");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(!pendingSeed.room && !secondSeed.room, "leaving review clears the entire preview");
	CTR_TEST_CHECK(s_apMenuState.page == AP_SETUP && s_apMenuState.row == AP_JOIN &&
	               APCard_Read(3, &profile) == AP_PROFILE_EMPTY, "back to setup to retry without saving or auto-connecting");
}

// Slot 3 is empty. Make a seed, look at its room, play it and cancel.
static void CheckSolo(void)
{
	CTR_TEST_SECTION("Play Solo from an empty slot");
	struct APProfile p;
	const int dialed = connections;
	s_apMenuState.row = AP_PLAY_SOLO;
	solo.noRuntime = true;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SETUP && !strcmp(s_apMenuState.notice, "NO RUNTIME"), "a missing runtime is explained on the slot page");
	solo.noRuntime = false;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SOLO && s_solo230.page == SOLO_HOME, "the room list opens after its job");
	const struct MetaDataCHAR saved = GAME_CHARACTER_METADATA[NITROS_OXIDE];
	GAME_CHARACTER_METADATA[NITROS_OXIDE].name_Debug = "oxide";
	s_apSkins[0] = (struct NativeCharacterMetadata){
	    .identity = "custom", .name = "Pilot", .engine = "speed", .base = "oxide", .active = true};
	s_apSkins[1] = (struct NativeCharacterMetadata){
	    .identity = "gold", .name = "Gold", .skinOf = "custom", .engine = "speed", .base = "oxide", .active = true};
	s_apSkinCount = 2;
	Tap(BTN_CROSS);
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_PRESET && !strcmp(s_solo230.start.category, "Core"), "a preset opens its details");
	solo.minTracks = 3;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_PRESET && *s_solo230.notice && !solo.generated, "missing required tracks cannot reach review");
	solo.minTracks = 0;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_REVIEW && !solo.generated && !strcmp(s_solo230.names[0], "Example"), "play reviews the name without generating");
	solo.pickedSkins = 7;
	solo.shortage = 1;
	for (int offset = 1; offset <= 2; ++offset)
	{
		s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - offset;
		Tap(BTN_CROSS);
		CTR_TEST_CHECK(s_solo230.job == SOLO_JOB_CHECK && s_solo230.afterCheck == (offset == 1 ? SOLO_JOB_GENERATE : SOLO_JOB_SAVE_YAML),
		               "both generation and export check skins without independent racers");
		Tap(0);
		CTR_TEST_CHECK(s_solo230.page == SOLO_SPACE && s_solo230.shortage == 1 && !solo.generated, "skins can exceed capacity by one check");
		Tap(BTN_TRIANGLE);
	}
	solo.pickedSkins = 0;
	solo.pickedRacers = 2;
	solo.shortage = 4;
	s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - 1;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_SPACE && s_solo230.shortage == 4 && !solo.generated, "roster shortfall offers fixes before generating");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_OPTIONS && s_solo230.rosterShortcut, "go directly to roster after a shortfall");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(s_solo230.page == SOLO_PRESET, "back from roster keeps preset edits");
	solo.shortage = solo.pickedRacers = 0;
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_GROUPS, "customize opens preset options");
	Tap(0);
	CTR_TEST_CHECK(solo.racers == 1 && solo.skins == 1, "preset snapshots the active racer and child skin once");
	s_solo230.start.isPreset = false;
	Solo_OfferCharacters();
	CTR_TEST_CHECK(solo.racers == 1 && solo.skins == 1, "imported YAML keeps its roster");
	s_solo230.start.isPreset = true;
	s_apSkinCount = 0;
	GAME_CHARACTER_METADATA[NITROS_OXIDE] = saved;
	solo.blocked = true;
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_OPTIONS && s_solo230.mapped == 1, "a refused option is opened instead of continuing");
	Tap(BTN_RIGHT);
	Tap(BTN_TRIANGLE);
	s_solo230.row[SOLO_GROUPS] = 1;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_REVIEW, "no tracks to pick goes on to the review");
	s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - 3;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_BUSY && s_solo230.job == SOLO_JOB_POOL, "counting starts an asynchronous preview");
	Tap(0);
	CTR_TEST_CHECK(s_solo230.page == SOLO_TEXT && !strcmp(s_solo230.lines[0], "Items 10"), "show the solo item count");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(s_solo230.page == SOLO_REVIEW && !solo.generated && solo.job == AP_SOLO_JOB_IDLE, "preview returns to review without generation");
	Tap(BTN_CROSS);
	solo.job = AP_SOLO_JOB_RUNNING;
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(s_solo230.page == SOLO_REVIEW && solo.job == AP_SOLO_JOB_IDLE, "cancel an item count in progress");
	s_solo230.row[SOLO_REVIEW] = 1;
	Tap(BTN_RIGHT);
	CTR_TEST_CHECK(s_solo230.players == 2 && s_solo230.row[SOLO_REVIEW] == 4, "the cursor stays on the player count");
	s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - 1;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(!solo.generated && s_solo230.page == SOLO_REVIEW, "a second player needs a name");
	strcpy(s_solo230.names[1], "Second");
	s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - 3;
	Tap(BTN_CROSS);
	Tap(0);
	Tap(BTN_RIGHT);
	CTR_TEST_CHECK(s_solo230.page == SOLO_TEXT && !strcmp(s_solo230.lines[0], "Items 20"), "page to the second player's item count");
	Tap(BTN_LEFT);
	CTR_TEST_CHECK(!strcmp(s_solo230.lines[0], "Items 10"), "return to the first player's item count");
	Tap(BTN_TRIANGLE);
	s_solo230.row[SOLO_REVIEW] = 4;
	Tap(BTN_LEFT);
	s_solo230.row[SOLO_REVIEW] = Solo_Rows(SOLO_REVIEW) - 1;
	solo.pickedRacers = 1;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.job == SOLO_JOB_CHECK && !solo.generated, "check the roster against available space first");
	Tap(0);
	CTR_TEST_CHECK(s_solo230.job == SOLO_JOB_GENERATE && solo.generated == 1, "a fitting roster continues to generation");
	solo.pickedRacers = 0;
	Tap(0);
	Tap(0);
	CTR_TEST_CHECK(solo.generated == 1 && !strcmp(solo.name, "Example") && s_solo230.page == SOLO_ROOM, "the new room opens with the slot's own name");
	solo.host = AP_SOLO_HOST_STARTING;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SOLO_STARTING && !strcmp(solo.room, "room1") && connections == dialed, "wait for the server without dialing");
	solo.host = AP_SOLO_HOST_FAILED;
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SETUP && !strcmp(s_apMenuState.notice, "SOLO FAILED"), "a server that cannot start says why");
	solo.host = AP_SOLO_HOST_READY;
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_CONNECTING && connections == dialed + 1, "dial when it is ready");
	const int left = solo.left;
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(solo.left == left + 1 && s_apMenuState.page == AP_SETUP && APCard_Read(3, &p) == AP_PROFILE_EMPTY, "cancel stops the server and saves nothing");
	CTR_TEST_CHECK(!MM_AP_RowOpen(AP_SERVER) && !MM_AP_RowOpen(AP_PLAYER), "a solo slot keeps its room and player");
	// Back to the setup the rest of this test uses.
	strcpy(s_apMenuState.profile.address, "ws://localhost:38281");
	strcpy(s_apMenuState.profile.player, "Example");
	strcpy(s_apMenuState.password, "private");
	s_apMenuState.row = AP_JOIN;
	connections = dialed;
}

// A saved password belongs to its own host.
static void CheckPasswordHost(void)
{
	static const struct { const char *before, *after; bool kept; } rows[] = {
		{"archipelago.gg:38281", "archipelago.gg:40000", true}, {"", "archipelago.gg", true},
		{"archipelago.gg:38281", "archipelago.gg.example.com:38281", false}, {"localhost", "example.com", false},
	};
	const struct APMenuState old = s_apMenuState;
	for (int i = 0; i < (int)len(rows); i++)
	{
		strcpy(s_apMenuState.profile.password, "private");
		strcpy(s_apMenuState.password, "private");
		strcpy(s_apMenuState.editedAddress, rows[i].before);
		strcpy(s_apMenuState.profile.address, rows[i].after);
		MM_AP_ServerEdited();
		CTR_TEST_CHECK_EQ(*s_apMenuState.password != 0, rows[i].kept, rows[i].after);
	}
	strcpy(s_apMenuState.password, "typed");
	MM_AP_ServerEdited();
	CTR_TEST_CHECK(!strcmp(s_apMenuState.password, "typed"), "a password typed now stays");
	s_apMenuState = old;
}

// Slot 2 holds AppieCTR's room, slot 3 is empty.
static void CheckLink(void)
{
	CTR_TEST_SECTION("Room link");
	struct APProfile saved;
	const int dialed = connections;
	MM_AP_Exit();
	strcpy(linkAddress, "archipelago.gg:38281");
	strcpy(linkPlayer, "Example");
	MM_AP_Begin();
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && s_apMenuState.linked, "a link opens the slots");
	CTR_TEST_CHECK(APCard_Read(1, &saved) == AP_PROFILE_SAVED, "slot 2 is another player's");
	MM_AP_Choose(1);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && s_apMenuState.linked, "another player's slot is refused");
	MM_AP_Choose(3);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SETUP && s_apMenuState.row == AP_JOIN && connections == dialed &&
	               !strcmp(s_apMenuState.profile.address, "archipelago.gg:38281") && !strcmp(s_apMenuState.profile.player, "Example"),
	               "an empty slot is filled in and still waits for the player");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && s_apMenuState.linked, "back keeps the link for another slot");
	MM_AP_Choose(3);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(connections == dialed + 1 && !s_apMenuState.linked, "start dials once and uses up the link");
	Tap(BTN_TRIANGLE);
	Tap(BTN_TRIANGLE);
	connections = dialed;
	CTR_TEST_CHECK(APCard_Read(3, &saved) == AP_PROFILE_EMPTY, "a cancelled link saves nothing");
}

// Slot 4 has its own hosted room. The other three slots are occupied too.
static bool DrawnText(const char *text)
{
	for (int i = 0; i < drawnCount; i++) { if (!strcmp(drawn[i].text, text)) { return true; } }
	return false;
}

// The words drawn from the top, one space between them.
static bool DrawnWords(const char *text)
{
	char all[1024] = "", want[1024] = "";
	for (int i = 0; i < drawnCount; i++) { snprintf(all + strlen(all), sizeof(all) - strlen(all), " %s", drawn[i].text); }
	snprintf(want, sizeof(want), "%s", text);
	for (char *s = all, *d = all;; s++) { if (*s != ' ' || s[1] != ' ') { *d++ = *s; } if (!*s) { break; } }
	return strstr(all, want) != NULL;
}

// A frame of ten rows ends just above the help line.
static bool DrawnApart(void)
{
	if (frameEnd > 10 || frameCenter != FULLSCREEN_MENU_CENTER_Y) { return false; }
	for (int i = 0; i < drawnCount; i++)
	{
		if (drawn[i].y < 0 || drawn[i].y >= FULLSCREEN_MENU_MAX_VISIBLE_ROWS || drawn[i].left < 0 || drawn[i].right > 432) { return false; }
		for (int j = 0; j < i; j++)
		{
			if (drawn[i].y == drawn[j].y && drawn[i].left < drawn[j].right && drawn[j].left < drawn[i].right) { return false; }
		}
	}
	return true;
}

// The eight presets of the release with their real texts.
static void CheckSoloPages(void)
{
	CTR_TEST_SECTION("Play Solo pages at 4:3 and 16:10");
	static const struct { const char *label, *category, *length, *difficulty, *detail, *requirements; } presets[] = {
	    {"Quick", "Core", "Medium", "Easy", "Win for a Trophy. Collect CTR on the same winning run for a token too.", "No traps or racer locks"},
	    {"Standard", "Core", "Long", "Normal", "Boost, Powerslide and stat upgrades carry over when you switch racers.", "Separate Trophy and CTR races"},
	    {"Full Adventure", "Core", "Marathon", "Hard", "Each racer earns their own upgrades. Return for missing letters and Perfect Relics.", "Separate Trophy and CTR races"},
	    {"Relic Mix", "Special", "Medium", "Hard", "Find three upgrades to improve every crate. Collect 18 Relics to face Oxide.", "Five open pads. Perfect Relics may be required."},
	    {"Cupsanity", "Special", "Long", "Hard", "Race short legs in 27 cups. Sweep a cup for another check.", "Shuffled bosses"},
	    {"Custom Chaos", "Special", "Variable", "Variable", "Collect five gems. Larger pools can add traps. Find CTR where letters are available.", "3 custom Trophy tracks. Racers optional."},
	    {"Trophy Hunt", "Expert", "Marathon", "Expert", "Face chaotic bosses and collect checks across the whole adventure for 101%.", "Hard logic"},
	    {"Chaos Adventure", "Expert", "Variable", "Expert", "Surprise goals, boss kits, cups and driving upgrades. Watch the time crates.", "Up to 16 racers on the grid"},
	};
	static unsigned char before[sizeof(s_solo230)];
	memcpy(before, &s_solo230, sizeof(before));
	for (letterWidth = 11; letterWidth <= 13; letterWidth += 2)
	{
		for (unsigned i = 0; i < len(presets); i++)
		{
			char heading[200];
			struct APSoloStartInfo *start = &s_solo230.start;
			*start = (struct APSoloStartInfo){.isPreset = 1};
			snprintf(start->label, sizeof(start->label), "%s", presets[i].label);
			snprintf(start->category, sizeof(start->category), "%s", presets[i].category);
			snprintf(start->length, sizeof(start->length), "%s", presets[i].length);
			snprintf(start->difficulty, sizeof(start->difficulty), "%s", presets[i].difficulty);
			snprintf(start->detail, sizeof(start->detail), "%s", presets[i].detail);
			snprintf(start->requirements, sizeof(start->requirements), "%s", presets[i].requirements);
			s_solo230.job = SOLO_JOB_DESCRIBE;
			Solo_JobDone();
			drawnCount = 0;
			Solo_DrawPreset(Solo_Rows(SOLO_PRESET), NULL);
			snprintf(heading, sizeof(heading), "%s LENGTH %s CHALLENGE %s", presets[i].category, presets[i].length, presets[i].difficulty);
			CTR_TEST_CHECK(DrawnWords(heading), presets[i].label);
			CTR_TEST_CHECK(DrawnWords(presets[i].detail) && DrawnWords(presets[i].requirements), "preset details are complete");
			CTR_TEST_CHECK(DrawnText("0 RACERS  0 SKINS") && DrawnText("CUSTOM ROSTER"), "an empty roster is readable");
			CTR_TEST_CHECK(DrawnApart(), "preset lines stay on the page and apart");
		}
		for (int needed = 1; needed <= 9999; needed = needed * 10 + 9)
		{
			char heading[64];
			s_solo230.shortage = needed;
			s_solo230.shortagePlayer = 4;
			Solo_Enter(SOLO_SPACE, 0);
			drawnCount = 0;
			Solo_DrawPreset(Solo_Rows(SOLO_SPACE), NULL);
			snprintf(heading, sizeof(heading), "PLAYER 4 NEEDS %d MORE CHECK%s", needed, needed == 1 ? "" : "S");
			CTR_TEST_CHECK(DrawnWords(heading) && DrawnWords("THIS SAMPLE HAS MORE ITEMS THAN LOCATIONS.") &&
			               DrawnWords("REMOVE SKINS OR RACERS, OR ADD CHECKS.") && DrawnWords("SHARED UPGRADES CAN ALSO SAVE SPACE."),
			               "the shortage and its advice are complete");
			CTR_TEST_CHECK(DrawnText("RETURN TO REVIEW") && DrawnApart(), "shortage lines stay on the page and apart");
		}
		// The room's own list is empty, also when the seed needs Cortex Vortex.
		s_solo230.job = SOLO_JOB_FILES;
		frameEnd = 0;
		Solo_FilesPage();
		drawnCount = 0;
		for (int i = 0; i < Solo_Rows(SOLO_TEXT); i++) { Solo_DrawRow(NULL, i, i, false, NULL); }
		CTR_TEST_CHECK(s_solo230.page == SOLO_TEXT && DrawnWords("No custom tracks listed. This Seed checks the final room."),
		               "an empty track list points to This Seed");
		CTR_TEST_CHECK(DrawnApart(), "track list lines stay on the page and apart");
	}
	letterWidth = 13;
	memcpy(&s_solo230, before, sizeof(before));
}

static void CheckFullCardSolo(void)
{
	CTR_TEST_SECTION("Play Solo with a full AP card");
	struct APProfile before[MEMCARD_ADV_PROFILE_COUNT], current;
	MM_AP_Begin();
	Tap(0);
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; i++)
	{
		CTR_TEST_CHECK(APCard_Read(i, &before[i]) == AP_PROFILE_SAVED, "occupied slot");
	}
	MM_AP_Choose(3);
	Tap(BTN_DOWN);
	CTR_TEST_CHECK(s_apMenuState.row == AP_PLAY_SOLO, "Play Solo below Resume");
	Tap(BTN_CROSS);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SOLO && s_solo230.page == SOLO_HOME, "room library accessible");
	CTR_TEST_CHECK(!strcmp(s_solo230.ownName, "Player"), "hidden profile name stays private");
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	const int started = solo.started;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_TEXT && !strcmp(s_solo230.title, "NO EMPTY AP SLOT") &&
	               solo.started == started && s_apMenuState.slot == 3, "new player needs an empty slot");
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; i++)
	{
		CTR_TEST_CHECK(APCard_Read(i, &current) == AP_PROFILE_SAVED && current.room == before[i].room &&
		               !strcmp(current.player, before[i].player) && !strcmp(current.password, before[i].password) &&
		               !strcmp(current.address, before[i].address), "no profile changed");
	}
	Tap(BTN_TRIANGLE);
	// Emulate a stale result from the slot lookup.
	solo.slot = 2;
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_solo230.page == SOLO_TEXT && solo.started == started, "stale match refused");
	Tap(BTN_TRIANGLE);
	solo.slot = -1;
	CTR_TEST_CHECK(APCard_Clear(2), "free a scratch slot");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SOLO_STARTING && s_apMenuState.slot == 2, "fresh player uses the free slot");
	Tap(0);
	observed = before[2].room;
	CTR_TEST_CHECK(APCard_Save(2, &before[2]), "scratch slot claimed while joining");
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SETUP && APCard_Read(2, &current) == AP_PROFILE_SAVED &&
	               !strcmp(current.address, before[2].address), "late claim prevents overwrite even with same room number");
	ArchipelagoSolo_Address(current.address, "room1");
	strcpy(current.player, "Solo");
	CTR_TEST_CHECK(APCard_Save(2, &current), "fixture for matching player");
	solo.slot = 2;
	Tap(BTN_TRIANGLE);
	MM_AP_Choose(3);
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	Tap(0);
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SOLO_STARTING && s_apMenuState.slot == 2 &&
	               s_apMenuState.profile.room == current.room, "exact player resumes on a full card");
	Tap(BTN_TRIANGLE);
	APCard_Close();
}

static void CheckMenu(void)
{
	static struct GamepadSystem pads;
	static struct DB back;
	static unsigned char localBefore[MEMCARD_FILE_DATA_SIZE];
	const void *localCard = sdata->ptrToMemcardBuffer2;
	memcpy(localBefore, localCard, sizeof localBefore);
	sdata->gGamepads = &pads;
	GAME_TRACKER->backBuffer = &back;
	struct APProfile p;
	CTR_TEST_SECTION("AP menu to hub queue and back");
	MM_AP_Begin();
	sdata->mcStart = 3;
	Tap(0);
	CTR_TEST_CHECK(!APCard_Active() && MM_DESIRED_MENU == &s_apMenu, "busy card stays local");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(MM_DESIRED_MENU == &fixtureMain, "cancel while waiting");
	sdata->mcStart = 2;
	offerSharing = true;
	MM_AP_Begin();
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SHARING && !s_apMenuState.shareRow, "sharing starts on no thanks");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(!offerSharing && !reviewLaps && !reviewRelics && s_apMenuState.page == AP_SLOTS,
	               "default dismissal leaves both categories alone");
	MM_AP_Exit();
	offerSharing = true;
	MM_AP_Begin();
	Tap(0);
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(reviewLaps == 1 && !reviewRelics && !s_apMenuState.shareRow, "AI review is separate");
	Tap(BTN_UP);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(reviewRelics == 1 && reviewLaps == 1 && !s_apMenuState.shareRow, "Relic review is separate");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(!offerSharing && s_apMenuState.page == AP_SLOTS && !connections, "back dismisses without connecting");
	MM_AP_Exit();
	MM_AP_Begin();
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && !connections, "menu opens slots without dialing");
	Tap(BTN_R2);
	CTR_TEST_CHECK(creditsReaders == 1 && s_apMenuState.page == AP_CREDITS, "credits without a game or room");
	Tap(BTN_R1);
	CTR_TEST_CHECK(s_apMenuState.creditTop == 9, "credits advance a screen");
	Tap(BTN_R1);
	CTR_TEST_CHECK(s_apMenuState.creditTop == 12, "last credit remains visible");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(!creditsReaders && s_apMenuState.page == AP_SLOTS && !connections, "credits return to slots and release text");
	s_solo230.page = SOLO_REVIEW;
	s_solo230.players = 1;
	s_solo230.editing = true;
	entered = "Example";
	Solo_DrawRow(NULL,2,0,true,NULL);
	CTR_TEST_CHECK(!strcmp(editPreview,"XXXXXXX"), "solo password feedback never echoes input");
	Solo_DrawRow(NULL,0,0,true,NULL);
	CTR_TEST_CHECK(!strcmp(editPreview,entered), "player name still readable");
	s_solo230.editing = false;
	entered = "";
	s_solo230.page = SOLO_HOME;
	s_solo230.picking = true;
	pickerResult = -1;
	Solo_Input(0, 0);
	CTR_TEST_CHECK(!s_solo230.picking && s_solo230.page == SOLO_HOME, "picker cancellation stays on home");
	s_solo230.picking = true;
	pickerResult = -3;
	Solo_Input(BTN_TRIANGLE, 0);
	CTR_TEST_CHECK(!s_solo230.picking && s_solo230.page == SOLO_HOME, "back abandons outstanding selection");
	s_solo230.picking = true;
	Solo_Input(0, 0);
	CTR_TEST_CHECK(!s_solo230.picking && s_solo230.page == SOLO_TEXT, "picker failure explains import alternatives");
	pickerResult = 0;
	s_solo230.page = SOLO_HOME;
	CheckSoloPages();
	CheckContentAccess();
	CheckPasswordHost();
	CheckLink();
	Tap(BTN_L2);
	CTR_TEST_CHECK(s_apMenuState.linked && !connections, "reuse the last offer without dialing");
	MM_AP_Exit();
	sdata->frameCounter += 27001;
	MM_AP_Begin();
	CTR_TEST_CHECK(!*s_apLastLink.address, "stale offer expired");
	Tap(0);
	MM_AP_Choose(2);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS, "damaged slot refused");
	data.menuFourAdvProfiles.rowSelected = 2;
	char journal[AP_CARD_PATH];
	if (!APCard_Journal(2, journal)) { CtrTest_Bail("missing journal path"); }
	FILE *marker = fopen(journal, "wb");
	if (!marker) { CtrTest_Bail("cannot create journal marker"); }
	fputs("pending", marker);
	fclose(marker);
	Tap(BTN_SELECT);
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(APCard_Read(2, &p) == AP_PROFILE_INVALID, "clear cancelled");
	Tap(BTN_SELECT);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(APCard_Read(2, &p) == AP_PROFILE_EMPTY && APCard_Read(1, &p) == AP_PROFILE_SAVED, "clear only confirmed AP slot");
	marker = fopen(journal, "rb");
	CTR_TEST_CHECK(marker && fgetc(marker) == 'p', "pending journal survives clearing a slot");
	if (marker) { fclose(marker); }
	MM_AP_Choose(3);
	CTR_TEST_CHECK(!*s_apMenuState.profile.player && !*s_apMenuState.profile.address, "a new slot starts empty");
	strcpy(s_apMenuState.profile.player, "AppieCTR");
	strcpy(s_apMenuState.profile.address, "ws://localhost:38281");
	Tap(0);
	CTR_TEST_CHECK(!strcmp(addressText, "ws://localhost:38281"), "address visible by default");
	Tap(BTN_L1);
	CTR_TEST_CHECK(!strcmp(addressText, "HIDDEN") && APCard_StreamMode(), "streamer preference stored separately");
	Tap(BTN_L1);
	CTR_TEST_CHECK(!strcmp(addressText, "ws://localhost:38281"), "entire server address fits in 4:3");
	Tap(BTN_CROSS);
	entered = "discard";
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(!s_apMenuState.editing && !strcmp(addressText, "ws://localhost:38281"), "controller cancels editor");
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	entered = "Example";
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(!s_apMenuState.editing && !strcmp(s_apMenuState.profile.player, entered), "controller accepts editor");
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(!strcmp(editPreview, "XXXXXXX"), "manual join password is masked while editing");
	entered = "private";
	Tap(0);
	Tap(BTN_DOWN);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(connections == 1 && !expected && !strcmp(s_apMenuState.password, "private"), "a new room keeps the password until it is saved");
	Tap(BTN_SQUARE);
	CTR_TEST_CHECK(s_apMenuState.page == AP_CONNECTING && contentOpens == 2, "in-flight connection ignores the content shortcut");
	Tap(BTN_TRIANGLE);
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_EMPTY, "cancel writes nothing");
	Tap(BTN_CROSS);
	refused = true;
	Tap(0);
	refused = false;
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_EMPTY && s_apMenuState.page == AP_SETUP, "refusal leaves new slot empty");
	CTR_TEST_CHECK(!strcmp(s_apMenuState.notice, "refused"), "reason survives socket close");
	CheckMissingTrack();
	CheckSolo();
	Tap(BTN_CROSS);
	pendingSeed = TestRequirement();
	observed = 501;
	GAME_TRACKER->gameMode2 |= CHEAT_ALL;
	Tap(0);
	CTR_TEST_CHECK(!(GAME_TRACKER->gameMode2 & CHEAT_ALL), "no local cheat survives entry into the hosted hub");
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501 && !strcmp(p.player,"Example") && !strcmp(p.password, "private") &&
	               !*s_apMenuState.password, "admitted room saved with its password");
	CTR_TEST_CHECK(MM_DESIRED_MENU == &load && GAME_TRACKER->currLEV == N_SANITY_BEACH && data.characterIDs[0] == 7, "queue correct hub and racer");
	CTR_TEST_CHECK(!APCard_RememberHub(3, 502, GLACIER_PARK) && !APCard_RememberHub(3, 501, TIGER_TEMPLE), "wrong room or track cannot change hub");
	CTR_TEST_CHECK(APCard_RememberHub(3, 501, GLACIER_PARK), "save last hub");
	CTR_TEST_CHECK(!APCard_RememberRacer(3, 502, 0, 0) && !APCard_RememberRacer(3, 501, -1, 0), "refuse wrong room or bad racer");
	CTR_TEST_CHECK(APCard_RememberRacer(3, 501, 2, 0) && APCard_Read(3, &p) == AP_PROFILE_SAVED &&
	               p.hub == GLACIER_PARK && p.racer == 2 && !strcmp(p.password, "private"), "racer change keeps the last hub and the password");
	ArchipelagoSession_Close();
	APCard_Close();
	MM_AP_Begin();
	Tap(0);
	data.menuFourAdvProfiles.rowSelected = 3;
	Tap(BTN_R1);
	CTR_TEST_CHECK(s_apMenuState.page == AP_THIS_SEED && s_apMenuState.seed.room == 501 &&
	               !strcmp(s_apMenuState.seed.author, "BUILDER") && s_apMenuState.seedMatch == AP_SEED_INSTALLED,
	               "requirements survive reopening the AP card");
	struct APSeedRequirement cached;
	CTR_TEST_CHECK(!APSeedCache_Load(3, 502, &cached), "different room cannot inherit cached track metadata");
	diskFull = true;
	CTR_TEST_CHECK(!APSeedCache_Store(3, &s_apMenuState.seed), "failed cache writes are non-destructive");
	diskFull = false;
	CTR_TEST_CHECK(APSeedCache_Load(3, 501, &cached) && cached.levBytes == 256, "earlier snapshot is intact");
	cached.lev[1] = 'Z';
	CTR_TEST_CHECK(!APSeedCache_Store(3, &cached), "malformed hashes are refused");
	Tap(BTN_TRIANGLE);
	MM_AP_Choose(3);
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(expected == 501, "pin before first frame");
	observed = 502;
	Tap(0);
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501 && MM_DESIRED_MENU != &load, "changed room cannot overwrite or queue");
	CTR_TEST_CHECK(s_apMenuState.page == AP_SWITCH && s_apMenuState.target >= 0, "empty slot offered");
	Tap(BTN_TRIANGLE);
	MM_AP_Choose(3);
	Tap(BTN_CROSS);
	refusedRoom = 502;
	refused = true;
	Tap(0);
	refusedRoom = 0;
	refused = false;
	CTR_TEST_CHECK(s_apMenuState.page == AP_SWITCH, "transport rejection offers slot switch");
	Tap(BTN_SQUARE);
	CTR_TEST_CHECK(s_apMenuState.page == AP_REPLACE, "separate replacement prompt");
	Tap(BTN_CROSS);
	CTR_TEST_CHECK(expected == 502 && APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501, "pin before replacement");
	observed = 503;
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501, "changed twice keeps old slot");
	MM_AP_Choose(3);
	Tap(BTN_CROSS);
	observed = 502;
	Tap(0);
	int target = s_apMenuState.target;
	Tap(BTN_CROSS);
	observed = 502;
	Tap(0);
	CTR_TEST_CHECK(expected == 502 && APCard_Read(target, &p) == AP_PROFILE_SAVED && p.room == 502 &&
	               p.hub == N_SANITY_BEACH && APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501, "empty slot starts fresh and source survives");
	ArchipelagoSession_Close();
	APCard_Close();
	MM_AP_Begin();
	Tap(0);
	MM_AP_Choose(3);
	Tap(BTN_CROSS);
	observed = 501;
	inventoryReady = false;
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_CONNECTING && APCard_Read(3, &p) == AP_PROFILE_SAVED &&
	               p.room == 501 && p.hub == GLACIER_PARK && p.racer == 2, "resume waits for inventory before resolving the saved racer");
	inventoryReady = true;
	Tap(0);
	CTR_TEST_CHECK(MM_DESIRED_MENU == &load && GAME_TRACKER->currLEV == GLACIER_PARK, "same room resumes at saved hub");
	CTR_TEST_CHECK(APCard_SetStreamMode(true), "enable streamer mode");
	ArchipelagoSession_Close();
	APCard_Close();
	MM_AP_Begin();
	Tap(0);
	CTR_TEST_CHECK(!s_apMenuState.reveal && !strcmp(MM_AP_Preview(3)->name, "AP SLOT 4"), "streamer survives a new card session");
	CTR_TEST_CHECK(!MM_AP_SlotAddress(3), "private slots have no address caption");
	Tap(BTN_L1);
	CTR_TEST_CHECK(MM_AP_SlotAddress(3) && !strcmp(MM_AP_SlotAddress(3), p.address) && !MM_AP_SlotAddress(-1),
	               "address caption belongs to its own occupied slot");
	Tap(BTN_L1);
	data.menuFourAdvProfiles.rowSelected = 3;
	Tap(BTN_SQUARE);
	Tap(BTN_TRIANGLE);
	Tap(0);
	CTR_TEST_CHECK(s_apMenuState.page == AP_SLOTS && !s_apMenuState.reveal &&
	               !strcmp(MM_AP_Preview(3)->name, "AP SLOT 4"), "content return preserves masked AP slot labels");
	MM_AP_Choose(3);
	Tap(0);
	CTR_TEST_CHECK(!strcmp(addressText, "HIDDEN"), "saved address stays masked");
	Tap(BTN_CROSS);
	observed = 504;
	Tap(0);
	Tap(BTN_SQUARE);
	Tap(BTN_CROSS);
	observed = 504;
	diskFull = true;
	Tap(0);
	diskFull = false;
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 501, "failed replacement is atomic");
	Tap(BTN_CROSS);
	observed = 504;
	Tap(0);
	CTR_TEST_CHECK(APCard_Read(3, &p) == AP_PROFILE_SAVED && p.room == 504 && p.hub == N_SANITY_BEACH, "confirmed replacement starts fresh");
	ArchipelagoSession_Close();
	APCard_Close();
	CheckFullCardSolo();
	CTR_TEST_CHECK(localCard == sdata->ptrToMemcardBuffer2 && !memcmp(localCard, localBefore, sizeof localBefore),
	               "AP slots and content visits leave local Adventure card bytes unchanged");
}
