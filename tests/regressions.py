"""CLI argument boundaries and malformed OPC streams, checked against Python/zlib."""
import argparse
import binascii
import gzip
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile
import zlib


def empty_dynamic(eob_width=1, distance_width=0, incomplete_meta=False):
    """Build an empty dynamic DEFLATE block with independently chosen tree lengths."""
    bits = []

    def put(value, width):
        bits.extend((value >> bit) & 1 for bit in range(width))

    lengths = [0] * 256 + [eob_width, distance_width]
    alphabet = sorted(set(lengths))
    meta = [0] * 19
    for i, symbol in enumerate(alphabet):
        meta[symbol] = (1 if len(alphabet) == 2 or i == 0 else 2) + int(incomplete_meta)
    order = (16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15)
    count = max(4, max(order.index(symbol) + 1 for symbol in alphabet))
    put(1, 1)  # final
    put(2, 2)  # dynamic
    put(0, 5)  # 257 literal/length codes
    put(0, 5)  # one distance code
    put(count - 4, 4)
    for symbol in order[:count]:
        put(meta[symbol], 3)
    code, previous, codes = 0, 0, {}
    for symbol in sorted(alphabet, key=lambda s: (meta[s], s)):
        code <<= meta[symbol] - previous
        codes[symbol] = code
        previous = meta[symbol]
        code += 1
    for length in lengths:
        bits.extend((codes[length] >> bit) & 1 for bit in reversed(range(meta[length])))
    put(0, eob_width)  # sole literal/length symbol: end of block
    result = bytearray((len(bits) + 7) // 8)
    for bit, value in enumerate(bits):
        result[bit // 8] |= value << (bit % 8)
    return bytes(result)


def document(path, raw, directory=False, crc=0):
    """Wrap the chosen raw stream in an otherwise ordinary, readable OPC ZIP."""
    entries = [("[Content_Types].xml", b"<Types/>", 0, None),
               ("_rels/.rels", b"<Relationships/>", 0, None)]
    if directory:
        entries.append(("word/", raw, 8, crc))
        entries.append(("word/document.xml", b"<document/>", 0, None))
    else:
        entries.append(("word/document.xml", raw, 8, crc))
    output, central = bytearray(), bytearray()
    for name, packed, method, override in entries:
        name = name.encode()
        checksum = binascii.crc32(packed) if override is None else override
        size = len(packed) if method == 0 else 0
        offset = len(output)
        output += struct.pack("<I5H3I2H", 0x04034B50, 20, 0x800, method, 0, 33,
                              checksum, len(packed), size, len(name), 0) + name + packed
        central += struct.pack("<I6H3I5H2I", 0x02014B50, 20, 20, 0x800, method, 0, 33,
                               checksum, len(packed), size, len(name), 0, 0, 0, 0, 0, offset) + name
    offset = len(output)
    output += central
    output += struct.pack("<I4H2IH", 0x06054B50, 0, 0, len(entries), len(entries),
                          len(central), offset, 0)
    path.write_bytes(output)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    exe = args.exe.resolve()
    cases = []
    with tempfile.TemporaryDirectory(prefix="evihcra-regressions-") as temporary:
        root = Path(temporary).resolve()

        def cli(*arguments):
            return subprocess.run([str(exe), *map(str, arguments)], cwd=root,
                                  capture_output=True, timeout=30)

        def record(name, action):
            try:
                action()
                cases.append({"case": name, "status": "PASS"})
            except AssertionError as error:
                cases.append({"case": name, "status": "FAIL", "detail": str(error)})

        (root / "--lang").write_bytes(b"option-looking filename")
        (root / "payload.bin").write_bytes(b"payload")

        def positional_language():
            result = cli("create", "-o", "positional.zip", "--json", "--", "--lang", "payload.bin")
            assert result.returncode == 0, result.stderr.decode()
            with zipfile.ZipFile(root / "positional.zip") as archive:
                assert archive.read("--lang") == b"option-looking filename"
                assert archive.read("payload.bin") == b"payload"
        record("option-like filenames after --", positional_language)

        def output_language():
            result = cli("create", "-o", "--lang", "--format", "zip", "payload.bin", "--json")
            # The existing file must be protected; its name is an output value, not an option.
            assert result.returncode != 0 and json.loads(result.stderr)["error"] == "output_exists", result.stderr.decode()
            assert (root / "--lang").read_bytes() == b"option-looking filename"
        record("option-like output value keeps no-overwrite behavior", output_language)

        def positional_json():
            (root / "--json").write_bytes(b"literal json name")
            result = cli("create", "--lang", "en", "-o", "literal.zip", "--", "--json")
            assert result.returncode == 0 and not result.stdout.startswith(b"{"), result.stdout.decode()
            with zipfile.ZipFile(root / "literal.zip") as archive:
                assert archive.read("--json") == b"literal json name"
        record("positional --json does not change output mode", positional_json)

        def gzip_alias():
            result = cli("create", "payload.bin", "-o", "archive.GZIP", "--json")
            assert result.returncode == 0, result.stderr.decode()
            assert gzip.decompress((root / "archive.GZIP").read_bytes()) == b"payload"
        record("gzip filename alias", gzip_alias)

        for name, raw, valid, directory, crc in (
            ("empty-distance-tree", empty_dynamic(), True, False, 0),
            ("single-distance-code", empty_dynamic(distance_width=1), True, False, 0),
            ("incomplete-literal-tree", empty_dynamic(eob_width=2), False, False, 0),
            ("incomplete-distance-tree", empty_dynamic(distance_width=2), False, False, 0),
            ("incomplete-code-length-tree", empty_dynamic(incomplete_meta=True), False, False, 0),
            ("valid-compressed-directory", empty_dynamic(), True, True, 0),
            ("corrupt-directory-crc", empty_dynamic(), False, True, 1),
            ("truncated-directory-stream", b"", False, True, 0),
        ):
            def check_document(name=name, raw=raw, valid=valid, directory=directory, crc=crc):
                source, output = root / (name + ".docx"), root / (name + "-output.docx")
                document(source, raw, directory, crc)
                independently_valid = True
                try:
                    assert zlib.decompress(raw, -15) == b""
                    with zipfile.ZipFile(source) as archive:
                        for entry in archive.namelist():
                            archive.read(entry)
                except (zipfile.BadZipFile, zlib.error):
                    independently_valid = False
                assert independently_valid == valid, "Bad independent test fixture"
                result = cli("create", source, "-o", output, "--json")
                if valid:
                    assert result.returncode == 0, result.stderr.decode()
                    with zipfile.ZipFile(source) as before, zipfile.ZipFile(output) as after:
                        assert before.namelist() == after.namelist()
                        assert all(before.read(n) == after.read(n) for n in before.namelist())
                else:
                    assert result.returncode != 0, "Accepted an OPC stream rejected by Python/zlib"
                    assert json.loads(result.stderr)["error"] == "document_invalid", result.stderr.decode()
                    assert not output.exists(), "Invalid document left an output"
                assert not list(root.glob("*.tmp")), "Left a partial output"
            record(name, check_document)

    report = {"status": "PASS" if all(c["status"] == "PASS" for c in cases) else "FAIL",
              "exe_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(), "cases": cases}
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))
    raise SystemExit(0 if report["status"] == "PASS" else 1)


if __name__ == "__main__":
    main()
