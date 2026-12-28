"""Bounded Linux bulk-update comparison using synthetic local DBFCDX data."""
from pathlib import Path
import os
import re
import statistics
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parent.parent
library = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "lib/librddleto.a"
if not sys.platform.startswith("linux"):
    raise SystemExit("This benchmark currently measures Linux only.")

with tempfile.TemporaryDirectory(prefix="leto-journal-bench-") as temp:
    work = Path(temp)
    client = work / "client"
    subprocess.run(["hbmk2", str(root / "tests/benchmark_local_journal.prg"),
                    str(library), "-lssl", "-lcrypto", "-mt", "-gtstd",
                    "-o" + str(client)], cwd=work, check=True)
    env = os.environ.copy()
    env.pop("LETO_LOCAL_INCREMENTAL", None)
    subprocess.run([str(client), "mass-seed"], cwd=work, env=env, check=True, timeout=180)

    def journal_size():
        total = 0
        for name in (".letodb-tx-build", ".letodb-tx-active"):
            path = work / name
            try:
                for item in path.iterdir():
                    try:
                        total += item.stat().st_size
                    except FileNotFoundError:
                        pass
            except FileNotFoundError:
                pass
        return total

    results = {"snapshot": [], "incremental": []}
    for value, mode in enumerate(("snapshot", "incremental", "incremental",
                                  "snapshot", "snapshot", "incremental"), 2):
        run_env = env.copy()
        if mode == "incremental":
            run_env["LETO_LOCAL_INCREMENTAL"] = "1"
        process = subprocess.Popen([str(client), "mass-update", str(value)], cwd=work,
                                   env=run_env, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True)
        peak = 0
        deadline = time.monotonic() + 120
        while process.poll() is None:
            peak = max(peak, journal_size())
            if time.monotonic() > deadline:
                process.kill()
                raise RuntimeError("Benchmark timed out.")
            time.sleep(.002)
        output, _ = process.communicate()
        match = re.search(r"SQL_MS (\d+)", output)
        if process.returncode or not match:
            raise RuntimeError(output)
        results[mode].append((int(match.group(1)), peak))
    print("Rows: 12000; updated per run: 6000")
    print("DBF bytes:", (work / "bench_items.dbf").stat().st_size)
    for mode, samples in results.items():
        print(mode, "SQL ms:", [s[0] for s in samples],
              "median ms:", statistics.median(s[0] for s in samples),
              "observed peak journal bytes:", max(s[1] for s in samples))
