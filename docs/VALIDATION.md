# 本轮验证（2026-09-12 至 2026-09-13）

环境：Apple Silicon / macOS 26.6.2 / Xcode 26.6 / Qt 6.11.2 / CMake 4.4.3 / Ninja 1.13.2，Release 构建。

## 自动验证

`ctest --test-dir clipboard/build --output-on-failure`：3 组通过。

- core：PNG/TIFF 像素往返、原始表示与二进制往返、坏数据拒绝、隐私规则、文本分类、重启持久化、中文及特殊字符搜索、分页、相邻去重、收藏保护、删除与数据库打开错误、队列消费规则。
- model：新建/搜索/收藏/删除联动、队列清理、暂停采集、超过 100 条的分页、无系统桥接时不伪报复制成功。
- qml_smoke：临时数据库加载真实 QML，窗口构造、搜索焦点、历史列表、异步 PNG 图片预览、TIFF 插件存在性、新增记录后选中 ID 同步。

各核心测试先在未实现或有缺陷状态失败，再实现/修复。QML smoke 使用 offscreen，不替代真实桌面交互和视觉验收。

## 独立包

`clipboard/scripts/build-macos.sh` 已完整运行成功：Release 构建 → CTest → Qt 部署 → ad-hoc 签名 → 打包后 offscreen 自检 → 动态库加载路径检查 → 严格签名校验。

- 输出：`clipboard/dist/AIClipboard.app`，ARM64，约 122 MiB。
- 打包后图片预览为 true、TIFF 为 true、QML smoke 为 PASS。
- 用 otool 检查 136 个 Mach-O 文件（排除 dylib 自身的 install ID），没有指向 Homebrew 或用户目录的外部依赖。
- DYLD_PRINT_LIBRARIES 运行记录未加载 Homebrew / Codex 私有运行库。
- 未完成其他 Mac 机器、Intel Mac、旧版 macOS 的验证，尚未正式签名或公证。

开发过程中的旧应用进程已退出，避免与打包版本争用单实例锁。

## 本机界面检查

- 原生窗口、深色空状态、中文记录卡片已检查。
- 新建中文文本、重启后保留、中文搜索、收藏过滤已实际操作成功。
- 从 TextEdit 测试文件复制的中文多行文本已被捕获。自动化触发时来源显示为 ChatGPT，证明“来源应用”推断有误归属边界。
- 自动化向 TextEdit 发送 Control+Option+V 后，未取得隐藏面板重新出现的证据。快捷键注册代码已编译并运行，但全局呼出不标记为实机通过。
- macOS 辅助功能权限未新增。授权后的直接粘贴、完整图片/文件/富文本往返、浅色界面、Windows 均尚未完成实机验收。

界面验证过程中 Mac 自动锁屏，后续 UI 操作被工具阻止。已请求用户手动解锁，没有绕过锁屏或修改系统权限。锁屏后的界面检查不计入通过项。

## 性能基线

`clipboard/build/history_benchmark` 使用临时文件数据库，10000 条记录，每条包含中文及约 200 个 ASCII 字符；每种查询 30 次。

| 场景 | P50 | P95 |
|---|---:|---:|
| 首屏元数据 100 条 | 0.147 ms | 0.243 ms |
| 常见中文“剪贴” | 0.161 ms | 0.192 ms |
| 稀疏英文匹配 | 5.600 ms | 5.905 ms |
| 无结果全扫描 | 5.479 ms | 5.624 ms |

10000 次独立事务写入总计 7268 ms。本次测量包含新增的表示结构校验。隐藏状态下、3 条测试记录的进程单次快照为约 95 MiB RSS / 0.1% CPU；这不是长期空闲能耗验收。

这些数据不覆盖图片解码、UI 帧率、大历史、后台能耗或 Windows。

## 开发环境变更

安装了 Qt 所需 Homebrew 模块和 CMake/Ninja。初次 `brew install qt` 拉取了较多依赖，后续缩小为 qtbase / qtdeclarative / qtsvg / qtimageformats；未继续安装整个 Qt 元包。

Homebrew 原有 `/opt/homebrew/opt/libpng` 是 Codex 文档运行时创建的兼容目录，导致链接失败。已原样保存在 `/opt/homebrew/opt/libpng.codex-runtime-backup-20260912`，再由 `brew link libpng` 建立标准链接；备份未删除。后续安装 TIFF 所需的 qtimageformats 时遇到同类 little-cms2 目录冲突，也已先保留为 `/opt/homebrew/opt/little-cms2.codex-runtime-backup-20260913` 再建立 Homebrew 链接。独立包依赖审查发现 freetype 同样指向 Codex 运行时，已保留为 `/opt/homebrew/opt/freetype.codex-runtime-backup-20260913`，再链接已安装的 Homebrew freetype 2.14.3。

