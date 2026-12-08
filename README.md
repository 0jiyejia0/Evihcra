<p align="center"><b>简体中文</b> · <a href="README_JA.md">日本語</a> · <a href="README_KO.md">한국어</a> · <a href="README_EN.md">English</a> · <a href="README_FR.md">Français</a> · <a href="README_RU.md">Русский</a> · <a href="README_AR.md">العربية</a> · <a href="README_TR.md">Türkçe</a></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="不压缩包图标" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>把文件压得更大，还能正常解压。</b><br/>不塞无效数据，使用标准归档格式。纯本地运行，原生 Windows 界面，支持命令行。</p>

## 📥 下载

- GitHub Releases：[v0.1.3](https://github.com/Henglie/Evihcra/releases/tag/v0.1.3)
- Windows x64 / x86 / ARM64、Linux x64 CLI、macOS Universal、Android 测试包；完整包均由 Evihcra 自己编码，前五包约 **10 MiB**。Android 三架构 APK 本身超过 10 MiB，完整包约 **24 MiB**；附 `SHA256SUMS.txt`。构建状态见 [Actions](https://github.com/Henglie/Evihcra/actions/workflows/macos.yml)。
- 百度网盘下载：[https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000)
- 夸克网盘下载：[https://pan.quark.cn/s/886145399d4d](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-dark.png" width="96%" alt="不压缩包深色界面：三个文件以目标 300% 生成 ZIP" /></p>

## ✨ 它能做什么

- 把文件或文件夹生成 **比原始数据更大的压缩包**，让普通解压软件（如：winrar、7z、360解压、winzip、好压、快压）正常还原原文件。
- 输入目标比例（例如 `300%`）或目标体积（例如 `10 MiB`），先预估产物大小和实际可达结果，再生成文件。
- 勾选“最大化”，让当前编码模板尽量发挥“低效率”：DEFLATE 每字节一个块、每块用 RFC 1951 允许的最宽动态表头，原始流约 **28950%**（GZIP 多 Member 串联约 **31000%**）；XZ 每字节一个带 SHA-256 校验的 4 过滤器独立 Stream，约 **11200%**；7z LZMA2 每字节一个 LZMA 编码块，约 **1200%**；Bloatli 11 级渐近可达 **96250%**；BZip2 每字节 6 组多米诺链码表，约 **522300%**（详见 [压缩率上下限数学证明](docs/BOUNDS_PROOF.md)）。
- 流式读写与加密，默认不设输入、输出大小或块数上限；大 ZIP 自动使用 ZIP64。
- 创建 ZIP、7z、gzip、zlib、XZ，以及目录用的 TAR 组合格式。
- 使用 ZIP AES-256、ZipCrypto 或 7z AES-256 保护内容。
- CLI 提供预估、生成、JSON 输出和严格误差容限，便于脚本与 AI 调用。
- docx / xlsx / pptx 可以重编码内部 ZIP，保留文档部件内容，继续以原文档格式打开。
- 界面和 CLI 支持中、日、韩、英、法、俄、阿、土八语言；阿拉伯语提供 RTL 布局。

可以拿来研究编码开销、构造归档测试样本、做哈夫曼编码实验，也可以只是拖几个文件进去，看看它到底能膨胀成什么样。

文件是真的会变大，磁盘空间也是真的会占用。😂

## 🚀 怎么用

1. 打开 **Evihcra.exe**。
2. 点“添加文件”或“添加文件夹”，也可以直接拖入窗口。
3. 在右侧选择格式、目标（支持按 `%` 比例或按 `B` / `KiB` / `MiB` / `GiB` / `KB` / `MB` / `GB` 目标体积）和密码保护方式。
4. 在底部选择一个尚不存在的输出文件。
5. 点 **“预估体积”**，查看原始大小、产物大小和实际比例。
6. 点 **“生成不压缩包”**，完成后打开输出目录，用普通解压软件解压。

原始文件不会被修改，已有输出文件不会被覆盖。“取消”会停止当前任务；只有完整完成的产物才会提交到目标位置。

## 📐 300% 是多大？

本项目的比例定义为：

**比例 = 最终归档大小 ÷ 原始文件总大小 × 100%**

`300%` 就是压成大约三倍大。没写反，数字越大，反向压缩效果越明显。最终大小包括容器目录、校验和加密等必要开销；空文件夹不增加分母。所有原始文件均为空时，比例显示为“不适用”。

随包保留的 0.1.0 演示：三个文件合计 **208,484 字节**，目标 `300%`，得到 **625,491 字节**的 ZIP，实际比例 **300.019%**。0.1.1 改进码表组合与多文件误差分配，同样输入可得到 **625,452 字节，正好 300%**。两份产物解压内容一致。

![三个演示原文件与 demo-300.zip 的归档属性](docs/images/demo-result.png)

图中的“打包大小”是压缩数据本身；这里的比例按完整 ZIP 文件计算，包含目录等必要开销。

目标值可能不能精确达到，因为码长和有效数据块数量是离散的。界面会显示实际结果；严格限制误差时使用 CLI 的 `--tolerance`，单位为百分点。例如 `--tolerance 0.1` 表示误差最多 ±0.1 个百分点，超出即在创建前失败。

## 📦 支持的格式

| 格式 | 输入范围 | 编码 | 密码保护 |
|---|---|---|---|
| ZIP | 多文件、目录、空文件与空目录 | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | 多文件、目录、空文件与空目录 | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | 单文件 | DEFLATE | 无 |
| XZ | 单文件 | LZMA2 | 无 |
| br / tar.br | 单文件 / 多文件与目录 | Bloatli（标准 Brotli 流） | 无 |
| tar.gz / tar.zlib / tar.xz | 多文件、目录 | TAR + 对应编码 | 无 |
| docx / xlsx / pptx | 一个已有的对应 Office 文档 | 内部 ZIP 成员重编码，不再套一层 ZIP | 无 |

- 中文文件名受支持。gzip、zlib、XZ 的目录输入请选择对应 TAR 组合。
- ZIP 密码目前限可打印 ASCII，避免不同解压器的密码编码差异。**中文密码请选择 7z AES-256**。
- ZipCrypto 是弱旧式兼容保护；7z 当前加密文件数据，文件名仍可见。只有空条目的 7z 不能开启数据加密。
- RAR 仍在独立开源研究中，当前没有 RAR 创建能力，也不调用外部 WinRAR。
- Office 模式保留 XML、媒体、关系等所有部件的原始字节，比例分母是输入文档文件大小。本机 Word / Excel / PowerPoint 16.0 实际打开通过；WPS 待实机验收。带数字签名或 ZIP 加密的文档不在当前重编码范围。

### Bloatli 等级

Bloatli 是项目的 C++ 膨胀编码器，输出单个 RFC 7932 Brotli 流。等级沿用 Google Brotli 的 0–11 范围和默认值 11。数值越高，编码器允许的膨胀越大。Google Brotli、Evihcra 自带的解码器均可解压。[Brotli 格式规范](https://www.rfc-editor.org/rfc/rfc7932.html)

| 等级 | 编码行为 |
|---|---|
| 0 | 将字面量集中写入紧凑元块，适合最小膨胀。 |
| 1–7 | 依次以输入流的 2、4、8、16、32、64、128 倍为目标，取模板可表示的近似值。 |
| 8 | 每字节一个元块，完整描述实际查询的字面量表和命令表，渐近 627.125 倍。 |
| 9 | 在 8 级基础上使用内置词典。186 种字节可用词典引用，适合的输入渐近可达 795 倍。 |
| 10 | 完整描述三张必需表，任意内容渐近 959.875 倍。 |
| 11 | 完整写表并使用词典，任意内容保底同 10 级，适合的输入渐近可达 962.5 倍。 |

无资源限制时，11 级最大化达到无填充规则下的精确上界。规则排除可跳过的元数据、中间空元块和尾随数据。每个命令和每次实际复制都须产生正文，被忽略的复制长度不得携带附加位。额外声明的码表和块类型必须在该元块内参与正文解码。编码器比较窗口与词典引用的总位数，必要时单独写出唯一的流结束标志。最大字节数取决于正文内容及位置。

10–11 级允许完整描述当前元块只解析而不查询的必需表。小文件、空文件、无法通过词典表示的字节或块数限制可能使相邻等级产生相同大小。目录的编码倍率按 TAR 流计，CLI 的 `ratio_percent` 始终按原始文件总大小计。

```sh
evihcra-cli create data.bin -o data.bin.br -q 8
evihcra-cli test data.bin.br
evihcra-cli decompress data.bin.br -o restored.bin
evihcra-cli create folder -o folder.tar.br --quality=11
evihcra-cli decompress folder.tar.br
tar -xf folder.tar
```

CLI 在没有显式目标时按所选等级生成。可配合 `--target` 与 `--tolerance` 指定目标百分比，或配合 `--target-size` 与 `--size-tolerance` 指定目标体积。裸 `.br` 只保存内容，恢复文件名来自去掉 `.br` 的输入名或 `-o`。解码器会检查完整流和结束位置；Brotli 格式本身没有内容校验和。Linux 桌面打开器支持在文件管理器中双击、选择恢复位置，并将保存好的 TAR 交给系统归档管理器。[构建与桌面安装](CONTRIBUTING.md#bloatli-linux)

## 🖼️ 界面预览

| 7z 编码与密码保护 | 关于与版本信息 |
|---|---|
| ![7z 编码和 AES-256 设置](docs/images/encryption.png) | ![单页面关于：版本、作者、仓库和投喂入口](docs/images/about.png) |

<details>
<summary>查看浅色主题和英文界面</summary>

![浅色主题](docs/images/main-light.png)

![英文界面](docs/images/main-en.png)

</details>

“设置”菜单集中提供语言、浅色 / 深色 / 跟随系统、主题色。列表支持 `Ctrl+A` 全选和 `Delete` 移除条目，`Tab` / `Shift+Tab` 切换控件，`Esc` 取消正在执行的任务。

## 🛠️ 运行与构建

Windows 使用原生 C++ 程序，运行不需要 Python、Qt、WebView、7-Zip 或外部加密 DLL。**GUI 与 CLI 内置在同一个 `Evihcra.exe`**，静态链接运行库：双击打开界面，带命令参数走 CLI。

源码构建需要 Visual Studio C++ 工具链、Windows SDK、CMake 与 Ninja：

```powershell
./tools/build.ps1 -Arch x64
```

产物：

- 图形界面和命令行：`build/windows-x64-release/Evihcra.exe`

`-Arch x86`、`-Arch arm64` 构建其他 Windows 架构。Linux 可构建 CLI。具体步骤和验证方法见 [开发说明](CONTRIBUTING.md)。

macOS 使用 AppKit 原生 `.app`，Intel / Apple Silicon 共用 Universal 包，CLI 在 `Evihcra.app/Contents/MacOS/Evihcra`。Android 使用 Compose Material 3 + 同一 C++ 核心，支持 Android 7.0+、arm64-v8a / armeabi-v7a / x86_64；通过系统文件选择器导入和保存，源文件会流式复制到应用私有缓存后处理，需预留缓存及输出空间。当前 APK 为调试签名测试包，真机与正式签名待验收。鸿蒙按本版调整后的目标延后。

## ⌨️ 命令行

下面的命令在程序所在目录运行：

```powershell
# 只预估，不创建文件
.\Evihcra.exe plan "资料" -o "资料.zip" --target 300 --json

# 生成归档
.\Evihcra.exe create "资料" -o "资料.zip" --target 300

# 比例误差最多 0.1 个百分点
.\Evihcra.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1

# 按目标体积生成归档（支持无单位/B、KB..TB、K/KiB..T/TiB），误差上限 0 字节
.\Evihcra.exe create "资料" -o "资料-10MiB.zip" --target-size 10MiB --size-tolerance 0

# 7z 加密，密码交互输入
.\Evihcra.exe create "资料" -o "资料.7z" --encryption aes256 --ask-password

# 在当前编码模板内最大化
.\Evihcra.exe create "data.bin" -o "maximum.zip" --maximize

# 重编码 Office 文档，输出仍是可直接打开的 DOCX
.\Evihcra.exe create "原文.docx" -o "放大.docx" --target 300
```

`formats` 返回支持范围；`--lang zh|ja|ko|en|fr|ru|ar|tr` 切换输出语言；`--json` 返回机器可读结果，字段名不翻译。密码通过 `--ask-password` 或 `--password-stdin` 输入，没有命令行明文密码参数。`--help` 可查看全部选项。`cmd.exe` 交互使用 GUI 子系统程序时，需等待命令结束可写 `start /wait "" Evihcra.exe ...`；脚本和管道可直接调用。

退出码：`0` 成功，`2` 参数或约束失败，`3` 运行错误，`130` 取消。

## 🧪 大文件与随包实验资源

输入与产物按块读写，不再先装入整个文件，也没有原型时期的 64 MiB / 256 MiB 大小限制。默认不设人为输入/输出上限、成员数量上限或块数上限。需要自行限制任务时，CLI 可指定 `--max-input-mib`、`--max-output-mib`、`--max-blocks`；默认 `0` 均表示不限制。

超过 ZIP32 的文件大小、产物大小、偏移或成员计数会自动使用 ZIP64。实际仍受磁盘可用空间、文件系统和格式整数范围约束；写入失败或取消会清理本次临时产物，不覆盖既有文件。

已实测 4 GiB 以上输入生成约 7.5 GiB ZIP64 并独立解压，以及 65,536 个成员的 ZIP64。数据缓冲保持固定大小；目录和文件名等元数据仍随条目数量增长。

文章里的三个原文件 `notes.txt`、`sample.bin`、`table.csv`，连同实际生成的 [`demo-300.zip`](实验文件/demo-300.zip)，都放在随包的 [`实验文件/`](实验文件/) 里了。可以直接解压比对，也可以把三个原文件拖进程序，自己试一次。

## 📋 当前边界

- “最大化”只针对当前编码模板；若主动设置了任务限制则同时服从该限制，未宣称数学全局最优。多文件比例或目标体积规划也不保证全局最近解。
- **33100% 是旧数学说明对原始 DEFLATE 流的粗上界，不是普遍可达的“最大化”档位。** “最大化”的每个 DEFLATE 块只装 1 字节：286 个字面量/长度码长和 30 个距离码长都用 7 位码长码写出，块结束符和字面量各 15 位，每字节 2316 位，原始流渐近 28950%。在“每块至少承载 1 字节”的约束下，这已是 RFC 1951 动态块的上限；容器开销另计，小文件的完整包比例可以更高。实测 1 字节、文件名 `one.bin` 的输入生成 402 字节 ZIP（40200%），Python、Info-ZIP、7-Zip 均可解压。目标比例在旧模板可达范围内时，产物与 0.1.1 逐字节相同；超出时才启用最宽表头、LZMA 编码块和多 Block XZ。多 Block XZ 使用 SHA-256 校验，只支持 CRC 校验的解码库（如 Rust 的 lzma-rs 0.3）无法读取；XZ Index 不能超过 16 GiB，所以 Block 数在约 86 亿个之后不再增加。0.1.1 极限流已通过 1 / 7 / 97 / 65536 字节分段独立解码；实际删去尾部字节时均识别为未完成。中间件仍须循环处理未消费的输入，并检查流结束、校验和、实际文件长度。反馈原包和中间件信息尚未取得，故障根因未确认。
- 文件字节、路径和空目录是保真目标；支持保留或指定归档修改时间（`--mtime`），不保留 ACL 等其他文件系统元数据。
- Windows x64 / x86 已做运行验证；Windows GUI 主要在 x64 验证。ARM64 已交叉构建，尚未做目标设备验收。Android x86_64 在 Android 13 模拟器通过 JNI 编码、独立解码和 Unicode 检查；ARM 架构未做真机验收。macOS 的远端构建、运行与打包结果见 Actions；Linux 提供创建用 CLI 和可选的原生 Qt 6 Bloatli 打开器。

## 💖 隐私与投喂

文件和密码在本机处理，不上传、不联网、不采集遥测。设置只保存语言、主题和主题色，密码不持久化。

喜欢这个有点离谱的实验，可以在 **“关于 → 投喂…”** 里给作者加个餐。完全自愿，不影响任何功能。二维码已嵌入 EXE，单独复制程序、离线打开也能显示。

## 📝 更新日志

### 0.1.3

- **新增**：支持按目标字节大小规划与生成归档（`--target-size` / `--size-tolerance`、三端界面单位切换，感谢 @bupt-lxc）；新增归档修改时间模式（`--mtime`：源文件 / 当前 / 自定义 / 固定 `1980-01-01`）。
- **优化**：提升 Bloatli 11 级膨胀上限（感谢 @maxinglo）；增补下游五端原生移植版 `evihcra-bern` 致谢与 Android APK 打包版本核验。
- **修复**：修复 Office 格式切换后缀叠加、7z 目录元数据、旧版 Windows SDK `NOMINMAX` 编译、CLI 参数边界及 Office 哈夫曼/CRC 校验问题。

完整历史见 [CHANGELOG.md](CHANGELOG.md)。


## 🌈 Community

- [Linux.Do](https://linux.do) — 本项目非常认可 LinuxDo 社区！
- 感谢 [@mitian233](https://github.com/mitian233) 的原生 macOS 界面贡献；[@xinaovo](https://github.com/xinaovo) 提供的 Linux GUI / AppImage 原型正在 [Issue #2](https://github.com/Henglie/Evihcra/issues/2) 独立跟进。
- 下游项目与致谢：感谢 [@MCDFsteve](https://github.com/MCDFsteve) 提供的第三方原生 UI 移植版 [evihcra-bern](https://github.com/MCDFsteve/evihcra-bern)（基于 Rust 声明式原生 UI 框架 [Bern](https://github.com/AimesSoft/Bern)，通过 FFI 复用本项目 C/C++17 核心，适配 macOS / Windows / Linux / Android / iOS 五端；见 [Issue #15](https://github.com/Henglie/Evihcra/issues/15)）。

## ⭐ Star 趋势

[![Star History Chart](https://api.star-history.com/svg?repos=Henglie/Evihcra&type=Date)](https://www.star-history.com/#Henglie/Evihcra&Date)

## 📚 文档与许可

- [介绍文章](介绍文章.md) · [开发说明](CONTRIBUTING.md) · [压缩率上下限数学证明](docs/BOUNDS_PROOF.md)
- 公开仓库：https://github.com/Henglie/Evihcra
- 作者：恒烈 / Henglie / EternalBlaze。
- 项目采用 [Apache License 2.0](LICENSE)；内置开源组件见 [NOTICE](NOTICE)。
- Copyright © 2026 Henglie.
