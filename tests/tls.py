#!/usr/bin/env python3
"""Check HTTPS over HTTP/1.1, HTTP/2 and HTTP/3 with openssl and an HTTP/3 curl."""

import argparse
import contextlib
import http.server
import threading
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile

from integration import HOST, check, running


def certificates(root):
    def openssl(*args):
        subprocess.run(["openssl", *args], cwd=root, check=True, timeout=15)

    # Use a real CA and a separate localhost leaf. The unrelated CA exercises
    # the same upstream with verification enabled and the wrong trust store.
    for name in ("ca", "unrelated"):
        openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2",
                "-subj", f"/CN=PACEND test {name}", "-addext", "basicConstraints=critical,CA:TRUE",
                "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-addext", "subjectKeyIdentifier=hash",
                "-keyout", f"{name}.key", "-out", f"{name}.pem")
    openssl("req", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=localhost",
            "-keyout", "key.pem", "-out", "server.csr")
    (root / "server.ext").write_text("subjectAltName=DNS:localhost\n"
                                     "subjectKeyIdentifier=hash\nauthorityKeyIdentifier=keyid:always\n"
                                     "basicConstraints=critical,CA:FALSE\n"
                                     "keyUsage=critical,digitalSignature,keyEncipherment\n"
                                     "extendedKeyUsage=serverAuth\n")
    openssl("x509", "-req", "-in", "server.csr", "-CA", "ca.pem", "-CAkey", "ca.key",
            "-set_serial", "1", "-days", "1", "-extfile", "server.ext", "-out", "cert.pem")

    openssl("req", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=pacend",
            "-keyout", "client.key", "-out", "client.csr")
    (root / "client.ext").write_text("basicConstraints=critical,CA:FALSE\n"
                                     "keyUsage=critical,digitalSignature\nextendedKeyUsage=clientAuth\n"
                                     "subjectKeyIdentifier=hash\nauthorityKeyIdentifier=keyid:always\n")
    openssl("x509", "-req", "-in", "client.csr", "-CA", "ca.pem", "-CAkey", "ca.key",
            "-set_serial", "2", "-days", "1", "-extfile", "client.ext", "-out", "client.pem")


