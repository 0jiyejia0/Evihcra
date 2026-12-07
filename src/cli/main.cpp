#include "evihcra/core.hpp"
#include "evihcra/cli.hpp"
#include "evihcra/version.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#ifdef _WIN32
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif
using namespace evihcra;
namespace {
std::atomic_bool cancelled{false};
#ifdef _WIN32
BOOL WINAPI console_signal(DWORD s) {
    if (s == CTRL_C_EVENT || s == CTRL_BREAK_EVENT) {
        cancelled = true;
        return TRUE;
    }
    return FALSE;
}
#else
void signal_handler(int) {
    cancelled.store(true);
}
#endif
double number(const std::string &s) {
    try {
        std::size_t n = 0;
        double v = std::stod(s, &n);
        if (n != s.size() || !std::isfinite(v))
            throw Error("number");
        return v;
    } catch (...) {
        throw Error("number");
    }
}
std::uint64_t unsigned_number(const std::string &s) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        throw Error("number");
    std::uint64_t value = 0;
    for (char digit : s) {
        auto n = static_cast<unsigned>(digit - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - n) / 10)
            throw Error("number");
        value = value * 10 + n;
    }
    return value;
}
std::uint64_t mebibytes(const std::string &s) {
    auto n = unsigned_number(s);
    if (n > std::numeric_limits<std::uint64_t>::max() / (1024 * 1024))
        throw Error("number");
    return n * 1024 * 1024;
}
std::string infer(const fs::path &p) {
    auto s = utf8(p);
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (auto suffix : {"tar.zlib", "tar.gz", "tar.xz", "tar.bz2", "tar.br", "zip", "7z", "zlib",
                        "xz", "bz2", "br", "gz", "gzip", "docx", "xlsx", "pptx"}) {
        std::string ext = "." + std::string(suffix);
        if (s.size() >= ext.size() && s.compare(s.size() - ext.size(), ext.size(), ext) == 0)
            return std::string(suffix) == "gz" ? "gzip" : suffix;
    }
    throw Error("format", utf8(p));
}
std::string read_password(bool interactive, const std::string &lang) {
    if (interactive)
        std::cerr << text("password_label", lang) << ": " << std::flush;
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    bool terminal = GetConsoleMode(input, &mode) != 0;
    if (interactive && !terminal)
        throw Error("argument", "--ask-password requires a terminal");
    if (interactive) {
        SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT);
        wchar_t buf[1025]{};
        DWORD n = 0;
        BOOL ok = ReadConsoleW(input, buf, 1024, &n, nullptr);
        SetConsoleMode(input, mode);
        std::cerr << '\n';
        if (!ok)
            throw Error("read");
        std::wstring p(buf, n);
        SecureZeroMemory(buf, sizeof buf);
        while (!p.empty() && (p.back() == L'\r' || p.back() == L'\n'))
            p.pop_back();
        auto result = fs::path(p).u8string();
        SecureZeroMemory(p.data(), p.size() * sizeof(wchar_t));
        return result;
    }
#else
    termios mode{};
    bool changed = false;
    if (interactive) {
        if (tcgetattr(STDIN_FILENO, &mode) != 0)
            throw Error("argument");
        auto hidden = mode;
        hidden.c_lflag &= ~ECHO;
        changed = tcsetattr(STDIN_FILENO, TCSANOW, &hidden) == 0;
    }
#endif
    std::string p;
    char c;
    while (std::cin.get(c) && c != '\n') {
        p += c;
        if (p.size() > 1024)
            break;
    }
#ifndef _WIN32
    if (changed)
        tcsetattr(STDIN_FILENO, TCSANOW, &mode);
    if (interactive)
        std::cerr << '\n';
