# Build profiles and dependencies

[简体中文](build.zh.md) · [Documentation](../README.md)

Use Git, xmake 3.0+ and a C++23 compiler and standard library. Run these commands from the project root. The [build definition](../../xmake.lua) selects PACE 1.5.0-alpha.1 through [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake). Glaze 9.1.0 handles TOML and JSON in PACEND.

## Platform coverage

[CI](../../.github/workflows/gateway.yml) builds all three profiles on Linux and macOS (x86_64 and arm64) and FreeBSD 14.5 (amd64). Windows x64 builds the standalone profiles only. All 17 packages are available in [v0.1.0-alpha.2](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2).

FreeBSD uses [PACE](https://github.com/TabNahida/PACE/blob/v1.5.0-alpha.1/docs/reference/platform-support.md) with kqueue and builds LuaJIT with GNU Make. Install `bash git python3 pkgconf gmake cmake ninja curl unzip gsed perl5` and xmake. Run `bash scripts/build_release.sh integrated build/release-bin` for the server. FreeBSD archives use tar.gz and omit systemd units.

Windows uses PACE's native sockets and console events. In an x64 MSVC developer shell run `xmake f -y -m release --gateway_profile=full`, then `xmake -y`. Replace `full` with `minimal` for HTTP/1.1 only. Windows defaults to full. Source builds support multiple TCP workers and keep automatic HTTP/3 on the first worker. Published v0.1.0-alpha.2 ZIPs still use PACE 1.4.1 and require `workers = 1` on Windows. After extracting the ZIP, use `.\paced.exe check -c static.toml` and `.\paced.exe run -c static.toml`. Stop with Ctrl+C. The integrated server still depends on POSIX process and file operations.

## Choose a binary

The `integrated` profile produces `pacend`. Both `full` and `minimal` produce `paced`. The xmake target stays `pacend`. Integrated archives require Nginx compatibility and LuaJIT. Building LuaJIT natively also requires Make and a C compiler.

| `--gateway_profile` | Configuration | Protocols |
|---|---|---|
| `integrated` (Unix default) | Nginx and TOML, optional Nginx CLI | HTTP/1.1, HTTP/2, HTTP/3, TLS, DNS |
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

## Prebuilt runtime requirements

The Linux release script for `v0.1.0-alpha.2` builds against glibc 2.17 with GCC 14.4 and links libstdc++ and libgcc statically. The release check rejects newer glibc symbols and dynamic dependencies on either compiler runtime. The original `v0.1.0-alpha` downloads still target glibc 2.28. Check the actual symbol versions and shared libraries in `manifest.json`. A musl-only system cannot run these binaries directly.

On CentOS 7.9 x86_64 (kernel `3.10.0-1160.el7.x86_64`), PACEND served static files, Lua, reverse proxy, TLS, HTTP/2, HTTP/3 and a TOML site. KVM tests booted this kernel with a CentOS 7 userspace. With systemd 219, the Linux integrated package’s `pacend-el7.service` started under an unprivileged account, served the health endpoint and stopped cleanly. See [service setup](../../gateway/README.md#validation-and-shutdown). With two QUIC workers the kernel reported eBPF as a technology preview. Test your own kernel and worker settings before deployment.

The macOS deployment target is 12.0 for `integrated` and `full` because PACE calls `SecTrustCopyCertificateChain` during certificate validation. The `minimal` gateway omits TLS and targets 11.0. Deployment targets describe the build's API baseline. Testing on newer machines does not cover every earlier OS release.

Build on the target architecture with xmake 3.1.2. On Linux use a current Debian or Ubuntu build host with build-essential, linux-libc-dev, git, curl, bzip2, unzip, Perl, CMake and Ninja. The script downloads a checksum-verified micromamba and installs the conda-forge compiler and sysroot in a temporary directory. It uses the host's Linux UAPI headers for PACE and supplies the missing `getrandom` wrapper in the temporary sysroot. On macOS use Xcode. Regular development builds follow local toolchain defaults and may have different requirements.

```sh
scripts/build_release.sh integrated build/release-bin
python3 scripts/package_gateway.py build/release-bin/pacend --check-runtime integrated
python3 scripts/package_gateway.py build/release-bin/pacend --profile integrated
```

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
