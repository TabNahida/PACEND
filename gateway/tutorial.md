# Static files, proxy and metrics

[简体中文](tutorial.zh.md) · [Gateway manual](README.md)

Save this as `example.toml`. Create `public/index.html` next to the configuration and start an HTTP origin on port 9001.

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

Use `./paced` for standalone archives. In the integrated archive replace `./paced` with `./pacend`.

```sh
./paced check -c example.toml
./paced run -c example.toml
```

Check the listeners in another terminal.

```sh
curl http://localhost:8080/
curl http://localhost:8080/api/index.html
curl http://127.0.0.1:9090/healthz
curl http://127.0.0.1:9090/metrics
```
