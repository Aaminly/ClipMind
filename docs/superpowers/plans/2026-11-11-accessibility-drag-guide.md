# Accessibility Drag Guide Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在 macOS 直接粘贴缺少辅助功能权限时，提供可把当前 ClipMind 应用直接拖入系统设置的原生引导面板。

**Architecture:** 在现有 `DesktopBridge_mac.mm` 内增加最小的私有拖拽视图与一个由 `MacState` 持有的 `NSPanel`。`canPaste()` 未授权分支复用面板并继续打开系统设置；不扩展跨平台公开接口或数据模型。

**Tech Stack:** Objective-C++、AppKit、Qt Test

**Spec:** `docs/superpowers/specs/2026-11-11-accessibility-drag-guide-design.md`

## Global Constraints

- 只影响直接粘贴的辅助功能授权路径。
- 不修改 TCC、签名、Bundle ID、数据目录或普通剪贴板内容。
- 不自动重放粘贴，不用轮询或常驻服务。
- 固定开发入口仍是 `build/ClipMind.app`。

## Review Focus

- 裸测试宿主不得导出假的 `.app` URL。
- 重复失败不得创建多个辅助面板。
- 主面板的外部点击监听不得关闭辅助面板。
- 拖动取消或拒收不得显示授权成功或消费队列。
- Bridge 析构后不得遗留面板或反向引用。

---

### Task 1: 原生辅助功能拖入面板

**Files:**
- Modify: `tests/mac_interaction_tests.mm`
- Modify: `src/platform/DesktopBridge_mac.mm`

**Interfaces:**
- Consumes: `DesktopBridge::canPaste()` 与 `MacState` 生命周期。
- Produces: 未授权时复用的私有原生辅助面板和标准文件 URL 拖拽源。

- [ ] **Step 1: Write the failing tests**

新增测试验证未授权时只创建一个带稳定 accessibility identifier 的 `NSPanel`；取消、标题栏关闭和拖放成功会隐藏，拖放取消保持显示，后续触发复用；测试宿主没有合法应用 URL 时拖拽视图保持禁用；bridge 析构后面板消失。

- [ ] **Step 2: Run tests to verify they fail**

Run: `cmake --build build --target mac_interaction_tests --parallel 4 && QT_QPA_PLATFORM=offscreen ./build/mac_interaction_tests missingPastePermissionShowsReusableDragGuide`

Expected: FAIL，因为引导面板尚不存在。

- [ ] **Step 3: Implement the minimal panel, drag source, and paste-event preflight**

在 `DesktopBridge_mac.mm` 内加入私有 `NSImageView<NSDraggingSource>`、Bundle 校验、按需面板创建/复用和析构清理；`canPaste()` 同时检查 AX 信任与 `CGPreflightPostEventAccess()`，任一失败都显示面板并更新诚实错误文案。共享粘贴流程在等待前固定并激活目标，等待后只向仍处于前台的同一目标发送事件。

- [ ] **Step 4: Run focused tests**

Run: `QT_QPA_PLATFORM=offscreen ./build/mac_interaction_tests missingPastePermissionShowsReusableDragGuide`

Expected: PASS 或因当前测试进程已有辅助功能权限而明确 SKIP。

- [ ] **Step 5: Run the affected macOS interaction suite and build the app**

Run: `ctest --test-dir build -R '^mac_interaction$' --output-on-failure && cmake --build build --target AIClipboard --parallel 4`

Expected: PASS，应用构建成功。

- [ ] **Step 6: Native acceptance**

从固定 `build/ClipMind.app` 触发权限引导，验证系统设置实际接收图标；用户开启权限后返回原目标应用重新呼出并真实粘贴。验证取消、关闭后重开、明暗主题、层级和单实例。

- [ ] **Step 7: Review**

由独立 Astra 检查目标覆盖、安全边界、生命周期、测试证据和实机验收结论；修复重要问题后复核。
