"""Exercise Bloatli through the public CLI; optionally use two external decoders."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--brotli', type=Path, help='Google brotli CLI')
    parser.add_argument('--go-check', type=Path, help='external .br/original comparator')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    exe = args.exe.resolve()
    google = str(args.brotli.resolve()) if args.brotli else shutil.which('brotli')
    go = str(args.go_check.resolve()) if args.go_check else None
    rows, google_inputs = [], []

    def cli(*flags, error=None):
        proc = subprocess.run([exe, *flags, '--json'], capture_output=True, timeout=60)
        if error:
            assert proc.returncode != 0 and json.loads(proc.stderr)['error'] == error, (flags, proc.stderr)
            return
        assert proc.returncode == 0, (flags, proc.stderr)
        return json.loads(proc.stdout)

    with tempfile.TemporaryDirectory() as td:
        # macOS temp dirs live under /var, a symlink to /private/var. The core
        # refuses symlinked input paths, so resolve before handing paths to it.
        root = Path(td).resolve()
        # Keep the input path ASCII: the external Google Brotli CLI on Windows
        # cannot open non-ASCII argv paths. Unicode archive names are covered
        # by the interoperability suite.
        src = root / 'input.bin'
        archive = root / 'out.br'
        restored = root / 'restored'
        for name, data in [('empty', b''), ('one', b'\x05'), ('fallback', b'\x05' * 257),
                           ('alphabet', bytes(range(256)) * 16), ('text', b'Bloatli standard text. ' * 32)]:
            src.write_bytes(data)
            sizes = []
            for level in range(12):
                flags = ['--quality', str(level)]
                planned = cli('plan', src, '-o', archive, *flags)
                result = cli('create', src, '-o', archive, *flags)
                size = archive.stat().st_size
                assert planned['archive_bytes'] == result['archive_bytes'] == size
                assert result['streams'][0]['quality'] == level
                assert cli('test', archive)['decoded_bytes'] == len(data)
                recovered = cli('decompress', archive, '-o', restored)
                assert recovered['decoded_bytes'] == len(data) and restored.read_bytes() == data
                if google:
                    assert subprocess.check_output([google, '-dc', archive]) == data
                if go:
                    subprocess.run([go, archive, src], check=True, stdout=subprocess.DEVNULL)
                sizes.append(size)
                rows.append(dict(sample=name, quality=level, input_bytes=len(data), encoded_bytes=size,
                                 restored_sha256=hashlib.sha256(restored.read_bytes()).hexdigest()))
                if name == 'alphabet' and level == 11:
                    highest = archive.read_bytes()
                if not data:
                    assert archive.read_bytes() == (b'\x81\x01' if level >= 10 else b'\x06')
                restored.unlink()
                archive.unlink()
            assert sizes == sorted(sizes), (name, sizes)
            if name == 'one':
                assert sizes[10:] == [961, 961]  # WBITS=17 adds six header bits
            if name == 'alphabet':
                assert len(set(sizes)) == 12
                assert sizes[8:] == [2568705, 3065048, 3931650, 3936208]
        # A separate stream terminator crosses a byte boundary only at residues 0 and 7.
        for n in range(1, 9):
            src.write_bytes(b'\x05' * n)
            for opts, terminal in (([], 2), (['--max-blocks', str(n)], 0)):
                cli('create', src, '-o', archive, '-Z', *opts)
                assert archive.stat().st_size == (7 + n * 7679 + terminal + 7) // 8
                assert cli('test', archive)['decoded_bytes'] == n
                archive.unlink()
        src.write_bytes(b'\x05')
        for size in (960, 961):
            cli('create', src, '-o', archive, '-Z', '--target', str(size * 100), '--tolerance', '0')
            assert archive.stat().st_size == size
            archive.unlink()
        src.write_bytes(bytes(range(256)) * 16)
        for flags in ([], ['-Z'], ['--best'], ['--quality=11'], ['--codec', 'bloatli', '--level', '11']):
            cli('create', src, '-o', archive, *flags)
            assert archive.read_bytes() == highest
            archive.unlink()
        for level in range(10):
            assert cli('plan', src, '-o', archive, '-' + str(level))['streams'][0]['quality'] == level
        for value in ('-1', '12', '1.5', '', 'word'):
            cli('plan', src, '-o', archive, '-q', value, error='bloatli_level_invalid')
        cli('plan', src, '-o', root/'x.zip', '-q', '3', error='bloatli_level_invalid')
        cli('plan', src, '-o', archive, '--quality', '8', '--codec', 'deflate', error='codec')
        cli('plan', src, '-o', archive, '--quality', '0', '--target', '300', '--tolerance', '0', error='tolerance')
        cli('plan', src, '-o', archive, '-Z', '--max-output-mib', '1', error='output_budget')
        assert cli('plan', src, '-o', archive, '-Z', '--max-blocks', '5')['streams'][0]['blocks'] == 5
        cli('create', src, '-o', archive, '-9', '--target', '70000', '--tolerance', '0')
        assert archive.stat().st_size == 700 * src.stat().st_size
        archive.unlink()
        # Exercise both the seven-bit header and a larger dictionary window.
        for boundary, mask, code in ((b'\xd7' * 65550, 127, 1), (b'A' * 300000, 15, 5)):
            src.write_bytes(boundary)
            for quality in (9, 11):
                flags = ['-q', str(quality), '--max-blocks', '48']
                planned = cli('plan', src, '-o', archive, *flags)
                actual = cli('create', src, '-o', archive, *flags)
                assert planned['archive_bytes'] == actual['archive_bytes'] == archive.stat().st_size
                assert actual['streams'][0]['dictionary_blocks'] == 47
                assert archive.read_bytes()[0] & mask == code  # WBITS=17 or 19
                cli('decompress', archive, '-o', restored)
                assert restored.read_bytes() == boundary
                if google:
                    assert subprocess.check_output([google, '-dc', archive]) == boundary
                if go:
                    subprocess.run([go, archive, src], check=True, stdout=subprocess.DEVNULL)
                restored.unlink()
                archive.unlink()
        # A decoder must flush pending output even when the last input buffer is exhausted.
        large = bytes(range(256)) * 1400
        src.write_bytes(large)
        if google:
            for quality in range(12):
                compressed = subprocess.check_output([google, '-c', '-q', str(quality), src])
                archive.write_bytes(compressed)
                assert cli('decompress', archive, '-o', restored)['decoded_bytes'] == len(large)
                assert restored.read_bytes() == large
                restored.unlink()
                google_inputs.append(quality)
        for bad in (b'', b'\xff' * 8, highest[:-1], highest + b'\x00', highest + b'\x06'):
            archive.write_bytes(bad)
            cli('test', archive, error='bloatli_invalid')
            cli('decompress', archive, '-o', restored, error='bloatli_invalid')
            assert not restored.exists() and not list(root.glob('*.tmp'))
        archive.write_bytes(highest)
        restored.write_bytes(b'preserve')
        cli('decompress', archive, '-o', restored, error='output_exists')
        assert restored.read_bytes() == b'preserve'
        restored.unlink()
        cli('test', archive, '--max-input-mib', '1', error='input_budget')
        archive.unlink()
        src.write_bytes(b'x' * (1024 * 1024 + 19))
        cli('create', src, '-o', archive, '-0')
        cli('decompress', archive, '-o', restored, '--max-output-mib', '1', error='output_budget')
        assert not restored.exists() and not list(root.glob('*.tmp'))
        unpack = root / '文件'
        unpack.mkdir()
        (unpack/'数据.txt').write_text('Bloatli 中文\n', encoding='utf-8')
        (unpack/'空文件').touch()
        (unpack/'空目录').mkdir()
        tarbr = root / 'tree.tar.br'
        for level in range(12):
            plan = cli('plan', unpack, '-o', tarbr, '-q', str(level))
            actual = cli('create', unpack, '-o', tarbr, '-q', str(level))
            assert actual['uses_tar'] and actual['archive_bytes'] == plan['archive_bytes'] == tarbr.stat().st_size
            cli('decompress', tarbr)  # .tar.br -> .tar
            plain = tarbr.with_suffix('')
            if google:
                assert subprocess.check_output([google, '-dc', tarbr]) == plain.read_bytes()
            if go:
                subprocess.run([go, tarbr, plain], check=True, stdout=subprocess.DEVNULL)
            with tarfile.open(fileobj=io.BytesIO(plain.read_bytes())) as tar:
                assert tar.getmember('文件/空目录').isdir() and tar.extractfile('文件/空文件').read() == b''
                assert tar.extractfile('文件/数据.txt').read() == (unpack/'数据.txt').read_bytes()
            plain.unlink()
            tarbr.unlink()
    report = dict(file_cases=rows, tar_levels=list(range(12)), window_boundary_levels=[9, 11],
                  google_produced_levels=google_inputs,
                  independent_google=bool(google), independent_go=bool(go), negative_cases_passed=True)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    print(f'{len(rows)} file cases, 12 TAR levels; Google={bool(google)}, Go={bool(go)}')


if __name__ == '__main__':
    main()
