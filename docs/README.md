# PACEND and PACED documentation

[简体中文](README.zh.md) · [Project](../README.md) · [Downloads](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2)

Start with the configuration you have. Both programs use the HTTP stack in [PACE](https://pace.tab.homes/) and install independently.

| | [PACEND · Nginx server](pacend/README.md) | [PACED · TOML gateway](paced/README.md) |
|---|---|---|
| Choose this for | `nginx.conf`, LuaJIT handlers or a service using Nginx commands | A TOML site, proxy or gateway with Prometheus metrics |
| Package | `pacend-…-integrated` | `paced-…-full` or `paced-…-minimal` |
| Check a sample | `./pacend -t -c conf/nginx.conf` | `./paced check -c static.toml` |
| Platforms | Linux, macOS, FreeBSD | Linux, macOS, FreeBSD, Windows x64 |
| First lesson | [Serve a page and change a route](tutorial/01-first-site.md) | [Serve a page and match the Host header](tutorial/03-gateway.md) |
| Second lesson | [Follow a rewrite to the origin](tutorial/02-proxy.md) | [Proxy requests and diagnose a 502](../gateway/tutorial.md) |

If you already have PACEND, use `./pacend check` and `./pacend run` for the PACED lessons. You can use the same TOML files. The two sample sites share `127.0.0.1:8080`, so stop one before trying the other.

## I want to…

| Goal | PACEND | PACED |
|---|---|---|
| Migrate an existing service | [From Nginx](migration/nginx.md) | [From PACE's paced](../gateway/MIGRATION.md) |
| Check a setting | [Nginx directives](reference/nginx.md) · [Proxy and cache](reference/proxy.md) | [TOML fields, limits and metrics](../gateway/README.md) |
| Run a site | [Files and FastCGI](guides/files.md) · [TLS and HTTP/3](guides/tls.md) · [Lua](guides/lua.md) | [Static site](tutorial/03-gateway.md) · [Proxy and metrics](../gateway/tutorial.md) |

## Shared resources

- [Build profiles and platform requirements](reference/build.md) · [Command line and paths](reference/cli.md)
- [Logs, metrics and signals](guides/operations.md) · [Troubleshooting](diagnostics/README.md)
- [Architecture](explanation/architecture.md) · [Performance measurements](performance/README.md) · [Testing and contributing](contributing/README.md)
