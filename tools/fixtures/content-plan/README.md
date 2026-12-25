# Content-plan integration fixtures

`baseline.json` and `starts-extras.json` are actual emitted slot data from the
Generate.main to Main.main room probes on 2026-09-22. Paired apworld base:
`56ad9999b121eddf855377cb580e1e9ded833a28` plus the content-plan implementation.
Both use all 18 retail Trophy tracks and Baby T Park 1.0.2, with identical content
and physical placement. The second changes only exact item extras and starts.

The standalone C++ harness checks structural rejection, registry ownership,
item accounting, room membership and reconnect identity. The parity script
also generates fresh layouts through the paired apworld and compares decisions.
These fixtures do not claim Steam gameplay or live-server acceptance.

`manual-rules.json` (#463) is slot data the paired apworld emitted for five
`warp_pad_rules` entries on the same profile (a concrete Trophy rule, a Gold
Relic rule, an AnyGem and an AnyRelic sum rule, and one free pad), with a small
item pool of 5 Trophies, 2 Sapphire and 2 Gold Relics, the five Gems and 4
Keys. It carries the `manual_pad_requirements_v1` required feature. All content
plan fixtures are on the schema 18 envelope. `test-content-plan.cpp` checks the
resolved per-pad rules, the evaluator answers and the refusals; the parity
script compares the production parser with the paired generator's validator on
generated rule maps and on forged records.

Open package admission (#133 PR 2): package records now carry `laps` and
`capabilities` (and `relic_targets` when `relic` is true). The two fields were
added by hand to the package record of `baseline.json`, `starts-extras.json`,
`manual-rules.json` and the two `named-blocks/content-plan-*.json` fixtures,
with Baby T Park's measured values (laps 7; time_trial, arcade, ctr_tokens and
wumpa true; relic false). Nothing else in them changed.

`open-packages.json` is slot data the paired apworld emitted
(`worlds/ctr/test/test_custom_packages.py` helpers, seed 20261016) for two
packages outside any compiled registry: test data on the `tv-world` key (named
block 78, laps 5) and the made-up `fixture-loop` key (generic slot 1, path B+,
laps 3, relic targets). Its pins name no real files. `test-content-plan.cpp`
checks the resolved pads and refuses forged descriptors; the parity script
compares both sides on the same forgeries.

Track identity (#133 PR 2 review): native now holds the apworld's named-block
table (`named_blocks` in `ap/ap_content_registry.hpp`) and requires a custom
track to use exactly the block its track key owns. Baby T Park owns block 8,
so `baseline.json`, `starts-extras.json` and `manual-rules.json` were edited by
hand to put it there: the track record gained `named_block: 8` and
`room_title: "Baby T Park"`, and its Trophy check moved from the generic slot
code `35016300` to `35201600`. Nothing else in them changed. The paired
validator accepts all three again.

Track modes (#133 PR 3): `track-modes.json` is slot data the paired apworld
emitted (`worlds/ctr/test/test_track_modes.py` helpers, seed 20261016) with
`modes: [trophy, ctr, relic]`, two stages and a per-pad mode order. It holds
the 18 retail tracks (all three modes, frozen Trophy, CTR Token Challenge and
Time Trial codes) and three test packages whose pins name no real files:
`tv-world` on named block 78 with CTR and Relic claimed (block offsets 0, 9
and 6 to 8), the B+ `fixture-loop` with Trophy and Relic (generic slot 1), and
the Relic-only `relic-loop` (no arcade, generic slot 2). Every pad with two or
more modes has a `stage2:<physical>` record, and the plan declares
`track_modes_v1`. `test-content-plan.cpp` checks the resolved modes, stages,
codes and gate answers, refuses forged gates, records, modes and awards, and
admits the same plan rewritten to one stage. The earlier fixtures are Trophy
only and unchanged.

Per-track check families (#133 PR 3b): `track-checks.json` and
`track-checks-global.json` are slot data the paired apworld emitted
(`worlds/ctr/test/test_track_checks.py` helpers, seeds 20261017 and 20261018,
script `emit-track-checks-fixtures.py` in the PR 3b artifacts) with all three
modes, two stages and a per-pad order, on three retail tracks (Crash Cove,
Roo's Tubes, Slide Coliseum, small enough for the field mutations), Baby T Park
1.0.2 on named block 8 (generic slot 1) and the B+ `fixture-loop` test package
with letters and Wumpa claimed (generic slot 2, pins name no real files). The
first has four podium rungs, per-track Reach 10 Wumpa and Lettersanity mode 2
with two letters per CTR Challenge; the second has all five rungs, global
Wumpa and Lettersanity mode 3. Both carry a `track_checks` record and the
matching `podium_rungs_v1`, `wumpa_checks_v1` and `lettersanity_v1` features.
`test-content-plan.cpp` checks the resolved rung, Wumpa and letter codes and
the pooled letter items per pad, runs the field mutations on the first, and
refuses forged settings, routes, letter draws and letter item rows. The
earlier fixtures have no `track_checks` record and are unchanged.

Cortex Vortex as a track and Relic Race Perfect checks (#133 PR 3c):
`cortex-perfect.json` is slot data the paired apworld emitted
(`worlds/ctr/test/test_cortex_relic_perfect.py` helpers, seed 20261017,
script `emit-cortex-perfect-fixture.py` in the PR 3c artifacts) with all three
modes, two stages and a per-pad order on Crash Cove, Oxide Station (Cortex
Vortex's engine host) and Slide Coliseum, Cortex Vortex (origin
`cortex_vortex`, no package row, no custom slot), Baby T Park 1.0.2 on named
block 8 (no Relic Race), North Pole test data on named block 53 and the B+
`fixture-loop` (both with a Relic Race; pins name no real files). It has
`relic_perfect: true`, four rungs, per-track Wumpa and Lettersanity mode 3, so
Cortex Vortex pools its own letter items 35010200 to 35010202.
`test-content-plan.cpp` checks every pad's perfect code (retail frozen,
35026005, block offset 10, generic slot), Cortex Vortex's frozen codes and
host, runs the field mutations and refuses forged perfects, settings and
Cortex Vortex records. The earlier fixtures have no perfect and are unchanged.

Pool-only packs and the content-plan envelope (#133 PR 4a):
`item-packs.json` is slot data the paired apworld emitted
(`worlds/ctr/test/test_item_packs.py` helpers, seed 20261017, script
`emit-item-packs-fixture.py` in the PR 4a artifacts) on Crash Cove, Papu's
Pyramid and Slide Coliseum plus Baby T Park 1.0.2 and the B+ `fixture-loop`,
with all three modes, four rungs and per-track Wumpa. Its plan carries
`item_packs` (Progressive Starting Wumpa 3, Turbo Grant, Tizi Helper) with one
ledger row each, and its envelope an explicit `death_link_send` 6,
`warp_pad_item_display` 1, `ap_item_type_colors` false, `death_link` 3
(race_loss) and the `trap_identities` block. `test-content-plan.cpp` checks
the applied settings, the trap block (read like a normal room's, a malformed
block silences traps without refusing the room), the absent-key defaults, runs
the field mutations outside the trap block and refuses forged envelope values
and pack records and rows. The earlier fixtures have none of these and are
unchanged.

Character packs (#133 PR 4b): `racers.json` is slot data the paired apworld
emitted (`worlds/ctr/test/test_character_packs.py` helpers, seed 20261018,
script `emit-racers-fixture.py` in the PR 4b artifacts) on Crash Cove, Papu's
Pyramid, Slide Coliseum and N. Gin Labs plus Baby T Park 1.0.2 and the B+
`fixture-loop`, with all three modes, four rungs and per-track Wumpa. Its plan
carries `racers` (starting racer N. Gin, engine id 4, Remove Playable Oxide on,
27 locks requested) with 14 racer rows, and four racer locks: Baby T Park on
pad 19, `fixture-loop` on pad 15, Papu's Pyramid on pad 7 and N. Gin Labs on the Gem Cup seat
104. Its envelope has `character_unlocks` true, `starting_stat_class` 3,
`penta_stats` 1 and the editable-stats trio (2, 2, true).
`test-content-plan.cpp` checks the applied settings, the lock mirror into
`ctr_cfg.racer_lock` and `gem_cup_racer_lock`, runs the field mutations and
refuses forged locks, records and envelope values. The earlier fixtures have
none of these and are unchanged.

Capability packs (#133 PR 4c): `capability.json` is slot data the paired
apworld emitted (`worlds/ctr/test/test_capability_packs.py` helpers, seed
20261018, script `emit-capability-fixture.py` in the PR 4c artifacts) on Crash
Cove, Hot Air Skyway, Oxide Station and Slide Coliseum plus Baby T Park 1.0.2
(`super_turbo_pads: true`, ruled generic terms only on 2026-10-18) and the
B+ `fixture-loop` (`super_turbo_pads: true`, no ruling, so USF), with all three modes, rungs, per-track Wumpa, Lettersanity mode 2 and
Relic Race Perfect checks. Its plan carries `capability` (shared Progressive
Boost and Progressive Stats, medium, Shortcut Knowledge easy), the boost and
stat chain rows, and a `boost` rank on every check whose race needs one. Its
envelope has `progressive_boost` 1, `progressive_stats` 1 and the Progressive
Stats trio (1, 1, false). `test-content-plan.cpp` checks the applied modes,
the Trophy Race and CTR Token Challenge ranks per pad, the per-check ranks and
the stated super turbo pads, runs the field mutations and refuses forged
records, ranks outside the chain, rows and envelope values. A rank inside the
chain is the apworld's logic and is read as given. The earlier fixtures have
none of these and are unchanged; their package records state no
`super_turbo_pads`.

Global checks (#133 PR 4d): `global-checks.json` is slot data the paired
apworld emitted (`worlds/ctr/test/test_global_checks.py` and
`test_track_checks.py` helpers, seed 20261018, script
`emit-global-checks-fixture.py` in the PR 4d artifacts; re-emitted for #133
PR 5b by `emit-fixtures.py` in the PR 5b artifacts) on Crash Cove, Slide
Coliseum, Tiger Temple and Cortex Vortex plus Baby T Park 1.0.2 and the B+
`fixture-loop`, with all three modes, two stages, rungs and `wumpa: global`.
Its plan carries `global_checks` (Itemsanity and Hit Character), the 22 use
checks and 16 Hit checks with owner `global` and a route per Trophy Race and
CTR Challenge (since #133 PR 5b a Hit guest too routes from the custom tracks
and Cortex Vortex), and the 11 weapon rows. The
room carries `hit_character_encounters` (block schema 3) with the content-plan
Key fallback: the four boss guests, Penta Penguin (his wins are not in the
plan) and Oxide. Its envelope has `hit_character` true.
`test-content-plan.cpp` checks the itemsanity flag, the admitted Hit block and
its fallback, runs the field mutations and refuses forged records, routes,
rows, envelopes and fallbacks. The earlier fixtures have none of these and are
unchanged.

Cup hits (#133 PR 5b): `cup-hits.json` is slot data the paired apworld
emitted (script `emit-fixtures.py` in the PR 5b artifacts, seed 20261021):
Hit Character on, three cups over retail, custom (Baby T Park on its named
block, the B+ `fixture-loop` on a generic slot) and Cortex Vortex legs,
`one_lap_cups` and `cup_sweep_checks` on. Every Hit check, guests included,
routes from every Trophy Race and CTR Challenge and from every cup leg (mode
`cup`, the leg's `leg_id`), and `hit_character_encounters` carries
`content_cups`: one draw order per cup name index. `test-content-plan.cpp`
checks the parsed orders and the routes, refuses forged orders and routes,
and refuses `content_cups` on a normal room. `cups.json` (Hit Character off)
is unchanged.

Trial tracks in cups (A3-9, ruled 2026-11-05): `cups-trial-legs.json` is slot
data the paired apworld emitted (`Generate.py`, seed 5) from a YAML with
`cup_count: 9`, `cup_tracks: random_no_repeats`, `cup_sweep_checks: true` and
Turbo Track narrowed to `[relic]` in `track_modes`, cut to the four keys the
other fixtures carry. Slide Coliseum (16) has its own Trophy pad and races four
cup legs; Turbo Track (17) has no pad and races one leg, with its frozen
`Turbo Track: Cup Leg Victory` (35016817). `test-content-plan.cpp` checks the
legs' hosts, laps, identities and Cup Leg Victory codes.

Boss garages (#133 PR 6): `bosses.json` and `bosses-final.json` are slot data
the paired apworld emitted (script `emit-fixtures.py` in the PR 6 artifacts,
seeds 20261022 and 20261023). `bosses.json`: bosses on with Boss Track
Shuffle (four distinct certified venues), `oxide_goal` any_percent with
Bosses Required Goal 2 and Gems Required Goal 2 (N. Oxide's Challenge carries
the companion terms), the Final Challenge on Cortex Vortex with Sapphire
relics, Progressive Boost and Hit Character on (each boss race is a Hit route
for its boss). `bosses-final.json`: retail pairs, `oxide_goal` 101_percent
with Oxide 1 optional, the Final Challenge on Oxide Station with
total_relics, no Gem arm, two cups. `test-content-plan.cpp` checks the
configuration the parser fills (Trophy doors, the Oxide garage's Keys, goal
arms, Final Challenge venue, the drawn venues), refuses forged boss records
and walks the boss records of `bosses-final.json`.

J11 (ctr_first, the Wumpa Shop and goal, boss opponent and kit shuffle):
`ctr-first.json`, `wumpa-shop.json`, `wumpa-goal-only.json`,
`boss-shuffle.json` and `all-030.json` are slot data the paired apworld
emitted (script `emit-fixtures.py` in the J11 artifacts
`030-content-plan-features-2026-10-29`, seeds 20261029 to 20261033), copied
unchanged; that directory's README lists what each carries. `ctr-first.json`
has ctr_first entries (`[ctr, relic]` and Baby T Park `[ctr]`) and two
decision 4 fallbacks (Roo's Tubes overridden to `[trophy, relic]`, the B+
`fixture-loop`); `wumpa-shop.json` a three-slot `excluded` shop with a Gem and
Wumpa goal; `wumpa-goal-only.json` a Wumpa-only goal; `boss-shuffle.json`
opponent and kit shuffle with N. Oxide in the pool and `all_compatible`, kits
on Cortex Vortex (255) and Baby T Park (35) and the Hit block following the
draw; `all-030.json` all four after a real fill. `test-content-features.cpp`
admits and sweeps them, checks the filled configuration, walks their J11
records and refuses forgeries; it also derives J11 plans from the earlier
fixtures by the wire spec. `test-content-verify.cpp` sweeps them, and
`test-content-plan-parity.py` compares the production parser with the paired
validator on them and their mutations.

Decision 7 (2026-10-28, J11): boss encounters never repeat and `bosses.repeats`
is always false on both sides. `bosses-custom.json`, emitted before that
ruling with `repeats: true` (its four garage venues were already distinct),
was edited by hand to `repeats: false`. Nothing else in it changed.

Row 10i parity fixes: a Gem Cup leg is now a route of its track's podium rungs
(apworld `content_race_routes`). `boss-cups-gauntlet.json` and
`spoiler-items.json`, the two fixtures with both rungs and cups, gained those
routes by script (`content_race_routes.extend` from the paired apworld, appended
after each rung's own route, in the route's key order). Nothing else in them
changed. No fixture has per-track Wumpa with cups or bosses, or vanilla pad
requirements, so the other fixtures are unchanged.

132 custom tracks: `custom-132.json` is slot data the paired
apworld emitted (`worlds/ctr/test/test_custom_tracks_132.py`, `many_cups`) from
132 made-up packages and 27 cups, at the seed of the first 40 with the most
tracks that races slot 132. It is past both old limits, 32 packages and 64
tracks, and its pins name no real files.

Wumpa Income from custom tracks (row 10f): `wumpa-custom-income.json` is slot
data the paired apworld emitted (`worlds/ctr/test/test_custom_tracks_132.py`
helpers, seed 1) from three made-up packages with measured Wumpa, the two
retail tracks that bank no fruit (16 and 17), five shop slots per hub with
`allowed` and `goal_wumpa: 300`. Its only Wumpa Income routes are the custom
tracks. `test-content-verify.cpp` sweeps it and
`test-content-plan-parity.py` compares both validators on it and on forgeries
that take the income away.

27 cups (0.3.0-alpha3 job A3-7): `twenty-seven-cups.json` is slot data the
paired apworld emitted (`worlds/ctr/test/test_content_plan.py` `make_world`,
seed 20261106) with `cup_count: 27`, `crystal_challenge_count: 0`, Itemsanity
and Hit Character on, the default shop, `goal_wumpa: 300`, shared Progressive
Boost at hard difficulty, three racer-locked pads and character unlocks. Every
normal pad is a cup, so the plan has no Trophy Race or CTR Challenge: its 22
Itemsanity checks route from every cup leg, and its Wumpa Income comes from
the cup legs. `test-content-plan.cpp` checks the routes and refuses forged
ones, `test-content-verify.cpp` sweeps it and `test-content-plan-parity.py`
compares both validators on generated 27-cup rooms and on a cup leg route
forged beside a race.

`one-race-pad.json` (A3-7) is slot data the same paired apworld emitted (seed
20261106) with `cup_count: 26`, no Crystal Challenges, Itemsanity and Hit
Character on: one Trophy pad among 26 cups, so every Itemsanity route is on
that one pad. `test-content-verify.cpp` checks that the Beaker use check still
needs Beaker there.

`box-spots-community.json` (A3-45) is slot data the paired apworld emitted
(seed 3, Shortcut Knowledge hard, progressive boost and stats on) with its
first two shipped community spot files, using the DK Pass 1.0.0 and Ancient
Lake 1.1.0 package records of a shared player YAML. Each file has 15 spots,
so both tracks stand all 15 at their spots, hide no crate and carry no crate
exclusion. `test-content-plan.cpp` checks codes, numbers and positions, two
refusals, and that the same room without the DK Pass set (a room from before
the file shipped) keeps crate seating there.

`box-spots-community-b.json` (A4-62b) is slot data the paired apworld emitted
the same way (seed 3, Shortcut Knowledge hard, progressive boost and stats on)
with the Country Speedway 1.3.1 and Gossamer's Castle 1.0.0 package records of
a shared player YAML. Gossamer's Castle is named block 89 (minted in the same
apworld PR). Country Speedway has 14 spots, numbers 1 to 15 without 6, and its
package has no weapon crates, so every box it has comes from the spot file.
`test-content-plan.cpp` checks codes, numbers (with the gap), positions and the
boost spots, and three refusals.

`final-two-races.json` is slot data the paired apworld emitted (0.4.0 options
`oxide_final_rivals: duel`, `oxide_final_format: two_races`, no Relics asked):
the Final Challenge against N. Oxide on Cortex Vortex, then Oxide Station.
`test-content-features.cpp` checks the record and its refusals, and
`test-expanded-boss.cpp` races it, with a retry from the first race.

`racer-team.json` is slot data the paired apworld emitted (0.4.0 options
`team_mode: custom` with Velo, Crash, Ripper Roo and Polar, one more custom
racer as a rival, Character Unlocks, Hit Character and per-racer Boost and
stats). `test-content-features.cpp` checks the record and its refusals.

`team-classes.json` (`team_mode: bandicoots`, `team_classes` for Coco and Polar,
`starting_stat_class: turning` for Crash) and `combined-racers.json`
(`team_mode: misfits`, `progressive_characters`, stats per racer) come from the
same generator and are checked by the same test.

`tree-bundle.json` (five slide boosts and both Blue Fire stages in one item line
per racer), `tree-shared.json` (two slide boosts, Blue Fire from super pads only,
each with a shared line) and `tree-slides.json` (Progressive Boost off, slide
boosts per racer) come from the same generator and are checked by the same test.
