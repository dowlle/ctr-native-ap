#!/usr/bin/env python3
"""Verify native artifacts without executing them; package exact build bytes."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile
import zlib


AUTHORING_NOTICE = (
    'BOX AUTHORING BUILD. For placing extra item boxes only.\n'
    'It does not connect to Archipelago. Do not play seeds with it.\n'
    'Unzip it into its own folder, never into your normal CTR Archipelago folder.\n'
    'Read HELP-PLACE-BOXES.md for the steps.\n')

AUTHORING_CLIENT_NOTICE = (
    'AUTHORING CLIENT. Custom tracks, Box Author Mode and the AI lap recorder.\n'
    'It does not connect to Archipelago. Do not play seeds with it.\n'
    'Unzip it into its own folder. Read CUSTOM-TRACKS.md for how it works.\n')


def output(*args):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require_version_resource(pe):
    """Require a nonempty RT_VERSION (16) in a PE32 executable's resource tree."""
    try:
        pe_header = struct.unpack_from('<I', pe, 0x3c)[0]
        sections = struct.unpack_from('<H', pe, pe_header + 6)[0]
        optional_size = struct.unpack_from('<H', pe, pe_header + 20)[0]
        resource_rva = struct.unpack_from('<I', pe, pe_header + 24 + 96 + 16)[0]
        if not resource_rva:
            raise ValueError('Windows client has no VERSIONINFO resource')

        def file_offset(rva):
            for i in range(sections):
                section = pe_header + 24 + optional_size + 40 * i
                virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from('<IIII', pe, section + 8)
                if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
                    offset = raw_offset + rva - virtual_address
                    if offset >= len(pe):
                        break
                    return offset
            raise ValueError('Windows resource RVA is outside the executable')

        base = file_offset(resource_rva)

        def entries(relative):
            directory = base + relative
            named, numbered = struct.unpack_from('<HH', pe, directory + 12)
            if named + numbered > 1024:
                raise ValueError('Windows resource directory is malformed')
            return [struct.unpack_from('<II', pe, directory + 16 + 8 * i)
                    for i in range(named + numbered)]

        for resource_type, child in entries(0):
            if resource_type != 16 or not child & 0x80000000:
                continue
            for _, language_dir in entries(child & 0x7fffffff):
                if not language_dir & 0x80000000:
                    continue
                for _, data_entry in entries(language_dir & 0x7fffffff):
                    if data_entry & 0x80000000:
                        continue
                    data_rva, size = struct.unpack_from('<II', pe, base + data_entry)
                    if size and file_offset(data_rva) + size <= len(pe):
                        return
    except (struct.error, IndexError) as error:
        raise ValueError('Windows resource directory is malformed') from error
    raise ValueError('Windows client has no VERSIONINFO resource')


INTERNAL_TITLE_MARKER = b' | Internal'


def require_release_title(binary):
    """A CI release build must not carry the dev-only window title suffix."""
    if INTERNAL_TITLE_MARKER in binary:
        raise ValueError('Release build window title still contains the Internal dev marker')


# Catch a player build that silently dropped either recorder or transport.
# The separate consent files are created only after the player opts in.
CONTRIBUTION_MARKERS = (
    b'ctr-ai-consent-v1.dat', b'ctr-relic-consent-v1.dat',
    b'/api/ctr/lap-uploads/v1', b'/api/ctr/relic-uploads/v1',
    b'relic-calibration-v1.jsonl',
)


def require_contribution_variant(binary, variant):
    for marker in CONTRIBUTION_MARKERS:
        if (marker in binary) != (variant == 'ap'):
            raise ValueError(f'Unexpected contribution build for {variant}: {marker!r}')


def require_no_character_models(root, binary):
    looks = root / 'assets' / 'looks'
    if looks.is_symlink() or any(file.is_file() or file.is_symlink() for file in looks.rglob('*')):
        raise ValueError('Client package contains files under assets/looks/')
    # Header signature of the previously embedded model, independent of the
    # symbol table and of the model's former file hash.
    old_model_header = bytes.fromhex(
        '503d0000 66616b65 00000000 00000000 00000000 ffff0100 18000000 66616b65 5f686900')
    if old_model_header in binary:
        raise ValueError('Client executable contains the previously embedded character model')


