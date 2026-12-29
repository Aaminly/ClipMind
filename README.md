<div align="center">
  <img src="assets/brand/clipmind-256.png" width="96" height="96" alt="ClipMind icon" />
  <h1>ClipMind</h1>
  <p><strong>Find what you copied. Put it back to work.</strong></p>
  <p>A local-first desktop clipboard manager with optional AI tools.</p>
  <p><a href="README.zh-CN.md">简体中文</a> · <a href="#download">Download</a> · <a href="#build-from-source">Build</a> · <a href="#support">Support</a></p>
</div>

## Download

**v0.1.0 · Source release**

[Download ZIP](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.zip) · [Download tar.gz](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.tar.gz) · [Release notes](https://github.com/Aaminly/ClipMind/releases/tag/v0.1.0)

- **macOS** · [Build from source](#build-from-source) for Apple Silicon. The build targets macOS 15.0 and later. The installer is pending platform validation.
- **Windows** · [Build with Qt and MSVC](#build-from-source). Windows support is experimental and runtime validation is pending.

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
