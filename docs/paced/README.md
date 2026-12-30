# PACED · Standalone TOML gateway

[简体中文](README.zh.md) · [Documentation](../README.md) · [PACEND for Nginx](../pacend/README.md)

Use `paced` to serve a directory or forward requests using TOML. The two profiles use the same settings and differ in compiled features. Start with the smallest profile that covers both the client and the origin.

## Choose a package

| Requirement | Package | Check `--features` for |
|---|---|---|
| Plain HTTP/1.1 with local files or numeric upstream addresses | `paced-…-minimal` | `http1` and `"crypto":"none"` |
| DNS names, HTTPS, HTTP/2 or HTTP/3 | `paced-…-full` | `dns`, `tls`, `http2` and `http3` |

Download [the archive and checksum](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2) for your platform. Verify and extract it. Start [lesson 1](../tutorial/03-gateway.md) in the directory containing `paced` or `paced.exe` and `static.toml`.

**Windows x64.** Both ZIPs from v0.1.0-alpha.2 use PACE 1.4.1 and require `workers = 1`. Current source builds use PACE 1.5.0-alpha.1 and can distribute TCP connections across workers. Automatic HTTP/3 stays on the first worker on Windows. The examples use one worker on all platforms.

## Build from source

With the [build tools](../reference/build.md) installed, run the following in the repository root on Unix. Use `--gateway_profile=minimal` for the smaller build. The xmake target name stays `pacend` even though the executable is `paced`.

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend --features
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

On Windows use the [MSVC build instructions](../reference/build.md) and run `.\build\windows\x64\release\paced.exe check -c gateway\static.toml` from the repository root. Replace `check` with `run` to start the service.

## Follow the requests

1. [Serve a file and match a host](../tutorial/03-gateway.md). Identify the enabled features and verify a deliberate 404.
2. [Add a proxy and observe failures](../../gateway/tutorial.md). Read the request at the origin, then compare a 502 with the gateway health check.
3. Look up [TOML settings and metrics](../../gateway/README.md) or [migrate from paced 1.4.1](../../gateway/MIGRATION.md).
