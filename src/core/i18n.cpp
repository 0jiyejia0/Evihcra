#include "evihcra/core.hpp"
#include <map>
#include <array>
#include <algorithm>
#include <cctype>

namespace evihcra {
const std::vector<std::string> &languages() {
    static const std::vector<std::string> values{"zh", "en", "ja", "ko", "fr", "ru", "ar", "tr"};
    return values;
}
bool supported_language(const std::string &language) {
    return std::find(languages().begin(), languages().end(), language) != languages().end();
}
std::string language_from_locale(const std::string &locale_tag) {
    // Keep only the primary language subtag, lower-cased. Handles both BCP-47
    // ("zh-Hans-CN") and POSIX ("zh_CN.UTF-8") forms.
    std::string tag;
    for (unsigned char c : locale_tag) {
        if (c == '-' || c == '_' || c == '.' || c == '@' || c == ' ')
            break;
        tag.push_back(static_cast<char>(std::tolower(c)));
    }
    if (tag == "zh" || tag == "en" || tag == "ja" || tag == "ko" || tag == "fr" ||
        tag == "ru" || tag == "ar" || tag == "tr")
        return tag;
    // Common legacy aliases that are not the primary subtag.
    if (tag == "ch" || tag == "cn")
        return "zh";
    if (tag == "jp")
        return "ja";
    if (tag == "kr")
        return "ko";
    return "en";
}
std::string language_name(const std::string &language) {
    static const std::map<std::string, std::string> names{
        {"zh", "简体中文"}, {"en", "English"}, {"ja", "日本語"}, {"ko", "한국어"},
        {"fr", "Français"}, {"ru", "Русский"}, {"ar", "العربية"}, {"tr", "Türkçe"}};
    auto i = names.find(language);
    return i == names.end() ? names.at("zh") : i->second;
}
std::string text(const std::string &key, const std::string &language) {
    static const std::map<std::string, std::string> aliases{
        {"maximum_short", "maximum"}, {"preview", "preview_short"}, {"ready", "ready_short"},
        {"ratio_note", "ratio_brief"}};
    auto alias = aliases.find(key);
    if (alias != aliases.end())
        return text(alias->second, language);
    if (key == "help" || key == "ui_help") {
        std::string intro = text("help_intro", language);
        return intro + "\n\nEvihcra <create|plan> INPUT... -o OUTPUT\n"
               "  --format zip|7z|gzip|zlib|xz|bz2|tar.bz2|br|tar.br|tar.gz|tar.xz|tar.zlib|docx|xlsx|pptx\n"
               "  --target 300 --tolerance 0.1 | --target-size 10MiB --size-tolerance 0 | --maximize | --pure\n"
               "  --codec deflate|lzma2|bzip2|bloatli\n"
               "  Bloatli (.br / .tar.br): -q, --quality 0..11 (default 11)\n"
               "  decompress FILE.br [-o FILE] | test FILE.br\n"
               "  --encryption none|aes256|zipcrypto\n"
               "  --mtime source|now|fixed|YYYY-MM-DD[ HH:MM[:SS]]\n"
               "  --ask-password | --password-stdin\n"
               "  --max-blocks N --max-input-mib N --max-output-mib N (0 = ∞)\n"
               "  --json --lang zh|ja|ko|en|fr|ru|ar|tr\n"
               "  formats / --version / --help\n\n" +
               text("budget_note", language) + "\n" + text("zip_password_ascii", language) +
               "\n" + text("output_exists", language) + "\n";
    }
    if (language != "zh" && language != "en" && supported_language(language)) {
        static const std::map<std::string, std::array<const char *, 6>> extra = {
#include "translations.inc"
        };
        auto it = extra.find(key);
        if (it != extra.end()) {
            auto at = std::find(languages().begin() + 2, languages().end(), language);
            return it->second.at(static_cast<std::size_t>(at - languages().begin() - 2));
        }
    }
    using Pair = std::pair<const char *, const char *>;
    static const std::map<std::string, Pair> strings = {
        {"bloatli_decoded", {"已解压", "Decompressed"}},
        {"bloatli_valid", {"数据流完整", "Stream verified"}},
        {"bloatli_save_as", {"解压到", "Save decoded file as"}},
        {"bloatli_decode", {"解压", "Decompress"}},
        {"bloatli_open_tar", {"在归档管理器中打开", "Open in archive manager"}},
        {"bloatli_level", {"Bloatli 等级", "Bloatli level"}},
        {"bloatli_level_invalid", {"Bloatli 等级须为 0 至 11，适用于 .br 或 .tar.br。", "Choose a Bloatli level from 0 to 11 for .br or .tar.br."}},
        {"bloatli_invalid", {"Brotli 数据流损坏、被截断或含多余数据。", "Invalid, truncated, or trailing Brotli data."}},
        {"app", {"不压缩包 Evihcra", "Evihcra"}},
        {"settings", {"设置", "Settings"}},
        {"quit", {"退出", "Quit"}},
        {"edit", {"编辑", "Edit"}},
        {"cut", {"剪切", "Cut"}},
        {"copy", {"复制", "Copy"}},
        {"paste", {"粘贴", "Paste"}},
        {"select_all", {"全选", "Select All"}},
        {"language", {"语言", "Language"}},
        {"remove_short", {"移除", "Remove"}},
        {"archive_options", {"归档选项", "Archive options"}},
        {"format_short", {"格式", "Format"}},
        {"codec_short", {"编码", "Codec"}},
        {"target_short", {"比例 (%)", "Ratio (%)"}},
        {"target_value", {"目标", "Target"}},
        {"target_unit", {"目标单位", "Target unit"}},
        {"maximum_short", {"最大化", "Maximize"}},
        {"ratio_brief", {"300% = 原始体积的 3 倍", "300% = 3× the original size"}},
        {"size_brief", {"指定目标产物大小；实际值受格式约束", "Target archive size; formats use discrete sizes"}},
        {"password_short", {"密码", "Password"}},
        {"password_not_saved", {"密码不会保存", "Password is not saved"}},
        {"mtime_short", {"修改时间", "Modified time"}},
        {"mtime_source", {"源文件时间", "Source file time"}},
        {"mtime_now", {"当前系统时间", "System time"}},
        {"mtime_custom", {"自定义时间", "Custom time"}},
        {"mtime_fixed", {"固定 (1980-01-01)", "Fixed (1980-01-01)"}},
        {"mtime_custom_short", {"指定时间", "Timestamp"}},
        {"mtime_invalid",
         {"修改时间格式无效，请使用 YYYY-MM-DD HH:MM:SS（1980–2099）。",
          "Invalid modification time; use YYYY-MM-DD HH:MM:SS (1980–2099)."}},
        {"preview_short", {"预估体积", "Preview size"}},
        {"zipcrypto_short", {"ZipCrypto（弱保护）", "ZipCrypto (weak)"}},
        {"estimate", {"体积预估", "Size estimate"}},
        {"result", {"生成结果", "Archive result"}},
        {"original_short", {"原始大小", "Original size"}},
        {"archive_size", {"产物大小", "Archive size"}},
        {"calculated_on_preview", {"预估时计算", "On preview"}},
        {"not_applicable", {"不适用", "N/A"}},
        {"item_count", {"已添加 {count} 项", "{count} items"}},
        {"file_name", {"名称", "Name"}},
        {"size", {"大小", "Size"}},
        {"location", {"所在位置", "Location"}},
        {"folder", {"文件夹", "Folder"}},
        {"drop_hint",
         {"将文件或文件夹拖到这里\n也可以使用上方的添加按钮",
          "Drop files or folders here\nor use the Add buttons above"}},
        {"ready_short",
         {"就绪 · 选择文件后可预估体积或生成归档。",
          "Ready · Add files to preview or create an archive."}},
        {"archive_filter", {"归档文件", "Archive files"}},
        {"worker_failed",
         {"无法启动处理线程，请稍后重试。", "Could not start the worker. Please try again."}},
        {"help_menu", {"使用说明", "Help"}},
        {"ui_help",
         {"添加文件或文件夹，设置输出位置、格式和比例，再预估或生成。\n\n比例 = 产物字节 ÷ "
          "原始文件字节 × 100%。目标受格式约束，预估显示实际可达结果。\n\nZIP 密码使用可打印 ASCII "
          "字符；中文密码请用 7z AES-256。\n\n流式处理，无固定输入/输出大小上限；大 ZIP 自动使用 "
          "ZIP64。可选限制参数见 CLI "
          "--help。\n\n列表支持 Ctrl+A 全选、Delete 移除；Tab 在控件间移动，Esc "
          "取消正在执行的任务。",
          "Add files or folders, choose an output, format and ratio, then preview or "
          "create.\n\nRatio = archive bytes / original bytes × 100%. The format constrains "
          "attainable sizes; preview shows the actual result.\n\nUse printable ASCII for ZIP "
          "passwords, or 7z AES-256 for Unicode passwords.\n\nStreaming, without fixed "
          "input/output size limits. Large ZIP archives use ZIP64 automatically. See CLI --help "
          "for optional limits.\n\nCtrl+A selects all list entries; Delete "
          "removes them. Tab moves focus and Esc cancels an active task."}},
        {"subtitle",
         {"把文件压得更大，每一字节都有来处。", "Larger archives. Every byte has a purpose."}},
        {"files", {"输入文件与文件夹", "Files and folders"}},
        {"add_files", {"添加文件", "Add files"}},
        {"add_folder", {"添加文件夹", "Add folder"}},
        {"remove", {"移除选中", "Remove selected"}},
        {"clear", {"清空", "Clear"}},
        {"destination", {"保存到", "Save to"}},
        {"browse", {"浏览…", "Browse…"}},
        {"format_label", {"归档格式", "Archive format"}},
        {"codec_label", {"7z 编码", "7z codec"}},
        {"target_label", {"目标比例 (%)", "Target ratio (%)"}},
        {"target_size_label", {"目标体积", "Target size"}},
        {"ratio_note",
         {"300% = 约三倍体积；实际值受格式与块数约束。",
          "300% = about 3× the original size; formats use discrete block sizes."}},
        {"maximum", {"最大化", "Maximize"}},
        {"encryption_label", {"密码保护", "Encryption"}},
        {"none", {"不加密", "None"}},
        {"password_label", {"密码（不保存）", "Password (never saved)"}},
        {"preview", {"计算预计体积", "Preview size"}},
        {"create", {"生成不压缩包", "Create archive"}},
        {"cancel", {"取消", "Cancel"}},
        {"ready",
         {"添加文件或拖入窗口，然后计算预计体积。", "Add or drop files, then preview the size."}},
        {"working", {"正在处理…", "Working…"}},
        {"cancel_pending", {"正在停止当前任务…", "Stopping the task…"}},
        {"done", {"已生成", "Created"}},
        {"planned", {"预计产物", "Estimated archive"}},
        {"original", {"原始数据", "Original data"}},
        {"actual_ratio", {"实际比例", "Actual ratio"}},
        {"difference", {"与目标相差", "Difference from target"}},
        {"undefined_ratio", {"空输入的比例无定义", "Ratio is undefined for empty input"}},
        {"open_folder", {"打开输出目录", "Open output folder"}},
        {"theme_label", {"外观", "Theme"}},
        {"system", {"跟随系统", "System"}},
        {"light", {"浅色", "Light"}},
        {"dark", {"深色", "Dark"}},
        {"accent", {"主题色…", "Accent…"}},
        {"about", {"关于", "About"}},
        {"about_title", {"关于不压缩包", "About Evihcra"}},
        {"version_label", {"版本", "Version"}},
        {"author_line", {"作者：恒烈 / Henglie / EternalBlaze", "Author: Henglie / EternalBlaze"}},
        {"repository_label", {"公开仓库：Henglie/Evihcra", "Public repository: Henglie/Evihcra"}},
        {"build_date", {"构建日期（UTC）", "Build date (UTC)"}},
        {"architecture", {"架构", "Architecture"}},
        {"compiler", {"编译器", "Compiler"}},
        {"copy_info", {"复制信息", "Copy info"}},
        {"copy_repo", {"复制仓库地址", "Copy repository"}},
        {"copied", {"已复制到剪贴板", "Copied to clipboard"}},
        {"copy_failed",
         {"无法访问剪贴板，请重试。", "Cannot access the clipboard. Please try again."}},
        {"close", {"关闭", "Close"}},
        {"donate", {"投喂…", "Support…"}},
        {"donate_title", {"投喂作者", "Support the author"}},
        {"donate_hint",
         {"微信 / 支付宝扫码投喂。完全自愿，不影响任何功能。",
          "Scan with WeChat / Alipay. Entirely voluntary; all features remain available."}},
        {"donate_offline",
         {"二维码内置于程序，打开此页无需联网。",
          "The image is embedded; opening this page needs no network."}},
        {"resource_missing",
         {"内置资源读取失败，请重新构建程序。",
          "Cannot load the embedded resource. Please rebuild the application."}},
        {"budget_note",
         {"流式处理，无固定文件大小上限；可选限制见 CLI。",
          "Streaming with no fixed file-size cap; optional limits are available in the CLI."}},
        {"cancelled", {"任务已取消，未写入目标文件。", "Cancelled; destination was not written."}},
        {"internal", {"内部长度校验失败。", "Internal size check failed."}},
        {"format", {"该格式尚未实现。", "This format is not implemented."}},
        {"codec", {"当前格式不支持此编码。", "This codec is not supported by the format."}},
        {"encryption",
         {"当前格式不支持所选加密方式。",
          "The selected encryption is unavailable for this format."}},
        {"password_required", {"请提供非空密码。", "A nonempty password is required."}},
        {"unused_password",
         {"提供了密码，但尚未启用加密。", "A password was supplied without enabling encryption."}},
        {"password_length",
         {"密码最多 1024 个 UTF-8 字节。", "Password is limited to 1024 UTF-8 bytes."}},
        {"zip_password_ascii",
         {"为保证解压兼容，ZIP 密码目前限 ASCII 可打印字符；中文密码请使用 7z AES-256。",
          "For portable extraction, ZIP passwords currently require printable ASCII; use 7z "
          "AES-256 for Unicode passwords."}},
        {"number",
         {"请输入有效数值，并检查互斥选项。",
          "Enter a valid number and check mutually exclusive options."}},
        {"budget", {"资源预算超出允许范围。", "Resource limits are outside the supported range."}},
        {"size_overflow",
         {"产物大小超出格式或系统可表示的范围。",
          "The result exceeds the representable size of the format or filesystem interface."}},
        {"input_required", {"请添加输入文件或文件夹。", "Add at least one input file or folder."}},
        {"output_required", {"请选择输出文件。", "Select an output file."}},
        {"output_exists",
         {"目标已存在，请使用新文件名。", "Destination exists; choose a new filename."}},
        {"output_parent", {"输出目录不存在。", "Output directory does not exist."}},
        {"link",
         {"不读取符号链接、联接或重解析点。",
          "Symbolic links, junctions and reparse points are not read."}},
        {"input_type", {"输入不是普通文件或目录。", "Input is not a regular file or directory."}},
        {"name",
         {"名称无法安全写入跨平台归档。",
          "The name cannot be safely stored in a portable archive."}},
        {"duplicate", {"输入存在重名的归档路径。", "Duplicate archive member name."}},
        {"input_budget",
         {"输入（含 TAR 外壳）超出预算。", "Input, including TAR framing, exceeds the budget."}},
        {"output_budget", {"预计产物超出输出预算。", "Estimated output exceeds the budget."}},
        {"missing", {"输入路径不存在。", "Input path does not exist."}},
        {"source_changed",
         {"读取期间源文件已变化，任务终止。",
          "A source file changed while being read; task stopped."}},
        {"read", {"无法读取源文件。", "Cannot read a source file."}},
        {"single_file",
         {"该格式仅接受单文件；目录或多文件请选择 tar.gz / tar.xz / tar.zlib / tar.br。",
          "This format accepts one file; use tar.gz / tar.xz / tar.zlib / tar.br for folders or multiple "
          "files."}},
        {"empty_encryption",
         {"当前 7z 加密不能保护只有空文件和目录的归档。",
          "Current 7z encryption cannot protect an archive containing only empty entries."}},
        {"block_limit",
         {"块数预算不足以容纳输入。", "The block limit cannot accommodate this input."}},
        {"tolerance",
         {"可达结果与目标的差值超出指定容差，未创建文件。",
          "The attainable result is outside the requested tolerance. No file was created."}},
        {"write",
         {"写入失败，请检查空间和权限。", "Write failed; check free space and permissions."}},
        {"commit",
         {"无法提交产物；目标可能已存在或被占用。",
          "Cannot commit output; destination may exist or be in use."}},
        {"crypto",
         {"加密或系统随机数生成失败。", "Encryption or system random generation failed."}},
        {"unicode", {"文本不是有效的 UTF-8。", "Text is not valid UTF-8."}},
        {"argument", {"命令参数无效。", "Invalid command argument."}},
        {"filesystem", {"文件系统操作失败。", "Filesystem operation failed."}},
        {"document_invalid", {"Office ZIP 文档损坏或缺少必需 OPC 部件。", "Invalid Office ZIP document or missing required OPC parts."}},
        {"single_document", {"请选择一个现有 Office 文档。", "Select one existing Office document."}},
        {"document_method", {"不支持该文档 ZIP 的加密或压缩方式。", "Unsupported document ZIP encryption or compression method."}},
        {"document_signed", {"暂不重写带数字签名的 OPC 文档。", "Rewriting digitally signed OPC documents is not supported."}},
        {"document_encryption", {"ZIP 加密会使 Office 文档无法直接打开。", "ZIP encryption prevents direct opening in Office."}},
        {"help_intro", {"添加文件，选择输出格式并设定目标比例或大小，再预估或生成。\n比例 = 产物字节 / 原始字节 × 100。每个块都承载真实数据。\nOffice 格式重编码一个现有文档的内部 ZIP。\n33100% 是单层原始 DEFLATE 流的旧粗估。", "Add files, select an output format and a target ratio or size, then preview or create.\nRatio = output bytes / original bytes × 100. Every block carries real data.\nOffice formats reencode the internal ZIP of one existing document.\n33100% is an older coarse estimate for a single raw DEFLATE stream."}},
        {"help",
         {"用法：evihcra-cli <create|plan> 输入… -o 输出 [选项]\n  --format "
          "zip|7z|gzip|zlib|xz|br|tar.gz|tar.xz|tar.zlib|tar.br\n  --target 300       产物/原始字节 × 100\n  "
          "--tolerance 0.1    允许误差（百分点）；超出则拒绝\n  --maximize        "
          "当前编码模板内最大化\n  --pure            最少非空块\n  --codec deflate|lzma2  "
          "（7z 可选）\n  --encryption none|aes256|zipcrypto\n  --ask-password 或 "
          "--password-stdin\n  --max-blocks N --max-input-mib N --max-output-mib N\n  "
          "（均为可选；默认 0 表示不限制，流式读写，大 ZIP 自动用 ZIP64）\n  "
          "--json --lang zh|en\n  formats / --version / "
          "--help\n目标文件必须尚不存在。默认尽量接近目标；严格要求请指定容差。\n",
          "Usage: evihcra-cli <create|plan> INPUT… -o OUTPUT [options]\n  --format "
          "zip|7z|gzip|zlib|xz|br|tar.gz|tar.xz|tar.zlib|tar.br\n  --target 300       archive/source bytes × "
          "100\n  --tolerance 0.1    maximum error in percentage points\n  --maximize        "
          "maximize within this encoder template\n  --pure            minimum number of "
          "nonempty blocks\n  --codec deflate|lzma2  (7z only)\n  --encryption "
          "none|aes256|zipcrypto\n  --ask-password or --password-stdin\n  --max-blocks N "
          "--max-input-mib N --max-output-mib N\n  (optional; default 0 = unlimited; streaming I/O "
          "and automatic ZIP64)\n  --json --lang zh|en\n  formats / --version / "
          "--help\nDestination must not exist. Approximates the target; use --tolerance for strict "
          "requirements.\n"}}};
    auto it = strings.find(key);
    if (it == strings.end())
        return key;
    return language == "en" && *it->second.second ? it->second.second : it->second.first;
}
} // namespace evihcra
