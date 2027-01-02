// Real Expanded race hooks and native recorder. The network boundary is a
// reader of the resulting bytes. These tests never open an upload queue.
#include <platform/archipelago_laps.c>
#include <shared/ctr_test.h>
#include <dirent.h>
#include <unistd.h>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
bool apShareAI;
static struct Driver driver;
static struct GameTracker game;
static struct AP_NavRecFileInfo info;
static int submissions;
static bool hosted, trapped, forced;
static bool hidden;
bool APCard_StreamMode(void) { return hidden; }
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
static char credit[64];
static char confirmed[64];
void AP_ContributionChange(bool *option, const char *alias) { (void)option; snprintf(credit, sizeof(credit), "%s", alias); }
enum APLapCredit AP_ContributionCredit(const char *alias)
{
	if (!apShareAI) { return AP_LAP_CREDIT_OFF; }
	if (!strcmp(confirmed, "Anonymous")) { return AP_LAP_CREDIT_ANONYMOUS; }
	return !*alias || !strcmp(alias, confirmed) ? AP_LAP_CREDIT_NAMED : AP_LAP_CREDIT_OLD;
}
const char *AP_ContributionLapStatus(const char *alias) { return AP_ContributionCredit(alias) == AP_LAP_CREDIT_OLD ? "OLD" : "OK"; }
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

static void Settings(const char *text)
{
	FILE *file = fopen(AP_LAP_SETTINGS, "wb");
	CTR_TEST_CHECK(file && fputs(text, file) >= 0 && !fclose(file), "settings written");
	// A new process starts with nothing in memory.
	s_save = false;
	*s_driver = '\0';
	APLaps_Init();
}

static int Recordings(void)
{
	int count = 0;
	DIR *dir = opendir(AP_NAVREC_DIR);
	for (struct dirent *entry; dir && (entry = readdir(dir));) { count += strstr(entry->d_name, ".navlap") != NULL; }
	if (dir) { closedir(dir); }
	return count;
}

