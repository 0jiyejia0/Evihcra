#pragma once
#include <windows.h>

namespace evihcra::ui {
constexpr int AppIconResource = 101;

// LoadImage without LR_SHARED transfers ownership to the caller. Window icon
// handles remain alive until the window is destroyed or its DPI changes.
inline HICON load_app_icon(HINSTANCE instance, int width, int height = 0) {
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(AppIconResource), IMAGE_ICON,
                                         width, height ? height : width, LR_DEFAULTCOLOR));
}

class WindowIcons {
  public:
    WindowIcons() = default;
    WindowIcons(const WindowIcons &) = delete;
    WindowIcons &operator=(const WindowIcons &) = delete;
    ~WindowIcons() {
        if (large_)
            DestroyIcon(large_);
        if (small_)
            DestroyIcon(small_);
    }
    void apply(HWND window, HINSTANCE instance, UINT dpi) {
        auto large = load_app_icon(instance, GetSystemMetricsForDpi(SM_CXICON, dpi),
                                   GetSystemMetricsForDpi(SM_CYICON, dpi));
        auto small = load_app_icon(instance, GetSystemMetricsForDpi(SM_CXSMICON, dpi),
                                   GetSystemMetricsForDpi(SM_CYSMICON, dpi));
        if (!large || !small) {
            if (large)
                DestroyIcon(large);
            if (small)
                DestroyIcon(small);
            return;
        }
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
        if (large_)
            DestroyIcon(large_);
        if (small_)
            DestroyIcon(small_);
        large_ = large;
        small_ = small;
    }

  private:
    HICON large_ = nullptr;
    HICON small_ = nullptr;
};
} // namespace evihcra::ui
