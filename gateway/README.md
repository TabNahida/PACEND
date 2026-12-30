# PACED · TOML reference

[简体中文](README.zh.md) · [First lesson](https://pacend.tab.homes/tutorial/03-gateway/) · [Proxy lesson](tutorial.md) · [Metrics and logs](observability.md) · [systemd services](deploy.md)

This page lists every setting in a gateway configuration. The commands are written for `paced`. In a PACEND archive use `./pacend` instead of `./paced`, and on Windows use `.\paced.exe`. The TOML is the same everywhere.

```sh
./paced check -c static.toml
./paced run -c static.toml
```

`check` reads the file, the directories and the certificates, then prints `configuration OK`. It does not open a port, create a log file or contact an origin. Run it after every edit.

## A complete example

This gateway serves HTTPS and HTTP/3 on one port. Files come from `public`, and everything under `/api` goes to two origins. It needs a `full` or PACEND build and your own certificate files.

```toml
listen = "0.0.0.0:8443"
workers = 1
http3 = true
max_request_bytes = 10485760

[tls]
certificate = "certs/chain.pem"
key = "certs/key.pem"

[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"

[[site]]
hosts = ["app.example.com"]

[[site.files]]
prefix = "/"
directory = "public"

[[site.proxy]]
prefix = "/api"
strip_prefix = true
upstreams = ["http://10.0.0.11:9001", "http://10.0.0.12:9001"]
balance = "least_connections"
forwarded = "x_forwarded"
```

Three rules explain most mistakes.

- **Order matters.** Settings such as `listen` and `workers` must come before the first `[table]`. In TOML, anything after `[tls]` belongs to `tls`.
- **Paths start at the configuration file.** `public` above is a directory next to the TOML file, regardless of where you run the command.
- **Unknown names are errors.** A misspelled setting or table fails `check` instead of being ignored.

## How the tables fit together

Table names are fixed. `site` is a keyword of the gateway, not a placeholder for the name of your website. `[[abc]]` with `[[abc.proxy]]` is valid TOML, but the gateway rejects it with `unknown_key`. What tells your sites apart is `hosts`.

| Table | How many | Purpose |
|---|---|---|
| `[tls]` | One at most | Certificate for the listener |
| `[observability]` | One at most | [Metrics and logs](observability.md) |
| `[[site]]` | One or more | A website and its host names |
| `[site.tls]` | One at most per site | A certificate for this site only |
| `[[site.files]]` | Any number per site | A route that serves files |
| `[[site.proxy]]` | Any number per site | A route that forwards requests |

Double brackets mark a table that may be repeated, and each one adds an entry. Single brackets mark a table that exists once. The two are not interchangeable.

A `site.` table belongs to the nearest `[[site]]` above it. To add a website, write `[[site]]` again, followed by its own routes. This example has two sites, and the second one has two proxy routes.

```toml
listen = "127.0.0.1:8080"

[[site]]
hosts = ["www.example.com", "example.com"]

[[site.files]]
prefix = "/"
directory = "public"

[[site]]
hosts = ["api.example.com"]

[[site.proxy]]
prefix = "/v1"
upstreams = ["http://127.0.0.1:9001"]

[[site.proxy]]
prefix = "/v2"
upstreams = ["http://127.0.0.1:9002"]
```

Sites and routes may be in any order, because the gateway chooses them by host name and prefix. These errors point to a mistake in the structure.

| Error from `check` | Cause |
|---|---|
| `unknown_key` at a table | The table name does not exist, such as `[[abc]]`, or `site.` is missing, as in `[[files]]`. |
| `unknown_key` at `hosts` | `hosts` comes after `[[site.files]]` or `[[site.proxy]]`. Put it directly below `[[site]]`. |
| `syntax_error` at `[site]` or `[site.proxy]` | Single brackets were used where double ones are needed. |
| `hosts: expected a nonempty array` | The site has no `hosts`, or a route stands above its `[[site]]`. |
| `host name already belongs to a site` | Two sites list the same name. |
| `duplicate mount` | Two routes of one site have the same `prefix`. |

### Compared with Nginx

If you know Nginx, read `[[site]]` as a `server` block and `hosts` as `server_name`. You can have as many sites as you need, but some things work differently.

| | Nginx configuration | TOML |
|---|---|---|
| Several host names | Several `server` blocks | Several `[[site]]` tables |
| A certificate per site | Yes | Yes, with `[site.tls]`. The top-level `[tls]` is still required. |
| A different port per site | Yes | No. All sites share one `listen`. |
| Split into several files | Yes, with `include` | Yes, with `include` on `main` after Alpha 3. |
| A host that no site lists | Goes to the default server | Gets a 404 |

If you need different ports, run an `nginx.conf` with [PACEND](https://pacend.tab.homes/pacend/). For different ports you can also start one gateway per port, each with its own TOML file.

## Split sites across files

On `main` after Alpha 3, both PACED and PACEND can load sites from separate TOML files. Keep one entry file for `-c`. In the directory containing `public`, create a `sites` directory and save these three files.

**`gateway.toml`**

```toml
listen = "127.0.0.1:8080"
include = ["sites/*.toml"]
```

**`sites/www.toml`**

```toml
[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "../public"
```

**`sites/api.toml`**

```toml
[[site]]
hosts = ["api.example.com"]

[[site.proxy]]
prefix = "/"
upstreams = ["http://127.0.0.1:9001"]
```

Check and run the entry file. A request to `http://127.0.0.1:8080/` serves `public/index.html`. A request with `Host: api.example.com` goes to port 9001. The origin needs to be running for that request.

```sh
./paced check -c gateway.toml
./paced run -c gateway.toml
```

- Keep `listen`, worker settings, limits, `[tls]` and `[observability]` in the entry file. Write `include` before the first table. Each included file can contain complete `[[site]]` tables with their routes and certificates, or further includes.
- Use one path such as `include = "sites/www.toml"` or an array of paths. A single `*` in the filename matches files within one directory. `*.toml` skips dotfiles. Paths, including certificate paths, start at the directory of the file containing them.
- Sites in each file come first, followed by its includes in list order. Pattern matches are sorted by filename. A missing file, an unmatched pattern, a repeated file, a cycle or more than 32 levels of includes fails validation. Normal duplicate host checks apply across files.
- After edits, run `check` and restart the gateway. Certificate reloads do not reread the TOML files.

## How a request finds its route

1. The `Host` header selects a site. An exact name takes precedence over a pattern, and a longer pattern over a shorter one. `*.example.com` covers subdomains at any depth, but not `example.com` itself. A host that no site lists gets a 404.
2. Within the site, the longest matching `prefix` wins, whether it belongs to a proxy or a files route. Prefixes match whole path segments, so `/api` matches `/api/users` but not `/apiary`.
3. A proxy route picks one of its `upstreams`. A files route looks for the path below its `directory`.

Over HTTPS, a request for a host that the certificate does not cover can get a 421 before site selection.

## Listener

These settings go at the top of the file.

| Setting | Default | Meaning |
|---|---|---|
| `include` | none | One path or a list of paths. See [Split sites across files](#split-sites-across-files). |
| `listen` | required | One IP address and port, such as `127.0.0.1:8080` or `[::1]:8080`. A wildcard address may accept both IPv4 and IPv6. |
| `workers` | 1 | Number of worker threads, 1 to 256. On Windows, Alpha 3 supports multiple TCP workers. [Alpha 2 supports only 1](https://pacend.tab.homes/install/#versions-and-the-windows-worker-limit). |
| `http3` | `false` | Also listen on the same UDP port and announce HTTP/3 to clients. Requires `[tls]`. |
| `max_connections` | unlimited | Open TCP connections across all workers, up to 10000000. QUIC connections are not counted. |
| `max_requests_per_connection` | 1000 | Requests served before a connection is closed, up to 10000000 |
| `max_request_bytes` | see below | Largest request body, up to 2147483647 |

Without `max_request_bytes`, a buffered body may be up to 1 MiB and a streamed upload has no limit. Setting it applies one limit to both.

The timeouts are whole milliseconds from 1 to 86400000, which is one day.

| Setting | Default | What it limits |
|---|---|---|
| `accept_timeout_ms` | 5000 | A new connection, from accept through the TLS handshake to the first request headers |
| `request_timeout_ms` | 300000 | Receiving one complete request |
| `send_timeout_ms` | 60000 | Waiting while a client accepts no response data |
| `drain_timeout_ms` | 30000 | Finishing active requests after a stop signal |

## TLS

`[tls]` may stand anywhere below the listener settings. With this table the listener serves HTTPS, and without it cleartext HTTP. HTTP/2 is negotiated automatically.

| Setting | Meaning |
|---|---|
| `certificate` | PEM file with the certificate followed by its intermediates |
| `key` | PEM file with the unencrypted private key |

A site can present its own certificate. Add a `[site.tls]` table with both settings under that `[[site]]`. The top-level `[tls]` table is still required and covers all other names.

After renewing a certificate, [reload it without a restart](https://pacend.tab.homes/guides/operations/).

## Sites

| Setting | Meaning |
|---|---|
| `hosts` | Required list of host names, wildcard patterns or IP addresses, written without ports. A name may appear in only one site. |

Each site needs at least one `[[site.files]]` or `[[site.proxy]]` route.

## File routes

| `[[site.files]]` | Default | Meaning |
|---|---|---|
| `prefix` | required | URL path to serve, such as `/` or `/assets` |
| `directory` | required | Directory to read. It must exist when you run `check`. |
| `index` | `"index.html"` | File served for a directory. An empty string turns this off. |
| `max_file_bytes` | 8388608 | Larger files are refused. |
| `cache_control` | `"no-cache"` | `Cache-Control` header sent to clients. An empty string omits it. |
| `cache_bytes` | 0 | Memory for caching files inside the gateway. 0 disables it. |

Files are read into memory in full, so this route suits web pages and assets rather than large downloads. Everything in the directory is public. Keep configuration, logs and keys elsewhere.

## Proxy routes

| `[[site.proxy]]` | Default | Meaning |
|---|---|---|
| `prefix` | required | URL path to forward |
| `upstreams` | required | List of origin URLs, such as `http://127.0.0.1:9001` or `https://api.internal`. Host names, HTTPS and HTTP/2 need a `full` or PACEND build. |
| `strip_prefix` | `false` | Remove `prefix` before forwarding. With `/api`, the origin receives `/users` for `/api/users`. |
| `balance` | `"round_robin"` | `"least_connections"` sends each request to the least busy origin. |
| `upstream_ca` | system roots | PEM file with the certificate authorities trusted for HTTPS origins. Restart after changing it. |

WebSocket, server-sent events and streamed uploads work on ordinary proxy routes and need no extra setting.

### Request headers sent to the origin

By default the origin sees its own address as `Host` and receives no client identity. Headers such as `X-Forwarded-For` from the client are removed, because anyone can forge them.

| Setting | Default | Meaning |
|---|---|---|
| `preserve_host` | `false` | Pass on the host name that the client requested. |
| `upstream_authority` | not set | Always send this host name, such as `"backend:8080"`. It cannot be combined with `preserve_host = true`, and it does not change the address dialed or the name checked in the TLS certificate. |
| `forwarded` | `"none"` | Tell the origin about the client with `"x_forwarded"`, `"forwarded"` or `"both"`. |
| `trusted_proxies` | none | Networks, such as `["10.0.0.0/8"]`, whose existing forwarding headers are kept and extended. Requires `forwarded`. |

Set `trusted_proxies` only if another proxy sits in front of the gateway. If clients connect directly, leave it out.

### Connections and failures

The connection limits apply to each worker and each origin separately. With 4 workers, 2 origins and the default of 64, the gateway can open up to 4 × 2 × 64 = 512 connections.

| Setting | Default | Meaning |
|---|---|---|
| `max_connections` | 64 | Concurrent connections, 1 to 1000000 |
| `max_idle_connections` | 16 | Idle connections kept for reuse, from 0 to `max_connections`. The default is lower if `max_connections` is below 16. |
| `max_tunnels` | 32 | Concurrent WebSocket and other upgraded connections, 0 to 1000000. 0 refuses upgrades. |
| `max_response_bytes` | 8388608 | Largest response body. If a streamed response exceeds it, the client connection is cut. |
| `fail_timeout_ms` | 1000 | How long an origin is skipped after a failure |

### Timeouts

| Setting | Default | What it limits |
|---|---|---|
| `timeout_ms` | 30000 | A complete buffered exchange, or the wait for the headers of a streamed response |
| `idle_timeout_ms` | 30000 | The age of an idle connection that may still be reused |
| `stream_idle_timeout_ms` | 60000 | Silence during a streamed response |
| `stream_timeout_ms` | unlimited | Total length of a streamed response, even while data flows |
| `tunnel_idle_timeout_ms` | 300000 | Silence on an upgraded connection |
| `tunnel_timeout_ms` | unlimited | Total length of an upgraded connection |

### Streaming large responses

| Setting | Default | Meaning |
|---|---|---|
| `relay_threshold` | 0 | Forward responses of at least this many bytes while they arrive. 0 always buffers them. |
| `cache_bytes` | 0 | Memory for caching public GET responses on this route. 0 disables it. |

Buffering lets the gateway answer 502 if the origin fails halfway. Relaying saves memory and starts sending sooner, but the 200 status is already out when a failure occurs, so the client sees a cut connection. A value of `131072` is a good starting point for large downloads.

Relaying applies to a GET without a body that gets a 200 response with a known length, when both sides use cleartext HTTP/1.1 and the route has no cache. It is available on Linux, macOS and FreeBSD. Other responses follow their usual path.

## In-memory caches

Files and proxy routes have separate caches with the same limits. An entry lives for at most 60 seconds and holds at most 1 MiB. An edited or deleted file can therefore stay visible for up to a minute. The budget covers the entries themselves, not the total memory of the process.

`cache_bytes` controls caching inside the gateway, while `cache_control` tells browsers what they may keep. They are independent.

## Changing a running gateway

Edits to the TOML file take effect after a restart. Run `check` first, so that a mistake does not take the service down. Certificates can be [reloaded with a signal](https://pacend.tab.homes/guides/operations/). [Command-line options and exit codes](https://pacend.tab.homes/reference/cli/) are described separately.
