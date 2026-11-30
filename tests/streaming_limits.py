"""Exercise streaming and ZIP64 with real CLI outputs and independent decoders.

--large performs a >4 GiB ZIP64 round trip and a >65535-member archive. All
generated data stays in a new temporary directory. psutil measures CLI RSS.
"""
import argparse
import gzip
import hashlib
import json
import lzma
import os
from pathlib import Path
import shutil
import signal
import struct
import subprocess
import tempfile
import time
import zipfile
import zlib
try:
    import psutil
except ImportError:
    psutil = None


def peak_memory(pid):
    if psutil is not None:
        try:
            info = psutil.Process(pid).memory_info()
            return max(info.rss, getattr(info, "peak_wset", 0))
        except psutil.NoSuchProcess:
            return 0
    try:
        values = Path(f"/proc/{pid}/status").read_text().splitlines()
        return max(int(line.split()[1])*1024 for line in values
                   if line.startswith(("VmRSS:", "VmHWM:")))
    except (FileNotFoundError, ProcessLookupError, ValueError):
        return 0

MIB = 1024 * 1024
GIB = 1024 * MIB


def sparse_file(path, size):
    with path.open("wb") as file:
        if os.name == "nt":
            import ctypes
            import msvcrt
            count = ctypes.c_ulong()
            assert ctypes.windll.kernel32.DeviceIoControl(
                ctypes.c_void_p(msvcrt.get_osfhandle(file.fileno())), 0x000900C4,
                None, 0, None, 0, ctypes.byref(count), None), "Cannot enable NTFS sparse input"
        file.truncate(size)


