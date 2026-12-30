#!/usr/bin/env python3
# Adapted from PACE v1.4.1 (MIT, see gateway/licenses/pace.txt).
"""Validate pacend or paced and write a reproducible archive and SHA-256 sidecar."""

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
import zipfile


ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "gateway"
FULL = {"http1", "tls", "http2", "http3", "dns"}
CONFIGS = ("nginx.conf", "openresty.conf", "echo.lua", "html/index.html")
MANUALS = ("README", "observability", "deploy", "tutorial", "MIGRATION")
PROFILES = ("minimal", "full", "integrated")
LINUX_GLIBC = "2.17"


def version_tuple(version):
    return tuple(map(int, version.split(".")))


def xmake_version(key="version"):
    pattern = r'^local ' + re.escape(key) + r' = "(\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?)"$'
    return re.search(pattern, (ROOT / "xmake.lua").read_text(), re.M)[1]


def output(*command, cwd=None):
    return subprocess.run(command, cwd=cwd, env={**os.environ, "LC_ALL": "C"}, timeout=20, text=True,
                          stdout=subprocess.PIPE, check=True).stdout


def inspect(staged):
    info = json.loads(output(staged, "--features"))
    version = xmake_version()
    if (info.get("version") != version or info.get("pace_version") != xmake_version("pace_revision")
            or type(info.get("gateway_only")) is not bool):
        raise ValueError("unexpected PACEND or PACE version or missing gateway_only flag")
    expected = {"none": {"http1"}, "openssl": FULL}.get(info.get("crypto"))
    features = info["features"]
    if set(features) != expected or len(features) != len(expected):
        raise ValueError("unexpected pacend gateway features or provider")
    program = "paced" if info["gateway_only"] else "pacend"
    if not info["gateway_only"]:
        if expected != FULL or output(staged, "-v").strip() != f"pacend/{version} PACE/{info['pace_version']} LuaJIT":
            raise ValueError("integrated distributions require the full protocol set and LuaJIT")
        output(staged, "--nginx", "-t", "-p", ROOT / "conf", "-c", "nginx.conf")
        output(staged, "-t", "-c", ROOT / "conf/openresty.conf")
    if output(staged, "--version").strip() != f"{program} {version} crypto={info['crypto']}":
        raise ValueError("inconsistent program name or version")
    for config in ("pace.toml", "static.toml"):
        if output(staged, "check", "-c", config, cwd=staged.parent).strip() != "configuration OK":
            raise ValueError(f"configuration check failed for {config}")
    return info


