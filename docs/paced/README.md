# PACED · Standalone TOML gateway

[简体中文](README.zh.md) · [Documentation](../README.md)

PACED is a web server and reverse proxy configured with TOML. On `main` after Alpha 3, you can [split sites across files](../../gateway/README.md#split-sites-across-files). A site needs only a listening address, a host name and a route, as in this complete example that serves the `public` directory.

```toml
listen = "127.0.0.1:8080"

[[site]]
hosts = ["localhost"]

[[site.files]]
prefix = "/"
directory = "public"
```

From there you can add proxy routes with several origins, HTTPS, Prometheus metrics and JSON access logs. Misspelled settings are rejected when you check the file.

## First steps

1. [Install `full` or `minimal`](../install.md). Take `full` if you need HTTPS, HTTP/2, HTTP/3 or origins addressed by name.
2. [Serve a page and match a host](../tutorial/03-gateway.md) to see how a request selects a site.
3. [Proxy requests and diagnose a 502](../../gateway/tutorial.md) to learn what the gateway reports when an origin goes down.

To check which build you have, run `./paced --features`. A `full` build lists `tls`, `http2`, `http3` and `dns`. A `minimal` build lists only `http1`.

## Where to go next

- **Writing a configuration** · The [TOML reference](../../gateway/README.md) lists every setting with its default and range.
- **Monitoring** · [Metrics and logs](../../gateway/observability.md) explains the Prometheus series and log fields.
- **Running as a service** · Use the [systemd units](../../gateway/deploy.md), then see how to [reload certificates and stop cleanly](../guides/operations.md).
- **Coming from PACE** · [Migrate from paced 1.4.1](../../gateway/MIGRATION.md). The TOML format is unchanged.
