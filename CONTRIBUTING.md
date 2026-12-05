# 开发与验证

运行版本由 `VERSION` 唯一维护。CMake 生成版本头、Windows 清单和版本资源。修改版本需要项目授权。

图标原图为 `src/windows/assets/icon.png`；替换后运行 `py -3.11 tools/generate_icon.py` 同步多尺寸 ICO、README 图标和哈希表。Pillow 只用于重新生成图标；普通 CMake 构建直接使用已有 ICO，不增加 Python 构建/运行依赖。GUI 与 CLI 均嵌入图标资源。

## 构建

Windows：安装 Visual Studio C++ 工具与 Windows SDK。构建脚本通过 vswhere 定位工具链，在当前进程载入环境，不修改系统 PATH。

```powershell
./tools/build.ps1 -Arch x64
./tools/build.ps1 -Arch x86
./tools/build.ps1 -Arch arm64
```

产物为 `build/windows-<arch>-release/Evihcra.exe`，GUI / CLI 同一程序。ARM64 是交叉构建，脚本不会在 x64 主机执行 ARM64 测试程序。首次更换编译器、控制台编码或损坏的 CMake 缓存时加 `-Fresh`。仅在显式 `-DEVIHCRA_GUI=OFF` 时可单独构建控制台入口 `evihcra-cli.exe`。

使用开发者终端也可运行 `cmake --preset windows-release`、`cmake --build build/windows-x64-release`。x86 / ARM64 preset 需要先载入对应架构环境。

Linux：

```sh
cmake --preset native-release
cmake --build build/native-release --parallel 4
ctest --test-dir build/native-release --output-on-failure
./build/native-release/evihcra-cli --help
```

核心使用 C++17，随源码编译加密库和 Google Brotli 1.2.1 的解码部分。安全随机数由系统 API 提供。Bloatli 编码器位于 `src/core/bloatli.cpp`。

<a id="bloatli-linux"></a>
#### Linux 桌面打开器

安装 Qt 6 Widgets、Concurrent 和 shared-mime-info 后可构建并注册文件管理器入口。以下示例使用本地用户前缀，需将 `~/.local/bin` 加入桌面会话的 PATH。安装仅声明支持两种 MIME 类型，默认处理程序由桌面选择。

```sh
cmake -S . -B build/desktop -DCMAKE_BUILD_TYPE=Release -DEVIHCRA_GUI=ON
cmake --build build/desktop --parallel 4
cmake --install build/desktop --prefix "$HOME/.local"
update-mime-database "$HOME/.local/share/mime"
update-desktop-database "$HOME/.local/share/applications"
```

用 `python3 tests/bloatli.py --exe build/desktop/evihcra-cli` 检查十二档的预测、编码、解码和 TAR 成员。安装 Google 的 `brotli` CLI 后还会交叉验证两个方向。

macOS（需 macOS + Xcode Command Line Tools）：

```sh
cmake -S . -B build/macos -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DEVIHCRA_CLI=OFF
cmake --build build/macos --parallel 3
ctest --test-dir build/macos --output-on-failure
open build/macos/Evihcra.app
build/macos/Evihcra.app/Contents/MacOS/Evihcra --help
```

`.github/workflows/macos.yml` 在 macOS runner 构建 Universal 原生 AppKit 包，并执行核心、独立解码和 GUI 启动检查；产物为 Actions artifact，不自动发布 Release。adhoc 签名不等于 Developer ID 签名或 Apple 公证。

Android：使用 Android Studio JBR 21、Gradle 8.13、AGP 8.11.1、Kotlin 2.1.20、SDK 36、NDK 30.0.14904198、CMake 3.22.1。工程 `platforms/android/` 直接引用根 CMake，共享核心无副本。API 24 起支持 32 位 ABI 的 64 位文件偏移接口，最低 Android 7.0。`ANDROID_HOME` 可指定 SDK；Windows 脚本可复用本机 Gradle 8.13 wrapper 缓存。

```powershell
./tools/build-android.ps1 -Config Debug
./tools/build-android.ps1 -Config Release
./tools/build-android.ps1 -Task connectedDebugAndroidTest
```

Debug APK 含 arm64-v8a / armeabi-v7a / x86_64；Release 默认未签名，需要发布方配置正式签名。应用不申请联网或全盘存储权限；通过 SAF 选择输入/输出，流式复制输入到私有缓存后交核心处理。JNI 与原生文件操作检查不代替真机 SAF、生命周期、RTL 和视觉人工验收。

