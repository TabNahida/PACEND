"""Compare two gateway executables on one loopback origin per payload size."""
import argparse
import contextlib
import csv
import http.client
import json
import os
from pathlib import Path
import resource
import socket
import subprocess
import sys
import tempfile
import time


def port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


@contextlib.contextmanager
def server(command, address):
    with subprocess.Popen(command, stdout=subprocess.DEVNULL) as proc:
        try:
            for _ in range(250):
                if proc.poll() is not None:
                    raise RuntimeError(f"{command[0]} exited during startup")
                try:
                    with socket.create_connection(("127.0.0.1", address), timeout=.2):
                        break
                except OSError:
                    time.sleep(.02)
            else:
                raise TimeoutError("gateway or origin did not start")
            yield proc
        finally:
            if proc.poll() is None:
                proc.kill()


def count(origin):
    with contextlib.closing(http.client.HTTPConnection("127.0.0.1", origin, timeout=3)) as http_conn:
        http_conn.request("GET", "/count")
        return int(http_conn.getresponse().read().split()[0])


def stop(proc):
    proc.terminate()
    for _ in range(500):
        pid, status, usage = os.wait4(proc.pid, os.WNOHANG)
        if pid:
            proc.returncode = os.waitstatus_to_exitcode(status)
            if proc.returncode:
                raise RuntimeError(f"gateway exited with {proc.returncode}")
            return usage
        time.sleep(.01)
    raise TimeoutError("gateway did not drain")


def percentile(histogram):
    left = (sum(histogram.values()) * 99 + 99) // 100
    for us, n in sorted(histogram.items(), key=lambda item: int(item[0])):
        left -= n
        if left <= 0:
            return int(us)
    raise ValueError("empty histogram")


def command(args, role, *argv):
    if args.pin:
        return ["taskset", "-c", args.pin[role], *argv]
    return list(argv)


def origin_seconds(pid):
    # Only used on Linux, with the long-lived Go origin.
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")


def measure(args, binary, workers, origin, origin_pid, size, requests, logging):
    address = port()
    with tempfile.TemporaryDirectory() as work:
        config = Path(work) / "pace.toml"
        log = Path(work) / "access.jsonl"
        observe = '[observability]\naccess_log = "access.jsonl"\n' if logging else ""
        config.write_text(f"""listen = "127.0.0.1:{address}"
workers = {workers}
max_requests_per_connection = 10000000
{observe}
[[site]]
hosts = ["localhost"]
[[site.proxy]]
prefix = "/"
upstreams = ["http://127.0.0.1:{origin}"]
relay_threshold = 131072
""")
        before = count(origin)
        peak = None
        with server(command(args, 0, binary, "run", "-c", config), address) as proc:
            if args.diagnostics:
                client_start = resource.getrusage(resource.RUSAGE_CHILDREN)
                origin_start = origin_seconds(origin_pid)
            row = json.loads(subprocess.check_output(command(args, 2,
                args.traffic, "-port", str(address), "-bytes", str(size),
                "-connections", str(args.connections), "-requests", str(requests)), timeout=180))
            if args.diagnostics:
                client_end = resource.getrusage(resource.RUSAGE_CHILDREN)
                origin_cpu = origin_seconds(origin_pid) - origin_start
            if sys.platform == "linux":
                # wait4 can include the Python launcher's pre-exec RSS on Linux.
                status = Path(f"/proc/{proc.pid}/status").read_text().splitlines()
                peak = next((int(line.split()[1]) for line in status if line.startswith("VmHWM:")), None)
            usage = stop(proc)
        total = (requests + 1) * args.connections  # one warmup on each connection
        if count(origin) - before != total or row["completed"] != requests * args.connections:
            raise ValueError("unexpected request count")
        if logging:
            with log.open() as stream:
                logged = 0
                for line in stream:
                    record = json.loads(line)
                    if record["status"] != 200 or record["body_bytes_sent"] != size or record["relayed"] != (size >= 131072):
                        raise ValueError(record)
                    logged += 1
                if logged != total:
                    raise ValueError("lost log records")
        elif log.exists():
            raise ValueError("unexpected access log")
        metrics = (row["completed"], round(row["completed"] / row["seconds"], 2),
                   percentile(row["service_us"]), round(usage.ru_utime + usage.ru_stime, 5),
                   peak or usage.ru_maxrss // (1024 if sys.platform == "darwin" else 1))
        if args.diagnostics:
            client_cpu = client_end.ru_utime + client_end.ru_stime - client_start.ru_utime - client_start.ru_stime
            metrics += (round(row["seconds"], 6), round(usage.ru_utime, 6), round(usage.ru_stime, 6),
                        usage.ru_nvcsw, usage.ru_nivcsw, round(origin_cpu, 4), round(client_cpu, 6), row["dials"])
        return metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traffic")
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--connections", type=int, default=8)
    parser.add_argument("--size", type=int, choices=(1024, 1048576), help="restrict the matrix to one response size")
    parser.add_argument("--requests", type=int, help="measured requests per connection")
    parser.add_argument("--logging", choices=("on", "off", "both"), default="both")
    parser.add_argument("--pin", nargs=3, metavar=("GATEWAY", "ORIGIN", "CLIENT"), help="Linux taskset CPU lists")
    parser.add_argument("--diagnostics", action="store_true", help="include Linux CPU and context-switch counters")
    parser.add_argument("--labels", nargs=2, metavar=("BEFORE", "AFTER"), default=("paced", "pacend"))
    parser.add_argument("--workers", type=int, nargs=2, metavar=("BEFORE", "AFTER"), default=(1, 1))
    args = parser.parse_args()
    if args.rounds < 1 or not 1 <= args.connections <= 512:
        parser.error("positive rounds and 1 to 512 connections required")
    if args.requests is not None and not 1 <= args.requests < 10000000:
        parser.error("requests must fit the connection limit including warmup")
    if not all(1 <= workers <= 256 for workers in args.workers):
        parser.error("workers must be between 1 and 256")
    if (args.pin or args.diagnostics) and sys.platform != "linux":
        parser.error("CPU pinning and diagnostics require Linux")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    columns = ["round", "build", "bytes", "logging", "completed", "rps", "p99_us", "cpu_s", "peak_rss_kib"]
    if args.diagnostics:
        columns.extend(["seconds", "user_s", "system_s", "nvcsw", "nivcsw", "origin_cpu_s", "client_cpu_s", "dials"])
    writer.writerow(columns)
    pair = list(zip(args.labels, (args.before.resolve(), args.after.resolve()), args.workers))
    for size, default_requests in [(1024, 5000), (1048576, 192)]:
        if args.size and size != args.size:
            continue
        requests = args.requests or default_requests
        address = port()
        with server(command(args, 1, args.traffic, "-origin", "-port", str(address), "-bytes", str(size)), address) as origin:
            for logging in {"both": [False, True], "on": [True], "off": [False]}[args.logging]:
                for i in range(args.rounds):
                    for name, binary, workers in (pair if i % 2 == 0 else reversed(pair)):
                        metrics = measure(args, binary, workers, address, origin.pid, size, requests, logging)
                        writer.writerow([i + 1, name, size, int(logging), *metrics])
                        sys.stdout.flush()


if __name__ == "__main__":
    main()
