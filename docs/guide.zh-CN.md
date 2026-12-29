# ClipMind 使用与构建指南

[项目首页](../README.zh-CN.md) · [English README](../README.md)

Qt Quick/QML 界面、C++ 数据核心，macOS / Windows 分别接原生系统 API。本指南涵盖 ClipMind 的桌面操作、构建、模型和数据存储。

## 使用

macOS 日常开发入口固定为 `build/ClipMind.app`，在仓库根目录执行 `open "$PWD/build/ClipMind.app"`。每台开发机器只保留一个常驻实例，更新原路径，不使用 `open -n`；沙盒测试前退出日常实例，结束后退出测试实例并清理临时应用包，再恢复日常入口。`dist/` 仅用于发布打包，详见 [开发规则](../AGENTS.md)。默认 ⌘⌥V 呼出底部卡片带；可在设置中调整，冲突时保留原快捷键。

- 点击选卡，方向键切换，空格预览，回车或双击粘贴，Esc 收起。Mac 直接粘贴需要用户授予辅助功能权限；权限后的真实目标应用验收尚未完成。
- 搜索入口默认收起。右键菜单包含复制、纯文本、编辑、OCR、收藏夹、队列和删除，主界面不再铺满操作按钮。
- Cmd/Ctrl 点击多选、Shift 范围选择，支持批量文本复制、加入队列、删除；Cmd/Ctrl+Z 撤销本次进程中的删除。
- 收藏夹可命名、换色、排序、移动记录；删除收藏夹保留记录。文本编辑保留记录身份，可设置粗体、斜体、下划线和删除线。
- 队列和持续收集状态持久保存。macOS 的 ⌘⌥N 或 Windows 的 Ctrl+Alt+N 尝试粘贴下一条，系统事件提交成功后才移除队首；不能据此证明目标应用已接受。
- 设置支持系统/浅/深色主题、应用排除、历史保留、默认纯文本和粘贴目的地。暂停状态持久保存。
- 归档导入导出使用 `.aiclip`；单归档上限 256 MiB，超限明确失败。导入校验通过后整批事务写入，不覆盖已有相同 ID 的记录。

## 构建

macOS 发布目标为 **macOS 15.0+ / Apple Silicon（arm64）**。安装 Xcode 命令行工具，再在仓库根目录执行：

```sh
brew install cmake ninja uv
uvx --from aqtinstall aqt install-qt mac desktop 6.11.2 clang_64 -O .cache/Qt --archives qtbase qtdeclarative qtsvg qttools qttranslations -m qtimageformats qtshadertools
./scripts/build-macos.sh
```

脚本使用官方 Qt 6.11.2 SDK（可通过 `QT_ROOT` 指定），在独立的 `build-macos-arm64/` 中构建。不要使用本机 Homebrew 的 Qt 作为发布依赖：其中的二进制可能要求构建机的系统版本，仅降低应用的 deployment target 无法修复。

脚本构建、测试、部署 Qt 运行库，检查包内所有 Mach-O 的 arm64 架构、最低系统版本及外部依赖，确认不含 GGUF 模型，再进行 ad-hoc 签名，输出 `dist/ClipMind-0.1-macOS15-arm64-online-models.dmg`。可单独运行 `python3 tests/macos_bundle_check.py dist/ClipMind.app` 复查。发布前仍需在 macOS 15.6.1 和 26 实机验证启动、剪贴板、快捷键、设置及深浅主题。正式证书、公证、自动更新尚未接入。

Windows 安装 Visual Studio C++ 桌面工具、CMake、Ninja、匹配架构的 Qt 6.8+ MSVC 套件，包含 Quick Controls、SVG、Image Formats。开发者 PowerShell 设置 Qt 的 `CMAKE_PREFIX_PATH` 并将 Qt bin 加入 PATH：

```powershell
./scripts/build-windows.ps1
```

Windows 原生代码和打包脚本尚未在 Windows 运行，不能视为已交付兼容性验收。

