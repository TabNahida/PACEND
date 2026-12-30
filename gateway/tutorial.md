# PACED 2 · Proxy requests and diagnose a 502

[简体中文](tutorial.zh.md) · [TOML reference](README.md)

Can the gateway be healthy while an API is down? You will serve one local file, proxy another and stop the origin to see which requests fail. Use three terminals in the same unpacked directory with Python 3.8+ and curl. Stop the sample on port 8080 first. This exercise works with both PACED profiles.

## 1. Start an origin in terminal A

Use a new `demo` directory to keep the bundled files intact. Create two pages with different text. Serve only `demo/origin` with Python.

**Linux, macOS and FreeBSD**

```sh
mkdir -p demo/public demo/origin
printf 'local\n' > demo/public/index.html
printf 'upstream\n' > demo/origin/index.html
python3 -m http.server 9001 --bind 127.0.0.1 --directory demo/origin
```

**Windows PowerShell**

```powershell
New-Item -ItemType Directory -Path demo/public, demo/origin
Set-Content demo/public/index.html local -Encoding ascii
Set-Content demo/origin/index.html upstream -Encoding ascii
py -3 -m http.server 9001 --bind 127.0.0.1 --directory demo/origin
```

Keep the origin running. Its console will show the request path that reaches port 9001.

## 2. Start PACED in terminal B

Save the following as `demo/example.toml`. The file server reads `demo/public` because paths resolve beside the configuration. Both `/` and `/api` match an API request. The longer prefix wins and `strip_prefix` removes `/api` before forwarding.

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

Run these commands in the directory containing `demo`. Use `.\paced.exe` in PowerShell or `./pacend` for an integrated archive. In a source checkout you can use `xmake run pacend` and pass the absolute path to the configuration.

```sh
./paced check -c demo/example.toml
./paced run -c demo/example.toml
```

## 3. Inspect the three ports in terminal C

Use `curl.exe` in PowerShell. Keep `Host: localhost` on port 8080 because it is the only name listed in this example.

```sh
curl -fsS -H "Host: localhost" http://127.0.0.1:8080/
curl -fsS -H "Host: localhost" "http://127.0.0.1:8080/api/index.html?q=1"
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics
```

| Request | What to look for |
|---|---|
| `8080/` | `local`. No request appears in terminal A. |
| `8080/api/index.html?q=1` | `upstream`. Terminal A shows `GET /index.html?q=1`. |
| `9090/healthz` | `ok` from the gateway's loopback admin listener. |
| `9090/metrics` | Lines beginning with `paced_requests_total`. Repeat a request and compare the counters. |

## 4. Stop only the origin

Press Ctrl+C in terminal A. Leave B running and send these requests from C.

```sh
curl -i -H "Host: localhost" http://127.0.0.1:8080/api/index.html
curl -i -H "Host: localhost" http://127.0.0.1:8080/
curl -i http://127.0.0.1:9090/healthz
```

Expect 502 for the API, 200 for the local page and 200 for gateway health. A health probe checks the gateway itself. Add a request through the proxy to monitor the origin too.

Stop PACED with Ctrl+C in B. Open `demo/access.jsonl` after shutdown. Look for `/api/index.html` with status 200 and 502. The query string is omitted from the log even though the origin received it.

[Log fields and limits](README.md) · [Migrate an existing service](MIGRATION.md)
