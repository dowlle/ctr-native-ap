// Real room parser and pickup resolver, synthetic live kart and logic state.
// g++ -m32 -std=c++17 -DCTR_AP -Iap -Iap/vendor/json/include tools/test-logic-evidence.cpp ap/ap_logic_evidence.cpp ap/ap_seedcfg.cpp -o /tmp/test-logic-evidence
#include "ap_logic_reports.h"
#include "ap_content_plan.h"
#include "ap_seedcfg.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <map>
#include <vector>

using J = nlohmann::json;
static int logic;
extern "C" void AP_LogLine(const char *) {}
extern "C" int AP_LocationLogicState(long long) { return logic; }
extern "C" void AP_LogicRuntime(APLogicEvidence *out) { out->mode = 1; out->active = 1; }

static void bind_fixture(const J &room) {
    ap_seedcfg_parse_json(room);
    std::vector<int64_t> ids;
    for (const auto &row : room.at("content_plan").at("checks"))
        ids.push_back(row.at("location"));
    APLogicEvidence e;
    assert(!AP_LogicEvidence(ids.front(), &e));
    assert(ap_content_plan_bind("example", 0, 1, ids.data(), ids.size()));
}

int main() {
    const std::string base = "tools/fixtures/content-plan/";
    const std::map<std::string,int> families{{"box",1},{"weapon_crate",2},
        {"wumpa_crate",3},{"wumpa_fruit",4},{"letter",5}};
    int coverage = 0, rows = 0;
    APLogicEvidence e;
    for (auto file : {"box-count-50","sanity","track-checks","older-room","tribal-seated-itemsanity"}) {
        std::ifstream input(base + file + ".json");
        J room;
        input >> room;
        bind_fixture(room);
        for (const auto &row : room.at("content_plan").at("checks")) {
            const int id = row.at("location");
            auto family = families.find(row.at("kind").get<std::string>());
            if (family == families.end()) {
                assert(!AP_LogicEvidence(id, &e));
                continue;
            }
            logic = rows++ % 3;
            assert(AP_LogicEvidence(id, &e));
            assert(e.family == family->second && e.ordinal > 0);
            assert(e.logic == (logic == 2 ? -1 : logic) && e.active == 1);
            coverage |= 1 << e.family;
            if (id == 35201669) assert(e.ordinal == 50 && e.seat == -1);
            if (id == 35215420) assert(e.seat >= 1);
            if (id == 35012501) assert(e.ordinal == 2 && std::string(e.track) == "retail:3");
            if (id == 35201612) assert(e.ordinal == 2 && std::string(e.track) == "baby-t-park");
        }
    }
    assert(coverage == 62 && rows > 1000);
    std::ifstream samples(base + "north-pole-crate.jsonl");
    std::string line;
    bool removed = false, gated = false;
    while (std::getline(samples, line)) {
        auto sample = J::parse(line);
        bind_fixture(sample.at("slot_data"));
        if (sample.at("version") != 8) continue;
        if (!AP_LogicEvidence(37206865, &e)) { removed = true; continue; }
        assert(e.family == 3 && e.ordinal == 2 && e.rules == 8);
        assert(std::string(e.track) == "north-pole" && std::string(e.revision).size() == 64);
        gated |= e.required == 3;
    }
    assert(removed && gated);
    std::cout << rows << " pickup identities across five families plus North Pole ruling cases passed\n";
}
