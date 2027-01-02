// The custom tracks of a room on an Expanded host: plan policy, edition check
// and load check. Reports are synthetic, except for the bundled Cortex Vortex.
// cc -std=gnu17 -Wall -Wextra -DCTR_AP -DCTR_CUSTOM_TRACKS -I ap -I include -I . tools/test-expanded-venue.c -o /tmp/test-expanded-venue
#define _XOPEN_SOURCE 700
#ifndef CTR_AP
#define CTR_AP 1
#endif
#ifndef CTR_CUSTOM_TRACKS
#define CTR_CUSTOM_TRACKS 1
#endif
// The real reasons and derive step, with a double for reading the files.
#define CustomContentVerify_Files RealVerifyFiles
#include "platform/native_custom_content_verify.c"
#undef CustomContentVerify_Files
static struct CustomContentVerification s_report;
static int s_files_ok, s_reads;
int CustomContentVerify_Files(const char *lev, const char *vrm, struct CustomContentVerification *out, char *error, size_t size)
{
	(void)lev; (void)vrm;
	++s_reads;
	if (!s_files_ok) { snprintf(error, size, "unreadable"); return 0; }
	*out = s_report;
	return 1;
}
#include "ap/ap_expanded_venue.c"
#include <fcntl.h>

static ctr_content_pad s_pads[3], s_garage;
static ctr_content_package s_pkg[2];
static ctr_content_bosses s_bosses;
static int s_packages, s_active, s_cortex;
static uint64_t s_epoch;
int ap_content_plan_active(void) { return s_active; }
uint64_t ap_content_plan_epoch(void) { return s_active ? s_epoch : 0; }
uint64_t ap_content_plan_room_identity(void) { return s_active ? 77 : 0; }
int ap_content_plan_cortex(void) { return s_cortex; }
const ctr_content_bosses *ap_content_plan_bosses(void) { return &s_bosses; }
const ctr_content_package *ap_content_plan_package(int i) { return i >= 0 && i < s_packages ? &s_pkg[i] : NULL; }
const ctr_content_pad *ap_content_plan_pad(int id)
{
	if (id == AP_CONTENT_GARAGE_CUP_PAD) return s_garage.occupied ? &s_garage : NULL;
	return id >= 0 && id < 3 ? &s_pads[id] : NULL;
}

static int checks, failures;
static void expect(int condition, const char *name)
{
	checks++;
	if (!condition) { failures++; printf("FAIL %s\n", name); }
}

// The compiled pins against the files the client ships, sizes too: the game skips
// an installed track of another size before it reads it. Runs from the repository root.
static void bundled(int source, const char *levFile, const char *vrmFile, const char *name)
{
	char path[2][256], why[160] = "";
	const char *const files[2] = {levFile, vrmFile};
	const struct CustomContentVerification synthetic = s_report;
	const int ok = s_files_ok;
	ap_xvenue_pin pin;
	expect(ap_xvenue_pin_of(source, &pin), name);
	for (int i = 0; i < 2; ++i)
	{
		snprintf(path[i], sizeof path[i], "assets/tracks/cortex-vortex/%s", files[i]);
		FILE *file = fopen(path[i], "rb");
		long size = -1;
		if (file) { fseek(file, 0, SEEK_END); size = ftell(file); fclose(file); }
		expect(size == (long)(i ? pin.vrm_bytes : pin.lev_bytes), files[i]);
	}
	s_files_ok = RealVerifyFiles(path[0], path[1], &s_report, why, sizeof why);
	expect(s_files_ok && ap_xvenue_check_files(&pin, path[0], path[1], why, sizeof why), name);
	if (*why) printf("     %s: %s\n", name, why);
	s_report = synthetic;
	s_files_ok = ok;
}

