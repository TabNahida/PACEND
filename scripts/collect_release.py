"""Check a downloaded gateway workflow run and stage its archives without publishing."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tarfile
import zipfile

from package_gateway import PROFILES, check_runtime, xmake_version


def release_matrix():
    for system in ("linux", "macos", "freebsd", "windows"):
        for arch in (("x86_64", "arm64") if system in ("linux", "macos") else ("x86_64",)):
            for profile in PROFILES:
                if system == "windows" and profile == "integrated":
                    continue
                yield system, arch, profile


def check_archive(path, system, arch, profile):
    checksum = path.with_name(path.name + ".sha256")
    expected = hashlib.sha256(path.read_bytes()).hexdigest()
    if checksum.read_text(encoding="ascii").split() != [expected, path.name]:
        raise ValueError(f"checksum mismatch: {path}")
    if system == "windows":
        with zipfile.ZipFile(path) as archive:
            manifest = json.loads(archive.read(path.stem + "/manifest.json"))
    else:
        with tarfile.open(path, "r:gz") as archive:
            manifest = json.load(archive.extractfile(path.name.removesuffix(".tar.gz") + "/manifest.json"))
    target = manifest["target"]
    program = "pacend" if profile == "integrated" else "paced"
    build = manifest["build"]
    if ((target["os"], target["arch"], manifest["profile"]) != (system, arch, profile)
            or manifest["program"] != program or build["version"] != xmake_version()
            or build["pace_version"] != xmake_version("pace_revision")):
        raise ValueError(f"unexpected manifest: {path}")
    check_runtime(target, profile)
    return path, checksum


def collect(source, output):
    files = []
    for system, arch, profile in release_matrix():
        program = "pacend" if profile == "integrated" else "paced"
        extension = "zip" if system == "windows" else "tar.gz"
        name = f"{program}-{xmake_version()}-{system}-{arch}-{profile}.{extension}"
        matches = list(source.rglob(name))
        if len(matches) != 1:
            raise ValueError(f"expected one {name}, found {len(matches)}")
        files.extend(check_archive(matches[0], system, arch, profile))
    if output:
        output.mkdir(parents=True, exist_ok=False)
        for path in files:
            shutil.copyfile(path, output / path.name)
    print(f"Verified {len(files) // 2} archives and their SHA-256 files")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="artifacts downloaded from a single CI run")
    parser.add_argument("--output", type=Path, help="new directory to receive verified files")
    args = parser.parse_args()
    collect(args.source, args.output)
