# Serve files and pass one script to FastCGI

[简体中文](files.zh.md) · [Documentation](../README.md)

Create `html/index.html` beside `site.conf`. Save the configuration below and run `pacend -t -c site.conf`, then `pacend -c site.conf`. The static site works without PHP.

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

## Check the file path

Expect 200 for the index and 206 for a nonempty file with a single satisfiable range. Copy the ETag into `If-None-Match` and retry without Range to check for 304. `root` appends the URI. A prefix `alias` replaces the matched prefix. Use `internal` for targets that external requests should never reach directly.

PACE reads and buffers files synchronously with an 8 MiB default limit. Symlinks are not followed. `sendfile on` does not activate kernel zero-copy.

## Check the FastCGI boundary

The last request needs a running responder with access to the same absolute script path. Check its log for `SCRIPT_FILENAME` and `QUERY_STRING`. For a local socket use `fastcgi_pass unix:/run/php/php-fpm.sock;` and check the service account's permissions.

Only the exact entry point runs. Keep other source files outside the public tree. For POST, configure the request body parameters expected by the application. See [directive limits](../reference/nginx.md) and the [protocol tests](../../tests/fastcgi.py).

Each request uses a separate connection with per-stage deadlines. The parameter block is limited to 65,535 bytes. Request and response buffers are limited to 8 MiB each. Use `fastcgi_index` for directory requests.
