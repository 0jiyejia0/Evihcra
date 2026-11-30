"""0.1.1 regressions: streaming boundaries, mixed books, OPC part preservation.

Uses Python's independent zlib/zipfile decoders. Optional --office runs actual
Word/Excel/PowerPoint creation and read-only open, without saving the rewritten file.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import subprocess
import tempfile
import zipfile
import zlib


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    parser.add_argument('--office', action='store_true')
    args = parser.parse_args()
    exe = args.exe.resolve()
    cases = []
    with tempfile.TemporaryDirectory(prefix='evihcra-011-') as temporary:
        root = Path(temporary).resolve()

        def cli(command, inputs, output, *flags, error=None):
            p = subprocess.run([str(exe), command, *map(str, inputs), '-o', str(output),
                                '--json', *flags], capture_output=True, timeout=120)
            result = json.loads((p.stderr if p.returncode else p.stdout).decode('utf-8'))
            if error:
                assert p.returncode and result['error'] == error, result
                assert not output.exists()
            else:
                assert p.returncode == 0, result
                if command == 'create':
                    assert output.stat().st_size == result['archive_bytes']
            return result

        # Require EOF, not just decoded bytes. Exercise independent compressed
        # input and decoded output chunking; no packet is treated as a whole stream.
        rng = random.Random(1101)
        for n in (1, 2, 7, 8, 9, 255, 256, 4097, 65537):
            payload = bytes(rng.randrange(256) for _ in range(n))
            source = root / 'source.bin'
            source.write_bytes(payload)
            for mode in ('--maximize', '--target'):
                output = root / f'{n}-{mode[2:]}.zlib'
                flags = [mode] if mode == '--maximize' else [mode, '33100']
                result = cli('create', [source], output, *flags)
                data = output.read_bytes()
                assert zlib.decompress(data) == payload
                for chunk in (1, 7, 97, 65536):
                    decoder = zlib.decompressobj()
                    restored = bytearray()
                    for at in range(0, len(data), chunk):
                        pending = data[at:at + chunk]
                        while pending:
                            restored.extend(decoder.decompress(pending, 113))
                            pending = decoder.unconsumed_tail
                    restored.extend(decoder.flush())
                    assert decoder.eof and not decoder.unused_data and restored == payload
                for cut in (1, len(data) // 2):
                    decoder = zlib.decompressobj()
                    try:
                        decoder.decompress(data[:-cut])
                    except zlib.error:
                        pass
                    assert not decoder.eof, 'truncation must never be accepted as complete'
                if mode == '--target':
                    assert result['ratio_percent'] < 33100  # coarse bound is not a setting
                cases.append({'case': f'extreme-{n}-{mode}', 'bytes': len(data),
                              'ratio': result['ratio_percent'], 'chunked_eof': True})

        sources = [Path(__file__).resolve().parents[1] / '实验文件' / name
                   for name in ('notes.txt', 'sample.bin', 'table.csv')]
        demo = cli('create', sources, root / 'demo.zip', '--target', '300', '--tolerance', '0.002')
        assert abs(demo['error_percentage_points']) < 0.002
        with zipfile.ZipFile(root / 'demo.zip') as z:
            assert all(z.read(p.name) == p.read_bytes() for p in sources)
        cases.append({'case': 'global-residual', 'error': demo['error_percentage_points']})

        def compare(source, fmt):
            output = root / ('rewritten.' + fmt)
            cli('create', [source], output, '--target', '300')
            with zipfile.ZipFile(source) as before, zipfile.ZipFile(output) as after:
                assert before.namelist() == after.namelist()
                assert all(before.read(n) == after.read(n) for n in before.namelist())
                assert after.testzip() is None
            cases.append({'case': 'opc-' + fmt, 'part_bytes_identical': True})
            return output

        if args.office:
            import win32com.client
            word = win32com.client.DispatchEx('Word.Application')
            excel = win32com.client.DispatchEx('Excel.Application')
            power = win32com.client.DispatchEx('PowerPoint.Application')
            try:
                word.DisplayAlerts = 0
                doc = word.Documents.Add()
                doc.Content.Text = 'Evihcra 0.1.1 — Office interoperability\n测试\n' * 100
                source = root / 'original.docx'
                doc.SaveAs2(str(source), FileFormat=16)
                doc.Close(False)
                out = compare(source, 'docx')
                doc = word.Documents.Open(str(out), ConfirmConversions=False, ReadOnly=True,
                                          AddToRecentFiles=False, OpenAndRepair=False)
                assert 'Evihcra 0.1.1' in doc.Content.Text
                doc.Close(False)
                excel.DisplayAlerts = False
                book = excel.Workbooks.Add()
                book.Worksheets(1).Cells(1, 1).Value = 'Evihcra 0.1.1'
                source = root / 'original.xlsx'
                book.SaveAs(str(source), FileFormat=51)
                book.Close(False)
                out = compare(source, 'xlsx')
                book = excel.Workbooks.Open(str(out), UpdateLinks=0, ReadOnly=True, CorruptLoad=0)
                assert book.Worksheets(1).Cells(1, 1).Value == 'Evihcra 0.1.1'
                book.Close(False)
                presentation = power.Presentations.Add(WithWindow=False)
                slide = presentation.Slides.Add(1, 1)
                slide.Shapes.Title.TextFrame.TextRange.Text = 'Evihcra 0.1.1'
                source = root / 'original.pptx'
                presentation.SaveAs(str(source), 24)
                presentation.Close()
                out = compare(source, 'pptx')
                presentation = power.Presentations.Open(str(out), ReadOnly=True, WithWindow=False)
                assert presentation.Slides(1).Shapes.Title.TextFrame.TextRange.Text == 'Evihcra 0.1.1'
                presentation.Close()
                cases.append({'case': 'actual-microsoft-office-open', 'word': word.Version,
                              'excel': excel.Version, 'powerpoint': power.Version})
            finally:
                word.Quit()
                excel.Quit()
                power.Quit()
        else:
            # A conforming minimal DOCX, independently generated by python-docx.
            from docx import Document
            source = root / 'original.docx'
            doc = Document()
            doc.add_paragraph('Evihcra 0.1.1 — 测试' * 100)
            doc.save(source)
            output = compare(source, 'docx')
            assert Document(output).paragraphs[0].text == doc.paragraphs[0].text

        # Invalid compressed data must leave no destination or orphan temp file.
        source = root / 'broken.docx'
        with zipfile.ZipFile(source, 'w') as z:
            for name in ('[Content_Types].xml', '_rels/.rels', 'word/document.xml'):
                z.writestr(name, b'part', compress_type=zipfile.ZIP_DEFLATED)
        blob = bytearray(source.read_bytes())
        blob[30 + len('[Content_Types].xml')] ^= 255
        source.write_bytes(blob)
        cli('create', [source], root / 'bad.docx', error='document_invalid')
        assert not list(root.glob('*.tmp'))
        cases.append({'case': 'corrupt-opc-atomic-failure'})
    report = {'status': 'PASS', 'exe_sha256': hashlib.sha256(exe.read_bytes()).hexdigest(),
              'cases': cases, 'feedback_sample_available': False}
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps({'status': 'PASS', 'cases': len(cases)}))


if __name__ == '__main__':
    main()
