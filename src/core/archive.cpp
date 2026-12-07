#include "stream.hpp"
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace evihcra {
namespace {
constexpr std::uint64_t Zip32 = 0xffffffffull;
constexpr std::uint64_t TarOctalMax = 077777777777ull;
constexpr std::int64_t FiletimeEpochDiff = 11644473600LL;
constexpr auto MaxArchiveSize = static_cast<std::uint64_t>(INT64_MAX);
std::uint64_t abs_diff(std::uint64_t a, std::uint64_t b) {
    return a > b ? a - b : b - a;
}
double byte_delta(std::uint64_t a, std::uint64_t b) {
    auto distance = static_cast<double>(abs_diff(a, b));
    return a >= b ? distance : -distance;
}
// Convert a byte budget to a double that never exceeds value or MaxArchiveSize.
double floor_double(std::uint64_t value) {
    static const double max_desired = std::nextafter(static_cast<double>(MaxArchiveSize), 0.0);
    double d = std::min(static_cast<double>(value), max_desired);
    if (static_cast<std::uint64_t>(d) > value)
        d = std::nextafter(d, 0.0);
    return d;
}
struct CivilTime {
    int year = 1980, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};
struct ResolvedTime {
    std::int64_t unix_sec = 0;
    std::uint16_t dos_time = 0, dos_date = 33;
};
bool is_leap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}
int days_in_month(int y, int m) {
    static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && is_leap(y) ? 29 : days[m - 1];
}
std::int64_t days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<unsigned>(d) - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}
void civil_from_days(std::int64_t z, int &y, int &m, int &d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + static_cast<int>(era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    m = static_cast<int>(mp + (mp < 10 ? 3 : -9));
    y += (m <= 2);
}
std::pair<std::uint16_t, std::uint16_t> encode_dos(CivilTime t) {
    if (t.year < 1980)
        return {std::uint16_t{0}, std::uint16_t{33}};
    if (t.year > 2107)
        t = {2107, 12, 31, 23, 59, 58};
    auto dos_time =
        static_cast<std::uint16_t>((t.hour << 11) | (t.minute << 5) | (t.second / 2));
    auto dos_date = static_cast<std::uint16_t>(((t.year - 1980) << 9) | (t.month << 5) | t.day);
    return {dos_time, dos_date};
}
bool decode_dos(std::uint16_t dos_time, std::uint16_t dos_date, CivilTime &out) {
    int year = 1980 + ((dos_date >> 9) & 0x7f);
    int month = (dos_date >> 5) & 0x0f;
    int day = dos_date & 0x1f;
    int hour = (dos_time >> 11) & 0x1f;
    int minute = (dos_time >> 5) & 0x3f;
    int second = (dos_time & 0x1f) * 2;
    if (month < 1 || month > 12 || day < 1 || day > days_in_month(year, month) || hour > 23 ||
        minute > 59 || second > 59)
        return false;
    out = {year, month, day, hour, minute, second};
    return true;
}
#if defined(_WIN32)
CivilTime unix_to_local(std::int64_t unix_sec) {
    std::int64_t ticks =
        unix_sec <= -FiletimeEpochDiff ? 0 : (unix_sec + FiletimeEpochDiff) * 10000000LL;
    ULARGE_INTEGER u{};
    u.QuadPart = static_cast<ULONGLONG>(ticks);
    FILETIME ft{u.LowPart, u.HighPart};
    SYSTEMTIME utc{}, loc{};
    if (FileTimeToSystemTime(&ft, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &loc))
        return {loc.wYear, loc.wMonth, loc.wDay, loc.wHour, loc.wMinute, loc.wSecond};
    auto days = unix_sec >= 0 ? unix_sec / 86400 : (unix_sec - 86399) / 86400;
    auto rem = unix_sec - days * 86400;
    int y = 1980, m = 1, d = 1;
    civil_from_days(days, y, m, d);
    return {y, m, d, static_cast<int>(rem / 3600), static_cast<int>((rem % 3600) / 60),
            static_cast<int>(rem % 60)};
}
std::int64_t local_to_unix(const CivilTime &loc) {
    SYSTEMTIME local_st{};
    local_st.wYear = static_cast<WORD>(loc.year);
    local_st.wMonth = static_cast<WORD>(loc.month);
    local_st.wDay = static_cast<WORD>(loc.day);
    local_st.wHour = static_cast<WORD>(loc.hour);
    local_st.wMinute = static_cast<WORD>(loc.minute);
    local_st.wSecond = static_cast<WORD>(loc.second);
    SYSTEMTIME utc{};
    FILETIME ft{};
    if (TzSpecificLocalTimeToSystemTime(nullptr, &local_st, &utc) &&
        SystemTimeToFileTime(&utc, &ft)) {
        ULARGE_INTEGER u{};
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        auto secs = u.QuadPart / 10000000ULL;
        constexpr auto diff = static_cast<std::uint64_t>(FiletimeEpochDiff);
        return secs >= diff ? static_cast<std::int64_t>(secs - diff)
                            : -static_cast<std::int64_t>(diff - secs);
    }
    return days_from_civil(loc.year, loc.month, loc.day) * 86400LL + loc.hour * 3600LL +
           loc.minute * 60LL + loc.second;
}
#else
std::int64_t current_utc_offset() {
    std::time_t now = std::time(nullptr);
    std::tm loc{}, utc{};
    if (localtime_r(&now, &loc) && gmtime_r(&now, &utc)) {
        auto loc_sec = days_from_civil(loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday) * 86400LL +
                       loc.tm_hour * 3600LL + loc.tm_min * 60LL + loc.tm_sec;
        auto utc_sec = days_from_civil(utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday) * 86400LL +
                       utc.tm_hour * 3600LL + utc.tm_min * 60LL + utc.tm_sec;
        return loc_sec - utc_sec;
    }
    return 0;
}
CivilTime unix_to_local(std::int64_t unix_sec) {
    if (unix_sec >= static_cast<std::int64_t>(std::numeric_limits<std::time_t>::min()) &&
        unix_sec <= static_cast<std::int64_t>(std::numeric_limits<std::time_t>::max())) {
        std::time_t tt = static_cast<std::time_t>(unix_sec);
        std::tm loc{};
        if (localtime_r(&tt, &loc))
            return {loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday, loc.tm_hour, loc.tm_min,
                    std::min(loc.tm_sec, 59)};
    }
    auto shifted = unix_sec + current_utc_offset();
    auto days = shifted >= 0 ? shifted / 86400 : (shifted - 86399) / 86400;
    auto rem = shifted - days * 86400;
    int y = 1980, m = 1, d = 1;
    civil_from_days(days, y, m, d);
    return {y, m, d, static_cast<int>(rem / 3600), static_cast<int>((rem % 3600) / 60),
            static_cast<int>(rem % 60)};
}
std::int64_t local_to_unix(const CivilTime &loc) {
    if (sizeof(std::time_t) >= 8 || (loc.year >= 1970 && loc.year <= 2037)) {
        std::tm tm{};
        tm.tm_year = loc.year - 1900;
        tm.tm_mon = loc.month - 1;
        tm.tm_mday = loc.day;
        tm.tm_hour = loc.hour;
        tm.tm_min = loc.minute;
        tm.tm_sec = loc.second;
        tm.tm_isdst = -1;
        std::time_t tt = std::mktime(&tm);
        if (tt != static_cast<std::time_t>(-1))
            return static_cast<std::int64_t>(tt);
    }
    return days_from_civil(loc.year, loc.month, loc.day) * 86400LL + loc.hour * 3600LL +
           loc.minute * 60LL + loc.second - current_utc_offset();
}
#endif
std::uint64_t unix_to_filetime(std::int64_t unix_sec) {
    if (unix_sec <= -FiletimeEpochDiff)
        return 0;
    return static_cast<std::uint64_t>(unix_sec + FiletimeEpochDiff) * 10000000ULL;
}
ResolvedTime from_unix(std::int64_t unix_sec) {
    auto dos = encode_dos(unix_to_local(unix_sec));
    return {unix_sec, dos.first, dos.second};
}
ResolvedTime parse_custom_mtime(const std::string &raw) {
    std::size_t start = 0, end = raw.size();
    while (start < end && std::isspace(static_cast<unsigned char>(raw[start])))
        ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1])))
        --end;
    std::string s = raw.substr(start, end - start);
    if (s.empty())
        throw Error("mtime_invalid");
    std::size_t at = 0;
    auto digits = [&](std::size_t min_n, std::size_t max_n) -> int {
        std::size_t begin = at;
        int value = 0;
        while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at])) &&
               at - begin < max_n) {
            value = value * 10 + (s[at] - '0');
            ++at;
        }
        if (at - begin < min_n)
            throw Error("mtime_invalid", raw);
        return value;
    };
    CivilTime c;
    c.year = digits(4, 4);
    if (at >= s.size() || (s[at] != '-' && s[at] != '/'))
        throw Error("mtime_invalid", raw);
    char sep = s[at++];
    c.month = digits(1, 2);
    if (at >= s.size() || s[at] != sep)
        throw Error("mtime_invalid", raw);
    ++at;
    c.day = digits(1, 2);
    if (c.year < 1980 || c.year > 2099 || c.month < 1 || c.month > 12 || c.day < 1 ||
        c.day > days_in_month(c.year, c.month))
        throw Error("mtime_invalid", raw);
    if (at < s.size() && (s[at] == ' ' || s[at] == 'T' || s[at] == 't')) {
        if (s[at] == ' ') {
            while (at < s.size() && s[at] == ' ')
                ++at;
        } else {
            ++at;
        }
        c.hour = digits(1, 2);
        if (at >= s.size() || s[at] != ':')
            throw Error("mtime_invalid", raw);
        ++at;
        c.minute = digits(2, 2);
        if (at < s.size() && s[at] == ':') {
            ++at;
            c.second = digits(2, 2);
        }
        if (c.hour > 23 || c.minute > 59 || c.second > 59)
            throw Error("mtime_invalid", raw);
    }
    while (at < s.size() && s[at] == ' ')
        ++at;
    bool has_tz = false;
    std::int64_t tz_offset = 0;
    if (at < s.size()) {
        if (s[at] == 'Z' || s[at] == 'z') {
            has_tz = true;
            ++at;
        } else if (s[at] == '+' || s[at] == '-') {
            has_tz = true;
            int sign = s[at++] == '+' ? 1 : -1;
            int tzh = digits(2, 2);
            if (at < s.size() && s[at] == ':')
                ++at;
            int tzm = digits(2, 2);
            if (tzh > 23 || tzm > 59)
                throw Error("mtime_invalid", raw);
            tz_offset = sign * (tzh * 3600LL + tzm * 60LL);
        } else {
            throw Error("mtime_invalid", raw);
        }
    }
    if (at != s.size())
        throw Error("mtime_invalid", raw);
    if (has_tz) {
        std::int64_t unix_sec = days_from_civil(c.year, c.month, c.day) * 86400LL +
                                c.hour * 3600LL + c.minute * 60LL + c.second - tz_offset;
        if (unix_sec < 0)
            throw Error("mtime_invalid", raw);
        auto dos = encode_dos(unix_to_local(unix_sec));
        return {unix_sec, dos.first, dos.second};
    }
    auto dos = encode_dos(c);
    return {local_to_unix(c), dos.first, dos.second};
}
void resolve_timestamps(Plan &p, const Options &o) {
    if (o.mtime_mode == "fixed") {
        for (auto &m : p.members) {
            m.resolved_mtime_unix = 0;
            m.resolved_dos_time = 0;
            m.resolved_dos_date = 33;
        }
        p.archive_mtime_unix = 0;
        return;
    }
    if (o.mtime_mode == "now" || o.mtime_mode == "custom") {
        ResolvedTime fixed = o.mtime_mode == "custom"
                                 ? parse_custom_mtime(o.custom_mtime)
                                 : from_unix(static_cast<std::int64_t>(
                                       std::chrono::duration_cast<std::chrono::seconds>(
                                           std::chrono::system_clock::now().time_since_epoch())
                                           .count()));
        for (auto &m : p.members) {
            m.resolved_mtime_unix = fixed.unix_sec;
            m.resolved_dos_time = fixed.dos_time;
            m.resolved_dos_date = fixed.dos_date;
        }
        p.archive_mtime_unix = fixed.unix_sec;
        return;
    }
    std::int64_t latest = 0;
    bool has_latest = false;
    for (auto &m : p.members) {
        CivilTime dos_civil;
        if (m.has_source_dos && decode_dos(m.source_dos_time, m.source_dos_date, dos_civil)) {
            m.resolved_dos_time = m.source_dos_time;
            m.resolved_dos_date = m.source_dos_date;
            m.resolved_mtime_unix = local_to_unix(dos_civil);
        } else {
            auto r = from_unix(m.source_mtime_unix);
            m.resolved_mtime_unix = r.unix_sec;
            m.resolved_dos_time = r.dos_time;
            m.resolved_dos_date = r.dos_date;
        }
        if (!has_latest || m.resolved_mtime_unix > latest) {
            latest = m.resolved_mtime_unix;
            has_latest = true;
        }
    }
    p.archive_mtime_unix = has_latest ? latest : 0;
}
bool is_document(const Options &o) {
    return o.format == "docx" || o.format == "xlsx" || o.format == "pptx";
}
bool is_zip(const Options &o) {
    return o.format == "zip" || is_document(o);
}
bool is_seven(const Options &o) {
    return o.format == "7z";
}
bool is_xz(const Options &o) {
    return o.format == "xz" || o.format == "tar.xz";
}
bool is_brotli(const Options &o) {
    return o.format == "br" || o.format == "tar.br";
}
bool is_gzip(const Options &o) {
    return o.format == "gzip" || o.format == "tar.gz";
}
bool is_bzip2_format(const Options &o) {
    return o.format == "bz2" || o.format == "tar.bz2";
}
bool use_lzma(const Options &o) {
    return is_xz(o) || (is_seven(o) && o.codec == "lzma2");
}
bool use_bzip2(const Options &o) {
    return is_bzip2_format(o) || ((is_zip(o) || is_seven(o)) && !is_document(o) && o.codec == "bzip2");
}
std::uint64_t crypt_size(std::uint64_t n, const Options &o, bool directory = false) {
    if (o.encryption == "none" || directory)
        return n;
    if (is_seven(o))
        return align64(n, 16);
    return add64(n, o.encryption == "aes256" ? 28 : 12);
}
void validate(const Options &o) {
    const std::set<std::string> formats{"zip",     "7z",     "gzip",     "zlib", "xz",
                                        "bz2",     "tar.gz", "tar.xz",  "tar.zlib",
                                        "tar.bz2", "docx",   "xlsx",    "pptx",
                                        "br",      "tar.br"};
    if (o.bloatli_quality < 0 || o.bloatli_quality > 11 ||
        (!is_brotli(o) && o.bloatli_quality != 11))
        throw Error("bloatli_level_invalid");
    if (!formats.count(o.format))
        throw Error("format", o.format);
    if (o.codec != "deflate" && o.codec != "lzma2" && o.codec != "bzip2" &&
        !(is_brotli(o) && o.codec == "bloatli"))
        throw Error("codec");
    if (o.codec == "lzma2" && !is_seven(o) && !is_xz(o))
        throw Error("codec");
    if (o.codec == "bzip2" && !is_bzip2_format(o) && !is_seven(o) &&
        !(is_zip(o) && !is_document(o)))
        throw Error("codec");
    if (o.encryption != "none" && o.encryption != "aes256" && o.encryption != "zipcrypto")
        throw Error("encryption");
    if (o.encryption != "none" && !(is_zip(o) || (is_seven(o) && o.encryption == "aes256")))
        throw Error("encryption");
    if (is_document(o) && o.encryption != "none")
        throw Error("document_encryption");
    if (o.encryption != "none" && o.password.empty())
        throw Error("password_required");
    if (o.encryption == "none" && !o.password.empty())
        throw Error("unused_password");
    if (o.password.size() > 1024)
        throw Error("password_length");
    if (is_zip(o) && std::any_of(o.password.begin(), o.password.end(),
                                 [](unsigned char c) { return c < 32 || c > 126; }))
        throw Error("zip_password_ascii");
    if (!std::isfinite(o.target) || o.target <= 0 || !std::isfinite(o.tolerance) ||
        o.tolerance < -1 || (o.maximize && o.pure))
        throw Error("number");
    if (o.target_size) {
        if (!*o.target_size)
            throw Error("number");
        if (*o.target_size > MaxArchiveSize)
            throw Error("size_overflow");
        if (o.maximize || o.pure || o.tolerance >= 0)
            throw Error("number");
    }
    if (o.size_tolerance < -1 || (o.size_tolerance >= 0 && !o.target_size))
        throw Error("number");
    if (o.inputs.empty())
        throw Error("input_required");
    if (o.output.empty() || o.output.filename().empty())
        throw Error("output_required");
    if (fs::exists(o.output) || fs::is_symlink(fs::symlink_status(o.output)))
        throw Error("output_exists", utf8(o.output));
    auto parent = o.output.parent_path();
    if (!parent.empty() && !fs::is_directory(parent))
        throw Error("output_parent");
    if (o.mtime_mode != "source" && o.mtime_mode != "now" && o.mtime_mode != "custom" &&
        o.mtime_mode != "fixed")
        throw Error("argument", o.mtime_mode);
    if (o.mtime_mode == "custom")
        (void)parse_custom_mtime(o.custom_mtime);
    else if (!o.custom_mtime.empty())
        throw Error("argument", o.custom_mtime);
}
std::string name_key(std::string s) {
    if (!s.empty() && s.back() == '/')
        s.pop_back();
#if defined(_WIN32)
    auto wide = fs::u8path(s).wstring();
    int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(),
                          static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr, 0);
    if (n > 0) {
        std::wstring folded(n, L'\0');
        LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(),
                      static_cast<int>(wide.size()), folded.data(), n, nullptr, nullptr, 0);
        return fs::path(folded).u8string();
    }