def verify(platform, exe, variant):
    debug = Path(str(exe) + '.debug')
    if not exe.is_file() or not debug.is_file():
        raise ValueError('Missing executable or exact debug sidecar')
    sections = output('objdump', '-h', str(exe))
    if re.search(r'\s\.debug_\S+', sections):
        raise ValueError('Shipped executable still contains debug sections')
    if '.debug_info' not in output('objdump', '-h', str(debug)):
        raise ValueError('Sidecar has no DWARF debug information')
    with tempfile.TemporaryDirectory() as tmp:
        section = Path(tmp) / 'debuglink'
        # A scratch output prevents objcopy from modifying the gated binary.
        subprocess.run(['objcopy', '--dump-section', f'.gnu_debuglink={section}',
                        str(exe), str(Path(tmp) / 'copy')], check=True)
        data = section.read_bytes()
    end = data.index(b'\0')
    crc_at = (end + 1 + 3) & ~3
    if data[:end].decode() != debug.name or len(data) != crc_at + 4:
        raise ValueError('Debuglink name/size mismatch')
    if struct.unpack_from('<I', data, crc_at)[0] != zlib.crc32(debug.read_bytes()):
        raise ValueError('Debuglink CRC does not match the exact sidecar')
    binary = exe.read_bytes()
    require_release_title(binary)
    require_contribution_variant(binary, variant)
    result = {}
    if platform == 'windows':
        pe = exe.read_bytes()
        if pe[:2] != b'MZ':
            raise ValueError('Not a Windows executable')
        offset = struct.unpack_from('<I', pe, 0x3c)[0]
        if pe[offset:offset + 4] != b'PE\0\0' or struct.unpack_from('<H', pe, offset + 4)[0] != 0x14c:
            raise ValueError('Expected PE32 i386 client')
        if struct.unpack_from('<H', pe, offset + 24)[0] != 0x10b:
            raise ValueError('Expected PE32 optional header')
        flags = struct.unpack_from('<H', pe, offset + 24 + 70)[0]
        if flags & 0x140 != 0x140:
            raise ValueError('Windows ASLR/NX flags missing')
        if variant == 'ap':
            require_version_resource(pe)
        imports = re.findall(r'DLL Name:\s*(\S+)', output('objdump', '-p', str(exe)))
        system = {'advapi32.dll', 'bcrypt.dll', 'cfgmgr32.dll', 'crypt32.dll',
                  'dinput8.dll', 'dwmapi.dll', 'gdi32.dll', 'hid.dll', 'imm32.dll',
                  'kernel32.dll', 'msvcrt.dll', 'ole32.dll', 'oleaut32.dll',
                  'setupapi.dll', 'shell32.dll', 'shlwapi.dll', 'user32.dll',
                  'uuid.dll', 'version.dll', 'winhttp.dll', 'winmm.dll', 'ws2_32.dll'}
        if not imports or any(name.lower() not in system for name in imports):
            raise ValueError(f'Unexpected runtime DLL dependency: {imports}')
        result['imported_dlls'] = imports
        result['aslr_nx'] = True
    else:
        elf = exe.read_bytes()[:20]
        if elf[:6] != b'\x7fELF\x01\x01' or struct.unpack_from('<H', elf, 18)[0] != 3:
            raise ValueError('Expected little-endian ELF32 i386 client')
        versions = re.findall(r'\bGLIBC_(\d+(?:\.\d+)+)', output('readelf', '-V', str(exe)))
        highest = max((tuple(map(int, v.split('.'))) for v in versions), default=(0,))
        if highest > (2, 38):
            raise ValueError(f'glibc requirement exceeds 2.38: {highest}')
        dynamic = output('readelf', '-d', str(exe))
        if '(RPATH)' in dynamic or '(RUNPATH)' in dynamic:
            raise ValueError('Unexpected embedded runtime search path')
        stack = next((s for s in output('readelf', '-W', '-l', str(exe)).splitlines() if 'GNU_STACK' in s), '')
        if not stack or re.search(r'\bRWE\b', stack):
            raise ValueError('Missing or executable GNU_STACK')
        result['maximum_glibc'] = '.'.join(map(str, highest))
        result['needed_libraries'] = re.findall(r'\(NEEDED\).*\[(.*?)\]', dynamic)
    return result


