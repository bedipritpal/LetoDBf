"""Benchmark independent JOIN writers on a disposable TLS server."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import tempfile
import time


def percentile(values, fraction):
    return sorted(values)[max(0, math.ceil(len(values) * fraction) - 1)]


def coordinate(port):
    cfg = json.loads(os.environ["LETO_LOAD_CONFIG"])
    client = os.environ["LETO_LOAD_CLIENT"]
    common = [str(cfg[k]) for k in ("clients", "rows_per_client", "rounds", "batch")]

    def command(role, worker=0):
        return [client, port, role, str(worker), *common, cfg["partition"], "--disposable"]

    subprocess.run(command("seed"), check=True, timeout=cfg["timeout"],
                   stdout=subprocess.DEVNULL)
    workers = []
    try:
        for worker in range(1, cfg["clients"] + 1):
            with open(f"worker-{worker}.log", "w") as log:
                workers.append(subprocess.Popen(command("worker", worker),
                                                 stdout=log, stderr=log))
        deadline = time.monotonic() + 60
        while not all(Path(f"ready-{i}").exists() for i in range(1, len(workers) + 1)):
            if any(p.poll() is not None for p in workers) or time.monotonic() > deadline:
                raise RuntimeError("Worker startup failed")
            time.sleep(0.02)
        started = time.monotonic()
        Path("start-load").touch()
        for p in workers:
            if p.wait(timeout=cfg["timeout"]) != 0:
                raise RuntimeError("A load worker failed")
        seconds = time.monotonic() - started
        samples = []
        for i in range(1, len(workers) + 1):
            samples.extend(map(int, re.findall(r"BATCH (\d+)",
                                                Path(f"worker-{i}.log").read_text())))
        expected = cfg["clients"] * cfg["rounds"] * math.ceil(
            cfg["rows_per_client"] / cfg["batch"])
        if len(samples) != expected:
            raise RuntimeError("Unexpected number of batch samples")
        subprocess.run(command("verify"), check=True, timeout=cfg["timeout"],
                       stdout=subprocess.DEVNULL)
        updates = cfg["clients"] * cfg["rows_per_client"] * cfg["rounds"]
        print(json.dumps({
            "joined_rows_updated": updates,
            "dbf_records_updated": updates * 2,
            "elapsed_seconds": round(seconds, 3),
            "joined_rows_per_second": round(updates / seconds, 2),
            "batch_latency_ms": {"samples": len(samples),
                                 "median": statistics.median(samples),
                                 "p95": percentile(samples, 0.95),
                                 "max": max(samples)},
            "conflicts_retried": sum(Path(f"worker-{i}.log").read_text().count("CONFLICT")
                                     for i in range(1, len(workers) + 1)),
            "integrity": "passed"
        }))
    except Exception:
        for path in Path(".").glob("worker-*.log"):
            print(path.read_text(errors="replace")[-1500:], file=sys.stderr)
        raise
    finally:
        for p in workers:
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--coordinate":
        coordinate(sys.argv[2])
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("client", type=Path)
    parser.add_argument("--clients", type=int, default=4)
    parser.add_argument("--rows-per-client", type=int, default=250)
    parser.add_argument("--rounds", type=int, default=2)
    parser.add_argument("--batch", type=int, default=25)
    parser.add_argument("--partition", choices=("disjoint", "shared"), default="disjoint")
    parser.add_argument("--recovery", choices=("on", "off", "both"), default="both")
    parser.add_argument("--timeout", type=int, default=600)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not (1 <= args.clients <= 32 and 1 <= args.rows_per_client <= 10000
            and args.clients * args.rows_per_client <= 100000
            and 1 <= args.rounds <= 100 and 1 <= args.batch <= 1000
            and args.timeout > 0):
        parser.error("Invalid workload limits")
    cfg = {k: getattr(args, k) for k in
           ("clients", "rows_per_client", "rounds", "batch", "timeout", "partition")}
    results = []
    modes = ("off", "on") if args.recovery == "both" else (args.recovery,)
    runner = Path(__file__).with_name("run_sql_cursor.py").resolve()
    with tempfile.TemporaryDirectory(prefix="leto-load-runner-") as tmp:
        wrapper = Path(tmp) / "client"
        wrapper.write_text(
            f"#!{sys.executable}\nimport os,sys\n"
            f"os.execv({sys.executable!r}, [{sys.executable!r}, "
            f"{str(Path(__file__).resolve())!r}, '--coordinate', sys.argv[1]])\n")
        wrapper.chmod(0o700)
        for mode in modes:
            env = os.environ.copy()
            env.pop("LETO_TX_RECOVERY", None)
            if mode == "on":
                env["LETO_TX_RECOVERY"] = "1"
            env.update(LETO_LOAD_CONFIG=json.dumps(cfg),
                       LETO_LOAD_CLIENT=str(args.client.resolve()))
            proc = subprocess.run(
                [sys.executable, str(runner), str(args.server.resolve()), str(wrapper),
                 "--timeout", str(args.timeout * 3)],
                env=env, text=True, stdout=subprocess.PIPE, check=True,
                timeout=args.timeout * 3 + 60)
            results.append({"recovery": mode, **json.loads(proc.stdout.strip())})
    report = {"schema_version": 1, "environment_alias": "local-test",
              "transport": "TLS", "workload": cfg,
              "partitioning": args.partition, "results": results}
    output = json.dumps(report, indent=2) + "\n"
    if args.output:
        args.output.write_text(output)
    print(output, end="")


if __name__ == "__main__":
    main()
