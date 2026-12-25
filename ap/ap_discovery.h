// ap_discovery.h -- Hidden Mode: which shuffled places this player has found.
//
// The room's data storage holds them as an object {"<id>": 1} under a key
// scoped to the seed, team and slot, so a reconnect or a second computer
// restores them. A place is never hidden again. A discovery made while the
// connection is away waits and is sent after the next stored list arrives.
#ifndef AP_DISCOVERY_H
#define AP_DISCOVERY_H

#include "ap_content_plan.h"

// A pad is its own number, a garage 200 and up, a cup leg 1000 + 10 * node +
// leg (1 to 4), where a boss cup's node is its garage.
static inline int AP_DiscoveryNode(int node)
{
	return node >= AP_CONTENT_GARAGE_CUP_PAD ? 200 + node - AP_CONTENT_GARAGE_CUP_PAD : node;
}
static inline int AP_DiscoveryLeg(int node, int leg) { return 1000 + 10 * AP_DiscoveryNode(node) + leg; }

#ifdef __cplusplus
#include <set>
#include <string>
#include <nlohmann/json.hpp>

struct APDiscovery {
    std::string key;
    std::set<int> found, pending;
    bool ready = false; // the stored list arrived on this connection and could be read

    static std::string part(const std::string &s) { return std::to_string(s.size()) + ":" + s; }

    void connect(const std::string &seed, int team, int slot) {
        const std::string next = "ctr_discovery_v1:" + part(seed) + ":" + std::to_string(team) + ":" + std::to_string(slot);
        if (next != key) { found.clear(); pending.clear(); }
        key = next;
        ready = false;
    }
    void disconnected() { ready = false; }
    bool has(int id) const { return found.count(id) != 0; }

    // null (never written) is an empty list. Anything but an object of small
    // decimal numbers is unreadable, and is then neither used nor written.
    static bool accept(const nlohmann::json &v, std::set<int> &out) {
        out.clear();
        if (v.is_null()) return true;
        if (!v.is_object()) return false;
        for (auto it = v.begin(); it != v.end(); ++it) {
            const std::string &k = it.key();
            if (k.empty() || k.size() > 5 || k.find_first_not_of("0123456789") != std::string::npos) return false;
            out.insert(std::stoi(k));
        }
        return true;
    }
    void retrieved(const nlohmann::json &v) {
        std::set<int> got;
        ready = accept(v, got);
        if (ready) stored(got);
    }
    void reply(const nlohmann::json &v) {
        std::set<int> got;
        if (accept(v, got)) stored(got);
    }
    void stored(const std::set<int> &got) {
        found.insert(got.begin(), got.end());
        for (int id : got) pending.erase(id);
    }
    // True when this is new and has to be sent.
    bool record(int id) {
        if (!found.insert(id).second) return false;
        pending.insert(id);
        return true;
    }
    nlohmann::json update() const {
        nlohmann::json v = nlohmann::json::object();
        for (int id : pending) v[std::to_string(id)] = 1;
        return v;
    }
};
#endif
#endif
