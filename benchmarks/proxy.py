#!/usr/bin/env python3
"""Compare PACEND and nginx with optional previous, PACE and lite_nginx builds against one origin."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import contextlib
import errno
import http.client
import json
import os
from pathlib import Path
import re
import resource
import shutil
import signal
import socket
import statistics
import subprocess
import tempfile
import threading
import time

HOST = "127.0.0.1"
REQUEST_HOST = "localhost"
PROFILES = {
    "plain": "proxy_pass http://backend;",
    "uri": "proxy_pass http://backend/;",
    "host": "proxy_pass http://backend/;\n            proxy_set_header Host $host;",
    "pool": "proxy_pass http://backend;\n            proxy_read_timeout 30s;",
    "original": "proxy_pass http://backend$request_uri;\n            proxy_read_timeout 30s;",
    "article": ("proxy_pass http://backend;\n            proxy_set_header Host benchmark-backend;"
                "\n            proxy_read_timeout 30s;"),
}
PROFILES["same-host"] = PROFILES["article"]
TUNED = {"article", "pool", "original", "same-host"}
PROXY = """
    upstream backend { server 127.0.0.1:%d; %s }
    server {
        listen 127.0.0.1:%d%s;
        location / {
            %s
            proxy_http_version 1.1;
            %s
            proxy_buffering %s;
            proxy_request_buffering off;
        }
    }
"""
# A final summary only. A per-response Lua callback would copy every payload in wrk.
SUMMARY = """
function done(s, latency)
    local e = s.errors
    print("summary", s.duration, s.requests, s.bytes, latency:percentile(99),
          e.connect + e.read + e.write + e.timeout + e.status)
end
"""


def certificate(root):
    subprocess.run([
        "openssl", "req", "-newkey", "rsa:2048", "-nodes", "-x509", "-days", "1",
        "-subj", "/CN=localhost", "-addext", f"subjectAltName=IP:{HOST}",
        "-keyout", root / "key.pem", "-out", root / "cert.pem",
    ], check=True)


def lite_config(args, root, port, backend, secure):
    # Same upstream group and wildcard route as the project's openresty/configs/lite_nginx.conf.
    identity = f'certificate "{root}/cert.pem"; certificate_key "{root}/key.pem";' if secure else ""
    article = args.profile in TUNED
    host = "proxy_set_header Host benchmark-backend;" if args.profile in ("article", "same-host") else ""
    return f"""worker_processes {args.workers};
