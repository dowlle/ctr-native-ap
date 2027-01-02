// A reconnect replays the same slot_data (#147). ap_seedcfg_parse_json() keeps
// the accepted settings then, and must leave what a fresh parse leaves.
// g++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -Iap -Iap/vendor/json/include tools/test-reconnect-slot.cpp ap/ap_seedcfg.cpp -o /tmp/test-reconnect-slot
#include "ap_seedcfg.h"
#include "ap_content_plan.h"
#include "ap_trap_items.h"
#include "ap_win_logic.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using J = nlohmann::json;

static std::string g_log;
extern "C" void AP_LogLine(const char *line) { g_log += line; }
static int checks, failures;
static void expect(bool good, const std::string &why)
{
	++checks;
	if (!good) { ++failures; std::printf("FAIL %s\n", why.c_str()); }
}

static bool parse(const J &j)
{
	g_log.clear();
	ap_seedcfg_parse_json(j);
	return !ap_seedcfg_rejected() && ap_content_plan_present();
}
static bool kept() { return g_log.find("slot_data is unchanged") != std::string::npos; }
static bool bind_room(const J &j, const char *seed)
{
	std::vector<int64_t> ids;
	for (const auto &c : j["content_plan"]["checks"]) ids.push_back(c["location"].get<int64_t>());
	return ap_content_plan_bind(seed, 0, 1, ids.data(), ids.size());
}

// Every table a parse writes, as bytes, and the bound plan through its API.
static std::string settings()
{
	std::string out;
	auto add = [&](const void *data, size_t size) { out.append(static_cast<const char *>(data), size); };
	add(&ctr_cfg, sizeof ctr_cfg);
	add(&ctr_crystal_checks, sizeof ctr_crystal_checks);
	add(&ctr_cup_sweeps, sizeof ctr_cup_sweeps);
	add(&ctr_wumpa_shop, sizeof ctr_wumpa_shop);
	add(&ctr_trap_identities, sizeof ctr_trap_identities);
	add(&ctr_boss_encounters, sizeof ctr_boss_encounters);
	add(&ctr_win_logic, sizeof ctr_win_logic);
	return out;
}
static std::string plan()
{
	std::string out = std::to_string(ap_content_plan_room_identity());
	auto add = [&](const void *data, size_t size) { if (data) out.append(static_cast<const char *>(data), size); };
	for (int id = 0; id < 111; ++id) add(ap_content_plan_pad(id), sizeof(ctr_content_pad));
	for (int i = 0; ap_content_plan_package(i); ++i) add(ap_content_plan_package(i), sizeof(ctr_content_package));
	add(ap_content_plan_bosses(), sizeof(ctr_content_bosses));
	add(ap_content_plan_item_boxes(), sizeof(ctr_content_item_boxes));
	add(ap_content_plan_wumpa(), sizeof(ctr_content_wumpa));
	return out;
}

static J load(const std::string &name)
{
	std::ifstream in("tools/fixtures/content-plan/" + name + ".json");
	J j;
	in >> j;
	return j;
}

int main()
{
	int legs[20];
	for (int i = 0; i < 20; ++i) legs[i] = i % 16;
	ctr_cfg_set_vanilla_cup_legs(legs);

	for (const char *name : {"final-two-races", "global-checks", "wumpa-shop", "boss-shuffle", "item-boxes", "tree-bundle",
	                         "track-fill", "day-weapon-fill", "sunset-before-ruling", "bosses-custom", "team-classes"})
	{
		const J room = load(name);
		const std::string at = std::string(name) + ": ";
		parse(J::object());
		expect(parse(room) && !kept(), at + "the first connection reads everything");
		const std::string fresh = settings();
		expect(bind_room(room, "seed-A"), at + "the room binds");
		const std::string bound = plan();
		const uint64_t epoch = ap_content_plan_epoch();
		const unsigned revision = ctr_cfg_parse_revision();

		// Play writes into the settings. The item replay counts up from zero again.
		ctr_cfg.relic_boxes.received += 2;
		ctr_cfg.box_placement_refused = 1;
		ctr_wumpa_shop.goal += 1;
		expect(parse(room) && kept(), at + "a reconnect keeps the accepted settings");
		expect(settings() == fresh, at + "they equal a fresh parse, without anything received");
		expect(!ap_content_plan_active() && !ap_content_plan_room_identity(), at + "the room is not bound before its locations match");
		expect(ctr_cfg_parse_revision() == revision + 1, at + "readers still see a new connection");
		expect(bind_room(room, "seed-A") && plan() == bound && ap_content_plan_epoch() == epoch, at + "the same room keeps its identity");
		expect(parse(room) && kept() && bind_room(room, "seed-B") && plan() != bound && ap_content_plan_epoch() == epoch + 1,
		       at + "another room with equal settings gets its own identity");
	}

	const J room = load("final-two-races");
	J other = room;
	other["ctr_options"]["death_link"] = room["ctr_options"]["death_link"] == 2 ? 3 : 2;
	expect(parse(room) && parse(other) && !kept() && ctr_cfg.death_link == other["ctr_options"]["death_link"], "a changed option is read");
	expect(parse(room) && !kept() && ctr_cfg.death_link == room["ctr_options"]["death_link"], "and changed back");

	J inexact = room;
	inexact["ctr_options"]["death_link"] = room["ctr_options"]["death_link"].get<double>();
	expect(parse(room) && inexact == room && !parse(inexact) && !kept(), "an equal number of another type is still refused");
	expect(!parse(inexact) && !kept() && !ctr_cfg_active(), "a refused room is refused on every reconnect");
	expect(parse(room) && !kept(), "and never hides behind the last accepted one");

	ap_seedcfg_reject_late("the track is missing");
	expect(parse(room) && !kept(), "a late refusal is read again");
	parse(J::object());
	expect(!ctr_cfg_active() && !ap_content_plan_present(), "leaving the room clears the settings");
	expect(parse(room) && !kept(), "a new session reads everything");
	legs[0] = 15;
	ctr_cfg_set_vanilla_cup_legs(legs);
	expect(parse(room) && !kept() && ctr_cfg.gem_cup_legs[0][0] == 15, "a new cup table is applied");

	// Not a limit: machines differ. The kept() checks above catch the regression.
	auto cost = [&](bool again) {
		if (!again) parse(J::object());
		const auto start = std::chrono::steady_clock::now();
		parse(room);
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	};
	const double first = cost(false), second = cost(true);
	std::printf("first parse %.1f ms, reconnect %.1f ms\n%d checks, %d failures\n", first, second, checks, failures);
	return failures != 0;
}
