#!/usr/bin/env python3
"""Assemble the player packages from the hosted Expanded clients and the paired apworld.

usage: package-expanded.py --clients DIR --apworld ctr.apworld --apworld-source CHECKOUT
                           --apworld-commit SHA --template YAML --out NEW_DIRECTORY [--cache DIR]
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

NATIVE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(NATIVE / 'tools/release'))
from expanded_package import (CORTEX_MUSIC, OXIDE_PODIUM, stage_cortex_music, stage_podium,
                              add_notices, check_distribution, refresh_bytecode)  # noqa: E402

TRACKS = {'Cortex Vortex': 'CVortex Arcade All', 'Cortex Vortex Relic': 'CVortex Relic'}
# Files a player or a build machine leaves behind, and disc content.
PRIVATE_NAMES = {'profile.ini', 'controls.ini', 'config.ini', 'errors.txt', '.env', '.git'}
PRIVATE_SUFFIXES = {'.cue', '.mcr', '.sav', '.apsave', '.key', '.sca', '.ctr', '.xa', '.bak'}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def files(folder):
    return {p.relative_to(folder).as_posix(): sha(p) for p in sorted(folder.rglob('*')) if p.is_file()}


def one(paths, what):
    paths = list(paths)
    if len(paths) != 1:
        raise ValueError(f'Expected one {what}, found {len(paths)}')
    return paths[0]


def write_archive(kit, target):
    """Same bytes for the same kit: sorted members, fixed owner and time."""
    paths = [kit, *sorted(kit.rglob('*'))]
    if target.suffix == '.zip':
        with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED) as archive:
            for path in paths:
                name = path.relative_to(kit.parent).as_posix()
                info = zipfile.ZipInfo(name + ('/' if path.is_dir() else ''), (2026, 1, 1, 0, 0, 0))
                info.external_attr = (0o40755 << 16 | 0x10) if path.is_dir() else 0o100644 << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                archive.writestr(info, b'' if path.is_dir() else path.read_bytes())
        return
    subprocess.run(['tar', '--owner=0', '--group=0', '--numeric-owner', '--sort=name', '--mtime=2026-01-01 00:00Z',
                    '-I', 'gzip -n', '-cf', str(target), kit.name], cwd=kit.parent, check=True)


def package(platform, args, version, work):
    windows = platform == 'windows'
    exe = 'crash_team_racing_expanded' + ('.exe' if windows else '')
    artifact = one(args.clients.glob(f'expanded-{platform}-x86-*'), f'{platform} client artifact')
    for line in (artifact / 'SHA256SUMS').read_text().splitlines():
        digest, name = line.split('  ', 1)
        if sha(artifact / name) != digest:
            raise ValueError(f'{name} differs from the hosted build')
    client = one(artifact.glob(f'ctr-expanded-ap-{version}-{platform}-x86-*'), f'{platform} client folder')
    kit = work / platform / f'ctr-archipelago-v{version}'
    shutil.copytree(client, kit)
    (kit / 'ENGINE.txt').unlink()

    subprocess.run([sys.executable, str(NATIVE / 'tools/solo/build-runtime.py'), '--platform', platform,
                    '--apworld', str(args.apworld), '--apworld-source', str(args.apworld_source),
                    '--apworld-commit', args.apworld_commit, '--out', str(kit / 'solo-runtime'),
                    '--cache', str(args.cache)], check=True, stdout=subprocess.DEVNULL)
    refresh_bytecode(kit / 'solo-runtime')
    shutil.copyfile(args.apworld, kit / 'ctr.apworld')
    for folder, name in TRACKS.items():
        # track.ini holds the title, the author and the relic times.
        shutil.copytree(NATIVE / 'expanded/package/tracks' / folder, kit / 'assets/tracks' / folder)
        for suffix in ('.lev', '.vrm'):
            shutil.copyfile(NATIVE / 'assets/tracks/cortex-vortex' / (name + suffix),
                            kit / 'assets/tracks' / folder / ('track' + suffix))
    stage_cortex_music(NATIVE, kit)
    stage_podium(NATIVE, kit)
    (kit / 'assets/ROMS').mkdir()
    newline = '\r\n' if windows else '\n'
    for name in ('README.txt', 'TESTING.txt'):
        text = (NATIVE / 'expanded/package' / name).read_text(encoding='utf-8')
        if text.splitlines()[0] != f'CTR Archipelago {version}':
            raise ValueError(f'expanded/package/{name} is not written for {version}')
        (kit / name).write_text(text, encoding='utf-8', newline=newline)
    shutil.copytree(NATIVE / 'expanded/package/Examples', kit / 'Examples')
    for example in (kit / 'Examples').iterdir():
        if f'CTR Archipelago {version}.' not in example.read_text(encoding='utf-8').splitlines()[0]:
            raise ValueError(f'{example.name} is not written for {version}')
    if windows:
        with (kit / 'assets/tools/README.txt').open('a', encoding='utf-8', newline='') as out:
            out.write('\nLocal patch import on Windows may need the x86 Microsoft Visual C++ v14 runtime.\n')
    add_notices(NATIVE, kit, platform, artifact / 'LICENSES-AP')

    # Artifacts lose their file modes. Set all of them here.
    programs = {exe} if windows else {exe, 'assets/tools/xdelta3', 'solo-runtime/python/bin/python3.12'}
    names = set()
    for path in sorted(kit.rglob('*')):
        rel = path.relative_to(kit).as_posix()
        if path.is_symlink() or rel.lower() in names:
            raise ValueError(f'Link or duplicate name in package: {rel}')
        names.add(rel.lower())
        pinned = rel in OXIDE_PODIUM or rel == CORTEX_MUSIC
        if path.name.lower() in PRIVATE_NAMES or (path.suffix.lower() in PRIVATE_SUFFIXES and not pinned) or len(rel) >= 200:
            raise ValueError(f'Unexpected file in package: {rel}')
        if path.suffix.lower() == '.bin' and path.stat().st_size >= 1_000_000:
            raise ValueError(f'Disc image in package: {rel}')
        path.chmod(0o755 if path.is_dir() or rel in programs else 0o644)
    kit.chmod(0o755)
    if not programs <= set(files(kit)):
        raise ValueError(f'{platform} package misses a program')
    check_distribution(kit, [Path(args.build_root)] if args.build_root else [])
    (kit / 'CONTENT.sha256').write_text(''.join(f'{digest}  {name}\n' for name, digest in files(kit).items()),
                                        newline='\n')

    target = args.out / f'{kit.name}-{platform}-x86{".zip" if windows else ".tar.gz"}'
    write_archive(kit, target)
    extracted = work / platform / 'extracted'
    if windows:
        zipfile.ZipFile(target).extractall(extracted)
    else:
        with tarfile.open(target) as archive:
            archive.extractall(extracted, filter='data')
        for name in programs:
            if not os.access(extracted / kit.name / name, os.X_OK):
                raise ValueError(f'{name} is not executable in the archive')
    if files(extracted / kit.name) != files(kit) or not (extracted / kit.name / 'assets/ROMS').is_dir():
        raise ValueError(f'{target.name} does not extract to the assembled package')
    shutil.copyfile(artifact / f'{exe}.debug', args.out / f'ctr_native_ap{".exe" if windows else ""}.debug')
    print(f'{target.name}: {len(files(kit))} files')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('clients', 'apworld', 'apworld-source', 'template', 'out'):
        parser.add_argument('--' + name, type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument('--apworld-commit', required=True)
    parser.add_argument('--cache', type=lambda p: Path(p).resolve(), default=Path(tempfile.gettempdir()) / 'ctr-solo-runtime-cache')
    parser.add_argument('--build-root', help='extra absolute folder that must not appear in the package')
    args = parser.parse_args()
    version = re.search(r'^#define CTR_AP_VERSION "v(.+)"$', (NATIVE / 'ap/ap_version.h').read_text(), re.M)[1]
    with zipfile.ZipFile(args.apworld) as world:
        found = re.search(rb'^BUILD_VERSION = "(.+)"$', world.read('ctr/version.py'), re.M)[1].decode()
    if found != version:
        raise ValueError(f'The client is {version}, the apworld is {found}')
    args.out.mkdir()
    shutil.copyfile(args.apworld, args.out / 'ctr.apworld')
    shutil.copyfile(args.template, args.out / 'Crash.Team.Racing.yaml')
    with tempfile.TemporaryDirectory() as tmp:
        for platform in ('linux', 'windows'):
            package(platform, args, version, Path(tmp))
    for path in sorted(args.out.iterdir()):
        digest = sha(path)
        print(digest, path.name)
        if path.suffix != '.yaml':
            Path(f'{path}.sha256').write_text(f'{digest}  {path.name}\n', newline='\n')


if __name__ == '__main__':
    main()