## 测试

核心检查由 CTest 执行。格式互通脚本用 Python 标准库和独立 7-Zip 解码器，覆盖实际 CLI；脚本只在新建临时目录内生成和解压测试数据。

```powershell
py -3.11 tests/interop.py --exe build/windows-x64-release/Evihcra.exe --sevenzip "C:/Program Files/7-Zip/7z.exe" --report evidence/interop-x64.json
py -3.11 tests/gui_smoke.py --exe build/windows-x64-release/Evihcra.exe --evidence evidence/ui-compact
py -3.11 tests/streaming_limits.py --exe build/windows-x64-release/Evihcra.exe --sevenzip "C:/Program Files/7-Zip/7z.exe" --large --report evidence/streaming/large-x64.json
py -3.11 tests/regression_011.py --exe build/windows-x64-release/Evihcra.exe --report evidence/0.1.1-boundary.json --office
py -3.11 tests/regressions.py --exe build/windows-x64-release/Evihcra.exe --report evidence/regressions.json
py -3.11 tests/localization.py --exe build/windows-x64-release/Evihcra.exe --report evidence/0.1.1-localization.json
```

GUI 自动化另需 pywin32、Pillow 与独立 7-Zip（验证 GUI 生成的 AES ZIP）。它只操作本次创建的进程，并恢复运行前的语言、主题和强调色设置。覆盖列表、条件控件、预估后加密生成、设置菜单结构、焦点循环、取消恢复和短窗口布局。菜单的实际鼠标点击、辅助技术、多显示器 DPI 与人工观感仍须人工验收。

`regressions.py` 同时接入 CTest，检查 CLI 的选项值、`--` 后的文件名、GZIP 后缀识别，以及 Office 文档中的异常 DEFLATE 码表、目录 CRC 和截断流；正常和异常样本由 Python ZIP / zlib 独立校验。Windows GUI 冒烟另外覆盖全部界面格式的后缀互切、重复选择、大小写和 TAR 复合后缀。

流式测试在 Windows 使用 psutil 采样进程内存，在 Linux 也可直接读取 `/proc`。默认覆盖 300 MiB 实际输入、超过 1 GiB 产物、16 GiB 稀疏文件规划和真实取消；`--large` 追加 4 GiB 以上输入的 ZIP64 独立解压及 65,536 成员，需至少 8 GiB 可用测试空间。Linux 额外通过进程文件大小限制制造真实系统写入失败，确认未提交产物且临时文件清理。测试数据都在本次新建临时目录中，完成后移除。

关于页与文档截图由 `tools/capture_screenshots.py` 生成（另需 pefile）。它使用中性演示文件，只捕获本次创建的程序窗口，实际生成并独立解压 ZIP；将 EXE 单独复制到临时目录，验证内嵌许可和投喂图片，并记录截图/EXE 哈希。不会创建仓库或上传图片。

```powershell
py -3.11 tools/capture_screenshots.py --exe build/windows-x64-release/Evihcra.exe --images docs/images --evidence evidence/about-readme
```

