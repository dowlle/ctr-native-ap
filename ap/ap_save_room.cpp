#include "ap_save_room.h"
#include "ap_solo_logic.hpp"

#include <array>
#include <cstdio>
#include <cinttypes>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
struct Card {
    std::array<APSaveRoom, AP_SAVE_ROOM_COUNT> slots{};
    bool showAddress = true;
};
Card card;
fs::path path;
fs::path soloRooms;
bool ready;
int requested = -1;
std::string previousBytes;
bool existed;

/* Competing clients must not overwrite a sidecar they read before another
   client committed a different binding. The lock spans compare and rename. */
class CardLock {
public:
    explicit CardLock(const fs::path &file) {
#ifdef _WIN32
        handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
#else
        fd = open(file.c_str(), O_CREAT | O_WRONLY, 0600);
        if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
            close(fd);
            fd = -1;
        }
#endif
    }
    ~CardLock() {
#ifdef _WIN32
        if (valid()) CloseHandle(handle);
#else
        if (valid()) close(fd);
#endif
    }
    bool valid() const {
#ifdef _WIN32
        return handle != INVALID_HANDLE_VALUE;
#else
        return fd >= 0;
#endif
    }
private:
#ifdef _WIN32
    HANDLE handle;
#else
    int fd;
#endif
};

