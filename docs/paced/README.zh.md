<!-- source-hash: 67e88aee5cee -->

# PACED · 独立 TOML 网关

[English](README.md) · [文档目录](../README.zh.md)

PACED 是 Web 服务器和反向代理，使用 TOML 配置。Alpha 3 之后的 `main` 分支可以[把站点拆到多个文件](../../gateway/README.zh.md#把站点拆到多个文件)。一个站点只需要监听地址、主机名和一条路由。下面是一份完整配置，作用是托管 `public` 目录。

```toml
listen = "127.0.0.1:8080"

[[site]]
hosts = ["localhost"]

[[site.files]]
prefix = "/"
directory = "public"
```

在此基础上，可以继续添加带多个源站的代理路由、HTTPS、Prometheus 指标和 JSON 访问日志。配置项写错名字时，校验会直接报错。

## 上手步骤

1. [安装 `full` 或 `minimal`](../install.zh.md)。需要 HTTPS、HTTP/2、HTTP/3，或者源站要写域名时，选 `full`。
2. [启动站点，验证 Host 匹配](../tutorial/03-gateway.zh.md)，弄清请求是怎么选中站点的。
3. [配置代理，排查 502](../../gateway/tutorial.zh.md)，看看源站停掉以后网关会报告什么。

想确认手上是哪种构建，运行 `./paced --features`。`full` 会列出 `tls`、`http2`、`http3` 和 `dns`，`minimal` 只有 `http1`。

## 接下来看什么

- **编写配置** · [TOML 配置参考](../../gateway/README.zh.md)列出了每个配置项的默认值和取值范围。
- **接入监控** · [指标与日志](../../gateway/observability.zh.md)解释了各个 Prometheus 指标和日志字段。
- **作为服务运行** · 使用 [systemd 服务文件](../../gateway/deploy.zh.md)，再了解怎么[重载证书和平稳停机](../guides/operations.zh.md)。
- **从 PACE 迁移** · 见[从 paced 1.4.1 迁移](../../gateway/MIGRATION.zh.md)，TOML 格式没有变化。
