"""Generate one room per option value on a fully supported base YAML.

usage: generate.py WORLD_CHECKOUT OUT_DIR SHARD SHARDS
Writes OUT_DIR/<case>.json ({slot_data, locations}) or <case>.error.
"""
import contextlib
import io
import itertools
import json
import os
import re
import sys
import tempfile
from pathlib import Path

world, out, shard, shards = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), int(sys.argv[3]), int(sys.argv[4])
out.mkdir(parents=True, exist_ok=True)
os.chdir(world)
sys.path[:0] = [str(world), str(world / "worlds/ctr/tools/solo")]
sys.modules["pyximport"] = None
import yaml
import Options
import worlds
import ctr_solo

ctr_solo.emit = lambda *a, **k: None
ctr_solo.SOLO_FORCED = {}  # Play Solo turns DeathLink off; a hosted room does not
BASE = {
    "oxide_goal": "disabled", "bosses_required_goal": 4, "podium_rungs": [], "crystal_challenge_count": 0,
    "trap_fill_percentage": 0,
    "track_modes": {"default": ["trophy", "ctr", "relic"], "Slide Coliseum": ["trophy", "relic"],
                    "Turbo Track": ["trophy", "relic"]},
}
ALL_RELICS = {"base": {"relics": {"sapphire": 17, "gold": 17, "platinum": 17}}}
OWN_ITEMS = {"character_unlocks": True, "progressive_boost": "per_character", "progressive_stats": "per_character"}
# Free-form options have no value list to walk.
EXTRA = {
    "track_modes": [{"default": ["trophy"]}, {"default": ["ctr", "relic"]}, {"default": ["relic"]},
                    {"default": ["trophy", "ctr", "relic"]}],
    "custom_tracks": [["garden-speedway"]],
    "relic_box_weights": [{"1": 50, "2": 30, "3": 20}],
    "relic_box_cycle_interval": ["1.5"],
    "relic_box_cycle_min_interval": ["1"],
    "relic_box_cycle_max_interval": ["3"],
    "requirement_weights": [{"Trophy": 10, "Key": 0}],
    "trap_weights": [{"icy_road": 100}],
    "required_entries": [["Crash Cove"], ["Skull Rock"]],
    "boss_character_pool": [["Coco Bandicoot", "Crash Bandicoot", "Dingodile", "Tiny Tiger"],
                            ["Fake Crash", "Penta Penguin", "N. Tropy", "Papu Papu"]],
    "boss_weapon_pool": [["bomb", "potion"], ["clock", "mask"], ["invisibility", "missile"]],
    "boss_track_pool": [["Crash Cove", "Tiger Temple", "Blizzard Bluff", "N. Gin Labs", "Cortex Castle"]],
    "warp_pad_rules": [{"Crash Cove": {"item": "free", "count": 0}}, {"Red Cup": {"item": "Red CTR Token", "count": 3}}],
    "item_pool": [ALL_RELICS],
    "custom_racers": [["velo"]],
    "team_classes": [{"Polar": "speed"}, {"Crash Bandicoot": "turning", "Coco Bandicoot": "balanced"}],
    "team_racers": [["velo", "Crash Bandicoot", "Ripper Roo", "Nitros Oxide"], ["Polar", "Pura", "N. Tropy", "Penta Penguin"]],
    "rival_only_racers": [["velo"]],
    "custom_racer_overrides": [{"velo": {"name": "Velo Two", "class": "turning"}}],
    "oxide_challenge_track": ["oxide_station", "random_track", "Hot Air Skyway", "Cortex Vortex"],
    "oxide_final_track": ["cortex_vortex", "oxide_station", "vanilla_chaos", "vortex_chaos", "random_track", "Hot Air Skyway"],
    "oxide_final_cup_tracks": [["Hot Air Skyway", "random_track"], ["Cortex Vortex", "N. Gin Labs"]],
    "oxide_final_guests": [["velo"], ["Penta Penguin"]],
    "warp_pad_tracks": [{"Crash Cove": "Hot Air Skyway"}, {"Polar Pass": "cortex-vortex", "Cortex Castle": "Crash Cove"}],
    "oxide_final_kits": [["default"], ["mixed"], ["ripper_roo"], ["papu_papu"], ["komodo_joe"], ["pinstripe"], ["n_oxide"]],
}
LEGACY = {"track_fill", "placed_track_letters", "box_locations", "character_looks"}
# Settings that only do something beside another one.
WITH = {
    "progressive_boost_blue_fire": {"progressive_boost": "shared_global"},
    "letters_per_track": {"lettersanity": "locations_and_items"},
    "reveal_pickups": {"wumpasanity": "both"},
    "relic_box_preset": {"relic_box_weights": {"1": 50, "2": 30, "3": 20}},
    "relic_box_cycle_behavior": {"relic_box_cycling": True},
    "relic_box_cycle_interval": {"relic_box_cycling": True},
    "relic_box_cycle_min_interval": {"relic_box_cycling": True, "relic_box_cycle_behavior": "random_intervals"},
    "relic_box_cycle_max_interval": {"relic_box_cycling": True, "relic_box_cycle_behavior": "random_intervals"},
    "trap_weights": {"trap_fill_percentage": 50},
    "requirement_weights": {"warppad_unlock_requirements": "randomized"},
    "warp_pad_rules": {"warppad_unlock_requirements": "randomized"},
    "crystalsanity": {"crystal_challenge_count": 4},
    "crystal_arenas": {"crystal_challenge_count": 4},
    "purple_cup_boss_gauntlet": {"boss_kit_shuffle": True},
    # The base room has no N. Oxide, and these belong to his races.
    "oxide_final_track": {"oxide_goal": "101_percent"},
    "oxide_challenge_track": {"oxide_goal": "101_percent"},
    "oxide_final_rivals": {"oxide_goal": "101_percent"},
    "oxide_final_format": {"oxide_goal": "101_percent"},
    "oxide_final_cup_tracks": {"oxide_goal": "101_percent", "oxide_final_format": "two_races"},
    "oxide_final_guests": {"oxide_goal": "101_percent"},
    "oxide_final_kits": {"oxide_goal": "101_percent"},
    "oxide_attack_profile": {"oxide_goal": "101_percent"},
    "oxide_weapon_pool": {"oxide_goal": "101_percent", "oxide_attack_profile": "all_compatible"},
    "oxide_final_challenge_unlock": {"oxide_goal": "101_percent", "item_pool": ALL_RELICS},
    "oxide_final_challenge_relic_count": {"oxide_goal": "101_percent"},
    "boss_attack_assignment": {"boss_kit_shuffle": True},
    "boss_attack_intensity": {"boss_kit_shuffle": True},
    "boss_loss_easing": {"boss_kit_shuffle": True},
    "boss_weapon_pool": {"boss_kit_shuffle": True},
    "boss_character_pool": {"boss_opponent_shuffle": True, "oxide_goal": "101_percent"},
    "boss_track_assignment": {"boss_opponent_shuffle": True, "boss_track_shuffle": True},
    "cup_only_podium_rungs": {"podium_rungs": ["finish_any"]},
    "wumpa_shop_prices": {"wumpa_shop_slots": 3},
    "boss_track_pool": {"boss_track_shuffle": True},
    "death_link_send": {"death_link": "mask_reset"},
    "custom_racer_overrides": {"custom_racers": ["velo"]},
    "team_racers": {"team_mode": "custom", "hit_character": True},
    "team_classes": {"team_mode": "bandicoots"},
    "team_starting_stats": {"team_mode": "bosses", "progressive_stats": "per_character"},
    "progressive_characters": OWN_ITEMS,
    "progressive_powerslide": {"progressive_boost": "shared_global"},
    "progressive_boost_blue_fire": {"progressive_boost": "shared_global", "logic_difficulty": "easy"},
    "hub_gate_requirement_level": {"hub_gate_requirements": "randomized"},
    "garage_requirement_level": {"garage_requirements": "randomized"},
    "warp_pad_tracks": {"cortex_vortex_track": "in_pool"},
    "blue_fire_tree": {"progressive_boost": "shared_global", "progressive_boost_blue_fire": "progressive"},
}
inherited = set(Options.PerGameCommonOptions.type_hints) | {"start_inventory_from_pool"}


