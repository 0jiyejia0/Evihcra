# 更新记录

## 未发布

- 新增原生 C++ Bloatli 编码器。支持 0–11 级、标准 `.br` / `.tar.br`、流式解码和完整流检查，Linux 桌面可安装 Qt 打开器。

- “最大化”与超出原有上限的目标比例：DEFLATE 新增最宽动态表头（286 个字面量/长度码、30 个距离码、码长码全部 7 位、块结束符 15 位），每字节 2316 位，原始流渐近上限从约 17525% 提高到 28950%；7z LZMA2 改用 1 字节 LZMA 编码块，从约 400% 提高到 1200%；XZ 每字节一个 Block 并使用 SHA-256 校验，从约 400% 提高到约 6200%。
- 目标比例在原模板可达范围内时，产物与 0.1.1 逐字节相同；JSON `streams` 增加 `fat_blocks` 和 `xz_blocks` 字段。
- 已用 Python 3.8/3.13、7-Zip 24.09/26.02、p7zip 16.02、xz-utils 5.2/5.8、Info-ZIP、GNU gzip、pigz、busybox、toybox、libarchive 3.6/3.8、unar、Go、Java、.NET、Rust（miniz_oxide / zlib / zlib-ng / zlib-rs、zip、xz2、lzma-rust2、sevenz-rust）、Node.js、Perl 独立解码验证。Rust lzma-rs 0.3 不支持 XZ 的 SHA-256 校验，无法读取多 Block XZ。
- XZ 的 Block 数受 Index 16 GiB 上限约束（约 86 亿个），超过后不再拆分，不会写出损坏的 Index。

## 0.1.1

- 感谢 @mitian233 的原生 macOS 界面改进（PR #1）：紧凑布局、Finder 拖放及定位输出、真实处理进度、编辑菜单；修正 Office 重编码进度分母。接入时统一图标打包并补充原生工作流和密码清理回归。
- Windows GUI 和 CLI 合并为同一个 `Evihcra.exe`；保留无命令参数启动界面及文件拖入入口，CLI 支持标准输入、重定向、JSON 和退出码。
- DEFLATE 使用相邻合法码表组合，缓存码表；多文件目标规划增加整体误差回收，避免逐文件舍入叠加，并限制搜索工作集以避免成员数的平方级规划成本。随包三个原文件的新产物可精确达到 300%。
- 新增 docx / xlsx / pptx 内部 ZIP 流式解码与重编码，不增加外层归档，保留所有部件的字节和名称；校验 CRC、源文件变化和流结束，失败清理临时产物。Word / Excel / PowerPoint 16.0 实际打开通过；WPS 待验。
- 增加日、韩、法、俄、阿、土语言，共八语言；界面、错误和 CLI 帮助共用内嵌文案，阿拉伯语 RTL，语言偏好持久化，JSON 字段名稳定。
- 新增 macOS AppKit 原生 `.app`、内置 CLI 和 Universal 构建工作流；新增 Android Compose Material 3 + JNI，共享同一核心，三 ABI APK，Android 7.0+。Android 使用私有缓存中转 SAF 文件，当前交付为调试签名测试 APK。
- Android 原子提交改用 `renameat2(RENAME_NOREPLACE)`，适配应用沙盒禁止硬链接的系统策略，仍不覆盖已有产物。
- 明确 33100% 是理论粗上界，不是当前模板的可达极限；增加极限流的分段解码和真实截断检测。未取得反馈原包与中间件，尚不能确认该反馈的根因。
- README 增加 Star History 趋势图，补齐八语言文档并互链；完整发行包由 Evihcra 自身编码，Windows / Linux / macOS 约 10 MiB，Android 三架构完整包约 24 MiB，macOS 保留可执行权限与签名。鸿蒙按用户最新目标延后；RAR、全局最优目标分配及各平台完整人工验收继续保留边界。
