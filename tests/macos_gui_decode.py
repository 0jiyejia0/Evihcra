"""Independently decode outputs produced through the real AppKit workflow test."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--fixtures', required=True, type=Path)
    p.add_argument('--sevenzip', required=True, type=Path)
    args = p.parse_args()
    source = args.fixtures / '测试 sample.bin'
    with zipfile.ZipFile(args.fixtures / 'plain.zip') as archive:
        assert archive.namelist() == [source.name]
        assert archive.read(source.name) == source.read_bytes()
        assert archive.infolist()[0].date_time[0] >= 2024
        assert archive.testzip() is None
    target_archive = args.fixtures / 'target-size.zip'
    assert target_archive.is_file() and target_archive.stat().st_size == 204800
    with zipfile.ZipFile(target_archive) as archive:
        assert archive.namelist() == [source.name]
        assert archive.read(source.name) == source.read_bytes()
        assert archive.testzip() is None
    with zipfile.ZipFile(args.fixtures / 'custom-mtime.zip') as archive:
        assert archive.namelist() == [source.name]
        assert archive.read(source.name) == source.read_bytes()
        assert archive.infolist()[0].date_time == (2025, 6, 15, 14, 30, 40)
        assert archive.testzip() is None
    output = args.fixtures / 'encrypted-decoded'
    assert not output.exists()
    result = subprocess.run([str(args.sevenzip), 'x', '-y', '-bd', '-bb0',
        '-pgui-test-011', '-o' + str(output), str(args.fixtures / 'encrypted.zip')],
        capture_output=True, timeout=30)
    assert result.returncode == 0, result.stdout.decode('utf-8', 'replace')
    assert (output / source.name).read_bytes() == source.read_bytes()
    assert not list(args.fixtures.glob('*.tmp'))
    assert not (args.fixtures / 'cancelled.zip').exists()
    assert not (args.fixtures / 'close-during-task.zip').exists()
    report = args.fixtures / 'gui-report.json'
    value = json.loads(report.read_text(encoding='utf-8'))
    value['checks'] += ['independent ZIP decode', 'independent target size ZIP decode',
                        'independent 7-Zip AES extraction']
    value['archive_hashes'] = {name: hashlib.sha256((args.fixtures / name).read_bytes()).hexdigest()
                               for name in ('plain.zip', 'encrypted.zip', 'target-size.zip')}
    report.write_text(json.dumps(value, indent=2), encoding='utf-8')
    print(json.dumps({'status': 'PASS', 'checks': len(value['checks'])}))


if __name__ == '__main__':
    main()
