"""Exercise production track selection, password setters and child arguments."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ap/ap_solo.cpp").read_text()

def function(signature):
    start = source.index(signature)
    return source[start:source.index("\n}\n", start) + 3]

fixture = r'''
#include <cassert>
#include <cstring>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <future>
#include <random>
#include <thread>
#include "include/platform/native_custom_package.h"
#include "ap/ap_solo.h"
#include "ap/ap_solo_logic.hpp"
static std::vector<APSoloTrackInfo> g_tracks;
static std::map<std::string, int> g_trackStarts;
static std::string g_trackSource;
struct Lists { std::vector<APSoloRoomInfo> rooms; std::vector<APSoloStartInfo> starts; std::string inbox; };
static Lists g_lists;
static std::vector<APSoloOption> g_options;
namespace fs = std::filesystem;
static std::string g_optionOverridesFile, g_playersFile;
static struct { int state = AP_SOLO_JOB_IDLE, kind = -1; nlohmann::json result; APSoloPoolRoll roll; } g_job;
static bool TrackPublicationBusy() { return false; }
static bool StorePublicationBusy() { return false; }
static bool SoloRootIsLink() { return false; }
static void JobFail(const char*, const char*, const char*) { assert(false); }
enum JobKind { JOB_GENERATE, JOB_SAVE_ROOM_YAML, JOB_PAD_PREVIEW, JOB_POOL_PREVIEW };
static const int kGenerateLimitMs = 120000, kQuickLimitMs = 60000;
static std::string g_sessionPassword;
static bool active;
extern "C" int AP_Solo_SessionActive(void) { return active; }
static std::vector<std::string> childArgs;
static std::string AssetsDir() { return "assets"; }
static bool JobStart(int, const std::vector<std::string>& args, int) {
    childArgs = args; return true;
}
struct Child {
    void release() {}
    bool start(const std::vector<std::string>& a, const std::string&) {
        childArgs = a; return true;
    }
};
static struct { std::string roomId, player; std::map<int, std::string> players; Child child; int state, phaseStart; } g_session;
static int AP_SaveRoom_FindSolo(const char *room, const char *player) {
    return !strcmp(room, "1234567890abcdef") && !strcmp(player, "Polar") ? 3 : -1;
}
#define AP_SOLO_GETPID() 123
static int SDL_GetTicks() { return 42; }
static std::string SoloPath(const std::string& s) { return s; }
'''
for signature in ('bool CopyText(', 'std::string PairPinsKey(const CustomPackageManifest &m)\n{', 'std::string ReadSmallPlainFile(', 'static int ReadRoomPlayers(', 'void ParseList(', 'extern "C" int AP_Solo_CachedRoomLabel(',
                  'int WriteNewFile(', 'void ClearOptionOverrides()', 'bool WriteJobSidecar(', 'bool AddJobFile(', 'bool AddOptionOverrides(',
                  'static bool SameTrackForPicks(',  # PS2: one copy of a track per seed
                  'extern "C" void AP_Solo_TrackCycle(int index)',
                  'static int StartSetupJob(', 'static int StartSoloSetupJob(', 'extern "C" int AP_Solo_GenerateStart(', 'extern "C" int AP_Solo_SaveRoomYamlStart(',
                  'extern "C" int AP_Solo_RegenerateStart(', 'static int StartPlayersJob(', 'extern "C" int AP_Solo_PlayersStart(',
                  'extern "C" int AP_Solo_PadPreviewStart(', 'extern "C" void AP_Solo_PadPreviewResult(',
                  'extern "C" int AP_Solo_PoolShortfall(',
                  'extern "C" int AP_Solo_PoolPreviewStart(', 'extern "C" void AP_Solo_JobClear(',
                  'extern "C" int AP_Solo_SetPassword(const char *password)',
                  'extern "C" int AP_Solo_RecipientSave(',
                  'bool SessionSpawn()'):
    fixture += function(signature)
fixture += r'''
#define CTR_CUSTOM_PACKAGES
#include "ap/ap_solo_track_preview.hpp"
static bool includeRelic;
extern "C" int CustomPackage_ScanStoreMatching(const char *, CustomPackageStoreFilter want,
    CustomPackageStoreVisitor visit, void *ctx, char *,size_t) {
    for (int i=0;i<3;i++) {
        CustomPackageStoreEntry e = {};
        auto &m=e.manifest;
        m.count=2;
        strcpy(m.version,i ? "1.3.1" : "1.3.0");
        strcpy(m.files[0].role,"lev"); strcpy(m.files[1].role,"vrm");
        for(auto *f : {&m.files[0],&m.files[1]}) {
            f->bytes=100;
            strcpy(f->sha256,std::string(64,i==1?'b':'a').c_str());
        }
        e.verified = i!=1 || includeRelic;
        if (want("",&m,ctx)) visit(&e,ctx);
    }
    return 1;
}
static void checkPreview() {
    using J=nlohmann::json;
    const char *id="1234567890abcdef";
    fs::create_directories(fs::path("rooms")/id);
    const auto path=fs::path("rooms")/id/"room.json";
    auto pair=[](char c){ return J::array({J{{"role","lev"},{"bytes",100},{"sha256",std::string(64,c)}},
                                          J{{"role","vrm"},{"bytes",100},{"sha256",std::string(64,c)}}}); };
    J track={{"revision","1.3.0"},{"files",pair('a')},{"display_name","Single"}};
    J split=track;split["display_name"]="Split";split["relic_revision"]="1.3.1";split["relic_files"]=pair('b');
    J meta={{"origin","generated"},{"room_id",id},{"custom_tracks",J::array({track,split})}};
    std::ofstream(path)<<meta.dump();
    assert(!AP_Solo_PreviewStart("../oops"));
    assert(AP_Solo_PreviewStart(id));
    APSoloPreview report = {};
    int status;
    while (!(status=AP_Solo_PreviewPoll(&report))) std::this_thread::yield();
    assert(status==1 && report.count==2 && report.verified==1);
    assert(report.rows[0].relicMissing && !report.rows[0].mainMissing && !strcmp(report.rows[0].name,"Split"));
    includeRelic=true;
    assert(PreviewFiles("rooms",id,"assets").verified==2);
    meta["origin"]="imported"; std::ofstream(path)<<meta.dump();
    assert(PreviewFiles("rooms",id,"assets").count==-1);
}
static APSoloTrackInfo track(const char *id) {
    APSoloTrackInfo t = {};
    strcpy(t.id, id); strcpy(t.modes, "Trophy"); return t;
}
int main() {
    checkPreview();
    g_tracks = {track("package/baby-t/1.0"), track("package/baby-t/1.1"),
                track("package/baby-t-remix/1.0"), track("retail/1")};
    AP_Solo_TrackCycle(0);
    AP_Solo_TrackCycle(2);
    AP_Solo_TrackCycle(1);
    assert(g_tracks[0].pick == AP_SOLO_TRACK_OFF);
    assert(g_tracks[1].pick == AP_SOLO_TRACK_POOL);
    assert(g_tracks[2].pick == AP_SOLO_TRACK_POOL);
    AP_Solo_TrackCycle(1);
    assert(g_tracks[1].pick == AP_SOLO_TRACK_GUARANTEED);
    AP_Solo_TrackCycle(0);
    assert(g_tracks[1].pick == AP_SOLO_TRACK_OFF);
    g_tracks[1].needsLaps = 1;
    AP_Solo_TrackCycle(1);
    assert(g_tracks[0].pick == AP_SOLO_TRACK_POOL);
    assert(g_tracks[1].pick == AP_SOLO_TRACK_OFF);
    AP_Solo_TrackCycle(-1); AP_Solo_TrackCycle(4);
    assert(!AP_SoloTrackSameContent("package/a", "package/a"));
    assert(!AP_SoloTrackSameContent("package/a/", "package/a/1"));
    assert(!AP_SoloTrackSameContent("retail/1", "retail/2"));
    assert(SessionSpawn());
    assert(childArgs.size() == 5); // No generated or hidden password.
    assert(AP_Solo_SetPassword("chosen password"));
    assert(SessionSpawn());
    assert(childArgs.size() == 6 && childArgs[5] == "--password=chosen password");
    assert(AP_Solo_SetPassword("-test") && SessionSpawn() && childArgs.back() == "--password=-test");
    assert(AP_Solo_SetPassword("chosen password"));
    active = true;
    assert(!AP_Solo_SetPassword("replacement"));
    assert(g_sessionPassword == "chosen password");
    active = false;
    assert(!AP_Solo_SetPassword(nullptr));
    assert(!AP_Solo_SetPassword(std::string(64, 'x').c_str()));
    assert(AP_Solo_SetPassword(""));
    assert(SessionSpawn() && childArgs.size() == 5);
    g_session.player = "Polar";
    assert(SessionSpawn() && childArgs.size() == 6 && childArgs[5] == "--player=Polar");
    g_session.player = "-Crash";
    assert(SessionSpawn() && childArgs.back() == "--player=-Crash");
    g_session.player = "Polar";
    g_session.roomId = "1234567890abcdef"; g_session.players = {{1, "Coco"}, {2, "Polar"}};
    g_session.state = AP_SOLO_SESSION_LIVE;
    assert(AP_Solo_RecipientSave(2) == 3 && AP_Solo_RecipientSave(1) == -1 && AP_Solo_RecipientSave(9) == -1);
    g_session.state = AP_SOLO_SESSION_NONE;
    assert(AP_Solo_RecipientSave(2) == -1);
    // An imported YAML's unchanged options and track page send no overrides,
    // including tracks selected by the YAML and unavailable extra fields.
    g_tracks = {track("package/baby-t/1.0"), track("package/other/1.0")};
    g_tracks[0].pick = AP_SOLO_TRACK_POOL;
    g_trackStarts = {{g_tracks[0].id, AP_SOLO_TRACK_POOL}, {g_tracks[1].id, 0}};
    APSoloOption option;
    option.name = "goal_wumpa"; option.kind = "range";
    option.value = option.initial = "150";
    g_options = {option};
    assert(AP_Solo_GenerateStart("imported.yaml", "ImportedPlayer", "", 1));
    assert((childArgs == std::vector<std::string>{"generate", "--yaml", "imported.yaml",
        "--assets", "assets", "--name=ImportedPlayer"}));
    assert(AP_Solo_GenerateStart("imported.yaml", "-Crash", "", 1) && childArgs.back() == "--name=-Crash");
    // A changed row goes alone, leaving weighted and unsupported values alone.
    g_options[0].value = "200";
    assert(AP_Solo_GenerateStart("imported.yaml", "ImportedPlayer", "", 1));
    assert(childArgs.size() == 8 && childArgs[6] == "--set" && childArgs[7] == "goal_wumpa=200");
    // Explicitly turning off a track still sends the track page, even empty.
    g_tracks[0].pick = AP_SOLO_TRACK_OFF;
    assert(!AP_Solo_RegenerateStart("../oops"));
    assert(AP_Solo_RegenerateStart("1234567890abcdef"));
    assert((childArgs == std::vector<std::string>{"regenerate", "--room", "1234567890abcdef", "--assets", "assets"}));
    assert(AP_Solo_GenerateStart("imported.yaml", "ImportedPlayer", "", 1));
    assert(childArgs.back() == "--tracks-page");
    const char *one[] = {"imported.yaml"}, *slot[] = {"ImportedPlayer"};
    auto expected = childArgs;
    expected[0] = "preview-pads";
    assert(AP_Solo_PadPreviewStart(one, slot, 1, "", 1) && childArgs == expected);
    assert(AP_Solo_SaveRoomYamlStart("imported.yaml", "ImportedPlayer", "", 1));
    assert(childArgs.front() == "export-room-yaml" && childArgs.back() == "--tracks-page");
    assert(childArgs[7] == "goal_wumpa=200");
    // Returning every row to its initial pick restores the untouched path.
    g_tracks[0].pick = AP_SOLO_TRACK_POOL;
    g_options[0].value = g_options[0].initial;
    assert(AP_Solo_GenerateStart("imported.yaml", "ImportedPlayer", "", 1));
    assert(childArgs.size() == 6);
    assert(AP_Solo_GenerateStart(one[0], slot[0], "preset-a", 1));
    expected = childArgs;
    expected[0] = "preview-pads";
    assert(AP_Solo_PadPreviewStart(one, slot, 1, "preset-a", 1) && childArgs == expected);
    assert(AP_Solo_SaveRoomYamlStart("imported.yaml", "-Name", "", 1));
    assert((childArgs == std::vector<std::string>{"export-room-yaml", "--yaml", "imported.yaml",
        "--assets", "assets", "--name=-Name", "--track", "package/baby-t/1.0"}));
    // Unedited imported names, including weighted expressions, are not sent.
    assert(AP_Solo_GenerateStart("imported.yaml", "", "", 1));
    assert(childArgs.size() == 5);
    // A selection larger than OS argument limits travels as a JSON sidecar.
    g_options[0].value = std::string(250000, 'x');
    assert(AP_Solo_GenerateStart("imported.yaml", "", "", 1));
    assert(childArgs.size() == 7 && childArgs[5] == "--set-file");
    const std::string sidecar = childArgs[6];
    std::ifstream input(sidecar);
    nlohmann::json saved; input >> saved;
    assert(saved == nlohmann::json(AP_SoloSetArgs(g_options)));
    ClearOptionOverrides();
    assert(!fs::exists(sidecar));
    const char *names[] = {"Coco", "N. Gin"};
    const char *yamls[] = {"one.yaml", "another.yaml"};
    assert(AP_Solo_PlayersStart(0, yamls, names, 2, 1));
    assert(childArgs[3] == "--players-file" && childArgs[5] == "--set-file");
    std::ifstream playersInput(childArgs[4]); playersInput >> saved;
    assert(saved[0]["use_track_picks"] == true && saved[1]["use_track_picks"] == false);
    assert(saved.size() == 2 && saved[1]["name"] == names[1] && saved[1]["yaml"] == fs::absolute(yamls[1]).string());
    ClearOptionOverrides();
    assert(!fs::exists(childArgs[4]) && !fs::exists(childArgs[6]));
    assert(AP_Solo_PadPreviewStart(yamls, names, 2, "", 1));
    assert(childArgs.front() == "preview-pads" && childArgs[3] == "--players-file" && childArgs[5] == "--set-file");
    std::ifstream previewInput(childArgs[4]);
    assert(nlohmann::json::parse(previewInput) == saved);
    assert(std::find(childArgs.begin(), childArgs.end(), "--tracks-page") != childArgs.end());
    ClearOptionOverrides();
    char preview[768];
    g_job.kind = JOB_PAD_PREVIEW;
    g_job.state = AP_SOLO_JOB_DONE;
    g_job.result = nlohmann::json::parse(R"({"players":[{"schema":1,"capacity":27,"ok":true,"weighted":true,
        "guaranteed_tracks":{"retail":0,"custom":0,"cortex_vortex":1},"allocated":{"cups":23,"crystals":3},
        "requested":{"cups":27,"crystals":4},"remaining_track_slots":0,"optional_track_pool":18},
        {"ok":false,"error":"Decided at generation."}]})");
    AP_Solo_PadPreviewResult(0, 2, preview, sizeof preview);
    assert(strstr(preview, "23 of 27 requested") && strstr(preview, "by weight") && strstr(preview, "Cortex Vortex   1"));
    AP_Solo_PadPreviewResult(1, 2, preview, sizeof preview);
    assert(!strcmp(preview, "Decided at generation."));
    g_job.result["players"][0]["remaining_track_slots"] = 1;
    AP_Solo_PadPreviewResult(0, 2, preview, sizeof preview);
    assert(strstr(preview, "unavailable"));
    AP_Solo_PadPreviewResult(1, 3, preview, sizeof preview);
    assert(strstr(preview, "unavailable"));
    g_job.state = AP_SOLO_JOB_IDLE;
    AP_Solo_PadPreviewResult(1, 2, preview, sizeof preview);
    assert(strstr(preview, "unavailable"));
    assert(AP_Solo_PlayersStart(1, yamls, names, 2, 1));
    assert(childArgs.front() == "export-room-yaml" && childArgs[3] == "--players-file");
    assert(std::find(childArgs.begin(), childArgs.end(), "--tracks-page") != childArgs.end());
    ClearOptionOverrides();
    nlohmann::json room = {{"room_id","1234567890abcdef"},{"seed_name","Forest"},{"slot","Coco"},{"done",true}};
    nlohmann::json slots = {{{"name","Coco"},{"slot_id",1},{"checks_done",5},{"locations_total",15},{"goal",true}},
                            {{"name","Polar"},{"slot_id",2},{"checks_done",nullptr},{"locations_total",20},{"goal",nullptr}}};
    room["slots"] = slots;
    ParseList({{"rooms",{room}}});
    assert(g_lists.rooms.size() == 1 && g_lists.rooms[0].playerCount == 2);
    assert(g_lists.rooms[0].players[0].goal && g_lists.rooms[0].players[0].checksDone == 5);
    assert(g_lists.rooms[0].players[1].checksDone == -1 && g_lists.rooms[0].players[1].checksTotal == 20);
    char label[64];
    assert(AP_Solo_CachedRoomLabel("1234567890abcdef","Polar",label,sizeof label) && !strcmp(label,"Solo: Forest, P2 of 2, done"));
    room["slots"][1]["slot_id"] = 1;
    ParseList({{"rooms",{room}}}); assert(g_lists.rooms.empty());
    room.erase("slots"); ParseList({{"rooms",{room}}}); assert(g_lists.rooms.size() == 1);
    auto card = nlohmann::json::parse(R"({"id":"custom_chaos","label":"Custom Chaos","summary":"Track library",
        "category":"Special","difficulty":"Hard","length":"Variable","detail":"Race installed tracks.",
        "requirements":"3 Trophy tracks"})");
    ParseList({{"presets",{card,{{"id","old"},{"difficulty",false}}}},{"yamls",{card}}});
    assert(g_lists.starts.size() == 3);
    const auto &preset = g_lists.starts[0];
    assert(!strcmp(preset.category,"Special") && !strcmp(preset.length,"Variable"));
    assert(!strcmp(preset.difficulty,"Hard") && !strcmp(preset.detail,"Race installed tracks."));
    assert(!strcmp(preset.requirements,"3 Trophy tracks") && !strcmp(preset.summary,"Track library"));
    assert(!*g_lists.starts[1].category && !*g_lists.starts[1].difficulty && !*g_lists.starts[2].requirements);
    assert(AP_Solo_PoolShortfall(0,1) == -1);
    g_job.kind = JOB_POOL_PREVIEW;
    g_job.state = AP_SOLO_JOB_DONE;
    g_job.result = nlohmann::json::parse(R"({"players":[{"schema":1,"ok":true,"items":91,"locations":90,"reserved":2},
        {"schema":1,"ok":true,"items":82,"locations":90,"reserved":2}]})");
    assert(AP_Solo_PoolShortfall(0,2) == 3 && AP_Solo_PoolShortfall(1,2) == 0);
    assert(AP_Solo_PoolShortfall(0,1) == -1 && AP_Solo_PoolShortfall(2,2) == -1);
    auto seedArg = []() {
        auto it = std::find(childArgs.begin(), childArgs.end(), "--seed");
        return it == childArgs.end() ? std::string() : *++it;
    };
    auto preflight = [&](int n, int shortage=0, bool review=true) {
        assert(AP_Solo_PoolPreviewStart(yamls, names, n, n == 1 ? "trophy_hunt" : "", 1));
        auto seed = seedArg();
        assert(!seed.empty() && std::stoull(seed));
        g_job.kind = JOB_POOL_PREVIEW;
        g_job.state = AP_SOLO_JOB_DONE;
        auto &reports = g_job.result["players"] = nlohmann::json::array();
        for (int i=0; i<n; ++i)
            reports.push_back({{"ok",true},{"schema",1},{"items",90+(i==n-1 ? shortage : 0)},{"locations",90},{"reserved",0}});
        if (review) for (int i=0; i<n; ++i)
            assert(AP_Solo_PoolShortfall(i,n) == (i==n-1 ? shortage : 0));
        AP_Solo_JobClear();
        return seed;
    };
    g_options.clear();
    assert(AP_SoloAddCharacter(g_options,"private-pilot","Pilot",0,0,nullptr));
    auto play = [&]() { assert(AP_Solo_GenerateStart(yamls[0],names[0],"trophy_hunt",1)); return seedArg(); };
    auto previous = preflight(1);
    assert(play() == previous && play().empty());
    auto fresh = preflight(1);
    assert(previous != fresh);
    assert(AP_Solo_SaveRoomYamlStart(yamls[0],names[0],"trophy_hunt",1) && seedArg().empty());
    assert(play().empty());
    preflight(1,1);
    assert(play().empty());
    preflight(1,0,false); // browsing the pool page never arms a seed
    assert(play().empty());
    preflight(1);
    AP_SoloSetToggle(g_options[0],0);
    assert(play().empty());
    AP_SoloSetToggle(g_options[0],0);
    preflight(1);
    assert(AP_Solo_GenerateStart(yamls[0],"Other","trophy_hunt",1) && seedArg().empty());
    preflight(1);
    g_tracks[0].pick = 2;
    assert(play().empty());
    auto pair = preflight(2);
    assert(AP_Solo_PlayersStart(0,yamls,names,2,1) && seedArg() == pair);
    ClearOptionOverrides();
    preflight(2,2);
    assert(AP_Solo_PlayersStart(0,yamls,names,2,1) && seedArg().empty());
    ClearOptionOverrides();
    assert(AP_Solo_PoolPreviewStart(one,slot,1,"",1) && seedArg().empty());
    assert(AP_Solo_GenerateStart(one[0],slot[0],"",1) && seedArg().empty());
    // The player who keeps the edited YAML still gets its picks after a reorder.
    g_trackSource = yamls[1];
    g_options.clear();
    assert(AP_SoloAddCharacter(g_options,"skin-one","Skin One",0,0,""));
    AP_SoloSetToggle(g_options[0],0);
    auto skinsOnly = preflight(2);
    assert(AP_Solo_PlayersStart(0,yamls,names,2,1) && seedArg() == skinsOnly);
    std::ifstream reordered(childArgs[4]); reordered >> saved;
    assert(saved[0]["use_track_picks"] == false && saved[1]["use_track_picks"] == true);
    ClearOptionOverrides();
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "solo.cpp").write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root),
                    "-I", str(root / "ap/vendor/json/include"), str(path / "solo.cpp"),
                    "-o", str(path / "solo")], check=True)
    subprocess.run([str(path / "solo")], check=True, cwd=directory)
print("PASS: selection replaces revisions; password is optional, editable and passed intact")
