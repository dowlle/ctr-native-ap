"""Run the production session code with every port the private server may report.

The child process, the clock and the network are controlled, and the platform is
a switch, so one run covers the Windows and the Linux rule on either system. The
port checks, the dialed address and the port the pause menu shows are the
client's own code.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ap/ap_solo.cpp").read_text(encoding="utf-8")


def cut(start, end):
    i = source.index(start)
    return source[i:source.index(end, i) + len(end)]


# The switch below replaces exactly this rule.
assert cut("#ifdef _WIN32\nconst bool kWindowsClient", "#endif\n") == (
    "#ifdef _WIN32\nconst bool kWindowsClient = true;\n#else\nconst bool kWindowsClient = false;\n#endif\n")

fixture = r'''
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "ap/ap_solo.h"
#include "ap/ap_solo_logic.hpp"
#define AP_NET_STATUS_ERROR 99
static uint64_t now_ = 1000;
static uint64_t SDL_GetTicks() { return now_; }
static bool kWindowsClient;
struct Child {
    bool proc = false, exited = false;
    std::vector<std::string> lines;
    std::string written;
    bool running() const { return proc && !exited; }
    bool start(const std::vector<std::string> &, const std::string &) { proc = true; exited = false; return true; }
    std::vector<std::string> poll() { auto l = lines; lines.clear(); return l; }
    void write(const char *text) { written += text; }
    void kill() { exited = true; }
    void release() { proc = false; exited = false; }
};
static std::string dialed, seed;
static bool online;
static void Log(const std::string &) {}
static std::string SoloPath(const std::string &name) { return "solo/" + name; }
static bool SoloRootIsLink() { return false; }
static int ReadRoomPlayers(const nlohmann::json &, APSoloPlayer *) { return 0; }
static void AP_Net_Shutdown() { online = false; }
static void AP_Net_Reconnect(const char *uri, const char *, const char *) { dialed = uri; }
static void ap_net_set_check_journal(const char *, const char *) {}
static void ap_net_seed_name(char *out, size_t size) { std::snprintf(out, size, "%s", seed.c_str()); }
static int ap_net_is_connected() { return online; }
static int ap_net_status() { return 0; }
static const char *ap_net_last_error() { return ""; }
#define AP_SOLO_GETPID() 1
extern "C" int AP_Solo_RuntimePresent(void) { return 1; }
'''
fixture += cut("const uint64_t kReadyLimitMs", ";\n") + cut("const uint64_t kConnectLimitMs", ";\n")
fixture += cut("struct Session\n{", "} g_session;\n") + "std::string g_sessionPassword;\n"
for name in ("void SessionFail(const std::string &message)", "bool SessionSpawn()", "void TickSession()",
             'extern "C" int AP_Solo_SessionStartPlayer(const char *roomId, const char *player)',
             'extern "C" int AP_Solo_LivePort(void)', 'extern "C" int AP_Solo_SessionActive(void)',
             'extern "C" void AP_Solo_SessionStop(void)', 'extern "C" void AP_Solo_BeforeReconnect(void)'):
    fixture += cut(name + "\n{", "\n}\n")
fixture += r'''
static const char *const room = "0123456789abcdef";
static void begin() {
    g_session = Session();
    dialed.clear(); seed.clear(); online = false;
    assert(AP_Solo_SessionStartPlayer(room, "P") && g_session.state == AP_SOLO_SESSION_STARTING);
}
static void ready(int port, const std::string &extra) {
    g_session.child.lines = {R"({"event":"ready","password":"","seed_name":"s","slot":"P","room_id":"0123456789abcdef","slot_id":1,"port":)"
                             + std::to_string(port) + extra + "}"};
    TickSession();
}
static void live(int port, const char *extra) {
    begin();
    assert(!AP_Solo_LivePort());
    ready(port, extra);
    // Not shown before the right room answers on it.
    assert(g_session.state == AP_SOLO_SESSION_CONNECTING && !AP_Solo_LivePort());
    seed = "s"; online = true;
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_LIVE && AP_Solo_LivePort() == port);
}
static const char *const labels[] = {"", R"(,"port_source":"fixed")", R"(,"port_source":"windows")", R"(,"port_source":"Windows")",
                                     R"(,"port_source":"windows ")", R"(,"port_source":1)", R"(,"port_source":null)",
                                     R"(,"port_source":["windows"])"};
int main() {
    int accepted = 0, refused = 0;
    for (bool windows : {false, true})
        for (int label = 0; label < 8; label++)
            for (int port : {1024, 38281, 38300, 38301, 38310, 38320, 38321, 49151, 49152, 58636, 65535}) {
                kWindowsClient = windows;
                const bool fixed = port >= 38301 && port <= 38320;
                begin();
                ready(port, labels[label]);
                if (fixed || (windows && label == 2 && port >= 49152)) {
                    // Whatever was chosen, the address stays this machine.
                    assert(g_session.state == AP_SOLO_SESSION_CONNECTING);
                    assert(dialed == "ws://127.0.0.1:" + std::to_string(port));
                    accepted++;
                } else {
                    assert(g_session.state == AP_SOLO_SESSION_STOPPING && dialed.empty() && !AP_Solo_LivePort());
                    assert(g_session.error == "The solo runtime chose a port outside its range.");
                    refused++;
                }
            }
    // The label never widens the choice of room.
    kWindowsClient = true;
    begin();
    g_session.child.lines = {R"({"event":"ready","password":"","seed_name":"s","slot":"P","room_id":"fedcba9876543210","slot_id":1,"port":58636,"port_source":"windows"})"};
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_STOPPING && dialed.empty());

    const char *const windows = R"(,"port_source":"windows")";
    // Leaving the room: gone at once, while the server still saves, and after.
    live(58636, windows);
    AP_Solo_SessionStop();
    assert(g_session.state == AP_SOLO_SESSION_STOPPING && !AP_Solo_LivePort());
    g_session.child.exited = true;
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_NONE && !AP_Solo_LivePort());
    // A connection to a hosted room ends the session too.
    live(58636, windows);
    AP_Solo_BeforeReconnect();
    assert(!AP_Solo_LivePort());
    // A server that died shows nothing until its successor is live on its own port.
    live(58636, windows);
    g_session.child.exited = true;
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_FAILED && !AP_Solo_LivePort());
    assert(AP_Solo_SessionStartPlayer(room, "P") && !g_session.port && !AP_Solo_LivePort());
    seed.clear(); online = false;
    ready(58674, windows);
    assert(!AP_Solo_LivePort());
    seed = "s"; online = true;
    TickSession();
    assert(AP_Solo_LivePort() == 58674);
    // Another program that took over the port.
    seed = "other";
    TickSession();
    assert(g_session.error == "Another program is using port 58674." && !AP_Solo_LivePort());
    // The fixed range behaves the same on Linux.
    kWindowsClient = false;
    live(38302, "");
    AP_Solo_SessionStop();
    assert(!AP_Solo_LivePort());
    std::printf("ok: %d ready lines accepted, %d refused\n", accepted, refused);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "session.cpp").write_text(fixture, encoding="utf-8")
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-I", str(root),
                    "-I", str(root / "ap/vendor/json/include"), str(path / "session.cpp"),
                    "-o", str(path / "session")], check=True)
    subprocess.run([str(path / "session")], check=True, cwd=tmp)
