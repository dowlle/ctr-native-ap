// Private trial. Only newly produced samples enter these queues.
#include "ap_lap_upload.h"
#include "ap_lap_upload_http.h"
#include "ap_lap_upload_pack.h"
#include <SDL3/SDL.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <memory>
#include <cstdio>
#include <deque>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

bool apShareAI = false, apShareRelics = false;

namespace {
using Bytes = std::vector<unsigned char>;
using Clock = std::chrono::steady_clock;
using namespace ap_lap_upload;
namespace fs = std::filesystem;
using Json = nlohmann::json;

std::string Hex(const unsigned char *p, size_t n) {
    std::string out;
    while (n--) {
        constexpr char hex[] = "0123456789abcdef";
        out += hex[*p >> 4];
        out += hex[*p++ & 15];
    }
    return out;
}

std::string Mac(const std::string &key, const std::string &text) {
    unsigned char result[32];
    unsigned n = 0;
    if (!HMAC(EVP_sha256(), key.data(), (int)key.size(),
              (const unsigned char *)text.data(), text.size(), result, &n) || n != 32)
        throw std::runtime_error("Signature unavailable");
    return Hex(result, n);
}

// Keep the root on this device. A transport token must never authenticate
// local consent or link a named manual upload to anonymous automatic laps.
std::string LocalRoot() {
    char saved[65];
    auto loaded = NativeLapUpload_Key(nullptr, saved);
    if (loaded == NATIVE_LAP_KEY_MISSING) {
        unsigned char random[32];
        if (RAND_bytes(random, sizeof random) != 1) return {};
        loaded = NativeLapUpload_Key(Hex(random, sizeof random).c_str(), saved);
    }
    return loaded == NATIVE_LAP_KEY_READY ? std::string(saved) : std::string();
}

// Each category has a separate upload identity. All file and queue mutations
// run on the game thread at race boundaries or menus. Workers hold copies.
struct Channel {
    bool relic, enabled = false;
    std::string key, queueKey, credit;
    std::deque<Bytes> pending;
    const char *status = "Off. Nothing will be sent.";
    unsigned failures = 0;
    size_t sending = 0, singles = 0;
    Clock::time_point next{};
    std::shared_ptr<std::atomic<int>> result;
    explicit Channel(bool timing): relic(timing) {}
    const char *file() const { return relic ? "ctr-relic-consent-v1.dat" : "ctr-ai-consent-v1.dat"; }
    void identify() {
        const auto root = LocalRoot();
        if (root.empty()) throw std::runtime_error("No installation key");
        key = Mac(root, relic ? "upload/relic" : "upload/ai/automatic");
        queueKey = Mac(root, relic ? "local/relic" : "local/ai");
    }
    void save() {
        Json q = Json::array();
        for (const auto &row: pending) q.push_back(Json::binary(row));
        auto bytes = Json::to_cbor(Json::array({credit, q}));
        std::string data(bytes.begin(), bytes.end());
        std::string tag = Mac(queueKey, data);
        unsigned char nonce[8];
        if (RAND_bytes(nonce, sizeof nonce) != 1) throw std::runtime_error("No temporary filename");
        const std::string tmp = std::string(file()) + "." + Hex(nonce, sizeof nonce) + ".new";
#ifdef _WIN32
        int fd = _open(tmp.c_str(), _O_WRONLY | _O_BINARY | _O_CREAT | _O_EXCL | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
        FILE *out = fd < 0 ? nullptr : _fdopen(fd, "wb");
        if (!out && fd >= 0) { _close(fd); std::remove(tmp.c_str()); }
#else
        int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        FILE *out = fd < 0 ? nullptr : fdopen(fd, "wb");
        if (!out && fd >= 0) { close(fd); std::remove(tmp.c_str()); }
#endif
        if (!out) throw std::runtime_error("Could not create queue");
        bool ok = std::fwrite(tag.data(), 1, tag.size(), out) == tag.size() &&
                  std::fwrite(data.data(), 1, data.size(), out) == data.size();
        if (std::fclose(out) || !ok) {
            std::remove(tmp.c_str());
            throw std::runtime_error("Could not save queue");
        }
#ifdef _WIN32
        if (!MoveFileExA(tmp.c_str(), file(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
#else
        if (std::rename(tmp.c_str(), file()))
#endif
        {
            std::remove(tmp.c_str());
            throw std::runtime_error("Could not replace queue");
        }
    }
    void load() {
        if (!fs::is_regular_file(file())) return;
        auto length = fs::file_size(file());
        if (length <= 64 || length > 1024*1024) throw std::runtime_error("Invalid queue");
        std::ifstream in(file(), std::ios::binary);
        std::string tag(64, ' '), data(length - 64, ' ');
        if (!in.read(tag.data(), 64) || !in.read(data.data(), data.size())) throw std::runtime_error("Incomplete queue");
        in.close(); // allow atomic replacement during migration on Windows
        identify();
        const bool legacy = tag != Mac(queueKey, data);
        if (legacy) {
            char old[65];
            if (NativeLapUpload_LegacyKey(old) != NATIVE_LAP_KEY_READY ||
                tag != Mac(Mac(Mac(old, file()), "local"), data))
                throw std::runtime_error("Invalid queue signature");
        }
        Json j = Json::from_cbor(data);
        credit = j.at(0).get<std::string>();
        for (auto &row: j.at(1)) pending.push_back(row.get_binary());
        // Migrate each channel independently before enabling any transmission.
        // On write failure the original signed file remains for the next start.
        if (legacy) save();
        enabled = true;
        status = pending.empty() ? "On. Waiting for new attempts." : "Queued for AP-Pie.";
    }
    void disable() {
        enabled = false;
        pending.clear();
        result.reset();
        sending = singles = 0;
        failures = 0;
        next = {};
        status = "Off. Pending data cleared.";
        fs::remove(file());
    }
    void enqueue(Bytes body) {
        if (!enabled || std::find(pending.begin(), pending.end(), body) != pending.end()) return;
        if (pending.size() >= 32) { status = "Queue full. New sample skipped."; return; }
        pending.push_back(std::move(body));
        try { save(); } catch (...) { pending.pop_back(); throw; }
        status = "Queued for AP-Pie.";
    }
    void tick(bool idle) {
        if (!enabled || pending.empty()) return;
        auto now = Clock::now();
        if (!idle || now < next) return;
        if (result) {
            int code = result->load();
            if (code < 0) return;
            result.reset();
            if (code == 200 || code == 201 || code == 409 || code == 400 || code == 415 || code == 422 || code == 413) {
                // A duplicate or rejected member must not discard the rest of a batch.
                if (sending > 1 && code != 200 && code != 201) {
                    singles = sending;
                    status = "Retrying laps individually.";
                    next = now + std::chrono::seconds(8);
                    return;
                }
                for (size_t i = 0; i < sending; ++i) pending.pop_front();
                if (singles) --singles;
                status = code == 200 || code == 201 ? "Received for private review." :
                         code == 409 ? "Already submitted." : "Sample declined by AP-Pie.";
                failures = 0;
                next = now + std::chrono::seconds(8);
                save();
            } else {
                if (failures < 7) ++failures;
                status = "Queued. Will retry later.";
                next = now + std::chrono::seconds(code == 429 ? 3600 : 15 << failures);
                if (code == 429) {
                    // A track can reach its review limit before the installation
                    // or network limit. Keep the cooldown and all samples, but
                    // give later tracks a turn after the wait.
                    if (sending < pending.size()) {
                        std::rotate(pending.begin(), pending.begin() + sending, pending.end());
                        singles = 0;
                        save();
                    } else if (sending > 1) {
                        // A partial batch may still fit the track quota.
                        singles = sending;
                    }
                }
            }
            return;
        }
        auto done = std::make_shared<std::atomic<int>>(-1);
        // Keep individual queue entries for opt-out, replay and partial duplicates.
        // Batch consecutive compatible laps using the manual uploader's validator.
        Bytes request = pending.front();
        sending = 1;
        if (!relic && !singles && pending.size() > 1) {
            LapSet group;
            for (const auto &entry: pending) {
                if (group.body[4] >= AP_NAVREC_MAX_LAPS || entry.size() < 12 || entry[4] != 1) break;
                Bytes wire(entry.begin()+12, entry.end());
                if (group.AddRecording(wire)) break;
            }
            if (group.body[4] > 1) {
                sending = group.body[4];
                request = std::move(group.body);
            }
        }
        std::thread([done, timing=relic, token=key, body=std::move(request)] {
            try { done->store(Post({"ap-pie.com", "443", timing}, token, body)); }
            catch (...) { done->store(0); }
        }).detach();
        result = done;
        status = "Sending to AP-Pie.";
    }
};

Channel channels[] = {Channel(false), Channel(true)};
constexpr const char *failure = "Storage error. Check permissions.";

int Confirm(bool relic, const std::string &alias) {
    std::string text = relic ?
        "Your Relic attempts help me figure out which Relics are fair to\n"
        "expect with the upgrades you've unlocked. It'd take me hundreds\n"
        "of hours to even get close on my own, so every run you share\n"
        "helps me get the logic right.\n\n"
        "The game will automatically send new attempts to AP-Pie, including\n"
        "restarts and interrupted runs. We get the track, character, upgrades,\n"
        "times and crates you hit. We don't get your name." :
        "Want to help make the game feel more alive? Submit your lines\n"
        "for AI racers to use and let the community race against YOU!\n\n"
        "The game will automatically send new qualifying laps on custom\n"
        "tracks to AP-Pie, including your line, timing and track version.\n"
        "If we pick your line, we may publish it in the game.";
    text += "\n\nWe review submissions privately on AP-Pie and keep them for up to\n"
            "30 days. You can turn sharing off anytime.";
    const bool named = !relic && !alias.empty();
    if (!relic) text += named ? "\n\nShare anonymously or get public credit as " + alias + "." :
                                "\n\nWant credit? Set a Driver Name first, or share anonymously now.";
    SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No thanks"},
        {0, 3, "Learn more"}, {0, 1, relic ? "Share" : "Anonymous"}, {0, 2, "Use name"}
    };
    SDL_MessageBoxData dialog = {SDL_MESSAGEBOX_INFORMATION, SDL_GetKeyboardFocus(),
        relic ? "Share your Relic attempts?" : "Share your racing lines?", text.c_str(),
        named ? 4 : 3, buttons, nullptr};
    for (;;) {
        int choice = 0;
        if (!SDL_ShowMessageBox(&dialog, &choice)) return 0;
        if (choice == 1 || (choice == 2 && named)) return choice;
        if (choice != 3) return 0;
        std::string details =
            "We won't upload your old races. Turning sharing off clears anything\n"
            "still waiting to send. An upload that's started may finish.\n\n"
            "AP-Pie limits how often this device can send runs. It uses separate\n"
            "codes for racing lines and Relic attempts to keep track.";
        if (!relic) details += "\n\nIf we publish your line, older versions of the game may still\n"
                               "include it and any credit you chose.";
        if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "How sharing works",
                                      details.c_str(), dialog.window)) return 0;
    }
}
}

std::string ap_lap_upload::ManualLapToken() {
    const auto root = LocalRoot();
    return root.empty() ? std::string() : Mac(root, "upload/ai/manual");
}

void AP_ContributionInit(void) {
    // Config files can be copied between PCs. Never accept a config bit as consent.
    for (auto &c: channels) {
        try { c.load(); } catch (...) { c.enabled = false; c.pending.clear(); c.status = failure; }
    }
    apShareAI = channels[0].enabled;
    apShareRelics = channels[1].enabled;
}

void AP_ContributionChange(bool *option, const char *alias) {
    auto &c = channels[option == &apShareRelics];
    if (*option == c.enabled) return;
    try {
        if (!*option) c.disable();
        else {
            char name[AP_NAVREC_NAME_CHARS+1] = {};
            AP_NavRecFormat_SanitizeName(alias, name, sizeof name);
            std::string credit(name);
            if (credit.empty() || credit != alias || credit.front() == ' ' || credit.back() == ' ') credit.clear();
            int choice = Confirm(c.relic, credit);
            if (choice) {
                c.identify();
                c.credit = c.relic ? "" : choice == 1 ? "Anonymous" : credit;
                c.save();
                c.enabled = true;
                c.status = "On. Waiting for new attempts.";
            }
        }
    } catch (...) {
        c.status = failure;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Sharing change could not be saved",
            "Check write permissions before restarting. The previous setting may return.", SDL_GetKeyboardFocus());
    }
    *option = c.enabled;
}