def main():
    platform, variant, executable, destination = sys.argv[1:]
    if platform not in ('windows', 'linux') or variant not in ('ap', 'vanilla', 'authoring', 'authoring-client'):
        raise ValueError('Invalid platform/configuration')
    exe, out = Path(executable), Path(destination)
    checks = verify(platform, exe, variant)
    commit = output('git', 'rev-parse', 'HEAD').strip()
    if output('git', 'diff', '--name-only', 'HEAD').strip():
        raise ValueError('Tracked source differs from the recorded commit')
    label = 'ap-authoring' if variant == 'authoring' else variant
    name = f'ctr-{label}-{platform}-x86-{commit[:12]}'
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary) / name
        root.mkdir()
        shutil.copy2(exe, root / exe.name)
        # The box authoring download never connects to a room, so it carries the
        # placement guide instead of the connection example.
        # default_controls.ini is the commented controls.ini template for the
        # Options -> Controls page, which every variant has.
        companions = ('LICENSE', 'THIRD_PARTY_NOTICES.md', 'SETUP.md', 'default_controls.ini')
        companions += ('ap-config.example.txt',) if variant in ('ap', 'vanilla') else ()
        for file in companions:
            shutil.copy2(file, root / file)
        if variant in ('ap', 'authoring', 'authoring-client'):
            # The xdelta importer (player client and Track Manager) vendors
            # xdelta3 (Apache 2.0) and utf8proc (MIT, Unicode data license).
            shutil.copy2('vendor/xdelta3/LICENSE', root / 'LICENSE-xdelta3.txt')
            shutil.copy2('vendor/utf8proc/LICENSE.md', root / 'LICENSE-utf8proc.md')
        if variant == 'authoring':
            shutil.copy2('docs/HELP_PLACE_BOXES.md', root / 'HELP-PLACE-BOXES.md')
        if variant == 'authoring-client':
            shutil.copy2('docs/CUSTOM_TRACKS.md', root / 'CUSTOM-TRACKS.md')
        shutil.copy2('tools/extract-assets/extract_assets.py', root / 'extract_assets.py')
        if variant in ('ap', 'authoring'):
            shutil.copytree(Path('assets/track_fill'), root / 'assets' / 'track_fill')
            cortex = root / 'assets' / 'tracks' / 'cortex-vortex'
            cortex.mkdir(parents=True)
            # A merged mode build (CV1): the main pair (Saphi 1.1.5), its music,
            # and the relic pair (Saphi 1.1.6) served only in a Relic Race.
            pins = {'CVortex Arcade All.lev': 'cabeba054ad1416a67ab2af2dcaad46e8ded71213319035750377b244fd9aa1a',
                    'CVortex Arcade All.vrm': 'a81cb4aa483d884b4d6b616bb12e0e8778439c1f4075d79b3807682a19dbe914',
                    'CVortex Relic.lev': '08afeda329194b737014f29324d0930bafbd0b940d02e72b29b37b0e9cded911',
                    'CVortex Relic.vrm': '9e15a816e547b8a3b3d913a1767d58b1866e9b9d643f11cd3411381da6255500'}
            for file in (*pins, 'CVortex Arcade All.sca'):
                source = Path('assets/tracks/cortex-vortex') / file
                shutil.copy2(source, cortex / file)
            for file, pin in pins.items():
                if digest(cortex / file) != pin:
                    raise ValueError(f'Bundled Cortex Vortex {file} hash mismatch')
            if digest(cortex / 'CVortex Arcade All.sca') != 'ddde81cf1be8042400c717edeeded0d8727e3bb8ba24f0100201708372ef8b1c':
                raise ValueError('Bundled Cortex Vortex music hash mismatch')
        for file in (('support-bundle.bat', 'support-bundle.ps1') if platform == 'windows' else ('support-bundle.sh',)):
            shutil.copy2(file, root / file)
        (root / 'versions.txt').write_text(output('bash', 'tools/release-versions.sh'))
        evidence = {'source_commit': commit, 'platform': platform, 'variant': variant,
                    'custom_tracks': variant in ('ap', 'authoring', 'authoring-client'),
                    'authoring': variant == 'authoring',
                    'authoring_client': variant == 'authoring-client',
                    'executable_sha256': digest(exe), 'debug_sha256': digest(Path(str(exe) + '.debug')),
                    'vendor_lock_sha256': digest(Path('ap/vendor/versions.lock')),
                    'checks': checks, 'compiler': output('gcc', '--version').splitlines()[0],
                    'cmake': output('cmake', '--version').splitlines()[0],
                    'run_id': os.environ.get('GITHUB_RUN_ID'),
                    'run_attempt': os.environ.get('GITHUB_RUN_ATTEMPT'),
                    'workflow_sha': os.environ.get('GITHUB_WORKFLOW_SHA')}
        evidence['installed_packages'] = output('pacman', '-Q') if platform == 'windows' else output('dpkg-query', '-W')
        (root / 'BUILD.json').write_text(json.dumps(evidence, indent=2) + '\n')
        (root / 'BUILD-NOTICE.txt').write_text(
            'CI build artifact, not a complete tested release. The AP variant includes only the credited Cortex Vortex track pair.\n'
            'No extracted retail game assets are included.\n'
            'Use the matching ctr.apworld from the reviewed release pair.\n'
            'No gameplay acceptance or antivirus clearance is implied.\n')
        if variant == 'authoring':
            (root / 'AUTHORING-BUILD.txt').write_text(AUTHORING_NOTICE)
        if variant == 'authoring-client':
            (root / 'AUTHORING-CLIENT.txt').write_text(AUTHORING_CLIENT_NOTICE)
        require_no_character_models(root, (root / exe.name).read_bytes())
        archive = out / (name + ('.zip' if platform == 'windows' else '.tar.gz'))
        if platform == 'windows':
            with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as bundle:
                for file in sorted(path for path in root.rglob('*') if path.is_file()):
                    bundle.write(file, f'{name}/{file.relative_to(root).as_posix()}')
        else:
            with tarfile.open(archive, 'w:gz') as bundle:
                bundle.add(root, arcname=name)
    sidecar = out / f'{exe.name}.debug'
    shutil.copy2(str(exe) + '.debug', sidecar)
    for file in (archive, sidecar):
        Path(str(file) + '.sha256').write_text(f'{digest(file)}  {file.name}\n')
    print(json.dumps({key: value for key, value in evidence.items()
                      if key != 'installed_packages'}, indent=2))


if __name__ == '__main__':
    main()
