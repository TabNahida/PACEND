<!-- source-hash: e8f31244f079 -->

# 静态文件与 FastCGI

[English](files.md) · [PACEND](../pacend/README.zh.md)

这篇指南用 PACEND 对外提供一个文件目录，再把一个 PHP 脚本交给 FastCGI 服务处理。静态文件部分可以单独使用，不用 PHP 的话做到那里就行。

## 准备站点

在 `pacend` 旁边创建 `html` 目录，放入你自己的 `index.html`，再把下面的配置保存为 `site.conf`。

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
./pacend -t -c site.conf && ./pacend -c site.conf
```

## 测试静态文件

```sh
curl -I http://127.0.0.1:8084/
curl -i -H 'Range: bytes=0-2' http://127.0.0.1:8084/index.html
```

第一个请求返回 200，并带有 `ETag`。第二个返回 206，只包含前三个字节，浏览器就是用这种方式续传下载的。把 `ETag` 的值放进 `If-None-Match` 请求头再发一次，会得到 304，表示浏览器手里的副本仍然是最新的。

`root` 和 `alias` 拼接文件路径的方式不同。以请求 `/files/a.txt` 为例：

| `location /files/` 中的写法 | 实际读取的文件 |
|---|---|
| `root html;` | `html/files/a.txt` |
| `alias html/;` | `html/a.txt` |

上线前请了解这些限制。

- **超过 8 MiB 的文件无法提供**，客户端会收到 500。大文件请放到另一台服务器，再[代理过去](../reference/proxy.zh.md)。
- **不会跟随符号链接**，访问时返回 404，请改为复制文件。
- PACE 会把文件读入内存。可以省略 `sendfile` 或写成 `sendfile off`。保留 `sendfile on` 需要 [`--compat-level tuning`](../reference/nginx.zh.md#兼容级别)。

## 测试 FastCGI

这一步需要 PHP-FPM 之类的服务运行在 9000 端口，并且 `html` 目录中有 `app.php`。

```sh
curl -i 'http://127.0.0.1:8084/app.php?id=7'
```

返回 502 说明 9000 端口没有响应。如果 PHP 提示找不到文件，请对比 `SCRIPT_FILENAME` 和 PHP 自己看到的路径。PHP 运行在容器里时，两者往往不同。

PHP-FPM 经常监听套接字文件而不是端口。这时写成 `fastcgi_pass unix:/run/php/php-fpm.sock;`，并确认运行 PACEND 的账户有权限打开它。

这份配置只允许执行一个脚本，其他 `.php` 文件一律返回 404，这样即使有人上传了脚本，也无法运行。以后增加其他入口时，请保留这条规则。没有它，PHP 源码会以纯文本的形式公开出去。

需要接收 POST 请求时，还要传递正文的类型和长度。

```text
fastcgi_param CONTENT_TYPE   $content_type;
fastcgi_param CONTENT_LENGTH $content_length;
```

请求和响应的正文各不超过 8 MiB，一个请求的所有参数合计不超过 65,535 字节。全部 FastCGI 指令见[指令参考](../reference/nginx.zh.md)。
