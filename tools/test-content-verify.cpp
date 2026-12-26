// Content-plan completability sweep (#133 PR 8), on the production parser.
// g++ -m32 -std=c++17 -DCTR_AP -fsanitize=undefined -fno-sanitize-recover=all -Iap -Iap/vendor/json/include tools/test-content-verify.cpp ap/ap_seedcfg.cpp -o /tmp/test-content-verify
//
// Without arguments it runs the checked-in content-plan fixtures. With
// `--probe <rows.jsonl>` it replays rows written by
// tools/content-verify-probe.py inside generation: each row is one generated
// room with the apworld's own verdicts (its reachable locations and goal) for
// the full placement and for random inventories, and the sweep must agree
// exactly.
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_verify_logic.h"
#include "ap_pad_logic_look.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <vector>
#include <algorithm>
using J = nlohmann::json;
extern "C" void AP_LogLine(const char *) {}
static int checks, failures;
static void expect(bool good, const std::string &why) {
    ++checks;
    if (!good) { ++failures; std::cout << "FAIL: " << why << '\n'; }
}

struct Room {
    std::set<int64_t> won; // encounters personally won, by completion location
    std::map<int64_t, int> foreign;
    std::map<int64_t, int64_t> own; // location -> own item
    std::set<int64_t> present, checked;
};
static int foreign_of(void *ctx, int64_t item) {
    const Room &r = *static_cast<Room *>(ctx);
    const auto it = r.foreign.find(item);
    return it == r.foreign.end() ? 0 : it->second;
}
static int scout_of(void *ctx, int64_t location, int64_t *own) {
    const Room &r = *static_cast<Room *>(ctx);
    *own = 0;
    if (!r.present.count(location)) return 0;
    const auto it = r.own.find(location);
    if (it != r.own.end()) *own = it->second;
    return 1;
}
static int checked_of(void *ctx, int64_t location) { return static_cast<Room *>(ctx)->checked.count(location) != 0; }
static int won_of(void *ctx, int64_t location) { return static_cast<Room *>(ctx)->won.count(location) != 0; }
static std::set<int64_t> *missed;
static void unreached_of(void *, int64_t location) { if (missed) missed->insert(location); }
static ap_content_verify_result run(Room &room, std::set<int64_t> *miss = nullptr) {
    ap_content_verify_io io{&room, foreign_of, scout_of, checked_of, won_of, unreached_of};
    ap_content_verify_result out;
    missed = miss;
    expect(ap_content_plan_verify(&io, &out) == 1, "the sweep gives a verdict on an admitted plan");
    missed = nullptr;
    return out;
}
static std::set<int64_t> reachable_set(Room &room, ap_content_verify_result &r) {
    std::set<int64_t> miss, out;
    r = run(room, &miss);
    for (auto code : room.present) if (!miss.count(code)) out.insert(code);
    return out;
}
static bool admit(const J &slot, const std::vector<int64_t> &locations) {
    ap_seedcfg_parse_json(slot);
    if (ap_seedcfg_rejected() || !ap_content_plan_present()) return false;
    // The same current generated room must drive both runtime capability
    // mirrors and the verifier's exported reachability. Keep this contract
    // here for every checked-in fixture and every generated --probe row.
    const J &options = slot.at("ctr_options");
    expect(ctr_cfg.boost_mode == options.at("progressive_boost").get<int>(),
           "admitted room mirrors boost_mode before reachability");
    expect(ctr_cfg.starting_character == options.value("starting_character", 0),
           "admitted room mirrors starting_character before reachability");
    expect((ctr_cfg.character_unlocks != 0) == options.value("character_unlocks", false),
           "admitted room mirrors character_unlocks before reachability");
    return ap_content_plan_bind("verify-seed", 0, 1, locations.data(), locations.size()) == 1;
}
static std::vector<int64_t> plan_locations(const J &slot) {
    std::vector<int64_t> ids;
    for (const auto &c : slot["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
    return ids;
}
static std::string diff(const std::set<int64_t> &want, const std::set<int64_t> &got) {
    std::string s;
    int n = 0;
    for (auto c : want) if (!got.count(c) && n++ < 8) s += " -" + std::to_string(c);
    for (auto c : got) if (!want.count(c) && n++ < 16) s += " +" + std::to_string(c);
    return s;
}

// Checked-in fixtures: with every item the plan pools held (and every racer,
// weapon and capability item), every check and the goal are reachable; with
// nothing held the goal is not; removing the Gems blocks a Gem goal.
static bool gem_goal(const J &slot) {
    const J &goal = slot["content_plan"]["goal"];
    return goal["op"] == "distinct" ||
           (goal["op"] == "all" && std::any_of(goal["terms"].begin(), goal["terms"].end(),
                                               [](const J &t) { return t["op"] == "distinct"; }));
}
static void fixtures() {
    static const char *names[] = {"baseline", "starts-extras", "manual-rules", "open-packages", "track-modes", "track-checks",
                                  "track-checks-global", "cortex-perfect", "item-packs", "racers", "capability",
                                  "global-checks", "item-boxes", "cups", "cup-hits", "bosses", "bosses-custom",
                                  "bosses-final", "bosses-cups",
                                  // J11: ctr_first, the Wumpa Shop and goal, boss opponent and kit shuffle
                                  "ctr-first", "wumpa-shop", "wumpa-goal-only", "boss-shuffle", "all-030", "boss-cups-gauntlet",
                                  // Row 10f: the only Wumpa Income is a custom track with measured Wumpa
                                  "wumpa-custom-income",
                                  // A3-7: 27 cups, no Trophy Race: Itemsanity and Wumpa Income from the cup legs
                                  "twenty-seven-cups", "one-race-pad", "sanity"};
    for (const char *name : names) {
        std::ifstream in(std::string("tools/fixtures/content-plan/") + name + ".json");
        if (!in) { expect(false, std::string("fixture missing: ") + name); continue; }
        const J slot = J::parse(in);
        const auto ids = plan_locations(slot);
        expect(admit(slot, ids), std::string(name) + ": admitted");
        if (!ap_content_plan_active()) continue;
        Room all;
        for (auto id : ids) all.present.insert(id);
        for (int64_t code = 35010000; code < 35010215; ++code) all.foreign[code] = 99;
        for (const auto &row : slot["content_plan"]["items"]["rows"]) all.foreign[row["item"].get<int64_t>()] = 99;
        auto r = run(all);
        expect(r.goal && r.total == (int)ids.size() && r.reachable == r.total,
               std::string(name) + ": everything held reaches every check and the goal (" + std::to_string(r.reachable) + "/" +
                   std::to_string(r.total) + ")");
        Room none;
        none.present = all.present;
        r = run(none);
        // A Wumpa-only goal (J11) is met from the start when a free pad races a
        // retail track: Wumpa Income needs no item.
        expect((slot["content_plan"]["goal"]["op"] == "wumpa_banked" || !r.goal) && r.reachable < r.total,
               std::string(name) + ": nothing held does not reach the goal");
        // Checked locations count as reached and bank their own item.
        Room done = none;
        for (auto id : ids) { done.checked.insert(id); }
        r = run(done);
        expect(r.reachable == r.total, std::string(name) + ": checked locations count as reached");
        // A checked encounter is not a win (Collect and Release check it):
        // only the boss-won flags satisfy a `checked` goal term.
        if (slot["content_plan"]["encounters"].size()) {
            expect(!r.goal, std::string(name) + ": checked boss locations without a win do not reach the goal");
            for (const auto &e : slot["content_plan"]["encounters"]) done.won.insert(e["completion_location"].get<int64_t>());
            Room won = done;
            r = run(won);
            expect(r.goal || gem_goal(slot), std::string(name) + ": won encounters satisfy the goal's encounter terms");
        }
        if (gem_goal(slot)) {
            Room no_gems = all;
            for (int64_t code = 35010009; code <= 35010013; ++code) no_gems.foreign.erase(code);
            r = run(no_gems);
            expect(!r.goal, std::string(name) + ": without Gems the Gem goal is blocked");
        }
    }
}

// A chain on the bosses fixture, by own placement: the Keys sit on checks,
// the sweep must bank them to open keyed pads, and a Key placed behind its
// own gate leaves the room short.
static void chain() {
    std::ifstream in("tools/fixtures/content-plan/baseline.json");
    const J slot = J::parse(in);
    const auto ids = plan_locations(slot);
    expect(admit(slot, ids), "baseline: admitted for the chain case");
    const J &plan = slot["content_plan"];
    std::map<std::string, std::string> entrance;
    for (const auto &pad : plan["pads"]) if (!pad["entry_id"].is_null()) entrance[pad["entry_id"]] = pad["entrance_req"];
    std::map<int, std::vector<int64_t>> by_keys; // Keys a check's pad needs -> its checks
    for (const auto &c : plan["checks"]) {
        if (c["routes"].size() != 1) continue;
        const std::string req = entrance[c["routes"][0]["entry_id"].get<std::string>()];
        by_keys[req == "free" ? 0 : std::stoi(req.substr(5))].push_back(c["location"].get<int64_t>());
    }
    expect(by_keys[0].size() >= 1 && by_keys[1].size() >= 1 && by_keys[2].size() >= 2 && by_keys[3].size() >= 1,
           "baseline has free checks and checks behind one, two and three Keys");
    Room room;
    for (auto id : ids) room.present.insert(id);
    for (int64_t code = 35010000; code < 35010014; ++code) room.foreign[code] = 99;
    // Key n sits on a check that n Keys open, so each one opens the next.
    room.own[by_keys[0][0]] = room.own[by_keys[1][0]] = room.own[by_keys[2][0]] = room.own[by_keys[3][0]] = 35010014;
    auto r = run(room);
    expect(r.reachable == r.total && r.keys == 4, "a Key chain is banked check by check and opens every keyed pad");
    // The first Key behind a one-Key pad: nothing keyed opens.
    Room locked = room;
    locked.own.erase(by_keys[0][0]);
    locked.own[by_keys[1][1 % by_keys[1].size()]] = 35010014;
    r = run(locked);
    expect(r.keys == 0 && r.reachable == (int)by_keys[0].size(), "a Key behind its own gate leaves every keyed pad shut");
}

// A checked boss race is not a reachable one (bosses.json, Hit Character on):
// with no Keys, a keyed garage's boss stays out of reach even when its race is
// checked, so the boss's Hit check, whose boss route and unlock trigger both
// read that race's rule, is not reached either.
static void checked_is_not_reached() {
    std::ifstream in("tools/fixtures/content-plan/bosses.json");
    const J slot = J::parse(in);
    const auto ids = plan_locations(slot);
    expect(admit(slot, ids), "bosses: admitted for the checked boss case");
    const J &plan = slot["content_plan"];
    std::map<std::string, std::string> entrance;
    for (const auto &pad : plan["pads"]) entrance[pad["id"]] = pad["entrance_req"];
    int64_t boss = 0, hit = 0;
    for (const auto &c : plan["checks"]) {
        if (c["kind"] != "hit") continue;
        for (const auto &r : c["routes"])
            if ((r["mode"] == "boss_race" || r["mode"] == "boss_cup") && entrance[r["own_pad_id"]] != "free") {
                for (const auto &e : plan["encounters"])
                    if (e["id"] == r["encounter_id"]) boss = e["completion_location"].get<int64_t>();
                hit = c["location"].get<int64_t>();
            }
        if (hit) break;
    }
    expect(boss && hit, "bosses has a Hit check routed through a keyed garage");
    Room room;
    for (auto id : ids) room.present.insert(id);
    for (int64_t code = 35010000; code < 35010215; ++code) room.foreign[code] = 99;
    room.foreign.erase(35010014);
    room.checked.insert(boss);
    std::set<int64_t> miss;
    run(room, &miss);
    expect(miss.count(hit) == 1, "a checked boss race does not open its boss's Hit check");
    room.foreign[35010014] = 4;
    miss.clear();
    run(room, &miss);
    expect(miss.count(hit) == 0, "with the Keys the boss race and its Hit check are reached");
}

static void probe(const char *path) {
    std::ifstream in(path);
    std::string line;
    int rows = 0, samples = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const J row = J::parse(line);
        ++rows;
        const std::string tag = row.value("tag", "row " + std::to_string(rows));
        std::vector<int64_t> ids;
        for (const auto &l : row["locations"]) ids.push_back(l.get<int64_t>());
        if (!admit(row["slot_data"], ids)) { expect(false, tag + ": room refused"); continue; }
        Room base;
        for (auto id : ids) base.present.insert(id);
        for (const auto &c : row["precollected"]) base.foreign[c.get<int64_t>()]++;
        // The full placement: own items banked as the sweep reaches them, and
        // every item another slot holds for this one. A sample's inventory
        // already lists those items wherever they sit, so it does not add them.
        {
            Room room = base;
            for (const auto &c : row["foreign"]) room.foreign[c.get<int64_t>()]++;
            for (auto it = row["own"].begin(); it != row["own"].end(); ++it) room.own[std::stoll(it.key())] = it.value().get<int64_t>();
            ap_content_verify_result r;
            std::set<int64_t> want;
            for (const auto &c : row["full"]["reachable"]) want.insert(c.get<int64_t>());
            const auto got = reachable_set(room, r);
            expect(got == want && r.goal == row["full"]["goal"].get<bool>(),
                   tag + " full placement: goal " + std::to_string(r.goal) + diff(want, got));
        }
        for (const auto &s : row["samples"]) {
            ++samples;
            Room room = base;
            for (const auto &c : s["items"]) room.foreign[c.get<int64_t>()]++;
            ap_content_verify_result r;
            std::set<int64_t> want;
            for (const auto &c : s["reachable"]) want.insert(c.get<int64_t>());
            const auto got = reachable_set(room, r);
            expect(got == want && r.goal == s["goal"].get<bool>(),
                   tag + " sample " + std::to_string(samples) + ": goal " + std::to_string(r.goal) + " want " +
                       std::to_string(s["goal"].get<bool>()) + diff(want, got));
        }
    }
    std::cout << "probe rows " << rows << ", inventory samples " << samples << '\n';
}

// One generator row 3: with `pad_requirements_v1` a later race counts only once
// the pad's first race is reached. The capability fixture has first races that
// need a boost rank and later checks that do not.
// One race pad among cups (A3-7): every Itemsanity route is on that pad, and
// the check still needs its weapon, as in the apworld. Before, the sweep took
// it for a pad check and reached it without the weapon.
static void one_race_pad() {
    std::ifstream in("tools/fixtures/content-plan/one-race-pad.json");
    const J slot = J::parse(in);
    const auto ids = plan_locations(slot);
    expect(admit(slot, ids), "one race pad: admitted");
    const int64_t beaker_use = 35016008, beaker = 35010099;
    Room all;
    for (auto id : ids) all.present.insert(id);
    for (int64_t code = 35010000; code < 35010210; ++code) all.foreign[code] = 99;
    for (const auto &row : slot["content_plan"]["items"]["rows"]) all.foreign[row["item"].get<int64_t>()] = 99;
    Room without = all;
    without.foreign.erase(beaker);
    ap_content_verify_result r;
    expect(reachable_set(all, r).count(beaker_use) != 0, "one race pad: the Beaker use check with Beaker");
    expect(reachable_set(without, r).count(beaker_use) == 0, "one race pad: no Beaker use check without Beaker");
}

static void first_race_won() {
    std::ifstream in("tools/fixtures/content-plan/capability.json");
    J slot = J::parse(in);
    const auto ids = plan_locations(slot);
    const auto sweep = [&](const J &room_slot) {
        std::set<int64_t> miss;
        expect(admit(room_slot, ids), "capability: admitted for the first race case");
        Room room;
        for (auto id : ids) room.present.insert(id);
        for (int64_t code = 35010000; code <= 35010014; ++code) room.foreign[code] = 99;
        run(room, &miss);
        return miss;
    };
    const std::set<int64_t> before = sweep(slot);
    J &plan = slot["content_plan"];
    plan["pad_requirements"] = {{"mode", "randomized"}};
    plan["required_features"].push_back("pad_requirements_v1");
    const std::set<int64_t> after = sweep(slot);
    expect(after.size() > before.size(), "the rule closes later checks whose first race needs a boost");
    std::map<int64_t, std::string> later;
    for (const auto &pad : plan["pads"])
        for (size_t i = 1; i < pad["mode_gates"].size(); ++i)
            for (const auto &c : plan["checks"])
                if (c["routes"][0]["own_pad_id"] == pad["id"] && c["routes"][0]["mode"] == pad["mode_gates"][i]["mode"])
                    later[c["location"].get<int64_t>()] = c["kind"].get<std::string>();
    for (auto code : after)
        if (!before.count(code)) expect(later.count(code) != 0, "only a later race closes: " + std::to_string(code));
}

// A 200-fruit beach shelf is early physically, but its logical budget moves
// with the configured scale. Preserve the published income-only room too.
static void shop_key_budgets() {
    std::ifstream in("tools/fixtures/content-plan/wumpa-shop.json");
    const J original = J::parse(in);
    for (const auto &setting : std::vector<std::pair<int, int>>{{0, 0}, {25, 3}, {50, 2}, {100, 1}, {400, 0}}) {
        J slot = original;
        J &p = slot["content_plan"];
        p["wumpa_shop"]["prices"] = 400;
        const std::map<std::string, int> prices = {{"hub:26", 40}, {"hub:25", 80}, {"hub:27", 80}, {"hub:28", 120}, {"hub:29", 160}};
        for (auto &c : p["checks"]) if (c["kind"] == "wumpa_shop") {
            c["price"] = prices.at(c["owner"].get<std::string>());
            c["unlock_banked"] = c["unlock_banked"].get<int>() ? 200 : 0;
        }
        if (setting.first) {
            p["wumpa_shop"]["logic_scale"] = setting.first;
            auto &features = p["required_features"];
            auto pos = std::find(features.begin(), features.end(), J("wumpa_shop_v1"));
            features.insert(pos + 1, "wumpa_shop_key_tiers_v1");
        }
        const auto ids = plan_locations(slot);
        expect(admit(slot, ids), "shop budget fixture admitted");
        for (int keys = 0; keys <= 4; ++keys) {
            Room room;
            for (auto id : ids) room.present.insert(id);
            for (int64_t code = 35010000; code < 35010215; ++code)
                if (code != 35010014) room.foreign[code] = 99;
            for (const auto &row : p["items"]["rows"])
                if (row["item"] != 35010014) room.foreign[row["item"].get<int64_t>()] = 99;
            room.foreign[35010014] = keys;
            ap_content_verify_result r;
            const auto reached = reachable_set(room, r);
            expect((reached.count(35028602) != 0) == (keys >= setting.second),
                   "200-fruit beach shelf follows received Keys at scale " + std::to_string(setting.first));
            expect((reached.count(35028762) != 0) == (keys >= std::max(3, setting.second)),
                   "shop budget keeps Citadel's hub floor");
        }
    }
}

// Reparse the same plan with consecutive versions of the Hit rule. This
// also protects the verifier cache against using the previous room's gate.
static void hit_weapon_versions() {
    std::ifstream in("tools/fixtures/content-plan/day-itemsanity.json");
    const J original = J::parse(in);
    const auto ids = plan_locations(original);
    const long crash = 35025000;
    const J methods = J::array({"items", "sum", 1, J::array({
        35010105, 35010096, 35010097, 35010098, 35010099, 35010100, 35010101, 35010103, 35010104})});
    for (int version : {0, 1, 2, 0, 3}) {
        J slot = original;
        auto &rule = slot["win_logic"]["checks"][std::to_string(crash)]["rule"];
        if (version == 1) rule = methods;
        if (version == 2) rule = J::array({"all", methods, true});
        if (version == 3) slot.erase("win_logic");
        expect(admit(slot, ids), "Hit weapon rule admitted");
        const bool current = version == 1 || version == 2;
        Room room;
        room.present.insert(ids.begin(), ids.end());
        AP_WinLogicEnv env{};
        env.user = &room;
        env.item_count = [](void *user, long id) { return foreign_of(user, id); };
        for (int weapon = -1; weapon < 11; ++weapon) {
            room.foreign.clear();
            if (weapon >= 0) room.foreign[35010095 + weapon] = 1;
            const bool wanted = current ? weapon > 0 && weapon != 7
                                        : weapon == 1 || weapon == 2 || weapon == 9 || weapon == 10;
            const std::string label = "Hit rule " + std::to_string(version) + " weapon " + std::to_string(weapon);
            ap_content_verify_result r;
            expect(reachable_set(room, r).count(crash) == wanted, label + " verifier");
            const int state = version == 3 ? AP_PAD_LOGIC_UNKNOWN : wanted ? AP_PAD_LOGIC_IN : AP_PAD_LOGIC_OUT;
            expect(AP_PadLogicStateOf(&ctr_win_logic, &env, crash) == state, label + " tracker");
        }
    }
}

static void sanity_versions() {
    std::ifstream in("tools/fixtures/content-plan/sanity.json");
    const J legacy = J::parse(in);
    const auto ids = plan_locations(legacy);
    expect(!legacy["content_plan"]["sanity"].contains("rules_version") && admit(legacy, ids),
           "older sanity room retains the Easy bridge selections");
    // This fixture uses Medium Shortcut Knowledge, so the version-1 Sewer
    // rule leaves its selected bridge crates eligible.
    std::ifstream versioned_in("tools/fixtures/content-plan/tribal-no-fruit-counts.json");
    const J versioned = J::parse(versioned_in);
    const auto versioned_ids = plan_locations(versioned);
    for (int version : {6, 7, 8, 9}) {
        J supported = versioned;
        supported["content_plan"]["sanity"]["rules_version"] = version;
        expect(admit(supported, versioned_ids), "supported sanity rules version admitted");
    }
    for (const J &version : {J(0), J(10), J(true), J("1")}) {
        J bad = versioned;
        bad["content_plan"]["sanity"]["rules_version"] = version;
        expect(!admit(bad, versioned_ids), "unsupported or noninteger sanity rules version refused");
    }
}

static void markerless_finish_rules() {
    constexpr int64_t sunset_lap = 35214016;
    constexpr int64_t shared_boost = 35010000 + AP_VF_BOOST_SHARED;
    for (const char *name : {"sunset-before-ruling", "sunset-after-ruling"}) {
        std::ifstream sunset_in(std::string("tools/fixtures/content-plan/") + name + ".json");
        const J sunset = J::parse(sunset_in);
        const auto sunset_ids = plan_locations(sunset);
        const bool admitted = !sunset.at("content_plan").contains("track_ruling_sources") && admit(sunset, sunset_ids);
        expect(admitted,
               std::string(name) + ": original markerless room admits");
        if (admitted) {
            Room room;
            room.present.insert(sunset_ids.begin(), sunset_ids.end());
            for (const auto &row : sunset.at("content_plan").at("items").at("rows"))
                room.foreign[row.at("item").get<int64_t>()] = 99;
            room.foreign.erase(shared_boost);
            const bool free_finish = std::string(name) == "sunset-after-ruling";
            ap_content_verify_result result;
            expect((reachable_set(room, result).count(sunset_lap) != 0) == free_finish,
                   std::string(name) + ": verifier uses the room's finish rank");
            room.foreign[shared_boost] = 2;
            expect(reachable_set(room, result).count(sunset_lap) != 0,
                   std::string(name) + ": Sunset lap is reachable with USF");
        }
        J bad = sunset;
        auto &rule = bad.at("win_logic").at("checks").at(std::to_string(sunset_lap)).at("rule");
        rule = J::array({"all", rule, J::array({"cap", 3, -1})});
        expect(!admit(bad, sunset_ids) && std::string(ctr_cfg.seed_reject_reason).find("finish") != std::string::npos,
               std::string(name) + ": an unrecognized finish rank is refused");
    }

    // A genuine pre-carry room with Royal Raceway first in a cup and a
    // standalone Royal pad. Its descriptor has ordinary turbo pads.
    std::ifstream in("tools/fixtures/content-plan/markerless-finish.json");
    const J legacy = J::parse(in);
    const auto ids = plan_locations(legacy);
    expect(!legacy.at("content_plan").contains("track_ruling_sources") && admit(legacy, ids),
           "legacy Royal lap and cup finish agree with the exported rules");
    for (const auto &check : {std::make_pair("35211816", "Royal lap"),
                              std::make_pair("35016815", "cup leg after Royal")}) {
        J bad = legacy;
        auto &rule = bad.at("win_logic").at("checks").at(check.first).at("rule");
        rule = J::array({"all", rule, J::array({"cap", 2, -1})});
        expect(!admit(bad, ids) && std::string(ctr_cfg.seed_reject_reason).find("finish") != std::string::npos,
               std::string("markerless room refuses a different exported rank for ") + check.second);
    }
    for (int rank : {2, 3}) {
        J hidden = legacy;
        auto &cup_route = hidden.at("win_logic").at("checks").at("35211816").at("rule").at(1);
        cup_route = J::array({"all", cup_route, J::array({"cap", rank, -1})});
        expect(!admit(hidden, ids) && std::string(ctr_cfg.seed_reject_reason).find("finish") != std::string::npos,
               "the four-Key pad does not hide a different rank on the two-Key cup route");
    }
}

int main(int argc, char **argv) {
    if (argc > 2 && std::string(argv[1]) == "--probe") probe(argv[2]);
    else { fixtures(); chain(); checked_is_not_reached(); first_race_won(); shop_key_budgets(); one_race_pad();
           probe("tools/fixtures/content-plan/sanity-verify.jsonl");
           probe("tools/fixtures/content-plan/hot-air-skyway-crates.jsonl");
           probe("tools/fixtures/content-plan/oxide-pickups.jsonl");
           probe("tools/fixtures/content-plan/mask-verifier.jsonl");
           probe("tools/fixtures/content-plan/final-only-venue.jsonl"); hit_weapon_versions(); sanity_versions(); markerless_finish_rules(); }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
