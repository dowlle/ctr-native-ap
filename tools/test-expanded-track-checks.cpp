// Complete One Lap, Reach 10 Wumpa and the crate and fruit checks for an Expanded host, on production rooms.
// g++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -DCTR_CUSTOM_TRACKS -I. -Iap -Iinclude -Iap/vendor/json/include
//   tools/test-expanded-track-checks.cpp ap/ap_seedcfg.cpp
//   -x c ap/ap_expanded_route.c -x c ap/ap_expanded_venue.c
//   -x c platform/native_custom_content_verify.c -o /tmp/test-expanded-track-checks
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_expanded_route.h"
#include "ap_content_modes.h"
#include "ap_boss_won_flags.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using J = nlohmann::json;
extern "C" void AP_LogLine(const char *) {}

static int checks, failures;
static void expect(bool good, const std::string &why)
{
    ++checks;
    if (!good) { ++failures; std::cout << "FAIL: " << why << '\n'; }
}
static std::set<int64_t> done;
static int counts[15];

// What the room's own check records promise, by leg id or "entry|mode".
struct Room { std::map<std::string, std::set<int64_t>> lap, wumpa, pickups; };

static Room bind(const char *name)
{
    J j;
    std::ifstream(std::string("tools/fixtures/content-plan/") + name + ".json") >> j;
    if (j.contains("slot_data")) j = J(j["slot_data"]);
    std::vector<int64_t> ids;
    Room room;
    for (const auto &c : j["content_plan"]["checks"]) {
        const int64_t code = c["location"].get<int64_t>();
        ids.push_back(code);
        const std::string kind = c["kind"];
        const bool pickup = kind == "weapon_crate" || kind == "wumpa_crate" || kind == "wumpa_fruit";
        if (kind != "lap" && kind != "wumpa" && !pickup) continue;
        auto &by = pickup ? room.pickups : kind == "lap" ? room.lap : room.wumpa;
        for (const auto &r : c["routes"]) by[r["leg_id"].is_string() ? r["leg_id"].get<std::string>()
                                                          : r["entry_id"].get<std::string>() + "|" + r["mode"].get<std::string>()].insert(code);
    }
    ap_seedcfg_parse_json(j);
    done.clear();
    for (int &c : counts) c = 99;
    expect(!ap_seedcfg_rejected() && ap_content_plan_bind(name, 0, 1, ids.data(), ids.size()) && ap_content_plan_active(),
           std::string(name) + ": binds");
    return room;
}

static ap_xroute_io make_io()
{
    ap_xroute_io io{};
    io.counts = counts;
    io.checked = [](int64_t code) { return (int)done.count(code); };
    io.may_load = io.racer_unlocked = [](int) { return 1; };
    io.retail_target = [](int, int tier) { return 96000 - 9600 * tier; };
    io.custom_host = [](int) { return 65; };
    io.wumpa_met = [] { return 1; };
    io.allow_replay = 1;
    return io;
}
static ap_xroute_io io = make_io();

// One race: exactly the promised code, kept live, and nothing once it is checked.
static int race(ap_xroute_session &s, const ap_xroute &r, int check, const std::set<int64_t> &want, const std::string &at)
{
    ap_xroute_award a;
    const std::string what = at + (check == AP_XROUTE_CHECK_LAP ? " lap" : " wumpa");
    expect(want.size() <= 1, what + ": one code per race");
    expect(ap_xroute_track_check(&s, &io, &r, check, &a) == AP_XROUTE_OK && s.active, what + ": the race stays live");
    expect(a.count == (int)want.size() && (!a.count || a.codes[0] == *want.begin()), what + ": the room's own code");
    if (!a.count) return 0;
    done.insert(a.codes[0]);
    expect(ap_xroute_track_check(&s, &io, &r, check, &a) == AP_XROUTE_OK && !a.count, what + ": once");
    done.erase(*want.begin());
    ap_xroute old = r;
    ++old.attempt;
    expect(ap_xroute_track_check(&s, &io, &old, check, &a) == AP_XROUTE_E_STALE && !a.count, what + ": another attempt");
    return 1;
}

// Exactly the promised crates and fruit, in any level order.
static int pickups(const ap_xroute &r, const std::set<int64_t> &want, const std::string &at)
{
    std::set<int64_t> got;
    if (const ctr_content_sanity *row = ap_xroute_sanity(&r))
        for (const auto &family : row->locations)
            for (int64_t code : family) if (code > 0) got.insert(code);
    expect(got == want, at + ": " + std::to_string(got.size()) + " pickups, the room has " + std::to_string(want.size()));
    return got.size();
}

