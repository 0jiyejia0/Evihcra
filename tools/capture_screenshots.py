"""Capture the real application with synthetic, public-safe demo data.

Requires Windows, pywin32, Pillow and pefile. Never captures the desktop.
Checks the embedded licenses and donation asset, then runs an EXE-only copy.
"""
import argparse
import ctypes
import hashlib
import json
import shutil
import subprocess
import tempfile
import time
import zipfile
import struct
from pathlib import Path
import winreg
import pefile
import win32api
import win32con
import win32gui
import win32process
import win32ui
from PIL import Image


def wait_until(predicate, seconds=15):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = predicate()
        if value:
            return value
        time.sleep(0.05)
    raise AssertionError("Application operation timed out")


def main():
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--images", required=True, type=Path)
    parser.add_argument("--evidence", required=True, type=Path)
    parser.add_argument("--samples-output", type=Path,
                        help="Keep the actual demo inputs and generated ZIP in a new directory")
    args = parser.parse_args()
    if args.samples_output and args.samples_output.exists():
        parser.error("--samples-output must be a new directory")
    exe = args.exe.resolve()
    args.images.mkdir(parents=True, exist_ok=True)
    args.evidence.mkdir(parents=True, exist_ok=True)
    resources = {}
    icons = {}
    groups = {}
    pe = pefile.PE(str(exe))
    for kind in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if kind.id == 10:
            for resource in kind.directory.entries:
                descriptor = resource.directory.entries[0].data.struct
                resources[resource.id] = pe.get_data(descriptor.OffsetToData, descriptor.Size)
        elif kind.id in (3, 14):
            for resource in kind.directory.entries:
                descriptor = resource.directory.entries[0].data.struct
                target = icons if kind.id == 3 else groups
                target[resource.id] = pe.get_data(descriptor.OffsetToData, descriptor.Size)
    expected_resources = {501: Path("LICENSE"), 502: Path("NOTICE"),
                          503: Path("third_party/mbedtls/LICENSE"),
                          520: Path("src/windows/assets/contribution.jpg")}
    for identifier, source in expected_resources.items():
        assert resources[identifier] == source.read_bytes(), source
    source_icon = Path("src/windows/assets/icon.ico").read_bytes()
    count = struct.unpack_from("<H", source_icon, 4)[0]
    assert 101 in groups and struct.unpack_from("<H", groups[101], 4)[0] == count == 9
    for index in range(count):
        source_entry = struct.unpack_from("<BBBBHHII", source_icon, 6 + index * 16)
        group_entry = struct.unpack_from("<BBBBHHIH", groups[101], 6 + index * 14)
        # RC normalizes a PNG entry's planes/bit-count fields; the image bytes
        # and dimensions must still be identical to the source ICO.
        assert source_entry[:4] == group_entry[:4]
        assert source_entry[6] == group_entry[6]
        size, offset = source_entry[-2:]
        assert icons[group_entry[-1]] == source_icon[offset:offset+size]
    assert b"AntiArchive" not in exe.read_bytes()
    assert "AntiArchive".encode("utf-16le") not in exe.read_bytes()
    key_path = r"Software\EternalBlaze\Evihcra"
    saved = {}
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as key:
            for name in ("Theme", "English", "Accent", "Language"):
                try:
                    saved[name] = winreg.QueryValueEx(key, name)
                except FileNotFoundError:
                    pass
    except FileNotFoundError:
        pass
    process = None
    window = None
    captured = []
    checks = []
    try:
        with tempfile.TemporaryDirectory(prefix="Evihcra-Demo-", dir="C:/", ignore_cleanup_errors=True) as temporary:
            root = Path(temporary)
            inputs = root / "Demo files"
            inputs.mkdir()
            (inputs / "notes.txt").write_bytes((b"Evihcra: every block contains original data.\r\n" * 1400))
            (inputs / "sample.bin").write_bytes(bytes(range(256)) * 512)
            (inputs / "table.csv").write_bytes(b"item,count\r\n" + b"example,300\r\n" * 1000)
            output = root / "Output"
            output.mkdir()
            isolated = root / "Standalone"
            isolated.mkdir()
            isolated_exe = isolated / "Evihcra.exe"
            shutil.copyfile(exe, isolated_exe)
            assert [p.name for p in isolated.iterdir()] == ["Evihcra.exe"]
            process = subprocess.Popen([str(isolated_exe), *map(str, inputs.iterdir())], cwd=isolated)

            def windows(classname):
                found = []
                def visit(hwnd, _):
                    if win32process.GetWindowThreadProcessId(hwnd)[1] == process.pid and win32gui.GetClassName(hwnd) == classname:
                        found.append(hwnd)
                win32gui.EnumWindows(visit, None)
                return found

            window = wait_until(lambda: windows("EvihcraNativeWindow"))[0]
            def find_control(parent, identifier):
                found = []
                def visit(hwnd, _):
                    if win32gui.GetDlgCtrlID(hwnd) == identifier:
                        found.append(hwnd)
                win32gui.EnumChildWindows(parent, visit, None)
                return found[0] if found else None
            wait_until(lambda: find_control(window, 123))
            assert win32gui.SendMessage(window, win32con.WM_GETICON, win32con.ICON_BIG, 0)
            assert win32gui.SendMessage(window, win32con.WM_GETICON, win32con.ICON_SMALL, 0)
            control = lambda identifier: find_control(window, identifier)
            click = lambda parent, identifier: win32gui.PostMessage(parent, win32con.WM_COMMAND, identifier, 0)
            def select(identifier, index):
                target = control(identifier)
                win32gui.SendMessage(target, win32con.CB_SETCURSEL, index, 0)
                win32gui.SendMessage(win32gui.GetParent(target), win32con.WM_COMMAND,
                                     win32api.MAKELONG(identifier, win32con.CBN_SELCHANGE), target)
            def get_text(hwnd):
                size = ctypes.windll.user32.SendMessageW(ctypes.c_void_p(hwnd), win32con.WM_GETTEXTLENGTH, 0, 0)
                buffer = ctypes.create_unicode_buffer(size + 1)
                ctypes.windll.user32.SendMessageW(ctypes.c_void_p(hwnd), win32con.WM_GETTEXT, len(buffer), buffer)
                return buffer.value
            def screenshot(hwnd, name, public=True):
                win32gui.RedrawWindow(hwnd, None, None, win32con.RDW_INVALIDATE | win32con.RDW_UPDATENOW | win32con.RDW_ALLCHILDREN)
                time.sleep(0.15)
                left, top, right, bottom = win32gui.GetWindowRect(hwnd)
                width, height = right - left, bottom - top
                raw_dc = win32gui.GetWindowDC(hwnd)
                dc = win32ui.CreateDCFromHandle(raw_dc)
                memory = dc.CreateCompatibleDC()
                bitmap = win32ui.CreateBitmap()
                bitmap.CreateCompatibleBitmap(dc, width, height)
                memory.SelectObject(bitmap)
                try:
                    assert ctypes.windll.user32.PrintWindow(ctypes.c_void_p(hwnd), ctypes.c_void_p(memory.GetSafeHdc()), 2)
                    image = Image.frombuffer("RGB", (width, height), bitmap.GetBitmapBits(True), "raw", "BGRX", 0, 1)
                    destination = (args.images if public else args.evidence) / name
                    image.save(destination)
                    captured.append({"name": name, "width": width, "height": height,
                                     "sha256": hashlib.sha256(destination.read_bytes()).hexdigest(),
                                     "public": public})
                finally:
                    win32gui.DeleteObject(bitmap.GetHandle())
                    memory.DeleteDC()
                    dc.DeleteDC()
                    win32gui.ReleaseDC(hwnd, raw_dc)

            win32gui.SendMessage(window, win32con.WM_COMMAND, 320, 0)
            win32gui.SendMessage(window, win32con.WM_COMMAND, 311, 0)
            dest = output / "demo-300.zip"
            win32gui.SendMessage(control(105), win32con.WM_SETTEXT, 0, str(dest))
            win32gui.SendMessage(control(113), win32con.BM_CLICK, 0, 0)
            wait_until(lambda: win32gui.IsWindowEnabled(control(113)))
            assert "预计产物" in get_text(control(121))
            win32gui.SendMessage(control(114), win32con.BM_CLICK, 0, 0)
            wait_until(lambda: win32gui.IsWindowEnabled(control(114)))
            with zipfile.ZipFile(dest) as archive:
                for source in inputs.iterdir():
                    assert archive.read(source.name) == source.read_bytes()
            source_bytes = sum(p.stat().st_size for p in inputs.iterdir())
            actual_ratio = dest.stat().st_size * 100 / source_bytes
            screenshot(window, "main-light.png")
            win32gui.SendMessage(window, win32con.WM_COMMAND, 312, 0)
            screenshot(window, "main-dark.png")
            win32gui.SendMessage(window, win32con.WM_COMMAND, 321, 0)
            screenshot(window, "main-en.png")
            select(107, 1)
            select(111, 1)
            screenshot(window, "encryption-en.png")
            win32gui.SendMessage(window, win32con.WM_COMMAND, 320, 0)
            screenshot(window, "encryption.png")
            checks.append("Documented example is an actual independently decoded archive")

            for language, suffix in ((320, ""), (321, "-en")):
                win32gui.SendMessage(window, win32con.WM_COMMAND, language, 0)
                click(window, 120)
                about = wait_until(lambda: windows("EvihcraAboutWindow"))[0]
                wait_until(lambda: find_control(about, 1023))
                wait_until(lambda: not win32gui.IsWindowEnabled(window))
                assert win32gui.SendMessage(about, win32con.WM_GETICON, win32con.ICON_BIG, 0)
                assert win32gui.SendMessage(about, win32con.WM_GETICON, win32con.ICON_SMALL, 0)
                assert win32gui.SendMessage(find_control(about, 1007), win32con.STM_GETICON, 0, 0)
                assert not find_control(about, 1010), "About must not contain a tab control"
                assert not find_control(about, 1011), "About must not contain the old license body"
                page_text = "\n".join(get_text(find_control(about, identifier))
                                      for identifier in (1001, 1002, 1003, 1004, 1005, 1006))
                assert "Henglie/Evihcra" in page_text and "Henglie" in page_text
                for unwanted in ("Copyright", "Apache", "Mbed TLS", "许可证", "第三方", "版权信息", "AntiArchive",
                                 "开发版", "未发布", "Development", "unreleased"):
                    assert unwanted not in page_text, unwanted
                assert Path("VERSION").read_text(encoding="utf-8").strip() in get_text(find_control(about, 1002))
                screenshot(about, f"about{suffix}.png")
                bounds = win32gui.GetWindowRect(about)
                for identifier in (1001, 1002, 1003, 1004, 1005, 1006, 1007, 1020, 1021, 1022, 1023):
                    rect = win32gui.GetWindowRect(find_control(about, identifier))
                    assert bounds[0] <= rect[0] < rect[2] <= bounds[2]
                    assert bounds[1] <= rect[1] < rect[3] <= bounds[3]
                click(about, 1020)
                donation = wait_until(lambda: windows("EvihcraContributionWindow"))[0]
                wait_until(lambda: find_control(donation, 1101))
                wait_until(lambda: not win32gui.IsWindowEnabled(about))
                assert win32gui.SendMessage(donation, win32con.WM_GETICON, win32con.ICON_SMALL, 0)
                screenshot(donation, f"support{suffix}.png")
                win32gui.PostMessage(donation, win32con.WM_CLOSE, 0, 0)
                wait_until(lambda: not windows("EvihcraContributionWindow"))
                wait_until(lambda: win32gui.IsWindowEnabled(about))
                win32gui.PostMessage(about, win32con.WM_KEYDOWN, win32con.VK_ESCAPE, 0)
                wait_until(lambda: not windows("EvihcraAboutWindow"))
                wait_until(lambda: win32gui.IsWindowEnabled(window))
            checks += ["Single-page About in zh/en without tabs or license/third-party text", "Metadata and buttons fit compact window",
                       "Donation image works from an EXE-only directory", "Nested modal owner restoration",
                       "Esc closes About", "No external prototype attribution in GUI binary",
                       "All nine ICO frames embedded without changes", "Main/About/Support window icons and About header icon"]
            win32gui.PostMessage(window, win32con.WM_CLOSE, 0, 0)
            process.wait(timeout=8)
            assert process.returncode == 0
            if args.samples_output:
                kept = args.samples_output.resolve()
                kept.mkdir(parents=True, exist_ok=False)
                shutil.copytree(inputs, kept / "原始文件")
                shutil.copyfile(dest, kept / "demo-300.zip")
                checks.append("Actual screenshot inputs and ZIP preserved for the experiment bundle")
        report = {"status": "PASS", "exe_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
                  "screenshots": captured, "checks": checks,
                  "demo": {"source_bytes": source_bytes, "archive_bytes": round(source_bytes * actual_ratio / 100),
                           "ratio_percent": actual_ratio},
                  "resources": {str(key): hashlib.sha256(value).hexdigest() for key, value in resources.items()}}
        (args.evidence / "capture-report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps({"status": "PASS", "screenshots": len(captured), "checks": len(checks), "ratio": actual_ratio}))
    finally:
        if process and process.poll() is None:
            for cls in ("EvihcraContributionWindow", "EvihcraAboutWindow", "EvihcraNativeWindow"):
                for hwnd in windows(cls):
                    win32gui.PostMessage(hwnd, win32con.WM_CLOSE, 0, 0)
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)
        if "root" in locals() and root.exists():
            resolved = root.resolve()
            assert resolved.parent == Path("C:/") and resolved.name.startswith("Evihcra-Demo-")
            shutil.rmtree(resolved)
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as key:
            for name in ("Theme", "English", "Accent", "Language"):
                if name in saved:
                    value, kind = saved[name]
                    winreg.SetValueEx(key, name, 0, kind, value)
                else:
                    try:
                        winreg.DeleteValue(key, name)
                    except FileNotFoundError:
                        pass


if __name__ == "__main__":
    main()
