# 更新日志

## 0.1.3

### 新增

- 支持按目标字节大小规划与生成归档（感谢 @bupt-lxc，PR #18）：支持无单位 / `B`、十进制 `KB`–`TB` 及二进制 `K`/`KiB`–`T`/`TiB`。
- CLI 新增 `--target-size` 与 `--size-tolerance` 参数，并在 `--json` 输出中增加 `target_bytes` / `error_bytes` 字段。
- Windows / macOS / Android 界面新增目标单位切换控件及八语言文案，支持在 `%` 与字节单位间独立保留输入。
- 新增归档修改时间模式支持（Issue #11）：支持保留源文件时间（默认）、当前时间、自定义时间与固定 `1980-01-01`，覆盖 ZIP / Office OPC / 7z / GZIP / TAR、CLI `--mtime` 与三端界面。

### 优化

- 提升 Bloatli 11 级膨胀上限（感谢 @maxinglo，PR #8）：比较窗口与词典引用的最大位开销，并在必要时写出独立流结束标志。
- 八语言 README 增补下游五端原生 UI 移植版 `evihcra-bern`（@MCDFsteve，Issue #15）社区致谢。
- 打包核验新增 Android APK `versionName` 一致性检查，避免发行包混入旧版 APK（Issue #17）。

### 修复

- 修复 Windows 切换 DOCX / XLSX / PPTX 格式时重复追加文件后缀的问题，并统一支持大小写与 TAR 复合后缀替换（Issue #14）。
- 修复 7z 目录元数据格式：去除目录名尾部 `/`，按标准写入 EmptyStream 与目录属性，兼容 `py7zr` 等读取器（感谢 @huiihao，PR #9）。
- 修复旧版 Windows SDK 在 `NOMINMAX` 下的 GDI+ 编译问题，并在 Windows CI 补充 MSVC 原生 GUI 构建检查（感谢 @Tpwalk1145，PR #12）。
- 修复 CLI 参数边界：`--` 后的文件名及选项值不再误触发 `--lang` / `--json`，补齐 `.gzip` 后缀自动识别。
- 修复 Office 重编码容错：拒绝不完整 DEFLATE 哈夫曼树，并校验压缩目录条目的结束位置与 CRC。

### 已知限制

- RAR 编码仍在独立开源研究中，暂不提供 RAR 创建，也不调用外部 WinRAR。
- Windows ARM64 与 Android ARM 架构已完成构建，尚未完成目标真机验收；带数字签名或 ZIP 加密的 Office 文档暂不支持重编码。

## 0.1.2

### 新增

- 新增 BZip2 编码（ZIP Method 12 / 7z `04 02 02` / `bz2` / `tar.bz2`），原始流约 522300%（感谢 @Hansen0223，PR #6）。
- 新增 XZ 多 Stream 4 过滤器链（约 11200%）与 GZIP 多 Member 膨胀（约 31000%）。
- 新增 Bloatli 膨胀编码（`.br` / `.tar.br`，0–11 级、默认 11 级，实测单层约 96156%）与 Linux 桌面打开器（感谢 @Sidler4Hare，PR #7）。
- 启动时自动适配系统语言，未知语言默认英文，已保存偏好优先。

### 优化

- 旧模板可达范围内的目标比例产物与 0.1.1 逐字节一致。
- CLI `--json` 的 `streams` 字段新增 `xz_streams`、`gzip_members` 与 Bloatli 等级信息。

## 0.1.1

### 新增

- 接入原生 macOS AppKit 界面与 Universal 构建工作流（感谢 @mitian233，PR #1）。
- 新增 Android Compose Material 3 + JNI 三架构测试包（Android 7.0+，arm64-v8a / armeabi-v7a / x86_64）。
- 新增 DOCX / XLSX / PPTX 内部 ZIP 流式重编码，保持原文档格式可直接打开。
- 新增日、韩、法、俄、阿、土语言，共八语言支持，阿拉伯语提供 RTL 布局。

### 优化

- Windows GUI 与 CLI 合并为单个 `Evihcra.exe`。
- 改进 DEFLATE 相邻合法码表组合与多文件整体误差回收，提升目标比例精度。
- 明确 33100% 为原始 DEFLATE 流的旧粗上界，并补充极限流分段解码与截断检测。

### 修复

- Android 原子提交改用 `renameat2(RENAME_NOREPLACE)`，适配沙盒禁止硬链接策略且不覆盖既有产物。

## 0.1.0

### 新增

- 发布 C++17 共享核心、Win32 + GDI+ 原生 Windows 界面与 JSON 命令行工具。
- 支持 ZIP、7z（DEFLATE / LZMA2）、gzip、zlib、XZ 及对应 TAR 组合格式，支持 ZIP AES-256 / ZipCrypto 与 7z AES-256 加密。
- 支持分块流式读写与自动 ZIP64，取消默认输入/输出大小、成员数与块数上限。
- 支持中英双语、浅色/深色/跟随系统主题、主题色持久化、单页关于窗口与随包实验文件。
