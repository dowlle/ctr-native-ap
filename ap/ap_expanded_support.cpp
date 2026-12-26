// Room support of the Expanded host. See ap_expanded_support.hpp.
#include "ap_expanded_support.hpp"
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_boss_venue.h"
#include "ap_expanded_venue.h"
#include <algorithm>
#include <map>

namespace {
void add(std::vector<std::string> &list, const std::string &name)
{
    if (std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
}

// Check kinds with a sender, and the option that adds each kind without one.
const std::map<std::string, const char *> CHECKS = {
    {"trophy", nullptr}, {"ctr", nullptr}, {"relic", nullptr}, {"letter", nullptr},
    {"box", nullptr}, {"cup", nullptr}, {"cup_leg", nullptr}, {"cup_sweep", nullptr},
    {"boss_race", nullptr}, {"itemsanity", nullptr}, {"hit", nullptr}, {"wumpa_shop", nullptr},
    {"podium", nullptr}, {"crystal", nullptr}, {"crystal_pickup", nullptr}, {"lap", nullptr}, {"wumpa", nullptr},
    {"weapon_crate", nullptr}, {"wumpa_crate", nullptr}, {"wumpa_fruit", nullptr},
    {"perfect", nullptr}, {"boss_cup", nullptr},
};
}

ap_xsupport_report ap_xsupport_check(const nlohmann::json &slot_data)
{
    ap_xsupport_report r;
    const auto &plan = slot_data.at("content_plan");
    const ctr_content_bosses *bosses = ap_content_plan_bosses();

    for (const auto &check : plan.at("checks")) {
        const std::string kind = check.value("kind", "");
        const auto row = CHECKS.find(kind);
        if (row == CHECKS.end()) add(r.blocked, kind);
        else if (row->second) add(r.blocked, row->second);
    }
    if (bosses && bosses->present) {
        for (int g = 0; g < 4; ++g) {
            if (bosses->cup[g]) continue;
            if (bosses->venue_package[g] < 0 && !bosses->venue_cortex[g] && !AP_BossVenueCertified(g, bosses->venues[g]))
                add(r.blocked, "boss_track_shuffle");
        }
    }
    char why[192] = "";
    if (r.blocked.empty() && !ap_xvenue_plan_supported(why, sizeof why)) add(r.blocked, std::string("custom_tracks (") + why + ")");
    return r;
}

std::string ap_xsupport_message(const ap_xsupport_report &report)
{
    if (report.blocked.empty()) return {};
    std::string text = "Not supported in this preview: ";
    for (size_t i = 0; i < report.blocked.size(); ++i) text += (i ? ", " : "") + report.blocked[i];
    return text;
}
