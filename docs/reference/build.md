# Build profiles and dependencies

[简体中文](build.zh.md) · [Documentation](../README.md)

Use Git, xmake 3.0+ and a C++23 compiler and standard library on Linux or macOS. Run these commands from the project root. The [build definition](../../xmake.lua) selects PACE 1.4.1 through [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake). Glaze 9.1.0 handles TOML and JSON in PACEND.

## Choose a binary

The `integrated` profile produces `pacend`. Both `full` and `minimal` produce `paced`. The xmake target stays `pacend`. Integrated archives require Nginx compatibility and LuaJIT. Building LuaJIT natively also requires Make and a C compiler.

| `--gateway_profile` | Configuration | Protocols |
|---|---|---|
| `integrated` (default) | Nginx and TOML, optional Nginx CLI | HTTP/1.1, HTTP/2, HTTP/3, TLS, DNS |
| `minimal` | TOML only, numeric origins | HTTP/1.1 |
| `full` | TOML only | HTTP/1.1, HTTP/2, HTTP/3, TLS, DNS |

```sh
xmake f -c -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend --features
```

`-c` on `xmake f` clears cached settings. Repeat the options you need. On a checkout with an old recipe, run `xmake repo -u tab-repo`, configure again and run `xmake build -r pacend`. Rebuild `pace_proxy` too if you use it as a control.

## Integrated options

| Option | Effect |
|---|---|
| `--nginx_compat=y` | Build the master and CLI, then create `nginx -> pacend` beside the executable. Off by default. |
| `--lua=n` | Omit LuaJIT and Lua handlers. PCRE2 and zlib are still required. |
| `--mimalloc=n` | Disable mimalloc 3.7.2 in Linux release builds. |

With mimalloc, PACEND disables transparent huge pages for this process and sets the default purge delay to 25 ms. This delay does not guarantee when idle memory returns to the OS. To compare allocator defaults, set `MIMALLOC_ALLOW_THP=2 MIMALLOC_PURGE_DELAY=1000` before launching. [Measurements](../../benchmarks/allocator.md)

Linux release normally leaves PGO and LTO off. Linux Clang supports `--pgo_generate=DIR` and `--pgo_use=FILE.profdata` in separate builds. Both enable ThinLTO. macOS release enables LTO by default. [Profiling procedure](../../benchmarks/speed.md)

## Standalone archives

Use a new directory for each profile. These scripts build against installed PACE, create the archive, check the SHA-256 sidecar and run the extracted server.

```sh
scripts/check_gateway_standalone.sh minimal build-minimal
scripts/check_gateway_bundle.sh "$(find build-minimal/build -type f -name paced)" build/distributions \
    --crypto none --expect-features http1
scripts/check_gateway_standalone.sh full build-full
scripts/check_gateway_bundle.sh "$(find build-full/build -type f -name paced)" build/distributions \
    --crypto openssl --tls --http2 --http3 --expect-features http1,tls,http2,http3,dns
```

To package any release profile, use `python3 scripts/package_gateway.py PATH_TO_BINARY`. Check `manifest.json` for runtime libraries and the minimum macOS or Linux symbol versions. [Additional protocol tests](../contributing/README.md)
