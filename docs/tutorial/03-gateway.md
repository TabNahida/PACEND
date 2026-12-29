# 03 · Run a TOML gateway

[简体中文](03-gateway.zh.md) · [Documentation](../README.md)

Use an integrated build or either standalone gateway. In a source checkout, run the commands below. In an unpacked distribution, use `./pacend` (integrated) or `./paced` (standalone) in place of `xmake run pacend` and remove `gateway/` from the sample paths.

## Serve the sample

```sh
xmake run pacend --features
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

Request `http://127.0.0.1:8080/`. The page comes from `public/index.html` beside [static.toml](../../gateway/static.toml). A request with an unlisted Host returns 404. Stop this server before continuing.

## Add an origin and metrics

Create an empty working directory. Save the following as `example.toml` there. In the same directory, create a local page and an origin page, then run the origin.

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

From a terminal at the repository root, validate and run with the absolute path to `example.toml`.

```sh
config=/absolute/path/to/example.toml
xmake run pacend check -c "$config"
xmake run pacend run -c "$config"
```

Probe the gateway in a third terminal.

```sh
curl -fsS -H 'Host: localhost' http://127.0.0.1:8080/
curl -fsS -H 'Host: localhost' http://127.0.0.1:8080/api/index.html
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics | grep paced_requests_total
```

Expect `local`, `upstream`, `ok` and counters. Stop the origin and retry the second and third probes. The proxy now fails but `/healthz` stays healthy. Check `access.jsonl` next to the config after shutdown. The admin listener reports gateway liveness independently of origin readiness.

[All TOML settings](../../gateway/README.md) · [Operations](../guides/operations.md)
