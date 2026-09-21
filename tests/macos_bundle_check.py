#!/usr/bin/env python3
"""Reject bundles whose arm64 executables/dependencies cannot load on macOS 15."""
import pathlib
import plistlib
import re
import subprocess
import sys

bundle = pathlib.Path(sys.argv[1]).resolve()
errors = []
if list(bundle.rglob('*.gguf')):
    errors.append('Release bundle must not contain model weights; download them on demand')
with (bundle / 'Contents/Info.plist').open('rb') as stream:
    info = plistlib.load(stream)
if info.get('LSMinimumSystemVersion') != '15.0':
    errors.append('Info.plist must declare LSMinimumSystemVersion=15.0')
for name in ('ClipMind', 'AIClipboardMCP', 'ClipMindLocalInference'):
    if not (bundle / 'Contents/MacOS' / name).is_file():
        errors.append(f'Missing executable: {name}')

count = 0
for path in sorted(bundle.rglob('*')):
    if path.is_symlink() or not path.is_file():
        continue
    with path.open('rb') as stream:
        magic = stream.read(4)
    if magic not in (b'\xcf\xfa\xed\xfe', b'\xce\xfa\xed\xfe',
                     b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf',
                     b'\xbe\xba\xfe\xca', b'\xbf\xba\xfe\xca'):
        continue
    count += 1
    label = str(path.relative_to(bundle))
    archs = subprocess.check_output(['lipo', '-archs', str(path)], text=True).split()
    if 'arm64' not in archs:
        errors.append(f'{label}: missing arm64 ({archs})')
        continue
    commands = subprocess.check_output(['otool', '-arch', 'arm64', '-l', str(path)], text=True)
    versions = re.findall(r'\bminos (\d+(?:\.\d+)*)', commands)
    versions += re.findall(r'cmd LC_VERSION_MIN_MACOSX\s+cmdsize \d+\s+version (\d+(?:\.\d+)*)', commands)
    if not versions or any(tuple(map(int, v.split('.'))) > (15, 0, 0) for v in versions):
        errors.append(f'{label}: minimum macOS {versions or "unknown"}')
    dependencies = re.findall(r'cmd LC_(?:LOAD_DYLIB|LOAD_WEAK_DYLIB|REEXPORT_DYLIB|LOAD_UPWARD_DYLIB)\s+cmdsize \d+\s+name (.*?) \(offset', commands)
    for dependency in dependencies:
        if dependency.startswith('/') and not dependency.startswith(('/System/Library/', '/usr/lib/')):
            errors.append(f'{label}: external dependency {dependency}')

if not count:
    errors.append('No Mach-O binaries found')
if errors:
    sys.exit('\n'.join(errors))
print(f'PASS: {count} Mach-O binaries support arm64/macOS 15.0; no external absolute dependencies')
