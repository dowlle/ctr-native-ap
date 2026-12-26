#!/usr/bin/env python3
"""Check a stripped CTR Expanded client without running it.

usage: check-expanded.py linux|windows VERSION EXE DEBUG [BUILD_DIRECTORY...]
"""
import importlib.util
from pathlib import Path
import re
import struct
import sys
import zlib

spec = importlib.util.spec_from_file_location('package_client', Path(__file__).with_name('package-client.py'))
base = importlib.util.module_from_spec(spec)
spec.loader.exec_module(base)

# The Expanded client has no relic calibration recorder.
MARKERS = [m for m in base.CONTRIBUTION_MARKERS if m != b'relic-calibration-v1.jsonl']
SYSTEM_DLLS = {'advapi32.dll', 'bcrypt.dll', 'cfgmgr32.dll', 'comdlg32.dll', 'crypt32.dll', 'dinput8.dll',
               'dwmapi.dll', 'gdi32.dll', 'hid.dll', 'imm32.dll', 'kernel32.dll', 'msvcrt.dll', 'ole32.dll',
               'oleaut32.dll', 'setupapi.dll', 'shell32.dll', 'shlwapi.dll', 'user32.dll', 'uuid.dll',
               'version.dll', 'winhttp.dll', 'winmm.dll', 'ws2_32.dll', 'api-ms-win-core-path-l1-1-0.dll'}


def check(platform, version, exe, debug, folders):
    data = exe.read_bytes()
    if re.search(r'\s\.debug_\S+', base.output('objdump', '-h', str(exe))):
        raise ValueError('Client still contains debug sections')
    if '.debug_info' not in base.output('objdump', '-h', str(debug)):
        raise ValueError('Sidecar has no debug information')
    if struct.pack('<I', zlib.crc32(debug.read_bytes())) not in data:
        raise ValueError('Debug link does not match the sidecar')
    if version.encode() not in data:
        raise ValueError(f'Client does not contain version {version}')
    for marker in MARKERS:
        if marker not in data:
            raise ValueError(f'Client misses {marker!r}')
    for folder in folders:
        for path in {folder, folder.replace('/', '\\')}:
            if path.encode() in data:
                raise ValueError('Client contains a build path')
    if platform == 'windows':
        pe = struct.unpack_from('<I', data, 0x3c)[0]
        if data[:2] != b'MZ' or data[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', data, pe + 4)[0] != 0x14c:
            raise ValueError('Expected a 32-bit Windows client')
        if struct.unpack_from('<H', data, pe + 24 + 70)[0] & 0x140 != 0x140:
            raise ValueError('Windows ASLR/NX flags missing')
        dlls = re.findall(r'DLL Name:\s*(\S+)', base.output('objdump', '-p', str(exe)))
        unknown = [d for d in dlls if d.lower() not in SYSTEM_DLLS]
        if not dlls or unknown:
            raise ValueError(f'Unexpected runtime DLL dependency: {unknown}')
        return f'PE32, {len(dlls)} system DLLs'
    if data[:6] != b'\x7fELF\x01\x01' or struct.unpack_from('<H', data, 18)[0] != 3:
        raise ValueError('Expected a 32-bit Linux client')
    versions = re.findall(r'\bGLIBC_(\d+(?:\.\d+)+)', base.output('readelf', '-V', str(exe)))
    highest = max(tuple(map(int, v.split('.'))) for v in versions)
    if highest > (2, 38):
        raise ValueError(f'glibc requirement exceeds 2.38: {highest}')
    dynamic = base.output('readelf', '-d', str(exe))
    if '(RPATH)' in dynamic or '(RUNPATH)' in dynamic:
        raise ValueError('Unexpected embedded runtime search path')
    return 'ELF32, glibc ' + '.'.join(map(str, highest))


if __name__ == '__main__':
    kind, wanted, client, sidecar = sys.argv[1:5]
    print('Expanded client ok:', check(kind, wanted, Path(client), Path(sidecar), sys.argv[5:]))
