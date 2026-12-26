// Exercise the real staging paths and state changes without contacting a server.
#include <shared/ctr_test_scratch.h>
#include <game/230/custom-content/APSeedRequirements.h>
#include <platform/custom-content/ap_seed_import.h>
#include <ap_custom_track_download.h>
#include <ap_track_consent.h>
#include <ap_track_registry.h>

static int refreshes, downloads, permission, indexState, transfer;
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
	return id == 103 ? permission : AP_TRACK_PERMISSION_DENY;
}
int ap_custom_track_download_start_registry(const char *tracks, const char *root, int id, int left, int right,
                                           const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes)
{
	CTR_TEST_CHECK(!strncmp(root, tracks, strlen(tracks)) && id == 103 && left == 44 && right == 55 &&
	               !strcmp(lev, seed.lev) && !strcmp(vrm, seed.vrm) && levBytes == 3 && vrmBytes == 4,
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
int ap_custom_track_download_status(char *detail, int size) { (void)detail; (void)size; return transfer; }

int main(void)
{
	CtrTestScratch_Open(assets, sizeof assets, "ap-seed-import", NULL);
	struct APSeedImport job = {0};
	seed = (struct APSeedRequirement){.room = 5, .title = "../unsafe", .lev = "01234567", .vrm = "89abcdef",
	                                  .levBytes = 3, .vrmBytes = 4};
	APSeedImport_Update(&job, &seed, false, true);
	CTR_TEST_CHECK(!refreshes && !downloads, "no automatic lookup");
	indexState = AP_TRACK_REGISTRY_LOADING;
	APSeedImport_Update(&job, &seed, true, true);
	APSeedImport_Update(&job, &seed, false, true);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_CHECKING && refreshes == 2 && !downloads, "wait for both public lists");
	indexState = AP_TRACK_REGISTRY_DONE;
	APSeedImport_Update(&job, &seed, false, false);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "unknown permission blocks download");
	permission = AP_TRACK_PERMISSION_ALLOW;
	seed.vrmBytes++;
	APSeedImport_Update(&job, &seed, true, false);
	APSeedImport_Update(&job, &seed, false, true);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "size mismatch blocks download");
	seed.vrmBytes--;
	APSeedImport_Update(&job, &seed, true, false);
	APSeedImport_Update(&job, &seed, false, true);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_CONFIRM && !downloads, "lookup and confirmation use separate taps");
	permission = AP_TRACK_PERMISSION_DENY;
	APSeedImport_Update(&job, &seed, false, true);
	CTR_TEST_CHECK(job.stage == AP_IMPORT_FAILED && !downloads, "withdrawn permission stops a reviewed transfer");
	permission = AP_TRACK_PERMISSION_ALLOW;
	for (int success = 0; success < 2; ++success)
	{
		APSeedImport_Update(&job, &seed, true, false);
		APSeedImport_Update(&job, &seed, false, false);
		APSeedImport_Update(&job, &seed, false, true);
		transfer = AP_CT_DOWNLOAD_RUNNING;
		APSeedImport_Update(&job, &seed, false, true);
		CTR_TEST_CHECK(job.stage == AP_IMPORT_FETCHING && downloads == 1 + success, "one transfer at a time");
		transfer = success ? AP_CT_DOWNLOAD_SUCCEEDED : AP_CT_DOWNLOAD_FAILED;
		APSeedImport_Update(&job, &seed, false, false);
		CTR_TEST_CHECK(success ? job.stage == AP_IMPORT_REVIEW && strstr(job.folder, "Saphi 103 0123456789abcdef") :
		                         job.stage == AP_IMPORT_FAILED, "only a verified pair goes to review with a local name");
		char scratch[sizeof job.scratch];
		strcpy(scratch, job.scratch);
		APSeedImport_Close(&job);
		SDL_PathInfo info;
		CTR_TEST_CHECK(!SDL_GetPathInfo(scratch, &info), "remove temporary pair after handoff or failure");
	}
	CtrTestScratch_Remove("ap-seed-import", NULL);
	return CtrTest_Summary();
}
