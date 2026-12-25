// Local saves on disk must survive AP sessions, with autosave on or off.
#define TEST_AUTOSAVE_REAL_RULES
#define main autosave_upstream_main
#include "../test_autosave_card.c"
#undef main
#include "../adventure-rules/retail_fixture.h"
#include <game/adventure-rules/AdventureRules.c>
#include <game/TrackIdentity.c>
#include <platform/adventure-rules/native_adventure_rules_storage.c>

static int session;
void *AdventureSession_State(void) { return &session; }
int AdventureSession_StateSize(void) { return sizeof(session); }
bool AdventureSession_HasPadHost(void) { return false; }
int NativeReplayScheduler_IsCapturing(void) { return 0; }
int OtherFX_Play(u32 soundID, int flags) { (void)soundID; (void)flags; return 0; }
void RECTMENU_Show(struct RectMenu *menu) { (void)menu; }

enum { CUSTOM_SLOT = 2 };

// The raw files, trailers included. One spare byte each shows a file that grew.
struct DiskImage
{
	u8 card[MEMCARD_PROFILE_BYTES + 1];
	int cardSize;
	u8 rules[NATIVE_ADVENTURE_RULES_TOML_MAX_SIZE + 1];
	int rulesSize;
};

static void ReadDisk(struct DiskImage *image)
{
	memset(image, 0, sizeof(*image));
	if (NativeMemcard_ReadFile("bu00:BASCUS-94426-SLOTS", image->card, sizeof(image->card), &image->cardSize) != NATIVE_MEMCARD_OK ||
	    NativeMemcard_ReadFile("BASCUS-94426-ADVENTURE3.toml", image->rules, sizeof(image->rules), &image->rulesSize) != NATIVE_MEMCARD_OK)
	{
		CtrTest_Bail("cannot read the local files back");
	}
}

static bool DiskIs(const struct DiskImage *expected)
{
	static struct DiskImage now;
	ReadDisk(&now);
	return memcmp(&now, expected, sizeof(now)) == 0;
}

static bool RulesFileIs(const struct DiskImage *expected)
{
	static struct DiskImage now;
	ReadDisk(&now);
	return now.rulesSize == expected->rulesSize && memcmp(now.rules, expected->rules, sizeof(now.rules)) == 0;
}

static u32 RewardsOnDisk(void) { return OnDisk().profile.advProgress[PLAYED_SLOT].rewards[0]; }

// What Select opens in a hub, then the player picking the slot in play.
static void StartManualSave(void)
{
	SelectProfile_ShowSaveMenu(false);
	*SelectProfile_AllProfiles_Mode() = SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE;
	*SelectProfile_AllProfiles_ExitToPrevious() = 0;
	sdata->memcardAction = SELECT_PROFILE_ACTION_SAVE;
	CTR_TEST_CHECK(SelectProfile_SaveAdvProfile(PLAYED_SLOT), "a manual save starts");
}

static void FinishManualSave(void)
{
	struct RectMenu menu = {.rowSelected = PLAYED_SLOT};
	CTR_TEST_CHECK_EQ(RefreshCard_WriteStatus(), CARD_WRITE_DONE, "the manual save completes");
	RefreshCard_StopMemcardAction();
	SelectProfile_FinalizeAdventure(&menu);
	Run();
}

// Try to enter AP at every step of a write that is really queued.
static void FinishPendingSave(void)
{
	int steps = 0;
	bool blocked = true;
	while (steps < 20 && (Autosave_IsWriting() || RefreshCard_WriteStatus() == CARD_WRITE_PENDING))
	{
		if (APCard_Open())
		{
			blocked = false;
			APCard_Close();
		}
		Autosave_Update(&game);
		RefreshCard_Entry();
		steps++;
	}
	CTR_TEST_CHECK(steps > 0 && blocked, "AP stays closed until the local write ends");
	CTR_TEST_CHECK_EQ(RefreshCard_WriteStatus(), CARD_WRITE_DONE, "the local write succeeds");
}