static void room(void)
{
	int i;
	memset(s_pads, 0, sizeof s_pads); memset(&s_garage, 0, sizeof s_garage);
	memset(s_pkg, 0, sizeof s_pkg); memset(&s_bosses, 0, sizeof s_bosses);
	for (i = 0; i < 3; ++i) { s_pads[i].physical = i; s_pads[i].occupied = 1; s_pads[i].retail_id = i; s_pads[i].package_index = -1; }
	for (i = 0; i < 4; ++i) s_bosses.venue_package[i] = -1;
	s_bosses.present = 1; s_bosses.final_track = CTR_CFG_OXIDE_FINAL_OXIDE_STATION;
	// Both Oxide races start on retail Oxide Station. Zero is a valid package index.
	s_bosses.first.retail = 13; s_bosses.first.package = -1;
	s_bosses.final.leg_count = 1; s_bosses.final.legs[0] = s_bosses.first;
	s_pads[2].retail_id = -1; s_pads[2].package_index = 0; s_pads[2].laps = 3;
	s_pads[2].mode_count = 1; s_pads[2].modes[0] = AP_CONTENT_MODE_TROPHY; s_pads[2].trophy_location = 35011000;
	s_pkg[0].laps = 3; s_pkg[0].capabilities = AP_CONTENT_CAP_ARCADE;
	s_pkg[0].super_turbo_pads = AP_CONTENT_SUPER_PADS_UNSTATED;
	s_pkg[0].weapon_crates = s_pkg[0].fruit_crates = s_pkg[0].loose_fruit = AP_CONTENT_WEAPON_CRATES_UNSTATED;
	s_pkg[0].checkpoints = s_pkg[0].ai_nav = AP_CONTENT_UNSTATED;
	s_pkg[0].lev_bytes = 3; s_pkg[0].vrm_bytes = 56;
	// FIPS 180 test vectors.
	strcpy(s_pkg[0].lev_sha256, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	strcpy(s_pkg[0].vrm_sha256, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	s_packages = 1; s_active = 1; s_cortex = 0; s_epoch = 5; s_files_ok = 1;
	memset(&s_report, 0, sizeof s_report);
	s_report.loadable = 1; s_report.levBytes = 3; s_report.vrmBytes = 56;
	strcpy(s_report.levSha256, s_pkg[0].lev_sha256); strcpy(s_report.vrmSha256, s_pkg[0].vrm_sha256);
	s_report.measured.checkpoints = 35; s_report.measured.spawns = 8; s_report.measured.navPaths = 3;
	derive(&s_report);
}

// Changes one thing in an otherwise good room.
#define REFUSED(change, name) do { char why[192] = ""; room(); change; \
	expect(!ap_xvenue_plan_supported(why, sizeof why) && why[0], name); } while (0)
#define SOURCE(change, source, uses, name) do { char why[192] = ""; room(); change; \
	expect(ap_xvenue_plan_supported(why, sizeof why) && ap_xvenue_uses(source) == (uses), name); } while (0)
#define FILES_REFUSED_AT(source, setup, change, name) do { ap_xvenue_pin p; char why[192] = ""; room(); setup; \
	expect(ap_xvenue_pin_of(source, &p) && ap_xvenue_check_files(&p, "lev", "vrm", why, sizeof why), "good before: " name); change; \
	expect(!ap_xvenue_check_files(&p, "lev", "vrm", why, sizeof why) && why[0], name); } while (0)
#define FILES_REFUSED(change, name) FILES_REFUSED_AT(0, (void)0, change, name)

// Pad 1 becomes a cup whose first leg is the package.
static ctr_content_leg *leg(void)
{
	s_pads[1].cup = 1;
	for (int i = 0; i < AP_CONTENT_CUP_LEGS; ++i) { s_pads[1].legs[i].retail_id = i; s_pads[1].legs[i].package_index = -1; }
	s_pads[1].legs[0].retail_id = -1;
	s_pads[1].legs[0].package_index = 0;
	return &s_pads[1].legs[0];
}