#endif
    if (!p.empty() && p.back() == '\r')
        p.pop_back();
    return p;
}
int decode_command(const std::vector<std::string> &args, const std::string &lang, bool json) {
    const bool test = args[1] == "test";
    fs::path input, output;
    std::uint64_t max_input = 0, max_output = 0;
    bool positional = false;
    for (std::size_t i = 2; i < args.size(); ++i) {
        const auto &a = args[i];
        auto value = [&]() -> const std::string & {
            if (++i == args.size())
                throw Error("argument", a);
            return args[i];
        };
        if (!positional && a == "--")
            positional = true;
        else if (!positional && (a == "-o" || a == "--output")) {
            if (test || !output.empty())
                throw Error("argument", a);
            output = fs::u8path(value());
            if (output.empty())
                throw Error("output_required");
        } else if (!positional && a == "--max-input-mib")
            max_input = mebibytes(value());
        else if (!positional && a == "--max-output-mib")
            max_output = mebibytes(value());
        else if (!positional && a == "--lang")
            (void)value();
        else if (!positional && a == "--json")
            continue;
        else if ((!positional && !a.empty() && a[0] == '-') || !input.empty())
            throw Error("argument", a);
        else
            input = fs::u8path(a);
    }
    if (input.empty())
        throw Error("input_required");
    if (!test && output.empty()) {
        auto ext = input.extension().u8string();
        if (ext != ".br" && ext != ".BR" && ext != ".Br" && ext != ".bR")
            throw Error("output_required");
        output = input;
        output.replace_extension();
    }
    const auto result = decode_bloatli(input, output, {&cancelled, {}}, max_input, max_output);
    if (json)
        std::cout << "{\"ok\":true,\"codec\":\"bloatli\",\"input_bytes\":" << result.input_bytes
                  << ",\"decoded_bytes\":" << result.output_bytes
                  << ",\"written\":" << (test ? "false" : "true") << "}\n";
    else
        std::cout << text(test ? "bloatli_valid" : "bloatli_decoded", lang) << " "
                  << result.output_bytes << " B\n";
    return 0;
}
int run(const std::vector<std::string> &args) {
    // Detect the system language; an explicit --lang below overrides it.
    std::string lang;
#ifdef _WIN32
    wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH))
        lang = language_from_locale(utf8(fs::path(locale)));
#else
    const char *env_locale = std::getenv("LC_ALL");
    if (!env_locale || !*env_locale)
        env_locale = std::getenv("LC_MESSAGES");
    if (!env_locale || !*env_locale)
        env_locale = std::getenv("LANG");
    lang = language_from_locale(env_locale ? env_locale : "");
