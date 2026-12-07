#include "evihcra/core.hpp"
#include "evihcra/version.hpp"
#include "evihcra/cli.hpp"
#include "native_theme.hpp"
#include "about.hpp"
#include "app_icon.hpp"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <cmath>
#include <deque>
#include <iomanip>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <thread>
#include <cstdio>
#include <iostream>
#include <io.h>
#include <fcntl.h>

using namespace evihcra;
namespace {
constexpr UINT Completed = WM_APP + 1;
enum Id {
    Files = 100,
    AddFiles,
    AddFolder,
    Remove,
    Clear,
    Output,
    Browse,
    Format,
    Codec,
    Target,
    Maximum,
    Encryption,
    Password,
    Preview,
    Create,
    Cancel,
    OpenFolder,
    ThemeLegacy,
    LanguageLegacy,
    AccentLegacy,
    About,
    Status,
    Progress,
    Settings,
    Count,
    Level,
    TimeMode,
    CustomTime,
    TargetUnit,
    Side = 150,
    Group,
    ResultGroup,
    OriginalValue,
    PackedValue,
    RatioValue,
    LOutput = 200,
    LFormat,
    LCodec,
    LTarget,
    LRatio,
    LEncryption,
    LPassword,
    LOriginal,
    LPacked,
    LActual,
    LLevel,
    LTimeMode,
    LCustomTime,
    ThemeSystem = 310,
    ThemeLight,
    ThemeDark,
    LanguageZh = 320,
    LanguageEn,
    Accent = 330,
    Help
};
struct Result {
    Plan plan;
    Options options;
    bool written = false;
    std::string error, detail;
};
struct InputRow {
    fs::path path;
    bool directory = false;
    std::uint64_t size = 0;
};
struct App {
    HWND window = nullptr, side = nullptr;
    HINSTANCE instance = nullptr;
    std::map<int, HWND> c;
    ui::Theme appearance;
    ui::WindowIcons icons;
    HBRUSH background = nullptr, field = nullptr;
    int dpi = 96, theme = 0, sideScroll = 0, sideContent = 0;
    bool busy = false, closing = false, sizing = false, translating = false;
    bool showingBloatli = false, inactiveMaximum = true;
    std::wstring savedRatio = L"300", savedSize = L"10";
    bool usingSize = false;
    std::string lang = "zh";
    std::thread worker;
    std::atomic_bool cancelled{false};
    std::atomic<std::uint64_t> inputDone{0}, inputTotal{0};
    std::vector<InputRow> inputs;
    fs::path lastOutput;
    std::optional<Result> result;
    std::wstring status;
    RECT optionBounds{}, resultBounds{};
} app;
const std::vector<std::string> formats{"zip",      "7z",   "gzip", "zlib", "xz", "tar.gz", "tar.xz",
                                       "tar.zlib", "docx", "xlsx", "pptx", "br", "tar.br"};
std::wstring wide(const std::string &s) {
    return fs::u8path(s).wstring();
}
std::wstring tr(const std::string &key) {
    return wide(text(key, app.lang));
}
int px(int n) {
    return MulDiv(n, app.dpi, 96);
}
std::wstring value(int id) {
    int n = GetWindowTextLengthW(app.c.at(id));
    std::wstring s(static_cast<std::size_t>(n) + 1, L'\0');
    GetWindowTextW(app.c.at(id), s.data(), n + 1);
    s.resize(n);
    return s;
}
void set(int id, const std::wstring &s) {
    SetWindowTextW(app.c.at(id), s.c_str());
}
int selection(int id) {
    return static_cast<int>(SendMessageW(app.c.at(id), CB_GETCURSEL, 0, 0));
}
std::string selected_target_unit() {
    static constexpr const char *units[] = {"%", "B", "KiB", "MiB", "GiB", "KB", "MB", "GB"};
    int unit = selection(TargetUnit);
    return unit >= 0 && static_cast<std::size_t>(unit) < std::size(units) ? units[unit] : "%";
}
bool selected_using_size() {
    return selected_target_unit() != "%";
}
std::string selected_format() {
    return formats.at(static_cast<std::size_t>(std::max(0, selection(Format))));
}
// Bloatli is the project's Brotli codec; only .br and .tar.br carry a level.
bool selected_bloatli() {
    auto f = selected_format();
    return f == "br" || f == "tar.br";
}
int selected_level() {
    return std::clamp(selection(Level), 0, 11);
}
bool selected_has_mtime() {
    auto f = selected_format();
    return f != "zlib" && f != "xz" && f != "bz2" && f != "br";
}
std::string selected_mtime_mode() {
    static constexpr const char *modes[] = {"source", "now", "custom", "fixed"};
    return modes[std::clamp(selection(TimeMode), 0, 3)];
}
std::wstring format_extension(const std::string &f) {
    return wide(f == "gzip" ? "gz" : f);
}
fs::path output_for_format(const fs::path &path, const std::string &format) {
    auto name = path.filename().wstring();
    std::size_t matched = 0;
    auto match = [&](const std::wstring &suffix) {
        if (suffix.size() > matched && name.size() >= suffix.size() &&
            _wcsicmp(name.c_str() + name.size() - suffix.size(), suffix.c_str()) == 0)
            matched = suffix.size();
    };
    // Use the format list itself so new formats cannot silently accumulate suffixes.
    // Match the longest extension first: .tar.gz is one suffix, not just .gz.
    for (const auto &supported : formats)
        match(L"." + format_extension(supported));
    match(L".gzip");
    name.resize(name.size() - matched);
    return path.parent_path() / (name + L"." + format_extension(format));
}
std::wstring readable_size(std::uint64_t n) {
    if (n < 1024)
        return std::to_wstring(n) + L" B";
    const wchar_t *units[] = {L"KiB", L"MiB", L"GiB", L"TiB", L"PiB", L"EiB"};
    double size = static_cast<double>(n) / 1024;
    unsigned i = 0;
    while (size >= 1024 && i < 5) {
        size /= 1024;
        ++i;
    }
    std::wostringstream s;
    s << std::fixed << std::setprecision(size < 10 ? 2 : 1) << size << L" " << units[i];
    return s.str();
}
std::wstring percentage(double n) {
    std::wostringstream s;
    s << std::fixed << std::setprecision(3) << n << L"%";
    return s.str();
}
void combo(int id, const std::vector<std::wstring> &items, int selected) {
    HWND h = app.c.at(id);
    SendMessageW(h, CB_RESETCONTENT, 0, 0);
    for (auto &s : items)
        SendMessageW(h, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
    SendMessageW(h, CB_SETCURSEL, std::clamp(selected, 0, static_cast<int>(items.size()) - 1), 0);
    SendMessageW(h, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), px(21));
    SendMessageW(h, CB_SETITEMHEIGHT, 0, px(23));
}
void layout();
int caption_width(int id, int minimum = 0) {
    HDC dc = GetDC(app.window);
    auto old = SelectObject(dc, app.appearance.font);
    auto caption = value(id);
    RECT size{};
    DrawTextW(dc, caption.data(), static_cast<int>(caption.size()), &size,
              DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
    ReleaseDC(app.window, dc);
    return std::max(minimum, MulDiv(size.right - size.left, 96, app.dpi) + 22);
}
void refresh_enabled();
void render_result();
void refresh_files();
void invalidate_result() {
    if (app.translating || app.busy)
        return;
    app.result.reset();
    app.status.clear();
    render_result();
}
void load_settings() {
    // Detect the system UI language first; a saved preference below overrides it.
    wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH))
        app.lang = language_from_locale(fs::path(locale).u8string());
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\EternalBlaze\\Evihcra", 0, KEY_QUERY_VALUE,
                      &key) != ERROR_SUCCESS)
        return;
    DWORD n = 4, v = 0;
    if (RegQueryValueExW(key, L"Theme", nullptr, nullptr, reinterpret_cast<BYTE *>(&v), &n) ==
            ERROR_SUCCESS &&
        v <= 2)
        app.theme = static_cast<int>(v);
    n = 4;
    if (RegQueryValueExW(key, L"Accent", nullptr, nullptr, reinterpret_cast<BYTE *>(&v), &n) ==
        ERROR_SUCCESS)
        app.appearance.accent = v & 0xffffff;
    n = 4;
    if (RegQueryValueExW(key, L"English", nullptr, nullptr, reinterpret_cast<BYTE *>(&v), &n) ==
            ERROR_SUCCESS &&
        v)
        app.lang = "en";
    wchar_t language[16]{};
    n = sizeof language;
    if (RegGetValueW(key, nullptr, L"Language", RRF_RT_REG_SZ, nullptr, language, &n) == ERROR_SUCCESS) {
        auto code = fs::path(language).u8string();
        if (supported_language(code))
            app.lang = code;
    }
    RegCloseKey(key);
}
void save_settings() {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\EternalBlaze\\Evihcra", 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    DWORD theme = app.theme, accent = app.appearance.accent, english = app.lang == "en";
    for (auto pair : {std::pair<const wchar_t *, DWORD *>{L"Theme", &theme},
                      {L"Accent", &accent},
                      {L"English", &english}})
        RegSetValueExW(key, pair.first, 0, REG_DWORD, reinterpret_cast<BYTE *>(pair.second), 4);
    auto language = wide(app.lang);
    RegSetValueExW(key, L"Language", 0, REG_SZ,
                   reinterpret_cast<const BYTE *>(language.c_str()),
                   static_cast<DWORD>((language.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}
void font() {
    NONCLIENTMETRICSW metrics{sizeof metrics};
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0,
                                    app.dpi)) {
        metrics.lfMessageFont.lfHeight = -px(12);
        wcscpy_s(metrics.lfMessageFont.lfFaceName, L"Segoe UI");
    }
    auto old = app.appearance.font;
    app.appearance.font = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!app.appearance.font)
        app.appearance.font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    app.appearance.dpi = app.dpi;
    for (auto &[id, h] : app.c)
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(app.appearance.font), TRUE);
    for (int id : {Format, Codec, Level, Encryption, TimeMode, TargetUnit}) {
        SendMessageW(app.c.at(id), CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), px(21));
        SendMessageW(app.c.at(id), CB_SETITEMHEIGHT, 0, px(23));
    }
    if (old && old != GetStockObject(DEFAULT_GUI_FONT))
        DeleteObject(old);
}
void update_theme() {
    DWORD light = 1, n = 4;
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n);
    app.appearance.resolve(app.theme == 2 || (app.theme == 0 && !light));
    auto &t = app.appearance;
    if (app.background)
        DeleteObject(app.background);
    if (app.field)
        DeleteObject(app.field);
    app.background = CreateSolidBrush(t.background);
    app.field = CreateSolidBrush(t.surface);
    BOOL dark = t.dark;
    DwmSetWindowAttribute(app.window, 20, &dark, sizeof dark);
    HWND list = app.c.at(Files);
    SetWindowTheme(list, t.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    ListView_SetBkColor(list, t.surface);
    ListView_SetTextBkColor(list, t.surface);
    ListView_SetTextColor(list, t.foreground);
    for (int id : {Format, Codec, Level, Encryption, TimeMode, TargetUnit, Maximum})
        SetWindowTheme(app.c.at(id), L"", L"");
    SendMessageW(app.c.at(Progress), PBM_SETBARCOLOR, 0, t.accent);
    RedrawWindow(app.window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_ERASE | RDW_FRAME);
}
void update_count() {
    std::wstring count = tr("item_count");
    auto at = count.find(L"{count}");
    if (at != std::wstring::npos)
        count.replace(at, 7, std::to_wstring(app.inputs.size()));
    set(Count, count);
}
void translate() {
    app.translating = true;
    app.appearance.rtl = app.lang == "ar";
    for (auto h : {app.window, app.side}) {
        auto style = GetWindowLongPtrW(h, GWL_EXSTYLE);
        style = app.appearance.rtl ? style | WS_EX_LAYOUTRTL : style & ~WS_EX_LAYOUTRTL;
        SetWindowLongPtrW(h, GWL_EXSTYLE, style);
        SetWindowPos(h, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    for (auto &[id, h] : app.c) {
        if (id == Side)
            continue;
        auto style = GetWindowLongPtrW(h, GWL_EXSTYLE);
        bool literal = id == Output || id == Password || id == Target || id == TargetUnit ||
                       id == CustomTime || id == Files || id == Format || id == Codec ||
                       id == Level || id == OriginalValue || id == PackedValue;
        style &= ~(WS_EX_RTLREADING | WS_EX_LAYOUTRTL);
        if (app.appearance.rtl && !literal)
            style |= WS_EX_RTLREADING;
        if (literal)
            style |= WS_EX_NOINHERITLAYOUT;
        SetWindowLongPtrW(h, GWL_EXSTYLE, style);
    }
    const std::pair<int, const char *> labels[] = {{AddFiles, "add_files"},
                                                   {AddFolder, "add_folder"},
                                                   {Remove, "remove_short"},
                                                   {Clear, "clear"},
                                                   {Browse, "browse"},
                                                   {Maximum, "maximum_short"},
                                                   {Preview, "preview_short"},
                                                   {Create, "create"},
                                                   {Cancel, "cancel"},
                                                   {OpenFolder, "open_folder"},
                                                   {Settings, "settings"},
                                                   {About, "about"},
                                                   {Group, "archive_options"},
                                                   {ResultGroup, "estimate"},
                                                   {LOutput, "destination"},
                                                   {LFormat, "format_short"},
                                                   {LCodec, "codec_short"},
                                                   {LLevel, "bloatli_level"},
                                                   {LTarget, "target_value"},
                                                   {LRatio, app.usingSize ? "size_brief" : "ratio_brief"},
                                                   {LEncryption, "encryption_label"},
                                                   {LPassword, "password_short"},
                                                   {LTimeMode, "mtime_short"},
                                                   {LCustomTime, "mtime_custom_short"},
                                                   {LOriginal, "original_short"},
                                                   {LPacked, "archive_size"},
                                                   {LActual, "actual_ratio"}};
    for (auto [id, key] : labels)
        set(id, tr(key));
    SetWindowTextW(app.window, (tr("app") + L"  " + wide(EVIHCRA_VERSION)).c_str());
    int encryption = std::max(0, selection(Encryption));
    std::vector<std::wstring> items{tr("none"), L"AES-256"};
    if (selected_format() == "zip")
        items.push_back(tr("zipcrypto_short"));
    combo(Encryption, items, encryption);
    int timeMode = std::max(0, selection(TimeMode));
    combo(TimeMode, {tr("mtime_source"), tr("mtime_now"), tr("mtime_custom"), tr("mtime_fixed")},
          timeMode);
    const char *columns[] = {"file_name", "size", "location"};
    for (int i = 0; i < 3; ++i) {
        auto caption = tr(columns[i]);
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT;
        col.pszText = caption.data();
        ListView_SetColumn(app.c.at(Files), i, &col);
    }
    SendMessageW(app.c.at(Password), EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(tr("password_not_saved").c_str()));
    SendMessageW(app.c.at(CustomTime), EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"YYYY-MM-DD HH:MM:SS"));
    app.translating = false;
    refresh_files();
    render_result();
    refresh_enabled();
    layout();
}
void refresh_enabled() {
    if (!app.c.count(Create))
        return;
    for (auto &[id, h] : app.c)
        if ((GetWindowLongPtrW(h, GWL_STYLE) & WS_TABSTOP) != 0)
            EnableWindow(h, !app.busy);
    EnableWindow(app.c.at(Cancel), app.busy);
    EnableWindow(app.c.at(Files), !app.busy);
    if (!app.busy) {
        bool inputs = !app.inputs.empty();
        EnableWindow(app.c.at(Create), inputs);
        EnableWindow(app.c.at(Preview), inputs);
        EnableWindow(app.c.at(Remove), ListView_GetSelectedCount(app.c.at(Files)) != 0);
        EnableWindow(app.c.at(Clear), inputs);
        bool manualTarget = SendMessageW(app.c.at(Maximum), BM_GETCHECK, 0, 0) != BST_CHECKED;
        EnableWindow(app.c.at(Target), manualTarget);
        EnableWindow(app.c.at(TargetUnit), manualTarget);
        EnableWindow(app.c.at(Encryption), selected_format() == "zip" || selected_format() == "7z");
        EnableWindow(app.c.at(TimeMode), selected_has_mtime());
        EnableWindow(app.c.at(CustomTime), selected_has_mtime() && selection(TimeMode) == 2);
        EnableWindow(app.c.at(OpenFolder), !app.lastOutput.empty());
    }
    bool cancelFocused = GetFocus() == app.c.at(Cancel),
         createFocused = GetFocus() == app.c.at(Create);
    ShowWindow(app.c.at(Create), app.busy ? SW_HIDE : SW_SHOW);
    ShowWindow(app.c.at(Cancel), app.busy ? SW_SHOW : SW_HIDE);
    if (app.busy && createFocused)
        SetFocus(app.c.at(Cancel));
    else if (!app.busy && cancelFocused)
        SetFocus(app.c.at(Create));
}
void render_result() {
    if (!app.c.count(Status))
        return;
    if (app.busy) {
        set(Status, tr("working"));
        return;
    }
    std::uint64_t known = 0;
    bool folders = false;
    for (auto &r : app.inputs) {
        known += r.size;
        folders |= r.directory;
    }
    set(OriginalValue, folders ? tr("calculated_on_preview") : readable_size(known));
    set(PackedValue, L"—");
    set(RatioValue, L"—");
    set(ResultGroup, tr("estimate"));
    if (!app.result) {
        app.status = tr("ready_short");
    } else if (!app.result->error.empty()) {
        app.status = tr(app.result->error);
        if (!app.result->detail.empty())
            app.status += L" " + wide(app.result->detail);
    } else {
        const auto &r = *app.result;
        const auto &p = r.plan;
        set(OriginalValue, readable_size(p.source_size));
        set(PackedValue, readable_size(p.archive_size));
        set(RatioValue, p.source_size ? percentage(p.ratio) : tr("not_applicable"));
        set(ResultGroup, tr(r.written ? "result" : "estimate"));
        if (r.written)
            app.status = tr("done") + L": " + r.options.output.wstring();
        else {
            app.status = tr("planned") + L": " + std::to_wstring(p.archive_size) + L" B";
            if (r.options.target_size) {
                std::wostringstream detail;
                detail << L"  ·  " << tr("difference") << L": " << (p.size_error >= 0 ? L"+" : L"")
                       << p.size_error << L" B";
                app.status += detail.str();
            } else if (p.source_size && !r.options.maximize) {
                std::wostringstream detail;
                detail << L"  ·  " << tr("difference") << L": " << std::showpos << std::fixed
                       << std::setprecision(3) << p.error << L" pp";
                app.status += detail.str();
            }
        }
    }
    set(Status, app.status);
    if (app.side)
        InvalidateRect(app.side, &app.resultBounds, TRUE);
}
struct Placement {
    HWND h;
    int x, y, w, hgt;
};
void place_all(const std::vector<Placement> &places) {
    HDWP batch = BeginDeferWindowPos(static_cast<int>(places.size()));
    for (auto &p : places)
        if (batch)
            batch = DeferWindowPos(batch, p.h, nullptr, p.x, p.y, std::max(1, p.w),
                                   std::max(1, p.hgt), SWP_NOZORDER | SWP_NOACTIVATE);
    if (!batch || !EndDeferWindowPos(batch))
        for (auto &p : places)
            SetWindowPos(p.h, nullptr, p.x, p.y, std::max(1, p.w), std::max(1, p.hgt),
                         SWP_NOZORDER | SWP_NOACTIVATE);
}
int side_height() {
    bool codec = selected_format() == "7z", level = selected_bloatli(),
         password = (selected_format() == "zip" || codec) && selection(Encryption) > 0,
         customTime = selected_has_mtime() && selection(TimeMode) == 2;
    return 374 + (codec ? 30 : 0) + (level ? 30 : 0) + (password ? 30 : 0) +
           (customTime ? 30 : 0);
}
void layout_side() {
    if (!app.side || !app.c.count(Create))
        return;
    RECT client{};
    GetClientRect(app.side, &client);
    int content = px(side_height());
    app.sideContent = content;
    SCROLLINFO scroll{sizeof scroll,
                      SIF_RANGE | SIF_PAGE | SIF_POS,
                      0,
                      content - 1,
                      static_cast<UINT>(client.bottom),
                      app.sideScroll,
                      0};
    SetScrollInfo(app.side, SB_VERT, &scroll, TRUE);
    scroll.fMask = SIF_POS;
    GetScrollInfo(app.side, SB_VERT, &scroll);
    app.sideScroll = scroll.nPos;
    GetClientRect(app.side, &client);
    RECT outer{};
    GetWindowRect(app.side, &outer);
    int availableWidth = outer.right - outer.left;
    if (content > client.bottom)
        availableWidth -= GetSystemMetricsForDpi(SM_CXVSCROLL, app.dpi);
    int width = MulDiv(std::min<LONG>(client.right, availableWidth), 96, app.dpi);
    int shift = app.sideScroll;
    bool codec = selected_format() == "7z", level = selected_bloatli(),
         password = (selected_format() == "zip" || codec) && selection(Encryption) > 0,
         customTime = selected_has_mtime() && selection(TimeMode) == 2;
    ShowWindow(app.c.at(Codec), codec ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(LCodec), codec ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(Level), level ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(LLevel), level ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(Password), password ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(LPassword), password ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(CustomTime), customTime ? SW_SHOW : SW_HIDE);
    ShowWindow(app.c.at(LCustomTime), customTime ? SW_SHOW : SW_HIDE);
    std::vector<Placement> positions;
    auto put = [&](int id, int x, int y, int w, int h) {
        positions.push_back({app.c.at(id), px(x), px(y) - shift, px(w), px(h)});
    };
    int y = 24, labelWidth = app.lang == "zh" ? 68 : 108, fieldX = 12 + labelWidth,
        fieldWidth = width - fieldX - 12;
    auto row = [&](int label, int control) {
        put(label, 12, y + 2, labelWidth - 4, 21);
        put(control, fieldX, y, fieldWidth, 180);
        y += 30;
    };
    row(LFormat, Format);
    if (codec)
        row(LCodec, Codec);
    if (level)
        row(LLevel, Level);
    put(LTarget, 12, y + 2, labelWidth - 4, 21);
    int unitW = 72, targetW = std::max(48, fieldWidth - unitW - 6);
    put(Target, fieldX, y, targetW, 24);
    put(TargetUnit, fieldX + targetW + 6, y, unitW, 180);
    y += 30;
    put(Maximum, fieldX, y, fieldWidth, 22);
    y += 26;
    put(LRatio, 12, y, width - 24, 32);
    y += 36;
    row(LEncryption, Encryption);
    if (password) {
        put(LPassword, 12, y + 2, labelWidth - 4, 21);
        put(Password, fieldX, y, fieldWidth, 24);
        y += 30;
    }
    row(LTimeMode, TimeMode);
    if (customTime) {
        put(LCustomTime, 12, y + 2, labelWidth - 4, 21);
        put(CustomTime, fieldX, y, fieldWidth, 24);
        y += 30;
    }
    app.optionBounds = {0, -shift, px(width), px(y + 4) - shift};
    y += 12;
    int half = std::max(caption_width(Preview), (width - 6) / 2);
    put(Preview, 0, y, half, 28);
    put(Create, half + 6, y, width - half - 6, 28);
    put(Cancel, half + 6, y, width - half - 6, 28);
    y += 36;
    app.resultBounds = {0, px(y) - shift, px(width), px(y + 84) - shift};
    y += 20;
    for (auto pair : {std::pair<int, int>{LOriginal, OriginalValue},
                      {LPacked, PackedValue},
                      {LActual, RatioValue}}) {
        int label = std::min(width - 120, std::max(100, caption_width(pair.first)));
        put(pair.first, 12, y, label, 19);
        put(pair.second, label + 12, y, width - label - 24, 19);
        y += 20;
    }
    y += 10;
    put(OpenFolder, 0, y, width, 26);
    place_all(positions);
    InvalidateRect(app.side, nullptr, TRUE);
}
void layout() {
    if (!app.c.count(Create))
        return;
    RECT r{};
    GetClientRect(app.window, &r);
    int width = MulDiv(r.right, 96, app.dpi), height = MulDiv(r.bottom, 96, app.dpi);
    int sideWidth = app.lang == "zh" ? 260 : 330, sideX = width - 10 - sideWidth,
        leftWidth = sideX - 20;
    int bodyHeight = std::max(80, height - 122);
    std::vector<Placement> positions;
    auto put = [&](int id, int x, int y, int w, int h) {
        positions.push_back({app.c.at(id), px(x), px(y), px(w), px(h)});
    };
    int x = 10;
    for (auto item :
         {std::pair<int, int>{AddFiles, 86}, {AddFolder, 94}, {Remove, 70}, {Clear, 60}}) {
        int buttonWidth = caption_width(item.first, item.second);
        put(item.first, x, 10, buttonWidth, 26);
        x += buttonWidth + 6;
    }
    int aboutWidth = caption_width(About, 72), settingsWidth = caption_width(Settings, 74);
    int settingsX = width - 16 - aboutWidth - settingsWidth;
    put(Count, x + 4, 14, std::max(0, settingsX - x - 12), 19);
    ShowWindow(app.c.at(Count), settingsX - x > 80 ? SW_SHOW : SW_HIDE);
    put(Settings, settingsX, 10, settingsWidth, 26);
    put(About, width - 10 - aboutWidth, 10, aboutWidth, 26);
    put(Files, 10, 44, leftWidth, bodyHeight);
    put(Side, sideX, 44, sideWidth, bodyHeight);
    int outputLabel = caption_width(LOutput, 44), browseWidth = caption_width(Browse, 72);
    put(LOutput, 10, height - 67, outputLabel, 24);
    int outputX = 16 + outputLabel;
    put(Output, outputX, height - 68, width - outputX - browseWidth - 28, 25);
    put(Browse, width - 10 - browseWidth, height - 68, browseWidth, 26);
    put(Status, 10, height - 28, width - 20, 22);
    put(Progress, 10, height - 36, width - 20, 3);
    place_all(positions);
    layout_side();
    if (!app.sizing) {
        RECT listRect{};
        GetClientRect(app.c.at(Files), &listRect);
        int total = listRect.right;
        int name = std::max(px(140), total * 38 / 100), size = px(78),
            path = std::max(px(110), total - name - size - px(4));
        ListView_SetColumnWidth(app.c.at(Files), 0, name);
        ListView_SetColumnWidth(app.c.at(Files), 1, size);
        ListView_SetColumnWidth(app.c.at(Files), 2, path);
    }
    InvalidateRect(app.window, nullptr, FALSE);
}
void focus_visible(HWND h) {
    if (GetParent(h) != app.side)
        return;
    RECT child{}, area{};
    GetWindowRect(h, &child);
    MapWindowPoints(nullptr, app.side, reinterpret_cast<POINT *>(&child), 2);
    GetClientRect(app.side, &area);
    int offset = child.top < 0                ? child.top
                 : child.bottom > area.bottom ? child.bottom - area.bottom
                                              : 0;
    if (offset) {
        app.sideScroll = std::max(0, app.sideScroll + offset);
        layout_side();
    }
}
LRESULT theme_message(HWND h, UINT message, WPARAM w, LPARAM l, bool &handled) {
    handled = true;
    if (message == WM_DRAWITEM) {
        auto &d = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (d.CtlType == ODT_BUTTON)
            ui::draw_button(d, app.appearance);
        else if (d.CtlType == ODT_COMBOBOX)
            ui::draw_combo_item(d, app.appearance);
        else if (d.CtlType == ODT_MENU)
            ui::draw_menu_item(d, app.appearance);
        else if (d.CtlType == ODT_STATIC) {
            FillRect(d.hDC, &d.rcItem, app.background);
            ui::paint_group(d.hDC, d.rcItem, value(static_cast<int>(d.CtlID)), app.appearance);
        }
        return TRUE;
    }
    if (message == WM_MEASUREITEM) {
        auto &d = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        if (d.CtlType == ODT_MENU)
            ui::measure_menu(d, app.appearance);
        else
            d.itemHeight = px(23);
        return TRUE;
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT ||
        message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORBTN) {
        HDC dc = reinterpret_cast<HDC>(w);
        bool input = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX;
        auto &t = app.appearance;
        int id = GetDlgCtrlID(reinterpret_cast<HWND>(l));
        COLORREF foreground = id == LRatio || id == Count ? t.muted : t.foreground;
        if (!IsWindowEnabled(reinterpret_cast<HWND>(l)))
            foreground = t.muted;
        SetTextColor(dc, foreground);
        SetBkColor(dc, input ? t.surface : t.background);
        return reinterpret_cast<LRESULT>(input ? app.field : app.background);
    }
    if (message == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(h, &r);
        if (app.background)
            FillRect(reinterpret_cast<HDC>(w), &r, app.background);
        return 1;
    }
    handled = false;
    return 0;
}
LRESULT CALLBACK side_proc(HWND h, UINT message, WPARAM w, LPARAM l) {
    bool handled = false;
    auto themed = theme_message(h, message, w, l, handled);
    if (handled)
        return themed;
    if (message == WM_COMMAND)
        return SendMessageW(app.window, message, w, l);
    if (message == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        if (app.c.count(ResultGroup)) {
            ui::paint_group(dc, app.optionBounds, value(Group), app.appearance);
            ui::paint_group(dc, app.resultBounds, value(ResultGroup), app.appearance);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (message == WM_VSCROLL) {
        SCROLLINFO si{sizeof si, SIF_ALL};
        GetScrollInfo(h, SB_VERT, &si);
        int pos = si.nPos;
        switch (LOWORD(w)) {
        case SB_TOP:
            pos = 0;
            break;
        case SB_BOTTOM:
            pos = si.nMax;
            break;
        case SB_LINEUP:
            pos -= px(24);
            break;
        case SB_LINEDOWN:
            pos += px(24);
            break;
        case SB_PAGEUP:
            pos -= si.nPage;
            break;
        case SB_PAGEDOWN:
            pos += si.nPage;
            break;
        case SB_THUMBTRACK:
            pos = si.nTrackPos;
            break;
        }
        app.sideScroll = std::max(0, pos);
        layout_side();
        return 0;
    }
    if (message == WM_MOUSEWHEEL) {
        app.sideScroll =
            std::max(0, app.sideScroll - GET_WHEEL_DELTA_WPARAM(w) * px(48) / WHEEL_DELTA);
        layout_side();
        return 0;
    }
    return DefWindowProcW(h, message, w, l);
}
LRESULT CALLBACK keyboard_control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_SETFOCUS)
        focus_visible(h);
    if (msg == WM_KEYDOWN && app.c.count(Files) && h == app.c.at(Files)) {
        if (w == VK_DELETE && !app.busy) {
            SendMessageW(app.window, WM_COMMAND, Remove, 0);
            return 0;
        }
        if (w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            ListView_SetItemState(h, -1, LVIS_SELECTED, LVIS_SELECTED);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, keyboard_control, 1);
    return DefSubclassProc(h, msg, w, l);
}
void controls() {
    WNDCLASSW side{};
    side.hInstance = app.instance;
    side.lpszClassName = L"EvihcraOptionsPanel";
    side.lpfnWndProc = side_proc;
    side.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&side);
    app.side = CreateWindowExW(WS_EX_CONTROLPARENT, side.lpszClassName, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL, 0, 0, 1, 1,
                               app.window, reinterpret_cast<HMENU>(Side), app.instance, nullptr);
    app.c[Side] = app.side;
    auto add = [&](int id, const wchar_t *cls, DWORD style, bool panel = false,
                   const wchar_t *caption = L"") {
        DWORD ex = wcscmp(cls, L"EDIT") == 0 ? WS_EX_CLIENTEDGE : 0;
        HWND h = CreateWindowExW(ex, cls, caption, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1,
                                 panel ? app.side : app.window,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), app.instance,
                                 nullptr);
        app.c[id] = h;
        if (style & WS_TABSTOP)
            SetWindowSubclass(h, keyboard_control, 1, 0);
        return h;
    };
    for (int id : {AddFiles, AddFolder, Remove, Clear, Settings, About})
        ui::bind_button(add(id, L"BUTTON", WS_TABSTOP | BS_OWNERDRAW), app.appearance);
    HWND list = add(Files, WC_LISTVIEWW, WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SHOWSELALWAYS);
    ListView_SetExtendedListViewStyle(list,
                                      LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_FMT | LVCF_WIDTH;
        col.pszText = const_cast<wchar_t *>(L"");
        col.fmt = i == 1 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        col.cx = px(100);
        ListView_InsertColumn(list, i, &col);
    }
    ui::bind_header(ListView_GetHeader(list), app.appearance);
    SHFILEINFOW info{};
    auto icons = SHGetFileInfoW(L"file", FILE_ATTRIBUTE_NORMAL, &info, sizeof info,
                                SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
    if (icons)
        ListView_SetImageList(list, reinterpret_cast<HIMAGELIST>(icons), LVSIL_SMALL);
    add(Count, L"STATIC", SS_LEFTNOWORDWRAP);
    add(LOutput, L"STATIC", SS_CENTERIMAGE);
    add(Output, L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL);
    SendMessageW(app.c.at(Output), EM_SETLIMITTEXT, 32767, 0);
    ui::bind_button(add(Browse, L"BUTTON", WS_TABSTOP | BS_OWNERDRAW), app.appearance);
    add(Status, L"STATIC", SS_LEFTNOWORDWRAP | SS_PATHELLIPSIS);
    add(Progress, PROGRESS_CLASSW, PBS_MARQUEE);
    ShowWindow(app.c.at(Progress), SW_HIDE);
    for (int id : {Group, ResultGroup}) {
        add(id, L"STATIC", SS_OWNERDRAW, true);
        ShowWindow(app.c.at(id), SW_HIDE);
    }
    for (int id : {LFormat, LCodec, LLevel, LTarget, LEncryption, LPassword, LTimeMode,
                   LCustomTime, LOriginal, LPacked, LActual})
        add(id, L"STATIC", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, true);
    add(LRatio, L"STATIC", SS_LEFT, true);
    for (int id : {OriginalValue, PackedValue, RatioValue})
        add(id, L"STATIC", SS_RIGHT | SS_CENTERIMAGE, true);
    for (int id : {Format, Codec, Level, Encryption, TimeMode, TargetUnit})
        ui::bind_combo(
            add(id, L"COMBOBOX",
                WS_TABSTOP | CBS_DROPDOWNLIST | CBS_HASSTRINGS | CBS_OWNERDRAWFIXED | WS_VSCROLL,
                true),
            app.appearance);
    add(Target, L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL, true, app.savedRatio.c_str());
    SendMessageW(app.c.at(Target), EM_SETLIMITTEXT, 24, 0);
    ui::bind_checkbox(add(Maximum, L"BUTTON", WS_TABSTOP | BS_AUTOCHECKBOX, true), app.appearance);
    add(Password, L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, true);
    SendMessageW(app.c.at(Password), EM_SETLIMITTEXT, 1024, 0);
    add(CustomTime, L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL, true);
    SendMessageW(app.c.at(CustomTime), EM_SETLIMITTEXT, 32, 0);
    for (int id : {Preview, Create, Cancel, OpenFolder})
        ui::bind_button(add(id, L"BUTTON", WS_TABSTOP | BS_OWNERDRAW, true), app.appearance,
                        id == Create);
    combo(Format,
          {L"ZIP", L"7z", L"GZIP", L"zlib", L"XZ", L"TAR + GZIP", L"TAR + XZ", L"TAR + zlib",
           L"DOCX", L"XLSX", L"PPTX", L"Bloatli (.br)", L"TAR + Bloatli (.tar.br)"},
          0);
    combo(Codec, {L"DEFLATE", L"LZMA2"}, 0);
    std::vector<std::wstring> levels;
    for (int i = 0; i <= 11; ++i)
        levels.push_back(std::to_wstring(i));
    combo(Level, levels, 11);
    combo(TargetUnit, {L"%", L"B", L"KiB", L"MiB", L"GiB", L"KB", L"MB", L"GB"}, 0);
    font();
    update_theme();
    translate();
    HWND previous = HWND_TOP;
    for (int id :
         {AddFiles, AddFolder, Remove, Clear, Files, Output, Browse, Side, Settings, About}) {
        SetWindowPos(app.c.at(id), previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        previous = app.c.at(id);
    }
    previous = HWND_TOP;
    for (int id : {Format, Codec, Level, Target, TargetUnit, Maximum, Encryption, Password, TimeMode,
                   CustomTime, Preview, Create, Cancel, OpenFolder}) {
        SetWindowPos(app.c.at(id), previous, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        previous = app.c.at(id);
    }
}
void refresh_files() {
    if (!app.c.count(Files))
        return;
    HWND list = app.c.at(Files);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (std::size_t i = 0; i < app.inputs.size(); ++i) {
        auto &r = app.inputs[i];
        auto name = r.path.filename().wstring();
        if (name.empty())
            name = r.path.wstring();
        auto size = r.directory ? tr("folder") : readable_size(r.size);
        auto location = r.path.parent_path().wstring();
        SHFILEINFOW info{};
        SHGetFileInfoW(r.path.c_str(),
                       r.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL, &info,
                       sizeof info, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.iItem = static_cast<int>(i);
        item.pszText = name.data();
        item.iImage = info.iIcon;
        ListView_InsertItem(list, &item);
        ListView_SetItemText(list, static_cast<int>(i), 1, size.data());
        ListView_SetItemText(list, static_cast<int>(i), 2, location.data());
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, FALSE);
    update_count();
    refresh_enabled();
}
void add_input(const fs::path &original) {
    std::error_code ec;
    auto p = fs::absolute(original, ec);
    if (ec)
        p = original;
    p = p.lexically_normal();
    if (std::find_if(app.inputs.begin(), app.inputs.end(),
                     [&](const InputRow &r) { return r.path == p; }) != app.inputs.end())
        return;
    bool directory = fs::is_directory(p, ec);
    std::uint64_t size = 0;
    if (!directory) {
        auto n = fs::file_size(p, ec);
        if (!ec)
            size = n;
    }
    app.inputs.push_back({p, directory, size});
    if (value(Output).empty()) {
        auto f = selected_format();
        auto output = p.parent_path() / (p.filename().wstring() + L"." + format_extension(f));
        set(Output, output.wstring());
    }
    refresh_files();
    invalidate_result();
}
void pick_files(bool folder) {
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog))))
        return;
    DWORD flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_FORCEFILESYSTEM |
                       (folder ? FOS_PICKFOLDERS : FOS_ALLOWMULTISELECT));
    if (SUCCEEDED(dialog->Show(app.window))) {
        IShellItemArray *items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items))) {
            DWORD count = 0;
            items->GetCount(&count);
            for (DWORD i = 0; i < count; ++i) {
                IShellItem *item = nullptr;
                if (SUCCEEDED(items->GetItemAt(i, &item))) {
                    PWSTR p = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                        add_input(p);
                        CoTaskMemFree(p);
                    }
                    item->Release();
                }
            }
            items->Release();
        }
    }
    dialog->Release();
}
void browse_output() {
    wchar_t file[32768]{};
    auto existing = value(Output);
    wcsncpy_s(file, existing.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{sizeof ofn};
    ofn.hwndOwner = app.window;
    ofn.lpstrFile = file;
    ofn.nMaxFile = 32768;
    auto filter = tr("archive_filter");
    filter += L'\0';
    filter += L"*.*";
    filter += L'\0';
    filter += L'\0';
    ofn.lpstrFilter = filter.c_str();
    auto ext = format_extension(selected_format());
    ofn.lpstrDefExt = ext.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&ofn))
        set(Output, file);
}
Options options() {
    Options o;
    for (auto &r : app.inputs)
        o.inputs.push_back(r.path);
    o.output = value(Output);
    o.format = selected_format();
    bool bloatli = selected_bloatli();
    o.codec =
        bloatli ? "bloatli" : (o.format == "7z" && selection(Codec) == 1 ? "lzma2" : "deflate");
    if (bloatli)
        o.bloatli_quality = selected_level();
    int encryption = (o.format == "zip" || o.format == "7z") ? selection(Encryption) : 0;
    o.encryption = encryption == 1 ? "aes256" : encryption == 2 ? "zipcrypto" : "none";
    if (encryption)
        o.password = fs::path(value(Password)).u8string();
    o.mtime_mode = selected_has_mtime() ? selected_mtime_mode() : "source";
    if (o.mtime_mode == "custom") {
        o.custom_mtime = fs::path(value(CustomTime)).u8string();
        if (o.custom_mtime.empty())
            throw Error("mtime_invalid");
    }
    o.maximize = SendMessageW(app.c.at(Maximum), BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (!o.maximize) {
        auto raw = value(Target);
        if (!selected_using_size()) {
            std::size_t n = 0;
            try {
                o.target = std::stod(raw, &n);
            } catch (...) {
                throw Error("number");
            }
            if (n != raw.size() || !std::isfinite(o.target))
                throw Error("number");
        } else {
            try {
                auto size = fs::path(raw).u8string();
                o.target_size = parse_byte_size(size + " " + selected_target_unit(), false);
            } catch (const fs::filesystem_error &) {
                throw Error("number");
            }
        }
    }
    return o;
}
void start(bool write) {
    if (app.busy)
        return;
    Options o;
    try {
        o = options();
    } catch (const Error &e) {
        set(Status, tr(e.key));
        SetFocus(app.c.at(e.key == "mtime_invalid" ? CustomTime : Target));
        return;
    }
    if (app.worker.joinable())
        app.worker.join();
    app.busy = true;
    app.cancelled = false;
    app.inputDone = 0;
    app.inputTotal = 0;
    set(Status, tr("working"));
    ShowWindow(app.c.at(Progress), SW_SHOW);
    SendMessageW(app.c.at(Progress), PBM_SETMARQUEE, TRUE, 30);
    SetTimer(app.window, 1, 150, nullptr);
    refresh_enabled();
    try {
        app.worker = std::thread([o = std::move(o), write]() mutable {
            auto result = std::make_unique<Result>();
            result->written = write;
            try {
                Control ctl{&app.cancelled, [](std::uint64_t done, std::uint64_t total) {
                                app.inputTotal.store(total, std::memory_order_relaxed);
                                app.inputDone.store(done, std::memory_order_relaxed);
                            }};
                result->plan = write ? create_archive(o, ctl) : plan_archive(o, ctl);
            } catch (const Error &e) {
                result->error = e.key;
                if (e.what() != e.key)
                    result->detail = e.what();
            } catch (const std::exception &e) {
                result->error = "filesystem";
                result->detail = e.what();
            }
            std::fill(o.password.begin(), o.password.end(), '\0');
            o.password.clear();
            result->options = std::move(o);
            if (PostMessageW(app.window, Completed, 0, reinterpret_cast<LPARAM>(result.get())))
                result.release();
        });
    } catch (const std::exception &) {
        app.busy = false;
        KillTimer(app.window, 1);
        SendMessageW(app.c.at(Progress), PBM_SETMARQUEE, FALSE, 0);
        ShowWindow(app.c.at(Progress), SW_HIDE);
        set(Status, tr("worker_failed"));
        refresh_enabled();
    }
}
void complete(Result *raw) {
    std::unique_ptr<Result> result(raw);
    if (app.worker.joinable())
        app.worker.join();
    app.busy = false;
    KillTimer(app.window, 1);
    SendMessageW(app.c.at(Progress), PBM_SETMARQUEE, FALSE, 0);
    ShowWindow(app.c.at(Progress), SW_HIDE);
    app.translating = true;
    if (result->written || app.closing)
        set(Password, L"");
    app.translating = false;
    if (result->error.empty() && result->written)
        app.lastOutput = result->options.output;
    app.result = std::move(*result);
    render_result();
    refresh_enabled();
    if (app.closing)
        DestroyWindow(app.window);
}
void choose_accent() {
    COLORREF colors[16]{};
    CHOOSECOLORW cc{sizeof cc};
    cc.hwndOwner = app.window;
    cc.rgbResult = app.appearance.accent;
    cc.lpCustColors = colors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        app.appearance.accent = cc.rgbResult;
        save_settings();
        update_theme();
    }
}
void command(int id);
void settings_menu() {
    HMENU menu = CreatePopupMenu(), themes = CreatePopupMenu(), languages = CreatePopupMenu();
    std::deque<ui::MenuItem> labels;
    auto item = [&](HMENU parent, UINT_PTR id, const std::wstring &name, bool checked = false,
                    bool submenu = false, bool separator = false) {
        labels.push_back({name, checked, submenu, separator});
        auto &label = labels.back();
        MENUITEMINFOW info{sizeof info};
        info.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_STRING | MIIM_ID | MIIM_STATE;
        info.fType = MFT_OWNERDRAW | (separator ? MFT_SEPARATOR : 0);
        info.fState = checked ? MFS_CHECKED : MFS_UNCHECKED;
        info.wID = static_cast<UINT>(id);
        info.dwItemData = reinterpret_cast<ULONG_PTR>(&label);
        info.dwTypeData = label.label.data();
        if (submenu) {
            info.fMask |= MIIM_SUBMENU;
            info.hSubMenu = reinterpret_cast<HMENU>(id);
        }
        InsertMenuItemW(parent, static_cast<UINT>(-1), TRUE, &info);
    };
    item(themes, ThemeSystem, tr("system"), app.theme == 0);
    item(themes, ThemeLight, tr("light"), app.theme == 1);
    item(themes, ThemeDark, tr("dark"), app.theme == 2);
    for (std::size_t i = 0; i < evihcra::languages().size(); ++i) {
        const auto &language = evihcra::languages()[i];
        item(languages, LanguageZh + i, wide(language_name(language)), app.lang == language);
    }
    item(menu, reinterpret_cast<UINT_PTR>(themes), tr("theme_label"), false, true);
    item(menu, reinterpret_cast<UINT_PTR>(languages), tr("language"), false, true);
    item(menu, Accent, tr("accent"));
    item(menu, 0, L"", false, false, true);
    item(menu, Help, tr("help_menu"));
    MENUINFO info{sizeof info};
    info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    info.hbrBack = app.field;
    SetMenuInfo(menu, &info);
    RECT anchor;
    GetWindowRect(app.c.at(Settings), &anchor);
    SetForegroundWindow(app.window);
    UINT selected = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
                                     anchor.right, anchor.bottom, app.window, nullptr);
    DestroyMenu(menu);
    if (selected)
        command(static_cast<int>(selected));
    SetFocus(app.c.at(Settings));
}
void command(int id) {
    if (id == Cancel) {
        if (app.busy) {
            app.cancelled = true;
            set(Status, tr("cancel_pending"));
        }
        return;
    }
    if (app.busy)
        return;
    if (id >= ThemeSystem && id <= ThemeDark) {
        app.theme = id - ThemeSystem;
        update_theme();
        save_settings();
        return;
    }
    if (id >= LanguageZh && id < LanguageZh + static_cast<int>(evihcra::languages().size())) {
        app.lang = evihcra::languages().at(id - LanguageZh);
        translate();
        save_settings();
        return;
    }
    switch (id) {
    case AddFiles:
        pick_files(false);
        break;
    case AddFolder:
        pick_files(true);
        break;
    case Remove:
        for (int i = static_cast<int>(app.inputs.size()) - 1; i >= 0; --i)
            if (ListView_GetItemState(app.c.at(Files), i, LVIS_SELECTED))
                app.inputs.erase(app.inputs.begin() + i);
        refresh_files();
        invalidate_result();
        break;
    case Clear:
        app.inputs.clear();
        refresh_files();
        invalidate_result();
        break;
    case Browse:
        browse_output();
        break;
    case Preview:
        start(false);
        break;
    case Create:
        start(true);
        break;
    case Maximum:
        invalidate_result();
        refresh_enabled();
        break;
    case OpenFolder:
        if (!app.lastOutput.empty()) {
            auto parent = fs::absolute(app.lastOutput).parent_path();
            ShellExecuteW(app.window, L"open", parent.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        break;
    case Settings:
        settings_menu();
        break;
    case Accent:
        choose_accent();
        break;
    case About:
        ui::show_about(app.window, app.instance, app.appearance, app.lang);
        break;
    case Help:
        MessageBoxW(app.window, tr("ui_help").c_str(), tr("help_menu").c_str(), MB_OK);
        break;
    }
}
LRESULT list_notify(NMHDR *header) {
    if (header->code == LVN_ITEMCHANGED) {
        if (!app.translating)
            refresh_enabled();
        return 0;
    }
    if (header->code == LVN_GETINFOTIPW) {
        auto *tip = reinterpret_cast<NMLVGETINFOTIPW *>(header);
        if (tip->iItem >= 0 && static_cast<std::size_t>(tip->iItem) < app.inputs.size())
            wcsncpy_s(tip->pszText, tip->cchTextMax, app.inputs[tip->iItem].path.c_str(),
                      _TRUNCATE);
        return 0;
    }
    if (header->code != NM_CUSTOMDRAW)
        return 0;
    auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(header);
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        draw->clrText = app.appearance.foreground;
        draw->clrTextBk =
            draw->nmcd.dwItemSpec % 2 ? app.appearance.stripe : app.appearance.surface;
        return CDRF_NEWFONT;
    }
    if (draw->nmcd.dwDrawStage == CDDS_POSTPAINT && app.inputs.empty()) {
        RECT area;
        GetClientRect(app.c.at(Files), &area);
        RECT hdr;
        GetWindowRect(ListView_GetHeader(app.c.at(Files)), &hdr);
        area.top = hdr.bottom - hdr.top;
        ui::paint_empty_list(draw->nmcd.hdc, area, tr("drop_hint"), app.appearance);
        return CDRF_DODEFAULT;
    }
    return CDRF_DODEFAULT;
}
LRESULT CALLBACK window_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    bool handled = false;
    auto themed = theme_message(h, msg, w, l, handled);
    if (handled)
        return themed;
    switch (msg) {
    case WM_CREATE:
        app.window = h;
        app.dpi = static_cast<int>(GetDpiForWindow(h));
        app.appearance.dpi = app.dpi;
        app.icons.apply(h, app.instance, app.dpi);
        load_settings();
        controls();
        DragAcceptFiles(h, TRUE);
        return 0;
    case WM_SIZE:
        layout();
        return 0;
    case WM_NEXTDLGCTL: {
        HWND next = l ? reinterpret_cast<HWND>(w) : GetNextDlgTabItem(h, GetFocus(), w != 0);
        if (next && IsChild(h, next) && IsWindowVisible(next) && IsWindowEnabled(next)) {
            SetFocus(next);
            focus_visible(next);
        }
        return 0;
    }
    case WM_ENTERSIZEMOVE:
        app.sizing = true;
        return 0;
    case WM_EXITSIZEMOVE:
        app.sizing = false;
        layout();
        return 0;
    case WM_GETMINMAXINFO: {
        auto *info = reinterpret_cast<MINMAXINFO *>(l);
        UINT dpi = app.window ? GetDpiForWindow(h) : GetDpiForSystem();
        RECT rect{0, 0, MulDiv(760, dpi, 96), MulDiv(340, dpi, 96)};
        AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE,
                                 WS_EX_CONTROLPARENT, dpi);
        info->ptMinTrackSize = {rect.right - rect.left, rect.bottom - rect.top};
        return 0;
    }
    case WM_DPICHANGED: {
        app.dpi = HIWORD(w);
        app.icons.apply(h, app.instance, app.dpi);
        font();
        auto *r = reinterpret_cast<RECT *>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (app.theme == 0)
            update_theme();
        return 0;
    case WM_MOUSEWHEEL: {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(app.window, &point);
        RECT panel;
        GetWindowRect(app.side, &panel);
        MapWindowPoints(nullptr, app.window, reinterpret_cast<POINT *>(&panel), 2);
        if (PtInRect(&panel, point))
            return SendMessageW(app.side, msg, w, l);
        break;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(w);
        if (!app.busy) {
            UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                auto n = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring path(n + 1, L'\0');
                DragQueryFileW(drop, i, path.data(), n + 1);
                path.resize(n);
                add_input(path);
            }
        }
        DragFinish(drop);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(w), notification = HIWORD(w);
        if (notification == BN_CLICKED) {
            command(id);
            return 0;
        }
        if (app.busy || app.translating)
            return 0;
        if (notification == EN_CHANGE &&
            (id == Output || id == Target || id == Password || id == CustomTime)) {
            invalidate_result();
            return 0;
        }
        if (notification == CBN_SELCHANGE) {
            if (id == TargetUnit) {
                // Keep ratio and byte-size inputs independent when toggling "%" vs byte units.
                bool nextUsingSize = selected_using_size();
                if (nextUsingSize != app.usingSize) {
                    app.translating = true;
                    if (nextUsingSize) {
                        app.savedRatio = value(Target);
                        set(Target, app.savedSize);
                    } else {
                        app.savedSize = value(Target);
                        set(Target, app.savedRatio);
                    }
                    app.usingSize = nextUsingSize;
                    set(LRatio, tr(app.usingSize ? "size_brief" : "ratio_brief"));
                    app.translating = false;
                }
            }
            if (id == TimeMode && selection(TimeMode) == 2 && value(CustomTime).empty()) {
                app.translating = true;
                set(CustomTime, wide(current_local_time_string()));
                app.translating = false;
            }
            if (id == Format) {
                auto current = value(Output);
                if (!current.empty())
                    set(Output, output_for_format(fs::path(current), selected_format()).wstring());
                if (selected_format() != "zip" && selected_format() != "7z")
                    SendMessageW(app.c.at(Encryption), CB_SETCURSEL, 0, 0);
                bool bloatli = selected_bloatli();
                if (bloatli != app.showingBloatli) {
                    bool previous =
                        SendMessageW(app.c.at(Maximum), BM_GETCHECK, 0, 0) == BST_CHECKED;
                    SendMessageW(app.c.at(Maximum), BM_SETCHECK,
                                 app.inactiveMaximum ? BST_CHECKED : BST_UNCHECKED, 0);
                    app.inactiveMaximum = previous;
                    app.showingBloatli = bloatli;
                }
                translate();
            }
            invalidate_result();
            refresh_enabled();
            layout_side();
        }
        return 0;
    }
    case WM_NOTIFY: {
        auto *hdr = reinterpret_cast<NMHDR *>(l);
        if (app.c.count(Files) && hdr->hwndFrom == app.c.at(Files))
            return list_notify(hdr);
        break;
    }
    case Completed:
        complete(reinterpret_cast<Result *>(l));
        return 0;
    case WM_TIMER:
        if (w == 1 && app.busy && !app.cancelled.load()) {
            auto done = app.inputDone.load(std::memory_order_relaxed);
            auto total = app.inputTotal.load(std::memory_order_relaxed);
            if (total)
                set(Status,
                    tr("working") + L" " + readable_size(done) + L" / " + readable_size(total));
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        RECT line{px(10), r.bottom - px(34), r.right - px(10), r.bottom - px(34) + 1};
        ui::paint_separator(dc, line, app.appearance);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE:
        if (app.busy) {
            app.closing = true;
            app.cancelled = true;
            set(Status, tr("cancel_pending"));
        } else
            DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        save_settings();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
} // namespace
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int argumentCount = 0;
    auto arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    std::vector<std::string> args;
    if (arguments) {
        for (int i = 0; i < argumentCount; ++i)
            args.push_back(fs::path(arguments[i]).u8string());
        LocalFree(arguments);
    }
    // Existing paths retain Explorer drag/drop startup. Commands and flags use
    // the CLI in this same process, including redirected streams and exit codes.
    bool cli =
        args.size() > 1 && (args[1] == "create" || args[1] == "plan" || args[1] == "formats" ||
                            args[1] == "decompress" || args[1] == "test" || args[1] == "help" ||
                            (!args[1].empty() && args[1][0] == '-'));
    if (cli) {
        HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE),
               err = GetStdHandle(STD_ERROR_HANDLE);
        bool attached = AttachConsole(ATTACH_PARENT_PROCESS) != 0;
        if (!attached && (!out || out == INVALID_HANDLE_VALUE))
            AllocConsole();
        auto redirect = [](const char *name, FILE *stream, const char *mode, HANDLE saved,
                           DWORD standard) {
            FILE *file = nullptr;
            // Rebind a Windows-subsystem CRT's initially invalid standard FILEs.
            // A pipe/file inherited from the caller must never be replaced by CONOUT$.
            if (saved && saved != INVALID_HANDLE_VALUE) {
                HANDLE duplicate = nullptr;
                DuplicateHandle(GetCurrentProcess(), saved, GetCurrentProcess(), &duplicate,
                                0, FALSE, DUPLICATE_SAME_ACCESS);
                int fd = _open_osfhandle(reinterpret_cast<intptr_t>(duplicate),
                                        standard == STD_INPUT_HANDLE ? _O_RDONLY : _O_WRONLY);
                if (fd >= 0) {
                    freopen_s(&file, "NUL", mode, stream);
                    _dup2(fd, _fileno(stream));
                    _close(fd);
                }
            } else {
                freopen_s(&file, name, mode, stream);
            }
        };
        redirect("CONIN$", stdin, "rb", in, STD_INPUT_HANDLE);
        redirect("CONOUT$", stdout, "wb", out, STD_OUTPUT_HANDLE);
        redirect("CONOUT$", stderr, "wb", err, STD_ERROR_HANDLE);
        std::ios::sync_with_stdio(true);
        std::cin.clear();
        std::cout.clear();
        std::cerr.clear();
        int result = run_cli(args);
        std::cout.flush();
        std::cerr.flush();
        return result;
    }
    app.instance = instance;
    SetCurrentProcessExplicitAppUserModelID(L"Henglie.Evihcra");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX init{sizeof init,
                              ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&init);
    Gdiplus::GdiplusStartupInput gdiplus;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gdiplus, nullptr) != Gdiplus::Ok)
        return 1;
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpszClassName = L"EvihcraNativeWindow";
    wc.lpfnWndProc = window_proc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(ui::AppIconResource));
    RegisterClassW(&wc);
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    UINT dpi = GetDpiForSystem();
    constexpr DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    RECT frame{0, 0, MulDiv(860, dpi, 96), MulDiv(564, dpi, 96)};
    AdjustWindowRectExForDpi(&frame, style, FALSE, WS_EX_CONTROLPARENT, dpi);
    int width = std::min(frame.right - frame.left, work.right - work.left),
        height = std::min(frame.bottom - frame.top, work.bottom - work.top);
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"Evihcra", style,
                                  work.left + (work.right - work.left - width) / 2,
                                  work.top + (work.bottom - work.top - height) / 2, width, height,
                                  nullptr, nullptr, instance, nullptr);
    if (window) {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i < argc; ++i)
                add_input(argv[i]);
            LocalFree(argv);
        }
        ShowWindow(window, show);
        UpdateWindow(window);
        SetFocus(app.c.at(AddFiles));
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) {
                SendMessageW(window, WM_NEXTDLGCTL, (GetKeyState(VK_SHIFT) & 0x8000) != 0, 0);
                continue;
            }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && app.busy) {
                command(Cancel);
                continue;
            }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
                GetFocus() != app.c.at(Format) && GetFocus() != app.c.at(Codec) &&
                GetFocus() != app.c.at(Level) && GetFocus() != app.c.at(Encryption) &&
                GetFocus() != app.c.at(TimeMode) && GetFocus() != app.c.at(TargetUnit)) {
                HWND focused = GetFocus();
                wchar_t cls[32]{};
                GetClassNameW(focused, cls, 32);
                if (wcscmp(cls, L"Button") == 0) {
                    SendMessageW(focused, BM_CLICK, 0, 0);
                    continue;
                }
            }
            if (!IsDialogMessageW(window, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    if (app.worker.joinable()) {
        app.cancelled = true;
        app.worker.join();
    }
    if (app.appearance.font && app.appearance.font != GetStockObject(DEFAULT_GUI_FONT))
        DeleteObject(app.appearance.font);
    if (app.background)
        DeleteObject(app.background);
    if (app.field)
        DeleteObject(app.field);
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    return window ? 0 : 1;
}
