#include "ap_logic_reports.h"
#include "ap_box_map.h"
#include "ap_box_seat_logic.h"
#include "ap_content_plan.h"
#include "ap_seedcfg.h"
#include "ap_win_logic.h"
#include <algorithm>
#include <cstdio>

extern "C" void AP_LogicRuntime(APLogicEvidence *out);

namespace {
// Never identify a custom track by its borrowed engine slot, display name,
// author or room label. Only use the parsed package key and pinned geometry.
bool identity(APLogicEvidence &e, int retail, int cortex, int index) {
    const bool relic = e.mode == 3; // AP_RACE_RELIC
    const char *digest = nullptr;
    if (cortex) {
        std::snprintf(e.track, sizeof e.track, "cortex-vortex");
        digest = relic ? CTR_CFG_CORTEX_RELIC_LEV_SHA256 : CTR_CFG_CORTEX_LEV_SHA256;
    } else if (index >= 0) {
        const auto *pkg = ap_content_plan_package(index);
        if (!pkg || !pkg->content_id[0]) return false;
        std::snprintf(e.track, sizeof e.track, "%s", pkg->content_id);
        digest = relic && pkg->has_relic_files ? pkg->relic_lev_sha256 : pkg->lev_sha256;
    } else if (retail >= 0 && retail < AP_BOX_TRACK_COUNT) {
        std::snprintf(e.track, sizeof e.track, "retail:%d", retail);
        digest = "retail";
    } else return false;
    std::snprintf(e.revision, sizeof e.revision, "%s", digest);
    return e.revision[0] != 0;
}

bool ordinary(APLogicEvidence &e, const ctr_content_sanity *s, int id) {
    if (!s) return false;
    for (int family = 0; family < 3; ++family)
        for (int i = 0; i < 80 && i < s->counts[family]; ++i)
            if (s->locations[family][i] == id) {
                e.family = family + 2;
                e.ordinal = i + 1;
                return true;
            }
    return false;
}

bool standalone(APLogicEvidence &e, const ctr_content_pad &p, int id) {
    for (int i = 0; i < p.box_count; ++i) {
        if (p.box_locations[i] != id) continue;
        e.family = 1;
        e.ordinal = p.box_spots ? p.box_number[i] : i + 1;
        // Same spread over eligible crates as AP_BoxesSpawnCustom. Authored
        // coordinates (including mixed layouts) never consume a weapon seat.
        if (!p.box_spots && p.box_crates > 0 && p.box_count <= AP_BOX_SEAT_MAX &&
            !(p.box_seat_spots & (1u << i))) {
            const int limit = p.box_reviewed_crates ? p.box_reviewed_crates : p.box_crates;
            int n = 0;
            while (n < p.box_excluded_count && p.box_excluded[n] <= limit) ++n;
            e.seat = 1 + AP_BoxSeat_Original(i * (limit - n) / p.box_count, p.box_excluded, n);
        }
        return true;
    }
    for (int i = 0; i < 3; ++i)
        if (p.letter_locations[i] == id) {
            e.family = 5;
            e.ordinal = i + 1;
            return true;
        }
    return ordinary(e, ap_content_plan_sanity(p.track_id), id);
}

bool resolve(APLogicEvidence &e, int id) {
    // Older, pre-plan rooms only have retail box and letter identities here.
    // Never fall back to those addresses while a plan is waiting to bind.
    if (!ap_content_plan_present()) {
        for (int t = 0; t < AP_BOX_TRACK_COUNT; ++t) {
            for (int i = 0; i < 3; ++i)
                if (ctr_cfg.lettersanity_locations[t][i] == id) {
                    e.family = 5;
                    e.ordinal = i + 1;
                    return identity(e, t, 0, -1);
                }
            if (id >= AP_BOX_CODE_BASE && id < AP_BOX_CODE_BASE + AP_BOX_LOCATION_COUNT &&
                AP_BoxMap_Code(t, 0) == id - (id - AP_BOX_CODE_BASE) % AP_BOX_SLOTS_PER_TRACK) {
                e.family = 1;
                e.ordinal = 1 + (id - AP_BOX_CODE_BASE) % AP_BOX_SLOTS_PER_TRACK;
                return identity(e, t, 0, -1);
            }
        }
        return false;
    }
    int count = 0;
    const auto *routes = ap_content_plan_routes(id, &count);
    for (int i = 0; i < count; ++i) {
        const auto &r = routes[i];
        const auto *p = ap_content_plan_pad(r.node);
        if (p && p->cup && r.leg >= 1 && r.leg <= AP_CONTENT_CUP_LEGS) {
            const auto &leg = p->legs[r.leg - 1];
            if (ordinary(e, ap_content_plan_sanity(leg.track_id), id))
                return identity(e, leg.retail_id, leg.cortex, leg.package_index);
        } else if (p && !p->cup && !p->crystal && standalone(e, *p, id)) {
            return identity(e, p->retail_id, p->cortex, p->package_index);
        } else if (!p && r.node >= AP_CONTENT_GARAGE_CUP_PAD) {
            const auto *b = ap_content_plan_bosses();
            const int g = r.node - AP_CONTENT_GARAGE_CUP_PAD;
            if (g < 4 && ordinary(e, ap_content_plan_sanity_boss(g), id))
                return identity(e, b->venues[g], b->venue_cortex[g], b->venue_package[g]);
            if (g == 4 && (ordinary(e, ap_content_plan_sanity_boss(4), id) ||
                           ordinary(e, ap_content_plan_sanity_boss(5), id)))
                return identity(e, b->final_track, 0, -1);
        }
    }
    return false;
}
}

extern "C" int AP_LogicEvidence(int location, APLogicEvidence *out) {
    if (!out || location <= 0 || !ctr_cfg_active()) return 0;
    APLogicEvidence e{};
    e.seat = -1;
    AP_LogicRuntime(&e);
    if (!resolve(e, location)) return 0;
    const int state = AP_LocationLogicState(location);
    e.logic = state == 0 || state == 1 ? state : -1;
    e.required = ap_content_plan_active() ? std::min(ap_content_plan_check_boost(location), 3) : -1; // reports know 3 ranks
    e.difficulty = ctr_cfg.logic_difficulty;
    e.rules = ap_content_plan_ruling_version();
    *out = e;
    return 1;
}
