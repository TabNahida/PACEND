# PACEND and PACED documentation

[简体中文](README.zh.md) · [Project](../README.md)

This project provides two web servers that share one HTTP engine, [PACE](https://pace.tab.homes/). **PACEND** reads Nginx configuration files and runs Lua handlers. **PACED** is a standalone gateway configured with TOML. The configuration format is the main reason to choose one over the other.

| | [PACEND](pacend/README.md) | [PACED](paced/README.md) |
|---|---|---|
| Configuration | `nginx.conf`, and also TOML | TOML |
| Good for | Moving an existing Nginx site, running Lua handlers | A new site or proxy, Prometheus metrics, Windows |
| Systems | Linux, macOS, FreeBSD | Linux, macOS, FreeBSD, Windows |

## Start here

1. [Install](install.md) one of the programs and run its sample.
2. Follow two short lessons. Each changes one setting, shows the effect and then breaks something on purpose.
    - PACEND · [Serve a page and change a route](tutorial/01-first-site.md), then [trace a reverse proxy](tutorial/02-proxy.md)
    - PACED · [Serve a page and match a host](tutorial/03-gateway.md), then [proxy requests and diagnose a 502](../gateway/tutorial.md)

## Find a task

| I want to… | PACEND | PACED |
|---|---|---|
| Move an existing service | [From Nginx](migration/nginx.md) | [From PACE's paced 1.4.1](../gateway/MIGRATION.md) |
| Serve files | [Files and FastCGI](guides/files.md) | [First TOML site](tutorial/03-gateway.md) |
| Enable HTTPS and HTTP/3 | [TLS and HTTP/3](guides/tls.md) | [TLS settings](../gateway/README.md) |
| Run code for each request | [Lua handlers](guides/lua.md) | Not available |
| Collect metrics and logs | [Run and reload](guides/operations.md) | [Metrics and logs](../gateway/observability.md) |
| Run under systemd | [systemd services](../gateway/deploy.md) | [systemd services](../gateway/deploy.md) |
| Look up a setting | [Nginx directives](reference/nginx.md) · [Proxy and cache](reference/proxy.md) | [TOML reference](../gateway/README.md) |

Something not working? Go to [troubleshooting](diagnostics.md). Command-line options for both programs are on [one page](reference/cli.md).

## Work on the project

[Build from source](reference/build.md) · [Architecture](explanation/architecture.md) · [Performance](performance.md) · [Contributing](contributing.md)