#endif
    if (lang.empty())
        lang = "en";
    bool json = false;
    try {
        // Resolve presentation options before parsing so errors use the requested
        // language/JSON mode, while respecting option values and the -- boundary.
        const std::vector<std::string> valued_options{
            "-o", "--output", "--format", "--quality", "-q", "--level", "--codec",
            "--target", "--tolerance", "--target-size", "--size-tolerance", "--max-blocks",
            "--max-input-mib", "--max-output-mib", "--encryption", "--mtime", "--lang"};
        for (std::size_t i = 2; i < args.size() && args[i] != "--"; ++i) {
            const auto &option = args[i];
            if (option == "--json")
                json = true;
            else if (std::find(valued_options.begin(), valued_options.end(), option) !=
                     valued_options.end() && i + 1 < args.size()) {
                if (option == "--lang")
                    lang = args[i + 1];
                ++i;
            }
        }
        if (!supported_language(lang))
            throw Error("argument", "--lang");
        if (args.size() == 1 || args[1] == "--help" || args[1] == "help") {
            std::cout << text("help", lang);
            return 0;
        }
        if (args[1] == "--version") {
            std::cout << EVIHCRA_VERSION << '\n';
            return 0;
        }
        if (args[1] == "formats") {
            std::cout << "{\"create\":[\"zip\",\"7z\",\"gzip\",\"zlib\",\"xz\",\"bz2\",\"tar.gz\","
                         "\"tar.xz\",\"tar.zlib\",\"tar.bz2\",\"br\",\"tar.br\"],"
                         "\"repack\":[\"docx\",\"xlsx\",\"pptx\"],\"encryption\":{\"zip\":[\"aes256\","
                         "\"zipcrypto\"],\"7z\":[\"aes256\"]},\"zip64\":true,\"bloatli\":{"
                         "\"quality_min\":0,\"quality_max\":11,\"quality_default\":11,"
                         "\"decode\":[\"br\",\"tar.br\"]},\"research\":[\"rar\"]}\n";
            return 0;
        }
        auto command = args[1];
        if (command == "decompress" || command == "test")
            return decode_command(args, lang, json);
        if (command != "create" && command != "plan")
            throw Error("argument", command);
        Options o;
        bool specified = false, ask = false, piped = false, explicit_target = false,
             positional = false, explicit_codec = false, explicit_quality = false;
        bool explicit_target_size = false, explicit_tolerance = false, explicit_size_tolerance = false;
        bool dictionary = false, full_trees = false;
        for (std::size_t i = 2; i < args.size(); ++i) {
            auto a = args[i];
            auto val = [&]() {
                if (i + 1 == args.size())
                    throw Error("argument", a);
                return args[++i];
            };
            if (positional)
                o.inputs.push_back(fs::u8path(a));
            else if (a == "--")
                positional = true;
            else if (a == "-o" || a == "--output")
                o.output = fs::u8path(val());
            else if (a == "--format") {
                o.format = val();
                specified = true;
            } else if (a == "--quality" || a == "-q" || a == "--level" ||
                       a.rfind("--quality=", 0) == 0 || a.rfind("--level=", 0) == 0 ||
                       (a.size() == 2 && a[0] == '-' && a[1] >= '0' && a[1] <= '9') || a == "-Z" ||
                       a == "--best") {
                if (explicit_quality)
                    throw Error("argument", a);
                explicit_quality = true;
                std::string level;
                if (a == "-Z" || a == "--best")
                    level = "11";
                else if (a.find('=') != std::string::npos)
                    level = a.substr(a.find('=') + 1);
                else if (a.size() == 2 && a[1] != 'q')
                    level = a.substr(1);
                else
                    level = val();
                if (level.empty() || level.size() > 2 ||
                    level.find_first_not_of("0123456789") != std::string::npos ||
                    unsigned_number(level) > 11)
                    throw Error("bloatli_level_invalid");
                o.bloatli_quality = static_cast<int>(unsigned_number(level));
            } else if (a == "--brotli-dictionary")
                dictionary = true;
            else if (a == "--brotli-full-trees")
                full_trees = true;
            else if (a == "--codec") {
                o.codec = val();
                explicit_codec = true;
            } else if (a == "--target") {
                o.target = number(val());
                explicit_target = true;
            } else if (a == "--tolerance") {
                o.tolerance = number(val());
                explicit_tolerance = true;
            } else if (a == "--target-size" || a.rfind("--target-size=", 0) == 0) {
                auto value = a == "--target-size" ? val() : a.substr(a.find('=') + 1);
                o.target_size = parse_byte_size(value, false);
                explicit_target_size = true;
            } else if (a == "--size-tolerance" || a.rfind("--size-tolerance=", 0) == 0) {
                auto value = a == "--size-tolerance" ? val() : a.substr(a.find('=') + 1);
                auto bytes = parse_byte_size(value, true);
                o.size_tolerance = static_cast<std::int64_t>(bytes);
                explicit_size_tolerance = true;
            } else if (a == "--max-blocks")
                o.max_blocks = unsigned_number(val());
            else if (a == "--max-input-mib")
                o.max_input = mebibytes(val());
            else if (a == "--max-output-mib")
                o.max_output = mebibytes(val());
            else if (a == "--encryption")
                o.encryption = val();
            else if (a == "--mtime" || a.rfind("--mtime=", 0) == 0) {
                auto v = a.find('=') != std::string::npos ? a.substr(a.find('=') + 1) : val();
                auto lower = v;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lower == "source" || lower == "now" || lower == "fixed") {
                    o.mtime_mode = lower;
                    o.custom_mtime.clear();
                } else {
                    o.mtime_mode = "custom";
                    o.custom_mtime = v;
                }
            } else if (a == "--ask-password")
                ask = true;
            else if (a == "--password-stdin")
                piped = true;
            else if (a == "--maximize")
                o.maximize = true;
            else if (a == "--pure")
                o.pure = true;
            else if (a == "--lang")
                lang = val();
            else if (a == "--json")
                json = true;
            else if (!a.empty() && a[0] == '-')
                throw Error("argument", a);
            else
                o.inputs.push_back(fs::u8path(a));
        }
        if (!supported_language(lang))
            throw Error("argument", "--lang");
        if (ask && piped)
            throw Error("argument", "--ask-password / --password-stdin");
        if (explicit_target && explicit_target_size)
            throw Error("argument", "--target / --target-size");
        if (o.maximize && explicit_target)
            throw Error("argument", "--maximize / --target");
        if (o.maximize && explicit_target_size)
            throw Error("argument", "--maximize / --target-size");
        if (o.pure && explicit_target_size)
            throw Error("argument", "--pure / --target-size");
        if (explicit_tolerance && explicit_target_size)
            throw Error("argument", "--tolerance / --target-size");
        if (explicit_size_tolerance && !explicit_target_size)
            throw Error("argument", "--size-tolerance");
        if (!specified && !o.output.empty())
            o.format = infer(o.output);
        if (o.format == "br" || o.format == "tar.br") {
            if (explicit_codec && o.codec != "bloatli" && o.codec != "brotli")
                throw Error("codec");
            o.codec = "bloatli";
            if (dictionary || full_trees) {
                if (explicit_quality)
                    throw Error("argument");
                o.bloatli_quality = dictionary && full_trees ? 11 : full_trees ? 10 : 9;
            }
            if (o.pure) {
                if ((explicit_quality && o.bloatli_quality != 0) || full_trees || dictionary)
                    throw Error("argument");
                o.bloatli_quality = 0;
            } else if (!explicit_target && !explicit_target_size) {
                o.maximize = true;
            }
        } else if (explicit_quality || dictionary || full_trees) {
            throw Error("bloatli_level_invalid");
        }
        if (ask || piped)
            o.password = read_password(ask, lang);
        Control ctl{&cancelled, {}};
        auto result = command == "plan" ? plan_archive(o, ctl) : create_archive(o, ctl);
        std::fill(o.password.begin(), o.password.end(), '\0');
        if (json)
            std::cout << plan_json(result, o, command == "create") << '\n';
        else {
            std::cout << text(command == "create" ? "done" : "planned", lang) << ": "
                      << utf8(o.output) << "\n"
                      << text("original", lang) << ": " << result.source_size << " B\n"
                      << text("planned", lang) << ": " << result.archive_size << " B\n";
            if (result.source_size)
                std::cout << text("actual_ratio", lang) << ": " << std::fixed
                          << std::setprecision(4) << result.ratio << "%\n";
            else
                std::cout << text("undefined_ratio", lang) << '\n';
            if (o.target_size)
                std::cout << text("target_size_label", lang) << ": " << *o.target_size << " B\n"
                          << text("difference", lang) << ": " << (result.size_error >= 0 ? "+" : "")
                          << result.size_error << " B\n";
        }
        return 0;
    } catch (const Error &e) {
        if (json)
            std::cerr << "{\"ok\":false,\"error\":\"" << e.key << "\",\"message\":\""
                      << json_escape(text(e.key, lang)) << "\",\"detail\":\""
                      << json_escape(e.what() == e.key ? "" : e.what()) << "\"}\n";
        else
            std::cerr << text(e.key, lang) << " " << (e.what() == e.key ? "" : e.what()) << '\n';
        return e.key == "cancelled" ? 130 : 2;
    } catch (const std::exception &e) {
        if (json)
            std::cerr << "{\"ok\":false,\"error\":\"filesystem\",\"message\":\""
                      << json_escape(text("filesystem", lang)) << "\",\"detail\":\""
                      << json_escape(e.what()) << "\"}\n";
        else
            std::cerr << text("filesystem", lang) << " " << e.what() << '\n';
        return 3;
    }
}
} // namespace
int evihcra::run_cli(const std::vector<std::string> &args) {
    cancelled = false;
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleCtrlHandler(console_signal, TRUE);
#else
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);
#endif
    return run(args);
}
