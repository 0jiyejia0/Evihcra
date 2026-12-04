// SPDX-License-Identifier: Apache-2.0
#include "about.hpp"
#include "about_resources.h"
#include "app_icon.hpp"
#include "evihcra/core.hpp"
#include "evihcra/version.hpp"
#include "evihcra/build_info.hpp"
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>
#include <dwmapi.h>
#include <shlwapi.h>
#include <cstring>
#include <memory>

namespace evihcra::ui {
namespace {
constexpr wchar_t AboutClass[] = L"EvihcraAboutWindow";
constexpr wchar_t DonateClass[] = L"EvihcraContributionWindow";
std::wstring wide(const std::string &s) {
    return fs::u8path(s).wstring();
}
std::wstring tr(const char *key, const std::string &lang) {
    return wide(text(key, lang));
}
const wchar_t *architecture() {
#if defined(_M_ARM64) || defined(__aarch64__)
    return L"ARM64";
#elif defined(_WIN64) || defined(__x86_64__)
    return L"x64";
#else
    return L"x86";
#endif
}
std::string resource_bytes(HINSTANCE instance, int id) {
    HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!resource)
        return {};
    HGLOBAL loaded = LoadResource(instance, resource);
    const void *bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes)
        return {};
    return {static_cast<const char *>(bytes), SizeofResource(instance, resource)};
}
std::wstring windows_lines(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size() + 256);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r'))
            out += L'\r';
        out += text[i];
    }
    return out;
}
bool copy_text(HWND owner, const std::wstring &text) {
    std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory)
        return false;
    void *data = GlobalLock(memory);
    if (!data) {
        GlobalFree(memory);
        return false;
    }
    std::memcpy(data, text.c_str(), bytes);
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return false;
    }
    bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    CloseClipboard();
    if (!ok)
        GlobalFree(memory);
    return ok;
}
RECT centered_frame(HWND owner, int width, int height, UINT dpi, DWORD style) {
    RECT rect{0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96)};
    AdjustWindowRectExForDpi(&rect, style, FALSE, WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, dpi);
    MONITORINFO monitor{sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT parent{};
    GetWindowRect(owner, &parent);
    int w = std::min(rect.right - rect.left, monitor.rcWork.right - monitor.rcWork.left);
    int h = std::min(rect.bottom - rect.top, monitor.rcWork.bottom - monitor.rcWork.top);
    int x = std::clamp(parent.left + (parent.right - parent.left - w) / 2, monitor.rcWork.left,
                       monitor.rcWork.right - w);
    int y = std::clamp(parent.top + (parent.bottom - parent.top - h) / 2, monitor.rcWork.top,
                       monitor.rcWork.bottom - h);
    return {x, y, x + w, y + h};
}
void modal_loop(HWND window, HWND owner, bool &done) {
    HWND oldFocus = GetFocus();
    bool wasEnabled = IsWindowEnabled(owner) != FALSE;
    if (wasEnabled)
        EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    SetActiveWindow(window);
    bool quit = false;
    int quitCode = 0;
    MSG message{};
    while (!done) {
        int got = GetMessageW(&message, nullptr, 0, 0);
        if (got <= 0) {
            quit = got == 0;
            quitCode = static_cast<int>(message.wParam);
            if (IsWindow(window))
                DestroyWindow(window);
            break;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
            DestroyWindow(window);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_TAB) {
            HWND next =
                GetNextDlgTabItem(window, GetFocus(), (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (next)
                SetFocus(next);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
            wchar_t cls[32]{};
            HWND focused = GetFocus();
            GetClassNameW(focused, cls, 32);
            if (wcscmp(cls, L"Button") == 0) {
                SendMessageW(focused, BM_CLICK, 0, 0);
                continue;
            }
        }
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (IsWindow(owner) && wasEnabled) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
        if (IsWindow(oldFocus))
            SetFocus(oldFocus);
    }
    if (quit)
        PostQuitMessage(quitCode);
}
struct AboutState {
    HWND window = nullptr, owner = nullptr;
    HINSTANCE instance = nullptr;
    Theme theme;
    WindowIcons icons;
    HICON headerIcon = nullptr;
    std::string language;
    HFONT titleFont = nullptr;
    HBRUSH background = nullptr;
    bool done = false;
    std::wstring info;
    ~AboutState() {
        if (headerIcon)
            DestroyIcon(headerIcon);
    }
    std::wstring t(const char *key) const {
        return tr(key, language);
    }
    int px(int value) const {
        return theme.px(value);
    }
    HWND child(int id) const {
        return GetDlgItem(window, id);
    }
};
void make_fonts(AboutState &s) {
    NONCLIENTMETRICSW metrics{sizeof metrics};
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0,
                                    s.theme.dpi)) {
        metrics.lfMessageFont.lfHeight = -s.px(12);
        wcscpy_s(metrics.lfMessageFont.lfFaceName, L"Segoe UI");
    }
    HFONT old = s.theme.font, oldTitle = s.titleFont;
    s.theme.font = CreateFontIndirectW(&metrics.lfMessageFont);
    metrics.lfMessageFont.lfHeight = -s.px(18);
    metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
    s.titleFont = CreateFontIndirectW(&metrics.lfMessageFont);
    for (HWND child = GetWindow(s.window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        SendMessageW(child, WM_SETFONT,
                     reinterpret_cast<WPARAM>(
                         GetDlgCtrlID(child) == IDC_EVI_ABOUT_TITLE ? s.titleFont : s.theme.font),
                     TRUE);
    if (old)
        DeleteObject(old);
    if (oldTitle)
        DeleteObject(oldTitle);
    s.icons.apply(s.window, s.instance, s.theme.dpi);
    HICON header = load_app_icon(s.instance, s.px(56));
    if (header) {
        SendMessageW(s.child(IDC_EVI_ABOUT_ICON), STM_SETICON, reinterpret_cast<WPARAM>(header), 0);
        if (s.headerIcon)
            DestroyIcon(s.headerIcon);
        s.headerIcon = header;
    }
}
void layout_about(AboutState &s) {
    if (!s.child(IDC_EVI_ABOUT_CLOSE))
        return;
    RECT r;
    GetClientRect(s.window, &r);
    int pad = s.px(14), gap = s.px(6), button = s.px(27), bottom = r.bottom - pad - button;
    auto place = [&](int id, int x, int y, int w, int h) {
        MoveWindow(s.child(id), x, y, std::max(1, w), std::max(1, h), TRUE);
    };
    place(IDC_EVI_ABOUT_ICON, pad, s.px(18), s.px(56), s.px(56));
    place(IDC_EVI_ABOUT_TITLE, pad + s.px(68), s.px(18), r.right - 2 * pad - s.px(68), s.px(28));
    place(IDC_EVI_ABOUT_VERSION, pad + s.px(68), s.px(55), r.right - 2 * pad - s.px(68), s.px(21));
    place(IDC_EVI_ABOUT_AUTHOR, pad, s.px(83), r.right - 2 * pad, s.px(21));
    place(IDC_EVI_ABOUT_REPOSITORY, pad, s.px(111), r.right - 2 * pad, s.px(21));
    place(IDC_EVI_ABOUT_URL, pad, s.px(138), r.right - 2 * pad, s.px(22));
    place(IDC_EVI_ABOUT_BUILD, pad, s.px(167), r.right - 2 * pad, s.px(21));
    place(IDC_EVI_ABOUT_STATUS, pad, bottom - s.px(28), r.right - 2 * pad, s.px(19));
    place(IDC_EVI_ABOUT_DONATE, pad, bottom, s.px(84), button);
    place(IDC_EVI_ABOUT_REPO, pad + s.px(84) + gap, bottom, s.px(132), button);
    place(IDC_EVI_ABOUT_CLOSE, r.right - pad - s.px(76), bottom, s.px(76), button);
    place(IDC_EVI_ABOUT_COPY, r.right - pad - s.px(76) - gap - s.px(104), bottom, s.px(104),
          button);
    InvalidateRect(s.window, nullptr, TRUE);
}
struct DonationState {
    HWND window = nullptr;
    AboutState *about = nullptr;
    Theme theme;
    WindowIcons icons;
    HBRUSH background = nullptr;
    IStream *stream = nullptr;
    std::unique_ptr<Gdiplus::Bitmap> image;
    bool done = false;
    ~DonationState() {
        image.reset();
        if (stream)
            stream->Release();
        if (theme.font)
            DeleteObject(theme.font);
        if (background)
            DeleteObject(background);
    }
};
void donation_font(DonationState &s) {
    LOGFONTW lf{};
    GetObjectW(s.about->theme.font, sizeof lf, &lf);
    lf.lfHeight = -s.theme.px(12);
    HFONT old = s.theme.font;
    s.theme.font = CreateFontIndirectW(&lf);
    for (HWND child = GetWindow(s.window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(s.theme.font), TRUE);
    if (old)
        DeleteObject(old);
    s.icons.apply(s.window, s.about->instance, s.theme.dpi);
}
void donation_layout(DonationState &s) {
    RECT r;
    GetClientRect(s.window, &r);
    auto px = [&](int n) { return s.theme.px(n); };
    int margin = px(14), bottom = r.bottom - margin - px(27);
    int available = std::max(1, bottom - px(62) - margin);
    int imageSize = std::min<LONG>(available, r.right - 2 * margin);
    MoveWindow(GetDlgItem(s.window, IDC_EVI_DONATE_IMAGE), (r.right - imageSize) / 2, margin,
               imageSize, imageSize, TRUE);
    MoveWindow(GetDlgItem(s.window, IDC_EVI_DONATE_HINT), margin, margin + imageSize + px(8),
               r.right - 2 * margin, px(46), TRUE);
    MoveWindow(GetDlgItem(s.window, IDC_EVI_DONATE_CLOSE), r.right - margin - px(76), bottom,
               px(76), px(27), TRUE);
}
LRESULT CALLBACK donation_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    auto *s = reinterpret_cast<DonationState *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        s = static_cast<DonationState *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        s->window = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s)
        return DefWindowProcW(h, msg, w, l);
    switch (msg) {
    case WM_CREATE: {
        auto add = [&](int id, const wchar_t *cls, DWORD style, const std::wstring &value) {
            return CreateWindowExW(0, cls, value.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1,
                                   h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   s->about->instance, nullptr);
        };
        add(IDC_EVI_DONATE_IMAGE, L"STATIC", SS_OWNERDRAW, s->about->t("donate_title"));
        add(IDC_EVI_DONATE_HINT, L"STATIC", SS_CENTER,
            s->about->t("donate_hint") + L"\n" + s->about->t("donate_offline"));
        bind_button(
            add(IDC_EVI_DONATE_CLOSE, L"BUTTON", WS_TABSTOP | BS_OWNERDRAW, s->about->t("close")),
            s->theme);
        donation_font(*s);
        donation_layout(*s);
        return 0;
    }
    case WM_SIZE:
        donation_layout(*s);
        return 0;
    case WM_DPICHANGED: {
        s->theme.dpi = HIWORD(w);
        donation_font(*s);
        auto *r = reinterpret_cast<RECT *>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        donation_layout(*s);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDC_EVI_DONATE_CLOSE || LOWORD(w) == IDCANCEL) {
            DestroyWindow(h);
            return 0;
        }
        break;
    case WM_DRAWITEM: {
        auto &d = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (d.CtlType == ODT_BUTTON) {
            draw_button(d, s->theme);
            return TRUE;
        }
        if (d.CtlID == IDC_EVI_DONATE_IMAGE) {
            Gdiplus::Graphics g(d.hDC);
            g.Clear(Gdiplus::Color(255, 255, 255));
            if (s->image && s->image->GetLastStatus() == Gdiplus::Ok) {
                int width = d.rcItem.right - d.rcItem.left, height = d.rcItem.bottom - d.rcItem.top;
                double factor = std::min(static_cast<double>(width) / s->image->GetWidth(),
                                         static_cast<double>(height) / s->image->GetHeight());
                int drawWidth = static_cast<int>(s->image->GetWidth() * factor),
                    drawHeight = static_cast<int>(s->image->GetHeight() * factor);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.DrawImage(s->image.get(), d.rcItem.left + (width - drawWidth) / 2,
                            d.rcItem.top + (height - drawHeight) / 2, drawWidth, drawHeight);
            }
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor(reinterpret_cast<HDC>(w), s->theme.foreground);
        SetBkColor(reinterpret_cast<HDC>(w), s->theme.background);
        return reinterpret_cast<LRESULT>(s->background);
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect(reinterpret_cast<HDC>(w), &r, s->background);
        return 1;
    }
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        s->done = true;
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
void show_donation(AboutState &about) {
    DonationState s;
    s.about = &about;
    s.theme = about.theme;
    s.theme.font = nullptr;
    s.background = CreateSolidBrush(s.theme.background);
    auto bytes = resource_bytes(about.instance, IDR_EVI_CONTRIBUTION);
    if (!bytes.empty())
        s.stream = SHCreateMemStream(reinterpret_cast<const BYTE *>(bytes.data()),
                                     static_cast<UINT>(bytes.size()));
    if (s.stream)
        s.image.reset(Gdiplus::Bitmap::FromStream(s.stream, FALSE));
    if (!s.image || s.image->GetLastStatus() != Gdiplus::Ok) {
        SetWindowTextW(about.child(IDC_EVI_ABOUT_STATUS), about.t("resource_missing").c_str());
        return;
    }
    WNDCLASSW cls{};
    cls.hInstance = about.instance;
    cls.lpszClassName = DonateClass;
    cls.hIcon = LoadIconW(about.instance, MAKEINTRESOURCEW(AppIconResource));
    cls.lpfnWndProc = donation_proc;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    auto frame = centered_frame(about.window, 420, 496, s.theme.dpi, style);
    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, DonateClass,
                                  about.t("donate_title").c_str(), style, frame.left, frame.top,
                                  frame.right - frame.left, frame.bottom - frame.top, about.window,
                                  nullptr, about.instance, &s);
    if (!window)
        return;
    BOOL dark = s.theme.dark;
    DwmSetWindowAttribute(window, 20, &dark, sizeof dark);
    SetFocus(GetDlgItem(window, IDC_EVI_DONATE_CLOSE));
    modal_loop(window, about.window, s.done);
}
LRESULT CALLBACK about_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    auto *s = reinterpret_cast<AboutState *>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        s = static_cast<AboutState *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        s->window = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s)
        return DefWindowProcW(h, msg, w, l);
    switch (msg) {
    case WM_CREATE: {
        auto add = [&](int id, const wchar_t *cls, DWORD style, const std::wstring &label,
                       DWORD ex = 0) {
            return CreateWindowExW(ex, cls, label.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 1,
                                   1, h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   s->instance, nullptr);
        };
        add(IDC_EVI_ABOUT_ICON, L"STATIC", SS_ICON | SS_CENTERIMAGE | SS_REALSIZEIMAGE, L"");
        add(IDC_EVI_ABOUT_TITLE, L"STATIC", SS_LEFT, s->t("app"));
        add(IDC_EVI_ABOUT_VERSION, L"STATIC", SS_LEFT,
            s->t("version_label") + L" " + wide(EVIHCRA_VERSION) + L" · " + architecture());
        add(IDC_EVI_ABOUT_AUTHOR, L"STATIC", SS_LEFT, s->t("author_line"));
        add(IDC_EVI_ABOUT_REPOSITORY, L"STATIC", SS_LEFT, s->t("repository_label"));
        add(IDC_EVI_ABOUT_URL, L"EDIT", WS_TABSTOP | ES_READONLY | ES_AUTOHSCROLL,
            wide(EVIHCRA_REPOSITORY));
        add(IDC_EVI_ABOUT_BUILD, L"STATIC", SS_LEFT,
            s->t("build_date") + L": " + wide(EVIHCRA_BUILD_DATE));
        add(IDC_EVI_ABOUT_STATUS, L"STATIC", SS_LEFT, L"");
        for (auto p : {std::pair<int, const char *>{IDC_EVI_ABOUT_DONATE, "donate"},
                       {IDC_EVI_ABOUT_REPO, "copy_repo"},
                       {IDC_EVI_ABOUT_COPY, "copy_info"},
                       {IDC_EVI_ABOUT_CLOSE, "close"}})
            bind_button(add(p.first, L"BUTTON", WS_TABSTOP | BS_OWNERDRAW, s->t(p.second)),
                        s->theme);
        make_fonts(*s);
        layout_about(*s);
        return 0;
    }
    case WM_SIZE:
        layout_about(*s);
        return 0;
    case WM_GETMINMAXINFO: {
        auto *info = reinterpret_cast<MINMAXINFO *>(l);
        RECT frame{0, 0, s->px(560), s->px(270)};
        AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE,
                                 WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, s->theme.dpi);
        info->ptMinTrackSize = {frame.right - frame.left, frame.bottom - frame.top};
        return 0;
    }
    case WM_DPICHANGED: {
        s->theme.dpi = HIWORD(w);
        make_fonts(*s);
        auto *r = reinterpret_cast<RECT *>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        layout_about(*s);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case IDCANCEL:
        case IDC_EVI_ABOUT_CLOSE:
            DestroyWindow(h);
            return 0;
        case IDC_EVI_ABOUT_DONATE:
            show_donation(*s);
            return 0;
        case IDC_EVI_ABOUT_COPY:
        case IDC_EVI_ABOUT_REPO: {
            bool ok = copy_text(h, LOWORD(w) == IDC_EVI_ABOUT_COPY ? windows_lines(s->info)
                                                                   : wide(EVIHCRA_REPOSITORY));
            SetWindowTextW(s->child(IDC_EVI_ABOUT_STATUS),
                           s->t(ok ? "copied" : "copy_failed").c_str());
            return 0;
        }
        }
        break;
    case WM_DRAWITEM: {
        auto &d = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (d.CtlType == ODT_BUTTON)
            draw_button(d, s->theme);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(w);
        SetTextColor(dc, s->theme.foreground);
        SetBkColor(dc, s->theme.background);
        return reinterpret_cast<LRESULT>(s->background);
    }
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect(reinterpret_cast<HDC>(w), &r, s->background);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        RECT line{s->px(14), r.bottom - s->px(48), r.right - s->px(14), r.bottom - s->px(48) + 1};
        paint_separator(dc, line, s->theme);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        s->done = true;
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
} // namespace
void show_about(HWND owner, HINSTANCE instance, const Theme &theme, const std::string &language) {
    AboutState s;
    s.owner = owner;
    s.instance = instance;
    s.theme = theme;
    s.theme.font = nullptr;
    s.language = language;
    s.background = CreateSolidBrush(theme.background);
    s.info = s.t("app") + L"\n" + s.t("version_label") + L": " + wide(EVIHCRA_VERSION) +
             L"\n" + s.t("architecture") + L": " + architecture() +
             L"\n" + s.t("author_line") + L"\n" + s.t("repository_label") + L"\n" +
             wide(EVIHCRA_REPOSITORY) + L"\n" + s.t("build_date") + L": " +
             wide(EVIHCRA_BUILD_DATE) + L"\n" + s.t("compiler") + L": " + wide(EVIHCRA_COMPILER);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = AboutClass;
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(AppIconResource));
    cls.lpfnWndProc = about_proc;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    constexpr DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    RECT frame = centered_frame(owner, 580, 270, theme.dpi, style);
    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT |
                                      (language == "ar" ? WS_EX_LAYOUTRTL : 0), AboutClass,
                                  s.t("about_title").c_str(), style, frame.left, frame.top,
                                  frame.right - frame.left, frame.bottom - frame.top, owner,
                                  nullptr, instance, &s);
    if (window) {
        BOOL dark = theme.dark;
        DwmSetWindowAttribute(window, 20, &dark, sizeof dark);
        SetFocus(s.child(IDC_EVI_ABOUT_CLOSE));
        modal_loop(window, owner, s.done);
    }
    if (s.theme.font)
        DeleteObject(s.theme.font);
    if (s.titleFont)
        DeleteObject(s.titleFont);
    DeleteObject(s.background);
}
} // namespace evihcra::ui
