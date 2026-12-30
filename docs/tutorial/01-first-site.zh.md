<!-- source-hash: 48023e43722c -->

# PACEND 第一课 · 启动站点，修改路由

[English](01-first-site.md) · [PACEND](../pacend/README.zh.md)

这一课先运行自带的站点，看看每个响应来自配置中的哪一行，再自己写一条路由。最后故意把配置写错，看 PACEND 会怎么提示。

你需要两个终端、curl，以及[解压好的 PACEND 安装包](../install.zh.md)。所有操作都在本机进行。

## 1. 校验并启动

在终端 A 中进入解压后的目录。

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

第一条命令只校验配置，结尾应当是 `test is successful`。第二条启动服务器，并一直在前台运行。

如果提示端口被占用，说明 8080 上已经有别的程序。可以停掉它，也可以在同一目录下复制一份 `conf/nginx.conf`，修改副本里的 `listen` 端口，再用副本启动。

> 如果你是[从源码构建](../reference/build.zh.md)的，把 `./pacend` 换成 `xmake run pacend`，配置文件写完整路径，例如 `"$PWD/conf/nginx.conf"`。

## 2. 对照配置看响应

在终端 B 中发送三个请求。

```sh
curl http://127.0.0.1:8080/
curl http://127.0.0.1:8080/health
curl http://127.0.0.1:8080/status
```

打开 [conf/nginx.conf](../../conf/nginx.conf) 对照着看。

| 请求 | 响应 | 由什么产生 |
|---|---|---|
| `/` | 含有 `PACEND` 的 HTML 页面 | `root html` 指向配置文件旁边的 `html` 目录，`index` 选中 `index.html` |
| `/health` | `ok` | `location = /health` 返回固定文本 |
| `/status` | 含有 `"workers":2` 的 JSON | `pacend_status` 返回实时计数，多请求几次，`requests` 会增加 |

在终端 A 按 Ctrl+C。服务器会先处理完手上的请求再退出。

## 3. 写一条路由

把下面的完整配置保存为 `local.conf`，放在 `pacend` 旁边。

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

在终端 A 中先校验，通过后才会启动。

```sh
./pacend -t -c local.conf && ./pacend -c local.conf
```

在终端 B 中请求两个只差一个斜杠的路径。

```sh
curl -i http://127.0.0.1:8088/health
curl -i http://127.0.0.1:8088/health/
```

第一个返回 200 和 `ready`，第二个返回 404。原因是 `location = /health` 中的 `=` 只接受完全相同的路径。去掉 `=` 之后，所有以 `/health` 开头的路径都会匹配。

## 4. 故意写错

停止服务器，把 `local.conf` 中的 `return` 改成 `retun`，再校验一次。

```sh
./pacend -t -c local.conf
```

错误信息会指出文件、行号和不认识的指令。改回来后重新校验即可。校验不会占用端口，所以随时都能运行，服务器正在运行时也没关系。

**下一课** · [追踪反向代理](02-proxy.zh.md)
