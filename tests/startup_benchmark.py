#!/usr/bin/env python3
"""Benchmark process startup and reopen using a temporary copy of a history DB."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import statistics
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--app', type=Path, required=True, help='AIClipboard executable or .app')
parser.add_argument('--database', type=Path, required=True)
parser.add_argument('--settings', type=Path)
parser.add_argument('--runs', type=int, default=5)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
if not 1 <= args.runs <= 30:
    parser.error('--runs must be between 1 and 30')
binary = args.app / 'Contents/MacOS/AIClipboard' if args.app.suffix == '.app' else args.app
runs = []
with tempfile.TemporaryDirectory(prefix='aiclip-startup-') as temporary:
    directory = Path(temporary)
    with sqlite3.connect(args.database.resolve().as_uri() + '?mode=ro', uri=True) as source:
        with sqlite3.connect(directory / 'history.sqlite') as target:
            source.backup(target)
            records = target.execute('SELECT count(*) FROM clips WHERE deleted=0').fetchone()[0]
    if args.settings:
        shutil.copy2(args.settings, directory / 'settings.ini')
    env = dict(os.environ, AICLIPBOARD_PROFILE_DATA=str(directory))
    for _ in range(args.runs):
        process = subprocess.run([str(binary.resolve())], env=env, capture_output=True, text=True, timeout=30)
        log = process.stdout + process.stderr
        if process.returncode:
            raise RuntimeError(log)
        stages = {key: int(value) for key, value in re.findall(r'STARTUP (\w+) (\d+)', log)}
        if 'first_frame' not in stages or 'reopen_frame' not in stages:
            raise RuntimeError('Missing benchmark frames: ' + log)
        stages['reopen_ms'] = stages['reopen_frame'] - stages['reopen_begin']
        runs.append(stages)
report = {'records': records, 'runs': runs, 'median_ms': {
    key: statistics.median(run[key] for run in runs)
    for key in ('first_frame', 'visible_content_frame', 'reopen_ms') if all(key in run for run in runs)
}}
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report['median_ms']))
