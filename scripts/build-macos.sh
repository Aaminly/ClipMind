#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
qt_root=${QT_ROOT:-"$project_dir/.cache/Qt/6.11.2/macos"}
build_dir="$project_dir/build-macos-arm64"
if [ ! -x "$qt_root/bin/macdeployqt" ]; then
    printf 'Install the official Qt SDK as documented in README.md, or set QT_ROOT.\n' >&2
    exit 1
fi
python3 "$project_dir/scripts/prepare-local-models.py"
cmake -S "$project_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_PREFIX_PATH="$qt_root" -DQt6_DIR="$qt_root/lib/cmake/Qt6" \
    -DQT_ADDITIONAL_PACKAGES_PREFIX_PATH="$qt_root"
cmake --build "$build_dir" --parallel 4
ctest --test-dir "$build_dir" --output-on-failure
mkdir -p "$build_dir/ClipMind.app/Contents/Resources/models"
cp "$project_dir/.cache/local-models/"*.gguf "$project_dir/.cache/local-models/"*.txt "$project_dir/.cache/local-models/local-models.json" "$build_dir/ClipMind.app/Contents/Resources/models/"
mkdir -p "$project_dir/dist"
# Only replace this script's generated bundle, never application data.
rm -rf "$project_dir/dist/ClipMind.app"
ditto "$build_dir/ClipMind.app" "$project_dir/dist/ClipMind.app"
qt_library_dir=$("$qt_root/bin/qtpaths" --query QT_INSTALL_LIBS)
qt_plugin_dir=$("$qt_root/bin/qtpaths" --query QT_INSTALL_PLUGINS)
# Ship the offscreen platform so the deployed bundle can test itself without a desktop.
mkdir -p "$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms"
cp "$qt_plugin_dir/platforms/libqoffscreen.dylib" "$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms/"
"$qt_root/bin/macdeployqt" "$project_dir/dist/ClipMind.app" -qmldir="$project_dir/qml" -libpath="$qt_library_dir" -always-overwrite -no-codesign -executable="$project_dir/dist/ClipMind.app/Contents/MacOS/AIClipboardMCP" -executable="$project_dir/dist/ClipMind.app/Contents/MacOS/ClipMindLocalInference" -executable="$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms/libqoffscreen.dylib"
python3 "$project_dir/tests/macos_bundle_check.py" "$project_dir/dist/ClipMind.app"
codesign --force --deep --sign - "$project_dir/dist/ClipMind.app"
if ! DYLD_PRINT_LIBRARIES=1 QT_QPA_PLATFORM=offscreen "$project_dir/dist/ClipMind.app/Contents/MacOS/ClipMind" --smoke-test 2> "$build_dir/deployed-libraries.log"; then
    cat "$build_dir/deployed-libraries.log"
    exit 1
fi
if grep -E '/opt/homebrew/|/usr/local/|/Users/' "$build_dir/deployed-libraries.log" | grep -vF "$project_dir/dist/ClipMind.app/"; then
    printf 'Deployment still loads libraries outside the bundle.\n' >&2
    exit 1
fi
codesign --verify --deep --strict "$project_dir/dist/ClipMind.app"
dmg_stage="$build_dir/dmg-stage"
rm -rf "$dmg_stage"
mkdir -p "$dmg_stage"
ditto "$project_dir/dist/ClipMind.app" "$dmg_stage/ClipMind.app"
ln -s /Applications "$dmg_stage/Applications"
dmg="$project_dir/dist/ClipMind-0.1-macOS15-arm64.dmg"
hdiutil create -volname ClipMind -srcfolder "$dmg_stage" -format UDZO -ov "$dmg"
hdiutil verify "$dmg"
printf 'Built: %s\n' "$dmg"
