"""Shared release checks and AP credits for the Windows and Linux Expanded kits."""
import hashlib
import importlib.util
import marshal
from pathlib import Path
import runpy
import shutil
import sys
import tomllib
import types
import zipfile


CORTEX_MUSIC = "assets/tracks/Cortex Vortex/track.sca"
CORTEX_MUSIC_SHA256 = "ddde81cf1be8042400c717edeeded0d8727e3bb8ba24f0100201708372ef8b1c"


def check_cortex_music(path):
    if path.is_symlink() or not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != CORTEX_MUSIC_SHA256:
        raise ValueError("Missing or unrecognized Cortex Vortex music")


def stage_cortex_music(native, target):
    # The Relic variant shares the main course's author-supplied file.
    source = native / "assets/tracks/cortex-vortex/CVortex Arcade All.sca"
    check_cortex_music(source)
    with (target / CORTEX_MUSIC).open("xb") as dest:
        dest.write(source.read_bytes())
    check_cortex_music(target / CORTEX_MUSIC)


OXIDE_PODIUM = {
    "assets/podium/oxide_podium_win.ctr": "212bec1493c429f41e6a7d4d1620b0f7a9fe04f9a73965e33210fb1f83077b90",
    "assets/podium/oxide_podium_win.vrm": "1c47145acc9f28dbc85c325039fa546d0a5a0ed52c9bc57fd26dce9aa6849c0f",
}


def check_podium(root):
    """Only Anzu's original pair belongs in this part of the AP package."""
    folder = root / "assets/podium"
    if not folder.is_dir() or folder.is_symlink() or {p.relative_to(root).as_posix() for p in folder.iterdir()} != set(OXIDE_PODIUM):
        raise ValueError("Unexpected or incomplete podium assets")
    for rel, expected in OXIDE_PODIUM.items():
        path = root / rel
        if path.is_symlink() or not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Unrecognized podium asset: {rel}")


def stage_podium(native, target):
    check_podium(native)
    dest = target / "assets/podium"
    if not dest.exists():
        dest.mkdir(parents=True)
        for rel in OXIDE_PODIUM:
            shutil.copyfile(native / rel, target / rel)
    check_podium(target)


def refresh_bytecode(runtime):
    if sys.version_info[:2] != (3, 12):
        raise RuntimeError("Package with CPython 3.12")
    builder = runpy.run_path(str(Path(__file__).resolve().parents[1]/"solo/build-runtime.py"))
    expected = builder["precompile"](runtime)
    caches = list(runtime.rglob("*.pyc"))
    if expected != len(caches):
        raise ValueError("Unexpected bytecode outside the precompiled runtime")
    for path in caches:
        source = Path(importlib.util.source_from_cache(str(path)))
        data = path.read_bytes()
        if data[8:16] != importlib.util.source_hash(source.read_bytes()):
            raise ValueError(f"Stale bytecode in {path.name}")
        stack = [marshal.loads(data[16:])]
        while stack:
            code = stack.pop()
            if code.co_filename != source.relative_to(runtime).as_posix():
                raise ValueError("Bytecode filename is not relative to the runtime")
            stack.extend(c for c in code.co_consts if isinstance(c, types.CodeType))
    return expected


def check_distribution(root, extra_roots=()):
    home = Path.home()
    markers = {b'/tmp/ctr-', b'ctr-artifacts/', b'/home/deck/'}
    for folder in (home, *map(Path, extra_roots)):
        if not folder.is_absolute() or not folder.name:
            raise ValueError("Expected an absolute build directory below the filesystem root")
        for path in (folder.as_posix(), "/Users/" + folder.name, "/home/" + folder.name):
            markers.add((path + "/").encode())
            markers.add((path + "/").replace("/", "\\").encode())

    def check(raw, name):
        for marker in markers:
            if marker in raw or marker.decode().encode("utf-16le") in raw:
                raise ValueError(f"Private build path in {name}")
    for path in root.rglob('*'):
        if path.suffix.lower() == ".sca" and path.relative_to(root).as_posix() != CORTEX_MUSIC:
            raise ValueError(f"Unexpected music file: {path.name}")
        # Upstream built its xdelta3 release on a GitHub runner too. The engine
        # checks that download against a pinned hash.
        if path.is_file() and path.relative_to(root).as_posix() not in ('assets/tools/xdelta3', 'assets/tools/xdelta3.exe'):
            check(path.read_bytes(), path.name)
            if path.suffix in ('.apworld', '.zip'):
                with zipfile.ZipFile(path) as archive:
                    for m in archive.namelist():
                        check(archive.read(m), m)
    notices = (root/'THIRD_PARTY_NOTICES.md').read_text(encoding="utf-8")
    if (root / "assets/tracks/Cortex Vortex").is_dir():
        check_cortex_music(root / CORTEX_MUSIC)
        if "arbee" not in notices:
            raise ValueError("Missing credit for arbee")
    if (root / "assets/podium").exists():
        check_podium(root)
        if "Oxide podium win by Anzu" not in notices:
            raise ValueError("Missing credit for Anzu")
    for entry in ("Lockheart", "JurnthReinal", "MMRecompRando", "apclientpp", "WebSocket++"):
        if entry not in notices:
            raise ValueError(f"Missing credit {entry}")


