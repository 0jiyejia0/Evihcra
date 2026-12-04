"""Check 7z FilesInfo metadata for directories and empty entries (stdlib only).

The 7z writer must store folder names without a trailing separator, mark every
entry without a data stream through EmptyStream, distinguish empty regular
files with EmptyFile, and record directory/archive attributes plus Unix modes.
Readers other than 7-Zip rely on this metadata.
"""
import argparse
import json
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path


def read_number(data, at):
    """Read a 7z variable-length number (7-Zip's ReadNumber)."""
    first = data[at]
    at += 1
    mask = 0x80
    value = 0
    for index in range(8):
        if first & mask == 0:
            value |= (first & (mask - 1)) << (8 * index)
            return value, at
        value |= data[at] << (8 * index)
        at += 1
        mask >>= 1
    return value, at


def bits(flags):
    data = bytearray((len(flags) + 7) // 8)
    for index, flag in enumerate(flags):
        if flag:
            data[index // 8] |= 0x80 >> (index % 8)
    return bytes(data)


def members_of(root):
    """Mirror the archive member names/order: collect() sorts by the name that
    includes the trailing separator, then the 7z header drops that separator."""
    if root.is_file():
        return [(root.name, False, root.stat().st_size)]
    entries = [(root.name + "/", True, 0)]
    for path in root.rglob("*"):
        relative = path.relative_to(root).as_posix()
        name = root.name + "/" + relative + ("/" if path.is_dir() else "")
        entries.append((name, path.is_dir(), 0 if path.is_dir() else path.stat().st_size))
    entries.sort(key=lambda entry: entry[0].encode("utf-8"))
    return entries


def expected_names(entries):
    payload = bytearray(b"\x00")
    for name, _, _ in entries:
        if name.endswith("/"):
            name = name[:-1]
        payload += name.encode("utf-16-le") + b"\x00\x00"
    return bytes(payload)


def archive_header(blob):
    assert blob[:6] == b"7z\xbc\xaf\x27\x1c", "7z signature"
    offset, size = struct.unpack_from("<QQ", blob, 12)
    start = 32 + offset
    assert size <= len(blob) - start, "next header bounds"
    return blob[start:start + size]


def files_info(header, names_payload):
    at = 0
    while True:
        at = header.find(b"\x11", at)
        assert at >= 0, "name property not found"
        size, after = read_number(header, at + 1)
        if after + size <= len(header) and header[after:after + size] == names_payload:
            break
        at += 1
    properties = {}
    at = after + size
    while header[at] != 0:
        prop = header[at]
        at += 1
        size, at = read_number(header, at)
        assert at + size <= len(header), "property bounds"
        assert prop not in properties, "duplicate FilesInfo property"
        properties[prop] = header[at:at + size]
        at += size
    return properties


def check_archive(exe, root, options, report):
    archive = Path(tempfile.mkdtemp(prefix="evihcra-7z-")) / (root.name + ".7z")
    try:
        result = subprocess.run(
            [str(exe), "create", str(root), "-o", str(archive), "--format", "7z", "--json", *options],
            capture_output=True, timeout=120)
        assert result.returncode == 0, result.stderr.decode("utf-8", "replace")
        value = json.loads(result.stdout)
        assert archive.stat().st_size == value["archive_bytes"], "planned size"
        entries = members_of(root)
        header = archive_header(archive.read_bytes())
        properties = files_info(header, expected_names(entries))
        directories = [directory for _, directory, _ in entries]
        empty_stream = [directory or size == 0 for _, directory, size in entries]
        empty_file = [not directory for _, directory, size in entries
                      if directory or size == 0]
        if any(empty_stream):
            assert 14 in properties, "EmptyStream is required for entries without streams"
            assert properties[14] == bits(empty_stream), "EmptyStream bits"
        else:
            assert 14 not in properties, "EmptyStream must be omitted when every entry has a stream"
        if any(empty_file):
            assert 15 in properties, "EmptyFile is required for empty regular files"
            assert properties[15] == bits(empty_file), "EmptyFile bits"
        else:
            assert 15 not in properties, "EmptyFile must be omitted without empty regular files"
        if any(directories):
            assert 21 in properties, "Attributes are required to identify folders"
            payload = properties[21]
            assert payload[:2] == b"\x01\x00", "all attributes defined, not external"
            assert len(payload) == 2 + 4 * len(entries), "attribute vector length"
            for index, (_, directory, _) in enumerate(entries):
                attribute = struct.unpack_from("<I", payload, 2 + 4 * index)[0]
                assert attribute & 0x8000, "Unix extension flag"
                mode = attribute >> 16
                if directory:
                    assert attribute & 0x10, "DOS directory bit"
                    assert mode & 0o170000 == 0o040000, "Unix directory mode"
                else:
                    assert attribute & 0x20, "DOS archive bit"
                    assert mode & 0o170000 == 0o100000, "Unix regular-file mode"
        else:
            assert 21 not in properties, "Attributes are omitted for file-only archives"
        fixed_mtime = "--mtime" in options and options[options.index("--mtime") + 1] == "fixed"
        if fixed_mtime:
            assert 20 not in properties, "MTime is omitted in fixed legacy mode"
        else:
            assert 20 in properties, "MTime property is written for non-fixed modes"
            mt = properties[20]
            assert mt[:2] == b"\x01\x00", "all mtimes defined, not external"
            assert len(mt) == 2 + 8 * len(entries), "MTime vector length"
        report.append({"tree": root.name, "options": options, "members": len(entries),
                       "empty_streams": sum(empty_stream)})
    finally:
        shutil.rmtree(archive.parent, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    exe = args.exe.resolve()
    report = []
    with tempfile.TemporaryDirectory(prefix="evihcra-7zcheck-") as temporary:
        root = Path(temporary).resolve()
        nonempty = root / "nonempty"
        (nonempty / "sub").mkdir(parents=True)
        (nonempty / "sub" / "a.txt").write_bytes(b"hello")
        mixed = root / "mixed"
        (mixed / "sub" / "deeper").mkdir(parents=True)
        (mixed / "sub" / "deeper" / "数据.bin").write_bytes(bytes(range(64)))
        (mixed / "empty.txt").write_bytes(b"")
        (mixed / "sub" / "empty.bin").write_bytes(b"")
        files_only = root / "files"
        files_only.mkdir()
        (files_only / "a.txt").write_bytes(b"one")
        (files_only / "b.bin").write_bytes(b"two")
        empty_only = root / "emptyfile"
        empty_only.mkdir()
        (empty_only / "zero").write_bytes(b"")
        single = root / "single.bin"
        single.write_bytes(b"single member")
        trees = (nonempty, mixed, files_only, empty_only)
        for tree in trees:
            for options in (["--target", "300"], ["--maximize"], ["--pure"]):
                check_archive(exe, tree, options, report)
        # A single-file archive has no folder entries and must stay free of the
        # directory metadata properties.
        for options in (["--target", "300"], ["--maximize"], ["--pure"]):
            check_archive(exe, single, options, report)
        # Codec choice must not change the FilesInfo contract.
        check_archive(exe, nonempty, ["--codec", "lzma2", "--target", "300"], report)
        check_archive(exe, nonempty, ["--codec", "bzip2", "--maximize"], report)
        # Fixed mode omits MTime; custom UTC mode encodes the exact Windows FILETIME.
        check_archive(exe, single, ["--target", "300", "--mtime", "fixed"], report)
        custom_7z = root / "custom-mtime.7z"
        res = subprocess.run([str(exe), "create", str(single), "-o", str(custom_7z),
                              "--format", "7z", "--mtime", "2024-02-29T08:15:30Z", "--json"],
                             capture_output=True, timeout=60)
        assert res.returncode == 0, res.stderr.decode("utf-8", "replace")
        props = files_info(archive_header(custom_7z.read_bytes()),
                           expected_names(members_of(single)))
        expected_ft = (1709194530 + 11644473600) * 10000000
        assert struct.unpack_from("<Q", props[20], 2)[0] == expected_ft, "Exact 7z FILETIME"
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps({"status": "PASS", "cases": report}, indent=2),
                               encoding="utf-8")
    print(json.dumps({"status": "PASS", "cases": len(report)}))


if __name__ == "__main__":
    main()
