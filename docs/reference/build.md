# Build from source

[简体中文](build.zh.md) · [Documentation](../README.md)

Most people can use a [published archive](../install.md). Build from source if you want changes made since the last release, different options, or PACEND with the paths of your distribution.

## What you need

- Git, and [xmake](https://xmake.io) 3.0 or later
- A C++23 compiler with its standard library. On macOS this is Xcode, and on Windows the x64 tools of Visual Studio.
- For PACEND also Make and a C compiler, because LuaJIT is built along with it

xmake downloads the other libraries. PACE, the HTTP library, comes from [repo-xmake](https://github.com/TabNahida/repo-xmake) in version 1.5.0-alpha.1.

## Choose a profile

The profile decides which program is built. The xmake target is called `pacend` in every case.

| Profile | Program | Configuration | Capabilities |
|---|---|---|---|
| `integrated` | `pacend` | Nginx and TOML | HTTP/1.1, HTTP/2, HTTP/3, TLS, DNS, Lua |
| `full` | `paced` | TOML | HTTP/1.1, HTTP/2, HTTP/3, TLS, DNS |
| `minimal` | `paced` | TOML | Cleartext HTTP/1.1, origins with numeric addresses |

`integrated` is the default on Linux, macOS and FreeBSD. On Windows the default is `full`, and `integrated` is not available.

## Build PACEND

Run these commands in the root of the repository.

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

Use full paths for configuration files, because `xmake run` starts the program in a different directory.

## Build PACED

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

For the smaller program, replace `full` with `minimal`. On Windows, run the same commands in the *x64 Native Tools* prompt and write out the full path instead of `$PWD`.

When you change the profile or an option, add `-c` to `xmake f` to clear the old settings, and repeat all options you need. If xmake cannot find the expected PACE version, update its package list with `xmake repo -u tab-repo`.

## Options

| Option | Effect |
|---|---|
| `--nginx_compat=y` | Adds [service mode](../pacend/README.md) and creates the `nginx` link next to `pacend`. Off by default. |
| `--nginx_prefix` and related | Built-in paths for service mode. See the [migration guide](../migration/nginx.md). |
| `--lua=n` | Leaves out Lua |
| `--mimalloc=n` | Uses the system's memory allocator. Linux release builds use mimalloc otherwise. |
| `--pgo_generate=DIR`, `--pgo_use=FILE` | Profile-guided optimization with Clang on Linux. See the [procedure](../../benchmarks/speed.md). |

Link-time optimization is on by default for macOS release builds. On Linux it is used only together with the profile options.

With mimalloc, PACEND turns off transparent huge pages for its process and returns unused memory after about 25 ms. This keeps memory use low. To compare with the allocator's own defaults, set `MIMALLOC_ALLOW_THP=2 MIMALLOC_PURGE_DELAY=1000` before starting. There are [measurements](../../benchmarks/allocator.md) of the difference.

## FreeBSD

Install the tools, then use the release script.

```sh
pkg install bash git python3 pkgconf gmake cmake ninja curl unzip gsed perl5
bash scripts/build_release.sh integrated build/release-bin
```

xmake must be installed as well.

## Build release archives

An archive must also run on older systems. The release script therefore uses a fixed compiler and, on Linux, an old glibc.

```sh
scripts/build_release.sh integrated build/release-bin
python3 scripts/package_gateway.py build/release-bin/pacend --check-runtime integrated
python3 scripts/package_gateway.py build/release-bin/pacend --profile integrated
```

- Build on the architecture you are targeting. The published archives use xmake 3.1.2.
- On Linux the script downloads a compiler into a temporary directory and verifies its checksum. The result needs glibc 2.17 and includes the C++ runtime. The host needs build-essential, linux-libc-dev, git, curl, bzip2, unzip, Perl, CMake and Ninja.
- On macOS the minimum version is 12.0 for `integrated` and `full`, and 11.0 for `minimal`.
- `--check-runtime` fails if the program needs newer system libraries than intended. The actual requirements are recorded in `manifest.json` in each archive.

To test the two PACED profiles as a user would receive them, build against an installed PACE, create the archive and run its contents.

```sh
scripts/check_gateway_standalone.sh minimal build-minimal
scripts/check_gateway_bundle.sh "$(find build-minimal/build -type f -name paced)" build/distributions \
    --crypto none --expect-features http1
scripts/check_gateway_standalone.sh full build-full
scripts/check_gateway_bundle.sh "$(find build-full/build -type f -name paced)" build/distributions \
    --crypto openssl --tls --http2 --http3 --expect-features http1,tls,http2,http3,dns
```

## Tested systems

[Continuous integration](../../.github/workflows/gateway.yml) builds and tests all three profiles on Linux and macOS for x86_64 and arm64, and on FreeBSD 14.5 for x86_64. On Windows x64 it covers `full` and `minimal`.

The Linux build was also tested on CentOS 7.9 with its original 3.10 kernel. Static files, Lua, proxying, TLS, HTTP/2, HTTP/3 and TOML all worked, as did the [service for systemd 219](../../gateway/deploy.md). With two HTTP/3 workers, that kernel reports that it uses eBPF as a technology preview, so test your own setup before relying on it.
