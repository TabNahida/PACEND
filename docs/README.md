# PACEND documentation

[简体中文](README.zh.md) · [Project](../README.md)

Choose your configuration format first. An integrated build understands Nginx syntax and TOML. A standalone gateway reads TOML. The [command reference](reference/cli.md) explains how the executable name and subcommand select the parser.

## Learn by running the examples

| Tutorial | What you will verify |
|---|---|
| [01 · Serve a local site](tutorial/01-first-site.md) | Static content, a health check and JSON status |
| [02 · Trace a proxied request](tutorial/02-proxy.md) | Path replacement, query strings and `map` |
| [03 · Run a TOML gateway](tutorial/03-gateway.md) | A static site, a live upstream and a separate metrics port |

## Solve a specific problem

| Goal | Read |
|---|---|
| Keep an existing service layout | [Move from Nginx](migration/nginx.md) · [Move from paced](../gateway/MIGRATION.md) |
| Deploy a site | [Files and FastCGI](guides/files.md) · [TLS and HTTP/3](guides/tls.md) · [Lua](guides/lua.md) |
| Operate a running service | [Logs, metrics and signals](guides/operations.md) · [Troubleshooting](diagnostics/README.md) |
| Check a setting | [Build](reference/build.md) · [CLI](reference/cli.md) · [Nginx](reference/nginx.md) · [TOML](../gateway/README.md) |
| Understand runtime costs | [Architecture](explanation/architecture.md) · [Buffering and cache](reference/proxy.md) · [Performance](performance/README.md) |
| Change the project | [Testing and writing bilingual docs](contributing/README.md) |

Run shell examples from the repository root unless a page specifies otherwise. Examples share loopback ports. Stop the previous server before starting the next.
