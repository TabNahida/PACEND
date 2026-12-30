# Adapted from PACE v1.4.1 (MIT, see gateway/licenses/pace.txt).
"""Unit checks for the pacend distribution. Build profiles also run the extracted executable."""
import hashlib
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
import zipfile
from unittest import mock


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import collect_release
import package_gateway as bundle
sys.path.pop(0)


class GatewayPackage(unittest.TestCase):
    base = {"gateway_only": True, "pace_version": bundle.xmake_version("pace_revision"),
            "version": bundle.xmake_version(), "crypto": "none", "features": ["http1"]}

    def test_release_collection_requires_all_platforms_and_matching_checksums(self):
        with tempfile.TemporaryDirectory() as work, mock.patch.object(bundle, "inspect") as inspect, \
                mock.patch.object(bundle, "dependencies") as dependencies:
            root = Path(work)
            binary = root / "server"
            binary.write_bytes(b"executable")
            for system, arch, profile in collect_release.release_matrix():
                info = self.base | {"gateway_only": profile != "integrated"}
                if profile != "minimal":
                    info.update(crypto="openssl", features=sorted(bundle.FULL))
                inspect.return_value = info
                dependencies.return_value = {"os": system, "arch": arch, "libraries": [],
                                             "required_symbol_versions": {"GLIBC": "2.17"},
                                             "min_macos": "11.0" if profile == "minimal" else "12.0"}
                bundle.package(binary, root / "ci" / system, expected_profile=profile)
            collect_release.collect(root / "ci", root / "stage")
            self.assertEqual(len(list((root / "stage").iterdir())), 34)
            archive = next((root / "ci" / "freebsd").glob("pacend-*.tar.gz"))
            archive.write_bytes(b"broken")
            with self.assertRaisesRegex(ValueError, "checksum mismatch"):
                collect_release.collect(root / "ci", None)
            archive.unlink()
            with self.assertRaisesRegex(ValueError, "expected one"):
                collect_release.collect(root / "ci", None)

    def test_reproducible_archive_contains_only_staged_files(self):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work)
            binary = path / "built"
            binary.write_bytes(b"test executable")
            (path / "unrelated").write_bytes(b"omit")
            with mock.patch.object(bundle, "inspect", return_value=self.base), \
                    mock.patch.object(bundle, "dependencies", return_value={
                        "os": "linux", "arch": "arm64", "libraries": ["libz.so.1"]}):
                archive = bundle.package(binary, path)
                first = archive.read_bytes()
                self.assertEqual(bundle.package(binary, path).read_bytes(), first)
                checksum = archive.with_name(archive.name + ".sha256").read_text()
                self.assertEqual(checksum, f"{hashlib.sha256(first).hexdigest()}  {archive.name}\n")
            folder = archive.name[:-len(".tar.gz")]
            with tarfile.open(archive, "r:gz") as package:
                manifest = json.load(package.extractfile(folder + "/manifest.json"))
                self.assertEqual(manifest["build"], self.base)
                self.assertEqual(manifest["profile"], "minimal")
                self.assertEqual(manifest["program"], "paced")
                self.assertIn("paced.service", manifest["sha256"])
                self.assertNotIn("pacend-el7.service", manifest["sha256"])
                self.assertNotIn("pacend", manifest["sha256"])
                self.assertNotIn("conf/nginx.conf", manifest["sha256"])
                for page in ("README", "observability", "deploy", "tutorial", "MIGRATION"):
                    for suffix in (".md", ".zh.md"):
                        self.assertIn(page + suffix, manifest["sha256"])
                self.assertIn("public/index.html", manifest["sha256"])
                self.assertIn("licenses/glaze.txt", manifest["sha256"])
                self.assertIn("licenses/zlib.txt", manifest["sha256"])
                self.assertNotIn("licenses/openssl.txt", manifest["sha256"])
                self.assertNotIn("unrelated", manifest["sha256"])
                self.assertEqual(len(package.getmembers()), len(manifest["sha256"]) + 1)
                for name, digest in manifest["sha256"].items():
                    item = package.getmember(folder + "/" + name)
                    self.assertTrue(item.isfile())
                    self.assertEqual(item.mode, 0o755 if name == "paced" else 0o644)
                    self.assertEqual(hashlib.sha256(package.extractfile(item).read()).hexdigest(), digest)

    def test_integrated_distribution_is_separate(self):
        info = self.base | {"gateway_only": False, "crypto": "openssl", "features": sorted(bundle.FULL)}
        target = {"os": "linux", "arch": "x86_64", "libraries": []}
        with tempfile.TemporaryDirectory() as work, mock.patch.object(bundle, "inspect", return_value=info), \
                mock.patch.object(bundle, "dependencies", return_value=target):
            path = Path(work)
            binary = path / "built"
            binary.write_bytes(b"integrated")
            with self.assertRaises(ValueError):
                bundle.package(binary, path, expected_profile="full")
            archive = bundle.package(binary, path, expected_profile="integrated")
            folder = f"pacend-{info['version']}-linux-x86_64-integrated"
            self.assertEqual(archive.name, folder + ".tar.gz")
            with tarfile.open(archive) as package:
                manifest = json.load(package.extractfile(folder + "/manifest.json"))
                self.assertEqual(manifest["program"], "pacend")
                for name in ("nginx", "openresty"):
                    link = package.getmember(folder + "/" + name)
                    self.assertTrue(link.issym())
                    self.assertEqual(link.linkname, "pacend")
                for name in ("conf/nginx.conf", "conf/html/index.html", "conf/openresty.conf", "conf/echo.lua",
                             "pacend.service", "pacend-el7.service", "licenses/luajit.txt", "licenses/pcre2.txt",
                             "licenses/mimalloc.txt"):
                    self.assertIn(name, manifest["sha256"])
                self.assertNotIn("paced", manifest["sha256"])

    def test_reject_inconsistent_binaries(self):
        for case in [{"gateway_only": False}, {"pace_version": "0.0.1"}, {"version": "0.0.0"},
                     {"features": ["http1", "http3"]}, {"features": ["http2"]},
                     {"crypto": "aws-lc"}, {"features": ["http1", "tls"]}, {"features": ["http1", "http1"]}]:
            with self.subTest(case=case), mock.patch.object(bundle, "output", return_value=json.dumps(self.base | case)):
                with self.assertRaises(ValueError):
                    bundle.inspect(Path("pacend"))

    def test_macos_uses_the_executable_slice_and_deployment_target(self):
        dylib = "pacend:\n    /usr/lib/libSystem.B.dylib (compatibility version 1.0.0)\n"
        with mock.patch.object(bundle.platform, "system", return_value="Darwin"), \
                mock.patch.object(bundle, "output", side_effect=["x86_64\n", dylib, "   minos 15.0\n"]):
            self.assertEqual(bundle.dependencies(Path("pacend")), {
                "os": "macos", "arch": "x86_64", "libraries": ["/usr/lib/libSystem.B.dylib"], "min_macos": "15.0"})
        for output in [["x86_64 arm64"], ["arm64", dylib, ""], ["arm64", dylib.replace("/usr/lib", "/build")]]:
            with mock.patch.object(bundle.platform, "system", return_value="Darwin"), \
                    mock.patch.object(bundle, "output", side_effect=output), self.assertRaises(ValueError):
                bundle.dependencies(Path("pacend"))

    def test_freebsd_uses_base_system_libraries(self):
        elf = """  Machine: Advanced Micro Devices x86-64
 0x00000001 NEEDED Shared library: [libc.so.7]
 0x00000001 NEEDED Shared library: [libc++.so.1]
"""
        with mock.patch.object(bundle.platform, "system", return_value="FreeBSD"), \
                mock.patch.object(bundle, "output", return_value=elf) as readelf:
            result = bundle.dependencies(Path("pacend"))
            self.assertEqual(result["os"], "freebsd")
            self.assertEqual(result["libraries"], ["libc++.so.1", "libc.so.7"])
            bundle.check_runtime(result, "integrated")
            for entry in ("NEEDED Shared library: [libssl.so.32]", "RUNPATH Library runpath: [/tmp]"):
                readelf.return_value = elf + entry
                with self.assertRaises(ValueError):
                    bundle.dependencies(Path("pacend"))

    def test_windows_standalone_zip(self):
        pe = "  8664 machine (x64)\n    KERNEL32.dll\n    WS2_32.dll\n    API-MS-Win-Core-Synch-l1-2-0.dll\n"
        with tempfile.TemporaryDirectory() as work, mock.patch.object(bundle.platform, "system", return_value="Windows"), \
                mock.patch.object(bundle, "inspect", return_value=self.base), \
                mock.patch.object(bundle, "output", return_value=pe) as dumpbin:
            path = Path(work)
            binary = path / "paced.exe"
            binary.write_bytes(b"exe")
            archive = bundle.package(binary, path, expected_profile="minimal")
            data = archive.read_bytes()
            self.assertEqual(bundle.package(binary, path).read_bytes(), data)
            self.assertEqual(archive.name, f"paced-{self.base['version']}-windows-x86_64-minimal.zip")
            with zipfile.ZipFile(archive) as package:
                manifest = json.loads(package.read(archive.stem + "/manifest.json"))
                self.assertEqual(package.read(archive.stem + "/paced.exe"), b"exe")
                self.assertNotIn("paced.service", manifest["sha256"])
                self.assertIn("paced.exe", manifest["sha256"])
                self.assertIn("api-ms-win-core-synch-l1-2-0.dll", manifest["target"]["libraries"])
                with self.assertRaises(ValueError):
                    bundle.check_runtime(manifest["target"], "integrated")
            for meta in (pe.replace("8664", "AA64"), pe + "  VCRUNTIME140.dll\n", pe + "  libssl-3-x64.dll\n",
                         pe + "  api-ms-win-core-unknown-l1-2-0.dll\n"):
                dumpbin.return_value = meta
                with self.assertRaises(ValueError):
                    bundle.dependencies(binary)

    def test_embedded_build_paths_prevent_distribution(self):
        for entry in ("(NEEDED) Shared library: [libcrypto.so.3]", "(RPATH) Library rpath: [/build]",
                      "(RUNPATH) Library runpath: [/build]", "(NEEDED) Shared library: [/build/libdep.so]"):
            with mock.patch.object(bundle.platform, "system", return_value="Linux"), \
                    mock.patch.object(bundle, "output", return_value="Machine: AArch64\n " + entry), \
                    self.assertRaises(ValueError):
                bundle.dependencies(Path("pacend"))

    def test_elf_metadata_includes_exact_library_requirements(self):
        readelf = """
  Machine:                           Advanced Micro Devices X86-64
 0x0000000000000001 (NEEDED)             Shared library: [libstdc++.so.6]
 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]
  0x0700:   Name: GLIBC_2.9  Flags: none  Version: 3
  0x0701:   Name: GLIBC_2.32  Flags: none  Version: 7
  0x0800:   Name: GLIBCXX_3.4.30  Flags: none  Version: 5
"""
        with mock.patch.object(bundle.platform, "system", return_value="Linux"), \
                mock.patch.object(bundle, "output", return_value=readelf):
            result = bundle.dependencies(Path("pacend"))
        self.assertEqual(result["arch"], "x86_64")
        self.assertEqual(result["libraries"], ["libc.so.6", "libstdc++.so.6"])
        self.assertEqual(result["required_symbol_versions"], {"GLIBC": "2.32", "GLIBCXX": "3.4.30"})

    def test_provider_specific_notices(self):
        notices = bundle.notice_files({"crypto": "openssl"}, [])
        for name in ("pace", "glaze", "openssl", "bearssl", "blake3"):
            self.assertIn(f"licenses/{name}.txt", notices)
        with self.assertRaises(ValueError):
            bundle.notice_files(self.base, [bundle.APP / "licenses/glaze.txt"])

    def test_linux_release_symbol_ceilings(self):
        def check(libraries=(), **versions):
            bundle.check_runtime({"os": "linux", "libraries": libraries, "required_symbol_versions": versions},
                                 "integrated")

        check(GLIBC="2.17", libraries=["libc.so.6", "libpthread.so.0"])
        check(GLIBC="2.9")
        for bad in ({}, {"GLIBC": "2.18"}, {"GLIBC": "2.27"}, {"GLIBC": "2.17", "GLIBCXX": "3.4.22"},
                    {"GLIBC": "2.17", "CXXABI": "1.3.11"}, {"GLIBC": "2.17", "libraries": ["libstdc++.so.6"]},
                    {"GLIBC": "2.17", "libraries": ["libgcc_s.so.1"]}):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                check(**bad)

    def test_macos_release_deployment_target(self):
        for profile, minimum in (("minimal", "11.0"), ("full", "12.0"), ("integrated", "12.0")):
            bundle.check_runtime({"os": "macos", "min_macos": minimum}, profile)
            with self.assertRaises(ValueError):
                bundle.check_runtime({"os": "macos", "min_macos": "15.5"}, profile)
        with self.assertRaises(ValueError):
            bundle.check_runtime({"os": "macos", "min_macos": "11.0"}, "integrated")


if __name__ == "__main__":
    unittest.main()