static void relic(int separate)
{
	s_pads[2].modes[s_pads[2].mode_count++] = AP_CONTENT_MODE_RELIC;
	s_pkg[0].capabilities |= AP_CONTENT_CAP_RELIC;
	s_pkg[0].has_relic_targets = 1;
	if (!separate) return;
	s_pkg[0].has_relic_files = 1;
	s_pkg[0].relic_lev_bytes = 3; s_pkg[0].relic_vrm_bytes = 56;
	strcpy(s_pkg[0].relic_lev_sha256, s_pkg[0].vrm_sha256);
	strcpy(s_pkg[0].relic_vrm_sha256, s_pkg[0].lev_sha256);
}

static void put(const char *path, const char *text)
{
	FILE *file = fopen(path, "wb");
	expect(file && fputs(text, file) >= 0, "the test writes its file");
	if (file) fclose(file);
}

// A reconnect (#147) checks every track again. Untouched files are not read
// twice, and any touch makes them count as new.
static void reconnect(void)
{
	char dir[] = "/tmp/ctr-venue-XXXXXX", lev[64], vrm[64], next[64], why[192];
	const struct timespec settle = {2, 100000000};
	struct stat old;
	ap_xvenue_pin pin;
	if (!mkdtemp(dir)) { expect(0, "the test has a folder"); return; }
	snprintf(lev, sizeof lev, "%s/lev", dir); snprintf(vrm, sizeof vrm, "%s/vrm", dir); snprintf(next, sizeof next, "%s/next", dir);
	put(lev, "abc"); put(vrm, "defg");
	room();
	expect(ap_xvenue_pin_of(0, &pin), "the reconnect room has a track");
#define READS(count, good, name) do { s_reads = 0; \
	expect(ap_xvenue_check_files(&pin, lev, vrm, why, sizeof why) == (good) && s_reads == (count), name); } while (0)
	READS(1, 1, "the first connection reads the files");
	READS(1, 1, "files written a moment ago are read again");
	nanosleep(&settle, NULL);
	READS(1, 1, "settled files are read once more");
	READS(0, 1, "and not on the next reconnect");
	pin.lev_sha256[0] ^= 1;
	READS(0, 0, "a room with another edition still refuses them");
	pin.lev_sha256[0] ^= 1;
	s_epoch++;
	READS(0, 0, "a changed room is refused before the files matter");
	s_epoch--;
	READS(0, 1, "the unchanged room is accepted");
	const int source = pin.source;
	pin.source = AP_XVENUE_SOURCES;
	READS(0, 0, "an unknown source is refused before consulting the file cache");
	pin.source = -1;
	READS(0, 0, "an unset source cannot use the file cache");
	pin.source = source;
	stat(lev, &old);
	put(lev, "xyz");
	const struct timespec times[2] = {old.st_atim, old.st_mtim};
	expect(!utimensat(AT_FDCWD, lev, times, 0), "the test restores the time");
	READS(1, 1, "new bytes with the old size and time are read");
	nanosleep(&settle, NULL);
	READS(1, 1, "settled again");
	READS(0, 1, "and kept again");
	put(next, "defg");
	expect(!rename(next, vrm), "the test replaces the file");
	s_files_ok = 0;
	READS(1, 0, "a replaced file is read, and a bad one refused");
	s_files_ok = 1;
	remove(vrm);
	READS(1, 1, "a missing file goes to the reader, which refuses it");
	remove(lev);
	rmdir(dir);
#undef READS
}

