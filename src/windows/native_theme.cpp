// Native-control painting for Evihcra. Layout and behavior were reviewed against
// ElegantHLK and AkashaVeil; this implementation is project-authored.
#include "native_theme.hpp"
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus {
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>
#include <vector>

namespace evihcra::ui {
namespace {
constexpr UINT_PTR ThemeSubclass = 0x455649;
enum class Kind { Button, Check, Combo, Header, Tabs };
struct Binding {
    Theme *theme;
    Kind kind;
    bool primary;
    bool hot = false;
};
Gdiplus::Color color(COLORREF c) {
    return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
}
COLORREF blend(COLORREF a, COLORREF b, int amount) {
    auto mix = [=](int x, int y) { return (x * (100 - amount) + y * amount) / 100; };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)),
               mix(GetBValue(a), GetBValue(b)));
}
struct Buffer {
    HDC destination, dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    RECT bounds;
    Buffer(HDC target, const RECT &r) : destination(target), bounds(r) {
        dc = CreateCompatibleDC(target);
        bitmap = CreateCompatibleBitmap(target, std::max(1L, r.right), std::max(1L, r.bottom));
        previous = SelectObject(dc, bitmap);
    }
    ~Buffer() {
        BitBlt(destination, bounds.left, bounds.top, bounds.right - bounds.left,
               bounds.bottom - bounds.top, dc, bounds.left, bounds.top, SRCCOPY);
        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
};
std::wstring caption(HWND h) {
    auto n = GetWindowTextLengthW(h);
    std::wstring s(static_cast<std::size_t>(n) + 1, L'\0');
    GetWindowTextW(h, s.data(), n + 1);
    s.resize(n);
    return s;
}
void fill(HDC dc, const RECT &r, COLORREF c) {
    Gdiplus::Graphics g(dc);
    Gdiplus::SolidBrush brush(color(c));
    g.FillRectangle(&brush, Gdiplus::Rect(r.left, r.top, r.right - r.left, r.bottom - r.top));
}
void label(HDC dc, RECT r, const std::wstring &text, const Theme &t, COLORREF c, UINT flags) {
    auto old = SelectObject(dc, t.font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r,
              flags | DT_NOPREFIX | (t.rtl ? DT_RTLREADING : 0));
    SelectObject(dc, old);
}
void outline(Gdiplus::Graphics &g, const RECT &r, COLORREF c, float width = 1.0f) {
    Gdiplus::Pen pen(color(c), width);
    g.DrawRectangle(
        &pen, static_cast<float>(r.left) + width / 2, static_cast<float>(r.top) + width / 2,
        static_cast<float>(r.right - r.left) - width, static_cast<float>(r.bottom - r.top) - width);
}
void check_paint(HWND h, HDC target, const Theme &t, bool hot) {
    RECT r;
    GetClientRect(h, &r);
    Buffer buffer(target, r);
    fill(buffer.dc, r, t.background);
    bool enabled = IsWindowEnabled(h) != FALSE;
    bool checked = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
    int size = t.px(13), y = (r.bottom - size) / 2;
    RECT box{t.px(1), y, t.px(1) + size, y + size};
    {
        Gdiplus::Graphics g(buffer.dc);
        Gdiplus::SolidBrush b(color(checked && enabled ? t.accent : t.surface));
        g.FillRectangle(&b, box.left, box.top, size, size);
        outline(g, box, hot && enabled ? t.accent : t.border);
        if (checked) {
            Gdiplus::Pen p(color(enabled ? RGB(255, 255, 255) : t.muted),
                           static_cast<float>(t.px(2)));
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::Point pts[] = {{box.left + t.px(3), y + t.px(6)},
                                    {box.left + t.px(5), y + t.px(9)},
                                    {box.left + t.px(10), y + t.px(3)}};
            g.DrawLines(&p, pts, 3);
        }
    }
    RECT text = r;
    text.left = box.right + t.px(5);
    label(buffer.dc, text, caption(h), t, enabled ? t.foreground : t.muted,
          DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (GetFocus() == h) {
        InflateRect(&text, -1, -t.px(3));
        DrawFocusRect(buffer.dc, &text);
    }
}
void combo_paint(HWND h, HDC target, const Theme &t, bool hot) {
    RECT r;
    GetClientRect(h, &r);
    Buffer buffer(target, r);
    bool enabled = IsWindowEnabled(h) != FALSE, focused = GetFocus() == h;
    auto bg = enabled ? t.surface : blend(t.surface, t.background, 60);
    fill(buffer.dc, r, bg);
    {
        Gdiplus::Graphics g(buffer.dc);
        outline(g, r, (hot || focused) && enabled ? t.accent : t.border);
        int x = r.right - t.px(12), y = r.bottom / 2;
        Gdiplus::Pen pen(color(enabled ? t.foreground : t.muted), static_cast<float>(t.px(1)));
        g.DrawLine(&pen, x - t.px(3), y - t.px(1), x, y + t.px(2));
        g.DrawLine(&pen, x, y + t.px(2), x + t.px(3), y - t.px(1));
    }
    RECT text = r;
    text.left += t.px(6);
    text.right -= t.px(23);
    label(buffer.dc, text, caption(h), t, enabled ? t.foreground : t.muted,
          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (focused) {
        InflateRect(&text, 0, -t.px(3));
        DrawFocusRect(buffer.dc, &text);
    }
}
void header_paint(HWND h, HDC target, const Theme &t) {
    RECT r;
    GetClientRect(h, &r);
    Buffer buffer(target, r);
    fill(buffer.dc, r, t.dark ? blend(t.surface, t.background, 35) : t.surface);
    int count = Header_GetItemCount(h);
    for (int i = 0; i < count; ++i) {
        RECT cell{};
        Header_GetItemRect(h, i, &cell);
        wchar_t value[256]{};
        HDITEMW item{};
        item.mask = HDI_TEXT | HDI_FORMAT;
        item.pszText = value;
        item.cchTextMax = 256;
        Header_GetItem(h, i, &item);
        {
            Gdiplus::Graphics g(buffer.dc);
            Gdiplus::Pen pen(color(t.border));
            g.DrawLine(&pen, Gdiplus::Point(cell.right - 1, cell.top + t.px(4)),
                       Gdiplus::Point(cell.right - 1, cell.bottom - t.px(4)));
            g.DrawLine(&pen, Gdiplus::Point(cell.left, cell.bottom - 1),
                       Gdiplus::Point(cell.right, cell.bottom - 1));
        }
        cell.left += t.px(6);
        cell.right -= t.px(6);
        label(buffer.dc, cell, value, t, t.foreground,
              DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  ((item.fmt & HDF_RIGHT) ? DT_RIGHT : DT_LEFT));
    }
}
void tabs_paint(HWND h, HDC target, const Theme &t) {
    RECT r{};
    GetClientRect(h, &r);
    Buffer buffer(target, r);
    fill(buffer.dc, r, t.background);
    int selected = TabCtrl_GetCurSel(h), count = TabCtrl_GetItemCount(h);
    for (int i = 0; i < count; ++i) {
        RECT cell{};
        TabCtrl_GetItemRect(h, i, &cell);
        wchar_t text[128]{};
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = text;
        item.cchTextMax = 128;
        TabCtrl_GetItem(h, i, &item);
        fill(buffer.dc, cell, i == selected ? t.surface : t.background);
        {
            Gdiplus::Graphics g(buffer.dc);
            outline(g, cell, t.border);
            if (i == selected) {
                Gdiplus::Pen pen(color(t.accent), static_cast<float>(t.px(2)));
                g.DrawLine(&pen, Gdiplus::Point(cell.left, cell.bottom - 1),
                           Gdiplus::Point(cell.right, cell.bottom - 1));
            }
        }
        RECT textRect = cell;
        InflateRect(&textRect, -t.px(6), 0);
        label(buffer.dc, textRect, text, t, t.foreground, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (GetFocus() == h && i == TabCtrl_GetCurFocus(h)) {
            InflateRect(&textRect, -1, -t.px(3));
            DrawFocusRect(buffer.dc, &textRect);
        }
    }
}
LRESULT CALLBACK subclass(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto *b = reinterpret_cast<Binding *>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, subclass, ThemeSubclass);
        delete b;
        return DefSubclassProc(h, msg, w, l);
    }
    if (msg == WM_MOUSEMOVE && !b->hot) {
        b->hot = true;
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, h, 0};
        TrackMouseEvent(&track);
        InvalidateRect(h, nullptr, FALSE);
    }
    if (msg == WM_MOUSELEAVE) {
        b->hot = false;
        InvalidateRect(h, nullptr, FALSE);
    }
    if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && b->kind != Kind::Button) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PAINT ? BeginPaint(h, &ps) : reinterpret_cast<HDC>(w);
        if (b->kind == Kind::Check)
            check_paint(h, dc, *b->theme, b->hot);
        else if (b->kind == Kind::Combo)
            combo_paint(h, dc, *b->theme, b->hot);
        else if (b->kind == Kind::Tabs)
            tabs_paint(h, dc, *b->theme);
        else
            header_paint(h, dc, *b->theme);
        if (msg == WM_PAINT)
            EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND && b->kind != Kind::Button)
        return 1;
    auto result = DefSubclassProc(h, msg, w, l);
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_ENABLE || msg == WM_SETTEXT ||
        msg == BM_SETCHECK || msg == CB_SETCURSEL || msg == WM_LBUTTONUP || msg == WM_KEYUP ||
        msg == WM_THEMECHANGED || msg == TCM_SETCURSEL || msg == TCM_SETCURFOCUS)
        InvalidateRect(h, nullptr, FALSE);
    return result;
}
void bind(HWND h, Theme &theme, Kind kind, bool primary = false) {
    auto *binding = new Binding{&theme, kind, primary};
    if (!SetWindowSubclass(h, subclass, ThemeSubclass, reinterpret_cast<DWORD_PTR>(binding)))
        delete binding;
}
} // namespace
int Theme::px(int value) const {
    return MulDiv(value, static_cast<int>(dpi), 96);
}
void Theme::resolve(bool is_dark) {
    dark = is_dark;
    background = dark ? RGB(32, 32, 32) : RGB(240, 240, 240);
    surface = dark ? RGB(39, 39, 39) : RGB(255, 255, 255);
    foreground = dark ? RGB(235, 235, 235) : RGB(24, 24, 24);
    muted = dark ? RGB(168, 168, 168) : RGB(100, 100, 100);
    border = dark ? RGB(100, 100, 100) : RGB(180, 180, 180);
    stripe = dark ? RGB(45, 45, 45) : RGB(247, 247, 247);
}
void bind_button(HWND h, Theme &t, bool primary) {
    bind(h, t, Kind::Button, primary);
}
void bind_checkbox(HWND h, Theme &t) {
    bind(h, t, Kind::Check);
}
void bind_combo(HWND h, Theme &t) {
    bind(h, t, Kind::Combo);
}
void bind_header(HWND h, Theme &t) {
    bind(h, t, Kind::Header);
}
void bind_tabs(HWND h, Theme &t) {
    bind(h, t, Kind::Tabs);
}
void draw_button(const DRAWITEMSTRUCT &d, const Theme &t) {
    DWORD_PTR data = 0;
    GetWindowSubclass(d.hwndItem, subclass, ThemeSubclass, &data);
    auto *b = reinterpret_cast<Binding *>(data);
    bool hot = b && b->hot;
    bool enabled = (d.itemState & ODS_DISABLED) == 0, pressed = (d.itemState & ODS_SELECTED) != 0;
    bool primary = b && b->primary;
    Buffer buffer(d.hDC, d.rcItem);
    fill(buffer.dc, d.rcItem, t.background);
    auto face = t.dark ? RGB(52, 52, 52) : RGB(253, 253, 253);
    if (enabled && (hot || pressed))
        face = blend(face, t.accent, pressed ? 22 : 10);
    auto edge = enabled && (hot || primary) ? t.accent : t.border;
    if (!enabled) {
        face = blend(face, t.background, 65);
        edge = blend(edge, t.background, 50);
    }
    {
        Gdiplus::Graphics g(buffer.dc);
        Gdiplus::Rect r(d.rcItem.left, d.rcItem.top, d.rcItem.right - d.rcItem.left,
                        d.rcItem.bottom - d.rcItem.top);
        Gdiplus::LinearGradientBrush brush(r, color(face), color(blend(face, t.background, 30)),
                                           Gdiplus::LinearGradientModeVertical);
        g.FillRectangle(&brush, r);
        outline(g, d.rcItem, edge, primary && enabled ? static_cast<float>(t.px(1)) : 1.0f);
    }
    RECT text = d.rcItem;
    InflateRect(&text, -t.px(5), 0);
    if (pressed)
        OffsetRect(&text, 0, t.px(1));
    label(buffer.dc, text, caption(d.hwndItem), t, enabled ? t.foreground : t.muted,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        RECT focus = d.rcItem;
        InflateRect(&focus, -t.px(3), -t.px(3));
        DrawFocusRect(buffer.dc, &focus);
    }
}
void draw_combo_item(const DRAWITEMSTRUCT &d, const Theme &t) {
    bool selected = (d.itemState & ODS_SELECTED) != 0, disabled = (d.itemState & ODS_DISABLED) != 0;
    auto bg = selected ? t.accent : t.surface;
    fill(d.hDC, d.rcItem, bg);
    std::wstring text;
    if (d.itemID != static_cast<UINT>(-1)) {
        auto n = SendMessageW(d.hwndItem, CB_GETLBTEXTLEN, d.itemID, 0);
        if (n >= 0) {
            text.resize(static_cast<std::size_t>(n) + 1);
            SendMessageW(d.hwndItem, CB_GETLBTEXT, d.itemID, reinterpret_cast<LPARAM>(text.data()));
            text.resize(n);
        }
    }
    RECT r = d.rcItem;
    r.left += t.px(6);
    r.right -= t.px(6);
    label(d.hDC, r, text, t,
          disabled   ? t.muted
          : selected ? RGB(255, 255, 255)
                     : t.foreground,
          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}
void measure_menu(MEASUREITEMSTRUCT &d, const Theme &t) {
    auto *item = reinterpret_cast<MenuItem *>(d.itemData);
    if (!item)
        return;
    HDC dc = GetDC(nullptr);
    auto old = SelectObject(dc, t.font);
    SIZE size{};
    GetTextExtentPoint32W(dc, item->label.c_str(), static_cast<int>(item->label.size()), &size);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    d.itemHeight = t.px(item->separator ? 8 : 25);
    d.itemWidth = std::max<LONG>(t.px(145), size.cx + t.px(48));
}
void draw_menu_item(const DRAWITEMSTRUCT &d, const Theme &t) {
    auto *item = reinterpret_cast<MenuItem *>(d.itemData);
    if (!item)
        return;
    bool selected = (d.itemState & ODS_SELECTED) != 0;
    fill(d.hDC, d.rcItem, selected ? blend(t.surface, t.accent, t.dark ? 30 : 14) : t.surface);
    Gdiplus::Graphics g(d.hDC);
    Gdiplus::Pen pen(color(t.foreground), static_cast<float>(t.px(1)));
    int cy = (d.rcItem.top + d.rcItem.bottom) / 2;
    if (item->separator) {
        Gdiplus::Pen border(color(t.border));
        g.DrawLine(&border, d.rcItem.left + t.px(8), cy, d.rcItem.right - t.px(8), cy);
        return;
    }
    if (item->checked) {
        int x = d.rcItem.left + t.px(9);
        g.DrawLine(&pen, x, cy, x + t.px(3), cy + t.px(3));
        g.DrawLine(&pen, x + t.px(3), cy + t.px(3), x + t.px(9), cy - t.px(4));
    }
    // Win32 supplies the submenu arrow for hSubMenu, including owner-drawn items.
    RECT r = d.rcItem;
    r.left += t.px(26);
    r.right -= t.px(20);
    label(d.hDC, r, item->label, t, t.foreground, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
}
void paint_group(HDC dc, const RECT &r, const std::wstring &caption, const Theme &t) {
    auto old = SelectObject(dc, t.font);
    SIZE size{};
    GetTextExtentPoint32W(dc, caption.c_str(), static_cast<int>(caption.size()), &size);
    SelectObject(dc, old);
    RECT border = r;
    border.top += size.cy / 2;
    {
        Gdiplus::Graphics g(dc);
        outline(g, border, t.border);
    }
    RECT text{r.left + t.px(8), r.top, r.left + t.px(12) + size.cx, r.top + size.cy};
    fill(dc, text, t.background);
    text.left += t.px(2);
    label(dc, text, caption, t, t.foreground, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
}
void paint_separator(HDC dc, const RECT &r, const Theme &t) {
    Gdiplus::Graphics g(dc);
    Gdiplus::Pen pen(color(t.border));
    g.DrawLine(&pen, Gdiplus::Point(r.left, r.top), Gdiplus::Point(r.right, r.top));
}
void paint_empty_list(HDC dc, const RECT &r, const std::wstring &value, const Theme &t) {
    RECT text = r;
    text.left += t.px(12);
    text.right -= t.px(12);
    int mid = (r.top + r.bottom) / 2;
    text.top = mid - t.px(19);
    text.bottom = mid + t.px(25);
    label(dc, text, value, t, t.muted, DT_CENTER | DT_WORDBREAK);
}
} // namespace evihcra::ui
