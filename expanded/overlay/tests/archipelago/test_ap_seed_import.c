// Exercise the real staging paths and state changes without contacting a server.
#include <shared/ctr_test_scratch.h>
#include <game/230/custom-content/APSeedRequirements.h>
#include <platform/custom-content/ap_seed_import.h>
#include <platform/custom-content/native_content_import.h>
#include <ap_custom_track_download.h>
#include <ap_track_consent.h>
#include <ap_track_registry.h>

static int refreshes, downloads, permission, indexState, transfer, refusedTrack;
static bool batch;
static char assets[512];
static struct APSeedRequirement seed;

const char *NativeAssets_GetAssetDir(void) { return assets; }
int ap_track_registry_refresh(const char *cache) { (void)cache; ++refreshes; return 1; }
int ap_track_consent_refresh(const char *cache) { (void)cache; ++refreshes; return 1; }
int ap_track_registry_status(int *source, char *error, int size)
{
	(void)source; (void)error; (void)size;
	return indexState;
}
int ap_track_consent_status(int *source, char *error, int size)
{
	(void)source; (void)error; (void)size;
	return AP_TRACK_CONSENT_DONE;
}
int ap_track_registry_lookup(const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes,
                             struct ApTrackRegistryMatch *match)
{
	if (batch)
	{
		const int set = lev[0] - 'a';
		if (set == 2) { return AP_TRACK_REGISTRY_PIN_CONFLICT; }
		*match = (struct ApTrackRegistryMatch){.saphi_track_id = 200 + set, .lev_download_id = 10 + set, .vrm_download_id = 20 + set};
		return AP_TRACK_REGISTRY_MATCH;
	}
	if (strcmp(lev, "01234567") || strcmp(vrm, "89abcdef") || levBytes != 3 || vrmBytes != 4)
	{
		return AP_TRACK_REGISTRY_PIN_CONFLICT;
	}
	*match = (struct ApTrackRegistryMatch){.saphi_track_id = 103, .lev_download_id = 44, .vrm_download_id = 55};
	return AP_TRACK_REGISTRY_MATCH;
}
int ap_track_permission(int id, int author, int value, const char *key)
{
	(void)author; (void)value; (void)key;
	if (batch) { return id == refusedTrack ? AP_TRACK_PERMISSION_DENY : AP_TRACK_PERMISSION_ALLOW; }
	return id == 103 ? permission : AP_TRACK_PERMISSION_DENY;
}
int ap_custom_track_download_start_registry(const char *tracks, const char *root, int id, int left, int right,
                                           const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes)
{
	CTR_TEST_CHECK(batch || (!strncmp(root, tracks, strlen(tracks)) && id == 103 && left == 44 && right == 55 &&
	               !strcmp(lev, seed.lev) && !strcmp(vrm, seed.vrm) && levBytes == 3 && vrmBytes == 4),
	               "pinned transfer uses public media IDs and both room hashes and lengths");
	char path[1100];
	snprintf(path, sizeof path, "%s/original", root);
	if (!SDL_CreateDirectory(path)) { CtrTest_Bail("no scratch folder"); }
	snprintf(path, sizeof path, "%s/original/track.lev", root);
	if (!SDL_SaveFile(path, "lev", 3)) { CtrTest_Bail("could not write stage"); }
	snprintf(path, sizeof path, "%s/original/track.vrm", root);
	if (!SDL_SaveFile(path, "vrm!", 4)) { CtrTest_Bail("could not write stage"); }
	++downloads;
	return 1;
}
static int busy;
int ap_custom_track_download_busy(char *detail, int size) { (void)detail; (void)size; return busy; }
int ap_custom_track_download_status(char *detail, int size) { (void)detail; (void)size; return transfer; }

static struct NativeContentImportFolder folders[AP_SEED_IMPORT_MAX];

