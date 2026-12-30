"""Check paired manuals, relative links and optionally PACEND configuration examples."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from urllib.parse import urlsplit


ROOT = Path(__file__).resolve().parents[1]
FENCE = re.compile(r"^```(\w*)\n(.*?)^```$", re.M | re.S)
STAMP = re.compile(r"\A<!-- source-hash: [0-9a-f]{12} -->\n+")
LINK = re.compile(r'\]\(([^)\s]+)\)|<img [^>]*src="([^"]+)"')


def check_pairs(stamp):
    paths = {*ROOT.glob("README*.md"), *ROOT.glob("gateway/*.md"), *ROOT.glob("docs/**/*.md")}
    errors = []
    pages = {}
    for path in sorted(paths):
        rel = path.relative_to(ROOT)
        zh = path.name.endswith(".zh.md")
        other = path.with_name(path.name.removesuffix(".zh.md") + ".md") if zh else path.with_suffix(".zh.md")
        if other not in paths:
            errors.append(f"{rel} missing counterpart {other.name}")
            continue
        body = path.read_text(encoding="utf-8")
        plain = FENCE.sub("", body)
        if plain.count("```"):
            errors.append(f"{rel} invalid code fence")
        if f"]({other.name})" not in plain:
            errors.append(f"{rel} missing language switch")
        for match in LINK.finditer(plain):
            href = urlsplit(match[1] or match[2])
            if href.scheme or not href.path:
                continue
            target = (path.parent / href.path).resolve()
            if not target.is_relative_to(ROOT) or not target.exists():
                errors.append(f"{rel} broken link {href.path}")
            elif rel.parts[0] == "gateway" and not target.is_relative_to(ROOT / "gateway"):
                # These pages also ship in the archives, without the rest of the repository.
                errors.append(f"{rel} link leaves the archive {href.path}")
            elif target in paths and target != other and target.name.endswith(".zh.md") != zh:
                errors.append(f"{rel} language mismatch {href.path}")
        if not zh:
            pages[rel] = FENCE.findall(body)
            continue
        source = other.read_text(encoding="utf-8")
        if FENCE.findall(source) != FENCE.findall(body):
            errors.append(f"{rel} code differs from {other.name}")
        if re.findall(r"^(#+) ", FENCE.sub("", source), re.M) != re.findall(r"^(#+) ", plain, re.M):
            errors.append(f"{rel} heading levels differ from {other.name}")
        data = source.encode()
        digest = hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()[:12]
        expected = f"<!-- source-hash: {digest} -->\n\n" + STAMP.sub("", body)
        if body != expected:
            if stamp:
                path.write_text(expected, encoding="utf-8")
            else:
                errors.append(f"{rel} translation needs review")
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"Checked {len(pages)} English / Chinese page pairs", flush=True)
    return pages


def check_examples(binary, pages):
    with tempfile.TemporaryDirectory() as work:
        base = Path(work)
        for name in ("html", "public", "second"):
            (base / name).mkdir()
            (base / name / "index.html").write_text("ok\n")
        for name in ("localhost.pem", "localhost-key.pem", "ca.pem"):
            shutil.copyfile(ROOT / "tests/certs" / name, base / name)
        for page, blocks in pages.items():
            for kind, body in blocks:
                if kind == "nginx":
                    if body.startswith("upstream "):
                        body = ("events {}\nhttp {\n" + body +
                                "server { listen 127.0.0.1:8080; location / { proxy_pass http://backend; } } }\n")
                    args = ["-t"]
                elif kind == "toml" and page.parts[0] == "docs":
                    args = ["check"]
                else:
                    continue
                print(f"Checking {page}", flush=True)
                config = base / f"example.{kind}"
                config.write_text(body, encoding="utf-8")
                if page == Path("docs/reference/proxy.md") and kind == "nginx" and "proxy_cache_path " in body:
                    strict = subprocess.run([binary, *args, "-c", config], cwd=base, timeout=15,
                                            capture_output=True, text=True)
                    if strict.returncode == 0 or "--compat-level behavior" not in strict.stderr:
                        raise SystemExit(f"Expected a strict cache policy error in {page}: {strict.stderr}")
                    args += ["--compat-level", "behavior"]
                subprocess.run([binary, *args, "-c", config], cwd=base, timeout=15, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stamp", action="store_true", help="record reviewed English source hashes")
    parser.add_argument("--binary", type=Path, help="integrated PACEND executable for example validation")
    args = parser.parse_args()
    pages = check_pairs(args.stamp)
    if args.binary:
        check_examples(args.binary.resolve(), pages)
