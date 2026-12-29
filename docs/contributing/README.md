# Test changes and maintain the manuals

[简体中文](README.zh.md) · [Documentation](../README.md)

## Integrated build

Start with the [integrated profile](../reference/build.md), Lua and `--nginx_compat=y`. Set `bin` to the actual output directory for your platform. The tests bind loopback ports.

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

- If Lua is disabled, add `--no-lua` to `integration.py`. For an existing Nginx installation, add `--stock-prefix /path/to/prefix` to `directives.py`. It copies the stock files, validates them and tests on temporary loopback ports.
- For protocol tests, use Python linked to OpenSSL, install aioquic and provide curl built with HTTP/2 and HTTP/3. For extracted packages see the [gateway workflow](../../.github/workflows/gateway.yml).

```sh
python3 tests/tls.py "$bin/pacend" --curl /path/to/curl
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3 --aioquic --curl /path/to/curl
```

## Write both languages

Pair each English `.md` page with `.zh.md`. Keep heading levels and fenced examples aligned. Link to the same language except for the switch and raw benchmark reports. Update both navigation labels in [mkdocs.yml](../../mkdocs.yml).

Review the translation before running `python3 scripts/check_docs.py --stamp`. This records the English Git blob ID prefix in each translation. Run the following checks from the repository root with Python 3.11 or newer.

```sh
python3 scripts/check_docs.py
python3 -m venv build/docs-venv
build/docs-venv/bin/python -m pip install -r docs/requirements.txt
build/docs-venv/bin/mkdocs build --strict
build/docs-venv/bin/mkdocs serve
```

The generated site goes to `build/site`. Check both languages at `http://127.0.0.1:8000/`. The gateway pages also ship inside the standalone archives, so keep their links usable after extraction.
