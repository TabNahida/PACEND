#!/usr/bin/env python3
"""Exercise config compilation and request-time behavior without an nginx installation."""

import argparse
import gzip
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile

from integration import HOST, check, running


SITE = r"""
daemon off;
worker_processes 1;
events { worker_connections 512; multi_accept off; accept_mutex off; }
http {
    access_log off;
    map $http_x_team $team {
        default unknown;
        '' anonymous;
        demo test;
        ~*^group-(.+)$ $1;
    }
    map $host $group { hostnames; default local; *.example.test wildcard; }
    map $http_upgrade $connection_upgrade { default upgrade; '' close; }
    server {
        listen 127.0.0.1:PORT;
        server_name localhost;
        set $address "$scheme://$host";
        location / { return 200 "main"; }
        location /team { return 200 "$team $group $address"; }
        location = /alpha { expires 1h; return 200 exact; }
        location /alpha { return 200 prefix; }
        location ^~ /alpha/b { return 200 priority; }
        location /alpha/z { return 200 other; }
        location /nested/ {
            add_header X-Nested inherited;
            location /nested/inner/ { return 200 child; }
            location ~ \.txt$ { return 200 text; }
        }
        location ~ ^/alpha/(.*)$ { return 200 "match:$1"; }
        location ~* ^/ALPHA/ { return 200 icase; }
        location /legacy/ { rewrite ^/legacy/(.*)$ /target/$1?src=old last; }
        location /target/ { internal; return 200 "$uri $args $request_uri"; }
        location /perm/ { rewrite ^/perm/(.+)$ https://example.test/$1? permanent; }
        location /only {
            if ($request_method != GET) { return 405; }
            if ($arg_test ~ ^x(.+)$) { return 201 "got $1"; }
            if ($team = "anonymous") { return 403; }
            return 200 ok;
        }
        location /denied { deny 127.0.0.0/8; allow all; return 200 hidden; }
        location /local { allow 127.0.0.1; deny all; return 200 public; }
        location /gzip {
            gzip on;
            gzip_vary on;
            gzip_types text/plain;
            gzip_min_length 16;
            gzip_comp_level 4;
            return 200 "a text response ready for compression";
        }
        location /pass/ {
            proxy_pass http://127.0.0.1:PORT/pass/;
            proxy_set_header Host $host;
            proxy_set_header Upgrade $http_upgrade;
            proxy_set_header Connection $connection_upgrade;
            if ($http_x_marker = end) { return 200 "$host $uri"; }
        }
    }
}
"""


def exercise(conn):
    def get(path, body=None, code=200, method="GET", **headers):
        headers.setdefault("Host", "localhost")
        conn.request(method, path, headers=headers)
        res = conn.getresponse()
        data = res.read()
        check.assertEqual(res.status, code, f"{path} {data[:80]}")
        if body is not None:
            check.assertEqual(data.decode(), body, path)
        return res, data

    get("/team", "anonymous local http://localhost")
    get("/team", "test wildcard http://dev.example.test", Host="dev.example.test:8800", **{"X-Team": "DEMO"})
    get("/team", "Alice local http://localhost", **{"X-Team": "GROUP-Alice"})
    check.assertEqual(get("/alpha", "exact")[0].getheader("Cache-Control"), "max-age=3600")
    get("/alpha2", "prefix")
    get("/alpha/b-more", "priority")
    get("/alpha/z", "match:z")
    get("/alpha/t", "match:t")
    get("/Alpha/test", "icase")
    check.assertEqual(get("/nested/inner/a", "child")[0].getheader("X-Nested"), "inherited")
    get("/nested/inner/a.txt", "text")
    get("/target/hello", code=404)
    get("/legacy/hello?k=v", "/target/hello src=old&k=v /legacy/hello?k=v")
    res, _ = get("/perm/hello?a=1", code=301)
    check.assertEqual(res.getheader("Location"), "https://example.test/hello")
    get("/only", code=403)
    get("/only", code=405, method="POST")
    get("/only?test=x2", "got 2", 201)
    get("/only", "ok", **{"X-Team": "demo"})
    get("/local", "public")
    get("/denied", code=403)
    get("/pass/abc", "localhost /pass/abc", **{"X-Marker": "end"})
    message = "a text response ready for compression"
    res, compressed = get("/gzip", **{"Accept-Encoding": "br, gzip;q=0.75"})
    check.assertEqual(res.getheader("Content-Encoding"), "gzip")
    check.assertIn("Accept-Encoding", res.getheader("Vary"))
    check.assertEqual(gzip.decompress(compressed).decode(), message)
    res, _ = get("/gzip", message, **{"Accept-Encoding": "gzip;q=0"})
    check.assertIsNone(res.getheader("Content-Encoding"))


def stock(args, root, command):
    # Validate the exact distribution config; change only its port for unprivileged traffic.
    command = [*command, "--compat-level=tuning"]
    src = args.stock_prefix.resolve()
    for name in ("nginx.conf", "mime.types"):
        shutil.copyfile(src / "conf" / name, root / "conf" / name)
    shutil.copytree(src / "html", root / "html")
    subprocess.run([*command, "-t"], check=True, timeout=5)
    with socket.socket() as sock:
        sock.bind((HOST, 0))
        port = sock.getsockname()[1]
        path = root / "conf/nginx.conf"
        import re
        source, n = re.subn(r"(?m)^(\s*listen\s+)80;", rf"\g<1>{HOST}:{port};", path.read_text(), count=1)
        check.assertEqual(n, 1)
        path.write_text(source)
    with running([*command, "-g", "daemon off;"], port) as conn:
        for url, code in [("/", 200), ("/50x.html", 200), ("/missing", 404)]:
            conn.request("GET", url, headers={"Host": "localhost"})
            resp = conn.getresponse()
            check.assertEqual(resp.status, code)
            data = resp.read()
            if code == 200:
                check.assertEqual(data, (root / "html" / (url[1:] or "index.html")).read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend", type=Path)
    parser.add_argument("--stock-prefix", type=Path, help="optional upstream nginx distribution with conf/ and html/")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        for name in ("logs", "conf"):
            (root / name).mkdir()
        shutil.copy2(args.pacend, root / "pacend")
        (root / "nginx").symlink_to("pacend")
        command = [root / "nginx", "-p", str(root) + "/", "-c", "conf/nginx.conf"]
        with socket.socket() as sock:
            sock.bind((HOST, 0))
            port = sock.getsockname()[1]
            proxy_command = [*command, "--compat-level=behavior"]
            path = root / "conf/nginx.conf"
            for snippet in ("map $bad $bad { default 0; }", "gzip_comp_level 20;", "server { listen 8088; location ~ [ {} }"):
                path.write_text(SITE.replace("PORT", str(port)).replace("access_log off;", snippet))
                result = subprocess.run([*proxy_command, "-t"], capture_output=True, timeout=5)
                check.assertNotEqual(result.returncode, 0, snippet)
                check.assertIn(b"nginx.conf:", result.stderr)
            path.write_text(SITE.replace("PORT", str(port)))
            subprocess.run([*proxy_command, "-t"], check=True, timeout=5)
        with running(proxy_command, port) as conn:
            exercise(conn)
        if args.stock_prefix:
            stock(args, root, command)
    print("Independent nginx directives passed")


if __name__ == "__main__":
    main()
