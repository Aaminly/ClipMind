#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
python3 "$project_dir/scripts/prepare-local-models.py"
cmake -S "$project_dir" -B "$project_dir/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$project_dir/build"
ctest --test-dir "$project_dir/build" --output-on-failure
mkdir -p "$project_dir/build/ClipMind.app/Contents/Resources/models"
cp "$project_dir/.cache/local-models/"*.gguf "$project_dir/.cache/local-models/"*.txt "$project_dir/.cache/local-models/local-models.json" "$project_dir/build/ClipMind.app/Contents/Resources/models/"
mkdir -p "$project_dir/dist"
# Only replace this script's generated bundle, never application data.
rm -rf "$project_dir/dist/ClipMind.app"
ditto "$project_dir/build/ClipMind.app" "$project_dir/dist/ClipMind.app"
qt_library_dir=$(qtpaths --query QT_INSTALL_LIBS)
qt_plugin_dir=$(qtpaths --query QT_INSTALL_PLUGINS)
# Ship the offscreen platform so the deployed bundle can test itself without a desktop.
mkdir -p "$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms"
cp "$qt_plugin_dir/platforms/libqoffscreen.dylib" "$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms/"
macdeployqt "$project_dir/dist/ClipMind.app" -qmldir="$project_dir/qml" -libpath="$qt_library_dir" -always-overwrite -no-codesign -executable="$project_dir/dist/ClipMind.app/Contents/MacOS/AIClipboardMCP" -executable="$project_dir/dist/ClipMind.app/Contents/MacOS/ClipMindLocalInference" -executable="$project_dir/dist/ClipMind.app/Contents/PlugIns/platforms/libqoffscreen.dylib"
codesign --force --deep --sign - "$project_dir/dist/ClipMind.app"
if ! DYLD_PRINT_LIBRARIES=1 QT_QPA_PLATFORM=offscreen "$project_dir/dist/ClipMind.app/Contents/MacOS/ClipMind" --smoke-test 2> "$project_dir/build/deployed-libraries.log"; then
    cat "$project_dir/build/deployed-libraries.log"
    exit 1
fi
if grep -E '/opt/homebrew/|/usr/local/|/Users/.*/\.cache/codex' "$project_dir/build/deployed-libraries.log"; then
    printf 'Deployment still loads libraries outside the bundle.\n' >&2
    exit 1
fi
codesign --verify --deep --strict "$project_dir/dist/ClipMind.app"
printf 'Built: %s\n' "$project_dir/dist/ClipMind.app"
