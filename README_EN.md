<p align="center"><a href="README.md">简体中文</a> · <b>English</b></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="Evihcra icon" /></p>

<h1 align="center">Evihcra · 不压缩包</h1>

<p align="center"><b>Make files larger—and still extract them normally.</b><br/>Standard archive formats, no meaningless filler. Local processing, native Windows UI and a CLI.</p>

## 📥 Download

- [GitHub Releases · v0.1.0](https://github.com/Henglie/Evihcra/releases/tag/v0.1.0)
- [Baidu Netdisk](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000) · Access code: `0000`
- [Quark Drive](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-en.png" width="96%" alt="Evihcra creates a ZIP archive at an actual ratio of 300.019%" /></p>

**Version 0.1.0** · [Henglie/Evihcra](https://github.com/Henglie/Evihcra)

## ✨ What it does

- Creates **archives larger than the original files**, readable by ordinary extraction software.
- Accepts a target ratio such as `300%`, previews the attainable size, then creates the archive.
- Lets the current encoder template be as inefficient as it can with **Maximize**.
- Streams data and encryption with no default input, output, member-count or block-count cap; uses ZIP64 automatically when needed.
- Writes ZIP, 7z, gzip, zlib, XZ and TAR combinations for folders.
- Offers ZIP AES-256, legacy ZipCrypto and 7z AES-256 password protection.
- Provides a native Win32 + GDI+ interface with Chinese/English, light/dark themes, an accent color, drag-and-drop and cancellation.
- Exposes planning, creation, JSON output and strict ratio tolerance through a CLI for scripts and AI tools.

Use it to study encoding overhead, make archive test fixtures, or just drop in a few files and see how big they get. The extra disk space is very real. 😂

## 🚀 Quick start

1. Open **Evihcra.exe**.
2. Use Add files / Add folder, or drop items into the window.
3. Choose the format, target ratio and encryption on the right.
4. Choose an output filename that does not exist.
5. Select **Preview size** and review the original size, archive size and actual ratio.
6. Select **Create archive**, then extract it with your usual archive tool.

Source files are unchanged and existing outputs are never overwritten. Cancellation stops the current task; only completed output is committed to the destination.

## 📐 What does 300% mean?

**Ratio = final archive bytes / original file bytes × 100%**

`300%` means roughly three times the original size. Yes, bigger is the point here. Container directories, checksums and encryption overhead count toward the final size. Empty folders add no source bytes; entirely empty input has no defined ratio.

The screenshot is from a real run: **208,484 bytes** across three demo files produced a **625,491-byte** ZIP, an actual ratio of **300.019%**. Each extracted file matches its original content.

![The three original demo files and the archive properties of demo-300.zip](docs/images/demo-result.png)

The properties window counts the compressed data; the ratio here uses the complete ZIP file, including its directory and other required overhead.

Not every percentage is exactly representable: code lengths and nonempty block counts are discrete. The UI reports the actual result. For strict requirements, CLI `--tolerance 0.1` allows at most ±0.1 percentage points and rejects an unattainable request before creating a file.

## 📦 Formats

| Format | Input | Codec | Password protection |
|---|---|---|---|
| ZIP | Multiple files, folders and empty entries | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | Multiple files, folders and empty entries | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | One file | DEFLATE | None |
| XZ | One file | LZMA2 | None |
| tar.gz / tar.zlib / tar.xz | Multiple files and folders | TAR + corresponding codec | None |

Unicode filenames are supported. Choose a TAR combination for folder input to gzip, zlib or XZ. ZIP passwords currently require printable ASCII for interoperability; use **7z AES-256 for Unicode passwords**. ZipCrypto is weak legacy protection. 7z currently encrypts file data, leaving filenames visible; empty-only 7z archives cannot use data encryption.

RAR remains under independent open-source research. This build cannot create RAR files and does not invoke an external WinRAR backend.

## 🖼️ Screenshots

| 7z and encryption | About and version |
|---|---|
| ![7z encoding and AES-256 options](docs/images/encryption-en.png) | ![Single-page About with version, author, repository and support](docs/images/about-en.png) |

<details>
<summary>Chinese UI and light theme</summary>

![Chinese dark theme](docs/images/main-dark.png)

![Light theme](docs/images/main-light.png)

</details>

Settings contains language, light/dark/system theme and accent color. `Ctrl+A` selects list entries, `Delete` removes them, `Tab` / `Shift+Tab` moves focus, and `Esc` cancels an active task.

## 🛠️ Run and build

The native Windows application needs no Python, Qt, WebView, 7-Zip or external encryption DLL at runtime. GUI and CLI are separate executables with a statically linked runtime.

To build, install Visual Studio C++ tools, the Windows SDK, CMake and Ninja:

```powershell
./tools/build.ps1 -Arch x64
```

Run `build/windows-x64-release/Evihcra.exe` or `evihcra-cli.exe`. Use `-Arch x86` or `-Arch arm64` for other Windows architectures. Linux supports the CLI. See [CONTRIBUTING.md](CONTRIBUTING.md) for build and validation details.

## ⌨️ CLI

Run these commands from the application directory:

```powershell
.\evihcra-cli.exe plan "documents" -o "documents.zip" --target 300 --json
.\evihcra-cli.exe create "documents" -o "documents.zip" --target 300
.\evihcra-cli.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1
.\evihcra-cli.exe create "documents" -o "documents.7z" --encryption aes256 --ask-password
.\evihcra-cli.exe create "data.bin" -o "maximum.zip" --maximize
```

`formats` reports supported capabilities; `--lang en` selects English messages; `--json` produces machine-readable output. Passwords use `--ask-password` or `--password-stdin`, never a plaintext command-line password argument. See `--help` for all options.

Exit codes: `0` success, `2` invalid arguments or constraints, `3` runtime error, `130` cancelled.

## 📋 Current limits

- Payloads and encryption are streamed through fixed-size buffers. The former 64 MiB / 256 MiB defaults and fixed maximums have been removed. There is no default application limit on input size, output size, member count or block count.
- ZIP64 is automatic for large sizes, offsets or entry counts. Actual disk capacity, filesystem capabilities and format integer ranges still apply. Cancellation or a write failure removes the task's temporary output.
- Optional caller-selected limits remain available as `--max-input-mib`, `--max-output-mib` and `--max-blocks`; all default to `0` (unlimited).
- Real checks include an input larger than 4 GiB producing a roughly 7.5 GiB ZIP64 with independent extraction, and a ZIP64 containing 65,536 members. Payload memory stays bounded; names and directory metadata still grow with entry count.
- Maximization applies to the current template and any explicitly selected task limits, with no claim of a global mathematical optimum. Multi-file ratio planning does not guarantee the globally nearest result.
- File bytes, paths and empty directories are preserved; original timestamps, ACLs and other filesystem metadata are not fully retained.
- Windows x64/x86 and the Linux x64 CLI have runtime checks. GUI validation is primarily on Windows x64. ARM64 is cross-compiled and untested on target hardware; other native GUIs remain unfinished.

## 💖 Privacy and support

Files and passwords stay on your computer. No uploads, networking or telemetry. Only language, theme and accent preferences are saved; passwords are not persisted.

If this slightly ridiculous experiment made you smile, you can buy the author a snack through **About → Support…**. It's entirely optional and doesn't affect any features. The support image is embedded in the executable and works offline, even when the EXE is copied on its own.

## 🧪 Original experiments and examples

The complete package includes [`实验文件/`](实验文件/) (experiment files): the three originals from the article, `notes.txt`, `sample.bin` and `table.csv`, plus the actual [`demo-300.zip`](实验文件/demo-300.zip). The originals total 208,484 bytes; the ZIP is 625,491 bytes. Extract and compare them, or drop the originals into Evihcra to reproduce the example.

## 📝 Changes

### 0.1.0

- Target ratios, size previews, maximization and standard archive creation.
- Streaming encoding/encryption without default file-size, entry or block caps, with automatic ZIP64.
- The article's three original files and matching demo ZIP included in every complete package.
- ZIP / 7z encryption, Unicode filenames, folders and empty entries.
- Compact Win32 + GDI+ UI, two languages, light/dark themes and CLI / JSON.
- Single-page About, version and repository details, embedded support image and information copying.

See [CHANGELOG.md](CHANGELOG.md) for the full record.

## 🌈 Community

- [Linux.Do](https://linux.do) — this project thinks highly of the LinuxDo community!

## 📚 Documentation and license

- [Introduction article (Chinese)](介绍文章.md) · [Development guide](CONTRIBUTING.md)
- Public repository: [Henglie/Evihcra](https://github.com/Henglie/Evihcra) · [Issue tracker](https://github.com/Henglie/Evihcra/issues)
- Author: Henglie / EternalBlaze.
- Licensed under [Apache License 2.0](LICENSE); embedded components are listed in [NOTICE](NOTICE).
- Copyright © 2026 Henglie.
