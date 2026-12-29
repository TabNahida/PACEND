<!-- source-hash: 99ef19e3d4d6 -->

# 03 · 运行 TOML 网关

[English](03-gateway.md) · [文档目录](../README.zh.md)

集成版和两种独立网关都可以完成本节。以下命令从源码根目录执行。如果使用解压后的发行包，把 `xmake run pacend` 换成 集成版的 `./pacend` 或独立版的 `./paced`，并去掉示例路径里的 `gateway/`。

## 运行示例站点

```sh
xmake run pacend --features
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

访问 `http://127.0.0.1:8080/`。页面来自 [static.toml](../../gateway/static.toml) 同目录下的 `public/index.html`。使用列表外的 Host 会得到 404。继续前先停止这个站点。

## 加入源站与指标

准备一个空目录，把以下内容保存为其中的 `example.toml`。随后在该目录创建本地页面和源站页面，再启动源站。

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
mkdir public origin
printf 'local\n' > public/index.html
printf 'upstream\n' > origin/index.html
python3 -m http.server 9001 --bind 127.0.0.1 --directory origin
```

在项目根目录的另一个终端，用 `example.toml` 的绝对路径执行校验和启动命令。

```sh
config=/absolute/path/to/example.toml
xmake run pacend check -c "$config"
xmake run pacend run -c "$config"
```

在第三个终端验证网关。

```sh
curl -fsS -H 'Host: localhost' http://127.0.0.1:8080/
curl -fsS -H 'Host: localhost' http://127.0.0.1:8080/api/index.html
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics | grep paced_requests_total
```

依次应得到 `local`、`upstream`、`ok` 和计数。停掉源站后重试第二、三条请求。代理请求失败，但 `/healthz` 仍返回成功。停止网关后，在配置文件旁查看 `access.jsonl`。管理端口的健康检查只能说明网关正在服务，不能证明上游可用。

[TOML 完整配置](../../gateway/README.zh.md) · [运维指南](../guides/operations.zh.md)
