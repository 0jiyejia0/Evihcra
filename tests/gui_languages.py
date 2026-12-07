"""Real Win32 locale switching, RTL geometry, persistence and screenshots."""
import argparse
import ctypes
import hashlib
import json
from pathlib import Path
import re
import subprocess
import time
import winreg
import win32con
import win32gui
import win32process
import win32ui
from PIL import Image, ImageGrab
from gui_smoke import wait_until


def main():
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--evidence', type=Path, required=True)
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    key_path = r'Software\EternalBlaze\Evihcra'
    saved = {}
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as key:
        for name in ('Language', 'English', 'Theme', 'Accent'):
            try:
                saved[name] = winreg.QueryValueEx(key, name)
            except FileNotFoundError:
                pass
    process = None
    checks = []
    try:
        process = subprocess.Popen([str(args.exe.resolve())])
        def find_window():
            found = []
            win32gui.EnumWindows(lambda h, _: found.append(h) if win32process.GetWindowThreadProcessId(h)[1] == process.pid and win32gui.GetClassName(h) == 'EvihcraNativeWindow' else None, None)
            return found[0] if found else None
        window = wait_until(find_window)
        def control(identifier):
            found = []
            win32gui.EnumChildWindows(window, lambda h, _: found.append(h) if win32gui.GetDlgCtrlID(h) == identifier else None, None)
            return found[0] if found else None
        wait_until(lambda: control(114))
        # Add a real file so action controls are enabled; no archive is written.
        process_source = Path(__file__).resolve()
        win32gui.SendMessage(window, win32con.WM_CLOSE, 0, 0)
        process.wait(timeout=5)
        process = subprocess.Popen([str(args.exe.resolve()), str(process_source)])
        window = wait_until(find_window)
        wait_until(lambda: control(114))
        expected = ['生成不压缩包', 'Create archive']
        translations = (Path(__file__).resolve().parents[1] / 'src/core/translations.inc').read_text(encoding='utf-8')
        row = re.search(r'^\{"create", \{(.*)\}\},$', translations, re.M).group(1)
        expected += json.loads('[' + row + ']')
        languages = ('zh', 'en', 'ja', 'ko', 'fr', 'ru', 'ar', 'tr')
        for index, lang in enumerate(languages):
            win32gui.SendMessage(window, win32con.WM_COMMAND, 320 + index, 0)
            assert win32gui.GetWindowText(control(114)) == expected[index]
            assert bool(win32gui.GetWindowLong(window, win32con.GWL_EXSTYLE) & 0x00400000) == (lang == 'ar')
            panel = win32gui.GetWindowRect(control(150))
            table = win32gui.GetWindowRect(control(100))
            assert (panel[0] < table[0]) if lang == 'ar' else (panel[0] > table[0])
            # Visible primary action labels must fit their actual font and HWND.
            for identifier in (101, 102, 103, 104, 113, 114, 123, 120, 110):
                h = control(identifier)
                caption = win32gui.GetWindowText(h)
                dc = win32gui.GetDC(h)
                # GDI handles from another process cannot be selected in ours.
                # Recreate the system message font used by the native app.
                font = win32gui.CreateFontIndirect(win32gui.SystemParametersInfo(
                    win32con.SPI_GETNONCLIENTMETRICS)['lfMessageFont'])
                old = win32gui.SelectObject(dc, font)
                class Rect(ctypes.Structure):
                    _fields_ = [('left', ctypes.c_long), ('top', ctypes.c_long), ('right', ctypes.c_long), ('bottom', ctypes.c_long)]
                size = Rect()
                ctypes.windll.user32.DrawTextW(ctypes.c_void_p(dc), caption, len(caption), ctypes.byref(size), 0x400 | 0x20 | 0x800)
                width = win32gui.GetClientRect(h)[2]
                win32gui.SelectObject(dc, old)
                win32gui.ReleaseDC(h, dc)
                win32gui.DeleteObject(font)
                padding = 22 if identifier == 110 else 8
                assert size.right + padding <= width, (lang, identifier, caption, size.right, width)
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as key:
                assert winreg.QueryValueEx(key, 'Language')[0] == lang
            win32gui.RedrawWindow(window, None, None, win32con.RDW_INVALIDATE | win32con.RDW_UPDATENOW | win32con.RDW_ALLCHILDREN)
            time.sleep(0.1)
            left, top, right, bottom = win32gui.GetWindowRect(window)
            raw = win32gui.GetWindowDC(window)
            dc = win32ui.CreateDCFromHandle(raw)
            memory = dc.CreateCompatibleDC()
            bitmap = win32ui.CreateBitmap()
            bitmap.CreateCompatibleBitmap(dc, right-left, bottom-top)
            memory.SelectObject(bitmap)
            assert ctypes.windll.user32.PrintWindow(window, memory.GetSafeHdc(), 2)
            Image.frombuffer('RGB', (right-left, bottom-top), bitmap.GetBitmapBits(True), 'raw', 'BGRX', 0, 1).save(args.evidence / f'{lang}.png')
            win32gui.DeleteObject(bitmap.GetHandle()); memory.DeleteDC(); dc.DeleteDC(); win32gui.ReleaseDC(window, raw)
            if lang == 'ar':
                # PrintWindow can mirror a mirrored window's entire raster.
                # Capture only this test window, above other windows, as a visual cross-check.
                win32gui.SetWindowPos(window, win32con.HWND_TOPMOST, 0, 0, 0, 0,
                                      win32con.SWP_NOMOVE | win32con.SWP_NOSIZE | win32con.SWP_NOACTIVATE)
                time.sleep(0.2)
                ImageGrab.grab(bbox=(left, top, right, bottom)).save(args.evidence / 'ar-screen.png')
                win32gui.SetWindowPos(window, win32con.HWND_NOTOPMOST, 0, 0, 0, 0,
                                      win32con.SWP_NOMOVE | win32con.SWP_NOSIZE | win32con.SWP_NOACTIVATE)
            checks.append({'language': lang, 'rtl': lang == 'ar', 'captions_fit': True})
        win32gui.PostMessage(window, win32con.WM_CLOSE, 0, 0)
        process.wait(timeout=5)
        report = {'status': 'PASS', 'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(), 'checks': checks}
        (args.evidence / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        print(json.dumps({'status': 'PASS', 'languages': len(checks)}))
    finally:
        if process and process.poll() is None:
            win32gui.PostMessage(window, win32con.WM_CLOSE, 0, 0)
            process.wait(timeout=5)
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as key:
            for name in ('Language', 'English', 'Theme', 'Accent'):
                if name in saved:
                    value, kind = saved[name]
                    winreg.SetValueEx(key, name, 0, kind, value)
                else:
                    try: winreg.DeleteValue(key, name)
                    except FileNotFoundError: pass


if __name__ == '__main__':
    main()
