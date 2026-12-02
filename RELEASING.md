# Releasing CTR-AP

The repeatable checklist for shipping a release, written down from the v0.1.0
release (2026-07-15). CTR-AP ships as a versioned PAIR: this client and the
companion `ctr.apworld` carry the same version and are tested together.

## Versioning policy (ruled 2026-07-26, extended 2026-07-28)

- **Every release is a three-part semver bump: `vX.Y.Z`, no fourth segment,
  ever.** Regular releases bump the patch (0.1.4 -> 0.1.5); bigger updates
  bump the minor (0.1.x -> 0.2.x). v0.1.4.1 is the one-off historical
  exception and must not be repeated.
- **The pair always bumps, even for client-only fixes.** A client fix ships
  as a full release: the apworld's `world_version` bumps to match even when
  its content did not change, the apworld is rebuilt, the full asset set
  ships (see the completeness gate in section 7), and the indexes get their
  version PR. Rationale: both live indexes resolve the apworld by a
  `releases/download/v{{version}}/ctr.apworld` URL template, so a four-part
  or client-only tag is either invisible to the apworld manager or breaks
  the template.
- **Every non-pre-release must be a complete, installable pair.** A release
  missing any standard asset ships as a pre-release or not at all. What made
  v0.1.4.1 unpromotable was not its version number; it was the missing
  Linux build, apworld, template, and debug sidecar.

## 0. Cycle sequence (merge first, then test the merged result)

The release cycle's development order, settled during the 0.1.4 cycle:

- Every milestone item gets its own branch and its own PR (no stacking), with
  a review before merge.
- **Merge ALL of the cycle's PRs BEFORE hardware playtesting.** What ships is
  the merged combination, never an individual branch build, and the items
  interact in the same play session (pool sizes, boss-win handling and trap
  behavior all run in one adventure). Playtesting branch builds tests
  artifacts that will never ship and doubles the hardware time.
- Bugs found in the merged playtest are fixed FORWARD: fresh branch, fresh PR,
  merged like any other. `main` is not a release until it is tagged, so
  merged-but-untagged `main` carrying fix iterations is normal, not a problem.
- Every gate in section 1 runs against merged `main` and the final apworld
  build: fresh-dir release builds from the merged result, the in-game matrix
  on those builds, and the full fuzz on the exact apworld content that will
  ship.
