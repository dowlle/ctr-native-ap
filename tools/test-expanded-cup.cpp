// AP cup bridge for an Expanded host (ap/ap_expanded_cup.c), on production rooms.
// g++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -DCTR_CUSTOM_TRACKS -I. -Iap -Iinclude -Iap/vendor/json/include
//   -fsanitize=undefined -fno-sanitize-recover=all tools/test-expanded-cup.cpp ap/ap_seedcfg.cpp
//   -x c ap/ap_expanded_route.c -x c ap/ap_expanded_cup.c -x c ap/ap_expanded_venue.c
//   -x c platform/native_custom_content_verify.c -o /tmp/test-expanded-cup
//
// Drives the bridge in the order Expanded calls it: pad entry, load request,
// level start, standings page one (after the points), page two (advance or
// return), the hub load. Rooms are parsed and bound by the production parser.
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_content_modes.h"
#include "ap_expanded_route.h"
#include "ap_expanded_cup.h"
#include "ap_expanded_venue.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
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
static int test_checked(int64_t code) { return done.count(code) != 0; }
static int counts[15];
static int test_racer(int) { return 1; }
static int test_plain(const ctr_content_pad *) { return 0; }
static int ready(int) { return 1; }
static ap_xroute_io make_io()
{
    ap_xroute_io made = {counts, test_checked, test_racer, test_plain, nullptr, ready, nullptr, ready};
    made.custom_host = [](int source) { return 300 + source; };
    return made;
}
static const ap_xroute_io io = make_io();
static int leg_level(const ctr_content_leg *leg) { return leg->retail_id >= 0 ? leg->retail_id : 300 + ap_xvenue_leg_source(leg); }