def zeros(stream, size):
    expected = b"\0" * MIB
    total = 0
    while True:
        block = stream.read(MIB)
        if not block:
            break
        assert block == expected[:len(block)], "Changed source bytes"
        total += len(block)
    assert total == size, (total, size)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--sevenzip", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    parser.add_argument("--large", action="store_true")
    args = parser.parse_args()
    exe, seven = args.exe.resolve(), args.sevenzip.resolve()
    cases = []
    with tempfile.TemporaryDirectory(prefix="evihcra-streaming-") as directory:
        root = Path(directory).resolve()
        active = []
        def call(command, inputs, output, *options, password=None, expected_error=None,
                 timeout=300, preexec=None):
            argv = [str(exe), command, *map(str, inputs), "-o", str(output), "--json", *options]
            if password is not None:
                argv += ["--password-stdin"]
            with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr:
                process = subprocess.Popen(argv, stdin=subprocess.PIPE if password is not None else subprocess.DEVNULL,
                                           stdout=stdout, stderr=stderr, preexec_fn=preexec)
                active.append(process)
                if password is not None:
                    process.stdin.write((password+"\n").encode())
                    process.stdin.close()
                peak = 0
                started = time.monotonic()
                try:
                    while process.poll() is None:
                        peak = max(peak, peak_memory(process.pid))
                        if time.monotonic()-started > timeout:
                            raise AssertionError("Streaming test exceeded timeout")
                        time.sleep(0.02)
                finally:
                    if process.poll() is None:
                        process.terminate()
                        process.wait(timeout=10)
                stdout.seek(0);stderr.seek(0)
                if expected_error:
                    assert process.returncode != 0
                    result = json.loads(stderr.read().decode())
                    assert result["error"] == expected_error, result
                else:
                    assert process.returncode == 0, stderr.read().decode("utf-8", "replace")
                    result = json.loads(stdout.read().decode())
                return result, peak, time.monotonic()-started

        def record(name, peak, seconds, **extra):
            case = {"case": name, "peak_rss_bytes": peak, "seconds": round(seconds, 3), **extra}
            cases.append(case)
            print(json.dumps(case), flush=True)

        source = root / "source.bin"
        # Larger than the former maximum input, with output beyond the former
        # 1 GiB hard ceiling. No override flags are supplied.
        sparse_file(source, 300*MIB+17)
        result, peak, elapsed = call("create", [source], root/"large.zip", "--target", "400")
        assert result["source_bytes"] > 256*MIB and result["archive_bytes"] > GIB
        assert (root/"large.zip").stat().st_size == result["archive_bytes"]
        assert peak < 96*MIB, f"Payload is still buffered in memory: {peak}"
        with zipfile.ZipFile(root/"large.zip") as archive:
            with archive.open(source.name) as stream:
                zeros(stream, source.stat().st_size)
        record("300MiB input / >1GiB ZIP / bounded RSS", peak, elapsed,
               input_bytes=source.stat().st_size, output_bytes=result["archive_bytes"])
        (root/"large.zip").unlink()

        for fmt in ("gzip", "zlib", "xz", "7z"):
            dest = root/("stream."+fmt)
            result, peak, elapsed = call("create", [source], dest, "--format", fmt, "--target", "160")
            assert dest.stat().st_size == result["archive_bytes"]
            assert peak < 96*MIB
            if fmt == "gzip":
                with gzip.open(dest, "rb") as stream:
                    zeros(stream, source.stat().st_size)
            elif fmt == "xz":
                with lzma.open(dest, "rb") as stream:
                    zeros(stream, source.stat().st_size)
            elif fmt == "zlib":
                decoder = zlib.decompressobj();total = 0
                with dest.open("rb") as stream:
                    while block := stream.read(MIB):
                        raw = decoder.decompress(block)
                        assert raw == b"\0"*len(raw)
                        total += len(raw)
                assert decoder.eof and not decoder.unused_data and total == source.stat().st_size
            else:
                check = subprocess.run([str(seven), "t", str(dest)], capture_output=True, timeout=120)
                assert check.returncode == 0, check.stderr
            record(fmt+"/300MiB streaming", peak, elapsed, output_bytes=result["archive_bytes"])
            dest.unlink()

        # Explicit, caller-selected limits remain opt-in and are no longer
        # constrained by arbitrary maxima in argument parsing.
        call("plan", [source], root/"optional.zip", "--max-input-mib", "1", expected_error="input_budget")
        call("plan", [source], root/"optional.zip", "--max-output-mib", "1", expected_error="output_budget")
        plan, _, _ = call("plan", [source], root/"optional.zip", "--max-input-mib", "0", "--max-output-mib", "0", "--max-blocks", "0")
        assert plan["source_bytes"] == source.stat().st_size
        plan, _, _ = call("plan", [source], root/"unlimited.zip", "--maximize")
        assert plan["streams"][0]["blocks"] == source.stat().st_size > 10000000
        assert plan["uses_zip64"]

        sparse_file(source, 16*GIB+1)
        for fmt in ("zip", "7z", "xz", "gzip", "tar.xz"):
            plan, peak, elapsed = call("plan", [source], root/("plan."+fmt), "--format", fmt)
            assert plan["source_bytes"] == 16*GIB+1 and plan["archive_bytes"] > 16*GIB
            assert peak < 96*MIB
            record(fmt+"/16GiB sparse input planning", peak, elapsed, output_bytes=plan["archive_bytes"])

        # Stop the real writer after it has created a partial output.
        cancelled = root/"cancel.zip"
        with tempfile.TemporaryFile() as log:
            creationflags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
            process = subprocess.Popen([str(exe), "create", str(source), "-o", str(cancelled), "--maximize", "--json"],
                                       stdout=log, stderr=log, creationflags=creationflags)
            active.append(process)
            try:
                deadline = time.monotonic()+20
                while time.monotonic()<deadline:
                    partials = list(root.glob("cancel.zip.evihcra-*.tmp"))
                    if partials and partials[0].stat().st_size > 256*1024:
                        break
                    assert process.poll() is None
                    time.sleep(0.02)
                else:
                    raise AssertionError("Writer did not begin streaming")
                process.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT)
                process.wait(timeout=10)
                assert process.returncode == 130
                assert not cancelled.exists() and not list(root.glob("cancel.zip.evihcra-*.tmp"))
                record("cancel after partial write", 0, 0)
            finally:
                if process.poll() is None:
                    process.terminate();process.wait(timeout=10)

        if os.name != "nt":
            def write_failure():
                import resource
                signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
                resource.setrlimit(resource.RLIMIT_FSIZE, (MIB, MIB))
            call("create", [source], root/"fail.zip", "--pure", expected_error="write", preexec=write_failure)
            assert not (root/"fail.zip").exists() and not list(root.glob("fail.zip.evihcra-*.tmp"))
            record("OS write failure removes partial output", 0, 0)

        if args.large:
            assert shutil.disk_usage(root).free > 8*GIB, "Not enough free space for the ZIP64 fixture"
            big = root/"a-large.bin"
            sparse_file(big, 4*GIB+257)
            tail = root/"z-tail.txt";tail.write_bytes(b"after the 4 GiB offset")
            archive_path = root/"zip64.zip"
            result, peak, elapsed = call("create", [big, tail], archive_path, "--pure", timeout=600)
            assert result["uses_zip64"] and archive_path.stat().st_size == result["archive_bytes"]
            assert peak < 96*MIB
            with zipfile.ZipFile(archive_path) as archive:
                info = archive.getinfo(big.name)
                assert info.file_size > 0xffffffff and info.compress_size > 0xffffffff
                assert archive.getinfo(tail.name).header_offset > 0xffffffff
                with archive.open(big.name) as stream:
                    zeros(stream, big.stat().st_size)
                assert archive.read(tail.name) == tail.read_bytes()
            check = subprocess.run([str(seven), "t", str(archive_path)], capture_output=True, timeout=300)
            assert check.returncode == 0, check.stderr
            record("ZIP64 >4GiB size and offset / independent extraction", peak, elapsed,
                   input_bytes=big.stat().st_size, output_bytes=result["archive_bytes"])
            archive_path.unlink();big.unlink()
            many = root/"members";many.mkdir()
            for index in range(65535):
                (many/f"f{index:05}").touch()
            result, peak, elapsed = call("create", [many], root/"many.zip", timeout=600)
            assert result["uses_zip64"]
            with zipfile.ZipFile(root/"many.zip") as archive:
                assert len(archive.infolist()) == 65536
                assert archive.testzip() is None
            record("ZIP64 count / 65536 actual members", peak, elapsed)
        assert not list(root.glob("*.tmp"))
    report = {"status": "PASS", "exe_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
              "large": args.large, "cases": cases}
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps({"status": "PASS", "cases": len(cases)}), flush=True)


if __name__ == "__main__":
    main()
