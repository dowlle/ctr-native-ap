# CTR-AP Setup

This is a quickstart for playing CTR-AP, the Archipelago integration for the
native PC port of Crash Team Racing. Follow the steps in order.

## What you need first

CTR-AP ships no game data. You supply the game files from your own copy of the
disc. You will need:

1. A disc image of your own NTSC-U (North American) Crash Team Racing
   PlayStation disc. A `.cue` plus `.bin`, a single `.bin`, or a `.chd` all
   work. Only the North American release is supported right now. PAL (European)
   and Japanese discs are detected and refused.
2. The release archive for your platform from the
   [releases page](https://github.com/dowlle/ctr-native-ap/releases): the Windows
   `.zip`, or the Linux and Steam Deck `.tar.gz`.

That is everything you need on the game side when you are joining an existing
room. With a raw `.bin` image you do not need Python and you do not need to
extract the disc. A `.chd` image uses the extractor in the appendix. If you are
generating the multiworld yourself, you also need the matching `ctr.apworld`
and a CTR YAML file; see [Generating or hosting a multiworld](#generating-or-hosting-a-multiworld).

For a guided first setup, use the
[CTR setup guide on AP-Pie](https://ap-pie.com/guides/ctr). To create a player
file, open the
[AP-Pie CTR YAML Builder](https://ap-pie.com/yaml-builder/ctr) and pick the
version that matches your client.

**Choose your next step:** if your room is already generated, install the
client and connect using the host's details. If the host is still collecting
players, make a YAML (your settings file) and send it to them. If you are
generating the room, install the matching APWorld (the package that adds CTR
to Archipelago) and follow the
[hosting guide](https://ap-pie.com/guides/hosting-a-multiworld).

## Step 1: get the game executable

Download and extract the archive for your platform from the
[releases page](https://github.com/dowlle/ctr-native-ap/releases):
`ctr-archipelago-vX.Y.Z-windows-x86.zip` on Windows, or
`ctr-archipelago-vX.Y.Z-linux-x86.tar.gz` on Linux and Steam Deck. Keep the
extracted files together in their own folder. The rest of these steps add the
game data and your server settings there.

## Step 2: drop in your disc image

The game reads the raw disc image directly. Copy your NTSC-U `.bin` into an
`assets` folder next to `ctr_native_ap.exe` (launching the game once creates
that folder for you):

```
CTR-AP/
  ctr_native_ap.exe
  assets/
    ctr-u.bin
```

The filename does not matter: the game scans the `.bin` files in `assets` and
uses the one whose boot id matches the NTSC-U disc (`SCUS_944.26`).
`ctr-u.bin` is just the conventional name. That's it: no Python, no extraction
step. The image must be the common single-track raw PlayStation BIN layout
(MODE2/2352 sectors). A cooked 2048-byte `.iso` does not carry the audio and
video sector data the game needs, so it will not work. PAL (European) and
Japanese images are detected and refused with a message naming their boot id.

Go straight to Step 3. If your image is a `.chd`, or you specifically want to
save disk space, see the appendix at the end of this guide.

## Step 3: connect to your room

Launch `ctr_native_ap.exe`. In **Options → Connection**, choose an Adventure
save on card 1, select **Hosted room**, and fill in the fields below.

- **Server**: the address of your room, for example `archipelago.gg:38281`
  (the port is on your room page). Secure connections (`wss://`) are used
  automatically for hosted rooms; for a server on your own machine use
  `ws://localhost:38281` or just `localhost:38281`.
- **AP player** is your player name in the room, spelled exactly as it appears there.
  Slot names are case-sensitive, so copy the capitalization exactly. The in-game
  font marks uppercase letters with a short outlined white line underneath.
- **Password**: the room password, or leave it blank if there is none.

Choose **Adventure** on the title screen, then pick the save slot to connect.
An occupied slot offers **Continue**, **Overwrite**, and **Back**. When starting
over, you can reuse that save’s AP room and player or choose a different
connection for the same Adventure slot. Reusing the same AP player keeps its
server-side items and completed checks. An empty
slot starts a new Adventure. If a save has no room, you can set one up or
play offline. Each of the four card-1 slots remembers its own room. Turn off
**Show server on Load** in Connection settings to hide the address on all four
slots while streaming.

## Your first five minutes

Use the normal save station in the hub to save your local Adventure
progress. The Archipelago server remains authoritative for received items and
completed locations, and rebuilds your received-item counts when you reconnect.

The locations in your seed depend on its YAML options. They can include Trophy
Races, CTR Token Challenges, relic Time Trials, boss races, Gem Cups, Crystal
Bonus Rounds, Oxide races, and additional finishing-position checks. Complete
an event and continue past its results or award screen to send its check. Items
you receive, and the ones your checks send to other players, appear in the feed
during the race as well as in the Adventure hub. Progression items update your
available gates; traps arm silently and fire during a later race.

If the connection drops during a race, the client keeps trying in the
background. It remembers unconfirmed checks on disk and resends them when
that same seed and AP player reconnect, even after a restart. If a saved room
cannot be reached on load, use **Retry** or edit its connection details.

The client verifies the seed after connecting. If the hub shows a red **SEED NOT
COMPLETABLE** warning, stop and report it with your YAML and spoiler log. For a
crash or a seed that appears stuck, follow
[Reporting a crash or a stuck seed](#reporting-a-crash-or-a-stuck-seed). Setup
questions and reproducible bugs can go to the
[GitHub issue tracker](https://github.com/dowlle/ctr-native-ap/issues); if you
are unsure which repository is responsible, file it there anyway.

### Upgrading an existing connection

The first time the client creates per-save room settings, Slot 1 inherits the
previous hosted connection from `config.ini` or `ap-config.txt`. Set up other
slots through **Options → Connection**. Back up the whole memory card folder
to keep your saves, room settings and pending hosted checks together.

## Item boxes

If your YAML turned on `box_locations`, the tracks carry AP item boxes: crates
placed around the course that send a location check when you break them. This
is separate from `itemsanity`, which controls received weapon items and weapon-
use checks. A broken AP box stays broken for the rest of the seed, across
reconnects and relaunches, because the client asks the server what has already
been checked rather than keeping its own tally.

You do not have to install anything for this. The placement set, meaning where
every box stands on every track, is compiled into the client, so the boxes are
simply there once your seed includes them.

Two things decide whether a box appears:

- **Your seed.** A box stands only if your slot actually has that location. If
  your options created fewer box locations than the placement set covers, or none
  at all, you get exactly the ones your seed created and no more. That is
  correct, not a missing download.
- **Whether you already broke it.** Checked boxes do not come back.

If a track looks empty and you expected boxes, open `ctr-ap.log`. Every level
load writes one line saying how many boxes are standing out of how many
placements the track holds and which placement set is live, plus, when nothing
stands, which reason applies.

By default an AP box shows the Archipelago colour of the item inside it:
purple for progression, blue for useful, cyan for filler and salmon for a trap.
A box is pink until the client has looked up what is inside, a moment after
connecting. To see every box pink instead, turn off **OPTIONS → Archipelago →
Item Box Colours**; the setting is saved in `config.ini`. The seed can also
turn colours off for everyone with the YAML option `color_boxes_by_item`, for
example for a race. Then the row shows **OFF (SEED)** and cannot be turned on.

To number ordinary weapon crates, Wumpa crates and loose fruit that are checks,
turn on **OPTIONS → Archipelago → Crate / Fruit Numbers**. It is off by default
and saves as `sanity_numbers` under `[Archipelago]` in `config.ini`. Each number
matches the permanent crate or fruit ordinal in its location name, even when
earlier objects were not selected for the seed. The number disappears once
checked, and the object returns to its retail colour. Open objects keep the
green in-logic or red out-of-logic tint. Labels use the AP box style and distance
limit, in unpaused single-player Adventure races. **Update Check** is on the
Gameplay page.

AP boxes break when your kart touches their collection area, when your moving
bomb, missile or thrown shield hits them, or when your weapon explodes close
enough. Direct projectile hits check the movement between frames. Opponent
karts and weapons cannot collect your AP boxes. Kart and direct-projectile
contact have extra tolerance; weapon explosion ranges are unchanged.

## Experimental recorded AI laps

Recording your laps and using recorded lines are separate options under
**OPTIONS → Authoring**. Both default to off. You can collect laps without
changing how the opponents drive.

### Save your laps

1. Enable **Save AI Lap Recordings** before starting a race. To set the name
   saved in your recordings, close the game and edit `nav_driver_name` under
   `[Authoring]` in `config.ini`. If empty, it uses your configured AP slot name.
   The **Driver Name** row displays the value but cannot edit it.
2. Complete a multi-lap race and continue to its results. Only eligible clean,
   complete laps are saved, up to three per recording. The standing-start lap
   is excluded because it starts on the grid rather than at the finish line;
   a one-lap race therefore does not provide a usable recording.
3. Look in `ap-navpaths`, beside the `config.ini` used by your game. This is
   relative to the game's working directory, which may differ from the
   executable's folder. `ctr-ap.log` records each saved file and explains when
   no eligible lap was saved.

Files are named `navpath-<track-number>-<recording-number>.navlap`. New recordings
use an unused number and preserve earlier files. **Save AI Lap Recordings**
controls local recording files only. **Auto-share AI laps** can still send
new qualifying laps to AP-Pie when local recording is off. You can also
pick recordings yourself with **Upload AI Laps** and confirm each upload.

**Share Relic attempts** is a separate choice. Turning either sharing option
off clears its waiting submissions. A transfer already underway may finish.
Manual uploads, automatic laps and Relic attempts use separate identifiers.
Keep the upload key and consent files private.

### Use recordings

Close the game before adding `.navlap` files to `ap-navpaths`. Keep the track
number in the filename. If a filename already exists, give the incoming file
an unused three-digit recording number from `001` to `999`; do not overwrite
the existing file. Custom-track recordings must match the package's navigation
identity and revision as well as the expected filename. Changing a filename
does not make a recording compatible with another track.

Enable **Use Recorded AI Laps**, then start a race on the matching track.
You can leave **Save AI Lap Recordings** off. To return to the track's normal
AI lines, turn **Use Recorded AI Laps** off and start a new race. Your recordings
remain on disk.

**Current playback is experimental.** Every recording for the track is in the
pool. Each race picks up to three different contributors at random, one
recording and one lap each. The engine still has three AI lines shared by the
opponents: each picked recording replaces one of them, and the lines without a
recording keep the track's own AI. Only the first opponent on a recorded line
shows its contributor's name, so a name never appears twice. The finish line
of each lap is blended so the line does not jump there, and recorded lines
break crates where the track's own lines do. If no usable recording loads, the
track's own navigation remains in use.

By default each contributor races at most one lap, so a track with a single
contributor has one recorded opponent. To fill the other recorded lines from the
same people, turn on **Several Laps Per Driver** (`nav_repeat_laps` under
`[Authoring]`, off by default). After every contributor has a lane, the free
lanes get other laps from the same contributors, a recording not used yet before
another lap of one that is, and never the same lap twice in one race. The race
seed decides, so the same seed gives the same field. With this on, one name can
appear on more than one opponent. It changes nothing when three or more
contributors have recordings.

**Only My Recordings** (`nav_only_mine` under `[Authoring]`, off by default)
keeps recordings whose driver name matches your Driver Name or, when it is
empty, your configured Archipelago slot name. Matching ignores case, spaces
at the ends, and repeated spaces. It works with **Several Laps Per Driver**.
With no matching name or no matching laps, opponents drive the track's own
lines.

Recorded lines do not guarantee the original lap time. Crate contact and the
finish blend still need gameplay testing. A separate recorded line for every
opponent is planned for a later release. In 2P only player 1's laps are saved,
and no names are shown.

For troubleshooting, search `ctr-ap.log` for `[AP NAVREC]`: it lists the pool,
the random seed, the picked file and lap for each line, and reasons recordings
were skipped. Include that log, your client version, track and relevant
recording when reporting a problem
through [Reporting a crash or a stuck seed](#reporting-a-crash-or-a-stuck-seed).

## Generating or hosting a multiworld

Create your player file with the
[AP-Pie YAML Builder](https://ap-pie.com/yaml-builder/ctr). Pick the version that
matches your client, start from a preset or the defaults, change what you want,
and download the YAML. Give it to the person generating the room. The Builder
prepares and validates player configuration; it does not generate the seed or
host the playable server.

Only the person generating the room needs the `ctr.apworld`. Download it from
the same release as the client and install it by double-clicking it or placing
it in Archipelago's `custom_worlds` folder. Add every player's YAML to the
generator's `Players` folder, then generate and host the resulting multiworld
through Archipelago as usual.

As an offline alternative to AP-Pie, use **Generate Template Options** in the
Archipelago Launcher after installing the matching `ctr.apworld`, then edit the
generated Crash Team Racing YAML locally.

The released client and apworld are a pair. Update both together, even when a
release appears to change only one side.

### Choosing your options in 0.3.0

From 0.3.0 there is one list of options and no separate content setup. A YAML
that sets nothing gets the original game's shape: the 18 race tracks, the 5 Gem
Cups and the 4 Crystal Challenges on the 27 warp pads, plus the five boss
garages. Each option you set changes that seed. The options come in the order
you would fill them in:

- **Content:** `retail_tracks`, `track_modes`, `custom_tracks`,
  `cortex_vortex_track`, `required_entries`, the cups and arenas, and the boss
  garages and boss cups.
- **Goal:** `oxide_goal` and what it needs.
- **Pads and requirements:** where content lands (`pad_placement`), what each
  pad asks for (`warppad_unlock_requirements`, `requirement_weights`,
  `two_stage_density`, `warp_pad_rules`) and whether Keys and Gems are shuffled.
- **Checks:** which extra checks exist (podium rungs, relic perfects, letters,
  lap checks, item boxes, Itemsanity and more).
- **Items and traps, characters and stats, boost, DeathLink, display.**

Every option explains itself in the Builder and in the generated template. Four
presets give you a start: **Quick** (a short goal with few locks), **Standard**
(the defaults), **Full Adventure** (everything on, every location reachable) and
**Trophy Hunt** (a trophy-gated 101% run with chaotic bosses and many checks).
They are the same four that Play Solo offers.

Old YAMLs: option names that 0.3.0 no longer has are ignored without a message.
That does not make a v0.2.x YAML safe to reuse: the defaults changed, and some
old forms are refused (the `custom_tracks` mapping that put Baby T Park on the
Purple Gem Cup, for one). Build a new YAML, or read the old one again before you
rely on it. A room made with v0.2.x needs the v0.2.4 client; the 0.3.0
client refuses it and says so. v0.2.4 stays downloadable on the
[releases page](https://github.com/dowlle/ctr-native-ap/releases).

### Trying a beta or moving from 0.2.x

Download betas manually. No earlier client will offer Beta 3 in the game.
Extract the full archive into a new folder and follow the setup steps above.
Keep your existing client, saves and settings together for rooms in progress.
Use v0.2.4 for v0.2.x rooms. For a new room, the host should generate with
the `ctr.apworld` that came with the new client.

The v0.2.4 client can display a newer room version, but cannot install updates.
Alpha 1 through Alpha 7 also need a manual download for the first stable
v0.3.0 release. They already compare their version as v0.3.0.
From Beta 1 onward, with update checks enabled, a signed stable v0.3.0
can appear on the main menu. You choose whether to download it and when
to restart to install it.

### If an in-game update is interrupted

The in-game updater (a prompt on the main menu appears when a newer stable
release exists) installs `ctr.apworld`, the Cortex Vortex files (in the assets
folder the game reads), the bundled solo runtime (`solo-runtime/`, replaced as
a whole folder) and the client in one step. It keeps your previous files next
to the new ones with a `.old` ending (`solo-runtime.old` for the runtime). If
the game is closed, killed or loses power during that step, the next start
restores the `.old` files by itself. Your solo seeds and saves in `solo/` are
never touched. While Play Solo runs a session or makes a seed, the update
waits: stop Play Solo first, then choose RESTART.

On Linux and Steam Deck the client file is never missing during the update:
the new one replaces it in a single step, and the previous one is kept as
`ctr_native_ap.old`.

On Windows one moment cannot be covered: the client is renamed to
`ctr_native_ap.exe.old` just before the new one takes its place. If that is the
moment the install was cut off, the game does not start because no
`ctr_native_ap.exe` exists. Rename `ctr_native_ap.exe.old` back to
`ctr_native_ap.exe` and start the game; it then restores the other files. The
same step by hand works for any file whose `.old` copy is still there (for
example `ctr.apworld.old` back to `ctr.apworld`, or the `solo-runtime.old`
folder back to `solo-runtime` after removing the new one). Your `config.ini`,
`controls.ini`, saves, solo seeds and the disc image stay in place during an in-game update.

If options or bindings revert after a restart, check the folder containing the
executable you actually launched. Make sure your account can write there.
On Windows, open Properties for the affected `config.ini` or `controls.ini` and
clear Read-only if you want to save changes. Keep your existing files when
upgrading manually. Change one option, exit normally and reopen the same copy
to confirm it stuck.

## Finding checks and reading the Relic clock

On the enlarged Adventure map, use L1/R1 to reach **Received Hints**.
The server supplies the list, so reopening it costs no hint points. Pending
hints appear first. For local checks, follow the hub and physical pad shown
under the check. A cup route also gives the leg number. A route can still
be locked. Rooms with per-track Wumpa checks have a **Reach 10 Wumpa** tab.
Use Up/Down to turn pages and Left/Right to see alternate routes.

In a Relic race, **Freeze** shows how many seconds of stopped clock time
remain. A penalty adds to your race time even while the clock is frozen.
Cycling crates brighten before a visible change for up to 0.6 seconds,
limited to half the current interval.

## Playing solo, without a server

Play Solo can host one to four CTR players on your computer. Choose
**PLAY SOLO** on the title screen, or choose **Play Solo seed → Choose seed**
for a save in **Options → Connection**.

- **New solo seed** offers the bundled presets (Quick, Standard, Full
  Adventure, Trophy Hunt), any YAML you imported, and any YAML you drop into the `solo/inbox`
  folder next to the game (the screen shows the path). A preset opens an
  options screen with every setting of the world, in groups (Goal, Cups and
  Arenas, Bosses and so on). Cross opens a group, Left and Right change a
  value, Square shows what an option does, and Continue goes on. Settings that
  are lists, such as the track and weapon pools, are not on the screen; set
  them in a YAML. DeathLink is off for every local player.
- When custom tracks are installed, a preset or a YAML then shows **Custom
  Tracks**, with Cortex Vortex once its files are installed. Cross on a track
  cycles: not used, **In pool** (the seed may use it) and **Own pad** (it gets
  one of the race pads). The default seed has 18 race pads, 5 Gem Cups, 4
  Crystal Challenges and the boss garages. Your picked tracks and the retail
  tracks share one pool, so a custom track on a pad takes the place of a retail
  track. A YAML keeps its own settings, and the tracks it lists start as picked.
  If a pick does not fit the YAML, the screen says why and you can change the
  picks. A track is listed
  when its files are in `assets/tracks/<track>/original` and the client knows
  its descriptor: from a room that used the track, or a descriptor file in the
  `solo/tracks` folder.
- In the details of a single-player room you generated, choose **New seed
  with same settings** to reuse its saved YAML. Random options roll again.
  The new room opens on its own details page. The old room and its save
  stay intact. Keep the original custom tracks installed. For imported
  rooms, use the original YAML instead.
- **Import YAML file** takes a YAML you made with the YAML Builder.
- **Import room file** accepts a generated `.archipelago` or `AP_*.zip`
  with one to four players, all playing Crash Team Racing.
- To create a local multiworld, open **Players** on the **Review** screen.
  Set the count, then select each player and enter their AP name. Left and
  Right on a player change their preset or YAML. Custom-track picks and
  option edits apply to everyone. Return to Review and choose **Generate**.
- When starting the seed from the title screen, **Which save slots join?**
  asks for a different Adventure save on memory card 1 for every player.
  Check each save's existing room and confirm your choices. Then choose the
  player you want to play. From Options, you can bind one available player
  to the selected save.
- Loading a linked save connects as that player. Items and traps sent to
  another local player wait for that player to load their save. Reaching your
  goal releases your remaining items. The seed list shows **Done** once every
  player has reached their goal. Square opens the seed details.

The client starts a private Archipelago server on your own computer
(127.0.0.1, ports 38301 to 38320) and connects to it; nothing goes over the
internet. Everything solo is stored in the `solo` folder next to the game, so
back that folder up together with your memory cards.

## Custom tracks

Open **Options > Custom Tracks** to inspect installed tracks, follow their
source links and verify their files. **Ready** means the track files have
passed the client's checks.

To use a Ready track with a public source, open **Options > Custom Tracks**,
select the track and choose **Export YAML**. Copy or save the entry and add it
to the `custom_tracks` list of the player YAML. In the Library controls,
**Export Ready YAML** saves a complete player YAML in `solo/exports`. It uses
one room-ready revision per installed track with a public download or patch
source. When a track's race and Relic Race use separate files, it exports both
pairs in one entry.

Choose **Save YAML for a room** on the **Play Solo > Review** or **Custom
Tracks** screen to save the current player name, preset or imported options,
and any edited options and track picks in `solo/yamls`. With two to four local
players, this saves one YAML containing a document for each player, in the
selected order, with that player's name and chosen settings. Both actions show the
saved path. Use the saved player YAML with Archipelago's room generator.

Each entry uses `track_key`, and includes file checks, the lap count and the
track's capabilities. A track with restart points and AI paths
(`checkpoints` and `ai_nav`) can also race a boss.

A Relic Race on a custom track needs the author's target times. For the managed
Baby T Park profile, choose **Relic times** and enter Sapphire, Gold and Platinum as
M:SS.CC: Up and Down change a digit, Left and Right move, Cross saves, Triangle
cancels. Sapphire must be slower than Gold and Gold slower than Platinum. The
times are kept beside the package's manifest, never in the track files, and
only for those exact files: if the files change, enter the times again. With
times saved, the exported entry has `relic: true` and `relic_targets`; without
them it has no Relic Race. **Clear Relic Times** removes them. Every player whose slot
requires the track must install the same verified package. A missing or
mismatched package fails closed instead of loading the displaced retail race.

In a room, **OPTIONS → Custom Content → Current Seed** lists the tracks the
room needs. **Install missing content** downloads every missing track that is
in the public [track registry](https://github.com/dowlle/ctr-track-registry)
and on Project Saphi. The game reads the registry from GitHub when the room
needs it, so a newly registered track can be downloaded without a new client.
The registry only says where on Project Saphi a track is: the room fixes each
track's exact files, and the download installs nothing unless the files match.
The last registry copy is kept in `assets/track-registry-cache.json` and used
when GitHub cannot be reached; the track then shows "cached registry". A track
that is not registered, not on Project Saphi, or that the game cannot look up
(offline with no saved copy) shows "No download" and the folder to copy its
files into by hand. Rescan checks the registry again.

## Importing custom tracks from an xdelta patch

Some custom tracks come as an xdelta patch for the game disc (for example a
custom adventure pack). The client can take the race tracks out of such a patch
using your own disc; nothing from the patch is downloaded or shared.

1. Open **OPTIONS → Custom Content** and press **Select** (Import track files).
2. Choose the patch with the file dialog, drop the `.xdelta` file on the game
   window, or put it in `assets/tracks/import/` (useful on Steam Deck in Game
   Mode) and pick it from the list.
3. Check the list of found tracks and press **Cross** to install.

The tracks are saved in `assets/tracks/<track>/original/`, where rooms and solo
seeds look for custom tracks. The Track Library page keeps its own packages,
so imported tracks are not listed there. If a pack descriptor (`<patch name>.ctrpack.json`)
sits next to the patch, it supplies the track names, laps and relic times.
Every imported track is also listed on the Play Solo Custom Tracks page at
once (a descriptor in `solo/tracks`). Its facts are measured from its files;
laps, author and relic times come only from the pack descriptor. Without an
author the page shows it as Unknown. Without laps (for example a patch with no
pack descriptor) the page asks for them first: Left and Right pick 1 to 7 laps,
starting at 3, and Cross keeps them with the track's Play Solo entry. Until
then the track waits in `solo/needs-laps` and cannot be picked. Such a track
has no relic, because relic times belong to the author's laps. The track files
are never changed.
Only race tracks are imported; arenas, game code and other changed files are
listed but skipped.

## Optional: controllers and Steam Input

Controllers work out of the box: the game uses SDL, so common gamepads (Xbox
controllers, DualShock 4 / DualSense, and most others) are picked up
automatically with a PlayStation-style layout, whether connected before or
after launch.

To change which device each player uses, rebind buttons, or set a stick
deadzone for a drifting stick, open **Options → Controls** and pick a player.
Your choices are saved in `controls.ini` next to `config.ini`. The full guide is
[docs/CONTROLS.md](docs/CONTROLS.md).

If you would rather run your controller through **Steam Input** (a Steam
Controller, custom button remapping, or per-game controller configurations),
add the game to Steam as a non-Steam game: in Steam, choose **Games → Add a
Non-Steam Game to My Library…**, browse to `ctr_native_ap.exe`, and from then
on launch it from your Steam library. Steam Input then treats it like any
other Steam game.

**On a Steam Deck** you do not need a keyboard at all. Launch the game from
Steam in Gaming Mode, and focusing any field on the Connection screen brings up
the Steam on-screen keyboard. The whole edit works from the pad: X or START
saves the field, TRIANGLE cancels it.

## Reporting a crash or a stuck seed

If the game crashes, or a seed seems impossible to progress, run
`support-bundle.bat` (Windows) or `./support-bundle.sh` (Linux/Steam Deck) from
the game folder. It creates one small archive (`ctr-ap-support-<date>.zip` /
`.tar.gz`) containing the game log, the AP log, the crash report if there was
one, and your connection settings with the password removed. No game data is
included. Attach that archive to a [GitHub issue](https://github.com/dowlle/ctr-native-ap/issues/new/choose),
or bring it to the [Crash Team Racing channel](https://discord.com/channels/731205301247803413/1222304293751750777)
on the Archipelago Discord, together with a line about what you were doing; if the seed itself seems broken,
include your YAML and the spoiler log too.

The client also checks every seed on connect: if a solo seed cannot be
completed, a red "SEED NOT COMPLETABLE" warning appears on the hub and the AP
log records which locations are unreachable. Mention that verdict in your
report if you see it.

## Troubleshooting

- `InvalidSlot` or `Slot not found`: copy the slot name from the room page
  exactly, including uppercase and lowercase letters. You can also correct the
  saved `slot` value under `[Connection]` in `config.ini`.
- "Missing or incomplete assets" at startup: the `assets` folder holds no
  usable disc image, or a file did not extract. Make sure the `assets` folder
  sits in the same directory as `ctr_native_ap.exe` and holds either a raw
  NTSC-U `.bin` (any filename) or a complete extracted set. The startup log
  prints a reason line for every `.bin` it looked at and rejected.
- "ignoring ...: not a raw MODE2/2352 PlayStation disc image" at startup: that
  `.bin` is not a raw dump (it may be a renamed cooked `.iso`, an archive, or a
  corrupt file). Re-dump the disc as a raw MODE2/2352 image.
- "ignoring ...: boot id ... is the PAL (European) release" (or NTSC-J) at
  startup: your image is not the North American release. You need the NTSC-U
  disc, boot id `SCUS_944.26`.
- "PAL is not supported yet" from the extractor: your disc is the European
  release. You need the North American (NTSC-U) disc, whose boot id starts with
  SCUS.
- "This is a .chd image, which needs the chdman tool": install `chdman` (it
  ships with the MAME tools) and make sure it is on your PATH, or convert the
  `.chd` to `.bin`/`.cue` yourself and run the extractor on the `.cue`.
- "does not look like a PlayStation disc image": you likely pointed the tool at
  the wrong file (a zip, a folder, or a cooked `.iso`). Use the raw `.bin`,
  `.cue`, or `.chd` of the disc.
- The game window opens but there is no music or the intro video is black: your
  image was probably a cooked 2048-byte `.iso`, which drops the XA and STR
  sector data. Re-dump or re-obtain the disc as a raw MODE2/2352 image.
- Cannot connect to the server: check the server address, slot name, and
  password in **OPTIONS → Connection** (the status line there shows the error
  reason), or in `ap-config.txt` if you use the config file instead. The slot
  name must match the room exactly. Settings saved from the in-game screen
  (`config.ini`) override `ap-config.txt`.
- Linux, no sound when launching outside Steam (often with
  `Cannot open shared library libasound_module_pcm_pipewire.so` in the log):
  the game is a 32-bit binary, so its audio goes through the 32-bit build of
  the ALSA-to-PipeWire bridge, and most 64-bit distros no longer install that
  by default. Install the i386/32-bit build of the PipeWire ALSA plugin from
  your distro's repos (confirmed working on LMDE). On immutable distros like
  Bazzite, adding the game to Steam and using the Steam Linux Runtime is the
  practical route: Valve's runtime ships a complete 32-bit library stack.

## Appendix: extracting the assets (most people should skip this)

**You almost certainly do not need this.** Step 2 is the normal way to set the
game up, and it needs no extra tools. Extract only if one of these applies:

- your disc image is a `.chd`, or
- you want to save disk space, because extraction copies out only the files the
  game actually uses instead of keeping the whole image.

It needs Python 3.8 or newer, and `.chd` images additionally need the `chdman`
tool on your PATH. From the folder that holds `ctr_native_ap.exe`, run:

```
python extract_assets.py "path/to/your/CTR.cue"
```

You can also point it at a `.bin` or a `.chd`. By default it writes an `assets`
folder in the current directory. To send it somewhere else, add `--out`:

```
python extract_assets.py "path/to/your/CTR.bin" --out "path/to/CTR-AP/assets"
```

When it finishes you should have this layout:

```
CTR-AP/
  ctr_native_ap.exe
  assets/
    BIGFILE.BIG
    SOUNDS/KART.HWL
    TEST.STR
    XA/ENG.XNF
    XA/ENG/EXTRA/S00.XA ... S05.XA
    XA/ENG/GAME/S00.XA ... S20.XA
    XA/MUSIC/S00.XA ... S01.XA
```

If you extracted with a version older than v0.1.2, run the extractor again with
the current one. Earlier versions truncated part of the audio data, which makes
music and the race announcer sound wrong or go missing.
