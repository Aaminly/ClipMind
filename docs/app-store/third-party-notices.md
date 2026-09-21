# ClipMind 第三方软件声明（发布准备稿）

本文件提供已确认的归属和许可证索引。最终发布包确认后，应与完整许可证一同放入应用，并提供用户可访问的入口。不得把此草稿视为全部依赖的最终合规证明。

## Qt

ClipMind 使用 Qt 6.11.2。Qt 及相关标识属于 The Qt Company Ltd. 及其相应权利人。
当前 Qt Framework 的上游声明包含商业、LGPL 和 GPL 许可选项。最终采用的许可路径尚待确认。

开源路径参考文本：[LGPL-3.0-only](licenses/LGPL-3.0-only.txt)、[GPL-3.0-only](licenses/GPL-3.0-only.txt)。
这两份文本来自 Qt v6.11.2 的 LICENSES 目录。将许可证放入包内本身并不履行全部源码提供和库替换义务。

逐组件声明见 [Qt Framework 清单](evidence/qt-frameworks.csv)；上游第三方和构建工具声明见 [SDK 包清单](evidence/qt-upstream-packages.csv)。

## llama.cpp / ggml

Copyright (c) 2023-2026 The ggml authors。MIT License。
固定版本：`41abbfd599fbdd3470fcae0a1fb6530ad8403cd7`。
[完整许可证](licenses/llama-MIT.txt)。静态纳入的第三方代码应另按实际构建闭包核验。

## Qwen 模型

Qwen Team, Alibaba Cloud。

- Qwen3-1.7B-GGUF，Q8_0：[Apache-2.0 许可证](licenses/Qwen3-generation-Apache-2.0.txt)。
- Qwen3-Embedding-0.6B-GGUF，Q8_0：[Apache-2.0 许可证](licenses/Qwen3-embedding-Apache-2.0.txt)。

模型版本及哈希固定于项目的 `models/local-models.json`。上述署名不表示模型作者为 ClipMind 背书。应保留上游实际提供的 NOTICE 和相关归属；发布前核对固定版本资源。

## Lucide 图标

Copyright (c) 2026 Lucide Icons and Contributors。ISC License。
[完整许可证](licenses/Lucide-ISC.txt)。

## 其他动态依赖

当前探针包含图像编解码、字体、加密、文本处理及其他运行库，详见 [动态库清单](evidence/bundled-libraries.csv)。已复制的本机许可证全文及 SHA-256 来源记录位于 [许可证证据](evidence/license-text-sources.json)。

Homebrew 配方声明是定位许可的证据，不替代上游版权和条款。换用官方 Qt SDK 后，重新判断哪些库仍在成品中，并按实际版本补齐声明；不要求用户承担未发布依赖的义务，也不遗漏实际分发的组件。
