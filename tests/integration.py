#!/usr/bin/env python3
"""Exercise a PACEND binary over HTTP/1.1 using only the Python standard library."""

import argparse
from collections import Counter
import contextlib
import http.client
import http.server
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import threading
import time
import unittest


HOST = "127.0.0.1"
check = unittest.TestCase()
RELAY_THRESHOLD = 128 * 1024
RELAY_BODY = bytes(range(256)) * (RELAY_THRESHOLD // 256 + 1)
LUA = """
    location /lua {
        add_header X-Phase tested always;
        access_by_lua_block {
            if ngx.var.arg_key ~= 'ok' then return ngx.exit(ngx.HTTP_FORBIDDEN) end
            ngx.req.set_header('X-User', 'alice')
            ngx.ctx.greeting = ngx.req.get_method()
            ngx.header['X-Access'] = 'passed'
            ngx.exit(ngx.OK)
        }
        content_by_lua_block {
            ngx.header['X-User'] = ngx.var.http_x_user
            ngx.say(ngx.ctx.greeting, ' ', ngx.req.get_uri_args().name)
        }
    }
    location /guard/ {
        add_header X-Guard strict always;
        access_by_lua_block {
            if ngx.var.arg_key ~= 'ok' then return ngx.exit(403) end
            ngx.req.set_header("X-User", "bob")
        }
        proxy_pass http://backend/headers/;
    }
    location /json {
        content_by_lua_block {
            local json = require 'cjson.safe'
            local obj, err = json.decode(ngx.req.get_body_data())
            if err then return ngx.exit(400) end
            ngx.header.content_type = "application/json"
            ngx.print(require('cjson').encode({result=obj, missing=json.null}))
        }
    }
    location /isolation {
        content_by_lua_block {
            calls = (calls or 0) + 1
            if ngx.var.arg_error then error('test error') end
            ngx.print(calls)
        }
    }
    location /script { content_by_lua_file handler.lua; }
"""


class Origin(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.path.startswith(("/relay/", "/original/relay/", "/buffer/relay/")):
            name = self.path.rsplit("/", 1)[1]
            size = int(name) if name.isdecimal() else RELAY_THRESHOLD
            if name == "short-below":
                size -= 1
            self.send_response(200)
            self.send_header("Content-Length", str(size))
            self.send_header("X-Host", self.headers["Host"])
            self.end_headers()
            if size > len(RELAY_BODY):
                self.close_connection = True
                return
            if self.command == "HEAD":
                return
            self.wfile.write(RELAY_BODY[:1024])
            if name.startswith("short"):
                self.close_connection = True
                return
            if name == "pause" and not self.server.resume_relay.wait(10):
                self.close_connection = True
                return
            self.wfile.write(RELAY_BODY[1024:size])
            return
        payload = f"{self.command} {self.path}\n".encode() + body
        if self.path.startswith("/headers/"):
            fields = " ".join(self.headers.get(name, "-") for name in ("Host", "X-Original", "X-User"))
            payload = fields.encode() + b"\n" + payload
        if self.path == "/forwarded":
            payload = (" ".join(self.headers.get(name, "-") for name in
                                ("X-Real-IP", "X-Forwarded-For", "X-Forwarded-Proto"))).encode()
        if self.path.startswith("/off/hold/"):
            self.server.busy.wait(timeout=5)
            self.server.release.wait(timeout=5)
        if self.path.startswith(("/cache/", "/off/")):
            self.server.hits[self.path] += 1
            payload = f"{self.path} {self.server.hits[self.path]}".encode()
            if self.path == "/cache/authority":
                payload += f" {self.headers.get('Host')} {self.headers.get('X-Forwarded-Host')}".encode()
        self.send_response(404 if self.path == "/missing-origin" else 200)
        if self.path.startswith("/redirect/"):
            self.send_header("Location", "http://internal/base/page?a=1")
            self.send_header("Refresh", "2; URL=http://internal/base/next")
        self.send_header("X-Origin", "present")
        if self.path.startswith(("/cache/", "/off/")):
            policy = {"/cache/private": "private, max-age=60", "/cache/nostore": "no-store"}
            self.send_header("Cache-Control", policy.get(self.path, "public, max-age=60"))
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(payload)

    do_POST = do_GET
    do_HEAD = do_GET

    def log_message(self, *args):
        pass


def configure(binary, root, port, upstream, down, lua):
    (root / "www").mkdir()
    (root / "www/home.txt").write_bytes(b"welcome")
    (root / "www/test.dat").write_bytes(b"data")
    (root / "mime.types").write_text("types { text/custom txt; }")
    (root / "handler.lua").write_text(
        "ngx.req.read_body(); ngx.status = 201; ngx.print(ngx.req.get_body_data())"
    )
    path = root / "nginx.conf"
    command = [binary, "-c", str(path)]
    invalid = [
        f"listen {HOST}:{port}; unsupported_option on;",
        f"listen {HOST}:{port}; return 200 $unknown;",
        f"listen {HOST}:{port}; location / {{ add_header Content-Length 100; }}",
        f"listen {HOST}:{port}; location / {{ return 200; }} location / {{ return 201; }}",
        f"listen {HOST}:{port} ssl; ssl_certificate absent.pem; ssl_certificate_key absent.key;",
        f"listen {HOST}:{port}; location / {{ content_by_lua_block {{ "
        + ("local x =" if lua else "ngx.say('ok')") + " } }",
    ]
    for snippet in invalid:
        path.write_text("events {} http { server { " + snippet + " } }")
        test = subprocess.run([*command, "-t"], capture_output=True, text=True, timeout=5)
        check.assertEqual(test.returncode, 1, f"{snippet}\n{test.stderr}")
        check.assertTrue(test.stderr.strip(), f"missing diagnostic for {snippet}")

    command.extend(["--compat-level", "behavior"])
    cache = f"""
    proxy_cache_path "{root}/cache" levels=1:2 keys_zone=api:16m max_size=1g inactive=60m use_temp_path=off;
    upstream group {{
        server {HOST}:{down} down;
        server {HOST}:{upstream} max_conns=2 max_fails=1 fail_timeout=5s;
        keepalive 2;
    }}
    server {{
        listen {HOST}:{port};
        server_name cache.test alias.test;
        proxy_set_header Host Origin.Example:80;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_cache api;
        proxy_cache_valid 200 30s;
        proxy_cache_methods GET HEAD;
        proxy_cache_convert_head on;
        location /cache/ {{ proxy_hide_header X-Origin; proxy_pass http://group$request_uri; }}
        location = /headers/child {{
            proxy_cache off;
            proxy_set_header X-User child;
            proxy_pass http://{HOST}:{upstream};
        }}
        location /prefix/ {{ rewrite ^ /off/target last; }}
        location /off/ {{ proxy_cache off; proxy_pass http://group$request_uri; }}
    }}
    """
    for valid, bad in [
        ("proxy_cache api", "proxy_cache missing"),
        ("max_conns=2", "max_conns=invalid"),
        ("max_fails=1", "max_fails=2"),
        ("fail_timeout=5s", "fail_timeout=never"),
        ("down;", "max_conns=3 max_fails=1 fail_timeout=5s;"),
        ("keys_zone=api:16m", "keys_zone=api:invalid"),
        ("use_temp_path=off", "use_temp_path=maybe"),
    ]:
        path.write_text("events {} http {" + cache.replace(valid, bad) + "}")
        test = subprocess.run([*command, "-t"], capture_output=True, text=True, timeout=5)
        check.assertEqual(test.returncode, 1, bad)
        check.assertIn(str(path), test.stderr, bad)

    path.write_text("""
worker_processes 1;
events { worker_connections 256; }
http {
    root www;
    client_max_body_size 256k;
    include mime.types;
    default_type application/octet-stream;
    upstream backend { server 127.0.0.1:%d; keepalive 16; }
    server {
        listen 127.0.0.1:%d;
        server_name localhost;
        index home.txt;
        location / { }
        location /api { return 200 short; }
        location /api/v1 {
            add_header X-Uri $uri;
            return 200 "$request_method:$uri:$arg_id";
        }
        location = /api/v1 { return 200 exact; }
        location /rewrite/ {
            proxy_pass http://backend/base/;
            proxy_buffering off;
            proxy_request_buffering off;
        }
        location /original/ { proxy_pass http://backend; }
        location /redirect/ {
            proxy_redirect http://internal/base/ https://public.example/app/;
            proxy_redirect http://internal/ https://fallback.example/;
            proxy_pass http://backend;
            proxy_buffering off;
            add_header X-Redirect yes;
            location /redirect/buffered { proxy_buffering on; proxy_pass http://backend; }
            location /redirect/raw { proxy_redirect off; proxy_pass http://backend; }
        }
        location = /headers/fixed {
            proxy_pass http://backend$request_uri;
            proxy_set_header Host fixed.example;
        }
        location = /headers/alias { rewrite ^ /headers/fixed last; }
        location = /headers/uri {
            proxy_pass http://backend$request_uri;
            proxy_set_header Host $host;
        }
        location /headers/break/ {
            rewrite ^ /changed?new=value? break;
            proxy_pass http://backend$request_uri;
            proxy_set_header Host fixed.example;
            proxy_set_header X-Original $request_uri;
            proxy_set_header X-User $uri$is_args$args;
        }
        location = /headers/hide {
            proxy_pass http://backend;
            proxy_hide_header x-origin;
            expires 2m;
        }
        location = /forwarded {
            proxy_pass http://backend;
            proxy_set_header Host $host;
            proxy_set_header X-Real-IP $remote_addr;
            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
            proxy_set_header X-Forwarded-Proto $scheme;
        }
        location /headers/ {
            proxy_pass http://backend;
            proxy_set_header Host origin.test;
            proxy_set_header X-Original $host;
            add_header X-Proxy pass;
        }
        location /buffered/ {
            proxy_buffering on;
            proxy_request_buffering on;
            proxy_pass http://backend/;
        }
        location = /redirect { return 302 /new$is_args$args; }
        location = /status { pacend_status; }
        %s
    }
    server {
        listen 127.0.0.1:%d;
        server_name other.test;
        location / { return 200 named; }
    }
    server {
        listen 127.0.0.1:%d;
        server_name relay.test;
        proxy_buffering off;
        proxy_set_header Host relay-origin.test;
        add_header X-Relay enabled;
        location /relay/ { proxy_pass http://backend; }
        location /missing-origin { proxy_pass http://backend; }
        location /relay/always/ { add_header X-Relay error always; proxy_pass http://backend; }
        location /buffer/ { proxy_buffering on; proxy_pass http://backend; }
    }
    %s
}
""" % (upstream, port, LUA if lua else "", port, port, cache))
    subprocess.run([*command, "-t"], check=True, timeout=5)
    return command


@contextlib.contextmanager
def running(command, port):
    process = subprocess.Popen(command)
    try:
        deadline = time.monotonic() + 5
        while process.poll() is None and time.monotonic() < deadline:
            try:
                with socket.create_connection((HOST, port), timeout=1):
                    break
            except ConnectionRefusedError:
                time.sleep(0.025)
        else:
            raise RuntimeError(f"PACEND failed to listen on port {port}, exit={process.poll()}")
        with contextlib.closing(http.client.HTTPConnection(HOST, port, timeout=5)) as conn:
            yield conn
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            raise
    check.assertEqual(process.returncode, 0, "PACEND did not shut down cleanly")


def exercise(conn, lua, origin):
    def request(path, expected=None, *, method="GET", data=None, status=200, **headers):
        headers.setdefault("Host", "localhost")
        conn.request(method, path, body=data, headers=headers)
        response = conn.getresponse()
        body = response.read()
        check.assertEqual(response.status, status, f"{method} {path}: {body[:100]!r}")
        if expected is not None:
            check.assertEqual(body, expected, f"{method} {path}")
        return response.headers, body

    for kind in ("stream", "buffered", "raw"):
        target = "http://internal/base/" if kind == "raw" else "https://public.example/app/"
        fields, _ = request("/redirect/" + kind)
        check.assertEqual(fields["Location"], target + "page?a=1")
        check.assertEqual(fields["Refresh"], "2; URL=" + target + "next")
        check.assertEqual(fields["X-Redirect"], "yes")

    headers, _ = request("/", b"welcome")
    check.assertEqual(headers["Content-Type"], "text/custom")
    headers, _ = request("/test.dat", b"data")
    check.assertEqual(headers["Content-Type"], "application/octet-stream")
    first = conn.sock
    check.assertIsNotNone(first, "expected keep-alive")
    headers, _ = request("/home.txt", b"", method="HEAD")
    check.assertEqual(headers["Content-Length"], "7")
    check.assertIs(conn.sock, first, "connection not reused")
    headers, _ = request("/home.txt", b"elc", status=206, Range="bytes=1-3")
    check.assertEqual(headers["Content-Range"], "bytes 1-3/7")
    request("/", b"named", Host="other.test")
    request("/api2", b"short")
    request("/%61pi//v1", b"exact")
    request("/api/v1?id=1", b"exact")
    headers, _ = request("/api/v1/users?a=b&id=42", b"GET:/api/v1/users:42")
    check.assertEqual(headers["X-Uri"], "/api/v1/users")
    headers, _ = request("/redirect?test", status=302)
    check.assertEqual(headers["Location"], "/new?test")

    request("/original/a?x=1", b"GET /original/a?x=1\n")
    fixed = b"fixed.example - -\nGET /headers/fixed\n"
    headers, _ = request("/headers/fixed", fixed)
    check.assertEqual(headers["X-Origin"], "present")
    request("/headers/fixed", fixed, Host="fixed.example")
    request("/headers/fixed", fixed, Host="fixed.example:8888")
    request("/headers/alias?test=1", b"fixed.example - -\nGET /headers/alias?test=1\n", Host="fixed.example")
    request("/headers/ur%69?test=1%2F2", b"localhost - -\nGET /headers/ur%69?test=1%2F2\n")
    request("/headers/uri?test=2", b"localhost - -\nPOST /headers/uri?test=2\na\0b",
            Host="localhost:8888", method="POST", data=b"a\0b")
    original = "/headers/break/%61?old=1%2F2"
    request(original, f"fixed.example {original} /changed?new=value\nPOST {original}\n".encode() + b"body",
            method="POST", data=b"body")
    headers, _ = request("/headers/hide")
    check.assertNotIn("X-Origin", headers)
    check.assertEqual(headers["Cache-Control"], "max-age=120")
    request("/forwarded", b"127.0.0.1 127.0.0.1 http")
    headers, _ = request("/headers/", b"origin.test localhost -\nGET /headers/\n")
    check.assertEqual(headers["X-Proxy"], "pass")
    request("/buffered/file?q=ok", b"GET /file?q=ok\n")
    # An inherited "off" lets a fixed-length GET reach the client before EOF.
    conn.request("GET", "/relay/pause", headers={"Host": "relay.test"})
    try:
        reply = conn.getresponse()
        check.assertEqual(reply.status, 200)
        check.assertEqual(reply.getheader("X-Host"), "relay-origin.test")
        check.assertEqual(reply.getheader("X-Relay"), "enabled")
        check.assertEqual(reply.read(1024), RELAY_BODY[:1024])
    finally:
        origin.resume_relay.set()
    check.assertEqual(reply.read(), RELAY_BODY[1024:RELAY_THRESHOLD])
    sock = conn.sock
    check.assertIsNotNone(sock)
    for size in (RELAY_THRESHOLD - 1, RELAY_THRESHOLD, RELAY_THRESHOLD + 1):
        headers, _ = request(f"/relay/{size}", RELAY_BODY[:size], Host="relay.test")
        check.assertEqual(headers["Content-Length"], str(size))
        check.assertEqual(headers["X-Relay"], "enabled")
        check.assertNotIn("Transfer-Encoding", headers)
        check.assertIs(conn.sock, sock)
    headers, _ = request("/relay/head", b"", method="HEAD", Host="relay.test")
    check.assertEqual(headers["X-Relay"], "enabled")
    headers, _ = request("/relay/short-below", status=502, Host="relay.test")
    check.assertNotIn("X-Relay", headers)
    headers, _ = request("/missing-origin", status=404, Host="relay.test")
    check.assertNotIn("X-Relay", headers)
    headers, _ = request("/relay/always/short-below", status=502, Host="relay.test")
    check.assertEqual(headers["X-Relay"], "error")
    request(f"/relay/{8 * 1024 * 1024 + 1}", status=502, Host="relay.test")
    # An explicit override and an unspecified directive retain pre-commit errors.
    request("/buffer/relay/short", status=502, Host="relay.test")
    request("/original/relay/short", status=502)
    with contextlib.closing(http.client.HTTPConnection(HOST, conn.port, timeout=5)) as short:
        short.request("GET", "/relay/short", headers={"Host": "relay.test"})
        reply = short.getresponse()
        check.assertEqual(reply.status, 200)
        with check.assertRaises(http.client.IncompleteRead) as error:
            reply.read()
        check.assertEqual(error.exception.partial, RELAY_BODY[:1024])
    # A location's own proxy_set_header replaces the inherited header list.
    request("/headers/child", f"{HOST}:{origin.server_port} - child\nGET /headers/child\n".encode(), Host="cache.test")
    # Both names share one proxy. Keep downstream cache keys and forwarded hosts distinct.
    for host, n in [("cache.test", 1), ("alias.test", 2), ("cache.test", 1), ("alias.test", 2)]:
        request("/cache/authority", f"/cache/authority {n} Origin.Example:80 {host}".encode(), Host=host)
    # The origin counter distinguishes a real hit from two equivalent responses.
    url = "/cache/%70ublic?item=1%2F2"
    for n, headers in [(1, {}), (1, {}), (2, {"Cookie": "id=test"}), (1, {})]:
        fields, _ = request(url, f"{url} {n}".encode(), Host="cache.test", **headers)
        check.assertNotIn("X-Origin", fields)
    request("/prefix/initial?a=1", b"GET /prefix/initial?a=1\n", Host="cache.test")
    check.assertEqual(origin.hits[url], 2)
    other = url.replace("item=1", "item=2")
    request(other, f"{other} 1".encode(), Host="cache.test")
    fields, _ = request(url, b"", method="HEAD", Host="cache.test")
    check.assertEqual(fields["Content-Length"], str(len(f"{url} 1")))
    check.assertEqual(origin.hits[url], 2, "HEAD should reuse the warm GET")
    for prefix, hits in [("cache", 1), ("off", 2)]:
        cold = f"/{prefix}/cold-head"
        fields, _ = request(cold, b"", method="HEAD", Host="cache.test")
        check.assertEqual(fields["Content-Length"], str(len(f"{cold} 1")))
        request(cold, f"{cold} {hits}".encode(), Host="cache.test")
        check.assertEqual(origin.hits[cold], hits)
    for url in ("/cache/private", "/cache/nostore", "/off/public"):
        for n in (1, 2):
            request(url, f"{url} {n}".encode(), Host="cache.test")

    # Hold both upstream slots. The third request must fail without reaching the origin.
    with contextlib.ExitStack() as stack:
        held = [stack.enter_context(contextlib.closing(http.client.HTTPConnection(HOST, conn.port, timeout=5)))
                for _ in range(2)]
        try:
            for i, client in enumerate(held):
                client.request("GET", f"/off/hold/{i}", headers={"Host": "cache.test"})
            origin.busy.wait(timeout=5)
            request("/off/overflow", status=503, Host="cache.test")
            check.assertEqual(origin.hits["/off/overflow"], 0)
        finally:
            origin.release.set()
        for client in held:
            result = client.getresponse()
            check.assertEqual(result.status, 200)
            result.read()
    request("/off/recovered", b"/off/recovered 1", Host="cache.test")
    payload = bytes(range(256)) * 512
    request("/rewrite/a?x=1", b"POST /base/a?x=1\n" + payload, method="POST", data=payload)
    if lua:
        headers, _ = request("/lua", status=403)
        check.assertEqual(headers["X-Phase"], "tested")
        headers, _ = request("/lua?key=ok&name=John+Doe", b"GET John Doe\n")
        check.assertEqual(headers["X-User"], "alice")
        check.assertEqual(headers["X-Access"], "passed")
        headers, _ = request("/guard/", status=403)
        check.assertEqual(headers["X-Guard"], "strict")
        _, body = request("/guard/?key=ok")
        check.assertTrue(body.splitlines()[0].endswith(b" - bob"), body)
        request("/isolation", b"1")
        request("/isolation?error=1", b"Internal Server Error\n", status=500)
        request("/isolation", b"1")
        request("/script", b"abc\0def", method="POST", data=b"abc\0def", status=201)
        obj = {"items": [True, 7, "中文", None, [], {}]}
        headers, body = request("/json", method="POST", data=json.dumps(obj).encode())
        check.assertEqual(json.loads(body), {"result": obj, "missing": None})
        check.assertEqual(headers["Content-Type"], "application/json")
        request("/json", status=400, method="POST", data=b"[")
    _, body = request("/status")
    check.assertGreaterEqual(json.loads(body)["requests"], 10)
    request("/api", status=413, method="POST", data=b"a" * (256 * 1024 + 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend")
    parser.add_argument("--no-lua", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp, http.server.ThreadingHTTPServer((HOST, 0), Origin) as origin, \
            socket.socket() as down:
        down.bind((HOST, 0))
        origin.hits = Counter()
        origin.busy = threading.Barrier(3)
        origin.release = threading.Event()
        origin.resume_relay = threading.Event()
        with socket.socket() as reservation:
            reservation.bind((HOST, 0))
            port = reservation.getsockname()[1]
            # Keep the port reserved to verify that -t does not bind it.
            command = configure(args.pacend, Path(tmp).resolve(), port, origin.server_port,
                                down.getsockname()[1], not args.no_lua)
        thread = threading.Thread(target=origin.serve_forever, daemon=True)
        thread.start()
        try:
            with running(command, port) as conn:
                exercise(conn, not args.no_lua, origin)
        finally:
            origin.shutdown()
            thread.join()
    print("HTTP integration tests passed")


if __name__ == "__main__":
    main()
