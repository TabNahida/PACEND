# Command line and path resolution

[简体中文](cli.zh.md) · [Documentation](../README.md)

The executable name selects compatibility mode first. Otherwise the subcommand selects TOML or the integrated foreground server. File extensions have no role in this selection.

## Foreground Nginx configuration

```sh
pacend -t -c conf/nginx.conf
pacend -p "$PWD/conf" -c nginx.conf
```

`pacend` defaults to `conf/nginx.conf` under the current directory. `-p` sets the prefix for a relative main file and resources. Without it, resource paths start at the main configuration directory. Relative includes start there even with a prefix.

| Option | Meaning |
|---|---|
| `-t`, `--check-config` | Parse and validate without binding. `-q` suppresses informational output. |
| `-c FILE`, `--config FILE` | Select the main file. |
| `-v`, `-V` | Print application and PACE versions plus LuaJIT when enabled. |

## Nginx service commands

Build with `--nginx_compat=y` and invoke the binary as `nginx`, `openresty` or `pacend --nginx`. The name `openresty` selects the CLI. Lua still requires a Lua-enabled build.

| Option | Meaning |
|---|---|
| `-V` | Inspect compiled paths, including prefix and PID. |
| `-p PREFIX -c FILE` | Resolve the main configuration under the prefix. |
| `-t`, `-T`, `-q` | Check, check and dump, or suppress success messages. The dump may contain credentials. |
| `-g 'DIRECTIVES'`, `-e FILE` | Supply global directives or an error log. |
| `-s reload\|reopen\|quit\|stop` | Control the master owning the configured PID file. |

[Deployment paths and rollback](../migration/nginx.md) · [What each signal does](../guides/operations.md)

## TOML commands

Run these commands from the extracted PACED directory. On Windows use `.\paced.exe`. In an integrated archive use `./pacend`. In a source checkout the examples live under `gateway/`.

```sh
./paced --version
./paced --features
./paced check -c static.toml
./paced run -c static.toml
```

Paths inside TOML resolve next to the file. `check` validates directories, certificates and compiled capabilities without connecting to origins, opening logs or binding. `run` starts in the foreground. Exit codes are 0 on success, 1 on configuration or runtime failure, 2 on invalid gateway command syntax.

`--features` returns JSON. `version` identifies the application release, `pace_version` is the linked library, `gateway_only` distinguishes standalone builds, and `crypto` and `features` describe gateway capabilities. Check Lua with `-v` on an integrated build.