def dependencies(binary):
    system = platform.system()
    if system == "Windows":
        meta = output("dumpbin", "/nologo", "/headers", "/dependents", binary)
        if not re.search(r"^\s*8664 machine \(x64\)", meta, re.M | re.I):
            raise ValueError("expected an x64 Windows executable")
        libraries = sorted(set(re.findall(r"^\s*([\w.-]+\.dll)\s*$", meta.lower(), re.M)))
        allowed = {"advapi32.dll", "api-ms-win-core-synch-l1-2-0.dll", "bcrypt.dll", "crypt32.dll",
                   "dnsapi.dll", "iphlpapi.dll", "kernel32.dll",
                   "mswsock.dll", "ncrypt.dll", "ntdll.dll", "ole32.dll", "secur32.dll", "shell32.dll",
                   "user32.dll", "userenv.dll", "ws2_32.dll"}
        if "kernel32.dll" not in libraries or not set(libraries) <= allowed:
            raise ValueError(f"unexpected Windows dependencies: {libraries}")
        return {"os": "windows", "arch": "x86_64", "libraries": libraries}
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
    if system not in ("Linux", "FreeBSD"):
        raise ValueError(f"unsupported package host: {system}")
    meta = output("readelf", "-h", "-d", binary) if system == "FreeBSD" else output(
        "readelf", "--wide", "--file-header", "--dynamic", "--version-info", binary)
    arch = re.search(r"^\s*Machine:\s+(.+)$", meta, re.MULTILINE)
    name = {"aarch64": "arm64", "advanced micro devices x86-64": "x86_64"}.get(
        arch[1].strip().lower() if arch else "")
    if not name:
        raise ValueError("expected an ARM64 or x86-64 executable")
    # FreeBSD elftoolchain prints NEEDED, GNU binutils prints (NEEDED).
    paths = re.findall(r"\bNEEDED\b.+?\[([^\]]+)\]", meta)
    allowed = {"libc.so.6", "libm.so.6", "libstdc++.so.6", "libgcc_s.so.1", "libpthread.so.0",
               "libdl.so.2", "librt.so.1", "libatomic.so.1", "libz.so.1", "ld-linux-x86-64.so.2", "ld-linux-aarch64.so.1"}
    if system == "FreeBSD":
        allowed = {"libc.so.7", "libc++.so.1", "libcxxrt.so.1", "libgcc_s.so.1", "libm.so.5", "libthr.so.3",
                   "libutil.so.9", "libz.so.6", "libexecinfo.so.1", "libkvm.so.7", "librt.so.1", "libdl.so.1"}
        if "libc.so.7" not in paths:
            raise ValueError("expected a dynamically linked FreeBSD executable")
    if not set(paths) <= allowed:
        raise ValueError("unexpected runtime dependencies: " + ", ".join(sorted(set(paths) - allowed)))
    if re.search(r"\b(?:RUNPATH|RPATH)\b", meta):
        raise ValueError("build without embedded library search paths before packaging")
    if system == "FreeBSD":
        return {"os": "freebsd", "arch": name, "libraries": sorted(paths), "release": platform.release()}
    versions = {}
    for library in ("GLIBC", "GLIBCXX", "CXXABI"):
        labels = re.findall(r"\bName: " + library + r"_([0-9]+(?:\.[0-9]+)+)", meta)
        if labels:
            versions[library] = max(labels, key=version_tuple)
    return {"os": "linux", "arch": name, "libraries": sorted(paths), "required_symbol_versions": versions}


def check_runtime(target, profile):
    """Enforce published baselines on release builds, not ordinary developer builds."""
    if target["os"] in ("freebsd", "windows"):
        if target["arch"] != "x86_64" or (target["os"] == "windows" and profile == "integrated"):
            raise ValueError("unsupported release architecture or profile")
        return
    if target["os"] == "macos":
        # PACE uses SecTrustCopyCertificateChain directly in the TLS profiles.
        expected = "11.0" if profile == "minimal" else "12.0"
        if version_tuple(target["min_macos"]) != version_tuple(expected):
            raise ValueError(f"expected macOS {expected} deployment target, got {target['min_macos']}")
        return
    symbols = target["required_symbol_versions"]
    if "GLIBC" not in symbols:
        raise ValueError("missing glibc version information")
    if version_tuple(symbols["GLIBC"]) > version_tuple(LINUX_GLIBC):
        raise ValueError(f"requires GLIBC_{symbols['GLIBC']}, release limit is GLIBC_{LINUX_GLIBC}")
    if {"GLIBCXX", "CXXABI"} & symbols.keys() or {"libstdc++.so.6", "libgcc_s.so.1"} & set(target["libraries"]):
        raise ValueError("release binaries must link libstdc++ and libgcc statically")


def notice_files(info, extra, libraries=(), system=None):
    names = ["pace", "glaze"]
    if info["crypto"] == "openssl":
        names.extend(["bearssl", "blake3", "openssl"])
    if info.get("gateway_only") is False:
        names.extend(["pcre2", "luajit", "zlib"])
        if system == "linux":
            names.append("mimalloc")
    elif any(Path(library).name.startswith("libz.") for library in libraries):
        names.append("zlib")
    notices = {name + ".txt": APP / "licenses" / (name + ".txt") for name in names}
    for item in extra:
        if item.name in notices:
            raise ValueError(f"duplicate notice {item.name}")
        notices[item.name] = item
    return {"licenses/" + name: path.read_bytes() for name, path in notices.items()}


