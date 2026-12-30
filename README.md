<p align="center"><img src="docs/assets/pacend.svg" width="100%" alt="PACEND · HTTP/1.1 · HTTP/2 · HTTP/3"></p>

[简体中文](README.zh.md) · [Documentation](https://pacend.tab.homes/) · [Download](docs/install.md)

This repository contains two web servers written in C++23. Both serve files and act as a reverse proxy over HTTP/1.1, HTTP/2 and HTTP/3, using the [PACE](https://pace.tab.homes/) library. They differ in how you configure them.

| | PACEND | PACED |
|---|---|---|
| Configuration | Your existing `nginx.conf`, or TOML | TOML |
| Also offers | LuaJIT scripts, FastCGI, reload without stopping | A smaller program, also for Windows |
| Runs on | Linux, macOS, FreeBSD | Linux, macOS, FreeBSD, Windows |

PACEND runs [a subset of Nginx configurations](docs/reference/nginx.md) without installing Nginx. Starting with v0.1.0-alpha.3 (prerelease), `-t` and startup reject settings such as `sendfile on` that PACEND cannot apply. Review the [compatibility levels](docs/reference/nginx.md#compatibility-levels) before using `--compat-level tuning`. Unknown directives always fail.

## Quick start

[Download and extract an archive](docs/install.md), then run the bundled site from its directory.

```sh
./pacend -c conf/nginx.conf
```

With a PACED archive, use this instead.

```sh
./paced run -c static.toml
```

Open <http://127.0.0.1:8080/>, and press Ctrl+C to stop. You can also [build from source](docs/reference/build.md).

## Documentation

| I want to | Start here |
|---|---|
| Learn PACEND step by step | [Serve a page](docs/tutorial/01-first-site.md), then [trace a proxy](docs/tutorial/02-proxy.md) |
| Learn PACED step by step | [Serve a page](docs/tutorial/03-gateway.md), then [diagnose a 502](gateway/tutorial.md) |
| Replace Nginx | [Migration guide](docs/migration/nginx.md) |
| Look up a setting | [Nginx directives](docs/reference/nginx.md) · [TOML settings](gateway/README.md) · [Command line](docs/reference/cli.md) |
| Set up HTTPS or write Lua | [TLS and HTTP/3](docs/guides/tls.md) · [Lua](docs/guides/lua.md) |
| Run it in production | [Operations](docs/guides/operations.md) · [systemd](gateway/deploy.md) · [Troubleshooting](docs/diagnostics.md) |
| See measurements | [Performance](docs/performance.md) |
| Contribute | [Tests and documentation](docs/contributing.md) · [How it works](docs/explanation/architecture.md) |

Released under the [MIT License](LICENSE). The archives include [third-party notices](gateway/licenses/).
