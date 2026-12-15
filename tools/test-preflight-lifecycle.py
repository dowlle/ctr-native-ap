"""Exercise room admission and cancellation with a controllable worker.

The package and stamp checks use real files in test-custom-music-routes-production.
Here no test relies on a worker winning a race against the game's next tick.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
content = (root / "ap/ap_hooks_custom_content.c").read_text()
net = (root / "ap/ap_hooks_net.c").read_text()
start = content.rindex("#ifdef CTR_CUSTOM_PACKAGES", 0, content.index("static struct CustomPackageIndex *ap_content_job;"))
end = content.index("const struct CustomTrackManagerStatus *AP_CustomContentStatus(void)", start)
leave = net[net.index("void AP_Net_LeaveSave(void)"):net.index("static void AP_TimeCheckJournal")]
shutdown = net[net.index("void AP_Net_Shutdown(void)"):net.index("// Longest host")]
platform = (root / "platform/native_platform.c").read_text()
menu = (root / "game/230/MM_MenuFlow.c").read_text()
update = (root / "ap/ap_update.c").read_text()
close_window = platform[platform.index("internal void Platform_ExitClean(void)"):platform.index("internal void Platform_UpdateHostAltKeyState")]
quit_menu = "static void quit_menu(void) { int choose = LNG_QUIT;\n" + menu[menu.index("if (choose == LNG_QUIT)"):menu.index("\n}", menu.index("if (choose == LNG_QUIT)"))+2]
quit_update = update[update.index("static void AP_UpdateQuit(void)"):update.index("static void AP_UpdateRestart(void)")]
source = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#define CTR_CUSTOM_PACKAGES
#define CTR_CUSTOM_TRACKS
#define CTR_AP
#define AP_CONTENT_MAX_PACKAGES 2
enum { CTR_CT_MANAGER_NOT_INSTALLED, CTR_CT_MANAGER_READY, CTR_CT_MANAGER_INCOMPATIBLE };
struct CustomTrackManagerStatus { int state; char detail[128]; };
struct CustomTrackManagerRequirement { int unused; };
struct CustomPackageIndex { int cancelled; };
struct AP_ContentScan { struct CustomPackageIndex *store; };
typedef struct {
    char revision[8], relic_revision[8], uuid[37], lev_sha256[65], vrm_sha256[65],
         relic_lev_sha256[65], relic_vrm_sha256[65];
    int lev_bytes, vrm_bytes, has_relic_files, relic_lev_bytes, relic_vrm_bytes;
} ctr_content_package;
static struct { int custom_tracks_ok, custom_tracks_seen; } ctr_cfg;
static struct CustomTrackManagerStatus ap_custom_content_status;
static int ap_content_package_ready[2], ap_content_package_scan[2], ap_content_descriptor_publication[2];
static int ap_content_files[2], ap_state_gen, ap_custom_content_seed_selected, ap_custom_content_required;
static int ap_content_package_index, ap_custom_content_scanned, ap_content_cortex_ready;
static int ap_cortex_track_content_required, ap_oxide_final_content_required, ap_custom_content_gate_cached;
static int live, completion, queued, launches, scans, published, synchronous, race, busy, fail_start, clears;
static uint64_t epoch = 1;
static struct CustomPackageIndex job[2];
static ctr_content_package pkg = {.has_relic_files = 1};
static uint64_t ap_content_plan_epoch(void) { return epoch; }
#define ap_content_plan_active() (epoch != 0)
#define ap_content_plan_package(i) ((i) == 0 ? &pkg : NULL)
#define ap_content_plan_cortex() 1
#define NativeAssets_GetAssetDir() "/assets"
#define LOAD_IsOpen_RacingOrBattle() race
#define CustomTrack_StandaloneBusy() busy
#define CustomTrack_ClearSeedDescriptor() do { assert(!busy); clears++; } while(0)
#define CustomTrack_ClearGarageVenueDescriptors() ((void)0)
#define AP_ContentScanCortex(x) 1
#define AP_GarageVenuePreflight() ((void)0)
#define AP_CustomContentLogStatus(x) ((void)0)
#define CustomPackage_QueuePair(...) (++queued)
#define CustomPackage_VerifyQueued(x) (++synchronous)
#define AP_Solo_BeforeReconnect() ((void)0)
#define AP_LooksConnectReset() ((void)0)
#define ap_net_shutdown() ((void)0)
#define ap_net_leave_save() (epoch = 0)
#define AP_NetResetSaveState() ((void)0)
#define AP_CharSwap_ConnectReset() ((void)0)
#define AP_CapabilitySelectConnectReset() ((void)0)
#define ctr_cfg_active() 0
#define CustomTrackManager_ScanPackage(...) assert(0)
#define AP_CustomContentBuildRequirement(x) ((void)(x))
#define CustomTrackManager_Preflight(...) assert(0)
#define AP_CustomContentActivateReady() 0
static struct CustomPackageIndex *CustomPackage_IndexStore(const char *assets) {
    for (int i=0;i<2;++i) if (!(live & (1<<i))) {
        live |= 1<<i; job[i].cancelled=0; return job+i;
    }
    assert(0); return NULL;
}
static void CustomPackage_FreeIndex(struct CustomPackageIndex *index) {
    if (!index) return;
    int mask = 1<<(index-job);
    assert(live & mask); live &= ~mask;
}
static int CustomPackage_StartQueued(struct CustomPackageIndex *index) {
    assert(live==1 && index==job); ++launches; return !fail_start;
}
static void CustomPackage_CancelQueued(struct CustomPackageIndex *index) {
    if (index) index->cancelled=1;
}
static int CustomPackage_PollQueued(struct CustomPackageIndex *index,const char *assets) {
    assert(index==job && (live&1));
    return completion && index->cancelled ? -1 : completion;
}
static int AP_ContentScanPackage(int i,int finalize,struct CustomTrackManagerStatus *s,struct AP_ContentScan *scan) {
    assert(!scan->store->cancelled && i==0 && finalize);
    ++scans; ++published; s->state=CTR_CT_MANAGER_READY;
    return 1;
}
static int exits;
#define internal static
#define LNG_QUIT 1
#define AP_Solo_Shutdown() ((void)0)
#define NativeRenderer_CaptureWindowGeometry() ((void)0)
#define NativeConfig_Save() ((void)0)
#define exit(code) do { assert(!live && !ap_content_job && !ap_content_pending_epoch); ++exits; } while(0)
""" + content[start:end] + shutdown + leave + close_window + quit_menu + quit_update + r"""
int main(void) {
    ap_content_package_ready[0]=ap_content_files[0]=ap_content_package_scan[0]=1;
    ap_content_descriptor_publication[0]=ap_custom_content_gate_cached=ap_content_cortex_ready=1;
    AP_ContentConnectPreflight();
    assert(launches==1 && queued==2 && live && ap_content_pending_epoch==epoch);
    assert(ap_custom_content_required && !ap_content_package_ready[0] && !ap_content_files[0]);
    assert(!ap_content_package_scan[0] && !ap_content_descriptor_publication[0]);
    assert(!ap_content_cortex_ready && !ap_custom_content_gate_cached);
    for(int i=0;i<200;++i) AP_ContentPollPreflight();
    assert(!published && !scans);
    completion=1;
    busy=1; AP_ContentPollPreflight();
    busy=0; race=1; AP_ContentPollPreflight();
    assert(!published && live);
    race=0; AP_ContentPollPreflight();
    assert(published==1 && !live && !ap_content_pending_epoch && ap_content_package_ready[0]);
    AP_ContentConnectPreflight();
    ++epoch; AP_ContentPollPreflight();
    assert(published==1 && !live && !ap_content_pending_epoch);
    AP_ContentConnectPreflight();
    AP_ContentConnectPreflight(); // same epoch but a new connection
    ++epoch; AP_ContentConnectPreflight(); // queue only the last request
    assert(launches==3 && ap_content_restart);
    AP_ContentPollPreflight();
    assert(published==1 && launches==4 && ap_content_pending_epoch==epoch);
    AP_ContentPollPreflight();
    assert(published==2 && !live);
    AP_ContentConnectPreflight();
    AP_CustomContentPreflightSeed(1); // explicit rescan wins
    AP_ContentPollPreflight();
    assert(published==3 && synchronous==1 && !live);
    AP_ContentConnectPreflight();
    completion=-1; AP_ContentPollPreflight(); // store changed
    assert(published==4 && synchronous==2 && !live);
    fail_start=1; AP_ContentConnectPreflight(); fail_start=0;
    assert(published==5 && synchronous==3 && !live);
    int before=clears;
    busy=1; AP_ContentConnectPreflight(); busy=0;
    assert(published==6 && synchronous==4 && !live && clears==before);
    AP_ContentConnectPreflight();
    completion=1; AP_Net_Shutdown(); AP_ContentPollPreflight();
    assert(!strstr(ap_custom_content_status.detail,"Checking") && !ap_content_pending_epoch);
    assert(published==6 && !live);
    AP_ContentConnectPreflight();
    AP_Net_LeaveSave(); AP_ContentPollPreflight();
    assert(published==6 && !live && !ap_custom_content_required && !ap_content_pending_epoch);
    epoch=5; AP_ContentConnectPreflight(); AP_ContentShutdownPreflight(); AP_ContentShutdownPreflight();
    assert(!live && !ap_content_pending_epoch);
    AP_ContentConnectPreflight(); assert(live); Platform_ExitClean();
    AP_ContentConnectPreflight(); assert(live); quit_menu();
    AP_ContentConnectPreflight(); assert(live); AP_UpdateQuit();
    assert(exits==3 && !live);
    AP_ContentShutdownPreflight(); // later idempotent Platform_Shutdown fallback
    puts("PASS pending admission, loader hold, replacement, cancellation, rescan, restart and shutdown");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "preflight"
    subprocess.run(["cc", "-std=c99", "-x", "c", "-", "-o", str(exe)], input=source, text=True, check=True)
    subprocess.run([exe], check=True)
