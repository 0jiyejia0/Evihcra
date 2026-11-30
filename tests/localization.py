"""Check complete embedded catalog coverage and all eight actual CLI locales."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    source = (root / 'src/core/i18n.cpp').read_text(encoding='utf-8')
    extra = (root / 'src/core/translations.inc').read_text(encoding='utf-8')
    keys = set(re.findall(r'^\s*\{"([a-z_]+)",\s*\{', source, re.M))
    translated = set(re.findall(r'^\{"([a-z_]+)",\s*\{', extra, re.M))
    aliases = {'maximum_short', 'preview', 'ready', 'ratio_note', 'help', 'ui_help'}
    assert not keys - translated - aliases, sorted(keys - translated - aliases)
    checks = []
    for lang in ('zh', 'ja', 'ko', 'en', 'fr', 'ru', 'ar', 'tr'):
        help_result = subprocess.run([str(args.exe.resolve()), '--help', '--lang', lang], capture_output=True, timeout=10)
        assert help_result.returncode == 0
        message = help_result.stdout.decode('utf-8')
        assert '--target' in message and 'docx' in message and '33100' in message
        error = subprocess.run([str(args.exe.resolve()), 'plan', '-o', 'unused.zip', '--json', '--lang', lang], capture_output=True, timeout=10)
        value = json.loads(error.stderr.decode('utf-8'))
        assert error.returncode == 2 and value['error'] == 'input_required'
        checks.append({'language': lang, 'message': value['message'], 'help_utf8': True})
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps({'status': 'PASS', 'catalog_keys': len(keys),
        'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(), 'checks': checks}, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'status': 'PASS', 'catalog_keys': len(keys), 'languages': len(checks)}))


if __name__ == '__main__':
    main()