// Drive one race and compare the name in the new file on disk.
static void Recorded(const char *name, const char *what)
{
	static struct AP_NavRecNode nodes[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
	static unsigned stamps[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
	static unsigned char bytes[1 << 20];
	static struct AP_NavRecFileInfo saved;
	char path[128], raw[AP_NAVREC_NAME_FIELD] = "";
	const int before = Recordings();
	Start(); Lap(); End();
	CTR_TEST_CHECK_EQ(Recordings(), before + 1, "one new recording");
	AP_NavRec_PathForIndex(s_navrecIndexLevel, s_navrecIndexHighest, path, sizeof(path));
	FILE *file = fopen(path, "rb");
	const size_t size = file ? fread(bytes, 1, sizeof(bytes), file) : 0;
	if (file) { fclose(file); }
	memset(&saved, 0, sizeof(saved));
	CTR_TEST_CHECK_EQ(AP_NavRecFormat_Read(bytes, size, &saved, nodes, stamps), AP_NAVREC_OK, "readable recording");
	CTR_TEST_CHECK(!strcmp(saved.driverName, name), what);
	// The reader sanitizes too, so check what is really stored.
	memcpy(raw, name, strlen(name));
	CTR_TEST_CHECK(size > 0x30 + sizeof(raw) && !memcmp(bytes + 0x30, raw, sizeof(raw)), "sanitized before writing");
}

// Saving to this disk only. Nothing here may reach the sharing queue.
static void DriverName(void)
{
	char folder[] = "/tmp/ctr-laps-XXXXXX", text[128] = "";
	CTR_TEST_CHECK(mkdtemp(folder) && !chdir(folder), "own folder");
	const int shared = submissions;
	apShareAI = false;
	APLaps_Init();
	CTR_TEST_CHECK(!APLaps_Saving() && !AP_NavRecWanted(), "saving and sharing start off");
	Start(); Lap(); End();
	CTR_TEST_CHECK(access(AP_NAVREC_DIR, F_OK) != 0, "nothing written before opting in");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(APLaps_Saving() && !apShareAI, "saving does not turn on sharing");
	Recorded("Driver", "blank name uses the slot");
	CTR_TEST_CHECK(strstr(APLaps_Status(), "slot name") && !strstr(APLaps_Status(), "Driver"), "status keeps the slot private");
	hosted = false;
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, true, "vram", 4);
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, false, "lev", 3);
	Recorded("Anonymous", "no name and no slot");
	hosted = true;
	APLaps_LeaveTrack();

	Settings("nav_record=1\nnav_driver_name=Lap Star\n");
	Recorded("Lap Star", "override wins over the slot");
	CTR_TEST_CHECK(strstr(APLaps_Status(), "custom driver") && !strstr(APLaps_Status(), "Lap Star"), "status keeps the override private");
	APLaps_ToggleSave();
	const int before = Recordings();
	Start(); Lap(); End();
	CTR_TEST_CHECK(!APLaps_Saving() && Recordings() == before, "off writes nothing");
	FILE *file = fopen(AP_LAP_SETTINGS, "rb");
	CTR_TEST_CHECK(file && fread(text, 1, sizeof(text) - 1, file) && !strcmp(text, "nav_record=0\nnav_driver_name=Lap Star\n"), "name kept when turned off");
	if (file) { fclose(file); }
	// Edited while the game runs, then turned on: the edit survives.
	file = fopen(AP_LAP_SETTINGS, "wb");
	CTR_TEST_CHECK(file && fputs("nav_record=0\nnav_driver_name=Second\n", file) >= 0 && !fclose(file), "edited");
	APLaps_ToggleSave();
	Recorded("Second", "edit kept by the toggle");
	hosted = false;
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, true, "vram", 4);
	APLaps_TrackFile(NATIVE_TRACK_CUSTOM_ID_BASE, false, "lev", 3);
	Recorded("Second", "override without a room");
	hosted = true;
	APLaps_LeaveTrack();

	Settings("nav_record = 1\r\nnav_driver_name =  A\tB\x1b\xc3\xa9~C  \r\n");
	Recorded("AB~C", "Windows line ends, control and UTF-8 bytes");
	CTR_TEST_CHECK(!strstr(APLaps_Status(), "AB"), "player text never reaches the menu");
	Settings("nav_record=1\nnav_driver_name=1234567890123456789012345678901234567890\n");
	Recorded("123456789012345678901234", "24 characters");
	CTR_TEST_CHECK(strstr(APLaps_Status(), "Sharing is separate.") != NULL, "longest name fits the status");
	Settings("nav_record=1\nnav_driver_name= \t \n");
	Recorded("Driver", "only spaces uses the slot");
	Settings("nav_record=1\n");
	Recorded("Driver", "Alpha5 settings still work");

	static const char *const off[] = {"", "nav_record=0\n", "nav_record=yes\n", "nav_record=11\n", "nav_driver_name=nav_record=1\n", "nav_driver_name=X\n"};
	for (size_t i = 0; i < len(off); i++)
	{
		Settings(off[i]);
		CTR_TEST_CHECK(!APLaps_Saving() && !AP_NavRecWanted(), "only nav_record=1 turns saving on");
	}
	CTR_TEST_CHECK_EQ(submissions, shared, "local saving never shares");

	// The consent dialog offers the same name. Without one there is no credit.
	Settings("nav_driver_name=Lap Star\n");
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!strcmp(credit, "Lap Star"), "credit uses the override");
	APLaps_ChangeSharing();
	hidden = true;
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!*credit, "hidden room never offers the custom name as public credit");
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!unlink(AP_LAP_SETTINGS), "remove the temporary settings fixture");
	APLaps_Init();
	CTR_TEST_CHECK(!APLaps_Saving() && !strcmp(HostLapName(), "Driver"), "missing file clears stale recording name");
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!*credit, "hidden room never offers the slot as public credit");
	APLaps_ChangeSharing();
	hidden = false;
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!strcmp(credit, "Driver"), "visible room may offer the slot for credit");
	APLaps_ChangeSharing();
	Settings("");
	hosted = false;
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!*credit, "Anonymous is not offered as credit");
	APLaps_ChangeSharing();
	APLaps_Frame(&game);
	CTR_TEST_CHECK(!apShareAI && !s_navrecArmed, "off again");
}

static bool FileIs(const char *expected)
{
	static char text[8192];
	FILE *file = fopen(AP_LAP_SETTINGS, "rb");
	const size_t size = file ? fread(text, 1, sizeof(text), file) : 0;
	if (file) { fclose(file); }
	return size == strlen(expected) && !memcmp(text, expected, size);
}

