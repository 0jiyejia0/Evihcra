"""Independent decoder and actual CLI checks. Requires Python 3.9+ and 7-Zip.

Runs only inside a new temporary directory; never extracts an untrusted input.
Python is a development dependency, not an application runtime dependency.
"""
import argparse
import bz2
import gzip
import hashlib
import io
import json
import lzma
import os
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tarfile
import tempfile
import zipfile
import zlib


def inspect_deflate(raw, expected):
    """Read RFC 1951 dynamic blocks and prove that each block emits source bytes."""
    at = 0

    def bits(n):
        nonlocal at
        value = 0
        for i in range(n):
            assert at < len(raw) * 8, "truncated bitstream"
            value |= ((raw[at // 8] >> (at % 8)) & 1) << i
            at += 1
        return value

    def tree(lengths):
        counts = [lengths.count(i) for i in range(16)]
        counts[0] = 0
        code, nxt, result = 0, {}, {}
        for width in range(1, 16):
            code = (code + counts[width - 1]) * 2
            nxt[width] = code
        for symbol, width in enumerate(lengths):
            if width:
                result[(nxt[width], width)] = symbol
                nxt[width] += 1
        return result

    def symbol(table):
        code = 0
        for width in range(1, 16):
            code = code * 2 + bits(1)
            if (code, width) in table:
                return table[(code, width)]
        raise AssertionError("invalid Huffman code")

    restored, blocks = bytearray(), 0
    while True:
        final = bits(1)
        assert bits(2) == 2, "expected dynamic Huffman block"
        literal_count, distance_count, count = bits(5) + 257, bits(5) + 1, bits(4) + 4
        order = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15]
        lengths = [0] * 19
        for j in range(count):
            lengths[order[j]] = bits(3)
        meta = tree(lengths)
        lens = []
        while len(lens) < literal_count + distance_count:
            n = symbol(meta)
            assert n <= 15, "this encoder does not emit repeat length symbols"
            lens.append(n)
        literals = tree(lens[:literal_count])
        before = len(restored)
        while True:
            byte = symbol(literals)
            if byte == 256:
                break
            assert byte < 256, "unexpected match token"
            restored.append(byte)
        blocks += 1
        assert len(restored) > before or (not expected and final and blocks == 1), "empty filler block"
        if final:
            break
    assert bytes(restored) == expected
    assert (at + 7) // 8 == len(raw), "trailing bytes"
    assert bits((-at) % 8) == 0, "nonzero final alignment"
    assert zlib.decompress(raw, -15) == expected
    return blocks


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--sevenzip", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--samples-output", type=Path,
                        help="Preserve each successful create with its exact inputs in a new directory")
    args = parser.parse_args()
    exe, seven = args.exe.resolve(), args.sevenzip.resolve()
    cases = []
    saved_samples = []
    samples_output = args.samples_output.resolve() if args.samples_output else None
    if samples_output:
        samples_output.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(prefix="evihcra-interop-") as temporary:
        root = Path(temporary).resolve()
        source = root / "测试 data.bin"
        rng = random.Random(20261128)
        samples = [b"", b"\xff", bytes(range(256)) * 16, bytes(rng.randrange(256) for _ in range(65537))]

        def cli(command, inputs, dest, *options, password=None, error=None):
            argv = [str(exe), command, *map(str, inputs), "-o", str(dest), "--json", *options]
            if password is not None:
                argv += ["--password-stdin"]
            result = subprocess.run(argv, input=(password + "\n").encode() if password is not None else None,
                                    capture_output=True, timeout=60)
            if error:
                assert result.returncode != 0, (argv, result.stdout)
                data = json.loads(result.stderr.decode("utf-8"))
                assert data["error"] == error, data
                return data
            assert result.returncode == 0, (argv, result.stderr.decode("utf-8", "replace"))
            data = json.loads(result.stdout.decode("utf-8"))
            if samples_output and command == "create":
                kept = samples_output / f"{len(saved_samples)+1:02d}-{dest.name}"
                originals = kept / "原始文件"
                originals.mkdir(parents=True)
                for source_path in inputs:
                    if source_path.is_dir():
                        shutil.copytree(source_path, originals / source_path.name)
                    else:
                        shutil.copy2(source_path, originals / source_path.name)
                shutil.copy2(dest, kept / dest.name)
                saved_samples.append({"directory": kept.name, "archive": dest.name,
                                      "inputs": [p.name for p in inputs], "options": list(options),
                                      "demo_password": password, "result": {**data, "output": dest.name}})
            return data

        def unpack7(dest, password=None):
            out = root / (dest.name + "-extracted")
            command = [str(seven), "x", "-y", "-bd", "-bb0", "-o" + str(out), str(dest)]
            if password is not None:
                command += ["-p" + password]
            p = subprocess.run(command, capture_output=True, timeout=60)
            assert p.returncode == 0, p.stdout.decode("utf-8", "replace") + p.stderr.decode("utf-8", "replace")
            return out

        for number, payload in enumerate(samples):
            source.write_bytes(payload)
            for fmt in ("zip", "gzip", "zlib", "xz", "7z"):
                dest = root / f"normal-{number}.{fmt}"
                options = ["--format", fmt, "--target", "300"]
                preview = cli("plan", [source], dest, *options)
                assert not dest.exists(), "planning wrote a file"
                result = cli("create", [source], dest, *options)
                assert dest.stat().st_size == result["archive_bytes"] == preview["archive_bytes"]
                assert result["ratio_percent"] is None if not payload else abs(result["ratio_percent"] - dest.stat().st_size * 100 / len(payload)) < 1e-6
                blob = dest.read_bytes()
                if fmt == "zip":
                    with zipfile.ZipFile(dest) as archive:
                        assert archive.namelist() == [source.name]
                        assert archive.read(source.name) == payload
                        info = archive.infolist()[0]
                        name_size, extra_size = struct.unpack_from("<HH", blob, 26)
                        if payload:
                            raw = blob[30 + name_size + extra_size:30 + name_size + extra_size + info.compress_size]
                            assert inspect_deflate(raw, payload) == result["streams"][0]["blocks"]
                elif fmt == "gzip":
                    assert gzip.decompress(blob) == payload
                    inspect_deflate(blob[10:-8], payload)
                elif fmt == "zlib":
                    assert zlib.decompress(blob) == payload
                    inspect_deflate(blob[2:-4], payload)
                elif fmt == "xz":
                    assert lzma.decompress(blob) == payload
                else:
                    assert (unpack7(dest) / source.name).read_bytes() == payload
                cases.append({"case": f"{fmt}/sample-{number}", "archive_bytes": len(blob), "ratio": result["ratio_percent"]})

        # Cross several I/O/AES buffers, including a non-block-aligned tail.
        encrypted_payload = samples[2] * 33 + b"partial-tail"
        source.write_bytes(encrypted_payload)
        for fmt, codec, encryption in [("zip", "deflate", "aes256"), ("zip", "deflate", "zipcrypto"),
                                       ("7z", "deflate", "aes256"), ("7z", "lzma2", "aes256"), ("7z", "lzma2", "none")]:
            dest = root / f"encrypted-{fmt}-{codec}-{encryption}.{fmt}"
            password = ("test-pass-2026" if fmt == "zip" else "测试-pass-2026") if encryption != "none" else None
            result = cli("create", [source], dest, "--format", fmt, "--codec", codec, "--encryption", encryption, password=password)
            assert result["archive_bytes"] == dest.stat().st_size
            assert (unpack7(dest, password) / source.name).read_bytes() == encrypted_payload
            if password:
                p = subprocess.run([str(seven), "t", str(dest), "-pwrong-password"], capture_output=True, timeout=60)
                assert p.returncode != 0, "wrong password accepted"
            cases.append({"case": f"{fmt}/{codec}/{encryption}", "archive_bytes": dest.stat().st_size})

        directory = root / "目录 with spaces"
        (directory / "空目录").mkdir(parents=True)
        (directory / "empty").write_bytes(b"")
        (directory / "中文.txt").write_bytes(samples[2])
        long_name = "long-name-" * 14 + ".txt"
        (directory / long_name).write_bytes(b"long path contents\0\r\n")
        expected = {directory.name + "/" + p.name: p.read_bytes() for p in directory.iterdir() if p.is_file()}
        for fmt in ("zip", "7z", "tar.gz", "tar.xz", "tar.zlib"):
            dest = root / ("directory." + fmt)
            result = cli("create", [directory], dest, "--format", fmt)
            assert result["archive_bytes"] == dest.stat().st_size
            if fmt.startswith("tar."):
                dec = {"tar.gz": gzip.decompress, "tar.xz": lzma.decompress, "tar.zlib": zlib.decompress}[fmt]
                raw = dec(dest.read_bytes())
                with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
                    actual = {m.name: archive.extractfile(m).read() for m in archive if m.isfile()}
                    assert actual == expected
                    assert archive.getmember(directory.name + "/空目录").isdir()
                assert len(raw) == result["stream_bytes"]
            else:
                restored = unpack7(dest)
                assert {p.relative_to(restored).as_posix(): p.read_bytes() for p in restored.rglob("*") if p.is_file()} == expected
                assert (restored / directory.name / "空目录").is_dir()
            cases.append({"case": f"{fmt}/directory", "archive_bytes": dest.stat().st_size})

        source.write_bytes(samples[2])
        maximum = root / "maximum.zip"
        result = cli("create", [source], maximum, "--maximize", "--max-blocks", "4096")
        with zipfile.ZipFile(maximum) as archive:
            assert archive.infolist()[0].compress_size == 4096 * 2316 // 8
            assert archive.read(source.name) == source.read_bytes()
        cases.append({"case": "maximum/reference-4096", "archive_bytes": maximum.stat().st_size})

        # Fat headers, LZMA-coded chunks, multi-stream 4-filter xz, multi-member
        # gzip, and BZip2 domino-chain tables at the maximum and past prior reaches.
        def xz_blocks(blob):
            assert blob[:6] == b"\xfd7zXZ\0" and blob[-2:] == b"YZ"
            backward = (struct.unpack_from("<I", blob, len(blob) - 8)[0] + 1) * 4
            index = blob[len(blob) - 12 - backward:len(blob) - 12]
            count, shift, at = 0, 0, 1
            while True:
                count |= (index[at] & 127) << shift
                shift += 7
                at += 1
                if index[at - 1] < 128:
                    return blob[7], count

        def inspect_gzip_members(blob, expected, solo_count):
            assert gzip.decompress(blob) == expected
            pos, total_blocks = 0, 0
            for i in range(solo_count):
                assert blob[pos:pos + 4] == b"\x1f\x8b\x08\x02", "expected FHCRC solo member"
                hcrc = struct.unpack_from("<H", blob, pos + 10)[0]
                assert hcrc == (zlib.crc32(blob[pos:pos + 10]) & 0xFFFF)
                raw = blob[pos + 12:pos + 302]
                total_blocks += inspect_deflate(raw, expected[i:i + 1])
                crc, isize = struct.unpack_from("<II", blob, pos + 302)
                assert crc == (zlib.crc32(expected[i:i + 1]) & 0xFFFFFFFF) and isize == 1
                pos += 310
            if solo_count < len(expected) or solo_count == 0:
                assert blob[pos:pos + 4] == b"\x1f\x8b\x08\x00" and blob[pos + 8:pos + 10] == b"\x00\xff"
                total_blocks += inspect_deflate(blob[pos + 10:-8], expected[solo_count:])
            else:
                assert pos == len(blob)
            return total_blocks

        for payload in (samples[1], samples[2], samples[3][:3000]):
            source.write_bytes(payload)
            for fmt, codec, options in [("zip", "deflate", ["--maximize"]), ("zip", "deflate", ["--target", "25000"]),
                                        ("gzip", "deflate", ["--maximize"]), ("gzip", "deflate", ["--target", "30000"]),
                                        ("zlib", "deflate", ["--target", "20000"]),
                                        ("7z", "deflate", ["--maximize"]), ("7z", "lzma2", ["--maximize"]),
                                        ("7z", "lzma2", ["--target", "1000"]), ("xz", "lzma2", ["--maximize"]),
                                        ("xz", "lzma2", ["--target", "900"]), ("xz", "lzma2", ["--target", "4000"]),
                                        ("xz", "lzma2", ["--target", "9000"])]:
                dest = root / f"wide-{len(payload)}-{codec}-{options[-1]}.{fmt}"
                result = cli("create", [source], dest, "--format", fmt, "--codec", codec, *options)
                blob = dest.read_bytes()
                assert len(blob) == result["archive_bytes"]
                stream = result["streams"][0]
                if options[0] == "--target" and len(payload) > 100:
                    assert abs(result["error_percentage_points"]) * len(payload) / 100 <= 4, result
                if fmt == "zip":
                    with zipfile.ZipFile(dest) as archive:
                        assert archive.read(source.name) == payload
                        name_size, extra_size = struct.unpack_from("<HH", blob, 26)
                        info = archive.infolist()[0]
                        raw = blob[30 + name_size + extra_size:30 + name_size + extra_size + info.compress_size]
                        assert inspect_deflate(raw, payload) == stream["blocks"]
                elif fmt == "gzip":
                    assert inspect_gzip_members(blob, payload, stream["gzip_members"]) == stream["blocks"]
                elif fmt == "zlib":
                    assert zlib.decompress(blob) == payload and inspect_deflate(blob[2:-4], payload) == stream["blocks"]
                elif fmt == "xz":
                    assert lzma.decompress(blob) == payload
                    if stream["xz_streams"] == 0:
                        check, blocks = xz_blocks(blob)
                        assert blocks == stream["xz_blocks"] and check == (0x0a if blocks > 1 else 0x01)
                    else:
                        s = stream["xz_streams"]
                        assert blob[:6] == b"\xfd7zXZ\0" and blob[7] == 0x0a
                        assert blob[s * 112 - 2:s * 112] == b"YZ"
                        if s == len(payload):
                            assert len(blob) == s * 112
                        else:
                            check, tail_blocks = xz_blocks(blob[s * 112:])
                            assert s + tail_blocks == stream["xz_blocks"]
                    if stream["xz_blocks"] > 1 or stream["xz_streams"] > 0:
                        corrupt = bytearray(blob)
                        # First Block's SHA-256: offset 12+32+16 in 4-filter stream, else 12+12+16
                        corrupt[12 + (32 if stream["xz_streams"] else 12) + 16] ^= 1
                        try:
                            lzma.decompress(bytes(corrupt))
                        except lzma.LZMAError:
                            pass
                        else:
                            raise AssertionError("SHA-256 Block check not verified")
                if options[0] == "--maximize":
                    assert stream["fat_blocks"] == stream["blocks"] == len(payload)
                assert (unpack7(dest) / source.name).read_bytes() == payload if fmt not in ("gzip", "zlib", "xz") else True
                if fmt in ("gzip", "xz"):
                    out = unpack7(dest)
                    assert [p.read_bytes() for p in out.iterdir()] == [payload]
                cases.append({"case": f"wide/{fmt}/{codec}/{' '.join(options)}/{len(payload)}",
                              "archive_bytes": len(blob), "ratio": result["ratio_percent"]})

        # BZip2 codec (ZIP Method 12, 7z 04 02 02, bz2, tar.bz2) with domino-chain tables.
        bz_source = root / "bz-sample.bin"
        for payload in (b"", b"\xff", bytes(range(256))):
            bz_source.write_bytes(payload)
            for fmt, options in [("zip", ["--codec", "bzip2", "--maximize"]),
                                 ("zip", ["--codec", "bzip2", "--target", "200000"]),
                                 ("zip", ["--codec", "bzip2", "--pure"]),
                                 ("7z", ["--codec", "bzip2", "--maximize"]),
                                 ("bz2", ["--maximize"]),
                                 ("bz2", ["--target", "200000"])]:
                dest = root / f"bzip2-{len(payload)}-{options[-1].lstrip('-')}.{fmt}"
                result = cli("create", [bz_source], dest, "--format", fmt, *options)
                blob = dest.read_bytes()
                assert len(blob) == result["archive_bytes"]
                if fmt == "zip":
                    with zipfile.ZipFile(dest) as archive:
                        assert archive.read(bz_source.name) == payload
                        if payload:
                            assert archive.infolist()[0].compress_type == zipfile.ZIP_BZIP2
                    assert (unpack7(dest) / bz_source.name).read_bytes() == payload
                elif fmt == "7z":
                    assert (unpack7(dest) / bz_source.name).read_bytes() == payload
                else:
                    assert bz2.decompress(blob) == payload
                    out = unpack7(dest)
                    assert [p.read_bytes() for p in out.iterdir()] == [payload]
                cases.append({"case": f"bzip2/{fmt}/{' '.join(options)}/{len(payload)}",
                              "archive_bytes": len(blob), "ratio": result["ratio_percent"]})
        bz_source.write_bytes(bytes(range(64)))
        for fmt, encryption, password in [("zip", "aes256", "bz-pass-2026"),
                                          ("zip", "zipcrypto", "bz-pass-2026"),
                                          ("7z", "aes256", "测试-bz-2026")]:
            dest = root / f"bzip2-enc-{fmt}-{encryption}.{fmt}"
            result = cli("create", [bz_source], dest, "--format", fmt, "--codec", "bzip2",
                         "--encryption", encryption, "--maximize", password=password)
            assert dest.stat().st_size == result["archive_bytes"]
            assert (unpack7(dest, password) / bz_source.name).read_bytes() == bz_source.read_bytes()
            cases.append({"case": f"bzip2/encrypted/{fmt}/{encryption}", "archive_bytes": dest.stat().st_size})
        tbz = root / "directory.tar.bz2"
        tbz_result = cli("create", [directory], tbz, "--format", "tar.bz2", "--pure")
        assert tbz.stat().st_size == tbz_result["archive_bytes"]
        raw_tar = bz2.decompress(tbz.read_bytes())
        with tarfile.open(fileobj=io.BytesIO(raw_tar)) as archive:
            actual = {m.name: archive.extractfile(m).read() for m in archive if m.isfile()}
            assert actual == expected
            assert archive.getmember(directory.name + "/空目录").isdir()
        cases.append({"case": "bzip2/tar.bz2/directory", "archive_bytes": tbz.stat().st_size})
        # Modification time modes across ZIP, 7z, GZIP, and TAR containers.
        mtime_src = root / "mtime-check.bin"
        mtime_src.write_bytes(b"mtime-interoperability" * 8)
        os.utime(mtime_src, (1710000000, 1710000000))
        z_src = root / "mtime-source.zip"
        cli("create", [mtime_src], z_src, "--mtime", "source")
        with zipfile.ZipFile(z_src) as archive:
            assert archive.infolist()[0].date_time[0] == 2024
            assert archive.read(mtime_src.name) == mtime_src.read_bytes()
        z_now = root / "mtime-now.zip"
        cli("create", [mtime_src], z_now, "--mtime", "now")
        with zipfile.ZipFile(z_now) as archive:
            assert archive.infolist()[0].date_time[0] >= 2024
        z_fixed = root / "mtime-fixed.zip"
        cli("create", [mtime_src], z_fixed, "--mtime", "fixed")
        with zipfile.ZipFile(z_fixed) as archive:
            assert archive.infolist()[0].date_time == (1980, 1, 1, 0, 0, 0)
        z_custom = root / "mtime-custom.zip"
        cli("create", [mtime_src], z_custom, "--mtime", "2025-06-15 14:30:40")
        with zipfile.ZipFile(z_custom) as archive:
            assert archive.infolist()[0].date_time == (2025, 6, 15, 14, 30, 40)
            assert archive.read(mtime_src.name) == mtime_src.read_bytes()
        gz_custom = root / "mtime-custom.gz"
        cli("create", [mtime_src], gz_custom, "--format", "gzip", "--mtime", "2024-02-29T08:15:30Z")
        assert struct.unpack_from("<I", gz_custom.read_bytes(), 4)[0] == 1709194530
        assert gzip.decompress(gz_custom.read_bytes()) == mtime_src.read_bytes()
        gz_fixed = root / "mtime-fixed.gz"
        cli("create", [mtime_src], gz_fixed, "--format", "gzip", "--mtime", "fixed")
        assert struct.unpack_from("<I", gz_fixed.read_bytes(), 4)[0] == 0
        tar_custom = root / "mtime-custom.tar.gz"
        cli("create", [mtime_src], tar_custom, "--format", "tar.gz", "--mtime", "2024-02-29T08:15:30Z")
        assert struct.unpack_from("<I", tar_custom.read_bytes(), 4)[0] == 1709194530
        with tarfile.open(fileobj=io.BytesIO(gzip.decompress(tar_custom.read_bytes()))) as archive:
            assert archive.getmember(mtime_src.name).mtime == 1709194530
        sz_custom = root / "mtime-custom.7z"
        cli("create", [mtime_src], sz_custom, "--format", "7z", "--mtime", "2024-02-29T08:15:30Z")
        assert (unpack7(sz_custom) / mtime_src.name).read_bytes() == mtime_src.read_bytes()
        listing = subprocess.run([str(seven), "l", "-slt", str(sz_custom)], capture_output=True, timeout=30)
        assert listing.returncode == 0 and "Modified = 2024-02-29" in listing.stdout.decode("utf-8", "replace")
        cli("plan", [mtime_src], root / "bad-mtime.zip", "--mtime", "2025-02-29", error="mtime_invalid")
        cases.append({"case": "mtime/source-now-custom-fixed"})
        # Decoder failures must actually be detected (CRC corruption injection).
        corrupt = bytearray((root / "normal-2.gzip").read_bytes())
        corrupt[-8] ^= 1
        try:
            gzip.decompress(corrupt)
        except (gzip.BadGzipFile, zlib.error):
            pass
        else:
            raise AssertionError("independent decoder accepted corrupted CRC")
        for encryption in ("aes256", "zipcrypto"):
            empty = root / "empty-encrypted.bin"
            empty.write_bytes(b"")
            dest = root / f"empty-{encryption}.zip"
            cli("create", [empty], dest, "--encryption", encryption, password="empty-test")
            assert (unpack7(dest, "empty-test") / empty.name).read_bytes() == b""
            cases.append({"case": f"empty/zip/{encryption}"})
        strict_plan = cli("plan", [source], root / "strict.zip")
        exact_ratio = strict_plan["archive_bytes"] * 100 / source.stat().st_size
        strict = cli("create", [source], root / "strict.zip", "--target", str(exact_ratio), "--tolerance", "0")
        assert strict["error_percentage_points"] == 0
        cases.append({"case": "strict-tolerance/success"})

        inputs = [root / "large.bin", root / "other.bin"]
        inputs[0].write_bytes(bytes(range(256)) * 16)
        inputs[1].write_bytes(b"other data" * 173)
        sized_7z = root / "target-size.7z"
        size_options = ("--codec", "lzma2", "--target-size=12KiB", "--size-tolerance", "1B")
        sized_plan = cli("plan", inputs, sized_7z, *size_options)
        assert sized_plan["written"] is False and not sized_7z.exists()
        sized_result = cli("create", inputs, sized_7z, *size_options)
        assert sized_result == {**sized_plan, "written": True}
        assert sized_result["target_percent"] is None and sized_result["error_percentage_points"] is None
        assert sized_result["archive_bytes"] == sized_7z.stat().st_size
        assert sized_result["target_bytes"] == 12288
        assert sized_result["error_bytes"] == sized_7z.stat().st_size - 12288
        assert abs(sized_result["error_bytes"]) <= 1
        extracted = unpack7(sized_7z)
        assert sorted(p.name for p in extracted.iterdir()) == sorted(p.name for p in inputs)
        assert all((extracted / p.name).read_bytes() == p.read_bytes() for p in inputs)
        cases.append({"case": "byte-target/7z/lzma2/multi-file"})

        target = root / "must-not-exist.zip"
        cli("create", [source], target, "--target", "1000000", "--tolerance", "0", error="tolerance")
        assert not target.exists()
        cli("create", [source], target, "--maximize", "--max-output-mib", "1", "--max-blocks", "4096")
        original = target.read_bytes()
        cli("create", [source], target, error="output_exists")
        assert target.read_bytes() == original
        cli("create", [directory], root / "folder.gz", "--format", "gzip", error="single_file")
        cli("create", [source], root / "bad.rar", "--format", "rar", error="format")
        cli("create", [source], root / "bad.xz", "--format", "xz", "--encryption", "aes256", password="test", error="encryption")
        cli("create", [source], root / "unicode.zip", "--encryption", "aes256", password="中文密码", error="zip_password_ascii")
        cli("create", [source, source], root / "duplicate.zip", error="duplicate")
        for bad in ("nan", "inf", "-2", "300garbage"):
            cli("plan", [source], root / "invalid.zip", "--target", bad, error="number")
        source.write_bytes(b"a" * 65537)
        cli("plan", [source], root / "cap.xz", "--format", "xz", "--max-blocks", "1", error="block_limit")
        cli("plan", [source], root / "cap.zip", "--maximize", "--max-output-mib", "1", error="output_budget")
        if os.name != "nt":
            # Names that a Windows decoder cannot faithfully restore are rejected.
            for name in ("NUL.txt", "bad:name", "trailing."):
                odd = root / name
                odd.write_bytes(b"test")
                cli("plan", [odd], root / "portable.zip", error="name")
            one, two = root / "same", root / "SAME"
            one.write_bytes(b"first")
            two.write_bytes(b"second")
            cli("plan", [one, two], root / "portable.zip", error="duplicate")
            symlink = root / "symlink.bin"
            symlink.symlink_to(source)
            cli("plan", [symlink], root / "linked.zip", error="link")
        assert not list(root.glob("*.tmp")), "temporary files left behind"
        cases.append({"case": "negative-inputs/no-overwrite/no-temporary-leaks"})

    report = {"status": "PASS", "cases": cases, "count": len(cases), "exe_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
              "decoder": subprocess.run([str(seven)], capture_output=True).stdout.decode("utf-8", "replace").splitlines()[1:3]}
    if samples_output:
        manifest = {"status": "PASS", "version": "0.1.0", "exe_sha256": report["exe_sha256"],
                    "decoder": report["decoder"], "samples": saved_samples,
                    "files": {p.relative_to(samples_output).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                              for p in sorted(samples_output.rglob("*")) if p.is_file()}}
        (samples_output / "samples-manifest.json").write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({"status": "PASS", "cases": len(cases)}, ensure_ascii=False))


if __name__ == "__main__":
    main()
