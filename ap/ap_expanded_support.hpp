#ifndef AP_EXPANDED_SUPPORT_HPP
#define AP_EXPANDED_SUPPORT_HPP
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

// What the Expanded host can finish. A room is admitted only when its goal and
// every one of its checks has a handler here, so progression can never sit on a
// check nobody can send. Remove a row when its handler lands. The option matrix
// (tools/expanded-matrix) holds this table to the real route functions.
struct ap_xsupport_report {
    std::vector<std::string> blocked;  // YAML options that make the room unfinishable
    std::vector<std::string> inactive; // YAML options without effect; the room stays playable
};
// Call after ap_seedcfg_parse_json accepted this slot_data and the plan is bound.
ap_xsupport_report ap_xsupport_check(const nlohmann::json &slot_data);
// The player's sentence, "" when nothing blocks the room.
std::string ap_xsupport_message(const ap_xsupport_report &report);
#endif
