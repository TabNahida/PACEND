<!-- source-hash: d11e78d2bbae -->

# 构建选项与依赖

[English](build.md) · [文档目录](../README.zh.md)

在 Linux 或 macOS 上准备 Git、xmake 3.0+ 和 C++23 编译器及标准库。以下命令在项目根目录执行。[构建文件](../../xmake.lua)通过 [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake) 引入 PACE 1.4.1。PACEND 使用 Glaze 9.1.0 解析 TOML 和 JSON。

## 选择产物

`integrated` 生成 `pacend`。`full` 与 `minimal` 生成 `paced`，xmake 的构建目标名仍为 `pacend`。集成发行包要求启用 Nginx 兼容模式和 LuaJIT。原生编译 LuaJIT 还需要 Make 和 C 编译器。

| `--gateway_profile` | 配置入口 | 协议 |
|---|---|---|
| `integrated`（默认） | Nginx 和 TOML，可选 Nginx 命令行 | HTTP/1.1、HTTP/2、HTTP/3、TLS、DNS |
| `minimal` | 仅 TOML，源站用数字地址 | HTTP/1.1 |
| `full` | 仅 TOML | HTTP/1.1、HTTP/2、HTTP/3、TLS、DNS |

```sh
xmake f -c -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend --features
```

`xmake f` 的 `-c` 会清除缓存设置，请重新传入所需选项。旧工作区可先运行 `xmake repo -u tab-repo`，重新配置，再用 `xmake build -r pacend` 完整编译。使用 `pace_proxy` 作为对照时也要重新构建它。

## 集成版选项

| 选项 | 作用 |
|---|---|
| `--nginx_compat=y` | 编译主进程与兼容命令行，在产物旁建立 `nginx -> pacend`。默认关闭。 |
| `--lua=n` | 关闭 LuaJIT 和脚本处理，仍需 PCRE2 与 zlib。 |
| `--mimalloc=n` | 在 Linux release 构建中禁用 mimalloc 3.7.2。 |

启用 mimalloc 时，PACEND 默认对本进程禁用透明大页，将回收延迟设为 25 ms。该值不能保证空闲内存何时归还系统。需要对照分配器默认行为时，在启动前设置 `MIMALLOC_ALLOW_THP=2 MIMALLOC_PURGE_DELAY=1000`。[实测数据](../../benchmarks/allocator.md)

Linux release 默认关闭 PGO 和 LTO。Linux Clang 可分两次构建，分别使用 `--pgo_generate=DIR` 和 `--pgo_use=FILE.profdata`，两个阶段都会启用 ThinLTO。macOS release 默认启用 LTO。[采样步骤](../../benchmarks/speed.md)

## 预编译包的运行要求

Linux 的两个架构都在固定的 manylinux 2.28 环境中使用 GCC Toolset 14 构建。发行检查限制二进制需要的符号版本，glibc 最高为 `GLIBC_2.28`，libstdc++ 最高为 `GLIBCXX_3.4.25` 和 `CXXABI_1.3.11`。部署前检查包内 `manifest.json` 的动态库清单和实际符号需求。仅安装 musl 的系统不能直接运行这些包。

macOS 的 `integrated` 与 `full` 以 12.0 为最低部署目标，PACE 校验证书链时调用系统的 `SecTrustCopyCertificateChain`。`minimal` 不启用 TLS，目标为 11.0。部署目标表示构建时使用的系统接口范围，并不代表在每个旧系统上都运行过测试。

在目标架构的 Linux 或 macOS 上执行下列命令可复现集成版构建。Linux 需要 Docker，macOS 需要 Xcode 和 xmake。脚本会隔离构建目录，避免复用按更新系统编译的库。普通本地构建沿用开发环境设置，运行库要求可能不同。

```sh
scripts/build_release.sh integrated build/release-bin
python3 scripts/package_gateway.py build/release-bin/pacend --check-runtime integrated
python3 scripts/package_gateway.py build/release-bin/pacend --profile integrated
```

## 独立网关归档

每个版本使用一个新目录。脚本会链接已安装的 PACE、打包、核对 SHA-256 校验文件并运行解压后的程序。

```sh
scripts/check_gateway_standalone.sh minimal build-minimal
scripts/check_gateway_bundle.sh "$(find build-minimal/build -type f -name paced)" build/distributions \
    --crypto none --expect-features http1
scripts/check_gateway_standalone.sh full build-full
scripts/check_gateway_bundle.sh "$(find build-full/build -type f -name paced)" build/distributions \
    --crypto openssl --tls --http2 --http3 --expect-features http1,tls,http2,http3,dns
```

打包任一发行版本可用 `python3 scripts/package_gateway.py PATH_TO_BINARY`。`manifest.json` 列出运行库、最低 macOS 版本或 Linux 符号版本。[更多协议测试](../contributing/README.zh.md)
