// Finding the room's custom venue among the installed tracks. The plan policy
// and file verifier are doubles: tools/test-expanded-venue.c in the AP checkout
// covers those.
#include <shared/ctr_test_scratch.h>
#include <platform/custom-tracks/native_track_registry.c>
#include <game/adventure-rules/ArchipelagoVenue.c>

enum { TEST_SOURCE = 6, RELIC_SOURCE = 7, SPLIT_MAIN = 8, SPLIT_RELIC = 9 };
static uint64_t s_epoch = 5;
static bool s_planOk = true;
static const char *s_exactLev;
static const char *s_disabled;
static int s_fileChecks;
static bool s_arcade = true, s_letters, s_relic;
int NativeTrackLibrary_AllowsDetectedMode(const struct NativeTrackMetadata *track, unsigned int mode)
{
	return track && (mode == NATIVE_TRACK_DETECTED_ARCADE ? s_arcade : mode == NATIVE_TRACK_DETECTED_CTR ? s_letters : s_relic);
}
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return s_epoch; }
uint64_t ap_content_plan_room_identity(void) { return 77; }
int NativeTrackLibrary_IsEnabled(const struct NativeTrackMetadata *track) { return s_disabled == NULL || strcmp(track->identity, s_disabled) != 0; }
int ap_xvenue_plan_supported(char *why, size_t size)
{
	if (!s_planOk) { snprintf(why, size, "policy"); }
	return s_planOk;
}
static unsigned s_uses[AP_XVENUE_SOURCES];
unsigned ap_xvenue_uses(int source) { return s_uses[source]; }
unsigned ap_xvenue_file_uses(int source) { return s_uses[source]; }
const char *ap_xvenue_title(int source) { return source == AP_XVENUE_CORTEX ? "Cortex Vortex" : "Venue"; }
int ap_xvenue_pin_of(int source, ap_xvenue_pin *pin)
{
	*pin = (ap_xvenue_pin){.source = source, .room_identity = 77, .plan_epoch = s_epoch,
	                       .lev_bytes = (source == AP_XVENUE_CORTEX || source == SPLIT_MAIN) ? 6 : 4, .vrm_bytes = 4};
	return 1;
}
int ap_xvenue_check_files(const ap_xvenue_pin *pin, const char *lev, const char *vrm, char *why, size_t size)
{
	(void)vrm;
	s_fileChecks++;
	if (pin->source == AP_XVENUE_CORTEX || pin->source == SPLIT_MAIN) { return 1; }
	const bool exact = s_exactLev != NULL && strcmp(lev, s_exactLev) == 0;
	if (!exact) { snprintf(why, size, "edition"); }
	return exact;
}
int ap_xvenue_check_bytes(const ap_xvenue_pin *pin, int role, const void *data, size_t bytes)
{
	if (pin->source == AP_XVENUE_CORTEX && role == AP_XVENUE_LEV) { return bytes == 6 && memcmp(data, "longer", 6) == 0; }
	return bytes == 4 && memcmp(data, role == AP_XVENUE_VRM ? "vrm!" : "lev!", 4) == 0;
}

int ap_xvenue_fallback_music(int source, int oxide_final) { return source * 2 + oxide_final; }
int ap_xvenue_offline_music(const char *key) { return (int)strlen(key); }

static void WriteFile(const char *path, const char *text)
{
	FILE *file = fopen(path, "wb");
	if (file == NULL || fputs(text, file) < 0 || fclose(file) != 0) { CtrTest_Bail("could not write a fixture"); }
}

