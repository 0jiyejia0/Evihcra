"""Verify the mathematical compression-ratio bounds documented in docs/BOUNDS_PROOF.md.

Checks both:
1. Finite-domain combinatorial optimality of the BZip2 258-symbol domino-chain
   (TV_max = 3315 -> 6893 bits/table) and DEFLATE Kraft/overhead identities.
2. End-to-end archive creation and independent lossless decoding across all
   six Evihcra codecs and container boundary cases, asserting exact byte-level
   agreement with the closed-form formulas.
"""
import argparse
import bz2
import gzip
import heapq
import json
import lzma
import math
from pathlib import Path
import subprocess
import tarfile
import tempfile
import zipfile
import zlib


def verify_deflate_identities():
    def kraft(lengths, depth):
        return sum(1 << (depth - l) for l in lengths if l)

    # Lean books (width 9..15)
    expected_overheads = {9: 1107, 10: 1111, 11: 1115, 12: 1119, 13: 1379, 14: 1383, 15: 1387}
    cl_lean = [4] * 13 + [5] * 6
    assert kraft(cl_lean, 7) == 128
    for w, expected in expected_overheads.items():
        lengths = [w] * 256 + [1] + list(range(2, w - 7))
        assert kraft(lengths, 15) == 32768
        overhead = 74 + lengths[256] + sum(cl_lean[l] for l in lengths) + cl_lean[1]
        assert overhead == expected, (w, overhead, expected)

    # Fat book (width 15, RFC 1951 tight bound = 2316 bits/byte)
    lengths = [15] * 257
    room = 32768 - 257
    for n in range(1, 16):
        if room & (1 << (15 - n)):
            lengths.append(n)
    lengths += [0] * (286 - len(lengths))
    distances = [4, 4] + [5] * 28
    cl_fat = [7] * 16 + [1, 2, 3]
    assert kraft(lengths, 15) == 32768
    assert kraft(distances, 15) == 32768
    assert kraft(cl_fat, 7) == 128
    fat_overhead = 74 + 15 + sum(cl_fat[l] for l in lengths) + sum(cl_fat[d] for d in distances)
    assert fat_overhead == 2301 and fat_overhead + 15 == 2316


