<div align="center">
  <img src="assets/brand/clipmind-256.png" width="96" height="96" alt="ClipMind 图标" />
  <h1>ClipMind</h1>
  <p><a href="README.md">English</a> · <a href="#下载">下载</a> · <a href="#实机截图">截图</a> · <a href="#从源码构建">构建</a> · <a href="#打赏支持">打赏</a></p>
</div>

ClipMind 是一个开源的 Mac 剪贴板管理器。按 **⌘⌥V** 就能查看本机的剪贴板历史，查找以前复制的内容，也可以把常用片段放进收藏夹。卡片式历史和收藏夹受 [Paste](https://pasteapp.io/) 启发。

## 下载

**v0.1.0 · Apple 芯片 Mac 预览版，构建目标为 macOS 15.0 及以上。**

[下载 DMG](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-0.1-macOS15-arm64-online-models.dmg) · [DMG 与许可证 ZIP](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-Apple-Silicon.zip) · [发布说明与 SHA-256](https://github.com/Aaminly/ClipMind/releases/tag/v0.1.0)

应用使用 ad-hoc 签名，**未经 Apple 公证**。首次打开时可能看到 Gatekeeper 提示。在 macOS 27.3.1 的 Apple 芯片 Mac 上通过了 17 项自动测试，以及打包后的离屏启动、签名和镜像检查。macOS 15.6.1 和 26 的实机交互、经 Gatekeeper 首次打开、授权后向其他应用直接粘贴仍待验证。

Windows 目前只有[实验性源码构建](#从源码构建)，尚未在 Windows 实机验证。

安装包使用 LGPLv3 许可的 Qt 6.11.2。[许可证全文](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-NOTICES.txt) · [对应源码和重新链接说明](https://github.com/Aaminly/ClipMind/releases/download/v0.1.0/ClipMind-v0.1.0-macOS-sources-and-licenses.zip)

**ClipMind 源码** · [ZIP](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.zip) · [tar.gz](https://github.com/Aaminly/ClipMind/archive/refs/tags/v0.1.0.tar.gz)

## 实机截图

以下是 v0.1.0 的 Mac 实机截图，使用演示记录。

### 剪贴板历史

![底部剪贴板面板中的文本、图片、链接、色卡和代码](assets/screenshots/clipboard-history.png)

### 搜索

![输入 notes 后筛出的四条剪贴板记录](assets/screenshots/clipboard-search.png)

### 收藏夹

![选中「设计素材」收藏夹后显示的图片、颜色、代码和笔记](assets/screenshots/favorite-boards.png)

## 快速上手

1. 在 Mac 上按 **⌘⌥V** 打开面板。Windows 构建的默认快捷键是 **Ctrl+Alt+V**。
2. 点放大镜搜索，或用方向键选记录。按 **空格** 预览、**回车** 粘贴。搜索时按 **Esc** 先退出搜索，再按一次收起面板。
3. 在 Mac 上直接粘贴到其他应用需要辅助功能权限。也可以在右键菜单里选「复制」，再到目标应用粘贴。

右键菜单还能编辑文本、粘贴为纯文本、识别图片文字（OCR）、加入收藏夹或粘贴队列。历史可通过 `.aiclip` 文件导入和导出。

## 本地模型与 AI 接口

语义搜索和 Wiki 问答在本机运行，需要手动下载两个模型，合计约 2.47 GB。

如果你配置了兼容 Chat Completions 的云端接口，点击生成时，应用会把指令和所选记录的正文、标题及记录 ID 发给该接口。MCP 默认关闭。开启只读权限后，客户端可以读取未删除的文本历史和收藏夹。也可以另行允许客户端创建文本记录。

## 历史记录与同步

历史默认保存在本机的 SQLite 数据库中，ClipMind 没有在应用层加密。可以暂停记录、排除指定应用，也可以设置历史保留期限。

Mac 上可以选择用 iCloud 云盘同步受支持的记录、收藏夹和已保存的 Wiki 页面。文件引用、密钥、索引和未保存的草稿留在本机。

## 从源码构建

### macOS

安装 Xcode 命令行工具，在仓库根目录执行下面的命令。

```sh
brew install cmake ninja uv
uvx --from aqtinstall aqt install-qt mac desktop 6.11.2 clang_64 \
  -O .cache/Qt --archives qtbase qtdeclarative qtsvg qttools qttranslations \
  -m qtimageformats qtshadertools
./scripts/build-macos.sh
```

脚本跑完测试后，把包含 ad-hoc 签名应用的 DMG 放进 `dist/`。如果已经安装了官方 Qt SDK，可用 `QT_ROOT` 指定路径。

### Windows（实验性）

在 MSVC 开发者 PowerShell 中准备好 CMake、Ninja 和 Qt 6.8+ 的 MSVC 套件。把 Qt 的 `bin` 加入 `PATH`，把 `CMAKE_PREFIX_PATH` 指向 Qt SDK，再运行 `./scripts/build-windows.ps1`。输出在 `dist/windows/`。

更多操作、模型下载和 MCP 配置见[使用与构建指南](docs/guide.zh-CN.md)。

## 开源协议

ClipMind 自有代码采用 [MIT 协议](LICENSE)。依赖、模型和打赏图片的归属见[第三方声明](THIRD_PARTY_NOTICES.md)。

## 打赏支持

| 微信支付 | 支付宝 |
| :---: | :---: |
| <img src="assets/donate/wechat.jpg" width="168" alt="微信打赏收款码" /> | <img src="assets/donate/alipay.jpg" width="168" alt="支付宝打赏收款码" /> |
