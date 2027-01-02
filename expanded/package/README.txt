CTR Archipelago 0.4.0-alpha6
ALPHA 6 | TESTING ONLY | Windows, Linux and Steam Deck

Expect bugs. Progression may break and saves may be incompatible with
later builds. Use a fresh folder, a new room and a new save slot.
Finish existing games with the version you started them on.

Start here

1. Extract the entire archive into a new writable folder. Keep your usual
   installation, saves and rooms separate. Windows users can use a short
   path such as C:\Games\CTRAlpha6. On Linux, extract with tar to preserve
   executable permissions.
2. Put your own NTSC-U retail Crash Team Racing raw BIN in assets/ROMS/.
   It must be a single-track PSX image in MODE2/2352 format. You can put
   a matching CUE beside it. The disc image is not included.
3. Add a separate non-Steam game in Steam. Set Start In to the folder
   containing the executable. Launch it through Steam.
   Windows          crash_team_racing_expanded.exe
   Linux and Deck   crash_team_racing_expanded with Proton turned off
4. Choose Archipelago > Play Solo > New Seed > Quick. Select Play, check
   the roster and generate. Use a fresh save slot. Play Solo starts its
   own local room. Leave the bundled ctr.apworld and solo-runtime in place.
5. Win a race, save, exit and resume. See TESTING.txt for what to check.

For a hosted game

Use the paired alpha6 ctr.apworld when generating and hosting a new room.
The optional Crash.Team.Racing.yaml template targets Archipelago 0.6.8.
Use a separate AP installation or profile for testing. Avoid loading two
copies of the CTR world. Ask the host for the server, port, slot name and
password if one is set. Older rooms and saves are outside this test.

What's included

Cortex Vortex by Lockheart is the only bundled custom course. Leave both
track folders in place. AP uses one pad for Trophy, CTR and Relic races.
The separate Relic files can appear in the track manager. Both versions
use the music by arbee in the main Cortex Vortex folder.

Anzu created Oxide's podium win animation. Keep both files in assets/podium
together. Credits and license notices are
in THIRD_PARTY_NOTICES.md, LICENSES-AP and solo-runtime/LICENSES.

The Examples folder contains two optional player YAMLs. In Play Solo choose
Import a YAML and select one. If the file picker is unavailable, copy the
file to solo/yamls beside the executable and reopen Play Solo. For hosted
games change the name to your slot name before giving the file to the host.

Importing a 0.3.0 Trophy Hunt YAML? Choose the bundled Trophy Hunt preset
to keep Platinum time checks. For a customized YAML, add this line under
Crash Team Racing, aligned with the other options.

  relic_time_checks: {sapphire: true, gold: true, platinum: true}

Requirements and rollback

Both builds need OpenGL 3.3 and working audio. Play Solo requires a 64-bit
system. On Linux the game also needs a 32-bit loader and glibc 2.36 or newer.
On Windows local patch import may require the x86 Visual C++ v14 runtime.
The updater is disabled. To go back, close the alpha and use your previous
Steam shortcut. Keep this folder if you want to resume your alpha saves.

Before starting, compare your download with its SHA-256 file. Windows users
can run Get-FileHash in PowerShell with the ZIP filename. Linux users can
run sha256sum -c followed by the .sha256 filename in the download folder.
CONTENT.sha256 lists the files in a fresh extraction.