std::string readBytes() {
    if (fs::file_size(path) > 65536) throw std::runtime_error("Oversized room file");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read room file");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

bool validRow(int row) { return row >= 0 && row < AP_SAVE_ROOM_COUNT; }

template <size_t N> void copyText(char (&out)[N], const std::string &text) {
    if (text.size() >= N || text.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid save room field");
    std::memcpy(out, text.c_str(), text.size() + 1);
}
APSaveRoom decode(const Json &value) {
    APSaveRoom result{};
    if (value.is_null()) return result;
    auto kind = value.at("kind").get<std::string>();
    if (kind == "hosted") {
        result.kind = AP_SAVE_ROOM_HOSTED;
        copyText(result.server, value.at("server").get<std::string>());
        copyText(result.player, value.at("slot").get<std::string>());
        copyText(result.password, value.value("password", ""));
    } else if (kind == "solo") {
        result.kind = AP_SAVE_ROOM_SOLO;
        copyText(result.roomId, value.at("room_id").get<std::string>());
        copyText(result.player, value.at("ap_slot").get<std::string>());
        if (!AP_SoloRoomIdValid(result.roomId) || !result.player[0])
            throw std::runtime_error("Invalid solo binding");
    } else throw std::runtime_error("Unknown save room type");
    copyText(result.seed, value.value("seed_name", ""));
    copyText(result.fingerprint, value.value("fingerprint", ""));
    result.startAtBeach = value.value("start_at_beach", false);
    return result;
}
Json encode(const APSaveRoom &r) {
    if (r.kind == AP_SAVE_ROOM_NONE) return nullptr;
    Json j{{"seed_name",r.seed},{"fingerprint",r.fingerprint}};
    if (r.startAtBeach) j["start_at_beach"] = true;
    if (r.kind == AP_SAVE_ROOM_HOSTED) {
        j["kind"]="hosted"; j["server"]=r.server; j["slot"]=r.player; j["password"]=r.password;
    } else if (r.kind == AP_SAVE_ROOM_SOLO) {
        j["kind"]="solo"; j["room_id"]=r.roomId; j["ap_slot"]=r.player;
    } else throw std::runtime_error("Unknown save room type");
    return j;
}
bool latest() {
    return existed == fs::exists(path) && (!existed || previousBytes == readBytes());
}

bool writeCard(const Card &next, const char *bindingRoom = nullptr) {
    auto lockPath = path;
    lockPath += ".lock";
    CardLock lock(lockPath);
    if (!lock.valid() || !latest())
        return false;
    if (bindingRoom && (soloRooms.empty() || !fs::is_directory(soloRooms / bindingRoom)))
        return false;
    Json slots = Json::array();
    for (const auto &r : next.slots) slots.push_back(encode(r));
    const std::string bytes = Json{{"protocol",2},{"show_server",next.showAddress},{"slots",slots}}.dump();
    auto tmp = path;
    tmp += ".tmp";
    // Remove a previous transaction's leftover name while holding the writer
    // lock. Exclusive creation never follows links and creates a private file.
    std::error_code error;
    fs::remove(tmp, error);
    if (error) return false;
#ifdef _WIN32
    int fd = _wopen(tmp.c_str(), _O_BINARY | _O_CREAT | _O_EXCL | _O_WRONLY, _S_IREAD | _S_IWRITE);
    FILE *f = fd < 0 ? nullptr : _fdopen(fd, "wb");
    if (!f && fd >= 0) _close(fd);
#else
    int fd = open(tmp.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
    FILE *f = fd < 0 ? nullptr : fdopen(fd, "wb");
    if (!f && fd >= 0) close(fd);
#endif
    if (!f) return false;
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && !std::fflush(f);
#ifdef _WIN32
    ok = ok && _commit(fd) == 0;
#else
    ok = ok && fsync(fd) == 0;
#endif
    ok = !std::fclose(f) && ok;
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        ok = std::rename(tmp.c_str(), path.c_str()) == 0;
#endif
    }
    if (!ok) {
        fs::remove(tmp, error);
        return false;
    }
    previousBytes = bytes;
    existed = true;
    card = next;
    return true;
}
}

int AP_SaveRoom_Init(const char *directory, const char *server, const char *player, const char *password) {
    ready = false;
    requested = -1;
    try {
        if (!directory || !*directory) return 0;
        path = fs::path(directory) / "BASCUS-94426-SLOTS.ap.json";
        Card next;
        existed = fs::exists(path);
        previousBytes.clear();
        if (existed) {
            previousBytes = readBytes();
            Json j = Json::parse(previousBytes);
            if (j.at("protocol") != 2 || !j.at("slots").is_array() || j["slots"].size() != next.slots.size()) return 0;
            for (size_t i=0;i<next.slots.size();i++) next.slots[i] = decode(j["slots"][i]);
            next.showAddress = j.value("show_server",true);
            card=next;
        } else {
            if (server && *server) {
                auto &r=next.slots[0];
                r.kind=AP_SAVE_ROOM_HOSTED;
                copyText(r.server,server); copyText(r.player,player ? player : ""); copyText(r.password,password ? password : "");
            }
            fs::create_directories(path.parent_path());
            if (!writeCard(next)) return 0;
        }
        ready=true;
        return 1;
    } catch (const std::exception &) { return 0; }
}
int AP_SaveRoom_Read(int row, APSaveRoom *out) {
    if (!out) return 0;
    *out={};
    if (!ready || !validRow(row)) return 0;
    *out=card.slots[row];
    return 1;
}
void AP_SaveRoom_Fingerprint(const void *profile, size_t length, char out[17]) {
    const auto *bytes = static_cast<const unsigned char *>(profile);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    std::snprintf(out, 17, "%016" PRIx64, hash);
}
int AP_SaveRoom_Write(int row, const APSaveRoom *room) {
    if (!ready || !room || !validRow(row)) return 0;
    try {
        Card next=card;
        next.slots[row]=decode(encode(*room));
        return writeCard(next, room->kind == AP_SAVE_ROOM_SOLO ? room->roomId : nullptr);
    } catch (const std::exception &) { return 0; }
}
int AP_SaveRoom_CanCommitBinding(int row, const APSaveRoom *room) {
    APSaveRoom current{};
    if (!room || !AP_SaveRoom_Read(row, &current)) return 0;
    if (room->kind == AP_SAVE_ROOM_SOLO &&
        !(current.kind == AP_SAVE_ROOM_SOLO && !std::strcmp(current.roomId, room->roomId) &&
          !std::strcmp(current.player, room->player)) &&
        AP_SaveRoom_FindSolo(room->roomId, room->player) >= 0)
        return 0;
    try {
        const auto candidate = decode(encode(*room));
        if (candidate.kind == AP_SAVE_ROOM_HOSTED && (!candidate.player[0] || !candidate.server[0])) return 0;
        if (candidate.kind == AP_SAVE_ROOM_SOLO &&
            (soloRooms.empty() || !fs::is_directory(soloRooms / candidate.roomId))) return 0;
        return latest();
    } catch (const std::exception &) { return 0; }
}
int AP_SaveRoom_CommitBinding(int row, const APSaveRoom *room) {
    return AP_SaveRoom_CanCommitBinding(row, room) && AP_SaveRoom_Write(row, room);
}
int AP_SaveRoom_BindSoloMany(const int *rows,const char *const *players,int count,const char *roomId) {
    if (!ready || !rows || !players || count < 1 || count > AP_SAVE_ROOM_COUNT || !roomId) return 0;
    try {
        if (!AP_SoloRoomIdValid(roomId)) return 0;
        Card next=card;
        unsigned taken=0;
        std::set<std::string> names;
        for (int i=0;i<count;i++) {
            if (!validRow(rows[i]) || (taken & (1u<<rows[i])) || !players[i] || !*players[i] || !names.insert(players[i]).second) return 0;
            taken |= 1u << rows[i];
            auto &r=next.slots[rows[i]];
            if (r.kind==AP_SAVE_ROOM_SOLO && !std::strcmp(r.roomId,roomId) && !std::strcmp(r.player,players[i])) continue;
            r.server[0] = r.password[0] = 0;
            r.kind = AP_SAVE_ROOM_SOLO;
            copyText(r.roomId,roomId);copyText(r.player,players[i]);
        }
        return writeCard(next, roomId);
    } catch(const std::exception &) { return 0; }
}
int AP_SaveRoom_BindSolo(int row,const char *roomId,const char *player) {
    return AP_SaveRoom_BindSoloMany(&row,&player,1,roomId);
}
int AP_SaveRoom_FindSolo(const char *roomId,const char *player) {
    if (!ready || !roomId) return -1;
    for (int i=0;i<AP_SAVE_ROOM_COUNT;i++) {
        const auto &r=card.slots[i];
        if (r.kind==AP_SAVE_ROOM_SOLO && !std::strcmp(r.roomId,roomId) && (!player || !std::strcmp(r.player,player))) return i;
    }
    return -1;
}
int AP_SaveRoom_CountSolo(const char *roomId) {
    if (!ready || !roomId) return -1;
    int n=0;
    for (const auto &r:card.slots) if (r.kind==AP_SAVE_ROOM_SOLO && !std::strcmp(r.roomId,roomId)) n++;
    return n;
}
void AP_SaveRoom_SetSoloRoot(const char *directory) {
    soloRooms = directory ? fs::u8path(directory) : fs::path{};
}
int AP_SaveRoom_DeleteUnlinkedSolo(const char *roomId) {
    if (!ready || soloRooms.empty() || !roomId || !AP_SoloRoomIdValid(roomId)) return 0;
    try {
        auto lockPath = path;
        lockPath += ".lock";
        CardLock lock(lockPath);
        if (!lock.valid() || !latest() || AP_SaveRoom_CountSolo(roomId) != 0) return 0;
        const auto folder = soloRooms / roomId;
        if (!fs::is_directory(fs::symlink_status(folder)) || fs::exists(folder / "session.lock")) return 0;
        // Hide the room before removing files. A stale picker cannot bind a
        // room after deletion, even if its card snapshot is still current.
        auto removed = folder;
        removed += ".deleting";
        if (fs::exists(removed)) return 0;
        fs::rename(folder, removed);
        fs::remove_all(removed);
        return 1;
    } catch (const std::exception &) { return 0; }
}
void AP_SaveRoom_Describe(int row,char *out,int size) {
    if (!out || size<=0) return;
    APSaveRoom r{};
    if (!AP_SaveRoom_Read(row,&r)) std::snprintf(out,size,"Room settings unavailable");
    else if (r.kind==AP_SAVE_ROOM_HOSTED) std::snprintf(out,size,card.showAddress?"Online: %s @ %s":"Online: %s",r.player,r.server);
    else if (r.kind==AP_SAVE_ROOM_SOLO) std::snprintf(out,size,"Solo: %s (%s)",r.seed[0] ? r.seed : r.roomId,r.player);
    else std::snprintf(out,size,"No room");
}
int AP_SaveRoom_ShowAddress(void) { return ready && card.showAddress; }
int AP_SaveRoom_SetShowAddress(int show) {
    try { Card next=card; next.showAddress=show!=0; return ready && writeCard(next); }
    catch(const std::exception &) { return 0; }
}
int AP_SaveRoom_RequestPlay(int row) {
    if (!ready || !validRow(row)) return 0;
    requested=row; return 1;
}
int AP_SaveRoom_TakePlayRequest(void) {
    int row=requested; requested=-1; return row;
}
