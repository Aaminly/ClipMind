<div align="center">
  <img src="assets/brand/clipmind-256.png" width="96" height="96" alt="ClipMind icon" />
  <h1>ClipMind</h1>
  <p><strong>Find what you copied. Put it back to work.</strong></p>
  <p>An open-source clipboard manager for macOS with local clipboard history and optional AI.</p>
  <p><a href="README.zh-CN.md">简体中文</a> · <a href="#download">Download</a> · <a href="#build-from-source">Build</a> · <a href="#support">Support</a></p>
</div>

Looking for an open-source Paste alternative for Mac? ClipMind’s visual clipboard history, quick paste, and snippet boards are inspired by [Paste](https://pasteapp.io/).

## Download

**v0.1.0 · Apple Silicon preview**

[**Download the macOS DMG**](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-0.1-macOS15-arm64-online-models.dmg) · [ZIP with the DMG and license notices](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-Apple-Silicon.zip) · [Release notes and SHA-256](https://github.com/Aaminly/ClipMind/releases/tag/v0.1.0)

- **Signing.** The app is ad-hoc signed and **not notarized by Apple**. macOS may show a Gatekeeper warning.
- **Validation.** On an Apple Silicon Mac running macOS 27.3.1, all 17 CTest targets passed, including the two offscreen UI smoke tests, and the packaged app passed its offscreen smoke test, signature verification, and DMG integrity check. macOS 15.0+ is the build target. Hands-on checks on macOS 15.6.1 and 26, first launch through Gatekeeper, and direct paste into another app after granting Accessibility remain unverified for this package.
- **Windows.** The installer is deferred. [Build with Qt and MSVC](#build-from-source) for experimental use.

This package uses Qt 6.11.2 under LGPLv3. [Notices and full license texts](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-NOTICES.txt) · [Corresponding source and relinking instructions](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-sources-and-licenses.zip).

**ClipMind source** · [ZIP](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.zip) · [tar.gz](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.tar.gz)

## ClipMind in action

Captured on a Mac running ClipMind v0.1.0 with demo data.

### Clipboard history

Browse recent text, links, images, colors, and code in the clipboard panel.

![ClipMind on macOS showing its clipboard history with a note, image, link, color swatch, and code snippet](assets/screenshots/clipboard-history.png)

### Search

Type a keyword to narrow the history to matching clips.

![ClipMind filtering clipboard history with the search term notes](assets/screenshots/clipboard-search.png)

### Favorites

Keep frequently reused clips in named, color-coded boards. The Design Assets board is selected here.

![The Design Assets favorites board selected in ClipMind, showing its saved clips](assets/screenshots/favorite-boards.png)

## Get started

1. Open ClipMind and press **⌘⌥V** on macOS or **Ctrl+Alt+V** on Windows to show the clipboard panel.
2. Search your history or browse with the arrow keys. Press **Space** to preview, **Enter** to paste, or **Esc** to close.
3. To paste directly into another app on macOS, grant ClipMind Accessibility access when prompted. The context menu also lets you copy a record back to the system clipboard.

## What you can do

- **Recover recent copies.** Browse text, links, images, and file references. Edit text, paste as plain text, and run OCR on images.
- **Keep reusable snippets handy.** Use named boards, queue clips for sequential paste, and exchange history through `.aiclip` archives.
- **Search by meaning.** Download a local embedding model to add semantic results to keyword search.
- **Build a personal wiki.** Save selected clips as sources, review drafts, and search or ask questions about your pages with local models.
- **Connect your AI tools.** Configure a compatible Chat Completions endpoint or explicitly grant a local MCP client clipboard access.

## Your data

- Clipboard history is stored in a local SQLite database without application-level encryption. Settings include app exclusions and retention limits. Pause capture from the tray or panel menu.
- Optional macOS iCloud Drive sync covers supported clips, boards, and saved wiki pages. File references, credentials, indexes, and unsaved drafts stay local.
- Local models download on request and run on-device. When you request cloud AI generation, ClipMind sends your prompt and the selected clips’ text, titles, and record IDs to the endpoint you configured.
- MCP starts disabled. You can grant read-only access or allow creating text clips.

## Build from source

**macOS.** Install Xcode Command Line Tools, then run these commands from the repository root:

```sh
brew install cmake ninja uv
uvx --from aqtinstall aqt install-qt mac desktop 6.11.2 clang_64 \
  -O .cache/Qt --archives qtbase qtdeclarative qtsvg qttools qttranslations \
  -m qtimageformats qtshadertools
./scripts/build-macos.sh
```

The script builds and tests the app and creates a DMG containing an ad-hoc-signed app in `dist/`. Set `QT_ROOT` to use an existing official Qt SDK. The local build is unnotarized.

**Windows.** From an MSVC developer PowerShell with CMake, Ninja, and Qt 6.8+ installed, add Qt's `bin` to `PATH` and set `CMAKE_PREFIX_PATH` to your Qt SDK. Run `./scripts/build-windows.ps1` to stage the app and its dependencies in `dist/windows/`.

See the [build and usage guide (中文)](docs/guide.zh-CN.md) for model downloads, MCP permissions, and test commands.

## License

ClipMind's original code is available under the [MIT License](LICENSE). See [Third-party notices](THIRD_PARTY_NOTICES.md) for dependencies, model licenses, and donation-image attribution.

## Support

If ClipMind is part of your daily workflow, you can support its development via WeChat Pay or Alipay.

| WeChat Pay | Alipay |
| :---: | :---: |
| <img src="assets/donate/wechat.jpg" width="168" alt="WeChat Pay donation QR code" /> | <img src="assets/donate/alipay.jpg" width="168" alt="Alipay donation QR code" /> |
