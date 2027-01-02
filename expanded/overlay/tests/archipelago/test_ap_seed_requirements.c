// Standalone controller adapter test. The two file arguments are read-only
// fixtures. Use small distinct files from the checkout, no game assets.
#include <shared/ctr_test.h>
#include <platform/custom-tracks/native_track_registry.c>
#include <game/230/custom-content/APSeedRequirements.c>

static struct NativeTrackRegistry *registry;
static ctr_content_package package;
static bool bound, enabled, arcade;
static int writes;

const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return registry; }
int NativeTrackLibrary_IsEnabled(const struct NativeTrackMetadata *track)
{
	return enabled || !strcmp(track->identity, "active");
}
int NativeTrackLibrary_SetEnabled(const struct NativeTrackMetadata *track, int value)
{
	CTR_TEST_CHECK(!strcmp(track->identity, "exact") && value == 1, "only enable the verified disabled match");
	enabled = value != 0;
	++writes;
	return 1;
}
int NativeTrackLibrary_AllowsDetectedMode(const struct NativeTrackMetadata *track, unsigned int mode)
{
	return track && arcade && mode == NATIVE_TRACK_DETECTED_ARCADE;
}
const ctr_content_package *ap_content_plan_package(int index) { return bound && index < AP_CONTENT_MAX_PACKAGES ? &package : NULL; }
int ap_xvenue_pin_of(int source, ap_xvenue_pin *pin)
{
	if (!bound || source < 0) { return 0; }
	*pin = (ap_xvenue_pin){.source = source, .room_identity = 37, .lev_bytes = package.lev_bytes, .vrm_bytes = package.vrm_bytes};
	strcpy(pin->lev_sha256, package.lev_sha256);
	strcpy(pin->vrm_sha256, package.vrm_sha256);
	if (source % 2)
	{
		pin->lev_sha256[0] = 'a';
		pin->vrm_sha256[0] = 'b';
		pin->lev_bytes = 41;
		pin->vrm_bytes = 42;
	}
	return 1;
}
static unsigned uses = AP_XVENUE_RACE;
unsigned ap_xvenue_file_uses(int source) { (void)source; return uses; }
const char *ap_xvenue_title(int source) { return source == AP_XVENUE_CORTEX ? "Cortex Vortex" : package.display_name; }

static uint32_t Fixture(const char *path, char hex[65])
{
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES], bytes[65536];
	FILE *file = fopen(path, "rb");
	if (!file) { CtrTest_Bail("fixture missing"); }
	size_t count = fread(bytes, 1, sizeof bytes, file);
	if (!count || !feof(file)) { CtrTest_Bail("expected a small nonempty fixture"); }
	fclose(file);
	NativeSha256_Buffer(bytes, count, digest);
	NativeSha256_ToHex(digest, hex);
	return (uint32_t)count;
}