- All work branches from `main` and merges into `main`, in both repos. A
  `release/<version>` branch is only a record of one published tag: nothing
  is committed to it, branched from it or merged into it. If a candidate is
  frozen and tagged on a release branch, open a PR merging it into `main` in
  both repos right after tagging, so the next fix starts from what players
  have. The 0.2.1-alpha1 tags were cut this way without that PR, which
  left the first alpha1 bug fix with no correct base (#346 catches up).
- The `authoring-client` branch is generated, like a release branch is a
  record: `tools/authoring-branch/make-branch.py vX.Y.Z --replace` makes it
  the tag plus one commit that removes the Archipelago-only sources (see
  `docs/CUSTOM_TRACKS.md`). Nothing is committed to it by hand, nothing is
  branched from it, and it is never a pull request base.

## 1. Gates (nothing ships red)

For 0.2.0, the maintainer has approved a community-tested baseline. The in-game playtest and verifier sweep below are documented testing debt, not prerequisites for this release. Automated checks, complete matching packages and honest known limitations still apply. Follow-up reports go through GitHub Issues, reproduction and verified fixes before a paired 0.2.x release. Recorded-AI corrections are planned for 0.2.1; generalized custom-track work remains separate for 0.3.0.

- [ ] Full fuzz clean on the apworld release commit: ~14,000 generations, zero
      failures (the fuzzer randomizes all options, so option-combo corners are
      covered). Smaller smoke runs are for iteration only.
- [ ] In-game playtest of a real generated seed on the exact release
      executable. Every surface changed since the last playtest gets looked at
      in-game, not just compiled.
- [ ] Verifier sweep: for every YAML in `tools/verify-profiles/`, generate a
      solo seed with the release apworld, connect the release client, and
      record the verifier verdict. Any wrong verdict (a warning on a beatable
      seed, or silence on an unbeatable one) blocks the tag. This sweep is
      separate from the fuzz gate: the fuzzer proves generation succeeds, the
      sweep proves the client's connect-time verifier judges the seed
      correctly. See `tools/verify-profiles/README.md`.
- [ ] Known issues written down honestly for the release notes, each with
      impact and workaround.

## 2. Version bump (TWO places, same number)

- [ ] `ap/ap_version.h` -> `CTR_AP_VERSION` (surfaces in the window title and
      the `[CTR-AP] Release:` startup log line).
- [ ] apworld `worlds/ctr/archipelago.json` -> `world_version`.
- WARNING: never LOWER `world_version`. Archipelago's requires-check hard-fails
  any YAML generated from a template with a higher version, which strands every
  existing player YAML.

## 3. Build

- [ ] Before cutting the candidate, review any Saphi source updates in
      `dowlle/ctr-track-registry`. To take them, set `REGISTRY_COMMIT` in
      `tools/generate-saphi-table.py` to the reviewed full commit SHA from
      registry main, run `python3 tools/generate-saphi-table.py`, and review
      the pin and generated C table together in a native PR. Check coverage
      of both file pairs for split tracks. The runtime registry and download
      permission list continue to refresh from registry main.
- [ ] Build the AP executable from the tagged commit (MinGW32, `-DCTR_AP=ON`);
      the version string is compiled in, so the commit must be final first.
- [ ] Verify the version string is embedded in the binary and both build
      targets (vanilla + AP) compile.
- [ ] The CI release build (`tools/ci/build-clients.sh`, `-DCTR_RELEASE_BUILD=ON`)
      shows the plain version in the window title (`Crash Team Racing - CTR-AP
      vX.Y.Z`). `package-client.py` fails the build if the binary still contains
      the ` | Internal` dev marker. Local builds keep the marker.
- [ ] Configure the AP build from a FRESH build dir (a stale CMake cache can
      skip the vendor gate). Configure must pass `APVendorCheck` with tree
      hashing ON (the default; never pass `-DCTR_AP_VERIFY_VENDOR=OFF` for a
      release) and print the resolved vendor set. A dep that does not match
      `ap/vendor/versions.lock` fails configure here, before any compilation.
- [ ] Windows binary: strip the shipped `ctr_native_ap.exe` and keep a
      `ctr_native_ap.exe.debug` sidecar (ruled 2026-08-06, after v0.1.4 shipped
      a 33 MB unstripped exe carrying full DWARF and local build paths). NOTE:
      the CMake split-debug block is `if(UNIX)`-gated (`CMakeLists.txt:187`), so
      on MinGW32 this is a manual post-build step until that block covers
      Windows: `objcopy --only-keep-debug ctr_native_ap.exe
      ctr_native_ap.exe.debug`, then `objcopy --strip-all ctr_native_ap.exe`,
      then `objcopy --add-gnu-debuglink=ctr_native_ap.exe.debug
      ctr_native_ap.exe`. Do it BEFORE the smoke run so the bytes that are
      looked at are the bytes that ship. Confirm with `objdump -h` that no
      `.debug_*` sections remain in the exe and that `.gnu_debuglink` is
      present.
- [ ] Generate `versions.txt` for the bundle from the pinned set:
      `tools/release-versions.sh > <bundle>/versions.txt`. Its dep lines must
      match the resolved set the AP configure just printed.
- [ ] Build `ctr.apworld` from the apworld release commit and verify it is
      content-identical to the build the fuzz gate ran on.
- [ ] Linux/Steam Deck binary: build on the multiarch rig at the glibc-2.38
      floor (`-DCTR_AP=ON`; see BUILDING.md). The build strips the binary and
      writes a `ctr_native_ap.debug` sidecar next to it (CTR_SPLIT_DEBUG,
      default ON). Confirm the debuglink is present with
      `readelf --string-dump=.gnu_debuglink ctr_native_ap` and confirm the
      binary reports "stripped" with `file ctr_native_ap`.
- [ ] Crash symbolization facts (measured on the rig, 2026-07-21, so no
      re-checking needed): the `.debug` sidecar carries FULL DWARF plus the
      symtab, so `addr2line -e ctr_native_ap.debug <offset>` resolves any
      `+0xoffset` frame from a player's `ctr-ap-crash.txt`. The live crash
      text itself never carries game-function names (the reporter resolves
      via `.dynsym` only, ~2 dynamic text symbols, identical stripped or
      not), which is why the sidecar from the EXACT release build must be
      kept: it is the only path from a crash report to a function name.

## 4. Package

- [ ] Bundle folder named `ctr-archipelago-vX.Y.Z/` containing:
      `ctr_native_ap.exe`, `ctr.apworld`, `versions.txt`, `extract_assets.py`,
      `SETUP.md`, `ap-config.example.txt`, `LICENSE`, `THIRD_PARTY_NOTICES.md`,
      `default_controls.ini`, `support-bundle.bat`, `support-bundle.ps1`
      (Linux tarball instead ships
      `support-bundle.sh`).
- [ ] Zip it as `ctr-archipelago-vX.Y.Z-windows-x86.zip`. The folder INSIDE
      the zip must carry the release name too (players see it when unzipping).
- [ ] Write the `.sha256` file for the zip; quote the hash in the release
      notes.
- [ ] Linux tarball: assemble `ctr-archipelago-vX.Y.Z-linux-x86.tar.gz`
      containing the STRIPPED `ctr_native_ap` plus the same companion files as
      the Windows bundle (`ctr.apworld`, `extract_assets.py`, `SETUP.md`,
      `ap-config.example.txt`, `LICENSE`, `THIRD_PARTY_NOTICES.md`,
      `default_controls.ini`, `support-bundle.sh`). The tarball NEVER contains the `.debug` sidecar. As
      with the zip, the folder inside the tarball carries the release name. Write
      the tarball's `.sha256` sidecar.
- [ ] BOTH `.debug` sidecars ship as their OWN public release assets: the Linux
      `ctr_native_ap.debug` and the Windows `ctr_native_ap.exe.debug`, each with
      a `.sha256` sidecar alongside it in the GitHub release (this lets
      community members symbolize their own crash reports). Neither tarball nor
      zip contains a sidecar. Each must be the `.debug` from the EXACT release
      build; a rebuilt one fails the debuglink CRC32 check and is useless.
- [ ] Regenerate the player template YAML from the RELEASE apworld using AP's
      template creator, and ship it as `Crash.Team.Racing.yaml` (a public release
      asset). Install the shipped `ctr.apworld` into an AP source checkout's
      `custom_worlds/`, then run the "Generate Template Options" creator against
      it: from the AP source root, `SKIP_REQUIREMENTS_UPDATE=1 py -3.12 -c "from
      Options import generate_yaml_templates; generate_yaml_templates('<out>', False)"`
      (Python 3.11+; unrelated-world import errors such as zillion are harmless
      noise). Do NOT hand-edit or reuse a stale template. Confirm the option
      defaults match this cycle's rulings before shipping (0.1.4:
      `two_stage_density: full`, `one_lap_cups: on`) and that the docstring-diet
      text is present. The `warp_pad_shuffle_categories` set order varies per run,
      so the template is not byte-reproducible and is not sha-pinned.