// The toggle changes one line. A file it cannot read whole stays untouched.
static void SettingsFile(void)
{
	static char text[8192], after[8192], note[4000];
	memset(note, 'x', 300);
	note[300] = '\0';
	snprintf(text, sizeof(text), "nav_record=1\n# %s\nnav_driver_name=Lap Star\n", note);
	Settings(text);
	CTR_TEST_CHECK(APLaps_Saving() && !strcmp(HostLapName(), "Lap Star"), "a 300 character comment does not hide the name");
	APLaps_ToggleSave();
	snprintf(after, sizeof(after), "nav_record=0\n# %s\nnav_driver_name=Lap Star\n", note);
	CTR_TEST_CHECK(!APLaps_Saving() && FileIs(after), "comment and name survive the toggle");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(APLaps_Saving() && FileIs(text), "and turning it on again");

	Settings("; mine\r\nnav_driver_name = Lap Star\r\n nav_record = 0\r\nother=1\r\nnav_record=0\r\nlast");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(FileIs("; mine\r\nnav_driver_name = Lap Star\r\nnav_record=1\r\nother=1\r\nlast\n"), "unknown lines, order and line ends kept");
	APLaps_Init();
	CTR_TEST_CHECK(APLaps_Saving() && !strcmp(HostLapName(), "Lap Star"), "and read back");
	Settings("nav_record=0\n");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(FileIs("nav_record=1\nnav_driver_name=\n"), "an Alpha5 file gains the empty name setting");
	Settings("nav_driver_name=Lap Star");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(APLaps_Saving() && FileIs("nav_driver_name=Lap Star\nnav_record=1\n"), "missing setting added after an unfinished line");

	memset(note, 'x', 3000);
	note[3000] = '\0';
	snprintf(text, sizeof(text), "nav_record=1\n# %s\nnav_driver_name=Lap Star\n", note);
	Settings(text);
	CTR_TEST_CHECK(!APLaps_Saving(), "an unreadable file leaves recording off");
	CTR_TEST_CHECK(strstr(APLaps_Status(), "record.ini") != NULL, "and says which file");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(!APLaps_Saving() && FileIs(text), "the toggle neither records nor rewrites it");
	hidden = false;
	hosted = true;
	snprintf(credit, sizeof(credit), "unset");
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!*credit, "the slot is not offered as credit while a nickname may be unread");
	snprintf(confirmed, sizeof(confirmed), "Lap Star");
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "NAMED"), "an unread name is not called a mismatch");
	APLaps_ChangeSharing();
	// Damaged while recording: off still works, the file stays.
	Settings("nav_record=1\nnav_driver_name=Lap Star\n");
	FILE *file = fopen(AP_LAP_SETTINGS, "wb");
	CTR_TEST_CHECK(APLaps_Saving() && file && fputs(text, file) >= 0 && !fclose(file), "damaged during play");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(!APLaps_Saving() && FileIs(text), "recording stops without a rewrite");
	CTR_TEST_CHECK(!unlink(AP_LAP_SETTINGS), "file removed");
	APLaps_ToggleSave();
	CTR_TEST_CHECK(APLaps_Saving() && FileIs("nav_record=1\nnav_driver_name=\n"), "removing the file recovers");
	APLaps_ToggleSave();
}

// The sharing row tells the kinds of credit apart and never prints a name.
static void SharingCredit(void)
{
	hosted = true;
	hidden = false;
	Settings("");
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "OFF"), "sharing is off");
	APLaps_ChangeSharing();
	snprintf(confirmed, sizeof(confirmed), "Driver");
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "NAMED") && !strcmp(APLaps_SharingStatus(), "OK"), "slot credit is current");
	Settings("nav_driver_name=Lap Star\n");
	for (int i = 0; i < 2; i++)
	{
		hidden = i;
		CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "OLD NAME") && !strcmp(APLaps_SharingStatus(), "OLD"), "a new nickname shows the old credit, also while hidden");
	}
	CTR_TEST_CHECK(apShareAI && !strcmp(confirmed, "Driver"), "looking changes no consent");
	hidden = false;
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "OFF"), "first press turns sharing off");
	APLaps_ChangeSharing();
	CTR_TEST_CHECK(!strcmp(credit, "Lap Star"), "second press asks with the new name");
	snprintf(confirmed, sizeof(confirmed), "Lap Star");
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "NAMED"), "confirmed name is current");
	snprintf(confirmed, sizeof(confirmed), "Driver");
	Settings("");
	hosted = false;
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "NAMED"), "without a room there is no name to compare");
	snprintf(confirmed, sizeof(confirmed), "Anonymous");
	Settings("nav_driver_name=Lap Star\n");
	CTR_TEST_CHECK(!strcmp(APLaps_SharingValue(), "ANONYMOUS") && !strcmp(APLaps_SharingStatus(), "OK"), "a nickname leaves anonymous credit alone");
	APLaps_ChangeSharing();
	Settings("");
	APLaps_Restart();
	APLaps_Frame(&game);
	CTR_TEST_CHECK(!apShareAI && !s_navrecArmed, "off at the end");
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
	DriverName();
	SettingsFile();
	SharingCredit();
	return CtrTest_Summary();
}
