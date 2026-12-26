// Real Expanded race hooks and native recorder. The network boundary is a
// reader of the resulting bytes. These tests never open an upload queue.
#include <platform/archipelago_laps.c>
#include <shared/ctr_test.h>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
bool apShareAI;
static struct Driver driver;
static struct GameTracker game;
static struct AP_NavRecFileInfo info;
static int submissions;
static bool hosted, trapped, forced;
static const ctr_content_package package = {.uuid = "81234567-1234-5678-abcd-ef0111223344"};

void AP_LogLine(const char *msg) { (void)msg; }
int AP_RaceAttemptIsForcedLoss(void) { return forced; }
int AP_TrapAffectsRecordedLap(struct Driver *local) { return local == &driver && trapped; }
bool AdventureSession_HasPadHost(void) { return hosted; }
int ArchipelagoKart_Boost(int direction) { (void)direction; return 2; }
int ArchipelagoKart_SlideTurbo(int direction) { (void)direction; return 3; }
struct APOptions ArchipelagoSession_Options(void) { return (struct APOptions){.difficulty = 3}; }
int ArchipelagoVenue_Level(int source) { return source == 1 ? game.levelID : -1; }
const ctr_content_package *ap_content_plan_package(int index) { return index == 0 ? &package : NULL; }
int ap_xvenue_pin_of(int source, ap_xvenue_pin *pin)
{
	if (source != 1) { return 0; }
	strcpy(pin->lev_sha256, "34567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef12");
	return 1;
}
int ap_net_slot_name(char *name, int size) { snprintf(name, size, "Driver"); return 1; }
void AP_ContributionChange(bool *option, const char *alias) { (void)option; (void)alias; }
void AP_ContributeLap(const unsigned char *bytes, size_t size)
{
	static struct AP_NavRecNode nodes[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
	static unsigned stamps[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
	submissions++;
	CTR_TEST_CHECK_EQ(AP_NavRecFormat_Read(bytes, size, &info, nodes, stamps), AP_NAVREC_OK, "readable NAV file");
	CTR_TEST_CHECK_EQ(info.lapCount, 1, "only the flying lap");
	CTR_TEST_CHECK_EQ(info.difficultyPreset, 3, "difficulty preset");
	CTR_TEST_CHECK_EQ(info.characterId, 5, "local racer");
	CTR_TEST_CHECK(info.levelId >= 0 && info.levelId < 18, "legacy file slot");
}

static void Start(void)
{
	APLaps_Restart();
	driver = (struct Driver){.actionsFlagSet = ACTION_TOUCH_GROUND};
	game.gameMode1 = hosted ? ADVENTURE_MODE : TIME_TRIAL;
	game.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	game.numPlyrCurrGame = 1;
	game.drivers[0] = &driver;
	data.characterIDs[0] = 5;
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	APLaps_Frame(&game);
	APLaps_Frame(&game);
}

static void Lap(void)
{
	driver.lapIndex++;
	for (int i = 0; i < 360; i++)
	{
		const double angle = i * 6.28318530718 / 360;
		driver.posCurr.x = (int)(256 * 6000 * cos(angle));
		driver.posCurr.z = (int)(256 * 6000 * sin(angle));
		driver.checkpoint.currentIndex = i / 30;
		APLaps_Frame(&game);
	}
}

static void End(void)
{
	game.gameMode1 |= END_OF_RACE;
	APLaps_Frame(&game);
	APLaps_Frame(&game);
}

int main(void)
{
	Start(); Lap(); End();
	CTR_TEST_CHECK(!s_navrecArmed && !submissions && !APLaps_Saving(), "opt-in only");
	APLaps_ChangeSharing();
	Start(); Lap(); End();
	CTR_TEST_CHECK_EQ(submissions, 0, "missing identity stays blocked");
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, true, "vram", 4);
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, false, "lev", 3);
	Start(); End();
	CTR_TEST_CHECK_EQ(submissions, 0, "standing start never shared");
	Start(); Lap(); End();
	CTR_TEST_CHECK_EQ(submissions, 1, "once per finish");
	CTR_TEST_CHECK(info.identityKind == AP_NAVREC_IDENTITY_CUSTOM && info.navRevision == 0x27123759u &&
	               !memcmp(info.trackUuid, "\x27\x12\x37\x59\x9b\x16\x62\xb3\x65\x77\xa7\x84\x89\x35\x26\x4e", 16),
	               "Solo UUID and LEV revision");
	CTR_TEST_CHECK(!strcmp(info.driverName, "Anonymous"), "offline identity");
	trapped = true;
	Start(); Lap(); End();
	trapped = false;
	forced = true;
	Start(); Lap(); End();
	forced = false;
	Start(); Lap(); APLaps_Restart(); End();
	Start(); Lap(); APLaps_LeaveTrack(); End();
	Start(); Lap(); End();
	Start(); Lap(); APLaps_ChangeSharing(); End();
	CTR_TEST_CHECK(!s_navrecArmed && submissions == 1, "trap, forced loss, restart and consent withdrawal discard laps");
	hosted = true;
	APLaps_ChangeSharing();
	Start(); Lap(); End();
	CTR_TEST_CHECK_EQ(submissions, 2, "room package captured once");
	CTR_TEST_CHECK(info.trackUuid[0] == 0x81 && info.navRevision == 0x34567890u &&
	               !strcmp(info.driverName, "Driver"), "bound package, exact mode and slot");
	Start(); Lap();
	game.gameMode1 |= PAUSE_ALL;
	APLaps_Frame(&game);
	CTR_TEST_CHECK_EQ(s_navrecCurSamples, 360, "pause cannot lengthen a lap");
	game.gameMode1 &= ~PAUSE_ALL;
	driver.const_Accel_ClassStat++;
	End();
	Start(); Lap();
	AP_NavRec_NoteBoostGrant(AP_NAVREC_GRANT_RESERVES);
	APLaps_Frame(&game);
	End();
	CTR_TEST_CHECK_EQ(submissions, 2, "changed stats or a reserve grant spoil a lap");
	APLaps_ChangeSharing();
	APLaps_Frame(&game);
	return CtrTest_Summary();
}