void AP_ContributionTick(int idle) {
    for (auto &c: channels) {
        try { c.tick(idle != 0); } catch (...) { c.status = failure; c.next = Clock::now()+std::chrono::minutes(1); }
    }
}

const char *AP_ContributionStatus(int relic) { return channels[!!relic].status; }

void AP_ContributeLap(const unsigned char *data, size_t size) {
    auto &c = channels[0];
    if (!c.enabled || size < AP_NAVREC_HEADER_BYTES_V3 || size > kMaxRecordingBytes) return;
    try {
        Bytes source(data, data + size);
        bool eligible = false;
        for (int i=0; i<AP_NAVREC_MAX_LAPS; ++i) {
            LapSet one;
            if (!one.AddRecording(source, c.credit.c_str(), i) && one.body[4] == 1) {
                c.enqueue(std::move(one.body));
                eligible = true;
            }
        }
        if (!eligible) c.status = "No eligible custom lap this race.";
    } catch (...) { c.status = failure; }
}

void AP_ContributeRelic(const char *data, size_t size) {
    auto &c = channels[1];
    if (!c.enabled || !size || size > 8100) return;
    try {
        unsigned char id[16];
        if (RAND_bytes(id, sizeof id) != 1) throw std::runtime_error("No attempt ID");
        auto row = Json::parse(data, data+size);
        row["attempt"] = Hex(id, sizeof id);
        auto text = row.dump();
        c.enqueue(Bytes(text.begin(), text.end()));
    } catch (...) { c.status = failure; }
}
