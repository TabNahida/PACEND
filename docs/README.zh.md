<!-- source-hash: 32504d1c55e7 -->

# PACEND 与 PACED 文档

[English](README.md) · [项目主页](../README.zh.md) · [下载安装包](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2)

按已有配置选择程序。两者都使用 [PACE](https://pace.tab.homes/zh/) 的 HTTP 协议栈，可以独立安装。

| | [PACEND · Nginx 兼容服务器](pacend/README.zh.md) | [PACED · TOML 网关](paced/README.zh.md) |
|---|---|---|
| 适合场景 | 已有 `nginx.conf`、LuaJIT 脚本或 Nginx 服务控制命令 | 用 TOML 配置站点、代理或带 Prometheus 指标的网关 |
| 安装包 | `pacend-…-integrated` | `paced-…-full` 或 `paced-…-minimal` |
| 校验示例 | `./pacend -t -c conf/nginx.conf` | `./paced check -c static.toml` |
| 平台 | Linux、macOS、FreeBSD | Linux、macOS、FreeBSD、Windows x64 |
| 第一课 | [启动站点，修改路由](tutorial/01-first-site.zh.md) | [启动站点，验证 Host 匹配](tutorial/03-gateway.zh.md) |
| 第二课 | [追踪转发前后的路径变化](tutorial/02-proxy.zh.md) | [配置代理，排查 502](../gateway/tutorial.zh.md) |

已有 PACEND 时，可用 `./pacend check` 和 `./pacend run` 跟做 PACED 教程。两者共用同一份 TOML。两个示例站点都监听 `127.0.0.1:8080`，切换前请先停止当前服务。

## 按任务查找

| 任务 | PACEND | PACED |
|---|---|---|
| 迁移现有服务 | [从 Nginx 迁移](migration/nginx.zh.md) | [从 PACE 自带的 paced 迁移](../gateway/MIGRATION.zh.md) |
| 查配置项 | [Nginx 指令](reference/nginx.zh.md) · [代理与缓存](reference/proxy.zh.md) | [TOML 字段、限制与指标](../gateway/README.zh.md) |
| 运行站点 | [静态文件与 FastCGI](guides/files.zh.md) · [TLS 与 HTTP/3](guides/tls.zh.md) · [Lua](guides/lua.zh.md) | [静态站点](tutorial/03-gateway.zh.md) · [代理与监控](../gateway/tutorial.zh.md) |

## 通用资料

- [构建选项与平台要求](reference/build.zh.md) · [命令行与路径解析](reference/cli.zh.md)
- [日志、指标与信号](guides/operations.zh.md) · [故障排查](diagnostics/README.zh.md)
- [架构](explanation/architecture.zh.md) · [性能实测](performance/README.zh.md) · [测试与贡献](contributing/README.zh.md)
