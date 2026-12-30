<!-- source-hash: 2a69dc34409d -->

# PACEND 第一课 · 启动站点，修改路由

[English](01-first-site.md) · [PACEND](../pacend/README.zh.md)

准备两个终端和 curl。先运行随包站点，找到响应对应的文件，再自己写一条路由。全程使用回环地址和普通用户可用的端口。

## 1. 检查配置并启动服务器

在终端 A 进入[集成包解压目录](../pacend/README.zh.md)。已经按源码构建步骤启动服务的读者直接进入第 2 步。

```sh
./pacend -v
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

版本输出会列出 PACEND、PACE 和 LuaJIT。v0.1.0-alpha.2 发行包链接 PACE 1.4.1，当前源码使用 PACE 1.5.0-alpha.1。

先看 `-t` 是否返回 `test is successful`，校验通过后再启动。只有最后一条命令会绑定端口。若端口冲突，可以停止占用 8080 的其他示例，或在 [conf/nginx.conf](../../conf/nginx.conf) 旁边复制一份配置，修改其中的 `listen` 端口。用副本启动，并在第 2 步访问新端口。

## 2. 对照响应阅读配置

在终端 B 发送三个请求。

```sh
curl -fsS http://127.0.0.1:8080/
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

| 路径 | 预期结果 | 原因 |
|---|---|---|
| `/` | HTML 中含 `<h1>PACEND</h1>` | `root html` 从配置文件所在目录解析，`index index.html` 选中[首页](../../conf/html/index.html)。 |
| `/health` | `ok` | 精确匹配的路由返回固定字符串。 |
| `/status` | JSON 中含 `"workers":2` | `pacend_status` 读取实时计数。重复请求，观察 `requests` 增加。 |

在终端 A 按 Ctrl+C，等待前台服务处理完在途请求后退出。

## 3. 试一条精确匹配规则

在可执行文件所在目录把以下完整配置保存为 `local.conf`，保留原示例。

```nginx
events {}
http {
    server {
        listen 127.0.0.1:8088;
        location = /health {
            default_type text/plain;
            return 200 "ready\n";
        }
    }
}
```

在终端 A 运行以下命令，校验通过才会启动。

```sh
./pacend -t -c local.conf && ./pacend -c local.conf
```

在终端 B 比较两个只差末尾斜杠的路径。

```sh
curl -i http://127.0.0.1:8088/health
curl -i http://127.0.0.1:8088/health/
```

第一个请求返回 200 和 `ready`。第二个返回 404，因为 `location = /health` 要求路径完全匹配。

## 4. 定位配置错误

按 Ctrl+C 停止服务。把 `local.conf` 中的 `return` 改成 `retun`，运行 `./pacend -t -c local.conf`。根据错误信息里的文件名和行号找到对应位置，改回 `return`，再次校验。反复校验都不会占用 8088 端口。

**下一课** · [追踪反向代理](02-proxy.zh.md) · [故障排查](../diagnostics/README.zh.md)
