// Ordinary boss garages for an Expanded host (ap_xroute_enter_boss), on production rooms.
// g++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -DCTR_CUSTOM_TRACKS -I. -Iap -Iinclude -Iap/vendor/json/include
//   tools/test-expanded-boss.cpp ap/ap_seedcfg.cpp
//   -x c ap/ap_expanded_route.c -x c ap/ap_expanded_venue.c
//   -x c platform/native_custom_content_verify.c -o /tmp/test-expanded-boss
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_expanded_route.h"
#include "ap_expanded_venue.h"
#include <cstring>
#include <nlohmann/json.hpp>
#include <cstdint>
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
static ap_xroute_io make_io()
{
    ap_xroute_io io{};
    io.counts = counts;
    io.checked = test_checked;
    return io;
}
static const ap_xroute_io io = make_io();

static void set_counts(int n) { for (int &c : counts) c = n; }
static bool bind_room(const char *name, const char *seed = "seed-A")
{
    J j;
    std::ifstream(std::string("tools/fixtures/content-plan/") + name + ".json") >> j;
    std::vector<int64_t> ids;
    for (const auto &c : j["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
    ap_seedcfg_parse_json(j);
    done.clear();
    set_counts(99);
    return !ap_seedcfg_rejected() && ap_content_plan_present() &&
           ap_content_plan_bind(seed, 0, 1, ids.data(), ids.size()) && ap_content_plan_active();
}

static void home_garages()
{
    static const int venue[4] = {6, 5, 1, 7}, racer[4] = {10, 9, 11, 8};
    expect(bind_room("bosses-final"), "home: binds");
    for (int g = 0; g < 4; ++g) {
        const std::string at = "garage " + std::to_string(g) + ": ";
        ap_xroute_session s;
        ap_xroute_boss_view v;
        ap_xroute r;
        ap_xroute_award a;
        ap_xroute_session_init(&s);
        set_counts(0);
        expect(ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_E_LOCKED && v.available && !v.enterable,
               at + "shut without its items");
        expect(ap_xroute_enter_boss(&s, &io, g, &r) == AP_XROUTE_E_LOCKED && !s.active, at + "a shut garage arms nothing");
        set_counts(99);
        expect(ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_OK && v.enterable && !v.complete &&
               v.host_level == venue[g] && v.opponent == racer[g], at + "its own venue and boss");
        expect(ap_xroute_boss_view_of(&s, &io, g, 25, 0, &v) == AP_XROUTE_E_HUB && !v.available, at + "not in another hub");
        expect(ap_xroute_boss_view_of(&s, &io, g, 26 + g, 1, &v) == AP_XROUTE_E_COOP && !v.enterable, at + "no co-op");
        expect(ap_xroute_enter_boss(&s, &io, g, &r) == AP_XROUTE_OK && r.kind == AP_XROUTE_BOSS && r.host_level == venue[g] &&
               r.laps == 3 && r.route_code == 35011100 + g, at + "enters");
        expect(ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_E_BUSY, at + "one race at a time");
        ap_xroute stale = r;
        stale.attempt--;
        const ap_xroute_result win{};
        expect(ap_xroute_finish(&s, &io, &stale, &win, &a) == AP_XROUTE_E_STALE && !a.count, at + "a stale attempt earns nothing");
        expect(ap_xroute_finish(&s, &io, &r, &win, &a) == AP_XROUTE_OK && a.count == 1 && a.codes[0] == 35011100 + g &&
               a.garage_won == -1, at + "a win earns the Boss Race check alone");
        expect(ap_xroute_finish(&s, &io, &r, &win, &a) == AP_XROUTE_E_STALE && !a.count, at + "once");
        done.insert(35011100 + g);
        expect(ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_OK && v.complete, at + "stays open when beaten");
        expect(ap_xroute_enter_boss(&s, &io, g, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &io, &r, &win, &a) == AP_XROUTE_OK &&
               !a.count, at + "a rematch resends nothing");
        done.clear();
        for (int forced = 0; forced < 2; ++forced) {
            ap_xroute_result loss{};
            loss.rank = !forced;
            loss.forced_loss = forced;
            expect(ap_xroute_enter_boss(&s, &io, g, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &io, &r, &loss, &a) == AP_XROUTE_OK &&
                   !a.count, at + "second place or a forced loss earns nothing");
        }
    }
}

// bosses.json asks garage 0 for any two Relics and garage 1 for any four Gems.
static void drawn_garages()
{
    expect(bind_room("bosses"), "drawn: binds");
    ap_xroute_session s;
    ap_xroute_boss_view v;
    ap_xroute r;
    ap_xroute_session_init(&s);
    set_counts(0);
    counts[1] = 1;
    expect(ap_xroute_boss_view_of(&s, &io, 0, 26, 0, &v) == AP_XROUTE_E_LOCKED, "drawn: one Relic is short");
    counts[3] = 1;
    expect(ap_xroute_boss_view_of(&s, &io, 0, 26, 0, &v) == AP_XROUTE_OK && v.host_level == 14 && v.opponent == 10,
           "drawn: Relics of two tiers add up and Ripper Roo races the drawn track");
    expect(ap_xroute_boss_view_of(&s, &io, 1, 27, 0, &v) == AP_XROUTE_E_LOCKED, "drawn: Relics are no Gems");
    expect(ap_xroute_enter_boss(&s, &io, 0, &r) == AP_XROUTE_OK, "drawn: enters");
    expect(bind_room("bosses", "seed-B"), "drawn: another room binds");
    const ap_xroute_result win{};
    ap_xroute_award a;
    expect(ap_xroute_finish(&s, &io, &r, &win, &a) == AP_XROUTE_E_STALE && !a.count, "drawn: the old room's race earns nothing");
}

static void refused_garages()
{
    ap_xroute_session s;
    ap_xroute_boss_view v;
    ap_xroute r;
    ap_xroute_session_init(&s);
    expect(bind_room("bosses-cups"), "refused: cups bind");
    for (int g = 0; g < 4; ++g)
        expect((ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_OK) == (g >= 2) && !v.cup,
               "refused: a boss cup this host cannot load");
    expect(ap_xroute_enter_boss(&s, &io, 0, &r) == AP_XROUTE_E_KIND && !s.active, "refused: a boss cup arms nothing");
    expect(bind_room("boss-shuffle"), "refused: kits bind");
    const ctr_content_bosses *drawn = ap_content_plan_bosses();
    int raced = 0;
    ap_xroute_io files = io;
    files.custom_host = [](int source) { return 300 + source; };
    for (int g = 0; g < 4; ++g) {
        const bool retail = drawn->venue_package[g] < 0 && !drawn->venue_cortex[g];
        ap_xroute_boss_view_of(&s, &files, g, 26 + g, 0, &v);
        expect(v.available && ctr_boss_encounters.composed[g] &&
               v.host_level == (retail ? drawn->venues[g] : 300 + ap_xvenue_garage_source(g)),
               "kits: a garage with a composed kit is raced with that kit");
        raced += v.available;
    }
    expect(raced == 4, "kits: on original and custom venues");
    expect(bind_room("bosses-custom"), "refused: custom venues bind");
    const ctr_content_bosses *b = ap_content_plan_bosses();
    int custom = 0;
    for (int g = 0; g < 4; ++g) {
        const bool own = b->venue_package[g] < 0 && !b->venue_cortex[g];
        custom += !own;
        expect((ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &v) == AP_XROUTE_OK) == own, "refused: a venue without files");
    }
    expect(custom > 0, "refused: the fixture has a custom venue");
    ap_xroute_io hosted = io;
    hosted.custom_host = [](int source) { return 300 + source; };
    for (int g = 0; g < 4; ++g) {
        if (b->venue_package[g] < 0 && !b->venue_cortex[g]) continue;
        ap_xroute r2;
        expect(ap_xroute_boss_view_of(&s, &hosted, g, 26 + g, 0, &v) == AP_XROUTE_OK && v.host_level == 300 + ap_xvenue_garage_source(g),
               "custom: an installed venue opens");
        expect(ap_xroute_enter_boss(&s, &hosted, g, &r2) == AP_XROUTE_OK && r2.laps == 3 && r2.host_level == v.host_level &&
               (b->venue_cortex[g] ? !strcmp(r2.track_id, "cortex_vortex") : !strncmp(r2.track_id, "custom/", 7)), "custom: three laps under its own name");
        ap_xroute_clear(&s);
    }
    expect(ap_xroute_boss_view_of(&s, &io, 5, 25, 0, &v) == AP_XROUTE_E_KIND && ap_xroute_boss_view_of(&s, &io, -1, 25, 0, &v) == AP_XROUTE_E_KIND,
           "refused: no such garage");
}

static int loads(int physical) { return ap_content_plan_pad(physical) != nullptr; }

static int leg_level(const ctr_content_leg *leg) { return leg->retail_id >= 0 ? leg->retail_id : 300 + ap_xvenue_leg_source(leg); }

// bosses-cups.json holds a boss cup in the first two garages.
static void cup_garages()
{
    ap_xroute_io c = make_io();
    c.may_load = loads;
    c.custom_host = [](int source) { return 300 + source; };
    c.allow_replay = 1;
    ap_xroute_session s;
    ap_xroute_boss_view v;
    ap_xroute r;
    ap_xroute_session_init(&s);
    expect(bind_room("bosses-cups"), "cups: binds");
    for (int g = 0; g < 2; ++g) {
        const std::string at = "cup " + std::to_string(g) + ": ";
        const int pad = AP_CONTENT_GARAGE_CUP_PAD + g;
        set_counts(0);
        expect(ap_xroute_boss_view_of(&s, &c, g, 26 + g, 0, &v) == AP_XROUTE_E_LOCKED && v.available && v.cup && !v.enterable,
               at + "shut without its items");
        expect(ap_xroute_enter(&s, &c, pad, -1, &r) == AP_XROUTE_E_LOCKED && !s.active, at + "a shut cup arms nothing");
        set_counts(99);
        expect(ap_xroute_boss_view_of(&s, &c, g, 26 + g, 0, &v) == AP_XROUTE_OK && v.enterable && !v.complete && v.opponent >= 0 &&
               v.host_level == leg_level(&ap_content_plan_pad(pad)->legs[0]), at + "offers its first leg");
        expect(ap_xroute_boss_view_of(&s, &c, g, 25, 0, &v) == AP_XROUTE_E_HUB && !v.available, at + "not in another hub");
        expect(ap_xroute_boss_view_of(&s, &c, g, 26 + g, 1, &v) == AP_XROUTE_E_COOP && !v.enterable, at + "no co-op");
        done.insert(35011100 + g);
        expect(ap_xroute_boss_view_of(&s, &c, g, 26 + g, 0, &v) == AP_XROUTE_OK && v.complete, at + "stays open when won");
        done.clear();
        expect(ap_xroute_enter(&s, &c, pad, -1, &r) == AP_XROUTE_OK && r.garage == g && r.kind == AP_XROUTE_CUP_LEG, at + "enters");
        expect(ap_xroute_boss_view_of(&s, &c, g, 26 + g, 0, &v) == AP_XROUTE_E_BUSY, at + "one race at a time");
        ap_xroute_clear(&s);
    }
}

static int won_bits, final_level;
static ap_xroute_io oxide_io()
{
    ap_xroute_io o = make_io();
    o.bosses_won = [] { return won_bits; };
    o.wumpa_met = [] { return 1; };
    o.custom_host = [](int source) { return source == AP_XVENUE_CORTEX ? final_level : -1; };
    return o;
}

struct Oxide { int refusal, final, host; };
static Oxide look(const ap_xroute_io &o, ap_xroute_session &s)
{
    ap_xroute_boss_view v;
    const int refusal = ap_xroute_boss_view_of(&s, &o, AP_XROUTE_OXIDE, 25, 0, &v);
    return {refusal, v.final, v.host_level};
}

static void oxide_races()
{
    const ap_xroute_io o = oxide_io();
    const ap_xroute_result win{};
    ap_xroute_session s;
    ap_xroute r;
    ap_xroute_award a;
    ap_xroute_boss_view v;
    ap_xroute_session_init(&s);
    final_level = 70;

    // any_percent: two bosses and two Gems before the first race, six Sapphires more for the last.
    expect(bind_room("bosses"), "oxide any: binds");
    const bool vortex = ap_content_plan_bosses()->final_track == CTR_CFG_OXIDE_FINAL_CORTEX_VORTEX;
    set_counts(0);
    counts[14] = 4;
    counts[9] = counts[10] = 1;
    won_bits = -1;
    expect(look(o, s).refusal == AP_XROUTE_E_LOCKED, "oxide any: shut while the personal wins are unknown");
    won_bits = 0x20 | 1;
    done = {35011100, 35011101, 35011102, 35011103};
    expect(look(o, s).refusal == AP_XROUTE_E_LOCKED, "oxide any: collected Boss Race checks are no wins");
    won_bits = 0x20 | 3;
    done.clear();
    counts[10] = 0;
    counts[9] = 2;
    expect(look(o, s).refusal == AP_XROUTE_E_LOCKED, "oxide any: two copies of one Gem are one colour");
    counts[10] = 1;
    counts[14] = 3;
    expect(look(o, s).refusal == AP_XROUTE_E_LOCKED, "oxide any: three Keys are short");
    counts[14] = 4;
    Oxide at = look(o, s);
    expect(at.refusal == AP_XROUTE_OK && !at.final && at.host == 13, "oxide any: the first race opens on Oxide Station");
    expect(ap_xroute_boss_view_of(&s, &o, AP_XROUTE_OXIDE, 26, 0, &v) == AP_XROUTE_E_HUB && !v.available, "oxide: only in Gem Stone Valley");
    expect(ap_xroute_boss_view_of(&s, &o, AP_XROUTE_OXIDE, 25, 1, &v) == AP_XROUTE_E_COOP, "oxide: no co-op");
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && r.garage == 4 && r.hub == 25 && r.laps == 3 &&
           r.route_code == 35011104, "oxide any: enters the first race");
    ap_xroute_result loss{};
    loss.rank = 1;
    expect(ap_xroute_finish(&s, &o, &r, &loss, &a) == AP_XROUTE_OK && !a.count && !a.oxide_first, "oxide any: a loss earns nothing");
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK &&
           a.count == 1 && a.codes[0] == 35011104 && a.oxide_first && !a.oxide_final, "oxide any: a win pays the first check");
    done.insert(35011104);
    expect(!look(o, s).final, "oxide any: the check alone does not move on to the last race");
    won_bits |= 0x10;
    at = look(o, s);
    expect(at.final && at.refusal == AP_XROUTE_E_LOCKED, "oxide any: the last race waits for its Relics");
    counts[1] = 6;
    won_bits &= ~3;
    at = look(o, s);
    expect(at.refusal == AP_XROUTE_OK && at.host == (vortex ? 70 : 13), "oxide any: Relics open the last race, bosses do not matter");
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && r.route_code == 35011105 &&
           ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK && a.count == 1 && a.codes[0] == 35011105 && !a.oxide_first,
           "oxide any: the last win pays its own check");
    done.insert(35011105);
    ap_xroute_boss_view_of(&s, &o, AP_XROUTE_OXIDE, 25, 0, &v);
    expect(v.complete && v.enterable, "oxide any: a finished garage can be raced again");

    // 101_percent with an optional first race and ten Relics of any tier.
    expect(bind_room("bosses-final"), "oxide final: binds");
    set_counts(0);
    counts[14] = 4;
    won_bits = 0x20;
    at = look(o, s);
    expect(at.refusal == AP_XROUTE_OK && !at.final, "oxide final: the first race is open meanwhile");
    counts[1] = 3; counts[2] = 3; counts[3] = 4;
    at = look(o, s);
    expect(at.refusal == AP_XROUTE_OK && at.final, "oxide final: ten Relics skip the optional first race");
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK &&
           a.count == 2 && a.codes[0] == 35011105 && a.codes[1] == 35011104 && a.oxide_first && a.oxide_final,
           "oxide final: the win collects both checks");
    if (ap_content_plan_bosses()->final_track == CTR_CFG_OXIDE_FINAL_CORTEX_VORTEX) {
        final_level = -1;
        expect(look(o, s).refusal == AP_XROUTE_E_LOCKED && ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_E_LOCKED,
               "oxide final: without the verified files it never falls back to Oxide Station");
    }

    // A mandatory first race is never skipped, and two bosses gate only the last one.
    expect(bind_room("bosses-zero-relics"), "oxide mandatory: binds");
    final_level = 70;
    set_counts(0);
    counts[14] = 4;
    won_bits = 0x20;
    at = look(o, s);
    expect(at.refusal == AP_XROUTE_OK && !at.final, "oxide mandatory: no boss is needed for the first race");
    won_bits = 0x23;
    expect(!look(o, s).final, "oxide mandatory: the first race still comes first");
    won_bits = 0x31;
    at = look(o, s);
    expect(at.final && at.refusal == AP_XROUTE_E_LOCKED, "oxide mandatory: one boss is short");
    won_bits = 0x33;
    expect(look(o, s).refusal == AP_XROUTE_OK, "oxide mandatory: two bosses and no Relic open the last race");

    expect(bind_room("chaos-final"), "oxide chaos: binds");
    won_bits = 0x3f;
    set_counts(99);
    at = look(o, s);
    expect(at.final && at.refusal == AP_XROUTE_OK && at.host >= 0, "oxide chaos: the five rivals wait behind the same garage");
    expect(bind_room("oxide-off-swap") && look(o, s).refusal == AP_XROUTE_E_KIND, "oxide disabled: no races");
}

