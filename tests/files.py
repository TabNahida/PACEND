#!/usr/bin/env python3
"""Exercise static hosting, redirects and error page processing on loopback."""

import argparse
from email.utils import parsedate_to_datetime
import http.server
from pathlib import Path
import socket
import subprocess
import tempfile
import threading

from integration import HOST, Origin, check, running


class CacheOrigin(Origin):
    def end_headers(self):
        self.send_header("Cache-Control", "private")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Expires", "Thu, 01 Jan 1970 00:00:01 GMT")
        super().end_headers()


def configure(root, port, origin):
    www = root / "html"
    assets = root / "assets"
    for folder in (www, assets, www / "dir", www / "private", www / "empty", www / "scripts",
                   www / "listing", www / "listing/sub"):
        folder.mkdir()
    (www / "index.htm").write_text("welcome")
    (www / "dir/index.htm").write_text("second choice")
    (www / "dir/index.html").write_text("first choice")
    (www / "private/index.html").write_text("internal content")
    (www / "50x.html").write_text("maintenance")
    (www / "scripts/run.py").write_text("private source")
    (www / "listing/1 a.txt").write_text("one")
    (www / "listing/<A&B>.txt").write_text("two")
    (www / "listing/.hidden").write_text("hidden")
    (www / "listing/link").symlink_to(assets, target_is_directory=True)
    (assets / "index.htm").write_text("assets")
    (assets / "logo 1.txt").write_text("abcdefg")
    (assets / "link").symlink_to(www / "index.htm")
    (root / "mime.types").write_text("types { text/html html htm; text/custom txt; }")
    config = root / "nginx.conf"
    config.write_text("""
daemon off;
worker_processes 1;
events { worker_connections 1024; }
http {
    include mime.types;
    default_type application/octet-stream;
    access_log off;
    sendfile on;
    keepalive_timeout 65;
    server {
        listen 127.0.0.1:%d;
        server_name localhost;
        root html;
        index index.html index.htm;
        error_page 500 502 503 504 /50x.html;
        location = /50x.html { root html; }
        location = /failure { return 502; }
        location = /private/index.html { return 200 "handler:$args"; }
        location /assets/ { alias assets/; }
        location = /listing { expires 1h; }
        location /listing/ { autoindex on; expires 5m; }
        location /listing/sub/ { autoindex off; }
        location = /logo { alias "assets/logo 1.txt"; }
        location = /fresh { alias "assets/logo 1.txt"; expires 1h30m; max_ranges 1; etag on; }
        location = /mtime { alias "assets/logo 1.txt"; expires modified +2d; }
        location = /epoch { alias "assets/logo 1.txt"; expires epoch; }
        location = /maximum { alias "assets/logo 1.txt"; expires max; }
        location = /past { alias "assets/logo 1.txt"; expires -1h; }
        location = /no-cache { alias "assets/logo 1.txt"; expires off; etag off; max_ranges 0; }
        location = /no-tags { alias "assets/logo 1.txt"; etag off; }
        location /spa/ { try_files $uri $uri/ /index.htm; }
        location /optional/ { try_files $uri /result?$args; }
        location = /result { return 200 "$args"; }
        location /route/ { try_files $uri @app; }
        location @app { return 200 "app $request_uri"; }
        location /missing/ { try_files $uri =404; error_page 404 =200 /index.htm; }
        location /strict/ { try_files $uri =410; }
        location /scripts/ {
            try_files $uri.py =404;
            expires 1h;
            proxy_pass http://127.0.0.1:%d;
        }
        location /gone/ { error_page 404 =301 https://example.org/new; }
        location /loop/ { try_files $uri /loop/item; }
        location / { try_files $uri $uri/ =404; }
    }
}
""" % (port, origin))
    return config


