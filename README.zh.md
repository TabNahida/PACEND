<!-- source-hash: d325547ac2d5 -->

<p align="center"><img src="docs/assets/pacend.svg" width="100%" alt="PACEND · HTTP/1.1 · HTTP/2 · HTTP/3"></p>

[English](README.md) · [在线文档](https://pacend.tab.homes/zh/) · [仓库内文档](docs/README.zh.md) · [Nginx 兼容范围](docs/reference/nginx.zh.md) · [性能实测](docs/performance/README.zh.md)

本项目提供两个可独立安装的 C++23 程序，共用 [PACE](https://pace.tab.homes/zh/) 的 HTTP 协议栈、TLS、路由与反向代理。

- **[PACEND · Nginx 兼容服务器](https://pacend.tab.homes/zh/pacend/)** 直接读取 `nginx.conf`，可托管静态站点、转发请求或运行 LuaJIT 脚本，也能读取 TOML。无需安装 Nginx。
- **[PACED · 独立 TOML 网关](https://pacend.tab.homes/zh/paced/)** 用 `paced` 命令运行 TOML 站点和代理，支持 Prometheus 指标与 JSONL 日志。可选 full 或 minimal。

## 下载预发布版

[v0.1.0-alpha.2](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2) 为 Linux 和 macOS（`x86_64`、`arm64`）以及 FreeBSD 14.5（amd64）分别提供 PACEND 和 PACED 安装包。Linux 需要 glibc 2.17 或更高版本。macOS 上，集成版与完整版的部署目标为 12.0，精简版为 11.0。详见[平台范围](docs/reference/build.zh.md#平台范围)。

**Windows x64 只提供 PACED。** v0.1.0-alpha.2 的两个 ZIP 使用 PACE 1.4.1，均只支持 `workers = 1`（默认值）。当前 `main` 使用 PACE 1.5.0-alpha.1，已支持 Windows TCP 多 worker，HTTP/3 自动模式仍由首个 worker 处理。详见 [PACE #154](https://github.com/TabNahida/PACE/issues/154)。

下载压缩包和同名的 `.sha256` 文件。解压前，macOS 用 `shasum -a 256 -c 文件名.tar.gz.sha256` 校验，Linux 和 FreeBSD 用 `sha256sum -c 文件名.tar.gz.sha256` 校验，Windows 在 PowerShell 中用 `(Get-FileHash 文件名.zip -Algorithm SHA256).Hash` 与校验值比对。

| 压缩包 | 程序 | 用途 |
|---|---|---|
| `pacend-…-integrated` | `pacend` | Nginx 配置、LuaJIT、TOML。附 `nginx` 和 `openresty` 入口。 |
| `paced-…-full` | `paced` | 独立 TOML 网关，支持 TLS、DNS、HTTP/2 和 HTTP/3。 |
| `paced-…-minimal` | `paced` | 独立 TOML 网关，仅明文 HTTP/1.1，源站使用数字地址。 |

解压后进入对应目录。集成版运行 `./pacend -t -c conf/nginx.conf`，再运行 `./pacend -c conf/nginx.conf`。独立版运行 `./paced check -c static.toml`，再运行 `./paced run -c static.toml`。两个示例默认都监听 `127.0.0.1:8080`，请分开启动。

## 从源码运行 PACEND

在源码根目录执行以下命令。需要 Git、xmake 3.0+ 和支持 C++23 的编译器及标准库。最后一条命令会在前台运行。

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

打开[首页](http://127.0.0.1:8080/)，或在另一个终端验证。第一条请求应返回 `ok`，第二条应返回含 PACEND、PACE 版本和 worker 数量的 JSON。回到服务终端按 Ctrl+C，等待在途请求结束。

```sh
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

[示例配置](conf/nginx.conf)只监听回环地址。[跟着入门教程](docs/tutorial/01-first-site.zh.md)修改路由，学习定位校验失败的原因。

## 从源码运行 PACED

在仓库根目录选择 `full` 或 `minimal`。两种构建都生成 `paced`，xmake 目标名保持 `pacend`。以下为 Unix 示例，Windows 见 [MSVC 构建步骤](docs/paced/README.zh.md)。

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

访问 [http://127.0.0.1:8080/](http://127.0.0.1:8080/) 查看静态页面。接着[验证 Host 匹配](docs/tutorial/03-gateway.zh.md)，再[添加代理并排查源站故障](gateway/tutorial.zh.md)。

## 选择启动方式

| 现有配置 | 校验 | 启动 | 说明 |
|---|---|---|---|
| `nginx.conf`，前台运行 | `pacend -t -c FILE` | `pacend -c FILE` | [路由与限制](docs/reference/nginx.zh.md) |
| 原有 Nginx 服务 | `nginx -t` | `nginx` | [前缀、重载与回滚](docs/migration/nginx.zh.md) |
| PACED 独立版 | `paced check -c FILE` | `paced run -c FILE` | [TOML 配置](gateway/README.zh.md) |
| PACEND 集成版的 TOML 模式 | `pacend check -c FILE` | `pacend run -c FILE` | [迁移指南](gateway/MIGRATION.zh.md) |

表中的 `nginx` 指 `--nginx_compat=y` 在**构建目录**生成的软链接。构建不会改动系统服务。切换前请先核对[指令和模块依赖](docs/reference/nginx.zh.md)。单独打包的 `minimal` 和 `full` 版本只接受 TOML。

## 接下来可以做什么

| 任务 | 从这里开始 |
|---|---|
| 看清反代前后的请求 | [双监听、路径替换和请求头](docs/tutorial/02-proxy.zh.md) |
| 启用 HTTPS 和 QUIC | [证书、ALPN 和 Alt-Svc](docs/guides/tls.zh.md) |
| 迁移 OpenResty 脚本 | [LuaJIT、`ngx.req` 与 JSON](docs/guides/lua.zh.md) |
| 运维 TOML 网关 | [启动带监控的站点](gateway/tutorial.zh.md) · [字段参考](gateway/README.zh.md) |
| 复现实测结果 | [单 worker 开销、并发与原始数据](docs/performance/README.zh.md) |

## 参与开发

[构建选项](docs/reference/build.zh.md) · [测试与文档](docs/contributing/README.zh.md) · [PACEND 如何使用 PACE](docs/explanation/architecture.zh.md)

PACEND 采用 [MIT 许可证](LICENSE)。网关发行包附带[第三方组件许可声明](gateway/licenses/)。