def values(name, cls):
    found = []
    if name in EXTRA:
        return EXTRA[name]
    if issubclass(cls, Options.Toggle):
        return [False, True]
    if issubclass(cls, Options.Choice):
        return sorted(k for k in cls.options if k != "random")
    if issubclass(cls, Options.Range):
        return sorted({cls.range_start, cls.range_end, cls.default if isinstance(cls.default, int) else cls.range_start})
    if issubclass(cls, (Options.OptionSet, Options.OptionList)):
        keys = sorted(map(str, getattr(cls, "valid_keys", ()) or ()))
        return [[k] for k in keys[:6]] + ([keys] if keys else [])
    return found


MODES = BASE["track_modes"]
PRIVATE = {f"racer-{n}": {"id": f"test:racer-{n}", "name": f"Racer {n}", "base": base, "class": kind}
           for n, (base, kind) in enumerate([("Crash Bandicoot", "balanced"), ("Tiny Tiger", "acceleration"),
                                              ("Nitros Oxide", "speed"), ("Penta Penguin", "turning")] * 2)}
FINAL = {"oxide_goal": "101_percent", "oxide_final_challenge_relic_count": 3}
SANITY = {"itemsanity": True, "lap_completion_checks": True, "hit_character": True}
DRAWN = {"boss_opponent_shuffle": True, "boss_track_shuffle": True, "boss_kit_shuffle": True}
cases = [("base", {}),
         ("custom_tracks=trophy_only", {"custom_tracks": ["garden-speedway"], "required_entries": ["garden-speedway"],
                                        "cup_custom_legs": 0, "track_modes": {**MODES, "garden-speedway": ["trophy"]}}),
         ("goal=gems_and_boss", {"gems_required_goal": 5, "bosses_required_goal": 1}),
         ("goal=gems_only", {"gems_required_goal": 5, "bosses_required_goal": 0}),
         ("boss_cups=4.kits", {"boss_cups": 4, "boss_opponent_shuffle": True, "boss_track_shuffle": True, "boss_kit_shuffle": True,
                               "one_lap_cups": True, "lap_completion_checks": True}),
         ("racers=locks.hit", {**OWN_ITEMS, "custom_racers": ["velo"], "hit_character": True, "racer_locked_pads": 18}),
         ("racers=starter.hit", {**OWN_ITEMS, "custom_racers": ["velo"], "starting_character": "velo", "hit_character": True,
                                 "racer_locked_pads": 9}),
         ("racers=private.locks.hit", {"character_unlocks": True, "custom_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE,
                                       "hit_character": True, "racer_locked_pads": 18}),
         ("racers=no_unlocks", {"custom_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE,
                                "character_unlocks": False}),
         ("racers=rivals.hit", {**OWN_ITEMS, "custom_racers": ["velo"], "rival_only_racers": [*PRIVATE], "custom_racer_overrides": PRIVATE,
                                "hit_character": True, "racer_locked_pads": 9}),
         ("racers=rivals.only.hit", {**OWN_ITEMS, "rival_only_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE,
                                     "hit_character": True, "itemsanity": True}),
         ("racers=bosses.hit", {"custom_racers": ["velo"], "rival_only_racers": [*PRIVATE], "custom_racer_overrides": PRIVATE,
                                "hit_character": True, "boss_opponent_shuffle": True,
                                "boss_character_pool": ["velo", *PRIVATE, "Nitros Oxide", "Polar"]}),
         ("racers=bosses.cups.home", {"rival_only_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE, "boss_cups": 4,
                                      "boss_opponent_shuffle": True, "boss_track_shuffle": True, "boss_kit_shuffle": True,
                                      "boss_character_pool": ["velo", *PRIVATE, "Polar", "Pura"]}),
         ("racers=rivals.no_hit", {"rival_only_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE}),
         *((f"final=duo.kits.{a}.{b}", {**FINAL, "oxide_final_rivals": "duo", "oxide_final_kits": [a, b]})
           for a, b in (("n_oxide", "mixed"), ("mixed", "mixed"), ("papu_papu", "n_oxide"), ("default", "pinstripe"))),
         ("final=duo.default", {**FINAL, "oxide_final_rivals": "duo"}),
         ("final=duo.drawn", {**FINAL, **DRAWN, "oxide_final_rivals": "duo", "oxide_final_format": "two_races"}),
         ("final=duo.surprises.sanity", {**FINAL, **SANITY, "oxide_final_rivals": "duo", "oxide_final_guests": ["Polar", "velo"],
                                         "oxide_final_format": "two_races", "oxide_challenge_track": "random_track"}),
         ("final=chaos.two_races.sanity", {**FINAL, **SANITY, **DRAWN, "oxide_final_rivals": "chaos", "oxide_final_format": "two_races",
                                           "oxide_final_kits": ["mixed"]}),
         ("final=chaos.five_surprises", {**FINAL, "oxide_final_rivals": "chaos",
                                         "custom_racer_overrides": {k: PRIVATE[k] for k in list(PRIVATE)[:3]},
                                         "oxide_final_guests": ["velo", *list(PRIVATE)[:3], "Penta Penguin"]}),
         ("final=chaos.surprises.bosses", {**FINAL, "hit_character": True, "oxide_final_rivals": "chaos", "boss_opponent_shuffle": True,
                                           "custom_racer_overrides": PRIVATE, "rival_only_racers": [*list(PRIVATE)[2:]],
                                           "boss_character_pool": [*list(PRIVATE)[2:], "Polar", "Pura"],
                                           "oxide_final_guests": ["velo", "racer-0", "racer-1"], "oxide_final_kits": ["n_oxide"]}),
         ("final=oxide_surprise", {**FINAL, "hit_character": True, "boss_opponent_shuffle": True, "oxide_final_guests": ["N. Oxide"],
                                   "boss_character_pool": ["Nitros Oxide", "Polar", "Pura", "Tiny Tiger", "Dingodile", "N. Gin"]}),
         ("final=custom_tracks", {**FINAL, **SANITY, "custom_tracks": ["garden-speedway"], "required_entries": ["garden-speedway"],
                                  "oxide_challenge_track": "garden-speedway", "oxide_final_format": "two_races",
                                  "oxide_final_cup_tracks": ["Cortex Vortex", "garden-speedway"]}),
         ("final=first_only", {**FINAL, "oxide_goal": "any_percent", "oxide_challenge_track": "Hot Air Skyway"}),
         *((f"team={mode}.hit", {**OWN_ITEMS, **SANITY, "team_mode": mode, "racer_locked_pads": 9})
           for mode in ("random", "bandicoots", "cortex", "bosses", "misfits")),
         *((f"team={mode}.no_unlocks", {**DRAWN, "team_mode": mode, "character_unlocks": False}) for mode in ("bandicoots", "misfits")),
         ("team=private.locks.hit", {**OWN_ITEMS, "team_mode": "custom", "team_racers": list(PRIVATE)[:4], "custom_racers": ["velo", *PRIVATE],
                                     "custom_racer_overrides": PRIVATE, "hit_character": True, "racer_locked_pads": 18}),
         ("team=random.customs", {**OWN_ITEMS, "team_mode": "random", "custom_racers": ["velo", *PRIVATE],
                                  "custom_racer_overrides": PRIVATE, "hit_character": True}),
         ("team=cortex.chaos.surprises", {**FINAL, **DRAWN, "hit_character": True, "team_mode": "cortex", "oxide_final_rivals": "chaos",
                                          "oxide_final_guests": ["Polar", "Pura", "Coco Bandicoot", "Crash Bandicoot"]}),
         ("team=bosses.originals", {**FINAL, "hit_character": True, "team_mode": "bosses", "boss_opponent_shuffle": False}),
         *((f"progression={mode}.{start}", {**SANITY, "team_mode": mode, "progressive_stats": owner, "progressive_boost": owner,
                                            "team_starting_stats": start, "box_locations": True, "shortcut_knowledge": "hard"})
           for mode in ("random", "cortex") for start in ("one_below_class", "class", "very_low")
           for owner in ("shared_global" if mode == "cortex" else "per_character",)),
         ("progression=combined.locks", {**OWN_ITEMS, **SANITY, "progressive_characters": True, "progressive_boost_blue_fire": True,
                                         "progressive_stats": "shared_global",
                                         "custom_racers": ["velo", *PRIVATE], "custom_racer_overrides": PRIVATE, "racer_locked_pads": 18}),
         ("progression=combined.team", {**OWN_ITEMS, **DRAWN, "progressive_characters": True, "team_mode": "custom",
                                        "team_racers": ["velo", *list(PRIVATE)[:3]], "custom_racer_overrides": PRIVATE,
                                        "custom_racers": [*PRIVATE], "team_classes": {"velo": "turning"}, "hit_character": True,
                                        "racer_locked_pads": 9}),
         # Every way to hand out slide boosts beside every kind of Blue Fire.
         *((f"tree={slides}.{fire}.{own}", {**SANITY, "progressive_boost": boost, "progressive_powerslide": slides, "max_powerslide_boosts": most,
                                            "progressive_boost_blue_fire": fire, "blue_fire_tree": own, "box_locations": True,
                                            "logic_difficulty": "easy", "progressive_characters": combined, "character_unlocks": combined})
           for slides, most in (("off", 5), ("shared_global", 2), ("per_character", 4), ("with_boost", 5))
           for fire, own, boost, combined in (("usf_only", "with_boost", "per_character", True), ("progressive", "shared_global", "shared_global", False),
                                              ("progressive", "with_boost", "shared_global", False), ("all_pads", "per_character", "per_character", False))),
         *((f"tree=no_boost.{slides}.{most}", {**SANITY, "progressive_boost": "off", "progressive_powerslide": slides, "max_powerslide_boosts": most,
                                               "box_locations": True, "logic_difficulty": "medium"})
           for slides, most in (("off", 5), ("shared_global", 1), ("shared_global", 5), ("per_character", 1))),
         # Prices for gates and garages, beside each way to ask for pads and to hand out Keys.
         *((f"gates={level}.{pads}.{garages}.{'keys' if keys else 'fixed'}",
            {**SANITY, "hub_gate_requirements": "randomized", "hub_gate_requirement_level": level, "warppad_unlock_requirements": pads,
             "garage_requirements": garages, "shuffle_keys": keys, "wumpa_shop_slots": 3})
           for level in ("standard", "high", "very_high", "chaotic") for pads in ("vanilla", "randomized")
           for garages, keys in (("vanilla", True), ("randomized", False))),
         *((f"grid={karts}.{'hit' if hit else 'plain'}", {**SANITY, "max_race_karts": karts, "hit_character": hit, "custom_racers": ["velo"]})
           for karts in (9, 16) for hit in (False, True)),
         # Secret places under every way to move them, and each pair of reveal settings.
         *((f"hidden={name}", {**SANITY, "hidden_mode": True, "pad_approach_hints": True, **extra})
           for name, extra in (("pads", {}), ("kinds", {"pad_placement": "shuffle_within_kind"}),
                               ("still", {"pad_placement": "vanilla", "cup_tracks": "off"}), ("legs", {"pad_placement": "vanilla"}), ("bosses", {**DRAWN, "boss_cups": 2}),
                               ("gates", {**DRAWN, "hub_gate_requirements": "randomized"}))),
         *((f"reveal={pads}.{boxes}.{'boxes' if on else 'none'}", {**SANITY, "reveal_pad_rewards": pads, "reveal_box_colors": boxes, "box_locations": on})
           for pads in ("always", "after_unlock", "never") for boxes in ("always", "after_unlock", "never") for on in (True, False)),
         *((f"skins={name}", {"skin_unlocks": [{"id": f"author:s{n}", "name": f"S{n}"} for n in range(count)], **extra})
           for name, count, extra in (("one", 1, {}), ("many", 40, {}), ("racers", 3, {"custom_racers": ["velo"], "reveal_pickups": "after_unlock", "wumpasanity": "both"}))),
         # Item colours for each kind of pickup check.
         *((f"pickups={when}.{name}", {"reveal_pickups": when, "itemboxsanity": 0, "wumpasanity": "off", "lettersanity": "off", **extra})
           for when in ("always", "after_unlock") for name, extra in (("crates", {"itemboxsanity": 10}), ("fruit", {"wumpasanity": "both"}),
                                                                       ("letters", {"lettersanity": "locations_only"}), ("none", {}))),
         ("goal=wumpa_only", {"goal_wumpa": 500, "bosses_required_goal": 0})]
for name, cls in worlds.AutoWorldRegister.world_types[ctr_solo.GAME].options_dataclass.type_hints.items():
    if name in inherited or name in LEGACY:
        continue
    vals = values(name, cls)
    if not vals:
        cases.append((name + "=UNTESTED", None))
    for v in vals:
        text = re.sub(r"[^A-Za-z0-9_.-]+", "_", v if isinstance(v, str) else json.dumps(v))[:60]
        cases.append((f"{name}={text}", {**WITH.get(name, {}), name: v}))

seeds = {}
if os.environ.get("MATRIX") == "goals":
    # Every goal combination, and plain default rooms, on the default YAML.
    BASE = {}
    cases = [(f"default=seed_{n}", {}) for n in range(20)]
    seeds = {case: 40300 + n for n, (case, _) in enumerate(cases)}
    for goal, bosses, gems, wumpa, first, track in itertools.product(
            ("none", "any_percent", "101_percent", "disabled"), (0, 4), (0, 5), (0, 500), ("mandatory", "optional"),
            ("cortex_vortex", "oxide_station")):
        cases.append((f"goals={goal}.bosses{bosses}.gems{gems}.wumpa{wumpa}.{first}.{track}",
                      {"oxide_goal": goal, "bosses_required_goal": bosses, "gems_required_goal": gems, "goal_wumpa": wumpa,
                       "oxide_1_optional": first, "oxide_final_track": track}))
    for unlock in ("sapphire_relics", "gold_relics", "platinum_relics", "any_relic_type", "total_relics"):
        cases.append((f"unlock={unlock}", {"oxide_goal": "101_percent", "oxide_final_challenge_unlock": unlock}))

cases = [row for row in cases if re.search(os.environ.get("MATRIX_ONLY", ""), row[0])]
for number, (case, change) in enumerate(cases):
    if number % shards != shard:
        continue
    if change is None:
        (out / (case + ".error")).write_text("no value list")
        continue
    with tempfile.TemporaryDirectory() as work:
        player = Path(work) / "in.yaml"
        player.write_text(yaml.safe_dump({"name": "Matrix", "game": ctr_solo.GAME, ctr_solo.GAME: {**BASE, **change}}))
        room = Path(work) / "out"
        room.mkdir()
        try:
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                archive = ctr_solo._run_generation(str(player), str(room), seeds.get(case, 40300), False, 0)
            data = ctr_solo.read_multidata(archive)
            (out / (case + ".json")).write_text(json.dumps({"slot_data": data["slot_data"][1], "locations": sorted(data["locations"][1]),
                                                             "items": sorted({v[0] for v in data["locations"][1].values()})}))
        except Exception as error:
            (out / (case + ".error")).write_text(" ".join(str(error).split())[:600])
