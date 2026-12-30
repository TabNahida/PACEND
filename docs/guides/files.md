# Static files and FastCGI

[简体中文](files.zh.md) · [PACEND](../pacend/README.md)

This guide serves a directory of files with PACEND and sends one PHP script to a FastCGI service. The static part works on its own, so you can stop there if you do not use PHP.

## Set up the site

Next to `pacend`, create a directory `html` with an `index.html` of your own. Save this configuration as `site.conf`.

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

## Test the static files

```sh
curl -I http://127.0.0.1:8084/
curl -i -H 'Range: bytes=0-2' http://127.0.0.1:8084/index.html
```

The first request returns 200 with an `ETag`. The second returns 206 with only the first three bytes, which is how browsers resume downloads. Send the `ETag` value back in an `If-None-Match` header and you get 304, meaning that the browser's copy is still current.

`root` and `alias` differ in how they build the file path. For `/files/a.txt`:

| In `location /files/` | File that is read |
|---|---|
| `root html;` | `html/files/a.txt` |
| `alias html/;` | `html/a.txt` |

Know these limits before you publish a site.

- **Files above 8 MiB are not served.** The client gets a 500. Put large downloads on another server and [proxy to it](../reference/proxy.md).
- **Symbolic links are not followed** and return 404. Copy the file instead.
- PACE reads files into memory. Omit `sendfile` or set it to `off`. Keeping `sendfile on` requires [`--compat-level tuning`](../reference/nginx.md#compatibility-levels).

## Test FastCGI

This needs a running service such as PHP-FPM on port 9000 and an `app.php` in the `html` directory.

```sh
curl -i 'http://127.0.0.1:8084/app.php?id=7'
```

A 502 means that nothing answered on port 9000. If PHP reports a missing file, compare `SCRIPT_FILENAME` with the path that PHP itself sees. They differ when PHP runs in a container.

PHP-FPM often listens on a socket file instead of a port. In that case write `fastcgi_pass unix:/run/php/php-fpm.sock;` and make sure the PACEND account may open it.

The configuration runs exactly one script. All other `.php` files return 404, so an uploaded script cannot be executed. Keep this rule when you add more entry points. Without it, PHP source files would be served as plain text.

To accept POST requests, also pass the type and length of the body.

```text
fastcgi_param CONTENT_TYPE   $content_type;
fastcgi_param CONTENT_LENGTH $content_length;
```

Request and response bodies may be up to 8 MiB each. All parameters of a request together may use up to 65,535 bytes. The [directive reference](../reference/nginx.md) lists every FastCGI directive.