static void VisitAP(const struct DiskImage *before, bool firstVisit)
{
	const struct AdvProgress progress = sdata->advProgress;
	const int slot = sdata->advProfileIndex;
	const bool localAutosave = g_config.autosave;
	const bool opened = APCard_Open();
	CTR_TEST_CHECK(opened, "AP opens over a loaded Adventure");
	if (!opened) { return; }
	CTR_TEST_CHECK(!g_config.autosave && g_config.arcadeDriftBoosts == 3, "the AP rules suspend local gameplay settings");
	CTR_TEST_CHECK(sdata->profilesFile == CARD_PROFILES_UNKNOWN, "AP does not inherit the local card's loaded state");
	if (firstVisit)
	{
		struct APProfile p = {.room = 456, .player = "Pilot", .address = "localhost:38281", .hub = N_SANITY_BEACH};
		CTR_TEST_CHECK(APCard_Save(0, &p), "the AP profile saves");
	}
	struct APProfile copy;
	CTR_TEST_CHECK(APCard_Read(0, &copy) == AP_PROFILE_SAVED && copy.room == 456, "the AP profile is there");

	// On the first visit, stress the guard even if the config default changes.
	if (firstVisit) { g_config.autosave = true; }
	sdata->profilesFile = CARD_PROFILES_LOADED;
	sdata->advProfileIndex = 0;
	Card()->profile.advProgress[0].characterID = 5;
	sdata->advProgress.rewards[0] = 4;
	sdata->ghostAction = true;
	sdata->cupWinsBeingSaved[0] = 123;
	game.levelID = GLACIER_PARK;
	Autosave_EnterHub();
	CTR_TEST_CHECK(!sdata->autosave.enteredHub, "an AP hub requests no autosave");
	Autosave_Update(&game);
	CTR_TEST_CHECK(!Autosave_IsWriting(), "an AP hub starts no autosave");
	CTR_TEST_CHECK(WinCup(), "an AP cup shows no local save prompt");
	CTR_TEST_CHECK(!Autosave_IsWriting() && sdata->mcStart == 2, "an AP cup starts no autosave");
	CTR_TEST_CHECK(!NativeMemcard_FileExists("bu00:BASCUS-94426-SLOTS"), "no ordinary card appears in the AP folder");

	APCard_Close();
	CTR_TEST_CHECK(g_config.autosave == localAutosave && g_config.arcadeDriftBoosts == 5, "local gameplay settings return after AP");
	game.levelID = N_SANITY_BEACH;
	CTR_TEST_CHECK(sdata->profilesFile == CARD_PROFILES_LOADED && sdata->advProfileIndex == slot &&
	               memcmp(&progress, &sdata->advProgress, sizeof(progress)) == 0, "the local Adventure is back in memory");
	CTR_TEST_CHECK(!Bit(sdata->gameSave.progress.unlocks, CUP) && !sdata->ghostAction && !sdata->cupWinsBeingSaved[0],
	               "no AP cup or ghost state leaks out");
	CTR_TEST_CHECK(!sdata->autosave.enteredHub && !Autosave_IsWriting(), "no autosave is left over");
	CTR_TEST_CHECK(DiskIs(before), "leaving AP changes no local file");
	Run();
	CTR_TEST_CHECK(DiskIs(before), "nor does a later tick");
}

