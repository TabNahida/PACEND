<!-- source-hash: 8298307cf22c -->

# 静态文件与 FastCGI

[English](files.md) · [文档目录](../README.zh.md)

在 `site.conf` 旁创建 `html/index.html`。保存下面的配置，先执行 `pacend -t -c site.conf`，再执行 `pacend -c site.conf`。静态站点可以独立于 PHP 运行。

```nginx
events {}
http {
    server {
        listen 127.0.0.1:8084;
        root html;
        index index.html;
        location / { try_files $uri $uri/ =404; }
        location = /app.php {
            fastcgi_param SCRIPT_FILENAME $document_root$fastcgi_script_name;
            fastcgi_param REQUEST_METHOD $request_method;
            fastcgi_param QUERY_STRING $query_string;
            fastcgi_pass 127.0.0.1:9000;
        }
        location ~ \.php$ { return 404; }
    }
}
```

```sh
curl -I http://127.0.0.1:8084/
curl -i -H 'Range: bytes=0-2' http://127.0.0.1:8084/index.html
curl -i 'http://127.0.0.1:8084/app.php?id=7'
```

## 检查文件路径

首页应返回 200。对非空文件请求一个有效范围应得到 206。去掉 Range，把 ETag 的值放入 `If-None-Match` 再请求，检查是否返回 304。`root` 拼接 URI，前缀 location 中的 `alias` 替换已匹配的前缀。只允许内部跳转的目标可加 `internal`。

PACE 同步读取并缓冲文件，默认上限 8 MiB，不跟随符号链接。`sendfile on` 不会启用内核零拷贝。

## 检查 FastCGI 边界

最后一条请求需要运行中的 FastCGI 服务，且它能按相同绝对路径读取脚本。在服务端日志核对 `SCRIPT_FILENAME` 和 `QUERY_STRING`。使用本机套接字时可改为 `fastcgi_pass unix:/run/php/php-fpm.sock;`，同时检查运行账户的访问权限。

示例只执行精确匹配的入口。其他源码应放在公开目录之外。接入 POST 时按应用要求补齐请求体参数。详见[指令限制](../reference/nginx.zh.md)和[协议测试](../../tests/fastcgi.py)。

每个请求单独建立连接，超时按阶段计时。参数区上限为 65,535 字节，请求与响应缓冲上限各为 8 MiB。目录请求可使用 `fastcgi_index`。
