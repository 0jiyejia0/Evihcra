<p align="center"><b>简体中文</b> · <a href="README_EN.md">English</a></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="不压缩包图标" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>把文件压得更大，还能正常解压。</b><br/>不塞无效数据，使用标准归档格式。纯本地运行，原生 Windows 界面，支持命令行。</p>

## 📥 下载

- GitHub Releases：[v0.1.0](https://github.com/Henglie/Evihcra/releases/tag/v0.1.0)
- 百度网盘下载：[https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000)
- 夸克网盘下载：[https://pan.quark.cn/s/886145399d4d](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-dark.png" width="96%" alt="不压缩包深色界面：三个文件以目标 300% 生成 ZIP，实际比例 300.019%" /></p>

## ✨ 它能做什么

- 把文件或文件夹生成 **比原始数据更大的压缩包**，让普通解压软件（如：winrar、7z、360解压、winzip、好压、快压）正常还原原文件。
- 输入目标比例，例如 `300%`，先预估产物大小和实际可达比例，再生成文件。
- 勾选“最大化”，让当前编码模板尽量发挥“低效率”。
- 流式读写与加密，默认不设输入、输出大小或块数上限；大 ZIP 自动使用 ZIP64。
- 创建 ZIP、7z、gzip、zlib、XZ，以及目录用的 TAR 组合格式。
- 使用 ZIP AES-256、ZipCrypto 或 7z AES-256 保护内容。
- CLI 提供预估、生成、JSON 输出和严格误差容限，便于脚本与 AI 调用。

可以拿来研究编码开销、构造归档测试样本、做哈夫曼编码实验，也可以只是拖几个文件进去，看看它到底能膨胀成什么样。

文件是真的会变大，磁盘空间也是真的会占用。😂

## 🚀 怎么用

1. 打开 **Evihcra.exe**。
2. 点“添加文件”或“添加文件夹”，也可以直接拖入窗口。
3. 在右侧选择格式、目标比例和密码保护方式。
4. 在底部选择一个尚不存在的输出文件。
5. 点 **“预估体积”**，查看原始大小、产物大小和实际比例。
6. 点 **“生成不压缩包”**，完成后打开输出目录，用普通解压软件解压。

原始文件不会被修改，已有输出文件不会被覆盖。“取消”会停止当前任务；只有完整完成的产物才会提交到目标位置。

## 📐 300% 是多大？

本项目的比例定义为：

**比例 = 最终归档大小 ÷ 原始文件总大小 × 100%**

`300%` 就是压成大约三倍大。没写反，数字越大，反向压缩效果越明显。最终大小包括容器目录、校验和加密等必要开销；空文件夹不增加分母。所有原始文件均为空时，比例显示为“不适用”。

上图来自实际生成：三个演示文件合计 **208,484 字节**，目标 `300%`，得到 **625,491 字节**的 ZIP，实际比例 **300.019%**。解压后逐文件内容一致。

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
| tar.gz / tar.zlib / tar.xz | 多文件、目录 | TAR + 对应编码 | 无 |

- 中文文件名受支持。gzip、zlib、XZ 的目录输入请选择对应 TAR 组合。
- ZIP 密码目前限可打印 ASCII，避免不同解压器的密码编码差异。**中文密码请选择 7z AES-256**。
- ZipCrypto 是弱旧式兼容保护；7z 当前加密文件数据，文件名仍可见。只有空条目的 7z 不能开启数据加密。
- RAR 仍在独立开源研究中，当前没有 RAR 创建能力，也不调用外部 WinRAR。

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

Windows 使用原生 C++ 程序，运行不需要 Python、Qt、WebView、7-Zip 或外部加密 DLL。GUI 与 CLI 是两个独立入口，均静态链接运行库。

源码构建需要 Visual Studio C++ 工具链、Windows SDK、CMake 与 Ninja：

```powershell
./tools/build.ps1 -Arch x64
```

产物：

- 图形界面：`build/windows-x64-release/Evihcra.exe`
- 命令行：`build/windows-x64-release/evihcra-cli.exe`

`-Arch x86`、`-Arch arm64` 构建其他 Windows 架构。Linux 可构建 CLI。具体步骤和验证方法见 [开发说明](CONTRIBUTING.md)。

## ⌨️ 命令行

下面的命令在程序所在目录运行：

```powershell
# 只预估，不创建文件
.\evihcra-cli.exe plan "资料" -o "资料.zip" --target 300 --json

# 生成归档
.\evihcra-cli.exe create "资料" -o "资料.zip" --target 300

# 比例误差最多 0.1 个百分点
.\evihcra-cli.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1

# 7z 加密，密码交互输入
.\evihcra-cli.exe create "资料" -o "资料.7z" --encryption aes256 --ask-password

# 在当前编码模板内最大化
.\evihcra-cli.exe create "data.bin" -o "maximum.zip" --maximize
```

`formats` 返回支持范围；`--lang en` 切换输出语言；`--json` 返回机器可读结果。密码通过 `--ask-password` 或 `--password-stdin` 输入，没有命令行明文密码参数。`--help` 可查看全部选项。

退出码：`0` 成功，`2` 参数或约束失败，`3` 运行错误，`130` 取消。

## 🧪 大文件与随包实验资源

输入与产物按块读写，不再先装入整个文件，也没有原型时期的 64 MiB / 256 MiB 大小限制。默认不设人为输入/输出上限、成员数量上限或块数上限。需要自行限制任务时，CLI 可指定 `--max-input-mib`、`--max-output-mib`、`--max-blocks`；默认 `0` 均表示不限制。

超过 ZIP32 的文件大小、产物大小、偏移或成员计数会自动使用 ZIP64。实际仍受磁盘可用空间、文件系统和格式整数范围约束；写入失败或取消会清理本次临时产物，不覆盖既有文件。

已实测 4 GiB 以上输入生成约 7.5 GiB ZIP64 并独立解压，以及 65,536 个成员的 ZIP64。数据缓冲保持固定大小；目录和文件名等元数据仍随条目数量增长。

文章里的三个原文件 `notes.txt`、`sample.bin`、`table.csv`，连同实际生成的 [`demo-300.zip`](实验文件/demo-300.zip)，都放在随包的 [`实验文件/`](实验文件/) 里了。可以直接解压比对，也可以把三个原文件拖进程序，自己试一次。

## 📋 当前边界

- “最大化”只针对当前编码模板；若主动设置了任务限制则同时服从该限制，未宣称数学全局最优。多文件比例规划也不保证全局最近解。
- 文件字节、路径和空目录是保真目标；当前不完整保留原时间戳、ACL 等文件系统元数据。
- Windows x64 / x86 与 Linux x64 CLI 已做运行验证；Windows GUI 主要在 x64 验证。ARM64 已交叉构建，尚未做目标设备验收；其他平台原生 GUI 尚未完成。

## 💖 隐私与投喂

文件和密码在本机处理，不上传、不联网、不采集遥测。设置只保存语言、主题和主题色，密码不持久化。

喜欢这个有点离谱的实验，可以在 **“关于 → 投喂…”** 里给作者加个餐。完全自愿，不影响任何功能。二维码已嵌入 EXE，单独复制程序、离线打开也能显示。

## 📝 更新日志

### 0.1.0 

- 版本发布。

完整记录见 [CHANGELOG.md](CHANGELOG.md)。

## 🌈 Community

- [Linux.Do](https://linux.do) — 本项目非常认可 LinuxDo 社区！

## 📚 文档与许可

- [介绍文章](介绍文章.md) · [开发说明](CONTRIBUTING.md)
- 公开仓库：https://github.com/Henglie/Evihcra
- 作者：恒烈 / Henglie / EternalBlaze。
- 项目采用 [Apache License 2.0](LICENSE)；内置开源组件见 [NOTICE](NOTICE)。
- Copyright © 2026 Henglie.
