# Contributing

[简体中文](contributing.zh.md) · [Documentation](README.md)

This page covers testing a code change, editing the documentation and collecting the files for a release. For an overview of the source, read [how PACEND works](explanation/architecture.md) first.

## Test a code change

[Build the `integrated` profile](reference/build.md) with `--nginx_compat=y`, then run the tests from the root of the repository. Set `bin` to the output directory for your system. The tests use only ports on the local machine. They need a Python that is linked to OpenSSL. The one included with Xcode uses LibreSSL, and several TLS tests fail with it.

```sh
bin=build/linux/x86_64/release
xmake build -y
xmake test
python3 tests/integration.py "$bin/pacend"
python3 tests/files.py "$bin/pacend"
python3 tests/fastcgi.py "$bin/pacend"
python3 tests/compat.py "$bin/pacend"
python3 tests/directives.py "$bin/pacend"
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3
python3 -B tests/test_gateway_package.py
python3 scripts/check_docs.py --binary "$bin/pacend"
```

| If you | Then |
|---|---|
| Built with `--lua=n` | Add `--no-lua` to `integration.py`. |
| Test a `full` PACED build | Run only `tests/gateway/pacend.py`, with the path to `paced` and the same options. |
| Test a `minimal` PACED build | Run only `tests/gateway/pacend.py`, without `--tls`, `--http2` and `--http3`. |
| Have a stock Nginx installed | Add `--stock-prefix /path/to/prefix` to `directives.py` to test a copy of its configuration. |
| Changed the systemd units | Run `tests/gateway/pacend_systemd.py` in a virtual machine that you can throw away. |

Tests of TLS, HTTP/2 and HTTP/3 with a real client need the Python package aioquic and a curl with HTTP/3.

```sh
python3 tests/tls.py "$bin/pacend" --curl /path/to/curl
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3 --aioquic --curl /path/to/curl
```

The [workflow file](../.github/workflows/gateway.yml) shows how the finished archives are tested.

## Edit the documentation

Every page exists twice, as `NAME.md` in English and `NAME.zh.md` in Chinese. Change both together. A check enforces these rules.

- Both versions have the same heading levels and identical code blocks.
- Links lead to pages in the same language. Benchmark reports exist only in Chinese and are the exception.
- Pages in `gateway/` are also part of the archives. Relative links there must stay inside `gateway/`. Use full `https://pacend.tab.homes/` addresses for anything else.

Every Nginx example is tested with the real program, as is the TOML in the lessons, so write complete configurations. For a new page, add an entry and a Chinese title to [mkdocs.yml](../mkdocs.yml). For a new page in `gateway/`, also extend the list in [package_gateway.py](../scripts/package_gateway.py).

When both versions agree, record that the translation is up to date and run the check.

```sh
python3 scripts/check_docs.py --stamp
python3 scripts/check_docs.py
```

To see the website, use Python 3.11 or later.

```sh
python3 -m venv build/docs-venv
build/docs-venv/bin/python -m pip install -r docs/requirements.txt
build/docs-venv/bin/mkdocs build --strict
build/docs-venv/bin/python scripts/check_site.py build/site
build/docs-venv/bin/mkdocs serve
```

The last command serves it at `http://127.0.0.1:8000/`. `check_site.py` tests the links, addresses and language switches of the finished site.

## Collect the files for a release

This step gathers the archives of one successful workflow run and checks them. It does not create a tag or publish anything. Check out the commit of that run first.

```sh
gh run download "$RUN_ID" -D "build/artifacts-$RUN_ID"
python3 -B scripts/collect_release.py "build/artifacts-$RUN_ID" --output "build/release-$RUN_ID"
```

The script verifies versions, platforms, system requirements and checksums. It then copies 17 archives and their 17 checksum files into a new directory.

| System | Archives |
|---|---|
| Linux, macOS | 6 each, for three profiles and two architectures |
| FreeBSD | 3, for x86_64 |
| Windows | 2, PACED for x86_64 |
