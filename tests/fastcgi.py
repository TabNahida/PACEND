#!/usr/bin/env python3
"""Test FastCGI over loopback TCP and a UNIX socket with an independent responder."""

import argparse
import contextlib
import json
from pathlib import Path
import socket
import socketserver
import struct
import subprocess
import tempfile
import threading
import time

from integration import HOST, check, running

PARAMS = """
fastcgi_param SCRIPT_FILENAME $document_root$fastcgi_script_name;
fastcgi_param QUERY_STRING $query_string;
fastcgi_param REQUEST_METHOD $request_method;
fastcgi_param CONTENT_TYPE $content_type;
fastcgi_param CONTENT_LENGTH $content_length;
fastcgi_param SCRIPT_NAME $fastcgi_script_name;
fastcgi_param REQUEST_URI $request_uri;
fastcgi_param DOCUMENT_URI $document_uri;
fastcgi_param DOCUMENT_ROOT $document_root;
fastcgi_param SERVER_PROTOCOL $server_protocol;
fastcgi_param REQUEST_SCHEME $scheme;
fastcgi_param HTTPS $https if_not_empty;
fastcgi_param GATEWAY_INTERFACE CGI/1.1;
fastcgi_param SERVER_SOFTWARE nginx/$nginx_version;
fastcgi_param REMOTE_ADDR $remote_addr;
fastcgi_param REMOTE_PORT $remote_port;
fastcgi_param SERVER_ADDR $server_addr;
fastcgi_param SERVER_PORT $server_port;
fastcgi_param SERVER_NAME $server_name;
fastcgi_param REDIRECT_STATUS 200;
"""


def parameters(data):
    def length():
        nonlocal data
        n = 4 if data[0] & 128 else 1
        size = int.from_bytes(data[:n], "big") & 0x7fffffff
        data = data[n:]
        return size

    result = {}
    while data:
        key, value = length(), length()
        result[data[:key].decode()] = data[key:key + value].decode()
        data = data[key + value:]
    return result


def frame(kind, data):
    return struct.pack("!BBHHBB", 1, kind, 1, len(data), 3, 0) + data + b"pad"


class Responder(socketserver.StreamRequestHandler):
    def handle(self):
        def read(kind):
            version, got, request_id, n, padding, _ = struct.unpack("!BBHHBB", self.rfile.read(8))
            check.assertEqual((version, got, request_id), (1, kind, 1))
            data = self.rfile.read(n)
            self.rfile.read(padding)
            return data

        check.assertEqual(read(1), b"\0\1" + bytes(6))
        params = parameters(read(4))
        check.assertEqual(read(4), b"")
        body = bytearray()
        while chunk := read(5):
            body.extend(chunk)
        mode = params["QUERY_STRING"]
        if mode == "slow":
            time.sleep(0.4)
            return
        if mode == "invalid":
            content = b"Content-Length: 3\r\n\r\nbad-length"
        elif mode == "bad-header":
            content = b"Transfer-Encoding: chunked\r\n\r\n"
        elif mode == "redirect":
            content = b"Location: /login\n\n"
        else:
            payload = json.dumps([params, len(body), list(body[-4:])]).encode()
            content = (b"Status: 201 Created\r\nContent-Type: application/json\r\nX-Origin: fastcgi\r\n"
                       + f"Content-Length: {len(payload)}\r\n\r\n".encode() + payload)
        # Split headers across records. Neither padding nor stderr belongs in the response.
        self.wfile.write(frame(7, b"test diagnostic") + frame(6, content[:4]) +
                         frame(6, content[4:]) + frame(6, b"") + frame(3, bytes(8)))


@contextlib.contextmanager
def origin(listener):
    with listener:
        loop = threading.Thread(target=listener.serve_forever, kwargs={"poll_interval": 0.02})
        loop.start()
        try:
            yield listener
        finally:
            listener.shutdown()
            loop.join()


def exercise(conn, root, port):
    def request(target, status, body=None, **headers):
        conn.request("GET" if body is None else "POST", target, body, headers)
        response = conn.getresponse()
        data = response.read()
        check.assertEqual(response.status, status, (target, data[:200]))
        return response, data

    body = bytes(range(256)) * 512
    response, data = request("/app/?key=1", 201, body, **{"X-Test": "x" * 140, "Content-Type": "text/test"})
    check.assertEqual(response.getheader("Content-Type"), "application/json")
    check.assertEqual(response.getheader("X-Origin"), "fastcgi")
    env, size, tail = json.loads(data)
    check.assertEqual((size, tail), (len(body), list(body[-4:])))
    for key, value in dict(SCRIPT_FILENAME=str(root / "app/index.php"), SCRIPT_NAME="/app/index.php",
                           DOCUMENT_URI="/app/", SERVER_NAME="test.local", DOCUMENT_ROOT=str(root),
                           REQUEST_URI="/app/?key=1", QUERY_STRING="key=1", REQUEST_METHOD="POST",
                           CONTENT_LENGTH=str(len(body)), CONTENT_TYPE="text/test", HTTP_X_TEST="x" * 140,
                           SERVER_PORT=str(port), REMOTE_ADDR=HOST).items():
        check.assertEqual(env[key], value, key)
    check.assertNotIn("HTTPS", env)
    _, data = request("/local.php", 201, b"unforwarded", **{"X-Test": "unforwarded"})
    env, size, _ = json.loads(data)
    check.assertEqual((size, env["SCRIPT_NAME"]), (0, "/local.php"))
    check.assertNotIn("HTTP_X_TEST", env)
    response, _ = request("/app/?redirect", 302)
    check.assertEqual(response.getheader("Location"), "/login")
    request("/app/?invalid", 502)
    request("/app/?bad-header", 502)
    request("/app/?slow", 504)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        path = root / "nginx.conf"
        sock = root / "app.sock"
        (root / "fastcgi.conf").write_text(PARAMS)
        command = [args.pacend, "-c", path]
        with origin(socketserver.TCPServer((HOST, 0), Responder)) as tcp, \
                origin(socketserver.UnixStreamServer(str(sock), Responder)):
            with socket.socket() as reservation:
                reservation.bind((HOST, 0))
                port = reservation.getsockname()[1]
                for invalid in ("fastcgi_pass /bad/path;", "fastcgi_pass 127.0.0.1:65536;",
                                "fastcgi_read_timeout none;", "fastcgi_param KEY value bad-flag;",
                                "fastcgi_pass 127.0.0.1:9000; fastcgi_param KEY $unsupported_fcgi_var;"):
                    path.write_text(f"events {{}} http {{ server {{ listen {HOST}:{port}; "
                                    f"location / {{ {invalid} }} }} }}")
                    error = subprocess.run([*command, "-t"], capture_output=True, text=True, timeout=5)
                    check.assertEqual(error.returncode, 1, invalid)
                    check.assertIn(str(path), error.stderr)
                path.write_text(f"""
events {{}}
http {{
    include fastcgi.conf;
    server {{
        listen {HOST}:{port};
        server_name test.local;
        root "{root}";
        fastcgi_index index.php;
        location /app/ {{
            fastcgi_read_timeout 150ms;
            fastcgi_pass {HOST}:{tcp.server_address[1]};
        }}
        location = /local.php {{
            fastcgi_pass_request_headers off;
            fastcgi_pass_request_body off;
            fastcgi_pass unix:{sock};
        }}
    }}
}}
""")
                subprocess.run([*command, "-t"], check=True, timeout=5)
            with running(command, port) as conn:
                exercise(conn, root, port)
    print("FastCGI integration tests passed (TCP and UNIX socket)")


if __name__ == "__main__":
    main()