- [ ] Record in the release evidence the sha256 of BOTH the stripped
      `ctr_native_ap` and the `ctr_native_ap.debug`: add them to the devlog
      artifact table, and archive a copy of the `.debug` and its checksums under
      `ctr-artifacts/<version>/` (the existing evidence home). Because the
      debuglink CRC rejects any rebuild, the `.debug` archived here must be the
      one from the exact published release, not a later rebuild.

### Box authoring download (separate, optional)

The box authoring client is a separate download for players who help place item
boxes (`docs/HELP_PLACE_BOXES.md`). It is never part of the player client
archive, and its contents never change the player client.

- [ ] The `Build clients` workflow builds it next to the player client on both
      platforms (`-DCTR_AP=ON -DCTR_CUSTOM_TRACKS=ON -DCTR_AP_AUTHORING=ON`) as
      its own artifact archive, `ctr-ap-authoring-<platform>-x86-<commit>`,
      with its own `ctr_native_ap_authoring(.exe).debug` sidecar.
- [ ] `tools/release/assemble-release.py --authoring` (the `Prepare release
      assets` workflow passes it) repackages it under the release name:
      `ctr-archipelago-vX.Y.Z-box-authoring-windows-x86.zip` and
      `ctr-archipelago-vX.Y.Z-box-authoring-linux-x86.tar.gz`, each with a
      `.sha256`. The folder inside is `ctr-archipelago-vX.Y.Z-box-authoring/`.
      It holds `ctr_native_ap_authoring(.exe)`, `HELP-PLACE-BOXES.md`,
      `AUTHORING-BUILD.txt`, `SETUP.md`, `extract_assets.py`, `versions.txt`,
      `LICENSE`, `THIRD_PARTY_NOTICES.md`, `default_controls.ini`, the support
      helpers and the same `assets/` tree as the client. It has no `ctr.apworld` and no
      `ap-config.example.txt`, because it never connects to a room.