int main(void)
{
	char directory[1024], good[1100], other[1100], longer[1100];
	CtrTestScratch_Open(directory, sizeof(directory), "test-ap-venue", NULL);
	snprintf(good, sizeof(good), "%sgood", directory);
	snprintf(other, sizeof(other), "%sother", directory);
	snprintf(longer, sizeof(longer), "%slonger", directory);
	WriteFile(good, "lev!");
	WriteFile(other, "old!");
	WriteFile(longer, "longer");

	struct NativeTrackRegistry *registry = NativeTrackRegistry_Create();
	// The first two share the wanted title; only the third is the edition.
	const struct NativeTrackMetadata tracks[] = {
	    {.identity = "local:a", .title = "Venue", .levPath = longer, .vrmPath = other},
	    {.identity = "local:b", .title = "Venue", .levPath = other, .vrmPath = other},
	    {.identity = "local:c", .title = "Renamed", .levPath = good, .vrmPath = other},
	    {.identity = "local:d", .title = "Copy", .levPath = good, .vrmPath = other},
	};
	int levels[4];
	for (int i = 0; i < 4; i++)
	{
		if (registry == NULL || !NativeTrackRegistry_Add(registry, &tracks[i], &levels[i])) { CtrTest_Bail("could not register a track"); }
	}

	CTR_TEST_SECTION("resolving the exact edition");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), -1, "nothing is open before a resolve");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(-1, false, "lev!", 4), "the empty state loads nothing");
	s_exactLev = good;
	s_uses[TEST_SOURCE] = AP_XVENUE_RACE;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "an installed exact edition is found");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), levels[2], "by its files, whatever its title, and the first copy wins");
	CTR_TEST_CHECK_EQ(s_fileChecks, 2, "a file of another size is not hashed");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE + 1), -1, "another source does not lead there");
	CTR_TEST_CHECK(ArchipelagoVenue_Error()[0] == '\0', "success leaves no error");

	CTR_TEST_SECTION("loading it");
	CTR_TEST_CHECK(ArchipelagoVenue_LoadAllowed(levels[2], false, "lev!", 4) && ArchipelagoVenue_LoadAllowed(levels[2], true, "vrm!", 4),
	               "the verified bytes load");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[2], false, "old!", 4), "a file replaced after the resolve does not");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[2], true, "lev!", 4), "the roles are not interchangeable");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[3], false, "lev!", 4), "no other custom level loads");
	s_epoch++;
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), -1, "a changed plan closes the pad");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[2], false, "lev!", 4), "a stale plan cannot load the old venue");

	CTR_TEST_SECTION("refusals");
	s_arcade = false;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry), "an exact file match still needs Expanded's Arcade detection");
	s_arcade = true;
	s_disabled = "local:c";
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "a second copy can serve");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), levels[3], "when the first is disabled");
	s_disabled = NULL;
	s_exactLev = NULL;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry) && strcmp(ArchipelagoVenue_Error(), "Venue: edition.") == 0, "only other editions refuse with the reason");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), -1, "and leave no earlier venue open");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[3], false, "lev!", 4), "nor loadable");
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(NULL) && ArchipelagoVenue_Error()[0] != '\0', "an empty library refuses");
	s_exactLev = good;
	s_planOk = false;
	s_fileChecks = 0;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry) && s_fileChecks == 0, "an unsupported plan never reaches the files");
	s_planOk = true;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "a good plan resolves again");
	ArchipelagoVenue_Reset();
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), -1, "closing AP closes the venue");

	CTR_TEST_SECTION("the Final Challenge's own track");
	s_uses[AP_XVENUE_CORTEX] = AP_XVENUE_RACE;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "a room can have a custom track and Cortex Vortex");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(TEST_SOURCE), levels[2], "the first keeps its files");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_Level(AP_XVENUE_CORTEX), levels[0], "Cortex Vortex gets its own");
	CTR_TEST_CHECK(ArchipelagoVenue_LoadAllowed(levels[0], false, "longer", 6) && ArchipelagoVenue_LoadAllowed(levels[2], false, "lev!", 4), "both load");
	CTR_TEST_CHECK(!ArchipelagoVenue_LoadAllowed(levels[0], false, "lev!", 4) && !ArchipelagoVenue_LoadAllowed(levels[2], false, "longer", 6),
	               "but never as each other");
	int count;
	s_disabled = "local:a";
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Missing(&count)[0] == AP_XVENUE_CORTEX && count == 1, "a missing track is known");
	CTR_TEST_CHECK(strcmp(ArchipelagoVenue_Error(), "Cortex Vortex is not installed.") == 0, "and named");
	s_exactLev = NULL;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry), "all required tracks are checked");
	const int *missing = ArchipelagoVenue_Missing(&count);
	CTR_TEST_CHECK(count == 2 && missing[0] == TEST_SOURCE && missing[1] == AP_XVENUE_CORTEX, "both missing sources retained in order");
	CTR_TEST_CHECK(strcmp(ArchipelagoVenue_Error(), "Venue: edition. 1 more missing.") == 0, "after the first one's reason");
	s_disabled = NULL;
	s_exactLev = good;

	CTR_TEST_SECTION("what a track is raced for");
	s_uses[RELIC_SOURCE] = AP_XVENUE_RELIC;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Missing(&count)[0] == RELIC_SOURCE && count == 1, "a Relic Race needs Relic detection");
	s_relic = true;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Level(RELIC_SOURCE) == levels[2], "one installed track can serve two sources");
	s_uses[TEST_SOURCE] = AP_XVENUE_RACE | AP_XVENUE_LETTERS;
	CTR_TEST_CHECK(!ArchipelagoVenue_Resolve(registry), "a CTR Challenge needs CTR detection");
	s_letters = true;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "and then opens");
	s_arcade = false;
	s_uses[TEST_SOURCE] = s_uses[AP_XVENUE_CORTEX] = 0;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Level(TEST_SOURCE) == -1, "a Relic Race needs no computer racers");

	CTR_TEST_SECTION("music");
	s_arcade = true;
	memset(s_uses, 0, sizeof(s_uses));
	s_uses[RELIC_SOURCE] = AP_XVENUE_RELIC;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry), "a room with a package's Relic Race");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_FallbackMusic(levels[2], false), RELIC_SOURCE * 2, "a raced track is asked for by its source");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_FallbackMusic(levels[2], true), RELIC_SOURCE * 2 + 1, "with the Final Challenge");
	CTR_TEST_CHECK(ArchipelagoVenue_FallbackMusic(levels[0], false) == -1 && ArchipelagoVenue_FallbackMusic(3, false) == -1 &&
	               ArchipelagoVenue_FallbackMusic(-1, false) == -1, "no other level gets one from the room");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_PairedSong(levels[2]), -1, "a level never borrows from itself");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_OfflineMusic("abc"), 3, "outside a room the identity decides");
	s_uses[RELIC_SOURCE] = 0;
	s_uses[SPLIT_RELIC] = AP_XVENUE_RELIC;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_PairedSong(levels[2]) == levels[0],
	               "a separate Relic Race can use its own package's main song");
	CTR_TEST_CHECK(ArchipelagoVenue_Level(SPLIT_MAIN) == -1 && ArchipelagoVenue_PairedSong(levels[0]) == -1,
	               "song lookup does not unlock the main track or reverse the mapping");
	s_disabled = "local:a";
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_PairedSong(levels[2]) == -1,
	               "an unavailable main track never blocks the Relic Race");
	s_disabled = NULL;
	s_uses[SPLIT_MAIN] = AP_XVENUE_RACE;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_PairedSong(levels[2]) == levels[0],
	               "when both are raced the main song still applies");
	s_epoch++;
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_PairedSong(levels[2]), -1, "no song from a stale plan");
	s_uses[SPLIT_MAIN] = s_uses[SPLIT_RELIC] = 0;
	s_uses[AP_XVENUE_CORTEX_RELIC] = AP_XVENUE_RELIC;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Level(AP_XVENUE_CORTEX_RELIC) == levels[2], "Cortex Vortex as a Relic Race alone");
	CTR_TEST_CHECK(ArchipelagoVenue_Level(AP_XVENUE_CORTEX) == -1 && !ArchipelagoVenue_LoadAllowed(levels[0], false, "longer", 6),
	               "does not open its main track");
	CTR_TEST_CHECK_EQ(ArchipelagoVenue_PairedSong(levels[2]), levels[0], "but may take its song");
	CTR_TEST_CHECK(ArchipelagoVenue_PairedSong(levels[0]) == -1 && ArchipelagoVenue_PairedSong(levels[1]) == -1 && ArchipelagoVenue_PairedSong(-1) == -1,
	               "and no other level may");
	s_disabled = "local:a";
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_Missing(&count) && count == 0 && ArchipelagoVenue_PairedSong(levels[2]) == -1,
	               "a main track that is not installed is no refusal");
	s_disabled = NULL;
	s_uses[AP_XVENUE_CORTEX] = AP_XVENUE_RACE;
	CTR_TEST_CHECK(ArchipelagoVenue_Resolve(registry) && ArchipelagoVenue_PairedSong(levels[2]) == levels[0], "both races in one room share the song");
	s_epoch++;
	CTR_TEST_CHECK(ArchipelagoVenue_PairedSong(levels[2]) == -1 && ArchipelagoVenue_FallbackMusic(levels[2], false) == -1, "a changed plan ends both");

	NativeTrackRegistry_Destroy(registry);
	SDL_RemovePath(good);
	SDL_RemovePath(other);
	SDL_RemovePath(longer);
	CtrTestScratch_Remove("test-ap-venue", NULL);
	return CtrTest_Summary();
}