static void fixture(const char *name, int least, int least_pickups = 0)
{
    static const char *const MODES[] = {"trophy", "ctr", "relic"};
    static const int MODE_IDS[] = {AP_CONTENT_MODE_TROPHY, AP_CONTENT_MODE_CTR, AP_CONTENT_MODE_RELIC};
    const Room room = bind(name);
    int paid = 0, found = 0;
    auto both = [&](ap_xroute_session &s, const ap_xroute &r, const std::string &key, const std::string &at) {
        for (int check : {AP_XROUTE_CHECK_LAP, AP_XROUTE_CHECK_WUMPA}) {
            const auto &by = check == AP_XROUTE_CHECK_LAP ? room.lap : room.wumpa;
            const auto want = by.find(key);
            paid += race(s, r, check, want == by.end() ? std::set<int64_t>{} : want->second, std::string(name) + " " + at);
        }
        const auto want = room.pickups.find(key);
        found += pickups(r, want == room.pickups.end() ? std::set<int64_t>{} : want->second, std::string(name) + " " + at);
    };
    for (int id = 0; id <= 110; ++id) {
        const ctr_content_pad *p = ap_content_plan_pad(id);
        if (!p || !p->occupied || p->crystal) continue;
        ap_xroute_session s;
        ap_xroute r;
        ap_xroute_session_init(&s);
        if (p->cup) {
            if (ap_xroute_enter(&s, &io, id, -1, &r) != AP_XROUTE_OK) continue;
            for (int leg = 0; leg < 4; ++leg) {
                const ctr_content_leg &l = p->legs[leg];
                const std::string at = "pad " + std::to_string(id) + " leg " + std::to_string(leg);
                both(s, r, l.leg_id, at);
                ap_xroute_result won{};
                won.cup_final = won.cup_won = leg == 3;
                ap_xroute_award a;
                expect(ap_xroute_finish(&s, &io, &r, &won, &a) == AP_XROUTE_OK, at + ": result");
                expect(ap_xroute_track_check(&s, &io, &r, AP_XROUTE_CHECK_LAP, &a) == AP_XROUTE_E_STALE && !a.count,
                       at + ": nothing after the result");
                if (leg < 3) expect(ap_xroute_next_leg(&s, &io, &r) == AP_XROUTE_OK, at + ": next leg");
            }
            continue;
        }
        for (int m = 0; m < 3; ++m) {
            if (ap_content_mode_slot(p, MODE_IDS[m]) < 0) continue;
            const std::string at = "pad " + std::to_string(id) + " " + MODES[m];
            done = {p->trophy_location, p->ctr_location}; // the first race opens the others
            const int entered = ap_xroute_enter(&s, &io, id, MODE_IDS[m], &r);
            done.clear();
            if (entered != AP_XROUTE_OK) { expect(false, at + ": enters"); continue; }
            both(s, r, std::string(r.entry_id) + "|" + MODES[m], at);
            ap_xroute_clear(&s);
        }
    }
    // Garages, then N. Oxide's two races. Every boss is won for his door.
    static int won;
    won = AP_BOSS_WON_PRESENT | 15;
    io.bosses_won = [] { return won; };
    const ctr_content_bosses *b = ap_content_plan_bosses();
    for (int boss = 0; b && b->present && boss < 6; ++boss) {
        ap_xroute_session s;
        ap_xroute r;
        ap_xroute_session_init(&s);
        if (boss == 5) won |= AP_BOSS_WON_OXIDE_FIRST;
        if (ap_xroute_enter_boss(&s, &io, boss < 4 ? boss : AP_XROUTE_OXIDE, &r) != AP_XROUTE_OK) continue;
        const std::string at = "boss " + std::to_string(boss);
        expect(boss < 4 || (r.route_code == 35011105) == (boss == 5 || b->oxide_1_optional), at + ": the race that is offered");
        both(s, r, std::string(r.entry_id) + "|boss_race", at);
    }
    expect(paid >= least, std::string(name) + ": " + std::to_string(paid) + " paying races");
    expect(found >= least_pickups, std::string(name) + ": " + std::to_string(found) + " pickups");
    std::cout << name << ": " << paid << " paying races, " << found << " pickups\n";
}

int main()
{
    fixture("track-checks", 8);
    fixture("track-checks-global", 8);
    fixture("ctr-first", 4);
    fixture("sunset-after-ruling", 20);
    fixture("jb1-authored-fill", 60, 400);
    fixture("markerless-finish", 10, 100);
    fixture("sanity", 0, 100);
    ap_xroute_award a;
    ap_xroute none{};
    ap_xroute_session s;
    ap_xroute_session_init(&s);
    expect(ap_xroute_track_check(&s, &io, &none, 2, &a) == AP_XROUTE_E_ARG, "an unknown check");
    expect(ap_xroute_track_check(&s, &io, &none, AP_XROUTE_CHECK_LAP, &a) == AP_XROUTE_E_STALE, "no race");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