// A6-47: one of the 18 race tracks for each room and track, the picks of 0.3.0.
static void fallback_music(void)
{
	int seen[18] = {0}, distinct = 0, i;
	room();
	relic(1);
	strcpy(s_pkg[0].id, "package/track-a/1.0.0");
	s_cortex = 1;
	expect(ap_xvenue_fallback_music(0, 0) == CustomMusic_FallbackPick(77, "custom/track-a/1.0.0"), "a pad, leg and garage agree with the 0.3.0 pick");
	expect(ap_xvenue_fallback_music(1, 0) == ap_xvenue_fallback_music(0, 0) && ap_xvenue_fallback_music(0, 1) == ap_xvenue_fallback_music(0, 0),
	       "so do the separate Relic Race and a final on a package");
	s_epoch++;
	expect(ap_xvenue_fallback_music(0, 0) == CustomMusic_FallbackPick(77, "track-a/1.0.0"), "a reconnect keeps the song");
	for (i = 0; i < 200; ++i)
	{
		snprintf(s_pkg[0].id, sizeof s_pkg[0].id, "package/track-%d/1.0.0", i);
		const int level = ap_xvenue_fallback_music(0, 0);
		if (level < 0 || level >= 18) { expect(0, "only race tracks are picked"); break; }
		distinct += !seen[level]++;
	}
	expect(distinct == 18, "every race track can be picked");
	strcpy(s_pkg[0].id, "package/coco-park-2025/1.0.0");
	expect(ap_xvenue_fallback_music(0, 0) == 14, "Coco Park 2025 plays Coco Park");
	strcpy(s_pkg[0].id, "package/release-st-patrick-adventure-track-10/1.0.0");
	expect(ap_xvenue_fallback_music(0, 0) == 14, "under its older names too");
	expect(ap_xvenue_fallback_music(AP_XVENUE_CORTEX, 0) == CustomMusic_FallbackPick(77, "cortex_vortex") &&
	       ap_xvenue_fallback_music(AP_XVENUE_CORTEX_RELIC, 0) == ap_xvenue_fallback_music(AP_XVENUE_CORTEX, 0), "Cortex Vortex by room, for both its pairs");
	expect(ap_xvenue_fallback_music(AP_XVENUE_CORTEX, 1) == CustomMusic_FallbackPick(0, CTR_CFG_CORTEX_LEV_SHA256), "by its pin in the Final Challenge");
	expect(ap_xvenue_fallback_music(-1, 0) == -1 && ap_xvenue_fallback_music(2, 0) == -1 && ap_xvenue_fallback_music(AP_XVENUE_SOURCES, 0) == -1, "no source, no pick");
	s_active = 0;
	expect(ap_xvenue_fallback_music(0, 0) == -1, "no room, no pick");
	expect(ap_xvenue_offline_music("track:1") == CustomMusic_FallbackPick(0, "track:1") && ap_xvenue_offline_music("") == -1 &&
	       ap_xvenue_offline_music(NULL) == -1, "offline by the installed track");
}