- [ ] Archive its `.debug` sidecar with the release evidence under
      `ctr-artifacts/<version>/`. It is not a public release asset.
- [ ] Before attaching it, confirm the window title of the built exe says
      `BOX AUTHORING BUILD` and that it refuses to connect.

### Signed client manifest

The `Prepare release assets` workflow assembles the eleven standard assets and
then writes `manifest.json` from the final archive bytes. The manifest has this
exact shape, with sorted keys and a single trailing newline:

```json
{
  "artifacts": {
    "ctr-archipelago-vX.Y.Z-linux-x86.tar.gz": "<sha256 hex>",
    "ctr-archipelago-vX.Y.Z-windows-x86.zip": "<sha256 hex>"
  },
  "version": "vX.Y.Z"
}
```

The in-game updater (#301, `ap/ap_update_core.cpp`) reads this contract in
released clients: it offers only a stable `vX.Y.Z` release whose assets include
`manifest.json`, `manifest.json.minisig` and both client archives, verifies the
signature with the public key compiled into the client, and installs from the
platform archive's `ctr-archipelago-vX.Y.Z/` folder only `ctr_native_ap(.exe)`,
`ctr.apworld`, the files directly in `assets/tracks/cortex-vortex/` and the whole
`solo-runtime/` folder (#89), which replaces the installed runtime folder as one
unit and must carry `solo-runtime/RUNTIME.txt`. The player's `solo/` folder is
never written. The archive may be at most 64 MB. Changing the archive names,
the folder inside them, those paths or the signing key changes what older
clients install or stops them offering updates; treat any of those as a
reviewed change. A file placed in that Cortex Vortex folder or in the runtime
reaches every updated install, so it needs the same redistribution permission
as the archive itself.

It covers **only the two client archives**. `ctr.apworld`, the player YAML,
debug files and checksum sidecars stay outside it: the manifest is the client
download contract, while the standard asset gate below still requires them. A
Windows-only prerelease ships the seven-asset set with no manifest; the signing
and upload steps are scoped to a complete two-platform release in section 7.

- [ ] Confirm the assembly output contains `manifest.json` with a trailing
      newline and exactly the two client archive names above.
- [ ] The preparation workflow already ran
      `python3 tools/verify-release.py release --version vX.Y.Z --pre-sign --require-solo-runtime --apworld-source <checkout> --apworld-commit <ref>` on
      the twelve-file unsigned assembly. Run it again yourself if you assembled
      by hand. `--pre-sign` verifies the archive hashes and the standard
      sidecars without a signature and prints that it is not a signed release.
      `--require-solo-runtime` checks that both client archives carry
      `solo-runtime/RUNTIME.txt`, the interpreter, and a `ctr.apworld` equal to
      the standalone asset.
- [ ] Solo runtime (#89): the preparation workflow builds `solo-runtime/` for
      each platform with `tools/solo/build-runtime.py`. For local assembly,
      pass `--apworld ctr.apworld --apworld-source <checkout> --apworld-commit <ref>`.
      Use the exact apworld commit or paired tag used to pack that archive.
      The builder compares the archive members against a repack of that Git tree.
      The builder reads the wrapper, core trimmer and overlay from
      `worlds/ctr/tools/solo/`, and the shared YAML presets from
      `worlds/ctr/solo/presets/` in that checkout. It uses the pins in
      `tools/solo/runtime-lock.json`. The
      assembler puts it inside both client archives, so the signed manifest
      covers it. Before the tag, add both new archives to the VirusTotal and
      Microsoft false-positive routine. Change the Archipelago core or the
      interpreter pin only in its own PR, with a full fuzz run on that core.

## 5. Tag

- A native pull request rehearsal can use a successful `ctr-world` pull
  request run with an unexpired `ctr.apworld` artifact from the current head
  of the matching apworld branch. It tries PR runs first and uses the first
  artifact that matches the source. The PR fuzz tier or a pack-only run is
  sufficient for this rehearsal.
- [ ] Before tagging, verify the exact native and apworld commits together.
      Use the hosted release rehearsal and full-tier world run, or record
      equivalent local evidence for the same pair. Local verification runs
      apworld pytest and every full-tier arm with the candidate workflow's
      pinned inputs, including Linux determinism and Universal Tracker.
      Record both commit and tree IDs, the packed apworld SHA-256, and the
      pass or fail verdict and elapsed time for every arm.
- [ ] For local packaging, build both platforms with
      `tools/ci/build-clients.sh` from the exact native commit. Generate the
      template from the fuzzed archive, build both pinned Solo runtimes
      against that archive, and assemble with
      `tools/release/assemble-release.py`. Run the section 4 pre-sign verifier
      on the assembly and use its packaged client for the section 1 profile
      sweep. Keep unsigned asset hashes with the pair's test receipt.
      The hosted preparation workflow continues to accept the full-tier
      run ID when using that path. Sign and verify as described in section 7.
- [ ] Same tag `vX.Y.Z` on BOTH repos at the exact release commits, pushed.
      The player-facing GitHub release lives on this repo only; the apworld
      tag exists for traceability.
- [ ] The tag is on `main` in BOTH repos:
      `git merge-base --is-ancestor vX.Y.Z origin/main`. If it was cut on a
      release branch, the merge-back PR is open now and merged before any
      follow-up fix lands (see section 0).

## 6. Release notes

Start from `tools/extract-assets/RELEASE-NOTES-DRAFT.md` (the template) and
the previous release's published notes. House style:

- No em dashes anywhere in player-facing text.
- Paragraphs on single lines: GitHub renders newlines in release notes as hard
  line breaks, so wrapped source text renders ragged.
- The banner leads with the ap-pie.com guide (`https://ap-pie.com/guides/ctr`,
  labeled "Setup guide (ap-pie.com)"): it is the canonical, always-current
  player-facing setup surface (ruled 2026-07-22, "guides lead, videos
  follow"; live since FEAT-40 shipped 2026-08-14). The GitHub SETUP.md links
  follow it, kept for contributors and as a fallback: the living copy
  (`blob/main/SETUP.md`) and the tag-pinned copy (`blob/vX.Y.Z/SETUP.md`)
  labeled "as shipped".
- Known limitations section includes every known issue, with workarounds.
- Cross-check every claim in "New" against the Testing section's
  not-verified-in-game list IN THE SAME DOCUMENT. A feature on that list
  carries its hedge inside its own New bullet, not three sections down.
  (v0.1.2 claimed cup-leg rungs were in logic while its own Testing section
  listed them as unverified; the claim was half wrong, see #86.)
- A "What's next" section from the roadmap keeps expectations honest.
- The notes end with a "Reporting a problem" block (issue chooser link,
  support bundle, Discord channel), as in the template. Every player-facing
  surface names the same reporting path.
- Walk every open issue labelled `announced` (a maintainer comment promised
  "shipped", "next release" or "pending"; the nightly tracker sweep applies
  the label). Each one is either in this release and named in the notes, or
  gets a comment saying which release it moved to. The sweep note lists them
  under "Promise ledger".

## 7. Publish

- [ ] Privacy scan the notes before publishing: no real names, no machine or
      host names, no local paths.
- [ ] `gh release create vX.Y.Z` with the Windows assets: the zip, its
      `.sha256`, the `ctr_native_ap.exe.debug` sidecar and its `.sha256`, the
      standalone `ctr.apworld` and its `.sha256` (multiworld hosts often want
      just the world file), and the regenerated `Crash.Team.Racing.yaml` player
      template (see §4). That is the seven-asset Windows-only set; a
      Windows-only prerelease stops here, uploads no `manifest.json` and needs
      no signing key.
- [ ] If this release offers the box authoring download (§4), upload
      `ctr-archipelago-vX.Y.Z-box-authoring-windows-x86.zip` and its `.sha256`
      as two more assets, plus the Linux `.tar.gz` pair on a two-platform
      release. Name it in the release notes as a separate download for helping
      place boxes, not for playing.

### Complete two-platform release: Linux assets and signed manifest

Run this section only when the release carries all eleven standard assets, Linux
included. The signed manifest covers exactly the two client archives, so only a
complete two-platform release can produce one. Do not generate, commit or upload
a manifest, and do not require a signing key, for an ordinary Windows-only
prerelease.

- [ ] Add the Linux assets to the same release: the `.tar.gz` and its
      `.sha256`, plus the `ctr_native_ap.debug` sidecar and its
      `ctr_native_ap.debug.sha256` (see §4; both `.debug` files are public
      assets so players can symbolize their own crashes). Both client archives
      must be final before the manifest is generated.
- [ ] Upload the prepared `manifest.json` from section 4 to the same release
      after confirming that its two hashes match the final uploaded client
      archives. The following signing steps use those exact manifest bytes.
- [ ] Generate the signing key ONCE on the owner's own machine, outside CI and
      outside this repository:
      `minisign -G -p ctr-release-minisign.pub -s ctr-release-minisign.key`.
      Use a strong password when minisign asks.
- [ ] Store `ctr-release-minisign.key` in encrypted offline storage with an
      encrypted backup in a separate location. Never place it in this
      repository, a GitHub secret, an Actions artifact, a release asset, or a
      cloud shell.
- [ ] Commit only the generated public key: replace the committed placeholder in
      `ctr-release-minisign.pub` with the generated public-key file in a normal
      reviewed change.
- [ ] Download the release's exact `manifest.json` to the owner's machine and
      sign it WITHOUT editing it:
      `minisign -S -s ctr-release-minisign.key -m manifest.json`.
- [ ] Verify the local signature before uploading:
      `minisign -Vm manifest.json -p ctr-release-minisign.pub`.
- [ ] Upload `manifest.json.minisig` only after the two covered archives and
      `manifest.json` are final. If either archive changes, regenerate and
      re-sign the manifest.
- [ ] Download the complete release into a clean directory and run
      `python3 tools/verify-release.py <download-directory> --version vX.Y.Z`.
      Default mode requires the signature, the committed public key and
      minisign, verifies the signature over the exact manifest bytes, checks the
      two archive hashes and validates every standard checksum sidecar. It must
      report "verified signed release vX.Y.Z".

### Asset completeness

- [ ] Verify with `gh release view`: title, tag, and the asset set for the
      release type. A Windows-only prerelease must show its seven standard
      assets and no manifest; a complete signed two-platform release must show
      every asset (the Windows zip + sha256, `ctr_native_ap.exe.debug` + sha256,
      `ctr.apworld` + sha256, `Crash.Team.Racing.yaml`, the Linux tarball +
      sha256, `ctr_native_ap.debug` + sha256, `manifest.json`, and
      `manifest.json.minisig`).
- [ ] The box authoring download is optional and outside the standard set: it
      does not count toward the seven or eleven, and `manifest.json` never
      covers it. When present, each authoring archive must have its `.sha256`;
      `tools/verify-release.py` checks that pair and accepts a release without
      it.
- [ ] **Asset-completeness gate: all assets or pre-release.** Seven standard
      assets are permitted for a Windows-only prerelease. A complete
      cross-platform release requires all ELEVEN standard assets (nine through
      v0.1.4, plus the two Windows `.debug` assets added in v0.1.5). A signed
      complete release additionally requires `manifest.json` and
      `manifest.json.minisig`, for THIRTEEN uploaded assets total. The manifest
      covers exactly the Windows client ZIP and Linux client tarball; a
      Windows-only prerelease cannot satisfy this signed two-platform manifest
      and is not eligible for updater visibility. A release without
      `manifest.json.minisig` is not a signed release. If anything is missing,
      the release stays flagged pre-release until the missing assets are
      attached, no exceptions and no "add it later while Latest". This is the
      rule v0.1.4.1 taught: it shipped Windows-only, which stranded Linux and
      Steam Deck players and removed the apworld and template from the default
      download path, so it could never be promoted.

### Key rotation and loss

- [ ] Rotate the key by generating a new pair on the owner's machine, replacing
      the committed public key in a normal reviewed change, and using the new
      private key only for releases created after that change.
- [ ] Keep old public keys and the release tags needed to verify historical
      releases. Do not rewrite an old release signature with a new key.
- [ ] If the private key is lost, stop signing releases, generate and commit a
      new public key, and document which release first uses it. Do not recreate
      or guess the lost key.
- [ ] If the private key may be compromised, remove affected releases from
      updater visibility, rotate the key, audit repository and workflow access,
      rebuild from reviewed source, and publish a new version. Do not silently
      replace assets under an existing signed version.

### Threat boundary

The signature lets clients detect archive replacement by an attacker who can
modify GitHub release assets through a compromised repository account or
workflow but does not possess the offline private key. Hashes alone do not
provide that protection, because the same attacker could replace both an
archive and its hash.

The signature does not protect against a compromised signing machine or stolen
private key, malicious source or dependencies present before signing, a
malicious binary intentionally signed by the owner, denial of service, or an old
correctly signed release being served instead of a newer one. Version selection
and rollback protection remain the responsibility of the updater tracked by
issue 301, which must require the signature before presenting a release.

## 8. After publishing

- [ ] Repo About descriptions on both repos still accurate (no stale "in
      development" wording).
- [ ] File or update GitHub issues for the shipped known issues, labeled
      `known-issue`.
- [ ] Publish the version to the apworld indexes, so players installing from
      an index get this release instead of an older one. Two indexes carry
      CTR: `dowlle/Archipelago-index` and `ionium-ap/Archipelago-index`. In
      each, add the version under `[versions]` in `index/ctr.toml` and add a
      `"X.Y.Z" = "<sha256>"` line under `[ctr]` in `index.lock`. Compute the
      hash from the downloaded release asset, never from the release notes.
      Index CI then runs the full check matrix against the published
      `ctr.apworld`, which is an independent re-verification of the gate.
      The ionium one is cross-fork: branch from their `main` (not ours, which
      has diverged), push to our own index fork, and open the PR with
      `--repo ionium-ap/Archipelago-index --base main`. This step was missed
      for v0.1.1, which left every index a release behind for four days.
- [ ] Close or comment on every `announced` issue that this release resolves,
      then remove the label. Nothing stays `announced` across two releases.
- [ ] Announce in the Crash Team Racing channel on the Archipelago Discord,
      and route bug reports to the issue tracker.
- [ ] Fast-forward `master` to the upstream head: `git fetch upstream && git
      push origin upstream/master:master`. `master` is a read-only mirror of
      `CTR-tools/ctr-native` kept so "what changed upstream since we last
      looked" stays a one-command question; it carries no work of ours (our
      work lives on `main`). While there, skim the new upstream commits for
      anything worth cherry-picking, the way the v0.1.2 cutscene-matrix and
      third-turbo fixes were.
- [ ] Update the roadmap: shipped items out, new plans in.
- [ ] **Documentation sweep. Do this every release, not only when it feels
      needed.** Decision sessions keep docs current; release events never do,
      which is how a public roadmap block ended up advertising four
      already-shipped features as "planned next", and how a fixed-two-releases-
      ago blocker stayed at the top of the backlog. Sweep for the issue numbers
      that just shipped and clear every stale status:
      - [ ] Public roadmap block: REGENERATE it from the internal ledger. Never
            hand-edit it; that is how it drifts.
      - [ ] Backlog and feature overview: anything shipped moves out of
            "planned" or "backlog".
      - [ ] Triage register: build-status cells frozen at "PR open" or
            "in build" are now shipped.
      - [ ] Any "decide BEFORE tagging" item still present: it either got
            decided or it did not matter. Resolve it, do not carry it.
- [ ] **Close cross-repo issues by hand.** GitHub only auto-closes from PR
      keywords within the same repository, so an apworld PR never closes a
      native issue. This is why issues have sat open for days after their work
      merged.
- [ ] Decide what "closed" means and be consistent: closing on merge means the
      tracker claims fixes that no download contains. Prefer closing on
      release.
