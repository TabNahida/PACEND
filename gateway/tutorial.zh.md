<!-- source-hash: 014ff97c7af7 -->

# 静态站点、代理和指标

[English](tutorial.md) · [网关手册](README.zh.md)

把下面的内容保存为 `example.toml`。在同一目录创建 `public/index.html`，在 9001 端口运行 HTTP 源站。

```toml
listen = "127.0.0.1:8080"
workers = 1
drain_timeout_ms = 5000

[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"

[[site]]
hosts = ["localhost"]

[[site.files]]
prefix = "/"
directory = "public"

[[site.proxy]]
prefix = "/api"
strip_prefix = true
upstreams = ["http://127.0.0.1:9001"]
```

```sh
./pacend check -c example.toml
./pacend run -c example.toml
```

在另一个终端验证服务。

```sh
curl http://localhost:8080/
curl http://localhost:8080/api/index.html
curl http://127.0.0.1:9090/healthz
curl http://127.0.0.1:9090/metrics
```
