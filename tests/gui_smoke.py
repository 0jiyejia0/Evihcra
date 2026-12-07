"""Run the actual Win32 app, preview/create, switch languages/themes and cancel.

Only operates on the process created here and restores its settings afterward.
"""
import argparse
import ctypes
import json
import hashlib
from pathlib import Path
import subprocess
import tempfile
import time
import winreg
import zipfile
import win32api
import win32con
import win32gui
import win32process
from PIL import Image


def wait_until(predicate, seconds=15):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = predicate()
        if value:
            return value
        time.sleep(0.05)
    raise AssertionError("GUI operation timed out")


def main():
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    key_path = r"Software\EternalBlaze\Evihcra"
    old_values = {}
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as key:
            for name in ("Theme", "English", "Accent", "Language"):
                try:
                    old_values[name] = winreg.QueryValueEx(key, name)
                except FileNotFoundError:
                    pass
    except FileNotFoundError:
        pass
    process = None
    window = None
    try:
        with tempfile.TemporaryDirectory(prefix="evihcra-gui-") as temporary:
            root = Path(temporary)
            source = root / "界面 test.bin"
            original = bytes(range(256)) * 256
            source.write_bytes(original)
            process = subprocess.Popen([str(args.exe.resolve()), str(source)])

            def find_window():
                windows = []
                def collect(hwnd, _):
                    if win32process.GetWindowThreadProcessId(hwnd)[1] == process.pid and win32gui.GetClassName(hwnd) == "EvihcraNativeWindow":
                        windows.append(hwnd)
                win32gui.EnumWindows(collect, None)
                return windows[0] if windows else None

            window = wait_until(find_window)
            def controls_ready():
                try:
                    return win32gui.IsWindowVisible(window) and win32gui.GetDlgItem(window, 105)
                except Exception:
                    return False
            wait_until(controls_ready)
            def control(identifier):
                matches = []
                def collect_child(hwnd, _):
                    if win32gui.GetDlgCtrlID(hwnd) == identifier:
                        matches.append(hwnd)
                win32gui.EnumChildWindows(window, collect_child, None)
                assert matches, f"Missing control {identifier}"
                return matches[0]
            click = lambda identifier: win32gui.SendMessage(control(identifier), win32con.BM_CLICK, 0, 0)

            def select(identifier, value):
                win32gui.SendMessage(control(identifier), win32con.CB_SETCURSEL, value, 0)
                win32gui.SendMessage(win32gui.GetParent(control(identifier)), win32con.WM_COMMAND, win32api.MAKELONG(identifier, win32con.CBN_SELCHANGE), control(identifier))

            def edit_text(identifier):
                buffer = ctypes.create_unicode_buffer(32768)
                ctypes.windll.user32.SendMessageW(ctypes.c_void_p(control(identifier)),
                                                 win32con.WM_GETTEXT, len(buffer), buffer)
                return buffer.value

            # Issue #14: format changes replace one complete suffix and are idempotent,
            # including Office formats, uppercase names and compound TAR extensions.
            extensions = ("zip", "7z", "gz", "zlib", "xz", "tar.gz", "tar.xz",
                          "tar.zlib", "docx", "xlsx", "pptx", "br", "tar.br")
            suffix_changes = 0
            for old in (*extensions, "gzip"):
                for index, extension in enumerate(extensions):
                    before = root / "folder.docx" / ("report.v1." + old.upper())
                    expected = before.parent / ("report.v1." + extension)
                    win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(before))
                    for _ in range(2):
                        select(107, index)
                        actual = edit_text(105)
                        assert actual == str(expected), (before, extension, actual, expected)
                        suffix_changes += 1
            select(107, 0)

            win32gui.SendMessage(window, win32con.WM_COMMAND, 320, 0)  # Language = zh
            win32gui.SendMessage(window, win32con.WM_COMMAND, 311, 0)  # Theme = light
            assert win32gui.GetClassName(control(100)) == "SysListView32"
            assert not win32gui.GetWindowLong(window, win32con.GWL_STYLE) & win32con.WS_VSCROLL
            assert not win32gui.IsWindowVisible(control(108)), "ZIP should not show the 7z codec selector"
            assert not win32gui.IsWindowVisible(control(112)), "Unencrypted mode should not show a password field"
            assert not win32gui.IsWindowVisible(control(127)), "Default time mode should not show custom timestamp input"
            dest = root / "gui-result.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(dest))
            buffer = ctypes.create_unicode_buffer(32768)
            ctypes.windll.user32.SendMessageW(ctypes.c_void_p(control(105)), win32con.WM_GETTEXT, len(buffer), buffer)
            assert buffer.value == str(dest), (buffer.value, str(dest))
            click(113)  # Preview
            wait_until(lambda: win32gui.IsWindowEnabled(control(113)))
            assert "预计产物" in win32gui.GetWindowText(control(121))
            assert not dest.exists()
            click(114)  # Create
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert dest.exists(), (win32gui.GetWindowText(control(121)), win32gui.GetWindowText(control(105)), list(root.iterdir()))
            with zipfile.ZipFile(dest) as archive:
                assert archive.read(source.name) == original
                assert archive.infolist()[0].date_time[0] >= 2024

            def screenshot(filename):
                win32gui.ShowWindow(window, win32con.SW_SHOWNOACTIVATE)
                win32gui.RedrawWindow(window, None, None, win32con.RDW_INVALIDATE | win32con.RDW_UPDATENOW | win32con.RDW_ALLCHILDREN)
                time.sleep(0.2)
                import win32ui
                left, top, right, bottom = win32gui.GetWindowRect(window)
                width, height = right - left, bottom - top
                source_dc = win32gui.GetWindowDC(window)
                dc = win32ui.CreateDCFromHandle(source_dc)
                memory = dc.CreateCompatibleDC()
                bitmap = win32ui.CreateBitmap()
                bitmap.CreateCompatibleBitmap(dc, width, height)
                memory.SelectObject(bitmap)
                assert ctypes.windll.user32.PrintWindow(window, memory.GetSafeHdc(), 2)
                image = Image.frombuffer("RGB", (width, height), bitmap.GetBitmapBits(True), "raw", "BGRX", 0, 1)
                image.save(args.evidence / filename)
                win32gui.DeleteObject(bitmap.GetHandle())
                memory.DeleteDC()
                dc.DeleteDC()
                win32gui.ReleaseDC(window, source_dc)

            screenshot("gui-zh-light.png")
            win32gui.SendMessage(window, win32con.WM_COMMAND, 321, 0)
            win32gui.SendMessage(window, win32con.WM_COMMAND, 312, 0)
            assert win32gui.GetWindowText(control(114)) == "Create archive"
            assert "Created" in win32gui.GetWindowText(control(121))
            screenshot("gui-en-dark.png")
            click(110)
            assert not win32gui.IsWindowEnabled(control(109))
            assert not win32gui.IsWindowEnabled(control(128))
            click(110)
            assert win32gui.IsWindowEnabled(control(109))
            assert win32gui.IsWindowEnabled(control(128))
            select(128, 1)
            assert edit_text(109) == "10"
            target_size_dest = root / "gui-target-size.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(target_size_dest))
            win32gui.SendMessage(control(109), win32con.WM_SETTEXT, 0, "10K")
            click(113)
            wait_until(lambda: win32gui.IsWindowEnabled(control(113)))
            status = win32gui.GetWindowText(control(121))
            assert status == "Enter a valid number and check mutually exclusive options.", status
            assert not target_size_dest.exists()
            select(128, 2)
            win32gui.SendMessage(control(109), win32con.WM_SETTEXT, 0, "200")
            click(113)
            wait_until(lambda: win32gui.IsWindowEnabled(control(113)))
            status = win32gui.GetWindowText(control(121))
            assert "预计产物" in status or "Estimated archive" in status, status
            assert "+0 B" in status, status
            assert not target_size_dest.exists()
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert target_size_dest.exists(), win32gui.GetWindowText(control(121))
            assert target_size_dest.stat().st_size == 204800
            with zipfile.ZipFile(target_size_dest) as archive:
                assert archive.read(source.name) == original
            select(128, 0)
            assert edit_text(109) == "300"

            # Format-dependent controls and default-window fit, including encrypted 7z.
            select(107, 1)
            select(111, 1)
            assert win32gui.IsWindowVisible(control(108))
            assert win32gui.IsWindowVisible(control(112))
            panel_rect = win32gui.GetWindowRect(control(150))
            for identifier in (107, 108, 109, 128, 110, 111, 112, 126, 113, 114, 116):
                rect = win32gui.GetWindowRect(control(identifier))
                assert panel_rect[1] <= rect[1] < rect[3] <= panel_rect[3], (identifier, rect, panel_rect)
            screenshot("gui-en-dark-encrypted.png")
            select(111, 0)
            select(107, 0)
            # Opening the actual native settings menu must not block or crash the app.
            win32gui.PostMessage(window, win32con.WM_COMMAND, 123, 0)
            def find_menu():
                menus = []
                def visit(hwnd, _):
                    if win32process.GetWindowThreadProcessId(hwnd)[1] == process.pid and win32gui.GetClassName(hwnd) == "#32768":
                        menus.append(hwnd)
                win32gui.EnumWindows(visit, None)
                return menus[0] if menus else None
            menu_window = wait_until(find_menu)
            ctypes.windll.user32.SendMessageW.restype = ctypes.c_ssize_t
            actual_menu = ctypes.windll.user32.SendMessageW(ctypes.c_void_p(menu_window), 0x01E1, 0, 0)
            assert win32gui.GetMenuItemCount(actual_menu) == 5
            theme_menu = win32gui.GetSubMenu(actual_menu, 0)
            assert [win32gui.GetMenuItemID(theme_menu, i) for i in range(3)] == [310, 311, 312]
            assert win32gui.GetMenuItemID(actual_menu, 2) == 330
            win32gui.PostMessage(window, win32con.WM_CANCELMODE, 0, 0)
            wait_until(lambda: not find_menu())
            win32gui.SendMessage(window, win32con.WM_COMMAND, 311, 0)
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as settings:
                assert winreg.QueryValueEx(settings, "Theme")[0] == 1, winreg.QueryValueEx(settings, "Theme")
            win32gui.SendMessage(window, win32con.WM_COMMAND, 312, 0)
            # The custom-painted combo retains the native keyboard selection.
            win32gui.PostMessage(window, win32con.WM_NEXTDLGCTL, control(107), 1)
            time.sleep(0.05)
            win32gui.SendMessage(control(107), win32con.WM_KEYDOWN, win32con.VK_DOWN, 0)
            win32gui.SendMessage(control(107), win32con.WM_KEYUP, win32con.VK_DOWN, 0)
            assert win32gui.SendMessage(control(107), win32con.CB_GETCURSEL, 0, 0) == 1
            select(107, 0)
            # Encryption through the real UI shares the core and produces a valid ZIP AES file.
            select(111, 1)
            win32gui.SendMessage(control(112), win32con.WM_SETTEXT, 0, "gui-test-password")
            encrypted = root / "gui-encrypted.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(encrypted))
            click(113)
            wait_until(lambda: win32gui.IsWindowEnabled(control(113)))
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert encrypted.exists(), win32gui.GetWindowText(control(121))
            test = subprocess.run(["C:/Program Files/7-Zip/7z.exe", "t", str(encrypted), "-pgui-test-password"], capture_output=True, timeout=20)
            assert test.returncode == 0, test.stderr
            select(111, 0)
            # Use the actual format and level controls; the normal ZIP target must survive the round trip.
            previous_max = win32gui.SendMessage(control(110), win32con.BM_GETCHECK, 0, 0)
            select(107, 11)  # Bloatli (.br)
            assert win32gui.IsWindowVisible(control(125))
            assert win32gui.SendMessage(control(125), win32con.CB_GETCURSEL, 0, 0) == 11
            select(125, 3)
            bloatli = root / "gui-level-3.br"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(bloatli))
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            restored = root / "gui-level-3.bin"
            subprocess.run([str(args.exe.resolve()), "decompress", str(bloatli), "-o", str(restored)], check=True)
            assert restored.read_bytes() == original
            select(107, 0)
            assert not win32gui.IsWindowVisible(control(125))
            assert win32gui.SendMessage(control(110), win32con.BM_GETCHECK, 0, 0) == previous_max
            # Custom and fixed modification times through the real GUI controls.
            select(126, 2)  # Custom time
            assert win32gui.IsWindowVisible(control(127))
            win32gui.SendMessage(control(127), win32con.WM_SETTEXT, 0, "2025-06-15 14:30:40")
            custom_dest = root / "gui-custom-time.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(custom_dest))
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert custom_dest.exists(), win32gui.GetWindowText(control(121))
            with zipfile.ZipFile(custom_dest) as archive:
                assert archive.infolist()[0].date_time == (2025, 6, 15, 14, 30, 40)
            select(126, 3)  # Fixed 1980-01-01
            assert not win32gui.IsWindowVisible(control(127))
            fixed_dest = root / "gui-fixed-time.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(fixed_dest))
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert fixed_dest.exists(), win32gui.GetWindowText(control(121))
            with zipfile.ZipFile(fixed_dest) as archive:
                assert archive.infolist()[0].date_time == (1980, 1, 1, 0, 0, 0)
            select(126, 0)  # Back to source file time
            # Cancellation through the real GUI worker, not a mocked token.
            source.write_bytes(b"a" * (32 * 1024 * 1024))
            cancelled_output = root / "cancelled.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(cancelled_output))
            win32gui.SendMessage(control(110), win32con.BM_SETCHECK, win32con.BST_CHECKED, 0)
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(115)))
            click(115)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert "Cancelled" in win32gui.GetWindowText(control(121))
            assert not cancelled_output.exists()
            assert not list(root.glob("*.tmp"))
            # The window remains usable after cancellation.
            source.write_bytes(original)
            win32gui.SendMessage(control(110), win32con.BM_SETCHECK, win32con.BST_UNCHECKED, 0)
            click(114)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            assert cancelled_output.exists()
            dpi = ctypes.windll.user32.GetDpiForWindow(ctypes.c_void_p(window))
            win32gui.MoveWindow(window, 0, 0, round(780 * dpi / 96), round(380 * dpi / 96), True)
            minimum, maximum = ctypes.c_int(), ctypes.c_int()
            assert ctypes.windll.user32.GetScrollRange(ctypes.c_void_p(control(150)), win32con.SB_VERT, ctypes.byref(minimum), ctypes.byref(maximum))
            assert maximum.value > win32gui.GetClientRect(control(150))[3]
            win32gui.SendMessage(control(150), win32con.WM_VSCROLL, win32con.SB_BOTTOM, 0)
            panel_rect = win32gui.GetWindowRect(control(150))
            output_button = win32gui.GetWindowRect(control(116))
            assert panel_rect[1] <= output_button[1] < output_button[3] <= panel_rect[3], (panel_rect, output_button)
            panel_width = win32gui.GetClientRect(control(150))[2]
            for identifier in (109, 128, 110, 111, 113, 114, 116):
                rect = win32gui.GetWindowRect(control(identifier))
                assert rect[2] <= panel_rect[0] + panel_width + 1, (identifier, rect, panel_rect, panel_width)
            screenshot("gui-short-window.png")
            # Tab order must include all visible workflow controls and scroll focused controls into view.
            win32gui.PostMessage(window, win32con.WM_NEXTDLGCTL, control(101), 1)
            time.sleep(0.05)
            seen = set()
            sequence = []
            for _ in range(48):
                thread = win32process.GetWindowThreadProcessId(window)[0]
                from ctypes import wintypes
                class GuiInfo(ctypes.Structure):
                    _fields_ = [("cbSize", wintypes.DWORD), ("flags", wintypes.DWORD),
                                ("hwndActive", wintypes.HWND), ("hwndFocus", wintypes.HWND),
                                ("hwndCapture", wintypes.HWND), ("hwndMenuOwner", wintypes.HWND),
                                ("hwndMoveSize", wintypes.HWND), ("hwndCaret", wintypes.HWND),
                                ("rcCaret", wintypes.RECT)]
                gui_info = GuiInfo()
                gui_info.cbSize = ctypes.sizeof(gui_info)
                assert ctypes.windll.user32.GetGUIThreadInfo(thread, ctypes.byref(gui_info))
                focused = gui_info.hwndFocus
                if focused:
                    identifier = win32gui.GetDlgCtrlID(focused)
                    seen.add(identifier)
                    sequence.append(identifier)
                win32gui.PostMessage(focused or window, win32con.WM_KEYDOWN, win32con.VK_TAB, 0)
                win32gui.PostMessage(focused or window, win32con.WM_KEYUP, win32con.VK_TAB, 0)
                time.sleep(0.06)
                if {100, 105, 107, 109, 128, 110, 111, 113, 114, 123, 120}.issubset(seen):
                    break
            assert {100, 105, 107, 109, 128, 110, 111, 113, 114, 123, 120}.issubset(seen), sequence
            click(104)
            assert not win32gui.IsWindowEnabled(control(114))
            screenshot("gui-empty.png")
            win32gui.PostMessage(window, win32con.WM_CLOSE, 0, 0)
            process.wait(timeout=10)
            assert process.returncode == 0
        report = {"status": "PASS", "exe_sha256": hashlib.sha256(args.exe.read_bytes()).hexdigest(), "checks": ["native report list", "compact window without page scrolling", "actual GUI preview", "actual GUI creation + independent ZIP decode", "zh/en via settings commands", "light/dark", "conditional codec/password controls", "encrypted controls fit default window", "actual settings popup + submenu structure", "native combo key selection", "encrypted preview to create + independent 7-Zip test", "Tab focus traversal", "worker cancellation", "recovery after cancellation", "short-window panel scrolling", "empty-input action state", "clean exit"], "limits": "Automated GUI smoke only; manual menu mouse selection, DPI, accessibility and visual acceptance remain open."}
        report["checks"].append("Office and compound suffix replacement / repeated selection")
        report["checks"].append("Target size preview and exact ZIP size with independent decode")
        report["suffix_changes"] = suffix_changes
        (args.evidence / "gui-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(json.dumps(report))
    finally:
        if process and process.poll() is None:
            if window:
                win32gui.PostMessage(window, win32con.WM_CLOSE, 0, 0)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as key:
            for name in ("Theme", "English", "Accent", "Language"):
                if name in old_values:
                    value, kind = old_values[name]
                    winreg.SetValueEx(key, name, 0, kind, value)
                else:
                    try:
                        winreg.DeleteValue(key, name)
                    except FileNotFoundError:
                        pass


if __name__ == "__main__":
    main()
