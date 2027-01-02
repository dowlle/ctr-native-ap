#include <shared/ctr_test_scratch.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <common.h>
#include <platform/archipelago_card.h>
#include <platform/archipelago_options.h>
#include <platform/native_memcard.h>
#include <platform/native_memtrack.h>
#include <platform/native_replay_scheduler.h>
#include <game/adventure-rules/AdventureSession.c>
#include <game/adventure-rules/AdventureSlots.c>
#include <game/GAMEPROG.c>
#include <game/RefreshCard.c>
#include <game/MAIN/MainFrame.c>

// Exercise the shared config writer, including saves made while AP owns the card.
static char configDirectory[320];
const char *NativeAssets_GetBaseDir(void) { return configDirectory; }
int NativeTextRuntime_LanguageSlot(const char *id) { (void)id; return -1; }
const char *NativeTextRuntime_LanguageId(int slot) { (void)slot; return NULL; }
#include <platform/config/native_config_ini.c>
#include <platform/config/native_config.c>

struct Data data;
struct sData sdata_static;
static int capturing;
static bool diskFull;
static bool canSave;
bool APHub_CanSave(void) { return canSave; }
// Stage and CreateExclusive now share a translation unit. Inject ENOSPC
// at the external open call so staging and atomic save still run for real.
int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
	if (diskFull && (flags & O_CREAT) && (flags & O_EXCL))
	{
		errno = ENOSPC;
		return -1;
	}
	if (!(flags & O_CREAT)) { return __real_open(path, flags); }
	va_list args;
	va_start(args, flags);
	const int mode = va_arg(args, int);
	va_end(args);
	return __real_open(path, flags, mode);
}
int NativeReplayScheduler_IsCapturing(void) { return capturing; }
void NativeAdventureRulesStorage_Finish(int slot, const uint32_t *previous, const uint32_t *next, bool committed)
{
	(void)slot;
	(void)previous;
	(void)next;
	(void)committed;
}

#include "profile_menu_fixture.c"

static void CheckBusy(void)
{
	CTR_TEST_SECTION("Switch only when the old card is idle");
	sdata->mcStart = 3;
	CTR_TEST_CHECK(!APCard_Open(), "an unqueued cup save blocks entry");
	sdata->mcStart = 2;
	sdata->memcard_stage = MC_STAGE_SAVE_PART2_WRITE;
	CTR_TEST_CHECK(!APCard_Open(), "an in-progress write blocks entry");
	sdata->memcard_stage = MC_STAGE_IDLE;
	sdata->memcard.frame2_memcardAction = MC_ACTION_Load;
	CTR_TEST_CHECK(!APCard_Open(), "a second frame read blocks entry");
	sdata->memcard.frame2_memcardAction = 0;
	sdata->memcard.frame1_memcardAction = MC_ACTION_Save;
	CTR_TEST_CHECK(!APCard_Open(), "a queued write blocks entry");
	sdata->memcard.frame1_memcardAction = MC_ACTION_GetInfo;
	AdventureSlots_Clear(1);
	CTR_TEST_CHECK(!APCard_Open(), "a staged rules write blocks entry");
	AdventureSlots_FinishWrite(false);
	capturing = 1;
	CTR_TEST_CHECK(!APCard_Open(), "replay owns its root");
	capturing = 0;
}

