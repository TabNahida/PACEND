<!-- source-hash: 499f94786fab -->

# PACEND 文档

[English](README.md) · [项目首页](../README.zh.md)

先确认手里的配置格式。集成版能读取 Nginx 配置和 TOML，独立网关只读取 TOML。[命令行参考](reference/cli.zh.md)说明了可执行文件名和子命令如何选择解析器。

## 跟着示例动手

| 教程 | 验证目标 |
|---|---|
| [01 · 启动本地站点](tutorial/01-first-site.zh.md) | 静态页面、健康检查和 JSON 状态 |
| [02 · 跟踪代理请求](tutorial/02-proxy.zh.md) | 路径替换、查询参数和 `map` |
| [03 · 运行 TOML 网关](tutorial/03-gateway.zh.md) | 静态站点、真实源站和独立监控端口 |

## 按任务查找

| 目标 | 相关文档 |
|---|---|
| 保留原有服务布局 | [从 Nginx 迁移](migration/nginx.zh.md) · [从 paced 迁移](../gateway/MIGRATION.zh.md) |
| 部署站点 | [静态文件与 FastCGI](guides/files.zh.md) · [TLS 与 HTTP/3](guides/tls.zh.md) · [Lua](guides/lua.zh.md) |
| 运维运行中的服务 | [日志、指标与信号](guides/operations.zh.md) · [故障排查](diagnostics/README.zh.md) |
| 查选项和配置项 | [构建](reference/build.zh.md) · [命令行](reference/cli.zh.md) · [Nginx](reference/nginx.zh.md) · [TOML](../gateway/README.zh.md) |
| 理解运行开销 | [架构](explanation/architecture.zh.md) · [缓冲与缓存](reference/proxy.zh.md) · [性能](performance/README.zh.md) |
| 参与开发 | [运行测试、编写双语文档](contributing/README.zh.md) |

除非特别说明，命令都在项目根目录运行。多个示例会复用回环端口，开始下一节前请先停止上一个服务。
