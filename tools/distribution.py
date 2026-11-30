"""Review, export source and build local packages from the distribution allowlist.

Outputs must be new. This tool never commits, uploads or deletes an existing tree.
"""
import argparse
import fnmatch
import hashlib
import json
import math
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import tarfile
import tempfile
import zipfile


def relative(value):
    path = PurePosixPath(value)
    if path.is_absolute() or not path.parts or any(part in ("", ".", "..") for part in path.parts):
        raise ValueError(f"Unsafe manifest path: {value}")
    if "\\" in value or ":" in value:
        raise ValueError(f"Nonportable manifest path: {value}")
    return path.as_posix()


def linked(path):
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()) or bool(
        getattr(path.lstat(), "st_file_attributes", 0) & 0x400)


def safe_file(root, name):
    name = relative(name)
    path = root / name
    if not path.is_file() or linked(path):
        raise ValueError(f"Missing or linked file: {name}")
    for parent in path.parents:
        if parent == root:
            break
        if linked(parent):
            raise ValueError(f"Linked directory: {parent}")
    if not path.resolve().is_relative_to(root):
        raise ValueError(f"Path escapes source root: {name}")
    return path


def tree_files(root, value):
    name = relative(value)
    tree = root / name
    if not tree.is_dir() or linked(tree):
        raise ValueError(f"Missing or linked source directory: {name}")
    for current, dirs, files in os.walk(tree, followlinks=False):
        for child in dirs:
            if linked(Path(current) / child):
                raise ValueError(f"Linked directory in source tree: {child}")
        for child in files:
            path = Path(current) / child
            yield safe_file(root, path.relative_to(root).as_posix())


def source_files(root, manifest):
    spec = manifest["public_source"]
    found = {name: safe_file(root, name) for name in spec["files"]}
    for tree in spec["trees"]:
        for path in tree_files(root, tree):
            name = path.relative_to(root).as_posix()
            if any(fnmatch.fnmatchcase(name, pattern) for pattern in spec["reject_globs"]):
                continue
            found[name] = path
    return dict(sorted(found.items()))


def expected_gitignore(manifest):
    public = manifest["public_source"]
    parents = set()
    for item in public["files"] + public["trees"]:
        path = PurePosixPath(item)
        parents.update(parent.as_posix() for parent in path.parents if str(parent) != ".")
    rows = ["# Generated from distribution/manifest.json by tools/distribution.py --write-gitignore.",
            "# Unlisted files remain local. Review a source export before publishing.", "/*"]
    for parent in sorted(parents, key=lambda item: (item.count("/"), item)):
        rows += [f"!/{parent}/", f"/{parent}/*"]
    for tree in sorted(public["trees"]):
        rows += [f"!/{tree}/", f"!/{tree}/**"]
    rows.extend(f"!/{name}" for name in sorted(public["files"]))
    rows += ["", "# Never include generated intermediates or private key material."]
    rows.extend(public["reject_globs"])
    return "\n".join(rows) + "\n"


def user_inventory(root, manifest):
    spec = manifest["user_package"]
    common = list(spec["common"])
    for tree in spec["trees"]:
        for path in tree_files(root, tree["source"]):
            if any(fnmatch.fnmatchcase(path.relative_to(root).as_posix(), pattern)
                   for pattern in manifest["public_source"]["reject_globs"]):
                continue
            suffix = path.relative_to(root / tree["source"]).as_posix()
            common.append({"source": path.relative_to(root).as_posix(),
                           "destination": relative(tree["destination"] + "/" + suffix)})
    result = {}
    for target, binaries in spec["targets"].items():
        rows = []
        destinations = set()
        for entry in common + binaries:
            source = relative(entry["source"])
            destination = relative(entry["destination"])
            if destination.casefold() in destinations:
                raise ValueError(f"Duplicate package destination: {target}/{destination}")
            destinations.add(destination.casefold())
            rows.append({"source": source, "destination": destination,
                         "exists": (root / source).is_file()})
        result[target] = rows
    return result


