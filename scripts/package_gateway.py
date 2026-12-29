#!/usr/bin/env python3
# Adapted from PACE v1.4.1 (MIT, see gateway/licenses/pace.txt).
"""Stage and test an already-built pacend binary, then write a reproducible tar.gz and SHA-256 sidecar."""

import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "gateway"
FULL = {"http1", "tls", "http2", "http3", "dns"}


def xmake_version(key="version"):
    return re.search(r'^local ' + key + r' = "([0-9.]+)"$', (ROOT / "xmake.lua").read_text(), re.M)[1]


def output(*command, cwd=None):
    return subprocess.run(command, cwd=cwd, env={**os.environ, "LC_ALL": "C"}, timeout=20, text=True,
                          stdout=subprocess.PIPE, check=True).stdout


def inspect(staged):
    info = json.loads(output(staged, "--features"))
    version = xmake_version()
    if (info.get("version") != version or info.get("pace_version") != xmake_version("pace_revision")
            or info.get("gateway_only") is not True):
        raise ValueError("build this checkout with --gateway_profile=minimal or full")
    expected = {"none": {"http1"}, "openssl": FULL}.get(info.get("crypto"))
    features = info["features"]
    if set(features) != expected or len(features) != len(expected):
        raise ValueError("unexpected pacend gateway features or provider")
    if output(staged, "--version").strip() != f"pacend {version} crypto={info['crypto']}":
        raise ValueError("inconsistent pacend version")
    for config in ("pace.toml", "static.toml"):
        if output(staged, "check", "-c", config, cwd=staged.parent).strip() != "configuration OK":
            raise ValueError(f"configuration check failed for {config}")
    return info


def dependencies(binary):
    system = platform.system()
    if system == "Darwin":
        # The interpreter can run under Rosetta or launch a translated executable.
        arch = output("lipo", "-archs", binary).strip()
        if arch not in ("arm64", "x86_64"):
            raise ValueError("package one ARM64 or x86-64 macOS slice at a time")
        paths = [line.strip().split(" (", 1)[0] for line in output("otool", "-L", binary).splitlines()[1:]]
        if any(not path.startswith(("/usr/lib/", "/System/Library/")) for path in paths):
            raise ValueError("build with static third-party libraries before packaging for macOS")
        minimum = re.search(r"\bminos\s+([0-9.]+)", output("otool", "-l", binary))
        if not minimum:
            raise ValueError("missing minimum macOS version")
        return {"os": "macos", "arch": arch, "libraries": sorted(paths), "min_macos": minimum[1]}
    if system != "Linux":
        raise ValueError("package on a Linux or macOS build host")
    meta = output("readelf", "--wide", "--file-header", "--dynamic", "--version-info", binary)
    arch = re.search(r"^\s*Machine:\s+(.+)$", meta, re.MULTILINE)
    name = {"AArch64": "arm64", "Advanced Micro Devices X86-64": "x86_64"}.get(arch[1].strip() if arch else "")
    if not name:
        raise ValueError("expected an ARM64 or x86-64 executable")
    paths = re.findall(r"\(NEEDED\).+?\[([^\]]+)\]", meta)
    allowed = {"libc.so.6", "libm.so.6", "libstdc++.so.6", "libgcc_s.so.1", "libpthread.so.0",
               "libdl.so.2", "librt.so.1", "libatomic.so.1", "libz.so.1", "ld-linux-x86-64.so.2", "ld-linux-aarch64.so.1"}
    if not set(paths) <= allowed:
        raise ValueError("unexpected runtime dependencies: " + ", ".join(sorted(set(paths) - allowed)))
    if re.search(r"\((?:RUNPATH|RPATH)\)", meta):
        raise ValueError("build without embedded library search paths before packaging")
    versions = {}
    for library in ("GLIBC", "GLIBCXX", "CXXABI"):
        labels = re.findall(r"\bName: " + library + r"_([0-9]+(?:\.[0-9]+)+)", meta)
        if labels:
            versions[library] = max(labels, key=lambda s: tuple(map(int, s.split("."))))
    return {"os": "linux", "arch": name, "libraries": sorted(paths), "required_symbol_versions": versions}


def notice_files(info, extra, libraries=()):
    names = ["pace", "glaze"]
    if info["crypto"] == "openssl":
        names.extend(["bearssl", "blake3", "openssl"])
    if any(Path(library).name.startswith("libz.") for library in libraries):
        names.append("zlib")
    notices = {name + ".txt": APP / "licenses" / (name + ".txt") for name in names}
    for item in extra:
        if item.name in notices:
            raise ValueError(f"duplicate notice {item.name}")
        notices[item.name] = item
    return {"licenses/" + name: path.read_bytes() for name, path in notices.items()}


def write_tar(destination, folder, files):
    # Reproducible for identical inputs. Do not publish file mtimes, uid or the build user's name.
    with destination.open("wb") as out, gzip.GzipFile(filename="", mode="wb", fileobj=out, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w") as archive:
            for name, data in sorted(files.items()):
                entry = tarfile.TarInfo(f"{folder}/{name}")
                entry.mode = 0o755 if name == "pacend" else 0o644
                entry.size = len(data)
                archive.addfile(entry, io.BytesIO(data))


def package(binary, directory, extra=()):
    directory = directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory) as work:
        stage = Path(work)
        files = {"pacend": binary.read_bytes(), "LICENSE": (ROOT / "LICENSE").read_bytes()}
        for name in ("pace.toml", "static.toml", "public/index.html", "README.md", "README.zh.md",
                     "tutorial.md", "tutorial.zh.md", "MIGRATION.md", "MIGRATION.zh.md"):
            files[name] = (APP / name).read_bytes()
        for name, data in files.items():
            path = stage / name
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(data)
        staged = stage / "pacend"
        staged.chmod(0o755)
        info = inspect(staged)
        target = dependencies(staged)
        files["pacend.service"] = (APP / "pacend.service").read_bytes()
        files.update(notice_files(info, extra, target["libraries"]))
        manifest = {"build": info, "target": target,
                    "sha256": {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}}
        files["manifest.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8")
        # A descriptive name keeps separate builds on the same machine distinct.
        base = "-".join(["pacend", info["version"], target["os"], target["arch"], info["crypto"], *info["features"]])
        archive = stage / (base + ".tar.gz")
        write_tar(archive, base, files)
        checksum = stage / (archive.name + ".sha256")
        checksum.write_text(f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n", encoding="ascii")
        archive.replace(directory / archive.name)
        checksum.replace(directory / checksum.name)
        return directory / archive.name


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="Path to the locally built executable")
    parser.add_argument("--output", type=Path, default=ROOT / "build/distributions")
    parser.add_argument("--notice", type=Path, action="append", default=[],
                        help="Include a notice for another linked dependency")
    arguments = parser.parse_args()
    print(package(arguments.binary, arguments.output, arguments.notice))
