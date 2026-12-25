// 0.4.0 room line: fresh schema-20 rooms bind, 0.3.0 rooms are refused before
// bind. The server location set comes from the fixture's `server` record, the
// room's own location table, never from the plan's checks.
// g++ -m32 -std=c++17 -O2 -DCTR_AP -fsanitize=undefined -fno-sanitize-recover=all -Iap -Iap/vendor/json/include tools/test-room-line.cpp ap/ap_seedcfg.cpp -o /tmp/test-room-line
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using J = nlohmann::json;
extern "C" void AP_LogLine(const char *) {}
static int checks, failures;
static void expect(bool good, const std::string &why) {
    ++checks;
    if (!good) { ++failures; std::cout << "FAIL: " << why << '\n'; }
}
static J load(const char *name) {
    std::ifstream in(std::string("tools/fixtures/room-line/") + name);
    return J::parse(in);
}
static std::vector<int64_t> server_ids(const J &f) {
    std::vector<int64_t> ids;
    for (const auto &row : f["server"]["locations"]) ids.push_back(row["id"].get<int64_t>());
    return ids;
}
// The slot-connected order in ap_net.cpp: parse, present, room line, bind.
static int admit(const J &f) {
    ap_seedcfg_parse_json(f["slot_data"]);
    if (ap_seedcfg_rejected() || !ap_content_plan_present()) return 0;
    if (!ap_content_plan_room_current()) {
        ap_seedcfg_reject_late("This room was made with 0.3.0. Play it on the 0.3.0 client.");
        return 1;
    }
    const auto ids = server_ids(f);
    const auto &s = f["server"];
    return ap_content_plan_bind(s["seed"].get<std::string>().c_str(), s["team"].get<int>(), s["slot"].get<int>(),
                                ids.data(), ids.size()) ? 3 : 2;
}

int main() {
    int vanilla[20]{}; ctr_cfg_set_vanilla_cup_legs(vanilla);
    const J pos = load("positive-fresh-040.json"), neg = load("negative-room-030.json"),
            swap = load("negative-fresh-040-swapped.json");
    expect(pos["server"]["locations"].size() == 38 && neg["server"]["locations"] == pos["server"]["locations"],
           "the pair shares one 38-location server set");

    expect(admit(pos) == 3 && ap_content_plan_active() && ctr_cfg.schema_version == 20 &&
           ap_content_plan_room_identity() != 0, "fresh 0.4.0 room binds against its server set");
    const uint64_t epoch = ap_content_plan_epoch();

    expect(admit(neg) == 1 && ap_seedcfg_rejected() && !ctr_cfg_active() && !ap_content_plan_active() &&
           ap_content_plan_epoch() == 0 && ap_content_plan_room_identity() == 0, "0.3.0 room refused before bind");
    // forget() after a bind advances the epoch by design (stale credit), so
    // the fresh room rebinds with a later epoch.
    expect(admit(pos) == 3 && ap_content_plan_epoch() > epoch, "fresh room rebinds after a refused 0.3.0 room");

    expect(admit(swap) == 2 && ap_seedcfg_rejected() && !ap_content_plan_active(),
           "fresh room refused when one server location differs from the plan");

    // Schema 19 without track fill, and 20 above the new maximum, still refuse.
    J bad = pos["slot_data"];
    bad["schema_version"] = 21; bad["ctr_options"]["schema_version"] = 21;
    ap_seedcfg_parse_json(bad);
    expect(ap_seedcfg_rejected() && !ap_content_plan_present(), "schema 21 refused at parse");
    bad = pos["slot_data"];
    bad["ctr_options"]["schema_version"] = 18;
    ap_seedcfg_parse_json(bad);
    expect(ap_seedcfg_rejected() && !ap_content_plan_present(), "mixed 20/18 envelope refused at parse");

    // Track fill on the 0.4.0 line: feature only, schema 20.
    std::ifstream fill_in("tools/fixtures/content-plan/track-fill.json");
    J fill = J::parse(fill_in);
    ap_seedcfg_parse_json(fill);
    expect(ap_content_plan_present() && !ap_content_plan_room_current() && ctr_cfg.schema_version == 19,
           "0.3.0 track-fill room still parses for shared fixtures but is not current");
    fill["schema_version"] = 20; fill["ctr_options"]["schema_version"] = 20;
    ap_seedcfg_parse_json(fill);
    expect(ap_content_plan_present() && ap_content_plan_room_current(), "schema-20 track-fill room is current");

    // Clean exit: leave nothing parsed.
    ap_seedcfg_parse_json(J::object());
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
