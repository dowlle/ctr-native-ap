#!/usr/bin/env python3
"""Generate the North Pole Wumpa Crate 2 admission fixtures from the paired apworld.

Project ruling 2026-12-06: North Pole 1.1.0 Wumpa Crate 2 needs Boost 2 on hard;
easy/medium need Blue Fire Boost 3 or lose the check. The row is scoped to catalog
version 8, so the fixture also carries rooms generated at version 7 before it.
"""
import argparse
import json
import os
from pathlib import Path
import sys
from unittest import mock

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--apworld", type=Path, required=True)
args = parser.parse_args()
os.environ["SKIP_REQUIREMENTS_UPDATE"] = "1"
sys.path.insert(0, str(args.apworld.resolve()))
from worlds.ctr import object_rulings, track_rulings
from worlds.ctr.test.test_object_rulings import NP_KEY, north_pole_options
from worlds.ctr.test.test_content_plan import make_world

rows = []
for difficulty in ("easy", "medium", "hard"):
    for blue in (False, True):
        for boost in ("off", "shared_global", "per_character"):
            world = make_world(north_pole_options(difficulty, blue, boost), seed=52, stop_before="pre_fill")
            rows.append(dict(difficulty=difficulty, blue=blue, boost=boost, version=8, slot_data=world.fill_slot_data()))
for difficulty, boost in (("easy", "shared_global"), ("hard", "shared_global"), ("easy", "off")):
    with (mock.patch.dict(object_rulings.RULINGS),
          mock.patch.object(track_rulings, "RULING_VERSION", track_rulings.YOSHI_FINISH_VERSION)):
        del object_rulings.RULINGS[NP_KEY]
        world = make_world(north_pole_options(difficulty, False, boost), seed=52, stop_before="pre_fill")
        rows.append(dict(difficulty=difficulty, blue=False, boost=boost, version=7, slot_data=world.fill_slot_data()))
target = Path(__file__).resolve().parent / "fixtures/content-plan/north-pole-crate.jsonl"
target.write_text("".join(json.dumps(row, separators=(",", ":")) + "\n" for row in rows))
print("Wrote", len(rows), "North Pole crate rooms")
