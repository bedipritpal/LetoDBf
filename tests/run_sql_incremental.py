"""Validate opt-in Linux SQL journaling using a freshly built RDD library."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parent.parent
library = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "lib/librddleto.a"
if not sys.platform.startswith("linux"):
    raise SystemExit("Incremental SQL journaling is currently Linux-only.")

with tempfile.TemporaryDirectory(prefix="leto-sql-incremental-") as temp:
    work = Path(temp)
    exe = work / "client"
    subprocess.run(["hbmk2", str(root / "tests/test_sql_local_write.prg"),
                    str(library), "-lssl", "-lcrypto", "-mt", "-gtstd",
                    "-o" + str(exe)], cwd=work, check=True)
    env = dict(os.environ, LETO_LOCAL_INCREMENTAL="1")
    def run(mode, environment):
        subprocess.run([str(exe), mode, "--disposable"], cwd=work,
                       env=environment, check=True, timeout=30)

    for mode in ("seed", "write", "delta-interrupt"):
        run(mode, env)
    if not (work / ".letodb-tx-active/incremental").is_file():
        raise RuntimeError("Incremental journal was not published")
    # Recovery must also run when the opt-in flag has been removed.
    normal = os.environ.copy()
    normal.pop("LETO_LOCAL_INCREMENTAL", None)
    run("recover", normal)
    run("read", normal)
    if (work / ".letodb-tx-active").exists():
        raise RuntimeError("Recovered journal was not retired")
    holder = subprocess.Popen([str(exe), "readhold", "--disposable"], cwd=work, env=normal)
    try:
        for _ in range(100):
            if (work / "locked.ready").exists():
                break
            if holder.poll() is not None:
                raise RuntimeError("Read guard exited early")
            time.sleep(.05)
        else:
            raise RuntimeError("Read guard did not acquire the directory gate")
        run("conflict", env)
    finally:
        holder.terminate()
        holder.wait(timeout=10)
    print("Incremental SQL, crash recovery and directory exclusion passed.")