int main(int argc, char **argv)
{
	if (argc != 3) { CtrTest_Bail("supply two small files as arguments"); }
	package.lev_bytes = Fixture(argv[1], package.lev_sha256);
	package.vrm_bytes = Fixture(argv[2], package.vrm_sha256);
	strcpy(package.display_name, "A Track");
	strcpy(package.author, "Artist");
	strcpy(package.revision, "v2");
	bound = true;
	struct APSeedRequirement seed, empty;
	const int sources[] = {0, 1, 3, AP_XVENUE_CORTEX, AP_XVENUE_CORTEX_RELIC};
	strcpy(package.content_id, "a-track");
	strcpy(package.display_name, " ");
	strcpy(package.author, "  ");
	APSeedRequirements_Capture(sources, 1);
	CTR_TEST_CHECK(APSeedRequirements_Read(0, &seed) && !strcmp(seed.title, "a-track") && !seed.author[0], "blank labels remain reviewable");
	strcpy(package.display_name, "A Track");
	strcpy(package.author, "Artist");
	APSeedRequirements_Capture(&sources[3], 1);
	CTR_TEST_CHECK(APSeedRequirements_Read(0, &seed) && !strcmp(seed.title, "Cortex Vortex") && !seed.author[0], "the final names its own track");
	APSeedRequirements_Capture(&sources[1], 1);
	CTR_TEST_CHECK(APSeedRequirements_Read(0, &seed) && seed.relic && !seed.revision[0], "no inferred Relic revision");
	strcpy(package.relic_revision, "v2-relic");
	int full[AP_XVENUE_SOURCES];
	for (int i = 0; i < AP_XVENUE_SOURCES; ++i) { full[i] = i; }
	APSeedRequirements_Capture(full, AP_XVENUE_SOURCES);
	CTR_TEST_CHECK(APSeedRequirements_Read(AP_XVENUE_SOURCES - 1, &seed) && seed.count == AP_XVENUE_SOURCES &&
	               seed.courses == AP_CONTENT_MAX_PACKAGES + 1 && seed.relic, "maximum room retains every source including Cortex Relic");
	APSeedRequirements_Capture(NULL, 0);
	CTR_TEST_CHECK(!APSeedRequirements_Read(0, &seed), "nothing missing, nothing to show");
	const int invalid[] = {0, -1};
	APSeedRequirements_Capture(invalid, 2);
	CTR_TEST_CHECK(!APSeedRequirements_Read(0, &seed), "a malformed batch does not leave partial results");
	APSeedRequirements_Capture(sources, 5);
	bound = false;
	memset(&package, 0, sizeof package);
	CTR_TEST_CHECK(APSeedRequirements_Read(1, &seed) && !strcmp(seed.revision, "v2-relic") && seed.relic &&
	               seed.course == 1 && seed.courses == 3 && seed.count == 5, "a separate Relic edition stays with its main course");
	CTR_TEST_CHECK(seed.lev[0] == 'a' && seed.vrm[0] == 'b' && seed.levBytes == 41 && seed.vrmBytes == 42,
	               "Relic retains both of its own hashes and sizes after plan teardown");
	CTR_TEST_CHECK(APSeedRequirements_Read(2, &seed) && seed.course == 2 && seed.relic, "equal titles never merge across packages");
	CTR_TEST_CHECK(APSeedRequirements_Read(4, &seed) && seed.course == 3 && seed.relic && seed.index == 4 &&
	               !strcmp(seed.title, "Cortex Vortex"), "Cortex gets one course");
	CTR_TEST_CHECK(!APSeedRequirements_Read(-1, &empty) && !APSeedRequirements_Read(5, &empty), "invalid index refused");
	CTR_TEST_CHECK(APSeedRequirements_Read(0, &seed) && seed.room == 37 && !seed.relic && !strcmp(seed.title, "A Track") &&
	               !strcmp(seed.author, "Artist") && !strcmp(seed.revision, "v2"), "independent of discarded slot_data");
	APSeedRequirements_Reset();
	CTR_TEST_CHECK(!APSeedRequirements_Read(0, &empty), "a new join clears its predecessor");
	char source[128];
	registry = NativeTrackRegistry_Create();
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_MISSING, "missing never enables");
	struct NativeTrackMetadata track = {.identity = "wrong", .title = "A Track", .levPath = argv[1], .vrmPath = argv[1]};
	int level;
	if (!NativeTrackRegistry_Add(registry, &track, &level)) { CtrTest_Bail("bad fixture"); }
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_EDITION, "same title but wrong VRM");
	// The Relic half of the same course is not a wrong edition. Without a live room there is no such list.
	s_pending[0] = seed;
	s_pending[1] = seed;
	s_pending[1].relic = true;
	s_pending[1].vrmBytes = seed.levBytes;
	strcpy(s_pending[1].vrm, seed.lev);
	s_pendingCount = 2;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_MISSING, "the other half of a split track is installed");
	++s_pending[1].course;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_EDITION, "another course never explains a wrong edition");
	APSeedRequirements_Reset();
	track.identity = "exact";
	track.title = "Renamed";
	track.vrmPath = argv[2];
	if (!NativeTrackRegistry_Add(registry, &track, &level)) { CtrTest_Bail("bad fixture"); }
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_NO_AI, "AI detection required");
	arcade = true;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, false, source), AP_SEED_DISABLED, "renamed exact files found");
	struct APSeedRequirement changed = seed;
	changed.uses |= AP_XVENUE_LETTERS;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, false, source), AP_SEED_NO_AI, "every race of the room is needed");
	changed = seed;
	changed.uses = 0;
	arcade = false;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, false, source), AP_SEED_DISABLED, "room-supplied time crates need no native mode");
	changed.count = 0;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, false, source), AP_SEED_NO_AI, "legacy snapshots retain their mode guard");
	arcade = true;
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, false, source), AP_SEED_DISABLED, "a requirement saved by an older build still matches");
	changed.lev[0] = seed.lev[0] == '0' ? '1' : '0';
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, true, source), AP_SEED_EDITION, "LEV hash rechecked on enable");
	changed = seed;
	changed.vrm[0] = seed.vrm[0] == '0' ? '1' : '0';
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&changed, true, source), AP_SEED_EDITION, "VRM hash rechecked on enable");
	CTR_TEST_CHECK_EQ(writes, 0, "no implicit library mutation");
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_INSTALLED, "explicit enable");
	enabled = false;
	track.identity = "active";
	if (!NativeTrackRegistry_Add(registry, &track, &level)) { CtrTest_Bail("bad fixture"); }
	CTR_TEST_CHECK_EQ(APSeedRequirements_Check(&seed, true, source), AP_SEED_INSTALLED, "prefer enabled duplicate");
	CTR_TEST_CHECK_EQ(writes, 1, "leave other copies untouched");
	NativeTrackRegistry_Destroy(registry);
	registry = NULL;
	strcpy(seed.lev, g_trackSources[0].lev);
	strcpy(seed.vrm, g_trackSources[0].vrm);
	APSeedRequirements_Check(&seed, false, source);
	CTR_TEST_CHECK(strstr(source, "PROJECT SAPHI") != NULL, "known pair gets an offline Saphi reference");
	seed.vrm[0] = seed.vrm[0] == '0' ? '1' : '0';
	APSeedRequirements_Check(&seed, false, source);
	CTR_TEST_CHECK(strstr(source, "PROJECT SAPHI") == NULL, "one hash cannot establish a source");
	return CtrTest_Summary();
}
