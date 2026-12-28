"""Compare disposable TLS connection bursts using matching client/server builds."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import shutil
import socket
import statistics
import subprocess
import tempfile
import time


def reserve_port():
    for _ in range(100):
        with socket.socket() as first, socket.socket() as second:
            first.bind(("127.0.0.1", 0))
            port = first.getsockname()[1]
            if not 20000 <= port <= 65534:
                continue
            try:
                second.bind(("127.0.0.1", port + 1))
            except OSError:
                continue
            return port
    raise RuntimeError("Cannot reserve consecutive local ports")


def percentile(values, fraction):
    return sorted(values)[math.ceil(len(values) * fraction) - 1]


def run_case(server, client, openssl, programs, threads, rounds, timeout):
    with tempfile.TemporaryDirectory(prefix="leto-burst-") as tmp:
        root = Path(tmp)
        exe = root / ("letodb.exe" if os.name == "nt" else "letodb")
        shutil.copy2(server, exe)
        (root / "data").mkdir()
        port = reserve_port()
        conf = root / "openssl.cnf"
        conf.write_text("[req]\ndistinguished_name=dn\nprompt=no\n[dn]\nCN=localhost\n")
        env = os.environ.copy()
        env.pop("LETO_TRANSPORT", None)
        env.pop("LETO_SHARED_POOL", None)
        env.update(OPENSSL_CONF=str(conf), LETO_TLS_CERT=str(root / "ca.pem"),
                   LETO_TLS_KEY=str(root / "key.pem"), LETO_TLS_CA=str(root / "ca.pem"))
        subprocess.run([str(openssl), "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-days", "1", "-keyout", str(root / "key.pem"), "-out",
                        str(root / "ca.pem"), "-subj", "/CN=localhost",
                        "-addext", "subjectAltName=IP:127.0.0.1"], env=env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        (root / "letodb.ini").write_text(
            f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={root / 'data'}\n"
            f"Users_Max={programs * threads + 32}\nTables_Max={max(999, programs * threads * 2)}\n"
            "Default_Driver=CDX\nShare_Tables=0\nNo_Save_WA=1\nDebug=0\n"
            "Pass_for_Login=0\nEnableFileFunc=1\n")
        workers = []
        server_process = None
        try:
            if os.name == "nt":
                server_process = subprocess.Popen([str(exe), "config", "letodb.ini"],
                    cwd=root, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            else:
                subprocess.run([str(exe)], cwd=root, env=env, check=True, timeout=20,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            deadline = time.monotonic() + 20
            while True:
                if server_process and server_process.poll() is not None:
                    raise RuntimeError("Server exited during startup")
                try:
                    with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                        break
                except OSError:
                    if time.monotonic() > deadline:
                        raise RuntimeError("Server startup timeout")
                    time.sleep(0.1)
            base = [str(client), str(port)]
            subprocess.run([*base, "seed", "0", "1", "1", "--disposable"], cwd=root,
                           env=env, check=True, timeout=timeout, stdout=subprocess.DEVNULL)
            for i in range(programs):
                with (root / f"worker-{i}.log").open("w") as log:
                    workers.append(subprocess.Popen(
                        [*base, "worker", str(i), str(threads), str(rounds), "--disposable"],
                        cwd=root, env=env, stdout=log, stderr=log))
            deadline = time.monotonic() + timeout
            while not all((root / f"ready-{i}").exists() for i in range(programs)):
                if any(p.poll() is not None for p in workers) or time.monotonic() > deadline:
                    raise RuntimeError("Worker startup failed")
                time.sleep(0.02)
            started = time.monotonic()
            (root / "start-burst").touch()
            for p in workers:
                if p.wait(timeout=max(1, deadline - time.monotonic())):
                    raise RuntimeError("Worker failed")
            elapsed = time.monotonic() - started
            samples = []
            for i in range(programs):
                samples.extend((int(a), int(b)) for a, b in re.findall(
                    r"SAMPLE (\d+) (\d+)", (root / f"worker-{i}.log").read_text(errors="replace")))
            if len(samples) != programs * threads:
                raise RuntimeError("Missing samples")
            connect = [a for a, _ in samples]
            total = [b for _, b in samples]
            def stats(values):
                return {"median_ms": statistics.median(values),
                        "p95_ms": percentile(values, .95), "max_ms": max(values)}
            return {"connections": len(samples), "elapsed_seconds": round(elapsed, 3),
                    "connect": stats(connect), "session": stats(total), "integrity": "passed"}
        finally:
            for p in workers:
                if p.poll() is None:
                    p.kill()
                    p.wait()
            if os.name != "nt":
                subprocess.run([str(exe), "stop"], cwd=root, env=env, timeout=15,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                time.sleep(.3)
            elif server_process and server_process.poll() is None:
                server_process.terminate()
                server_process.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", nargs=3, action="append", required=True,
                        metavar=("LABEL", "SERVER", "CLIENT"))
    parser.add_argument("--openssl", default="openssl")
    parser.add_argument("--programs", type=int, default=16)
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--rounds", type=int, default=3, help="Reads per connection")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=180)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not (1 <= args.programs <= 32 and 1 <= args.threads <= 16 and
            args.programs * args.threads <= 256 and 1 <= args.rounds <= 20 and
            1 <= args.repeats <= 10 and args.timeout >= 10):
        parser.error("Invalid workload limits")
    openssl = shutil.which(args.openssl)
    if not openssl:
        parser.error("OpenSSL executable not found")
    runs = []
    for repeat in range(args.repeats):
        # Alternate order to reduce systematic warm-up bias.
        builds = args.build if repeat % 2 == 0 else list(reversed(args.build))
        for label, server, client in builds:
            result = run_case(Path(server).resolve(), Path(client).resolve(), openssl,
                              args.programs, args.threads, args.rounds, args.timeout)
            runs.append({"build": label, "repeat": repeat + 1, **result})
    report = {"schema_version": 1, "transport": "TLS", "data": "synthetic",
              "programs": args.programs, "threads_per_program": args.threads,
              "reads_per_connection": args.rounds, "runs": runs}
    content = json.dumps(report, indent=2) + "\n"
    if args.output:
        args.output.write_text(content)
    print(content, end="")


if __name__ == "__main__":
    main()