仅构建和测试：

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/history_benchmark 100000
```

## AI 粘贴与多条合成

设置 → MCP 与 AI 工具 → AI 生成，填写兼容 Chat Completions 的 API 基础地址（如服务提供的 `/v1` 地址）或完整 `/chat/completions` 地址、模型 ID 和密钥。密钥保存在 macOS 钥匙串 / Windows 凭据管理器；不会写进 `ai.json`。本机无需认证的服务可留空密钥。HTTPS 为默认要求，仅 loopback 本机地址允许 HTTP；不跟随重定向。

选择一条或多条记录，在右键菜单打开 **AI 粘贴 / AI 多条合成**。可翻译、精简、润色、合成开发需求、整理为制表符表格或输入自定义指令；为指令命名后可收藏、复用和移除。生成前可逐条查看所选原文；生成后可编辑结果，再复制或粘贴。原记录不会被替换。粘贴目的地设置为剪贴板时，操作显示为“复制并关闭”。

点击生成时，应用会把所选记录的正文、标题、记录 ID 和指令发送到已配置的接口。图片先运行 OCR，文件请复制正文。每次最多 100 条、文本合计 128 KiB，响应最多 2 MiB，60 秒超时；超限明确报错，不截断材料、不自动重试。关闭窗口会取消请求，失败不会产生可用的伪结果。配置和收藏指令保存在数据目录的 `ai.json`，不属于 `.aiclip` 内容归档。

当前已用本地 HTTP 服务和 macOS 原生窗口验证生成、编辑、复制、收藏及设置流程。真实模型服务的兼容性、生成质量，以及辅助功能授权后的目标应用粘贴仍需使用实际服务与目标应用验证；Windows 凭据存储和界面尚未在 Windows 实机验收。

## 无感本地检索

本地 embedding 模型就绪后，后台分批理解已有和新复制的文本，直接增强原搜索框：关键词结果优先，全部关键词分页之后追加最多 12 条语义结果，支持用另一种说法或语言找记录。结果仍粘贴原文。打开面板时，如有足够相关的已索引记录，左侧显示最多 3 条与最近复制内容相关的记录；本次打开期间不重新排序，双击或回车走原有粘贴流程。删除、编辑和筛选会移除失效推荐。

「更多 → 本地语义检索」可查看进度、关闭后台分析或打开模型下载。模型下载由用户主动启动；处理在本机完成，不上传历史、不修改原文。暂停捕获或 Wiki 正在推理时暂停语义任务，前台搜索优先。尚未完成索引的内容仍可关键词检索。

索引保存于历史数据库，文本分块、每批最多 8 块；模型加载、索引和向量扫描在后台执行，启动至少延后 3 秒。当前使用 SQLite 线性扫描，一万条 1024 维向量的本机扫描实测约 92–100 ms（不含模型加载与查询向量生成，不能代表完整搜索延迟）。本阶段不包含隐式习惯学习或自动改写。

## 本地个人 Wiki

选中记录 → 右键「加入本地 Wiki…」→「整理材料」→ 核对正文和来源 →「保存知识页」。更多菜单的「个人 Wiki…」打开知识库，可按语义检索、提问、补充已有页面或载入历史版本。模型输出先作为草稿，保存后才写入本机 `wiki.sqlite`；原始剪贴板不变。Wiki 仅索引主动收录的来源；剪贴板全历史检索独立使用下述本地语义索引。

左侧「偏好记忆」可保存、修改或清空表达习惯，后续整理和问答使用这些明确偏好；不会隐式推断用户特征或训练模型权重。知识来源、版本和偏好不包含在现有 `.aiclip` 归档中。

安装包仅附带本地推理程序、固定版本模型清单及许可证，不预装模型。在个人 Wiki 中会明确提示「检索、提问和整理材料需要下载模型」。用户点击「下载模型」后，从国内魔搭 ModelScope 的 Qwen 官方仓库一次下载 Qwen3-1.7B 与 Qwen3-Embedding-0.6B Q8 两个模型（合计约 2.47 GB），显示总百分比；启动应用和打开窗口均不会自动下载。普通剪贴板、知识页手动编辑及云端 API 功能不受影响。

下载流式写入用户数据目录的 `models/`，按固定大小与 SHA-256 校验后才启用本地 AI；文件名包含内容校验值，更新应用不会重复下载已完成的同版本模型。支持取消和手动重试，取消时删除当前未完成文件、保留已完成模型，不自动切换下载源。完成下载后本地处理无需 API 密钥、不上传资料、不监听端口。首次调用加载模型，每次完成或取消后退出推理子进程；增量索引只处理变更来源。小知识库使用 SQLite 向量扫描，大规模向量索引尚未实现。

下载器回归：`ctest --test-dir build-macos-arm64 -R local_models --output-on-failure`。真实下载验收：设置 `CLIPMIND_DOWNLOAD_SMOKE_DIR` 为测试目录、`QTEST_FUNCTION_TIMEOUT=900000` 后运行 `build-macos-arm64/local_models_tests realModelScopeDownload`（首次会下载约 2.47 GB；延长 Qt Test 默认的 5 分钟测试上限）。

每次收录最多 20 条 / 64 KiB；生成上下文最多 8192 token，超限明确报错，不截断来源。缺少或错误的引用会报错；带引用仍需核对事实。Windows 推理 CPU 路径尚未实机验证。

推理协议检查仍可使用开发用模型：`python3 tests/local_inference_smoke.py build/ClipMindLocalInference .cache/local-models`。控制器端到端检查需将 `CLIPMIND_LOCAL_MODELS` 指向上述下载器生成的模型目录（文件名含 SHA-256），将 `CLIPMIND_LOCAL_WORKER` 指向推理程序，再运行 `build-macos-arm64/local_wiki_tests realDownloadedModelsRetrieveAndDraft`。

## MCP

默认关闭。在设置 → AI 连接中，明确选择只读或读取与新建文本。只读包含全部未删除历史的文本和收藏夹信息。客户端 stdio 命令：

- macOS：应用包内 `Contents/MacOS/AIClipboardMCP`。
- Windows：与主程序同目录的 `AIClipboardMCP.exe`。

支持 `clipboard_search`、`clipboard_get_text`、`clipboard_boards`；写入授权另启用 `clipboard_create_text`。不会向其他应用发送粘贴，也不会打开历史里的文件路径。关闭权限立即拒绝已有连接的后续请求。操作记录位于数据目录 `mcp-audit.jsonl`，只记时间、工具名和访问模式，不记内容及记录 ID；日志写入失败则拒绝操作。

stdio 每行一个 JSON-RPC 对象，单请求上限 1 MiB，最终编码响应上限 1 MiB（JSON 转义和双份内容均计入），新建文本上限 512 KiB。实现 2026-07-28 的 `server/discover`、请求元数据、`resultType` 和无缓存工具列表，并兼容 2025-11-25 初始化握手。未宣称实现 MCP 的所有可选能力。规范：[官方 Schema](https://modelcontextprotocol.io/specification/2026-07-28/schema)。

## 数据与性能边界

数据使用 Qt AppLocalDataLocation，Mac 通常为 `~/Library/Application Support/AITools/AIClipboard/`，Windows 在当前用户本地应用数据目录。SQLite 当前未加密。macOS 的原生「设置 → 通用 → 同步」提供 iCloud 同步，默认关闭；开启后使用同一 Apple 账户的 iCloud 云盘，云端目录为 `iCloud Drive/ClipMind/v1`，本机 SQLite/WAL 不进入云盘。同步已知格式的文本、链接、富文本、内嵌图片、收藏夹和已保存 Wiki；文件、文件夹、文件承诺及包含未知私有格式的记录整条留在本机，设置、密钥、向量索引和未保存草稿也不上传。

同步占用用户的 iCloud 空间。图片保持原始质量，在发布设备内按摘要去重；其他设备独立编辑可能产生额外副本。设置显示本应用可见文件的逻辑大小估算，不能代表整个 iCloud 的配额。主动删除会同步传播；保留天数只清理本机缓存。旧附件只有在当前设备的替代记录确认上传、且不再被发布记录或冲突引用后才回收。关闭会停止后续同步，但不撤回系统已经接受的上传，也不清空云端数据。

网络、权限、配额或账户变化错误会显示在设置中，可重试或通过原生对话框重新授权目录。冲突内容可在「查看冲突…」预览并恢复为新记录。同步文件使用 iCloud 的保护，没有新增应用层端到端加密。Windows 仍仅使用本机存储；本轮已验证本机真实 iCloud 上传与隔离数据库交换，**尚未完成两台实体 Mac 的端到端验收**。

单记录原始负载最多 64 MiB，最多 1024 个项目、每项目 256 种格式。Mac 180 ms 检查剪贴板代数，间隔内已被覆盖的内容无法恢复。原生格式读取仍在主线程；哈希和持久写入使用有界后台队列，退出等待已接收写入。超限或队列满会明确报告未保存。

历史每页 100 条，预览最多 1200 字，图片按需缩放解码，搜索异步执行并丢弃旧结果。十万条文本基线：首屏数据库查询 p95 0.21 ms，无结果扫描 p95 69.35 ms；这不是 UI 帧率或双平台流畅度保证。

文件记录保存引用而非文件备份。来源是采集时前台应用推断，快速切换时可能误归属。机密/临时剪贴板标记、常见密码应用及自定义应用排除生效，但无法识别所有未标记密码。

当前验证与未完成范围分别见 [VALIDATION](VALIDATION.md) 和 [ROADMAP](ROADMAP.md)。

## 品牌资源

`assets/brand/` 保存定稿 PNG、macOS ICNS、Windows ICO 与菜单栏单色图标。主程序为 `ClipMind` / `ClipMind.exe`。为兼容已有历史、设置和客户端，数据目录 `AITools/AIClipboard`、应用 ID `tools.ai.clipboard`、`.aiclip` 归档格式及 `AIClipboardMCP` 辅助程序名称保留。
