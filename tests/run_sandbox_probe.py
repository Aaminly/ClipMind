#!/usr/bin/env python3
"""Run automated sandbox checks. Physical keys/paste and external MCP remain separate."""
import os
import pathlib
import subprocess
import sys

stage = pathlib.Path(sys.argv[1]).resolve()
bundle = stage / "ClipMind Sandbox.app"
diagnostics = stage / "Sandbox Diagnostics.app"
sentinel = stage / "outside-sentinel.txt"
if not sentinel.is_file():
    sys.exit("Missing external fixture: a nonexistent file cannot prove sandbox isolation")
subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name("sandbox_bundle_check.py")), str(bundle)], check=True)
subprocess.run(["codesign", "--verify", "--deep", "--strict", str(diagnostics)], check=True)
environment = dict(os.environ, QT_FORCE_STDERR_LOGGING="1", QT_QPA_PLATFORM="offscreen",
                   CLIPMIND_SANDBOX_SENTINEL=str(sentinel))
subprocess.run([str(diagnostics / "Contents/MacOS/SandboxProbe")], env=environment, check=True, timeout=220)
for theme in ([], ["--light"]):
    subprocess.run([str(bundle / "Contents/MacOS/ClipMind"), "--smoke-test", *theme],
                   env=environment, check=True, timeout=30)
print("PASS: automated sandbox checks only; this is not an App Store acceptance result")
