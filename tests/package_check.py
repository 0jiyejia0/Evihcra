"""Independently inspect final archives, common allowlists and packaged entry points."""
import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import plistlib
import struct
import subprocess
import tarfile
import tempfile
import zipfile


def sha(data):
    return hashlib.sha256(data).hexdigest()


def apk_version_name(data):
    pos = 8
    strings = []
    while pos + 8 <= len(data):
        ctype, hsz, csz = struct.unpack_from('<HHI', data, pos)
        if ctype == 0x0001:
            scount, _, flags, soff, _ = struct.unpack_from('<IIIII', data, pos + 8)
            utf8 = bool(flags & 0x100)
            for i in range(scount):
                o = pos + soff + struct.unpack_from('<I', data, pos + hsz + i * 4)[0]
                if utf8:
                    n = data[o]
                    o += 1 + (n >> 7)
                    length = data[o]
                    o += 1
                    if length & 0x80:
                        length = ((length & 0x7f) << 8) | data[o]
                        o += 1
                    strings.append(data[o:o + length].decode('utf-8'))
                else:
                    length = struct.unpack_from('<H', data, o)[0]
                    o += 2
                    if length & 0x8000:
                        length = ((length & 0x7fff) << 16) | struct.unpack_from('<H', data, o)[0]
                        o += 2
                    strings.append(data[o:o + length * 2].decode('utf-16le'))
        elif ctype == 0x0102:
            _, name, astart, asize, acount = struct.unpack_from('<IIHHH', data, pos + 16)
            if strings[name] == 'manifest':
                base = pos + 16 + astart
                for i in range(acount):
                    _, aname, araw, _, _, _, _ = struct.unpack_from('<IIIHBBI', data, base + i * asize)
                    if strings[aname] == 'versionName':
                        return strings[araw]
        pos += csz
    raise AssertionError('AndroidManifest.xml missing versionName')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--directory', type=Path, required=True)
    p.add_argument('--sevenzip', type=Path, required=True)
    p.add_argument('--report', type=Path, required=True)
    p.add_argument('--mac-interop', type=Path)
    p.add_argument('--self-sized', action='store_true', help='Require ~10 MiB packages (~24 MiB for Android)')
    args = p.parse_args()
    root = Path(__file__).resolve().parents[1]
    version = (root / 'VERSION').read_text().strip()
    manifest = json.loads((root / 'distribution/manifest.json').read_text(encoding='utf-8'))
    common = {entry['destination']: sha((root / entry['source']).read_bytes())
              for entry in manifest['user_package']['common']}
    for tree in manifest['user_package']['trees']:
        for path in (root / tree['source']).rglob('*'):
            if path.is_file():
                common[tree['destination'] + '/' + path.relative_to(root / tree['source']).as_posix()] = sha(path.read_bytes())
    rows = []
    for line in (args.directory / 'SHA256SUMS.txt').read_text(encoding='utf-8').splitlines():
        digest, name = line.split('  ', 1)
        archive = args.directory / name
        assert sha(archive.read_bytes()) == digest
        if args.self_sized:
            wanted = (24 if 'android-' in name else 10) * 1024 * 1024
            assert abs(archive.stat().st_size - wanted) <= wanted * 0.01, (name, 'package size')
        test = subprocess.run([str(args.sevenzip), 't', '-bd', '-bb0', str(archive.resolve())], capture_output=True, timeout=60)
        assert test.returncode == 0, test.stdout.decode('utf-8', 'replace')
        members, modes = {}, {}
        if archive.suffix == '.zip':
            with zipfile.ZipFile(archive) as z:
                for info in z.infolist():
                    if not info.is_dir():
                        assert info.filename not in members, 'duplicate ZIP entry'
                        members[info.filename] = z.read(info)
                        modes[info.filename] = info.external_attr >> 16
        else:
            with tarfile.open(archive) as tar:
                for info in tar:
                    assert info.isdir() or info.isfile(), 'unexpected archive entry type'
                    if info.isfile():
                        assert info.name not in members
                        members[info.name] = tar.extractfile(info).read()
                        modes[info.name] = info.mode
        prefixes = {PurePosixPath(n).parts[0] for n in members}
        assert len(prefixes) == 1
        prefix = prefixes.pop()
        assert version in prefix
        for n in members:
            assert '..' not in PurePosixPath(n).parts and not n.startswith('/')
        content = {n[len(prefix)+1:]: b for n, b in members.items()}
        target = prefix.removeprefix('Evihcra-' + version + '-')
        if target == 'macos-universal':
            binaries = {'Evihcra.app/Contents/' + n for n in (
                'Info.plist', 'MacOS/Evihcra',                 'Resources/AppIcon.icns', 'Resources/brotli-license.txt',
                'Resources/icon.png', 'Resources/contribution.jpg', '_CodeSignature/CodeResources')}
        else:
            binaries = {entry['destination'] for entry in manifest['user_package']['targets'][target]}
        assert set(content) == set(common) | binaries | {'SHA256SUMS.txt'}, (name, 'exact package allowlist')
        for n, checksum in common.items():
            assert sha(content[n]) == checksum, (archive.name, n, 'common file differs')
        experiments = {n for n in content if n.startswith('实验文件/')}
        assert experiments == {'实验文件/' + n for n in ('notes.txt','sample.bin','table.csv','demo-300.zip')}
        assert not any(n in content for n in ('AGENTS.md', 'agent.md', 'PROGRESS.md'))
        checksummed = set()
        for line in content['SHA256SUMS.txt'].decode('utf-8').splitlines():
            checksum, n = line.split('  ', 1)
            assert n not in checksummed, 'duplicate checksum entry'
            checksummed.add(n)
            assert sha(content[n]) == checksum, (archive.name, n)
        assert checksummed == set(content) - {'SHA256SUMS.txt'}, 'checksum coverage'
        item = {'archive': archive.name, 'sha256': digest, 'files': len(content), 'common_allowlist': True,
                'independent_7zip_test': True}
        if 'windows-' in archive.name:
            assert {n for n in content if n.lower().endswith('.exe')} == {'Evihcra.exe'}
            binary = content['Evihcra.exe']
            pe = struct.unpack_from('<I', binary, 0x3c)[0]
            machine = struct.unpack_from('<H', binary, pe + 4)[0]
            expected = 0xaa64 if 'arm64' in archive.name else 0x14c if 'x86' in archive.name else 0x8664
            assert machine == expected
            if machine != 0xaa64:
                with tempfile.TemporaryDirectory(prefix='package-011-', dir=root / '.cache') as directory:
                    exe = Path(directory) / 'Evihcra.exe'
                    exe.write_bytes(binary)
                    actual = subprocess.run([str(exe), '--version'], capture_output=True, timeout=10)
                    assert actual.returncode == 0 and actual.stdout.decode().strip() == version
                    source = Path(directory) / 'source.bin'
                    source.write_bytes(bytes(range(256)))
                    output = Path(directory) / 'test.zip'
                    run = subprocess.run([str(exe), 'create', str(source), '-o', str(output), '--json'], capture_output=True, timeout=20)
                    assert run.returncode == 0, run.stderr
                    with zipfile.ZipFile(output) as z: assert z.read(source.name) == source.read_bytes()
                    item['exe_only_create_roundtrip'] = True
            else:
                item['target_runtime'] = 'not tested'
        elif 'android' in archive.name:
            with zipfile.ZipFile(io.BytesIO(content['Evihcra-android-test.apk'])) as apk:
                apk_ver = apk_version_name(apk.read('AndroidManifest.xml'))
                assert apk_ver == version, (archive.name, apk_ver, version)
                libs = {n for n in apk.namelist() if n.startswith('lib/') and n.endswith('.so')}
                assert libs == {'lib/' + abi + '/' + library
                                for abi in ('arm64-v8a','armeabi-v7a','x86_64')
                                for library in ('libevihcra_android.so', 'libandroidx.graphics.path.so')}, sorted(libs)
                for n in experiments:
                    assert apk.read('assets/' + n.split('/', 1)[1]) == content[n]
            item['apk_version'] = apk_ver
            item['apk_abis'] = ['arm64-v8a','armeabi-v7a','x86_64']
        elif 'macos' in archive.name:
            binary = content['Evihcra.app/Contents/MacOS/Evihcra']
            assert binary[:4] == bytes.fromhex('cafebabe')
            count = struct.unpack_from('>I', binary, 4)[0]
            cpus = {struct.unpack_from('>I', binary, 8+i*20)[0] for i in range(count)}
            assert cpus == {0x1000007, 0x100000c}
            info = plistlib.loads(content['Evihcra.app/Contents/Info.plist'])
            assert info['CFBundleShortVersionString'] == version
            assert modes[prefix + '/Evihcra.app/Contents/MacOS/Evihcra'] & 0o111
            assert 'Evihcra.app/Contents/Resources/AppIcon.icns' in content
            if args.mac_interop:
                report = json.loads(args.mac_interop.read_text(encoding='utf-8'))
                assert report['exe_sha256'] == sha(binary), 'Mac tests must refer to final signed package binary'
            item['universal_architectures'] = ['x86_64','arm64']
        elif 'linux-' in archive.name:
            assert content['evihcra-cli'][:4] == b'\x7fELF'
            assert modes[prefix + '/evihcra-cli'] == 0o755
        rows.append(item)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps({'status': 'PASS', 'packages': rows}, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'status': 'PASS', 'packages': len(rows)}))


if __name__ == '__main__':
    main()
