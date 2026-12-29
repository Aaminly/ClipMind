<div align="center">
  <img src="assets/brand/clipmind-256.png" width="96" height="96" alt="ClipMind 图标" />
  <h1>ClipMind</h1>
  <p><strong>找回复制过的内容，随时接着用。</strong></p>
  <p>面向 macOS 的开源剪贴板管理器，支持本地剪贴板历史和可选 AI 工具。</p>
  <p><a href="README.md">English</a> · <a href="#下载">下载</a> · <a href="#从源码构建">构建</a> · <a href="#打赏支持">打赏支持</a></p>
</div>

如果你在寻找 Mac 上的 Paste 开源替代，ClipMind 提供可搜索的剪贴板历史、快速粘贴和片段收藏夹。卡片式历史与收藏方式受 [Paste](https://pasteapp.io/) 启发。

## 下载

**v0.1.0 · Apple 芯片预览版**

[**直接下载 macOS DMG**](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-0.1-macOS15-arm64-online-models.dmg) · [DMG 与许可证 ZIP](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-Apple-Silicon.zip) · [发布说明与 SHA-256](https://github.com/Aaminly/ClipMind/releases/tag/v0.1.0)

- **签名。** 应用采用 ad-hoc 签名，**未经 Apple 公证**。打开时可能出现 Gatekeeper 提示。
- **实测范围。** 在运行 macOS 27.3.1 的 Apple 芯片 Mac 上，17 项 CTest 全部通过，含两项离屏界面冒烟测试。打包后的应用通过离屏启动、签名和 DMG 完整性检查。构建目标为 macOS 15.0 及以上。此包尚未验证 macOS 15.6.1 和 26 的实机交互、经 Gatekeeper 首次打开，以及授予辅助功能权限后向其他应用直接粘贴。
- **Windows。** 安装包后续发布。实验性版本可[使用 Qt 和 MSVC 构建](#从源码构建)。

此安装包使用 LGPLv3 许可的 Qt 6.11.2。[第三方声明和许可证全文](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-NOTICES.txt) · [对应源码与重新链接说明](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-sources-and-licenses.zip)。

**ClipMind 源码** · [ZIP](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.zip) · [tar.gz](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.tar.gz)

## 实机截图

以下画面来自 Mac 上运行的 ClipMind v0.1.0，使用演示剪贴板记录。

### 剪贴板历史

在底部面板横向浏览最近复制的文本、链接、图片、颜色和代码。

![ClipMind 的剪贴板历史面板，展示文本、图片、链接、色卡和代码片段](assets/screenshots/clipboard-history.png)

### 搜索

输入关键词，从剪贴板历史中筛出匹配的记录。

![ClipMind 搜索 notes 后展示匹配的剪贴板记录](assets/screenshots/clipboard-search.png)

### 收藏夹

用带颜色的标签归类常用素材。图中选中了「设计素材」收藏夹。

![ClipMind 选中设计素材收藏夹，面板中显示该收藏夹的记录](assets/screenshots/favorite-boards.png)

## 快速上手

1. 打开 ClipMind。macOS 按 **⌘⌥V**，Windows 按 **Ctrl+Alt+V**，呼出剪贴板面板。
2. 搜索历史，或用方向键浏览。按**空格**预览、**回车**粘贴、**Esc** 收起。
3. 在 macOS 上，按提示授权辅助功能即可尝试直接粘贴到其他应用。也可以通过右键菜单把记录复制回系统剪贴板。

## 主要功能

- **找回复制过的内容。** 浏览文本、链接、图片和文件引用，编辑文本、纯文本粘贴或识别图片文字。
- **整理常用素材。** 用命名收藏夹归类，加入队列后顺序粘贴，通过 `.aiclip` 归档导入或导出历史。
- **按语义查找。** 按需下载本地向量模型，在关键词结果之外找到意思相近的内容。
- **建立个人 Wiki。** 主动选取记录作为资料，核对草稿后保存知识页，再用本地模型检索和问答。
- **连接自己的 AI 工具。** 配置兼容 Chat Completions 的接口，或显式授权本地 MCP 客户端读取历史。

## 数据与隐私

- 历史存储在本地 SQLite 数据库，当前无应用层加密。设置提供应用排除和保留期限。可从托盘或面板菜单暂停采集。
- macOS 可选通过 iCloud 云盘同步受支持的记录、收藏夹和已保存的 Wiki。文件引用、密钥、索引和未保存草稿留在本机。
- 本地模型按需下载，在设备端运行。主动使用云端 AI 生成时，ClipMind 会向你配置的接口发送指令和所选记录的正文、标题及记录 ID。
- MCP 默认关闭。可选择只读，或允许创建文本记录。

## 从源码构建

**macOS。** 安装 Xcode 命令行工具，在仓库根目录运行以下命令。

```sh
brew install cmake ninja uv
uvx --from aqtinstall aqt install-qt mac desktop 6.11.2 clang_64 \
  -O .cache/Qt --archives qtbase qtdeclarative qtsvg qttools qttranslations \
  -m qtimageformats qtshadertools
./scripts/build-macos.sh
```

脚本会构建、测试，并在 `dist/` 生成含 ad-hoc 签名应用的 DMG。已有官方 Qt SDK 时可以设置 `QT_ROOT`。本地构建包未经 Apple 公证。

**Windows。** 在安装了 CMake、Ninja 和 Qt 6.8+ 的 MSVC 开发者 PowerShell 中，将 Qt 的 `bin` 加入 `PATH`，并将 `CMAKE_PREFIX_PATH` 指向 Qt SDK。运行 `./scripts/build-windows.ps1` 后，应用和依赖位于 `dist/windows/`。

模型下载、MCP 权限和测试命令见[使用与构建指南](docs/guide.zh-CN.md)。

## 开源协议

ClipMind 自有代码采用 [MIT 协议](LICENSE)。依赖、模型和打赏图片的归属见[第三方声明](THIRD_PARTY_NOTICES.md)。

## 打赏支持

如果 ClipMind 成了你常用的工具，欢迎通过微信或支付宝支持后续开发。

| 微信支付 | 支付宝 |
| :---: | :---: |
| <img src="assets/donate/wechat.jpg" width="168" alt="微信打赏收款码" /> | <img src="assets/donate/alipay.jpg" width="168" alt="支付宝打赏收款码" /> |
