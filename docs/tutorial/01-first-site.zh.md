<!-- source-hash: 56ab1c366ce2 -->

# 01 · 启动本地站点

[English](01-first-site.md) · [文档目录](../README.zh.md)

本节会启动一个静态站点，并读取 JSON 状态。请在项目根目录操作，准备 Git、xmake 3.0+ 和 C++23 工具链。示例使用无需提权的回环端口。

## 编译程序

```sh
xmake f -y -m release --nginx_compat=y
xmake build -y pacend
xmake run pacend -v
```

应看到 `pacend/0.2.0-alpha.1` 和 `PACE/1.4.1`，默认构建还会显示 `LuaJIT`。如果报依赖版本不存在，先[更新包仓库](../reference/build.zh.md)，检查本地配方。

## 先检查，再监听

```sh
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

第一条命令应输出 `test is successful`。第二条才会尝试绑定端口。打开[配置](../../conf/nginx.conf)可以看到两个精确匹配，分别处理健康检查和状态查询。前缀路由的 `root html` 相对配置目录解析，因此 `/` 返回 [conf/html/index.html](../../conf/html/index.html)。

## 验证并修改一处配置

在第二个终端执行以下请求。预期依次看到 HTML 标题、`ok` 和含 `"workers":2` 的 JSON。计数会随请求变化。

```sh
curl -fsS http://127.0.0.1:8080/
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

按 Ctrl+C 停机。把下面的完整配置保存到空目录中的 `local.conf`，用绝对路径替换上面两条命令的配置路径。访问 8088 端口的 `/health`，确认返回 `ready`。再试着把 `return` 写成 `retun` 并执行 `-t`，看报错如何标明文件和行号。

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

**下一步** · [跟踪代理请求](02-proxy.zh.md) · [故障排查](../diagnostics/README.zh.md)
