<p align="center"><img src="docs/assets/pacend.svg" width="100%" alt="PACEND · HTTP/1.1 · HTTP/2 · HTTP/3"></p>

[简体中文](README.zh.md) · [Online docs](https://pacend.tab.homes/) · [Repository docs](docs/README.md) · [Nginx compatibility](docs/reference/nginx.md) · [Measurements](docs/performance/README.md)

This project ships two independent C++23 programs. Both use [PACE](https://pace.tab.homes/) for HTTP, TLS, routing and reverse proxying.

- **[PACEND · Nginx-compatible server](https://pacend.tab.homes/pacend/)** reads `nginx.conf` directly, serves static sites, forwards requests and runs LuaJIT handlers. It also accepts TOML and runs independently of Nginx.
- **[PACED · Standalone TOML gateway](https://pacend.tab.homes/paced/)** runs sites and proxies with the `paced` command. Both full and minimal support Prometheus metrics and JSONL access logs.

## Download the prerelease

[v0.1.0-alpha.2](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2) provides separate PACEND and PACED packages for Linux and macOS (`x86_64` and `arm64`) and FreeBSD 14.5 (amd64). Linux requires glibc 2.17 or later. macOS deployment targets are 12.0 for integrated and full, and 11.0 for minimal. See [platform coverage](docs/reference/build.md#platform-coverage).

**Windows x64 supports standalone PACED only.** Both ZIPs from v0.1.0-alpha.2 use PACE 1.4.1 and require `workers = 1` (the default). Current `main` builds use PACE 1.5.0-alpha.1 and support multiple TCP workers on Windows. Automatic HTTP/3 still runs on the first worker. See [PACE #154](https://github.com/TabNahida/PACE/issues/154).

Download the archive and its matching `.sha256` file. Before extracting, verify the checksum with `shasum -a 256 -c NAME.tar.gz.sha256` on macOS, `sha256sum -c NAME.tar.gz.sha256` on Linux or FreeBSD, or compare `(Get-FileHash NAME.zip -Algorithm SHA256).Hash` with the checksum on Windows.

| Archive | Binary | Use |
|---|---|---|
| `pacend-…-integrated` | `pacend` | Nginx configuration, LuaJIT and TOML. Includes `nginx` and `openresty` entry points. |
| `paced-…-full` | `paced` | Standalone TOML gateway with TLS, DNS, HTTP/2 and HTTP/3. |
| `paced-…-minimal` | `paced` | Standalone TOML gateway for cleartext HTTP/1.1 with numeric upstream addresses. |

In the extracted directory, run `./pacend -t -c conf/nginx.conf` followed by `./pacend -c conf/nginx.conf` for the integrated server. For the standalone gateway run `./paced check -c static.toml` followed by `./paced run -c static.toml`. Both samples bind `127.0.0.1:8080`, so start one at a time.

## Run PACEND from source

From a source checkout with Git, xmake 3.0+ and a C++23 compiler and standard library, run the following commands. The last command stays in the foreground.

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

Open [the home page](http://127.0.0.1:8080/) or check it in another terminal. Expect `ok` from the first probe and JSON with both versions and the worker count from the second. Press Ctrl+C in the server terminal to drain requests.

```sh
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

[The sample](conf/nginx.conf) listens only on loopback. [Follow the walkthrough](docs/tutorial/01-first-site.md) to change a route and diagnose a failed check.

## Run PACED from source

Choose `full` or `minimal` at the repository root. Both build `paced` under the xmake target `pacend`. The commands below use a Unix shell. On Windows see [the MSVC instructions](docs/paced/README.md).

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

Open [http://127.0.0.1:8080/](http://127.0.0.1:8080/) to see the static page. Then [try host matching](docs/tutorial/03-gateway.md) and [add a proxy and diagnose an origin failure](gateway/tutorial.md).

## Choose an entry point

| Starting point | Validate | Run | Guide |
|---|---|---|---|
| `nginx.conf`, foreground | `pacend -t -c FILE` | `pacend -c FILE` | [Routes and limits](docs/reference/nginx.md) |
| Existing Nginx service | `nginx -t` | `nginx` | [Prefix, reload and rollback](docs/migration/nginx.md) |
| Standalone PACED | `paced check -c FILE` | `paced run -c FILE` | [TOML settings](gateway/README.md) |
| TOML on integrated PACEND | `pacend check -c FILE` | `pacend run -c FILE` | [Migration](gateway/MIGRATION.md) |

Here `nginx` means the link created **in the build directory** by `--nginx_compat=y`. The build leaves installed services alone. Check your [directives and module dependencies](docs/reference/nginx.md) before switching. The standalone `minimal` and `full` distributions accept TOML only.

## What to try next

| Task | Start here |
|---|---|
| Trace a request through a proxy | [Two listeners, path rewriting and headers](docs/tutorial/02-proxy.md) |
| Enable HTTPS and QUIC | [Certificates, ALPN and Alt-Svc](docs/guides/tls.md) |
| Port OpenResty code | [LuaJIT, `ngx.req` and JSON](docs/guides/lua.md) |
| Operate a TOML gateway | [Start a site with metrics](gateway/tutorial.md) · [Field reference](gateway/README.md) |
| Reproduce a benchmark | [Single-worker cost, concurrency and raw data](docs/performance/README.md) |

## Development

[Build profiles](docs/reference/build.md) · [Tests and documentation](docs/contributing/README.md) · [How PACEND uses PACE](docs/explanation/architecture.md)

PACEND uses the [MIT License](LICENSE). [Third-party notices](gateway/licenses/) accompany the gateway distributions.
