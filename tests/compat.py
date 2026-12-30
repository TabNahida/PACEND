#!/usr/bin/env python3
"""Exercise PACEND through a temporary nginx symlink and installation prefix."""

import argparse
import contextlib
import http.client
import http.server
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

from integration import HOST, Origin, RELAY_BODY, RELAY_THRESHOLD, check, running


def wait_for(predicate, description):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(f"timed out waiting for {description}")


def response(port, path="/", headers=None):
    try:
        with contextlib.closing(http.client.HTTPConnection(HOST, port, timeout=0.5)) as conn:
            conn.request("GET", path, headers=headers or {})
            result = conn.getresponse()
            return result.status, result.read()
    except (OSError, http.client.HTTPException):
        return None


def run(command, *options, success=True):
    result = subprocess.run([*command, *options], capture_output=True, text=True, timeout=5)
    if success:
        check.assertEqual(result.returncode, 0, result.stderr)
    return result


def compatibility_levels(root, command):
    binary = root / "bin/pacend"
    alias = root / "bin/openresty"
    alias.symlink_to("pacend")
    config = root / "conf/nginx.conf"
    included = config.with_name("settings.conf")
    config.write_text("daemon off; events {} http { include settings.conf; "
                      "server { listen 127.0.0.1:8080; location / { return 200 ok; } } }")
    local = [binary, "-c", config]
    check.assertIn("-s cannot be combined", run(command, "-t", "-s", "reload", success=False).stderr)
    levels = ("strict", "tuning", "behavior", "policy")
    for option in [("--compat-level",), ("--compat-level=",), ("--compat-level=4",),
                   ("--compat-level", "ignore"), ("--compat-level=0", "--compat-level", "policy")]:
        result = run(local, "-t", *option, success=False)
        check.assertEqual(result.returncode, 1)
        check.assertIn("--compat-level", result.stderr)

    for snippet, grade in [
        ("sendfile on;", 1), ("tcp_nopush on;", 1),
        *((f"{family}_hash_{field}_size 128;", 1)
          for family in ("types", "server_names", "variables", "map") for field in ("bucket", "max")),
        ("proxy_cache_path /cache keys_zone=demo:1m;", 2),
        ('proxy_set_header Connection "";', 2),
        ("proxy_set_header Upgrade $http_upgrade;", 2),
        ("ssl_prefer_server_ciphers off;", 3)
    ]:
        included.write_text("\n" + snippet)
        for level in (0, grade - 1, grade):
            result = run(local, "-tq", "--compat-level", levels[level], success=level >= grade)
            check.assertEqual(result.returncode, int(level < grade), snippet)
            check.assertIn(str(included) + ":2:", result.stderr)
            check.assertIn(f"[{levels[grade]}] {snippet.split()[0]}", result.stderr)
            check.assertEqual("warning:" in result.stderr, level >= grade)
            if level < grade:
                check.assertIn("--compat-level " + levels[grade], result.stderr)

    included.write_text("sendfile on;\nssl_prefer_server_ciphers off;")
    for entry in (local, command, [binary, "--nginx", *command[1:]], [alias, *command[1:]]):
        help_text = run(entry, "-h")
        check.assertIn("--compat-level", help_text.stdout + help_text.stderr)
        for options in ([], ["-t"]):
            result = run(entry, *options, success=False)
            check.assertEqual(result.returncode, 1)
            check.assertIn("[tuning] sendfile", result.stderr)
        check.assertIn("[policy]", run(entry, "--compat-level=2", "-t", success=False).stderr)
        check.assertEqual(run(entry, "-tq", "--compat-level=3").stderr.count("warning:"), 2)
    check.assertFalse((root / "logs/nginx.pid").exists())
    result = run(command, "-Tq", "--compat-level=policy")
    check.assertIn(included.read_text(), result.stdout)
    check.assertNotIn("warning:", result.stdout)
    check.assertEqual(result.stderr.count("warning:"), 2)
    for snippet in ("sendfile maybe;", "sendfile off; sendfile on;", "ssl_prefer_server_ciphers none;",
                    "tcp_nopush on extra;", "map_hash_max_size 0;", "proxy_cache_path /cache levels=1;",
                    "proxy_redirect default;", "proxy_redirect http://internal/ https://$host/;",
                    "proxy_redirect off; proxy_redirect http://one/ https://two/;",
                    "proxy_cache_methods GET POST;", "proxy_cache_convert_head off;", "limit_req zone=api;", "auth_basic private;", "compat_level policy;", "misspelled on;"):
        included.write_text(snippet)
        check.assertEqual(run(local, "--compat-level=3", "-t", success=False).returncode, 1, snippet)
    # The same names inside map are data rather than policy directives.
    included.write_text("map $host $mapped { sendfile ok; tcp_nopush ok; }")
    check.assertEqual(run(command, "-tq").stderr, "")
    included.write_text("sendfile off; tcp_nopush off; ssl_prefer_server_ciphers on; proxy_redirect off; proxy_cache_methods GET HEAD;")
    check.assertEqual(run(local, "-tq").stderr, "")
    for level in ("debug", "info", "notice", "warn", "error", "crit", "alert", "emerg"):
        check.assertEqual(run(command, "-tq", "-g", f"error_log stderr {level};").stderr, "")
    result = run(command, "-t", "--compat-level=3", "-g", "error_log stderr verbose;", success=False)
    check.assertIn("unknown error_log level", result.stderr)
    check.assertIn("command line:1:", result.stderr)
    for rule in ("return 444;", "if ($host = blocked) { return 444; }"):
        included.write_text("server { listen 127.0.0.1:8081; location / { " + rule + " } }")
        check.assertIn("[behavior] return", run(local, "-t", success=False).stderr)
        check.assertIn("warning:", run(local, "-t", "--compat-level=2").stderr)


