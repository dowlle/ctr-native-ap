"""Run the production store-job lifecycle while verification is held open.

The verifier is a controlled dependency: it cannot finish before the main
thread releases it. This detects a blocking start/poll/cancel without timing
assertions. Descriptor publication and child handoff are instrumented.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ap/ap_solo.cpp").read_text()

def function(signature):
    start = source.index(signature + "\n{")
    return source[start:source.index("\n}\n", start) + 3]

fixture = r'''
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <future>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <platform/native_custom_track_library.h>
#include "ap/ap_track_collections.h"
#include "ap/ap_solo.h"
#include "ap/ap_solo_logic.hpp"
#define CTR_CUSTOM_PACKAGES
enum JobKind { JOB_NONE, JOB_TRACKS, JOB_SAVE_ROOM_YAML };
bool StartTrackPublication(const std::vector<std::string>& args, JobKind kind = JOB_TRACKS);
static const uint64_t kQuickLimitMs = 60000;
struct Child { void release() {} void kill() {} };
static struct {
    Child child; JobKind kind = JOB_NONE; int state = AP_SOLO_JOB_IDLE;
    std::string phase, errorText, errorOption, resultRoom;
    nlohmann::json result;
    APSoloPoolRoll roll;
} g_job;
static bool runtime = true, linked = false;
namespace fs = std::filesystem;
static std::string g_optionOverridesFile, g_playersFile;
static std::string g_trackSource;
static std::string ExportSources() { return R"({"validated":true})"; }
static bool WriteJobSidecar(const std::string &contents, const char *stem, std::string &path) {
    assert(std::string(stem) == "export-sources" && nlohmann::json::parse(contents)["validated"] == true);
    path = "export-sources.json";
    std::ofstream(path) << contents;
    return true;
}
extern "C" int AP_Solo_RuntimePresent(void) { return runtime; }
static bool SoloRootIsLink() { return linked; }
static std::string AssetsDir() { return "test-assets"; }
static void JobFail(const std::string&, const std::string& msg, const std::string&) {
    g_job.state = AP_SOLO_JOB_FAILED; g_job.errorText = msg;
}
static void Log(const std::string&) {}
bool TrackPublicationBusy();
static int spawned, applied;
static std::vector<std::string> childArgs;
static bool JobStart(JobKind kind, const std::vector<std::string>& args, uint64_t limit) {
    assert(!TrackPublicationBusy() && g_job.state == AP_SOLO_JOB_IDLE);
    assert(kind == g_job.kind && limit == kQuickLimitMs);
    childArgs = args; spawned++; g_job.state = AP_SOLO_JOB_RUNNING;
    return true;
}
'''
start = source.index("struct StorePublication\n{")
fixture += source[start:source.index("void PublishStoreEntry(", start)]
start = source.index("std::future<StorePublication> g_trackPublication;")
fixture += source[start:source.index("} // namespace", start)]
start = source.index("int g_storePublicationOutcome")
fixture += source[start:source.index("} // namespace", start)]
fixture += r'''
static std::atomic<bool> entered{false}, releaseWorker{false};
static int verifierFailure;
static bool publishFailure;
static std::thread::id frameThread;
static StorePublication CollectInstalledStore(const std::string& assets, const std::string& pin,
                                             const std::atomic<bool>* cancel) {
    assert(std::this_thread::get_id() != frameThread);
    assert(assets == "test-assets" && pin.empty());
    entered.store(true);
    while (!releaseWorker.load() && !cancel->load()) std::this_thread::yield();
    StorePublication r; r.failed = verifierFailure; r.error = "damaged package";
    for (int i = 0; i < 118; i++) r.descriptors.push_back({1, std::to_string(i), "1", "{}", "Track " + std::to_string(i), ""});
    return r;
}
static bool ApplyStoreDescriptor(const StorePublication::Descriptor& d, const StorePublication&, std::string& message) {
    assert(std::this_thread::get_id() == frameThread);
    applied++;
    if (publishFailure && applied % 2) message = "Track " + d.key + " 1: solo/tracks is read-only";
    return !(publishFailure && applied % 2);
}
'''
for signature in ("std::string ReadSmallPlainFile(const fs::path &path, size_t limit)",
                  "int WriteNewFile(const fs::path &path, const std::string &text)",
                  "bool CopyText(char *dst, size_t size, const std::string &src)",
                  "void ClearOptionOverrides()", "bool StorePublicationBusy()", "void StartStoreWorker()",
                  "void SupersedeStorePublication(bool owe = false)", "void TickStorePublication()",
                  "bool TrackPublicationBusy()", "bool StartTrackPublication(const std::vector<std::string> &args, JobKind kind)",
                  "bool TickTrackPublication()", "void CancelTrackPublication()", "void FinishTrackPublication()",
                  'extern "C" int AP_Solo_TracksStart(const char *yamlPath)',
                  'extern "C" void AP_Solo_JobCancel(void)',
                  'extern "C" int AP_Solo_PublishInstalledStoreStart(void)',
                  'extern "C" int AP_Solo_PublishInstalledStorePoll(char *error, size_t errorSize)'):
    fixture += function(signature)
fixture += r'''
#define AP_SOLO_GETPID() getpid()
static std::string SoloPath(const std::string &name) { return "solo/" + name; }
static struct { int time[3]; } AP_CORTEX_RELIC_TARGETS = {{3,2,1}};
std::vector<APSoloModePair> AP_SoloKnownModePairs() {
    APSoloModePair p;
    p.raceLev.assign(64, 'a'); p.raceVrm.assign(64, 'b');
    p.relicLev.assign(64, 'c'); p.relicVrm.assign(64, 'd');
    return {p};
}
#include "ap/ap_track_collections.hpp"
static void enter() {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!entered.load()) {
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::yield();
    }
}
static void retire() {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (TrackPublicationBusy()) {
        int before = applied;
        TickTrackPublication();
        assert(applied - before <= 1);
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::yield();
    }
}
// The Library's publication (A3-46): ticks until Poll reports, at most one
// descriptor per tick, and returns what Poll said.
static int libraryRetire(std::string *error = nullptr) {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    char text[256];
    for (;;) {
        int before = applied;
        TickStorePublication();
        assert(applied - before <= 1);
        int outcome = AP_Solo_PublishInstalledStorePoll(text, sizeof text);
        if (outcome != 0) { if (error) *error = text; return outcome; }
        assert(std::chrono::steady_clock::now() < end);
        std::this_thread::yield();
    }
}
static void reset() {
    assert(!TrackPublicationBusy());
    entered = false; releaseWorker = false;
    g_job.state = AP_SOLO_JOB_IDLE; spawned = applied = 0;
    verifierFailure = 0; publishFailure = false;
}
int main() {
    frameThread = std::this_thread::get_id();
    reset();
    assert(AP_Solo_TracksStart("chosen.yaml")); enter();
    assert(g_job.state == AP_SOLO_JOB_RUNNING && g_job.phase == "Verifying installed tracks");
    for (int i = 0; i < 100; i++) assert(TickTrackPublication());
    assert(!spawned && !applied); // Frame has control while verifier is held.
    assert(!AP_Solo_TracksStart("other.yaml"));
    assert(g_trackSource == "chosen.yaml");
    g_optionOverridesFile = "cancel-options.json";
    std::ofstream(g_optionOverridesFile) << "[]";
    AP_Solo_JobCancel(); // Must return while the verifier is still held.
    assert(g_optionOverridesFile.empty() && !fs::exists("cancel-options.json"));
    assert(g_job.state == AP_SOLO_JOB_IDLE);
    retire(); assert(!spawned && !applied);

    reset(); assert(AP_Solo_TracksStart("chosen.yaml")); enter();
    releaseWorker = true; retire();
    assert(applied == 118 && spawned == 1);
    assert(childArgs == std::vector<std::string>({"tracks", "--assets", "test-assets", "--yaml", "chosen.yaml"}));

    reset();
    assert(StartTrackPublication({"export-ready-yaml", "[3,2,1]", "--assets", "test-assets"}, JOB_SAVE_ROOM_YAML));
    enter(); releaseWorker = true; retire();
    assert(childArgs == std::vector<std::string>({"export-ready-yaml", "[3,2,1]", "export-sources.json", "--assets", "test-assets"}));
    AP_Solo_JobCancel();
    assert(g_optionOverridesFile.empty() && !fs::exists("export-sources.json"));

    // Saving a collection preserves exact split builds. A replacement track
    // remains unselected, and external edits are never silently overwritten.
    reset();
    CustomTrackLibrary library{};
    CustomTrackLibraryEntry rows[2]{};
    library.entries = rows; library.count = 2;
    for (int i = 0; i < 2; ++i) {
        rows[i].installed = 1; rows[i].local.laps = 3;
        std::strcpy(rows[i].title, "Race"); std::strcpy(rows[i].version, "1");
        std::memset(rows[i].local.levSha256, 'a' + 2*i, 64);
        std::memset(rows[i].local.vrmSha256, 'b' + 2*i, 64);
    }
    assert(AP_CollectionOpen() == 0 && AP_CollectionEdit(-1, "Favorites", &library) == 1);
    assert(AP_CollectionToggle(0) == 1 && AP_CollectionSave() == 0);
    assert(AP_CollectionOpen() == 1 && AP_CollectionSize(0) == 1);
    assert(AP_CollectionEdit(-1, "Favorites", &library) < 0);
    assert(AP_CollectionEdit(0, "", &library) == 1 && AP_CollectionTrack(0)->picked);
    rows[1].installed = 0;
    assert(AP_CollectionEdit(0, "", &library) == 1 && AP_CollectionTrack(0)->missingRelic);
    rows[1].installed = 1;
    assert(AP_CollectionEdit(0, "", &library) == 1 && !AP_CollectionTrack(0)->missingRelic);
    assert(AP_CollectionExport(0, 1));
    enter(); releaseWorker = true; retire();
    assert(childArgs == std::vector<std::string>({"export-ready-yaml", "[3,2,1]", "export-sources.json", "--assets", "test-assets"}));
    auto group = nlohmann::json::parse(ReadSmallPlainFile("export-sources.json", 2048))["collection"];
    assert(group["solo"] == true && group["tracks"][0]["files"].get<std::string>().size() == 259);
    AP_Solo_JobCancel();

    // Sharing carries just one collection, never YAML options or a local path.
    const auto original = ReadSmallPlainFile("solo/collections.json", 4096);
    auto share = [](int index) {
        int size = AP_CollectionShare(index, nullptr, 0);
        assert(size > 0);
        std::string bytes(size, '!');
        assert(AP_CollectionShare(index, bytes.data(), size - 1) < 0 && bytes == std::string(size, '!'));
        assert(AP_CollectionShare(index, bytes.data(), size) == size);
        return nlohmann::json::parse(bytes);
    };
    auto review = [&](const std::string &s) { return AP_CollectionReview(s.data(), s.size(), &library); };
    auto reject = [&](const std::string &s) {
        assert(review(s) < 0 && !AP_CollectionReviewName() && AP_CollectionAccept() < 0);
        assert(ReadSmallPlainFile("solo/collections.json", 4096) == original);
    };
    auto shared = share(0);
    assert(shared.size() == 3 && shared["version"] == 1 && shared["name"] == "Favorites"
           && shared["tracks"] == group["tracks"]);
    reject(shared.dump()); // same name
    shared["name"] = "Friends";
    const auto valid = shared.dump();
    assert(review(valid) == 1 && !AP_CollectionReviewTrack(0)->missing);
    reject("invalid"); // invalidates prior review
    reject(valid + std::string(1, '\0') + "ignored");
    reject(std::string(AP_COLLECTION_SHARE_MAX + 1, ' '));
    reject("{\"version\":1," + valid.substr(1));
    auto repeated = valid;
    repeated.insert(repeated.find("\"files\""), "\"files\":0,");
    reject(repeated);
    reject(std::string(2000, '[') + valid + std::string(2000, ']'));
    for (const char *field : {"settings", "required_entries", "solo"}) {
        auto bad = shared; bad[field] = true; reject(bad.dump());
    }
    for (auto v : {CollectionJson(2), CollectionJson(true), CollectionJson(1.0)}) {
        auto bad = shared; bad["version"] = v; reject(bad.dump());
    }
    auto bad = shared; bad["name"] = "  "; reject(bad.dump());
    bad = shared; bad["name"] = std::string(25, 'x'); reject(bad.dump());
    bad = shared; bad["tracks"][0]["title"] = "bad\nname"; reject(bad.dump());
    bad = shared; bad["tracks"][0]["url"] = "file"; reject(bad.dump());
    bad = shared; bad["tracks"][0]["files"] = std::string(129, 'a'); reject(bad.dump());
    bad = shared; bad["tracks"].push_back(shared["tracks"][0]); reject(bad.dump());
    bad = shared; bad["tracks"].clear(); reject(bad.dump());
    for (int i = 0; i < 133; ++i) {
        auto track = shared["tracks"][0];
        auto pins = track["files"].get<std::string>();
        pins.replace(0, 3, std::to_string(100 + i));
        track["files"] = pins;
        bad["tracks"].push_back(track);
        if (i == 131) assert(review(bad.dump()) == 132);
    }
    reject(bad.dump());
    rows[1].installed = 0;
    assert(review(valid) == 1 && AP_CollectionReviewTrack(0)->missingRelic);
    assert(!AP_CollectionReviewTrack(-1) && !AP_CollectionReviewFiles(1));
    AP_CollectionCancel();
    assert(AP_CollectionAccept() < 0 && ReadSmallPlainFile("solo/collections.json", 4096) == original);
    rows[1].installed = 1;
    std::strcpy(rows[0].version, "2");
    assert(review(valid) == 1 && AP_CollectionReviewTrack(0)->missing);
    assert(shared["tracks"][0]["files"] == AP_CollectionReviewFiles(0));
    assert(shared["name"] == AP_CollectionReviewName());
    std::ofstream("solo/collections.json") << "external change";
    assert(AP_CollectionAccept() < 0 && ReadSmallPlainFile("solo/collections.json", 4096) == "external change");
    std::ofstream("solo/collections.json") << original;
    assert(AP_CollectionOpen() == 1 && AP_CollectionAccept() < 0);
    assert(review(valid) == 1 && AP_CollectionAccept() == 1 && AP_CollectionAccept() < 0);
    assert(AP_CollectionOpen() == 2 && share(1) == shared && share(0)["name"] == "Favorites");
    for (int i = 2; i < 16; ++i) {
        shared["name"] = "Friends " + std::to_string(i);
        assert(review(shared.dump()) == 1 && AP_CollectionAccept() == i);
    }
    shared["name"] = "Too many";
    assert(review(shared.dump()) < 0 && AP_CollectionAccept() < 0 && AP_CollectionOpen() == 16);
    // Restore the original single-group fixture for the editor tests.
    std::ofstream("solo/collections.json") << original;
    assert(AP_CollectionOpen() == 1);
    // Exchange list, exclusive creation, read-only review, and no symlink
    // traversal, including substitutions between enumeration and selection.
    char relative[96] = {};
    assert(AP_CollectionFiles() == 0 && fs::is_directory("solo/collections"));
    std::ofstream("solo/collections/list-001.json") << "existing";
    fs::create_symlink("../collections.json", "solo/collections/list-002.json");
    fs::create_directory("solo/collections/folder.json");
    std::ofstream("solo/collections/ignore.yaml") << valid;
    std::ofstream("solo/collections/Friends.JSON") << valid;
    assert(AP_CollectionShareFile(0, relative, 5) < 0 && !fs::exists("solo/collections/list-003.json"));
    assert(AP_CollectionShareFile(0, relative, sizeof relative) == 1);
    assert(std::string(relative) == "solo/collections/list-003.json" &&
           CollectionJson::parse(ReadSmallPlainFile(relative, 4096)) == share(0));
    assert(ReadSmallPlainFile("solo/collections/list-001.json", 32) == "existing");
    assert(AP_CollectionFiles() == 3 && !AP_CollectionFileName(-1) && !AP_CollectionFileName(3));
    assert(!std::strcmp(AP_CollectionFileName(0), "Friends.JSON"));
    assert(AP_CollectionReviewFile(0, &library) == 1 && AP_CollectionReviewTrack(0)->missing);
    AP_CollectionCancel();
    assert(AP_CollectionAccept() < 0 && ReadSmallPlainFile("solo/collections.json", 4096) == original);
    assert(AP_CollectionReviewFile(1, &library) < 0 && AP_CollectionReviewFile(2, &library) < 0);
    assert(AP_CollectionReviewFile(-1, &library) < 0 && AP_CollectionReviewFile(3, &library) < 0);
    fs::rename("solo/collections/Friends.JSON", "solo/Friends.JSON");
    fs::create_symlink("../Friends.JSON", "solo/collections/Friends.JSON");
    assert(AP_CollectionReviewFile(0, &library) < 0 && AP_CollectionAccept() < 0);
    fs::remove("solo/collections/Friends.JSON");
    std::ofstream("solo/collections/Friends.JSON") << valid << std::string(AP_COLLECTION_SHARE_MAX, ' ');
    assert(AP_CollectionReviewFile(0, &library) < 0);
    fs::rename("solo/collections", "solo/real");
    fs::create_directory_symlink("real", "solo/collections");
    assert(AP_CollectionReviewFile(0, &library) < 0 && AP_CollectionShareFile(0, relative, sizeof relative) < 0);
    assert(AP_CollectionFiles() < 0 && !fs::exists("solo/real/list-004.json"));
    fs::remove("solo/collections");
    fs::rename("solo/real", "solo/collections");
    std::ofstream("solo/collections/Friends.JSON") << valid;
    assert(AP_CollectionFiles() == 3 && AP_CollectionReviewFile(0, &library) == 1);
    std::ofstream("solo/collections/Friends.JSON") << "replaced after preview";
    assert(AP_CollectionAccept() == 1 && AP_CollectionOpen() == 2);
    assert(share(1) == CollectionJson::parse(valid)); // exactly the reviewed snapshot
    std::ofstream("solo/collections.json") << original;
    assert(AP_CollectionOpen() == 1);
    assert(AP_CollectionEdit(0, "", &library) == 2);
    assert(AP_CollectionTrack(0)->missing && AP_CollectionTrack(0)->picked && !AP_CollectionTrack(1)->picked);
    assert(AP_CollectionToggle(0) == 0 && AP_CollectionToggle(1) == 1 && AP_CollectionSave() == 0);
    assert(AP_CollectionOpen() == 1 && AP_CollectionEdit(0, "", &library) == 1);
    std::ofstream("solo/collections.json") << "changed";
    assert(AP_CollectionSave() < 0 && AP_CollectionOpen() < 0);
    assert(ReadSmallPlainFile("solo/collections.json", 16) == "changed");
    fs::rename("solo/collections.json", "solo/other");
    fs::create_symlink("other", "solo/collections.json");
    assert(AP_CollectionOpen() < 0);

    reset(); assert(AP_Solo_TracksStart(nullptr)); enter(); releaseWorker = true;
    while (applied < 2) { TickTrackPublication(); std::this_thread::yield(); }
    AP_Solo_JobCancel();
    assert(!TrackPublicationBusy() && applied == 2 && !spawned);
    assert(!TickTrackPublication()); // No later writes or stale child handoff.

    reset(); verifierFailure = 1; // A damaged package does not stop the others; it is named.
    assert(AP_Solo_TracksStart(nullptr)); enter(); releaseWorker = true; retire();
    assert(applied == 118 && !spawned && g_job.state == AP_SOLO_JOB_FAILED);
    assert(g_job.errorText == "damaged package");

    reset(); publishFailure = true; // A refused track does not stop the others; the first is named.
    assert(AP_Solo_TracksStart(nullptr)); enter(); releaseWorker = true; retire();
    assert(applied == 118 && !spawned && g_job.state == AP_SOLO_JOB_FAILED);
    assert(g_job.errorText == "Track 0 1: solo/tracks is read-only");

    reset(); assert(AP_Solo_TracksStart(nullptr)); enter();
    FinishTrackPublication(); // Quit joins a cancelled worker and retains no future.
    assert(!TrackPublicationBusy() && !applied && !spawned);

    // A3-46: the Library's full publication verifies on a worker and writes
    // one descriptor per frame, never on the start call.
    reset(); assert(AP_Solo_PublishInstalledStoreStart()); enter();
    char error[256];
    for (int i = 0; i < 100; i++) { TickStorePublication(); assert(AP_Solo_PublishInstalledStorePoll(error, sizeof error) == 0); }
    assert(!applied && StorePublicationBusy() && !TrackPublicationBusy());
    releaseWorker = true;
    assert(libraryRetire() == 1 && applied == 118 && !spawned && !StorePublicationBusy());
    assert(AP_Solo_PublishInstalledStorePoll(error, sizeof error) == -1); // reported once

    reset(); publishFailure = true; // the first refused track is named
    assert(AP_Solo_PublishInstalledStoreStart()); enter(); releaseWorker = true;
    std::string refused;
    assert(libraryRetire(&refused) == -2 && applied == 118 && refused == "Track 0 1: solo/tracks is read-only");

    // Play Solo's track step publishes everything itself: it replaces the
    // Library's run, whose result is dropped, and the step is never refused.
    reset(); assert(AP_Solo_PublishInstalledStoreStart()); enter();
    assert(AP_Solo_TracksStart(nullptr));
    assert(AP_Solo_PublishInstalledStorePoll(error, sizeof error) == 1);
    releaseWorker = true; retire();
    while (StorePublicationBusy()) { TickStorePublication(); std::this_thread::yield(); }
    assert(applied == 118 && spawned == 1);
    g_job.state = AP_SOLO_JOB_IDLE;

    // Play Solo cancelled before it wrote everything: the Library's run that
    // it replaced starts again once Play Solo's worker is gone.
    reset(); assert(AP_Solo_PublishInstalledStoreStart()); enter();
    assert(AP_Solo_TracksStart(nullptr));
    AP_Solo_JobCancel();
    assert(StorePublicationBusy());
    releaseWorker = true;
    {
        auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (TrackPublicationBusy() || StorePublicationBusy()) {
            int before = applied;
            TickTrackPublication(); TickStorePublication();
            assert(applied - before <= 1);
            assert(std::chrono::steady_clock::now() < end);
            std::this_thread::yield();
        }
    }
    assert(applied == 118 && !spawned);
    AP_Solo_PublishInstalledStorePoll(error, sizeof error);
    g_job.state = AP_SOLO_JOB_IDLE;

    // While Play Solo publishes, a Library start reports done at once.
    reset(); assert(AP_Solo_TracksStart(nullptr)); enter();
    assert(AP_Solo_PublishInstalledStoreStart() && AP_Solo_PublishInstalledStorePoll(error, sizeof error) == 1);
    assert(!StorePublicationBusy());
    releaseWorker = true; retire(); assert(applied == 118 && spawned == 1);
    g_job.state = AP_SOLO_JOB_IDLE;

    // A newer scan while the worker is still verifying: verified again after it.
    reset(); assert(AP_Solo_PublishInstalledStoreStart()); enter();
    assert(AP_Solo_PublishInstalledStoreStart() && StorePublicationBusy());
    releaseWorker = true;
    assert(libraryRetire() == 1 && applied == 118 && !StorePublicationBusy());

    // Quit joins the Library's worker too.
    reset(); assert(AP_Solo_PublishInstalledStoreStart()); enter();
    FinishTrackPublication();
    assert(!StorePublicationBusy() && !applied);
    AP_Solo_PublishInstalledStorePoll(error, sizeof error);

    reset(); runtime = false; assert(!AP_Solo_TracksStart(nullptr));
    assert(!TrackPublicationBusy());
    runtime = true; linked = true; assert(AP_Solo_TracksStart(nullptr));
    assert(g_job.state == AP_SOLO_JOB_FAILED && !TrackPublicationBusy());
    puts("PASS: start/poll/cancel return during verification; 118 entries publish one per frame; a refusal is named and never spawns the child; the Library's publication runs on a worker and yields to Play Solo");
}
'''
# The frame dispatcher must service the verifier before polling a child that
# does not exist yet. The full production compile checks the surrounding unit.
assert function("void TickJob()").index("TickTrackPublication()") < function("void TickJob()").index("g_job.child.poll()")
assert "AP_Solo_PublishInstalledStore" not in function('extern "C" int AP_Solo_TracksStart(const char *yamlPath)')
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "publication.cpp").write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-pthread", "-Wall", "-Wextra", "-Werror", "-I", str(root),
                    "-I", str(root / "include"), "-I", str(root / "ap/vendor/json/include"), str(path / "publication.cpp"),
                    "-o", str(path / "publication")], check=True)
    subprocess.run([str(path / "publication")], check=True, timeout=20, cwd=path)