static void CheckBatch(void)
{
	// Five missing sets: c is not on Saphi and e belongs to an author who refuses.
	enum { SETS = 5 };
	static struct APSeedRequirement seeds[SETS];
	for (int i = 0; i < SETS; ++i)
	{
		seeds[i] = (struct APSeedRequirement){.room = 5, .title = "Track", .author = "Maker", .levBytes = 3, .vrmBytes = 4, .index = i, .count = SETS};
		memset(seeds[i].lev, 'a' + i, 8);
		memset(seeds[i].vrm, 'a' + i, 8);
	}
	seeds[1].relic = true;
	batch = true;
	refusedTrack = 204;
	struct APSeedImport job = {0};
	SDL_PathInfo info;
	char scratch[sizeof job.scratch];
	// 0: all succeed. 1: b fails. 2: stopped during a. 3: a and b fail, so d is never tried.
	for (int run = 0; run < 4; ++run)
	{
		APSeedImport_Update(&job, seeds, SETS, true, false, false);
		APSeedImport_Update(&job, seeds, SETS, false, true, false);
		CTR_TEST_CHECK(job.stage == AP_IMPORT_CONFIRM && job.available == 3 && !strcmp(job.message, "SAPHI HAS 3 OF 5"),
		               "one confirmation names what Saphi can supply");
		const int before = downloads;
		transfer = AP_CT_DOWNLOAD_RUNNING;
		APSeedImport_Update(&job, seeds, SETS, false, true, false);
		APSeedImport_Update(&job, seeds, SETS, false, false, run == 2);
		CTR_TEST_CHECK(downloads == before + 1 && !strcmp(job.message, run == 2 ? "STOPPING AFTER THIS TRACK" : "DOWNLOADING 1 OF 3"), "one transfer at a time");
		strcpy(scratch, job.scratch);
		transfer = run == 3 ? AP_CT_DOWNLOAD_FAILED : AP_CT_DOWNLOAD_SUCCEEDED;
		APSeedImport_Update(&job, seeds, SETS, false, false, false);
		if (run == 2)
		{
			CTR_TEST_CHECK(job.stage == AP_IMPORT_REVIEW && downloads == before + 1 && APSeedImport_Folders(&job, seeds, folders) == 1,
			               "a stopped batch keeps the finished track");
		}
		else
		{
			CTR_TEST_CHECK(job.stage == AP_IMPORT_FETCHING && downloads == before + 2, "the next track follows without another tap");
			busy = 9;
			transfer = AP_CT_DOWNLOAD_RUNNING;
			APSeedImport_Update(&job, seeds, SETS, false, false, false);
			CTR_TEST_CHECK(!strcmp(job.message, "SAPHI IS BUSY. WAITING 9 S"), "a server wait is shown");
			busy = 0;
			transfer = run ? AP_CT_DOWNLOAD_FAILED : AP_CT_DOWNLOAD_SUCCEEDED;
			APSeedImport_Update(&job, seeds, SETS, false, false, false);
			if (run < 3)
			{
				CTR_TEST_CHECK(job.stage == AP_IMPORT_FETCHING && downloads == before + 3, "one failed track does not end the batch");
				transfer = AP_CT_DOWNLOAD_SUCCEEDED;
				APSeedImport_Update(&job, seeds, SETS, false, false, false);
				const int count = APSeedImport_Folders(&job, seeds, folders);
				CTR_TEST_CHECK(job.stage == AP_IMPORT_REVIEW && count == 3 - run && strstr(folders[0].path, "Saphi 200 ") &&
				               strstr(folders[count - 1].path, "Saphi 203 ") && folders[1].relic == !run && !strcmp(folders[0].author, "Maker"),
				               "only verified tracks go to review together");
			}
			else
			{
				CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && downloads == before + 2 && !APSeedImport_Folders(&job, seeds, folders),
				               "two failures in a row end the batch");
			}
		}
		CTR_TEST_CHECK(SDL_GetPathInfo(scratch, &info), "staged until the review has its copy");
		APSeedImport_Close(&job);
		CTR_TEST_CHECK(!SDL_GetPathInfo(scratch, &info) && !job.count, "the whole batch is removed");
	}
	batch = false;
}