def exercise(conn):
    def request(path, expected=None, status=200, method="GET", **headers):
        conn.request(method, path, headers={"Host": "localhost", **headers})
        response = conn.getresponse()
        body = response.read()
        check.assertEqual(response.status, status, f"{method} {path} -> {body!r}")
        if expected is not None:
            check.assertEqual(body, expected, f"{method} {path}")
        return response.headers

    request("/", b"welcome")
    request("/dir/", b"first choice")
    check.assertEqual(request("/dir?q=1", status=301)["Location"], "/dir/?q=1")
    request("/empty/", status=403)
    request("/private/?q=test", b"handler:q=test")
    request("/private/?q=post", b"handler:q=post", method="POST")
    request("/dir", status=301, method="POST")
    request("/index.htm", status=405, method="POST")
    request("/assets/absent", status=404, method="POST")
    check.assertEqual(request("/listing", status=301)["Cache-Control"], "max-age=3600")
    conn.request("GET", "/listing/", headers={"Host": "localhost"})
    response = conn.getresponse()
    listing = response.read()
    check.assertEqual(response.status, 200)
    check.assertEqual(response.headers.get_all("Cache-Control"), ["max-age=300"])
    check.assertIsNotNone(parsedate_to_datetime(response.headers["Expires"]))
    check.assertIn(b'Index of /listing/', listing)
    check.assertIn(b'1%20a.txt', listing)
    check.assertLess(listing.index(b'sub/'), listing.index(b'1%20a.txt'))
    check.assertIn(b'&lt;A&amp;B&gt;.txt', listing)
    for excluded in (b'.hidden', b'link/', b'<A&B>'):
        check.assertNotIn(excluded, listing)
    check.assertEqual(request("/listing/", b"", method="HEAD")["Content-Length"], str(len(listing)))
    request("/listing/sub/", status=403)
    request("/listing/link/", status=404)
    request("/listing/link/logo%201.txt", status=404)
    headers = request("/assets/logo%201.txt", b"abcdefg")
    check.assertEqual(headers["Content-Type"], "text/custom")
    check.assertNotIn("Cache-Control", headers)
    check.assertNotIn("Expires", headers)
    request("/assets/logo%201.txt", b"", 304, **{"If-None-Match": headers["ETag"]})
    request("/assets/logo%201.txt", b"bc", 206, Range="bytes=1-2")
    request("/assets/", b"assets")
    request("/assets/link", status=404)
    request("/logo", b"abcdefg")
    check.assertEqual(request("/logo", b"", method="HEAD")["Content-Length"], "7")
    fresh = request("/fresh", b"bc", 206, Range="bytes=1-2")
    check.assertEqual(fresh["Cache-Control"], "max-age=5400")
    check.assertEqual(fresh["ETag"], headers["ETag"])
    check.assertIsNotNone(parsedate_to_datetime(fresh["Expires"]))
    unchanged = request("/fresh", b"", 304, **{"If-None-Match": fresh["ETag"]})
    check.assertEqual(unchanged.get_all("Cache-Control"), ["max-age=5400"])
    check.assertEqual(unchanged["ETag"], fresh["ETag"])
    check.assertIsNotNone(parsedate_to_datetime(unchanged["Expires"]))
    for key in ("Content-Type", "Content-Length", "Accept-Ranges"):
        check.assertNotIn(key, unchanged)
    modified = request("/mtime", b"abcdefg")
    delta = parsedate_to_datetime(modified["Expires"]) - parsedate_to_datetime(modified["Last-Modified"])
    check.assertEqual(delta.total_seconds(), 172800)
    check.assertTrue(modified["Cache-Control"].startswith("max-age="))
    check.assertEqual(request("/epoch")["Expires"], "Thu, 01 Jan 1970 00:00:01 GMT")
    check.assertEqual(request("/maximum")["Cache-Control"], "max-age=315360000")
    check.assertEqual(request("/past")["Cache-Control"], "no-cache")
    plain = request("/no-cache", b"abcdefg", Range="bytes=1-2", **{"If-None-Match": fresh["ETag"]})
    for key in ("Expires", "Cache-Control", "ETag", "Content-Range", "Accept-Ranges"):
        check.assertNotIn(key, plain)
    request("/no-tags", b"", 304, **{"If-Modified-Since": fresh["Last-Modified"]})
    request("/no-tags", b"abcdefg", **{"If-Modified-Since": fresh["Last-Modified"],
                                        "If-None-Match": fresh["ETag"]})
    request("/no-tags", b"abcdefg", Range="bytes=1-2", **{"If-Range": fresh["ETag"]})
    request("/no-tags", b"bc", 206, Range="bytes=1-2")
    request("/failure", b"maintenance", 502)
    request("/failure", b"maintenance", 502, method="POST")
    request("/spa/nonexistent", b"welcome")
    request("/optional/missing?x=2", b"x=2")
    request("/route/item?a=1", b"app /route/item?a=1")
    request("/missing/item", b"welcome")
    request("/strict/item", status=410)
    proxied = request("/scripts/run?q=1", b"GET /scripts/run.py?q=1\n")
    check.assertEqual(proxied.get_all("Cache-Control"), ["max-age=3600"])
    check.assertEqual(len(proxied.get_all("Expires")), 1)
    check.assertNotEqual(proxied["Expires"], "Thu, 01 Jan 1970 00:00:01 GMT")
    request("/scripts/absent", status=404)
    check.assertEqual(request("/gone/item", status=301)["Location"], "https://example.org/new")
    request("/loop/item", status=500)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp, http.server.ThreadingHTTPServer((HOST, 0), CacheOrigin) as origin:
        with socket.socket() as reservation:
            reservation.bind((HOST, 0))
            port = reservation.getsockname()[1]
            config = configure(Path(tmp).resolve(), port, origin.server_port)
            command = [args.pacend, "-c", config]
            source = config.read_text()
            for wrong in ("try_files $uri;", "sendfile maybe;", "error_page 200 /ok;", "etag maybe;",
                          "expires never;", "expires 99999999999999y;", "max_ranges 2;",
                          "root html; alias html/;", "try_files $not_a_file =404;"):
                config.write_text(source.replace("try_files $uri =410;", wrong))
                result = subprocess.run([*command, "-t"], capture_output=True, text=True, timeout=5)
                check.assertNotEqual(result.returncode, 0, wrong)
            config.write_text(source)
            subprocess.run([*command, "-t"], check=True, timeout=5)
        thread = threading.Thread(target=origin.serve_forever, daemon=True)
        thread.start()
        try:
            with running(command, port) as conn:
                exercise(conn)
        finally:
            origin.shutdown()
            thread.join()
    print("Static hosting and internal redirect tests passed")


if __name__ == "__main__":
    main()
