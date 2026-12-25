// Reads rooms ({"slot_data", "locations"} JSON files) and prints, per room, what the
// Expanded host refuses and which checks its real route functions can pay with
// every item held. No socket, game or driving. Built by matrix.sh.
#include "ap_seedcfg.h"
#include "ap_expanded_route.h"
#include "ap_expanded_support.hpp"
#include "ap_expanded_venue.h"
#include "ap_content_modes.h"
#include "ap_goal_logic.h"
#include "ap_boss_won_flags.h"
#include <fstream>
#include <iostream>
#include <map>
#include <set>

extern "C" void AP_LogLine(const char *) {}
static int counts[15];
static std::set<int64_t> paid;

static void rungs(ap_xroute_session &s, const ap_xroute_io &io, const ap_xroute &r)
{
    ap_xroute_award a;
    if (!ap_xroute_rungs(&s, &io, &r, 1, 1, &a)) paid.insert(a.codes, a.codes + a.count);
}

// What any drive of the race can pay before its result.
static void track(ap_xroute_session &s, const ap_xroute_io &io, const ap_xroute &r)
{
    ap_xroute_award a;
    for (int check : {AP_XROUTE_CHECK_LAP, AP_XROUTE_CHECK_WUMPA})
        if (!ap_xroute_track_check(&s, &io, &r, check, &a)) paid.insert(a.codes, a.codes + a.count);
    if (const ctr_content_sanity *row = ap_xroute_sanity(&r))
        for (const auto &family : row->locations)
            for (int64_t code : family) if (code > 0) paid.insert(code);
}

// Drive each leg to first place, as the cup adapter does. Returns the garage a boss cup won, or -1.
static int drive_cup(ap_xroute_session &s, const ap_xroute_io &io, int pad)
{
    int garage = -1;
    ap_xroute r;
    if (ap_xroute_enter(&s, &io, pad, -1, &r)) return -1;
    for (;;) {
        rungs(s, io, r);
        track(s, io, r);
        ap_xroute_result won{};
        won.cup_final = won.cup_won = r.leg == 3;
        ap_xroute_award a;
        if (ap_xroute_finish(&s, &io, &r, &won, &a)) break;
        garage = a.garage_won;
        if (r.leg == 3 || ap_xroute_next_leg(&s, &io, &r)) break;
    }
    ap_xroute_clear(&s);
    return garage;
}

