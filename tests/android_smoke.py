"""Emulator UI smoke through the real SAF picker and a separately decoded ZIP.

Requires an explicitly selected, disposable test emulator. Never targets an
unspecified device. Only reads/captures this application's and SAF's test UI.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess
import time
import uuid
import xml.etree.ElementTree as ET
import zipfile


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--adb', type=Path, required=True)
    p.add_argument('--serial', required=True)
    p.add_argument('--evidence', type=Path, required=True)
    p.add_argument('--apk', type=Path, required=True)
    args = p.parse_args()
    assert args.serial.startswith('emulator-'), 'Use a disposable test emulator'
    args.evidence.mkdir(parents=True, exist_ok=True)
    prefix = [str(args.adb), '-s', args.serial]
    def adb(*words, timeout=30):
        result = subprocess.run(prefix + list(words), capture_output=True, timeout=timeout)
        assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
        return result.stdout
    def nodes():
        raw = adb('exec-out', 'uiautomator', 'dump', '/dev/tty').decode('utf-8', 'replace')
        start = raw.find('<?xml')
        end = raw.find('</hierarchy>')
        assert start >= 0 and end >= 0, raw[:100]
        return list(ET.fromstring(raw[start:end + 12]).iter('node'))
    def tap(node):
        x1, y1, x2, y2 = map(int, re.findall(r'\d+', node.attrib['bounds']))
        adb('shell', 'input', 'tap', str((x1+x2)//2), str((y1+y2)//2))
        time.sleep(0.3)
    def find(text, contains=False, retries=8):
        for _ in range(retries):
            found = [n for n in nodes() if (text in n.attrib.get('text', '') if contains else n.attrib.get('text') == text)]
            if found: return found[0]
            time.sleep(0.4)
        raise AssertionError('Missing UI text: ' + text)
    def choose_language(current, selected):
        tap(find(': ' + current, contains=True))
        tap(find(selected))
    adb('shell', 'am', 'start', '-W', '-n', 'com.henglie.evihcra.debug/com.henglie.evihcra.MainActivity')
    time.sleep(2)
    # UI is a test installation; choose English before the SAF flow.
    labels = ('简体中文', 'English', '日本語', '한국어', 'Français', 'Русский', 'العربية', 'Türkçe')
    initial_nodes = nodes()
    initial = next(label for label in labels if any(n.attrib.get('text', '').endswith(': ' + label) for n in initial_nodes))
    if initial != 'English': choose_language(initial, 'English')
    unique = 'evihcra-' + uuid.uuid4().hex[:12]
    source = args.evidence / (unique + '.txt')
    original = ('Evihcra Android SAF roundtrip\n' * 100).encode()
    source.write_bytes(original)
    remote_input = '/sdcard/Download/' + source.name
    remote_output = '/sdcard/Download/' + unique + '.zip'
    adb('push', str(source), remote_input)
    tap(find('Add files'))
    try:
        tap(find(source.name, retries=3))
    except AssertionError:
        # Navigate from the provider's recent view to Downloads.
        candidates = [n for n in nodes() if n.attrib.get('content-desc') in ('Show roots', 'Open navigation drawer')]
        assert candidates, 'SAF roots control not found'
        tap(candidates[0]); tap(find('Downloads')); tap(find(source.name))
    find(source.name)
    # Reach the creation controls in the scrollable native form.
    for _ in range(5):
        if any(n.attrib.get('text') == 'Create archive' for n in nodes()): break
        adb('shell', 'input', 'swipe', '500', '1550', '500', '650', '250')
    tap(find('Create archive'))
    save = find('SAVE', retries=12)
    editors = [n for n in nodes() if n.attrib.get('class') == 'android.widget.EditText']
    assert editors
    tap(editors[0])
    adb('shell', 'input', 'keyevent', 'KEYCODE_MOVE_END')
    for _ in range(64): adb('shell', 'input', 'keyevent', 'KEYCODE_DEL')
    adb('shell', 'input', 'text', unique + '.zip')
    tap(find('SAVE'))
    data = None
    for _ in range(15):
        result = subprocess.run(prefix + ['exec-out', 'cat', remote_output], capture_output=True)
        if result.returncode == 0:
            try:
                with zipfile.ZipFile(io.BytesIO(result.stdout)) as z:
                    assert z.read(source.name) == original
                data = result.stdout
                break
            except zipfile.BadZipFile: pass
        time.sleep(0.5)
    assert data is not None, 'SAF export did not produce a complete independently readable ZIP'
    (args.evidence / 'saf-result.zip').write_bytes(data)
    # Scroll back to the language selector and exercise every translated form.
    for _ in range(5): adb('shell', 'input', 'swipe', '500', '550', '500', '1550', '200')
    current = 'English'
    checks = []
    for code, name in [('ja','日本語'), ('ko','한국어'), ('fr','Français'), ('ru','Русский'), ('ar','العربية'), ('tr','Türkçe'), ('zh','简体中文'), ('en','English')]:
        choose_language(current, name)
        find(': ' + name, contains=True)
        if code == 'ar': find('تم الإنشاء')
        (args.evidence / (code + '.png')).write_bytes(adb('exec-out', 'screencap', '-p'))
        current = name
        checks.append(code)
    report = {'status': 'PASS', 'serial': args.serial, 'sdk': adb('shell', 'getprop', 'ro.build.version.sdk').decode().strip(),
              'apk_sha256': hashlib.sha256(args.apk.read_bytes()).hexdigest(), 'ui_languages': checks,
              'saf_import_create_export_independent_zip_decode': True, 'output_bytes': len(data)}
    (args.evidence / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    adb('shell', 'rm', '-f', remote_input, remote_output)
    print(json.dumps(report))


if __name__ == '__main__':
    main()
