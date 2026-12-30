<!-- source-hash: 8b5555087b73 -->

# 构建选项与依赖

[English](build.md) · [文档目录](../README.zh.md)

准备 Git、xmake 3.0+ 和 C++23 编译器及标准库。以下命令在项目根目录执行。[构建文件](../../xmake.lua)通过 [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake) 引入 PACE 1.5.0-alpha.1。PACEND 使用 Glaze 9.1.0 解析 TOML 和 JSON。

## 平台范围

[CI](../../.github/workflows/gateway.yml) 为 Linux、macOS（x86_64 和 arm64）以及 FreeBSD 14.5（amd64）构建三个版本。Windows x64 仅构建两个独立版。[v0.1.0-alpha.2](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2) 提供全部 17 个安装包。

FreeBSD 复用 [PACE](https://github.com/TabNahida/PACE/blob/v1.5.0-alpha.1/docs/reference/platform-support.zh.md) 的 kqueue 后端，用 GNU Make 构建 LuaJIT。安装 `bash git python3 pkgconf gmake cmake ninja curl unzip gsed perl5` 和 xmake。运行 `bash scripts/build_release.sh integrated build/release-bin` 构建集成版。FreeBSD 使用 tar.gz 归档，不附带 systemd 单元。

Windows 复用 PACE 的原生套接字和控制台事件。在 x64 MSVC 开发者终端依次运行 `xmake f -y -m release --gateway_profile=full` 和 `xmake -y`。只需 HTTP/1.1 时把 `full` 改为 `minimal`。Windows 默认构建 full。源码版支持多个 TCP worker，HTTP/3 自动模式只用首个 worker。已发布的 v0.1.0-alpha.2 ZIP 仍使用 PACE 1.4.1，Windows 只能用 `workers = 1`。解压 ZIP 后，执行 `.\paced.exe check -c static.toml` 和 `.\paced.exe run -c static.toml`，用 Ctrl+C 停机。集成版仍依赖 POSIX 进程和文件接口。

## 选择产物

`integrated` 生成 `pacend`。`full` 与 `minimal` 生成 `paced`，xmake 的构建目标名仍为 `pacend`。集成发行包要求启用 Nginx 兼容模式和 LuaJIT。原生编译 LuaJIT 还需要 Make 和 C 编译器。

| `--gateway_profile` | 配置入口 | 协议 |
|---|---|---|
| `integrated`（Unix 默认） | Nginx 和 TOML，可选 Nginx 命令行 | HTTP/1.1、HTTP/2、HTTP/3、TLS、DNS |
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

`v0.1.0-alpha.2` 的 Linux 发行脚本使用 GCC 14.4 和 glibc 2.17 的头文件与库，静态链接 libstdc++ 和 libgcc。发行检查会拒绝引用更高版本 glibc 符号或动态依赖这两个编译器运行库的程序。已发布的 `v0.1.0-alpha` 下载包仍面向 glibc 2.28。实际符号版本和动态库见包内 `manifest.json`。仅安装 musl 的系统不能直接运行这些包。

在 CentOS 7.9 x86_64（内核 `3.10.0-1160.el7.x86_64`）上，PACEND 的静态文件、Lua、反向代理、TLS、HTTP/2、HTTP/3 和 TOML 站点均通过请求测试。测试在 KVM 中启动该内核和 CentOS 7 用户态。使用 systemd 219 时，Linux 集成包的 `pacend-el7.service` 已通过普通账户启动、健康检查和停机测试。详见[服务配置](../../gateway/README.zh.md)。启用两个 QUIC worker 时，内核提示 eBPF 属于技术预览。部署前请按实际内核和 worker 配置复测。

macOS 的 `integrated` 与 `full` 以 12.0 为最低部署目标，PACE 校验证书链时调用系统的 `SecTrustCopyCertificateChain`。`minimal` 不启用 TLS，目标为 11.0。部署目标表示构建时使用的系统接口范围，并不代表在每个旧系统上都运行过测试。

在目标架构上用 xmake 3.1.2 执行以下命令。Linux 构建机可用新版 Debian 或 Ubuntu，需安装 build-essential、linux-libc-dev、git、curl、bzip2、unzip、Perl、CMake 和 Ninja。脚本下载并校验 micromamba，在临时目录安装 conda-forge 编译器和目标系统库，使用宿主机的 Linux UAPI 头文件，并在临时 sysroot 中为 PACE 补齐 `getrandom` 调用入口。macOS 需要 Xcode。普通开发构建沿用本地工具链设置，运行库要求可能不同。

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