http {{
    listen {HOST}:{port}{" ssl" if secure else ""};
    access_log off;
    client_max_body_size 16m;
    connection_pool {{
        keepalive_size {256 if article else 128};
        keepalive_timeout {60 if article else 30}s;
        steal auto;
        max_idle_total 512;
        initial_group_capacity 16;
    }}
    upstream backend {{
        server {HOST}:{backend};
        connect_timeout 3s;
        read_timeout 30s;
        send_timeout 30s;
    }}
    server {{
        server_name localhost {HOST};
        {identity}
        {host}
        location /* {{
            access_log off;
            proxy_pass upstream://backend;
            proxy_buffering off;
        }}
    }}
}}
"""


def server_command(args, root, name, prefix, port, backend):
    if name == "origin" and args.origin:
        print(f"origin: {args.origin} (http_benchmark_backend)", flush=True)
        return [args.origin, str(port), str(args.origin_workers)]
    config = prefix / "nginx.conf"
    secure = args.h2load and not (args.h1 or args.h2c)
    if name == "lite":
        config.write_text(lite_config(args, root, port, backend, secure))
        print(f"lite: {args.lite_nginx}", flush=True)
        command = [args.lite_nginx, "--config", config]
        subprocess.run([*command, "--check-config"], check=True, timeout=10)
        return command
    pacend = name in ("pacend", "before", "baseline")
    standalone = name in ("pace", "pace_before")
    binary = getattr(args, name) if pacend or standalone else args.nginx
    version = subprocess.check_output([binary, "-v"], stderr=subprocess.STDOUT, text=True, timeout=5)
    print(f"{name}: {binary} ({version.strip()})", flush=True)
    if standalone:
        command = [binary, str(port), str(backend), str(args.workers)]
        if secure or args.profile != "plain":
            command.append(args.profile)
        if secure:
            command.extend([root / "cert.pem", root / "key.pem"])
        return command
    if not pacend and "pacend" in version.lower():
        raise RuntimeError("--nginx must point to a separate nginx installation")

    # nginx before 1.25.1 requires the HTTP/2 flag on listen, including Ubuntu 22.04/24.04.
    match = re.search(r"(?:nginx|openresty)/(\d+)\.(\d+)\.(\d+)", version)
    old = not pacend and (not match or tuple(map(int, match.groups())) < (1, 25, 1))
    protocol = " ssl http2;" if old else " ssl;\n        http2 on;"
    if not pacend:
        protocol += "\n        ssl_protocols TLSv1.3;"
    tls = f'''{protocol}
        ssl_certificate "{root}/cert.pem";
        ssl_certificate_key "{root}/key.pem"''' if secure else ""
    if args.h2c and backend and not pacend:
        tls = " http2" if old else ";\n        http2 on"
    article = args.profile in TUNED
    if backend:
        pool = "keepalive 256; keepalive_timeout 60s;" if article else "keepalive 128;"
        profile = PROFILES[args.profile]
        if args.add_header:
            profile += "\n            add_header X-Test enabled;"
        buffering = "on" if name == "pacend" and args.pacend_buffering else "off"
        connection = "" if pacend else "proxy_set_header Connection '';"
        site = PROXY % (backend, pool, port, tls, profile, connection, buffering)
        if args.locations > 1:
            siblings = "".join(f"location /service/{n}/ {{ return 204; }}\n"
                               for n in range(args.locations - 1))
            site = site.replace("location / {", siblings + "location / {")
    else:
        # Check the Host that the upstream actually receives during the timed run as well.
        check = f"if ($http_host != {client_host(args)}) {{ return 400; }}" if client_host(args) else ""
        sendfile = "" if pacend else f"sendfile {args.sendfile};"
        site = f'server {{ listen {HOST}:{port}; root "{root}/www"; {sendfile} {check} }}'
    compat = pacend and Path(binary).name in ("nginx", "openresty")
    if backend and args.access_log and not compat:
        raise ValueError("--access-log requires PACEND's nginx or openresty compatibility symlink")
    lifecycle = "" if pacend and not compat else f'pid "{prefix}/nginx.pid";\nerror_log "{prefix}/logs/error.log";'
    # Distribution packages often compile in root-owned absolute temporary paths.
    temp = "" if pacend else "\n".join(f'    {kind}_temp_path "{prefix}/{kind}";'
                                       for kind in ("client_body", "proxy", "fastcgi", "uwsgi", "scgi"))
    config.write_text(f"""daemon off;
{lifecycle}
worker_processes {args.workers if backend else args.origin_workers};
events {{ worker_connections {8192 if article else 4096}; }}
http {{
    access_log {"logs/access.log combined" if backend and args.access_log else "off"};
    keepalive_requests {1000000 if article else 100000};
    {"keepalive_timeout 70s; client_max_body_size 16m;" if article else ""}
{temp}
    {site}
}}
""")
    command = [binary, "-p", str(prefix) + "/", "-c", config]
    if compat:
        test = subprocess.run([*command, "-t"], capture_output=True, text=True, timeout=5, check=True)
        if "successful (PACEND)" not in test.stderr:
            raise RuntimeError(f"{name}: expected a successful PACEND configuration check:\n{test.stderr}")
    return command


@contextlib.contextmanager
def server(args, root, name, backend=None, counts=None, processes=None):
    prefix = root / name
    (prefix / "logs").mkdir(parents=True)
    with socket.socket() as sock:
        sock.bind((HOST, 0))
        port = sock.getsockname()[1]

    command = server_command(args, root, name, prefix, port, backend)
    if args.affinity:
        command = ["taskset", "-c", args.affinity[1 if backend is None else 0], *command]
    process = subprocess.Popen(command, start_new_session=True)
    try:
        deadline = time.monotonic() + 10
        while process.poll() is None and time.monotonic() < deadline:
            try:
                with socket.create_connection((HOST, port), timeout=1):
                    break
            except OSError:
                time.sleep(0.05)
        else:
            log = prefix / "logs" / "error.log"
            detail = log.read_text(errors="replace") if log.exists() else ""
            raise RuntimeError(f"{name} failed to listen on {HOST}:{port}\n{detail}")
        if processes is not None:
            processes[name] = process.pid
        yield port
        if backend and args.access_log:
            log = prefix / "logs/access.log"
            deadline = time.monotonic() + 3
            while not log.exists() or not log.stat().st_size:
                if time.monotonic() >= deadline:
                    raise RuntimeError(f"{name} did not write the access log")
                time.sleep(0.05)
    except Exception:
        log = prefix / "logs" / "error.log"
        if log.exists() and log.stat().st_size:
            with log.open("rb") as f:
                f.seek(max(0, log.stat().st_size - 1200))
                print(f"{name} log tail:\n{f.read().decode(errors='replace')}", flush=True)
        raise
    finally:
        # Servers run in their own process groups. Reap them serially after all
        # clients so the delta includes just this master and its waited workers.
        usage = resource.getrusage(resource.RUSAGE_CHILDREN)
        with contextlib.suppress(ProcessLookupError):
            os.killpg(process.pid, signal.SIGTERM)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait()
        if counts and counts[name] and process.returncode == 0:
            after = resource.getrusage(resource.RUSAGE_CHILDREN)
            cpu = after.ru_utime + after.ru_stime - usage.ru_utime - usage.ru_stime
            print(f"{name} CPU (including startup, warm-up, shutdown): {cpu:.3f}s, "
                  f"{cpu * 1e6 / counts[name]:.3f} us/req", flush=True)


def client_host(args):
    if args.profile == "same-host":
        return "benchmark-backend"
    return REQUEST_HOST if args.profile == "host" else None


def host_override(args):
    # h2load maps a custom Host to :authority in HTTP/2 mode.
    return ["-H", f"Host: {client_host(args)}"] if client_host(args) else []


def verify(args, port, path, payload, h2_root=None, *, proxy=False):
    if h2_root is not None:
        protocol = ["--http2-prior-knowledge"] if args.h2c else ["--http2", "--cacert", h2_root / "cert.pem"]
        scheme = "http" if args.h2c else "https"
        result = subprocess.check_output([
            "curl", "-q", "--noproxy", "*", "-fsS", *protocol,
            *host_override(args), "-w", "%{http_version} %{http_code}", f"{scheme}://{HOST}:{port}{path}",
        ], timeout=5)
        if result != payload + b"2 200":
            raise RuntimeError(f"{port}{path} expected HTTP/2 200 with exact file contents")
        return
    with contextlib.closing(http.client.HTTPConnection(HOST, port, timeout=5)) as conn:
        conn.request("GET", path, headers={"Host": client_host(args)} if client_host(args) else {})
        response = conn.getresponse()
        if proxy and args.add_header and response.getheader("X-Test") != "enabled":
            raise RuntimeError(f"{port}{path} missing or repeated X-Test header")
        if response.status != 200 or response.read() != payload:
            raise RuntimeError(f"{port}{path} returned HTTP {response.status} or unexpected content")


def legacy_measurements(output, log):
    """Older h2load prints counters but exposes percentiles only through its request log."""
    def counters(pattern):
        match = re.search(pattern, output)
        if not match:
            raise RuntimeError(f"missing h2load counters\n{output}")
        return map(int, match.groups())

    summary = re.search(r"finished in ([\d.]+)(us|ms|s), ([\d.]+) req/s", output)
    if not summary:
        raise RuntimeError(f"missing h2load summary\n{output}")
    elapsed, unit, rps = summary.groups()
    requests = counters(r"requests: (\d+) total, (\d+) started, (\d+) done, (\d+) succeeded, "
                        r"(\d+) failed, (\d+) errored, (\d+) timeout")
    statuses = counters(r"status codes: (\d+) 2xx, (\d+) 3xx, (\d+) 4xx, (\d+) 5xx")
    data, = counters(r"traffic: .*\((\d+)\) data")
    # Microseconds elapsed per completed request. Read only after the client exits.
    with log.open("rb") as rows:
        times = sorted(int(row.split(b"\t")[2]) for row in rows)
    counts = dict(zip(("total", "started", "done", "succeeded", "failed", "errored", "timeout"), requests))
    if not times or len(times) != counts["done"]:
        raise RuntimeError(f"incomplete h2load request log ({len(times)} records)\n{output}")
    return {
        "duration": float(elapsed) * {"us": 1e-6, "ms": .001, "s": 1}[unit],
        "request_per_second": float(rps),
        "requests": counts,
        "status_codes": dict(zip(("2xx", "3xx", "4xx", "5xx"), statuses)),
        "traffic": {"data": data},
        "performance": {"request": {"p99": times[(99 * len(times) - 1) // 100] / 1e6}},
    }


def negotiated_h2(output):
    # h2load workers can print a start notification between a label and its value.
    clean = re.sub(r"Main benchmark duration is started for thread #\d+\.\r?\n", "", output)
    return "TLS Protocol: TLSv1.3" in clean and "Application protocol: h2" in clean


def measure_h2load(args, root, port, path, size, seconds, *, fixed_count=None, prefix=()):
    modern = "--output-file" in args.h2_help
    report = root / ("h2load.json" if modern else "requests.tsv")
    report.unlink(missing_ok=True)
    conns, streams = args.connections, args.streams
    if args.article:
        # Tier 1 GET settings in fiber-gateway-cpp/scripts/benchmark/openresty/run_matrix.sh.
        if size >= 4 * 1024 * 1024:
            conns, streams = (64, 1) if args.h1 else (16, 4)
        elif size >= 256 * 1024:
            conns, streams = (128, 1) if args.h1 else (16, 8)
        else:
            conns, streams = (256, 1) if args.h1 else (32, 8)
    url = f"{'http' if args.h1 or args.h2c else 'https'}://{HOST}:{port}{path}"
    options = [f"--output-file={report}" if modern else f"--log-file={report}"]
    if args.h1:
        options.append("--h1")
    elif args.h2c:
        options.append("--no-tls-proto=h2c")
    else:
        options.append("--alpn-list=h2" if "--alpn-list" in args.h2_help else "--npn-list=h2")
        if "--tls13-ciphers" in args.h2_help:
            options.append("--tls13-ciphers=TLS_AES_128_GCM_SHA256")
    threads = args.threads
    if fixed_count and not args.perf_requests:
        threads = conns = streams = 1
    if fixed_count and fixed_count < conns * streams:
        raise ValueError("perf request count must cover all concurrent streams")
    output = subprocess.check_output([
        *prefix, *args.client_prefix, args.h2load, f"-t{threads}", f"-c{conns}", f"-m{streams}",
        f"-n{fixed_count}" if fixed_count else f"-D{seconds}s",
        *options, *host_override(args), url,
    ], text=True, timeout=seconds + 10)
    if not (args.h1 or args.h2c) and not negotiated_h2(output):
        raise RuntimeError(f"expected TLS 1.3 and HTTP/2\n{output}")
    stats = json.loads(report.read_text())["measurements"] if modern else legacy_measurements(output, report)
    requests = stats["requests"]
    status = stats["status_codes"]
    done = requests["done"]
    # Timed h2load may stop with a request in flight on each stream.
    if (not done or done != requests["succeeded"] or done != requests["total"]
            or not 0 <= requests["started"] - done <= conns * streams
            or requests["failed"] or requests["errored"] or requests["timeout"]
            or status["2xx"] < done or status["3xx"] or status["4xx"] or status["5xx"]
            or (fixed_count and (done != fixed_count or requests["started"] != done or
                                 status["2xx"] != done or stats["traffic"]["data"] != done * size))
            or (not fixed_count and stats["duration"] < seconds * 0.99)
            or stats["traffic"]["data"] < done * size):
        raise RuntimeError(f"failed or incomplete run\n{output}")
    return stats["request_per_second"], stats["performance"]["request"]["p99"] * 1000, done


def measure_wrk(args, root, port, path, size, seconds):
    url = f"http://{HOST}:{port}{path}"
    run = subprocess.run(
        [*args.client_prefix, args.wrk, f"-t{args.threads}", f"-c{args.connections}", f"-d{seconds}s",
         *host_override(args), "-s", root / "summary.lua", url],
        stdout=subprocess.PIPE, text=True, timeout=seconds + 10, check=True,
    )
    summary = run.stdout.rstrip().rpartition("\n")[-1].split()
    if len(summary) != 6 or summary[0] != "summary":
        raise RuntimeError(f"missing wrk summary\n{run.stdout}")
    duration, requests, received, p99, errors = map(int, summary[1:])
    if errors or duration < seconds * 1_000_000 or not requests or received < requests * size:
        raise RuntimeError(f"failed or incomplete run\n{run.stdout}")
    return requests * 1_000_000 / duration, p99 / 1000, requests


def payload_for(root, kib, origin):
    size = 64 if kib == "64b" else int(kib) * 1024
    if origin:
        # Exact payloads of example/http_benchmark_backend.cpp at commit 60978885.
        suffix = {"0": "0", "64b": "64b", "1024": "1m", "4096": "4m"}.get(kib, kib + "k")
        pattern = {"1": b"a", "64": b"b", "1024": b"c"}.get(kib, b"ABCDEFGHIJKLMNOPQRSTUVWXYZ")
        payload = (pattern * (size // len(pattern) + 1))[:size]
        return f"/bench/{suffix}", payload
    path = f"/{kib}.bin"
    payload = (bytes(range(256)) * ((size + 255) // 256))[:size]
    (root / "www" / path[1:]).write_bytes(payload)
    return path, payload


def proxy_members(pid):
    # Include the master's workers, but never a client or the common origin.
    group = os.getpgid(pid)
    members = []
    for entry in Path("/proc").iterdir():
        if entry.name.isdigit():
            with contextlib.suppress(ProcessLookupError, PermissionError):
                if os.getpgid(int(entry.name)) == group:
                    members.append(entry.name)
    if str(pid) not in members or group != pid:
        raise RuntimeError("proxy process group changed")
    return sorted(members)


def worker_snapshot(proxy, origin):
    # Include supervised workers, acceptors and the origin. Thread IDs alone
    # cannot identify a worker if it restarts between the two snapshots.
    threads = {}
    for role, leader in (("proxy", proxy), ("origin", origin)):
        for pid in proxy_members(leader):
            for task in Path(f"/proc/{pid}/task").iterdir():
                start = task.joinpath("stat").read_text().rsplit(")", 1)[1].split()[19]
                cpu, wait, switches = map(int, task.joinpath("schedstat").read_text().split()[:3])
                migrations = None
                # /proc/<tid>/sched requires CONFIG_SCHED_DEBUG.
                with contextlib.suppress(FileNotFoundError, PermissionError):
                    sched = task.joinpath("sched").read_text()
                    field = re.search(r"^se\.nr_migrations\s*:\s*(\d+)", sched, re.MULTILINE)
                    migrations = int(field[1]) if field else None
                threads[role, pid, task.name, start] = (cpu, wait, switches, migrations)
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return threads, usage.ru_utime + usage.ru_stime


def worker_sample(processes, name, measure, *params):
    pids = processes[name], processes["origin"]
    before, client_start = worker_snapshot(*pids)
    sample = measure(*params)
    after, client_end = worker_snapshot(*pids)
    if before.keys() != after.keys():
        raise RuntimeError(f"{name}: thread set changed during measurement")
    threads = []
    for key, (cpu, wait, switches, migrations) in after.items():
        role, pid, tid, _ = key
        c, w, s, m = before[key]
        moved = None if m is None or migrations is None else migrations - m
        threads.append(dict(role=role, pid=int(pid), tid=int(tid), cpu_ns=cpu - c, wait_ns=wait - w,
                            switches=switches - s, migrations=moved))
    for role in ("origin", "proxy"):
        if not any(t["cpu_ns"] for t in threads if t["role"] == role):
            raise RuntimeError(f"{name}: no {role} CPU time recorded, check Linux schedstat availability")
    return sample, dict(threads=threads, client_s=client_end - client_start)


def write_sizes(args, root, name, pid, port, kib, path, size):
    """Count bytes returned by Linux socket writes on both legs, without recording payloads."""
    protocol = "h1" if args.h1 else "h2c" if args.h2c else "h2"
    report = args.write_sizes / f"{args.profile}-{protocol}-{kib}-{name}.csv"
    events = ",".join("syscalls:sys_exit_" + event for event in ("sendto", "sendmsg", "write", "writev"))
    trace = root / f"{name}.perf"
    requests = args.perf_requests or 256
    measure_h2load(args, root, port, path, size, max(5, args.seconds), fixed_count=requests,
                   prefix=["perf", "record", "-q", "-m", "512", "-e", events, "-p",
                           ",".join(proxy_members(pid)), "-o", trace, "--"])
    output = subprocess.run(["perf", "script", "-i", trace, "-F", "trace:event,trace"],
                            text=True, capture_output=True, check=True, timeout=30)
    if "LOST" in output.stderr.upper() or "PERF_RECORD_LOST" in output.stdout:
        raise RuntimeError(f"{name}: incomplete perf trace")
    histogram = Counter()
    for line in output.stdout.splitlines():
        match = re.fullmatch(r"\s*syscalls:sys_exit_(\w+):\s+(0x[0-9a-fA-F]+|-?\d+)\s*", line)
        if not match:
            raise RuntimeError(f"unexpected perf trace line: {line!r}")
        count = int(match[2], 0)
        if 0 < count <= 0x7fffffff:  # perf also prints negative errno returns as unsigned hex
            histogram[match[1], count] += 1
    if sum(length * n for (_, length), n in histogram.items()) < size * requests or not histogram:
        raise RuntimeError(f"{name}: insufficient write samples")
    report.write_text("syscall,bytes,count\n" + "".join(
        f"{event},{length},{count}\n" for (event, length), count in sorted(histogram.items())))
    print(f"{report}: {sum(histogram.values())} successful writes over {requests} requests", flush=True)


def memory_probe(args, root, name, pid, port, kib, path, size):
    """Measure Linux process-group memory separately from throughput runs."""
    members = proxy_members(pid)

    def memory():
        # AnonHugePages is a subset of anonymous RSS, not an extra PSS component.
        totals = Counter()
        for member in members:
            fields = {}
            for line in Path(f"/proc/{member}/smaps_rollup").read_text().splitlines():
                key, _, value = line.partition(":")
                if key in ("Pss", "Pss_Anon", "Pss_File", "AnonHugePages"):
                    fields[key] = int(value.split()[0]) / 1024
            if "Pss" not in fields:
                raise RuntimeError(f"{name}: missing Pss for {member}")
            totals.update(fields)
        return totals

    def counters():
        faults = ticks = 0
        for member in members:
            # Fields 10, 14 and 15. The comm field can contain spaces and parentheses.
            fields = Path(f"/proc/{member}/stat").read_text().rsplit(")", 1)[1].split()
            faults += int(fields[7])
            ticks += int(fields[11]) + int(fields[12])
        return faults, ticks

    samples = []
    stop = threading.Event()

    def sample():
        while not stop.wait(0.1):
            samples.append(memory())

    initial = memory()["Pss"]
    with ThreadPoolExecutor(max_workers=1) as pool:
        sampler = pool.submit(sample)
        try:
            faults, ticks = counters()
            _, _, done = measure_h2load(args, root, port, path, size, args.seconds)
            final_faults, final_ticks = counters()
        finally:
            stop.set()
        sampler.result()
    after = memory()["Pss"]
    time.sleep(3)
    idle = memory()["Pss"]
    if not samples or members != proxy_members(pid):
        raise RuntimeError(f"{name}: incomplete process group samples")
    cpu = (final_ticks - ticks) * 1e6 / os.sysconf("SC_CLK_TCK") / done
    pss = [sample["Pss"] for sample in samples]
    print(f"memory {kib} {name} {done} {initial:.2f} {statistics.median(pss):.2f} {max(pss):.2f} "
          f"{after:.2f} {idle:.2f} {(final_faults - faults) / done:.4f} {cpu:.2f}", flush=True)
    fields = ("Pss_Anon", "Pss_File", "AnonHugePages")
    if all(all(key in sample for key in fields) for sample in samples):
        values = [statistics.median(sample[key] for sample in samples) for key in fields]
        print(f"breakdown {kib} {name} " + " ".join(f"{v:.2f}" for v in values), flush=True)


def readiness_probe(args, root, name, pid, port, kib, path, size):
    """Split Linux epoll operations and would-block reads without recording socket data."""
    protocol = "h1" if args.h1 else "h2c" if args.h2c else "h2"
    report = args.readiness / f"{args.profile}-{protocol}-{kib}-{name}.csv"
    requests = args.perf_requests or 256
    # perf stat prints duplicate tracepoint names in command-line order.
    events = [
        ("ctl", "sys_enter_epoll_ctl", None),
        ("add", "sys_enter_epoll_ctl", "op == 1"),
        ("del", "sys_enter_epoll_ctl", "op == 2"),
        ("mod", "sys_enter_epoll_ctl", "op == 3"),
        ("ctl_failed", "sys_exit_epoll_ctl", "ret < 0"),
        ("recvfrom", "sys_exit_recvfrom", None),
        ("eagain", "sys_exit_recvfrom", f"ret == -{errno.EAGAIN}"),
        # PACE checks idle HTTP/1 connections with MSG_PEEK before reuse.
        # Entry flags and exit results are separate counts, not matched calls.
        ("peek", "sys_enter_recvfrom", f"flags & {int(socket.MSG_PEEK)}"),
        # New upstream connections don't need an idle probe. Keep the raw count
        # so a cold pool can be distinguished from steady-state reuse.
        ("connect", "sys_enter_connect", None),
    ]
    # PACE batches concurrent idle probes with poll(..., 0) on Linux epoll.
    # Some architectures expose only ppoll. Its timeout is a pointer, so don't
    # report it as a zero-timeout poll or treat a missing tracepoint as zero.
    for tracefs in (Path("/sys/kernel/tracing"), Path("/sys/kernel/debug/tracing")):
        syscalls = tracefs / "events/syscalls"
        try:
            entries = {entry.name for entry in syscalls.iterdir()}
        except OSError:
            continue
        with contextlib.suppress(OSError):
            layout = (syscalls / "sys_enter_poll/format").read_text()
            if "timeout_msecs" in layout:
                events.append(("poll0", "sys_enter_poll", "timeout_msecs == 0"))
        for call in ("epoll_wait", "epoll_pwait", "epoll_pwait2", "sendmsg", "sendto"):
            if "sys_enter_" + call in entries:
                events.append((call, "sys_enter_" + call, None))
        break
    raw = root / f"{name}-readiness.stat"
    command = ["perf", "stat", "-p", ",".join(proxy_members(pid)), "-x,", "-o", raw]
    for _, event, condition in events:
        command.extend(["-e", "syscalls:" + event])
        if condition:
            command.extend(["--filter", condition])
    measure_h2load(args, root, port, path, size, args.seconds, fixed_count=requests, prefix=[*command, "--"])
    rows = [s.split(",") for s in raw.read_text().splitlines() if ",syscalls:" in s]
    if (len(rows) != len(events) or any(not row[0].isdigit() or row[2] != "syscalls:" + event
                                        for row, (_, event, _) in zip(rows, events))):
        raise RuntimeError(f"{name}: incomplete readiness counters")
    counts = {label: int(row[0]) for row, (label, _, _) in zip(rows, events)}
    if (counts["ctl"] != counts["add"] + counts["del"] + counts["mod"]
            or counts["ctl_failed"] > counts["ctl"] or counts["eagain"] > counts["recvfrom"]):
        raise RuntimeError(f"{name}: inconsistent readiness counters {counts}")
    report.write_text("requests," + ",".join(counts) + "\n" +
                      f"{requests}," + ",".join(map(str, counts.values())) + "\n")
    print(f"{report}: readiness counts over {requests} requests {counts}", flush=True)


def probe(args, root, name, pid, port, kib, path, size):
    members = proxy_members(pid)
    protocol = "h1" if args.h1 else "h2c" if args.h2c else "h2"
    prefix = args.perf_dir / f"{args.profile}-{protocol}-{kib}-{name}"
    target = ["-p", ",".join(members)]
    # Serial by default. Use --perf-requests to include multiplexing and batching.
    events = ["read", "readv", "recvmsg", "recvfrom", "recvmmsg", "write", "writev", "sendmsg", "sendto",
              "sendmmsg", "sendfile", "sendfile64", "splice", "epoll_wait", "epoll_pwait", "epoll_pwait2",
              "epoll_ctl", "io_uring_enter"]
    available = set(subprocess.check_output(["perf", "list", "--raw-dump", "syscalls:sys_enter_*"],
                                            text=True, timeout=10).split())
    trace = ",".join(event for name in events if (event := "syscalls:sys_enter_" + name) in available)
    if not trace:
        raise RuntimeError("perf cannot access syscall tracepoints")
    # With -p the load generator only defines the measurement interval.
    csv = prefix.with_suffix(".csv")
    requests = args.perf_requests or 256
    measure_h2load(args, root, port, path, size, args.seconds, fixed_count=requests,
                   prefix=["perf", "stat", *target, "-e", trace, "-x,", "-o", csv, "--"])
    rows = [line.split(",") for line in csv.read_text().splitlines() if ",syscalls:" in line]
    if len(rows) != len(trace.split(",")) or any(not row[0].isdigit() for row in rows) or not sum(
            int(row[0]) for row in rows):
        raise RuntimeError(f"{name}: incomplete perf stat counters in {csv}")
    measure_h2load(args, root, port, path, size, 3,
                   prefix=["perf", "record", *target, "-e", "cpu-clock", "-F", "997",
                           "-o", prefix.with_suffix(".data"), "--"])
    print(f"{prefix}: syscall counts over {requests} requests, CPU samples at load", flush=True)


def report_pairs(kib, results):
    # Compare within each rotation before aggregating. A ratio of independent
    # medians can pair samples from very different periods of host load.
    for old, new in (("before", "pacend"), ("pace_before", "pace"), ("lite", "pacend"),
                     ("lite", "pace"), ("pace", "pacend")):
        if old not in results or new not in results:
            continue
        ratios = [b[0] / a[0] for a, b in zip(results[old], results[new])]
        wins = sum(r > 1 for r in ratios)
        print(f"paired {kib} KiB {new}/{old} median req/s change {statistics.median(ratios) - 1:+.2%} "
              f"wins {wins}/{len(ratios)}", flush=True)


def benchmark(args, root):
    if args.affinity:
        print("CPU affinity proxy={} origin={} client={}".format(*args.affinity), flush=True)
    if args.pacend_buffering:
        print("proxy_buffering on for pacend only (before remains off)", flush=True)
    if args.h2load:
        args.h2_help = subprocess.check_output([args.h2load, "--help"], text=True, timeout=5)
        if "--output-file" not in args.h2_help:
            if "--log-file" not in args.h2_help:
                raise RuntimeError("h2load needs --output-file or --log-file")
            print("h2load: legacy per-request file logging enabled for p99", flush=True)
        if not (args.h1 or args.h2c):
            certificate(root)
        tool = "h2load (HTTP/1.1)" if args.h1 else "h2load (h2c)" if args.h2c else "h2load (TLS 1.3, h2)"
        measure, h2_root = measure_h2load, None if args.h1 else root
    else:
        (root / "summary.lua").write_text(SUMMARY)
        tool, measure, h2_root = "wrk (HTTP/1.1)", measure_wrk, None
    (root / "www").mkdir()
    if os.geteuid() == 0 and not args.origin:
        # nginx may drop privileges before opening the public payload files.
        root.chmod(0o711)
    with contextlib.ExitStack() as stack:
        processes = {}
        origin = stack.enter_context(server(args, root, "origin", processes=processes))
        names = ["nginx", "pacend"]
        if args.lite_nginx:
            names.append("lite")
        if args.baseline:
            names.append("baseline")
        if args.before:
            names.append("before")
        if args.pace:
            names.append("pace")
        if args.pace_before:
            names.append("pace_before")
        if args.only:
            if set(args.only) - set(names):
                raise ValueError("--only requires an executable for every selected proxy")
            names = args.only
        counts = dict.fromkeys(names, 0)
        ports = {n: stack.enter_context(server(args, root, n, origin, counts, processes)) for n in names}
        if args.worker_stats:
            stats = stack.enter_context(args.worker_stats.open("x"))
        if args.perf_dir or args.memory or args.write_sizes or args.readiness:
            if args.memory:
                print("memory KiB proxy done initial_MiB median_MiB max_MiB after_MiB idle_MiB minflt/req cpu_us/req")
                print("breakdown KiB proxy median_anon_PSS_MiB median_file_PSS_MiB median_anon_huge_RSS_MiB")
                diagnostic = memory_probe
            elif args.readiness:
                args.readiness.mkdir(parents=True, exist_ok=True)
                diagnostic = readiness_probe
            elif args.write_sizes:
                args.write_sizes.mkdir(parents=True, exist_ok=True)
                diagnostic = write_sizes
            else:
                args.perf_dir.mkdir(parents=True, exist_ok=True)
                diagnostic = probe
            for kib in args.sizes:
                path, payload = payload_for(root, kib, args.origin)
                verify(args, origin, path, payload)
                for name, port in ports.items():
                    verify(args, port, path, payload, h2_root, proxy=True)
                    diagnostic(args, root, name, processes[name], port, kib, path, len(payload))
                    verify(args, port, path, payload, h2_root, proxy=True)
            return
        concurrency = "article concurrency" if args.article else f"{args.connections} connections x {args.streams} streams"
        print(f"{args.profile} profile, {args.locations} locations, {args.workers} workers, "
              f"{args.origin_workers} origin workers, {args.threads} {tool} threads, {concurrency}, "
              f"{args.rounds} x {args.seconds}s per proxy, {args.warmup}s warm-up per size", flush=True)
        print("   KiB   round    proxy        req/s    p99 (ms)", flush=True)
        for index, kib in enumerate(args.sizes):
            path, payload = payload_for(root, kib, args.origin)
            verify(args, origin, path, payload)
            results = {n: [] for n in names}
            for i in range(args.rounds + 1):
                # Rotate the first proxy so every implementation occupies every slot once per cycle.
                offset = (index + i) % len(names)
                for name in names[offset:] + names[:offset]:
                    port = ports[name]
                    verify(args, port, path, payload, h2_root, proxy=True)
                    try:
                        params = args, root, port, path, len(payload), args.seconds if i else args.warmup
                        if args.worker_stats and i:
                            sample, cpu = worker_sample(processes, name, measure, *params)
                        else:
                            sample = measure(*params)
                        # A failed origin can leave already-established upstream connections alive.
                        # Check that it can still serve a new connection before counting this sample.
                        verify(args, origin, path, payload)
                    except Exception as error:
                        raise RuntimeError(f"{name}: {path}, round {i}") from error
                    counts[name] += sample[2] + 1  # one extra request for the payload check
                    if i:
                        results[name].append(sample[:2])
                        if args.worker_stats:
                            record = dict(proxy=name, round=i, size=len(payload), req_s=sample[0],
                                          p99_ms=sample[1], requests=sample[2], workers=args.workers,
                                          origin_workers=args.origin_workers, client_threads=args.threads,
                                          affinity=args.affinity, **cpu)
                            print(json.dumps(record), file=stats, flush=True)
                        print(f"{kib:>6} {i:7} {name:>8} {sample[0]:12.1f} {sample[1]:11.3f}", flush=True)
            for name in names:
                rps, p99 = map(statistics.median, zip(*results[name]))
                print(f"{kib:>6}  median {name:>8} {rps:12.1f} {p99:11.3f}", flush=True)
            report_pairs(kib, results)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.ArgumentDefaultsHelpFormatter)
    for name in ("pacend", "nginx", "wrk"):
        parser.add_argument("--" + name, default=name, metavar="PATH", help="executable")
    parser.add_argument("--baseline", metavar="PATH", help="additional PACEND build for a three-revision comparison")
    parser.add_argument("--before", metavar="PATH", help="also benchmark a previous PACEND build, e.g. build/before/nginx")
    parser.add_argument("--only", nargs="+", choices=["nginx", "pacend", "baseline", "before", "pace", "pace_before", "lite"],
                        help="limit the comparison to selected proxies")
    diagnostics = parser.add_mutually_exclusive_group()
    diagnostics.add_argument("--worker-stats", type=Path, metavar="JSONL",
                             help="save Linux thread CPU, run queue wait and client CPU per timed round to a new file")
    diagnostics.add_argument("--perf-dir", type=Path, help="Linux perf diagnostics instead of throughput measurements")
    diagnostics.add_argument("--write-sizes", type=Path, help="Linux perf write size histograms")
    diagnostics.add_argument("--readiness", type=Path, help="Linux perf epoll_ctl operations and recvfrom EAGAIN counts")
    parser.add_argument("--perf-requests", type=int, metavar="N",
                        help="count perf events over N requests at benchmark concurrency "
                             "(default: 256 serial requests)")
    diagnostics.add_argument("--memory", action="store_true", help="sample Linux proxy group PSS, faults and CPU")
    parser.add_argument("--pace", metavar="PATH", help="also benchmark the stand-alone PACE app.proxy control")
    parser.add_argument("--pace-before", metavar="PATH", help="second PACE control for comparing library builds")
    parser.add_argument("--profile", choices=PROFILES, default="plain",
                        help="plain, uri, host, pool, original ($request_uri), article (fixed Host), "
                             "or same-host (fixed Host already present)")
    parser.add_argument("--locations", type=int, default=1,
                        help="number of locations including the / proxy (always request /)")
    parser.add_argument("--origin-workers", type=int, default=2, help="workers in the common origin")
    parser.add_argument("--origin", metavar="PATH", help="use fiber's http_benchmark_backend instead of nginx files")
    parser.add_argument("--h2load", metavar="PATH", help="use HTTP/2 over TLS with h2load, openssl and curl")
    parser.add_argument("--lite-nginx", metavar="PATH", help="also include lite_nginx on Linux")
    parser.add_argument("--sendfile", choices=["on", "off"], default="on", help="nginx origin sendfile mode")
    protocol = parser.add_mutually_exclusive_group()
    protocol.add_argument("--h1", action="store_true", help="use cleartext HTTP/1.1 with h2load")
    protocol.add_argument("--h2c", action="store_true", help="use cleartext HTTP/2 with prior knowledge")
    parser.add_argument("--sizes", nargs="+", choices="0 64b 1 4 16 64 256 1024 4096".split(),
                        default=["1", "64", "1024"], help="GET response sizes in KiB, or 64b for 64 bytes")
    parser.add_argument("--streams", type=int, default=1, help="concurrent requests per HTTP/2 connection")
    parser.add_argument("--affinity", nargs=3, metavar=("PROXY", "ORIGIN", "CLIENT"),
                        help="Linux taskset CPU lists for each role, e.g. --affinity 3 4-7 0-2")
    parser.add_argument("--article", action="store_true", help="use article's h2load GET concurrency per file size")
    parser.add_argument("--pacend-buffering", action="store_true",
                        help="enable proxy_buffering only on pacend, leaving before and other controls unchanged")
    parser.add_argument("--add-header", action="store_true", help="add and verify a fixed X-Test response header")
    parser.add_argument("--access-log", action="store_true", help="enable and check the combined access log")
    for name, default in dict(seconds=5, warmup=2, rounds=3, workers=2, connections=64, threads=4).items():
        parser.add_argument("--" + name, default=default, type=int, help=name)
    args = parser.parse_args()
    if args.worker_stats and not Path("/proc/self/schedstat").is_file():
        parser.error("--worker-stats needs Linux /proc with schedstat")
    args.client_prefix = []
    if args.affinity:
        if not shutil.which("taskset"):
            parser.error("--affinity requires Linux taskset")
        for cpus in args.affinity:
            if subprocess.run(["taskset", "-c", cpus, "true"]).returncode:
                parser.error(f"cannot run on CPU list {cpus}")
        args.client_prefix = ["taskset", "-c", args.affinity[2]]
    if args.pacend_buffering and args.only and "pacend" not in args.only:
        parser.error("--pacend-buffering requires pacend in --only")
    perf = args.perf_dir or args.write_sizes or args.readiness
    if args.perf_requests is not None and (args.perf_requests < 1 or not perf):
        parser.error("--perf-requests requires a positive count and --perf-dir, --write-sizes or --readiness")
    if (args.add_header or args.access_log) and (
            not args.h1 or not args.only or set(args.only) - {"before", "pacend"}):
        parser.error("--add-header and --access-log require --h1 and --only pacend and/or before")
    if (perf or args.memory) and not args.h2load:
        parser.error("perf and memory diagnostics require --h2load")
    if args.only and len(args.only) != len(set(args.only)):
        parser.error("repeated proxy in --only")
    if (args.pace or args.pace_before) and (args.profile not in ("plain", "pool", "article") or args.locations != 1):
        parser.error("--pace supports plain, pool or article profiles with one location")
    if args.lite_nginx and (args.profile not in ("plain", "pool", "article", "same-host") or args.locations != 1):
        parser.error("--lite-nginx supports plain, pool, article and same-host with one location")
    if args.origin and args.profile == "host":
        parser.error("the host profile needs the nginx origin to validate the upstream Host")
    if min(args.seconds, args.warmup, args.rounds, args.workers, args.connections, args.threads, args.streams,
           args.locations, args.origin_workers) < 1:
        parser.error("all counts must be positive")
    if not args.h2load and (args.h1 or args.h2c or args.article or args.streams != 1):
        parser.error("--h1, --h2c, --article and --streams require --h2load")
    if args.h1 and args.streams != 1:
        parser.error("--h1 requires one stream")
    if args.article and (args.threads != 4 or args.streams != 1 or args.connections != 64):
        parser.error("--article sets the concurrency, omit --threads, --connections and --streams")
    if args.connections % args.threads:
        parser.error("connections must be divisible by threads")
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    with tempfile.TemporaryDirectory(prefix="pacend-bench-") as directory:
        benchmark(args, Path(directory).resolve())


if __name__ == "__main__":
    main()
