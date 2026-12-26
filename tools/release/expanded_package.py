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
        if path.is_file():
            check(path.read_bytes(), path.name)
            if path.suffix in ('.apworld', '.zip'):
                with zipfile.ZipFile(path) as archive:
                    for m in archive.namelist():
                        check(archive.read(m), m)
    notices = (root/'THIRD_PARTY_NOTICES.md').read_text()
    for entry in ("Lockheart", "JurnthReinal", "MMRecompRando", "apclientpp", "WebSocket++"):
        if entry not in notices:
            raise ValueError(f"Missing credit {entry}")


def add_notices(src, target, platform):
    notices=(src/"native/THIRD_PARTY_NOTICES.md").read_text()
    def section(start,end):
        return notices[notices.index(start):notices.index(end)].strip()
    extras=[
    '## CTR Archipelago for Expanded',
    'The AP client uses the networking libraries listed below. Notices for tomlc17, apclientpp, wswrap, Asio, nlohmann/json, OpenSSL and zlib are in LICENSES-AP. The separate Play Solo runtime lists its components in solo-runtime/RUNTIME.txt and includes their licenses under solo-runtime/LICENSES.',
    section('### apclientpp','### valijson'),
    section('## Archipelago Logo Marker','Box Author Mode')+'\n\n'+section('The Archipelago logo itself','## AP Box Texture'),
    section('## AP Box Texture','## Cortex Vortex track'),
    '## Cortex Vortex by Lockheart',
    'The two track folders under assets/tracks contain Lockheart’s unchanged Project Saphi 1.1.5 Arcade All and 1.1.6 Relic LEV and VRM files for CTR AP. The author permitted their distribution for the N. Oxide Final Challenge and randomized track use within CTR AP. No music file is included. No broader permission is claimed.',
    section('1.1.5 LEV SHA-256','SCA SHA-256'),
    section('## CTR ModSDK Retro-Fueled','## CTR Native Expanded controls'),
    section('## Always Jumping trap','## SDL3')]
    for tr in (target/'assets/tracks').glob('*/*'):
        if hashlib.sha256(tr.read_bytes()).hexdigest() not in extras[7]:
            raise ValueError(f'Unrecognized track in distribution: {tr.name}')
    with (target/'THIRD_PARTY_NOTICES.md').open('a') as out:
        out.write('\n\n'+'\n\n'.join(extras)+'\n')
    dest=target/'LICENSES-AP'
    dest.mkdir()
    for name,source in {'apclientpp':'native/ap/vendor/apclientpp/LICENSE','wswrap':'native/ap/vendor/wswrap/LICENSE',
        'asio':'native/ap/vendor/asio/LICENSE_1_0.txt','json':'native/ap/vendor/json/LICENSE.MIT',
        'tomlc17':'engine/externals/tomlc17/LICENSE','archipelago-icon':'native/tools/apbox-texture/LICENSE-archipelago-icon.txt',
        'openssl':'/usr/share/doc/libssl3t64/copyright','apache-2.0':'/usr/share/common-licenses/Apache-2.0',
        'zlib':'/usr/share/doc/zlib1g/copyright'}.items():
        if platform == "windows" and name in ("openssl", "zlib"):
            continue  # The MinGW packager supplies these from the Windows toolchain.
        shutil.copyfile(src/source,dest/(name+'.txt'))
    write_credits(src, target)
    # Expanded stages its own intro first. Replace both cards in the AP kit.
    for page in ("presents", "copyright"):
        shutil.copyfile(src / f"native/tools/release/{page}-ap.png",
                        target / f"resources/intro/{page}.png")


def write_credits(src, target):
    """Identify the lead of each project in the combined roll."""
    base = (src / "engine/resources/credits/expanded.toml").read_text(encoding="utf-8")
    base = base.replace('"Project Lead and Development"', '"CTR Expanded Lead and Development"')
    ap = (src / "native/tools/release/archipelago-credits.toml").read_text(encoding="utf-8")
    combined = ap.rstrip() + "\n\n" + base
    sections = tomllib.loads(combined)
    if sections.get("CTR Archipelago") != ["Randomizer design and development", "Appie"] or sections.get("CTR Expanded Lead and Development") != ["TheCodingBob"]:
        raise ValueError("Check the separate Archipelago and Expanded credits")
    for name in ("Icebound777", "Taor", "Cortex Vortex by Lockheart"):
        if not any(name in entries for entries in sections.values()):
            raise ValueError(f"Missing credit {name}")
    for title, entries in tomllib.loads(ap).items():
        if not entries or any(len(line) > 34 or not line.isascii() or not line.isprintable()
                              or set(line).intersection("@[^*~") for line in [title, *entries]):
            raise ValueError(f"Invalid credits section {title}")
    (target / "resources/credits/expanded.toml").write_text(combined, encoding="utf-8")
