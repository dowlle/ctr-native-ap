# CTR Archipelago 0.4.0 alpha on CTR Expanded

The game uses TheCodingBob's CTR Expanded engine. This directory contains the changes needed to host an Archipelago session. The AP transport and room parser still live in the parent repository's `ap/` directory.

## Build the Linux x86 client

Use a fresh checkout. Install Git, Bash, CMake, GCC and G++ with multilib, pkg-config, 32-bit OpenSSL and zlib development files, and the 32-bit SDL platform dependencies described in Expanded's build guide. On Debian or Ubuntu the AP libraries are `libssl-dev:i386` and `zlib1g-dev:i386`. CMake retrieves the checked xdelta tool if missing.

From the root of this repository, run the following commands. The first command prepares a new sibling directory. It refuses to modify an existing one.

```bash
bash expanded/prepare-engine.sh ../ctr-expanded-ap-engine
bash ap/vendor/fetch-deps.sh
cmake -S ../ctr-expanded-ap-engine -B ../ctr-expanded-ap-build \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCRASH_TEAM_RACING_EXPANDED_VERSION=0.4.0-alpha6 \
  -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 \
  -DCTR_EXPANDED_AP=ON -DCTR_AP_NATIVE_DIR="$PWD" \
  -DCTR_AP_TEST_DEFAULTS=OFF
cmake --build ../ctr-expanded-ap-build --parallel 3
ctest --test-dir ../ctr-expanded-ap-build --output-on-failure \
  -E '^crash_team_racing_expanded_version$'
```

The version probe runs the actual executable and is excluded from that headless test command. The output is `crash_team_racing_expanded`. Keep the generated `resources` directory with it. CMake combines the two credits lists and installs the AP startup cards there. Keep Anzu's Oxide victory model and matching texture together in `assets/podium` beside the executable. A local build needs your own NTSC-U retail BIN in `assets/ROMS/`. For a hosted room use the matching 0.4.0 alpha world. Play Solo also needs the packaged runtime. The `Build Expanded clients` workflow runs the same steps for Linux and Windows through `tools/ci/build-expanded.sh`. It then assembles the player packages with `tools/ci/package-expanded.py`, using a tested `ctr.apworld` from the apworld branch with the same name, or from `main`. It stops if the two versions differ, so update the texts in `expanded/package` together with `ap/ap_version.h`. The packages stay workflow artifacts and nothing is published. The root build and release workflows still target the previous executable.

## Review the engine changes

- The upstream revision is `9fa7a627ad018f7a49fec52efee4ce779bb329e6` in `thecodingbob/ctr-expanded`. The assembled alpha engine tree is `18b19b740d6f42c813fa45f79a01b0760072b4cb`. Compare it with the tree printed by the preparation script.
- `patches/` holds the changes to existing Expanded files. These cover the build, menus, platform integration, event callbacks and tests. Preparation uses Git's index and checks patch whitespace.
- `overlay/` holds new sources and tests at their paths relative to the engine root. Start in `game/adventure-rules/ArchipelagoSession.c` for the room lifecycle and `game/230/MM_Archipelago.c` for the menu.
- In the prepared engine directory, use `git diff --cached` to review all changes relative to the pinned revision. The script makes no commits. Keep contributions to upstream separate from AP integration work.

## First checks in game

Create a fresh room. Check the first race, the pause menu and the tracker, then save and reconnect. Verify that only outstanding checks remain and no reward is repeated. Try a second race after unlocking a kart upgrade. Report the game mode and the steps leading to any mismatch. Avoid sharing server addresses or passwords.