def write_tar(destination, folder, files, program):
    # Reproducible for identical inputs. Do not publish file mtimes, uid or the build user's name.
    with destination.open("wb") as out, gzip.GzipFile(filename="", mode="wb", fileobj=out, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w") as archive:
            for name, data in sorted(files.items()):
                entry = tarfile.TarInfo(f"{folder}/{name}")
                entry.mode = 0o755 if name == program else 0o644
                entry.size = len(data)
                archive.addfile(entry, io.BytesIO(data))
            if program == "pacend":
                for name in ("nginx", "openresty"):
                    entry = tarfile.TarInfo(f"{folder}/{name}")
                    entry.type = tarfile.SYMTYPE
                    entry.linkname = program
                    entry.mode = 0o777
                    archive.addfile(entry)


def package(binary, directory, extra=(), expected_profile=None):
    directory = directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory) as work:
        stage = Path(work)
        executable = binary.read_bytes()
        files = {"LICENSE": (ROOT / "LICENSE").read_bytes()}
        manuals = [page + suffix for page in MANUALS for suffix in (".md", ".zh.md")]
        for name in ("pace.toml", "static.toml", "public/index.html", *manuals):
            files[name] = (APP / name).read_bytes()
        for name, data in files.items():
            path = stage / name
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(data)
        staged = stage / ("paced.exe" if platform.system() == "Windows" else "pacend")
        staged.write_bytes(executable)
        staged.chmod(0o755)
        info = inspect(staged)
        target = dependencies(staged)
        if info["gateway_only"]:
            program = "paced"
            profile = "minimal" if info["crypto"] == "none" else "full"
        else:
            program, profile = "pacend", "integrated"
            for name in CONFIGS:
                files["conf/" + name] = (ROOT / "conf" / name).read_bytes()
            if target["os"] == "linux":
                files["pacend-el7.service"] = (APP / "pacend-el7.service").read_bytes()
        if expected_profile and profile != expected_profile:
            raise ValueError(f"expected {expected_profile}, got {profile}")
        files[program + (".exe" if target["os"] == "windows" else "")] = executable
        if target["os"] in ("windows", "freebsd"):
            check_runtime(target, profile)
        else:
            unit = program + ".service"
            files[unit] = (APP / unit).read_bytes()
        files.update(notice_files(info, extra, target["libraries"], target["os"]))
        manifest = {"build": info, "target": target, "program": program, "profile": profile,
                    "sha256": {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}}
        if program == "pacend":
            manifest["sha256"].update({name: manifest["sha256"][program] for name in ("nginx", "openresty")})
        files["manifest.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8")
        # A descriptive name keeps separate builds on the same machine distinct.
        base = "-".join([program, info["version"], target["os"], target["arch"], profile])
        if target["os"] == "windows":
            archive = stage / (base + ".zip")
            with zipfile.ZipFile(archive, "w") as package_zip:
                for name, data in sorted(files.items()):
                    package_zip.writestr(zipfile.ZipInfo(f"{base}/{name}"), data, compress_type=zipfile.ZIP_DEFLATED)
        else:
            archive = stage / (base + ".tar.gz")
            write_tar(archive, base, files, program)
        checksum = stage / (archive.name + ".sha256")
        checksum.write_bytes(f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n".encode("ascii"))
        archive.replace(directory / archive.name)
        checksum.replace(directory / checksum.name)
        return directory / archive.name


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="Path to the locally built pacend or paced executable")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--profile", choices=PROFILES)
    action.add_argument("--check-runtime", choices=PROFILES, help="check release ABI limits without packaging")
    parser.add_argument("--output", type=Path, default=ROOT / "build/distributions")
    parser.add_argument("--notice", type=Path, action="append", default=[],
                        help="Include a notice for another linked dependency")
    arguments = parser.parse_args()
    if arguments.check_runtime:
        target = dependencies(arguments.binary)
        print(json.dumps(target, sort_keys=True))
        check_runtime(target, arguments.check_runtime)
    else:
        print(package(arguments.binary, arguments.output, arguments.notice, arguments.profile))