static void TestPreference(bool enabled, const struct AdventureRules *rules)
{
	static struct DiskImage before;
	struct AdventureSaveRecord record = {0}, restored;
	struct AdventureRules loaded;
	g_config.autosave = enabled;
	g_config.arcadeDriftBoosts = 5;
	CTR_TEST_SECTION(enabled ? "Autosave on" : "Autosave off");

	CTR_TEST_CHECK(NativeAdventureRulesStorage_Save(CUSTOM_SLOT, rules, &record.rulesDigest) == NATIVE_ADVENTURE_RULES_OK, "custom rules save");
	NativeAdventureRulesStorage_Finish(CUSTOM_SLOT, NULL, &record.rulesDigest, true);
	NewCard();
	Card()->profile.advProgress[CUSTOM_SLOT].characterID = 1;
	AdventureSlots_SetRecord(CUSTOM_SLOT, &record);
	CTR_TEST_CHECK(MEMCARD_Save(0, data.s_BASCUS_94426_SLOTS, NULL, (u8 *)Card(), MEMCARD_FILE_DATA_SIZE, 0) == MC_RETURN_IOE,
	               "card with extra custom slot writes");
	Boot();
	Play(PLAYED_SLOT);

	CTR_TEST_SECTION("  An ordinary save pending on the way into AP");
	sdata->advProgress.rewards[0] = 1;
	if (enabled)
	{
		Autosave_EnterHub();
		Autosave_Update(&game);
		CTR_TEST_CHECK(Autosave_IsWriting(), "the hub autosave is pending");
		FinishPendingSave();
	}
	else
	{
		StartManualSave();
		FinishPendingSave();
		FinishManualSave();
	}
	Run();
	CTR_TEST_CHECK_EQ(RewardsOnDisk(), 1, "the pending save reached the card");

	CTR_TEST_SECTION("  Enter, reconnect, and enter after a reload");
	ReadDisk(&before);
	VisitAP(&before, true);
	VisitAP(&before, false);
	Boot();
	Play(PLAYED_SLOT);
	VisitAP(&before, false);

	CTR_TEST_SECTION("  A hub autosave requested but not started before AP");
	sdata->advProgress.rewards[0] = 2;
	Autosave_EnterHub();
	const bool opened = APCard_Open();
	CTR_TEST_CHECK(opened, "a request alone does not block AP");
	if (opened)
	{
		Run();
		APCard_Close();
	}
	CTR_TEST_CHECK(DiskIs(&before), "the request does not run inside AP");
	Run();
	CTR_TEST_CHECK_EQ(RewardsOnDisk(), enabled ? 2 : 1, "back in the local hub it follows the preference");

	CTR_TEST_SECTION("  Saving by hand and by hub after AP");
	sdata->advProgress.rewards[0] = 8;
	StartManualSave();
	Run();
	FinishManualSave();
	CTR_TEST_CHECK_EQ(RewardsOnDisk(), 8, "a manual save works with either preference");
	sdata->advProgress.rewards[0] = 16;
	EnterHub();
	CTR_TEST_CHECK_EQ(RewardsOnDisk(), enabled ? 16 : 8, "a hub autosave follows the preference");

	Boot();
	CTR_TEST_CHECK(BothAdventuresOnDisk() && OnDisk().profile.advProgress[CUSTOM_SLOT].characterID == 1, "every slot survives");
	CTR_TEST_CHECK(AdventureSlots_Record(CUSTOM_SLOT, &restored) && restored.rulesDigest == record.rulesDigest, "the custom slot keeps its record");
	CTR_TEST_CHECK(RulesFileIs(&before), "the custom slot's TOML is unchanged");
	CTR_TEST_CHECK(NativeAdventureRulesStorage_Load(CUSTOM_SLOT, record.rulesDigest, &loaded) == NATIVE_ADVENTURE_RULES_OK &&
	               memcmp(rules, &loaded, sizeof(loaded)) == 0, "and still loads the same rules");
}

int main(void)
{
	char root[256];
	char apRoot[AP_CARD_PATH + sizeof("-ap040")];
	CtrTestScratch_Open(root, sizeof(root), "ap-autosave", NULL);
	NativeMemcard_SetRoot(root);
	snprintf(apRoot, sizeof(apRoot), "%s-ap040", NativeMemcard_GetRoot());
	// An interrupted run may have left files behind.
	if (NativeMemcard_RemoveRoot(apRoot) != NATIVE_MEMCARD_OK || NativeMemcard_RemoveRoot(root) != NATIVE_MEMCARD_OK)
	{
		CtrTest_Bail("cannot clear the scratch folders");
	}
	static char *strings[0x1000];
	for (int i = 0; i < (int)len(strings); i++) { strings[i] = s_text; }
	sdata->lngStrings = strings;
	sdata->ptrToMemcardBuffer1 = sdata->ptrToMemcardBuffer2 = sdata->memcardBytes;
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	game.levelID = N_SANITY_BEACH;
	strcpy(data.s_BASCUS_94426_SLOTS, "BASCUS-94426-SLOTS");
	strcpy(data.s_BASCUS_94426G_Star, "BASCUS-94426G*");
	struct RetailFixture retail;
	RetailFixture_Init(&retail);
	struct AdventureRules rules;
	AdventureRules_InitRetail(&rules, &retail.source);
	rules.cupTracks[0][0] = ROO_TUBES;

	TestPreference(false, &rules);
	TestPreference(true, &rules);

	NativeMemcard_RemoveRoot(apRoot);
	NativeMemcard_RemoveRoot(root);
	return CtrTest_Summary();
}
