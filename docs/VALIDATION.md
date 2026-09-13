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