LICENSES = ("apache-2.0", "apclientpp", "archipelago-icon", "asio", "json", "openssl", "tomlc17", "wswrap", "zlib")
WINDOWS_LICENSES = ("gcc-gpl3", "gcc-runtime-exception", "mingw-runtime", "winpthreads")


def add_notices(native, target, platform, licenses):
    """Add the AP credits, notices, intro cards and license texts to an Expanded kit."""
    notices = (native / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")

    def section(start, end):
        return notices[notices.index(start):notices.index(end)].strip()
    tracks = section("1.2.0 main LEV SHA-256", "SCA SHA-256")
    extras = [
        "## CTR Archipelago for Expanded",
        "The AP client uses the networking libraries listed below. Notices for tomlc17, apclientpp, wswrap, Asio, nlohmann/json, OpenSSL and zlib are in LICENSES-AP. The separate Play Solo runtime lists its components in solo-runtime/RUNTIME.txt and includes their licenses under solo-runtime/LICENSES.",
        section("### apclientpp", "### valijson"),
        section("## Archipelago Logo Marker", "Box Author Mode") + "\n\n" + section("The Archipelago logo itself", "## AP Box Texture"),
        section("## AP Box Texture", "## Oxide podium win by Anzu"),
        section("## Oxide podium win by Anzu", "## Cortex Vortex track"),
        "## Cortex Vortex by Lockheart",
        "The two track folders under assets/tracks contain Lockheart\u2019s unchanged Project Saphi 1.2.0 Arcade All and Relic LEV and VRM files for CTR AP. The author permitted their distribution for the N. Oxide Final Challenge and randomized track use within CTR AP. The main folder includes the unchanged Cortex Vortex music by arbee with the same permission. No broader permission is claimed.",
        tracks,
        f"SCA SHA-256: `{CORTEX_MUSIC_SHA256}`",
        section("## CTR ModSDK Retro-Fueled", "## CTR Native Expanded controls"),
        section("## Always Jumping trap", "## SDL3")]
    for track in (target / "assets/tracks").glob("*/*"):
        if track == target / CORTEX_MUSIC:
            check_cortex_music(track)
            continue
        if track.name != "track.ini" and hashlib.sha256(track.read_bytes()).hexdigest() not in tracks:
            raise ValueError(f"Unrecognized track in distribution: {track.name}")
    with (target / "THIRD_PARTY_NOTICES.md").open("a", encoding="utf-8", newline="\n") as out:
        out.write("\n\n" + "\n\n".join(extras) + "\n")
    expected = {name + ".txt" for name in LICENSES + (WINDOWS_LICENSES if platform == "windows" else ())}
    found = {path.name for path in licenses.iterdir() if path.stat().st_size}
    if found != expected:
        raise ValueError(f"License texts differ: missing {sorted(expected - found)}, extra {sorted(found - expected)}")
    shutil.copytree(licenses, target / "LICENSES-AP")
    write_credits(native, target)
    # Expanded packages its own intro first. Replace both cards in the AP kit.
    for page in ("presents", "copyright"):
        shutil.copyfile(native / f"tools/release/{page}-ap.png", target / f"resources/intro/{page}.png")


def write_credits(native, target):
    """Identify the lead of each project in the combined roll."""
    roll = target / "resources/credits/expanded.toml"
    base = roll.read_text(encoding="utf-8")
    base = base.replace('"Project Lead and Development"', '"CTR Expanded Lead and Development"')
    ap = (native / "tools/release/archipelago-credits.toml").read_text(encoding="utf-8")
    combined = ap.rstrip() + "\n\n" + base
    sections = tomllib.loads(combined)
    if sections.get("CTR Archipelago") != ["Randomizer design and development", "Appie"] or sections.get("CTR Expanded Lead and Development") != ["TheCodingBob"]:
        raise ValueError("Check the separate Archipelago and Expanded credits")
    for name in ("Icebound777", "Taor", "Cortex Vortex by Lockheart", "Cortex Vortex music by arbee", "Oxide podium win by Anzu"):
        if not any(name in entries for entries in sections.values()):
            raise ValueError(f"Missing credit {name}")
    for title, entries in tomllib.loads(ap).items():
        if not entries or any(len(line) > 34 or not line.isascii() or not line.isprintable()
                              or set(line).intersection("@[^*~") for line in [title, *entries]):
            raise ValueError(f"Invalid credits section {title}")
    roll.write_text(combined, encoding="utf-8", newline="\n")