int main(void)
{
	CtrTestScratch_Open(assets, sizeof assets, "ap-seed-import", NULL);
	struct APSeedImport job = {0};
	seed = (struct APSeedRequirement){.room = 5, .title = "../unsafe", .lev = "01234567", .vrm = "89abcdef",
	                                  .levBytes = 3, .vrmBytes = 4};
	APSeedImport_Update(&job, &seed, 1, false, true, false);
	CTR_TEST_CHECK(!refreshes && !downloads, "no automatic lookup");
	indexState = AP_TRACK_REGISTRY_LOADING;
	APSeedImport_Update(&job, &seed, 1, true, true, false);
	APSeedImport_Update(&job, &seed, 1, false, true, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_CHECKING && refreshes == 2 && !downloads, "wait for both public lists");
	indexState = AP_TRACK_REGISTRY_DONE;
	APSeedImport_Update(&job, &seed, 1, false, false, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "unknown permission blocks download");
	permission = AP_TRACK_PERMISSION_ALLOW;
	seed.vrmBytes++;
	APSeedImport_Update(&job, &seed, 1, true, false, false);
	APSeedImport_Update(&job, &seed, 1, false, true, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "size mismatch blocks download");
	seed.vrmBytes--;
	APSeedImport_Update(&job, &seed, 1, true, false, false);
	APSeedImport_Update(&job, &seed, 1, false, true, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_CONFIRM && !downloads, "lookup and confirmation use separate taps");
	permission = AP_TRACK_PERMISSION_DENY;
	APSeedImport_Update(&job, &seed, 1, false, true, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "withdrawn permission stops a reviewed transfer");
	permission = AP_TRACK_PERMISSION_ALLOW;
	for (int success = 0; success < 2; ++success)
	{
		APSeedImport_Update(&job, &seed, 1, true, false, false);
		APSeedImport_Update(&job, &seed, 1, false, false, false);
		APSeedImport_Update(&job, &seed, 1, false, true, false);
		transfer = AP_CT_DOWNLOAD_RUNNING;
		APSeedImport_Update(&job, &seed, 1, false, true, false);
		CTR_TEST_CHECK(job.stage == AP_IMPORT_FETCHING && downloads == 1 + success, "one transfer at a time");
		transfer = success ? AP_CT_DOWNLOAD_SUCCEEDED : AP_CT_DOWNLOAD_FAILED;
		APSeedImport_Update(&job, &seed, 1, false, false, false);
		CTR_TEST_CHECK(success ? job.stage == AP_IMPORT_REVIEW && APSeedImport_Folders(&job, &seed, folders) == 1 &&
		                             strstr(folders[0].path, "Saphi 103 0123456789abcdef") :
		                         job.stage == AP_IMPORT_FAILED, "only a verified pair goes to review with a local name");
		char scratch[sizeof job.scratch];
		strcpy(scratch, job.scratch);
		APSeedImport_Close(&job);
		SDL_PathInfo info;
		CTR_TEST_CHECK(!SDL_GetPathInfo(scratch, &info), "remove temporary pair after handoff or failure");
	}
	APSeedImport_Shutdown();
	CTR_TEST_CHECK(job.stage == AP_IMPORT_IDLE, "closing the game without an import does nothing");
	for (int state = AP_CT_DOWNLOAD_RUNNING; state <= AP_CT_DOWNLOAD_FAILED; ++state)
	{
		// Leave the failed message or the running download on screen, then close the game.
		APSeedImport_Update(&job, &seed, 1, true, false, false);
		APSeedImport_Update(&job, &seed, 1, false, false, false);
		APSeedImport_Update(&job, &seed, 1, false, true, false);
		transfer = state;
		APSeedImport_Update(&job, &seed, 1, false, false, false);
		char scratch[sizeof job.scratch];
		strcpy(scratch, job.scratch);
		SDL_PathInfo info;
		CTR_TEST_CHECK(*scratch && SDL_GetPathInfo(scratch, &info), "the import has a temporary folder");
		APSeedImport_Shutdown();
		CTR_TEST_CHECK(!SDL_GetPathInfo(scratch, &info), "closing the game removes it");
	}
	CheckBatch();
	CtrTestScratch_Remove("ap-seed-import", NULL);
	return CtrTest_Summary();
}