static J load(const char *name)
{
    J j;
    std::ifstream(std::string("tools/fixtures/content-plan/") + name + ".json") >> j;
    return j;
}
static bool bind_room(const J &j, const char *seed = "seed-A")
{
    std::vector<int64_t> ids;
    for (const auto &c : j["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
    ap_seedcfg_parse_json(j);
    return !ap_seedcfg_rejected() && ap_content_plan_present() &&
           ap_content_plan_bind(seed, 0, 1, ids.data(), ids.size()) && ap_content_plan_active();
}
static void reset_state()
{
    done.clear();
    for (int &c : counts) c = 99;
}
[[maybe_unused]] static bool has(const ap_xroute_award &a, int64_t code)
{
    return code > 0 && std::find(a.codes, a.codes + a.count, code) != a.codes + a.count;
}

// The Expanded host, reduced to the state the bridge reads.
struct Host {
    ap_xroute_session s;
    ap_xcup c;
    int level = -1, track = 0, laps = 0, seats = 1;
    std::set<int64_t> sent;
    int garage_won = -1;
    Host() { ap_xroute_session_init(&s); ap_xcup_init(&c, &s); }
    void request(int lv) { ap_xcup_on_load_requested(&c, lv); level = lv; }
    int start() { int l = ap_xcup_level_start(&c, level, track, seats); if (l > 0) laps = l; return l; }
    int page_one(int rank, int leader, int forced = 0)
    {
        ap_xroute_award aw;
        int st = ap_xcup_leg_result(&c, &io, level, track, rank, leader, forced, &aw);
        for (int i = 0; i < aw.count; ++i) { sent.insert(aw.codes[i]); done.insert(aw.codes[i]); }
        if (aw.garage_won >= 0) garage_won = aw.garage_won;
        return st;
    }
    // Page two: UI_CupStandings_Finish increments trackIndex first.
    int page_two(ap_xcup_dest *ret)
    {
        ++track;
        if (track < 4) {
            ap_xcup_stage st;
            int r = ap_xcup_advance(&c, &io, track, &st, ret);
            if (r == AP_XCUP_OK) {
                const ctr_content_pad *pad = ap_content_plan_pad(c.route.physical);
                expect(pad && st.engine_cup == (pad->gem_cup == 104 ? 4 : 0), "next leg keeps its roster");
                request(st.level);
                return r;
            }
            track = 0;
            request(ret->hub);
            return r;
        }
        track = 0;
        int r = ap_xcup_return(&c, ret);
        request(ret->hub);
        return r;
    }
};

static const ctr_content_pad *find_cup(bool sweep)
{
    for (int id = 0; id <= 110; ++id) {
        const ctr_content_pad *p = ap_content_plan_pad(id);
        if (p && p->occupied && p->cup && p->racer_lock < 0 && (p->sweep_location > 0) == sweep) return p;
    }
    return nullptr;
}

// Purple Gem Cup on pad 12 (hub 28), Mystery Caves leg 1, also pad 4 standalone.
static void gauntlet_cup_flow()
{
    expect(bind_room(load("boss-cups-gauntlet")), "gauntlet binds");
    reset_state();
    const ctr_content_pad *cup = ap_content_plan_pad(12), *solo = ap_content_plan_pad(4);
    if (!cup || !solo) { expect(false, "gauntlet pads"); return; }
    Host h;
    ap_xcup_stage st;
    expect(ap_xcup_enter(&h.c, &io, 12, 1, &st) == AP_XCUP_OK && st.level == 9 && st.engine_cup == 4 && st.leg == 0 &&
               st.laps == cup->legs[0].laps,
           "entry: pad 12 stages Mystery Caves (9) as leg 1 with the Purple Gem Cup roster and the plan's laps");
    h.request(st.level);
    expect(h.start() == cup->legs[0].laps, "level start: the bridge forces the plan's laps after MainInit");
    ap_xroute r;
    expect(ap_xroute_enter(&h.s, &io, 4, AP_CONTENT_MODE_TROPHY, &r) == AP_XROUTE_E_BUSY,
           "standalone pad 4 cannot arm while the cup leg is live");
    expect(h.page_one(0, 1) == AP_XCUP_OK && !cup->legs[0].victory && h.sent.empty() && !h.sent.count(solo->trophy_location) &&
               !h.sent.count(cup->trophy_location),
           "leg 1: no separate leg victory in this fixture, no solo Trophy or Gem");
    expect(h.page_one(0, 1) == AP_XCUP_E_ORDER, "leg 1: a second page-one call earns nothing");
    ap_xcup_dest ret;
    for (int leg = 1; leg < 4; ++leg) {
        expect(h.page_two(&ret) == AP_XCUP_OK && h.level == leg_level(&cup->legs[leg]) && h.track == leg,
               "advance: leg " + std::to_string(leg + 1) + " comes from the AP pad, not AdventureSession_CupTrack");
        expect(h.start() == cup->legs[leg].laps, "level start: leg " + std::to_string(leg + 1));
        expect(!h.sent.count(cup->trophy_location), "no Gem before the last leg");
        expect(h.page_one(leg == 2 ? 1 : 0, 1) == AP_XCUP_OK, "page one: leg " + std::to_string(leg + 1));
    }
    expect(h.sent.count(cup->trophy_location) == 1, "last leg: the Gem 35011204 on a points win");
    expect(!h.sent.count(cup->legs[2].victory), "no leg victory for second place on leg 3");
    expect(h.page_two(&ret) == AP_XCUP_OK && ret.hub == 28 && ret.spawn == 12 && ret.garage == -1 && h.level == 28,
           "return: hub 28, spawn at pad 12");
    expect(!ap_xcup_armed(&h.c) && !h.s.active, "the hub load closes the route");
    expect(ap_xroute_enter(&h.s, &io, 4, AP_CONTENT_MODE_TROPHY, &r) == AP_XROUTE_OK,
           "standalone pad 4 is available after the cup");
    ap_xroute_clear(&h.s);
    std::cout << "gauntlet cup: sent " << h.sent.size() << " codes, Gem " << cup->trophy_location << '\n';
}

// Sweep, restart, forced loss, a lost cup and already checked codes.
static void cup_credit()
{
    expect(bind_room(load("cups")), "cups binds");
    const ctr_content_pad *cup = ap_content_plan_pad(101);
    if (!cup || !cup->cup || !cup->sweep_location || !cup->legs[3].victory) {
        expect(false, "cups: must have a sweep and a fourth-leg victory"); return;
    }
    for (int pass = 0; pass < 5; ++pass) { // 0 clean, 1 restart leg 3, 2 forced loss leg 4, 3 lost on points, 4 Win already checked
        reset_state();
        if (pass == 4) done.insert(cup->trophy_location);
        Host h;
        ap_xcup_stage st;
        ap_xcup_dest ret;
        expect(ap_xcup_enter(&h.c, &io, cup->physical, 1, &st) == AP_XCUP_OK, "cups: enters");
        h.request(st.level);
        for (int leg = 0; leg < 4; ++leg) {
            if (leg) expect(h.page_two(&ret) == AP_XCUP_OK, "cups: advance");
            expect(h.start() > 0, "cups: level start");
            if (pass == 1 && leg == 2) {
                expect(ap_xcup_restart(&h.c) == AP_XCUP_OK, "cups: restart leg 3");
                expect(h.start() > 0, "cups: restarted leg starts");
            }
            const int forced = pass == 2 && leg == 3;
            expect(h.page_one(0, pass != 3, forced) == AP_XCUP_OK, "cups: page one");
            if (leg == 0) expect(ap_xcup_restart(&h.c) == AP_XCUP_E_ORDER, "cups: no restart after the leg result");
        }
        const std::string p = " pass " + std::to_string(pass);
        expect((h.sent.count(cup->trophy_location) == 1) == (pass == 0 || pass == 1 || pass == 2), "cups: Win" + p);
        expect((h.sent.count(cup->sweep_location) == 1) == (pass == 0 || pass == 4), "cups: Win All Legs" + p);
        expect((h.sent.count(cup->legs[3].victory) == 1) == (pass != 2), "cups: forced loss blocks the leg victory" + p);
        expect(h.page_two(&ret) == AP_XCUP_OK && ret.hub == cup->hub && ret.spawn == cup->physical, "cups: return" + p);
    }
}

// Disconnect, reconnect and rebinding between and during legs.
static void disconnect_and_rebind()
{
    const J room = load("cups-trial-legs"), other = load("boss-cups-gauntlet");
    expect(bind_room(room), "rebind: binds");
    reset_state();
    const ctr_content_pad *cup = ap_content_plan_pad(3);
    if (!cup || !cup->cup || !cup->legs[1].victory) { expect(false, "rebind: must have a leg 2 victory"); return; }
    const int physical = cup->physical, hub = cup->hub;
    const int64_t win = cup->trophy_location, victory1 = cup->legs[1].victory;
    Host h;
    ap_xcup_stage st;
    ap_xcup_dest ret;
    expect(ap_xcup_enter(&h.c, &io, physical, 1, &st) == AP_XCUP_OK, "rebind: enters");
    h.request(st.level);
    h.start();
    // A transport loss keeps the bound plan: the leg is still the live route and
    // the host's emitter retains the codes offline.
    expect(h.page_one(0, 1) == AP_XCUP_OK, "disconnect: the leg result still counts while offline");
    // Same-room reconnect between legs: slot_data is parsed and bound again.
    expect(bind_room(room), "reconnect: the same room binds again");
    expect(h.page_two(&ret) == AP_XCUP_OK && h.start() > 0, "reconnect: same room and epoch, the cup continues");
    expect(h.page_one(0, 1) == AP_XCUP_OK && h.sent.count(victory1), "reconnect: leg 2 pays its victory");
    expect(h.page_two(&ret) == AP_XCUP_OK && h.start() > 0, "reconnect: leg 3 starts");
    // Another slot during leg 3: the result is stale and the cup ends at its hub.
    expect(bind_room(other, "seed-B"), "rebind: another room binds");
    expect(h.page_one(0, 1) == AP_XROUTE_E_STALE, "rebind: leg 3 result of the old room is stale");
    expect(h.page_two(&ret) == AP_XCUP_E_ABORT && ret.hub == hub && h.track == 0 && h.level == hub,
           "rebind: page two returns to the old hub instead of racing leg 4");
    expect(!ap_xcup_armed(&h.c) && !h.s.active, "rebind: nothing armed afterwards");
    expect(!h.sent.count(win), "rebind: no Win from a cup that crossed rooms");
    // The same room with a refused rebind (plan withdrawn) also ends the cup.
    expect(bind_room(room), "rebind: back to the first room");
    reset_state();
    Host k;
    expect(ap_xcup_enter(&k.c, &io, physical, 1, &st) == AP_XCUP_OK, "withdraw: enters");
    k.request(st.level);
    k.start();
    ap_seedcfg_parse_json(J::object()); // leave the save: no plan
    expect(k.page_one(0, 1) == AP_XROUTE_E_STALE, "withdraw: no credit without a bound plan");
    expect(k.page_two(&ret) == AP_XCUP_E_ABORT && ret.hub == hub, "withdraw: returns to the hub");
}

// Loads, starts and calls the host may make out of order.
static void sequencing()
{
    expect(bind_room(load("cups")), "sequencing: binds");
    reset_state();
    const ctr_content_pad *cup = find_cup(true);
    expect(cup != nullptr, "sequencing: sweep cup fixture");
    if (!cup) return;
    ap_xcup_stage st;
    ap_xcup_dest ret;
    ap_xroute_award aw;
    const ctr_content_pad *leg_check = ap_content_plan_pad(103);
    if (!leg_check || !leg_check->cup || leg_check->legs[0].victory <= 0) {
        expect(false, "sequencing: need real first-leg credit"); return;
    }
    for (int step = 0; step < 3; ++step) {
        reset_state();
        Host h;
        expect(ap_xcup_enter(&h.c, &io, leg_check->physical, 1, &st) == AP_XCUP_OK, "sequencing: enter");
        if (step > 0) h.request(st.level);
        if (step == 2) expect(h.start() > 0 && ap_xcup_restart(&h.c) == AP_XCUP_OK, "sequencing: retry");
        const int status = ap_xcup_leg_result(&h.c, &io, st.level, 0, 0, 1, 0, &aw);
        std::cout << "early result " << step << " proposed " << aw.count << " code(s)\n";
        expect(status == AP_XCUP_E_ORDER && !aw.count,
               step == 0 ? "no credit before load" : step == 1 ? "no credit before start" : "no credit during restart");
        if (step == 0) h.request(st.level);
        expect(h.start() > 0 && h.page_one(0, 1) == AP_XCUP_OK &&
               h.sent.count(leg_check->legs[0].victory), "started leg can finish and earn the check");
    }
    reset_state();
    {
        Host h;
        expect(ap_xcup_enter(&h.c, &io, cup->physical, 1, &st) == AP_XCUP_OK, "ownership: enter");
        h.request(st.level);
        h.start();
        ap_xroute_session_init(&h.s);
        ap_xroute current{};
        expect(ap_xroute_enter(&h.s, &io, cup->physical, -1, &current) == AP_XROUTE_OK, "ownership: re-enter");
        expect(ap_xcup_restart(&h.c) == AP_XROUTE_E_STALE && ap_xroute_is_live(&h.s, &current),
               "an old bridge cannot restart the new attachment");
        ap_xcup_exit(&h.c, &ret);
        expect(ap_xroute_is_live(&h.s, &current), "an old bridge cannot clear another cup");
    }
    {
        Host h; // a foreign load (main menu, another track) ends the route
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        expect(ap_xcup_on_load_requested(&h.c, 39) == 1 && !ap_xcup_armed(&h.c) && !h.s.active, "foreign load ends the cup");
        expect(ap_xcup_leg_result(&h.c, &io, st.level, 0, 0, 1, 0, &aw) == AP_XCUP_E_NONE && aw.count == 0,
               "no result after a foreign load");
    }
    {
        Host h; // a level start on another track index (quick load of an earlier leg)
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        h.request(st.level);
        h.start();
        h.page_one(0, 1);
        h.page_two(&ret);
        h.track = 0;
        expect(h.start() == -1 && !ap_xcup_armed(&h.c), "level start on a rewound track index ends the cup");
    }
    {
        Host h; // a level start before the staged load was requested
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        h.level = st.level;
        expect(h.start() == -1, "level start without the staged load request ends the cup");
    }
    {
        Host h; // page one reports a different level than the route's leg
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        h.request(st.level);
        h.start();
        expect(ap_xcup_leg_result(&h.c, &io, st.level + 1, 0, 0, 1, 0, &aw) == AP_XCUP_E_MISMATCH && aw.count == 0,
               "page one on a different level earns nothing");
        expect(h.page_two(&ret) == AP_XCUP_E_ABORT && ret.hub == cup->hub, "and page two goes home");
    }
    {
        Host h; // page two without page one
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        h.request(st.level);
        h.start();
        expect(h.page_two(&ret) == AP_XCUP_E_ABORT, "advance without the leg result goes home");
    }
    {
        Host h; // exit to map during leg 2
        ap_xcup_enter(&h.c, &io, cup->physical, 1, &st);
        h.request(st.level);
        h.start();
        h.page_one(0, 1);
        h.page_two(&ret);
        h.start();
        expect(ap_xcup_exit(&h.c, &ret) == AP_XCUP_OK && ret.hub == cup->hub && ret.spawn == cup->physical,
               "exit to map: hub and pad of the cup");
        expect(ap_xcup_leg_result(&h.c, &io, h.level, 1, 0, 1, 0, &aw) == AP_XCUP_E_NONE && aw.count == 0,
               "exit to map: a late leg result earns nothing");
        h.request(ret.hub);
        expect(!ap_xcup_armed(&h.c) && !h.s.active, "exit to map: the hub load closes it");
    }
    {
        Host h; // a standalone route is not cleared by the cup bridge
        ap_xroute r;
        const ctr_content_pad *pad = nullptr;
        for (int id = 0; id <= 110 && !pad; ++id) {
            const ctr_content_pad *p = ap_content_plan_pad(id);
            if (p && p->occupied && !p->cup && !p->crystal && ap_content_mode_slot(p, AP_CONTENT_MODE_TROPHY) >= 0) pad = p;
        }
        expect(pad && ap_xroute_enter(&h.s, &io, pad->physical, AP_CONTENT_MODE_TROPHY, &r) == AP_XROUTE_OK,
               "standalone route arms");
        expect(ap_xcup_enter(&h.c, &io, cup->physical, 1, &st) == AP_XROUTE_E_BUSY, "cup waits for the standalone route");
        ap_xcup_on_load_requested(&h.c, 39);
        expect(h.s.active, "the cup's load observer leaves a standalone route alone");
        ap_xroute_clear(&h.s);
    }
}

// One human seat owns the AP slot.
static void seats()
{
    expect(bind_room(load("cups")), "seats: binds");
    reset_state();
    const ctr_content_pad *cup = find_cup(true);
    if (!cup) return;
    Host h;
    ap_xcup_stage st;
    expect(ap_xcup_enter(&h.c, &io, cup->physical, 2, &st) == AP_XCUP_E_SEATS && !h.s.active && !ap_xcup_armed(&h.c),
           "co-op: a two-seat cup is refused at the pad");
    expect(ap_xcup_enter(&h.c, &io, cup->physical, 1, &st) == AP_XCUP_OK, "solo enters");
    h.request(st.level);
    h.seats = 2;
    expect(h.start() == -1 && !ap_xcup_armed(&h.c), "a second seat joining before the race ends the cup");
}

// Garage cup: the boss reward path, the garage return, no Gem.
static void garage()
{
    expect(bind_room(load("bosses-cups")), "garage: binds");
    reset_state();
    const ctr_content_pad *roo = ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD);
    if (!roo) { expect(false, "garage: pad 1000"); return; }
    Host h;
    ap_xcup_stage st;
    ap_xcup_dest ret;
    expect(ap_xcup_enter(&h.c, &io, AP_CONTENT_GARAGE_CUP_PAD, 1, &st) == AP_XCUP_OK && st.level == leg_level(&roo->legs[0]),
           "garage: enters on a track level");
    h.request(st.level);
    for (int leg = 0; leg < 4; ++leg) {
        if (leg) h.page_two(&ret);
        h.start();
        expect(h.page_one(0, 1) == AP_XCUP_OK, "garage: page one");
    }
    expect(h.garage_won == 0 && !h.sent.count(roo->trophy_location), "garage: won garage 0 goes to the boss reward path");
    expect(h.page_two(&ret) == AP_XCUP_OK && ret.garage == 0 && ret.spawn == -1 && ret.hub == roo->hub,
           "garage: returns to the garage, not a pad");
}

static void local_grants()
{
    expect(bind_room(load("cups")), "grants: binds");
    expect(!ap_xroute_local_grant_allowed(1) && !ap_xroute_local_grant_allowed(0),
           "Expanded's Gem, boss racer bit and prize stay off with an AP plan");
    ap_seedcfg_parse_json(J::object());
    expect(ap_xroute_local_grant_allowed(0), "standalone Expanded keeps its own grants");
}

int main()
{
    gauntlet_cup_flow();
    cup_credit();
    disconnect_and_rebind();
    sequencing();
    seats();
    garage();
    local_grants();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
