#include "evihcra/core.hpp"
#include "evihcra/cli.hpp"
#include "evihcra/version.hpp"
#include <algorithm>
#include <cmath>
#include <csignal>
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
    for (auto suffix : {"tar.zlib", "tar.gz", "tar.xz", "tar.bz2", "zip", "7z", "zlib", "xz",
                        "bz2", "gz", "docx", "xlsx", "pptx"}) {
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
int run(const std::vector<std::string> &args) {
    std::string lang = "zh";
    bool json = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--json")
            json = true;
        if (args[i] == "--lang" && i + 1 < args.size())
            lang = args[i + 1];
    }
    try {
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
            std::cout << "{\"create\":[\"zip\",\"7z\",\"gzip\",\"zlib\",\"xz\",\"bz2\",\"tar.gz\",\"tar."
                          "xz\",\"tar.zlib\",\"tar.bz2\"],\"repack\":[\"docx\",\"xlsx\",\"pptx\"],\"encryption\":{\"zip\":[\"aes256\",\"zipcrypto\"],"
                         "\"7z\":[\"aes256\"]},\"zip64\":true,\"research\":[\"rar\"]}\n";
            return 0;
        }
        auto command = args[1];
        if (command != "create" && command != "plan")
            throw Error("argument", command);
        Options o;
        bool specified = false, ask = false, piped = false, explicit_target = false,
             positional = false;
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
            } else if (a == "--codec")
                o.codec = val();
            else if (a == "--target") {
                o.target = number(val());
                explicit_target = true;
            } else if (a == "--tolerance")
                o.tolerance = number(val());
            else if (a == "--max-blocks")
                o.max_blocks = unsigned_number(val());
            else if (a == "--max-input-mib")
                o.max_input = mebibytes(val());
            else if (a == "--max-output-mib")
                o.max_output = mebibytes(val());
            else if (a == "--encryption")
                o.encryption = val();
            else if (a == "--ask-password")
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
        if ((o.maximize && explicit_target) || (ask && piped) || !supported_language(lang))
            throw Error("argument");
        if (!specified && !o.output.empty())
            o.format = infer(o.output);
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
