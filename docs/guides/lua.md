# Process requests with LuaJIT

[简体中文](lua.zh.md) · [Documentation](../README.md)

Build with `--lua=y`. The [sample](../../conf/openresty.conf) starts both the public handler on loopback port 9080 and a local origin on 9081. Only load trusted scripts. They have access to the LuaJIT standard libraries.

```sh
xmake run pacend -c "$PWD/conf/openresty.conf"
```

In another terminal, try each location in order.

```sh
curl 'http://127.0.0.1:9080/hello?name=PACE'
curl -d 'hello' http://127.0.0.1:9080/echo
curl -d '{"name":"PACE"}' http://127.0.0.1:9080/json
curl -H 'X-Tenant: Demo' 'http://127.0.0.1:9080/api/items?id=7'
```

| Path | Expected result | What happens |
|---|---|---|
| `/hello` | `Hello, PACE!` | `ngx.req.get_uri_args` reads the query, `ngx.say` appends a newline. |
| `/echo` | `hello` | [echo.lua](../../conf/echo.lua) reads and prints the original bytes. |
| `/json` | `{"result":{"name":"PACE"}}` | Glaze backs `cjson` and `cjson.safe`. Invalid input here returns 400. |
| `/api/items` | `origin GET /v1/items?id=7 (demo)` | The access script validates and lowercases the tenant header before proxying. |

## Choose a phase

Remove `X-Tenant` from the last request. The access phase returns 400 before contacting the origin. Use `access_by_lua_block` or `access_by_lua_file` for this kind of decision. Streaming proxy access scripts can inspect only headers.

Generate a response with `content_by_lua_block` or `content_by_lua_file`. The two phases share `ngx.ctx` for one request. Workers cache compiled scripts separately. Common `ngx.req`, `ngx.var`, `ngx.header`, `ngx.status`, `ngx.print`, `ngx.say`, `ngx.exit` and `ngx.redirect` operations are available. Cosockets, shared dictionaries and the complete lua-resty ecosystem are outside this subset.