def configure(root, port, command):
    config = root / "conf/nginx.conf"
    config.write_text("""pid logs/nginx.pid;
error_log logs/error.log notice;
working_directory logs;
events {}
http {
    log_format main '$remote_addr - $remote_user [$time_local] "$request" '
                    '$status $body_bytes_sent "$http_referer" "$http_user_agent"';
    log_format details escape=json '{"uri":"$request_uri","code":$status,'
                                   '"bytes":$body_bytes_sent,"agent":"$http_user_agent"}';
    access_log logs/access.log combined;
    include site.conf;
}
""")
    site = root / "conf/site.conf"
    site.write_text(f"""server {{
    listen {HOST}:{port};
    location / {{ return 200 first; }}
    location = /private {{ access_log off; return 200 hidden; }}
    location = /records {{
        access_log logs/extra.log main;
        access_log logs/details.log details;
        return 201 tracked;
    }}
    location = /stream {{
        proxy_pass http://{HOST}:{port}/private;
    }}
}}
""")
    test = run(command, "-t")
    check.assertIn("successful (PACEND)", test.stderr + test.stdout)
    if sys.platform.startswith(("linux", "freebsd")):
        check.assertEqual(run(command, "-tq", "-g", "worker_cpu_affinity auto;").stderr, "")
    else:
        affinity = run(command, "-t", "-g", "worker_cpu_affinity auto;", success=False)
        check.assertEqual(affinity.returncode, 1)
        check.assertIn("command line:1:", affinity.stderr)
        affinity = run(command, "-t", "--compat-level=tuning", "-g", "worker_cpu_affinity auto;")
        check.assertIn("without CPU pinning", affinity.stderr)
    for masks in ("0000", "0012", "auto 00", "auto 11 11"):
        result = run(command, "-t", "--compat-level=3", "-g", f"worker_cpu_affinity {masks};", success=False)
        check.assertNotEqual(result.returncode, 0)
    quiet = run(command, "-t", "-q")
    check.assertEqual(quiet.stdout + quiet.stderr, "")
    dump = run(command, "-t", "-T", "-q", "-g", "daemon off;")
    check.assertEqual(dump.stderr, "")
    check.assertNotIn("daemon off;", dump.stdout)
    check.assertIn(config.read_text(), dump.stdout)
    check.assertIn(site.read_text(), dump.stdout)
    check.assertLess(dump.stdout.index(str(config)), dump.stdout.index(str(site)))
    original = site.read_text()
    for item, error in (("unknown_directive on;", "unknown_directive"),
                        ("access_log logs/invalid.log undefined_format;", "undefined_format")):
        site.write_text(original.replace("return 200 first;", item))
        result = run(command, "-t", success=False)
        check.assertNotEqual(result.returncode, 0)
        check.assertIn(str(site) + ":", result.stderr)
        check.assertIn(error, result.stderr)
    site.write_text(original)
    if os.geteuid() != 0:
        check.assertIn("[policy] user", run(command, "-t", "-g", "user www-data;", success=False).stderr)
        check.assertIn("unprivileged", run(command, "--compat-level=policy", "-t", "-g", "user www-data;").stderr)
    check.assertNotEqual(run(command, "-s", "quit", success=False).returncode, 0)
    return site


