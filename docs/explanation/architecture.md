# How a request reaches PACE

[简体中文](architecture.zh.md) · [Documentation](../README.md)

[main.cpp](../../src/main.cpp) selects the integrated entry point. A compatibility name or `--nginx` selects the service controller. The gateway commands select TOML. Other integrated invocations use foreground Nginx configuration. Standalone packages build just the [gateway](../../src/gateway/) path.

## Configuration becomes a service

| Stage | Responsibility |
|---|---|
| [Syntax](../../src/syntax.cpp) → [configuration](../../src/config.cpp) | Parse Nginx blocks, resolve includes and validate directive combinations before listening. |
| [Routes](../../src/routes.cpp) and [variables](../../src/variables.cpp) | Translate locations into handlers. Resolve request-dependent values such as `map` when the request is available. |
| [TOML gateway](../../src/gateway/) | Read typed settings with Glaze and configure sites, proxy options and observers directly. |
| [PACE](https://github.com/TabNahida/PACE) | Run worker threads, negotiate protocols, manage origin connections and apply flow control. |

## Lifetime and cost

The [compatibility master](../../src/master.cpp) locks the PID file and starts a serving child. One child hosts multiple PACE threads. On reload the master waits for readiness before draining the previous child. Allow for both generations' memory and connections during overlap.

For an ordinary proxy, keep forwarding and backpressure in PACE. Check [buffering eligibility](../reference/proxy.md) before adding response transformations. When upgrading the library, retest streaming in [routes](../../src/routes.cpp) and [access logs](../../src/access_log.cpp) together, including truncated responses.
