# Qt 与第三方许可审阅材料

2026-09-19。项目：ClipMind；准备主体：LiuYi；联系邮箱：28622560+Aaminly@users.noreply.github.com。
本文件是证据和待办清单，不是 Qt 授权证书或最终法律合规结论。

## 当前事实

- C++ / Qt Quick 桌面程序；当前开发及探针环境为 Qt 6.11.2，Qt 以 Framework 动态链接。
- 直接使用 Core、Gui、Sql、Concurrent、Network、Quick、QuickControls2、Widgets、Svg；测试目标另用 Qt Test。
- 当前探针打包含 44 个 Qt Framework 和 34 个其他动态库，不能只检查 CMake 中直接声明的库。
- 固定版本 llama.cpp/ggml 静态链接进推理程序；模型为 Qwen3-1.7B Q8_0 和 Qwen3-Embedding-0.6B Q8_0。
- 当前未取得/核验商业 Qt 合同。材料不假设开发者已经购买商业许可，也不代表已选择公开 ClipMind 源码。
- 当前包是 Homebrew Qt 的本机探针；正式发布脚本计划采用官方 Qt SDK，因此依赖清单必须针对最终成品重新生成。

## 已准备的证据

| 文件 | 内容与局限 |
|---|---|
| `evidence/qt-frameworks.csv` | 逐个列出当前成品 Framework、Qt 本机 SPDX 中的许可表达式、证据来源；不能把 OR 表达式视为已经选择某一许可 |
| `evidence/bundled-libraries.csv` | 34 个其他 dylib 对应的本机安装来源及 Homebrew 配方许可元数据；这是来源线索，不代替上游完整许可证 |
| `evidence/qt-upstream-packages.csv` | Qt SDK SPDX 的包级依赖声明，包含构建工具和未必打入 App 的依赖；不能全表当作已分发组件 |
| `evidence/privacy-manifests.json` | 当前 Framework 自带隐私清单的相对路径和内容 |
| `licenses/` | 已有模型、llama.cpp、图标的完整许可证副本 |
| `qt-inquiry-draft.md` | 可发送给 Qt 的确认信；尚未发送 |

## 开源路径需要完成的事项

1. 按成品中的实际库、插件和静态代码逐项确定许可。未匹配的条目须查看对应固定版本源文件，不用“整个 Qt 都是 LGPL”代替核验。
2. 提供清晰的 Qt 使用声明、对应完整许可证及版权通知；检查每项第三方 NOTICE/署名要求。
3. 为实际分发的 LGPL 库准备对应源码及修改记录，或符合条款的源码提供安排；不能仅放一个可能变更的 Qt 首页链接。
4. 提供用户替换/重新链接相应 Qt 库并运行的实际方法，核对签名、商店条款和应用许可是否限制这一权利。
5. 确认 App Store 分发条款兼容性；存在疑问时针对具体成品和条款请求专业意见。

动态链接有帮助，但不自动完成上述义务。GPL/LGPL 构建工具的许可也不能机械推导为生成的应用必须使用相同许可；应区分构建期工具和随包运行库。Qt Shader Tools 的运行库和 qsb 工具许可尤其需要分开看。

## 商业路径

向 Qt 官方说明已使用开源版开始开发，询问适用产品、开发席位、Mac App Store 闭源分发范围、迁移安排和完整报价。不能假定购买一个新订阅就自动追溯覆盖既有开发。
商业 Qt 也不消除所用第三方组件独立的许可义务。取得书面回复和合同后再决定，不在本阶段购买或接受协议。

## 其他已知组件

| 组件 | 固定版本/依据 | 当前声明 |
|---|---|---|
| llama.cpp / ggml | `41abbfd599fbdd3470fcae0a1fb6530ad8403cd7`；`cmake/LocalInference.cmake` | MIT；仍需核对实际静态链接的第三方文件 |
| Qwen3-1.7B-GGUF | `90862c4b9d2787eaed51d12237eafdfe7c5f6077` | Apache-2.0；Qwen Team, Alibaba Cloud |
| Qwen3-Embedding-0.6B-GGUF | `370f27d7550e0def9b39c1f16d3fbaa13aa67728` | Apache-2.0；Qwen Team, Alibaba Cloud |
| Lucide 图标 | 仓库 `qml/icons/LICENSE` | ISC；当前源码未固定图标集版本号，发布时补来源记录 |

模型名、字节数和哈希以 `models/local-models.json` 为准。完整许可证副本已保存，最终应用仍需加入用户可访问的第三方声明入口及包内文本。

官方核对入口：
- https://doc.qt.io/qt-6/licensing.html
- https://www.qt.io/development/open-source-lgpl-obligations
- https://www.qt.io/faq/qt-open-source-licensing
- https://doc.qt.io/qt-6/qtshadertools-index.html
- https://www.qt.io/contact-us
