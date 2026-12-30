# How PACEND works

[简体中文](architecture.zh.md) · [Documentation](../README.md)

This page is for contributors and for anyone who wants to know what happens between a configuration file and a response. PACEND contains no HTTP implementation of its own. It translates configurations into calls to [PACE](https://github.com/TabNahida/PACE), which handles connections, protocols and proxying.

## From configuration to server

| Step | Where | What happens |
|---|---|---|
| 1. Choose a mode | [main.cpp](../../src/main.cpp) | The program name and first argument select foreground, service or TOML. PACED contains only the TOML part. |
| 2. Parse | [syntax.cpp](../../src/syntax.cpp), [gateway/](../../src/gateway/) | Nginx files become a tree of directives, with includes resolved. TOML is read into typed settings. |
| 3. Validate | [config.cpp](../../src/config.cpp) | Every directive and combination is checked. Unknown ones are errors. |
| 4. Build routes | [routes.cpp](../../src/routes.cpp), [variables.cpp](../../src/variables.cpp) | Each location becomes a handler. Values that depend on a request, such as a `map`, are prepared for later evaluation. |
| 5. Serve | PACE | Ports are opened and worker threads begin accepting connections. |

`-t` and `check` stop after step 4. This is why they never open a port, and why they cannot notice that a port is already taken.

## Processes and threads

In the foreground there is one process, and its workers are threads.

In service mode a [master process](../../src/master.cpp) holds the PID file and starts a child that serves requests. A reload starts a second child with the new configuration. The master waits until the new child is ready and only then lets the old one finish. If the new child fails to start, the old one continues. During the change, both need memory and connections.

This differs from Nginx, where each worker is a process. A crash in one worker thread therefore affects the whole child.

## Where the work happens in a proxy

For a plain proxy location, data passes through PACE without being touched by PACEND, and PACE slows down reading from the origin if the client is slow. Features that need the entire response, such as gzip or caching, make PACEND buffer it first. The [proxy page](../reference/proxy.md) lists them.

When you change this area or update PACE, test streaming together with [access logs](../../src/access_log.cpp), including responses that the origin cuts off. Those paths depend on each other most.
