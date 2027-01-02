"""Run the production session tick with a private server that is not ready in time.

The clock, the child process and the network are controlled. The deadline, the
order of the checks and the messages are the client's own code.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ap/ap_solo.cpp").read_text()


def cut(start, end):
    i = source.index(start)
    return source[i:source.index(end, i) + len(end)]


fixture = r'''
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
static uint64_t now_;
static uint64_t SDL_GetTicks() { return now_; }
static bool spawnWorks = true;
struct Child {
    bool proc = false, exited = false;
    std::vector<std::string> lines;
    std::string written;
    bool running() const { return proc && !exited; }
    bool start(const std::vector<std::string> &, const std::string &) { proc = spawnWorks; exited = false; return proc; }
    std::vector<std::string> poll() { auto l = lines; lines.clear(); return l; }
    void write(const char *text) { written += text; }
    void kill() { exited = true; }
    void release() { proc = false; exited = false; }
};
static void Log(const std::string &) {}
static std::string SoloPath(const std::string &name) { return "solo/" + name; }
static int ReadRoomPlayers(const nlohmann::json &, APSoloPlayer *) { return 0; }
static void AP_Net_Shutdown() {}
static void AP_Net_Reconnect(const char *, const char *, const char *) {}
static void ap_net_set_check_journal(const char *, const char *) {}
static void ap_net_seed_name(char *out, size_t) { *out = 0; }
static int ap_net_is_connected() { return 0; }
static int ap_net_status() { return 0; }
static const char *ap_net_last_error() { return ""; }
#define AP_SOLO_GETPID() 1
'''
fixture += cut("const uint64_t kReadyLimitMs", ";\n") + cut("const uint64_t kConnectLimitMs", ";\n")
fixture += "static const bool kWindowsClient = false;\n"
fixture += cut("struct Session\n{", "} g_session;\n") + "std::string g_sessionPassword;\n"
for name in ("void SessionFail(const std::string &message)", "bool SessionSpawn()", "void TickSession()"):
    fixture += cut(name + "\n{", "\n}\n")
fixture += r'''
static void begin() {
    g_session = Session();
    g_session.roomId = "0123456789abcdef";
    assert(SessionSpawn() && g_session.state == AP_SOLO_SESSION_STARTING);
}
static void at(uint64_t ms) { now_ = g_session.phaseStart + ms; TickSession(); }
static const std::string slow = "The solo server took too long to start. Try again.";
static const std::string damaged = "Solo runtime is damaged. Reinstall or update the client.";
int main() {
    now_ = 1000;
    // The deadline itself has not moved.
    begin();
    at(30000);
    assert(g_session.state == AP_SOLO_SESSION_STARTING && g_session.error.empty());
    at(30001);
    assert(g_session.state == AP_SOLO_SESSION_STOPPING && g_session.error == slow);
    assert(g_session.child.written == "/save\n/exit\n");
    g_session.child.exited = true;
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_FAILED && g_session.error == slow);
    // The same room can start on the next try.
    begin();
    g_session.child.lines = {R"({"event":"ready","port":38301,"password":"","seed_name":"s","slot":"P","room_id":"0123456789abcdef","slot_id":1})"};
    at(29000);
    assert(g_session.state == AP_SOLO_SESSION_CONNECTING && g_session.error.empty());
    // Damage that the runtime reports stays damage, also on the last tick.
    for (const char *kind : {"runtime", "internal"}) {
        begin();
        g_session.child.lines = {std::string(R"({"event":"error","kind":")") + kind + R"(","message":"bad"})"};
        at(30001);
        assert(g_session.state == AP_SOLO_SESSION_FAILED && g_session.error == damaged);
    }
    // A server that ended is not a slow one.
    begin();
    g_session.child.exited = true;
    at(30001);
    assert(g_session.error == "The solo server stopped. Resume the seed to start it again.");
    // A respawn that cannot start the runtime at all is still damage.
    begin();
    g_session.retryAt = now_ + 1;
    spawnWorks = false;
    now_ += 2;
    TickSession();
    assert(g_session.state == AP_SOLO_SESSION_FAILED && g_session.error == damaged);
    std::puts("ok");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "session.cpp").write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-I", str(root),
                    "-I", str(root / "ap/vendor/json/include"), str(path / "session.cpp"),
                    "-o", str(path / "session")], check=True)
    subprocess.run([str(path / "session")], check=True, cwd=tmp)