static nlohmann::json room(const char *path)
{
    nlohmann::json in, out;
    std::ifstream(path) >> in;
    const auto &sd = in["slot_data"];
    const auto ids = in["locations"].get<std::vector<int64_t>>();
    paid.clear();
    ap_seedcfg_parse_json(sd);
    if (ap_seedcfg_rejected() || !ap_content_plan_bind("matrix", 0, 1, ids.data(), ids.size())) {
        out["parser"] = ap_seedcfg_reject_reason();
        return out;
    }
    const auto support = ap_xsupport_check(sd);
    auto blocked = support.blocked;
    char box[192] = "";
    if (blocked.empty() && ap_content_plan_item_boxes()->present && !ap_xvenue_boxes_supported(box, sizeof box))
        blocked.push_back(std::string("item boxes (") + box + ")"); // the next check at connect
    out["blocked"] = blocked;
    out["inactive"] = support.inactive;

    for (int &x : counts) x = 99;
    ap_xroute_session s;
    ap_xroute_session_init(&s);
    ap_xroute_io io{};
    io.counts = counts;
    io.checked = [](int64_t k) { return (int)paid.count(k); };
    io.may_load = io.racer_unlocked = [](int) { return 1; };
    io.letter_received = [](int64_t) { return 1; };
    io.retail_target = [](int, int t) { return 96000 - 9600 * t; };
    io.custom_host = [](int source) { return 256 + source; }; // every track installed
    io.allow_replay = io.trial_letters = io.arenas = 1;
    for (int pass = 0; pass < 3; ++pass)
        for (int id = 0; id <= 104; ++id) {
            const auto *p = ap_content_plan_pad(id);
            if (!p || !p->occupied) continue;
            ap_xroute_pad_view w;
            ap_xroute_pad_view_of(&s, &io, id, p->hub, 0, &w);
            if (!w.enterable) continue;
            if (p->crystal) {
                ap_xroute r;
                ap_xroute_award a;
                if (ap_xroute_enter(&s, &io, id, -1, &r)) continue;
                for (int n = 0; n < 20; ++n)
                    if (!ap_xroute_crystal(&s, &io, &r, n, &a)) paid.insert(a.codes, a.codes + a.count);
                if (!ap_xroute_finish_arena(&s, &io, &r, 20, &a)) paid.insert(a.codes, a.codes + a.count);
                ap_xroute_clear(&s);
                continue;
            }
            if (p->cup) {
                int64_t codes[6];
                int slots[6];
                const int n = ap_content_cup_codes(p, codes, slots);
                paid.insert(codes, codes + n);
                drive_cup(s, io, id);
                continue;
            }
            if (ap_content_mode_open(p, AP_CONTENT_MODE_TROPHY, counts, io.checked)) {
                paid.insert(p->trophy_location);
                ap_xroute r;
                if (!ap_xroute_enter(&s, &io, id, AP_CONTENT_MODE_TROPHY, &r)) { rungs(s, io, r); track(s, io, r); }
                ap_xroute_clear(&s);
            }
            for (int mode : {AP_CONTENT_MODE_CTR, AP_CONTENT_MODE_RELIC}) {
                ap_xroute r;
                if (ap_content_mode_slot(p, mode) < 0 || ap_xroute_probe_challenge(&s, &io, id, p->hub, 0, mode, &r)) continue;
                if (mode == AP_CONTENT_MODE_CTR) {
                    paid.insert(p->ctr_location);
                    paid.insert(ap_content_mode_paired_trophy(p, mode));
                    if (!ap_xroute_enter(&s, &io, id, mode, &r)) { rungs(s, io, r); track(s, io, r); }
                    ap_xroute_clear(&s);
                    paid.insert(p->letter_locations, p->letter_locations + 3);
                } else {
                    ap_xroute_result clean{};
                    ap_xroute_award a;
                    clean.perfect = clean.race_time = 1;
                    if (!ap_xroute_enter(&s, &io, id, mode, &r)) {
                        track(s, io, r);
                        if (!ap_xroute_finish_challenge(&s, &io, &r, mode, r.host_level, &clean, &a))
                            paid.insert(a.codes, a.codes + a.count);
                    }
                    ap_xroute_clear(&s);
                }
            }
            paid.insert(p->box_locations, p->box_locations + p->box_count);
        }
    int bosses = 0;
    for (int g = 0; g < 4; ++g) {
        ap_xroute_boss_view w;
        ap_xroute_boss_view_of(&s, &io, g, 26 + g, 0, &w);
        if (w.cup) {
            if (!w.enterable || drive_cup(s, io, AP_CONTENT_GARAGE_CUP_PAD + g) != g) continue;
            paid.insert(35011100 + g);
            ++bosses;
            continue;
        }
        ap_xroute r;
        if (ap_xroute_enter_boss(&s, &io, g, &r)) continue;
        paid.insert(r.route_code);
        track(s, io, r);
        ap_xroute_clear(&s);
        ++bosses;
    }
    // Oxide's garage as a finished player finds it: every boss won, then race by race.
    static int won;
    won = AP_BOSS_WON_PRESENT | ((1 << bosses) - 1);
    io.bosses_won = [] { return won; };
    io.wumpa_met = [] { return 1; };
    bool first = false, final = false;
    for (int race = 0; race < 2; ++race) {
        ap_xroute r;
        ap_xroute_award a;
        ap_xroute_result win{};
        if (ap_xroute_enter_boss(&s, &io, AP_XROUTE_OXIDE, &r)) break;
        track(s, io, r);
        if (ap_xroute_finish(&s, &io, &r, &win, &a)) break;
        if (a.final_next) { // a final of two races
            if (ap_xroute_final_next(&s, &io, &r)) break;
            track(s, io, r);
            if (ap_xroute_finish(&s, &io, &r, &win, &a)) break;
        }
        paid.insert(a.codes, a.codes + a.count);
        first |= a.oxide_first > 0;
        final |= a.oxide_final > 0;
        if (a.oxide_first) won |= AP_BOSS_WON_OXIDE_FIRST;
    }
    std::map<std::string, int> unpaid;
    for (const auto &c : sd["content_plan"]["checks"]) {
        const std::string kind = c["kind"];
        if (kind == "itemsanity" || kind == "hit" || kind == "wumpa_shop") continue; // global senders
        if (!paid.count(c["location"].get<int64_t>())) unpaid[kind]++;
    }
    out["total"] = ids.size();
    out["unpaid"] = unpaid;
    // The conditions of HostGoal.
    out["goal"] = AP_ComposedGoalMet(ctr_cfg.goal_oxide, first, final, ctr_cfg.goal_bosses, bosses, 0, 0) != 0;
    return out;
}

int main(int argc, char **argv)
{
    nlohmann::json all;
    for (int i = 1; i < argc; ++i) all[argv[i]] = room(argv[i]);
    std::cout << all.dump(1) << "\n";
}
