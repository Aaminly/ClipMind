#!/usr/bin/env python3
"""Check the isolated local sandbox probe, not App Store submission eligibility."""
import pathlib
import plistlib
import subprocess
import sys

bundle = pathlib.Path(sys.argv[1]).resolve()
info = plistlib.loads((bundle / "Contents/Info.plist").read_bytes())
errors = []
if info.get("CFBundleIdentifier") != "tools.ai.clipboard.sandboxprobe":
    errors.append("Probe must use its own bundle/container identity")
for name in ("ClipMind", "ClipMindLocalInference", "AIClipboardMCP", "SandboxProbe"):
    executable = bundle / "Contents/MacOS" / name
    if not executable.exists():
        errors.append(f"Missing {name}")
        continue
    result = subprocess.run(["codesign", "-d", "--entitlements", ":-", str(executable)], capture_output=True)
    entitlements = plistlib.loads(result.stdout) if result.stdout.strip() else {}
    if not entitlements.get("com.apple.security.app-sandbox"):
        errors.append(f"{name}: sandbox entitlement missing")
    if name == "ClipMindLocalInference" and entitlements != {
        "com.apple.security.app-sandbox": True, "com.apple.security.inherit": True
    }:
        errors.append(f"{name}: helper must inherit sandbox without extra permissions")
if errors:
    sys.exit("\n".join(errors))
subprocess.run(["codesign", "--verify", "--deep", "--strict", str(bundle)], check=True)
print("PASS: isolated probe identity, sandbox entitlements and bundle signature")
