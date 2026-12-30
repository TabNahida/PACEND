# Handle requests with Lua

[简体中文](lua.zh.md) · [PACEND](../pacend/README.md)

PACEND can run Lua scripts to answer a request directly, or to inspect and change it before it is proxied. The interface follows OpenResty but covers only part of it. This guide tries out the bundled example and then lists what is available.

Scripts have full access to the machine under the account that runs PACEND. Only use scripts you trust.

## Run the example

The PACEND archive contains [conf/openresty.conf](../../conf/openresty.conf). It opens port 9080 for you and port 9081 as a small origin, so nothing else needs to be running.

```sh
./pacend -c conf/openresty.conf
```

Send these requests from a second terminal.

```sh
curl 'http://127.0.0.1:9080/hello?name=PACE'
curl -d 'hello' http://127.0.0.1:9080/echo
curl -d '{"name":"PACE"}' http://127.0.0.1:9080/json
curl -H 'X-Tenant: Demo' 'http://127.0.0.1:9080/api/items?id=7'
```

| Path | Response | What the script does |
|---|---|---|
| `/hello` | `Hello, PACE!` | Reads a query argument and prints text |
| `/echo` | `hello` | Returns the request body. The code is in a separate file, [echo.lua](../../conf/echo.lua). |
| `/json` | `{"result":{"name":"PACE"}}` | Parses JSON and builds a new object. Invalid JSON gets a 400. |
| `/api/items` | `origin GET /v1/items?id=7 (demo)` | Checks the `X-Tenant` header, converts it to lower case and passes the request on |

Now repeat the last request without `X-Tenant`. It returns 400 and never reaches the origin.

## Choose where the script runs

| Directive | Runs | Use it to |
|---|---|---|
| `access_by_lua_block`, `access_by_lua_file` | Before the request is handled | Reject a request or change its headers |
| `content_by_lua_block`, `content_by_lua_file` | Instead of a file or proxy | Produce the response |

An access script that calls `ngx.exit` with an error status ends the request. If it simply returns, the request continues. Both kinds of script can share values for the same request through `ngx.ctx`.

If the location streams request bodies with `proxy_request_buffering off`, an access script sees the headers but not the body.

Scripts are compiled when the configuration loads, so `-t` finds syntax errors. Restart or reload after editing a file.

## What is available

| Purpose | Functions |
|---|---|
| Read the request | `ngx.req.get_method`, `get_headers`, `get_uri_args`, `get_post_args`, `read_body`, `get_body_data` |
| Change the request | `ngx.req.set_header`, `clear_header`. `Host` cannot be changed. |
| Read variables | `ngx.var.uri`, `request_uri`, `request_method`, `request_body`, `scheme`, `host`, `remote_addr`, `args`, `query_string`, `http_NAME`, `arg_NAME` |
| Write the response | `ngx.status`, `ngx.header`, `ngx.print`, `ngx.say` |
| End the request | `ngx.exit`, `ngx.redirect` and constants such as `ngx.HTTP_BAD_REQUEST` |
| JSON | `require "cjson"` or `require "cjson.safe"` |

Call `ngx.req.read_body()` before you read the body or POST arguments.

## What is missing

Check this list before you move OpenResty code.

- Network access from Lua (cosockets), and the `lua-resty-*` libraries that depend on it
- Shared dictionaries (`ngx.shared`). Global variables are reset for every request, so they cannot serve as counters either.
- `ngx.log` and `ngx.timer`
- Other phases, such as `init_by_lua`, `rewrite_by_lua`, `header_filter_by_lua` and `log_by_lua`
- `lua_package_path` and the string form `content_by_lua '…'`
