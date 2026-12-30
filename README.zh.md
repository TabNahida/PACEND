<!-- source-hash: e1d520f37519 -->

<p align="center"><img src="docs/assets/pacend.svg" width="100%" alt="PACEND · HTTP/1.1 · HTTP/2 · HTTP/3"></p>

[English](README.md) · [在线文档](https://pacend.tab.homes/zh/) · [下载](docs/install.zh.md)

这个仓库包含两个用 C++23 编写的 Web 服务器。它们都能提供静态文件和反向代理，支持 HTTP/1.1、HTTP/2 和 HTTP/3，底层使用 [PACE](https://pace.tab.homes/) 库。两者的区别在于配置方式。

| | PACEND | PACED |
|---|---|---|
| 配置 | 现有的 `nginx.conf`，或 TOML | TOML |
| 其他特点 | LuaJIT 脚本、FastCGI、不停机重载 | 程序更小，也支持 Windows |
| 运行平台 | Linux、macOS、FreeBSD | Linux、macOS、FreeBSD、Windows |

PACEND 支持[一部分 Nginx 指令](docs/reference/nginx.zh.md)，无需安装 Nginx。从预发布版 v0.1.0-alpha.3 起，遇到 `sendfile on` 这类无法执行的设置时，`-t` 和启动默认都会报错。使用 `--compat-level tuning` 前请先核对[兼容级别](docs/reference/nginx.zh.md#兼容级别)。未知指令在任何级别下都会报错。

## 快速开始

[下载并解压安装包](docs/install.zh.md)，在解压后的目录中运行自带的站点。

```sh
./pacend -c conf/nginx.conf
```

如果下载的是 PACED，执行这一条。

```sh
./paced run -c static.toml
```

打开 <http://127.0.0.1:8080/> 查看，按 Ctrl+C 停止。也可以[从源码构建](docs/reference/build.zh.md)。

## 文档

| 我想 | 从这里开始 |
|---|---|
| 逐步学习 PACEND | [启动站点](docs/tutorial/01-first-site.zh.md)，然后[追踪代理](docs/tutorial/02-proxy.zh.md) |
| 逐步学习 PACED | [启动站点](docs/tutorial/03-gateway.zh.md)，然后[排查 502](gateway/tutorial.zh.md) |
| 替换 Nginx | [迁移指南](docs/migration/nginx.zh.md) |
| 查配置 | [Nginx 指令](docs/reference/nginx.zh.md) · [TOML 配置项](gateway/README.zh.md) · [命令行](docs/reference/cli.zh.md) |
| 启用 HTTPS 或编写 Lua | [TLS 与 HTTP/3](docs/guides/tls.zh.md) · [Lua](docs/guides/lua.zh.md) |
| 用于生产环境 | [运维](docs/guides/operations.zh.md) · [systemd](gateway/deploy.zh.md) · [故障排查](docs/diagnostics.zh.md) |
| 查看测试数据 | [性能](docs/performance.zh.md) |
| 参与开发 | [测试与文档](docs/contributing.zh.md) · [工作方式](docs/explanation/architecture.zh.md) |

本项目使用 [MIT 许可证](LICENSE)。安装包附带[第三方声明](gateway/licenses/)。
