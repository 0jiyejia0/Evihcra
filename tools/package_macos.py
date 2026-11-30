"""Package the native app and the exact common distribution allowlist on macOS."""
import argparse
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile
from distribution import digest, digest_stream, safe_file, self_archive, tree_files


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--app', required=True, type=Path)
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('--self-encoder', type=Path, help='Encode the ZIP using Evihcra, then restore Unix modes')
    p.add_argument('--self-size-mib', type=float, default=10)
    args = p.parse_args()
    if sys.platform != 'darwin':
        p.error('Run on macOS with codesign and ditto')
    if not math.isfinite(args.self_size_mib) or args.self_size_mib <= 0:
        p.error('--self-size-mib must be a positive finite number')
    encoder = args.self_encoder.resolve() if args.self_encoder else None
    if encoder and not encoder.is_file():
        p.error('--self-encoder must point to a built Evihcra CLI')
    root = Path(__file__).resolve().parents[1]
    manifest = json.loads((root / 'distribution/manifest.json').read_text(encoding='utf-8'))
    version = (root / 'VERSION').read_text(encoding='utf-8').strip()
    name = f'Evihcra-{version}-macos-universal'
    if args.output.exists():
        p.error('Output directory must be new')
    args.output.mkdir(parents=True)
    stage = args.output / name
    stage.mkdir()
    entries = list(manifest['user_package']['common'])
    for tree in manifest['user_package']['trees']:
        for source in tree_files(root, tree['source']):
            suffix = source.relative_to(root / tree['source']).as_posix()
            entries.append({'source': source.relative_to(root).as_posix(),
                            'destination': tree['destination'] + '/' + suffix})
    for entry in entries:
        source = safe_file(root, entry['source'])
        output = stage / entry['destination']
        output.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, output)
    app = stage / 'Evihcra.app'
    shutil.copytree(args.app, app, symlinks=True)
    with tempfile.TemporaryDirectory(prefix='evihcra-icon-', dir=args.output) as temporary:
        iconset = Path(temporary) / 'AppIcon.iconset'
        iconset.mkdir()
        for base in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                pixels = base * scale
                filename = f'icon_{base}x{base}' + ('@2x' if scale == 2 else '') + '.png'
                subprocess.run(['sips', '-z', str(pixels), str(pixels),
                    str(app / 'Contents/Resources/icon.png'), '--out', str(iconset / filename)], check=True, capture_output=True)
        subprocess.run(['iconutil', '-c', 'icns', '-o', str(app / 'Contents/Resources/AppIcon.icns'), str(iconset)], check=True)
    subprocess.run(['codesign', '--force', '--deep', '--sign', '-', str(app)], check=True)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(app)], check=True)
    hashes = {f.relative_to(stage).as_posix(): digest(f) for f in stage.rglob('*') if f.is_file()}
    (stage / 'SHA256SUMS.txt').write_text(''.join(f'{v}  {k}\n' for k, v in sorted(hashes.items())), encoding='utf-8')
    hashes['SHA256SUMS.txt'] = digest(stage / 'SHA256SUMS.txt')
    archive = args.output / (name + '.zip')
    # Python writes explicit UTF-8 filename flags and Unix executable modes.
    # Do not depend on ditto's legacy filename/AppleDouble conventions.
    members = [stage, *sorted(stage.rglob('*'))]
    if any(path.is_symlink() for path in members):
        raise ValueError('Unexpected symlink in native application bundle')
    self_result = None
    if encoder:
        self_result = self_archive(encoder, stage, archive, 'zip', round(args.self_size_mib * 1024 * 1024))
        # Evihcra preserves file bytes and paths, not Unix permissions. Rewrite
        # only the central directory with the real stage modes; compressed data
        # remains untouched and no comment, filler or extra member is added.
        size = archive.stat().st_size
        modes = {path.relative_to(stage.parent).as_posix(): path.stat().st_mode for path in members}
        with zipfile.ZipFile(archive, 'a') as bundle:
            for item in bundle.infolist():
                item.create_system = 3
                item.external_attr = (modes[item.filename.rstrip('/')] & 0xffff) << 16
                if item.is_dir():
                    item.external_attr |= 0x10
            bundle.comment = b''
        if archive.stat().st_size != size:
            raise ValueError('Permission restoration must not change archive size')
    else:
        with zipfile.ZipFile(archive, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
            for path in members:
                bundle.write(path, path.relative_to(stage.parent).as_posix())
    with zipfile.ZipFile(archive) as z:
        actual = {}
        for item in z.infolist():
            if item.is_dir() or item.filename.startswith('__MACOSX/'):
                continue
            with z.open(item) as data:
                actual[item.filename] = digest_stream(data)
        expected = {name + '/' + k: v for k, v in hashes.items()}
        assert actual == expected, {'missing': sorted(expected.keys() - actual.keys()),
                                    'unexpected': sorted(actual.keys() - expected.keys()),
                                    'changed': [k for k in actual.keys() & expected.keys() if actual[k] != expected[k]]}
        binary = z.getinfo(name + '/Evihcra.app/Contents/MacOS/Evihcra')
        assert (binary.external_attr >> 16) & 0o111, 'Executable mode missing'
    (args.output / 'SHA256SUMS-macos.txt').write_text(digest(archive) + '  ' + archive.name + '\n', encoding='utf-8')
    (args.output / 'packages.json').write_text(json.dumps({'target': 'macos-universal',
        'archive': archive.name, 'sha256': digest(archive), 'file_hashes': hashes,
        'signed_executable_sha256': hashes['Evihcra.app/Contents/MacOS/Evihcra'],
        'self_archive': self_result, 'verified': True}, ensure_ascii=False, indent=2), encoding='utf-8')
    print(archive)


if __name__ == '__main__':
    main()