def exercise(command, port, pidfile, site, daemon):
    args = [*command, "--compat-level=tuning"]
    if not daemon:
        args.extend(["-g", "daemon off;"])
    proc = subprocess.Popen(args, start_new_session=True)
    try:
        if daemon:
            check.assertEqual(proc.wait(timeout=5), 0, "expected nginx to daemonize")
        expected = b"second" if daemon else b"first"
        wait_for(lambda: pidfile.exists() and response(port) == (200, expected), "nginx startup")
        pid = int(pidfile.read_text())
        check.assertGreater(pid, 1)
        if daemon:
            check.assertNotEqual(pid, proc.pid)
            run(command, "-s", "stop")
        else:
            check.assertEqual(pid, proc.pid, "daemon off must keep the master in the foreground")
            log = pidfile.with_name("access.log")
            wait_for(lambda: log.exists() and 'GET / HTTP/1.1" 200 5 ' in log.read_text(), "access log")
            check.assertEqual(response(port, "/private"), (200, b"hidden"))
            check.assertEqual(response(port, "/stream"), (200, b"hidden"))
            wait_for(lambda: 'GET /stream HTTP/1.1" 200 6 ' in log.read_text(), "streaming response length")
            agent = 'test "quoted" value'
            check.assertEqual(response(port, "/records", {"User-Agent": agent}), (201, b"tracked"))
            extra = log.with_name("extra.log")
            details = log.with_name("details.log")
            wait_for(lambda: 'GET /records HTTP/1.1" 201 7 ' in extra.read_text(), "custom format")
            wait_for(lambda: bool(details.read_text()), "JSON access log")
            check.assertEqual(json.loads(details.read_text()),
                              {"uri": "/records", "code": 201, "bytes": 7, "agent": agent})
            log.rename(log.with_suffix(".old"))
            run(command, "-s", "reopen")
            wait_for(log.exists, "new log after rotation")
            check.assertEqual(response(port), (200, b"first"))
            wait_for(lambda: 'GET / HTTP/1.1" 200' in log.read_text(), "reopened access log")
            archived = log.with_suffix(".old").read_text()
            check.assertNotIn("/private", archived)
            check.assertNotIn("/records", archived)
            valid = site.read_text()
            site.write_text("server {")
            # Direct HUP forces the master to reject the broken config itself.
            os.kill(pid, signal.SIGHUP)
            for _ in range(5):
                time.sleep(0.05)
                check.assertEqual(response(port), (200, b"first"))
            # A signal sender cannot relax the running master's startup policy.
            site.write_text(valid.replace("first", "bad").replace("server {", "server { ssl_prefer_server_ciphers off;"))
            run(command, "--compat-level=policy", "-s", "reload")
            errors = pidfile.with_name("error.log")
            wait_for(lambda: "[policy] ssl_prefer_server_ciphers" in errors.read_text(), "reload rejection")
            check.assertEqual(response(port), (200, b"first"))
            site.write_text(valid.replace("return 200 first;", "sendfile on; return 200 second;"))
            run(command, "-s", "reload")
            wait_for(lambda: response(port) == (200, b"second"), "updated response after reload")
            wait_for(lambda: "configuration reloaded" in errors.read_text(), "notice-level reload log")
            check.assertEqual(int(pidfile.read_text()), pid)
            run(command, "-s", "reopen")
            check.assertEqual(response(port), (200, b"second"))
            run(command, "-s", "quit")
            check.assertEqual(proc.wait(timeout=5), 0)
        wait_for(lambda: not pidfile.exists() and response(port) is None, "shutdown and PID file removal")
    finally:
        # The daemon can be in a new session. Only use the PID file under this test prefix.
        if daemon and pidfile.exists():
            with contextlib.suppress(ProcessLookupError, FileNotFoundError, ValueError):
                pid = int(pidfile.read_text())
                if pid > 1 and pid != os.getpid():
                    os.kill(pid, signal.SIGTERM)
                    try:
                        wait_for(lambda: not pidfile.exists(), "daemon cleanup")
                    except AssertionError:
                        os.kill(pid, signal.SIGKILL)
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.wait(timeout=3)


