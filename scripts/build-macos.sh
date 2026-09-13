#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cmake -S "$project_dir" -B "$project_dir/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$project_dir/build"
ctest --test-dir "$project_dir/build" --output-on-failure
mkdir -p "$project_dir/dist"
# Only replace this script's generated bundle, never application data.
rm -rf "$project_dir/dist/AIClipboard.app"
ditto "$project_dir/build/AIClipboard.app" "$project_dir/dist/AIClipboard.app"
qt_library_dir=$(qtpaths --query QT_INSTALL_LIBS)
qt_plugin_dir=$(qtpaths --query QT_INSTALL_PLUGINS)
# Ship the offscreen platform so the deployed bundle can test itself without a desktop.
mkdir -p "$project_dir/dist/AIClipboard.app/Contents/PlugIns/platforms"
cp "$qt_plugin_dir/platforms/libqoffscreen.dylib" "$project_dir/dist/AIClipboard.app/Contents/PlugIns/platforms/"
macdeployqt "$project_dir/dist/AIClipboard.app" -qmldir="$project_dir/qml" -libpath="$qt_library_dir" -always-overwrite -no-codesign -executable="$project_dir/dist/AIClipboard.app/Contents/MacOS/AIClipboardMCP" -executable="$project_dir/dist/AIClipboard.app/Contents/PlugIns/platforms/libqoffscreen.dylib"
codesign --force --deep --sign - "$project_dir/dist/AIClipboard.app"
if ! DYLD_PRINT_LIBRARIES=1 QT_QPA_PLATFORM=offscreen "$project_dir/dist/AIClipboard.app/Contents/MacOS/AIClipboard" --smoke-test 2> "$project_dir/build/deployed-libraries.log"; then
    cat "$project_dir/build/deployed-libraries.log"
    exit 1
fi
if grep -E '/opt/homebrew/|/usr/local/|/Users/.*/\.cache/codex' "$project_dir/build/deployed-libraries.log"; then
    printf 'Deployment still loads libraries outside the bundle.\n' >&2
    exit 1
fi
codesign --verify --deep --strict "$project_dir/dist/AIClipboard.app"
printf 'Built: %s\n' "$project_dir/dist/AIClipboard.app"
