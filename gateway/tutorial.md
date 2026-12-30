# PACED 2 · Proxy requests and diagnose a 502

[简体中文](tutorial.zh.md) · [TOML reference](README.md)

A gateway can be healthy while the service behind it is down. In this lesson you serve one page yourself and proxy another, then stop the origin and see which requests fail.

You need three terminals in the extracted archive directory, Python 3.8 or later, and curl. Both PACED profiles work. Stop anything still using port 8080, such as the previous lesson.

## 1. Start an origin in terminal A

Create two pages with different text, then serve one of them with Python. This Python server plays the part of your application.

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

Leave it running. It prints every request it receives, which you will use in step 3.

## 2. Start the gateway in terminal B

Save this as `demo/example.toml`.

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

- The site has two routes. Both tables start with `site.` because they belong to the `[[site]]` above them. These names are [fixed](README.md#how-the-tables-fit-together).
- A request for `/api/…` matches both prefixes, and the longer one wins.
- `strip_prefix` removes `/api` before forwarding, because the origin knows nothing about that prefix.
- `[observability]` opens a second port for health checks and metrics and writes an access log.
- `public` and `access.jsonl` are relative to the TOML file, so both are in `demo`.

Check and start it from the directory that contains `demo`. Use `.\paced.exe` on Windows, or `./pacend` with a PACEND archive.

```sh
./paced check -c demo/example.toml
./paced run -c demo/example.toml
```

## 3. Compare the ports in terminal C

In PowerShell, type `curl.exe` instead of `curl`.

```sh
curl -fsS -H "Host: localhost" http://127.0.0.1:8080/
curl -fsS -H "Host: localhost" "http://127.0.0.1:8080/api/index.html?q=1"
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics
```

| Request | What to look for |
|---|---|
| `8080/` | `local`. Nothing appears in terminal A, because the gateway read the file itself. |
| `8080/api/index.html?q=1` | `upstream`. Terminal A shows `GET /index.html?q=1`, without `/api`. |
| `9090/healthz` | `ok` |
| `9090/metrics` | Lines starting with `paced_requests_total`. Repeat a request and the numbers grow. |

The `Host` header is needed because this site lists only `localhost`, while the URL uses an IP address.

## 4. Stop only the origin

Press Ctrl+C in terminal A. Leave the gateway running and send three requests from terminal C.

```sh
curl -i -H "Host: localhost" http://127.0.0.1:8080/api/index.html
curl -i -H "Host: localhost" http://127.0.0.1:8080/
curl -i http://127.0.0.1:9090/healthz
```

The API request returns 502. The local page and the health check still return 200.

This is why a health check alone is not enough. `/healthz` only tells you that the gateway is running. To notice a failed origin, also monitor a real request through the proxy.

## 5. Read the log

Press Ctrl+C in terminal B and open `demo/access.jsonl`. Each line is one request. Find the two entries for `/api/index.html`, one with status 200 and one with 502. The first request contained `?q=1`, but the log leaves out query strings because they often hold private data.

**Next** · [All settings](README.md) · [All metrics and log fields](observability.md) · [Run it as a service](deploy.md)