def mapped_site(root, command, port):
    (root / "conf/nginx.conf").write_text(f"""
daemon off;
pid logs/nginx.pid;
error_log logs/error.log;
events {{}}
http {{
    access_log off;
    map $request_method $value {{ default other; GET mapped; }}
    map $request_uri $loggable {{ default 1; /quiet 0; }}
    log_format mapped '$request_uri $value';
    server {{
        listen {HOST}:{port};
        access_log logs/mapped.log mapped if=$loggable;
        location / {{ return 200 $value; }}
    }}
}}
""")
    result = run(command, "-t")
    check.assertIn("successful (PACEND)", result.stderr)
    process = subprocess.Popen(command, start_new_session=True)
    try:
        wait_for(lambda: response(port) == (200, b"mapped"), "mapped response")
        check.assertEqual(response(port, "/quiet"), (200, b"mapped"))
        paths = [f"/before-quit/{i}" for i in range(32)]
        for path in paths:
            check.assertEqual(response(port, path), (200, b"mapped"))
        run(command, "-s", "quit")
        check.assertEqual(process.wait(timeout=5), 0)
        check.assertCountEqual((root / "logs/mapped.log").read_text().splitlines(),
                               [f"{path} mapped" for path in ["/", *paths]])
    finally:
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=5)


def relay_site(root, command, port):
    class RelayOrigin(Origin):
        def end_headers(self):
            # Do not leave idle origin connections when the test master shuts down.
            self.send_header("Connection", "close")
            super().end_headers()

    with http.server.ThreadingHTTPServer((HOST, 0), RelayOrigin) as origin:
        origin.resume_relay = threading.Event()
        upstream = f"http://{HOST}:{origin.server_port}"
        (root / "conf/nginx.conf").write_text(f"""
daemon off;
pid logs/nginx.pid;
error_log logs/error.log;
events {{}}
http {{
    log_format transfer '$request_method $request_uri $status $body_bytes_sent';
    log_format fields '$sent_http_x_test $body_bytes_sent';
    access_log off;
    server {{
        listen {HOST}:{port};
        location / {{ return 200 default; }}
    }}
    server {{
        listen {HOST}:{port};
        server_name relay.test;
        proxy_buffering off;
        add_header X-Test enabled;
        access_log logs/transfer.log transfer;
        location /relay/ {{ proxy_pass {upstream}; }}
        location /relay/fields/ {{ access_log logs/fields.log fields; proxy_pass {upstream}; }}
        location /relay/quiet/ {{ access_log off; proxy_pass {upstream}; }}
        location /status {{ access_log off; pacend_status; }}
    }}
}}
""")
        thread = threading.Thread(target=origin.serve_forever, daemon=True)
        thread.start()
        try:
            with running(command, port) as conn:
                def send(path, method="GET", body=None):
                    conn.request(method, path, body=body, headers={"Host": "relay.test"})
                    reply = conn.getresponse()
                    check.assertEqual(reply.status, 200)
                    check.assertEqual(reply.getheader("X-Test"), "enabled")
                    return reply

                reply = send("/relay/pause")
                check.assertEqual(reply.read(1024), RELAY_BODY[:1024])
                origin.resume_relay.set()
                check.assertEqual(reply.read(), RELAY_BODY[1024:RELAY_THRESHOLD])
                check.assertEqual(send("/relay/41").read(), RELAY_BODY[:41])
                check.assertEqual(send("/relay/42", "HEAD").read(), b"")
                check.assertEqual(send("/relay/43", "POST", b"abc").read(), RELAY_BODY[:43])
                check.assertEqual(send("/relay/fields/44").read(), RELAY_BODY[:44])
                check.assertEqual(send("/relay/quiet/45").read(), RELAY_BODY[:45])
                check.assertGreaterEqual(json.loads(send("/status").read())["requests"], 7)
                with check.assertRaises(http.client.IncompleteRead) as truncated:
                    send("/relay/short").read()
                check.assertEqual(truncated.exception.partial, RELAY_BODY[:1024])
        finally:
            origin.resume_relay.set()
            origin.shutdown()
            thread.join()
        check.assertEqual((root / "logs/transfer.log").read_text().splitlines(), [
            f"GET /relay/pause 200 {RELAY_THRESHOLD}", "GET /relay/41 200 41", "HEAD /relay/42 200 0",
            "POST /relay/43 200 43", "GET /relay/short 200 1024"])
        check.assertEqual((root / "logs/fields.log").read_text(), "enabled 44\n")


