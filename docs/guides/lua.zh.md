<!-- source-hash: 3d96b4479591 -->

# 用 Lua 处理请求

[English](lua.md) · [PACEND](../pacend/README.zh.md)

PACEND 可以运行 Lua 脚本，用来直接回应请求，或者在代理之前检查和修改请求。接口沿用 OpenResty 的写法，但只实现了其中一部分。这篇指南先试一遍自带的示例，再列出可用的功能。

脚本拥有 PACEND 运行账户的全部权限，请只使用你信任的脚本。

## 运行示例

PACEND 安装包自带 [conf/openresty.conf](../../conf/openresty.conf)。它用 9080 端口接收请求，另外在 9081 端口开了一个小型源站，不需要再启动其他程序。

```sh
./pacend -c conf/openresty.conf
```

在第二个终端中发送这些请求。

```sh
curl 'http://127.0.0.1:9080/hello?name=PACE'
curl -d 'hello' http://127.0.0.1:9080/echo
curl -d '{"name":"PACE"}' http://127.0.0.1:9080/json
curl -H 'X-Tenant: Demo' 'http://127.0.0.1:9080/api/items?id=7'
```

| 路径 | 响应 | 脚本做了什么 |
|---|---|---|
| `/hello` | `Hello, PACE!` | 读取查询参数，输出文本 |
| `/echo` | `hello` | 原样返回请求正文，代码在单独的文件 [echo.lua](../../conf/echo.lua) 中 |
| `/json` | `{"result":{"name":"PACE"}}` | 解析 JSON 并生成新对象，JSON 无效时返回 400 |
| `/api/items` | `origin GET /v1/items?id=7 (demo)` | 检查 `X-Tenant` 请求头，转成小写后再转发 |

去掉 `X-Tenant`，把最后一个请求再发一次。它会返回 400，请求不会到达源站。

## 选择脚本运行的位置

| 指令 | 何时运行 | 用途 |
|---|---|---|
| `access_by_lua_block`、`access_by_lua_file` | 处理请求之前 | 拒绝请求，或修改请求头 |
| `content_by_lua_block`、`content_by_lua_file` | 代替文件或代理 | 生成响应 |

访问脚本用错误状态码调用 `ngx.exit` 时，请求就此结束。脚本正常返回时，请求会继续处理。同一个请求的两种脚本可以通过 `ngx.ctx` 共享数据。

如果 location 用 `proxy_request_buffering off` 流式转发请求正文，访问脚本只能看到请求头，读不到正文。

脚本在加载配置时编译，所以 `-t` 能检查出语法错误。修改脚本文件后，需要重启或重载。

## 可用的功能

| 用途 | 函数 |
|---|---|
| 读取请求 | `ngx.req.get_method`、`get_headers`、`get_uri_args`、`get_post_args`、`read_body`、`get_body_data` |
| 修改请求 | `ngx.req.set_header`、`clear_header`，不能修改 `Host` |
| 读取变量 | `ngx.var.uri`、`request_uri`、`request_method`、`request_body`、`scheme`、`host`、`remote_addr`、`args`、`query_string`、`http_NAME`、`arg_NAME` |
| 写响应 | `ngx.status`、`ngx.header`、`ngx.print`、`ngx.say` |
| 结束请求 | `ngx.exit`、`ngx.redirect`，以及 `ngx.HTTP_BAD_REQUEST` 等常量 |
| JSON | `require "cjson"` 或 `require "cjson.safe"` |

读取正文或 POST 参数之前，要先调用 `ngx.req.read_body()`。

## 不支持的功能

迁移 OpenResty 代码之前，请先对照这份清单。

- 在 Lua 中访问网络（cosocket），以及依赖它的 `lua-resty-*` 库
- 共享字典（`ngx.shared`）。全局变量在每个请求开始时都会重置，也不能用来计数。
- `ngx.log` 和 `ngx.timer`
- 其他阶段，例如 `init_by_lua`、`rewrite_by_lua`、`header_filter_by_lua` 和 `log_by_lua`
- `lua_package_path`，以及 `content_by_lua '…'` 这种字符串写法
