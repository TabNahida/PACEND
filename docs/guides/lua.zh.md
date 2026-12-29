<!-- source-hash: cf0238928f81 -->

# 用 LuaJIT 处理请求

[English](lua.md) · [文档目录](../README.zh.md)

使用 `--lua=y` 构建。[示例配置](../../conf/openresty.conf)同时启动回环地址 9080 端口的处理器和 9081 端口的本地源站。脚本可以使用 LuaJIT 标准库，只应加载可信脚本。

```sh
xmake run pacend -c "$PWD/conf/openresty.conf"
```

在另一个终端依次测试各个 location。

```sh
curl 'http://127.0.0.1:9080/hello?name=PACE'
curl -d 'hello' http://127.0.0.1:9080/echo
curl -d '{"name":"PACE"}' http://127.0.0.1:9080/json
curl -H 'X-Tenant: Demo' 'http://127.0.0.1:9080/api/items?id=7'
```

| 路径 | 预期结果 | 处理过程 |
|---|---|---|
| `/hello` | `Hello, PACE!` | `ngx.req.get_uri_args` 读参数，`ngx.say` 自动换行。 |
| `/echo` | `hello` | [echo.lua](../../conf/echo.lua) 读取并原样输出字节。 |
| `/json` | `{"result":{"name":"PACE"}}` | `cjson` 和 `cjson.safe` 使用 Glaze。此处非法输入返回 400。 |
| `/api/items` | `origin GET /v1/items?id=7 (demo)` | 访问脚本校验租户头并转为小写，再转发请求。 |

## 选择阶段

去掉最后一条请求的 `X-Tenant`，访问阶段会直接返回 400，不访问源站。此类判断可以用 `access_by_lua_block` 或 `access_by_lua_file`。流式代理的访问脚本只能看到请求头。

用 `content_by_lua_block` 或 `content_by_lua_file` 生成响应。两个阶段在一次请求内共享 `ngx.ctx`。各 worker 分别缓存编译后的脚本。支持常用的 `ngx.req`、`ngx.var`、`ngx.header`、`ngx.status`、`ngx.print`、`ngx.say`、`ngx.exit` 和 `ngx.redirect` 操作。尚不支持 cosocket、共享字典和完整的 lua-resty 生态。
