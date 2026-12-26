// Included by ap_seedcfg.cpp so every production-parser harness exercises the
// same admission path. Implements standalone track entries with their Trophy,
// CTR Challenge and Relic Race modes (#133 PR 3), their podium rungs, Reach 10
// Wumpa and Lettersanity checks (#133 PR 3b), Cortex Vortex as a track and the
// Relic Race Perfect checks (#133 PR 3c), pool-only and character packs (#133
// PR 4a, 4b), capability packs with per-check boost ranks (#133 PR 4c),
// Itemsanity and Hit Character as global checks (#133 PR 4d), Item Box
// Locations on retail and named-block custom tracks (#133 PR 4e), and Crystal
// Challenge entries; a
// broader schema shape is not a promise of runtime support.
// Custom packages are admitted openly (#133 PR 2): any complete descriptor.
#include "ap_content_plan.h"
#include "ap_content_registry.hpp"
#include "ap_named_blocks.h"
#include "ap_content_object_rulings.hpp"
#include "ap_box_spot_logic.h"
#include "ap_placed_letters.h"
#include "ap_box_seat_logic.h"
#include "ap_arena_content.h"
#include "ap_wumpa_shop.h"
#include "../include/platform/native_tizi_madness.h"
#include "../include/platform/native_cortex_asset_pins.h"
#include "../include/platform/native_sha256.h"
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <algorithm>

namespace content_plan {
using J = nlohmann::json;
static constexpr const char *kTrackFill = "track_fill_v1";
// apworld slot_data.SLOT_DATA_SCHEMA of the 0.4.0 line.
static constexpr int kRoomSchema = 20;
struct FillIndexEntry {
    const char *sha, *path, *fill_sha;
    unsigned int laps;
    const char *vrm;
    bool relic, arcade;
};
static const FillIndexEntry *bundled_fill(const char *lev_sha, const char *vrm_sha, unsigned int laps) {
    static constexpr FillIndexEntry index[] = {
#include "ap_track_fill_index.inc"
    };
    if (!lev_sha || !vrm_sha) return nullptr;
    for (const auto &row : index)
        if (laps == row.laps && std::strcmp(lev_sha, row.sha) == 0 &&
            std::strcmp(vrm_sha, row.vrm) == 0) return &row;
    return nullptr;
}
struct State {
    ctr_relic_config relic_boxes{};
    bool parsed = false, bound = false;
    uint64_t room_identity = 0;
    std::array<ctr_content_pad, 27> pads{};
    // Physical IDs are sparse. Store row+1, not pointers into the parser's
    // temporary candidate, so moving or clearing a plan keeps this coherent.
    std::array<unsigned char, 111> pad_by_physical{};
    std::array<ctr_content_package, AP_CONTENT_MAX_PACKAGES> packages{};
    std::array<std::vector<ctr_content_fill_crate>, AP_CONTENT_MAX_PACKAGES> fill_crates{};
    std::array<std::vector<ctr_content_fill_weapon>, AP_CONTENT_MAX_PACKAGES> fill_weapons{};
    // WF1b: the lowest rank among the filled weapon crates no AP box takes
    // over, per track id of a LEV measured without crates (apworld
    // content_global_checks.crate_rank). A track missing here needs rank 0.
    std::map<std::string, int> fill_crate_rank;
    // The same without any seat: a boss race on a custom garage venue stands
    // no AP box (ap_boxes.c), so every filled crate is free there.
    std::map<std::string, int> fill_crate_rank_unseated;
    // Each package's descriptor as the room sent it (#89: solo keeps it once
    // the files are verified, for its custom-track step).
    std::array<std::string, AP_CONTENT_MAX_PACKAGES> package_json{};
    std::array<ctr_content_item, 15> items{};
    ctr_content_checks families{};
    int package_count = 0, goal_count = 0, goal_mask = 0;
    bool cortex = false; // a Cortex Vortex track entry (#133 PR 3c)
    // Character unlocks (#133 PR 4b): the plan's `racers` record.
    bool racers = false, remove_oxide = false;
    int starting_character = -1, requested_locks = 0;
    std::vector<ctr_custom_racer> custom_racers;
    std::vector<ctr_content_skin> skins;
    int playable_customs{}; // the first of custom_racers
    // Capability packs (#133 PR 4c): the `capability` record, each check's
    // boost rank, and every ledger row's starting copies.
    ctr_content_capability capability{};
    std::map<int64_t, int> boosts, starts;
    std::set<int64_t> checks;
    std::map<int, std::vector<int64_t>> tracker_locations;
    std::map<int64_t, std::string> tracker_titles;
    std::map<int64_t, std::vector<ctr_tracker_route>> tracker_routes;
    std::vector<int64_t> tracker_wumpa;
    std::map<std::string, ctr_content_sanity> sanity;
    std::map<int, std::array<std::set<int64_t>, 3>> sanity_pads;
    std::array<std::string, 6> sanity_boss_tracks;
    // Global check families (#133 PR 4d): the `global_checks` record.
    bool itemsanity = false, hit = false;
    // Item Box Locations (#133 PR 4e): the `item_boxes` record, and the box
    // checks that carry the hard-tier stat term (`stats`).
    ctr_content_item_boxes item_boxes{};
    std::set<int64_t> stat_checks;
    std::map<int64_t, int> relic_stat_profiles;
    // Hand-placed box spots (A3-14): `item_boxes.spot_sets` by track id, and
    // each spot box's number and position by location code (`spot`).
    // `capped` (WF1): fallback seats on filled weapon crates pick at most 15.
    struct SpotSet {
        int pool = 0;
        std::vector<int> picked;
        std::string lev_sha256, file_sha256;
        bool used = false, capped = false;
    };
    std::map<std::string, SpotSet> spot_sets;
    std::map<std::string, std::vector<int>> seat_spot_sets;
    struct CrateExclusions {
        std::string lev;
        std::vector<int> ordinals;
        std::vector<std::array<short, 3>> positions;
        bool carried = false, used = false;
    };
    std::map<std::string, CrateExclusions> crate_exclusions;
    std::map<std::string, J> track_ruling_sources;
    int track_ruling_version = 0;
    bool track_pickup_limits = false;
    bool pre_sunset_finish_ruling = false;
    struct BoxSpot {
        int number = 0;
        bool seen = false, toasty_ledge = false, boost_with_mask = false;
        int ledge_rank = 0; // the Blue Fire rank a ledge box asks for, or 0
        const J *reviewed = nullptr;
        short x = 0, y = 0, z = 0, rot_y = 0;
    };
    std::map<int64_t, BoxSpot> box_spots;
    // Boss garages (#133 PR 6): the `bosses` record and the venues its
    // encounters race (engine LevelIDs; the Final Challenge on Cortex Vortex
    // or Oxide Station). goal_count is 0 when the goal has no Gem arm.
    ctr_content_bosses bosses{};
    AP_HubGates gates{};
    ctr_content_hidden hidden{};
    ctr_content_reveal reveal{};
    int reveal_pickups = AP_REVEAL_NEVER;
    bool allow_chaos = false;
    // Boss cups (#133 PR 6b): each cup garage's legs as a cup pad, found by
    // ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + g); never in `pads`.
    ctr_content_pad garage_cups[4]{};
    // J11: adventure_structure ctr_first, the Wumpa Shop and goal record with
    // each shop slot's final price, and the composed boss kits (garage g's
    // five segments, N. Oxide's thirteen) for ctr_boss_encounters.
    bool ctr_first = false;
    ctr_content_pad_client pad_client{};
    ctr_content_wumpa wumpa{};
    int shop_price[5][25]{};
    AP_BossKitSegment kits[4][AP_BOSS_VENUE_SEGMENTS]{};
    AP_BossKitSegment final_kit[AP_BOSS_FINAL_SEGMENTS]{};
    // `bosses.final`: its own kits, and the racers who race nowhere else.
    AP_BossKitSegment finale_kits[2][AP_BOSS_FINAL_SEGMENTS]{};
    bool finale_kit_on[2]{};
    std::set<int> surprise;
    // `racer_team`: the only playable racers (empty for all), and the originals
    // past the first eight who race from the start.
    std::set<int> team, openers;
    std::map<int, int> team_class; // 0 to 3, only for teammates with a class of their own choice
    std::map<int, std::array<int, 3>> start_rank;
    bool combined = false; // `racers.combined`
    std::string canonical;
};
static State state;
static std::string previous_identity;
static uint64_t epoch = 0;
static void need(bool ok, const std::string &why) {
    if (!ok) throw std::runtime_error(why);
}
static void forget() {
    state = State{};
    if (!previous_identity.empty()) { ++epoch; previous_identity.clear(); }
}
static void fields(const J &j, std::initializer_list<const char *> names) {
    need(j.is_object() && j.size() == names.size(), "unsupported or incomplete record fields");
    for (const char *name : names) need(j.contains(name), std::string("missing field: ") + name);
}
static int number(const J &j, int low = 0, int high = INT32_MAX) {
    need(j.is_number_integer(), "expected exact integer");
    if (j.is_number_unsigned()) need(j.get<uint64_t>() <= (uint64_t)high, "integer outside supported bounds");
    const int64_t n = j.get<int64_t>();
    need(n >= low && n <= high, "integer outside supported bounds");
    return (int)n;
}
static std::string text(const J &j, bool key = true) {
    need(j.is_string(), "expected string");
    const std::string s = j.get<std::string>();
    need(!s.empty() && s.size() <= (key ? 64u : 128u), "string outside supported byte bounds");
    for (unsigned char c : s) {
        if (key) need((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || (c && std::strchr("_.:/+-", c)), "invalid identity string");
        else need(c >= 32 && c != 127, "control character in display label");
    }
    return s;
}
template<size_t N> static void copy(char (&dest)[N], const J &source) {
    const auto s = source.get<std::string>();
    need(s.size() < N, "runtime text buffer exceeded");
    std::memcpy(dest, s.c_str(), s.size() + 1);
}
static void budget(const J &j, unsigned depth, size_t &nodes, size_t &bytes, size_t longest = 128) {
    need(depth <= 32 && ++nodes <= 500000, "nesting/node budget exceeded");
    need(!j.is_number_float() && !j.is_discarded() && !j.is_binary(), "non-exact JSON value");
    bytes += 2;
    if (j.is_string()) {
        const auto &s = j.get_ref<const std::string &>();
        need(s.size() <= longest, "UTF-8 string budget exceeded");
        bytes += s.size();
    } else if (j.is_object() || j.is_array()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (j.is_object()) { need(it.key().size() <= 64, "field name too long"); bytes += it.key().size(); }
            // A racer's library id is as long as the library allows.
            budget(it.value(), depth + 1, nodes, bytes, j.is_object() && depth == 0 && (it.key() == "custom_racers" || it.key() == "skins") ? 255 : longest);
        }
    }
    need(bytes <= 16 * 1024 * 1024, "content-plan byte budget exceeded");
}
// Open package admission (#133 PR 2). The apworld applies the same rules in
// worlds/ctr/custom_packages.py; tools/test-content-plan-parity.py compares
// the two on forged descriptors. A descriptor is untrusted input: every field
// is closed and bounded, and nothing here grants a capability. The bytes are
// located, hashed and measured later, on load (ap_hooks_custom_content.c).
static bool track_key(const std::string &s) {
    if (s.empty() || s.size() > 64 || s.front() == '-' || s.back() == '-') return false;
    char previous = 0;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
        if (c == '-' && previous == '-') return false;
        previous = c;
    }
    return true;
}
static bool revision_text(const std::string &s) {
    if (s.empty() || s.size() > 64) return false;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!alnum && (i == 0 || !std::strchr("._+-", c))) return false;
    }
    return true;
}
static bool lower_hex(const std::string &s, size_t n) {
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
static bool lower_uuid(const std::string &s) {
    if (s.size() != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        const char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return false; }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}
// One LEV then VRM pin pair: same roles, formats, versions and size limits for
// `files` and `relic_files`. Collects the pair's hashes for the evidence check.
static void pin_pair(const J &files, std::set<std::string> &hashes, uint32_t &lev_bytes, uint32_t &vrm_bytes, const char *shape_error) {
    need(files.is_array() && files.size() == 2, shape_error);
    static const char *roles[2] = {"lev", "vrm"};
    static const int limits[2] = {16 * 1024 * 1024, 4 * 1024 * 1024};
    for (int i = 0; i < 2; ++i) {
        const J &file = files[i];
        fields(file, {"role", "sha256", "bytes", "format", "format_version"});
        need(file["role"] == roles[i] && file["format"] == std::string("ctr-") + roles[i] &&
             file["format_version"].is_number_integer() && file["format_version"] == 1, "package file pin role, format or version mismatch");
        need(file["sha256"].is_string() && lower_hex(file["sha256"].get<std::string>(), 64), "package file hash is not 64 lowercase hex characters");
        hashes.insert(file["sha256"].get<std::string>());
        const int size = number(file["bytes"], 1, limits[i]);
        (i ? vrm_bytes : lev_bytes) = (uint32_t)size;
    }
}
static void fill_position(const J &pos, int16_t (&xyz)[3]) {
    need(pos.is_array() && pos.size() == 3, "track fill requires three position axes");
    for (int axis = 0; axis < 3; ++axis)
        xyz[axis] = (int16_t)number(pos[axis], -32768, 32767);
}

// The apworld's TRACK_KEY: lowercase words joined by single hyphens, at most 64.
static bool authored_fill_source(const std::string &value) {
    if (value.empty() || value.size() > 64 || value.front() == '-' || value.back() == '-') return false;
    for (size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '-') {
            if (value[i - 1] == '-') return false;
        } else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return true;
}

static void fill_record(const J &fill, const J &lev, const J &vrm, int laps, const int (&targets)[3],
                        std::vector<ctr_content_fill_crate> &out, std::vector<ctr_content_fill_weapon> &weapons_out,
                        ctr_content_package &package) {
    const bool authored = fill.is_object() && fill.contains("donors") && fill.at("donors") == J::array();
    const bool pinned_vrm = fill.contains("vrm_sha256");
    J shape = fill;
    if (authored)
        need(shape.erase("source") == 1, "unsupported or incomplete record fields");
    if (pinned_vrm) shape.erase("vrm_sha256");
    fields(shape, {"schema", "lev_sha256", "generator", "donors", "families",
                   "counts", "relic_targets", "fill_sha256"});
    number(fill.at("schema"), 1, 1);
    need(fill.at("lev_sha256") == lev, "track fill LEV hash differs from the package pin");
    if (pinned_vrm) {
        const auto &pin = fill.at("vrm_sha256");
        need(pin.is_string() && lower_hex(pin.get<std::string>(), 64) && pin == vrm,
             "track fill VRM hash differs from the package pin");
    }
    const auto &generator = fill.at("generator");
    fields(generator, {"name", "version"});
    need(generator.at("name") == "ctr-track-fill", "unsupported track fill generator");
    number(generator.at("version"), 1, 1);
    const auto &donors = fill.at("donors");
    if (authored) {
        const auto &source = fill.at("source");
        fields(source, {"kind", "provenance"});
        const auto &provenance = source.at("provenance");
        need(source.at("kind") == "authored" && provenance.is_string() &&
             authored_fill_source(provenance.get_ref<const std::string &>()), "invalid authored track fill source");
    } else {
        need(donors.is_array() && !donors.empty() && donors.size() <= 2, "track fill donor count");
    }
    std::set<std::string> seen{lev.get<std::string>()};
    bool has_ruled_donor = false;
    for (const auto &donor : donors) {
        fields(donor, {"lev_sha256", "road_sha256", "kind", "overlap"});
        const auto &sha = donor.at("lev_sha256");
        const auto &road = donor.at("road_sha256");
        need(sha.is_string() && lower_hex(sha.get<std::string>(), 64) &&
             road.is_string() && lower_hex(road.get<std::string>(), 64) &&
             seen.insert(sha.get<std::string>()).second, "invalid track fill donor identity");
        const int overlap = number(donor.at("overlap"), 1, 100000);
        const auto &kind = donor.at("kind");
        if (kind == "ruled" && overlap < 95000)
            has_ruled_donor = true;
        else
            need((kind == "similar>=0.95" && overlap >= 95000) ||
                 (kind == "identical" && overlap == 100000),
                 "invalid track fill donor kind or overlap");
    }

    const auto &families = fill.at("families");
    const auto &counts = fill.at("counts");
    fields(families, {"time_crates", "letters", "fruit_crates", "loose_fruit", "weapon_crates", "grid"});
    fields(counts, {"time_crates", "letters", "fruit_crates", "loose_fruit", "weapon_crates", "grid"});
    const auto &letters = families.at("letters");
    need(letters.is_object(), "track fill letter set");
    package.fill_letter_count = letters.empty() ? 0 : 3;
    number(counts.at("letters"), package.fill_letter_count, package.fill_letter_count);
    if (!letters.empty()) {
        need(pinned_vrm, "filled letters require a pinned LEV and VRM pair");
        fields(letters, {"C", "T", "R"});
        const char *glyphs[] = {"C", "T", "R"};
        std::set<std::array<int16_t, 3>> positions;
        for (int i = 0; i < 3; ++i) {
            const auto &letter = letters.at(glyphs[i]);
            fields(letter, {"pos", "rot_y"});
            auto &anchor = package.fill_letters[i];
            int16_t pos[3];
            fill_position(letter.at("pos"), pos);
            std::copy(pos, pos + 3, anchor);
            anchor[3] = (int16_t)number(letter.at("rot_y"), -32768, 32767);
            need(positions.insert({anchor[0], anchor[1], anchor[2]}).second,
                 "track fill letters repeat a position");
        }
    }
    need(families.at("loose_fruit") == J::array(), "unsupported track fill loose fruit");
    number(counts.at("loose_fruit"), 0, 0);
    const auto &fruit = families.at("fruit_crates");
    need(fruit.is_array() && fruit.size() <= AP_CONTENT_MAX_FILL_FRUIT, "track fill Wumpa crate count");
    package.fill_fruit_count = (int)fruit.size();
    number(counts.at("fruit_crates"), package.fill_fruit_count, package.fill_fruit_count);
    std::set<std::array<int16_t, 3>> fruit_positions;
    for (int i = 0; i < package.fill_fruit_count; ++i) {
        const auto &crate = fruit.at(i);
        auto &item = package.fill_fruit[i];
        fields(crate, {"pos", "rot"});
        fill_position(crate.at("pos"), item.pos);
        fill_position(crate.at("rot"), item.rot);
        need(fruit_positions.insert({item.pos[0], item.pos[1], item.pos[2]}).second,
             "track fill Wumpa crates repeat a position");
    }
    const auto &grid = families.at("grid");
    need(grid.is_null() || (grid.is_array() && grid.size() == 8), "track fill grid shape");
    const int grid_size = grid.is_null() ? 0 : 8;
    number(counts.at("grid"), grid_size, grid_size);
    if (grid.is_array()) {
        for (const auto &spawn : grid) {
            fields(spawn, {"pos", "rot_y"});
            int16_t xyz[3];
            fill_position(spawn.at("pos"), xyz);
            number(spawn.at("rot_y"), -32768, 32767);
        }
    }
    // WF1: weapon crates copied at their exact position and angle, each with
    // its rank; native finds a spawned crate by position, so none repeat.
    const auto &weapons = families.at("weapon_crates");
    need(weapons.is_array() && weapons.size() <= AP_CONTENT_MAX_FILL_WEAPONS, "track fill weapon crate count");
    number(counts.at("weapon_crates"), (int)weapons.size(), (int)weapons.size());
    std::set<std::array<int16_t, 3>> weapon_positions;
    weapons_out.reserve(weapons.size());
    for (const auto &crate : weapons) {
        fields(crate, {"pos", "rot", "rank", "rank_source"});
        ctr_content_fill_weapon item{};
        fill_position(crate.at("pos"), item.pos);
        fill_position(crate.at("rot"), item.rot);
        item.rank = (uint8_t)number(crate.at("rank"), 0, 2);
        const auto &source = crate.at("rank_source");
        need((source == "donor_ruling" || source == "start_ground" || source == "default_usf") &&
             (source != "start_ground" || item.rank == 0) && (source != "default_usf" || item.rank == 2),
             "invalid track fill weapon crate rank");
        need(!authored || source != "donor_ruling",
             "an authored track fill requires weapon crates ranked on the target alone");
        need(weapon_positions.insert({item.pos[0], item.pos[1], item.pos[2]}).second,
             "track fill weapon crates repeat a position");
        weapons_out.push_back(item);
    }
    const auto &crates = families.at("time_crates");
    need(crates.is_array() && crates.size() <= AP_CONTENT_MAX_FILL_CRATES &&
         (!crates.empty() || !weapons.empty() || !letters.empty() || !fruit.empty()),
         "track fill time crate count");
    need(!has_ruled_donor || (donors.size() == 1 && crates.empty() && letters.empty() && fruit.empty() && grid.is_null()),
         "a ruled weak donor requires a weapon-only fill");
    need(!authored || (crates.empty() && letters.empty() && grid.is_null()),
         "an authored track fill requires weapon crates ranked on the target alone or Wumpa crate placements");
    const int count = (int)crates.size();
    number(counts.at("time_crates"), count, count);
    out.reserve(count);
    for (const auto &crate : crates) {
        ctr_content_fill_crate item{};
        if (crate.contains("rot")) {
            fields(crate, {"pos", "type", "rot"});
            fill_position(crate.at("rot"), item.rot);
        } else {
            fields(crate, {"pos", "type"});
        }
        fill_position(crate.at("pos"), item.pos);
        item.type = (uint8_t)number(crate.at("type"), 1, 3);
        out.push_back(item);
    }
    const auto &times = fill.at("relic_targets");
    if (crates.empty()) {
        need(times.is_null(), "track fill relic targets need time crates");
    } else {
        fields(times, {"sapphire", "gold", "platinum", "source", "laps"});
        need(times.at("source") == "saphi" || times.at("source") == "author", "invalid track fill relic target source");
        need(number(times.at("laps"), 1, 7) == laps, "track fill relic target laps differ from the package");
        const char *tiers[] = {"sapphire", "gold", "platinum"};
        for (int i = 0; i < 3; ++i)
            number(times.at(tiers[i]), targets[i], targets[i]);
    }

    const auto &pin = fill.at("fill_sha256");
    need(pin.is_string() && lower_hex(pin.get<std::string>(), 64), "invalid track fill SHA-256");
    J data = fill;
    data.erase("fill_sha256");
    const std::string canonical = data.dump();
    NativeSha256Ctx ctx;
    unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
    char hex[NATIVE_SHA256_HEX_BYTES];
    NativeSha256_Init(&ctx);
    NativeSha256_Update(&ctx, canonical.data(), canonical.size());
    NativeSha256_Final(&ctx, digest);
    NativeSha256_ToHex(digest, hex);
    need(NativeSha256_HexEquals(pin.get_ref<const std::string &>().c_str(), hex), "track fill SHA-256 mismatch");
}

static void package_record(const J &pkg, ctr_content_package &target,
                           std::vector<ctr_content_fill_crate> &crates,
                           std::vector<ctr_content_fill_weapon> &weapons) {
    need(pkg.is_object(), "package record is not an object");
    J base = pkg;
    const bool targets = base.contains("relic_targets");
    if (targets) base.erase("relic_targets");
    const bool relic_files = base.contains("relic_files");
    if (relic_files) base.erase("relic_files");
    const bool has_fill = base.erase("fill") != 0;
    if (base.contains("relic_revision")) {
        need(relic_files, "relic_revision is only allowed together with relic_files");
        base.erase("relic_revision");
    }
    // `locator` (xdelta importer) is optional and informational: which patch
    // and BIGFILE slot an imported track comes from.
    target.locator_index = -1;
    target.locator_sha256[0] = target.locator_name[0] = 0;
    if (base.contains("locator")) {
        const J &loc = base["locator"];
        need(loc.is_object(), "package locator is not an object");
        J rest = loc;
        for (const char *opt : {"patch_name", "source_url"}) rest.erase(opt);
        fields(rest, {"kind", "patch_sha256", "bigfile_index"});
        need(loc["kind"] == "xdelta", "package locator kind is not xdelta");
        need(loc["patch_sha256"].is_string() && lower_hex(loc["patch_sha256"].get<std::string>(), 64),
             "package locator hash is not 64 lowercase hex characters");
        target.locator_index = number(loc["bigfile_index"], 0, 4095);
        auto printable = [](const J &v, size_t max, const char *prefix, char low) {
            if (!v.is_string()) return false;
            const std::string t = v.get<std::string>();
            if (t.empty() || t.size() > max || t.compare(0, std::strlen(prefix), prefix) != 0) return false;
            for (unsigned char c : t) if (c < (unsigned char)low || c > 0x7e) return false;
            return t.size() > std::strlen(prefix) || !*prefix;
        };
        if (loc.contains("patch_name")) {
            need(printable(loc["patch_name"], 64, "", 0x20), "package locator patch name is not printable ASCII");
            copy(target.locator_name, loc["patch_name"]);
        }
        if (loc.contains("source_url"))
            need(printable(loc["source_url"], 128, "https://", 0x21), "package locator source is not an https link");
        copy(target.locator_sha256, loc["patch_sha256"]);
        base.erase("locator");
    }
    fields(base, {"id", "content_id", "uuid", "revision", "display_name", "author", "laps", "capabilities", "files", "evidence"});
    need(pkg["content_id"].is_string() && track_key(pkg["content_id"].get<std::string>()), "package track key is not lowercase hyphenated text");
    need(pkg["revision"].is_string() && revision_text(pkg["revision"].get<std::string>()), "package revision has unsupported characters");
    const std::string key = pkg["content_id"], revision = pkg["revision"];
    const std::string id = "package/" + key + "/" + revision;
    need(id.size() <= 64 && ("custom/" + key + "/" + revision).size() <= 64, "package id exceeds 64 bytes");
    need(pkg["id"] == id, "package id is not package/<content_id>/<revision>");
    need(pkg["uuid"].is_string() && lower_uuid(pkg["uuid"].get<std::string>()), "package uuid is not a lowercase UUID");
    text(pkg["display_name"], false); text(pkg["author"], false);
    target.laps = number(pkg["laps"], 1, 7);
    const J &caps = pkg["capabilities"];
    // `super_turbo_pads` (#133 PR 4c) is optional: whether the LEV has a super
    // turbo pad trigger quad. Measured and compared on load.
    J mode_caps = caps;
    target.super_turbo_pads = AP_CONTENT_SUPER_PADS_UNSTATED;
    if (mode_caps.is_object() && mode_caps.contains("super_turbo_pads")) {
        need(mode_caps["super_turbo_pads"].is_boolean(), "package capability flag is not true or false");
        target.super_turbo_pads = mode_caps["super_turbo_pads"].get<bool>() ? 1 : 0;
        mode_caps.erase("super_turbo_pads");
    }
    // `weapon_crates` (#133 PR 4e) is optional: how many weapon crates the
    // LEV holds, counted and compared on load. It seats a named track's boxes.
    target.weapon_crates = AP_CONTENT_WEAPON_CRATES_UNSTATED;
    if (mode_caps.is_object() && mode_caps.contains("weapon_crates")) {
        target.weapon_crates = number(mode_caps["weapon_crates"], 0, AP_CONTENT_WEAPON_CRATES_MAX);
        mode_caps.erase("weapon_crates");
    }
    target.fruit_crates = target.loose_fruit = AP_CONTENT_WEAPON_CRATES_UNSTATED;
    if (mode_caps.is_object() && mode_caps.contains("fruit_crates")) {
        target.fruit_crates = number(mode_caps["fruit_crates"], 0, AP_CONTENT_WEAPON_CRATES_MAX);
        mode_caps.erase("fruit_crates");
    }
    if (mode_caps.is_object() && mode_caps.contains("loose_fruit")) {
        target.loose_fruit = number(mode_caps["loose_fruit"], 0, AP_CONTENT_WEAPON_CRATES_MAX);
        mode_caps.erase("loose_fruit");
    }
    // `checkpoints` and `ai_nav` (#133 PR 6b) are optional: the restart point
    // count and whether the LEV has AI paths, measured and compared on load.
    // Together they let the track be a boss venue.
    target.checkpoints = AP_CONTENT_UNSTATED;
    target.ai_nav = AP_CONTENT_UNSTATED;
    if (mode_caps.is_object() && mode_caps.contains("checkpoints")) {
        target.checkpoints = number(mode_caps["checkpoints"], 1, 255);
        mode_caps.erase("checkpoints");
    }
    if (mode_caps.is_object() && mode_caps.contains("ai_nav")) {
        need(mode_caps["ai_nav"].is_boolean(), "package capability flag is not true or false");
        target.ai_nav = mode_caps["ai_nav"].get<bool>() ? 1 : 0;
        mode_caps.erase("ai_nav");
    }
    fields(mode_caps, {"time_trial", "arcade", "relic", "ctr_tokens", "wumpa"});
    static const std::pair<const char *, unsigned> cap_bits[] = {
        {"time_trial", AP_CONTENT_CAP_TIME_TRIAL}, {"arcade", AP_CONTENT_CAP_ARCADE}, {"relic", AP_CONTENT_CAP_RELIC},
        {"ctr_tokens", AP_CONTENT_CAP_CTR_TOKENS}, {"wumpa", AP_CONTENT_CAP_WUMPA}};
    target.capabilities = 0;
    for (const auto &cap : cap_bits) {
        need(caps[cap.first].is_boolean(), "package capability flag is not true or false");
        if (caps[cap.first].get<bool>()) target.capabilities |= cap.second;
    }
    const bool relic = (target.capabilities & AP_CONTENT_CAP_RELIC) != 0;
    need(relic == targets, "relic_targets must be present exactly when relic is true");
    target.has_relic_targets = targets;
    if (targets) {
        const J &t = pkg["relic_targets"];
        fields(t, {"sapphire", "gold", "platinum"});
        const char *tiers[3] = {"sapphire", "gold", "platinum"};
        for (int i = 0; i < 3; ++i) target.relic_targets[i] = number(t[tiers[i]], 1, 960 * 60 * 60);
        need(target.relic_targets[0] > target.relic_targets[1] && target.relic_targets[1] > target.relic_targets[2],
             "relic targets must get strictly faster from sapphire to platinum");
    }
    std::set<std::string> hashes;
    pin_pair(pkg["files"], hashes, target.lev_bytes, target.vrm_bytes, "package must pin exactly the LEV then the VRM");
    const J &files = pkg["files"];
    if (has_fill) {
        fill_record(pkg.at("fill"), files[0].at("sha256"), files[1].at("sha256"),
                    target.laps, target.relic_targets, crates, weapons, target);
        need(crates.empty() || (relic && (target.capabilities & AP_CONTENT_CAP_TIME_TRIAL) && !relic_files),
             "track fill requires Relic Race on the main LEV and VRM pair");
        // The package keeps the measured count; weapon crates fill only a
        // LEV measured without any (WF1).
        need(weapons.empty() || (target.weapon_crates == 0 && !relic_files),
             "weapon crates fill only a LEV measured without weapon crates");
        need(!target.fill_letter_count || (!relic_files && (target.capabilities & AP_CONTENT_CAP_ARCADE) &&
                                          !(target.capabilities & AP_CONTENT_CAP_CTR_TOKENS)),
             "letters fill only an arcade LEV without CTR letters");
        need(!target.fill_fruit_count || (target.fruit_crates == 0 && !relic_files),
             "Wumpa crates fill only a LEV measured without Wumpa crates");
        target.fill_crate_count = (int)crates.size();
        target.fill_crates = crates.data();
        target.fill_weapon_count = (int)weapons.size();
        target.fill_weapons = weapons.data();
    }
    // `relic_files` (merged mode builds): a second LEV then VRM pair served
    // only for a Relic Race, when one build carries the crate modes and a
    // sibling build carries the time-trial lap graph. Identity stays on `files`.
    target.has_relic_files = relic_files;
    target.relic_revision[0] = 0;
    if (relic_files) {
        need(relic, "relic_files requires the relic capability");
        need(targets, "relic_files requires relic_targets");
        const J &rf = pkg["relic_files"];
        std::set<std::string> relic_hashes;
        pin_pair(rf, relic_hashes, target.relic_lev_bytes, target.relic_vrm_bytes, "relic_files must pin exactly the LEV then the VRM");
        need(!(rf[0]["sha256"] == files[0]["sha256"] && rf[1]["sha256"] == files[1]["sha256"]),
             "relic_files is the same pair as files");
        hashes.insert(relic_hashes.begin(), relic_hashes.end());
        copy(target.relic_lev_sha256, rf[0]["sha256"]); copy(target.relic_vrm_sha256, rf[1]["sha256"]);
        if (pkg.contains("relic_revision")) {
            need(pkg["relic_revision"].is_string() && revision_text(pkg["relic_revision"].get<std::string>()), "package revision has unsupported characters");
            copy(target.relic_revision, pkg["relic_revision"]);
        }
    }
    const J &evidence = pkg["evidence"];
    need(evidence.is_array() && evidence.size() <= 16, "package evidence array bounds");
    for (const auto &row : evidence) {
        fields(row, {"capability", "file_hashes", "verifier", "revision", "level"});
        text(row["capability"]); text(row["verifier"]); number(row["revision"], 1);
        need(row["level"] == "structural" || row["level"] == "runtime", "package evidence level");
        const J &refs = row["file_hashes"];
        need(refs.is_array() && !refs.empty() && refs.size() <= 2, "package evidence hash list bounds");
        std::set<std::string> seen;
        for (const auto &h : refs)
            need(h.is_string() && hashes.count(h.get<std::string>()) && seen.insert(h.get<std::string>()).second,
                 "package evidence names a hash that is not one of its pins");
    }
    copy(target.id, pkg["id"]); copy(target.content_id, pkg["content_id"]);
    copy(target.uuid, pkg["uuid"]); copy(target.revision, pkg["revision"]);
    copy(target.display_name, pkg["display_name"]); copy(target.author, pkg["author"]);
    copy(target.lev_sha256, files[0]["sha256"]); copy(target.vrm_sha256, files[1]["sha256"]);
}
// Room titles compare without ASCII case, as the apworld's clash rules do.
static std::string fold(std::string s) {
    for (char &c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}
struct NamedBlock { int block; std::string name; };
// The apworld's named-track table, from ap_content_registry.hpp: track key to
// block and frozen room name. A malformed table refuses every plan.
static const std::map<std::string, NamedBlock> &named_block_table(const J &registry) {
    static const std::map<std::string, NamedBlock> table = [&registry] {
        std::map<std::string, NamedBlock> out;
        std::set<int> blocks;
        std::set<std::string> names;
        for (const auto &row : registry.at("named_blocks")) {
            const std::string key = row.at("key"), name = row.at("name");
            const int block = row.at("block");
            if (!track_key(key) || block < 0 || block >= AP_NAMED_BLOCK_LIMIT || !ap_room_title_ok(name.c_str(), name.size()) ||
                !blocks.insert(block).second || !names.insert(fold(name)).second || !out.emplace(key, NamedBlock{block, name}).second)
                return std::map<std::string, NamedBlock>{};
        }
        return out;
    }();
    need(!table.empty(), "compiled named-block table is malformed");
    return table;
}

// The five surface items (35010021..25) and the three relic items, Sapphire,
// Gold and Platinum (one generator row 2).
static const int64_t kSurfaceFirst = 35010021, kSurfaceLast = 35010025;
static const int kSurfaceCount = 5;
static const int64_t kRelicItems[3] = {35010001, 35010002, 35010003};
static const char *const kRelicTimeTiers[3] = {"sapphire", "gold", "platinum"};
// Per-track check families (#133 PR 3b). Rung keys in SLOT_ORDER (apworld
// podium.SLOT_ORDER) with their location suffixes; bit k is rung k.
static const char *const rung_keys[5] = {"held_1st", "held_3rd", "held_5th", "finish_podium", "finish_any"};
static const char *const rung_suffixes[5] = {"Held 1st", "Held 3rd", "Held 5th", "Finish on Podium", "Finish (Any Position)"};
static const char *const letter_keys[3] = {"letter_c", "letter_t", "letter_r"};
// `podium_rungs` is any nonempty set of rungs, with no parent switches.
static bool rung_set_ok(int mask) {
    return mask != 0;
}
static void family_settings(const J &t, ctr_content_checks &fam) {
    need(t.is_object() && !t.empty(), "track_checks must be a nonempty record");
    for (auto it = t.begin(); it != t.end(); ++it)
        need(it.key() == "podium_rungs" || it.key() == "wumpa" || it.key() == "lettersanity" || it.key() == "letters_per_track" ||
             it.key() == "relic_perfect" || it.key() == "relic_time_checks", "unknown track_checks field");
    if (t.contains("relic_time_checks")) {
        const J &timed = t["relic_time_checks"];
        fields(timed, {"sapphire", "gold", "platinum"});
        for (const char *tier : kRelicTimeTiers)
            need(timed.at(tier).is_boolean(), "relic_time_checks must give three boolean values");
    }
    if (t.contains("podium_rungs")) {
        const J &rungs = t["podium_rungs"];
        need(rungs.is_array() && !rungs.empty() && rungs.size() <= 5, "podium_rungs list bounds");
        int mask = 0, last = -1;
        for (const auto &key : rungs) {
            int k = -1;
            for (int i = 0; i < 5; ++i) if (key == rung_keys[i]) k = i;
            need(k > last, "podium_rungs must list known rungs in slot order");
            last = k; mask |= 1 << k;
        }
        need(rung_set_ok(mask), "podium_rungs lists no rung");
        fam.podium = mask;
    }
    if (t.contains("wumpa")) {
        need(t["wumpa"] == "global" || t["wumpa"] == "per_track", "track_checks.wumpa must be global or per_track");
        fam.wumpa = t["wumpa"] == "global" ? 1 : 2;
    }
    if (t.contains("lettersanity")) fam.lettersanity = number(t["lettersanity"], 1, 3);
    need(t.contains("letters_per_track") == (fam.lettersanity == 1 || fam.lettersanity == 2),
         "letters_per_track belongs to Lettersanity modes 1 and 2 only");
    if (t.contains("letters_per_track")) fam.letters_per_track = number(t["letters_per_track"], 1, 3);
    // Relic Race Perfect checks (#133 PR 3c): present only as true.
    if (t.contains("relic_perfect")) {
        need(t["relic_perfect"].is_boolean() && t["relic_perfect"].get<bool>(), "track_checks.relic_perfect must be true when present");
        fam.relic_perfect = 1;
    }
}
// Pool-only packs (#133 PR 4a): items that add no location and no rule. The
// plan's optional `item_packs` record sizes their ledger rows (apworld
// content_plan.PACK_ITEMS). Returns item code -> copies. Spoiler Items (#459)
// add Warp Pad Preview and, only on a plan with item boxes, AP Box Colours,
// which needs Warp Pad Preview (apworld content_plan.check_pack_settings).
static std::map<int64_t, int> item_packs(const J &t, bool has_boxes, bool own_reveal) {
    static const char *const keys[6] = {"progressive_starting_wumpa", "turbo_grant", "tizi_helper",
                                        "warp_pad_preview", "ap_box_colours", "ap_pickup_colours"};
    static const int64_t codes[6] = {35010122, 35010189, 35010188, 35010204, 35010205, 35010267};
    need(t.is_object() && !t.empty() && t.size() <= 6, "item_packs must be a nonempty record");
    std::map<int64_t, int> out;
    size_t seen = 0;
    for (int k = 0; k < 6; ++k) {
        if (!t.contains(keys[k])) continue;
        ++seen;
        const J &v = t[keys[k]];
        if (k == 0) out[codes[k]] = number(v, 1, 10);
        else { need(v.is_boolean() && v.get<bool>(), "item_packs grants must be true when present"); out[codes[k]] = 1; }
    }
    need(seen == t.size(), "unknown item_packs field");
    need(!t.contains("ap_box_colours") || ((own_reveal || t.contains("warp_pad_preview")) && has_boxes),
         "item_packs.ap_box_colours needs warp_pad_preview and item boxes");
    return out;
}
// Character unlocks (#133 PR 4b). Roster slot (the unlock item 35010123 +
// slot, apworld progressive_capability.ROSTER) -> engine character id, the
// mirror of characters.ROSTER_CHARACTER_ID and ap_capability.c
// AP_CAP_ROSTER_CHARACTER; the parity tool compares it with the apworld's.
static const int kRosterCharacter[16] = {0, 3, 6, 7, 1, 12, 10, 9, 11, 8, 5, 2, 4, 14, 15, 13};
static const int64_t kRacerItemBase = 35010123;
static const int kOxide = 15;          // NITROS_OXIDE
static const int kPhysicalPads = 27;   // the racer_locked_pads ceiling
// The room's own racers, numbered from 16 in list order.
static int racer_number(const State &out) { return AP_CUSTOM_RACER_FIRST + (int)out.custom_racers.size(); }
static void custom_racer_settings(const J &list, State &out) {
#ifndef CTR_EXPANDED_AP
    need(false, "custom racers need the 0.4.0 client");
#endif
    need(list.is_array() && !list.empty() && list.size() <= AP_CUSTOM_RACER_MAX, "custom_racers needs 1 to 128 racers");
    static const char *const classes[] = {"balanced", "acceleration", "speed", "turning"};
    std::set<std::string> keys, ids;
    std::set<int> blocks;
    for (const auto &row : list) {
        J shape = row;
        const bool surprise = row.is_object() && row.contains("surprise");
        if (surprise) {
            need(row["surprise"].is_boolean() && row["surprise"].get<bool>(), "a custom racer's surprise is true when present");
            shape.erase("surprise");
        }
        fields(shape, {"index", "key", "id", "name", "base", "class", "block", "rival_only"});
        ctr_custom_racer racer{};
        need(number(row["index"]) == AP_CUSTOM_RACER_FIRST + (int)out.custom_racers.size(), "custom racers are not in number order");
        const std::string key = text(row["key"]), name = text(row["name"], false);
        need(row["id"].is_string(), "a custom racer needs its library id");
        const std::string id = row["id"].get<std::string>();
        need(!id.empty() && id.size() < sizeof racer.id && std::none_of(id.begin(), id.end(), [](unsigned char c) { return c < 32 || c == 127; }),
             "a custom racer's library id is not usable");
        need(name.size() < sizeof racer.name, "a custom racer's name is too long");
        const int block = number(row["block"], 0, AP_CUSTOM_RACER_BLOCKS - 1);
        need(keys.insert(key).second && ids.insert(id).second && blocks.insert(block).second, "the same custom racer twice");
        const auto klass = std::find(std::begin(classes), std::end(classes), row["class"].is_string() ? row["class"].get<std::string>() : "");
        need(klass != std::end(classes), "unknown class of a custom racer");
        std::snprintf(racer.key, sizeof racer.key, "%s", key.c_str());
        std::snprintf(racer.id, sizeof racer.id, "%s", id.c_str());
        std::snprintf(racer.name, sizeof racer.name, "%s", name.c_str());
        racer.base = number(row["base"], 0, AP_CUSTOM_RACER_FIRST - 1);
        racer.klass = (int)(klass - std::begin(classes));
        racer.item = AP_CUSTOM_RACER_ITEM_BASE + (long)block * AP_CUSTOM_RACER_ITEM_STRIDE;
        need(row["rival_only"].is_boolean(), "a custom racer does not say whether he is playable");
        racer.rival_only = row["rival_only"].get<bool>();
        need(racer.rival_only || out.playable_customs == (int)out.custom_racers.size(), "a playable racer follows a rivals-only one");
        racer.surprise = surprise;
        need(!surprise || racer.rival_only, "a surprise finalist cannot be playable");
        need(surprise || out.custom_racers.empty() || !out.custom_racers.back().surprise, "a rival follows a surprise finalist");
        need(surprise == (out.surprise.count(racer_number(out)) != 0), "custom_racers and bosses.final name different surprise finalists");
        out.playable_customs += !racer.rival_only;
        out.custom_racers.push_back(racer);
    }
}
// The skins this room hands out as filler items, in item order.
static void skin_settings(const J &list, State &out) {
#ifndef CTR_EXPANDED_AP
    need(false, "skin items need the 0.4.0 client");
#endif
    need(list.is_array() && !list.empty() && list.size() <= AP_SKIN_MAX, "skins needs 1 to 64 skins");
    std::set<std::string> ids, names;
    for (const auto &racer : out.custom_racers) ids.insert(racer.id);
    for (const auto &row : list) {
        fields(row, {"id", "name"});
        ctr_content_skin skin{};
        const std::string name = text(row["name"], false);
        need(row["id"].is_string(), "a skin needs its library id");
        const std::string id = row["id"].get<std::string>();
        need(!id.empty() && id.size() < sizeof skin.id && std::none_of(id.begin(), id.end(), [](unsigned char c) { return c < 32 || c == 127; }),
             "a skin's library id is not usable");
        need(name.size() < sizeof skin.name, "a skin's name is too long");
        need(ids.insert(id).second && names.insert(name).second, "the same skin twice");
        std::snprintf(skin.id, sizeof skin.id, "%s", id.c_str());
        std::snprintf(skin.name, sizeof skin.name, "%s", name.c_str());
        out.skins.push_back(skin);
    }
}
static int last_racer(const State &out) { return AP_CUSTOM_RACER_FIRST - 1 + out.playable_customs; }
static bool outside_team(const State &out, int racer) { return !out.team.empty() && !out.team.count(racer); }
static void team_settings(const J &t, State &out) {
#ifndef CTR_EXPANDED_AP
    need(false, "racer teams need the 0.4.0 client");
#endif
    J shape = t;
    shape.erase("classes");
    shape.erase("ranks");
    fields(shape, {"team", "openers"});
    auto racers = [](const J &list, std::set<int> &to, int first, int last, const char *why) {
        need(list.is_array(), why);
        for (const auto &row : list) {
            const int racer = number(row, first, last);
            need(to.empty() || racer > *to.rbegin(), why);
            to.insert(racer);
        }
    };
    racers(t["team"], out.team, 0, last_racer(out), "racer_team.team must list racers in number order");
    racers(t["openers"], out.openers, 8, AP_CUSTOM_RACER_FIRST - 1, "racer_team.openers must list racers in number order");
    const size_t size = out.team.size();
    need(size == 0 || size == 4 || size == 8 || size == 16 || size == 24 || size == 32,
         "a racer team needs 4, 8, 16, 24 or 32 racers");
    need(!out.team.empty() || !out.openers.empty(), "racer_team is present only with a team or openers");
    for (const int racer : out.surprise) need(!out.team.count(racer), "a surprise finalist is in the racer team");
    for (int racer = AP_CUSTOM_RACER_FIRST; racer <= last_racer(out); ++racer)
        need(!outside_team(out, racer), "a custom racer outside the team is playable");
    for (const int racer : out.openers)
        need(!out.team.count(racer) && !out.surprise.count(racer), "an opener is a teammate or a surprise finalist");
    for (const char *key : {"classes", "ranks"})
        need(!t.contains(key) || (t[key].is_array() && t[key].size() == size && size != 0),
             "racer_team.classes and ranks must list every teammate");
    size_t place = 0;
    for (const int racer : out.team) {
        if (t.contains("classes") && !t["classes"][place].is_null()) out.team_class[racer] = number(t["classes"][place], 0, 3);
        if (t.contains("ranks")) {
            const J &row = t["ranks"][place];
            need(row.is_array() && row.size() == 3, "a teammate has three starting ranks");
            for (int stat = 0; stat < 3; ++stat) out.start_rank[racer][stat] = number(row[stat], 0, 3);
        }
        ++place;
    }
    need(!t.contains("classes") || !out.team_class.empty(), "racer_team.classes names no class");
    need(!t.contains("ranks") || std::any_of(out.start_rank.begin(), out.start_rank.end(), [](const auto &r) { return r.second != std::array<int, 3>{}; }),
         "racer_team.ranks is present only with a rank above VERY LOW");
    // Seven opponents for every racer the player can drive, and nobody more.
    auto enough = [&](int without) {
        std::set<int> field;
        for (int racer = 0; racer < 8; ++racer)
            if (!out.team.count(racer) && !out.surprise.count(racer)) field.insert(racer);
        for (const int racer : out.openers) if (racer != without) field.insert(racer);
        for (int racer = 0; racer <= last_racer(out); ++racer) {
            // A room without a team never needs N. Oxide, who may be removed.
            if (outside_team(out, racer) || out.surprise.count(racer) || (out.team.empty() && racer == kOxide)) continue;
            const int base = racer < AP_CUSTOM_RACER_FIRST ? racer : out.custom_racers[racer - AP_CUSTOM_RACER_FIRST].base;
            if (field.size() - field.count(base) < 7) return false;
        }
        return true;
    };
    need(enough(-1), "racer_team.openers leaves a race short of opponents");
    for (const int racer : out.openers) need(!enough(racer), "racer_team.openers names a racer nobody needs");
}
static void racer_settings(const J &t, State &out) {
    J shape = t;
    if (shape.erase("combined")) {
#ifndef CTR_EXPANDED_AP
        need(false, "combined racer items need the 0.4.0 client");
#endif
        need(t["combined"].is_boolean() && t["combined"].get<bool>(), "racers.combined is true when present");
        out.combined = true;
    }
    fields(shape, {"starting_character", "remove_playable_oxide", "requested_locks"});
    out.racers = true;
    out.starting_character = number(t["starting_character"], 0, last_racer(out));
    need(t["remove_playable_oxide"].is_boolean(), "racers.remove_playable_oxide must be true or false");
    out.remove_oxide = t["remove_playable_oxide"].get<bool>();
    need(!(out.remove_oxide && out.starting_character == kOxide), "Oxide cannot be removed and be the starting racer");
    out.requested_locks = number(t["requested_locks"], 0, kPhysicalPads);
    need(!out.surprise.count(out.starting_character), "a surprise finalist is the starting racer");
    need(!(out.remove_oxide && out.team.count(kOxide)), "Oxide cannot be removed and be in the racer team");
}
// A racer the plan never pools nor locks: the starting racer, everybody outside
// the team, and Oxide when Remove Playable Oxide is on.
static bool racer_excluded(const State &out, int character) {
    return character == out.starting_character || (out.remove_oxide && character == kOxide) || out.surprise.count(character) != 0 ||
           outside_team(out, character);
}
// Slide boosts and Blue Fire stages: four optional members of the record, each
// there only when it says something else than a room without them.
static void boost_tree_settings(const J &t, const ctr_content_capability &c, AP_BoostTree &tree) {
    const struct { const char *key; int low, high; int *to; } members[] = {
        {"max_slides", 1, AP_BT_MAX_SLIDES, &tree.max_slides}, {"slides", AP_BT_SHARED, AP_BT_WITH_BOOST, &tree.slides},
        {"blue_fire", AP_BT_SUPER_PADS, AP_BT_STAGES, &tree.blue_fire}, {"fire_tree", AP_BT_SHARED, AP_BT_PER_RACER, &tree.fire_tree}};
    bool any = false; // read by the client without them, below
    for (const auto &m : members)
        if (t.contains(m.key)) { *m.to = number(t[m.key], m.low, m.high); any = true; }
#ifndef CTR_EXPANDED_AP
    need(!any, "slide boost and Blue Fire settings need the 0.4.0 client");
#endif
    need(tree.max_slides != AP_BT_DEFAULT_SLIDES, "three slide boosts are written by leaving max_slides out");
    need(tree.slides != AP_BT_WITH_BOOST || c.boost_mode, "slide boosts in the Boost line need Progressive Boost");
    need((!tree.blue_fire && !tree.fire_tree) || c.boost_blue_fire, "Blue Fire settings need Blue Fire");
}
// The rank of a check that needs Blue Fire itself, on a track with or without a
// known super pad. 0 when Blue Fire cannot be reached there.
static int fire_rank(const State &out, bool super_pads) {
    if (!out.capability.boost_blue_fire) return AP_BR_NONE;
    if (!out.capability.tree.blue_fire || super_pads) return AP_BR_FIRE;
    return out.capability.tree.blue_fire == AP_BT_STAGES ? AP_BR_FIRE_PADS : AP_BR_NONE;
}
// Capability packs (#133 PR 4c), apworld content_capability.check_settings:
// both modes 0 to 2 and not both off, Blue Fire only with boost, difficulty and
// knowledge 0 to 2.
static void capability_settings(const J &t, State &out) {
    J shape = t;
    shape.erase("finish_floors");
    shape.erase("finish_free");
    if (shape.erase("relic_ranks")) number(t["relic_ranks"], 1, 2);
    for (const char *key : {"max_slides", "slides", "blue_fire", "fire_tree"}) shape.erase(key);
    fields(shape, {"boost_mode", "boost_blue_fire", "stats_mode", "logic_difficulty", "shortcut_knowledge"});
    if (t.contains("finish_floors")) {
        // Reviewed finish floors (Royal Raceway 1.0.0): a sorted, unique, nonempty list of track ids.
        const auto &ids = t["finish_floors"];
        need(ids.is_array() && !ids.empty() && ids.size() <= AP_CONTENT_MAX_PACKAGES, "finish_floors needs track ids");
        std::string previous;
        for (const auto &id : ids) {
            need(id.is_string() && (previous.empty() || id.get<std::string>() > previous), "finish_floors needs sorted unique track ids");
            previous = id.get<std::string>();
        }
    }
    if (t.contains("finish_free")) {
        // Reviewed free finishes (Green Hill Raceway 2.0.0): a sorted, unique, nonempty list of track ids.
        const auto &ids = t["finish_free"];
        need(ids.is_array() && !ids.empty() && ids.size() <= AP_CONTENT_MAX_PACKAGES, "finish_free needs track ids");
        std::string previous;
        for (const auto &id : ids) {
            need(id.is_string() && (previous.empty() || id.get<std::string>() > previous), "finish_free needs sorted unique track ids");
            previous = id.get<std::string>();
        }
        if (t.contains("finish_floors"))
            for (const auto &id : ids) for (const auto &other : t["finish_floors"])
                need(id != other, "finish_free and finish_floors name the same track");
    }
    auto &c = out.capability;
    c.present = 1;
    c.boost_mode = number(t["boost_mode"], 0, 2);
    c.stats_mode = number(t["stats_mode"], 0, 2);
    c.logic_difficulty = number(t["logic_difficulty"], 0, 2);
    c.shortcut_knowledge = number(t["shortcut_knowledge"], 0, 2);
    need(t["boost_blue_fire"].is_boolean(), "capability.boost_blue_fire must be true or false");
    c.boost_blue_fire = t["boost_blue_fire"].get<bool>() ? 1 : 0;
    boost_tree_settings(t, c, c.tree);
    need(c.boost_mode || c.stats_mode || c.tree.max_slides || c.tree.slides, "capability is present only when Progressive Boost or Progressive Stats is on");
    const bool ranks = AP_BoostTreeRanked(&c.tree, c.boost_mode) != 0;
    need(ranks || !t.contains("finish_floors"), "finish_floors needs Progressive Boost");
    need(ranks || !t.contains("finish_free"), "finish_free needs Progressive Boost");
    need(!c.boost_blue_fire || c.boost_mode, "capability.boost_blue_fire needs Progressive Boost");
}
// The ledger rows a `capability` record pools (apworld
// progressive_capability.created_item_counts): Progressive Boost 35010027 with
// 2 copies, 3 with Blue Fire, or per racer 35010031 + 4 * roster slot; the
// three stat chains 35010028..30, or per racer + 1..3, four copies each. Slide
// boosts and Blue Fire join the Boost line or have lines of their own.
static int rank_of(const State &out, int racer, int stat) {
    const auto it = out.start_rank.find(racer);
    return it == out.start_rank.end() ? 0 : it->second[stat];
}
static int lowest_rank(const State &out, int stat) {
    int low = out.start_rank.empty() ? 0 : 4;
    for (const auto &row : out.start_rank) low = std::min(low, row.second[stat]);
    return low;
}
static int64_t combined_item(const State &out, int racer) {
    if (racer >= AP_CUSTOM_RACER_FIRST) return out.custom_racers[racer - AP_CUSTOM_RACER_FIRST].item + AP_CUSTOM_RACER_ITEM_COMBINED;
    return AP_COMBINED_RACER_ITEM_FIRST + (std::find(std::begin(kRosterCharacter), std::end(kRosterCharacter), racer) - kRosterCharacter);
}
static std::map<int64_t, int> capability_rows(const State &out) {
    const ctr_content_capability &c = out.capability;
    std::map<int64_t, int> rows;
    const int boost = AP_BoostTreeLine(&c.tree, c.boost_blue_fire);
    const struct { int mode, copies; int64_t shared; int custom; } lines[] = {
        {c.tree.slides, AP_BoostTreeSlides(&c.tree), AP_SLIDE_ITEM_SHARED, AP_CUSTOM_RACER_ITEM_SLIDES},
        {c.tree.fire_tree, AP_BoostTreeStages(&c.tree, c.boost_blue_fire), AP_FIRE_ITEM_SHARED, AP_CUSTOM_RACER_ITEM_FIRE}};
    for (const auto &line : lines) {
        if (line.mode == AP_BT_SHARED) rows[line.shared] = line.copies;
        if (line.mode != AP_BT_PER_RACER) continue;
        for (int slot = 0; slot < 16; ++slot)
            if (!outside_team(out, kRosterCharacter[slot])) rows[line.shared + 1 + slot] = line.copies;
        for (const auto &racer : out.custom_racers)
            if (!racer.rival_only) rows[racer.item + line.custom] = line.copies;
    }
    for (int slot = 0; slot < 16; ++slot)
        for (int chain = 0; chain < 4; ++chain) {
            const int mode = chain ? c.stats_mode : c.boost_mode;
            const int copies = chain ? 4 : boost;
            const int racer = kRosterCharacter[slot];
            if (mode == 1 && slot == 0) rows[35010027 + chain] = copies - (chain ? lowest_rank(out, chain - 1) : 0);
            if (mode == 2 && !outside_team(out, racer) && (chain || !out.combined))
                rows[35010031 + 4 * slot + chain] = copies - (chain ? rank_of(out, racer, chain - 1) : 0);
        }
    // A combined line holds the unlock of everybody but the starting racer.
    for (int racer = 0; out.combined && racer <= last_racer(out); ++racer)
        if (racer == out.starting_character || !racer_excluded(out, racer)) rows[combined_item(out, racer)] = boost + (racer != out.starting_character);
    for (const auto &racer : out.custom_racers) {
        if (racer.rival_only) continue;
        const int id = AP_CUSTOM_RACER_FIRST + (int)(&racer - out.custom_racers.data());
        if (c.boost_mode == 2 && !out.combined) rows[racer.item + AP_CUSTOM_RACER_ITEM_BOOST] = boost;
        for (int stat = 0; c.stats_mode == 2 && stat < 3; ++stat) rows[racer.item + AP_CUSTOM_RACER_ITEM_STATS + stat] = 4 - rank_of(out, id, stat);
    }
    return rows;
}
// Global check families (#133 PR 4d), apworld content_global_checks:
// `itemsanity` and `hit_character`, each present only as true.
// Item Box Locations (#133 PR 4e), apworld content_item_boxes.check_settings:
// exactly `shortcut_knowledge` 0 to 2, equal to the capability record's when
// that is present (checked by the caller once both are read).
// Hand-placed box spots (A3-14, apworld content_item_boxes.check_spot_sets):
// with `spot_sets`, one record per pad track that has a spot file. Which
// numbers are eligible only the apworld knows, so the client checks the shape
// (ap_box_spot_logic.h) and that each named track exists with a box identity.
static void item_box_settings(const J &t, State &out) {
    need(t.is_object() && t.contains("shortcut_knowledge") &&
         t.size() == 1u + t.count("spot_sets") + t.count("seat_spots") +
                     t.count("crate_exclusions") + t.count("box_count") + t.count("pickup_rules"),
         "unsupported or incomplete record fields");
    if (t.contains("pickup_rules")) {
        const auto &ids = t["pickup_rules"];
        need(ids.is_array() && !ids.empty() && ids.size() <= AP_CONTENT_MAX_PACKAGES, "pickup_rules needs track ids");
        std::set<std::string> seen;
        for (const auto &id : ids) need(id.is_string() && seen.insert(id.get<std::string>()).second,
                                        "pickup_rules needs unique track ids");
    }
    out.item_boxes.present = 1;
    out.item_boxes.box_count = t.contains("box_count") ? number(t["box_count"], 1, 50) : 15;
    need(!t.contains("box_count") || out.item_boxes.box_count != 15, "default box_count must be omitted");
    out.item_boxes.shortcut_knowledge = number(t["shortcut_knowledge"], 0, 2);
    if (t.contains("crate_exclusions")) {
        const auto &sets = t["crate_exclusions"];
        need(sets.is_array() && !sets.empty() && sets.size() <= AP_CONTENT_MAX_PACKAGES, "crate exclusions must be a nonempty list");
        for (const auto &set : sets) {
            fields(set, {"track_id", "lev_sha256", "crates"});
            need(set["track_id"].is_string() && set["lev_sha256"].is_string() &&
                 lower_hex(set["lev_sha256"].get<std::string>(), 64), "crate exclusions need a track and LEV digest");
            State::CrateExclusions ex;
            ex.lev = set["lev_sha256"].get<std::string>();
            need(set["crates"].is_array() && !set["crates"].empty() && set["crates"].size() <= 16, "crate exclusions need 1 to 16 crates");
            int previous = 0;
            for (const auto &crate : set["crates"]) {
                fields(crate, {"ordinal", "pos"});
                int n = number(crate["ordinal"], 1, 65536);
                need(n > previous, "excluded crate ordinals must be strictly increasing");
                previous = n;
                const bool carried = crate["pos"].is_null();
                need(ex.ordinals.empty() || ex.carried == carried, "mixed exact and carried crate exclusions");
                ex.carried = carried;
                std::array<short, 3> pos{};
                if (!carried) {
                    need(crate["pos"].is_array() && crate["pos"].size() == 3, "excluded crate needs three coordinates");
                    for (int axis = 0; axis < 3; ++axis) pos[axis] = (short)number(crate["pos"][axis], -32768, 32767);
                }
                ex.ordinals.push_back(n); ex.positions.push_back(pos);
            }
            need(out.crate_exclusions.emplace(set["track_id"].get<std::string>(), ex).second, "duplicate excluded track");
        }
    }
    if (t.contains("seat_spots")) {
        const auto &sets = t["seat_spots"];
        need(sets.is_array() && !sets.empty() && sets.size() <= AP_CONTENT_MAX_PACKAGES,
             "seat spots must be a nonempty list");
        for (const auto &set : sets) {
            fields(set, {"track_id", "picked"});
            need(set["track_id"].is_string() && set["picked"].is_array() && !set["picked"].empty()
                 && set["picked"].size() <= AP_NAMED_ITEM_BOX_SLOTS, "a seat spot set needs a track and picked numbers");
            std::vector<int> picked;
            for (const auto &value : set["picked"]) {
                const int n = number(value, 1, AP_NAMED_ITEM_BOX_SLOTS);
                need(picked.empty() || n > picked.back(), "seat spot numbers must be strictly increasing");
                picked.push_back(n);
            }
            need(out.seat_spot_sets.emplace(set["track_id"].get<std::string>(), std::move(picked)).second,
                 "duplicate fallback seat spot set");
        }
    }
    if (!t.contains("spot_sets")) return;
    const J &sets = t["spot_sets"];
    need(sets.is_array() && !sets.empty() && sets.size() <= 160, "item_boxes.spot_sets must be a nonempty list");
    for (const auto &set : sets) {
        need(set.is_object() && set.contains("track_id") && set.contains("file_sha256") && set.contains("pool") &&
             set.contains("picked") && set.size() == (set.contains("lev_sha256") ? 5u : 4u),
             "a box spot set holds track_id, file_sha256, pool, picked and a custom track's lev_sha256");
        need(set["track_id"].is_string() && set["file_sha256"].is_string() && lower_hex(set["file_sha256"].get<std::string>(), 64),
             "a box spot set names its track and spot file digest");
        State::SpotSet spots;
        spots.pool = number(set["pool"], 0, AP_BOX_SPOT_MAX_NUMBER);
        spots.file_sha256 = set["file_sha256"].get<std::string>();
        need(set["picked"].is_array(), "box spot picks must be a list");
        for (const auto &n : set["picked"]) spots.picked.push_back(number(n, 1, AP_BOX_SPOT_MAX_NUMBER));
        const bool full = AP_BoxSpot_PickShapeCount(spots.pool, spots.picked.data(), (int)spots.picked.size(),
                                                    out.item_boxes.box_count) != 0;
        // WF1: spots that stand on filled weapon crates are fallback seats,
        // at most 15; checked against the fill once the positions are read.
        spots.capped = !full && out.item_boxes.box_count > AP_BOX_SPOT_PICK && spots.pool > AP_BOX_SPOT_PICK &&
                       AP_BoxSpot_PickShapeCount(spots.pool, spots.picked.data(), (int)spots.picked.size(),
                                                 AP_BOX_SPOT_PICK) != 0;
        need(full || spots.capped, "box spot picks disagree with box_count or the pool");
        if (set.contains("lev_sha256")) {
            need(set["lev_sha256"].is_string() && lower_hex(set["lev_sha256"].get<std::string>(), 64), "a box spot LEV pin is a SHA-256");
            spots.lev_sha256 = set["lev_sha256"].get<std::string>();
        }
        need(out.spot_sets.emplace(set["track_id"].get<std::string>(), spots).second, "two box spot sets for one track");
    }
}
// The seats a custom track's boxes take: min(crates, 15), spread over the
// crate table (ap_box_seat_logic.h computes which).
static void require_reviewed_fallback_exclusions(const J &catalog, const char *lev, const ctr_content_pad &pad)
{
    if (!catalog.contains(lev)) return;
    std::vector<const J *> weapons;
    bool has_new_exclusions = false;
    for (const auto &rule : catalog.at(lev)) {
        if (rule.value("family", std::string("weapon_crate")) != "weapon_crate") continue;
        const int since = rule.value("sanity_since", 1);
        if (since > 2) continue;
        weapons.push_back(&rule);
        has_new_exclusions = has_new_exclusions || since == 2;
    }
    if (!has_new_exclusions) return;
    need((size_t)pad.box_excluded_count == weapons.size(), "missing reviewed fallback exclusions");
    for (size_t i = 0; i < weapons.size(); ++i) {
        const J &rule = *weapons[i];
        need(rule.at("ordinal") == pad.box_excluded[i], "mismatched reviewed fallback exclusion ordinal");
        for (int axis = 0; axis < 3; ++axis)
            need(rule.at("pos")[axis] == pad.box_excluded_pos[i][axis], "mismatched reviewed fallback exclusion position");
    }
}

static int box_seats(int crates) {
    return crates <= 0 ? 0 : crates < AP_NAMED_ITEM_BOX_SLOTS ? crates : AP_NAMED_ITEM_BOX_SLOTS;
}
static void global_settings(const J &t, State &out) {
    need(t.is_object() && !t.empty() && t.size() <= 2, "global_checks must be a nonempty record");
    for (auto it = t.begin(); it != t.end(); ++it) {
        need(it.key() == "itemsanity" || it.key() == "hit_character", "unknown global_checks field");
        need(it.value().is_boolean() && it.value().get<bool>(), "global_checks entries must be true when present");
    }
    out.itemsanity = t.contains("itemsanity");
    out.hit = t.contains("hit_character");
}
// The 11 Itemsanity weapon items (35010095..105), one ledger row each.
static const int64_t kWeaponFirst = 35010095, kWeaponCount = 11;
static unsigned record_caps(const State &out, const ctr_content_pad &pad) {
    return pad.package_index >= 0 ? out.packages[pad.package_index].capabilities : 0u;
}
static J route_record(const std::string &entry, const char *mode, const std::string &pad, const char *award) {
    return J{{"entry_id", entry}, {"mode", mode}, {"leg_id", nullptr}, {"encounter_id", nullptr}, {"own_pad_id", pad}, {"award", award}};
}
// The four ordinary garages' frozen Boss Race checks and opponents, then N.
// Oxide's two challenges (apworld content_bosses.GARAGES and EVENTS).
static const int64_t kBossCodes[6] = {35011100, 35011101, 35011102, 35011103, 35011104, 35011105};
static const char *const kBossNames[6] = {"Ripper Roo Garage: Boss Race", "Papu Papu Garage: Boss Race",
                                          "Komodo Joe Garage: Boss Race", "Pinstripe Garage: Boss Race",
                                          "N. Oxide Garage: N. Oxide's Challenge",
                                          "N. Oxide Garage: N. Oxide's Final Challenge"};
static const int kBossOpponents[6] = {10, 9, 11, 8, 15, 15};
// Boss garages (#133 PR 6): the `bosses` record (apworld content_bosses
// RECORD_KEYS). oxide_goal 0 none, 1 any_percent, 2 101_percent, 3 disabled;
// the Final Challenge relic mode 0..4 (4 total_relics) and its resolved count;
// the Oxide 1 skip only with 101_percent; repeats only with track_shuffle.
static void boss_settings(const J &b, ctr_content_bosses &out) {
    // J11: the opponent and kit keys come together, present exactly when the
    // seed draws an opponent or a kit or composes N. Oxide's profile.
    out.extended = b.is_object() && b.contains("opponent_shuffle") ? 1 : 0;
    // The chaos Final Challenge: one optional key, true when present.
    out.final_chaos = b.is_object() && b.contains("final_chaos") ? 1 : 0;
    out.final_record = b.is_object() && b.contains("final") ? 1 : 0;
    J base = b;
    if (out.final_record) {
        need(!out.final_chaos, "bosses.final replaces bosses.final_chaos");
        base.erase("final");
    }
    if (out.final_chaos) {
        need(b["final_chaos"].is_boolean() && b["final_chaos"].get<bool>(), "bosses.final_chaos is true when present");
        base.erase("final_chaos");
    }
    if (out.extended)
        fields(base, {"oxide_goal", "bosses_required", "oxide_1_optional", "oxide_final_unlock", "oxide_final_count", "track_shuffle",
                      "repeats", "requirement_level", "cups", "opponent_shuffle", "oxide_in_pool", "kit_shuffle", "gauntlet", "kit",
                      "oxide_attack_profile", "track_assignment"});
    else
        fields(base, {"oxide_goal", "bosses_required", "oxide_1_optional", "oxide_final_unlock", "oxide_final_count", "track_shuffle", "repeats", "requirement_level", "cups"});
    out.present = 1;
    // #133 PR 6b: the ordinary garages holding a boss cup, distinct and in order.
    need(b["cups"].is_array() && b["cups"].size() <= 4, "bosses.cups must list ordinary garages");
    int previous = -1;
    for (int g = 0; g < 4; ++g) out.cup[g] = 0;
    for (const auto &g : b["cups"]) {
        const int garage = number(g, 0, 3);
        need(garage > previous, "bosses.cups must be distinct and in order");
        out.cup[garage] = 1;
        previous = garage;
    }
    {
        static const char *const levels[4] = {"standard", "high", "very_high", "chaotic"};
        out.requirement_level = -1;
        if (b["requirement_level"].is_string())
            for (int i = 0; i < 4; ++i) if (b["requirement_level"] == levels[i]) out.requirement_level = i;
        need(out.requirement_level >= 0, "bosses.requirement_level must be standard, high, very_high or chaotic");
    }
    out.oxide_goal = number(b["oxide_goal"], 0, 3);
    need(!out.final_chaos || out.oxide_goal != 3, "bosses.final_chaos needs N. Oxide's races");
    need(!out.final_record || out.oxide_goal != 3, "bosses.final needs N. Oxide's races");
    out.bosses_required = number(b["bosses_required"], 0, 4);
    for (const char *key : {"oxide_1_optional", "track_shuffle", "repeats"})
        need(b[key].is_boolean(), std::string("bosses.") + key + " must be true or false");
    out.oxide_1_optional = b["oxide_1_optional"].get<bool>() ? 1 : 0;
    out.track_shuffle = b["track_shuffle"].get<bool>() ? 1 : 0;
    out.repeats = b["repeats"].get<bool>() ? 1 : 0;
    need(!out.oxide_1_optional || out.oxide_goal == 2, "bosses.oxide_1_optional belongs to oxide_goal 101_percent only");
    need(!out.repeats || out.track_shuffle, "bosses.repeats belongs to track_shuffle only");
    // Decision 7 (2026-10-28): boss encounters never repeat. The field stays on
    // the wire, always false (apworld content_bosses.check_record).
    need(!out.repeats, "bosses.repeats must be false: boss encounters never repeat");
    out.final_unlock = number(b["oxide_final_unlock"], 0, 4);
    out.final_count = number(b["oxide_final_count"], 0, out.final_unlock == 4 ? 54 : 18); // A4-79: 0 asks no relic
    need(out.oxide_goal != 3 || (out.final_unlock == 0 && out.final_count == 18),
         "bosses.oxide_final_unlock and oxide_final_count keep their defaults when Oxide is disabled");
    for (int g = 0; g < 4; ++g) out.opponent[g] = kBossOpponents[g];
    out.final_opponent = out.oxide_goal == 3 ? -1 : kOxide;
    out.kit_intensity = 1; // standard: N. Oxide's profile without the kit switch
    out.loss_easing = 1;
    if (!out.extended) return;
    for (const char *key : {"opponent_shuffle", "oxide_in_pool", "kit_shuffle", "gauntlet"})
        need(b[key].is_boolean(), std::string("bosses.") + key + " must be true or false");
    out.opponent_shuffle = b["opponent_shuffle"].get<bool>() ? 1 : 0;
    out.oxide_in_pool = b["oxide_in_pool"].get<bool>() ? 1 : 0;
    out.kit_shuffle = b["kit_shuffle"].get<bool>() ? 1 : 0;
    out.gauntlet = b["gauntlet"].get<bool>() ? 1 : 0;
    need(!out.gauntlet || out.kit_shuffle, "bosses.gauntlet needs kit_shuffle");
    need(b["oxide_attack_profile"] == "retail" || b["oxide_attack_profile"] == "all_compatible",
         "bosses.oxide_attack_profile must be retail or all_compatible");
    out.oxide_profile_all = b["oxide_attack_profile"] == "all_compatible" ? 1 : 0;
    need(b["track_assignment"] == "character_home_track" || b["track_assignment"] == "independent_track",
         "bosses.track_assignment must be character_home_track or independent_track");
    out.home_venues = b["track_assignment"] == "character_home_track" ? 1 : 0;
    need(out.opponent_shuffle || out.kit_shuffle || out.oxide_profile_all,
         "bosses opponent and kit keys without opponent_shuffle, kit_shuffle or oxide_attack_profile all_compatible");
    need(!out.oxide_in_pool || out.opponent_shuffle, "bosses.oxide_in_pool needs opponent_shuffle");
    need(!out.home_venues || (out.track_shuffle && out.opponent_shuffle),
         "bosses.track_assignment character_home_track needs track_shuffle and opponent_shuffle");
    const J &kit = b["kit"];
    if (out.kit_shuffle) {
        fields(kit, {"assignment", "intensity", "loss_easing"});
        static const char *const intensities[4] = {"relaxed", "standard", "intense", "mayhem"};
        out.kit_intensity = -1;
        for (int i = 0; i < 4; ++i) if (kit["intensity"] == intensities[i]) out.kit_intensity = i;
        need(out.kit_intensity >= 0, "bosses.kit.intensity must be relaxed, standard, intense or mayhem");
        need(kit["assignment"] == "mixed_loadouts" || kit["assignment"] == "signature_profiles",
             "bosses.kit.assignment must be mixed_loadouts or signature_profiles");
        out.kit_assignment = kit["assignment"] == "signature_profiles" ? 1 : 0;
        need(kit["loss_easing"].is_boolean(), "bosses.kit.loss_easing must be true or false");
        out.loss_easing = kit["loss_easing"].get<bool>() ? 1 : 0;
    } else
        need(kit.is_null(), "bosses.kit is null without kit_shuffle");
}
// J11 (decisions 7 and 9): the composed kits a content plan's boss races
// carry, checked as the ordinary version 2 record is (certified rows, the
// garage's retail segment starts mapped onto the venue, at least one attack,
// super engine only on N. Oxide's record) and further against the apworld's
// tables (worlds/ctr/boss_encounters.py FAMILY_VARIANTS, SIGNATURES,
// INTENSITY): every cooldown is a row's base cooldown scaled by the kit's
// intensity, a mixed loadout uses two to four garage families, a signature
// profile is one retail garage schedule, N. Oxide's profile one to six
// families. Each row: weapon, throw, path, juice, base cooldown, family.
struct KitVariant { int weapon, throw_flag, path, juice, cooldown, family; };
static const int kSuperEngineFamily = 10;
static const KitVariant kKitVariants[] = {
    {0x03, 3, 0, 0, 0x0F, 0}, {0x64, 2, 0, 2, 0x11, 0},  // tnt
    {0x66, 2, 1, 2, 0x0C, 1}, {0x04, 2, 1, 1, 0x0C, 1},  // potion
    {0x01, 3, 1, 0, 0x0F, 2}, {0x01, 3, 1, 0, 0x0C, 2},  // bomb
    {0x02, 3, 1, 0, 0x0F, 3},                            // missile
    {0x00, 3, 1, 0, 0x0C, 4}, {0x06, 3, 1, 0, 0x0C, 5}, {0x07, 3, 1, 0, 0x0C, 6}, {0x08, 3, 1, 0, 0x0C, 7},
    {0x09, 2, 1, 0, 0x0C, 8}, {0x0C, 3, 1, 0, 0x0C, 9}, {0x0C, 3, 1, 1, 0x0C, 9},
    {0x0D, 3, 1, 0, 0x0C, kSuperEngineFamily},           // N. Oxide's final record only
};
static const KitVariant kKitSignatures[4][AP_BOSS_VENUE_SEGMENTS] = {
    {{0x03, 3, 0, 0, 0x0F, 0}, {0x03, 3, 0, 0, 0x0F, 0}, {0x03, 3, 0, 0, 0x0F, 0}, {0x03, 3, 0, 0, 0x0F, 0}, {0x03, 3, 0, 0, 0x0F, 0}},
    {{0x66, 2, 1, 2, 0x0C, 1}, {0x0F, 2, 1, 2, 0x0C, -1}, {0x66, 2, 1, 2, 0x0C, 1}, {0x0F, 2, 1, 2, 0x0C, -1}, {0x66, 2, 1, 2, 0x0C, 1}},
    {{0x64, 2, 0, 2, 0x11, 0}, {0x64, 2, 0, 2, 0x11, 0}, {0x0F, 2, 0, 2, 0x11, -1}, {0x64, 2, 0, 2, 0x11, 0}, {0x64, 2, 0, 2, 0x11, 0}},
    {{0x01, 3, 1, 0, 0x0F, 2}, {0x01, 3, 1, 0, 0x0F, 2}, {0x0F, 3, 1, 0, 0x0F, -1}, {0x01, 3, 1, 0, 0x0F, 2}, {0x01, 3, 1, 0, 0x0F, 2}},
};
static bool finale_seats(const J &fin, int racer) {
    return fin.is_object() && fin.contains("rivals") && fin["rivals"].is_array() &&
           std::find(fin["rivals"].begin(), fin["rivals"].end(), J(racer)) != fin["rivals"].end();
}
static int kit_cooldown(int base, int intensity) {
    static const int num[4] = {3, 1, 3, 1}, den[4] = {2, 1, 4, 2};
    return std::max(AP_BOSS_KIT_COOLDOWN_MIN, std::min(AP_BOSS_KIT_COOLDOWN_MAX, base * num[intensity] / den[intensity]));
}
static bool kit_row_is(const AP_BossKitSegment &s, const KitVariant &v, int intensity) {
    return s.weapon == v.weapon && s.throwFlag == v.throw_flag && s.pathDisabled == v.path && s.juice == v.juice &&
           s.cooldown == kit_cooldown(v.cooldown, intensity);
}
// `oxide` selects N. Oxide's profile (any family, one to six), else a garage
// kit by the record's assignment.
static void kit_rows(const AP_BossKitSegment *s, int n, const ctr_content_bosses &b, bool oxide) {
    if (!oxide && b.kit_assignment == 1) {
        bool any = false;
        for (const auto &profile : kKitSignatures) {
            bool same = n == AP_BOSS_VENUE_SEGMENTS;
            for (int i = 0; same && i < n; ++i) same = kit_row_is(s[i], profile[i], b.kit_intensity);
            any |= same;
        }
        need(any, "a signature_profiles boss kit is not a retail garage profile at its intensity");
        return;
    }
    unsigned families = 0;
    for (int i = 0; i < n; ++i) {
        int family = -1;
        for (const auto &v : kKitVariants)
            if ((oxide || v.family != kSuperEngineFamily) && kit_row_is(s[i], v, b.kit_intensity)) family = v.family;
        need(family >= 0, "a boss kit row is not a weapon family row with its cooldown scaled by the kit intensity");
        families |= 1u << family;
    }
    int count = 0;
    for (int f = 0; f <= kSuperEngineFamily; ++f) count += (families >> f) & 1u;
    need(oxide ? count >= 1 && count <= 6 : count >= 2 && count <= 4,
         oxide ? "N. Oxide's composed profile uses one to six weapon families" : "a mixed_loadouts boss kit uses two to four weapon families");
}
// Wayfinder B0 (ruled 2026-09-02, apworld boss_encounters.HOME_TRACK): every
// racer's home track by engine character id, as an engine LevelID.
static const int kRacerHomeLevel[16] = {3, 10, 15, 14, 11, 0, 12, 4, 7, 5, 6, 1, 17, 2, 8, 13};
// One boss race entry's `opponent` record on a plan with the opponent and kit
// keys: encounter k (garage g, 4 for N. Oxide), its venue's restart point
// count for a garage kit. Returns the racer's engine id and fills `kit`.
static int boss_opponent(const J &opp, int k, int g, int points, const ctr_content_bosses &b, size_t customs, AP_BossKitSegment *kit) {
    const bool oxide = g == 4;
    const bool composed = oxide ? b.oxide_profile_all != 0 : b.kit_shuffle != 0;
    if (composed) fields(opp, {"role", "slot", "character_id", "driving_profile", "attack_profile", "schedule"});
    else fields(opp, {"role", "slot", "character_id", "driving_profile", "attack_profile"});
    need(opp["role"] == "opponent" && opp["slot"] == 1 && opp["driving_profile"] == "retail" &&
         opp["attack_profile"] == (composed ? "composed" : "inherited"),
         "boss opponent record is not slot 1, the retail driving profile and the switch's attack profile");
    // 16 and up are the room's own racers, playable or not.
    const int racer = number(opp["character_id"], 0, kOxide + (int)customs);
    if (oxide)
        need(b.oxide_in_pool ? racer != kOxide : racer == kOxide,
             b.oxide_in_pool ? "with oxide_in_pool N. Oxide's races seat a drawn racer other than N. Oxide"
                             : "N. Oxide's races seat N. Oxide without oxide_in_pool");
    else if (!b.opponent_shuffle)
        need(racer == kBossOpponents[k], "a garage seats another racer without opponent_shuffle");
    else
        need(racer != kOxide || b.oxide_in_pool, "a garage seats N. Oxide without oxide_in_pool");
    if (!composed) return racer;
    const int want = oxide ? AP_BOSS_FINAL_SEGMENTS : AP_BOSS_VENUE_SEGMENTS;
    const int n = ap_boss_parse_schedule(opp["schedule"], kit, want);
    need(n == want, "boss kit schedule is not its segment count of six integers each");
    const char *why = oxide ? AP_BossFinalScheduleProblem(kit, n) : AP_BossKitScheduleProblem(kit, n, points);
    need(!why, std::string("boss kit: ") + (why ? why : ""));
    if (!oxide) {
        const int home_last = AP_BOSS_VENUE_RESTART_POINTS[AP_BOSS_VENUE_GARAGE[g].homeLevel] - 1;
        for (int i = 0; i < n; ++i)
            need(kit[i].checkpoint == AP_BossVenueCheckpoint(AP_BOSS_VENUE_GARAGE[g].attack[i], home_last, points - 1),
                 "boss kit checkpoints are not the garage's segment starts mapped onto its venue");
    }
    kit_rows(kit, n, b, oxide);
    return racer;
}
// Vanilla pad requirements (one generator row 3): every pad keeps its original
// requirement on the physical pad, clamped to the seed's base items, and with
// any stage 2 in the plan every pad with several races asks Keys from the
// physical pad's hub (apworld content_requirements.vanilla_requirements).
static void vanilla_pads(const State &out)
{
    static const struct { int physical, first, last, count; } rows[] = {
        {3, 0, 0, 0}, {6, 0, 0, 0}, {9, 0, 0, 1}, {8, 0, 0, 3}, {14, 0, 0, 4}, {4, 0, 0, 4}, {5, 0, 0, 6}, {0, 0, 0, 7},
        {2, 0, 0, 8}, {1, 0, 0, 9}, {12, 0, 0, 10}, {15, 0, 0, 11}, {7, 0, 0, 14}, {10, 0, 0, 12}, {11, 0, 0, 12},
        {13, 0, 0, 15}, {21, 14, 14, 1}, {19, 14, 14, 2}, {23, 14, 14, 3}, {18, 14, 14, 4}, {16, 1, 1, 10},
        {17, 9, 13, 5}, {100, 4, 4, 4}, {101, 5, 5, 4}, {102, 6, 6, 4}, {103, 7, 7, 4}, {104, 8, 8, 4}};
    bool any_stage2 = false;
    for (const auto &pad : out.pads) any_stage2 = any_stage2 || pad.has_stage2;
    for (const auto &row : rows)
        for (const auto &pad : out.pads) {
            if (pad.physical != row.physical || !pad.occupied) continue;
            // Turbo Track asks one Gem of each colour (row 10i): its supply is
            // the colours the seed has.
            const bool distinct = row.physical == 17;
            unsigned mask = 0;
            long long supply = 0;
            for (int i = row.first; i <= row.last; ++i)
                if (out.items[i].base) { mask |= 1u << i; supply += distinct ? 1 : out.items[i].base; }
            const long long want = std::min<long long>(row.count, supply);
            need(want ? pad.has_rule && pad.rule_mask == mask && pad.rule_count == want && pad.rule_distinct == (distinct ? 1 : 0)
                      : !pad.has_rule,
                 "vanilla stage 1 requirements do not match the physical pads");
            const int keys = pad.physical >= 100 ? 3 : (pad.physical == 16 || pad.physical == 17) ? 2 : pad.keys + 1;
            if (pad.mode_count > 1 && any_stage2)
                need(pad.has_stage2 && pad.stage2_mask == (1u << 14) && pad.stage2_count == std::min<long long>(keys, out.items[14].base),
                     "vanilla stage 2 requirements do not match the physical pads");
        }
}
// The flag ap_seedcfg strips from the envelope before admission.
static bool envelope_spoiler_items = false;
// The envelope's `color_boxes_by_item`, set by parse_content_plan before
// validate(): AP Box Colours exists only when the plan's boxes are coloured.
static bool envelope_box_colours = false;
static const int64_t kWarpPadPreviewItem = 35010204, kApBoxColoursItem = 35010205, kApPickupColoursItem = 35010267;
// `reveal`: when pads show their prizes and boxes their colours, only for what
// `spoiler_items` and `color_boxes_by_item` cannot say together.
static void reveal_settings(const J &t, const std::map<int64_t, int> &packs, bool has_boxes, ctr_content_reveal &out) {
    need(t.is_object(), "reveal must be a mapping");
    fields(t, {"pads", "boxes"});
    const auto word = [](const J &v) {
        return v == "always" ? (int)AP_REVEAL_ALWAYS : v == "after_unlock" ? (int)AP_REVEAL_AFTER_UNLOCK : v == "never" ? (int)AP_REVEAL_NEVER : -1;
    };
    out = ctr_content_reveal{1, word(t["pads"]), word(t["boxes"])};
    need(out.pads >= 0 && out.boxes >= 0, "reveal knows always, after_unlock and never");
    need(out.pads == AP_REVEAL_NEVER || (out.boxes != AP_REVEAL_NEVER && out.boxes != out.pads), "reveal repeats what the older options say");
    need(has_boxes || out.boxes == AP_REVEAL_NEVER, "reveal colours boxes the room does not have");
    need(!has_boxes || envelope_box_colours == (out.boxes != AP_REVEAL_NEVER), "reveal disagrees with color_boxes_by_item");
    const bool pads = out.pads == AP_REVEAL_AFTER_UNLOCK, boxes = out.boxes == AP_REVEAL_AFTER_UNLOCK;
    need(envelope_spoiler_items == (pads || boxes), "reveal disagrees with spoiler_items");
    need((packs.count(kWarpPadPreviewItem) != 0) == pads && (packs.count(kApBoxColoursItem) != 0) == boxes,
         "reveal disagrees with the plan's item_packs");
}
// `hidden`: the places Hidden Mode keeps secret. Only what the room has.
static void hidden_places(const J &t, State &out) {
    need(t.is_object(), "hidden must be a mapping");
    fields(t, {"pads", "legs", "garages"});
    int rows = 0;
    const auto list = [&](const char *name, int high, const auto &mark) {
        need(t[name].is_array(), std::string("hidden.") + name + " must be a list");
        int last = -1;
        for (const J &v : t[name]) {
            const int n = number(v, 0, high);
            need(n > last, std::string("hidden.") + name + " is not in ascending order");
            last = n; ++rows; mark(n);
        }
    };
    const auto pad_of = [&](int n) -> const ctr_content_pad * {
        const auto row = (size_t)n < out.pad_by_physical.size() ? out.pad_by_physical[n] : 0;
        return row && out.pads[row - 1].occupied ? &out.pads[row - 1] : nullptr;
    };
    list("pads", 104, [&](int n) { need(pad_of(n), "hidden.pads names an empty pad"); out.hidden.pad[n] = 1; });
    list("legs", 203, [&](int n) {
        if (n >= 200) { need(out.bosses.cup[n - 200], "hidden.legs names a garage without a boss cup"); out.hidden.garage_leg[n - 200] = 1; return; }
        const ctr_content_pad *pad = pad_of(n);
        need(pad && pad->cup, "hidden.legs names a pad without a cup");
        out.hidden.leg[n] = 1;
    });
    list("garages", 3, [&](int n) { need(out.bosses.present, "hidden.garages without boss garages"); out.hidden.garage[n] = 1; });
    need(rows, "hidden names no place");
    out.hidden.present = 1;
}
static const int64_t kFirstSurfaceItem = 35010021, kLastSurfaceItem = 35010025; // the useful surface items
static const int kPurpleGemCup = 104;     // the Purple Gem Cup's engine LevelID
static const int kOxideStationLevel = 13; // N. Oxide's Challenge, and the Final Challenge's other venue
static const int kCortexVenue = -2;       // the Final Challenge on the bundled Cortex Vortex pair
static const int kCortexRestartPoints = 255; // the bundled Cortex Vortex LEV (#133 PR 6b), re-measured on load
// One item count or one family sum, the price of a garage or a hub gate. A sum
// takes every colour or tier of its family that the pool holds.
struct Price { int type = 0, colour = -1, count = 0; unsigned mask = 0; };
static Price price_of(const J &pred, const std::string &what) {
    need(pred.is_object() && pred.contains("op") && (pred["op"] == "count" || pred["op"] == "sum"),
         what + " requirement is one item count or one family sum");
    Price price;
    if (pred["op"] == "count") {
        fields(pred, {"op", "item", "count"});
        const int item = number(pred["item"], 35010000, 35010014) - 35010000;
        price.mask = 1u << item;
        if (item == 0) price.type = 1;
        else if (item <= 3) { price.type = 4; price.colour = item - 1; }
        else if (item <= 8) { price.type = 3; price.colour = item - 4; }
        else if (item <= 13) { price.type = 5; price.colour = item - 9; }
        else price.type = 2;
    } else {
        fields(pred, {"op", "items", "count"});
        static const int families[3][3] = {{1, 3, 7}, {4, 8, 6}, {9, 13, 8}}; // first, last, ctr_req Any type
        need(pred["items"].is_array() && pred["items"].size() >= 2, what + " sum names at least two items");
        for (const auto &row : pred["items"]) price.mask |= 1u << (number(row, 35010000, 35010014) - 35010000);
        for (const auto &family : families) {
            const unsigned all = (2u << family[1]) - (1u << family[0]);
            if (!(price.mask & ~all)) price.type = family[2];
        }
        need(price.type != 0, what + " sum requirement items are not of one family");
    }
    price.count = number(pred["count"], 1);
    return price;
}
// Checked once the item ledger is read.
static void check_price(const J &pred, const Price &price, const ctr_content_item *items, const std::string &what) {
    J eligible = J::array();
    long long supply = 0;
    const unsigned family = price.type == 6 ? 0x1f0u : price.type == 7 ? 0xeu : price.type == 8 ? 0x3e00u : price.mask;
    for (int i = 0; i < 15; ++i)
        if (family & (1u << i) && items[i].base) { eligible.push_back(35010000 + i); supply += items[i].base; }
    need(pred["op"] == "count" || pred["items"] == eligible, what + " sum requirement items are not exactly one family's base items");
    need(supply >= 1 && price.count <= supply, what + " asks for more than the base supply");
}
static J all_of(const J &terms) { return terms.size() == 1 ? terms[0] : J{{"op", "all"}, {"terms", terms}}; }
using Table = std::map<std::string, const J *>;
static Table table(const J &rows, size_t maximum) {
    need(rows.is_array() && rows.size() <= maximum, "record array exceeds profile bounds");
    Table result;
    for (const auto &row : rows) {
        const auto id = text(row.at("id"));
        need(result.emplace(id, &row).second, "duplicate record identity: " + id);
    }
    return result;
}
// New rooms separate physical pickup awards from repeatable fill routes.
// Absence preserves the original room's expected locations and logic.
static bool has_feature(const J &p, const char *feature) {
    const auto &features = p.at("required_features");
    return std::find(features.begin(), features.end(), J(feature)) != features.end();
}
static bool repeatable_pickups(const J &p) {
    return has_feature(p, "repeatable_pickups_v1");
}
static constexpr char kCarriedRulings[] = "carried_track_rulings_v1";
static constexpr int kTrackRulingVersion = 9;
// These exact patch copies share the registry key, but keep their own pickups.
static constexpr const char *kCocoPatchPins[] = {
    "af764b90d10fa952aac4502c89c5f0466dd4afdbaee7c3a65279624dfeb18aa2", // St. Patrick 55
    "65ab90d0024aae57ac09f23932f7bf46e5b6b4640a4fb5d16a214a36063a15a8", // 30th Anniversary 169
};
static constexpr char kCountryPickupPin[] = "9fa73436daaf91434ede1d6fb036a8e6dff225c55533cc0be5723d229b5e53bd";
static constexpr char kToastyPickupPin[] = "2b18c6305d3cfe591e979eabe42e7815fe475479d49f59d5b7b50b06f701ac5d";
static constexpr char kToastyLegacyRacePin[] = "8403e3f99ff4927accd15d6bb413181883316d2f1902b9e14bf2ab4eb3b1f0fa";
static constexpr char kToastyTT1Spots[] = "7ec8ccf602c6d6dce8f6fd7fec6d051f3b4ff4867f31276dc66f8ca9b3081785";
static constexpr char kToastyTT2Spots[] = "73c10c189029687da94c6869ad7321c2f2e2213a996545fc5ac82a3e5a8f5a4c";
static constexpr char kToastySharedSpots[] = "b6ef05683ac0a8ecb90c5d9112e220953b1db57e30e16e5084228b61833a8014";

static bool toasty_ledge(int number) {
    return (number >= 32 && number <= 35) || (number >= 38 && number <= 46);
}

// Each spot is physically present on both files used by a merged-mode check.
// The two reviewed LEVs below omit nine pickups that overlap track objects.
static std::set<int> toasty_spot_pool(const std::string &race_pin, const char *relic_pin,
                                      bool shared_catalog, bool ledges) {
    static const std::set<std::string> original_pins{kToastyPickupPin, kToastyLegacyRacePin};
    static const std::set<std::string> extra_full_pins{
        "c62b6b949ab505a1f579ebe0124b1d0d291edfa2b9b6a2367c156cc637cdf4cc",
        "db74f5ae84d1b57cef68fde1af498b799e8c0bc04262a7fefdfe47c4f5ea181e",
        "fcda4022f54a8c70686848f18d6d20f62ab1ba9abb72c783ea92beb21d399502"};
    static const std::set<std::string> partial_pins{
        "2afae9c7380253cbe60a649174883a87bbbe07172ef358df21bf733b74e1b5b1",
        "3dbc4fdc3444495d785b952cf66e1e08e874e522a4e81fb8aafbed9f75ad29a3"};
    static const std::set<int> overlapping{2, 5, 6, 7, 24, 25, 30, 37, 47};
    const auto reviewed = [&](const std::string &pin) {
        return original_pins.count(pin) || (shared_catalog && (extra_full_pins.count(pin) || partial_pins.count(pin)));
    };
    need(reviewed(race_pin), "Toasty Terrace box catalog does not cover this track");
    // TT1/TT2 rooms predate intersection of the race and relic catalogs.
    if (shared_catalog && relic_pin && !reviewed(relic_pin)) return {};
    const bool partial = partial_pins.count(race_pin) || (shared_catalog && relic_pin && partial_pins.count(relic_pin));
    std::set<int> pool;
    for (int n = 1; n <= 49; ++n) {
        if (n != 4 && (ledges || !toasty_ledge(n)) && (!partial || !overlapping.count(n)))
            pool.insert(n);
    }
    return pool;
}
static constexpr char kRoyalPickupPin[] = "fca9e96a57c850e68e0226382645b4d6df5b4e7ebeb61459269ec2427ffab96b";
static constexpr char kGreenHillPickupPin[] = "50250966e9b31d13b140aaafa9433ffce19269898a0850edd0a1e8cf1207c760";

static const J &content_registry() {
    static const J registry = J::parse(kContentRegistryJSON);
    return registry;
}

static bool is_pickup_ruling_pin(const std::string &pin) {
    return pin == kCountryPickupPin || pin == kToastyPickupPin || pin == kRoyalPickupPin || pin == kGreenHillPickupPin;
}

static const J *inherited_ruling_history(const State &out, const J &pkg, const std::string &lev) {
    const auto history = out.track_ruling_sources.find(text(pkg.at("id")));
    if (history == out.track_ruling_sources.end() || history->second.empty()) return nullptr;
    for (const auto &review : history->second)
        if (review.at("lev_sha256") == lev && review.at("revision") == pkg.at("revision")) return nullptr;
    return &history->second;
}

template<class HasRuling>
static std::string ruling_pin(const State &out, const J &pkg, const std::string &lev, HasRuling has_ruling) {
    const auto *history = inherited_ruling_history(out, pkg, lev);
    if (!history) return lev;
    for (const auto &review : *history) {
        const auto &pin = review.at("lev_sha256").get_ref<const std::string &>();
        if (has_ruling(pin)) return pin;
    }
    return {};
}

template<class HasRuling>
static std::pair<std::string, std::string> scoped_ruling(const State &out, const J &pkg, const std::string &lev,
                                                        HasRuling has_ruling) {
    const auto *history = inherited_ruling_history(out, pkg, lev);
    if (!history) return {text(pkg.at("revision")), lev};
    for (const auto &review : *history) {
        const auto ref = std::make_pair(text(review.at("revision")), text(review.at("lev_sha256")));
        if (has_ruling(ref.first, ref.second)) return ref;
    }
    return {};
}

static const J *reviewed_pickup_counts(const State &out, const J &pkg, const std::string &lev) {
    if (!out.track_pickup_limits || !inherited_ruling_history(out, pkg, lev))
        return nullptr;
    const auto &registry = content_registry();
    const auto &sanity = registry.at("sanity");
    const auto &counts = registry.at("pickup_ruling_counts");
    const auto source = ruling_pin(out, pkg, lev, [&](const std::string &pin) {
        return sanity.contains(pin) || counts.contains(pin);
    });
    if (sanity.contains(source)) return &sanity.at(source).at("counts");
    return counts.contains(source) ? &counts.at(source) : nullptr;
}

static void read_track_ruling_sources(const J &sources, const Table &packages, State &out) {
    if (sources.contains("pickup_limits")) {
        fields(sources, {"version", "packages", "pickup_limits"});
        need(sources["pickup_limits"] == J(true), "pickup limits must be true when present");
        out.track_pickup_limits = true;
    } else {
        fields(sources, {"version", "packages"});
    }
    out.track_ruling_version = number(sources.at("version"), 1, kTrackRulingVersion);
    const auto &rows = sources.at("packages");
    need(rows.is_array() && !rows.empty() && rows.size() == packages.size(), "missing track ruling source packages");
    const auto &reviews = content_registry().at("track_ruling_revisions");
    std::string previous_id;
    for (const auto &row : rows) {
        fields(row, {"package_id", "reviews"});
        const std::string id = text(row.at("package_id"));
        need(previous_id < id && packages.count(id), "unknown or unordered source package");
        previous_id = id;
        const J &pkg = *packages.at(id);
        const std::string content = text(pkg.at("content_id"));
        const auto &refs = row.at("reviews");
        need(refs.is_array() && refs.size() <= 128, "invalid ruling review history");
        J known = J::array();
        const bool isolated = out.track_ruling_version >= 4 && content == "coco-park-2025" &&
            std::any_of(pkg.at("files").begin(), pkg.at("files").end(), [](const J &file) {
                return file.at("role") == "lev" && (file.at("sha256") == kCocoPatchPins[0] ||
                                                    file.at("sha256") == kCocoPatchPins[1]);
            });
        if (!isolated && reviews.contains(content))
            for (const auto &review : reviews.at(content))
                if (review.size() == 2 || review.at(2).get<int>() <= out.track_ruling_version)
                    known.push_back({{"revision", review[1]}, {"lev_sha256", review[0]}});
        need(refs == known, "incomplete or invalid ruling review history");
        out.track_ruling_sources.emplace(id, refs);
    }
}
static constexpr char kTiziMaskFeature[] = "tizi_mask_v1";
static std::set<std::string> tizi_mask_tracks(const J &p) {
    std::set<std::string> packages, tracks;
    for (const auto &pkg : p.at("packages")) {
        std::string lev, vrm;
        for (const auto &file : pkg.at("files")) {
            if (file.at("role") == "lev") lev = text(file.at("sha256"));
            else if (file.at("role") == "vrm") vrm = text(file.at("sha256"));
        }
        if (CustomTrack_IsTiziMadness(lev.c_str(), vrm.c_str())) packages.insert(text(pkg.at("id")));
    }
    if (!packages.empty())
        for (const auto &track : p.at("tracks"))
            if (packages.count(track.value("package_id", ""))) tracks.insert(text(track.at("id")));
    return tracks;
}
static bool repeatable_pickup_route(const J &route) {
    return route.at("encounter_id") != "encounter/garage:4/0";
}
// A6-48 (ruling of 2026-11-20): with `final_only_venue_v1` a venue whose only
// allowed route is N. Oxide's Final Challenge gets no lap, Reach 10 Wumpa or
// pickup checks of its own. A pickup's First Challenge route does not count
// (A6-16c), a lap's does. A check with another route keeps its final route.
// Absence preserves the original room's checks.
static constexpr char kFinalOnlyVenueFeature[] = "final_only_venue_v1";
static constexpr char kFinalEncounter[] = "encounter/garage:4/1";
static bool final_only_venue(const J &p) {
    return has_feature(p, kFinalOnlyVenueFeature);
}
// A route that may keep a pickup check: not the one-shot First Challenge in a
// repeatable-pickup room, and not the Final Challenge in a final-only-venue room.
static bool allowed_pickup_route(const J &p, const J &route) {
    return (!repeatable_pickups(p) || repeatable_pickup_route(route)) &&
           !(final_only_venue(p) && route.at("encounter_id") == kFinalEncounter);
}
static std::set<std::string> repeatable_pickup_tracks(const J &p) {
    const Table entries = table(p.at("entries"), 160);
    std::set<std::string> result;
    auto add = [&](const J &entry) {
        if (entry.contains("legs")) {
            for (const auto &leg : entry.at("legs")) result.insert(text(leg.at("track_id")));
        } else result.insert(text(entry.at("track_id")));
    };
    for (const auto &pad : p.at("pads")) {
        if (pad.at("entry_id").is_null()) continue;
        const J &entry = *entries.at(text(pad.at("entry_id")));
        if (entry.at("kind") == "cup") add(entry);
        else if (entry.at("kind") == "track")
            for (const auto &mode : entry.at("modes"))
                if (mode == "trophy" || mode == "ctr") add(entry);
    }
    const bool skip_first = repeatable_pickups(p), skip_final = final_only_venue(p);
    for (const auto &enc : p.at("encounters"))
        if (!(skip_first && enc.at("id") == "encounter/garage:4/0") && !(skip_final && enc.at("id") == kFinalEncounter))
            add(*entries.at(text(enc.at("entry_id"))));
    return result;
}

#include "ap_content_sanity_impl.hpp"
// The optional lap fields of a Cortex Vortex track record, read and set aside so
// the rest of the record compares as before. `standalone_laps` (A4-13, ruled
// 2026-11-09) is exactly 2: the pad's Trophy Race and CTR Challenge laps.
// `relic_laps` (A4-70, ruled 2026-11-12) is exactly 3: the Relic Race laps when
// they differ from the pad's, and only ever beside `standalone_laps`. Either is
// -1 when absent. A cup leg or a venue raced nowhere else accepts both, inert.
static void cortex_lap_fields(J &held, int &standalone, int &relic) {
    standalone = relic = -1;
    if (held.contains("standalone_laps")) {
        standalone = number(held["standalone_laps"], 2, 2);
        held.erase("standalone_laps");
    }
    if (held.contains("relic_laps")) {
        need(standalone > 0, "relic_laps without standalone_laps");
        relic = number(held["relic_laps"], 3, 3);
        held.erase("relic_laps");
    }
}

static ctr_relic_config relic_box_settings(const J &row) {
    fields(row, {"mode", "behavior", "interval_ms", "min_ms", "max_ms", "seed", "track_balanced", "weights"});
    ctr_relic_config cfg{};
    need(row["mode"] == "static" || row["mode"] == "cycling", "unsupported relic box mode");
    cfg.mode = row["mode"] == "static" ? CTR_RELIC_STATIC : CTR_RELIC_CYCLING;
    const auto &behavior = row["behavior"];
    if (behavior == "staggered") cfg.behavior = CTR_RELIC_STAGGERED;
    else if (behavior == "simultaneous_individual") cfg.behavior = CTR_RELIC_SIMULTANEOUS_INDIVIDUAL;
    else if (behavior == "simultaneous_shared") cfg.behavior = CTR_RELIC_SIMULTANEOUS_SHARED;
    else if (behavior == "random_intervals") cfg.behavior = CTR_RELIC_RANDOM_INTERVALS;
    else need(false, "unknown relic box timing behavior");
    cfg.interval_ms = number(row["interval_ms"], 500, 10000);
    cfg.min_ms = number(row["min_ms"], 500, 10000);
    cfg.max_ms = number(row["max_ms"], cfg.min_ms, 10000);
    need(row["seed"].is_number_integer() && row["seed"] >= 0 && row["seed"].get<uint64_t>() <= UINT32_MAX,
         "invalid relic box seed");
    cfg.seed = row["seed"].get<uint32_t>();
    need(row["track_balanced"].is_boolean(), "invalid relic box balance flag");
    cfg.track_balanced = row["track_balanced"].get<bool>();
    const auto &weights = row["weights"];
    need(weights.is_array() && weights.size() == 21, "expected 21 relic box weights");
    bool available = false;
    for (int i = 0; i < 21; ++i) {
        int w = number(weights[i], cfg.track_balanced ? -1 : 0, 100000);
        cfg.weights[i] = w;
        if (w > 0 || (w == -1 && i >= 11 && i <= 13)) available = true;
    }
    need(available, "no enabled relic box values");
    return cfg;
}

static void validate(const J &p, State &out) {
    size_t nodes = 0, bytes = 0;
    budget(p, 0, nodes, bytes);
    out.canonical = p.dump(); // also validates UTF-8
    need(out.canonical.size() <= 16 * 1024 * 1024, "serialized byte budget exceeded");
    // `track_checks` (#133 PR 3b) is optional: absent when the seed has no
    // podium rungs, Wumpa checks or Lettersanity.
    const bool has_families = p.is_object() && p.contains("track_checks");
    const bool has_relic_boxes = p.is_object() && p.contains("relic_boxes");
    const bool upgrades = p.is_object() && p.contains("progressive_time_crates");
    const bool has_packs = p.is_object() && p.contains("item_packs");
    const bool has_racers = p.is_object() && p.contains("racers");
    const bool has_customs = p.is_object() && p.contains("custom_racers");
    const bool has_skins = p.is_object() && p.contains("skins");
    const bool has_team = p.is_object() && p.contains("racer_team");
    const bool has_capability = p.is_object() && p.contains("capability");
    const bool has_global = p.is_object() && p.contains("global_checks");
    const bool has_boxes = p.is_object() && p.contains("item_boxes");
    const bool has_sanity = p.is_object() && p.contains("sanity");
    const bool has_bosses = p.is_object() && p.contains("bosses"); // #133 PR 6
    // Row 5: `adventure_structure` (ctr_first) and the `wumpa_shop` record.
    const bool has_structure = p.is_object() && p.contains("adventure_structure");
    const bool has_shop = p.is_object() && p.contains("wumpa_shop");
    const bool has_gates = p.is_object() && p.contains("hub_gates");
    const bool own_garages = p.is_object() && p.contains("garage_requirements");
    const bool has_hidden = p.is_object() && p.contains("hidden");
    const bool own_reveal = p.is_object() && p.contains("reveal");
    const bool has_pickup_colours = p.is_object() && p.contains("reveal_pickups");
    const bool allow_chaos = p.is_object() && p.contains("allow_chaos");
    if (allow_chaos) {
        need(p.at("allow_chaos") == true, "allow_chaos must be true when present");
        out.allow_chaos = true;
    }
#ifndef CTR_EXPANDED_AP
    need(!allow_chaos, "allow_chaos needs CTR Expanded");
    need(!has_gates && !own_garages, "drawn hub gates and garage requirements of their own need CTR Expanded");
    need(!has_hidden && !own_reveal && !has_pickup_colours, "Hidden Mode and separate reveal settings need CTR Expanded");
#endif
    // One generator row 6: the client settings, `pad_client_v1`.
    const bool has_pad_client = p.is_object() && p.contains("pad_client");
    // One generator row 3: the pad requirement mode. Declares
    // `pad_requirements_v1`: drawn and vanilla stage 1 records and, on every
    // pad with several races, the first race won rule.
    const bool has_pad_requirements = p.is_object() && p.contains("pad_requirements");
    // One generator row 4: items fixed to their own check. Declares
    // `fixed_items_v1`. The ledger's locked fields are recomputed from it.
    const bool has_fixed = p.is_object() && p.contains("fixed_items");
    const bool has_ruling_sources = p.is_object() && p.contains("track_ruling_sources");
    const bool has_compatibility = p.is_object() && p.contains("room_compatibility");
    need(p.is_object() && p.size() == 11u + (has_families ? 1u : 0u) + (has_packs ? 1u : 0u) + (has_racers ? 1u : 0u) + (has_customs ? 1u : 0u) + (has_team ? 1u : 0u) +
                                         (has_capability ? 1u : 0u) + (has_global ? 1u : 0u) + (has_boxes ? 1u : 0u) +
                                         (has_bosses ? 1u : 0u) + (has_pad_requirements ? 1u : 0u) + (has_fixed ? 1u : 0u) +
                                         (has_structure ? 1u : 0u) + (has_shop ? 1u : 0u) + (has_pad_client ? 1u : 0u) +
                                         (has_sanity ? 1u : 0u) + (has_compatibility ? 1u : 0u) + (has_ruling_sources ? 1u : 0u) +
                                         (has_relic_boxes ? 1u : 0u) + (upgrades ? 1u : 0u) + (has_gates ? 1u : 0u) + (own_garages ? 1u : 0u) +
                                         (has_hidden ? 1u : 0u) + (own_reveal ? 1u : 0u) + (has_pickup_colours ? 1u : 0u) + (has_skins ? 1u : 0u) + (allow_chaos ? 1u : 0u),
         "unsupported or incomplete record fields");
    if (has_compatibility)
        need(p["room_compatibility"].is_number_integer() && p["room_compatibility"] == 1,
             "unsupported room compatibility format");
    if (has_structure) need(p["adventure_structure"] == "ctr_first", "adventure_structure must be ctr_first when present");
    out.ctr_first = has_structure;
    out.pad_client = ctr_content_pad_client{};
    if (has_pad_client) {
        const J &c = p["pad_client"];
        fields(c, {"race_type_selector", "tracker_pad_launch"});
        need(c["race_type_selector"] == "always" || c["race_type_selector"] == "productive",
             "pad_client.race_type_selector must be always or productive");
        need(c["tracker_pad_launch"].is_boolean(), "pad_client.tracker_pad_launch must be true or false");
        out.pad_client.present = 1;
        out.pad_client.race_type_selector = c["race_type_selector"] == "always" ? 1 : 0;
        out.pad_client.tracker_pad_launch = c["tracker_pad_launch"].get<bool>() ? 1 : 0;
    }
    out.wumpa = ctr_content_wumpa{};
    if (has_shop) {
        const J &w = p["wumpa_shop"];
        J shape = w;
        if (w.contains("logic_scale")) {
            number(w["logic_scale"], 25, 400);
            shape.erase("logic_scale");
        }
        fields(shape, {"slots", "prices", "progression", "hints"});
        out.wumpa.shop_slots = number(w["slots"], 1, AP_WUMPA_SHOP_MAX_SLOTS);
        out.wumpa.prices = number(w["prices"], 25, 400);
        need(w["progression"] == "allowed" || w["progression"] == "excluded", "wumpa_shop.progression must be allowed or excluded");
        out.wumpa.excluded = w["progression"] == "excluded" ? 1 : 0;
        need(w["hints"].is_boolean(), "wumpa_shop.hints must be true or false");
        out.wumpa.hints = w["hints"].get<bool>() ? 1 : 0;
    }
    // The Wumpa goal arm (J11) is read with the goal below; its feature name
    // is decided here from the goal tree's shape.
    bool wumpa_goal = false;
    if (p.at("goal").is_object() && p["goal"].contains("op")) {
        const J &g = p["goal"];
        if (g["op"] == "wumpa_banked") wumpa_goal = true;
        else if (g["op"] == "all" && g.contains("terms") && g["terms"].is_array())
            for (const auto &t : g["terms"]) wumpa_goal |= t.is_object() && t.contains("op") && t["op"] == "wumpa_banked";
    }
    for (const char *name : {"version", "required_features", "packages", "tracks", "entries", "pads", "encounters", "requirements", "checks", "items", "goal"})
        need(p.contains(name), std::string("missing field: ") + name);
    need(p.at("version") == 1, "unsupported required content-plan version");
    ctr_content_checks &fam = out.families;
    fam = ctr_content_checks{};
    if (has_families) family_settings(p["track_checks"], fam);
    std::map<int64_t, int> packs = has_packs ? item_packs(p["item_packs"], has_boxes, own_reveal) : std::map<int64_t, int>{};
    // Spoiler Items: the envelope flag agrees with the reveal items, and AP Box
    // Colours exists exactly with coloured AP item boxes, so not with
    // `color_boxes_by_item` false (apworld check_spoiler_envelope).
    if (has_pickup_colours) {
        const J &when = p["reveal_pickups"];
        need(when == "always" || when == "after_unlock", "reveal_pickups must be always or after_unlock when present");
        out.reveal_pickups = when == "always" ? AP_REVEAL_ALWAYS : AP_REVEAL_AFTER_UNLOCK;
    }
    need((packs.count(kApPickupColoursItem) != 0) == (out.reveal_pickups == AP_REVEAL_AFTER_UNLOCK), "item_packs.ap_pickup_colours disagrees with reveal_pickups");
    if (own_reveal) reveal_settings(p["reveal"], packs, has_boxes, out.reveal);
    else {
        need(envelope_spoiler_items == (packs.count(kWarpPadPreviewItem) != 0), "spoiler_items envelope disagrees with the plan's item_packs");
        need((packs.count(kApBoxColoursItem) != 0) == (envelope_spoiler_items && has_boxes && envelope_box_colours),
             "item_packs.ap_box_colours disagrees with the plan's coloured item boxes");
    }
    // Character unlocks (#133 PR 4b): one ledger row per unlock racer.
    if (has_bosses && p["bosses"].is_object() && p["bosses"].contains("final")) {
        const J &fin = p["bosses"]["final"];
        need(fin.is_object() && fin.contains("surprise") && fin["surprise"].is_array() && fin["surprise"].size() <= AP_CONTENT_FINAL_RIVALS,
             "bosses.final.surprise must list racers");
        for (const auto &n : fin["surprise"])
            need(out.surprise.insert(number(n, 0, AP_RACER_MAX - 1)).second, "bosses.final.surprise names a racer twice");
    }
    if (has_customs) custom_racer_settings(p["custom_racers"], out);
    if (has_skins) skin_settings(p["skins"], out);
    need(out.surprise.empty() || *out.surprise.rbegin() < racer_number(out), "bosses.final.surprise names no racer of the room");
    if (has_team) team_settings(p["racer_team"], out);
    std::map<int64_t, int> racer_rows;
    for (const auto &racer : out.custom_racers)
        if (racer.rival_only && !racer.surprise) racer_rows[racer.item + AP_CUSTOM_RACER_ITEM_RIVAL] = 1;
    if (has_racers) {
        racer_settings(p["racers"], out);
        for (int slot = 0; slot < 16 && !out.combined; ++slot)
            if (!racer_excluded(out, kRosterCharacter[slot])) racer_rows[kRacerItemBase + slot] = 1;
        for (int i = AP_CUSTOM_RACER_FIRST; i <= last_racer(out) && !out.combined; ++i)
            if (!racer_excluded(out, i)) racer_rows[out.custom_racers[i - AP_CUSTOM_RACER_FIRST].item + AP_CUSTOM_RACER_ITEM_UNLOCK] = 1;
    }
    // Capability packs (#133 PR 4c): the boost and stat chain rows.
    if (has_capability) capability_settings(p["capability"], out);
    need(!out.combined || out.capability.boost_mode == 2, "combined racer items need Progressive Boost per racer");
    need(out.start_rank.empty() || out.capability.stats_mode, "starting ranks need Progressive Stats");
    auto cap_rows = has_capability ? capability_rows(out) : std::map<int64_t, int>{};
    if (upgrades) {
        const auto &u = p.at("progressive_time_crates");
        fields(u, {"levels", "seed"});
        cap_rows.emplace(35010216, number(u["levels"], 1, 5));
        need(u["seed"].is_number_integer() && u["seed"] >= 0 && u["seed"].get<uint64_t>() <= UINT32_MAX,
             "invalid time crate upgrade seed");
    }
    // Itemsanity and Hit Character (#133 PR 4d): one row per weapon item.
    if (has_global) global_settings(p["global_checks"], out);
    // Item Box Locations (#133 PR 4e): one Shortcut Knowledge tier per plan.
    if (has_boxes) {
        item_box_settings(p["item_boxes"], out);
        need(!out.capability.present || out.capability.shortcut_knowledge == out.item_boxes.shortcut_knowledge,
             "item_boxes.shortcut_knowledge disagrees with capability.shortcut_knowledge");
    }
    std::map<int64_t, int> weapon_rows;
    for (int64_t w = 0; out.itemsanity && w < kWeaponCount; ++w) weapon_rows[kWeaponFirst + w] = 1;
    // Boss garages (#133 PR 6): encounters exist exactly with the `bosses`
    // record; they, their entries, requirements and checks are recomputed below.
    out.bosses = ctr_content_bosses{};
    out.bosses.oxide_goal = 3; out.bosses.final_track = -1;
    for (int g = 0; g < 4; ++g) {
        out.bosses.venues[g] = -1;
        out.bosses.venue_package[g] = -1; out.bosses.venue_cortex[g] = 0; out.bosses.venue_points[g] = 0;
    }
    if (has_bosses) boss_settings(p["bosses"], out.bosses);
    need(p.at("encounters").is_array() && p.at("encounters").empty() == !has_bosses,
         "encounters without the bosses record, or the reverse");
    const J &registry = content_registry();
    const bool carry_rulings = has_feature(p, kCarriedRulings);
    const auto &named_table = named_block_table(registry);
    // Generic room titles reserve stable retail names and names used in this
    // room. A title registered to an unused block after generation is fine.
    std::set<std::string> reserved_titles;
    for (const auto &row : registry["retail"]) reserved_titles.insert(fold(row["name"].get<std::string>()));
    reserved_titles.insert(fold(registry["cortex_vortex"]["name"].get<std::string>()));
    const auto packages = table(p.at("packages"), AP_CONTENT_MAX_PACKAGES);
    need(carry_rulings == has_ruling_sources, "inconsistent carried track ruling feature");
    if (has_ruling_sources) read_track_ruling_sources(p.at("track_ruling_sources"), packages, out);
    // Cups (#133 PR 5) add tracks raced only as legs.
    const auto tracks = table(p.at("tracks"), AP_CONTENT_MAX_TRACKS);
    for (const auto &row : tracks) {
        const J &track = *row.second;
        if (track.contains("named_block") && track.contains("room_title"))
            reserved_titles.insert(fold(text(track["room_title"], false)));
    }
    std::map<std::string, std::string> generic_titles;
    const auto check_generic_title = [&](const std::string &title, const std::string &track_id) {
        const std::string key = fold(title);
        need(!reserved_titles.count(key), "generic-slot room title takes a retail or named track's name");
        const auto found = generic_titles.emplace(key, track_id).first;
        need(found->second == track_id, "two custom tracks share a room title");
    };
    const auto entries = table(p.at("entries"), 33); // 27 pads and six boss encounters
    const auto pads = table(p.at("pads"), 32);
    const auto requirements = table(p.at("requirements"), 75); // 5 hub, 5 drawn hub gates, 27 manual or stage-1, 27 stage-2, 6 boss
    enum { PAD_REQ_VANILLA, PAD_REQ_RANDOM, PAD_REQ_NO_FOUR_KEYS };
    int pad_mode = PAD_REQ_RANDOM;
    if (has_pad_requirements) {
        const J &record = p["pad_requirements"];
        need(record.is_object(), "pad_requirements must be a mapping");
        fields(record, {"mode"});
        pad_mode = record["mode"] == "vanilla" ? PAD_REQ_VANILLA : record["mode"] == "randomized" ? PAD_REQ_RANDOM :
                   record["mode"] == "random_without_4_keys" ? PAD_REQ_NO_FOUR_KEYS : -1;
        need(pad_mode >= 0, "pad_requirements.mode is unknown");
    }
    // `garage_requirements` only where the garages do not follow the pads.
    int garage_mode = pad_mode;
    if (own_garages) {
        const J &mode = p["garage_requirements"];
        need(has_pad_requirements && (mode == "vanilla" || mode == "randomized") && (mode == "vanilla") != (pad_mode == PAD_REQ_VANILLA),
             "garage_requirements must differ from the pads' mode");
        garage_mode = mode == "vanilla" ? PAD_REQ_VANILLA : PAD_REQ_RANDOM;
    }
    // Drawn hub gates: a price for each, and one record per way in.
    static const char *gate_names[AP_GATE_COUNT] = {"valley", "glacier", "citadel", "cups"};
    const auto way_in = [&](int hub, int physical, bool oxide) -> std::string {
        const unsigned route = AP_GateRoute(hub - 25, physical);
        return oxide ? "hub:oxide" : route == AP_GATE_VALLEY ? "hub:valley" : route == AP_GATE_GLACIER ? "hub:glacier" :
               route & AP_GATE_CITADEL ? "hub:citadel" : route & AP_GATE_CUPS ? "hub:cups" : "free";
    };
    if (has_gates) {
        const J &g = p["hub_gates"];
        need(g.is_object(), "hub_gates must be a mapping");
        fields(g, {"valley", "glacier", "citadel", "cups"});
        out.gates.present = 1;
        for (int i = 0; i < AP_GATE_COUNT; ++i) {
            const Price price = price_of(g[gate_names[i]], std::string("hub gate ") + gate_names[i]);
            need(price.type != 2 || price.count <= 3, "a hub gate asks at most three Keys");
            out.gates.gate[i] = AP_HubGate{price.mask, price.count};
        }
        const J four = J{{"op", "count"}, {"item", 35010014}, {"count", 4}};
        const std::map<std::string, J> ways = {
            {"hub:valley", g["valley"]}, {"hub:glacier", g["glacier"]},
            {"hub:citadel", all_of(J::array({g["glacier"], g["citadel"]}))},
            {"hub:cups", all_of(J::array({g["valley"], g["cups"]}))},
            {"hub:oxide", all_of(J::array({g["valley"], four}))}};
        for (const auto &way : ways)
            need(requirements.count(way.first) && *requirements.at(way.first) == J{{"id", way.first}, {"predicate", way.second}},
                 "hub gate record does not match its price: " + way.first);
    }
    const size_t gate_requirements = has_gates ? 5 : 0;
    bool fixed_keys = false, fixed_gems = false, fixed_filler = false;
    if (has_fixed) {
        const J &record = p["fixed_items"];
        need(record.is_object() && !record.empty(), "fixed_items must be a nonempty mapping");
        for (const auto &item : record.items())
            need((item.key() == "keys" || item.key() == "gems" || item.key() == "oxide_1_filler") && item.value() == true,
                 "fixed_items holds keys, gems and oxide_1_filler, true when present");
        fixed_keys = record.contains("keys"); fixed_gems = record.contains("gems"); fixed_filler = record.contains("oxide_1_filler");
    }
    need(pads.size() == 32 && requirements.size() >= 5, "physical pad or requirement registry mismatch");
    // Manual pad requirements (#463): every record beyond the five physical hub
    // ones must be `manual:<physical>`, is checked against the item ledger
    // below, and is the only gate its own pad may reference. The feature name is
    // required exactly when such a record exists, so a client without this
    // evaluator never reads a Key-only plan by mistake.
    // Second-stage records (#133 PR 3) are `stage2:<physical>`: the shared
    // gate of a pad's later modes, parsed and checked exactly like a manual rule.
    // Drawn and vanilla stage 1 records (one generator row 3) are
    // `stage1:<physical>`, the same shape as a manual rule; a pad holds one or
    // the other, so gate_ids is the pad's one stage 1 record.
    std::map<int, std::string> manual_ids, stage1_ids, stage2_ids;
    size_t boss_requirements = 0; // `boss:<g>`, `oxide:first`, `oxide:final` (#133 PR 6), checked below
    for (const auto &pair : requirements) {
        if (pair.first == "free" || pair.first.rfind("keys:", 0) == 0) continue;
        if (has_gates && pair.first.rfind("hub:", 0) == 0) continue; // checked above, counted below
        if (pair.first == "boss:0" || pair.first == "boss:1" || pair.first == "boss:2" || pair.first == "boss:3" ||
            pair.first == "oxide:first" || pair.first == "oxide:final") { ++boss_requirements; continue; }
        const bool later = pair.first.rfind("stage2:", 0) == 0;
        const bool drawn = pair.first.rfind("stage1:", 0) == 0;
        const size_t prefix = 7; // "manual:", "stage1:" and "stage2:" have the same length
        need((later || drawn || pair.first.rfind("manual:", 0) == 0) && pair.first.size() > prefix && pair.first.size() <= prefix + 3, "unknown requirement record: " + pair.first);
        const std::string digits = pair.first.substr(prefix);
        need(std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }) && (digits.size() == 1 || digits[0] != '0'), "malformed pad requirement id");
        need((later ? stage2_ids : drawn ? stage1_ids : manual_ids).emplace(std::stoi(digits), pair.first).second, "duplicate pad requirement");
    }
    need(requirements.size() == 5 + gate_requirements + manual_ids.size() + stage1_ids.size() + stage2_ids.size() + boss_requirements, "requirement registry mismatch");
    need(has_pad_requirements || stage1_ids.empty(), "a stage 1 record needs the pad_requirements record");
    std::map<int, std::string> gate_ids = stage1_ids;
    for (const auto &pair : manual_ids) need(gate_ids.insert(pair).second, "a manual rule and a drawn requirement on one pad");
    bool arenas=false, arcade=false, pickups=false, modes=false, cups=false, gem_cups=false;
    int relic_races = 0;
    for (const auto &pair : entries) if(pair.second->at("kind")=="crystal") {
        arenas=true; arcade |= AP_ArcadeArenaIndex(number(pair.second->at("arena_id"),18,24))>=0;
    } else if (pair.second->at("kind") == "cup") { cups = true; gem_cups |= pair.first.rfind("entry/gem_cup:", 0) == 0; }
    else if (pair.second->at("kind") != "boss_race" && pair.second->at("kind") != "boss_cup") {
        modes |= pair.second->at("modes") != J::array({"trophy"});
        const J &entry_modes = pair.second->at("modes");
        relic_races += entry_modes.is_array() && std::find(entry_modes.begin(), entry_modes.end(), J("relic")) != entry_modes.end();
    }
    // The relic guard (one generator row 4): with vanilla requirements and Gems
    // fixed, a Relic Race on the physical five-Gem pad holds no tier check. The
    // item counts stay exact, so a tier's checks follow the eligible races.
    std::string guarded_entry;
    if (pad_mode == PAD_REQ_VANILLA && fixed_gems && pads.count("pad:17")) {
        const J &entry_id = pads.at("pad:17")->at("entry_id");
        if (entry_id.is_string() && entries.count(entry_id.get<std::string>())) {
            const J &entry = *entries.at(entry_id.get<std::string>());
            if (entry.at("kind") == "track" && entry.at("modes").is_array() &&
                std::find(entry["modes"].begin(), entry["modes"].end(), J("relic")) != entry["modes"].end())
                guarded_entry = entry_id.get<std::string>();
        }
    }
    const int eligible_races = relic_races - (guarded_entry.empty() ? 0 : 1);
    const J *timed_tiers = has_families && p["track_checks"].contains("relic_time_checks")
        ? &p["track_checks"]["relic_time_checks"] : nullptr;
    // Item ledger facts the feature list needs before the ledger is read: the
    // five surface items (one generator row 2) and each relic tier's copies.
    bool surface_rows = false, relic_cut = false;
    int64_t relic_supply[3] = {0, 0, 0};
    {
        const J &rows = p.at("items").at("rows");
        need(rows.is_array(), "item ledger rows");
        for (const auto &row : rows) {
            const int64_t code = number(row.at("item"), 1);
            surface_rows |= code >= kSurfaceFirst && code <= kSurfaceLast;
            for (int t = 0; t < 3; ++t)
                if (code == kRelicItems[t]) {
                    relic_supply[t] = (int64_t)number(row.at("base")) + number(row.at("extra"));
                    relic_cut |= std::min<int64_t>(relic_supply[t], eligible_races) < relic_races;
                }
        }
    }
    need(p["checks"].is_array() && p["checks"].size()<=16384,"check array bounds");
    bool plan_laps = false; // #344: lap checks exist for every raced track or none
    for(const auto &check:p["checks"]) { pickups |= check.at("kind")=="crystal_pickup"; plan_laps |= check.at("kind")=="lap"; }
    J features=J::array({"content_plan_v1"});
    if(!manual_ids.empty())features.push_back("manual_pad_requirements_v1");
    if(arenas)features.push_back("crystal_entries_v1");
    if(pickups)features.push_back("crystal_pickups_v1");
    if(arcade)features.push_back("arcade_crystals_v1");
    if(modes)features.push_back("track_modes_v1");
    if(fam.podium)features.push_back("podium_rungs_v1");
    if(fam.wumpa)features.push_back("wumpa_checks_v1");
    if(fam.lettersanity)features.push_back("lettersanity_v1");
    if(fam.relic_perfect)features.push_back("relic_perfect_v1");
    if(has_packs)features.push_back("item_packs_v1");
    for (size_t i = 0; i < out.skins.size(); ++i) packs.emplace(AP_SKIN_ITEM_FIRST + (int64_t)i, 1);
    if(has_racers)features.push_back("character_unlocks_v1");
    if(has_customs)features.push_back("custom_racers_v1");
    if(has_team)features.push_back(out.team.size() > 4 ? "racer_team_v2" : "racer_team_v1");
    if(out.combined)features.push_back("combined_racers_v1");
    if(has_capability)features.push_back("capability_packs_v1");
    const AP_BoostTree &tree = out.capability.tree;
    if(tree.max_slides || tree.slides || tree.blue_fire || tree.fire_tree)features.push_back("boost_tree_v1");
    const int relic_version = has_capability ? p["capability"].value("relic_ranks", 0) : 0;
    if (relic_version) features.push_back(relic_version == 1 ? "relic_ranks_v1" : "relic_ranks_v2");
    if(has_global)features.push_back("global_checks_v1");
    if(has_boxes)features.push_back("item_boxes_v1"); // #133 PR 4e
    if(has_boxes&&p["item_boxes"].is_object()&&p["item_boxes"].contains("spot_sets"))features.push_back("box_spots_v1"); // A3-14
    if(has_boxes&&p["item_boxes"].is_object()&&p["item_boxes"].contains("crate_exclusions"))features.push_back("crate_exclusions_v1");
    if(has_boxes&&p["item_boxes"].is_object()&&p["item_boxes"].contains("box_count"))features.push_back("box_count_v1");
    if(has_boxes&&p["item_boxes"].is_object()&&p["item_boxes"].contains("seat_spots"))features.push_back("seat_spots_v2");
    if(cups)features.push_back("cup_entries_v1");      // #133 PR 5
    if(has_bosses)features.push_back("boss_encounters_v1"); // #133 PR 6
    if(gem_cups)features.push_back("gem_cups_v1");          // one generator row 2
    if(surface_rows)features.push_back("surface_items_v1");
    if(timed_tiers)features.push_back("relic_time_checks_v1");
    else if(relic_cut)features.push_back("relic_tier_checks_v1");
    if(has_pad_requirements)features.push_back("pad_requirements_v1"); // one generator row 3
    if(has_fixed)features.push_back("fixed_items_v1");                 // one generator row 4
    // Row 5, after every earlier feature and in this order.
    if(has_structure)features.push_back("ctr_first_v1");
    if(out.bosses.extended)features.push_back("boss_opponents_v1");
    if(out.bosses.final_chaos)features.push_back("final_chaos_v1");
    if(out.bosses.final_record)features.push_back("final_challenge_v1");
    if(has_sanity) {
        need(p["sanity"].is_object() && p["sanity"].contains("itemboxsanity") && p["sanity"].contains("wumpasanity"), "sanity settings missing");
        if(number(p["sanity"]["itemboxsanity"],0,50))features.push_back("itemboxsanity_v1");
        if(number(p["sanity"]["wumpasanity"],0,3))features.push_back("wumpasanity_v1");
        if(p["sanity"].contains("exclusion_version"))features.push_back("sanity_exclusions_v2");
    }
    if(has_shop)features.push_back("wumpa_shop_v1");
    if(has_shop && p["wumpa_shop"].contains("logic_scale"))features.push_back("wumpa_shop_key_tiers_v1");
    if(wumpa_goal)features.push_back("wumpa_goal_v1");
    if(has_pad_client)features.push_back("pad_client_v1"); // one generator row 6
    if(plan_laps)features.push_back("lap_checks_v1");             // #344
    if (std::any_of(p["tracks"].begin(), p["tracks"].end(), [](const J &track) { return track.contains("letters"); }))
        features.push_back("origin_letters_v1");
    if (std::any_of(p["tracks"].begin(), p["tracks"].end(), [](const J &track) { return track.contains("placed_letters"); }))
        features.push_back("placed_track_letters_v1");
    const bool safe_pickups = repeatable_pickups(p);
    if(safe_pickups) {
        need(has_bosses && out.bosses.oxide_goal != 3 && (has_sanity || fam.wumpa == 2),
             "repeatable pickup feature without Oxide pickup families");
        features.push_back("repeatable_pickups_v1");
    }
    if (std::any_of(p["checks"].begin(), p["checks"].end(),
                    [](const J &check) { return check.contains("boost_with_mask"); }))
        features.push_back("toasty_mask_boost_v1");
    if (has_feature(p, kTiziMaskFeature)) {
        need(p.contains("global_checks") && p.at("global_checks").at("itemsanity") == true &&
             !tizi_mask_tracks(p).empty(), "Tizi Mask feature without a raced Tizi track and Itemsanity");
        features.push_back(kTiziMaskFeature);
    }
    const bool final_only = final_only_venue(p);
    if (final_only) {
        need(has_bosses && out.bosses.oxide_goal != 3, "final-only venue feature without N. Oxide's races");
        features.push_back(kFinalOnlyVenueFeature);
    }
    if (carry_rulings) features.push_back(kCarriedRulings);
    if (std::any_of(p.at("packages").begin(), p.at("packages").end(),
                    [](const J &pkg) { return pkg.contains("fill"); }))
        features.push_back(kTrackFill);
    if (has_relic_boxes) {
        features.push_back("relic_boxes_v1");
        out.relic_boxes = relic_box_settings(p.at("relic_boxes"));
    }
    if (upgrades) {
        features.push_back("progressive_time_crates_v1");
        out.relic_boxes.levels = cap_rows.at(35010216);
        out.relic_boxes.upgrade_seed = p.at("progressive_time_crates").at("seed").get<uint32_t>();
    }
    const J &grid_pads = p.at("pads");
    if (std::any_of(grid_pads.begin(), grid_pads.end(), [](const J &pad) { return pad.is_object() && pad.contains("karts"); }))
        features.push_back("race_grid_v1");
    if (has_gates) features.push_back("hub_gates_v1");
    if (own_garages) features.push_back("garage_requirements_v1");
    if (has_hidden) features.push_back("hidden_mode_v1");
    if (own_reveal) features.push_back("reveal_v1");
    if (has_pickup_colours) features.push_back("reveal_pickups_v1");
    if (has_skins) features.push_back("skin_unlocks_v1");
    if (allow_chaos) features.push_back("allow_chaos_v1");
    need(p.at("required_features") == features,
         "unsupported or inconsistent required content-plan features");
    for (int i = 0; i <= 4; ++i) {
        const auto id = i ? "keys:" + std::to_string(i) : "free";
        const J pred = i ? J{{"op", "count"}, {"item", 35010014}, {"count", i}} : J{{"op", "always"}};
        need(requirements.count(id) && *requirements.at(id) == J{{"id", id}, {"predicate", pred}}, "physical hub requirement mismatch");
    }
    // Records in id order (the apworld emits them sorted), with no repeated
    // track key, package uuid or LEV/VRM pair: one identity per track.
    std::map<std::string, int> package_index;
    std::set<std::string> keys, uuids, pairs;
    std::string previous_id;
    for (const auto &pkg : p["packages"]) {
        const std::string id = text(pkg.at("id"));
        need(package_index.empty() || id > previous_id, "package records are not sorted by id");
        previous_id = id;
        const int idx = out.package_count++;
        package_index.emplace(id, idx);
        auto &target = out.packages[idx];
        package_record(pkg, target, out.fill_crates[idx], out.fill_weapons[idx]);
        if (pkg.contains("fill")) {
            // Solo's library remembers a YAML descriptor. A frozen room's
            // derived capability and fill must never turn into YAML inputs.
            J descriptor = pkg;
            descriptor.erase("fill");
            if (target.fill_crate_count) {
                descriptor.erase("relic_targets");
                descriptor["capabilities"]["relic"] = false;
            }
            out.package_json[idx] = descriptor.dump();
        } else {
            out.package_json[idx] = pkg.dump();
        }
        need(keys.insert(target.content_id).second && uuids.insert(target.uuid).second &&
             pairs.insert(std::string(target.lev_sha256) + target.vrm_sha256).second &&
             (!target.has_relic_files ||
              pairs.insert(std::string(target.relic_lev_sha256) + target.relic_vrm_sha256).second),
             "a track appears twice in the package list");
    }
    std::set<std::string> used_entries, used_tracks, used_packages;
    std::set<int> retail_ids, custom_slots, named_blocks, arena_ids;
    bool cortex_seen = false;
    std::map<int64_t, J> expected_checks;
    // Lettersanity modes 1 and 2 draw which letters have checks; the plan's own
    // check list says which, and each CTR Challenge must have letters_per_track.
    std::set<int64_t> plan_codes;
    for (const auto &check : p["checks"])
        if (check.is_object() && check.contains("location") && check["location"].is_number_integer())
            plan_codes.insert(check["location"].get<int64_t>());
    std::set<int64_t> letter_items;                    // pooled letter items (modes 2 and 3)
    struct GlobalRoute { int physical; std::string entry, pad; unsigned modes; };
    std::vector<GlobalRoute> global_routes;           // `wumpa: global`
    // Every Trophy Race and CTR Challenge (#133 PR 4d), an Itemsanity and Hit
    // route each. Since #133 PR 5b native seats the Hit Character draw on
    // every such race, custom-served included, so a guest routes from all.
    struct RaceRoute { int physical; std::string entry, pad; unsigned modes; std::string track; int package_index; };
    std::vector<RaceRoute> race_routes;
    // Every leg of every cup (#133 PR 5b): a Hit route each, the cup's frozen
    // field seated in every leg. A leg on a crateless custom track is none.
    struct CupHitRoute { int physical; std::string entry, pad, leg; std::string track; int package_index; ctr_content_leg *dest; };
    std::vector<CupHitRoute> cup_hit_routes;
    std::map<int, ctr_content_pad *> manual_pad; // occupied pad per manual or stage 1 record
    std::map<int, ctr_content_pad *> stage2_pad; // pad whose later modes use each stage-2 record
    bool starting_entry = false;
    int relic_checks[3] = {0, 0, 0}; // tier checks in the plan, per tier
    // Cups (#133 PR 5). A leg names a plan track; a track raced only in cups
    // is checked here like a standalone one (registry metadata, package,
    // named block, room title) and must list the trophy mode only. A leg track
    // without a standalone Trophy Race owns a `Cup Leg Victory` check with a
    // route per occurrence. Sweeps exist for every cup or none.
    bool sweeps = false;
    for (const auto &check : p["checks"])
        sweeps |= check.is_object() && check.contains("kind") && check["kind"] == "cup_sweep";
    std::set<std::string> trophy_tracks;
    // A ctr_first entry (J11) lists no trophy mode but its track keeps its
    // Trophy Race check, paid by the CTR Challenge win.
    auto ctr_first_track = [&](const J &track) {
        if (!has_structure || !track.contains("modes") || !track["modes"].is_array()) return false;
        bool trophy = false, ctr = false;
        for (const auto &m : track["modes"]) { trophy |= m == "trophy"; ctr |= m == "ctr"; }
        return trophy && ctr;
    };
    for (const auto &pair : entries)
        if (pair.second->at("kind") == "track" && pair.second->at("modes").is_array()) {
            for (const auto &m : pair.second->at("modes"))
                if (m == "trophy") trophy_tracks.insert(text(pair.second->at("track_id")));
            const std::string tid = text(pair.second->at("track_id"));
            if (tracks.count(tid) && ctr_first_track(*tracks.at(tid))) trophy_tracks.insert(tid);
        }
    struct LegTrack { ctr_content_leg leg; std::string title; int full_laps; };
    std::map<std::string, LegTrack> leg_tracks;
    auto leg_track = [&](const std::string &track_id) -> const LegTrack & {
        const auto known = leg_tracks.find(track_id);
        if (known != leg_tracks.end()) return known->second;
        need(tracks.count(track_id), "a cup leg names a track the plan does not list");
        const J &track = *tracks.at(track_id);
        LegTrack lt{};
        ctr_content_leg &leg = lt.leg;
        leg.retail_id = -1; leg.package_index = -1; leg.named_block = -1;
        const auto title = text(track.at("display_name"), false);
        lt.title = title;
        if (track.at("origin") == "retail") {
            fields(track, {"id", "origin", "retail_id", "display_name", "laps", "modes", "capabilities", "field_size"});
            // Every retail race track 0..17 can be a leg, Slide Coliseum (16)
            // and Turbo Track (17) too (ruled 2026-11-05); a boss cup still
            // races the 16 Trophy tracks only (checked with its legs below).
            const int rid = number(track["retail_id"], 0, 17);
            need(track_id == "retail:" + std::to_string(rid) && title == registry["retail"][rid]["name"] &&
                 track["laps"] == AP_CONTENT_RETAIL_LAPS, "a retail cup leg is not a race track or its metadata differs");
            leg.retail_id = rid;
            leg.victory = registry["retail"][rid]["cup_leg"].get<int64_t>();
        } else if (track.at("origin") == "cortex_vortex") {
            // `standalone_laps` (A4-13) is inert for a cup leg: a leg races
            // the track's authored laps, shortened by one_lap_cups as before.
            // Accept it bounds-checked, then set it aside.
            J held = track;
            int ignored_standalone, ignored_relic;
            cortex_lap_fields(held, ignored_standalone, ignored_relic);
            fields(held, {"id", "origin", "package_id", "display_name", "laps", "modes", "capabilities", "field_size"});
            const J &row = registry["cortex_vortex"];
            need(track_id == row["id"].get<std::string>() && track["package_id"] == row["package_id"] &&
                 title == row["name"].get<std::string>() && track["laps"] == row["laps"], "Cortex Vortex metadata mismatch");
            leg.cortex = 1;
            leg.victory = row["cup_leg"].get<int64_t>();
        } else {
            J base = track;
            const bool named = base.is_object() && base.contains("named_block");
            const bool titled = base.is_object() && base.contains("room_title");
            if (named) {
                base.erase("named_block");
                // A shared track keeps its standalone CTR Challenge code.
                // The pad parser validates it. The cup only races the trophy leg.
                base.erase("letters");
                base.erase("placed_letters");
            }
            if (titled) base.erase("room_title");
            fields(base, {"id", "origin", "package_id", "custom_slot", "display_name", "laps", "modes", "capabilities", "field_size"});
            const auto package_id = text(track["package_id"]);
            need(track["origin"] == "custom" && packages.count(package_id), "unsupported custom origin or package");
            const J &pkg = *packages.at(package_id);
            const ctr_content_package &record = out.packages[package_index.at(package_id)];
            need(track_id == "custom/" + pkg["content_id"].get<std::string>() + "/" + pkg["revision"].get<std::string>() &&
                 title == pkg["display_name"] && number(track["laps"], 1, 7) == record.laps, "custom metadata mismatch");
            // A custom leg races a Trophy-style race: eight karts with AI paths.
            need(record.capabilities & AP_CONTENT_CAP_ARCADE, "a custom cup leg needs the arcade capability");
            leg.package_index = package_index.at(package_id);
            leg.custom_slot = number(track["custom_slot"], 1, AP_CONTENT_MAX_PACKAGES);
            if (titled) {
                lt.title = text(track["room_title"], false);
                need(ap_room_title_ok(lt.title.c_str(), lt.title.size()), "invalid room title");
            }
            const auto owned = named_table.find(canonical_track_key(record.content_id));
            if (named) {
                leg.named_block = number(track["named_block"], 0, AP_NAMED_BLOCK_LIMIT - 1);
                need(owned != named_table.end() && leg.named_block == owned->second.block &&
                     titled && lt.title == owned->second.name, "named block does not match this build's registry");
                leg.victory = ap_named_location_code(leg.named_block, AP_NAMED_OFF_CUP_LEG_VICTORY);
            } else {
                check_generic_title(lt.title, track_id);
                leg.victory = registry["custom_cup_leg_locations"][leg.custom_slot - 1].get<int64_t>();
            }
        }
        lt.full_laps = number(track["laps"], 1, 7);
        if (trophy_tracks.count(track_id)) leg.victory = 0;
        copy(leg.track_id, J(track_id));
        copy(leg.room_title, J(lt.title));
        return leg_tracks.emplace(track_id, lt).first->second;
    };
    int shortened = -1; // the plan-wide shortened-cup switch, -1 before a leg tells
    std::set<int> cup_names, gem_colours;
    struct LegUse { std::string track, entry, pad, leg; };
    std::vector<LegUse> leg_uses; // in pad order; re-sorted to entry order below
    // Complete One Lap (#344): a route per standalone mode, per cup leg and
    // per boss race; re-sorted to entry order below (apworld content_laps).
    struct LapUse { std::string track, title, entry, pad, mode, leg, encounter; int64_t code; };
    std::vector<LapUse> lap_uses;
    auto lap_code = [&](int retail_id, int cortex, int named_block, int custom_slot) -> int64_t {
        if (retail_id >= 0) return registry["retail"][retail_id]["lap"].get<int64_t>();
        if (cortex) return registry["cortex_vortex"]["lap"].get<int64_t>();
        if (named_block >= 0) return ap_named_location_code(named_block, AP_NAMED_OFF_LAP);
        need(custom_slot >= 1 && custom_slot <= AP_CONTENT_MAX_PACKAGES, "a lap check names no track identity");
        return registry["custom_lap_locations"][custom_slot - 1].get<int64_t>();
    };
    // Row 10i (apworld content_race_routes): a route per cup leg and boss
    // race of a track's Reach 10 Wumpa check, and per cup leg of its rungs.
    struct RaceUse { std::string track, title, entry, pad, mode, leg, encounter; int64_t code; };
    std::vector<RaceUse> wumpa_uses;
    const auto repeatable_tracks = safe_pickups || final_only ? repeatable_pickup_tracks(p) : std::set<std::string>{};
    struct RungUse { std::string track, entry, pad, leg; };
    std::vector<RungUse> rung_uses;
    // A plan track's per-track Reach 10 Wumpa code and room title, 0 without
    // per_track or on a track that cannot reach ten fruit (a custom package
    // without its measured `wumpa` capability).
    auto wumpa_code = [&](const std::string &track_id, std::string &title) -> int64_t {
        if (fam.wumpa != 2) return 0;
        const J &track = *tracks.at(track_id);
        title = text(track.contains("room_title") ? track["room_title"] : track.at("display_name"), false);
        if (track.at("origin") == "retail") return registry["retail"][number(track["retail_id"], 0, 17)]["wumpa"].get<int64_t>();
        if (track.at("origin") == "cortex_vortex") return registry["cortex_vortex"]["wumpa"].get<int64_t>();
        if (!(out.packages[package_index.at(text(track.at("package_id")))].capabilities & AP_CONTENT_CAP_WUMPA)) return 0;
        if (track.contains("named_block"))
            return ap_named_location_code(number(track["named_block"], 0, AP_NAMED_BLOCK_LIMIT - 1), AP_NAMED_OFF_WUMPA);
        return registry["custom_wumpa_locations"][number(track["custom_slot"], 1, AP_CONTENT_MAX_PACKAGES) - 1].get<int64_t>();
    };
    // A boss venue's lap code and room title, from its plan track record.
    auto venue_lap = [&](const std::string &track_id, std::string &title) -> int64_t {
        const J &track = *tracks.at(track_id);
        title = text(track.contains("room_title") ? track["room_title"] : track.at("display_name"), false);
        if (track.at("origin") == "retail") return lap_code(number(track["retail_id"], 0, 17), 0, -1, 0);
        if (track.at("origin") == "cortex_vortex") return lap_code(-1, 1, -1, 0);
        return lap_code(-1, 0, track.contains("named_block") ? number(track["named_block"], 0, AP_NAMED_BLOCK_LIMIT - 1) : -1,
                        number(track["custom_slot"], 1, AP_CONTENT_MAX_PACKAGES));
    };
    std::map<std::string, int> tracker_nodes;
    for (int pi = 0; pi < 32; ++pi) {
        const bool garage = pi >= 27;
        const int physical = garage ? pi - 27 : registry["pads"][pi]["physical"].get<int>();
        const int hub = garage ? (physical < 4 ? 26 + physical : 25) : registry["pads"][pi]["hub"].get<int>();
        // A garage holding an encounter takes its hub's Key gate (#133 PR 6):
        // keys:<g> for the four boss garages, keys:4 for the Oxide garage.
        const bool garage_used = garage && out.bosses.present && (physical < 4 || out.bosses.oxide_goal != 3);
        const int keys = garage ? (garage_used ? (physical < 4 ? physical : 4) : 0) : registry["pads"][pi]["keys"].get<int>();
        const auto id = std::string(garage ? "garage:" : "pad:") + std::to_string(physical);
        tracker_nodes.emplace(id, garage ? AP_CONTENT_GARAGE_CUP_PAD + physical : physical);
        need(pads.count(id), "missing canonical physical pad: " + id);
        const J &pad = *pads.at(id);
        const bool grid = pad.is_object() && pad.contains("karts");
        if (grid) fields(pad, {"id", "hub_id", "kind", "entry_id", "entrance_req", "mode_gates", "racer_lock", "karts"});
        else fields(pad, {"id", "hub_id", "kind", "entry_id", "entrance_req", "mode_gates", "racer_lock"});
        need(pad["hub_id"] == "hub:" + std::to_string(hub) && pad["kind"] == (garage ? "garage" : "normal") &&
             pad["entrance_req"] == (!keys ? "free" : has_gates ? way_in(hub, physical, garage && physical == 4) : "keys:" + std::to_string(keys)),
             "pad hub, gate or kind mismatch");
        ctr_content_pad scratch{};
        auto &dest = garage ? scratch : out.pads[pi];
        dest.physical = physical; dest.hub = hub; dest.keys = keys;
        if (has_gates && !garage)
            for (int i = 0; i < AP_GATE_COUNT; ++i)
                if (AP_GateRoute(hub - 25, physical) & (1u << i)) dest.gate[dest.gate_count++] = out.gates.gate[i];
        if (!garage)
            out.pad_by_physical.at(physical) = static_cast<unsigned char>(pi + 1);
        dest.retail_id = -1; dest.package_index = -1; dest.named_block = -1;
        // Racer lock (#133 PR 4b): an engine character id, never the starting
        // racer or a removed Oxide, and only with the `racers` record. Whether
        // the pad may carry one is decided once the item ledger is read.
        dest.racer_lock = -1;
        if (!pad["racer_lock"].is_null()) {
            need(has_racers && !garage, "a racer lock needs Character Unlocks (the racers record)");
            dest.racer_lock = number(pad["racer_lock"], 0, last_racer(out));
            need(!racer_excluded(out, dest.racer_lock), "a racer lock names the starting racer, a removed Oxide or no racer");
        }
        if (pad["entry_id"].is_null()) {
            need(pad["mode_gates"] == J::array(), "empty pad has mode gates");
            need(dest.racer_lock < 0, "a racer lock on a pad that opens at the start or holds no entry");
            need(!grid, "a grid size on a pad without a race");
            continue;
        }
        const auto entry_id = text(pad["entry_id"]);
        need(!garage && entries.count(entry_id) && used_entries.insert(entry_id).second, "invalid or repeated pad entry");
        const J &entry = *entries.at(entry_id);
        const bool crystal=entry.at("kind")=="crystal";
        if (grid) {
#ifndef CTR_EXPANDED_AP
            need(false, "larger race grids need CTR Expanded");
#endif
            dest.karts = number(pad["karts"], 9, 16);
            need(!crystal && entry_id != "entry/gem_cup:4", "a grid size on a crystal arena or the Purple Gem Cup");
        }
        if (entry.at("kind") == "cup") {
            // Cups (#133 PR 5): `entry/cup:<name index>`, the pool name, four
            // legs `<entry>/leg:<n>`, the player-only roster, eight karts. The
            // first five cups are the Gem Cups, `entry/gem_cup:<colour>`, with
            // their frozen Gem and sweep checks (one generator row 2).
            fields(entry, {"id", "kind", "display_name", "legs", "roster", "field_size"});
            const std::string first = gate_ids.count(physical) ? gate_ids.at(physical) : std::string("free");
            need(pad["mode_gates"] == J::array({J{{"mode", "cup"}, {"stage", 1}, {"requirement_id", first}}}), "unsupported mode gates");
            if (gate_ids.count(physical)) manual_pad[physical] = &dest;
            const bool gem = entry_id.rfind("entry/gem_cup:", 0) == 0;
            const std::string prefix = gem ? "entry/gem_cup:" : "entry/cup:";
            need(entry_id.rfind(prefix, 0) == 0 && entry_id.size() > prefix.size() && entry_id.size() <= prefix.size() + 2, "cup entry id is not entry/cup:<name index> or entry/gem_cup:<colour>");
            const std::string digits = entry_id.substr(prefix.size());
            need(std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }) &&
                 (digits.size() == 1 || digits[0] != '0'), "cup entry id is not entry/cup:<name index> or entry/gem_cup:<colour>");
            const int index = std::stoi(digits);
            const J &names = registry[gem ? "gem_cups" : "cups"];
            need(index < (int)names.size() && (gem ? gem_colours : cup_names).insert(index).second, "unknown or repeated cup name");
            const std::string name = names[index]["name"];
            need(entry["display_name"] == name, "cup display name is not its Gem Cup or pool name");
            need(entry["roster"] == J::array({J{{"role", "player"}, {"slot", 0}}}) && entry["field_size"] == 8,
                 "cup roster or field size is not the Adventure field");
            const J &legs = entry["legs"];
            need(legs.is_array() && legs.size() == AP_CONTENT_CUP_LEGS, "a cup has exactly four legs");
            for (int n = 0; n < AP_CONTENT_CUP_LEGS; ++n) {
                const J &leg = legs[n];
                fields(leg, {"id", "track_id", "laps"});
                const std::string leg_id = entry_id + "/leg:" + std::to_string(n);
                need(leg["id"] == leg_id, "cup leg id is not <entry>/leg:<n>");
                const LegTrack &info = leg_track(text(leg["track_id"]));
                dest.legs[n] = info.leg;
                copy(dest.legs[n].leg_id, J(leg_id));
                // Laps: the track's own, or max(1, floor(laps / 2)) with
                // one_lap_cups, the same switch in every leg.
                const int full = info.full_laps, short_laps = full / 2 > 1 ? full / 2 : 1;
                const int laps = number(leg["laps"], 1, 7);
                need(laps == full || laps == short_laps, "a cup leg's laps are not its track's laps or the shortened-cup laps");
                if (full != short_laps) {
                    const int now = laps == short_laps ? 1 : 0;
                    need(shortened < 0 || shortened == now, "cup legs shorten their laps in some legs and not in others");
                    shortened = now;
                }
                dest.legs[n].laps = laps;
                if (dest.legs[n].victory) leg_uses.push_back(LegUse{dest.legs[n].track_id, entry_id, id, leg_id});
                if (plan_laps) {
                    const ctr_content_leg &l = dest.legs[n];
                    dest.legs[n].lap = lap_code(l.retail_id, l.cortex, l.named_block, l.custom_slot);
                    lap_uses.push_back(LapUse{l.track_id, info.title, entry_id, id, "cup", leg_id, "", dest.legs[n].lap});
                }
                {
                    std::string title;
                    dest.legs[n].wumpa = wumpa_code(dest.legs[n].track_id, title);
                    if (dest.legs[n].wumpa)
                        wumpa_uses.push_back(RaceUse{dest.legs[n].track_id, title, entry_id, id, "cup", leg_id, "", dest.legs[n].wumpa});
                    if (fam.podium) rung_uses.push_back(RungUse{dest.legs[n].track_id, entry_id, id, leg_id});
                }
                // WF1b: a crateless LEV whose fill adds crates is decided once
                // every pad's AP box seats are known (fill_free_rank below).
                if (dest.legs[n].package_index < 0 || out.packages[dest.legs[n].package_index].weapon_crates != 0 ||
                    out.packages[dest.legs[n].package_index].fill_weapon_count) {
                    dest.legs[n].shared_weapon_route = 1;
                    cup_hit_routes.push_back(CupHitRoute{physical, entry_id, id, leg_id, dest.legs[n].track_id,
                                                         dest.legs[n].package_index, &dest.legs[n]});
                }
            }
            dest.occupied = dest.cup = 1;
            dest.cup_index = gem ? -1 : index;
            dest.gem_cup = gem ? 100 + index : 0;
            dest.laps = dest.legs[0].laps;
            dest.trophy_location = names[index]["win"].get<int64_t>();
            dest.sweep_location = sweeps ? names[index]["sweep"].get<int64_t>() : 0;
            const std::string owner = (gem ? "gem_cup:" : "cup:") + std::to_string(index);
            copy(dest.entry_id, entry["id"]); copy(dest.track_id, J(owner));
            copy(dest.display_name, J(name)); copy(dest.room_title, J(name));
            need(expected_checks.emplace(dest.trophy_location, J{{"location", dest.trophy_location}, {"owner", owner}, {"kind", "cup"},
                                                                 {"display_name", name + (gem ? ": Gem" : ": Win")},
                                                                 {"routes", J::array({route_record(entry_id, "cup", id, "win")})}}).second,
                 "duplicate check identity");
            if (sweeps)
                need(expected_checks.emplace(dest.sweep_location, J{{"location", dest.sweep_location}, {"owner", owner}, {"kind", "cup_sweep"},
                                                                    {"display_name", name + ": Win All Legs"},
                                                                    {"routes", J::array({route_record(entry_id, "cup", id, "win_all_legs")})}}).second,
                     "duplicate check identity");
            if (!keys) starting_entry = true;
            continue;
        }
        const std::string first_gate = gate_ids.count(physical) ? gate_ids.at(physical) : std::string("free");
        if (crystal)
            need(pad["mode_gates"] == J::array({J{{"mode", "crystal"}, {"stage", 1}, {"requirement_id", first_gate}}}), "unsupported mode gates");
        if (gate_ids.count(physical)) manual_pad[physical] = &dest;
        if(crystal) {
            fields(entry,{"id","kind","arena_id","target","time_limit_ticks"});
            const int level=number(entry["arena_id"],18,24);
            const std::string owner="arena:"+std::to_string(level);
            need(arena_ids.insert(level).second && entry_id=="entry/"+owner && entry["target"]==20 &&
                 AP_ArenaTimeLimitKnown(level,number(entry["time_limit_ticks"])),"arena identity, target or timer mismatch");
            dest.occupied=dest.crystal=1; dest.retail_id=level; dest.laps=1;
            dest.target=20; dest.time_limit_ticks=AP_ArenaTimeLimit(level);
            dest.trophy_location=AP_ArenaCompletionCode(level);
            copy(dest.entry_id,entry["id"]); copy(dest.track_id,J(owner));
            copy(dest.display_name,J(AP_ArenaName(level))); copy(dest.room_title,J(AP_ArenaName(level)));
            J route{{"entry_id",entry_id},{"mode","crystal"},{"leg_id",nullptr},{"encounter_id",nullptr},{"own_pad_id",id},{"award","complete"}};
            J check{{"location",dest.trophy_location},{"owner",owner},{"kind","crystal"},
                    {"display_name",std::string(AP_ArenaName(level))+": Crystal Challenge"},{"routes",J::array({route})}};
            need(expected_checks.emplace(dest.trophy_location,check).second,"duplicate completion");
            if(pickups) {
                dest.crystal_count=20;
                for(int n=0;n<20;++n) {
                    dest.crystal_locations[n]=AP_ArenaPickupCode(level,n);
                    const std::string ordinal=(n<9?"0":"")+std::to_string(n+1);
                    route["award"]="crystal:"+ordinal;
                    check["location"]=dest.crystal_locations[n]; check["kind"]="crystal_pickup";
                    check["display_name"]=std::string(AP_ArenaName(level))+": Crystal "+ordinal;
                    check["routes"]=J::array({route});
                    need(expected_checks.emplace(dest.crystal_locations[n],check).second,"duplicate pickup");
                }
            }
            if(!keys)starting_entry=true;
            continue;
        }
        fields(entry, {"id", "kind", "track_id", "modes", "merged"});
        need(entry["kind"] == "track" && entry["merged"] == false, "unsupported entry kind or merged mode");
        // Modes (#133 PR 3): the entry lists its modes in the pad's resolved
        // order; the track lists the same modes in canonical order.
        static const char *mode_names[AP_CONTENT_MODE_COUNT] = {"trophy", "ctr", "relic"};
        const J &entry_modes = entry["modes"];
        need(entry_modes.is_array() && !entry_modes.empty() && entry_modes.size() <= AP_CONTENT_MODE_COUNT, "entry mode list bounds");
        unsigned mode_bits = 0;
        dest.mode_count = 0;
        for (const auto &m : entry_modes) {
            int mode = -1;
            for (int k = 0; k < AP_CONTENT_MODE_COUNT; ++k) if (m == mode_names[k]) mode = k;
            need(mode >= 0 && !(mode_bits & (1u << mode)), "unknown or repeated entry mode");
            mode_bits |= 1u << mode;
            dest.modes[dest.mode_count++] = mode;
        }
        need(!grid || mode_bits & (1u << AP_CONTENT_MODE_TROPHY | 1u << AP_CONTENT_MODE_CTR), "a grid size on a pad without a race");
        const auto track_id = text(entry["track_id"]);
        need(tracks.count(track_id) && used_tracks.insert(track_id).second, "missing or repeated standalone track");
        const J &track = *tracks.at(track_id);
        // ctr_first (J11, decisions 4 and 14): an entry whose track has both a
        // Trophy Race and a CTR Challenge races the CTR Challenge first, then
        // the Relic Race; no mode-order draw. Its track keeps every selected
        // mode. Any other entry keeps the classic order (decision 4).
        unsigned track_bits = mode_bits;
        if (ctr_first_track(track)) {
            J want = J::array({"ctr"});
            for (const auto &m : track["modes"]) if (m == "relic") want.push_back("relic");
            need(entry_modes == want, "a ctr_first entry is not the CTR Challenge, then the Relic Race");
            track_bits |= 1u << AP_CONTENT_MODE_TROPHY;
            dest.ctr_first = 1;
        }
        J canonical_modes = J::array();
        for (int k = 0; k < AP_CONTENT_MODE_COUNT; ++k) if (track_bits & (1u << k)) canonical_modes.push_back(mode_names[k]);
        need(track.at("modes") == canonical_modes && track.at("capabilities") == canonical_modes && track.at("field_size") == 8, "unsupported track modes or capabilities");
        // With two stages the first mode opens with the pad and the others share
        // `stage2:<physical>`; with one stage every mode uses the entrance gate.
        const bool later_stage = stage2_ids.count(physical) != 0;
        J gates = J::array();
        for (int k = 0; k < dest.mode_count; ++k) {
            dest.stages[k] = k && later_stage ? 2 : 1;
            gates.push_back(J{{"mode", mode_names[dest.modes[k]]}, {"stage", dest.stages[k]},
                              {"requirement_id", k && later_stage ? stage2_ids.at(physical) : first_gate}});
        }
        need(pad["mode_gates"] == gates, "unsupported mode gates");
        if (later_stage && dest.mode_count > 1) { stage2_pad[physical] = &dest; dest.has_stage2 = 1; }
        dest.first_race_rule = has_pad_requirements;
        const auto title = text(track.at("display_name"), false);
        std::string check_title = title;
        int64_t codes[AP_CONTENT_MODE_COUNT][3] = {};
        unsigned supported = 0;
        int standalone_laps = -1; // `standalone_laps` of a Cortex Vortex record (A4-13), -1 when absent
        int relic_laps = -1;      // `relic_laps` of a Cortex Vortex record (A4-70), -1 when absent
        if (track.at("origin") == "retail") {
            fields(track, {"id", "origin", "retail_id", "display_name", "laps", "modes", "capabilities", "field_size"});
            const int rid = number(track["retail_id"], 0, 17);
            need(retail_ids.insert(rid).second && track_id == "retail:" + std::to_string(rid) && title == registry["retail"][rid]["name"] && track["laps"] == AP_CONTENT_RETAIL_LAPS, "retail metadata mismatch");
            dest.retail_id = rid;
            const J &row = registry["retail"][rid];
            codes[AP_CONTENT_MODE_TROPHY][0] = row["location"].get<int64_t>();
            codes[AP_CONTENT_MODE_CTR][0] = row["ctr"].get<int64_t>();
            for (int t = 0; t < 3; ++t) codes[AP_CONTENT_MODE_RELIC][t] = row["relic"][t].get<int64_t>();
            supported = 7u; // retail tracks run all three modes
        } else if (track.at("origin") == "cortex_vortex") {
            // Cortex Vortex (#133 PR 3c): the bundled Lockheart pair under its
            // own frozen identity, with no package row and no custom slot. Its
            // bytes are located and hashed on load (ap_hooks_custom_content.c).
            // `standalone_laps` (A4-13, ruled 2026-11-09): this pad's races run
            // that many laps. A plan from before the ruling carries no key and
            // races the authored three, as it did.
            J held = track;
            cortex_lap_fields(held, standalone_laps, relic_laps);
            fields(held, {"id", "origin", "package_id", "display_name", "laps", "modes", "capabilities", "field_size"});
            const J &row = registry["cortex_vortex"];
            need(!cortex_seen && track_id == row["id"].get<std::string>() && track["package_id"] == row["package_id"] &&
                 title == row["name"].get<std::string>() && track["laps"] == row["laps"] && row["laps"] == AP_CONTENT_CORTEX_LAPS,
                 "Cortex Vortex metadata mismatch");
            cortex_seen = true;
            out.cortex = true;
            dest.cortex = 1;
            codes[AP_CONTENT_MODE_TROPHY][0] = row["location"].get<int64_t>();
            codes[AP_CONTENT_MODE_CTR][0] = row["ctr"].get<int64_t>();
            for (int t = 0; t < 3; ++t) codes[AP_CONTENT_MODE_RELIC][t] = row["relic"][t].get<int64_t>();
            supported = 7u; // AI paths, the three letters and time crates: all three modes
        } else {
            // #306: optional `named_block` (the track's own id block, path C)
            // and `room_title` (the sanitized title the room shows, path B+).
            J base = track;
            const bool named = base.is_object() && base.contains("named_block");
            const bool titled = base.is_object() && base.contains("room_title");
            if (named) base.erase("named_block");
            if (titled) base.erase("room_title");
            const bool placed = base.contains("placed_letters");
            if (placed) {
                need(base.at("placed_letters").is_boolean() && base.at("placed_letters") == true,
                     "invalid placed letter flag");
                base.erase("placed_letters");
            }
            if (base.contains("letters")) {
                const auto glyphs = text(base.at("letters"));
                need(named && glyphs.size() == 3 &&
                     std::all_of(glyphs.begin(), glyphs.end(), [](char glyph) { return ap_origin_glyph_index(glyph) >= 0; }) &&
                     std::set<char>(glyphs.begin(), glyphs.end()).size() == 3,
                     "invalid origin letter code");
                std::copy(glyphs.begin(), glyphs.end(), dest.letter_glyphs);
                base.erase("letters");
            }
            fields(base, {"id", "origin", "package_id", "custom_slot", "display_name", "laps", "modes", "capabilities", "field_size"});
            const auto package_id = text(track["package_id"]);
            need(track["origin"] == "custom" && packages.count(package_id), "unsupported custom origin or package");
            const J &pkg = *packages.at(package_id);
            const int slot = number(track["custom_slot"], 1, AP_CONTENT_MAX_PACKAGES);
            const ctr_content_package &record = out.packages[package_index.at(package_id)];
            need(custom_slots.insert(slot).second && track_id == "custom/" + pkg["content_id"].get<std::string>() + "/" + pkg["revision"].get<std::string>() && title == pkg["display_name"] && number(track["laps"], 1, 7) == record.laps, "custom metadata mismatch");
            // Measured capabilities decide the modes (apworld supported_modes):
            // Trophy needs arcade, CTR arcade and the letters, Relic time
            // crates with targets on a timed lap graph.
            const unsigned caps = record.capabilities;
            if (placed) {
                const char *key = canonical_track_key(record.content_id);
                need(named && (mode_bits & (1u << AP_CONTENT_MODE_CTR)) && (caps & AP_CONTENT_CAP_ARCADE) &&
                     (record.fill_letter_count ? !dest.letter_glyphs[0] :
                      ((!dest.letter_glyphs[0] || track.at("letters") == "CNK") &&
                       AP_PlacedLetters_Find(key, record.lev_sha256, record.vrm_sha256))),
                     "invalid placed letter revision");
                dest.placed_letters = 1;
            }
            if (caps & AP_CONTENT_CAP_ARCADE) supported |= 1u << AP_CONTENT_MODE_TROPHY;
            if ((caps & AP_CONTENT_CAP_ARCADE) && ((caps & AP_CONTENT_CAP_CTR_TOKENS) || placed))
                supported |= 1u << AP_CONTENT_MODE_CTR;
            if ((caps & AP_CONTENT_CAP_RELIC) && (caps & AP_CONTENT_CAP_TIME_TRIAL) && record.has_relic_targets) supported |= 1u << AP_CONTENT_MODE_RELIC;
            used_packages.insert(package_id);
            dest.package_index = package_index.at(package_id); dest.custom_slot = slot;
            dest.named_block = -1;
            if (titled) {
                const auto room = text(track["room_title"], false);
                need(ap_room_title_ok(room.c_str(), room.size()), "invalid room title");
                check_title = room;
            }
            // Keep the room's ID family and resolve named ownership through aliases.
            const auto owned = named_table.find(canonical_track_key(record.content_id));
            if (named) {
                dest.named_block = number(track["named_block"], 0, AP_NAMED_BLOCK_LIMIT - 1);
                need(owned != named_table.end() && dest.named_block == owned->second.block &&
                     titled && check_title == owned->second.name, "named block does not match this build's registry");
                need(named_blocks.insert(dest.named_block).second, "duplicate named block");
                codes[AP_CONTENT_MODE_TROPHY][0] = ap_named_location_code(dest.named_block, AP_NAMED_OFF_TROPHY);
                codes[AP_CONTENT_MODE_CTR][0] = ap_named_location_code(dest.named_block, AP_NAMED_OFF_CTR_TOKEN);
                for (int t = 0; t < 3; ++t) codes[AP_CONTENT_MODE_RELIC][t] = ap_named_location_code(dest.named_block, AP_NAMED_OFF_RELIC_SAPPHIRE + t);
            } else {
                check_generic_title(check_title, track_id);
                codes[AP_CONTENT_MODE_TROPHY][0] = registry["custom_locations"][slot - 1].get<int64_t>();
                codes[AP_CONTENT_MODE_CTR][0] = registry["custom_ctr_locations"][slot - 1].get<int64_t>();
                for (int t = 0; t < 3; ++t) codes[AP_CONTENT_MODE_RELIC][t] = registry["custom_relic_locations"][slot - 1][t].get<int64_t>();
            }
        }
        need((track_bits & ~supported) == 0, "a track mode its capabilities do not allow");
        need(!dest.letter_glyphs[0] || (track_bits & (1u << AP_CONTENT_MODE_CTR)),
             "origin letters require a CTR Challenge");
        dest.occupied = 1;
        dest.laps = standalone_laps > 0 ? standalone_laps : number(track["laps"], 1, 7);
        // A4-70: the Relic Race laps of a Cortex Vortex pad when they differ from
        // the pad's laps; 0 means the pad's laps (every other pad and every plan
        // from before the ruling).
        dest.relic_laps = relic_laps > 0 ? relic_laps : 0;
        copy(dest.entry_id, entry["id"]); copy(dest.track_id, track["id"]); copy(dest.display_name, track["display_name"]);
        copy(dest.room_title, J(check_title));
        dest.trophy_location = (track_bits & (1u << AP_CONTENT_MODE_TROPHY)) ? codes[AP_CONTENT_MODE_TROPHY][0] : 0;
        dest.ctr_location = (mode_bits & (1u << AP_CONTENT_MODE_CTR)) ? codes[AP_CONTENT_MODE_CTR][0] : 0;
        // A tier's check exists where the plan lists it (one generator row 2):
        // the list is the seed's draw, its size is checked against the ledger.
        const bool relic_race = (mode_bits & (1u << AP_CONTENT_MODE_RELIC)) != 0;
        dest.relic_route = relic_race ? codes[AP_CONTENT_MODE_RELIC][0] : 0;
        for (int t = 0; t < 3; ++t) {
            dest.relic_locations[t] = relic_race && plan_codes.count(codes[AP_CONTENT_MODE_RELIC][t]) ? codes[AP_CONTENT_MODE_RELIC][t] : 0;
            relic_checks[t] += dest.relic_locations[t] != 0;
            need(!dest.relic_locations[t] || entry["id"] != guarded_entry, "the Relic Race on the guarded five-Gem pad holds a tier check");
        }
        static const char *awards[AP_CONTENT_MODE_COUNT][3] = {{"win"}, {"win_letters"}, {"sapphire", "gold", "platinum"}};
        static const char *suffixes[AP_CONTENT_MODE_COUNT][3] = {{"Trophy Race"}, {"CTR Token Challenge"},
                                                                 {"Sapphire Time Trial", "Gold Time Trial", "Platinum Time Trial"}};
        // Per-track check families (#133 PR 3b): retail rows, the named
        // block's offsets, or the generic slot's families.
        int64_t rung[5] = {}, wumpa = 0, letter[3] = {}, letter_item[3] = {}, perfect = 0;
        if (dest.retail_id >= 0 || dest.cortex) {
            const J &row = dest.cortex ? registry["cortex_vortex"] : registry["retail"][dest.retail_id];
            for (int k = 0; k < 5; ++k) rung[k] = row["podium"][k].get<int64_t>();
            wumpa = row["wumpa"].get<int64_t>();
            perfect = row["perfect"].get<int64_t>();
            for (int l = 0; l < 3; ++l) { letter[l] = row["letters"][l].get<int64_t>(); letter_item[l] = row["letter_items"][l].get<int64_t>(); }
        } else if (dest.named_block >= 0) {
            for (int k = 0; k < 5; ++k) rung[k] = ap_named_location_code(dest.named_block, AP_NAMED_OFF_HELD_1ST + k);
            wumpa = ap_named_location_code(dest.named_block, AP_NAMED_OFF_WUMPA);
            perfect = ap_named_location_code(dest.named_block, AP_NAMED_OFF_RELIC_PERFECT);
            for (int l = 0; l < 3; ++l) {
                const char glyph = dest.letter_glyphs[0] ? dest.letter_glyphs[l] : "CTR"[l];
                letter[l] = ap_named_letter_location(dest.named_block, glyph);
                letter_item[l] = ap_named_letter_item(dest.named_block, glyph);
            }
        } else {
            const int s = dest.custom_slot - 1;
            for (int k = 0; k < 5; ++k) rung[k] = registry["custom_podium_locations"][s][k].get<int64_t>();
            wumpa = registry["custom_wumpa_locations"][s].get<int64_t>();
            perfect = registry["custom_perfect_locations"][s].get<int64_t>();
            for (int l = 0; l < 3; ++l) {
                letter[l] = registry["custom_letter_locations"][s][l].get<int64_t>();
                letter_item[l] = registry["custom_letter_items"][s][l].get<int64_t>();
            }
        }
        auto family_check = [&](int64_t code, const char *kind, const std::string &suffix, const J &routes) {
            const J check{{"location", code}, {"owner", track_id}, {"kind", kind},
                          {"display_name", check_title + ": " + suffix}, {"routes", routes}};
            need(expected_checks.emplace(code, check).second, "duplicate check identity");
        };
        for (int k = 0; k < dest.mode_count; ++k) {
            const int mode = dest.modes[k];
            for (int t = 0; t < (mode == AP_CONTENT_MODE_RELIC ? 3 : 1); ++t) {
                if (mode == AP_CONTENT_MODE_RELIC && !dest.relic_locations[t]) continue;
                const J route{{"entry_id", entry_id}, {"mode", mode_names[mode]}, {"leg_id", nullptr}, {"encounter_id", nullptr}, {"own_pad_id", id}, {"award", awards[mode][t]}};
                const J check{{"location", codes[mode][t]}, {"owner", track_id}, {"kind", mode_names[mode]},
                              {"display_name", check_title + ": " + suffixes[mode][t]}, {"routes", J::array({route})}};
                need(expected_checks.emplace(codes[mode][t], check).second, "duplicate check identity");
            }
            // A Relic Race carries its Relic Race Perfect check (#133 PR 3c),
            // the track's own code, never the engine host's.
            if (mode == AP_CONTENT_MODE_RELIC && fam.relic_perfect) {
                dest.perfect_location = perfect;
                family_check(perfect, "perfect", "Relic Race Perfect", J::array({route_record(entry_id, "relic", id, "perfect")}));
            }
            // A Trophy Race carries the seed's podium rungs; under ctr_first
            // the CTR Challenge does, by finishing place (decision 14), and
            // first place pays the Trophy Race check (ruled 2026-10-29).
            const int rung_mode = dest.ctr_first ? AP_CONTENT_MODE_CTR : AP_CONTENT_MODE_TROPHY;
            for (int r = 0; mode == rung_mode && r < 5; ++r)
                if (fam.podium & (1 << r)) {
                    dest.rung_locations[r] = rung[r];
                    family_check(rung[r], "podium", rung_suffixes[r], J::array({route_record(entry_id, mode_names[mode], id, rung_keys[r])}));
                }
            if (mode == AP_CONTENT_MODE_CTR && dest.ctr_first) {
                const int64_t trophy = codes[AP_CONTENT_MODE_TROPHY][0];
                const J check{{"location", trophy}, {"owner", track_id}, {"kind", "trophy"},
                              {"display_name", check_title + ": Trophy Race"}, {"routes", J::array({route_record(entry_id, "ctr", id, "win")})}};
                need(expected_checks.emplace(trophy, check).second, "duplicate check identity");
            }
            // A CTR Challenge carries letters_per_track letter checks
            // (Lettersanity modes 1 and 2); which ones is the seed's draw.
            if (mode == AP_CONTENT_MODE_CTR && (fam.lettersanity == 1 || fam.lettersanity == 2)) {
                int drawn = 0;
                for (int l = 0; l < 3; ++l)
                    if (plan_codes.count(letter[l])) {
                        ++drawn;
                        dest.letter_locations[l] = letter[l];
                        const char glyph = dest.letter_glyphs[0] ? dest.letter_glyphs[l] : "CTR"[l];
                        family_check(letter[l], "letter", std::string("Letter ") + glyph,
                                     J::array({route_record(entry_id, "ctr", id, letter_keys[l])}));
                    }
                need(drawn == fam.letters_per_track, "letter checks do not match letters_per_track");
            }
        }
        // Lettersanity items: mode 2 the drawn letters, mode 3 all three.
        if ((mode_bits & (1u << AP_CONTENT_MODE_CTR)) && fam.lettersanity >= 2)
            for (int l = 0; l < 3; ++l)
                if (fam.lettersanity == 3 || dest.letter_locations[l]) {
                    dest.letter_items[l] = letter_item[l];
                    need(letter_items.insert(letter_item[l]).second, "duplicate letter item");
                }
        // Reach 10 Wumpa: a Trophy Race or CTR Challenge on a track that can
        // reach ten fruit (a custom package needs its measured `wumpa` flag).
        const bool fruit = dest.retail_id >= 0 || dest.cortex || (record_caps(out, dest) & AP_CONTENT_CAP_WUMPA);
        const unsigned reach = mode_bits & ((1u << AP_CONTENT_MODE_TROPHY) | (1u << AP_CONTENT_MODE_CTR));
        // A custom track whose package states no weapon crates rolls no weapon,
        // so it is no Itemsanity or Hit route (#133 PR 4e).
        // WF1b: unless its frozen fill adds crates, decided with the seats below.
        const bool crateless = dest.package_index >= 0 && out.packages[dest.package_index].weapon_crates == 0 &&
                               !out.packages[dest.package_index].fill_weapon_count;
        if (reach && !crateless)
            race_routes.push_back(RaceRoute{physical, entry_id, id, reach, dest.track_id, dest.package_index});
        if (fam.wumpa && fruit && reach) {
            dest.wumpa_modes = reach;
            if (fam.wumpa == 2) {
                dest.wumpa_location = wumpa;
                J routes = J::array();
                for (int m = 0; m < 2; ++m)
                    if (reach & (1u << m)) routes.push_back(route_record(entry_id, mode_names[m], id, "wumpa"));
                family_check(wumpa, "wumpa", "Reach 10 Wumpa", routes);
            } else global_routes.push_back(GlobalRoute{physical, entry_id, id, reach});
        }
        // Item Box Locations (#133 PR 4e), after the track's other checks: a
        // retail track's frozen slots its tier creates (registry `boxes`, one
        // [code, tier] per placed slot), or a custom track's Item Box 1 to
        // min(weapon_crates, 15); a route per mode in the pad's order.
        if (out.item_boxes.present) {
            int slots = 0;
            const auto spots = out.spot_sets.find(dest.track_id);
            if (spots != out.spot_sets.end()) {
                // Hand-placed spots (A3-14): the picked numbers, each code
                // re-derived from the track and number; no crate seats.
                const bool custom = dest.retail_id < 0;
                need(dest.retail_id >= 0 || (dest.package_index >= 0 && dest.named_block >= 0),
                     "box spots need a retail track or a named custom track");
                need(custom == !spots->second.lev_sha256.empty() &&
                     (!custom || spots->second.lev_sha256 == out.packages[dest.package_index].lev_sha256),
                     "a box spot set's LEV pin does not match its custom track");
                int track = -1;
                if (!custom) {
                    const J &rows = registry["retail"][dest.retail_id]["boxes"];
                    need(rows.is_array() && !rows.empty(), "a retail track with box spots has no frozen box block");
                    track = (int)((rows[0][0].get<int64_t>() - AP_BOX_SPOT_RETAIL_BASE) / AP_BOX_SPOT_RETAIL_STRIDE);
                }
                const auto toasty = named_table.find("toasty-terrace");
                const bool toasty_spots = custom && toasty != named_table.end() && dest.named_block == toasty->second.block;
                const bool shared_catalog = spots->second.file_sha256 == kToastySharedSpots;
                const bool tt2 = shared_catalog || spots->second.file_sha256 == kToastyTT2Spots;
                need(toasty_spots == (tt2 || spots->second.file_sha256 == kToastyTT1Spots),
                     "unrecognized or misplaced Toasty Terrace spot catalog");
                const int ledge_rank = toasty_spots ? fire_rank(out, out.packages[dest.package_index].super_turbo_pads == 1) : 0;
                const bool mask_race = tt2 && AP_BoostTreeRanked(&out.capability.tree, out.capability.boost_mode) &&
                    (mode_bits & ((1u << AP_CONTENT_MODE_TROPHY) | (1u << AP_CONTENT_MODE_CTR)));
                const bool ledges_eligible = mask_race || ledge_rank;
                if (toasty_spots) {
                    const auto &package = out.packages[dest.package_index];
                    const char *relic_pin = relic_race && package.has_relic_files ? package.relic_lev_sha256 : nullptr;
                    const auto allowed = toasty_spot_pool(spots->second.lev_sha256, relic_pin, shared_catalog, ledges_eligible);
                    need(!spots->second.capped && spots->second.pool == (int)allowed.size() &&
                         std::all_of(spots->second.picked.begin(), spots->second.picked.end(),
                                     [&](int n) { return allowed.count(n); }),
                         "Toasty Terrace box pool disagrees with its capability or track");
                }
                for (int n : spots->second.picked) {
                    const int64_t code = custom ? ap_named_location_code(dest.named_block, AP_BoxSpot_NamedOffset(n))
                                                : (int64_t)AP_BoxSpot_RetailCode(track, n);
                    need(code > 0 && slots < AP_BOX_SPOT_MAX_NUMBER, "a box spot number has no location code");
                    dest.box_locations[slots] = code;
                    dest.box_number[slots] = n;
                    State::BoxSpot spot;
                    spot.number = n;
                    if (toasty_spots) {
                        spot.toasty_ledge = toasty_ledge(n);
                        spot.ledge_rank = ledge_rank;
                        spot.boost_with_mask = spot.toasty_ledge && mask_race;
                    }
                    need(out.box_spots.emplace(code, spot).second, "two box spots share a location");
                    ++slots;
                }
                dest.box_spots = 1;
                spots->second.used = true;
            } else if (dest.retail_id >= 0) {
                // Every retail track ships a spot file, so a plan with spot
                // sets names all of its retail pad tracks (A3-14).
                need(out.spot_sets.empty(), "a retail pad track has no box spot set");
                const J &rows = registry["retail"][dest.retail_id]["boxes"];
                need(rows.is_array() && rows.size() <= AP_NAMED_ITEM_BOX_SLOTS, "registry box rows exceed the slot ceiling");
                for (size_t b = 0; b < rows.size(); ++b)
                    if (rows[b][1].get<int>() <= out.item_boxes.shortcut_knowledge) {
                        dest.box_locations[b] = rows[b][0].get<int64_t>();
                        slots = (int)b + 1;
                    }
            } else if (dest.package_index >= 0) {
                const auto &pkg = out.packages[dest.package_index];
                const auto &descriptor = *packages.at(track.at("package_id").get<std::string>());
                const auto excluded = out.crate_exclusions.find(dest.track_id);
                std::vector<int> carried_ordinals;
                if (carry_rulings) {
                    const auto &catalog = registry.at("sanity_exclusions");
                    const std::string source = ruling_pin(out, descriptor, pkg.lev_sha256,
                        [&](const std::string &pin) { return catalog.contains(pin); });
                    if (!source.empty() && inherited_ruling_history(out, descriptor, pkg.lev_sha256))
                        for (const auto &crate : catalog.at(source))
                            if (crate.value("family", std::string("weapon_crate")) == "weapon_crate"
                                && crate.at("ordinal").get<int>() <= pkg.weapon_crates)
                                carried_ordinals.push_back(crate.at("ordinal").get<int>());
                }
                need(carried_ordinals.empty() || excluded != out.crate_exclusions.end(),
                     "fallback seating is missing carried crate exclusions");
                if (excluded != out.crate_exclusions.end()) {
                    auto &ex = excluded->second;
                    need(ex.lev == pkg.lev_sha256 && pkg.weapon_crates >= ex.ordinals.back(), "crate exclusions disagree with package");
                    need(ex.carried == !carried_ordinals.empty() && (!ex.carried || carried_ordinals == ex.ordinals),
                         "carried crate exclusions disagree with reviewed ordinals");
                    dest.box_excluded_count = (int)ex.ordinals.size();
                    dest.box_excluded_ordinals_only = ex.carried;
                    for (int n = 0; n < dest.box_excluded_count; ++n) {
                        dest.box_excluded[n] = ex.ordinals[n];
                        for (int axis = 0; axis < 3; ++axis) dest.box_excluded_pos[n][axis] = ex.positions[n][axis];
                    }
                    ex.used = true;
                }
                if (pkg.weapon_crates > 0 && has_sanity && p["sanity"].contains("exclusion_version")
                    && !inherited_ruling_history(out, descriptor, pkg.lev_sha256))
                    require_reviewed_fallback_exclusions(registry.at("sanity_exclusions"), pkg.lev_sha256, dest);
                // WF1: a LEV measured without weapon crates seats its fallback
                // boxes on the crates its frozen fill adds, at most 15.
                const int seat_crates = pkg.weapon_crates == 0 && pkg.fill_weapon_count ? pkg.fill_weapon_count
                                                                                         : pkg.weapon_crates;
                int limit = seat_crates;
                // A reviewed pickup prefix bounds the LEV's own crates only.
                if (const auto *counts = reviewed_pickup_counts(out, descriptor, pkg.lev_sha256))
                    if (seat_crates == pkg.weapon_crates) limit = std::min(limit, counts->at(0).get<int>());
                const auto *past_prefix = std::upper_bound(dest.box_excluded,
                    dest.box_excluded + dest.box_excluded_count, limit);
                slots = box_seats(limit - (int)(past_prefix - dest.box_excluded));
                slots = std::min(slots, out.item_boxes.box_count);
                dest.box_crates = slots ? seat_crates : 0;
                dest.box_reviewed_crates = slots && limit < seat_crates ? limit : 0;
                for (int b = 0; b < slots; ++b)
                    dest.box_locations[b] = dest.named_block >= 0
                        ? ap_named_location_code(dest.named_block, AP_NAMED_OFF_ITEM_BOX_1 + b)
                        : 35017000 + 15 * (dest.custom_slot - 1) + b;
                if (p["item_boxes"].contains("seat_spots")) {
                    const auto replacements = out.seat_spot_sets.find(dest.track_id);
                    const auto &catalog = registry.at("seat_spots_v2");
                    const auto reviewed = catalog.find(pkg.lev_sha256);
                    std::vector<int> picked;
                    for (int b = 0; reviewed != catalog.end() && b < slots; ++b) {
                        const int excluded_count = (int)(past_prefix - dest.box_excluded);
                        const long ordinal = AP_BoxSeat_Original(
                            (long)(((long long)b * (limit - excluded_count)) / slots),
                            dest.box_excluded, excluded_count) + 1;
                        const auto placement = reviewed->find(std::to_string(ordinal));
                        if (placement == reviewed->end()) continue;
                        picked.push_back(b + 1);
                        dest.box_seat_spots |= 1u << b;
                        State::BoxSpot spot;
                        spot.number = b + 1;
                        spot.reviewed = &*placement;
                        need(out.box_spots.emplace(dest.box_locations[b], spot).second,
                             "two box spots share a location");
                    }
                    if (replacements == out.seat_spot_sets.end()) {
                        need(picked.empty(), "missing reviewed seat spots");
                    } else {
                        need(picked == replacements->second, "seat spots disagree with reviewed fallback seats");
                        out.seat_spot_sets.erase(replacements);
                    }
                }
            }
            dest.box_count = slots;
            for (int b = 0; b < slots; ++b) {
                if (!dest.box_locations[b]) continue;
                J routes = J::array();
                for (int k = 0; k < dest.mode_count; ++k) routes.push_back(route_record(entry_id, mode_names[dest.modes[k]], id, "box"));
                family_check(dest.box_locations[b], "box",
                             "Item Box " + std::to_string(dest.box_spots ? dest.box_number[b] : b + 1), routes);
            }
        }
        // Complete One Lap (#344): every mode of the pad has laps.
        if (plan_laps) {
            dest.lap_location = lap_code(dest.retail_id, dest.cortex, dest.named_block, dest.custom_slot);
            for (int k = 0; k < dest.mode_count; ++k)
                lap_uses.push_back(LapUse{track_id, check_title, entry_id, id, mode_names[dest.modes[k]], "", "", dest.lap_location});
        }
        if (!keys) starting_entry = true;
    }
    // Cups (#133 PR 5): tracks raced only as legs take their identities here,
    // once, and list the trophy mode only.
    for (const auto &pair : leg_tracks) {
        if (used_tracks.count(pair.first)) continue;
        const J &track = *tracks.at(pair.first);
        const ctr_content_leg &leg = pair.second.leg;
        need(!track.contains("letters"), "origin letters require a standalone CTR Challenge");
        need(!track.contains("placed_letters"), "placed letters require a standalone CTR Challenge");
        need(track.at("modes") == J::array({"trophy"}) && track.at("capabilities") == J::array({"trophy"}) &&
             track.at("field_size") == 8, "a track raced only in cups lists the trophy mode only");
        if (leg.retail_id >= 0) need(retail_ids.insert(leg.retail_id).second, "unknown or duplicate retail track");
        // A Cortex Vortex raced only in cups is still scanned and armed.
        else if (leg.cortex) { need(!cortex_seen, "Cortex Vortex metadata mismatch"); cortex_seen = true; out.cortex = true; }
        else {
            need(custom_slots.insert(leg.custom_slot).second, "custom metadata mismatch");
            if (leg.named_block >= 0) need(named_blocks.insert(leg.named_block).second, "duplicate named block");
            used_packages.insert(out.packages[leg.package_index].id);
        }
        used_tracks.insert(pair.first);
    }
    for (const auto &pair : leg_tracks)
        if (pair.second.leg.package_index >= 0) used_packages.insert(out.packages[pair.second.leg.package_index].id);
    // The first five cups are the Gem Cups, Red first (one generator row 2).
    // A seed with fewer than five may hold the Purple Gem Cup first and then
    // Red onward (A3-25, the boss gauntlet); the pads are per colour, so the
    // order of the colours changes nothing else here.
    {
        std::set<int> rest = gem_colours;
        const bool purple_first = gem_colours.size() < 5 && rest.erase(4) != 0 &&
                                  (rest.empty() || *rest.rbegin() == (int)rest.size() - 1);
        need((gem_colours.empty() || *gem_colours.rbegin() == (int)gem_colours.size() - 1 || purple_first) &&
             (cup_names.empty() || gem_colours.size() == 5), "a plan's first five cups are the Gem Cups, Red first");
    }
    // `Cup Leg Victory`: a route per occurrence, in the plan's entry order,
    // then leg order (apworld content_cups.leg_victories).
    {
        std::map<std::string, size_t> entry_order;
        for (size_t i = 0; i < p["entries"].size(); ++i) entry_order[p["entries"][i].at("id").get<std::string>()] = i;
        std::stable_sort(leg_uses.begin(), leg_uses.end(), [&](const LegUse &a, const LegUse &b) {
            return entry_order.at(a.entry) < entry_order.at(b.entry); });
        std::vector<std::string> order;
        std::map<std::string, J> victories;
        for (const auto &use : leg_uses) {
            const LegTrack &info = leg_tracks.at(use.track);
            if (!victories.count(use.track)) {
                order.push_back(use.track);
                victories[use.track] = J{{"location", info.leg.victory}, {"owner", use.track}, {"kind", "cup_leg"},
                                         {"display_name", info.title + ": Cup Leg Victory"}, {"routes", J::array()}};
            }
            victories[use.track]["routes"].push_back(J{{"entry_id", use.entry}, {"mode", "cup"}, {"leg_id", use.leg},
                                                       {"encounter_id", nullptr}, {"own_pad_id", use.pad}, {"award", "leg_win"}});
        }
        for (const auto &track : order)
            need(expected_checks.emplace(victories[track]["location"].get<int64_t>(), victories[track]).second, "duplicate check identity");
    }
    // Boss garages (#133 PR 6), apworld content_bosses.build: one encounter
    // per ordinary garage, then N. Oxide's two unless Oxide is disabled, each
    // naming a `boss_race` entry (venue, three laps, the garage's own boss with
    // the retail driving profile and the inherited kit), a requirement and its
    // frozen completion check. A venue raced nowhere else is a trophy-only
    // track record. The requirement predicates need the item ledger and are
    // checked after it.
    std::map<int64_t, std::vector<J>> boss_hits; // Hit check of the racer -> its boss routes
    const auto hit_code = [&](int racer) -> int64_t {
        return racer < AP_CUSTOM_RACER_FIRST ? 35025000 + racer : out.custom_racers[racer - AP_CUSTOM_RACER_FIRST].item; };
    J boss_requirement_ids = J::array();     // per encounter, checked after the ledger
    if (out.bosses.present) {
        const J &encs = p["encounters"];
        const size_t count = out.bosses.oxide_goal == 3 ? 4u : 6u;
        need(encs.is_array() && encs.size() == count, "encounter count does not match the bosses record");
        std::set<int> drawn;
        J oxide_opponent; // N. Oxide's Challenge's opponent record (J11)
        // The venue a track id names. A custom one is a track the plan races
        // elsewhere, with computer racers.
        const auto open_venue = [&](const std::string &track_id) {
            ctr_content_venue v{-1, 0, -1, {}};
            need(track_id.size() < sizeof v.track_id, "unknown boss venue");
            std::snprintf(v.track_id, sizeof v.track_id, "%s", track_id.c_str());
            if (track_id == "cortex_vortex") v.cortex = 1;
            else if (track_id.rfind("custom/", 0) == 0) {
                need(tracks.count(track_id) && used_tracks.count(track_id), "a custom boss venue the plan does not race");
                const std::string package_id = text(tracks.at(track_id)->at("package_id"));
                need(package_index.count(package_id), "a custom boss venue without its package");
                v.package = package_index.at(package_id);
                need(out.packages[v.package].ai_nav == 1 && out.packages[v.package].checkpoints >= 2, "a custom boss venue without computer racers");
            } else {
                for (int level = 0; level < AP_BOSS_VENUE_TRACKS; ++level) if (track_id == "retail:" + std::to_string(level)) v.retail = level;
                need(v.retail >= 0, "unknown boss venue");
            }
            return v;
        };
        // A venue raced nowhere else has a trophy-only record of its own.
        const auto venue_track = [&](const std::string &track_id, int level) {
            need(tracks.count(track_id), "a boss venue the plan does not list");
            if (used_tracks.count(track_id)) return;
            const J &track = *tracks.at(track_id);
            if (level == kCortexVenue) {
                const J &row = registry["cortex_vortex"];
                // `standalone_laps` (A4-13) is inert on a venue raced
                // nowhere else; accept it bounds-checked, then compare.
                J held = track;
                int ignored_standalone, ignored_relic;
                cortex_lap_fields(held, ignored_standalone, ignored_relic);
                need(!cortex_seen && held == J{{"id", row["id"]}, {"origin", "cortex_vortex"}, {"package_id", row["package_id"]},
                                                {"display_name", row["name"]}, {"laps", row["laps"]}, {"modes", J::array({"trophy"})},
                                                {"capabilities", J::array({"trophy"})}, {"field_size", 8}},
                     "a boss venue raced nowhere else is not its trophy-only record");
                cortex_seen = true;
            } else {
                need(retail_ids.insert(level).second &&
                     track == J{{"id", track_id}, {"origin", "retail"}, {"retail_id", level}, {"display_name", registry["retail"][level]["name"]},
                                {"laps", AP_CONTENT_RETAIL_LAPS}, {"modes", J::array({"trophy"})},
                                {"capabilities", J::array({"trophy"})}, {"field_size", 8}},
                     "a boss venue raced nowhere else is not its trophy-only record");
            }
            used_tracks.insert(track_id);
        };
        for (size_t k = 0; k < count; ++k) {
            const int g = k < 4 ? (int)k : 4, index = k < 5 ? 0 : 1;
            const J &enc = encs[k];
            fields(enc, {"id", "pad_id", "index", "entry_id", "requirement_id", "completion_location"});
            const std::string eid = "encounter/garage:" + std::to_string(g) + "/" + std::to_string(index);
            const std::string nid = "entry/boss:" + std::to_string(g) + "/" + std::to_string(index);
            const std::string pad = "garage:" + std::to_string(g);
            need(enc["id"] == eid && enc["pad_id"] == pad && enc["index"] == index && enc["entry_id"] == nid &&
                 enc["completion_location"] == kBossCodes[k], "encounter record does not match its garage");
            need(entries.count(nid) && used_entries.insert(nid).second, "an encounter names no boss race entry");
            const J &entry = *entries.at(nid);
            // Boss cups (#133 PR 6b): four legs against the garage's own boss
            // alone, boss AI on every leg; a points win completes the garage.
            // Each leg is a certified venue for this garage (as a Boss Track
            // Shuffle venue), the four are different, three laps each, or one
            // each with one_lap_cups (A3-6, ruled 2026-11-06: a boss cup
            // follows the same lap setting as other cups, on its own three
            // laps; the same plan-wide switch as the ordinary cup legs). The
            // garage's cup pad (ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD
            // + g)) carries the legs into the content-cup machinery.
            const bool cup_garage = g < 4 && out.bosses.cup[g];
            need(g < 4 || entry["kind"] != "boss_cup", "N. Oxide's encounters hold no boss cup");
            need(cup_garage == (entry["kind"] == "boss_cup"), "boss cup garages do not match the bosses record");
            if (cup_garage) {
                fields(entry, {"id", "kind", "legs", "opponent"});
                need(out.bosses.extended ||
                     entry["opponent"] == J{{"role", "opponent"}, {"slot", 1}, {"character_id", kBossOpponents[k]},
                                           {"driving_profile", "retail"}, {"attack_profile", "inherited"}},
                     "boss cup entry does not match its garage's retail opponent");
                // One racer and one weapon set through all four races. The kit
                // keeps the garage's retail segment starts, as on its home track;
                // each leg maps them onto its own restart points at race start.
                int cup_racer = kBossOpponents[k];
                if (out.bosses.extended) {
                    cup_racer = boss_opponent(entry["opponent"], k, g, AP_BOSS_VENUE_RESTART_POINTS[AP_BOSS_VENUE_GARAGE[g].homeLevel],
                                              out.bosses, out.custom_racers.size(), out.kits[g]);
                    out.bosses.opponent[g] = cup_racer;
                }
                const J &legs = entry["legs"];
                need(legs.is_array() && legs.size() == AP_CONTENT_CUP_LEGS, "a boss cup races four legs");
                ctr_content_pad &cp = out.garage_cups[g];
                cp = ctr_content_pad{};
                cp.physical = AP_CONTENT_GARAGE_CUP_PAD + g; cp.hub = 26 + g; cp.occupied = 1; cp.cup = 1;
                cp.cup_index = -1; cp.retail_id = -1; cp.package_index = -1; cp.named_block = -1; cp.racer_lock = -1;
                cp.trophy_location = kBossCodes[k];
                copy(cp.entry_id, J(nid)); copy(cp.track_id, J(eid));
                copy(cp.display_name, J(std::string(kBossNames[k]).substr(0, std::string(kBossNames[k]).find(':'))));
                std::set<std::string> seen_legs;
                for (size_t n = 0; n < AP_CONTENT_CUP_LEGS; ++n) {
                    const J &leg = legs[n];
                    fields(leg, {"id", "track_id", "laps"});
                    const std::string lid = nid + "/leg:" + std::to_string(n);
                    const std::string ltrack = text(leg["track_id"]);
                    need(leg["id"] == lid && seen_legs.insert(ltrack).second,
                         "a boss cup leg is not its garage's leg, or repeats a track");
                    const int leg_laps = number(leg["laps"], 1, 7);
                    need(leg_laps == AP_CONTENT_RETAIL_LAPS || leg_laps == AP_CONTENT_BOSS_CUP_SHORT_LAPS,
                         "a boss cup leg races neither three laps nor the shortened-cup lap");
                    {
                        const int now = leg_laps == AP_CONTENT_BOSS_CUP_SHORT_LAPS ? 1 : 0;
                        need(shortened < 0 || shortened == now, "cup legs shorten their laps in some legs and not in others");
                        shortened = now;
                    }
                    int points = -1;
                    if (ltrack == "cortex_vortex") points = kCortexRestartPoints;
                    else if (ltrack.rfind("custom/", 0) == 0) {
                        need(tracks.count(ltrack) && used_tracks.count(ltrack), "a custom boss cup leg the plan does not race");
                        const ctr_content_package &pkg = out.packages[package_index.at(text(tracks.at(ltrack)->at("package_id")))];
                        need(pkg.ai_nav == 1, "a custom boss cup leg without AI navigation");
                        points = pkg.checkpoints;
                    } else if (ltrack.rfind("retail:", 0) == 0 && ltrack.size() <= 9) {
                        const std::string digits = ltrack.substr(7);
                        need(!digits.empty() && std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }) &&
                             (digits.size() == 1 || digits[0] != '0'), "unknown boss venue");
                        const int lv = std::stoi(digits);
                        need(lv < 18 && AP_BossVenueTrackKnown(lv), "unknown boss venue");
                        need(lv < 16, "a boss cup leg is not a Trophy track");
                        points = AP_BOSS_VENUE_RESTART_POINTS[lv];
                    } else need(false, "unknown boss venue");
                    need(points >= 1 && AP_BossVenueScheduleFits(g, points), "a boss cup leg that cannot carry the boss's attack");
                    need(tracks.count(ltrack), "a boss venue the plan does not list");
                    if (!used_tracks.count(ltrack)) {
                        const J &track = *tracks.at(ltrack);
                        if (ltrack == "cortex_vortex") {
                            const J &row = registry["cortex_vortex"];
                            // `standalone_laps` (A4-13) is inert on a venue raced
                            // nowhere else; accept it bounds-checked, then compare.
                            J held = track;
                            int ignored_standalone, ignored_relic;
                            cortex_lap_fields(held, ignored_standalone, ignored_relic);
                            need(!cortex_seen && held == J{{"id", row["id"]}, {"origin", "cortex_vortex"}, {"package_id", row["package_id"]},
                                                            {"display_name", row["name"]}, {"laps", row["laps"]}, {"modes", J::array({"trophy"})},
                                                            {"capabilities", J::array({"trophy"})}, {"field_size", 8}},
                                 "a boss venue raced nowhere else is not its trophy-only record");
                            cortex_seen = true; out.cortex = true;
                        } else {
                            const int lv = std::stoi(ltrack.substr(7));
                            need(retail_ids.insert(lv).second &&
                                 track == J{{"id", ltrack}, {"origin", "retail"}, {"retail_id", lv}, {"display_name", registry["retail"][lv]["name"]},
                                            {"laps", AP_CONTENT_RETAIL_LAPS}, {"modes", J::array({"trophy"})},
                                            {"capabilities", J::array({"trophy"})}, {"field_size", 8}},
                                 "a boss venue raced nowhere else is not its trophy-only record");
                        }
                        used_tracks.insert(ltrack);
                    }
                    if (ltrack == "cortex_vortex") out.cortex = true;
                    ctr_content_leg l = leg_track(ltrack).leg;
                    l.victory = 0; l.laps = leg_laps;
                    copy(l.leg_id, J(lid));
                    if (plan_laps) {
                        std::string title;
                        l.lap = venue_lap(ltrack, title);
                        lap_uses.push_back(LapUse{ltrack, title, nid, pad, "boss_cup", lid, eid, l.lap});
                    }
                    {
                        std::string title;
                        l.wumpa = wumpa_code(ltrack, title);
                        if (l.wumpa) wumpa_uses.push_back(RaceUse{ltrack, title, nid, pad, "boss_cup", lid, eid, l.wumpa});
                    }
                    cp.legs[n] = l;
                    out.bosses.cup_points[g][n] = points;
                }
                out.bosses.venues[g] = AP_BOSS_VENUE_GARAGE[g].homeLevel;
                const J route{{"entry_id", nid}, {"mode", "boss_cup"}, {"leg_id", nullptr}, {"encounter_id", eid}, {"own_pad_id", pad}, {"award", "win"}};
                need(expected_checks.emplace(kBossCodes[k], J{{"location", kBossCodes[k]}, {"owner", eid}, {"kind", "boss_cup"},
                                                              {"display_name", kBossNames[k]}, {"routes", J::array({route})}}).second,
                     "duplicate check identity");
                J hit = route; hit["award"] = "hit";
                boss_hits[hit_code(cup_racer)].push_back(hit);
                boss_requirement_ids.push_back(enc["requirement_id"]);
                continue;
            }
            fields(entry, {"id", "kind", "track_id", "laps", "opponent"});
            need(entry["kind"] == "boss_race" && entry["laps"] == AP_CONTENT_RETAIL_LAPS &&
                 (out.bosses.extended ||
                  entry["opponent"] == J{{"role", "opponent"}, {"slot", 1}, {"character_id", kBossOpponents[k]},
                                        {"driving_profile", "retail"}, {"attack_profile", "inherited"}}),
                 "boss race entry does not match its garage's retail opponent");
            const std::string track_id = text(entry["track_id"]);
            int level = -1;
            // #133 PR 6b: an ordinary garage may race a custom track the plan
            // also races on a pad or in a cup (its record is checked there),
            // served on the garage's home LevelID, by its stated restart point
            // count; Cortex Vortex by its bundled count.
            int custom_package = -1;
            ctr_content_venue oxide_venue{-1, 0, -1, {}};
            if (g < 4 && track_id.rfind("custom/", 0) == 0) {
                need(out.bosses.track_shuffle, "a custom boss venue needs track_shuffle");
                need(tracks.count(track_id) && used_tracks.count(track_id), "a custom boss venue the plan does not race");
                const std::string package_id = text(tracks.at(track_id)->at("package_id"));
                need(package_index.count(package_id), "a custom boss venue without its package");
                custom_package = package_index.at(package_id);
                const ctr_content_package &pkg = out.packages[custom_package];
                need(pkg.ai_nav == 1 && pkg.checkpoints >= 1 && AP_BossVenueScheduleFits(g, pkg.checkpoints),
                     "a custom boss venue that cannot carry the boss's attack");
                need(out.bosses.repeats || drawn.insert(1000 + custom_package).second, "boss venues repeat without repeats");
                out.bosses.venue_package[g] = custom_package;
                out.bosses.venue_points[g] = pkg.checkpoints;
                out.bosses.venues[g] = AP_BOSS_VENUE_GARAGE[g].homeLevel;
            }
            else if (g == 4) {
                oxide_venue = open_venue(track_id);
                need(oxide_venue.package < 0 || out.bosses.final_record, "unknown boss venue");
                level = oxide_venue.cortex ? kCortexVenue : oxide_venue.retail;
            }
            else if (track_id == "cortex_vortex") level = kCortexVenue;
            else if (track_id.rfind("retail:", 0) == 0 && track_id.size() <= 9) {
                const std::string digits = track_id.substr(7);
                need(!digits.empty() && std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }) &&
                     (digits.size() == 1 || digits[0] != '0'), "unknown boss venue");
                level = std::stoi(digits);
                need(level < 18 && AP_BossVenueTrackKnown(level), "unknown boss venue");
            } else need(false, "unknown boss venue");
            if (g < 4 && custom_package >= 0) {
                // checked above
            } else if (g < 4 && level == kCortexVenue) {
                need(out.bosses.track_shuffle && AP_BossVenueScheduleFits(g, kCortexRestartPoints),
                     "Cortex Vortex as a garage venue needs track_shuffle");
                need(out.bosses.repeats || drawn.insert(level).second, "boss venues repeat without repeats");
                out.bosses.venue_cortex[g] = 1;
                out.cortex = true; // the bundled pair is scanned and measured at connect
                out.bosses.venue_points[g] = kCortexRestartPoints;
                out.bosses.venues[g] = AP_BOSS_VENUE_GARAGE[g].homeLevel;
            } else if (g < 4) {
                need(level >= 0, "an ordinary garage races a retail venue");
                if (out.bosses.track_shuffle) need(AP_BossVenueCertified(g, level), "a boss venue that cannot carry the boss's attack");
                else need(level == AP_BOSS_VENUE_GARAGE[g].homeLevel, "without track_shuffle a boss races its home track");
                need(out.bosses.repeats || drawn.insert(level).second, "boss venues repeat without repeats");
                out.bosses.venues[g] = level;
            } else if (index == 0) {
                need(out.bosses.final_record || level == kOxideStationLevel, "N. Oxide's Challenge races Oxide Station");
                out.bosses.first = oxide_venue;
            } else {
                need(out.bosses.final_record || level == kOxideStationLevel || level == kCortexVenue,
                     "N. Oxide's Final Challenge races Cortex Vortex or Oxide Station");
                out.bosses.final_track = level == kOxideStationLevel ? CTR_CFG_OXIDE_FINAL_OXIDE_STATION
                                         : level == kCortexVenue ? CTR_CFG_OXIDE_FINAL_CORTEX_VORTEX : CTR_CFG_OXIDE_FINAL_OTHER;
                out.bosses.final.leg_count = 1;
                out.bosses.final.legs[0] = oxide_venue;
            }
            // J11 (decisions 7 and 9): the racer this encounter seats and its
            // kit, recomputed where native can and range-checked where the
            // apworld drew. Without the record's opponent and kit keys the
            // retail opponent was checked above.
            int racer = kBossOpponents[k];
            if (out.bosses.extended) {
                const int points = g == 4 ? 0 : custom_package >= 0 ? out.packages[custom_package].checkpoints
                                               : level == kCortexVenue ? kCortexRestartPoints : AP_BOSS_VENUE_RESTART_POINTS[level];
                racer = boss_opponent(entry["opponent"], k, g, points, out.bosses, out.custom_racers.size(), g == 4 ? out.final_kit : out.kits[g]);
                if (g < 4) {
                    out.bosses.opponent[g] = racer;
                    // character_home_track: the racer races on their own home track.
                    need(!out.bosses.home_venues || (custom_package < 0 && level == kRacerHomeLevel[racer <= kOxide ? racer : out.custom_racers[racer - AP_CUSTOM_RACER_FIRST].base]),
                         "with character_home_track a garage's venue is not its racer's home track");
                } else if (index == 0) {
                    out.bosses.final_opponent = racer;
                    oxide_opponent = entry["opponent"];
                } else
                    need(entry["opponent"] == oxide_opponent, "N. Oxide's two encounters seat different racers or kits");
            }
            venue_track(track_id, level);
            if (plan_laps) {
                std::string title;
                out.bosses.lap[k] = venue_lap(track_id, title);
                // A6-48: the Final Challenge (k 5, after every other lap
                // route) pays a lap only for a track some other race reaches.
                if (final_only && eid == kFinalEncounter &&
                    std::none_of(lap_uses.begin(), lap_uses.end(), [&](const LapUse &u) { return u.track == track_id; }))
                    out.bosses.lap[k] = 0;
                if (out.bosses.lap[k])
                    lap_uses.push_back(LapUse{track_id, title, nid, pad, "boss_race", "", eid, out.bosses.lap[k]});
            }
            {
                std::string title;
                out.bosses.wumpa[k] = wumpa_code(track_id, title);
                if ((safe_pickups || final_only) && !repeatable_tracks.count(track_id)) out.bosses.wumpa[k] = 0;
                if (out.bosses.wumpa[k])
                    wumpa_uses.push_back(RaceUse{track_id, title, nid, pad, "boss_race", "", eid, out.bosses.wumpa[k]});
            }
            const J route{{"entry_id", nid}, {"mode", "boss_race"}, {"leg_id", nullptr}, {"encounter_id", eid}, {"own_pad_id", pad}, {"award", "win"}};
            need(expected_checks.emplace(kBossCodes[k], J{{"location", kBossCodes[k]}, {"owner", eid}, {"kind", "boss_race"},
                                                          {"display_name", kBossNames[k]}, {"routes", J::array({route})}}).second,
                 "duplicate check identity");
            // Decision 9: a Hit route follows the racer this encounter seats.
            // A surprise finalist can take N. Oxide's seat in the final.
            J hit = route; hit["award"] = "hit";
            if (k < 5 || !out.bosses.final_record || finale_seats(p["bosses"]["final"], racer)) boss_hits[hit_code(racer)].push_back(hit);
            boss_requirement_ids.push_back(enc["requirement_id"]);
        }
        // Decision 7: the four garage racers and N. Oxide's are pairwise
        // distinct, and composed garage kits are four different kits.
        if (out.bosses.extended) {
            std::set<int> racers;
            for (int g = 0; g < 4; ++g) racers.insert(out.bosses.opponent[g]);
            if (out.bosses.final_opponent >= 0) racers.insert(out.bosses.final_opponent);
            need(racers.size() == (out.bosses.final_opponent >= 0 ? 5u : 4u), "two boss encounters seat the same racer");
            if (out.bosses.kit_shuffle) {
                std::set<std::vector<int>> kits;
                for (int g = 0; g < 4; ++g) {
                    std::vector<int> weapons;
                    for (const auto &seg : out.kits[g]) weapons.push_back(seg.weapon);
                    kits.insert(weapons);
                }
                need(kits.size() == 4, "two boss garages carry the same kit");
            }
        }
        ctr_content_final &fin = out.bosses.final;
        if (out.bosses.oxide_goal != 3 && !out.bosses.final_record) {
            int ident[AP_HIT_BOSS_CODES];
            for (int g = 0; g < 4; ++g) ident[g] = out.bosses.opponent[g];
            ident[4] = ident[5] = out.bosses.final_opponent;
            AP_RosterChaosLineup(ident, fin.rivals);
            fin.rival_count = out.bosses.final_chaos ? AP_CONTENT_FINAL_RIVALS : 1;
        }
        if (out.bosses.final_record) {
            const J &f = p["bosses"]["final"];
            fields(f, {"legs", "rivals", "surprise", "kits"});
            need(f["legs"].is_array() && (f["legs"].size() == 1 || f["legs"].size() == 2), "bosses.final.legs needs one or two tracks");
            fin.leg_count = (int)f["legs"].size();
            need(text(f["legs"][0]) == fin.legs[0].track_id, "bosses.final and its encounter name different tracks");
            if (fin.leg_count == 2) {
                const std::string second = text(f["legs"][1]);
                need(second != fin.legs[0].track_id, "bosses.final races one track twice");
                fin.legs[1] = open_venue(second);
                if (fin.legs[1].cortex) out.cortex = true;
                venue_track(second, fin.legs[1].cortex ? kCortexVenue : fin.legs[1].retail);
                // Checks other races gave this track are paid here too.
                for (const auto &use : lap_uses) if (use.track == second) fin.leg_lap = use.code;
                for (const auto &use : wumpa_uses) if (use.track == second) fin.leg_wumpa = use.code;
            }
            const J &rivals = f["rivals"];
            need(rivals.is_array() && (rivals.size() == 1 || rivals.size() == 2 || rivals.size() == AP_CONTENT_FINAL_RIVALS),
                 "bosses.final.rivals needs one, two or five racers");
            fin.rival_count = (int)rivals.size();
            std::set<int> seated;
            J hidden = J::array();
            for (int i = 0; i < fin.rival_count; ++i) {
                const int racer = fin.rivals[i] = number(rivals[i], 0, kOxide + (int)out.custom_racers.size());
                need(seated.insert(racer).second, "bosses.final seats a racer twice");
                fin.hidden[i] = out.surprise.count(racer) != 0;
                if (fin.hidden[i]) hidden.push_back(racer);
                const bool garage = racer == out.bosses.final_opponent || std::count(out.bosses.opponent, out.bosses.opponent + 4, racer);
                need(garage != (fin.hidden[i] != 0), fin.hidden[i] ? "a surprise finalist also races for a garage"
                                                                  : "a finalist is no garage's racer and no surprise");
            }
            need(hidden == f["surprise"], "bosses.final.surprise is not in the order of its rivals");
            const J &kits = f["kits"];
            need(kits.is_array() && kits.size() == (fin.rival_count == 2 ? 2u : 1u), "bosses.final.kits does not match its field");
            for (size_t i = 0; i < kits.size(); ++i) {
                need(i == 0 || !kits[i].is_null(), "the second finalist has no kit");
                if (kits[i].is_null()) continue;
                need(ap_boss_parse_schedule(kits[i], out.finale_kits[i], AP_BOSS_FINAL_SEGMENTS) == AP_BOSS_FINAL_SEGMENTS,
                     "bosses.final kit is not its segment count of six integers each");
                const char *why = AP_BossFinalKitProblem(out.finale_kits[i], AP_BOSS_FINAL_SEGMENTS);
                need(!why, std::string("bosses.final kit: ") + (why ? why : ""));
                out.finale_kit_on[i] = true;
            }
        }
    }
    // `Complete One Lap` (#344): one check per raced track, a route per
    // standalone mode, per cup leg and per boss race, in the plan's entry
    // order, then mode or leg order (apworld content_laps.checks).
    if (plan_laps) {
        std::map<std::string, size_t> entry_order;
        for (size_t i = 0; i < p["entries"].size(); ++i) entry_order[p["entries"][i].at("id").get<std::string>()] = i;
        std::stable_sort(lap_uses.begin(), lap_uses.end(), [&](const LapUse &a, const LapUse &b) {
            return entry_order.at(a.entry) < entry_order.at(b.entry); });
        std::vector<std::string> order;
        std::map<std::string, J> lap_checks;
        for (const auto &use : lap_uses) {
            if (!lap_checks.count(use.track)) {
                order.push_back(use.track);
                lap_checks[use.track] = J{{"location", use.code}, {"owner", use.track}, {"kind", "lap"},
                                          {"display_name", use.title + ": Complete One Lap"}, {"routes", J::array()}};
            }
            need(lap_checks[use.track]["location"] == use.code, "a track's lap check has two codes");
            lap_checks[use.track]["routes"].push_back(J{{"entry_id", use.entry}, {"mode", use.mode},
                                                        {"leg_id", use.leg.empty() ? J(nullptr) : J(use.leg)},
                                                        {"encounter_id", use.encounter.empty() ? J(nullptr) : J(use.encounter)},
                                                        {"own_pad_id", use.pad}, {"award", "lap"}});
        }
        for (const auto &track : order)
            need(expected_checks.emplace(lap_checks[track]["location"].get<int64_t>(), lap_checks[track]).second, "duplicate check identity");
    }
    // Row 10i (apworld content_race_routes.extend): after a check's own pad
    // routes, a route per cup leg and boss race in plan entry order, then leg
    // order. Reach 10 Wumpa takes every cup leg and boss race on a track that
    // can reach ten fruit, and a track no pad reaches takes its check here.
    // The rungs of a track with a Trophy Race take its cup legs, never a boss
    // race. A cup leg track with no rungs of its own (no pad, or a pad without
    // a Trophy Race) has none, unless cup_only_podium_rungs is on (rulings of
    // 2026-11-02): then it takes the seed's rungs, routed from those legs
    // only. The plan carries no flag for it: a
    // podium check whose routes are all cup leg routes is the option on
    // (apworld content_race_routes.cup_only_on).
    {
        bool cup_only_rungs = false;
        if (fam.podium && p["checks"].is_array())
            for (const auto &c : p["checks"]) {
                if (!c.is_object() || !c.contains("kind") || c["kind"] != "podium" || !c.contains("routes") ||
                    !c["routes"].is_array() || c["routes"].empty())
                    continue;
                bool all_legs = true;
                for (const auto &r : c["routes"])
                    all_legs = all_legs && r.is_object() && r.contains("leg_id") && !r["leg_id"].is_null();
                cup_only_rungs = cup_only_rungs || all_legs;
            }
        // A plan track's five rung codes in SLOT_ORDER: retail rows, the
        // named block's offsets, or the generic slot's family.
        auto rung_codes = [&](const std::string &track_id, int64_t codes[5]) {
            const J &track = *tracks.at(track_id);
            if (track.at("origin") == "retail" || track.at("origin") == "cortex_vortex") {
                const J &row = track.at("origin") == "cortex_vortex" ? registry["cortex_vortex"]
                                                                     : registry["retail"][number(track["retail_id"], 0, 17)];
                for (int k = 0; k < 5; ++k) codes[k] = row["podium"][k].get<int64_t>();
            } else if (track.contains("named_block")) {
                const int block = number(track["named_block"], 0, AP_NAMED_BLOCK_LIMIT - 1);
                for (int k = 0; k < 5; ++k) codes[k] = ap_named_location_code(block, AP_NAMED_OFF_HELD_1ST + k);
            } else {
                const int s = number(track["custom_slot"], 1, AP_CONTENT_MAX_PACKAGES) - 1;
                for (int k = 0; k < 5; ++k) codes[k] = registry["custom_podium_locations"][s][k].get<int64_t>();
            }
        };
        std::map<std::string, size_t> entry_order;
        for (size_t i = 0; i < p["entries"].size(); ++i) entry_order[p["entries"][i].at("id").get<std::string>()] = i;
        std::stable_sort(wumpa_uses.begin(), wumpa_uses.end(), [&](const RaceUse &a, const RaceUse &b) {
            return entry_order.at(a.entry) < entry_order.at(b.entry); });
        std::stable_sort(rung_uses.begin(), rung_uses.end(), [&](const RungUse &a, const RungUse &b) {
            return entry_order.at(a.entry) < entry_order.at(b.entry); });
        auto leg_route = [](const std::string &entry, const char *mode, const std::string &leg, const std::string &encounter,
                            const std::string &pad, const char *award) {
            return J{{"entry_id", entry}, {"mode", mode}, {"leg_id", leg.empty() ? J(nullptr) : J(leg)},
                     {"encounter_id", encounter.empty() ? J(nullptr) : J(encounter)}, {"own_pad_id", pad}, {"award", award}};
        };
        for (const auto &use : rung_uses) {
            bool own_rungs = false;
            for (const auto &pad : out.pads) {
                if (!pad.occupied || pad.cup || pad.crystal || use.track != pad.track_id) continue;
                for (int r = 0; r < 5; ++r) {
                    if (!pad.rung_locations[r]) continue;
                    own_rungs = true;
                    const auto it = expected_checks.find(pad.rung_locations[r]);
                    need(it != expected_checks.end(), "a rung code without its check");
                    it->second["routes"].push_back(leg_route(use.entry, "cup", use.leg, "", use.pad, rung_keys[r]));
                }
            }
            if (own_rungs || !cup_only_rungs) continue;
            // A cup leg track with no rungs of its own: its rungs, created at
            // its first leg, and the leg's own codes for the runtime.
            int64_t codes[5] = {};
            rung_codes(use.track, codes);
            const J &track = *tracks.at(use.track);
            const std::string title = text(track.contains("room_title") ? track["room_title"] : track.at("display_name"), false);
            ctr_content_leg *leg = nullptr;
            for (auto &cup : out.pads)
                if (cup.occupied && cup.cup && use.entry == cup.entry_id)
                    for (int n = 0; n < AP_CONTENT_CUP_LEGS; ++n)
                        if (use.leg == cup.legs[n].leg_id) leg = &cup.legs[n];
            need(leg != nullptr, "a cup leg rung route names no leg");
            for (int r = 0; r < 5; ++r) {
                if (!(fam.podium & (1 << r))) continue;
                auto it = expected_checks.find(codes[r]);
                if (it == expected_checks.end())
                    it = expected_checks.emplace(codes[r], J{{"location", codes[r]}, {"owner", use.track}, {"kind", "podium"},
                                                             {"display_name", title + ": " + rung_suffixes[r]},
                                                             {"routes", J::array()}}).first;
                need(it->second["kind"] == "podium" && it->second["owner"] == use.track, "a track's rung has two codes");
                it->second["routes"].push_back(leg_route(use.entry, "cup", use.leg, "", use.pad, rung_keys[r]));
                leg->rungs[r] = codes[r];
            }
        }
        for (const auto &use : wumpa_uses) {
            auto it = expected_checks.find(use.code);
            if (it == expected_checks.end())
                it = expected_checks.emplace(use.code, J{{"location", use.code}, {"owner", use.track}, {"kind", "wumpa"},
                                                         {"display_name", use.title + ": Reach 10 Wumpa"},
                                                         {"routes", J::array()}}).first;
            need(it->second["kind"] == "wumpa" && it->second["owner"] == use.track, "a track's Wumpa check has two codes");
            it->second["routes"].push_back(leg_route(use.entry, use.mode.c_str(), use.leg, use.encounter, use.pad, "wumpa"));
        }
    }
    // A cup leg's track pad: the standalone pad on the same track, whose boxes
    // and Wumpa check the cup's glow, state and legs also reach. Boss cups too.
    auto seat_track_pads = [&](ctr_content_pad &cup) {
        for (int n = 0; cup.cup && n < AP_CONTENT_CUP_LEGS; ++n) {
            cup.legs[n].track_pad = -1;
            for (const auto &pad : out.pads)
                if (pad.occupied && !pad.cup && !pad.crystal && !std::strcmp(pad.track_id, cup.legs[n].track_id))
                    cup.legs[n].track_pad = pad.physical;
        }
    };
    for (auto &cup : out.pads) seat_track_pads(cup);
    for (auto &cup : out.garage_cups) seat_track_pads(cup);
    need(used_entries.size() == entries.size() && used_tracks.size() == tracks.size() && used_packages.size() == packages.size(), "unused entry, track or package");
    // `wumpa: global`: one check, a route per Trophy Race and CTR Challenge
    // that can reach ten fruit, in physical pad order, then mode order.
    if (fam.wumpa == 1) {
        fam.wumpa_global = registry["wumpa_global"].get<int64_t>();
        std::sort(global_routes.begin(), global_routes.end(),
                  [](const GlobalRoute &a, const GlobalRoute &b) { return a.physical < b.physical; });
        J routes = J::array();
        for (const auto &r : global_routes)
            for (int m = 0; m < 2; ++m)
                if (r.modes & (1u << m)) routes.push_back(route_record(r.entry, m ? "ctr" : "trophy", r.pad, "wumpa"));
        if (!routes.empty())
            need(expected_checks.emplace(fam.wumpa_global, J{{"location", fam.wumpa_global}, {"owner", "global"}, {"kind", "wumpa"},
                                                             {"display_name", "Wumpa: Reach 10 Wumpa"}, {"routes", routes}}).second,
                 "duplicate check identity");
    }
    // Itemsanity and Hit Character (#133 PR 4d): global checks with a route
    // per Trophy Race and CTR Challenge, in physical pad order, then mode
    // order. A Hit check also routes from every cup leg (#133 PR 5b), in leg
    // order on its pad, and every Hit target has the same routes. A plan with
    // no Trophy Race or CTR Challenge routes Itemsanity from every cup leg
    // instead (A3-7, a 27-cup seed; apworld content_global_checks.checks).
    // The codes and names are the registry's (the apworld's frozen class
    // order).
    // WF1b (dowlle, 2026-11-26: filled weapon crates "need to count for the
    // logic for both"): a track whose package states no weapon crates but
    // whose frozen fill adds some is a route through the filled crates no AP
    // box takes over in this room, and none when every one is seated. The
    // seats are the track's standalone pad's box checks: a hand-placed spot
    // at a crate's exact place and angle, or a fallback box on the fill's
    // spread seats (apworld content_item_boxes.free_fill_ranks). The lowest
    // free rank is the route's boost term (content_verify).
    auto fill_free_rank = [&](const std::string &tid, int package_index) -> int {
        if (package_index < 0) return 0;
        const ctr_content_package &pkg = out.packages[package_index];
        if (pkg.weapon_crates != 0) return 0;
        std::set<int> seated;
        for (const auto &pad : out.pads) {
            if (!pad.occupied || pad.cup || pad.crystal || !pad.box_count || tid != pad.track_id) continue;
            if (pad.box_spots) {
                const std::set<int64_t> codes(pad.box_locations, pad.box_locations + pad.box_count);
                for (const auto &check : p.at("checks"))
                    if (check.is_object() && check.contains("spot") && check["spot"].is_object() &&
                        check.contains("location") && check["location"].is_number_integer() &&
                        codes.count(check["location"].get<int64_t>()))
                        for (int i = 0; i < pkg.fill_weapon_count; ++i) {
                            const auto &crate = pkg.fill_weapons[i];
                            if (check["spot"].value("pos", J()) == J::array({crate.pos[0], crate.pos[1], crate.pos[2]}) &&
                                check["spot"].value("rot_y", J()) == J(crate.rot[1]))
                                seated.insert(i);
                        }
            } else {
                const std::set<int> carried(pad.box_excluded, pad.box_excluded + pad.box_excluded_count);
                std::vector<int> pool;
                for (int n = 1; n <= pad.box_crates; ++n) if (!carried.count(n)) pool.push_back(n);
                const int seats = std::min((int)pool.size(), pad.box_count);
                for (int i = 0; i < seats; ++i) seated.insert(pool[i * pool.size() / seats] - 1);
            }
        }
        int best = -1;
        for (int i = 0; i < pkg.fill_weapon_count; ++i)
            if (!seated.count(i)) best = best < 0 ? pkg.fill_weapons[i].rank : std::min(best, (int)pkg.fill_weapons[i].rank);
        if (best >= 0) out.fill_crate_rank[tid] = best;
        return best;
    };
    out.fill_crate_rank.clear();
    out.fill_crate_rank_unseated.clear();
    race_routes.erase(std::remove_if(race_routes.begin(), race_routes.end(),
                                     [&](const RaceRoute &r) { return fill_free_rank(r.track, r.package_index) < 0; }),
                      race_routes.end());
    for (const auto &r : race_routes)
        for (auto &pad : out.pads)
            if (pad.occupied && !pad.cup && r.pad == "pad:" + std::to_string(pad.physical) && r.package_index >= 0 &&
                out.packages[r.package_index].weapon_crates == 0)
                pad.fill_weapon_route = 1;
    // Boss races and boss cups on a filled venue take its rank too
    // (content_verify), also when the venue is raced nowhere else.
    for (const auto &track : p.at("tracks"))
        if (track.is_object() && track.value("origin", std::string()) == "custom" && track.contains("package_id") &&
            package_index.count(track["package_id"].get<std::string>()))
        {
            const std::string tid = track.at("id").get<std::string>();
            const ctr_content_package &pkg = out.packages[package_index.at(track["package_id"].get<std::string>())];
            fill_free_rank(tid, package_index.at(track["package_id"].get<std::string>()));
            for (int i = 0; pkg.weapon_crates == 0 && i < pkg.fill_weapon_count; ++i) {
                const auto rank = out.fill_crate_rank_unseated.find(tid);
                if (rank == out.fill_crate_rank_unseated.end() || pkg.fill_weapons[i].rank < rank->second)
                    out.fill_crate_rank_unseated[tid] = pkg.fill_weapons[i].rank;
            }
        }
    cup_hit_routes.erase(std::remove_if(cup_hit_routes.begin(), cup_hit_routes.end(),
                                        [&](const CupHitRoute &r) {
                                            // A leg track with no standalone pad has no seats.
                                            if (fill_free_rank(r.track, r.package_index) >= 0) return false;
                                            r.dest->shared_weapon_route = 0;
                                            return true;
                                        }),
                         cup_hit_routes.end());
    std::sort(race_routes.begin(), race_routes.end(),
              [](const RaceRoute &a, const RaceRoute &b) { return a.physical < b.physical; });
    fam.itemsanity_cup_routes = out.itemsanity && race_routes.empty();
    std::vector<std::pair<int, J>> hit_route_list;
    for (const auto &r : race_routes)
        for (int m = 0; m < 2; ++m)
            if (r.modes & (1u << m)) hit_route_list.emplace_back(r.physical, route_record(r.entry, m ? "ctr" : "trophy", r.pad, "hit"));
    for (const auto &r : cup_hit_routes)
        hit_route_list.emplace_back(r.physical, J{{"entry_id", r.entry}, {"mode", "cup"}, {"leg_id", r.leg},
                                                  {"encounter_id", nullptr}, {"own_pad_id", r.pad}, {"award", "hit"}});
    std::stable_sort(hit_route_list.begin(), hit_route_list.end(),
                     [](const std::pair<int, J> &a, const std::pair<int, J> &b) { return a.first < b.first; });
    auto global_check = [&](const J &row, const char *kind, const char *award, bool hit) {
        J routes = J::array();
        if (hit)
            for (const auto &r : hit_route_list) routes.push_back(r.second);
        // A boss can be hit in its own boss race (#133 PR 6): its encounters'
        // routes come after the others, and only on its own Hit check.
        if (hit && !routes.empty()) {
            const auto boss = boss_hits.find(row["location"].get<int64_t>());
            if (boss != boss_hits.end()) for (const auto &r : boss->second) routes.push_back(r);
        }
        else
            for (const auto &r : race_routes)
                for (int m = 0; m < 2; ++m)
                    if (r.modes & (1u << m)) routes.push_back(route_record(r.entry, m ? "ctr" : "trophy", r.pad, award));
        if (!hit && routes.empty())
            for (const auto &r : hit_route_list) {
                J use = r.second; use["award"] = award;
                routes.push_back(use);
            }
        need(!routes.empty(), std::string("global check without a race to earn it: ") + row["name"].get<std::string>());
        const int64_t code = row["location"].get<int64_t>();
        need(expected_checks.emplace(code, J{{"location", code}, {"owner", "global"}, {"kind", kind},
                                             {"display_name", row["name"]}, {"routes", routes}}).second,
             "duplicate check identity");
    };
    if (out.itemsanity)
        for (size_t i = 0; i < registry["itemsanity"].size(); ++i)
            global_check(registry["itemsanity"][i], "itemsanity", i % 2 ? "use_juiced" : "use", false);
    if (out.hit)
        for (size_t i = 0; i < registry["hit_character"].size(); ++i) {
            // Nobody hits a teammate or a surprise finalist for a check.
            const int racer = (int)(registry["hit_character"][i]["location"].get<int64_t>() - 35025000);
            if (!out.surprise.count(racer) && !out.team.count(racer))
                global_check(registry["hit_character"][i], "hit", "hit", true);
        }
    if (out.hit)
        for (const auto &racer : out.custom_racers)
            if (!racer.surprise && (racer.rival_only || out.team.empty())) global_check(J{{"location", racer.item}, {"name", std::string("Hit ") + racer.name}}, "hit", "hit", true);
    // The Wumpa Shop (J11): five hubs in the minted order, `slots` checks each,
    // after every other check family. No route: a slot is bought on its hub's
    // save screen, so no pad routes it. The price is the apworld's draw
    // (range-checked when the checks are read); the shelf unlock is recomputed
    // (apworld wumpa_shop.unlock_banked).
    std::vector<int64_t> shop_codes;
    if (out.wumpa.shop_slots) {
        static const char *const hubs[AP_WUMPA_SHOP_HUBS] = {"N. Sanity Beach", "Gem Stone Valley", "Lost Ruins", "Glacier Park", "Citadel City"};
        const int n = out.wumpa.shop_slots, initial = std::min(n, std::max(2, (n + 1) / 2));
        for (int h = 0; h < AP_WUMPA_SHOP_HUBS; ++h)
            for (int slot = 1; slot <= n; ++slot) {
                const int64_t code = AP_WumpaShopCode(h, slot);
                const int later = slot - initial;
                const int unlock = later <= 0 ? 0 : std::max(1, (50 * later * out.wumpa.prices + 50) / 100);
                shop_codes.push_back(code);
                need(expected_checks.emplace(code, J{{"location", code}, {"owner", "hub:" + std::to_string(AP_WumpaShopHubLevel(h))},
                                                     {"kind", "wumpa_shop"},
                                                     {"display_name", std::string(hubs[h]) + " Shop: Slot " + std::to_string(slot)},
                                                     {"routes", J::array()}, {"unlock_banked", unlock}}).second,
                     "duplicate check identity");
            }
    }
    // Banking (J11): the shop and the Wumpa goal need Wumpa Income, a Trophy
    // Race or CTR Challenge on a retail race track 0..15 or on a custom track
    // whose package has measured Wumpa capability (ruling of 2026-11-02; apworld
    // content_wumpa.check_income refuses a seed without one). A plan with no
    // such race banks in a cup leg on such a track instead (A3-7, apworld
    // content_wumpa.cup_income_routes).
    if (out.wumpa.shop_slots || wumpa_goal) {
        bool income = false;
        for (const auto &pad : out.pads) {
            income |= pad.occupied && !pad.crystal && !pad.cup && !pad.cortex &&
                      ((pad.retail_id >= 0 && pad.retail_id <= 15) ||
                       (pad.package_index >= 0 && (record_caps(out, pad) & AP_CONTENT_CAP_WUMPA))) &&
                      (ap_content_mode_slot(&pad, AP_CONTENT_MODE_TROPHY) >= 0 || ap_content_mode_slot(&pad, AP_CONTENT_MODE_CTR) >= 0);
            if (pad.occupied && pad.cup)
                for (int n = 0; n < AP_CONTENT_CUP_LEGS; ++n) {
                    const ctr_content_leg &leg = pad.legs[n];
                    income |= (leg.retail_id >= 0 && leg.retail_id <= 15) ||
                              (leg.package_index >= 0 && (out.packages[leg.package_index].capabilities & AP_CONTENT_CAP_WUMPA));
                }
        }
        need(income, "the Wumpa Shop and the Wumpa goal need a retail or Wumpa-capable custom race or cup leg to bank fruit");
    }
    if (has_sanity) sanity_checks(p, out, registry, expected_checks);
    // Two checks never share a name, so a room cannot show two identical rows.
    std::set<std::string> check_names;
    for (const auto &pair : expected_checks)
        need(check_names.insert(fold(pair.second["display_name"].get<std::string>())).second, "two checks share a display name");
    need(entries.empty() || starting_entry, "no playable starting pad");
    need(p["checks"].is_array() && p["checks"].size() == expected_checks.size(), "check registry size mismatch");
    // A check's `boost` (#133 PR 4c) is the apworld's logic as data: native
    // checks its range and that the plan has Progressive Boost on, and reads
    // it; it does not re-derive which ranks a race needs (the win_logic rule).
    const int boost_ceiling = AP_BoostTreeTopRank(&out.capability.tree, out.capability.boost_mode, out.capability.boost_blue_fire);
    // Resolve only the validated legs. Route lookups never infer a leg from a track name.
    std::map<std::string, int> leg_numbers;
    auto index_legs = [&](const ctr_content_pad &cup) {
        if (cup.cup) for (int i = 0; i < AP_CONTENT_CUP_LEGS; ++i)
            leg_numbers.emplace(cup.legs[i].leg_id, i + 1);
    };
    for (const auto &cup : out.pads) index_legs(cup);
    for (const auto &cup : out.garage_cups) index_legs(cup);
    // The shop slots close the check list, in hub order then slot order.
    need(p["checks"].size() >= shop_codes.size(), "check registry size mismatch");
    for (size_t i = 0; i < shop_codes.size(); ++i)
        need(p["checks"][p["checks"].size() - shop_codes.size() + i].at("location") == shop_codes[i],
             "Wumpa Shop checks are not the last checks in hub and slot order");
    for (const auto &check : p["checks"]) {
        const int64_t id = number(check.at("location"), 1);
        J bare = check;
        // A shop slot's price (J11) is the apworld's draw, read in range; it
        // carries no boost or stat term.
        if (bare.is_object() && bare.contains("kind") && bare["kind"] == "wumpa_shop") {
            need(bare.contains("price") && !bare.contains("boost") && !bare.contains("stats"),
                 "a Wumpa Shop check carries exactly its price");
            const int price = number(bare["price"], 0, AP_WUMPA_SHOP_PRICE_MAX);
            const int64_t offset = id - AP_WUMPA_SHOP_CODE_BASE;
            need(offset >= 0 && offset < AP_WUMPA_SHOP_HUB_STRIDE * AP_WUMPA_SHOP_HUBS &&
                 offset % AP_WUMPA_SHOP_HUB_STRIDE < AP_WUMPA_SHOP_MAX_SLOTS, "Wumpa Shop check outside the minted block");
            // The price is a whole band price of its hub scaled by
            // `wumpa_shop.prices` (apworld content_wumpa.attainable_prices):
            // N. Sanity Beach 10..30, Gem Stone Valley and The Lost Ruins
            // 20..45, Glacier Park 30..60, Citadel City 40..80.
            {
                static const int bands[AP_WUMPA_SHOP_HUBS][2] = {{10, 30}, {20, 45}, {20, 45}, {30, 60}, {40, 80}};
                const int hub = (int)(offset / AP_WUMPA_SHOP_HUB_STRIDE);
                bool attainable = false;
                for (int v = bands[hub][0]; v <= bands[hub][1] && !attainable; ++v)
                    attainable = std::max(1, (v * out.wumpa.prices + 50) / 100) == price;
                need(attainable, "a Wumpa Shop price is not a scaled price of its hub's band");
            }
            out.shop_price[offset / AP_WUMPA_SHOP_HUB_STRIDE][offset % AP_WUMPA_SHOP_HUB_STRIDE] = price;
            bare.erase("price");
        }
        if (bare.is_object() && bare.contains("boost")) {
            need(boost_ceiling > 0, "a check boost rank needs Progressive Boost (the capability record)");
            out.boosts[id] = number(bare["boost"], 1, boost_ceiling);
            bare.erase("boost");
        }
        const auto box_spot = out.box_spots.find(id);
        const bool boost_with_mask = box_spot != out.box_spots.end() && box_spot->second.boost_with_mask;
        need(boost_with_mask == bare.contains("boost_with_mask"),
             "Toasty Terrace Mask alternative disagrees with its spot or capability");
        if (boost_with_mask) {
            need(bare["boost_with_mask"] == true, "Toasty Terrace Mask alternative must be true");
            bare.erase("boost_with_mask");
        }
        if (box_spot != out.box_spots.end() && box_spot->second.toasty_ledge)
            need(!bare.contains("stats") && check.value("boost", 0) == box_spot->second.ledge_rank,
                 "Toasty Terrace ledge boost rank disagrees with its capability");
        // A hand-placed box's spot (A3-14): exactly on the box checks of a
        // track with a spot set, its number the one the code was derived
        // from; the position is read as given (LEV width checks only).
        if (bare.is_object() && bare.contains("spot")) {
            const auto found = out.box_spots.find(id);
            const J &spot = bare["spot"];
            need(found != out.box_spots.end() && !found->second.seen && bare.contains("kind") && bare["kind"] == "box",
                 "a box spot on a check that is not a spot box");
            fields(spot, {"number", "pos", "rot_y"});
            need(number(spot["number"], 1, AP_BOX_SPOT_MAX_NUMBER) == found->second.number, "a box spot's number differs from its location");
            need(spot["pos"].is_array() && spot["pos"].size() == 3, "a box spot position is three LEV units");
            found->second.x = (short)number(spot["pos"][0], -32768, 32767);
            found->second.y = (short)number(spot["pos"][1], -32768, 32767);
            found->second.z = (short)number(spot["pos"][2], -32768, 32767);
            found->second.rot_y = (short)number(spot["rot_y"], -32768, 32767);
            if (const J *reviewed = found->second.reviewed)
                need(spot["pos"] == reviewed->at("pos") && spot["rot_y"] == reviewed->at("rot_y"),
                     "box spot position disagrees with the reviewed fallback seat");
            found->second.seen = true;
            bare.erase("spot");
        }
        // Existing rooms retain the timed stat requirements they were filled with.
        const bool ranked_relic = relic_version && out.capability.stats_mode && bare.contains("kind") &&
                                  ((relic_version == 1 && bare["kind"] == "relic") || bare["kind"] == "perfect");
        if (ranked_relic) {
            need(bare.contains("stats"), "missing Relic stat gate");
            const auto &award = bare.at("routes").at(0).at("award");
            out.relic_stat_profiles[id] = award == "sapphire" ? 2 : award == "gold" ? 3 :
                                          award == "platinum" ? 4 : 5;
        }
        if (bare.is_object() && bare.contains("stats")) {
            need(bare["stats"] == true && out.capability.stats_mode && bare.contains("kind") &&
                 (ranked_relic || bare["kind"] == "box" || bare["kind"] == "weapon_crate" || bare["kind"] == "wumpa_crate" || bare["kind"] == "wumpa_fruit"),
                 "invalid stat term on check");
            out.stat_checks.insert(id);
            bare.erase("stats");
        }
        need(out.checks.insert(id).second && expected_checks.count(id) && bare == expected_checks.at(id), "check identity or route ownership mismatch");
        out.tracker_titles.emplace(id, bare.at("display_name").get<std::string>());
        if (bare.at("kind") == "wumpa" && fam.wumpa != 1) out.tracker_wumpa.push_back(id);
        std::set<int> nodes;
        std::set<std::pair<int, int>> seen_routes;
        for (const auto &route : bare.at("routes")) {
            int node = tracker_nodes.at(route.at("own_pad_id").get<std::string>());
            nodes.insert(node);
            auto leg = route.at("leg_id").is_string() ? leg_numbers.find(route.at("leg_id").get<std::string>()) : leg_numbers.end();
            int number = leg == leg_numbers.end() ? 0 : leg->second;
            if (seen_routes.emplace(node, number).second)
                out.tracker_routes[id].push_back({node, number});
        }
        for (int node : nodes)
            out.tracker_locations[node].push_back(id);
    }
    std::sort(out.tracker_wumpa.begin(), out.tracker_wumpa.end(), [&](int64_t a, int64_t b) {
        return fold(out.tracker_titles.at(a)) < fold(out.tracker_titles.at(b));
    });
    // Cup pages also show the boxes their legs can award. The plan keeps the
    // box's logic on its standalone pad because the leg uses the same check.
    auto tracker_cup_boxes = [&](const ctr_content_pad &cup) {
        if (!cup.cup) return;
        auto &node = out.tracker_locations[cup.physical];
        for (const auto &leg : cup.legs) {
            if (leg.track_pad < 0) continue;
            const auto track = std::find_if(out.pads.begin(), out.pads.end(), [&](const ctr_content_pad &pad) {
                return pad.physical == leg.track_pad;
            });
            if (track == out.pads.end()) continue;
            for (int i = 0; i < track->box_count; ++i) {
                int64_t code = track->box_locations[i];
                if (code <= 0) continue;
                node.push_back(code);
                out.tracker_routes[code].push_back({cup.physical, leg_numbers.at(leg.leg_id)});
            }
        }
        std::sort(node.begin(), node.end());
        node.erase(std::unique(node.begin(), node.end()), node.end());
    };
    for (const auto &cup : out.pads) tracker_cup_boxes(cup);
    for (const auto &cup : out.garage_cups) tracker_cup_boxes(cup);
    // Hand-placed box spots (A3-14): every set names a pad track, every spot
    // box carried its spot, and the pads take the positions.
    for (const auto &pair : out.spot_sets) need(pair.second.used, "a box spot set names no pad track");
    if (p.contains("capability") && (p["capability"].contains("finish_floors") || (carry_rulings && boost_ceiling))) {
        // The list names exactly the plan's tracks using the Royal Raceway finish ruling.
        std::vector<std::string> reviewed;
        for (const auto &track : p["tracks"]) {
            if (track["origin"] != "custom") continue;
            for (const auto &pkg : p["packages"]) if (pkg["id"] == track["package_id"])
                for (const auto &file : pkg["files"]) if (file["role"] == "lev"
                        && ruling_pin(out, pkg, text(file["sha256"]),
                                      [](const std::string &pin) { return pin == kRoyalPickupPin; }) == kRoyalPickupPin)
                    reviewed.push_back(track["id"].get<std::string>());
        }
        std::sort(reviewed.begin(), reviewed.end());
        std::vector<std::string> named;
        for (const auto &id : p["capability"].value("finish_floors", J::array())) named.push_back(id.get<std::string>());
        need(named == reviewed, "capability.finish_floors does not name exactly the reviewed tracks");
    }
    if (p.contains("capability") && (p["capability"].contains("finish_free") || (carry_rulings && boost_ceiling))) {
        // The list names exactly the plan's tracks using the Green Hill Raceway finish ruling.
        std::vector<std::string> reviewed;
        for (const auto &track : p["tracks"]) {
            if (track["origin"] != "custom") continue;
            for (const auto &pkg : p["packages"]) if (pkg["id"] == track["package_id"])
                for (const auto &file : pkg["files"]) if (file["role"] == "lev"
                        && ruling_pin(out, pkg, text(file["sha256"]),
                                      [](const std::string &pin) { return pin == kGreenHillPickupPin; }) == kGreenHillPickupPin)
                    reviewed.push_back(track["id"].get<std::string>());
        }
        std::sort(reviewed.begin(), reviewed.end());
        std::vector<std::string> named;
        for (const auto &id : p["capability"].value("finish_free", J::array())) named.push_back(id.get<std::string>());
        need(named == reviewed, "capability.finish_free does not name exactly the reviewed tracks");
    }
    if (has_boxes && p["item_boxes"].contains("pickup_rules")) {
        for (const auto &id : p["item_boxes"]["pickup_rules"]) {
            bool valid = false;
            for (const auto &track : p["tracks"]) if (track["id"] == id && track["origin"] == "custom") {
                bool pin = false, seated = false;
                for (const auto &pkg : p["packages"]) if (pkg["id"] == track["package_id"])
                    for (const auto &file : pkg["files"]) if (file["role"] == "lev")
                        pin = is_pickup_ruling_pin(ruling_pin(out, pkg, text(file["sha256"]), is_pickup_ruling_pin));
                for (const auto &entry : p["entries"]) if (entry["kind"] == "track" && entry["track_id"] == id)
                    for (const auto &pad : p["pads"]) seated |= pad["entry_id"] == entry["id"];
                valid = pin && seated && !out.spot_sets.count(id.get<std::string>());
            }
            need(valid, "pickup_rules names an unsupported physical pickup revision");
        }
    }
    for (const auto &pair : out.crate_exclusions) need(pair.second.used, "crate exclusions name no fallback pad track");
    need(out.seat_spot_sets.empty(), "seat spots name no fallback pad track");
    for (const auto &pair : out.box_spots) need(pair.second.seen, "a box spot check carries no spot");
    for (auto &pad : out.pads) {
        // Fallback pads place only their reviewed seat spots here; the WF1
        // filled-crate checks below cover hand-placed spot pads only.
        int on_fill = 0;
        const ctr_content_package *filled =
            pad.box_spots && pad.package_index >= 0 ? &out.packages[pad.package_index] : nullptr;
        std::set<int> claimed;
        for (int b = 0; b < pad.box_count && b < AP_BOX_SPOT_MAX_NUMBER; ++b) {
            if (!pad.box_spots && (b >= AP_NAMED_ITEM_BOX_SLOTS || !(pad.box_seat_spots & (1u << b))))
                continue;
            const auto &spot = out.box_spots.at(pad.box_locations[b]);
            pad.box_pos[b][0] = spot.x; pad.box_pos[b][1] = spot.y; pad.box_pos[b][2] = spot.z;
            pad.box_rot_y[b] = spot.rot_y;
            for (int i = 0; filled && i < filled->fill_weapon_count; ++i) {
                const auto &crate = filled->fill_weapons[i];
                if (crate.pos[0] == spot.x && crate.pos[1] == spot.y && crate.pos[2] == spot.z) {
                    // One box per filled crate, at the crate's own angle.
                    need(crate.rot[1] == spot.rot_y && claimed.insert(i).second,
                         "box spot picks disagree with box_count or the pool");
                    ++on_fill;
                }
            }
        }
        // WF1: fallback seats on filled crates pick at most 15 and stand every
        // box on a crate; spots that are not seats stand none on a crate.
        const auto set = out.spot_sets.find(pad.track_id);
        if (pad.box_spots && set != out.spot_sets.end())
            need(set->second.capped ? on_fill == pad.box_count && pad.box_count > 0
                                    : (on_fill == 0 || (on_fill == pad.box_count && pad.box_count <= AP_BOX_SPOT_PICK)),
                 "box spot picks disagree with box_count or the pool");
    }
    for (auto &pad : out.pads) {
        if (!pad.occupied) continue;
        const auto trophy = out.boosts.find(pad.trophy_location), ctr = out.boosts.find(pad.ctr_location);
        const auto sweep = out.boosts.find(pad.sweep_location);
        pad.sweep_boost = pad.sweep_location > 0 && sweep != out.boosts.end() ? sweep->second : 0;
        pad.trophy_boost = pad.trophy_location > 0 && trophy != out.boosts.end() ? trophy->second : 0;
        pad.ctr_boost = pad.ctr_location > 0 && ctr != out.boosts.end() ? ctr->second : 0;
    }
    const J &items = p["items"];
    fields(items, {"rows", "coded_checks", "locked_checks", "filler_count", "trap_count"});
    // The 15 counted families, plus one row per pooled letter item (#133 PR 3b),
    // one per pool-only pack item (#133 PR 4a) and one per unlock racer (#133 PR 4b).
    need(items["rows"].is_array() && items["rows"].size() == 15 + letter_items.size() + packs.size() + racer_rows.size() + cap_rows.size() +
                                                           weapon_rows.size() + (surface_rows ? kSurfaceCount : 0),
         "item family registry mismatch");
    std::set<int> item_ids;
    std::set<int64_t> letter_rows, pack_rows, unlock_rows, chain_rows, weapon_seen, surface_seen;
    int64_t remaining = 0, locked_checks = fixed_filler ? 1 : 0;
    J gems = J::array();
    // Copies of the pool-only pack items (never progression), for the
    // `excluded` Wumpa Shop supply check below (J11).
    int64_t pack_supply = 0;
    for (const auto &row : items["rows"]) {
        fields(row, {"item", "base", "extra", "start_from_pool", "start_additional", "locked_selected", "remaining", "receipt_cap", "requirement_ceiling"});
        const int64_t code = number(row["item"], 1);
        ctr_content_item letter_row{};
        if (letter_items.count(code)) {
            need(letter_rows.insert(code).second && row["base"] == 1 && row["extra"] == 0, "a letter item is pooled once");
        }
        const bool racer = racer_rows.count(code) != 0;
        const bool chain = cap_rows.count(code) != 0;
        const bool weapon = weapon_rows.count(code) != 0;
        // The five surface items are pooled together or not at all.
        const bool surface = code >= kSurfaceFirst && code <= kSurfaceLast;
        const bool pack = packs.count(code) != 0 || racer || chain || weapon || surface;
        if (pack)
            need((racer ? unlock_rows : chain ? chain_rows : weapon ? weapon_seen : surface ? surface_seen : pack_rows).insert(code).second &&
                 row["base"] == (racer || weapon || surface ? 1 : chain ? cap_rows.at(code) : packs.at(code)) &&
                 row["extra"] == 0, "a pack, racer, capability, weapon or surface item row disagrees with its record");
        const int i = letter_items.count(code) || pack ? -1 : number(row["item"], 35010000, 35010014) - 35010000;
        need(i < 0 || item_ids.insert(i).second, "duplicate item family");
        auto &r = i < 0 ? letter_row : out.items[i];
        r.base = number(row["base"]); r.extra = number(row["extra"]);
        r.start_from_pool = number(row["start_from_pool"], 0, 10000); r.start_additional = number(row["start_additional"], 0, 10000);
        r.remaining = number(row["remaining"]); r.receipt_cap = number(row["receipt_cap"]);
        // A fixed item takes a base copy that a from-pool start left (content_fixed.placements).
        const int64_t copies = (int64_t)r.base + r.extra - r.start_from_pool;
        const int64_t locked = i == 14 && fixed_keys ? std::max<int64_t>(0, std::min<int64_t>(r.base, copies)) :
                               i >= 9 && i <= 13 && fixed_gems && r.base && copies > 0 ? 1 : 0;
        locked_checks += locked;
        need(row["locked_selected"] == locked && r.remaining == copies - locked && r.receipt_cap == (int64_t)r.base + r.extra + r.start_additional && number(row["requirement_ceiling"]) == r.base, "selected item ledger mismatch");
        need(i != 14 || r.base == 4, "four base Keys are mandatory");
        need(i >= 0 || pack || r.base == 1, "a letter item is pooled once");
        need(i < 9 || i > 13 || r.base <= 1, "base Gems must be distinct colours");
        out.starts[code] = r.start_from_pool + r.start_additional;
        if (packs.count(code) || (code >= kFirstSurfaceItem && code <= kLastSurfaceItem)) pack_supply += r.remaining;
        remaining += r.remaining;
    }
    // Manual requirement records: item identities and counts come from the
    // ledger, so a forged record cannot name an item the seed lacks or ask for
    // more than the base supply (`requirement_ceiling`).
    need(manual_pad.size() == gate_ids.size(), "manual requirement without an occupied pad");
    need(stage2_pad.size() == stage2_ids.size(), "second-stage requirement without a pad that uses it");
    for (int pass = 0; pass < 2; ++pass)
    for (const auto &pair : pass ? stage2_ids : gate_ids) {
        fields(*requirements.at(pair.second), {"id", "predicate"});
        const J &pred = requirements.at(pair.second)->at("predicate");
        ctr_content_pad &target = *(pass ? stage2_pad : manual_pad).at(pair.first);
        long long supply = 0;
        unsigned mask = 0;
        bool distinct = false;
        if (pred.is_object() && pred.contains("op") && pred["op"] == "count") {
            fields(pred, {"op", "item", "count"});
            const int item = number(pred["item"], 35010000, 35010014) - 35010000;
            mask = 1u << item; supply = out.items[item].base;
        } else if (pred.is_object() && pred.contains("op") && pred["op"] == "distinct") {
            // Turbo Track's vanilla five Gems, one of each colour (row 10i):
            // a stage 1 over exactly the base Gem colours, counted once each.
            fields(pred, {"op", "items", "count"});
            need(!pass && pad_mode == PAD_REQ_VANILLA, "a distinct rule is only a vanilla stage 1");
            J eligible = J::array();
            for (int i = 9; i <= 13; ++i) if (out.items[i].base) { eligible.push_back(35010000 + i); mask |= 1u << i; ++supply; }
            need(pred["items"] == eligible, "distinct rule items are not the base Gem colours");
            distinct = true;
        } else {
            need(pred.is_object() && pred.contains("op") && pred["op"] == "sum", "unsupported manual predicate");
            fields(pred, {"op", "items", "count"});
            need(pred["items"].is_array() && !pred["items"].empty() && pred["items"].size() <= 5, "sum rule item list");
            static const int families[3][2] = {{1, 3}, {4, 8}, {9, 13}}; // relic tiers, CTR Tokens, Gems
            bool matched = false;
            for (const auto &family : families) {
                J eligible = J::array();
                for (int i = family[0]; i <= family[1]; ++i) if (out.items[i].base) eligible.push_back(35010000 + i);
                if (pred["items"] == eligible) {
                    matched = true;
                    for (int i = family[0]; i <= family[1]; ++i) if (out.items[i].base) { mask |= 1u << i; supply += out.items[i].base; }
                }
            }
            need(matched, "sum rule items are not exactly one family's base items");
        }
        const int count = number(pred["count"], 1);
        need(mask && count <= supply, "pad rule count outside the base supply");
        if (pass) { target.stage2_count = count; target.stage2_mask = mask; }
        else { target.has_rule = 1; target.rule_count = count; target.rule_mask = mask; target.rule_distinct = distinct ? 1 : 0; }
        // A drawn requirement of this mode never asks 4 Keys; a manual rule is
        // refused at generation, and Key rules on the wire fall under the same bar.
        need(pad_mode != PAD_REQ_NO_FOUR_KEYS || mask != (1u << 14) || count < 4, "random_without_4_keys asks for 4 Keys");
    }
    need(pad_mode != PAD_REQ_VANILLA || manual_ids.empty(), "manual rules need a random pad requirement mode");
    if (pad_mode == PAD_REQ_VANILLA) vanilla_pads(out);
    else if (has_pad_requirements) {
        // A drawn stage keeps its pool-scaled ceiling, and a stage 2
        // asks more than its pad's stage 1, the apworld's check_record. The
        // draw itself is not redone.
        for (const auto &pair : stage1_ids) {
            const ctr_content_pad &pad = *manual_pad.at(pair.first);
            need(pad.rule_count <= ap_content_random_pad_cap(pad.rule_mask, 1, out.items.data()),
                 "a drawn stage 1 asks above its count ceiling");
        }
        for (const auto &pair : stage2_ids) {
            const ctr_content_pad &pad = *stage2_pad.at(pair.first);
            need(pad.stage2_count <= ap_content_random_pad_cap(pad.stage2_mask, 2, out.items.data()),
                 "a drawn stage 2 asks above its count ceiling");
            need(!pad.has_rule || pad.stage2_count > pad.rule_count || (pad.rule_mask & ~pad.stage2_mask),
                 "a stage 2 asks no more than its stage 1");
        }
    }
    need(item_ids.size() == 15 && letter_rows.size() == letter_items.size() && pack_rows.size() == packs.size() &&
         unlock_rows.size() == racer_rows.size() && chain_rows.size() == cap_rows.size() &&
         weapon_seen.size() == weapon_rows.size() && surface_seen.size() == (surface_rows ? (size_t)kSurfaceCount : 0u),
         "item family registry mismatch");
    // Independent tiers cover every eligible race or none. Preserve legacy
    // rooms whose item counts selected a random subset of races.
    for (int t = 0; t < 3; ++t) {
        if (timed_tiers)
            need(relic_checks[t] == (timed_tiers->at(kRelicTimeTiers[t]).get<bool>() ? eligible_races : 0),
                 "relic tier checks do not match relic_time_checks");
        else
            need(relic_checks[t] == std::min<int64_t>(relic_supply[t], eligible_races), "relic tier checks do not follow the item counts");
    }
    if (has_hidden) hidden_places(p["hidden"], out);
    if (has_pickup_colours)
        need(has_sanity || std::any_of(out.pads.begin(), out.pads.end(), [](const ctr_content_pad &pad) {
                 return pad.letter_locations[0] > 0 || pad.letter_locations[1] > 0 || pad.letter_locations[2] > 0; }),
             "reveal_pickups in a room without pickup checks");
    if (has_gates)
        for (int i = 0; i < AP_GATE_COUNT; ++i) {
            const std::string what = std::string("hub gate ") + gate_names[i];
            check_price(p["hub_gates"][gate_names[i]], price_of(p["hub_gates"][gate_names[i]], what), out.items.data(), what);
        }
    // Racer locks (#133 PR 4b), apworld content_plan.lock_eligible: only on an
    // occupied pad that does not open at the start, because its hub gate needs
    // Keys or its stage 1 rule is not met by the starting items (from-pool and
    // additional starts), and exactly min(requested_locks, eligible) of them.
    // With the pad_requirements record the four N. Sanity Beach race pads never
    // take a lock, and vanilla requirements lock no pad.
    {
        int eligible = 0, locks = 0;
        for (const auto &pad : out.pads) {
            if (!pad.occupied) { need(pad.racer_lock < 0, "a racer lock on a pad that opens at the start or holds no entry"); continue; }
            long long held = 0;
            for (int i = 0; i < 15; ++i)
                if (pad.rule_mask & (1u << i)) held += (long long)out.items[i].start_from_pool + out.items[i].start_additional;
            const bool beach = pad.physical == 3 || pad.physical == 6 || pad.physical == 9 || pad.physical == 8;
            const bool opens = (has_pad_requirements && (beach || pad_mode == PAD_REQ_VANILLA)) ||
                               (pad.keys == 0 && (!pad.has_rule || held >= pad.rule_count));
            if (!opens) ++eligible;
            if (pad.racer_lock >= 0) {
                need(!opens, "a racer lock on a pad that opens at the start or holds no entry");
                ++locks;
            }
        }
        if (out.racers) need(locks == std::min(out.requested_locks, eligible), "racer lock count is not min(requested_locks, eligible pads)");
    }
    for (int i = 9; i <= 13; ++i) if (out.items[i].base) { gems.push_back(35010000 + i); out.goal_mask |= 1 << (i - 9); }
    const int filler = number(items["filler_count"], 0, 16384);
    // Boss garages (#133 PR 6): the Oxide goal check holds filler only (issue
    // #27), so a plan whose goal is an Oxide challenge keeps one filler slot.
    need(!out.bosses.present || (out.bosses.oxide_goal != 1 && out.bosses.oxide_goal != 2) || filler >= 1,
         "the Oxide goal check needs one filler slot");
    // Wumpa Shop `excluded` (J11, apworld content_wumpa.check_supply): one
    // non-progression copy (filler, traps, pack items) per shop slot, on top of
    // the filler copy the Oxide goal check keeps.
    {
        const int reserve = out.bosses.present && (out.bosses.oxide_goal == 1 || out.bosses.oxide_goal == 2) ? 1 : 0;
        need(!out.wumpa.shop_slots || !out.wumpa.excluded ||
             filler + pack_supply >= (int64_t)AP_WUMPA_SHOP_HUBS * out.wumpa.shop_slots + reserve,
             "wumpa_shop excluded: not enough non-progression copies for the shop slots");
    }
    need(number(items["coded_checks"], 0, 16384) == (int)out.checks.size() && items["locked_checks"] == locked_checks && remaining + filler + locked_checks == (int64_t)out.checks.size() && number(items["trap_count"], 0, 16384) <= filler, "item/check capacity mismatch");
    need(!out.bosses.gauntlet || entries.count("entry/gem_cup:4"), "bosses.gauntlet needs the Purple Gem Cup");
    // What the record fixes must exist: garages, all five Gem Cups, and the Final
    // Challenge goal with the optional first race.
    need(!fixed_keys || out.bosses.present, "fixed_items.keys needs boss garages");
    if (fixed_gems)
        for (int colour = 0; colour < 5; ++colour)
            need(entries.count("entry/gem_cup:" + std::to_string(colour)) != 0, "fixed_items.gems needs all five Gem Cups");
    need(!fixed_filler || (out.bosses.present && out.bosses.oxide_goal == 2 && out.bosses.oxide_1_optional),
         "fixed_items.oxide_1_filler belongs to oxide_goal 101_percent with oxide_1_optional");
    // The goal (#133 PR 6): the Gem arm counts the selected distinct base Gem
    // colours, alone without the `bosses` record; with it, the AND of the
    // Oxide, Boss and Gem arms the record and the Gem arm give (apworld
    // content_bosses.goal), and the Gem arm may be absent.
    const J &goal = p["goal"];
    need(goal.is_object() && goal.contains("op"), "unsupported goal predicate");
    const J *gem = nullptr;
    if (goal["op"] == "distinct") gem = &goal;
    else if (goal["op"] == "all" && goal.contains("terms") && goal["terms"].is_array())
        for (const auto &term : goal["terms"])
            if (term.is_object() && term.contains("op") && term["op"] == "distinct") { need(!gem, "two Gem arms in the goal"); gem = &term; }
    out.goal_count = 0;
    if (gem) {
        fields(*gem, {"op", "items", "count"});
        out.goal_count = number((*gem)["count"], 1, 5);
        need((*gem)["items"] == gems && out.goal_count <= (int)gems.size(), "goal must count selected distinct base Gems");
    }
    // The Wumpa arm (J11): the lifetime banked total, last of the arms. It is
    // valid only in the goal (every requirement record is recomputed above).
    const J *wumpa = nullptr;
    if (goal["op"] == "wumpa_banked") wumpa = &goal;
    else if (goal["op"] == "all" && goal.contains("terms") && goal["terms"].is_array())
        for (const auto &term : goal["terms"])
            if (term.is_object() && term.contains("op") && term["op"] == "wumpa_banked") { need(!wumpa, "two Wumpa arms in the goal"); wumpa = &term; }
    if (wumpa) {
        fields(*wumpa, {"op", "count"});
        out.wumpa.goal = number((*wumpa)["count"], 1, AP_WUMPA_GOAL_MAX);
    }
    if (!out.bosses.present) {
        J terms = J::array();
        if (gem) terms.push_back(*gem);
        if (wumpa) terms.push_back(*wumpa);
        need(!terms.empty() && goal == all_of(terms), "goal must count selected distinct base Gems");
    } else {
        const ctr_content_bosses &b = out.bosses;
        J companions = J::array();
        if (b.bosses_required)
            companions.push_back(J{{"op", "checked"}, {"locations", J::array({kBossCodes[0], kBossCodes[1], kBossCodes[2], kBossCodes[3]})},
                                   {"count", b.bosses_required}});
        if (gem) companions.push_back(*gem);
        J terms = J::array();
        if (b.oxide_goal == 1 || b.oxide_goal == 2)
            terms.push_back(J{{"op", "checked"}, {"locations", J::array({kBossCodes[b.oxide_goal == 1 ? 4 : 5]})}, {"count", 1}});
        for (const auto &t : companions) terms.push_back(t);
        if (wumpa) terms.push_back(*wumpa);
        need(!terms.empty() && goal == all_of(terms), "goal does not match the bosses record");
        // Requirements: the retail Trophy counts on the four boss garages
        // (never above the base Trophy supply); N. Oxide's Challenge `free`, or
        // the companion arms with any_percent; the Final Challenge the
        // companion arms when Oxide is the goal and its relic term on the base
        // supply (one tier, any tier with enough, or the sum of the tiers).
        // The ordinary garages (#133 PR 6b) carry the mixed-item roll: one
        // family over its base items, Keys above the garage's hub gate (0, 1,
        // 2, 3 Keys) and at most three, any other count 1 to the family's base
        // supply; with vanilla pad requirements the Trophy table (apworld
        // content_bosses.check_garage_requirement). The draw is not redone.
        std::map<std::string, J> want;
        for (int g = 0; g < 4; ++g) {
            const std::string rid = "boss:" + std::to_string(g);
            need(requirements.count(rid) != 0, "a boss garage has no requirement record");
            fields(*requirements.at(rid), {"id", "predicate"});
            const J &pred = requirements.at(rid)->at("predicate");
            // Vanilla garages ask the Trophies that exist, and open free in a
            // seed without base Trophies (row 10i): type 0, always met.
            if (garage_mode == PAD_REQ_VANILLA && !out.items[0].base) {
                need(pred == J{{"op", "always"}}, "vanilla garages open free without base Trophies");
                out.bosses.garage_req_type[g] = 0;
                out.bosses.garage_req_count[g] = 0;
                out.bosses.garage_req_colour[g] = -1;
                want[rid] = pred;
                continue;
            }
            const Price price = price_of(pred, "a boss garage");
            check_price(pred, price, out.items.data(), "a boss garage");
            const int type = price.type, colour = price.colour, count = price.count;
            const long long supply = out.items[0].base;
            if (type == 1 && !has_pad_requirements) need(count == 4, "a Trophy garage asks exactly four Trophies");
            if (garage_mode == PAD_REQ_VANILLA)
                need(type == 1 && count == std::min<long long>(4 * (g + 1), supply), "vanilla garages ask the Trophy table");
            if (type == 2) need(count > g && count <= 3, "a Key garage asks more than its hub gate and at most three");
            out.bosses.garage_req_type[g] = type;
            out.bosses.garage_req_count[g] = count;
            out.bosses.garage_req_colour[g] = colour;
            want[rid] = pred;
        }
        J ids = J::array({"boss:0", "boss:1", "boss:2", "boss:3"});
        if (b.oxide_goal != 3) {
            const bool first = b.oxide_goal == 1 && !companions.empty();
            if (first) want["oxide:first"] = all_of(companions);
            ids.push_back(first ? "oxide:first" : "free");
            J final_terms = b.oxide_goal == 1 || b.oxide_goal == 2 ? companions : J::array();
            const int n = b.final_count;
            const int tier_base[3] = {out.items[1].base, out.items[2].base, out.items[3].base};
            int supply = 0;
            J relic;
            if (b.final_unlock == 4) {
                J items = J::array();
                for (int t = 0; t < 3; ++t) if (tier_base[t] > 0) { items.push_back(35010001 + t); supply += tier_base[t]; }
                relic = J{{"op", "sum"}, {"items", items}, {"count", n}};
            } else if (b.final_unlock == 3) {
                J any = J::array();
                for (int t = 0; t < 3; ++t) {
                    supply = std::max(supply, tier_base[t]);
                    if (tier_base[t] >= n) any.push_back(J{{"op", "count"}, {"item", 35010001 + t}, {"count", n}});
                }
                relic = J{{"op", "any"}, {"terms", any}};
            } else {
                supply = tier_base[b.final_unlock];
                relic = J{{"op", "count"}, {"item", 35010001 + b.final_unlock}, {"count", n}};
            }
            // A4-79: a count of 0 asks no relic (no supply needed); the door keeps the
            // companion terms alone, or `always` when there are none.
            if (n > 0) {
                need(supply >= 1 && n <= supply, "the Final Challenge relic count is above the base supply its mode can count");
                final_terms.push_back(relic);
            }
            want["oxide:final"] = final_terms.empty() ? J{{"op", "always"}} : all_of(final_terms);
            ids.push_back("oxide:final");
        }
        need(boss_requirement_ids == ids, "encounter requirement ids do not match the bosses record");
        need(want.size() == boss_requirements, "boss requirement records do not match the encounters");
        for (const auto &pair : want)
            need(requirements.count(pair.first) && *requirements.at(pair.first) == J{{"id", pair.first}, {"predicate", pair.second}},
                 "boss requirement records do not match the encounters");
    }
    if (has_relic_boxes || upgrades)
        need(std::any_of(out.pads.begin(), out.pads.end(), [](const ctr_content_pad &pad) {
            return pad.occupied && pad.relic_route;
        }), "relic box settings without a Relic Race");
    out.parsed = true;
}
} // namespace content_plan

// Returns 0 refused, 1 legacy, 2 completely parsed new profile. This runs before
// any legacy parser early return, so a missing envelope cannot hide a block.
static int parse_content_plan(const nlohmann::json &j) {
    using namespace content_plan;
    state = State{};
    const bool block = j.is_object() && j.contains("content_plan");
    const bool flag = j.is_object() && j.contains("ctr_options") && j["ctr_options"].is_object() && j["ctr_options"].contains("content_plan");
    if (!block && !flag) { forget(); return 1; }
    try {
        // `trap_identities` (#133 PR 4a): the block every schema-18 room
        // carries. Optional here, so an earlier content-plan room keeps the
        // frozen trap table; when present it is read like a normal room's.
        const bool traps = j.is_object() && j.contains("trap_identities");
        // `hit_character_encounters` (#133 PR 4d): the normal room's block,
        // present exactly when the plan has Hit Character on (checked below).
        const bool hit_block = j.is_object() && j.contains("hit_character_encounters");
        // `win_logic` (one generator row 6): the exported logic of race-loss
        // stakes, read by ap_seedcfg_parse_win_logic. Optional: another world
        // that wrapped a rule leaves it out, and then every loss sends.
        const bool win_block = j.is_object() && j.contains("win_logic");
        need(j.is_object() && j.size() == 3u + (traps ? 1u : 0u) + (hit_block ? 1u : 0u) + (win_block ? 1u : 0u) &&
             j.contains("schema_version") &&
             j.contains("content_plan") && j.contains("ctr_options"), "unsupported or incomplete record fields");
        // Schema 19 carries `track_fill_v1`: the room is the opt-in, so a
        // release client applies its frozen fill without a launch switch.
        // Schema 20 is the 0.4.0 room: track fill is its required feature
        // only. 18 and 19 still parse so the shared fixtures keep running;
        // ap_content_plan_room_current decides admission of a live room.
        const int schema_version = number(j["schema_version"], 18, kRoomSchema);
        const J &co = j["ctr_options"];
        J base=co;
        for(const char *key:{"include_battle_arenas","include_arcade_arenas","crystalsanity"})base.erase(key);
        // Optional envelope keys (#133 PR 4a), present when the option is set:
        // an explicit DeathLink send mask and the two warp-pad display settings
        // (apworld content_plan.ENVELOPE_OPTIONAL). Absent keeps the defaults.
        need(co.is_object(), "content-plan envelope must be an object");
        const bool send = co.contains("death_link_send"), display = co.contains("warp_pad_item_display"),
                   colors = co.contains("ap_item_type_colors");
        const int send_mask = send ? number(co["death_link_send"], 0, 7) : -1;
        const int display_mode = display ? number(co["warp_pad_item_display"], 0, 1) : 0;
        const bool has_weapon_roll = co.contains("itemsanity_roll_behavior");
        const int weapon_roll = has_weapon_roll ? number(co["itemsanity_roll_behavior"], 0, 2) : 0;
        base.erase("itemsanity_roll_behavior");
        need(!colors || co["ap_item_type_colors"].is_boolean(), "ap_item_type_colors must be true or false");
        for(const char *key:{"death_link_send","warp_pad_item_display","ap_item_type_colors"})base.erase(key);
        // Stat settings (#133 PR 4b), present only when set: the starting
        // racer's class, Penta's MAX table, and the resolved editable-stats
        // trio (apworld content_plan.STAT_ENVELOPE): editable stats (source 2,
        // owner 1 or 2, editing on) or Progressive Stats (source 1, owner the
        // stats mode, editing off, #133 PR 4c), checked against the plan below.
        const bool stat_class = co.contains("starting_stat_class"), penta = co.contains("penta_stats");
        const bool trio = co.contains("stat_source") || co.contains("stat_owner") || co.contains("stat_editing_allowed");
        const int start_class = stat_class ? number(co["starting_stat_class"], 1, 4) : 0;
        need(!penta || number(co["penta_stats"], 1, 1) == 1, "penta_stats must be 1 when present");
        int stat_owner = 0, stat_source = 0;
        if (trio) {
            need(co.contains("stat_source") && co.contains("stat_owner") && co.contains("stat_editing_allowed"),
                 "stat_source, stat_owner and stat_editing_allowed must be sent together");
            stat_source = number(co["stat_source"], 1, 2);
            need(co["stat_editing_allowed"] == (stat_source == 2),
                 "stat_source, stat_owner and stat_editing_allowed must be editable stats or Progressive Stats together");
            stat_owner = number(co["stat_owner"], 1, 2);
        }
        for(const char *key:{"starting_stat_class","penta_stats","stat_source","stat_owner","stat_editing_allowed"})base.erase(key);
        // Item Box Locations (#133 PR 4e): `box_locations` true and the seed's
        // `color_boxes_by_item`, present exactly with the plan's record.
        const bool box_flag = co.contains("box_locations"), box_colours = co.contains("color_boxes_by_item");
        need(!box_flag || co["box_locations"] == true, "box_locations must be true when present");
        need(!box_colours || co["color_boxes_by_item"].is_boolean(), "color_boxes_by_item must be true or false");
        const bool has_box_count = co.contains("item_box_count");
        const int box_count = has_box_count ? number(co["item_box_count"], 1, 50) : 15;
        for(const char *key:{"box_locations","color_boxes_by_item","item_box_count"})base.erase(key);
        const bool relic_progression = co.contains("relic_progression");
        if(relic_progression) {
            const J &map = co["relic_progression"];
            need(map.is_object() && map.size() == 3 && map.contains("Sapphire Relic") &&
                 map.contains("Gold Relic") && map.contains("Platinum Relic") &&
                 map["Sapphire Relic"].is_boolean() && map["Gold Relic"].is_boolean() &&
                 map["Platinum Relic"].is_boolean(), "relic_progression must name the three relic tiers with boolean values");
            base.erase("relic_progression");
        }
        fields(base, {"schema_version", "world_version", "content_plan", "goal", "goal_oxide", "goal_bosses", "goal_gems", "starting_character", "character_unlocks", "progressive_boost", "progressive_stats", "hit_character", "death_link", "deathlink_amnesty"});
        need(number(co["schema_version"]) == schema_version && co["content_plan"] == true,
             "inconsistent content-plan envelope");
        need(co["goal"] == -1 && co["character_unlocks"].is_boolean() && co["hit_character"].is_boolean(),
             "unsupported content-plan options");
        const int boost_mode = number(co["progressive_boost"], 0, 2), stats_mode = number(co["progressive_stats"], 0, 2);
        size_t nodes = 0, bytes = 0; budget(co, 0, nodes, bytes);
        State candidate;
        envelope_box_colours = box_colours && co["color_boxes_by_item"] == true;
        validate(j["content_plan"], candidate);
        need(!weapon_roll || candidate.itemsanity, "itemsanity_roll_behavior needs Itemsanity checks");
        need(schema_version == kRoomSchema || has_feature(j["content_plan"], kTrackFill) == (schema_version == 19),
             "track fill required feature and room schema disagree");
        bool arenas=false,arcade=false,pickups=false;
        for(const auto &pad:candidate.pads)if(pad.occupied && pad.crystal) {
            arenas=true;arcade |= AP_ArcadeArenaIndex(pad.retail_id)>=0;pickups |= pad.crystal_count>0;
        }
        // Character Unlocks (#133 PR 4b) is on exactly when the plan has its
        // `racers` record, and the envelope's starting racer is the record's.
        need(co["character_unlocks"].get<bool>() == candidate.racers &&
             (!candidate.racers || number(co["starting_character"], 0, last_racer(candidate)) == candidate.starting_character),
             "character envelope disagrees with the plan's racers record");
        // Capability packs (#133 PR 4c): the envelope's two modes are the
        // record's (0 without it), and Progressive Stats sends source 1 with
        // its mode as owner.
        need(boost_mode == candidate.capability.boost_mode && stats_mode == candidate.capability.stats_mode,
             "capability envelope disagrees with the plan's capability record");
        // Hit Character (#133 PR 4d): the envelope flag and the room's block
        // follow the plan's record.
        need(co["hit_character"].get<bool>() == candidate.hit && hit_block == candidate.hit,
             "Hit Character envelope or block disagrees with the plan's global_checks record");
        need((stat_source == 1) == (stats_mode != 0) && (stat_source != 1 || stat_owner == stats_mode),
             "a Progressive Stats plan must send stat_source 1 with its mode as stat_owner");
        need(box_flag == (candidate.item_boxes.present != 0) && box_colours == box_flag,
             "box envelope disagrees with the plan's item_boxes record");
        need(has_box_count == (candidate.item_boxes.present && candidate.item_boxes.box_count != 15) &&
             (!has_box_count || box_count == candidate.item_boxes.box_count), "item_box_count envelope disagrees with plan");
        const size_t optional = (send ? 1u : 0u) + (display ? 1u : 0u) + (colors ? 1u : 0u) +
                                (has_weapon_roll ? 1u : 0u) +
                                (stat_class ? 1u : 0u) + (penta ? 1u : 0u) + (trio ? 3u : 0u) +
                                (box_flag ? 2u : 0u) + (has_box_count ? 1u : 0u) + (relic_progression ? 1u : 0u);
        if(arenas) {
            need(co.size()==base.size()+3+optional && co.at("include_battle_arenas")==true &&
                 co.at("include_arcade_arenas")==arcade && co.at("crystalsanity")==pickups,"arena options disagree with plan");
        } else need(co.size()==base.size()+optional && !co.contains("include_battle_arenas") &&
                    !co.contains("include_arcade_arenas") && !co.contains("crystalsanity"),"arena options without arena entries");
        // The plan owns content availability; legacy arena-pad filtering must
        // not close a physical arena seat holding a Trophy entry.
        ctr_cfg.include_battle_arenas=1;
        // The goal keys follow the plan (#133 PR 6): goal_oxide and
        // goal_bosses its `bosses` record (3 and 0 without one), goal_gems its
        // Gem arm (0 when the goal has none).
        need(number(co["goal_gems"], 0, 5) == candidate.goal_count &&
             number(co["goal_oxide"], 0, 3) == candidate.bosses.oxide_goal &&
             number(co["goal_bosses"], 0, 4) == candidate.bosses.bosses_required, "goal envelope disagrees with plan");
        ctr_cfg.starting_character = number(co["starting_character"], 0, last_racer(candidate));
        ctr_cfg.custom_racer_count = candidate.playable_customs;
        need(!outside_team(candidate, ctr_cfg.starting_character), "the starting racer is not in the racer team");
        ctr_cfg.racer_team = candidate.team.empty() ? 0 : AP_RACER_TEAM_ON;
        for (const int racer : candidate.team) if (racer < AP_CUSTOM_RACER_FIRST) ctr_cfg.racer_team |= 1u << racer;
        ctr_cfg.combined_racers = candidate.combined;
        need(candidate.team_class.empty() || !stat_source, "a team class needs the racers' class stats");
        std::memset(ctr_cfg.team_class, 0, sizeof ctr_cfg.team_class);
        for (const auto &row : candidate.team_class) ctr_cfg.team_class[row.first] = (unsigned char)(1 + row.second);
        std::memset(ctr_cfg.start_rank, 0, sizeof ctr_cfg.start_rank);
        for (const auto &row : candidate.start_rank)
            for (int stat = 0; stat < 3; ++stat) ctr_cfg.start_rank[row.first][stat] = (unsigned char)row.second[stat];
        ctr_cfg.opener_racers = 0;
        for (const int racer : candidate.openers) ctr_cfg.opener_racers |= 1u << racer;
        ctr_cfg.surprise_racers = 0;
        for (const int racer : candidate.surprise) if (racer < AP_CUSTOM_RACER_FIRST) ctr_cfg.surprise_racers |= 1u << racer;
        ctr_cfg.custom_rival_count = (int)candidate.custom_racers.size() - candidate.playable_customs;
        for (size_t i = 0; i < candidate.custom_racers.size(); ++i) {
            ctr_cfg.custom_racer_item[i] = candidate.custom_racers[i].item;
            ctr_cfg.custom_racer_base[i] = candidate.custom_racers[i].base;
        }
        // 0 off, 1 mask_reset, 2 any_hit, 3 race_loss (#286), 4 weapon_hit
        // (#483). Before #133 PR 4a this refused race_loss, which the apworld
        // emits for content plans too.
        ctr_cfg.death_link = number(co["death_link"], 0, 4);
        ctr_cfg.deathlink_amnesty = number(co["deathlink_amnesty"], 1, 30);
        ctr_cfg.death_link_send = send_mask; // -1 absent: the legacy coupling
        ctr_cfg.warp_pad_item_display = display_mode;
        ctr_cfg.ap_item_type_colors = colors ? (co["ap_item_type_colors"].get<bool>() ? 1 : 0) : 1;
        text(co["world_version"]); copy(ctr_cfg.world_version, co["world_version"]);
        ctr_cfg.goal = -1; ctr_cfg.goal_oxide = 3; ctr_cfg.goal_bosses = 0; ctr_cfg.goal_gems = candidate.goal_count;
        // Boss garages (#133 PR 6): the normal room's garage, Oxide and goal
        // code runs on these, as from a normal room's slot_data: the garage
        // roll as boss_req (boss_garage_req mode 2), the Oxide garage's four Keys,
        // the composed goal, the Final Challenge relic gate and venue, and the
        // drawn venues as a boss_encounters record (ctr_boss_encounters).
        std::memset(&ctr_boss_encounters, 0, sizeof ctr_boss_encounters);
        ctr_boss_encounters.state = AP_BOSS_ENC_RETAIL;
        if (candidate.bosses.present) {
            const ctr_content_bosses &b = candidate.bosses;
            ctr_cfg.goal_oxide = b.oxide_goal;
            ctr_cfg.goal_bosses = b.bosses_required;
            ctr_cfg.oxide_1_optional = b.oxide_1_optional;
            ctr_cfg.oxide_final_unlock = b.final_unlock;
            ctr_cfg.oxide_final_count = b.final_count;
            for (int g = 0; g < 4; ++g)
                ctr_cfg.boss_req[g] = ctr_req{b.garage_req_type[g], b.garage_req_count[g], b.garage_req_colour[g]};
            ctr_cfg.boss_req[4] = ctr_req{2, 4, -1};
            for (int g = 0; g < 5; ++g) ctr_cfg.boss_n_tracks[g] = 0;
            if (b.track_shuffle || b.extended) {
                ctr_boss_encounters.state = AP_BOSS_ENC_VALID;
                for (int g = 0; g < 4; ++g) {
                    ctr_boss_encounters.track[g] = (signed char)b.venues[g];
                    // #133 PR 6b: custom bytes on the home LevelID.
                    ctr_boss_encounters.custom[g] = (unsigned char)(b.venue_package[g] >= 0 || b.venue_cortex[g]);
                    ctr_boss_encounters.points[g] = (short)b.venue_points[g];
                }
            }
            // J11: the opponent and kit draw as an ordinary version 2 record
            // fills it (ap_seedcfg_parse_boss_encounters), so the J03 runtime
            // (P2 seat, model sideload, adapter, panel, loss easing, the Hit
            // identities) runs unchanged. No gauntlet: a plan has no Purple
            // Gem Cup.
            if (b.extended) {
                AP_BossEncounters &e = ctr_boss_encounters;
                e.version = AP_BOSS_ENCOUNTERS_VERSION_2;
                e.kit = (unsigned char)b.kit_shuffle;
                e.lossEasing = (unsigned char)b.loss_easing;
                for (int g = 0; g < 4; ++g) {
                    e.opponent[g] = (short)b.opponent[g];
                    e.composed[g] = (unsigned char)b.kit_shuffle;
                    if (b.kit_shuffle) std::memcpy(e.schedule[g], candidate.kits[g], sizeof e.schedule[g]);
                }
                e.trackOn = (unsigned char)b.track_shuffle;
                e.opponentOn = (unsigned char)b.opponent_shuffle;
                e.oxideInPool = (unsigned char)b.oxide_in_pool;
                // The Purple Gem Cup gauntlet: leg i arms garage i's racer with
                // garage i's kit, its segments mapped onto the leg's track as a
                // drawn venue maps them. A leg no retail track certified for that
                // garage carries no attack (apworld content_bosses, `gauntlet`).
                e.gauntletOn = (unsigned char)b.gauntlet;
                for (const auto &pad : candidate.pads) {
                    if (!b.gauntlet || !pad.occupied || !pad.cup || pad.gem_cup != kPurpleGemCup) continue;
                    for (int g = 0; g < AP_BOSS_GAUNTLET_LEGS; ++g) {
                        const int level = pad.legs[g].retail_id;
                        e.gauntletAttacker[g] = e.opponent[g];
                        e.gauntletTrack[g] = -1;
                        if (level < 0 || level >= AP_BOSS_VENUE_TRACKS || !AP_BossVenueCertified(g, level)) continue;
                        const int home = AP_BOSS_VENUE_RESTART_POINTS[AP_BOSS_VENUE_GARAGE[g].homeLevel] - 1;
                        e.gauntletTrack[g] = (signed char)level;
                        e.gauntletComposed[g] = 1;
                        std::memcpy(e.gauntletSchedule[g], candidate.kits[g], sizeof e.gauntletSchedule[g]);
                        for (int s = 0; s < AP_BOSS_VENUE_SEGMENTS; ++s)
                            e.gauntletSchedule[g][s].checkpoint = (unsigned char)AP_BossVenueCheckpoint(
                                AP_BOSS_VENUE_GARAGE[g].attack[s], home, AP_BOSS_VENUE_RESTART_POINTS[level] - 1);
                    }
                }
                e.oxideProfileAll = (unsigned char)b.oxide_profile_all;
                e.finalPresent = (unsigned char)(b.oxide_goal != 3 && (b.oxide_in_pool || b.oxide_profile_all));
                e.oxideDisabled = (unsigned char)(b.oxide_goal == 3);
                e.finalOpponent = (short)(e.finalPresent ? b.final_opponent : AP_BOSS_OXIDE_CHARACTER);
                e.finalComposed = (unsigned char)(e.finalPresent && b.oxide_profile_all);
                if (e.finalComposed) std::memcpy(e.finalSchedule, candidate.final_kit, sizeof e.finalSchedule);
                ap_cfg_log("[AP CFG] content_plan bosses: opponents=%d,%d,%d,%d final=%d kit=%d easing=%d%s\n",
                           e.opponent[0], e.opponent[1], e.opponent[2], e.opponent[3], e.finalOpponent, e.kit,
                           e.lossEasing, e.finalComposed ? " oxide composed" : "");
            }
            // The final's own kits hold in a room without drawn encounters too.
            for (int i = 0; i < 2; ++i) ctr_boss_encounters.finalKitOn[i] = candidate.finale_kit_on[i];
            std::memcpy(ctr_boss_encounters.finalKit, candidate.finale_kits, sizeof ctr_boss_encounters.finalKit);
            std::memset(&ctr_cfg.oxide_final_venue, 0, sizeof ctr_cfg.oxide_final_venue);
            ctr_cfg.oxide_final_venue.host_level_id = -1;
            ctr_cfg.oxide_final_venue.location = -1;
            ctr_cfg.oxide_final_venue.wumpa_location = -1; // a boss race routes no Reach 10 Wumpa
            if (b.oxide_goal != 3) {
                ctr_oxide_final_venue &v = ctr_cfg.oxide_final_venue;
                v.seen = v.valid = 1;
                v.track = b.final_track;
                // The chaos Final Challenge: this seed's five bosses, with or
                // without drawn encounters.
                v.chaos = b.final.rival_count == AP_CONTENT_FINAL_RIVALS;
                std::memcpy(v.chaos_lineup, b.final.rivals, sizeof v.chaos_lineup);
                v.host_level_id = CTR_CFG_CORTEX_HOST_LEVEL;
                v.location = 35011105;
                std::snprintf(v.lev_sha256, sizeof v.lev_sha256, "%s", CTR_CFG_CORTEX_LEV_SHA256);
                std::snprintf(v.vrm_sha256, sizeof v.vrm_sha256, "%s", CTR_CFG_CORTEX_VRM_SHA256);
            }
        }
        ctr_cfg.character_unlocks = candidate.racers ? 1 : 0;
        ctr_cfg.racer_locked_pads = candidate.racers ? candidate.requested_locks : 0;
        ctr_cfg.character_phase_present = 1;
        // Racer locks into the normal room's arrays (dense pads and the cup
        // range 100..104), so the pad's racer line, the warp-commit seating and
        // the tracker read them as on a normal room (#133 PR 4b).
        for (const auto &pad : candidate.pads)
            if (pad.occupied && pad.racer_lock >= 0) {
                if (pad.physical >= 100 && pad.physical <= 104) ctr_cfg.gem_cup_racer_lock[pad.physical - 100] = pad.racer_lock;
                else if (pad.physical >= 0 && pad.physical < CTR_CFG_PAD_COUNT) ctr_cfg.racer_lock[pad.physical] = pad.racer_lock;
            }
        ctr_cfg.starting_stat_class = start_class;
        ctr_cfg.penta_stats = penta ? 1 : 0;
        ctr_cfg.stat_source = stat_source;
        ctr_cfg.stat_owner = stat_owner;
        ctr_cfg.stat_editing_allowed = stat_source == 2 ? 1 : 0;
        ctr_cfg.editable_stats = stat_source == 2 ? stat_owner : 0; // the raw option, for logs only
        // Capability packs (#133 PR 4c): the kart reads these like a normal room's.
        ctr_cfg.boost_mode = candidate.capability.boost_mode;
        ctr_cfg.boost_blue_fire = candidate.capability.boost_blue_fire;
        ctr_cfg.boost_tree = candidate.capability.tree;
        ctr_cfg.stats_mode = candidate.capability.stats_mode;
        if (candidate.capability.present) {
            ctr_cfg.logic_difficulty = candidate.capability.logic_difficulty;
            ctr_cfg.shortcut_knowledge = candidate.capability.shortcut_knowledge;
        }
        // Item Box Locations (#133 PR 4e): the boxes stand from the room's own
        // codes (server liveness, AP_BoxInSeed); the colours are the seed's,
        // ANDed with the player's own setting as on a normal room.
        if (candidate.item_boxes.present) {
            ctr_cfg.shortcut_knowledge = candidate.item_boxes.shortcut_knowledge;
            ctr_cfg.color_boxes_by_item = co["color_boxes_by_item"].get<bool>() ? 1 : 0;
        }
        ctr_cfg.shuffle_gems = ctr_cfg.shuffle_keys = 1;
        ctr_cfg.shuffle_warp_pads = 0; // Hub objects keep their physical IDs.
        ctr_cfg.warppad_unlock_mode = 0;
        // The trophy-count doors (#133 PR 6); empty garages stay shut anyway.
        ctr_cfg.bossgarage_mode = candidate.bosses.present ? 2 : 0;
        ctr_cfg.one_lap_cups = 0;
        if (!candidate.bosses.present) ctr_cfg.oxide_1_optional = 0;
        ctr_cfg.relic_min_time = ctr_cfg.relics_require_perfect = 0;
        // Itemsanity (#133 PR 4d): the runtime keys on the room holding the use
        // checks (AP_ItemsanityActive); the flag feeds the tracker panel.
        ctr_cfg.itemsanity = candidate.itemsanity ? 1 : 0;
        ctr_cfg.itemsanity_roll_behavior = weapon_roll;
        // Hit Character: the normal room's parser with the content-plan Key
        // fallback, then the fallback must be exactly the guests whose unlock
        // wins are not in the plan (the apworld derives it the same way).
        if (candidate.hit) {
            if (!parse_hit_character(j, true)) { forget(); return 0; }
            for (int g = 0; g < CTR_CFG_HIT_TRIGGER_COUNT; ++g) {
                const ctr_hit_trigger &t = ctr_cfg.hit.triggers[g];
                bool present = false;
                for (int k = 0; k < t.count; ++k) present |= candidate.checks.count(t.any_of[k]) != 0;
                need((t.fallback_keys > 0) == (t.count > 0 && !present), "hit_character_encounters fallback disagrees with the plan's unlock wins");
            }
            // Content-plan cups (#133 PR 5b): one draw order per cup of the
            // plan, by name index, and none for any other index.
            for (int c = 0; c < CTR_CFG_HIT_CONTENT_CUP_COUNT; ++c) {
                bool cup = false;
                for (const auto &pad : candidate.pads) cup |= pad.occupied && pad.cup && pad.cup_index == c;
                need((ctr_cfg.hit.content_cup_present[c] != 0) == cup,
                     "hit_character_encounters content_cups disagrees with the plan's cups");
            }
        }
        // The Wumpa Shop and goal (J11): the ordinary `wumpa_shop` block and
        // goal keys rebuilt from the plan and read by the ordinary parser, so
        // ctr_wumpa_shop is exactly what a normal room with these values
        // fills. Banking runs when the shop or the goal is on.
        if (candidate.wumpa.shop_slots || candidate.wumpa.goal) {
            const ctr_content_wumpa &w = candidate.wumpa;
            J room = J::object(), opt = {{"goal_wumpa", w.goal}, {"wumpa_shop_hints", w.shop_slots ? w.hints != 0 : true}};
            if (w.shop_slots) {
                J hubs = J::array();
                for (int h = 0; h < AP_WUMPA_SHOP_HUBS; ++h) {
                    J slots = J::array();
                    const int initial = std::min(w.shop_slots, std::max(2, (w.shop_slots + 1) / 2));
                    for (int n = 1; n <= w.shop_slots; ++n) {
                        const int later = n - initial;
                        slots.push_back({{"code", AP_WumpaShopCode(h, n)}, {"price", candidate.shop_price[h][n - 1]},
                                         {"unlock_banked", later <= 0 ? 0 : std::max(1, (50 * later * w.prices + 50) / 100)}});
                    }
                    hubs.push_back({{"level", AP_WumpaShopHubLevel(h)}, {"slots", slots}});
                }
                room["wumpa_shop"] = {{"version", AP_WUMPA_SHOP_BLOCK_VERSION}, {"hubs", hubs}};
                opt["wumpa_shop_slots"] = w.shop_slots;
            }
            AP_WumpaShopConfig shop;
            const std::string line = ap_wumpa_shop_parse(room, opt, 18, &shop);
            if (!line.empty()) ap_cfg_log("%s", line.c_str());
            need((!w.shop_slots || shop.state == AP_WUMPA_SHOP_VALID) && shop.goal == w.goal,
                 "the Wumpa Shop configuration the plan fills is refused");
            ctr_wumpa_shop = shop;
            ap_cfg_log("[AP WUMPA SHOP] content_plan slots=%d goal=%d hints=%d\n", shop.slots, shop.goal, shop.hints);
        }
        state = std::move(candidate);
        if (traps) ap_seedcfg_parse_trap_identities(j, 18);
        ctr_cfg.relic_boxes = state.relic_boxes;
        ctr_cfg.schema_version = schema_version; // commit after complete validation
        return 2;
    } catch (const std::exception &e) {
        ctr_cfg.hit.valid = 0; // a Hit block parsed before the refusal never stays active
        std::memset(&ctr_wumpa_shop, 0, sizeof ctr_wumpa_shop);
        forget();
        hit_reject("content_plan: %s", e.what());
        return 0;
    }
}

extern "C" int ap_content_plan_present(void) {
    return content_plan::state.parsed && ctr_cfg.schema_version >= 18 &&
        ctr_cfg.schema_version <= content_plan::kRoomSchema && !ctr_cfg.seed_rejected;
}
// 0.4.0 admits only rooms its own apworld made.
extern "C" int ap_content_plan_room_current(void) {
    return ap_content_plan_present() && ctr_cfg.schema_version == content_plan::kRoomSchema;
}
extern "C" int ap_content_track_fill_available(const char *lev_sha, const char *vrm_sha, unsigned int laps) {
    const auto *entry = content_plan::bundled_fill(lev_sha, vrm_sha, laps);
    return entry && entry->relic;
}
static bool read_bundled_fill(const char *assets, const char *lev_sha, const char *vrm_sha,
                              unsigned int laps, bool relic, ctr_content_package &package,
                              std::vector<ctr_content_fill_crate> &crates,
                              std::vector<ctr_content_fill_weapon> &weapons) {
    using namespace content_plan;
    const auto *entry = bundled_fill(lev_sha, vrm_sha, laps);
    if (!assets || !entry || !(relic ? entry->relic : entry->arcade)) return false;
    try {
        std::ifstream input(std::string(assets) + "/track_fill/" + entry->path, std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        need(input && size > 0 && size <= 128 * 1024, "missing or oversized bundled track fill");
        std::string raw((size_t)size, '\0');
        input.seekg(0);
        need((bool)input.read(raw.data(), size), "could not read bundled track fill");
        const auto fill = J::parse(raw);
        need(fill.at("fill_sha256") == entry->fill_sha, "bundled track fill differs from the client pin");
        const auto &times = fill.at("relic_targets");
        int ticks[3] = {};
        if (!times.is_null()) {
            ticks[0] = number(times.at("sapphire"), 1, 960 * 60 * 60);
            ticks[1] = number(times.at("gold"), 1, 960 * 60 * 60);
            ticks[2] = number(times.at("platinum"), 1, 960 * 60 * 60);
            need(ticks[0] > ticks[1] && ticks[1] > ticks[2], "invalid bundled track fill targets");
        }
        fill_record(fill, lev_sha, vrm_sha, entry->laps, ticks, crates, weapons, package);
        std::copy(ticks, ticks + 3, package.relic_targets);
        return true;
    } catch (const std::exception &e) {
        ap_cfg_log("[TrackFill] bundled file refused: %s\n", e.what());
        return false;
    }
}
extern "C" int ap_content_track_fill_bundled(const char *assets, const char *lev_sha, const char *vrm_sha,
                                            unsigned int laps,
                                            ctr_content_fill_crate *crates, int *targets) {
    std::vector<ctr_content_fill_crate> parsed;
    std::vector<ctr_content_fill_weapon> weapons;
    ctr_content_package package{};
    if (!crates || !targets ||
        !read_bundled_fill(assets, lev_sha, vrm_sha, laps, true, package, parsed, weapons)) return 0;
    std::copy(parsed.begin(), parsed.end(), crates);
    std::copy(std::begin(package.relic_targets), std::end(package.relic_targets), targets);
    return (int)parsed.size();
}
extern "C" int ap_content_track_fill_arcade(const char *assets, const char *lev_sha, const char *vrm_sha,
                                           unsigned int laps, ctr_content_package *package,
                                           ctr_content_fill_weapon *weapons) {
    const auto *entry = content_plan::bundled_fill(lev_sha, vrm_sha, laps);
    if (!entry || !entry->arcade) return 0;
    std::vector<ctr_content_fill_crate> crates;
    std::vector<ctr_content_fill_weapon> parsed;
    if (!read_bundled_fill(assets, lev_sha, vrm_sha, laps, false, *package, crates, parsed)) return -1;
    std::copy(parsed.begin(), parsed.end(), weapons);
    package->fill_weapon_count = (int)parsed.size();
    package->fill_weapons = weapons;
    return 1;
}
extern "C" int ap_content_plan_active(void) { return ap_content_plan_present() && content_plan::state.bound; }
extern "C" uint64_t ap_content_plan_epoch(void) { return ap_content_plan_active() ? content_plan::epoch : 0; }
extern "C" uint64_t ap_content_plan_room_identity(void) {
    return ap_content_plan_active() ? content_plan::state.room_identity : 0;
}
extern "C" const ctr_content_pad *ap_content_plan_pad(int physical) {
    if (ap_content_plan_active() && physical >= AP_CONTENT_GARAGE_CUP_PAD && physical < AP_CONTENT_GARAGE_CUP_PAD + 4) {
        const int g = physical - AP_CONTENT_GARAGE_CUP_PAD;
        return content_plan::state.bosses.cup[g] ? &content_plan::state.garage_cups[g] : nullptr;
    }
    if (ap_content_plan_active() && physical >= 0 &&
        static_cast<size_t>(physical) < content_plan::state.pad_by_physical.size()) {
        const auto row = content_plan::state.pad_by_physical[physical];
        if (row) return &content_plan::state.pads[row - 1];
    }
    return nullptr;
}
extern "C" int ap_content_plan_cortex(void) { return ap_content_plan_active() && content_plan::state.cortex; }
extern "C" const char *ap_content_plan_check_title(int64_t code) {
    if (!ap_content_plan_active()) return nullptr;
    const auto &titles = content_plan::state.tracker_titles;
    const auto it = titles.find(code);
    return it == titles.end() ? nullptr : it->second.c_str();
}
extern "C" const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count) {
    *count = 0;
    if (!ap_content_plan_active()) return nullptr;
    const auto &routes = content_plan::state.tracker_routes;
    const auto it = routes.find(code);
    if (it == routes.end()) return nullptr;
    *count = (int)it->second.size();
    return it->second.data();
}
extern "C" const int64_t *ap_content_plan_wumpa_checks(int *count) {
    const auto &checks = content_plan::state.tracker_wumpa;
    *count = ap_content_plan_active() ? (int)checks.size() : 0;
    return *count ? checks.data() : nullptr;
}
extern "C" const int64_t *ap_content_plan_tracker_locations(int node, int *count) {
    *count = 0;
    if (!ap_content_plan_active()) return nullptr;
    const auto it = content_plan::state.tracker_locations.find(node);
    if (it == content_plan::state.tracker_locations.end()) return nullptr;
    *count = (int)it->second.size();
    return it->second.data();
}
extern "C" const ctr_content_sanity *ap_content_plan_sanity(const char *track_id) {
    if (!ap_content_plan_active() || !track_id) return nullptr;
    const auto it = content_plan::state.sanity.find(track_id);
    return it == content_plan::state.sanity.end() ? nullptr : &it->second;
}
extern "C" const ctr_content_sanity *ap_content_plan_sanity_boss(int boss) {
    return boss >= 0 && boss < 6 ? ap_content_plan_sanity(content_plan::state.sanity_boss_tracks[boss].c_str()) : nullptr;
}
extern "C" int ap_content_plan_sanity_pad(int physical, int family, int64_t *out, int capacity) {
    if (!ap_content_plan_active() || family < 0 || family > 2 || capacity < 0) return 0;
    const auto it = content_plan::state.sanity_pads.find(physical);
    if (it == content_plan::state.sanity_pads.end()) return 0;
    int n = 0;
    for (int64_t code : it->second[family]) { if (n >= capacity) break; if (out) out[n] = code; ++n; }
    return n;
}
extern "C" const ctr_content_package *ap_content_plan_package(int index) {
    return ap_content_plan_active() && index >= 0 && index < content_plan::state.package_count ? &content_plan::state.packages[index] : nullptr;
}
extern "C" const char *ap_content_plan_package_json(int index, int baked_wumpa) {
    using namespace content_plan;
    const auto *package = ap_content_plan_package(index);
    if (!package) return "";
    auto &saved = state.package_json[index];
    if (package->fill_fruit_count >= 2) {
        auto descriptor = J::parse(saved);
        descriptor["capabilities"]["wumpa"] = baked_wumpa != 0;
        saved = descriptor.dump();
    }
    return saved.c_str();
}
extern "C" const ctr_content_checks *ap_content_plan_checks(void) {
    static const ctr_content_checks none{};
    return ap_content_plan_active() ? &content_plan::state.families : &none;
}
extern "C" const ctr_content_capability *ap_content_plan_capability(void) {
    static const ctr_content_capability none{};
    return ap_content_plan_active() ? &content_plan::state.capability : &none;
}
extern "C" int ap_content_plan_start_count(int64_t item) {
    if (!ap_content_plan_active()) return 0;
    const auto it = content_plan::state.starts.find(item);
    return it == content_plan::state.starts.end() ? 0 : it->second;
}
extern "C" int ap_content_plan_ruling_version(void) {
    return ap_content_plan_active() ? content_plan::state.track_ruling_version : -1;
}
extern "C" int ap_content_plan_check_boost(int64_t location) {
    if (!ap_content_plan_active()) return 0;
    const auto it = content_plan::state.boosts.find(location);
    return it == content_plan::state.boosts.end() ? 0 : it->second;
}
extern "C" int ap_content_plan_check_requires_stats(int64_t location) {
    return ap_content_plan_active() && content_plan::state.stat_checks.count(location) != 0;
}
extern "C" const ctr_content_item_boxes *ap_content_plan_item_boxes(void) {
    static const ctr_content_item_boxes none{};
    return ap_content_plan_active() ? &content_plan::state.item_boxes : &none;
}
extern "C" const ctr_custom_racer *ap_content_plan_custom_racers(int *count) {
    const auto &racers = content_plan::state.custom_racers;
    *count = ap_content_plan_active() ? (int)racers.size() : 0;
    return *count ? racers.data() : nullptr;
}
extern "C" const ctr_content_skin *ap_content_plan_skins(int *count) {
    const auto &skins = content_plan::state.skins;
    *count = ap_content_plan_active() ? (int)skins.size() : 0;
    return *count ? skins.data() : nullptr;
}
extern "C" const ctr_content_item *ap_content_plan_item(int64_t item) {
    return ap_content_plan_active() && item >= 35010000 && item <= 35010014 ? &content_plan::state.items[item - 35010000] : nullptr;
}
extern "C" int ap_content_plan_gems_held(const int received_gems[5]) {
    if (!ap_content_plan_active() || !received_gems) return 0;
    int count = 0;
    for (int i = 0; i < 5; ++i) if ((content_plan::state.goal_mask & (1 << i)) && received_gems[i] > 0) ++count;
    return count;
}
extern "C" int ap_content_plan_goal(const int received_gems[5]) {
    if (!ap_content_plan_active() || !received_gems) return 0;
    return ap_content_plan_gems_held(received_gems) >= content_plan::state.goal_count;
}
extern "C" const ctr_content_bosses *ap_content_plan_bosses(void) {
    static const ctr_content_bosses none{};
    return ap_content_plan_active() ? &content_plan::state.bosses : &none;
}
extern "C" const AP_HubGates *ap_content_plan_hub_gates(void) {
    static const AP_HubGates none{};
    return ap_content_plan_active() ? &content_plan::state.gates : &none;
}
extern "C" const ctr_content_hidden *ap_content_plan_hidden(void) {
    static const ctr_content_hidden none{};
    return ap_content_plan_active() ? &content_plan::state.hidden : &none;
}
extern "C" const ctr_content_reveal *ap_content_plan_reveal(void) {
    static const ctr_content_reveal none{};
    return ap_content_plan_active() ? &content_plan::state.reveal : &none;
}
extern "C" int ap_content_plan_allow_chaos(void) {
    return ap_content_plan_active() && content_plan::state.allow_chaos;
}
extern "C" int ap_content_plan_reveal_pickups(void) {
    return ap_content_plan_active() ? content_plan::state.reveal_pickups : (int)AP_REVEAL_NEVER;
}
extern "C" const ctr_content_wumpa *ap_content_plan_wumpa(void) {
    static const ctr_content_wumpa none{};
    return ap_content_plan_active() ? &content_plan::state.wumpa : &none;
}
extern "C" const ctr_content_pad_client *ap_content_plan_pad_client(void) {
    static const ctr_content_pad_client empty{};
    return ap_content_plan_active() ? &content_plan::state.pad_client : &empty;
}
extern "C" int ap_content_plan_ctr_first(void) { return ap_content_plan_active() && content_plan::state.ctr_first; }
extern "C" int ap_content_plan_bind(const char *seed, int team, int slot, const int64_t *locations, size_t count) {
    using namespace content_plan;
    state.bound = false;
    try {
        need(ap_content_plan_present(), "no parsed content plan to bind");
        need(seed && seed[0] && std::strlen(seed) <= 1024 && team >= 0 && slot > 0, "missing room/slot identity");
        need(count == state.checks.size() && (!count || locations), "room location count differs from content plan");
        std::set<int64_t> actual;
        for (size_t i = 0; i < count; ++i) need(actual.insert(locations[i]).second, "duplicate room location");
        need(actual == state.checks, "room locations differ from content plan");
        const std::string identity = J::array({seed, team, slot, state.canonical}).dump();
        if (identity != previous_identity) { ++epoch; previous_identity = identity; }
        // Stable across processes and independent of the current transport.
        uint64_t hash = UINT64_C(14695981039346656037);
        for (unsigned char byte : identity)
            hash = (hash ^ byte) * UINT64_C(1099511628211);
        state.room_identity = hash ? hash : 1;
        state.bound = true;
        return 1;
    } catch (const std::exception &e) {
        forget(); ap_seedcfg_reject_late(e.what()); return 0;
    }
}
