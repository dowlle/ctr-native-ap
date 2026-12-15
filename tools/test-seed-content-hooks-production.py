"""Current Seed rows and the install queue through the production hooks (#133 PR 7).

Compiles ap/ap_hooks_seed_content.c with the real track manager
(platform/native_custom_track_manager.c, for the compiled release profiles,
ResolvePaths) and the real decisions in
ap/ap_seed_content_logic.h. The content plan, the per-package scan results,
the downloader and the rescan are stubs that record what the hooks do.

Cases:
  1. no content plan: the page is off and has no rows,
  2. rows: compiled and open packages in plan order with their pinned sizes,
     author, folder and source, Cortex Vortex last,
  3. refusals before any state change: a download already running, only
     manual rows, a compiled profile whose folder is unsafe, a refused worker
     start; none starts a download or creates a folder,
  4. a clean queue: each download gets the room's exact pins and the profile's
     own folder under assets/tracks, nothing is created before the worker
     reports success without preparing a second room folder, then the next track,
  5. a failure stops the queue: no further download, one rescan for what was
     installed, the failure in the message,
  6. a room change stops the queue after the running download,
  7. a second start while one runs is refused,
  8. the live track registry (row 10k, stubbed here): a missing package
     without a compiled profile is fetched for once per room, with the cache
     at assets/track-registry-cache.json; a registry match makes its row a
     Project Saphi download, labelled live or cached; offline, not listed or
     not on Saphi stay manual with the reason; the install calls the registry
     download with the room's pins and the track-key folder, never the
     compiled path; an unsafe key refuses; Rescan asks again,
  9. the track author permission check (A4-74, resolver stubbed here): a
     missing package fetches the permission list, cache in assets; a row
     that would download from Saphi (registry, built-in table or compiled
     profile) whose author has not said yes is NOT_ALLOWED, with its Saphi
     track id and the reason, and is never queued or started; Cortex Vortex
     is untouched; Rescan asks for the list again.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
hooks_src = (root / "ap/ap_hooks_seed_content.c").read_text(encoding="utf-8")
hooks = hooks_src[hooks_src.index('#include "ap_seed_content.h"'):hooks_src.index("#endif // CTR_CUSTOM_TRACKS")]
net = (root / "ap/ap_hooks_net.c").read_text()
leave = net[net.index("void AP_Net_LeaveSave(void)"):].split("\n}", 1)[0] + "\n}\n"
custom = (root / "ap/ap_hooks_custom_content.c").read_text()
selected = custom[custom.index("int AP_CustomContentSeedSelected(void)"):].split("\n}", 1)[0] + "\n}\n"

prelude = r'''
#define _XOPEN_SOURCE 700
#define CTR_AP 1
#define CTR_CUSTOM_TRACKS 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
static char log_text[8192];
void AP_LogLine(const char *msg) { strncat(log_text, msg, sizeof log_text - strlen(log_text) - 1); }
static void AP_AppendLog(const char *msg) { AP_LogLine(msg); }
#include "platform/native_custom_content_verify.c"
#include "platform/native_custom_track_manager.c"
#include "ap/ap_content_plan.h"
#include "ap/ap_custom_track_download.h"
#include "ap/ap_track_registry.h"
#include "ap/ap_track_consent.h"
'''

stubs = r'''
static char assets_root[256];
const char *NativeAssets_GetAssetDir(void) { return assets_root; }
static ctr_content_package packages[4];
static int package_count, plan_active = 1, plan_cortex;
static uint64_t plan_epoch = 7;
int ap_content_plan_active(void) { return plan_active; }
const ctr_content_package *ap_content_plan_package(int i) { return plan_active && i >= 0 && i < package_count ? &packages[i] : NULL; }
int ap_content_plan_cortex(void) { return plan_active && plan_cortex; }
uint64_t ap_content_plan_epoch(void) { return plan_active ? plan_epoch : 0; }
static int ap_content_package_scan[AP_CONTENT_MAX_PACKAGES];
static int ap_content_descriptor_publication[AP_CONTENT_MAX_PACKAGES];
static int ap_content_cortex_ready, ap_custom_content_scanned = 1;
static int ap_content_cortex_load_error;
static int ap_custom_content_seed_selected, ap_custom_content_required, ap_custom_content_gate_cached;
static int ap_cortex_track_content_required, ap_oxide_final_content_required;
static struct { int custom_tracks_ok; } ctr_cfg;
static int config_active = 1;
#define ctr_cfg_active() config_active
#define AP_Solo_BeforeReconnect() ((void)0)
#define AP_Net_Shutdown() ((void)0)
#define ap_net_leave_save() (plan_active = 0)
#define AP_NetResetSaveState() ((void)0)
#define AP_CharSwap_ConnectReset() ((void)0)
#define AP_CapabilitySelectConnectReset() ((void)0)
static const struct CustomTrackManagerPackage *compiled_for[4];
static const struct CustomTrackManagerPackage *AP_ContentPackage(int i) { return i >= 0 && i < package_count ? compiled_for[i] : NULL; }
static int dl_state = AP_CT_DOWNLOAD_IDLE, starts, refuse_start;
static char dl_detail[200], start_tracks[512], start_root[512], start_version[80], start_lev[80], start_vrm[80];
static char start_uuid[40], start_title[130], start_author[130], start_key[65], shared_version[80];
/* Merged mode builds: which pairs of the package the scan finds installed. */
static int pair_installed[2];
static int AP_ContentPairInstalled(const ctr_content_package *pkg, int relic) { (void)pkg; return pair_installed[relic != 0]; }
static unsigned int start_laps;
static uint32_t start_lev_bytes, start_vrm_bytes;
int ap_custom_track_download_start_pinned(const char *tracks, const char *rootDir, const char *api, const char *version,
                                          const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes)
{
	(void)api;
	starts++;
	snprintf(start_tracks, sizeof start_tracks, "%s", tracks); snprintf(start_root, sizeof start_root, "%s", rootDir);
	snprintf(start_version, sizeof start_version, "%s", version);
	snprintf(start_lev, sizeof start_lev, "%s", lev); snprintf(start_vrm, sizeof start_vrm, "%s", vrm);
	start_lev_bytes = levBytes; start_vrm_bytes = vrmBytes;
	if (refuse_start) return 0;
	dl_state = AP_CT_DOWNLOAD_RUNNING;
	snprintf(dl_detail, sizeof dl_detail, "Downloading Baby T Park LEV from Saphi...");
	return 1;
}
int ap_custom_track_download_status(char *detail, int bytes)
{
	if (detail && bytes > 0) snprintf(detail, (size_t)bytes, "%s", dl_detail);
	return dl_state;
}
static int rescans;
void AP_CustomContentRescan(void) { rescans++; }
/* Row 10k: the registry and its download, recorded. */
static int reg_state = AP_TRACK_REGISTRY_IDLE, reg_source = AP_TRACK_REGISTRY_SOURCE_NONE, reg_result = AP_TRACK_REGISTRY_NO_INDEX;
static int reg_refreshes, reg_starts;
static uint32_t reg_generation = 1;
static char reg_cache[512], reg_lev[80], reg_root[512], reg_pin_lev[80], reg_pin_vrm[80];
static int reg_track, reg_lev_id, reg_vrm_id;
static uint32_t reg_lev_bytes, reg_vrm_bytes;
static uint32_t reg_expected_lev_bytes = 810876;
int ap_track_registry_refresh(const char *cache) { reg_refreshes++; snprintf(reg_cache, sizeof reg_cache, "%s", cache); return 1; }
int ap_track_registry_status(int *source, char *detail, int n)
{
	if (source) *source = reg_source;
	if (detail && n > 0) detail[0] = 0;
	return reg_state;
}
uint32_t ap_track_registry_generation(void) { return reg_generation; }
/* The registry's one entry: LEV reg_lev, VRM reg_vrm, VRM size 458808. */
#define REG_VRM "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
static const char *reg_vrm = REG_VRM;
int ap_track_registry_lookup(const char *lev, uint32_t lb, const char *vrm, uint32_t vb, struct ApTrackRegistryMatch *m)
{
	if (reg_result == AP_TRACK_REGISTRY_NO_INDEX) return reg_result;
	if (strcmp(lev, reg_lev) || strcmp(vrm, reg_vrm)) return AP_TRACK_REGISTRY_NOT_LISTED;
	if (lb != reg_expected_lev_bytes || vb != 458808) return AP_TRACK_REGISTRY_PIN_CONFLICT;
	if (reg_result == AP_TRACK_REGISTRY_MATCH && m)
	{
		memset(m, 0, sizeof *m);
		m->saphi_track_id = 121; m->lev_download_id = 872; m->vrm_download_id = 873;
	}
	return reg_result;
}
int ap_custom_track_download_start_registry(const char *tracks, const char *rootDir, int track, int levId, int vrmId,
                                            const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes)
{
	(void)tracks;
	reg_starts++;
	snprintf(reg_root, sizeof reg_root, "%s", rootDir);
	reg_track = track; reg_lev_id = levId; reg_vrm_id = vrmId;
	snprintf(reg_pin_lev, sizeof reg_pin_lev, "%s", lev); snprintf(reg_pin_vrm, sizeof reg_pin_vrm, "%s", vrm);
	reg_lev_bytes = levBytes; reg_vrm_bytes = vrmBytes;
	dl_state = AP_CT_DOWNLOAD_RUNNING;
	return 1;
}
/* A4-74: the permission check, recorded. A Saphi track id in perm_deny is
   not allowed; every other known id is. */
static int perm_deny[4], perm_deny_count, perm_last_track, consent_refreshes;
static char consent_assets[512];
int ap_track_permission(int track, int author, int saphi, const char *key)
{
	int i;
	(void)author; (void)saphi; (void)key;
	perm_last_track = track;
	if (track <= 0) return AP_TRACK_PERMISSION_UNKNOWN;
	for (i = 0; i < perm_deny_count; i++) if (perm_deny[i] == track) return AP_TRACK_PERMISSION_DENY;
	return AP_TRACK_PERMISSION_ALLOW;
}
const char *ap_track_permission_text(void) { return "The author has not allowed in-game download."; }
int ap_track_consent_status(int *source, char *detail, int n)
{
	if (source) *source = AP_TRACK_CONSENT_SOURCE_LIVE;
	if (detail && n > 0) detail[0] = 0;
	return AP_TRACK_CONSENT_DONE;
}
int ap_track_consent_refresh_assets(const char *assets)
{ consent_refreshes++; snprintf(consent_assets, sizeof consent_assets, "%s", assets ? assets : ""); return 1; }
int ap_track_saphi_id_from_url(const char *url)
{
	const char *at = url ? strstr(url, "/tracks/") : NULL;
	return at ? atoi(at + 8) : 0;
}
int ap_custom_track_download_start_shared(const char *tracks, const char *rootDir,
    const char *api, const char *version, const char *uuid, const char *title, const char *author, unsigned int laps,
    int sapphire, int gold, int platinum,
    const char *lev, uint32_t levBytes, const char *vrm, uint32_t vrmBytes,
    int track, int levId, int vrmId, const char *contentKey)
{
    snprintf(start_key, sizeof start_key, "%s", contentKey ? contentKey : "");
    snprintf(shared_version, sizeof shared_version, "%s", version ? version : "");
    (void)sapphire; (void)gold; (void)platinum;
    snprintf(start_uuid, sizeof start_uuid, "%s", uuid);
    snprintf(start_title, sizeof start_title, "%s", title);
    snprintf(start_author, sizeof start_author, "%s", author);
    start_laps = laps;
    if (track)
        return ap_custom_track_download_start_registry(tracks, rootDir, track, levId, vrmId,
                                                       lev, levBytes, vrm, vrmBytes);
    return ap_custom_track_download_start_pinned(tracks, rootDir, api, version,
                                                  lev, levBytes, vrm, vrmBytes);
}
'''

tests = r'''
static int failures, checks;
static void expect(int ok, const char *what)
{
	checks++;
	if (!ok) { failures++; printf("FAIL: %s\n", what); }
}
static int entries(const char *dir)
{
	int n = 0; struct dirent *e; DIR *d = opendir(dir);
	if (!d) return -1;
	while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
	closedir(d);
	return n;
}
static void package(int i, const char *key, const char *rev, const struct CustomTrackManagerPackage *compiled,
                    unsigned lev, unsigned vrm, int scan)
{
	ctr_content_package *p = &packages[i];
	memset(p, 0, sizeof *p);
	p->locator_index = -1; /* the parser's value for a record without a locator */
	snprintf(p->id, sizeof p->id, "package/%s/%s", key, rev);
	snprintf(p->content_id, sizeof p->content_id, "%s", key);
	snprintf(p->revision, sizeof p->revision, "%s", rev);
	snprintf(p->display_name, sizeof p->display_name, "%s", compiled ? compiled->title : "Snowy Valley");
	snprintf(p->author, sizeof p->author, "%s", compiled ? compiled->author : "Pancho");
	snprintf(p->lev_sha256, sizeof p->lev_sha256, "%s", compiled ? compiled->levSha256 : "11");
	snprintf(p->vrm_sha256, sizeof p->vrm_sha256, "%s", compiled ? compiled->vrmSha256 : "22");
	p->lev_bytes = lev; p->vrm_bytes = vrm;
	snprintf(p->uuid, sizeof p->uuid, "%s", "0f0e0d0c-0b0a-4908-8706-111111111111");
	p->laps = 3;
	compiled_for[i] = compiled;
	ap_content_package_scan[i] = scan + 1;
}
int main(void)
{
	struct AP_SeedContentRow rows[AP_SEED_ROWS_MAX];
	char message[256], tracks[300], path[512];
	int plan[AP_SEED_ROWS_MAX], count, n;
	uint64_t bytes;
	const struct CustomTrackManagerPackage *current = CustomTrackManager_BabyTParkCurrent();
	const struct CustomTrackManagerPackage *old = CustomTrackManager_BabyTPark();
	struct CustomTrackManagerPackage hostile = *current;

	snprintf(assets_root, sizeof assets_root, "/tmp/ctr-seed-hooks-XXXXXX");
	if (!mkdtemp(assets_root)) return 2;
	snprintf(tracks, sizeof tracks, "%s/tracks", assets_root); mkdir(tracks, 0755);

	/* 1. No plan. */
	plan_active = 0;
	expect(!AP_SeedContentActive() && AP_SeedContentRows(rows, AP_SEED_ROWS_MAX) == 0, "no content plan: page off, no rows");
	plan_active = 1;
	package_count = 0; plan_cortex = 0;
	expect(!AP_SeedContentActive(), "a plan without custom content keeps the old page");

	/* 2. Rows. */
	package(0, "baby-t-park", "1.0.2", current, 2470836, 115732, CTR_CT_MANAGER_NOT_INSTALLED);
	package(1, "snowy-valley", "1.0.0", NULL, 500000, 90000, CTR_CT_MANAGER_READY);
	package(2, "crash-cove-remix", "2.1.0", NULL, 300000, 70000, CTR_CT_MANAGER_HASH_MISMATCH);
	package_count = 3; plan_cortex = 1; ap_content_cortex_ready = 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(AP_SeedContentActive() && n == 4, "three packages and Cortex Vortex");
	expect(rows[0].source == AP_SEED_SOURCE_SAPHI && ap_seed_row_state(&rows[0]) == AP_SEED_STATE_MISSING &&
	       rows[0].lev_bytes == 2470836 && !strcmp(rows[0].author, "Lockheart") && !strcmp(rows[0].folder, "baby-t-park") &&
	       !strcmp(rows[0].revision, "1.0.2") && rows[0].index == 0 && rows[0].locator.bigfile_index == -1 &&
	       !rows[0].locator.patch_sha256[0], "compiled Baby T Park 1.0.2: Missing, from Saphi, with the room's pins");
	expect(rows[1].source == AP_SEED_SOURCE_MANUAL && ap_seed_row_state(&rows[1]) == AP_SEED_STATE_READY, "open package: Ready");
	/* xdelta importer: a record's locator reaches the row and its patch line. */
	packages[1].locator_index = 1;
	snprintf(packages[1].locator_sha256, sizeof packages[1].locator_sha256, "%s", "52a420e582fc44786210ae65817d7105c7d881c2f0b4387cebde2dce86064526");
	snprintf(packages[1].locator_name, sizeof packages[1].locator_name, "%s", "LRG2Pancho.xdelta");
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	{
		char locator[160];
		ap_seed_locator_line(&rows[1], locator, sizeof locator);
		expect(rows[1].locator.bigfile_index == 1 && !strcmp(locator, "Patch: LRG2Pancho.xdelta (52a420e5...) slot 1"),
		       "open package with a locator: the patch line names it");
	}
	packages[1].locator_index = -1; packages[1].locator_sha256[0] = packages[1].locator_name[0] = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[2].source == AP_SEED_SOURCE_MANUAL && rows[2].scan == AP_SEED_SCAN_MISMATCH, "open package: other files");
	expect(rows[3].source == AP_SEED_SOURCE_BUNDLED && rows[3].index == -1 && ap_seed_row_state(&rows[3]) == AP_SEED_STATE_READY,
	       "Cortex Vortex last, bundled, Ready");
	expect(AP_SeedContentRows(rows, 2) == 2, "rows respect the caller's bound");
	expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK &&
	       count == 1 && plan[0] == 0 && bytes == 2470836u + 115732u, "preview: one track, its pinned size");
	expect(starts == 0 && entries(tracks) == 0, "the preview changes nothing");

	/* 3. Refusals. */
	dl_state = AP_CT_DOWNLOAD_RUNNING; /* the package page's own download */
	expect(!AP_SeedContentInstallStart(message, sizeof message) && strstr(message, "already running") && starts == 0,
	       "a running download refuses the install");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	ap_content_package_scan[0] = CTR_CT_MANAGER_READY + 1;
	expect(!AP_SeedContentInstallStart(message, sizeof message) && strstr(message, "instructions") && starts == 0,
	       "only a manual track missing: instructions, no download");
	ap_content_package_scan[0] = CTR_CT_MANAGER_NOT_INSTALLED + 1;
	hostile.id = "../../escape";
	compiled_for[0] = &hostile;
	expect(!AP_SeedContentInstallStart(message, sizeof message) && strstr(message, "no safe install folder") && starts == 0,
	       "a profile whose folder is unsafe refuses before any download");
	compiled_for[0] = current;
	refuse_start = 1;
	expect(!AP_SeedContentInstallStart(message, sizeof message) && strstr(message, "Nothing was installed") &&
	       !AP_SeedContentInstallBusy() && starts == 1, "a refused worker start leaves the queue idle");
	refuse_start = 0; starts = 0;
	expect(entries(tracks) == 0, "no folder after any refusal");

	/* 4. A clean queue of two compiled revisions. */
	package(3, "baby-t-park", "1.0.0", old, 2470000, 115000, CTR_CT_MANAGER_MISSING_FILES);
	package_count = 4;
	expect(AP_SeedContentInstallStart(message, sizeof message) && AP_SeedContentInstallBusy() && starts == 1,
	       "install starts the first download");
	snprintf(path, sizeof path, "%s/baby-t-park-1.0.2", tracks);
	expect(!strcmp(start_tracks, tracks) && !strcmp(start_root, path) && !strcmp(start_version, "1.0.2") &&
	       !strcmp(start_lev, current->levSha256) && !strcmp(start_vrm, current->vrmSha256) &&
	       start_lev_bytes == 2470836 && start_vrm_bytes == 115732 &&
	       !strcmp(start_uuid, packages[0].uuid) && !strcmp(start_title, packages[0].display_name) &&
	       !strcmp(start_author, packages[0].author) && !strcmp(start_key, "baby-t-park") && start_laps == 3,
	       "first download carries the descriptor identity, author, laps and exact seed pins");
	expect(strstr(message, "(1 of 2)") != NULL, "progress names the position");
	expect(!AP_SeedContentInstallStart(message, sizeof message) && starts == 1, "a second start while one runs is refused");
	expect(AP_SeedContentInstallTick(message, sizeof message) == 1 && strstr(message, "1 of 2:") && entries(tracks) == 0,
	       "running: nothing created by the hooks");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 1 && starts == 2, "success starts the next track");
	snprintf(path, sizeof path, "%s/baby-t-park-1.0.2/extensions/navigation", tracks);
	expect(entries(path) == -1, "shared install does not prepare a second room folder");
	snprintf(path, sizeof path, "%s/baby-t-park", tracks);
	expect(!strcmp(start_root, path) && !strcmp(start_version, "1.0.0") && start_lev_bytes == 2470000,
	       "second download: the 1.0.0 folder, its own pins; both revisions coexist");

	/* 5. Failure on the second stops the queue. */
	dl_state = AP_CT_DOWNLOAD_FAILED;
	snprintf(dl_detail, sizeof dl_detail, "Saphi lists another file size than this seed pins. Nothing was changed.");
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && !AP_SeedContentInstallBusy() && starts == 2 && rescans == 1,
	       "a failure stops: no third start, one rescan for the installed track");
	expect(strstr(message, "Baby T Park: Saphi lists another file size") && strstr(message, "Installed 1 before it") &&
	       strstr(message, "Play Solo publication also failed"),
	       "the message names the later failure and earlier publication failure");
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && starts == 2, "an idle tick does nothing");

	/* A first-track failure installs nothing and does not rescan. */
	rescans = 0; starts = 0; dl_state = AP_CT_DOWNLOAD_IDLE;
	expect(AP_SeedContentInstallStart(message, sizeof message), "restart");
	dl_state = AP_CT_DOWNLOAD_FAILED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && rescans == 0 && starts == 1 &&
	       !strstr(message, "Installed"), "first-track failure: no rescan, nothing claimed");

	/* 6. A room change stops the queue after the running download. */
	starts = 0; dl_state = AP_CT_DOWNLOAD_IDLE;
	expect(AP_SeedContentInstallStart(message, sizeof message), "restart for the room change");
	plan_epoch = 8;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 1 && AP_SeedContentInstallBusy(),
	       "the running download is waited for");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && !AP_SeedContentInstallBusy() && starts == 1 &&
	       strstr(message, "room changed"), "then the queue stops without another download");
	plan_epoch = 7;

	/* Unknown scan state is shown as needing a rescan, never as Ready. */
	ap_content_package_scan[1] = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].scan == AP_SEED_SCAN_UNKNOWN && ap_seed_row_state(&rows[1]) == AP_SEED_STATE_ATTENTION, "unscanned is not Ready");
	ap_custom_content_scanned = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[n - 1].scan == AP_SEED_SCAN_UNKNOWN, "Cortex Vortex before the first scan is not Ready");

	/* 8. The live track registry (row 10k). */
	ap_custom_content_scanned = 1;
	starts = 0; rescans = 0; dl_state = AP_CT_DOWNLOAD_IDLE;
	package(0, "baby-t-park", "1.0.2", current, 2470836, 115732, CTR_CT_MANAGER_READY);
	package(1, "acid-lake", "1.0.0", NULL, 810876, 458808, CTR_CT_MANAGER_NOT_INSTALLED);
	package_count = 2; plan_cortex = 0;
#define REG_LEV "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s", REG_LEV);
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s", REG_VRM);
	snprintf(reg_lev, sizeof reg_lev, REG_LEV);
	plan_epoch = 20; reg_refreshes = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	snprintf(path, sizeof path, "%s/track-registry-cache.json", assets_root);
	expect(reg_refreshes == 1 && !strcmp(reg_cache, path), "a missing open package fetches the registry, cache in assets");
	/* A fetch that ends before the next frame is still logged with its reason. */
	reg_state = AP_TRACK_REGISTRY_UNAVAILABLE;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(strstr(log_text, "track registry unavailable, no cached copy") != NULL, "a fast failure is logged");
	reg_state = AP_TRACK_REGISTRY_IDLE;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_MANUAL && rows[1].registry == AP_SEED_REGISTRY_CHECKING &&
	       strstr(ap_seed_source_text(&rows[1]), "checking"), "while it loads: no download yet, checking");
	reg_state = AP_TRACK_REGISTRY_LOADING;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(reg_refreshes == 1, "not asked again for the same room");
	/* Offline, no cache. */
	reg_state = AP_TRACK_REGISTRY_UNAVAILABLE;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_MANUAL && rows[1].registry == AP_SEED_REGISTRY_OFFLINE &&
	       !strcmp(ap_seed_source_text(&rows[1]), "No download (registry unavailable)"), "offline without cache: manual, says why");
	expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 0 && starts == 0,
	       "offline without cache: no download starts");
	/* Rescan asks again. */
	AP_SeedContentRegistryRetry();
	expect(reg_refreshes == 2, "Rescan fetches the registry again");
	/* A live match. */
	reg_state = AP_TRACK_REGISTRY_DONE; reg_source = AP_TRACK_REGISTRY_SOURCE_LIVE;
	reg_result = AP_TRACK_REGISTRY_MATCH; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_SAPHI && rows[1].registry == AP_SEED_REGISTRY_LIVE &&
	       !strcmp(ap_seed_source_text(&rows[1]), "Project Saphi (registry)"), "registry match: a Saphi download");
	expect(rows[0].registry == AP_SEED_REGISTRY_NONE && !strcmp(ap_seed_source_text(&rows[0]), "Project Saphi"),
	       "the compiled profile stays as it was");
	/* Cached copy: said on screen. */
	reg_source = AP_TRACK_REGISTRY_SOURCE_CACHED;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_CACHED && strstr(ap_seed_source_text(&rows[1]), "cached registry"),
	       "a cached-copy match says so");
	/* Install: the registry download with the room's pins and the key folder. */
	expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK && count == 1 &&
	       plan[0] == 1, "preview queues the registry track");
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && starts == 0,
	       "the install starts the registry download, not the compiled one");
	snprintf(path, sizeof path, "%s/acid-lake", tracks);
	expect(!strcmp(reg_root, path) && reg_track == 121 && reg_lev_id == 872 && reg_vrm_id == 873 &&
	       !strcmp(reg_pin_lev, REG_LEV) && !strcmp(reg_pin_vrm, REG_VRM) && reg_lev_bytes == 810876 && reg_vrm_bytes == 458808 &&
	       !strcmp(start_key, "acid-lake"),
	       "registry download: tracks/<key>, the located ids, the room's own pins");
	expect(strstr(log_text, "cached track registry") && strstr(log_text, "Saphi track 121"), "the log names the cached source");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && rescans == 1 && entries(path) == -1,
	       "success rescans; the hooks create no folder for a registry track");
	/* Not listed, not on Saphi: manual with the reason. */
	dl_state = AP_CT_DOWNLOAD_IDLE;
	reg_result = AP_TRACK_REGISTRY_NOT_ON_SAPHI; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_MANUAL && rows[1].registry == AP_SEED_REGISTRY_NOT_ON_SAPHI, "not on Saphi: manual");
	snprintf(reg_lev, sizeof reg_lev, "other"); reg_result = AP_TRACK_REGISTRY_MATCH; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_NOT_LISTED && rows[1].source == AP_SEED_SOURCE_MANUAL &&
	       !strcmp(ap_seed_source_text(&rows[1]), "No download (not registered)"), "other hashes: not registered");
	/* An unsafe track key refuses before any download. */
	/* A size off the pin: the registry disagrees with the room, no download. */
	snprintf(reg_lev, sizeof reg_lev, REG_LEV); reg_generation++;
	packages[1].vrm_bytes = 458809;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_CONFLICT && rows[1].source == AP_SEED_SOURCE_MANUAL, "size off the pin: manual");
	packages[1].vrm_bytes = 458808; reg_generation++;
	snprintf(packages[1].content_id, sizeof packages[1].content_id, "%s", "../escape");
	reg_starts = 0;
	expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 0, "an unsafe key refuses the install");
	snprintf(packages[1].content_id, sizeof packages[1].content_id, "%s", "acid-lake");
	/* A4-2: the built-in source table, for a package the registry does not list. */
	snprintf(reg_lev, sizeof reg_lev, "other"); reg_result = AP_TRACK_REGISTRY_MATCH; reg_generation++;
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s",
	         "286d6574d87e158d78cc89986f16b8b51e5b94f1b153574ea9358582e32c6ba1");
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s",
	         "bc19e0e64c89c4c6b7afbf3e33225bc640aeb10cf64f58a0cde7089620b016c4");
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_SAPHI && rows[1].registry == AP_SEED_REGISTRY_TABLE &&
	       !strcmp(ap_seed_source_text(&rows[1]), "Project Saphi (built-in list)") && rows[1].source_hint[0] == '\0',
	       "a Saphi hit in the table is a Saphi download when the registry does not list it");
	reg_starts = 0; dl_state = AP_CT_DOWNLOAD_IDLE;
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && reg_track == 123 &&
	       reg_lev_id == 885 && reg_vrm_id == 886 && !strcmp(reg_pin_lev, packages[1].lev_sha256) &&
	       reg_lev_bytes == 810876 && reg_vrm_bytes == 458808,
	       "the install uses the table's Saphi ids with the room's own pins");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	AP_SeedContentInstallTick(message, sizeof message);
	dl_state = AP_CT_DOWNLOAD_IDLE;
	snprintf(reg_lev, sizeof reg_lev, "%s", packages[1].lev_sha256); reg_vrm = packages[1].vrm_sha256;
	packages[1].vrm_bytes = 458809; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_CONFLICT && rows[1].source == AP_SEED_SOURCE_MANUAL,
	       "a size the registry disagrees with is never overridden by the table");
	packages[1].vrm_bytes = 458808; reg_vrm = REG_VRM; reg_generation++;
	reg_result = AP_TRACK_REGISTRY_NOT_ON_SAPHI; snprintf(reg_lev, sizeof reg_lev, "%s", packages[1].lev_sha256);
	reg_vrm = packages[1].vrm_sha256; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_NOT_ON_SAPHI && rows[1].source == AP_SEED_SOURCE_MANUAL,
	       "a live \"not on Saphi\" answer is never overridden by the table");
	/* An old cached registry records Sid's House as patch-only. Its newly
	   registered Saphi pair is byte-identical to the patch version. */
	reg_source = AP_TRACK_REGISTRY_SOURCE_CACHED;
	reg_expected_lev_bytes = packages[1].lev_bytes = 733040;
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s",
	         "985663bf855f45fd8b71fe23ada322effb738c5fcf55cbd6c2710f95c631b112");
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s",
	         "cab7eda4763a754cfda17d9b4a94f467df3ed5e01c38fe17ee1f7bc22fe922d6");
	snprintf(reg_lev, sizeof reg_lev, "%s", packages[1].lev_sha256);
	reg_vrm = packages[1].vrm_sha256; reg_generation++;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_NOT_ON_SAPHI && rows[1].source == AP_SEED_SOURCE_MANUAL &&
	       !strcmp(rows[1].source_hint, "Import nightmarefueled.xdelta (slot 55). Also in LRG2Pancho.xdelta."),
	       "an old registry's patch-only result preserves the import hint for a shared Saphi and patch pair");
	reg_source = AP_TRACK_REGISTRY_SOURCE_LIVE;
	reg_expected_lev_bytes = packages[1].lev_bytes = 810876;
	reg_vrm = REG_VRM; reg_result = AP_TRACK_REGISTRY_MATCH; snprintf(reg_lev, sizeof reg_lev, "other"); reg_generation++;
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s",
	         "f59b5f953babac7b781916ef8aa0d5e9c1553d6056a8d760d46434c3c3c3ac86");
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s",
	         "759df093516ba90ac36565a3529b634cfa77923cbaba7a122153ba027bac29c6");
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_MANUAL && !strcmp(rows[1].source_hint,
	       "Import Lockbox_Adventure.xdelta (slot 7) from ctrcustomtracks.com/lockbox-adventure/."),
	       "an xdelta hit stays manual and carries the import sentence");
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s", REG_LEV);
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s", REG_VRM);
	snprintf(reg_lev, sizeof reg_lev, REG_LEV); reg_generation++;
	/* Live this session and a new room: no new fetch; all open packages Ready: none either. */
	reg_source = AP_TRACK_REGISTRY_SOURCE_LIVE; plan_epoch = 21; reg_refreshes = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(reg_refreshes == 0, "the live copy of this session serves the next room");
	reg_source = AP_TRACK_REGISTRY_SOURCE_CACHED; plan_epoch = 22;
	ap_content_package_scan[1] = CTR_CT_MANAGER_READY + 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(reg_refreshes == 0, "no fetch when every open package is Ready");
	ap_content_package_scan[1] = CTR_CT_MANAGER_NOT_INSTALLED + 1; plan_epoch = 23;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(reg_refreshes == 1, "a cached copy is refreshed for a new room");

	/* 9. A4-74: only a track whose author said yes is offered for download. */
	expect(consent_refreshes >= 1 && !strcmp(consent_assets, assets_root), "a missing package fetches the permission list");
	reg_source = AP_TRACK_REGISTRY_SOURCE_LIVE; reg_state = AP_TRACK_REGISTRY_DONE; reg_result = AP_TRACK_REGISTRY_MATCH;
	snprintf(reg_lev, sizeof reg_lev, REG_LEV); reg_vrm = REG_VRM; reg_generation++;
	dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0; starts = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].source == AP_SEED_SOURCE_SAPHI && rows[1].saphi_track_id == 121 && perm_last_track == 121,
	       "an allowed registry track stays a Saphi download, checked by its Saphi track id");
	perm_deny[0] = 121; perm_deny_count = 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	{
		char instruction[256];
		ap_seed_instruction(&rows[1], instruction, sizeof instruction);
		expect(rows[1].source == AP_SEED_SOURCE_NOT_ALLOWED && rows[1].saphi_track_id == 121 &&
		       !strcmp(rows[1].permission, "The author has not allowed in-game download.") &&
		       !strcmp(ap_seed_source_text(&rows[1]), "No download (author has not allowed it)") &&
		       strstr(instruction, "projectsaphi.com/tracks/121") && strstr(instruction, "tracks/acid-lake/original"),
		       "a registry track whose author has not said yes: shown, with its source page and folder");
	}
	expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_MANUAL_ONLY &&
	       strstr(message, "has not allowed"), "Install missing explains instead of queueing it");
	expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 0 && starts == 0,
	       "and starts no download");
	/* With an allowed compiled profile missing too: only that one is queued. */
	package(0, "baby-t-park", "1.0.2", current, 2470836, 115732, CTR_CT_MANAGER_NOT_INSTALLED);
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[0].source == AP_SEED_SOURCE_SAPHI && rows[0].saphi_track_id == 101 &&
	       AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK && count == 1 && plan[0] == 0,
	       "an allowed and a not-allowed missing track: only the allowed one is queued");
	/* The compiled Baby T Park download when its author has not said yes. */
	perm_deny[1] = 101; perm_deny_count = 2;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[0].source == AP_SEED_SOURCE_NOT_ALLOWED && rows[0].saphi_track_id == 101 &&
	       !AP_SeedContentInstallStart(message, sizeof message) && starts == 0 && reg_starts == 0,
	       "the compiled Baby T Park download is gated too");
	/* The built-in source table (A4-2) is gated the same way. */
	snprintf(reg_lev, sizeof reg_lev, "other"); reg_generation++;
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s",
	         "286d6574d87e158d78cc89986f16b8b51e5b94f1b153574ea9358582e32c6ba1");
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s",
	         "bc19e0e64c89c4c6b7afbf3e33225bc640aeb10cf64f58a0cde7089620b016c4");
	perm_deny[2] = 123; perm_deny_count = 3;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_TABLE && rows[1].source == AP_SEED_SOURCE_NOT_ALLOWED &&
	       rows[1].saphi_track_id == 123, "a built-in table track whose author has not said yes is not offered");
	/* Cortex Vortex is bundled and untouched by the check. */
	plan_cortex = 1; ap_content_cortex_ready = 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(n == 3 && rows[2].source == AP_SEED_SOURCE_BUNDLED && !rows[2].permission[0], "Cortex Vortex is untouched");
	ap_content_cortex_ready = 0;
	ap_content_cortex_load_error = CTR_CT_MANAGER_LOAD_FAILED + 1;
	ap_content_package_scan[0] = CTR_CT_MANAGER_LOAD_FAILED + 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(n == 3 && rows[0].scan == AP_SEED_SCAN_LOAD_FAILED && rows[2].scan == AP_SEED_SCAN_LOAD_FAILED &&
	       ap_seed_row_state(&rows[0]) == AP_SEED_STATE_ATTENTION && !ap_seed_row_downloadable(&rows[0]),
	       "a loader refusal stays distinct from missing files for packages and Cortex Vortex");
	ap_seed_instruction(&rows[2], message, sizeof message);
	expect(strstr(message, "client log") && !strstr(message, "install path"), "a generic refusal points to the reason in the log");
	ap_content_package_scan[0] = CTR_CT_MANAGER_PATH_TOO_LONG + 1;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	ap_seed_instruction(&rows[0], message, sizeof message);
	expect(n == 3 && rows[0].scan == AP_SEED_SCAN_PATH_TOO_LONG && strstr(message, "Shorten the install path"),
	       "a confirmed path length refusal offers the path workaround");
	plan_cortex = 0;
	{
		const int before = consent_refreshes;
		AP_SeedContentRegistryRetry();
		expect(consent_refreshes == before + 1, "Rescan asks for the permission list again");
	}
	perm_deny_count = 0;

	/* 10. Merged mode builds (`relic_files`): the relic pair is a second
	   download of the same entry, found by the relic pins in the built-in
	   table (Toasty Terrace 1.3.0 and 1.3.1 share a VRM), installed under its
	   own package identity, and skipped when it is already there. */
	package(1, "toasty-terrace", "1.3.0", NULL, 2000000, 458808, CTR_CT_MANAGER_NOT_INSTALLED);
	package_count = 2;
	snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s", "fcda4022f54a8c70686848f18d6d20f62ab1ba9abb72c783ea92beb21d399502");
	snprintf(packages[1].vrm_sha256, sizeof packages[1].vrm_sha256, "%s", "1b63009099af915b6f7a0f1a0afbab54754caed515a64f336897c87b458cecaf");
	snprintf(packages[1].uuid, sizeof packages[1].uuid, "%s", "0f0e0d0c-0b0a-4908-8706-222222222222");
	packages[1].has_relic_files = 1;
	snprintf(packages[1].relic_lev_sha256, sizeof packages[1].relic_lev_sha256, "%s", "c62b6b949ab505a1f579ebe0124b1d0d291edfa2b9b6a2367c156cc637cdf4cc");
	snprintf(packages[1].relic_vrm_sha256, sizeof packages[1].relic_vrm_sha256, "%s", packages[1].vrm_sha256);
	snprintf(packages[1].relic_revision, sizeof packages[1].relic_revision, "1.3.1");
	packages[1].relic_lev_bytes = 2100000; packages[1].relic_vrm_bytes = 458808;
	packages[1].has_relic_targets = 1;
	packages[1].relic_targets[0] = 96000; packages[1].relic_targets[1] = 86400; packages[1].relic_targets[2] = 76800;
	ap_content_package_scan[0] = CTR_CT_MANAGER_READY + 1;
	reg_result = AP_TRACK_REGISTRY_MATCH; reg_state = AP_TRACK_REGISTRY_DONE; reg_source = AP_TRACK_REGISTRY_SOURCE_LIVE;
	snprintf(reg_lev, sizeof reg_lev, "other"); reg_vrm = REG_VRM; reg_generation++;
	plan_epoch = 30; dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0; starts = 0; rescans = 0;
	pair_installed[0] = pair_installed[1] = 0;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(rows[1].registry == AP_SEED_REGISTRY_TABLE && rows[1].source == AP_SEED_SOURCE_SAPHI,
	       "a package with relic_files is offered through its main pair's table row");
	expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK &&
	       count == 1 && bytes == 5017616, "review counts both missing file sets");
	{
		struct AP_SeedReview review;
		ap_seed_review_capture(&review, plan_epoch, rows, plan, count);
		pair_installed[0] = 1;
		expect(!AP_SeedContentInstallReviewed(&review, message, sizeof message) && !reg_starts &&
		       strstr(message, "Review again"), "a changed file set invalidates the previous review");
		expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK &&
		       bytes == 2558808, "Relic-only repair excludes the main pair");
		pair_installed[0] = 0;
		pair_installed[1] = 1;
		expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_OK &&
		       bytes == 2458808, "main-only repair excludes the Relic pair");
		pair_installed[1] = 0;
	}
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && reg_track == 39 && reg_lev_id == 353 &&
	       reg_vrm_id == 354 && !strcmp(reg_pin_lev, packages[1].lev_sha256) && !strcmp(shared_version, "1.3.0") &&
	       !strcmp(start_uuid, packages[1].uuid), "the main pair downloads first, under the room's identity");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 1 && AP_SeedContentInstallBusy() && reg_starts == 2 &&
	       strstr(message, "Relic Race files") && rescans == 0, "success of the main pair starts the relic pair in the same entry");
	expect(reg_track == 39 && reg_lev_id == 355 && reg_vrm_id == 356 && !strcmp(reg_pin_lev, packages[1].relic_lev_sha256) &&
	       !strcmp(reg_pin_vrm, packages[1].relic_vrm_sha256) && reg_lev_bytes == 2100000 && reg_vrm_bytes == 458808 &&
	       !strcmp(shared_version, "1.3.1") && strcmp(start_uuid, packages[1].uuid) != 0 &&
	       !strcmp(start_uuid + 1, packages[1].uuid + 1) && !strcmp(start_key, "toasty-terrace"),
	       "the relic download carries the relic pins, ids, revision and its own package UUID");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && !AP_SeedContentInstallBusy() && reg_starts == 2 &&
	       rescans == 1, "success of the relic pair ends the entry: one track installed, one rescan");
	/* The main pair is already installed: only the relic pair downloads. */
	pair_installed[0] = 1; pair_installed[1] = 0;
	dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && reg_lev_id == 355 &&
	       strstr(message, "Relic Race files"), "an installed main pair downloads the relic pair alone");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && reg_starts == 1, "and finishes without a third download");
	/* The relic pair is installed already: the main pair alone. */
	pair_installed[0] = 0; pair_installed[1] = 1;
	dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && reg_lev_id == 353, "a present relic pair is not downloaded again");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && reg_starts == 1, "the entry ends after the main pair");
	/* A relic pair no source knows: the install refuses, nothing starts. */
	pair_installed[0] = 1; pair_installed[1] = 0;
	snprintf(packages[1].relic_lev_sha256, sizeof packages[1].relic_lev_sha256, "%s", "00");
	dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
	expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 0 && strstr(message, "instructions"),
	       "a relic pair with no Saphi source is refused before anything downloads");
	pair_installed[0] = 0;
	expect(AP_SeedContentInstallPreview(plan, &count, &bytes, message, sizeof message) == AP_SEED_PLAN_MANUAL_ONLY &&
	       !count && !reg_starts, "a missing Relic source excludes the entire split track from review");
	/* A failure on the relic pair stops the queue like any other. */
	snprintf(packages[1].relic_lev_sha256, sizeof packages[1].relic_lev_sha256, "%s", "c62b6b949ab505a1f579ebe0124b1d0d291edfa2b9b6a2367c156cc637cdf4cc");
	pair_installed[0] = 0; pair_installed[1] = 0;
	dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
	expect(AP_SeedContentInstallStart(message, sizeof message), "restart for the relic failure");
	dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
	AP_SeedContentInstallTick(message, sizeof message);
	dl_state = AP_CT_DOWNLOAD_FAILED;
	snprintf(dl_detail, sizeof dl_detail, "The downloaded LEV does not match the pinned file. Nothing was installed.");
	expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && !AP_SeedContentInstallBusy() && reg_starts == 2 &&
	       strstr(message, "does not match the pinned file"), "a relic download failure stops the queue and names the failure");
	/* Fix round 1: a main pair no source knows (installed by hand or by a patch
	   import) does not keep its relic pair from downloading. */
	{
		char keepLev[65];
		snprintf(keepLev, sizeof keepLev, "%s", packages[1].lev_sha256);
		snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s", "1111111111111111111111111111111111111111111111111111111111111111");
		pair_installed[0] = 0; pair_installed[1] = 0;
		n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
		expect(rows[1].source != AP_SEED_SOURCE_SAPHI, "no source for the main pair, not installed: no download is offered");
		dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
		expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 0,
		       "a main pair no source knows and that is missing is not downloaded");
		pair_installed[0] = 1; pair_installed[1] = 0;
		n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
		expect(rows[1].source == AP_SEED_SOURCE_SAPHI, "an installed main pair no source knows: the relic pair's source is offered");
		dl_state = AP_CT_DOWNLOAD_IDLE; reg_starts = 0;
		expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && reg_lev_id == 355 &&
		       reg_vrm_id == 356 && !strcmp(reg_pin_lev, packages[1].relic_lev_sha256) && !strcmp(shared_version, "1.3.1") &&
		       strstr(message, "Relic Race files"), "the relic pair downloads on its own source");
		dl_state = AP_CT_DOWNLOAD_SUCCEEDED;
		expect(AP_SeedContentInstallTick(message, sizeof message) == 0 && reg_starts == 1, "and the entry ends without a main download");
		pair_installed[0] = 1; pair_installed[1] = 1;
		n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
		expect(rows[1].source != AP_SEED_SOURCE_SAPHI, "both pairs present: nothing is offered");
		snprintf(packages[1].lev_sha256, sizeof packages[1].lev_sha256, "%s", keepLev);
	}
	pair_installed[0] = pair_installed[1] = 0;
	packages[1].has_relic_files = 0;

	/* Completed scan, then leave Adventure. A stale selection used to open
	   This Seed's legacy Baby T Park row after the plan was cleared. */
	package(0, "nina-s-nightmare", "1.0.3", NULL, 1574284, 458808, CTR_CT_MANAGER_NOT_INSTALLED);
	package_count = 1;
	plan_epoch++;
	ctr_content_package *p = &packages[0];
	strcpy(p->display_name, "Nina's Nightmare");
	strcpy(p->author, "Lockheart");
	strcpy(p->uuid, "2a22c2c3-118e-5635-8012-4d508cf7bc20");
	strcpy(p->lev_sha256, "7fc42abb12130c546a7b500815a3d3a372c4178f4f063b56460730443f4ea0a0");
	strcpy(p->vrm_sha256, "b5a9905448bbd18cb26609c778f93f6cc8d9dad155a955d143b091db0a80e784");
	p->has_relic_files = 1;
	strcpy(p->relic_revision, "1.0.2");
	strcpy(p->relic_lev_sha256, "1d6cd638c004cce3be2b018bc9fb6579cbca99f7474ae821e86b69061331ef10");
	strcpy(p->relic_vrm_sha256, "d430ba4b735c52e7cf1a0adb0f3a6bbbd66f7cde5c429e9f7b90c9638974ebea");
	p->relic_lev_bytes = 1547912; p->relic_vrm_bytes = 458808;
	pair_installed[0] = 1;
	ap_custom_content_scanned = ap_custom_content_seed_selected = ap_custom_content_required = 1;
	reg_starts = starts = 0; dl_state = AP_CT_DOWNLOAD_IDLE;
	n = AP_SeedContentRows(rows, AP_SEED_ROWS_MAX);
	expect(n == 1 && !strcmp(rows[0].title, p->display_name) && !strcmp(rows[0].revision, "1.0.3") &&
	       !strcmp(rows[0].relic_revision, "1.0.2") && rows[0].main_present && !rows[0].relic_present &&
	       rows[0].saphi_track_id == 125, "This Seed identifies Nina's missing Relic edition");
	expect(AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && !starts &&
	       reg_track == 125 && reg_lev_id == 940 && reg_vrm_id == 941 && !strcmp(start_key, p->content_id) &&
	       !strcmp(shared_version, "1.0.2") && !strcmp(reg_pin_lev, p->relic_lev_sha256) &&
	       !strcmp(reg_pin_vrm, p->relic_vrm_sha256), "repair targets only Nina's 1.0.2 Relic files");
	dl_state = AP_CT_DOWNLOAD_FAILED;
	AP_SeedContentInstallTick(message, sizeof message);
	expect(AP_CustomContentSeedSelected(), "a loaded plan keeps its selection");
	/* A rejected reconnect clears the plan before another preflight. */
	plan_active = config_active = 0;
	expect(!AP_CustomContentSeedSelected(), "a rejected replacement cannot expose the legacy fallback");
	config_active = 1;
	expect(!AP_CustomContentSeedSelected(), "no legacy descriptor means no legacy row");
	ctr_cfg.custom_tracks_ok = 1;
	expect(AP_CustomContentSeedSelected(), "a real legacy selection still works");
	ctr_cfg.custom_tracks_ok = 0;
	plan_active = 1;
	AP_Net_LeaveSave();
	expect(!AP_SeedContentActive() && !ap_custom_content_seed_selected && !ap_custom_content_required &&
	       !ap_custom_content_scanned, "leaving a scanned save cannot expose a legacy Baby T Park row");
	expect(!AP_SeedContentInstallStart(message, sizeof message) && reg_starts == 1 && !starts,
	       "departed room offers no repair");

	snprintf(path, sizeof path, "rm -rf '%s'", assets_root);
	if (system(path) != 0) return 2;
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src, exe = Path(tmp) / "seed_hooks.c", Path(tmp) / "seed_hooks"
    src.write_text(prelude + stubs + leave + selected + hooks + tests, encoding="utf-8")
    subprocess.run(["cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-Wno-format-truncation",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    "-I" + str(root), "-I" + str(root / "include"), "-I" + str(root / "ap"),
                    str(src), "-o", str(exe)], check=True, cwd=root)
    subprocess.run([str(exe)], check=True, cwd=root)
print("PASS: Current Seed hooks: rows and sources, refusals before download, exact pins and descriptor metadata per "
      "revision, no second room folder, failure and room-change stops, registry rows (live, cached, "
      "offline, not listed) and pinned registry downloads, and the track author permission check on every download source")
