# Mac App Store 沙盒验证

日期：2026-09-19。此阶段是本机兼容性实验，不是可提交的商店版本。

## 隔离和复现

开发版仍使用 `tools.ai.clipboard`。实验包使用 `tools.ai.clipboard.sandboxprobe`，
独立容器，不迁移或读取原来的历史数据库。没有改变正式功能或默认设置。
本机当前没有可用代码签名身份；实验使用 ad-hoc 签名和本机 Qt，不能证明
App Store 签名资格或 macOS 15 兼容性。

在 `clipboard/` 下运行：

```sh
cmake --build build --target AIClipboard sandbox_probe --parallel 4
python3 scripts/prepare-local-models.py
python3 scripts/build-sandbox-probe.py
python3 tests/run_sandbox_probe.py build-sandbox/probe-实际输出目录
```

模型使用既有清单的固定版本和 SHA-256，总计约 2.47 GB；准备脚本会复用已验证缓存。
打包脚本每次创建新目录，不覆盖运行中的开发包。实验包包含测试程序，不得直接提交商店。
主应用权限仅包含沙盒、出站网络、用户选择文件读写、应用范围书签。
书签 entitlement 本身不代表业务代码已实现持久文件授权。
推理子程序仅有沙盒和继承权限；没有增加辅助功能、Apple Events 或文件系统临时例外。

## 实测结果

当前完整自动化通过的目录：`build-sandbox/probe-2htrq1pw/`。
`run_sandbox_probe.py` 通过签名、运行隔离、实际模型和默认/浅色 offscreen 冒烟检查。
当前代码的原有 CTest 12/12 通过（36.29 秒）；Python 脚本语法和 diff 格式检查通过。
这些结果不包含以下明确列出的原生交互和分发资格。

- 未沙盒化的开发包被 `sandbox_bundle_check.py` 正确拒绝。
- 未放入独立容器的诊断程序在打开任何数据库之前退出。
- 沙盒诊断程序使用独立容器，容器内 SQLite 可打开，容器外真实测试文件无法读取。
- 使用实际 `DesktopBridge::setShortcut` 注册测试快捷键成功；不等于实体按键交付通过。
- UI 工具复制的合成文本已被沙盒主应用收录；不以工具报告的来源应用名称证明前台切换。
- 推理子进程继承沙盒，真实协议错误返回正常；embedding 和 generation 模型均完成实际推理。
- 原生主窗口冒烟首次出现一次 FAIL，后续带细分诊断的运行通过。尚未定位首次失败原因，
  不能据此声称首次原生窗口渲染稳定性已全面验收。无界面冒烟仅支持相应自动化结论。
- 外部直接启动 `AIClipboardMCP` 复现 SIGTRAP。系统诊断：独立沙盒工具缺少代码签名关联的
  Info.plist Bundle Identifier。尚未到达 MCP 数据库访问阶段。

## 尚未关闭的上架阻塞

1. 实体快捷键、目标应用实际收到粘贴：等待真实键盘测试；未替换为模拟回调验收。
2. 历史文件：需验证真实 Finder 复制文件、重启后的访问和授权恢复。普通路径没有持久授权保证。
3. MCP：独立启动身份需要完善，随后才是主应用与工具的共享数据和撤权验证。
   不能把独立启动工具直接标记为继承父进程即可解决；外部客户端不是主应用。
4. 证书、Team、正式 App ID、可能需要的 App Group/描述文件尚未配置；未注册、购买或接受协议。
5. Qt 商店分发许可、第三方声明、隐私政策及商店隐私回答仍需完成；没有代表用户选择商业许可。
6. 官方 Qt SDK/macOS 15 发布构建仍需独立验收，当前探针只验证当前机器。

## 决策边界

没有删除直接粘贴、MCP 或文件功能，没有加入绕过沙盒的辅助程序或虚假的成功反馈。
若真实沙盒测试表明核心交互不能保留，应先确认产品方案，再修改商店版行为。

参考：[App Sandbox](https://developer.apple.com/documentation/security/protecting-user-data-with-app-sandbox)、
[子进程继承权限](https://developer.apple.com/library/archive/documentation/Miscellaneous/Reference/EntitlementKeyReference/Chapters/EnablingAppSandbox.html)、
[Qt 许可](https://www.qt.io/faq/qt-open-source-licensing)。