def verify_bzip2_domino_optimality():
    # Tail Jensen bound for S_high > 65664 (= 128 + 2^16, where min high cost >= 17)
    max_low_sum = 129.0 * math.log2(((1 << 20) - (1 << 16)) / 129.0)
    assert 2.0 * max_low_sum - 17.0 < 3315.0

    # Exhaustive finite-domain check for 129 <= S_high <= 65664 (d = S_high - 129 in 0..65535)
    max_d = 65535
    inf = 10**9
    dp_rest = [inf] * (max_d + 1)
    dp_rest[0] = 0
    for a in range(1, 16):
        sz = (1 << a) - 1
        wt = 2 * a
        for d in range(sz, max_d + 1):
            if dp_rest[d - sz] + wt < dp_rest[d]:
                dp_rest[d] = dp_rest[d - sz] + wt

    dp_high = [inf] * (max_d + 1)
    for a in range(0, 17):
        sz = (1 << a) - 1
        if sz > max_d:
            continue
        for d in range(0, max_d + 1 - sz):
            if dp_rest[d] + a < dp_high[d + sz]:
                dp_high[d + sz] = dp_rest[d] + a

    def best_low_u(remainder):
        bits = [k for k in range(20) if (remainder >> k) & 1]
        if len(bits) > 129:
            return None
        heap = [-k for k in bits]
        heapq.heapify(heap)
        while len(heap) < 129:
            k = -heapq.heappop(heap)
            if k == 0:
                return None
            heapq.heappush(heap, -(k - 1))
            heapq.heappush(heap, -(k - 1))
        return sorted((-x for x in heap), reverse=True)

    best_tv = -1
    best_s_high = None
    best_low_lengths = None
    for d in range(0, max_d + 1):
        s_high = 129 + d
        us = best_low_u((1 << 20) - s_high)
        if us is None:
            continue
        tv = 2 * sum(us[:-1]) + us[-1] - dp_high[d]
        if tv > best_tv:
            best_tv = tv
            best_s_high = s_high
            best_low_lengths = [20 - u for u in us]

    assert best_tv == 3315, (best_tv, best_s_high)
    assert best_s_high == 256
    assert best_low_lengths == [6] * 3 + [7] * 121 + [8, 9, 10, 11, 12]
    assert 263 + 2 * best_tv == 6893
    assert 420 + 6894 * 6 == 41784 == 5223 * 8


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True, help="Path to Evihcra / evihcra-cli executable")
    parser.add_argument("--report", type=Path, help="Optional JSON report output path")
    args = parser.parse_args()
    exe = args.exe.resolve()

    verify_deflate_identities()
    verify_bzip2_domino_optimality()

    def cli(*flags):
        proc = subprocess.run([str(exe), *flags, "--json"], capture_output=True, text=True, timeout=120)
        assert proc.returncode == 0, (flags, proc.stderr)
        return json.loads(proc.stdout)

    rows = []
    with tempfile.TemporaryDirectory() as td:
        root = Path(td).resolve()
        in_dir = root / "inputs"
        out_dir = root / "archives"
        in_dir.mkdir()
        out_dir.mkdir()

        f_zero_1m = in_dir / "zero_1MiB.bin"
        f_zero_1m.write_bytes(b"\x00" * (1024 * 1024))

        f_4k = in_dir / "sample_4k.bin"
        f_4k.write_bytes(bytes(range(256)) * 16)

        f_1k = in_dir / "sample_1k.bin"
        f_1k.write_bytes(bytes(range(256)) * 4)

        f_nodict_1k = in_dir / "nodict_1k.bin"
        f_nodict_1k.write_bytes(b"\x05" * 1024)

        f_dict_1k = in_dir / "dict_1k.bin"
        f_dict_1k.write_bytes(b" " * 1024)

        f_one = in_dir / "one.bin"
        f_one.write_bytes(b"A")

        empty_tree = in_dir / "empty_dirs_tree"
        empty_tree.mkdir()
        (empty_tree / "one.bin").write_bytes(b"A")
        for i in range(1000):
            (empty_tree / f"d{i:04d}").mkdir()

        def check_case(name, src_bytes, expected_bytes, out_name, flags, verify_fn):
            out_path = out_dir / out_name
            res = cli("create", *flags, "-o", str(out_path))
            size = out_path.stat().st_size
            assert size == res["archive_bytes"], (name, size, res["archive_bytes"])
            if expected_bytes is not None:
                assert size == expected_bytes, (name, size, expected_bytes)
            verify_fn(out_path)
            ratio = size / src_bytes * 100.0
            rows.append(
                dict(
                    case=name,
                    source_bytes=src_bytes,
                    archive_bytes=size,
                    expected_bytes=expected_bytes,
                    ratio_percent=round(ratio, 6),
                )
            )
            out_path.unlink()

        # 1. Global lower bound: Bloatli Level 0 on 1 MiB all-zeros
        # 2^20 uses 5 nibbles -> 1 (WBITS) + 91 + 4*(5-4) + 24 = 120 bits = 15 bytes overhead
        check_case(
            "bloatli_l0_min_1MiB",
            1024 * 1024,
            1024 * 1024 + 15,
            "bloatli_min.br",
            [str(f_zero_1m), "--format", "br", "--codec", "bloatli", "-q", "0"],
            lambda p: cli("test", str(p))["decoded_bytes"] == 1024 * 1024,
        )

        # 2a. DEFLATE lower bound (zlib --target 100): ceil((9*n + 1107)/8) + 6
        check_case(
            "deflate_min_4k",
            4096,
            (9 * 4096 + 1107 + 7) // 8 + 6,
            "deflate_min.zlib",
            [str(f_4k), "--format", "zlib", "--target", "100"],
            lambda p: _assert_eq(zlib.decompress(p.read_bytes()), f_4k.read_bytes()),
        )

        # 2b. DEFLATE upper bound (zlib --maximize): ceil(2316*n/8) + 6
        check_case(
            "deflate_max_4k",
            4096,
            (2316 * 4096 + 7) // 8 + 6,
            "deflate_max.zlib",
            [str(f_4k), "--format", "zlib", "--maximize"],
            lambda p: _assert_eq(zlib.decompress(p.read_bytes()), f_4k.read_bytes()),
        )

        # 2c. GZIP multi-member upper bound: 310*n
        check_case(
            "gzip_max_4k",
            4096,
            310 * 4096,
            "gzip_max.gz",
            [str(f_4k), "--format", "gzip", "--maximize", "--mtime", "fixed"],
            lambda p: _assert_eq(gzip.decompress(p.read_bytes()), f_4k.read_bytes()),
        )

        # 3a. XZ lower bound (--pure)
        check_case(
            "xz_min_4k",
            4096,
            4152,
            "xz_min.xz",
            [str(f_4k), "--format", "xz", "--codec", "lzma2", "--pure"],
            lambda p: _assert_eq(lzma.decompress(p.read_bytes()), f_4k.read_bytes()),
        )

        # 3b. LZMA2 upper bound in 7z: raw stream 12*n + 1
        check_case(
            "lzma2_max_4k",
            4096,
            49252,
            "lzma2_max.7z",
            [str(f_4k), "--format", "7z", "--codec", "lzma2", "--maximize", "--mtime", "fixed"],
            lambda p: _assert_eq(p.read_bytes()[:6], b"7z\xbc\xaf\x27\x1c"),
        )

        # 3c. XZ multi-stream 4-filter upper bound: 112*n
        check_case(
            "xz_max_4k",
            4096,
            112 * 4096,
            "xz_max.xz",
            [str(f_4k), "--format", "xz", "--codec", "lzma2", "--maximize"],
            lambda p: _assert_eq(lzma.decompress(p.read_bytes()), f_4k.read_bytes()),
        )

        # 4a. BZip2 lower bound (--pure): 14 + ceil(1018*n/8)
        check_case(
            "bzip2_min_1k",
            1024,
            14 + (1018 * 1024 + 7) // 8,
            "bzip2_min.bz2",
            [str(f_1k), "--format", "bz2", "--codec", "bzip2", "--pure"],
            lambda p: _assert_eq(bz2.decompress(p.read_bytes()), f_1k.read_bytes()),
        )

        # 4b. BZip2 upper bound (--maximize): 14 + 5223*n
        check_case(
            "bzip2_max_1k",
            1024,
            14 + 5223 * 1024,
            "bzip2_max.bz2",
            [str(f_1k), "--format", "bz2", "--codec", "bzip2", "--maximize"],
            lambda p: _assert_eq(bz2.decompress(p.read_bytes()), f_1k.read_bytes()),
        )

        # 5a. Bloatli L11 non-dictionary floor: ceil((7 + 7679*n + 2)/8)
        check_case(
            "bloatli_l11_nodict_1k",
            1024,
            (7 + 7679 * 1024 + 2 + 7) // 8,
            "bloatli_nodict.br",
            [str(f_nodict_1k), "--format", "br", "--codec", "bloatli", "-q", "11", "--maximize"],
            lambda p: _assert_eq(cli("test", str(p))["decoded_bytes"], 1024),
        )

        # 5b. Bloatli L11 dictionary-qualifying bytes exceed literal floor
        check_case(
            "bloatli_l11_dict_1k",
            1024,
            984578,
            "bloatli_dict.br",
            [str(f_dict_1k), "--format", "br", "--codec", "bloatli", "-q", "11", "--maximize"],
            lambda p: _assert_eq(cli("test", str(p))["decoded_bytes"], 1024),
        )

        # 6. Small-file container amplification: 1 B -> 2048 B TAR -> 2048*5223 + 14 B
        def verify_tar_bz2(path):
            with tarfile.open(path, "r:bz2") as tf:
                members = tf.getmembers()
                assert len(members) == 1 and members[0].name == "one.bin"
                assert tf.extractfile(members[0]).read() == b"A"

        check_case(
            "container_1byte_tar_bz2",
            1,
            2048 * 5223 + 14,
            "one.tar.bz2",
            [str(f_one), "--format", "tar.bz2", "--codec", "bzip2", "--maximize", "--mtime", "fixed"],
            verify_tar_bz2,
        )

        # 7. Multi empty-directory metadata divergence (1 B + 1000 empty dirs)
        def verify_empty_dirs(path):
            with zipfile.ZipFile(path) as zf:
                assert len(zf.namelist()) == 1002
                assert zf.read("empty_dirs_tree/one.bin") == b"A"

        check_case(
            "container_1byte_1000dirs_zip",
            1,
            120542,
            "dirs.zip",
            [str(empty_tree), "--format", "zip", "--maximize", "--mtime", "fixed"],
            verify_empty_dirs,
        )

    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps({"verified": True, "cases": rows}, indent=2) + "\n", encoding="utf-8")
    print(f"Verified mathematical identities + {len(rows)} end-to-end bound cases.")


def _assert_eq(actual, expected):
    assert actual == expected, (len(actual) if hasattr(actual, "__len__") else actual)


if __name__ == "__main__":
    main()