int main(void)
{
	static struct GameTracker tracker;
	static struct MemcardData local;
	static char *labels[] = {"TEST"};
	static unsigned char payload[MEMCARD_FILE_DATA_SIZE];
	char base[320], root[384], path[AP_CARD_PATH];
	CtrTestScratch_Open(base, sizeof(base), "ap-card", NULL);
	strcpy(configDirectory, base);
	snprintf(root, sizeof(root), "%sregular", base);
	NativeMemcard_SetRoot(root);
	sdata->gGT = &tracker;
	sdata->lngStrings = labels;
	sdata->ptrToMemcardBuffer1 = sdata->ptrToMemcardBuffer2 = payload;
	g_config.developerHacksEnabled = g_config.winRaceWithR3 = g_config.oneLapRaces = true;
	g_config.unlockAllGates = g_config.unlockAllCharacters = true;
	g_config.raceKartCount = 16;
	g_config.botSelectionMode = BOT_SELECTION_RANDOM_ALL;
	g_config.autoEndRaceWhenOthersFinish = true;
	g_config.maskMode = MASK_MODE_RANDOM;
	g_config.speedMultiplier = 120;
	g_config.clockDurationMultiplier = 150;
	g_config.requestedRenderer = RENDERER_NATIVE;
	g_config.skipHints = g_config.showReservesMeter = g_config.saveAnywhere = true;
	tracker.gameMode2 = CHEAT_TURBOPAD | CHEAT_WUMPA | LNG_CHANGE;
	CheckBusy();
	CTR_TEST_CHECK(g_config.winRaceWithR3 && (tracker.gameMode2 & CHEAT_WUMPA), "failed card opens preserve local settings");
	GAMEPROG_InitFullMemcard(&local);
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; ++i)
	{
		local.profile.advProgress[i].characterID = i + 1;
	}
	memcpy(payload, &local, sizeof(local));
	// Save a different sentinel for each of the resident and serialized copies.
	sdata->gameSave.progress.unlocks[0] = 0x11;
	sdata->advProgress.rewards[0] = 0x42;
	sdata->customRecordIdentitiesSaved[0][0][0] = 22;
	sdata->advProfileIndex = 3;
	sdata->advDifficulty = DIFFICULTY_HARD;
	data.characterIDs[0] = 6;
	sdata->customCharacters[0].baseID = 6;
	strcpy(sdata->customCharacters[0].identity, "local-driver");
	strcpy(sdata->customCharactersBackup[0].identity, "local-backup");
	strcpy(sdata->customCharacterAdventure.identity[0], "local-adventure");
	strcpy(sdata->customCharacterAdventureSaved[3].identity[0], "local-save");
	tracker.currAdvProfile.numTrophies = 13;
	memset(AdventureSlots_State(), 0x31, AdventureSlots_StateSize());
	unsigned char *slotBackup = malloc(AdventureSlots_StateSize());
	memcpy(slotBackup, AdventureSlots_State(), AdventureSlots_StateSize());
	CTR_TEST_SECTION("AP session keeps the local card and unlocks suspended");
	tracker.podiumRewardID = NOFUNC;
	sdata->AkuHint_RequestedHint = -1;
	CTR_TEST_CHECK(!MainFrame_IsSaveMenuBlocked(&tracker), "idle local hub still allows Save Anywhere");
	CTR_TEST_CHECK(APCard_Open() && !APCard_Open(), "only one AP session owns the card");
	CTR_TEST_CHECK(APCard_Options().banners == AP_RACE_BOTH, "default driving banners include useful items");
	CTR_TEST_CHECK(!APCard_Options().muteCue && APCard_SetCueMuted(true) && APCard_Options().muteCue,
	               "race sound defaults on and can be muted before creating the AP1 file");
	CTR_TEST_CHECK(!APCard_SaveOptions((struct APOptions){.muteCue = 2}), "invalid sound setting rejected");
	CTR_TEST_CHECK(APCard_SaveOptions((struct APOptions){1,2,1,2,8,4,1,2,1, 1,1,1,1,1,1,5}) && !APCard_SaveOptions((struct APOptions){0,3,0,1,0}) &&
	               !APCard_SaveOptions((struct APOptions){0,0,0,0,AP_TRAP_TIMES}),
	               "options store only supported choices");
	struct APOptions prefs = APCard_Options();
	CTR_TEST_CHECK(prefs.feed == 1 && prefs.banners == 2 && prefs.hideBank == 1 && prefs.selector == 2 && prefs.trapTime == 8 &&
	               prefs.deathLink == 4 && prefs.sendFall == 1 && prefs.sendHit == 2 && prefs.sendLoss == 1 &&
	               prefs.trackMusic == 1 && prefs.steadyMap == 1 && prefs.plainBoxes == 1 && prefs.boxNumbers == 1 && prefs.pickupNumbers == 1 &&
	               prefs.partialPads == 1 && prefs.difficulty == 5 && !APCard_SaveOptions((struct APOptions){.difficulty = AP_DIFFICULTIES}) &&
	               !APCard_SaveOptions((struct APOptions){.boxNumbers = 2}) &&
	               !APCard_SaveOptions((struct APOptions){.deathLink = AP_DEATH_RECEIVE_CHOICES}) &&
	               APCard_SaveOptions((struct APOptions){0}), "preference file round trips independently of room bindings");
	char optionsPath[AP_CARD_PATH];
	CTR_TEST_CHECK(NativeMemcard_BuildPathFromDeviceName(optionsPath, AP_CARD_PATH, "bu00:ap-options", true), "options path");
	char saved[64] = "";
	FILE *stored = fopen(optionsPath, "rb");
	CTR_TEST_CHECK(stored && fgets(saved, sizeof(saved), stored) && !strcmp(saved, "AP1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"),
	               "muting the cue keeps the Alpha5 record format");
	if (stored) { fclose(stored); }
	CTR_TEST_CHECK(APCard_Options().muteCue && APCard_SetCueMuted(false) && !APCard_Options().muteCue,
	               "writing legacy preferences preserves sound choice until explicitly changed");
	static const struct { const char *text; int banners; } files[] = {{"AP1 0 2 0 0\n", 2}, {"AP1 0 2 0 0 3\n", 2}, {"AP1 0 2 0 0 x\n", 0}, {"AP1 0 2 0 0 3 1\n", 0}, {"AP1 0 2 0 0 3 1 0 0 2\n", 2}, {"AP1 0 2 0 0 3 5 0 0 0\n", 0}, {"AP1 0 2 0 0 3 1 0 0 0 1\n", 0}, {"AP1 0 2\n", 0},
	    {"AP1 0 2 0 0 3 1 0 0 2 1 0 1 0 1 0 5\n", 2}, {"AP1 0 2 0 0 3 1 0 0 2 1 0 1 0 1 0 6\n", 0}};
	for (size_t i = 0; i < len(files); ++i)
	{
		FILE *old = fopen(optionsPath, "wb");
		fputs(files[i].text, old);
		fclose(old);
		CTR_TEST_CHECK_EQ(APCard_Options().banners, files[i].banners, "a file without the later settings still loads, a damaged one does not");
		CTR_TEST_CHECK(!APCard_Options().muteCue, "old options leave the default race sound on");
	}
	CTR_TEST_CHECK(APCard_SaveOptions((struct APOptions){0}), "restore the defaults");
	CTR_TEST_CHECK(!sdata->customCharacters[0].identity[0] && !sdata->customCharactersBackup[0].identity[0] &&
	               !sdata->customCharacterAdventure.identity[0][0] && !sdata->customCharacterAdventureSaved[3].identity[0][0],
	               "AP does not inherit local skins");
	strcpy(sdata->customCharacters[0].identity, "ap-skin");
	strcpy(sdata->customCharacterAdventure.identity[0], "ap-skin");
	CTR_TEST_CHECK(!g_config.developerHacksEnabled && !g_config.winRaceWithR3 && !g_config.oneLapRaces,
	               "AP suspends developer hacks");
	CTR_TEST_CHECK(!g_config.unlockAllGates && !g_config.unlockAllCharacters && tracker.gameMode2 == LNG_CHANGE,
	               "AP suspends unlocks and cheat bits only");
	CTR_TEST_CHECK(g_config.raceKartCount == 8 && g_config.botSelectionMode == BOT_SELECTION_PREDETERMINED &&
	               !g_config.autoEndRaceWhenOthersFinish, "AP uses the normal field and race finish");
	CTR_TEST_CHECK(g_config.speedMultiplier == 100 && g_config.clockDurationMultiplier == 100 && g_config.maskMode == MASK_MODE_NORMAL,
	               "vehicle and item modifiers are neutral");
	CTR_TEST_CHECK(g_config.requestedRenderer == RENDERER_NATIVE && g_config.skipHints && g_config.showReservesMeter &&
	               g_config.saveAnywhere, "presentation and save preference survive entry");
	g_config.audioMusicVolume = 73;
	g_config.aspectRatio = 1;
	NativeConfig_Save();
	CTR_TEST_CHECK(NativeConfig_Load() == CONFIG_LOAD_INVALID && !g_config.winRaceWithR3,
	               "a config reload cannot reactivate local cheats during AP");
	tracker.gameMode2 = 0;
	CTR_TEST_CHECK(MainFrame_IsSaveMenuBlocked(&tracker), "SELECT cannot enter the local save menu in AP");
	const struct AdventurePadHost hosted = {0};
	AdventureSession_SetPadHost(&hosted);
	CTR_TEST_CHECK(MainFrame_IsSaveMenuBlocked(&tracker), "busy hosted route blocks save anywhere");
	canSave = true;
	CTR_TEST_CHECK(!MainFrame_IsSaveMenuBlocked(&tracker), "idle AP hub may open AP terminal");
	tracker.cameraDC[0].flags |= CAMERA_FLAG_TRANSITION_AWAY;
	CTR_TEST_CHECK(MainFrame_IsSaveMenuBlocked(&tracker), "no second save during a camera transition");
	tracker.cameraDC[0].flags &= ~CAMERA_FLAG_TRANSITION_AWAY;
	AdventureSession_SetPadHost(NULL);
	canSave = false;
	CTR_TEST_CHECK(!tracker.currAdvProfile.numTrophies, "adaptive AI cannot inherit local trophies");
	tracker.currAdvProfile.numTrophies = 5;
	CTR_TEST_CHECK(sdata->ptrToMemcardBuffer1 != payload && sdata->ptrToMemcardBuffer2 != payload, "neither AP buffer aliases the local card");
	CTR_TEST_CHECK(sdata->gameSave.progress.unlocks[0] == 0 && sdata->advProgress.rewards[0] == 0, "no local unlock or reward on entry");
	CTR_TEST_CHECK(!sdata->customRecordIdentitiesSaved[0][0][0] && sdata->advProfileIndex == -1, "cache and selection reset");
	int previousLevel = tracker.levelID;
	tracker.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	CTR_TEST_CHECK(GAMEPROG_UseAPScores(), "custom AP level has its own score table");
	sdata->ptrActiveHighScoreEntry[MEMCARD_HIGH_SCORE_ENTRIES_PER_MODE - 1].time = 17;
	CTR_TEST_CHECK(GAMEPROG_UseAPScores() &&
	               sdata->ptrActiveHighScoreEntry[MEMCARD_HIGH_SCORE_ENTRIES_PER_MODE - 1].time == MEMCARD_HIGH_SCORE_DEFAULT_TIME,
	               "AP level entry resets scores");
	tracker.levelID = previousLevel;
	struct MemcardData *preview = sdata->ptrToMemcardBuffer2;
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; ++i)
	{
		CTR_TEST_CHECK(preview->profile.advProgress[i].characterID == -1, "every AP preview starts empty");
	}
	struct APProfile p = {.room = 456, .hub = N_SANITY_BEACH, .racer = 3, .player = "AppieCTR", .address = "localhost:38281"};
	struct APProfile copy;
	CTR_TEST_CHECK(APCard_Read(0, &copy) == AP_PROFILE_EMPTY, "new AP slot is empty");
	CTR_TEST_CHECK(APCard_Save(0, &p), "AP binding saved through native atomic write");
	CTR_TEST_CHECK(APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.room == p.room && !strcmp(copy.player, p.player), "binding reads back");
	diskFull = true;
	CTR_TEST_CHECK(!APCard_RememberHub(0, p.room, GLACIER_PARK), "disk full refuses an update");
	diskFull = false;
	CTR_TEST_CHECK(APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.hub == N_SANITY_BEACH, "old binding survives a failed write");
	CTR_TEST_CHECK(APCard_RememberHub(0, p.room, GLACIER_PARK), "retry after freeing space");
	CTR_TEST_CHECK(!*copy.password, "a room without a password stores none");
	strcpy(p.password, "two words");
	CTR_TEST_CHECK(APCard_Save(0, &p) && APCard_Read(0, &copy) == AP_PROFILE_SAVED && !strcmp(copy.password, "two words"), "the room password reads back");
	struct stat info;
	CTR_TEST_CHECK(APCard_Read(0, &copy) == AP_PROFILE_SAVED && NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-profile-1", false) && !stat(path, &info) && !(info.st_mode & 077), "only this player can read the file");
	struct APProfile custom = p;
	custom.racer = 16;
	custom.face = 3;
	CTR_TEST_CHECK(APCard_Save(0, &custom) && APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.racer == 16 && copy.face == 3,
	               "a custom racer keeps its number and the face shown for it");
	CTR_TEST_CHECK(APCard_RememberRacer(0, p.room, 17, 5) && APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.racer == 17 && copy.face == 5,
	               "another custom racer replaces both");
	CTR_TEST_CHECK(!APCard_RememberRacer(0, p.room, AP_CARD_RACERS, 0) && !APCard_RememberRacer(0, p.room, 18, 16),
	               "a racer or face out of range is refused");
	CTR_TEST_CHECK(APCard_RememberRacer(0, p.room, 3, 3) && APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.racer == 3 && copy.face == 3,
	               "a retail racer is its own face");
	strcpy(p.password, "two\nlines");
	CTR_TEST_CHECK(!APCard_Save(0, &p), "a password cannot add a line to the file");
	p.password[0] = 0;
	CTR_TEST_CHECK(APCard_Save(0, &p) && APCard_Read(0, &copy) == AP_PROFILE_SAVED && !*copy.password, "an emptied password is forgotten");
	p.room++;
	CTR_TEST_CHECK(!APCard_Save(0, &p) && APCard_Save(1, &p), "another room can only use a different slot");
	strcpy(p.address, "ws://password@localhost");
	CTR_TEST_CHECK(!APCard_Save(2, &p), "a URI with credentials cannot be persisted");
	CTR_TEST_CHECK(!APCard_Journal(-1, path) && !APCard_Journal(MEMCARD_ADV_PROFILE_COUNT, path), "out of range profiles cannot name a journal");
	sdata->gameSave.progress.unlocks[0] = 0x80;
	sdata->advProgress.rewards[0] = 0x90;
	GAMEPROG_SyncGameAndCard(&preview->profile.gameSave.progress, &sdata->gameSave.progress);
	memset(preview->profile.advProgress, 0x22, sizeof(preview->profile.advProgress));
	AdventureSlots_Clear(2);
	CTR_TEST_CHECK(AdventureSlots_WritePending(), "inject a stray preview write");
	APCard_Close();
	CTR_TEST_CHECK(!AdventureSlots_WritePending() && !MainFrame_IsSaveMenuBlocked(&tracker), "local card never inherits preview rollback");
	CTR_TEST_CHECK(sdata->customCharacters[0].baseID == 6 && !strcmp(sdata->customCharacters[0].identity, "local-driver") &&
	               !strcmp(sdata->customCharactersBackup[0].identity, "local-backup") &&
	               !strcmp(sdata->customCharacterAdventure.identity[0], "local-adventure") &&
	               !strcmp(sdata->customCharacterAdventureSaved[3].identity[0], "local-save"),
	               "closing AP restores Expanded character and skin selections");
	CTR_TEST_CHECK(g_config.developerHacksEnabled && g_config.winRaceWithR3 && g_config.oneLapRaces &&
	               tracker.gameMode2 == (CHEAT_TURBOPAD | CHEAT_WUMPA), "restore local cheats without rewinding other flags");
	CTR_TEST_CHECK(g_config.raceKartCount == 16 && g_config.maskMode == MASK_MODE_RANDOM && g_config.speedMultiplier == 120 &&
	               g_config.unlockAllGates && g_config.clockDurationMultiplier == 150, "restore local gameplay settings");
	CTR_TEST_CHECK(g_config.audioMusicVolume == 73 && g_config.aspectRatio == 1, "AP presentation changes stay live");
	g_config = s_defaults;
	CTR_TEST_CHECK(NativeConfig_Load() == CONFIG_LOAD_OK && g_config.winRaceWithR3 && g_config.unlockAllCharacters &&
	               g_config.botSelectionMode == BOT_SELECTION_RANDOM_ALL && g_config.autoEndRaceWhenOthersFinish &&
	               g_config.clockDurationMultiplier == 150 && g_config.speedMultiplier == 120 &&
	               g_config.audioMusicVolume == 73 && g_config.aspectRatio == 1,
	               "mid-AP save persists presentation changes alongside the original local gameplay choices");
	CTR_TEST_CHECK(tracker.currAdvProfile.numTrophies == 13, "restore local trophy count on leaving AP");
	APCard_Close();
	CTR_TEST_CHECK(sdata->ptrToMemcardBuffer1 == payload && sdata->ptrToMemcardBuffer2 == payload && !memcmp(payload, &local, sizeof(local)), "local card survives AP merge and edit");
	CTR_TEST_CHECK(!strcmp(NativeMemcard_GetRoot(), root) && !APCard_Active(), "original root restored once");
	CTR_TEST_CHECK(!GAMEPROG_UseAPScores(), "local scores resume after AP exit");
	CTR_TEST_CHECK(sdata->gameSave.progress.unlocks[0] == 0x11 && sdata->advProgress.rewards[0] == 0x42, "local unlocks and rewards restored without union");
	CTR_TEST_CHECK(sdata->customRecordIdentitiesSaved[0][0][0] == 22 && data.characterIDs[0] == 6 && sdata->advDifficulty == DIFFICULTY_HARD && sdata->advProfileIndex == 3, "local records, character and options restored");
	CTR_TEST_CHECK(!memcmp(AdventureSlots_State(), slotBackup, AdventureSlots_StateSize()), "all extension slots restored");
	CTR_TEST_CHECK(sdata->memcard.frame1_memcardAction == MC_ACTION_GetInfo, "local poll restored");
	CTR_TEST_CHECK(APCard_Open() && APCard_Read(1, &copy) == AP_PROFILE_SAVED && copy.room == 457, "a second visit can resume a separate room");
	NativeMemcard_BuildPathFromDeviceName(path, sizeof(path), "bu00:ap-profile-3", 1);
	FILE *bad = fopen(path, "wb");
	if (!bad) { CtrTest_Bail("fixture creation failed"); }
	fputs("damaged", bad);
	fclose(bad);
	strcpy(p.address, "localhost:38281");
	CTR_TEST_CHECK(APCard_Read(2, &copy) == AP_PROFILE_INVALID && !APCard_Save(2, &p), "invalid files are never treated as empty");
	APCard_Close();
	free(slotBackup);
	CheckMenu();
	return CtrTest_Summary();
}