// final-two-races.json: Cortex Vortex, then Oxide Station, against N. Oxide.
static void two_races()
{
    ap_xroute_io o = oxide_io();
    const ap_xroute_result win{};
    ap_xroute_result loss{};
    loss.rank = 1;
    ap_xroute_session s;
    ap_xroute r, next, stale;
    ap_xroute_award a;
    ap_xroute_session_init(&s);
    expect(bind_room("final-two-races"), "two races: binds");
    set_counts(99);
    won_bits = 0x3f;
    done.insert(35011104);
    final_level = -1;
    expect(look(o, s).refusal == AP_XROUTE_E_LOCKED, "two races: shut without the first track's files");
    final_level = 70;
    Oxide at = look(o, s);
    expect(at.final && at.refusal == AP_XROUTE_OK && at.host == 70, "two races: the garage leads to the first");
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && r.leg == 0 && r.host_level == 70 && r.laps == 3 &&
           !strcmp(r.track_id, "cortex_vortex") && r.route_code == 35011105, "two races: enters the first");
    expect(ap_xroute_final_next(&s, &o, &next) == AP_XROUTE_E_LEG, "two races: no second race before the first is won");
    expect(ap_xroute_finish(&s, &o, &r, &loss, &a) == AP_XROUTE_OK && !a.count && !a.final_next &&
           ap_xroute_final_next(&s, &o, &next) != AP_XROUTE_OK, "two races: a lost first race ends there");
    ap_xroute_clear(&s);

    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK &&
           a.final_next && !a.count && !a.oxide_final && !a.boss, "two races: the first win earns no check yet");
    expect(ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_E_STALE && !a.count, "two races: the first win counts once");
    expect(ap_xroute_final_next(&s, &o, &next) == AP_XROUTE_OK && next.leg == 1 && next.host_level == 13 && next.attempt != r.attempt &&
           !strcmp(next.track_id, "retail:13") && next.route_code == 35011105 && next.hub == 25, "two races: on to the second");
    expect(ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_E_STALE && !a.count, "two races: the first race cannot win the final");
    expect(ap_xroute_final_next(&s, &o, &stale) == AP_XROUTE_E_LEG, "two races: there is no third");

    stale = next;
    expect(ap_xroute_restart(&s, &r) == AP_XROUTE_OK && r.leg == 0 && r.host_level == 70 && !strcmp(r.track_id, "cortex_vortex"),
           "two races: another try starts at the first");
    expect(ap_xroute_finish(&s, &o, &stale, &win, &a) == AP_XROUTE_E_STALE && !a.count, "two races: the abandoned second race earns nothing");
    expect(ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK && a.final_next && !a.count &&
           ap_xroute_final_next(&s, &o, &next) == AP_XROUTE_OK && next.leg == 1, "two races: and has to win it again");
    expect(ap_xroute_finish(&s, &o, &next, &win, &a) == AP_XROUTE_OK && !a.final_next && a.count == 1 && a.codes[0] == 35011105 &&
           a.oxide_final, "two races: the second win pays the check");
    ap_xroute_clear(&s);

    // The optional first challenge comes along with the final, not with its first race.
    won_bits = 0x2f;
    done.clear();
    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && r.leg == 0 && ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK &&
           !a.count && !a.oxide_first && ap_xroute_final_next(&s, &o, &next) == AP_XROUTE_OK &&
           ap_xroute_finish(&s, &o, &next, &win, &a) == AP_XROUTE_OK && a.count == 2 && a.oxide_first && a.oxide_final,
           "two races: the skipped first challenge is paid at the end");
    ap_xroute_clear(&s);

    expect(ap_xroute_enter_boss(&s, &o, AP_XROUTE_OXIDE, &r) == AP_XROUTE_OK && ap_xroute_finish(&s, &o, &r, &win, &a) == AP_XROUTE_OK &&
           bind_room("final-two-races", "seed-B") && ap_xroute_final_next(&s, &o, &next) != AP_XROUTE_OK,
           "two races: another room does not go on");
}

int main()
{
    home_garages();
    drawn_garages();
    refused_garages();
    cup_garages();
    oxide_races();
    two_races();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures != 0;
}