int main(void)
{
	static const char lev[] = "abc", vrm[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	ap_xvenue_pin pin;
	char why[192];
	room();
	expect(ap_xvenue_plan_supported(why, sizeof why) && ap_xvenue_pin_of(0, &pin) && pin.source == 0 && pin.lev_bytes == 3,
	       "one custom Trophy Race is accepted");
	expect(ap_xvenue_check_files(&pin, "lev", "vrm", why, sizeof why), "the exact measured edition is accepted");
	expect(ap_xvenue_boxes_supported(why, sizeof why), "a room without item boxes is unchanged");
	// A room can add what the files lack, but never a second set.
	FILES_REFUSED((relic(0), (void)0), "a Relic Race without crates");
	FILES_REFUSED_AT(0, (relic(0), s_pkg[0].fill_crate_count = 9), s_report.measured.relicCrates = 1, "added time crates beside the track's own");
	expect(ap_xvenue_uses(0) & AP_XVENUE_RELIC && !(ap_xvenue_file_uses(0) & AP_XVENUE_RELIC), "the files need no time crates then");
	FILES_REFUSED_AT(0, s_pkg[0].fill_letter_count = 3, s_report.measured.letterC = 1, "added letters beside the track's own");
	FILES_REFUSED_AT(0, (s_pkg[0].fill_fruit_count = 2, s_pkg[0].capabilities |= AP_CONTENT_CAP_WUMPA), s_report.measured.fruitCrates = 2,
	                 "added Wumpa crates beside the track's own");
	room();

	s_pads[2].box_spots = 1;
	s_pads[2].box_count = 1;
	s_pads[2].box_number[0] = 1;
	s_pads[2].box_locations[0] = 35206420;
	expect(ap_xvenue_boxes_supported(why, sizeof why) && ap_xvenue_plan_supported(why, sizeof why),
	       "the verified custom Trophy Race may include authored spots");
	s_pads[2].box_spots = 0;
	expect(!ap_xvenue_boxes_supported(why, sizeof why) && strstr(why, "weapon crates"), "boxes without spots need counted weapon crates");
	s_pads[2].box_crates = 12;
	expect(ap_xvenue_boxes_supported(why, sizeof why), "boxes may replace weapon crates");
	s_pads[2].box_count = AP_BOX_SEAT_MAX + 1;
	expect(!ap_xvenue_boxes_supported(why, sizeof why), "but never more than fifteen");
	s_pads[2].box_count = 1;
	s_pads[2].modes[0] = AP_CONTENT_MODE_RELIC;
	s_pkg[0].has_relic_files = 1;
	expect(ap_xvenue_uses(0) == AP_XVENUE_SEATS && ap_xvenue_uses(1) == AP_XVENUE_RELIC, "separate Relic files still need the main crates");
	s_pads[2].modes[0] = AP_CONTENT_MODE_TROPHY;
	s_pkg[0].has_relic_files = 0;
	s_pads[2].box_spots = 1;
	s_pads[2].box_crates = 0;
	s_pads[2].package_index = -1; s_pads[2].cortex = 1;
	expect(ap_xvenue_boxes_supported(why, sizeof why), "Cortex Vortex may have authored spots too");
	room();
	s_packages = 0;
	s_pads[2].occupied = 0;
	s_pads[0].mode_count = 1;
	s_pads[0].modes[0] = AP_CONTENT_MODE_TROPHY;
	s_pads[0].trophy_location = 35011001;
	s_pads[0].box_spots = 1;
	s_pads[0].box_count = 1;
	s_pads[0].box_number[0] = 50;
	s_pads[0].box_locations[0] = AP_BoxSpot_RetailCode(0, 50);
	expect(ap_xvenue_boxes_supported(why, sizeof why), "retail-only room with a high authored number");
	s_pads[0].box_number[0] = 51;
	expect(!ap_xvenue_boxes_supported(why, sizeof why), "invalid permanent spot number");
	s_pads[0].box_number[0] = 50;
	s_pads[0].box_locations[0] = 0;
	expect(!ap_xvenue_boxes_supported(why, sizeof why), "missing location");
	s_pads[0].box_locations[0] = AP_BoxSpot_RetailCode(0, 50);
	s_pads[0].modes[0] = AP_CONTENT_MODE_CTR;
	expect(ap_xvenue_boxes_supported(why, sizeof why), "any race of its own stands the spots");
	s_pads[0].modes[0] = AP_CONTENT_MODE_TROPHY;
	s_pads[0].box_spots = 0;
	expect(!ap_xvenue_boxes_supported(why, sizeof why), "no authored spots in a retail-only room");

	SOURCE((void)0, 0, AP_XVENUE_RACE, "a Trophy Race needs computer racers");
	SOURCE(s_pads[2].occupied = 0, 0, 0, "a package no pad uses needs no files");
	SOURCE(s_bosses.venue_package[3] = 0, 0, AP_XVENUE_RACE, "a boss venue");
	SOURCE((s_pads[2].occupied = 0, s_bosses.venue_package[3] = 0), 0, AP_XVENUE_RACE, "a boss venue alone");
	SOURCE((s_pads[2].occupied = 0, s_bosses.venue_cortex[1] = 1), AP_XVENUE_CORTEX, AP_XVENUE_RACE, "Cortex Vortex as a boss venue");
	SOURCE((s_pads[2].occupied = 0, leg()), 0, AP_XVENUE_RACE, "a custom cup leg");
	SOURCE((leg()->package_index = -1, s_pads[1].legs[0].cortex = 1), AP_XVENUE_CORTEX, AP_XVENUE_RACE, "Cortex Vortex as a cup leg");
	SOURCE((leg(), s_garage = s_pads[1], s_garage.physical = AP_CONTENT_GARAGE_CUP_PAD, s_pads[1].cup = 0, s_pads[2].occupied = 0), 0,
	       AP_XVENUE_RACE, "a custom garage cup leg");
	SOURCE((s_pads[2].package_index = -1, s_pads[2].cortex = s_cortex = 1, s_packages = 0), AP_XVENUE_CORTEX, AP_XVENUE_RACE, "Cortex Vortex on a pad");
	SOURCE((s_bosses.final_track = CTR_CFG_OXIDE_FINAL_CORTEX_VORTEX, s_bosses.final.legs[0].retail = -1,
	        s_bosses.final.legs[0].cortex = 1), AP_XVENUE_CORTEX, AP_XVENUE_RACE, "Cortex Vortex as the final");
	SOURCE((s_pkg[1] = s_pkg[0], s_packages = 2, s_pads[1] = s_pads[2], s_pads[1].package_index = 1), 2, AP_XVENUE_RACE, "a second package");
	SOURCE((s_pads[2].modes[0] = AP_CONTENT_MODE_CTR, s_pkg[0].capabilities |= AP_CONTENT_CAP_CTR_TOKENS), 0,
	       AP_XVENUE_RACE | AP_XVENUE_LETTERS, "a CTR Challenge");
	SOURCE(relic(0), 0, AP_XVENUE_RACE | AP_XVENUE_RELIC, "one pair for every race");
	SOURCE(relic(1), 0, AP_XVENUE_RACE, "the main pair of two");
	SOURCE(relic(1), 1, AP_XVENUE_RELIC, "the separate Relic pair");
	SOURCE(s_pkg[0].fill_crate_count = 1, 0, AP_XVENUE_RACE, "a time crate fill does not concern a Trophy Race");
	SOURCE(s_pads[2].laps = 5, 0, AP_XVENUE_RACE, "any lap count");
	room();
	relic(1);
	expect(ap_xvenue_pad_source(&s_pads[2], AP_CONTENT_MODE_TROPHY) == 0 && ap_xvenue_pad_source(&s_pads[2], AP_CONTENT_MODE_RELIC) == 1 &&
	       ap_xvenue_pad_source(&s_pads[0], AP_CONTENT_MODE_TROPHY) == -1, "each race loads its own files");
	expect(ap_xvenue_pin_of(1, &pin) && !strcmp(pin.lev_sha256, s_pkg[0].relic_lev_sha256), "and pins them");
	expect(!ap_xvenue_pin_of(3, &pin) && pin.source == -1 && !ap_xvenue_pin_of(-1, &pin) && !ap_xvenue_pin_of(AP_XVENUE_SOURCES, &pin), "no such source");
	bundled(AP_XVENUE_CORTEX, CTR_CFG_CORTEX_LEV_FILE, CTR_CFG_CORTEX_VRM_FILE, "Cortex Vortex");
	bundled(AP_XVENUE_CORTEX_RELIC, CTR_CFG_CORTEX_RELIC_LEV_FILE, CTR_CFG_CORTEX_RELIC_VRM_FILE, "its Relic Race");
	s_pkg[0].has_relic_files = 0;
	expect(!ap_xvenue_pin_of(1, &pin), "a package without a second pair has no such source");

	REFUSED(s_active = 0, "an unbound plan");
	REFUSED(s_pads[2].package_index = 1, "a pad naming a missing package");
	REFUSED(s_pads[2].modes[0] = AP_CONTENT_MODE_CTR, "a CTR Challenge on a track without letters");
	REFUSED(s_pkg[0].capabilities = AP_CONTENT_CAP_TIME_TRIAL, "a time trial track");
	REFUSED((relic(0), s_pkg[0].has_relic_targets = 0), "a Relic Race without times");
	SOURCE((s_pkg[0].fill_weapon_count = 1, s_pkg[0].fill_fruit_count = 1), 0, AP_XVENUE_RACE, "added weapon and Wumpa crates");
	SOURCE((s_pads[2].modes[0] = AP_CONTENT_MODE_CTR, s_pads[2].placed_letters = 1, s_pkg[0].fill_letter_count = 3), 0, AP_XVENUE_RACE,
	       "placed letters need none in the track");
	SOURCE((s_pads[2].modes[0] = AP_CONTENT_MODE_CTR, s_pkg[0].capabilities |= AP_CONTENT_CAP_CTR_TOKENS, s_pads[2].letter_glyphs[1] = 'N'), 0,
	       AP_XVENUE_RACE | AP_XVENUE_LETTERS, "letters shaped by the track itself");
	REFUSED((s_pads[2].modes[0] = AP_CONTENT_MODE_CTR, s_pads[2].placed_letters = 1), "placed letters without a known place");
	room();
	s_pads[2].placed_letters = 1;
	s_pkg[0].fill_letter_count = 3;
	expect(ap_xvenue_letter_anchors(&s_pads[2]) == s_pkg[0].fill_letters && !ap_xvenue_letter_anchors(&s_pads[0]), "a fill brings its places");
	s_pkg[0].fill_letter_count = 0;
	strcpy(s_pkg[0].lev_sha256, "a06bbb0a6c171b702166271b1024830b7a12b3c1faf43477b1e28f218585665a");
	strcpy(s_pkg[0].vrm_sha256, "f13d8a876620f92bc69407f5de3d4b89eee93f9cbda0abc862529608f353c042");
	expect(ap_xvenue_letter_anchors(&s_pads[2]) && ap_xvenue_letter_anchors(&s_pads[2])[0][0] == 1899, "Android Alley's places are compiled in");
	REFUSED(s_pkg[0].lev_sha256[0] = 0, "a missing LEV hash");
	REFUSED(s_pkg[0].vrm_bytes = 0, "a missing VRM size");
	REFUSED((relic(1), s_pkg[0].relic_lev_bytes = 0), "a missing Relic pin");

	FILES_REFUSED(s_files_ok = 0, "unreadable files");
	FILES_REFUSED(s_epoch++, "a plan that changed");
	FILES_REFUSED(s_report.levSha256[5] ^= 1, "another LEV edition");
	FILES_REFUSED(s_report.vrmSha256[5] ^= 1, "another VRM edition");
	FILES_REFUSED(s_report.vrmBytes++, "another VRM size");
	FILES_REFUSED(s_report.loadable = 0, "a structurally invalid pair");
	FILES_REFUSED((s_report.measured.spawns = 7, derive(&s_report)), "seven start positions");
	FILES_REFUSED((s_report.measured.navPaths = 0, derive(&s_report)), "no AI paths");
	FILES_REFUSED(s_pkg[0].checkpoints = 34, "a wrong checkpoint count");
	FILES_REFUSED(s_pkg[0].weapon_crates = 4, "a wrong weapon crate count");
	FILES_REFUSED(s_pkg[0].super_turbo_pads = 1, "a wrong super turbo pad claim");

	room();
	expect(ap_xvenue_pin_of(0, &pin), "the first pair again");
	expect(ap_xvenue_check_bytes(&pin, AP_XVENUE_LEV, lev, 3), "the pinned LEV bytes load");
	expect(ap_xvenue_check_bytes(&pin, AP_XVENUE_VRM, vrm, 56), "the pinned VRM bytes load");
	expect(!ap_xvenue_check_bytes(&pin, AP_XVENUE_LEV, "abd", 3), "changed bytes of the same size do not");
	expect(!ap_xvenue_check_bytes(&pin, AP_XVENUE_LEV, lev, 4), "sector padding is not part of the file");
	expect(!ap_xvenue_check_bytes(&pin, AP_XVENUE_VRM, lev, 3), "a LEV is not a VRM");
	expect(!ap_xvenue_check_bytes(&pin, 2, lev, 3), "an unknown role");
	expect(!ap_xvenue_check_bytes(NULL, AP_XVENUE_LEV, lev, 3), "no pin");
	reconnect();
	fallback_music();
	printf("%d checks, %d failures\n", checks, failures);
	return failures != 0;
}
