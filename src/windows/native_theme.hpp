#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>

namespace evihcra::ui {
struct Theme {
    bool dark = false;
    bool rtl = false;
    UINT dpi = 96;
    HFONT font = nullptr;
    COLORREF accent = RGB(0, 120, 215);
    COLORREF background = RGB(240, 240, 240);
    COLORREF surface = RGB(255, 255, 255);
    COLORREF foreground = RGB(24, 24, 24);
    COLORREF muted = RGB(100, 100, 100);
    COLORREF border = RGB(172, 172, 172);
    COLORREF stripe = RGB(247, 247, 247);
    void resolve(bool is_dark);
    int px(int value) const;
};
struct MenuItem {
    std::wstring label;
    bool checked = false;
    bool submenu = false;
    bool separator = false;
};
void bind_button(HWND, Theme &, bool primary = false);
void bind_checkbox(HWND, Theme &);
void bind_combo(HWND, Theme &);
void bind_header(HWND, Theme &);
void bind_tabs(HWND, Theme &);
void draw_button(const DRAWITEMSTRUCT &, const Theme &);
void draw_combo_item(const DRAWITEMSTRUCT &, const Theme &);
void draw_menu_item(const DRAWITEMSTRUCT &, const Theme &);
void measure_menu(MEASUREITEMSTRUCT &, const Theme &);
void paint_group(HDC, const RECT &, const std::wstring &, const Theme &);
void paint_separator(HDC, const RECT &, const Theme &);
void paint_empty_list(HDC, const RECT &, const std::wstring &, const Theme &);
} // namespace evihcra::ui