软件内关于页为单页面，只放名称、版本、作者、架构、仓库和构建日期，保留复制信息及内置投喂；没有版权信息、许可证和第三方页签或正文。产品介绍维护中文 `README.md`、日/韩/英/法/俄/阿/土七份 `README_*.md` 和 `介绍文章.md`；八语言 README 首屏互链。作者可直接编辑这些文本。公开仓库为 `Henglie/Evihcra`，当前完整发行附件见 [v0.1.2](https://github.com/Henglie/Evihcra/releases/tag/v0.1.2)。

测试脚本不是产品运行依赖；独立解压器不随应用分发。

## 公开源码、内部文件与用户包

文件选择以 [`distribution/manifest.json`](distribution/manifest.json) 为唯一机器清单，未列入的文件默认留在本地。`tools/distribution.py` 核对边界、导出源码，并按清单生成本地完整包及 SHA-256；不提交或上传。

| 类别 | 内容 | GitHub 源码 | 用户包 |
|---|---|---|---|
| 可公开实现 | `src/`、`include/`、`cmake/`、CMake 工程、内置依赖及许可 | 是 | 编译进程序；不带源码 |
| 可公开工程工具 | 清单指定的 `tools/`、`tests/`、格式配置 | 是 | 否 |
| 可公开文档资源 | 八语言 README、介绍文章、CHANGELOG、CONTRIBUTING、图标与中性截图 | 是 | 按用户包清单附带文档和截图 |
| 用户运行产物 | 对应平台的 GUI / CLI | 否，成品另行发行 | 是 |
| 随包实验资源 | `实验文件/` 中文章演示的三个原文件和 `demo-300.zip` | 是，精确列入白名单 | 是，供直接解压比对 |
| 内部记录与原始材料 | 协作规则、进度、授权、内部研究、原资料工作副本、证据、缓存、代理启动脚本 | 否 | 否 |

```powershell
# 核对全部已分类文件；未分类项使命令失败
py -3.11 tools/distribution.py --report evidence/distribution-review.json

# 依据已审清单更新 Git 忽略规则
py -3.11 tools/distribution.py --write-gitignore

# 导出到一个尚不存在的目录，并逐文件核对 SHA-256
py -3.11 tools/distribution.py --source-output .cache/public-source-review --report evidence/source-export.json

# 构建各目标后，生成本地完整包；输出目录必须不存在
py -3.11 tools/distribution.py --package-output dist/0.1.1 --report evidence/package-export.json

# 用 Evihcra 自己编码：其他目标约 10 MiB，Android 完整包约 24 MiB
py -3.11 tools/distribution.py --package-output dist/0.1.1-self --self-encoder build/windows-x64-release/Evihcra.exe --self-size-mib 10 --self-target-size-mib android-test=24 --report evidence/self-package-export.json
```

`.gitignore` 由清单生成，采用默认忽略、逐项放行；不能用它代替对已跟踪 Git 历史的审查。正式源码上传前，必须从白名单导出的独立源码树构建，确保不依赖内部目录。内部 `发布清单.md` 记录授权和发行状态，不进入公开源码。完整包使用各自的程序架构，Windows 为 ZIP，Linux CLI 为 tar.xz 并保留可执行权限。生成后逐成员校验路径、大小及 SHA-256，再做独立解包与入口验证；本地打包不等于已上传发行。

`--self-encoder` 用指定的现用 CLI 编码：Windows 直接生成 ZIP；Linux 先生成保留可执行权限的 TAR，再由 Evihcra 编码为 XZ。目标大小通过真实编码开销达到，不添加填充文件或无效数据。报告记录目标/实际大小、编码器哈希和所有包的 SHA-256。

Android 三 ABI APK 本身已超过 10 MiB，完整包使用 `--self-target-size-mib android-test=24` 编码为约 24 MiB ZIP，保持已验调试签名原样。macOS 在 runner 上执行 `tools/package_macos.py --app build/macos/Evihcra.app --output build/macos-distribution --self-encoder build/macos/Evihcra.app/Contents/MacOS/Evihcra --self-size-mib 10`：先签名，再由自身编码，最后仅恢复 ZIP 中央目录的 Unix 权限字段，不改压缩数据或增加填充。Actions 对独立解包后的实际签名程序验证签名、运行、互通和语言。

## 结构

- `include/evihcra/core.hpp`：共享模型、规划、取消和创建入口；可选任务限制默认 0。
- `src/core/`：64 KiB 数据缓冲、流式 DEFLATE / LZMA2、增量校验、容器/ZIP64、OPC ZIP 输入、加密与八语言文案。
- `src/cli/`：无交互 JSON、密码输入、退出码与取消。
- `src/windows/`：Win32 原生列表/输入、紧凑布局、后台任务；`native_theme` 用 GDI+ 绘制按钮、勾选框、下拉框、列表表头、分组和菜单。
- `src/windows/about.cpp`：单页面关于窗口、复制信息、内置投喂图片；`assets/contribution.jpg` 是构建资源，运行时从 EXE 读取。
- `src/macos/`：AppKit 原生入口、后台任务和内置 CLI；`src/android/`：JNI 适配；`platforms/android/`：Compose M3、SAF 与构建配置。
- `third_party/`：内置依赖、原始许可与文件校验表。
- `实验文件/`：只提供文章演示的 `notes.txt`、`sample.bin`、`table.csv` 和 `demo-300.zip`；完整包根目录的 `SHA256SUMS.txt` 包含这四个文件的校验值。完整实验工程及验证集不随包。

新增格式先明确数据块约束和精确长度模型，再接规划、写入与独立解压验证。不得只改扩展名，不得靠插入无作用的字段或空块达到目标。