#endif
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}
void safe_name(const std::string &s) {
    if (s.empty() || s.size() > 65535 || s.front() == '/' || s.find('\\') != std::string::npos ||
        s.find_first_of(":<>\"|?*") != std::string::npos)
        throw Error("name", s);
    std::stringstream input(s);
    std::string part;
    while (std::getline(input, part, '/')) {
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ')
            throw Error("name", s);
        auto stem = name_key(part.substr(0, part.find('.')));
        if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" ||
            (stem.size() == 4 && (stem.substr(0, 3) == "com" || stem.substr(0, 3) == "lpt") &&
             stem[3] >= '1' && stem[3] <= '9'))
            throw Error("name", s);
    }
    for (unsigned char c : s)
        if (c < 32)
            throw Error("name", s);
    utf16le(s);
}
std::vector<Member> collect(const Options &o, const Control &control) {
    std::vector<Member> entries;
    std::set<std::string> names;
    std::uint64_t bytes = 0;
    auto add = [&](const fs::path &path, const std::string &name) {
        control.check();
        if (linklike(path))
            throw Error("link", utf8(path));
        auto status = fs::status(path);
        bool directory = fs::is_directory(status);
        if (!directory && !fs::is_regular_file(status))
            throw Error("input_type", utf8(path));
        auto stored = name + (directory ? "/" : "");
        safe_name(stored);
        if (!names.insert(name_key(stored)).second)
            throw Error("duplicate", stored);
        auto size = directory ? 0 : fs::file_size(path);
        bytes = add64(bytes, size);
        if (o.max_input && bytes > o.max_input)
            throw Error("input_budget");
        Member entry{path, stored, size, directory, fs::last_write_time(path)};
        entry.source_mtime_unix = file_mtime_unix(path);
        entries.push_back(std::move(entry));
    };
    for (auto root : o.inputs) {
        root = fs::absolute(root).lexically_normal();
        if (root.filename().empty())
            root = root.parent_path();
        if (!fs::exists(root))
            throw Error("missing", utf8(root));
        if (root == root.root_path())
            throw Error("name", utf8(root));
        for (auto p = root; !p.empty() && p != p.root_path(); p = p.parent_path())
            if (linklike(p))
                throw Error("link", utf8(p));
        auto prefix = utf8(root.filename());
        add(root, prefix);
        if (fs::is_directory(root))
            for (const auto &entry : fs::recursive_directory_iterator(root))
                add(entry.path(), prefix + "/" + utf8(entry.path().lexically_relative(root)));
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return a.name < b.name; });
    return entries;
}
Bytes seven_uint(std::uint64_t n) {
    for (unsigned i = 0; i < 8; ++i)
        if (n < (1ull << (7 + 7 * i))) {
            Bytes out{static_cast<std::uint8_t>((0xffu << (8 - i)) | (n >> (8 * i)))};
            le(out, n, i);
            return out;
        }
    Bytes out{255};
    le(out, n, 8);
    return out;
}
void su(Bytes &out, std::uint64_t n) {
    append(out, seven_uint(n));
}
Bytes mask(const std::vector<bool> &flags) {
    Bytes out(flags.size() / 8 + (flags.size() % 8 != 0));
    for (std::size_t i = 0; i < flags.size(); ++i)
        if (flags[i])
            out[i / 8] |= 0x80 >> (i % 8);
    return out;
}
Bytes coder(const Bytes &id, const Bytes &properties) {
    Bytes out{static_cast<std::uint8_t>(id.size() | (properties.empty() ? 0 : 32))};
    append(out, id);
    if (!properties.empty()) {
        su(out, properties.size());
        append(out, properties);
    }
    return out;
}
Bytes seven_header(const Plan &p, const Options &o, const std::vector<std::uint32_t> &crcs = {},
                   const std::vector<Bytes> &properties = {}) {
    Bytes pack, folders, sizes, crc;
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < p.members.size(); ++i)
        if (p.members[i].size) {
            ++count;
            su(pack, crypt_size(p.streams[i].packed_size, o));
            bool encrypted = o.encryption == "aes256";
            su(folders, encrypted ? 2 : 1);
            if (encrypted)
                append(folders,
                       coder({6, 0xf1, 7, 1}, properties.empty() ? Bytes(26, 0) : properties[i]));
            append(folders, coder(use_lzma(o)    ? Bytes{0x21}
                                  : use_bzip2(o) ? Bytes{4, 2, 2}
                                                 : Bytes{4, 1, 8},
                                  use_lzma(o) ? Bytes{8} : Bytes{}));
            if (encrypted) {
                su(folders, 1);
                su(folders, 0);
                su(sizes, p.streams[i].packed_size);
            }
            su(sizes, p.members[i].size);
            le(crc, crcs.empty() ? 0 : crcs[i], 4);
        }
    Bytes out{1};
    if (count) {
        append(out, Bytes{4, 6});
        su(out, 0);
        su(out, count);
        out.push_back(9);
        append(out, pack);
        append(out, Bytes{0, 7, 11});
        su(out, count);
        out.push_back(0);
        append(out, folders);
        out.push_back(12);
        append(out, sizes);
        append(out, Bytes{10, 1});
        append(out, crc);
        append(out, Bytes{0, 8, 0, 0});
    }
    out.push_back(5);
    su(out, p.members.size());
    Bytes names{0};
    std::vector<bool> empty, empty_file;
    bool any_empty = false, any_empty_file = false, has_directory = false;
    for (const auto &member : p.members) {
        // 7z stores folder names without a trailing separator; EmptyStream and
        // EmptyFile identify the entries that carry no data stream.
        auto name = member.name;
        if (member.directory && !name.empty() && name.back() == '/')
            name.pop_back();
        has_directory |= member.directory;
        append(names, utf16le(name));
        le(names, 0, 2);
        bool e = member.directory || !member.size;
        empty.push_back(e);
        any_empty |= e;
        if (e) {
            empty_file.push_back(!member.directory);
            any_empty_file |= !member.directory;
        }
    }
    out.push_back(17);
    su(out, names.size());
    append(out, names);
    if (any_empty) {
        auto bits = mask(empty);
        out.push_back(14);
        su(out, bits.size());
        append(out, bits);
        if (any_empty_file) {
            bits = mask(empty_file);
            out.push_back(15);
            su(out, bits.size());
            append(out, bits);
        }
    }
    // MTime (7z FilesInfo property 20, Windows FILETIME UTC). Omitted in
    // "fixed" mode so deterministic legacy file-only output stays unchanged.
    if (o.mtime_mode != "fixed") {
        out.push_back(20);
        su(out, add64(2, mul64(8, p.members.size())));
        out.push_back(1); // all mtimes defined
        out.push_back(0); // not external
        for (const auto &member : p.members)
            le(out, unix_to_filetime(member.resolved_mtime_unix), 8);
    }
    // Attributes: the DOS directory/archive bits plus the Unix mode in the
    // upper half. Readers such as py7zr identify directories from these bits,
    // so write them for folder archives; file-only output stays unchanged.
    if (has_directory) {
        out.push_back(21);
        su(out, add64(2, mul64(4, p.members.size())));
        out.push_back(1); // all attributes defined
        out.push_back(0); // not external
        for (const auto &member : p.members)
            le(out, (member.directory ? 040755u : 0100644u) << 16 |
                        (member.directory ? 0x8010u : 0x8020u),
               4);
    }
    append(out, Bytes{0, 0});
    return out;
}
Bytes aes_extra(unsigned method) {
    Bytes out;
    le(out, 0x9901, 2);
    le(out, 7, 2);
    le(out, 2, 2);
    append(out, std::string("AE"));
    out.push_back(3);
    le(out, method, 2);
    return out;
}
void zip64_extra(Bytes &extra, const Bytes &fields) {
    if (!fields.empty()) {
        le(extra, 1, 2);
        le(extra, fields.size(), 2);
        append(extra, fields);
    }
}
struct ZipEntry {
    std::uint64_t coded = 0, offset = 0;
    unsigned version = 20, method = 0, flags = 0x800;
    bool large_sizes = false, large_offset = false, aes = false, encrypted = false;
    Bytes local_extra, central_extra;
};
ZipEntry zip_entry(const Member &m, const EncodingPlan &plan, const Options &o,
                   std::uint64_t offset) {
    ZipEntry e;
    e.coded = crypt_size(plan.packed_size, o, m.directory);
    e.offset = offset;
    e.method = m.size ? (use_bzip2(o) ? 12 : 8) : 0;
    e.encrypted = !m.directory && o.encryption != "none";
    e.aes = e.encrypted && o.encryption == "aes256";
    e.flags |= e.encrypted ? 1 : 0;
    e.large_sizes = m.size >= Zip32 || e.coded >= Zip32;
    e.large_offset = offset >= Zip32;
    if (e.large_sizes) {
        Bytes fields;
        le(fields, m.size, 8);
        le(fields, e.coded, 8);
        zip64_extra(e.local_extra, fields);
    }
    Bytes fields;
    if (m.size >= Zip32)
        le(fields, m.size, 8);
    if (e.coded >= Zip32)
        le(fields, e.coded, 8);
    if (e.large_offset)
        le(fields, offset, 8);
    zip64_extra(e.central_extra, fields);
    e.version = e.large_sizes || e.large_offset ? 45 : 20;
    if (e.method == 12 && e.version < 46)
        e.version = 46;
    if (e.aes) {
        auto extra = aes_extra(e.method);
        append(e.local_extra, extra);
        append(e.central_extra, extra);
        e.method = 99;
        e.version = 51;
    }
    return e;
}
struct ZipLayout {
    std::uint64_t central_start = 0, central_size = 0, total = 0;
    bool large = false;
};
ZipLayout zip_layout(const Plan &p, const Options &o) {
    ZipLayout layout;
    layout.large = p.members.size() >= 65535;
    for (std::size_t i = 0; i < p.members.size(); ++i) {
        auto &m = p.members[i];
        auto e = zip_entry(m, p.streams[i], o, layout.central_start);
        layout.large |= e.large_sizes || e.large_offset;
        layout.central_start = add64(
            layout.central_start, add64(add64(30 + m.name.size(), e.local_extra.size()), e.coded));
        layout.central_size =
            add64(layout.central_size, 46 + m.name.size() + e.central_extra.size());
    }
    layout.large |= layout.central_start >= Zip32 || layout.central_size >= Zip32;
    layout.total = add64(add64(layout.central_start, layout.central_size), layout.large ? 98 : 22);
    return layout;
}
std::string pax_record(const std::string &key, const std::string &value) {
    std::string body = " " + key + "=" + value + "\n";
    auto length = body.size() + 1;
    while (std::to_string(length).size() + body.size() != length)
        length = std::to_string(length).size() + body.size();
    return std::to_string(length) + body;
}
bool pax_name(const Member &m) {
    return m.name.size() > 100 ||
           std::any_of(m.name.begin(), m.name.end(), [](unsigned char c) { return c >= 128; });
}
std::string pax_payload(const Member &m) {
    std::string result;
    if (pax_name(m))
        result += pax_record("path", m.name);
    if (m.size > TarOctalMax)
        result += pax_record("size", std::to_string(m.size));
    return result;
}
std::uint64_t tar_size(const Plan &p) {
    std::uint64_t size = 1024;
    for (auto &m : p.members) {
        size = add64(size, add64(512, align64(m.size, 512)));
        auto payload = pax_payload(m);
        if (!payload.empty())
            size = add64(size, add64(512, align64(payload.size(), 512)));
    }
    return size;
}
Bytes tar_header(const std::string &name, std::uint64_t size, char type, bool directory = false,
                 std::uint64_t mtime = 0) {
    if (name.size() > 100)
        throw Error("internal");
    Bytes header(512);
    std::copy(name.begin(), name.end(), header.begin());
    auto octal = [&](std::size_t at, unsigned width, std::uint64_t value) {
        std::ostringstream s;
        s << std::oct << std::setfill('0') << std::setw(width - 1) << value;
        auto text = s.str();
        if (text.size() >= width)
            throw Error("size_overflow");
        std::copy(text.begin(), text.end(), header.begin() + at);
    };
    octal(100, 8, directory ? 0755 : 0644);
    octal(108, 8, 0);
    octal(116, 8, 0);
    octal(124, 12, size);
    octal(136, 12, std::min(mtime, TarOctalMax));
    std::fill(header.begin() + 148, header.begin() + 156, ' ');
    header[156] = type;
    std::memcpy(header.data() + 257, "ustar", 5);
    header[263] = '0';
    header[264] = '0';
    unsigned sum = 0;
    for (auto c : header)
        sum += c;
    octal(148, 7, sum);
    header[155] = ' ';
    return header;
}
class TarSource final : public Source {
  public:
    TarSource(const Plan &plan, const Control &control) : plan_(plan), control_(control) {}
    std::size_t read(std::uint8_t *data, std::size_t capacity) override {
        control_.check();
        if (!capacity)
            return 0;
        for (;;) {
            if (at_ < header_.size()) {
                auto n = std::min(capacity, header_.size() - at_);
                std::memcpy(data, header_.data() + at_, n);
                at_ += n;
                return n;
            }
            if (file_) {
                auto n = file_->read(data, capacity);
                if (n)
                    return n;
                file_.reset();
                padding_ = (512 - plan_.members[index_].size % 512) % 512;
                ++index_;
            }
            if (padding_) {
                auto n = static_cast<std::size_t>(std::min<std::uint64_t>(capacity, padding_));
                std::memset(data, 0, n);
                padding_ -= n;
                return n;
            }
            if (index_ == plan_.members.size()) {
                if (tail_ == 1024)
                    return 0;
                auto n = std::min(capacity, 1024 - tail_);
                std::memset(data, 0, n);
                tail_ += n;
                return n;
            }
            const auto &m = plan_.members[index_];
            header_.clear();
            at_ = 0;
            auto payload = pax_payload(m);
            auto name = m.name;
            auto mtime =
                m.resolved_mtime_unix > 0 ? static_cast<std::uint64_t>(m.resolved_mtime_unix) : 0ull;
            if (!payload.empty()) {
                append(header_, tar_header("PaxHeaders/" + std::to_string(index_), payload.size(),
                                           'x', false, mtime));
                append(header_, payload);
                header_.resize(static_cast<std::size_t>(align64(header_.size(), 512)), 0);
                if (pax_name(m))
                    name = "entry-" + std::to_string(index_) + (m.directory ? "/" : "");
            }
            append(header_, tar_header(name, m.size > TarOctalMax ? 0 : m.size,
                                       m.directory ? '5' : '0', m.directory, mtime));
            if (m.directory)
                ++index_;
            else
                file_ = std::make_unique<FileSource>(m, control_);
        }
    }