def runtime_settings(root, command, port):
    config = root / "conf/nginx.conf"
    pidfile = root / "logs/nginx.pid"
    errors = root / "logs/threshold.log"
    affinity = sys.platform.startswith(("linux", "freebsd"))
    pin = "worker_cpu_affinity auto;" if affinity else ""
    if sys.platform == "linux":
        cpus = sorted(os.sched_getaffinity(0))
        a, b = cpus[0], cpus[-1]
        for masks in (f"{1 << a:b} {1 << b:b}", f"auto {(1 << a) | (1 << b):b}"):
            config.write_text(f"worker_processes 2; worker_cpu_affinity {masks}; events {{}} "
                              f"http {{ server {{ listen {HOST}:{port}; }} }}")
            check.assertEqual(run(command, "-tq").stderr, "")
        pin = f"worker_cpu_affinity auto {(1 << a) | (1 << b):b};"
    base = f"""daemon off; pid logs/nginx.pid; worker_processes 2; {pin}
error_log logs/threshold.log crit;
events {{}}
http {{ access_log off; server {{ listen {HOST}:{port}; location / {{ return 200 before; }} }} }}
"""
    config.write_text(base)
    with running(command, port):
        wait_for(lambda: response(port) == (200, b"before"), "worker startup")
        if sys.platform == "linux":
            pid = int(pidfile.read_text())
            worker = Path(f"/proc/{pid}/task/{pid}/children").read_text().split()[0]
            masks = [os.sched_getaffinity(int(t.name)) for t in Path(f"/proc/{worker}/task").iterdir()]
            for cpu in {a, b}:
                check.assertIn({cpu}, masks)
        config.write_text(base.replace("before", "after"))
        run(command, "-s", "reload")
        wait_for(lambda: response(port) == (200, b"after"), "threshold reload")
    check.assertNotIn("configuration reloaded", errors.read_text())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pacend", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        for directory in ("bin", "conf", "logs"):
            (root / directory).mkdir()
        nginx = root / "bin/nginx"
        shutil.copy2(args.pacend.resolve(strict=True), nginx.with_name("pacend"))
        nginx.symlink_to("pacend")
        command = [nginx, "-p", str(root) + "/", "-c", "conf/nginx.conf"]
        check.assertIn("nginx version: PACEND/", run(command, "-V").stderr)
        compatibility_levels(root, command)
        pidfile = root / "logs/nginx.pid"
        with socket.socket() as reservation:
            reservation.bind((HOST, 0))
            port = reservation.getsockname()[1]
            site = configure(root, port, command)
        exercise(command, port, pidfile, site, daemon=False)
        exercise(command, port, pidfile, site, daemon=True)
        runtime_settings(root, command, port)
        mapped_site(root, command, port)
        relay_site(root, command, port)
    print("nginx CLI and lifecycle tests passed")


if __name__ == "__main__":
    main()
