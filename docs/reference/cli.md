# Command line

[简体中文](cli.zh.md) · [Documentation](../README.md)

This page lists the commands and options of both programs. The program decides what to do from its own name and the first argument, never from the extension of the configuration file.

| Command | Reads | Runs as |
|---|---|---|
| `pacend -c FILE` | Nginx configuration | Foreground process |
| `nginx`, `openresty`, `pacend --nginx` | Nginx configuration | Service with a master process |
| `pacend run -c FILE`, `paced run -c FILE` | TOML | Foreground process |

## Nginx configuration in the foreground

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

| Option | Meaning |
|---|---|
| `-c FILE`, `--config FILE` | Configuration file, `conf/nginx.conf` by default |
| `-p PREFIX` | Directory from which the configuration file and its resources are resolved |
| `-t`, `--check-config` | Check the configuration without opening ports |
| `-q` | Hide the success message. Warnings remain visible. |
| `--compat-level LEVEL` | [Allow specific differences](nginx.md#compatibility-levels). Default `strict`. |
| `-v`, `-V` | Print the versions of PACEND and PACE, and whether LuaJIT is included |

## Nginx configuration as a service

The archive contains `nginx` and `openresty` as links to `pacend`. All three forms accept the same options. If you build from source, this needs [`--nginx_compat=y`](build.md).

```sh
mkdir -p conf/logs
./nginx -t -p "$PWD/conf" -c nginx.conf
./nginx -p "$PWD/conf" -c nginx.conf
./nginx -p "$PWD/conf" -c nginx.conf -s quit
```

The PID file and the error log go to `logs` under the prefix, so this directory must exist. The check does not notice if it is missing. The bundled sample sets `daemon off` and therefore stays in the terminal. Run the last command from a second one. Without that line, the server moves to the background.

| Option | Meaning |
|---|---|
| `-p PREFIX` | Directory from which relative paths are resolved |
| `-c FILE` | Configuration file, relative to the prefix |
| `-t` | Check the configuration |
| `-T` | Check and print it in full. The output can contain secrets. |
| `-q` | Hide the success message. Warnings remain visible. |
| `--compat-level LEVEL` | [Allow specific differences](nginx.md#compatibility-levels). Default `strict`. |
| `-g 'DIRECTIVES'` | Add global directives |
| `-e FILE` | Error log to use before the configuration is read |
| `-s SIGNAL` | Send `reload`, `reopen`, `quit` or `stop` to the running server |
| `-v`, `-V` | Print the version. `-V` also shows the built-in paths. |

`-s` finds the server through its PID file, so repeat the `-p`, `-c` and `-g` options from startup. [Run, reload and watch](../guides/operations.md) explains what each signal does.

## TOML

```sh
./paced check -c static.toml
./paced run -c static.toml
```

| Command | Meaning |
|---|---|
| `check -c FILE` | Check the configuration, directories and certificates. Opens no ports or logs and contacts no origins. |
| `run -c FILE` | Run in the foreground |
| `--version` | Print the version and crypto library |
| `--features` | Print the build's capabilities as JSON |

`pacend` accepts the same commands. On Windows the program is called `.\paced.exe`.

`--features` contains `version` for the program, `pace_version` for the HTTP library, `gateway_only`, which is `true` for PACED, `crypto`, and `features`, such as `["http1","tls","http2","http3","dns"]`. Lua is not listed there. Run `pacend -v` to see it.

| Exit code | Meaning |
|---|---|
| 0 | Success |
| 1 | The configuration is invalid or the server failed. |
| 2 | The command was used incorrectly. |

## Where relative paths start

| | Configuration file | Paths inside it | `include` |
|---|---|---|---|
| Foreground | Current directory, or `-p` | Directory of the configuration file, or `-p` | Directory of the main configuration file |
| Service | `-p`, or the built-in prefix | Same prefix | Directory of the main configuration file |
| TOML | Current directory | Directory of the TOML file | Not available |

Certificates always start at the directory of the main configuration file.