  private:
    const Plan &plan_;
    Control control_;
    std::size_t index_ = 0, at_ = 0, tail_ = 0;
    std::uint64_t padding_ = 0;
    Bytes header_;
    std::unique_ptr<FileSource> file_;
};
std::uint64_t size_of(const Plan &p, const Options &o) {
    if (is_zip(o))
        return zip_layout(p, o).total;
    if (is_seven(o)) {
        auto size = add64(32, seven_header(p, o).size());
        for (std::size_t i = 0; i < p.members.size(); ++i)
            if (p.members[i].size)
                size = add64(size, crypt_size(p.streams[i].packed_size, o));
        return size;
    }
    if (is_brotli(o))
        return p.streams[0].packed_size;
    if (is_xz(o))
        return xz_size(p.stream_size, p.streams[0]);
    if (is_gzip(o))
        return gzip_size(p.stream_size, p.streams[0]);
    if (is_bzip2_format(o))
        return p.streams[0].packed_size;
    return add64(p.streams[0].packed_size, 6);
}
std::uint64_t raw_size(const Plan &p) {
    std::uint64_t size = 0;
    for (auto &s : p.streams)
        size = add64(size, s.packed_size);
    return size;
}
Checksums encode(Source &source, std::uint64_t size, const EncodingPlan &plan, Sink &output,
                 const Options &o, const Control &control) {
    if (use_lzma(o))
        return stream_lzma2(source, size, plan, output, control);
    if (use_bzip2(o))
        return stream_bzip2(source, size, plan, output, control);
    return stream_deflate(source, size, plan, output, control);
}
class NullSink final : public Sink {
    void write(const std::uint8_t *, std::size_t) override {}
};
void make_zip(AtomicOutput &output, const Plan &p, const Options &o, const Control &control) {
    std::vector<std::uint32_t> crcs;
    crcs.reserve(p.members.size());
    std::uint64_t done = 0;
    for (std::size_t i = 0; i < p.members.size(); ++i) {
        control.check();
        const auto &m = p.members[i];
        if (m.directory && m.zip_source) {
            // A directory may contain a compressed empty stream. Validate its
            // termination and CRC before replacing it with a stored empty entry.
            auto source = member_source(m, control);
            NullSink discard;
            stream_copy(*source, 0, discard, control);
        }
        auto e = zip_entry(m, p.streams[i], o, output.position());
        std::uint32_t prior_crc = 0;
        if (e.encrypted && o.encryption == "zipcrypto") {
            auto source = member_source(m, control);
            NullSink discard;
            prior_crc = stream_copy(*source, m.size, discard, {control.cancelled, {}}).crc32();
        }
        Bytes header;
        le(header, 0x04034b50, 4);
        le(header, e.version, 2);
        le(header, e.flags, 2);
        le(header, e.method, 2);
        le(header, m.resolved_dos_time, 2);
        le(header, m.resolved_dos_date, 2);
        le(header, 0, 4);
        le(header, e.large_sizes ? Zip32 : e.coded, 4);
        le(header, e.large_sizes ? Zip32 : m.size, 4);
        le(header, m.name.size(), 2);
        le(header, e.local_extra.size(), 2);
        append(header, m.name);
        append(header, e.local_extra);
        output.bytes(header);
        auto payload_start = output.position();
        Checksums sums;
        if (!m.directory) {
            auto source = member_source(m, control);
            std::unique_ptr<Sink> encrypted;
            Sink *target = &output;
            if (e.encrypted) {
                encrypted = zip_encrypt_sink(output, o.password, o.encryption, prior_crc, control);
                target = encrypted.get();
            }
            Control progress{control.cancelled, [&](std::uint64_t read, std::uint64_t) {
                                 if (control.progress)
                                     control.progress(add64(done, read), p.stream_size);
                             }};
            sums = m.size ? (use_bzip2(o)
                                 ? stream_bzip2(*source, m.size, p.streams[i], *target, progress)
                                 : stream_deflate(*source, m.size, p.streams[i], *target, progress))
                          : stream_copy(*source, 0, *target, progress);
            if (encrypted)
                encrypted->finish();
            if (e.encrypted && o.encryption == "zipcrypto" && sums.crc32() != prior_crc)
                throw Error("source_changed", m.name);
        }
        if (output.position() - payload_start != e.coded)
            throw Error("internal");
        auto crc = e.aes ? 0 : sums.crc32();
        crcs.push_back(crc);
        if (crc) {
            Bytes value;
            le(value, crc, 4);
            output.patch(add64(e.offset, 14), value);
        }
        done = add64(done, m.size);
        if (control.progress)
            control.progress(done, p.stream_size);
    }
    auto layout = zip_layout(p, o);
    if (output.position() != layout.central_start)
        throw Error("internal");
    std::uint64_t offset = 0;
    for (std::size_t i = 0; i < p.members.size(); ++i) {
        control.check();
        const auto &m = p.members[i];
        auto e = zip_entry(m, p.streams[i], o, offset);
        Bytes entry;
        le(entry, 0x02014b50, 4);
        le(entry, (3 << 8) | e.version, 2);
        le(entry, e.version, 2);
        le(entry, e.flags, 2);
        le(entry, e.method, 2);
        le(entry, m.resolved_dos_time, 2);
        le(entry, m.resolved_dos_date, 2);
        le(entry, crcs[i], 4);
        le(entry, e.coded >= Zip32 ? Zip32 : e.coded, 4);
        le(entry, m.size >= Zip32 ? Zip32 : m.size, 4);
        le(entry, m.name.size(), 2);
        le(entry, e.central_extra.size(), 2);
        le(entry, 0, 6);
        le(entry,
           (static_cast<std::uint32_t>(m.directory ? 040755 : 0100644) << 16) |
               (m.directory ? 16 : 0),
           4);
        le(entry, e.large_offset ? Zip32 : e.offset, 4);
        append(entry, m.name);
        append(entry, e.central_extra);
        output.bytes(entry);
        offset = add64(offset, add64(30 + m.name.size() + e.local_extra.size(), e.coded));
    }
    if (output.position() != add64(layout.central_start, layout.central_size))
        throw Error("internal");
    if (layout.large) {
        auto at = output.position();
        Bytes record;
        le(record, 0x06064b50, 4);
        le(record, 44, 8);
        le(record, 45, 2);
        le(record, 45, 2);
        le(record, 0, 8);
        le(record, p.members.size(), 8);
        le(record, p.members.size(), 8);
        le(record, layout.central_size, 8);
        le(record, layout.central_start, 8);
        le(record, 0x07064b50, 4);
        le(record, 0, 4);
        le(record, at, 8);
        le(record, 1, 4);
        output.bytes(record);
    }
    Bytes end;
    le(end, 0x06054b50, 4);
    le(end, 0, 4);
    le(end, std::min<std::uint64_t>(p.members.size(), 65535), 2);
    le(end, std::min<std::uint64_t>(p.members.size(), 65535), 2);
    le(end, std::min(layout.central_size, Zip32), 4);
    le(end, std::min(layout.central_start, Zip32), 4);
    le(end, 0, 2);
    output.bytes(end);
}
void make_seven(AtomicOutput &output, const Plan &p, const Options &o, const Control &control) {
    output.bytes(Bytes(32));
    std::vector<std::uint32_t> crcs(p.members.size());
    std::vector<Bytes> properties(p.members.size());
    std::uint64_t done = 0;
    for (std::size_t i = 0; i < p.members.size(); ++i) {
        auto &m = p.members[i];
        if (m.directory)
            continue;
        FileSource source(m, control);
        if (!m.size) {
            NullSink discard;
            stream_copy(source, 0, discard, control);
            continue;
        }
        auto start = output.position();
        std::unique_ptr<Sink> encrypted;
        Sink *target = &output;
        if (o.encryption == "aes256") {
            encrypted = seven_encrypt_sink(output, o.password, properties[i], control);
            target = encrypted.get();
        }
        Control progress{control.cancelled, [&](std::uint64_t read, std::uint64_t) {
                             if (control.progress)
                                 control.progress(add64(done, read), p.source_size);
                         }};
        crcs[i] = encode(source, m.size, p.streams[i], *target, o, progress).crc32();
        if (encrypted)
            encrypted->finish();
        if (output.position() - start != crypt_size(p.streams[i].packed_size, o))
            throw Error("internal");
        done = add64(done, m.size);
    }
    auto offset = output.position() - 32;
    auto header = seven_header(p, o, crcs, properties);
    output.bytes(header);
    Bytes start;
    le(start, offset, 8);
    le(start, header.size(), 8);
    le(start, crc32(header), 4);
    Bytes prefix{'7', 'z', 0xbc, 0xaf, 0x27, 0x1c, 0, 4};
    le(prefix, crc32(start), 4);
    append(prefix, start);
    output.patch(0, prefix);
}
std::unique_ptr<Source> wrapper_source(const Plan &p, const Control &control) {
    if (p.uses_tar)
        return std::make_unique<TarSource>(p, control);
    return std::make_unique<FileSource>(p.members[0], control);
}
void make_wrapper(AtomicOutput &output, const Plan &p, const Options &o, const Control &control) {
    auto source = wrapper_source(p, control);
    if (is_brotli(o)) {
        stream_bloatli(*source, p.stream_size, p.streams[0], output, control);
        return;
    }
    if (is_xz(o)) {
        stream_xz(*source, p.stream_size, p.streams[0], output, control);
        return;
    }
    if (is_gzip(o)) {
        std::uint32_t mtime = 0;
        if (o.mtime_mode != "fixed" && p.archive_mtime_unix > 0)
            mtime = p.archive_mtime_unix > static_cast<std::int64_t>(UINT32_MAX)
                        ? UINT32_MAX
                        : static_cast<std::uint32_t>(p.archive_mtime_unix);
        stream_gzip(*source, p.stream_size, p.streams[0], output, control, mtime);
        return;
    }
    if (is_bzip2_format(o)) {
        stream_bzip2(*source, p.stream_size, p.streams[0], output, control);
        return;
    }
    output.bytes({0x78, 1});
    auto raw_start = output.position();
    auto sums = encode(*source, p.stream_size, p.streams[0], output, o, control);
    auto raw = output.position() - raw_start;
    if (raw != p.streams[0].packed_size)
        throw Error("internal");
    Bytes tail;
    be32(tail, sums.adler32());
    output.bytes(tail);
}
} // namespace
std::uint64_t parse_byte_size(const std::string &raw, bool allow_zero) {
    constexpr std::string_view whitespace = " \t\n\r\f\v";
    const auto first = raw.find_first_not_of(whitespace);
    if (first == std::string::npos || raw[first] == '+' || raw[first] == '-')
        throw Error("number");
    const auto end = raw.find_last_not_of(whitespace) + 1;
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto pos = first;
    while (pos < end && is_digit(raw[pos]))
        ++pos;
    const auto integer_end = pos;
    const bool fractional = pos < end && raw[pos] == '.';
    if (fractional) {
        ++pos;
        if (pos == end || !is_digit(raw[pos]))
            throw Error("number");
        while (pos < end && is_digit(raw[pos]))
            ++pos;
    } else if (pos == first) {
        throw Error("number");
    }
    const auto number_end = pos;
    while (pos < end && whitespace.find(raw[pos]) != std::string_view::npos)
        ++pos;
    auto unit = raw.substr(pos, end - pos);
    for (auto &c : unit)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    static constexpr std::pair<std::string_view, std::uint64_t> units[] = {
        {"", 1}, {"b", 1}, {"kb", 1000}, {"mb", 1000000}, {"gb", 1000000000},
        {"tb", 1000000000000}, {"k", 1ull << 10}, {"kib", 1ull << 10},
        {"m", 1ull << 20}, {"mib", 1ull << 20}, {"g", 1ull << 30}, {"gib", 1ull << 30},
        {"t", 1ull << 40}, {"tib", 1ull << 40}};
    std::uint64_t multiplier = 0;
    for (const auto &[suffix, scale] : units)
        if (suffix == unit) {
            multiplier = scale;
            break;
        }
    if (!multiplier || (fractional && multiplier == 1))
        throw Error("number");

    std::uint64_t integer = 0;
    for (auto i = first; i < integer_end; ++i)
        integer = add64(mul64(integer, 10), raw[i] - '0');
    auto bytes = mul64(integer, multiplier);
    if (fractional) {
        // Propagate decimal digits right-to-left in integer arithmetic to round
        // fractional scaled units half-up to the nearest byte without float loss.
        std::uint64_t carry = 0, product = 0;
        for (auto i = number_end; i > integer_end + 1;) {
            product = (raw[--i] - '0') * multiplier + carry;
            carry = product / 10;
        }
        bytes = add64(bytes, carry + (product % 10 >= 5));
    }
    if (bytes > MaxArchiveSize)
        throw Error("size_overflow");
    if (!allow_zero && bytes == 0)
        throw Error("number");
    return bytes;
}
Plan plan_archive(const Options &o, const Control &control) {
    control.check();
    validate(o);
    const bool by_size = o.target_size.has_value();
    Plan p;
    p.repacked_document = is_document(o);
    p.members = p.repacked_document ? read_document(o, control) : collect(o, control);
    std::set<std::string> document_names;
    for (auto &m : p.members) {
        if (p.repacked_document) {
            safe_name(m.name);
            if (!document_names.insert(name_key(m.name)).second)
                throw Error("duplicate", m.name);
        }
        p.source_size = add64(p.source_size, m.size);
    }
    resolve_timestamps(p, o);
    p.uses_tar = o.format.rfind("tar.", 0) == 0;
    p.stream_size = p.uses_tar ? tar_size(p) : p.source_size;
    if (p.repacked_document)
        p.source_size = fs::file_size(o.inputs[0]);
    if (!is_zip(o) && !is_seven(o) && !p.uses_tar &&
        (p.members.size() != 1 || p.members[0].directory))
        throw Error("single_file");
    if (o.max_input && p.stream_size > o.max_input)
        throw Error("input_budget");
    if (is_seven(o) && o.encryption != "none" && !p.source_size)
        throw Error("empty_encryption");
    p.streams.resize(is_zip(o) || is_seven(o) ? p.members.size() : 1);
    for (auto &stream : p.streams)
        stream = {0, 0, 0};
    // Clamp byte targets below 2^63 so double conversion never overshoots INT64_MAX;
    // size mode compares exact integer byte distances (underlying planners take double,
    // so targets above 2^53 bytes still have double-precision step granularity).
    const double desired = by_size ? floor_double(*o.target_size)
                                   : static_cast<double>(p.source_size) * (o.target / 100.0);
    if (!std::isfinite(desired))
        throw Error("size_overflow");
    auto ratio_error = [&](std::uint64_t size) {
        return std::abs(static_cast<long double>(size) - desired);
    };
    // Prefer valid plans within MaxArchiveSize over closer candidates that overflow it.
    auto closer = [&](std::uint64_t size, std::uint64_t best_size) {
        if (size > MaxArchiveSize)
            return best_size > MaxArchiveSize && size < best_size;
        if (best_size > MaxArchiveSize)
            return true;
        return by_size ? abs_diff(size, *o.target_size) < abs_diff(best_size, *o.target_size)
                       : ratio_error(size) < ratio_error(best_size);
    };
    auto at_target = [&](std::uint64_t size) {
        return by_size ? size == *o.target_size : ratio_error(size) == 0;
    };
    // Fat DEFLATE headers and LZMA-coded chunks only once the 0.1.1 templates
    // cannot reach the target for the whole archive, so in-reach targets keep
    // their earlier output byte for byte (xz stages its own search).
    bool wide = o.maximize;
    if (!o.maximize && !o.pure && !is_xz(o) && !is_gzip(o) && !use_bzip2(o) && !is_brotli(o)) {
        try {
            for (std::size_t i = 0; i < p.streams.size(); ++i) {
                auto n = is_zip(o) || is_seven(o) ? p.members[i].size : p.stream_size;
                if (n || !(is_zip(o) || is_seven(o)))
                    p.streams[i] = use_lzma(o)
                                       ? plan_lzma2(n, 0, o.max_blocks, true, false, false)
                                       : plan_deflate(n, 0, o.max_blocks, true, false, false);
            }
            const auto lean_size = size_of(p, o);
            wide = by_size ? *o.target_size > lean_size : desired > static_cast<double>(lean_size);
        } catch (const Error &error) {
            if (error.key != "size_overflow")
                throw;
        }
        for (auto &stream : p.streams)
            stream = {0, 0, 0};
    }
    std::vector<EncodingPlan> best;
    std::uint64_t best_size = 0;
    std::uint64_t last_size = UINT64_MAX;
    for (int pass = 0; pass < 8; ++pass) {
        control.check();
        // XZ, GZIP and Brotli planners price their complete output streams.
        auto available = desired;
        if (!is_xz(o) && !is_gzip(o) && !is_brotli(o)) {
            const auto overhead = size_of(p, o) - raw_size(p);
            available = by_size ? (*o.target_size >= overhead ? floor_double(*o.target_size - overhead)
                                                              : byte_delta(*o.target_size, overhead))
                                : desired - static_cast<double>(overhead);
        }
        for (std::size_t i = 0; i < p.streams.size(); ++i) {
            control.check();
            auto n = is_zip(o) || is_seven(o) ? p.members[i].size : p.stream_size;
            if (!n && (is_zip(o) || is_seven(o)))
                continue;
            if (is_brotli(o)) {
                const int quality = o.bloatli_quality;
                const bool full_trees = quality >= 10;
                const bool dictionary = quality == 9 || quality == 11;
                // Lower presets target 2^quality times the encoded input stream.
                // An explicit archive target can request a smaller stream at any level.
                const bool capped = quality >= 1 && quality <= 7;
                double wanted = available;
                if (capped) {
                    const double preset = std::ldexp(static_cast<double>(n), quality);
                    wanted = o.maximize ? preset : std::min(preset, available);
                }
                auto base =
                    plan_bloatli(n, wanted, o.max_blocks, o.maximize && !capped && quality > 0,
                                 o.pure || quality == 0, full_trees);
                // Below the literal ceiling a dictionary scan cannot improve the size.
                auto threshold = static_cast<long double>(base.packed_size) + (full_trees ? 0 : 82);
                if (dictionary && base.fat_blocks && (o.maximize || wanted > threshold)) {
                    if (o.max_output && base.packed_size > o.max_output)
                        throw Error("output_budget");
                    auto source = wrapper_source(p, control);
                    base = plan_bloatli_dictionary(*source, n, base, wanted, o.maximize,
                                                   !o.max_blocks || base.blocks < o.max_blocks,
                                                   control);
                }
                p.streams[i] = base;
                continue;
            }
            auto share =
                (is_zip(o) || is_seven(o))
                    ? (p.stream_size ? available * (static_cast<double>(n) / p.stream_size) : 0)
                    : available;
            p.streams[i] = is_xz(o)     ? plan_xz(n, available, o.max_blocks, o.maximize, o.pure)
                           : is_gzip(o) ? plan_gzip(n, available, o.max_blocks, o.maximize, o.pure)
                           : use_bzip2(o)
                               ? plan_bzip2(n, share, o.max_blocks, o.maximize, o.pure)
                           : use_lzma(o)
                               ? plan_lzma2(n, share, o.max_blocks, o.maximize, o.pure, wide)
                               : plan_deflate(n, share, o.max_blocks, o.maximize, o.pure, wide);
        }
        auto size = size_of(p, o);
        if (pass == 0 || closer(size, best_size)) {
            best = p.streams;
            best_size = size;
        }
        if (o.maximize || o.pure || is_brotli(o) || size == last_size || at_target(size))
            break;
        last_size = size;
    }
    p.streams = std::move(best);
    p.archive_size = best_size;
    // Discrete codec steps and container overhead can still push a near-INT64_MAX
    // target slightly past MaxArchiveSize; back off the largest stream(s) into range
    // before any multi-file residual pass refines within the limit.
    if (by_size && !o.maximize && !o.pure && p.archive_size > MaxArchiveSize) {
        auto plan_backoff_stream = [&](std::uint64_t n, double wanted) {
            if (is_brotli(o)) {
                const int quality = o.bloatli_quality;
                const bool capped = quality >= 1 && quality <= 7;
                const double target = capped ? std::min(std::ldexp(static_cast<double>(n), quality), wanted)
                                             : wanted;
                return plan_bloatli(n, target, o.max_blocks, false, quality == 0, quality >= 10);
            }
            if (is_xz(o))
                return plan_xz(n, wanted, o.max_blocks, false, false);
            if (is_gzip(o))
                return plan_gzip(n, wanted, o.max_blocks, false, false);
            if (use_bzip2(o))
                return plan_bzip2(n, wanted, o.max_blocks, false, false);
            if (use_lzma(o))
                return plan_lzma2(n, wanted, o.max_blocks, false, false, wide);
            return plan_deflate(n, wanted, o.max_blocks, false, false, wide);
        };
        const bool per_member = is_zip(o) || is_seven(o);
        const double infinity = std::numeric_limits<double>::infinity();
        auto backoff_stream = [&](std::size_t i) {
            const auto n = per_member ? p.members[i].size : p.stream_size;
            const auto initial_stream = p.streams[i];
            const auto initial_size = p.archive_size;
            const std::uint64_t stream_current = (is_xz(o) || is_gzip(o) || is_brotli(o))
                                                     ? initial_size
                                                     : initial_stream.packed_size;
            std::uint64_t step = initial_size - MaxArchiveSize;
            double last_wanted = infinity, high_overflow = infinity, low_valid = -1.0;
            auto best_stream = initial_stream;
            auto best_archive = initial_size;
            std::uint64_t cached_packed = initial_stream.packed_size;
            std::uint64_t cached_size = initial_size;
            auto try_backoff = [&](double wanted) -> std::optional<std::uint64_t> {
                try {
                    const auto candidate = plan_backoff_stream(n, wanted);
                    if (per_member && candidate.packed_size == cached_packed) {
                        p.streams[i] = candidate;
                        return cached_size;
                    }
                    p.streams[i] = candidate;
                    const auto size = size_of(p, o);
                    if (per_member) {
                        cached_packed = candidate.packed_size;
                        cached_size = size;
                    }
                    return size;
                } catch (const Error &e) {
                    if (e.key != "size_overflow")
                        throw;
                    return std::nullopt;
                }
            };
            for (unsigned attempt = 0; attempt < 66; ++attempt) {
                control.check();
                double wanted = stream_current > step ? floor_double(stream_current - step) : 0.0;
                if (wanted >= last_wanted) {
                    if (last_wanted <= 0.0)
                        break;
                    wanted = std::nextafter(last_wanted, 0.0);
                }
                last_wanted = wanted;
                const auto size = try_backoff(wanted);
                if (size && closer(*size, best_archive)) {
                    best_stream = p.streams[i];
                    best_archive = *size;
                }
                if (size && *size <= MaxArchiveSize) {
                    low_valid = wanted;
                    break;
                }
                high_overflow = wanted;
                if (wanted <= 0.0)
                    break;
                step = step <= stream_current / 2 ? step * 2 : stream_current;
            }
            if (low_valid >= 0.0 && std::isfinite(high_overflow) && low_valid < high_overflow) {
                for (unsigned attempt = 0; attempt < 16; ++attempt) {
                    control.check();
                    const double mid = low_valid + (high_overflow - low_valid) * 0.5;
                    if (!(mid > low_valid && mid < high_overflow))
                        break;
                    const auto size = try_backoff(mid);
                    if (size && *size <= MaxArchiveSize) {
                        low_valid = mid;
                        if (closer(*size, best_archive)) {
                            best_stream = p.streams[i];
                            best_archive = *size;
                        }
                    } else {
                        high_overflow = mid;
                    }
                }
            }
            p.streams[i] = best_stream;
            p.archive_size = best_archive;
        };
        if (!per_member) {
            backoff_stream(0);
        } else {
            // Walk non-empty members in O(N) (largest first), tracking coded byte
            // savings so size_of and exact backoff only run once savings cross excess.
            std::vector<std::size_t> candidates;
            for (std::size_t i = 0; i < p.members.size(); ++i)
                if (p.members[i].size > 0)
                    candidates.push_back(i);
            const auto top_count = std::min<std::size_t>(64, candidates.size());
            std::partial_sort(candidates.begin(), candidates.begin() + top_count, candidates.end(),
                              [&](auto a, auto b) { return p.streams[a].packed_size > p.streams[b].packed_size; });
            auto plan_min_stream = [&](std::uint64_t n) {
                return use_bzip2(o) ? plan_bzip2(n, 0.0, o.max_blocks, false, true)
                       : use_lzma(o) ? plan_lzma2(n, 0.0, o.max_blocks, false, true, wide)
                                     : plan_deflate(n, 0.0, o.max_blocks, false, true, wide);
            };
            std::uint64_t excess = p.archive_size - MaxArchiveSize;
            std::uint64_t saved = 0;
            bool dirty = false;
            for (auto i : candidates) {
                control.check();
                const auto previous = p.streams[i];
                const auto min_stream = plan_min_stream(p.members[i].size);
                if (min_stream.packed_size >= previous.packed_size)
                    continue;
                const auto old_coded = crypt_size(previous.packed_size, o);
                const auto new_coded = crypt_size(min_stream.packed_size, o);
                const auto drop = old_coded > new_coded ? old_coded - new_coded : 0;
                if (drop >= excess - saved) {
                    if (dirty) {
                        p.archive_size = size_of(p, o);
                        dirty = false;
                    }
                    if (p.archive_size <= MaxArchiveSize)
                        break;
                    backoff_stream(i);
                    if (p.archive_size <= MaxArchiveSize)
                        break;
                    excess = p.archive_size - MaxArchiveSize;
                    saved = 0;
                } else {
                    p.streams[i] = min_stream;
                    saved += drop;
                    dirty = true;
                }
            }
            if (dirty)
                p.archive_size = size_of(p, o);
        }
    }
    // Carry the whole-container residual into each stream, rather than rounding
    // every proportional share independently. Re-evaluate encryption alignment,
    // 7z VLI and ZIP64 overhead for every accepted change.
    if (!o.maximize && !o.pure && p.streams.size() > 1) {
        // Search a bounded working set of the largest adjustable streams, not
        // N full-container traversals for an N-member archive. This limits the
        // heuristic search effort, not the number or size of supported inputs.
        std::vector<std::size_t> candidates(p.streams.size());
        for (std::size_t i = 0; i < candidates.size(); ++i)
            candidates[i] = i;
        auto count = std::min<std::size_t>(64, candidates.size());
        std::partial_sort(candidates.begin(), candidates.begin() + count, candidates.end(),
                          [&](auto a, auto b) { return p.members[a].size > p.members[b].size; });
        candidates.resize(count);
        for (unsigned pass = 0; pass < 3; ++pass) {
            bool improved = false;
            for (auto i : candidates) {
                control.check();
                if (at_target(p.archive_size))
                    break;
                auto n = p.members[i].size;
                if (!n)
                    continue;
                auto previous = p.streams[i];
                double wanted;
                if (by_size) {
                    const auto delta = abs_diff(p.archive_size, *o.target_size);
                    if (*o.target_size >= p.archive_size) {
                        wanted = floor_double(add64(previous.packed_size, delta));
                    } else {
                        wanted = previous.packed_size >= delta
                                     ? floor_double(previous.packed_size - delta)
                                     : byte_delta(previous.packed_size, delta);
                    }
                } else {
                    wanted = static_cast<double>(previous.packed_size) +
                             desired - static_cast<double>(p.archive_size);
                }
                p.streams[i] = use_bzip2(o)
                                   ? plan_bzip2(n, wanted, o.max_blocks, false, false)
                               : use_lzma(o)
                                   ? plan_lzma2(n, wanted, o.max_blocks, false, false, wide)
                                   : plan_deflate(n, wanted, o.max_blocks, false, false, wide);
                auto size = size_of(p, o);
                if (closer(size, p.archive_size)) {
                    p.archive_size = size;
                    improved = true;
                } else {
                    p.streams[i] = previous;
                }
            }
            if (!improved)
                break;
        }
    }
    if (p.archive_size > MaxArchiveSize)
        throw Error("size_overflow");
    if (o.max_output && p.archive_size > o.max_output)
        throw Error("output_budget");
    if (is_zip(o))
        p.uses_zip64 = zip_layout(p, o).large;
    if (p.source_size)
        p.ratio = static_cast<double>(p.archive_size) * 100 / p.source_size;
    if (by_size) {
        p.size_error = static_cast<std::int64_t>(p.archive_size) -
                       static_cast<std::int64_t>(*o.target_size);
        if (o.size_tolerance >= 0 &&
            abs_diff(p.archive_size, *o.target_size) > static_cast<std::uint64_t>(o.size_tolerance))
            throw Error("tolerance");
    } else {
        if (p.source_size)
            p.error = p.ratio - o.target;
        if (o.tolerance >= 0 && (!p.source_size || (!o.maximize && std::abs(p.error) > o.tolerance)))
            throw Error("tolerance");
    }
    control.check();
    return p;
}
Plan create_archive(const Options &o, const Control &control) {
    auto plan = plan_archive(o, control);
    AtomicOutput output(o.output, control, o.max_output);
    if (is_zip(o))
        make_zip(output, plan, o, control);
    else if (is_seven(o))
        make_seven(output, plan, o, control);
    else
        make_wrapper(output, plan, o, control);
    control.check();
    if (output.position() != plan.archive_size)
        throw Error("internal");
    output.commit();
    return plan;
}
std::string json_escape(const std::string &s) {
    std::string out;
    const char *hex = "0123456789abcdef";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else
            out += c;
    }
    return out;
}
std::string plan_json(const Plan &p, const Options &o, bool written) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << "{\"ok\":true,\"written\":" << (written ? "true" : "false")
        << ",\"format\":\"" << o.format << "\",\"source_bytes\":" << p.source_size
        << ",\"stream_bytes\":" << p.stream_size << ",\"archive_bytes\":" << p.archive_size
        << ",\"target_percent\":";
    if (o.target_size)
        out << "null,\"target_bytes\":" << *o.target_size;
    else
        out << o.target << ",\"target_bytes\":null";
    out << ",\"ratio_percent\":";
    if (p.source_size)
        out << p.ratio;
    else
        out << "null";
    out << ",\"error_percentage_points\":";
    if (!o.target_size && p.source_size && !o.maximize)
        out << p.error;
    else
        out << "null";
    out << ",\"error_bytes\":";
    if (o.target_size)
        out << p.size_error;
    else
        out << "null";
    out << ",\"uses_tar\":" << (p.uses_tar ? "true" : "false")
        << ",\"repacked_document\":" << (p.repacked_document ? "true" : "false")
        << ",\"uses_zip64\":" << (p.uses_zip64 ? "true" : "false") << ",\"mtime_mode\":\""
        << json_escape(o.mtime_mode) << "\"";
    if (o.mtime_mode == "custom")
        out << ",\"custom_mtime\":\"" << json_escape(o.custom_mtime) << "\"";
    out << ",\"output\":\""
        << json_escape(utf8(o.output)) << "\",\"members\":[";
    for (std::size_t i = 0; i < p.members.size(); ++i) {
        if (i)
            out << ',';
        out << "{\"name\":\"" << json_escape(p.members[i].name)
            << "\",\"bytes\":" << p.members[i].size << '}';
    }
    out << "],\"streams\":[";
    for (std::size_t i = 0; i < p.streams.size(); ++i) {
        if (i)
            out << ',';
        auto &e = p.streams[i];
        out << "{\"literal_bits\":" << e.width << ",\"blocks\":" << e.blocks
            << ",\"packed_bytes\":" << e.packed_size << ",\"lower_width_blocks\":" << e.lower_blocks
            << ",\"fat_blocks\":" << e.fat_blocks << ",\"xz_blocks\":" << e.xz_blocks
            << ",\"xz_streams\":" << e.xz_streams << ",\"gzip_members\":" << e.gzip_members;
        if (is_brotli(o))
            out << ",\"codec\":\"bloatli\",\"quality\":" << o.bloatli_quality
                << ",\"dictionary_blocks\":" << e.bloatli_dictionary_blocks
                << ",\"full_mandatory_trees\":" << (e.bloatli_full_trees ? "true" : "false");
        out << '}';
    }
    out << "]}";
    return out.str();
}
std::string current_local_time_string() {
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
                   std::chrono::system_clock::now().time_since_epoch())
                   .count();
    auto c = unix_to_local(static_cast<std::int64_t>(now));
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << std::setfill('0') << std::setw(4) << c.year << '-' << std::setw(2) << c.month << '-'
      << std::setw(2) << c.day << ' ' << std::setw(2) << c.hour << ':' << std::setw(2)
      << c.minute << ':' << std::setw(2) << c.second;
    return s.str();
}
} // namespace evihcra
