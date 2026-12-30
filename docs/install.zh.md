<!-- source-hash: cdc7dea62c36 -->

# 安装 PACEND 或 PACED

[English](install.md) · [文档目录](README.zh.md)

每个版本都包含两个程序。先想好要用哪种配置格式，再下载对应的一个压缩包。包里是可以直接运行的程序和示例配置，没有安装步骤。

## 选择压缩包

| 压缩包 | 程序 | 什么时候选它 |
|---|---|---|
| `pacend-…-integrated` | `pacend` | 已经有 `nginx.conf`，需要 Lua 脚本，或者想沿用 Nginx 的服务控制命令。它也能读取 TOML。 |
| `paced-…-full` | `paced` | 想用 TOML 配置网关，并且需要 HTTPS、HTTP/2、HTTP/3，或者源站要写域名。 |
| `paced-…-minimal` | `paced` | 想要体积最小的 TOML 网关。它只支持明文 HTTP/1.1，源站必须写 IP 地址。 |

在 `full` 和 `minimal` 之间拿不准时，选 `full`。两者读取同样的 TOML 文件，以后更换也不用改配置。

## 确认平台

| 系统 | 架构 | 可用的压缩包 | 要求 |
|---|---|---|---|
| Linux | x86_64、arm64 | 三种都有 | glibc 2.17 或更高版本。Alpine 这类只有 musl 的系统无法运行。 |
| macOS | x86_64、arm64 | 三种都有 | `integrated` 和 `full` 需要 macOS 12，`minimal` 需要 macOS 11 |
| FreeBSD | x86_64 | 三种都有 | 在 14.5 上构建和测试 |
| Windows | x86_64 | `full` 和 `minimal` | PACEND 依赖 POSIX 进程和文件接口，暂不提供 Windows 版。 |

macOS 一栏写的是构建目标，表示程序需要哪一版系统接口，并不代表每个旧版本都测试过。

## 下载并校验

在 [v0.1.0-alpha.3 发布页](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.3)下载压缩包，以及同名的 `.sha256` 文件。先校验再解压，把命令里的 `NAME` 换成实际文件名。

**Linux 和 FreeBSD**

```sh
sha256sum -c NAME.tar.gz.sha256
tar xzf NAME.tar.gz
```

**macOS**

```sh
shasum -a 256 -c NAME.tar.gz.sha256
tar xzf NAME.tar.gz
```

**Windows PowerShell**

```powershell
(Get-FileHash NAME.zip -Algorithm SHA256).Hash
Get-Content NAME.zip.sha256
Expand-Archive NAME.zip -DestinationPath .
```

Windows 上需要自己比对两个哈希值，大小写不影响结果。其他系统上，第一条命令应当输出 `OK`。

## 运行示例

进入解压后的目录，启动对应程序的示例。两个示例都监听 `127.0.0.1:8080`，一次只能运行一个。

**PACEND**

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

**PACED**

```sh
./paced check -c static.toml
./paced run -c static.toml
```

Windows 上把 `./paced` 写成 `.\paced.exe`。用浏览器打开 `http://127.0.0.1:8080/` 就能看到页面，看完后在终端按 Ctrl+C 停止。

想知道刚才启动的服务是怎么配置的，接着看 [PACEND 第一课](tutorial/01-first-site.zh.md)或 [PACED 第一课](tutorial/03-gateway.zh.md)。

## 版本差异与 Windows worker 限制

从 Alpha 3 起，Windows 版 PACED 支持多个 TCP worker。

| | PACE 版本 | Windows 上的 TCP worker |
|---|---|---|
| v0.1.0-alpha.2 安装包 | 1.4.1 | 只能用 `workers = 1`，也就是默认值 |
| v0.1.0-alpha.3 安装包 | 1.5.0-alpha.1 | 可以用多个。由首个 worker 接受连接，读取数据之前可以转交给负载较轻的 worker。 |

两个版本在 Windows 上都由首个 worker 处理 HTTP/3，进展见 [PACE #154](https://github.com/TabNahida/PACE/issues/154)。只能用 `workers = 1` 的限制仅针对 Windows。

想查看手上的程序是哪个版本，运行 `./pacend -v` 或 `./paced --features`。后者输出的 `pace_version` 就是 PACE 版本。

**从 Alpha 2 升级 PACEND** 时，请先用 `./nginx -t` 重新校验 Nginx 配置，核对新增的[兼容级别](reference/nginx.zh.md#兼容级别)。TOML 配置不受影响。
