# PACED 1 · Serve a site and match a host

[简体中文](03-gateway.zh.md) · [PACED](../paced/README.md)

Start here with either PACED profile. You will see how two requests to the same address can return 200 and 404. Use two terminals, curl and an [extracted archive](../paced/README.md). Stop anything you started on port 8080 in previous lessons.

## 1. Read the sample

Find [static.toml](../../gateway/static.toml) beside the executable. It contains these settings.

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"
```

- `listen` sets the network address. `workers` belongs before the first table. Leave it at 1 for this exercise, including on Windows.
- `[[site]]` matches the HTTP Host header. A numeric IP address and a host name can select the same site.
- `[[site.files]]` maps `/` to the `public` directory beside the TOML file. A request for `/` reads `public/index.html`.

## 2. Start the gateway

In terminal A, use the commands for your platform. If you started the [source build](../paced/README.md), skip to step 3. In an integrated archive use `./pacend` in place of `./paced`.

**Linux, macOS and FreeBSD**

```sh
./paced --features
./paced check -c static.toml
./paced run -c static.toml
```

**Windows PowerShell**

```powershell
.\paced.exe --features
.\paced.exe check -c static.toml
.\paced.exe run -c static.toml
```

Check `gateway_only` in the JSON output. It is `true` for PACED and `false` for the integrated binary. Both profiles list `http1`. The full build also lists `tls`, `http2`, `http3` and `dns`. Wait for `configuration OK` before running the server. The check validates the configured directory without reserving the port.

## 3. Change just the Host header

In terminal B, run both requests. Use `curl.exe` in PowerShell to avoid the `curl` alias.

```sh
curl -i http://127.0.0.1:8080/
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

The first response is 200 with the bundled HTML. The second is 404 because `other.invalid` is absent from `hosts`. Both connections reach the same gateway without needing DNS for the test name.

## 4. Add the new host

Stop the gateway with Ctrl+C. Save a copy of `static.toml` as `local.toml` in the same directory. In the copy change the line to `hosts = ["localhost", "127.0.0.1", "other.invalid"]`. Repeat `check` and `run` from step 2 with `local.toml`, then retry in terminal B.

```sh
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

You should now see 200. If `check` fails, verify that `local.toml` is still next to the `public` directory. Stop the gateway before the next lesson.

**Next** · [Proxy requests, read metrics and diagnose a 502](../../gateway/tutorial.md) · [TOML reference](../../gateway/README.md)