## 参考

热键注册方式核对了 [QHotkey 的 macOS 原生实现](https://github.com/Skycoder42/QHotkey/blob/master/QHotkey/qhotkey_mac.cpp)；本项目未引入其依赖，也未复制其键盘布局映射实现。macOS 使用本地 SDK 的 NSPasteboard / Carbon / Accessibility API。

## 2026-09-13 Paste 风格重设计与本地功能扩展（进行中）

- 实际主面板改为 280 逻辑像素高、可用屏幕宽度减 16 的底部卡片带；主工具栏只保留搜索、收藏夹、新建和更多。深/浅两种主题实际截图见本次 outputs/clipboard-redesign。
- 实际 UI 验证了中文富文本创建、重启后保留、收藏夹新建与移动、删除和 Cmd+Z 恢复。长菜单裁切已改为原生菜单；自动化点击原生菜单项后需执行其 AX Cancel 结束菜单跟踪，不能将未关闭菜单当作动作未执行。
- SQLite 增量迁移保留原历史；新增单归属收藏夹、颜色/排序、原位编辑、软删除/成组撤销、事务归档导入、持久设置与队列。
- 捕获写入使用有界串行后台队列（32 条/128 MiB 待写）；退出等待已接收写入。磁盘搜索异步执行，修订号丢弃过期结果；图片读取连接只读。
- 系统 OCR：macOS Vision 用程序绘制的 CLIPBOARD 2026 图片实际识别通过；Windows WinRT 代码已加入，未运行 Windows 原生验收。
- 新增 Mac UTI -> MIME 文本、HTML、原始私有表示及多文件 URL 转换测试；这不等于 Office/所有第三方应用逐格式往返已验收。
- 新增拖入/拖出、图片预览、OCR 搜索文本、连续收集队列与 Ctrl+Alt+N 原生下一条注册代码；真实跨应用拖放及 AX 授权后全局粘贴待验收。
- 2026-09-13 当前构建：core / model / qml_smoke / native 四组 CTest 通过。QML smoke 包含紧凑高度、无按钮 footer、图片解码、异步刷新后选择一致性。

### 十万条基线与索引根因

旧索引 `created DESC` 的隐式 rowid 次序与查询 `created DESC,rowid DESC` 不匹配；EXPLAIN 显示 SCAN clips + USE TEMP B-TREE FOR ORDER BY。压力运行约 5 分钟仍未完成，停止该测试进程后修复为可反向遍历的 `(created)` 索引，并加入查询计划回归测试。

修复后同一基准，100000 条约 200 字文本，单条真实事务写入，30 次查询：

| 项目 | p50 ms | p95 ms |
|---|---:|---:|
| 首 100 条 | 0.122292 | 0.210375 |
| 中文“剪贴” | 0.146125 | 0.172875 |
| 稀疏 benchmark 199 | 13.7081 | 14.0933 |
| 未命中 | 67.884 | 69.3495 |

100000 条总写入 9491 ms。该数据不是端到端呼出延迟、屏幕帧率或 Windows 性能结果。

完整复刻仍未完成；云同步/共享、完整本地加密、MCP 客户端连接验收、正式签名更新，以及两平台所有原生场景继续保留在范围。dist/AIClipboard.app 已更新为本轮代码；打包完成后将最终 MCP 修复二进制更新到包内，并按已有框架映射重写依赖、重新签名。最终应用 smoke、MCP 发现/默认关闭检查、两个可执行程序的动态库加载检查和 codesign --verify --deep --strict 均通过。仍为 ad-hoc 开发签名，未公证。

### MCP 与队列复查

- 新增 core 回归：删除队首与移出队列在同一事务中，失败批次回滚；单条入口复用批量事务，撤销不把已移除项目重新塞回队列。
- 新增 mcp 测试组：默认关闭、只读拒绝新建、独立写权限、撤销后立即拒绝、中文检索、参数校验、日志不含正文、现代发现和旧版握手、畸形/超长 stdio 后继续处理下一请求。
- 复查先复现现代客户端省略 clientInfo 被拒绝，再放宽为可选；先复现双份 JSON 内容使响应超过 1 MiB，再统一检查最终编码帧。
- 复查者另用临时长驻 stdio 进程验证跨进程权限撤销，未启用真实用户 MCP 或读取真实历史。
- 当前五组 CTest（core、mcp、model、qml_smoke、native）全部通过；macOS OCR 测试已在工作线程运行，与生产调用路径一致。Windows OCR/安装尚未运行，只有源码检查。
- MCP 设置界面在锁屏后加入，只通过 QML 构建和离屏 smoke，原生可视验收待解锁。

## AI 第一期（2026-09-14）

- 可配置 Chat Completions 服务，单条处理、多条合成、可编辑结果、复制/粘贴入口及指令收藏均已实现。
- 最终 9 组 CTest 全部通过；本地 HTTP 测试覆盖请求结构、取消、错误、重定向拒绝、响应边界、设置重载。macOS 钥匙串使用临时测试凭据验证写入、读取和删除。
- Cocoa 原生窗口测试覆盖明暗主题、结果编辑与复制、指令收藏、设置校验、设置关闭后恢复预览，以及剪贴板目的地的复制并关闭；截图已人工检查。
- 独立审查发现并修复设置序列化大小上限不一致、AI 置顶窗口遮挡设置的问题，均有回归测试。
- 三轮只读历史快照启动测量：旧包首帧/内容完成/再次呼出中位数为 358/375/23 ms，新版本为 360/368/23 ms；该小样本不构成性能保证。
- 开发包已更新至复审后的最终可执行文件，构建与部署文件 UUID 相同；ad-hoc 签名验证、部署包明暗 smoke 和动态库路径检查通过。
- 真实模型服务的兼容性与输出质量、外部目标应用接收 AI 粘贴的效果、Windows 平台仍未完成实机验证。

### 原生按钮居中修复

- 原生截图证实：28 逻辑像素控件的可见按钮底色从 y=4 开始；仅按控件矩形中心验收会漏掉约 2.5 像素的文字偏上。共享 NativeActionButton 复用已验证的原生 padding 修正。
- 7 个按钮（AI 设置、查看原文、生成、收藏指令、复制结果、保存、MCP 复制）× 2 个主题 × 正常/禁用/按下三状态的原生像素回归通过，文字与可见底色的水平/垂直中心偏差均不超过 1 逻辑像素。
- 全部 9 组 CTest 通过；原生像素用例在 Cocoa 单独运行通过，offscreen 跳过该用例。开发包更新、签名和部署 smoke 通过，已重启运行修复版并实屏检查设置保存按钮。
- 生产改动仅统一静态字体/原生 padding 绑定，没有增加逐帧计算、定时器、后台任务或网络调用。


### 2026-09-14 设置原生下拉与确认框
- 设置下拉选项改为原生 Menu；真实应用 AX 显示系统菜单项，选择浅色及 Escape 取消已实机验证。
- 全部设置确认框改为 QtQuick.Dialogs.MessageDialog，ApplicationModal 在 macOS 26 / Qt 6.11 上实际显示 NSAlert；WindowModal 会被 Qt 降级，不能用于此次要求。
- 独立临时数据样例核对深色和浅色 NSAlert、中文确定/取消按钮；清理确认均取消，未删除用户数据。
- 新增菜单选中绑定回归；隐私确认测试点击实际 QML 标准按钮，验证取消不保存、确定后保存。该测试显式关闭原生对话框以便自动点击，不代替上述实机验收。
- CTest 9/9 通过；部署包深浅 smoke、签名及依赖检查通过。控件按需显示，无新增轮询或后台任务。


### 2026-09-14 加减按钮按下背景错位
- 根因：42×32 原生最小绘制尺寸被压至 28×28，背景超出控件；修正为遵守 background.minimumSize。
- 新增深浅主题按下态像素中心回归；旧尺寸实测触发偏移断言（裁剪内 -3.25、-2 逻辑像素），修正后两个方向均在 1 逻辑像素内。
- 正式应用实机点击添加能打开系统应用选择器，Escape 取消后保持空列表；原生测试、CTest 9/9、部署 smoke、签名与依赖检查通过。
- 仅调整原生布局尺寸，无新增动画、定时器或后台工作。


## 2026-09-19 macOS iCloud Drive 同步

本轮实现保留本机 SQLite/WAL，通过事务内捕获的同步记录、每设备独立发布文件和原始内容附件交换数据。默认关闭，macOS AppKit「通用 → 同步」提供开关、状态、约计占用、重试、授权访问和冲突预览/恢复；Windows 不增加云同步。文件、文件夹、文件承诺及包含未知私有格式的记录整条排除。用户主动删除产生墓碑；自动过期只隐藏/清理本机历史，不传播删除。

验证环境：macOS 26.6.2 / Apple Silicon / Homebrew Qt 6.11.2 / Release。

- `cmake --build build --parallel 4` 成功。`ctest --test-dir build --output-on-failure`：14/14 套件通过，43.79 秒。覆盖原有核心、MCP、模型、QML 明暗、原生交互、AI、Wiki，新增 `sync` 和 `mac_icloud`。
- 同步回归：独立数据库交换、重复导入不回环、不同字段并发合并、删除与编辑双向保留冲突、恢复新记录、迁移机器写入身份、Wiki 历史可继续编辑、事务失败回滚、本机过期不复活、文件与私有格式排除、越界 tombstone 拒绝、17 MiB 合法文本交换、非法账本、符号链接和路径逃逸。
- 回收检查：未确认上传不能当成已上传；缺少任一安全条件不得退休；本机已有发布跟随远端编辑更新；实际云端当前版本与本机账本不一致时重新发布。闲置 flush 的 WAL 大小不变，防止文件监听自触发循环。
- `CLIPMIND_LIVE_ICLOUD_TEST=1 build/mac_icloud_tests liveICloudRoundTrip`：在真实 iCloud Drive 的随机隔离 Validation 目录写入合成文本，系统报告上传完成；第二份本机临时数据库导入文本，随后导入删除标记；原发布设备的旧附件回收验证通过。最终一次 4.206 秒，测试文件已清除。首次试跑遇到 Apple 暂态账户上传错误，资源随后变为 uploaded；验证按真实重试流程通过，没有以本地写入成功替代上传证明。
- 原生 `syncControlAppearance` 检查两主题、开启/关闭/禁用、键盘焦点与辅助功能标签；原生窗口实屏截图位于 `build/icloud-settings-sync-*.png`。关闭操作持久化，未启用时不创建云端发布账本。首次用于 NSView 缓存的截图没有包含合成层，已改用实际窗口截图并人工核对。
- 同步关闭时，使用同一份 500 条合成历史、各 5 轮真实窗口测试：首帧中位数 385 → 386 ms，首屏可见内容 385 → 386 ms，常驻再次呼出 37 → 31 ms。约 1 ms 的首帧变化属于本次观测；没有宣称性能提升。原始报告为 `build/sync-before.json`、`build/sync-after.json`。

仍未验收：两台实体 Mac 的云端下载/长期离线恢复、真实账户退出与切换、撤销目录权限、配额耗尽、系统生成的 NSFileVersion 并发冲突、睡眠唤醒，以及同步开启时的大型真实图库性能。目录模拟和本机隔离数据库只证明相应协议行为，不替代这些端到端场景。同步原始载荷和冲突副本仍保留本机副本；当前没有额外的本机同步附件缓存容量上限。没有提交、推送或发布。

开发包：`build/icloud-dev/ClipMind.app` 补齐 Qt 运行库、原有本地模型及 offscreen 验证插件，保留为本机开发构建，不替代正式 `scripts/build-macos.sh` 发布流程。当前缺少官方 Qt macOS 15 SDK，`macos_bundle_check.py` 如实拒绝了 Info.plist 最低版本和 Homebrew Qt 依赖的 macOS 26 下限；未通过 macOS 15 发布包检查，不生成面向 macOS 15 的 DMG。

打包复验曾发现将 Qt 运行库直接部署到编译输出后，再链接新二进制会混用 Homebrew 与包内 Qt，导致两项 QML 冒烟失败。已定位并移除本轮写入编译目录的部署运行库，改为在 `build/icloud-dev/ClipMind.app` 独立部署；编译输出与可移动开发包分别验证，未跳过原失败测试。

最终收尾：全套 CTest 14/14 后，仅原生动作按钮右对齐调整另跑完整 `mac_settings_tests`（8 passed / 0 failed，含 init/cleanup），并重新核对实屏。离线关闭状态读取历史冲突、恢复副本的新时间/标题、错误回收账本均有回归。独立开发包的深浅 QML smoke、运行时不加载 Homebrew 路径、`codesign --verify --deep --strict` 全部通过；开发包最低系统版本明确标为 26.0。macOS 15 发布检查仍失败，仅有系统版本下限相关诊断，未降低验收脚本要求。
