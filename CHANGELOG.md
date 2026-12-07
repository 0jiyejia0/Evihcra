# 更新记录

## Unreleased

- 新增按目标文件大小生成归档支持：核心 API 增加 `Options::target_size`、`Options::size_tolerance`、`Plan::size_error` 与 `parse_byte_size()`（支持无单位/`B`、十进制 `KB`–`TB` 及二进制 `K`/`KiB`–`T`/`TiB`）；CLI 新增 `--target-size` 与 `--size-tolerance` 参数并在 JSON 输出 `target_bytes` / `error_bytes`；同步 macOS（AppKit）、Windows（Win32）与 Android（Compose + JNI）界面的目标单位切换控件及八语言文案。
- 修复 Issue #14：Windows 切换 DOCX / XLSX / PPTX 时不再反复追加文件后缀；所有界面格式统一识别完整后缀，重复选择、大小写和 TAR 复合后缀均保持正确。
- 修复 CLI 参数边界：`--` 后的文件名及选项值不再误触发 `--lang` / `--json`；补齐 `.gzip` 后缀自动识别。
- Office 重编码拒绝不完整的 DEFLATE 哈夫曼树，并校验压缩目录条目的结束位置与 CRC，避免将损坏的文档静默重编码为成功产物。
- 感谢 @Tpwalk1145 的 PR #12：修复旧版 Windows SDK 在 `NOMINMAX` 下的 GDI+ 编译问题，并在 Windows CI 补充 MSVC 原生 GUI 构建检查。
- 响应 Issue #11：归档修改时间不再固定为 `1980-01-01`，新增修改时间模式支持——保留源文件时间（默认）、当前系统时间、自定义时间（`YYYY-MM-DD HH:MM:SS`）与固定 `1980-01-01`（确定性兼容模式），覆盖 ZIP / Office OPC / 7z / GZIP / TAR 容器、CLI `--mtime`、Windows / macOS / Android 界面及八语言文案。
- 修复 7z 目录元数据：目录名不再带尾部 `/`，无数据流的条目写入 EmptyStream，含目录的归档写入 DOS/Unix 属性；py7zr 等读取器可正确还原目录。仅含文件的 7z 产物保持不变。

## 0.1.2

- 感谢 @Hansen0223 的 PR #6：新增 BZip2 编码（ZIP Method 12 / 7z `04 02 02` / `bz2` / `tar.bz2`），每字节一块的最宽 domino-chain 哈夫曼表，原始流约 522300%；XZ 多 Stream 4 过滤器链约 11200%；GZIP 多 Member 约 31000%。格式必需头、码表与校验均由解码器真实解析，不填充无效数据。
- 感谢 @Sidler4Hare 的 PR #7：新增 Bloatli 膨胀编码（`.br` / `.tar.br`），Brotli 0–11 级、默认 11 级，实测单层约 96156%（961.56 倍）。内置 Google Brotli 1.2.1 解码部分（MIT），标准 Brotli 解码器可还原；新增 Linux 桌面打开器。
- 启动时检测系统语言自动适配，未知语言默认英文；已保存的偏好优先，便于他人切换。
- 更宽的目标比例在旧模板可达范围内时产物逐字节不变；JSON `streams` 增加 `xz_streams`、`gzip_members` 及 Bloatli 等级字段。
- 已用 Python bz2 / lzma / gzip / zipfile / brotli 独立解码核验新格式，与 0.1.1 基线同输入 300% 产物逐字节一致。更多第三方解码器与实体设备验收边界见 README。
