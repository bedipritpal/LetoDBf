"""Bounded Linux comparison of two-table managed SQL batches."""
from pathlib import Path
import os
import re
import statistics
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parent.parent
library = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "lib/librddleto.a"
if not sys.platform.startswith("linux"):
    raise SystemExit("Use Executar-Benchmark-LocalBatch-Windows.ps1 on Windows.")
with tempfile.TemporaryDirectory(prefix="leto-batch-bench-") as temp:
    work = Path(temp)
    client = work / "bench"
    subprocess.run(["hbmk2", str(root / "tests/benchmark_local_batch.prg"),
                    str(library), "-lssl", "-lcrypto", "-mt", "-gtstd",
                    "-o" + str(client)], cwd=root, check=True)
    env = os.environ.copy()
    env.pop("LETO_LOCAL_INCREMENTAL", None)
    subprocess.run([str(client), "seed"], env=env, check=True, timeout=180)
    results = {"snapshot": [], "incremental": []}
    for value, mode in enumerate(("snapshot", "incremental", "incremental",
                                  "snapshot", "snapshot", "incremental"), 2):
        run_env = env.copy()
        if mode == "incremental":
            run_env["LETO_LOCAL_INCREMENTAL"] = "1"
        result = subprocess.run([str(client), "update", str(value)], env=run_env,
                                capture_output=True, text=True, check=True, timeout=90)
        match = re.search(r"SQL_MS (\d+)", result.stdout)
        if not match:
            raise RuntimeError(result.stdout)
        results[mode].append(int(match.group(1)))
    for mode, times in results.items():
        print(mode, "SQL ms:", times, "median:", statistics.median(times))