def review(root, manifest, sources):
    internal = manifest["internal_only"]
    public_names = set(sources)
    output = {"public_source": sorted(public_names), "internal": [], "unclassified": [],
              "internal_trees": internal["trees"], "user_packages": user_inventory(root, manifest)}
    skip = set(internal["trees"])
    for current, dirs, files in os.walk(root, followlinks=False):
        for child in list(dirs):
            path = Path(current) / child
            name = path.relative_to(root).as_posix()
            if name in skip:
                dirs.remove(child)
            elif linked(path):
                output["unclassified"].append(name + "/ (linked)")
                dirs.remove(child)
        for child in files:
            name = (Path(current) / child).relative_to(root).as_posix()
            if name in public_names:
                continue
            output["internal" if name in internal["files"] else "unclassified"].append(name)
    output["internal"].sort()
    output["unclassified"].sort()
    return output


def gitignore_check(root, manifest, sources):
    expected = expected_gitignore(manifest)
    if (root / ".gitignore").read_text(encoding="utf-8") != expected:
        raise ValueError(".gitignore drift: run with --write-gitignore after reviewing the manifest")
    # Check generated rule coverage without initializing or mutating a repository.
    candidates = sorted(set(sources) | set(manifest["internal_only"]["files"]) |
                        {f"{tree}/private-probe.txt" for tree in manifest["internal_only"]["trees"]} |
                        {"new-unclassified.txt", "docs/new-internal-note.md", "src/test.pdb"})
    # A pure pattern inventory is sufficient when Git is not initialized; use
    # git check-ignore only in an existing repository and never create one.
    if not (root / ".git").exists():
        return {"mode": "manifest-and-generated-rules", "repository_initialized": False,
                "candidates": len(candidates)}
    process = subprocess.run(["git", "check-ignore", "--no-index", "--stdin", "-z"],
                             input=("\0".join(candidates)+"\0").encode("utf-8"),
                             cwd=root, capture_output=True)
    if process.returncode not in (0, 1):
        raise ValueError(process.stderr.decode("utf-8", "replace"))
    ignored = set(process.stdout.decode("utf-8").split("\0"))
    for name in sources:
        if name in ignored:
            raise ValueError(f"Public source accidentally ignored: {name}")
    for name in manifest["internal_only"]["files"]:
        if name not in ignored:
            raise ValueError(f"Internal file not ignored: {name}")
    return {"mode": "git-check-ignore", "candidates": len(candidates)}


def source_export(root, sources, destination):
    destination = destination.resolve()
    if destination.exists():
        raise ValueError("Export destination must be new; this tool never overwrites a tree")
    if destination == root or root.is_relative_to(destination):
        raise ValueError("Export destination cannot be the workspace or an ancestor")
    if destination.is_relative_to(root) and destination.relative_to(root).parts[0] not in (".cache", "evidence", "dist"):
        raise ValueError("An in-workspace export must stay inside .cache, evidence or dist")
    destination.mkdir(parents=True)
    for name, source in sources.items():
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
    actual = {p.relative_to(destination).as_posix() for p in destination.rglob("*") if p.is_file()}
    if actual != set(sources):
        raise ValueError("Source export file set mismatch")
    for name, source in sources.items():
        if hashlib.sha256(source.read_bytes()).digest() != hashlib.sha256((destination/name).read_bytes()).digest():
            raise ValueError(f"Source export content mismatch: {name}")
    return {"path": str(destination), "files": len(sources), "verified": True}


def digest(path):
    with path.open("rb") as stream:
        return digest_stream(stream)


def digest_stream(stream):
    checksum = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        checksum.update(chunk)
    return checksum.hexdigest()


def self_archive(executable, source, archive, fmt, wanted_bytes):
    source_bytes = (source.stat().st_size if source.is_file() else
                    sum(p.stat().st_size for p in source.rglob("*") if p.is_file()))
    if not source_bytes:
        raise ValueError("Cannot size an archive from empty input")
    target = wanted_bytes * 100 / source_bytes
    command = [str(executable), "create", str(source), "-o", str(archive), "--format", fmt,
               "--target", repr(target), "--tolerance", "0.05", "--json"]
    process = subprocess.run(command, capture_output=True, timeout=300)
    if process.returncode:
        raise ValueError(process.stderr.decode("utf-8", "replace"))
    result = json.loads(process.stdout.decode("utf-8"))
    actual = archive.stat().st_size
    if actual != result["archive_bytes"] or abs(actual - wanted_bytes) > max(1024, wanted_bytes * 0.01):
        raise ValueError("Self-created package is outside the requested size range")
    return {"requested_bytes": wanted_bytes, "source_bytes": source_bytes,
            "archive_bytes": actual, "ratio_percent": result["ratio_percent"],
            "encoder_sha256": digest(executable)}


