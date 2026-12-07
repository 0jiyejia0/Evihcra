"""CLI argument boundaries and malformed OPC streams, checked against Python/zlib."""
import argparse
import binascii
import gzip
import hashlib
import io
import json
import math
from pathlib import Path
import struct
import subprocess
import tarfile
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

        def archive_json(*arguments):
            result = cli(*arguments, "--json")
            assert result.returncode == 0, result.stderr.decode()
            return json.loads(result.stdout)

        def check_size_json(result, target):
            assert result["target_bytes"] == target
            assert result["target_percent"] is None
            assert result["error_percentage_points"] is None
            assert result["error_bytes"] == result["archive_bytes"] - target
            if result["source_bytes"]:
                assert math.isclose(result["ratio_percent"],
                                    result["archive_bytes"] * 100 / result["source_bytes"])
            else:
                assert result["ratio_percent"] is None

        (root / "large.bin").write_bytes(bytes(range(256)) * 16)
        (root / "other.bin").write_bytes(b"other data" * 173)
        (root / "empty.bin").touch()

        for names, target, size_options in (
            (("large.bin",), 12288, ("--target-size", "12KiB", "--size-tolerance=0")),
            (("large.bin", "other.bin"), 25001, ("--target-size=25001B", "--size-tolerance", "0")),
        ):
            def exact_zip(names=names, target=target, size_options=size_options):
                output = root / f"target-{target}.zip"
                plan = archive_json("plan", *names, "-o", output, *size_options)
                check_size_json(plan, target)
                assert plan["archive_bytes"] == target and plan["written"] is False
                assert not output.exists()
                created = archive_json("create", *names, "-o", output, *size_options)
                assert created == {**plan, "written": True}
                assert output.stat().st_size == target
                with zipfile.ZipFile(output) as archive:
                    assert sorted(archive.namelist()) == sorted(names)
                    assert archive.testzip() is None
                    assert all(archive.read(name) == (root / name).read_bytes() for name in names)
            record(f"exact byte target for ZIP with {len(names)} file(s)", exact_zip)

        def size_tolerance():
            output = root / "size-tolerance.zip"
            for command in ("plan", "create"):
                result = cli(command, "payload.bin", "-o", output, "--target-size", "1",
                             "--size-tolerance", "0", "--json")
                assert result.returncode == 2, result.stderr.decode()
                assert json.loads(result.stderr)["error"] == "tolerance"
                assert not output.exists() and not list(root.glob("*.tmp"))
            closest = archive_json("plan", "payload.bin", "-o", output, "--target-size", "1")
            assert closest["error_bytes"] > 0
            for delta in (0, -1):
                result = cli("plan", "payload.bin", "-o", output, "--json", "--target-size=1",
                             "--size-tolerance", closest["error_bytes"] + delta)
                assert result.returncode == (0 if delta == 0 else 2), result.stderr.decode()
                if delta:
                    assert json.loads(result.stderr)["error"] == "tolerance"
                else:
                    assert json.loads(result.stdout) == closest
        record("strict byte tolerance and inclusive tolerance boundary", size_tolerance)

        def conflicting_size_options():
            for options in (
                ("--target", "300", "--target-size=1KiB"),
                ("--maximize", "--target-size=1KiB"),
                ("--pure", "--target-size", "1KiB"),
                ("--tolerance", "-1", "--target-size=1KiB"),
                ("--size-tolerance=0",),
            ):
                result = cli("plan", "payload.bin", "-o", "conflict.zip", *options, "--json")
                error = json.loads(result.stderr)
                assert result.returncode == 2 and error["error"] == "argument", options
                detail = error["detail"]
                assert detail and ("--target-size" in detail or "--size-tolerance" in detail), options
        record("conflicting CLI size options", conflicting_size_options)

        def empty_tar_target():
            output = root / "empty-target.tar.gz"
            result = archive_json("create", "empty.bin", "-o", output, "--target-size", "4KiB",
                                  "--size-tolerance=0")
            check_size_json(result, 4096)
            assert result["source_bytes"] == 0 and result["stream_bytes"] >= 1536
            assert output.stat().st_size == 4096 and result["error_bytes"] == 0
            with tarfile.open(fileobj=io.BytesIO(gzip.decompress(output.read_bytes()))) as archive:
                assert archive.getnames() == ["empty.bin"]
                assert archive.extractfile("empty.bin").read() == b""
        record("byte target on an empty tar.gz input", empty_tar_target)

        def bloatli_target():
            output = root / "target.br"
            maximum = archive_json("plan", "large.bin", "-o", output)
            result = archive_json("create", "large.bin", "-o", output, "--target-size=6KiB",
                                  "--size-tolerance=1B")
            check_size_json(result, 6144)
            assert output.stat().st_size == result["archive_bytes"] < maximum["archive_bytes"]
            decoded = root / "target-decoded.bin"
            archive_json("decompress", output, "-o", decoded)
            assert decoded.read_bytes() == (root / "large.bin").read_bytes()
        record("Bloatli byte target overrides the default maximum", bloatli_target)

        def office_target():
            source, output = root / "size-source.docx", root / "size-output.docx"
            parts = {"[Content_Types].xml": b"<Types/>", "_rels/.rels": b"<Relationships/>",
                     "word/document.xml": b"<document>" + b"x" * 4096 + b"</document>"}
            with zipfile.ZipFile(source, "w", zipfile.ZIP_DEFLATED) as archive:
                for name, payload in parts.items():
                    archive.writestr(name, payload)
            result = archive_json("create", source, "-o", output, "--target-size=12KiB",
                                  "--size-tolerance=0")
            check_size_json(result, 12288)
            assert output.stat().st_size == 12288 and result["repacked_document"]
            assert result["source_bytes"] == source.stat().st_size
            with zipfile.ZipFile(output) as archive:
                assert sorted(archive.namelist()) == sorted(parts)
                assert all(archive.read(name) == payload for name, payload in parts.items())
        record("byte-size Office repack preserves every part", office_target)

        def size_argument_boundaries():
            for options in (("--target-size",), ("--target-size=1KiB", "--size-tolerance")):
                result = cli("plan", "payload.bin", "-o", "value.zip", "--lang", "en", *options, "--json")
                assert result.returncode == 2 and not result.stderr.startswith(b"{"), result.stderr.decode()
                result = cli("plan", "payload.bin", "-o", "value.zip", *options, "--lang", "--json")
                assert result.returncode == 2 and json.loads(result.stderr)["error"] == "number"
            names = ("--target-size", "--size-tolerance", "--json")
            for name in names:
                (root / name).write_bytes(name.encode())
            result = cli("create", "-o", "boundary.zip", "--lang", "en", "--target-size", "1",
                         "--", *names)
            assert result.returncode == 0, result.stderr.decode()
            stdout = result.stdout.replace(b"\r\n", b"\n")
            assert b"Target size: 1 B\n" in stdout and b"Difference from target: +" in stdout
            with zipfile.ZipFile(root / "boundary.zip") as archive:
                assert sorted(archive.namelist()) == sorted(names)
                assert all(archive.read(name) == name.encode() for name in names)
        record("option-like byte values and positional filenames", size_argument_boundaries)

        def ratio_json():
            for options, has_error in (((), True), (("--maximize",), False)):
                result = archive_json("plan", "payload.bin", "-o", "ratio.zip", *options)
                assert result["target_percent"] == 300 and result["target_bytes"] is None
                assert result["error_bytes"] is None
                ratio = result["archive_bytes"] * 100 / result["source_bytes"]
                assert math.isclose(result["ratio_percent"], ratio)
                if has_error:
                    assert math.isclose(result["error_percentage_points"], ratio - 300)
                else:
                    assert result["error_percentage_points"] is None
        record("ratio-mode JSON compatibility", ratio_json)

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
