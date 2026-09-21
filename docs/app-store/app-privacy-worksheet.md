# App Store 隐私填写与发布核对表

状态：2026-09-19，基于当前代码准备的填写依据；不是已经提交的答案。
主体 LiuYi；公开邮箱 28622560+Aaminly@users.noreply.github.com。隐私政策见同目录 `privacy-policy.zh-CN.md`。

## 填写依据

| 数据流 | 代码依据 | 本地或接收方 | 填写判断 |
|---|---|---|---|
| 历史正文、格式、来源、时间 | `src/platform/DesktopBridge_mac.mm` 的 poll；`src/core/HistoryStore.cpp` | 本地 SQLite | 仅在设备内处理不应直接等同于商店口径的“收集” |
| 外部 AI | `HistoryStore::aiSources`、`AiClient::generate` | 用户配置的 API，正文、标题、记录 ID、指令、模型、认证头 | 重点核对 Other User Content；若包含邮件等内容，按最终用途审查相应类别；用途通常为 App Functionality |
| 链接预览 | `HistoryModel::requestLinkPreview` | URL 所在网站及重定向目标 | 核对浏览历史/其他数据及日志保留；不能因不是开发者服务器而忽略 |
| Wiki / OCR | `LocalWiki.cpp`、`WikiStore.cpp`、`DesktopBridge::recognize` | 本地模型、系统 Vision、本地数据库 | 本地路径不上传；不要与外部 AI 混为一谈 |
| MCP | `McpServer.cpp`、`mcp_main.cpp` | 本机外部客户端；客户端可能继续上传 | 区分用户指定客户端与集成合作方，确认商店版最终实现和披露口径 |
| 密钥 | `AiCredentials.cpp`、`AiClient.cpp` | 钥匙串；随认证请求传给指定 AI 服务 | API 密钥可能关联第三方账户，不能未经确认勾选“不关联身份” |
| 导出 / 分享 | `HistoryStore::exportArchive`、`MacClipboard.mm`、`DesktopBridge_mac.mm` | 用户指定文件和目标服务 | 用户主动转交不代表接收方不保留 |

苹果的“收集”定义关注数据离开设备后是否被开发者或相关第三方保留，超过实时完成请求所必需的时间；不是“只要联网就收集”，也不是“用户点击就豁免”。

## 可确定与待确定的答案

- 当前代码未发现广告追踪、广告标识符或分析 SDK；追踪项以“不用于跟踪”为当前候选，正式包和服务行为不变才可沿用。
- 不直接选择“Data Not Collected”。先确认外部 AI 接收方和日志保留情况，以及自定义接口在本产品中的披露方式。
- 外部 AI 使用用户自带密钥不能证明匿名。若保留的数据关联其服务账户，应据实考虑“Linked to User”。
- 用户可提交任意文本不表示应用必须机械勾选全部敏感类别；按实际数据处理目的、界面及苹果规则审查，未知之处保留待确认。
- 可选披露豁免有多项累计条件；AI 属于产品功能，不能仅因用户主动点生成就套用豁免。
- 应用没有自建账号系统；不要声称已经实现账号删除。当前主要是本地数据删除及第三方副本处理。

## 隐私清单工程说明

当前沙盒包内找到 44 份 Qt Framework 的 `PrivacyInfo.xcprivacy`，快照位于 `evidence/privacy-manifests.json`。Qt 自身的“不跟踪/不收集”不能代替 ClipMind 的整体声明。

不生成一个随包启用、宣称“零收集”的空白清单。当前应用级清单还需要下面的输入，先准备依据比填入不真实值更重要：

1. 固定最终发布 SDK、依赖和功能，对成品及静态链接的推理程序检查相关 API；框架清单随包保留。
2. 针对实际命中的 required-reason API 选择符合真实用途的理由；不能照抄 iOS 示例或凭函数名猜理由代码。
3. 将确定的数据类型、关联身份和用途转换为应用级 `NSPrivacyCollectedDataTypes`；不虚构第三方服务保留期限。
4. 将应用清单放在 macOS 应用的 `Contents/Resources/PrivacyInfo.xcprivacy`，用 Xcode 隐私报告和上传验证检查聚合结果。

## 发送前提示文案草稿

> 将所选记录的正文、标题和记录 ID，以及本次指令发送至「实际服务主机名」。该服务将使用你配置的账户凭据处理请求，并可能按照其政策保留数据。请确认你有权分享这些内容。
>
> 按钮：取消 / 同意并生成。提供完整目标地址及服务隐私政策入口。

这是待实现文案，不表示当前应用已经加入独立同意框。更改服务地址时应重新确认接收方；取消不得发出请求。

## 发布前剩余输入

- 公共 HTTPS 隐私政策地址：未发布。可在已有官网或静态页面托管，不必先建设后端；发布需另行授权。
- 正式生效日期、最终商店功能范围、第三方 AI 服务政策及自定义接口披露口径：待确认。
- 应用内隐私入口、发送前明确许可和完整本地删除说明：实现及验收后才能在审核备注中宣称已完成。
- 如用户提供服务端地址，不把真实 API 密钥收进材料或截图。

官方来源（2026-09-19 核对）：
- https://developer.apple.com/app-store/app-privacy-details/
- https://developer.apple.com/app-store/review/guidelines/#privacy
- https://developer.apple.com/documentation/bundleresources/privacy-manifest-files
- https://developer.apple.com/documentation/bundleresources/adding-a-privacy-manifest-to-your-app-or-third-party-sdk
