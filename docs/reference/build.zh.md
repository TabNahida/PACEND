<!-- source-hash: c6d475b78818 -->

# 从源码构建

[English](build.md) · [文档首页](../README.zh.md)

大多数情况下，直接使用[发布的安装包](../install.zh.md)就可以。如果你想用上次发布之后的改动、调整构建选项，或者让 PACEND 使用发行版的路径，再从源码构建。

## 准备工具

- Git，以及 [xmake](https://xmake.io) 3.0 或更新版本
- 支持 C++23 的编译器和标准库。macOS 上使用 Xcode，Windows 上使用 Visual Studio 的 x64 工具。
- 构建 PACEND 还需要 Make 和 C 编译器，因为会一起构建 LuaJIT

其他库由 xmake 下载。HTTP 库 PACE 来自 [repo-xmake](https://github.com/TabNahida/repo-xmake)，版本是 1.5.0-alpha.1。

## 选择构建类型

构建类型决定生成哪个程序。无论选哪种，xmake 的目标名都是 `pacend`。

| 类型 | 程序 | 配置格式 | 功能 |
|---|---|---|---|
| `integrated` | `pacend` | Nginx 和 TOML | HTTP/1.1、HTTP/2、HTTP/3、TLS、DNS、Lua |
| `full` | `paced` | TOML | HTTP/1.1、HTTP/2、HTTP/3、TLS、DNS |
| `minimal` | `paced` | TOML | 明文 HTTP/1.1，源站只能写数字地址 |

Linux、macOS 和 FreeBSD 默认构建 `integrated`。Windows 默认构建 `full`，不支持 `integrated`。

## 构建 PACEND

在仓库根目录执行。

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

配置文件要写完整路径，因为 `xmake run` 会在另一个目录中启动程序。

## 构建 PACED

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

想要更小的程序，就把 `full` 换成 `minimal`。在 Windows 上，请在 *x64 Native Tools* 命令提示符中执行同样的命令，并把 `$PWD` 换成完整路径。

更换构建类型或选项时，给 `xmake f` 加上 `-c` 清除旧设置，并重新写上所有需要的选项。如果 xmake 找不到对应版本的 PACE，用 `xmake repo -u tab-repo` 更新软件包列表。

## 选项

| 选项 | 作用 |
|---|---|
| `--nginx_compat=y` | 加入[服务模式](../pacend/README.zh.md)，并在 `pacend` 旁边创建 `nginx` 链接。默认关闭。 |
| `--nginx_prefix` 等 | 服务模式的内置路径，见[迁移指南](../migration/nginx.zh.md) |
| `--lua=n` | 不包含 Lua |
| `--mimalloc=n` | 使用系统的内存分配器。Linux 发布构建默认使用 mimalloc。 |
| `--pgo_generate=DIR`、`--pgo_use=FILE` | 在 Linux 上用 Clang 做配置文件引导优化，见[操作步骤](../../benchmarks/speed.md) |

macOS 的发布构建默认开启链接时优化。Linux 上只有配合上面的优化选项时才会使用。

使用 mimalloc 时，PACEND 会为自己的进程关闭透明大页，并在大约 25 毫秒后归还不用的内存，这样可以减少内存占用。想和分配器自身的默认设置比较时，在启动前设置 `MIMALLOC_ALLOW_THP=2 MIMALLOC_PURGE_DELAY=1000`。两者的差别见[测试数据](../../benchmarks/allocator.md)。

## FreeBSD

先安装工具，再使用发布脚本。

```sh
pkg install bash git python3 pkgconf gmake cmake ninja curl unzip gsed perl5
bash scripts/build_release.sh integrated build/release-bin
```

另外还需要安装 xmake。

## 构建发布用的安装包

安装包要能在较旧的系统上运行，所以发布脚本使用固定版本的编译器，在 Linux 上还会使用旧版 glibc。

```sh
scripts/build_release.sh integrated build/release-bin
python3 scripts/package_gateway.py build/release-bin/pacend --check-runtime integrated
python3 scripts/package_gateway.py build/release-bin/pacend --profile integrated
```

- 要在目标架构的机器上构建。已发布的安装包使用 xmake 3.1.2。
- 在 Linux 上，脚本会把编译器下载到临时目录并核对校验和。生成的程序需要 glibc 2.17，并已包含 C++ 运行库。构建机器需要 build-essential、linux-libc-dev、git、curl、bzip2、unzip、Perl、CMake 和 Ninja。
- 在 macOS 上，`integrated` 和 `full` 的最低版本是 12.0，`minimal` 是 11.0。
- 如果程序需要的系统库比预期的新，`--check-runtime` 会失败。实际要求记录在每个安装包的 `manifest.json` 中。

想按用户实际拿到的样子测试 PACED 的两种构建，可以基于已安装的 PACE 构建，再打包并运行其中的程序。

```sh
scripts/check_gateway_standalone.sh minimal build-minimal
scripts/check_gateway_bundle.sh "$(find build-minimal/build -type f -name paced)" build/distributions \
    --crypto none --expect-features http1
scripts/check_gateway_standalone.sh full build-full
scripts/check_gateway_bundle.sh "$(find build-full/build -type f -name paced)" build/distributions \
    --crypto openssl --tls --http2 --http3 --expect-features http1,tls,http2,http3,dns
```

## 测试过的系统

[持续集成](../../.github/workflows/gateway.yml)会在 Linux 和 macOS 的 x86_64 与 arm64，以及 FreeBSD 14.5 的 x86_64 上构建并测试全部三种类型。Windows x64 上测试 `full` 和 `minimal`。

Linux 构建还在 CentOS 7.9 及其原装的 3.10 内核上测试过。静态文件、Lua、代理、TLS、HTTP/2、HTTP/3 和 TOML 都能工作，[适配 systemd 219 的服务](../../gateway/deploy.zh.md)也正常。使用两个 HTTP/3 worker 时，这个内核会提示 eBPF 属于技术预览功能，正式使用前请在自己的环境中测试。