@contextlib.contextmanager
def mutual_tls(root):
    class Origin(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            name = dict(self.connection.getpeercert()["subject"][0])["commonName"]
            body = f"{name} {self.connection.version()}".encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(root / "cert.pem", root / "key.pem")
    tls.load_verify_locations(root / "ca.pem")
    tls.verify_mode = ssl.CERT_REQUIRED
    with http.server.HTTPServer((HOST, 0), Origin) as server:
        server.socket = tls.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield server.server_port
        finally:
            server.shutdown()
            thread.join()


def configure(root, plain, secure, secondary, origin):
    path = root / "nginx.conf"
    path.write_text("""
worker_processes 2;
events { worker_connections 256; }
http {
    http2 on;
    http3 on;
    http2_max_concurrent_streams 64;
    http3_max_concurrent_streams 16;
    ssl_protocols TLSv1.2 TLSv1.3;
    ssl_prefer_server_ciphers on;
    ssl_ecdh_curve auto;
    ssl_certificate cert.pem;
    ssl_certificate_key key.pem;
    ssl_session_cache none;
    ssl_session_tickets on;
    ssl_session_timeout 2m;
    ssl_early_data off;
    send_timeout 30s;
    client_body_timeout 60s;
    server {
        listen 127.0.0.1:%d backlog=128 so_keepalive=on;
        location / { return 200 plain; }
        proxy_ssl_server_name on;
        proxy_ssl_verify on;
        proxy_ssl_trusted_certificate "%s/ca.pem";
        location /client/ {
            proxy_ssl_certificate client.pem;
            proxy_ssl_certificate_key client.key;
            proxy_ssl_protocols TLSv1.2;
            proxy_pass https://localhost:%d;
            location /client/modern {
                proxy_ssl_protocols TLSv1.3;
                proxy_pass https://localhost:%d;
            }
        }
        location /anonymous {
            proxy_ssl_protocols TLSv1.2;
            proxy_pass https://localhost:%d;
        }
        location = /verified {
            proxy_http_version 1.1;
            proxy_pass https://localhost:%d;
        }
        location = /verified-h2 {
            proxy_http_version 2;
            proxy_set_header Host api.example:8443;
            proxy_pass https://localhost:%d;
        }
        location = /untrusted {
            proxy_ssl_trusted_certificate "%s/unrelated.pem";
            proxy_pass https://localhost:%d;
        }
    }
    server {
        listen 127.0.0.1:%d ssl backlog=256 so_keepalive=3m:30s:5;
        listen 127.0.0.1:%d quic reuseport;
        location / { return 200 tls; }
        location = /port { return 200 $server_port; }
        location = /header {
            proxy_pass http://127.0.0.1:%d;
            proxy_buffering off;
            add_header X-Edge enabled;
        }
        location /proxy/ {
            proxy_pass http://127.0.0.1:%d/;
            proxy_buffering off;
            proxy_request_buffering off;
        }
    }
    server {
        listen 127.0.0.1:%d ssl so_keepalive=off;
        ssl_ecdh_curve prime256v1:secp384r1;
        ssl_session_tickets off;
        location = /verified-h2 { return 200 "secondary $server_protocol $request_uri $http_host"; }
        location / { return 200 "secondary $server_protocol $request_uri"; }
    }
}
""" % (plain, root, origin, origin, origin, secondary, secondary, root, secondary, secure, secure, plain, plain, secondary))
    return path


def reject_invalid(command, path):
    original = path.read_text()
    for old, invalid in [
        ("backlog=128", "backlog=0"),
        ("ssl_ecdh_curve auto", "ssl_ecdh_curve X25519:unknown"),
        ("ssl_ecdh_curve auto", "ssl_ecdh_curve P-256:prime256v1"),
        ("ssl_ecdh_curve auto", "ssl_ecdh_curve X25519:"),
        ("proxy_ssl_protocols TLSv1.2", "proxy_ssl_protocols TLSv1.1"),
        ("proxy_ssl_certificate_key client.key;", ""),
        ("proxy_ssl_certificate client.pem", "proxy_ssl_certificate missing.pem"),
        ("proxy_ssl_certificate client.pem", "proxy_ssl_certificate $host.pem"),
        ("so_keepalive=on", "so_keepalive=::"),
        ("ssl_session_timeout 2m", "ssl_session_timeout 8d"),
        ("ssl_session_cache none", "ssl_session_cache shared:SSL:10m"),
        ("ssl_session_tickets on", "ssl_session_tickets maybe"),
        ("ssl_early_data off", "ssl_early_data on"),
        ("proxy_ssl_verify on", "proxy_ssl_verify off"),
        ("proxy_ssl_server_name on", "proxy_ssl_server_name off"),
        ("proxy_http_version 2", "proxy_http_version 1.0"),
        ("proxy_set_header Host api.example:8443", "proxy_set_header Host api.example/path"),
        ("ssl_protocols TLSv1.2 TLSv1.3", "ssl_protocols TLSv1.2"),
        ("http2_max_concurrent_streams 64", "http2_max_concurrent_streams 0"),
    ]:
        path.write_text(original.replace(old, invalid))
        result = subprocess.run([*command, "-t"], text=True, capture_output=True, timeout=5)
        check.assertNotEqual(result.returncode, 0, f"accepted {invalid}")
        check.assertIn(str(path), result.stderr)
    path.write_text(original)


def tickets(root, port, expected):
    context = ssl.create_default_context(cafile=str(root / "ca.pem"))
    context.set_alpn_protocols(["http/1.1"])
    context.minimum_version = context.maximum_version = ssl.TLSVersion.TLSv1_2
    context.set_ciphers("ECDHE-RSA-AES256-GCM-SHA384:ECDHE-RSA-AES128-GCM-SHA256")
    with socket.create_connection((HOST, port), timeout=5) as sock:
        with context.wrap_socket(sock, server_hostname="localhost") as client:
            check.assertEqual(client.cipher()[0], "ECDHE-RSA-AES128-GCM-SHA256")
            client.sendall(b"GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
            check.assertIn(b"200 OK", client.recv(4096))
            session = client.session
            check.assertEqual(bool(session and session.has_ticket), expected)
            if expected:
                check.assertEqual(session.ticket_lifetime_hint, 120)


def check_groups(root, secure, secondary):
    tls = ssl.create_default_context(cafile=str(root / "ca.pem"))
    tls.minimum_version = tls.maximum_version = ssl.TLSVersion.TLSv1_2
    tls.set_ecdh_curve("X25519")
    with socket.create_connection((HOST, secure), timeout=5) as sock:
        with tls.wrap_socket(sock, server_hostname="localhost"):
            pass
    with socket.create_connection((HOST, secondary), timeout=5) as sock:
        with check.assertRaises((ssl.SSLError, ConnectionResetError)):
            tls.wrap_socket(sock, server_hostname="localhost").close()


def upstream(conn):
    for path, expected in [("/client/", b"pacend TLSv1.2"), ("/client/modern", b"pacend TLSv1.3")]:
        conn.request("GET", path)
        reply = conn.getresponse()
        check.assertEqual((reply.status, reply.read()), (200, expected))
    conn.request("GET", "/anonymous")
    reply = conn.getresponse()
    check.assertEqual(reply.status, 502, reply.read())
    for path, protocol in [("/verified", "HTTP/1.1"), ("/verified-h2", "HTTP/2")]:
        conn.request("GET", path + "?check=yes")
        reply = conn.getresponse()
        body = reply.read()
        check.assertEqual(reply.status, 200, f"HTTPS upstream {path}: {body!r}")
        # The certificate is valid for localhost only. The fixed authority is independent of TLS peer selection.
        authority = " api.example:8443" if path == "/verified-h2" else ""
        check.assertEqual(body, f"secondary {protocol} {path}?check=yes{authority}".encode())
    conn.request("GET", "/untrusted")
    reply = conn.getresponse()
    check.assertEqual(reply.status, 502, f"untrusted HTTPS upstream: {reply.read()!r}")


def exercise(curl, root, port):
    for option, version in [("--http1.1", "1.1"), ("--http2", "2"), ("--http3-only", "3")]:
        for path, expected in [("/", "tls"), ("/port", str(port)), ("/proxy/", "plain"), ("/header", "plain")]:
            url = f"https://localhost:{port}{path}"
            output = subprocess.check_output([
                curl, "-q", "-sS", "--noproxy", "*", "--max-time", "10", option,
                "--cacert", root / "ca.pem", "--resolve", f"localhost:{port}:{HOST}",
                "--write-out", "\n%{response_code} %{http_version}\n%header{alt-svc}\n%header{x-edge}", url,
            ], text=True, timeout=15)
            body, status, alt, edge = output.rsplit("\n", 3)
            check.assertEqual(edge, "enabled" if path == "/header" else "")
            check.assertEqual(status, f"200 {version}", f"{option} {url}")
            check.assertEqual(body, expected, f"{option} {url}")
            if version != "3":
                check.assertIn(f'h3=":{port}"', alt, f"missing Alt-Svc on {option} {url}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend")
    parser.add_argument("--curl", default="curl")
    parser.add_argument("--skip-curl", action="store_true", help="Run TLS checks without an HTTP/3 curl")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        certificates(root)
        with mutual_tls(root) as origin:
            run_checks(root, origin, args)


def run_checks(root, origin, args):
    with socket.socket() as tcp, socket.socket() as http, socket.socket(type=socket.SOCK_DGRAM) as udp, \
            socket.socket() as second:
        tcp.bind((HOST, 0))
        udp.bind(tcp.getsockname())
        http.bind((HOST, 0))
        second.bind((HOST, 0))
        secure, plain = tcp.getsockname()[1], http.getsockname()[1]
        secondary = second.getsockname()[1]
        (root / "prefix").mkdir()
        path = configure(root, plain, secure, secondary, origin)
        command = [args.pacend, "-p", root / "prefix", "-c", path]
        reject_invalid(command, path)
        subprocess.run([*command, "-t"], check=True, timeout=5)
    with running(command, plain) as conn:
        conn.request("GET", "/", headers={"Host": f"localhost:{secure}"})
        response = conn.getresponse()
        check.assertEqual((response.status, response.read()), (200, b"plain"))
        upstream(conn)
        check_groups(root, secure, secondary)
        tickets(root, secure, True)
        tickets(root, secondary, False)
        if not args.skip_curl:
            exercise(args.curl, root, secure)
    print("TLS policy and upstream tests passed" if args.skip_curl else
          "HTTPS integration tests passed (HTTP/1.1, HTTP/2, HTTP/3)")


if __name__ == "__main__":
    main()
