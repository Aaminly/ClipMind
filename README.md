<div align="center">
  <img src="assets/brand/clipmind-256.png" width="96" height="96" alt="ClipMind icon" />
  <h1>ClipMind</h1>
  <p><a href="README.zh-CN.md">简体中文</a> · <a href="#download">Download</a> · <a href="#clipmind-in-action">Screenshots</a> · <a href="#build-from-source">Build</a> · <a href="#support">Support</a></p>
</div>

ClipMind is an open-source clipboard manager for Mac inspired by [Paste](https://pasteapp.io/). Press **⌘⌥V** to open your clipboard history, find something you copied earlier, or save clips you reuse to a board.

## Download

**v0.1.0 · Apple Silicon preview, built for macOS 15.0 and later.**

[Download DMG](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-0.1-macOS15-arm64-online-models.dmg) · [DMG and licenses (ZIP)](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-Apple-Silicon.zip) · [Release notes and SHA-256](https://github.com/Aaminly/ClipMind/releases/tag/v0.1.0)

The app is ad-hoc signed and **not notarized by Apple**. Gatekeeper may show a warning the first time you open it. On an Apple Silicon Mac running macOS 27.3.1, it passed 17 automated tests. The packaged app passed offscreen launch, signature, and DMG checks. Hands-on checks on macOS 15.6.1 and 26, first launch through Gatekeeper, and pasting into another app after granting Accessibility access are pending.

Windows has an [experimental source build](#build-from-source) that still needs testing on a Windows machine.

The installer includes Qt 6.11.2 under LGPLv3. [License texts](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-NOTICES.txt) · [Corresponding source and relinking instructions](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-sources-and-licenses.zip)

**ClipMind source** · [ZIP](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.zip) · [tar.gz](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.tar.gz)

## ClipMind in action

Screenshots from v0.1.0 on a Mac, using demo clips.

### Clipboard history

![Text, an image, a link, a color swatch, and a code snippet in the clipboard panel](assets/screenshots/clipboard-history.png)

### Search

![Four clipboard records returned by a search for notes](assets/screenshots/clipboard-search.png)

### Favorites

![The Design Assets board showing saved images, colors, code, and notes](assets/screenshots/favorite-boards.png)

## Get started

1. Press **⌘⌥V** on Mac to open the panel. The default shortcut in the Windows build is **Ctrl+Alt+V**.
2. Click the magnifying glass to search or use the arrow keys to select a clip. Press **Space** to preview and **Enter** to paste. **Esc** clears an active search, then closes the panel on a second press.
3. Direct paste into another Mac app requires Accessibility access. You can also use **Copy** from the right-click menu, then paste in the other app.

The right-click menu also lets you edit text, paste as plain text, read text from images with OCR, and add clips to a board or paste queue. Use `.aiclip` files to import or export history.

## Local models and AI connections

Semantic search and wiki Q&A run on your Mac after you download the local models. The two models total about 2.47 GB.

If you configure a cloud service with a Chat Completions API, clicking Generate sends your prompt and the selected clips’ text, titles, and record IDs to that endpoint. MCP is off by default. With read-only access, a client can see undeleted text history and boards. You can also grant permission to create text clips.

## History and sync

History is stored in a local SQLite database by default, without app-level encryption. You can pause capture, exclude individual apps, or set how long to keep history.

On Mac, you can use iCloud Drive to sync supported clips, boards, and saved wiki pages. File references, credentials, indexes, and unsaved drafts stay on your device.

## Build from source

### macOS

Install the Xcode Command Line Tools. Run these commands from the repository root.

```sh
brew install cmake ninja uv
uvx --from aqtinstall aqt install-qt mac desktop 6.11.2 clang_64 \
  -O .cache/Qt --archives qtbase qtdeclarative qtsvg qttools qttranslations \
  -m qtimageformats qtshadertools
./scripts/build-macos.sh
```

The script runs the tests and puts a DMG containing the ad-hoc-signed app in `dist/`. If you already have the official Qt SDK, set `QT_ROOT` to its path.

### Windows (experimental)

Use an MSVC developer PowerShell with CMake, Ninja, and the Qt 6.8+ MSVC kit. Add Qt’s `bin` directory to `PATH`, set `CMAKE_PREFIX_PATH` to the Qt SDK, and run `./scripts/build-windows.ps1`. The output goes to `dist/windows/`.

See the [build and usage guide (Chinese)](docs/guide.zh-CN.md) for more about model downloads and MCP.

## License

ClipMind’s original code is under the [MIT License](LICENSE). See the [third-party notices](THIRD_PARTY_NOTICES.md) for dependency and model licenses and the source of the donation images.

## Support

| WeChat Pay | Alipay |
| :---: | :---: |
| <img src="assets/donate/wechat.jpg" width="168" alt="WeChat Pay donation QR code" /> | <img src="assets/donate/alipay.jpg" width="168" alt="Alipay donation QR code" /> |
