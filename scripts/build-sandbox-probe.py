#!/usr/bin/env python3
"""Create an ad-hoc, isolated sandbox experiment. This is NOT a store release."""
import argparse
import pathlib
import plistlib
import shutil
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build-dir", type=pathlib.Path, default=root / "build")
parser.add_argument("--macdeployqt", default="macdeployqt")
args = parser.parse_args()
build = args.build_dir.resolve()
models = root / ".cache/local-models"
if not all((models / name).is_file() for name in ("embedding.gguf", "generation.gguf")):
    parser.error("Run scripts/prepare-local-models.py first; real model validation is required")
for path in (build / "ClipMind.app/Contents/MacOS/ClipMind", build / "sandbox_probe"):
    if not path.is_file():
        parser.error(f"Build AIClipboard and sandbox_probe first: missing {path}")
output = root / "build-sandbox"
output.mkdir(exist_ok=True)
stage = pathlib.Path(tempfile.mkdtemp(prefix="probe-", dir=output))
bundle = stage / "ClipMind Sandbox.app"
subprocess.run(["ditto", str(build / "ClipMind.app"), str(bundle)], check=True)
macos = bundle / "Contents/MacOS"
shutil.copy2(build / "sandbox_probe", macos / "SandboxProbe")
shutil.copytree(models, bundle / "Contents/Resources/models", dirs_exist_ok=True)
qtpaths = pathlib.Path(shutil.which(args.macdeployqt) or args.macdeployqt).resolve().with_name("qtpaths")
plugins = pathlib.Path(subprocess.check_output([str(qtpaths), "--query", "QT_INSTALL_PLUGINS"], text=True).strip())
platforms = bundle / "Contents/PlugIns/platforms"
platforms.mkdir(parents=True, exist_ok=True)
offscreen = platforms / "libqoffscreen.dylib"
shutil.copy2(plugins / "platforms/libqoffscreen.dylib", offscreen)
info_path = bundle / "Contents/Info.plist"
info_path.chmod(info_path.stat().st_mode | 0o200)
info = plistlib.loads(info_path.read_bytes())
info["CFBundleIdentifier"] = "tools.ai.clipboard.sandboxprobe"
info["CFBundleName"] = "ClipMind Sandbox"
info_path.write_bytes(plistlib.dumps(info))
subprocess.run([args.macdeployqt, str(bundle), f"-qmldir={root / 'qml'}", "-no-codesign", f"-executable={offscreen}",
                *[f"-executable={macos / name}" for name in
                  ("AIClipboardMCP", "ClipMindLocalInference", "SandboxProbe")]], check=True)

app_entitlements = stage / "app.entitlements"
app_entitlements.write_bytes(plistlib.dumps({
    "com.apple.security.app-sandbox": True,
    "com.apple.security.network.client": True,
    "com.apple.security.files.user-selected.read-write": True,
    "com.apple.security.files.bookmarks.app-scope": True,
}))
helper_entitlements = stage / "helper.entitlements"
helper_entitlements.write_bytes(plistlib.dumps({
    "com.apple.security.app-sandbox": True, "com.apple.security.inherit": True,
}))
mcp_entitlements = stage / "mcp.entitlements"
mcp_entitlements.write_bytes(plistlib.dumps({"com.apple.security.app-sandbox": True}))

def sign(path, entitlements=None, identifier=None):
    command = ["codesign", "--force", "--sign", "-"]
    if entitlements:
        command += ["--entitlements", str(entitlements)]
    if identifier:
        command += ["--identifier", identifier]
    subprocess.run(command + [str(path)], check=True, stdout=subprocess.DEVNULL)

# Sign nested code from the inside out; never add sandbox entitlements to libraries.
magic = (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf")
for path in sorted(bundle.rglob("*")):
    if path.is_symlink() or not path.is_file() or path.parent == macos:
        continue
    with path.open("rb") as stream:
        if stream.read(4) in magic:
            sign(path)
for path in sorted(bundle.rglob("*.framework"), key=lambda item: len(item.parts), reverse=True):
    if not path.is_symlink():
        sign(path)
sign(macos / "ClipMindLocalInference", helper_entitlements)
# External-client MCP launch is a separate sandbox identity, not a child of the app.
# Data sharing is intentionally not claimed to work until an App Group is configured.
sign(macos / "AIClipboardMCP", mcp_entitlements, "tools.ai.clipboard.sandboxprobe.mcp")
sign(macos / "SandboxProbe", app_entitlements, "tools.ai.clipboard.sandboxprobe")
sign(bundle, app_entitlements)
subprocess.run(["python3", str(root / "tests/sandbox_bundle_check.py"), str(bundle)], check=True)
diagnostics = stage / "Sandbox Diagnostics.app"
subprocess.run(["ditto", str(bundle), str(diagnostics)], check=True)
(diagnostics / "Contents/MacOS/ClipMind").unlink()
diagnostic_info = diagnostics / "Contents/Info.plist"
info["CFBundleExecutable"] = "SandboxProbe"
diagnostic_info.write_bytes(plistlib.dumps(info))
sign(diagnostics, app_entitlements)
subprocess.run(["codesign", "--verify", "--deep", "--strict", str(diagnostics)], check=True)
(stage / "outside-sentinel.txt").write_text("sandbox fixture; contains no user data\n")
print(f"Sandbox probe: {bundle}")
print(f"Diagnostic runner: {diagnostics}")
print("Local host only; ad-hoc signing and host Qt do not certify Mac App Store or macOS 15 compatibility.")
