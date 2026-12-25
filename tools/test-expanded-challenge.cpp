// g++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -DCTR_CUSTOM_TRACKS -I. -Iap -Iinclude -Iap/vendor/json/include
//   tools/test-expanded-challenge.cpp ap/ap_seedcfg.cpp
//   -x c ap/ap_expanded_route.c -x c ap/ap_expanded_venue.c
//   -x c platform/native_custom_content_verify.c -o /tmp/test-expanded-challenge
#include "ap_seedcfg.h"
#include "ap_content_modes.h"
#include "ap_expanded_route.h"
#include "ap_expanded_venue.h"
#include <cstring>
#include <nlohmann/json.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

extern "C" void AP_LogLine(const char *) {}
static int counts[15];
static int targets[] = {96000, 86400, 76800};
static int retail(int track, int tier)
{
    assert(track >= 0 && track < 18 && tier >= 0 && tier < 3);
    return targets[tier];
}

static int64_t owned[3];
static int has(int64_t item) { return item == owned[0] || item == owned[1] || item == owned[2]; }

// Every letter setting on a production room: each set of picked up letters and
// received items pays the token exactly when the room's own rule says so.
static int letters(const char *name, int mode, int drawn)
{
    nlohmann::json j;
    std::ifstream(std::string("tools/fixtures/content-plan/") + name + ".json") >> j;
    if (j.contains("slot_data")) j = nlohmann::json(j["slot_data"]);
    std::vector<int64_t> ids;
    for (const auto &c : j["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
    ap_seedcfg_parse_json(j);
    assert(!ap_seedcfg_rejected() && ap_content_plan_bind(name, 0, 1, ids.data(), ids.size()));
    assert(ap_content_plan_checks()->lettersanity == mode);
    ap_xroute_io io{};
    io.counts = counts;
    io.checked = [](int64_t) { return 1; };
    io.may_load = io.racer_unlocked = [](int) { return 1; };
    io.letter_received = has;
    io.trial_letters = io.allow_replay = 1;
    for (int &c : counts) c = 99;
    int pads = 0;
    for (int id = 0; id <= 110; ++id) {
        const auto *p = ap_content_plan_pad(id);
        if (!p || !p->occupied || p->crystal || p->cup || p->retail_id < 0 || ap_content_mode_slot(p, AP_CONTENT_MODE_CTR) < 0) continue;
        ap_xroute_session s;
        ap_xroute r;
        ap_xroute_session_init(&s);
        unsigned need = 0, items = 0;
        for (int i = 0; i < 3; ++i) {
            if (mode != 2 || p->letter_locations[i] > 0) need |= 1u << i;
            if (p->letter_items[i] > 0) items |= 1u << i;
        }
        assert(__builtin_popcount(need) == drawn && (mode < 2 ? !items : items == need));
        for (unsigned got = 0; got < 8; ++got)
            for (unsigned mask = 0; mask < 8; ++mask) {
                for (int i = 0; i < 3; ++i) owned[i] = got >> i & 1 ? p->letter_items[i] : -1;
                assert(ap_xroute_probe_challenge(&s, &io, id, p->hub, 0, AP_CONTENT_MODE_CTR, &r) == AP_XROUTE_OK);
                assert(ap_xroute_enter(&s, &io, id, AP_CONTENT_MODE_CTR, &r) == AP_XROUTE_OK);
                ap_xroute_result facts{};
                ap_xroute_award award;
                facts.letter_mask = mask;
                assert(ap_xroute_finish_challenge(&s, &io, &r, AP_CONTENT_MODE_CTR, p->retail_id, &facts, &award) == AP_XROUTE_OK);
                const bool paid = (mask & need) == need && (mode < 2 || (got & need) == need);
                assert((award.token > 0) == paid);
            }
        if (mode >= 2) {
            io.letter_received = nullptr;
            assert(ap_xroute_probe_challenge(&s, &io, id, p->hub, 0, AP_CONTENT_MODE_CTR, &r) == AP_XROUTE_E_LETTERS);
            io.letter_received = has;
        }
        ++pads;
    }
    return pads;
}

int main()
{
    nlohmann::json j;
    std::ifstream("tools/fixtures/content-plan/track-modes.json") >> j;
    std::vector<int64_t> ids;
    for (const auto &c : j["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
    ap_seedcfg_parse_json(j);
    assert(!ap_seedcfg_rejected() && ap_content_plan_bind("expanded-challenge", 0, 1, ids.data(), ids.size()));
    ap_xroute_session session;
    ap_xroute_session_init(&session);
    ap_xroute_io io{};
    io.counts = counts;
    io.checked = [](int64_t) { return 0; };
    io.may_load = io.racer_unlocked = [](int) { return 1; };
    io.retail_target = retail;
    int tested = 0, custom = 0, trials = 0;
    for (int id = 0; id <= 110; ++id) {
        const auto *p = ap_content_plan_pad(id);
        if (!p || !p->occupied || p->crystal || p->cup) continue;
        ap_xroute preview, route;
        auto probe = [&](int mode) {
            return ap_xroute_probe_challenge(&session, &io, id, p->hub, 0, mode, &preview);
        };
        if (p->retail_id < 0) {
            for (int &c : counts) c = 99;
            for (int slot = 0; slot < p->mode_count; ++slot) {
                const int mode = p->modes[slot], source = ap_xvenue_pad_source(p, mode);
                if (mode == AP_CONTENT_MODE_TROPHY) continue;
                io.custom_host = nullptr;
                assert(probe(mode) != AP_XROUTE_OK && !session.active);
                io.custom_host = [](int s) { return 300 + s; };
                const int status = probe(mode);
                std::cout << "custom pad " << id << " mode " << mode << " source " << source << " status " << status << "\n";
                if (status != AP_XROUTE_OK) continue;
                assert(preview.host_level == 300 + source && preview.laps == ap_content_mode_laps(p, mode) && !strcmp(preview.track_id, p->track_id));
                assert(ap_xroute_enter(&session, &io, id, mode, &route) == AP_XROUTE_OK);
                ap_xroute_result facts{};
                ap_xroute_award award;
                facts.letter_mask = mode == AP_CONTENT_MODE_CTR ? 7 : 0;
                facts.race_time = mode == AP_CONTENT_MODE_RELIC ? ap_xroute_relic_target(&io, p, 1) : 0;
                assert(ap_xroute_finish_challenge(&session, &io, &route, mode, 300 + source, &facts, &award) == AP_XROUTE_OK);
                if (mode == AP_CONTENT_MODE_CTR) assert(award.count == 1 && award.codes[0] == p->ctr_location);
                else assert(award.count == 2 && award.codes[1] == p->relic_locations[1]);
                ++custom;
            }
            continue;
        }
        for (int &c : counts) c = 99;
        assert(probe(AP_CONTENT_MODE_TROPHY) == AP_XROUTE_E_KIND);
        assert(ap_xroute_probe_challenge(&session, &io, id, p->hub, 1, AP_CONTENT_MODE_CTR, &preview) == AP_XROUTE_E_COOP);
        assert(ap_xroute_probe_challenge(&session, &io, id, p->hub + 1, 0, AP_CONTENT_MODE_CTR, &preview) == AP_XROUTE_E_HUB);
        io.retail_target = nullptr;
        assert(probe(AP_CONTENT_MODE_RELIC) == AP_XROUTE_E_CLOCK);
        io.retail_target = retail;
        targets[1] = targets[0] + 1;
        assert(probe(AP_CONTENT_MODE_RELIC) == AP_XROUTE_E_CLOCK);
        targets[1] = 86400;
        for (int mode : {AP_CONTENT_MODE_CTR, AP_CONTENT_MODE_RELIC}) {
            if (mode == AP_CONTENT_MODE_CTR && p->retail_id >= 16) {
                io.trial_letters = 0;
                assert(probe(mode) == AP_XROUTE_E_PLACEMENTS && !session.active);
                io.trial_letters = 1;
                ++trials;
            }
            if (p->modes[0] != mode) {
                for (int &c : counts) c = 0;
                counts[14] = 4;
                assert(probe(mode) == AP_XROUTE_E_LOCKED && !session.active);
                for (int &c : counts) c = 99;
            }
            assert(probe(mode) == AP_XROUTE_OK && !session.active && !preview.attempt);
            assert(preview.mode == mode && preview.host_level == p->retail_id);
            assert(preview.laps == ap_content_mode_laps(p, mode));
            const bool ctr = mode == AP_CONTENT_MODE_CTR;
            for (int trial = 0; trial < 5; ++trial) {
                assert(ap_xroute_enter(&session, &io, id, mode, &route) == AP_XROUTE_OK);
                ap_xroute_result facts{};
                ap_xroute_award award;
                auto finish = [&](const ap_xroute &r, int observed, int level) {
                    return ap_xroute_finish_challenge(&session, &io, &r, observed, level, &facts, &award);
                };
                int level = p->retail_id;
                ap_xroute stale = route;
                assert(ap_xroute_restart(&session, &route) == AP_XROUTE_OK);
                assert(finish(stale, mode, level) == AP_XROUTE_E_STALE && !award.count);
                assert(finish(preview, mode, level) == AP_XROUTE_E_STALE && !award.count);
                assert(finish(route, mode, level + 1) == AP_XROUTE_E_KIND && !award.count);
                assert(finish(route, AP_CONTENT_MODE_TROPHY, level) == AP_XROUTE_E_KIND && !award.count);
                if (!ctr) assert(finish(route, mode, level) == AP_XROUTE_E_ARG && !award.count && session.active);
                facts.letter_mask = 8;
                assert(finish(route, mode, level) == AP_XROUTE_E_ARG && !award.count && session.active);
                facts.letter_mask = ctr ? (trial == 1 ? 3 : 7) : 0;
                facts.rank = ctr && trial == 2;
                facts.forced_loss = trial == 3;
                facts.race_time = ctr ? 0 : trial == 4 ? targets[0] + 1 : targets[trial % 3];
                assert(finish(route, mode, level) == AP_XROUTE_OK && !session.active);
                if (ctr) {
                    int win = trial == 0 || trial == 4;
                    assert(award.count == win && (!win || award.codes[0] == p->ctr_location));
                } else {
                    assert(award.count == (trial < 3 ? trial + 1 : 0));
                    for (int i = 0; i < award.count; ++i) assert(award.codes[i] == p->relic_locations[i]);
                }
                assert(finish(route, mode, level) == AP_XROUTE_E_STALE && !award.count);
            }
        }
        ++tested;
    }
    assert(tested == 18 && custom > 0 && trials == 2);
    const int one = letters("ctr-first", 1, 3), two = letters("track-checks", 2, 2), only = letters("track-checks-global", 3, 3);
    assert(one && two && only);
    std::cout << "Letter settings: " << one << ", " << two << " and " << only << " tracks passed\n";
    std::cout << "Expanded challenge routes: 18 CTR, 18 Relic, 2 trial CTR refusals without letters and " << custom << " custom passed\n";
}