def package_export(root, manifest, inventories, destination, version, self_encoder=None, wanted_bytes=None,
                   target_sizes=None):
    destination = destination.resolve()
    if destination.exists():
        raise ValueError("Package output must be a new directory")
    if destination == root or root.is_relative_to(destination):
        raise ValueError("Package output cannot be the workspace or an ancestor")
    if destination.is_relative_to(root) and destination.relative_to(root).parts[0] not in (".cache", "evidence", "dist"):
        raise ValueError("In-workspace packages must stay inside .cache, evidence or dist")
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:[-+][A-Za-z0-9.-]+)?", version):
        raise ValueError("Invalid package version")
    # Resolve and check every source before making a package directory.
    checked = {target: [(safe_file(root, row["source"]), row["destination"]) for row in rows]
               for target, rows in inventories.items()}
    destination.mkdir(parents=True)
    result = []
    for target, entries in checked.items():
        name = f"Evihcra-{version}-{relative(target)}"
        if "/" in target:
            raise ValueError("Target must be a single path component")
        stage = destination / name
        stage.mkdir()
        # Preserve empty source folders in the experiments as well as file bytes.
        for tree in manifest["user_package"]["trees"]:
            for current, dirs, _ in os.walk(root / tree["source"], followlinks=False):
                for child in dirs:
                    source = Path(current) / child
                    suffix = source.relative_to(root / tree["source"])
                    public_name = source.relative_to(root).as_posix() + "/"
                    if any(fnmatch.fnmatchcase(public_name, p) for p in manifest["public_source"]["reject_globs"]):
                        continue
                    (stage / tree["destination"] / suffix).mkdir(parents=True, exist_ok=True)
        hashes = {}
        for source, path in entries:
            output = stage / path
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, output)
            hashes[path] = digest(source)
            if digest(output) != hashes[path]:
                raise ValueError(f"Package copy mismatch: {target}/{path}")
        sums = stage / "SHA256SUMS.txt"
        sums.write_text("".join(f"{checksum}  {path}\n" for path, checksum in sorted(hashes.items())), encoding="utf-8")
        hashes[sums.name] = digest(sums)
        expected = {f"{name}/{path}": checksum for path, checksum in hashes.items()}
        directories = {p.relative_to(stage.parent).as_posix() for p in stage.rglob("*") if p.is_dir()}
        directories.add(name)
        members = [stage, *sorted(stage.rglob("*"))]
        self_result = None
        target_bytes = (target_sizes or {}).get(target, wanted_bytes)
        if not target.startswith("linux-"):
            archive = destination / (name + ".zip")
            if self_encoder:
                self_result = self_archive(self_encoder, stage, archive, "zip", target_bytes)
            else:
                with zipfile.ZipFile(archive, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as bundle:
                    for path in members:
                        bundle.write(path, path.relative_to(stage.parent).as_posix())
            with zipfile.ZipFile(archive) as bundle:
                actual = {}
                actual_dirs = set()
                for entry in bundle.infolist():
                    if entry.is_dir():
                        actual_dirs.add(entry.filename.rstrip("/"))
                    else:
                        with bundle.open(entry) as stream:
                            actual[entry.filename] = digest_stream(stream)
        else:
            archive = destination / (name + ".tar.xz")
            def permissions(info):
                info.uid = info.gid = 0
                info.uname = info.gname = ""
                info.mode = 0o755 if info.isdir() or info.name == name + "/evihcra-cli" else 0o644
                return info
            def add_tar_members(bundle):
                for path in members:
                    bundle.add(path, arcname=path.relative_to(stage.parent).as_posix(), recursive=False, filter=permissions)
            if self_encoder:
                # Prepare a permission-preserving TAR, then encode its bytes with
                # Evihcra. The application intentionally does not preserve modes.
                with tempfile.NamedTemporaryFile(prefix=name + "-", suffix=".tar", dir=destination, delete=False) as temporary:
                    tar_path = Path(temporary.name)
                try:
                    with tarfile.open(tar_path, "w", format=tarfile.PAX_FORMAT) as bundle:
                        add_tar_members(bundle)
                    self_result = self_archive(self_encoder, tar_path, archive, "xz", target_bytes)
                finally:
                    tar_path.unlink()
            else:
                with tarfile.open(archive, "x:xz", format=tarfile.PAX_FORMAT) as bundle:
                    add_tar_members(bundle)
            with tarfile.open(archive, "r:xz") as bundle:
                actual = {}
                actual_dirs = set()
                for entry in bundle:
                    if entry.isdir():
                        actual_dirs.add(entry.name)
                    elif entry.isfile():
                        with bundle.extractfile(entry) as stream:
                            actual[entry.name] = digest_stream(stream)
                        if entry.name == name + "/evihcra-cli" and entry.mode != 0o755:
                            raise ValueError("Linux CLI is missing executable mode")
                    else:
                        raise ValueError(f"Unexpected package entry: {entry.name}")
        if actual != expected or actual_dirs != directories:
            raise ValueError(f"Archive content mismatch: {target}")
        result.append({"target": target, "stage": str(stage), "archive": str(archive),
                       "files": len(expected), "experiment_files": sum(p.startswith("实验文件/") for p in hashes),
                       "bytes": archive.stat().st_size, "sha256": digest(archive), "verified": True,
                       "self_archive": self_result})
    (destination / "SHA256SUMS.txt").write_text(
        "".join(f"{row['sha256']}  {Path(row['archive']).name}\n" for row in result), encoding="utf-8")
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--write-gitignore", action="store_true")
    parser.add_argument("--source-output", type=Path)
    parser.add_argument("--package-output", type=Path, help="Stage, archive and verify all package targets locally")
    parser.add_argument("--self-encoder", type=Path, help="Use this Evihcra CLI to encode the complete packages")
    parser.add_argument("--self-size-mib", type=float, default=10,
                         help="Approximate package size when using --self-encoder (default: 10 MiB)")
    parser.add_argument("--self-target-size-mib", action="append", default=[], metavar="TARGET=MIB",
                        help="Override a self-encoded target size; repeat for additional targets")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if args.self_encoder and not args.package_output:
        parser.error("--self-encoder requires --package-output")
    if not math.isfinite(args.self_size_mib) or args.self_size_mib <= 0:
        parser.error("--self-size-mib must be a positive finite number")
    encoder = args.self_encoder.resolve() if args.self_encoder else None
    if encoder and not encoder.is_file():
        parser.error("--self-encoder must point to a built Evihcra CLI")
    root = Path(__file__).resolve().parents[1]
    manifest_path = root / "distribution/manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    target_sizes = {}
    for override in args.self_target_size_mib:
        try:
            target, size = override.split("=", 1)
            mib = float(size)
            if not encoder or target not in manifest["user_package"]["targets"] or target in target_sizes:
                raise ValueError()
            if not math.isfinite(mib) or mib <= 0:
                raise ValueError()
            target_sizes[target] = round(mib * 1024 * 1024)
        except ValueError:
            parser.error("--self-target-size-mib requires a unique known TARGET and positive finite MIB with --self-encoder")
    if args.write_gitignore:
        (root / ".gitignore").write_text(expected_gitignore(manifest), encoding="utf-8", newline="\n")
    sources = source_files(root, manifest)
    result = review(root, manifest, sources)
    result["version"] = (root / manifest["version_file"]).read_text().strip()
    result["manifest_sha256"] = hashlib.sha256(manifest_path.read_bytes()).hexdigest()
    result["ignore_check"] = gitignore_check(root, manifest, sources)
    result["source_hashes"] = {name: hashlib.sha256(path.read_bytes()).hexdigest()
                                for name, path in sources.items()}
    if result["unclassified"] and (args.source_output or args.package_output):
        raise ValueError("Classify every workspace file before exporting or packaging")
    if args.source_output:
        result["source_export"] = source_export(root, sources, args.source_output)
    if args.package_output:
        result["packages"] = package_export(root, manifest, result["user_packages"], args.package_output,
                                             result["version"], encoder, round(args.self_size_mib * 1024 * 1024),
                                             target_sizes)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    print(json.dumps({"public_source_files": len(sources), "internal_files": len(result["internal"]),
                      "unclassified": result["unclassified"], "user_package_targets": list(result["user_packages"]),
                      "source_export": result.get("source_export"), "packages": result.get("packages")}, ensure_ascii=False))
    if result["unclassified"]:
        raise SystemExit(2)


if __name__ == "__main__":
    main()
