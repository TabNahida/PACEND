<!-- source-hash: 3f6e574e8f53 -->

# PACEND 与 PACED 文档

[English](README.md) · [项目主页](../README.zh.md)

本项目提供两个 Web 服务器，底层共用同一个 HTTP 引擎 [PACE](https://pace.tab.homes/zh/)。**PACEND** 读取 Nginx 配置文件，还能运行 Lua 脚本。**PACED** 是用 TOML 配置的独立网关。选哪个，主要看你想写哪种配置。

| | [PACEND](pacend/README.zh.md) | [PACED](paced/README.zh.md) |
|---|---|---|
| 配置格式 | `nginx.conf`，也支持 TOML | TOML |
| 适合场景 | 迁移已有的 Nginx 站点，运行 Lua 脚本 | 新建站点或代理，接入 Prometheus，在 Windows 上使用 |
| 系统 | Linux、macOS、FreeBSD | Linux、macOS、FreeBSD、Windows |

## 从这里开始

1. [安装](install.zh.md)其中一个程序，运行自带的示例。
2. 跟着做两节短课。每节只改一处配置，看它带来什么变化，再故意弄坏一次，学会怎么排查。
    - PACEND · 先[启动站点，修改路由](tutorial/01-first-site.zh.md)，再[追踪反向代理](tutorial/02-proxy.zh.md)
    - PACED · 先[启动站点，验证 Host 匹配](tutorial/03-gateway.zh.md)，再[配置代理，排查 502](../gateway/tutorial.zh.md)

## 按任务查找

| 我想… | PACEND | PACED |
|---|---|---|
| 迁移现有服务 | [从 Nginx 迁移](migration/nginx.zh.md) | [从 PACE 自带的 paced 1.4.1 迁移](../gateway/MIGRATION.zh.md) |
| 托管文件 | [静态文件与 FastCGI](guides/files.zh.md) | [第一个 TOML 站点](tutorial/03-gateway.zh.md) |
| 启用 HTTPS 和 HTTP/3 | [TLS 与 HTTP/3](guides/tls.zh.md) | [TLS 配置](../gateway/README.zh.md) |
| 用代码处理请求 | [Lua 脚本](guides/lua.zh.md) | 不支持 |
| 收集指标和日志 | [运行与重载](guides/operations.zh.md) | [指标与日志](../gateway/observability.zh.md) |
| 用 systemd 管理 | [systemd 服务](../gateway/deploy.zh.md) | [systemd 服务](../gateway/deploy.zh.md) |
| 查某个配置项 | [Nginx 指令](reference/nginx.zh.md) · [代理与缓存](reference/proxy.zh.md) | [TOML 配置参考](../gateway/README.zh.md) |

遇到问题先看[故障排查](diagnostics.zh.md)。两个程序的命令行选项都在[这一页](reference/cli.zh.md)。

## 参与开发

[从源码构建](reference/build.zh.md) · [架构](explanation/architecture.zh.md) · [性能](performance.zh.md) · [测试与贡献](contributing.zh.md)
