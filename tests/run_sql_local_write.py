"""Validate local DBFCDX SQL writes in a disposable directory."""
from pathlib import Path
from contextlib import contextmanager
import os
import shutil
import subprocess
import tempfile
import time


@contextmanager
def workspace():
    path = Path(tempfile.mkdtemp(prefix="leto-local-sql-"))
    try:
        yield path
    finally:
        # Windows may retain the executable mapping briefly after exit.
        for attempt in range(40):
            try:
                shutil.rmtree(path)
                break
            except PermissionError:
                if attempt == 39:
                    raise
                time.sleep(.5)


def main():
    root = Path(__file__).resolve().parent.parent
    with workspace() as work:
        exe = work / ("client.exe" if os.name == "nt" else "client")
        output = exe.with_suffix("") if os.name == "nt" else exe
        subprocess.run(["hbmk2", str(root / "tests/test_sql_local_write.prg"),
                        str(root / "letodb.hbc"), "-mt", "-gtstd", "-o" + str(output)] +
                       (["-comp=zig"] if os.name == "nt" else []), check=True)

        def run(mode):
            subprocess.run([str(exe), mode, "--disposable"], cwd=work, check=True, timeout=30)

        for mode in ("seed", "write", "interrupt", "recover", "read"):
            run(mode)
        for mode in ("hold", "readhold"):
            ready = work / "locked.ready"
            ready.unlink(missing_ok=True)
            holder = subprocess.Popen([str(exe), mode, "--disposable"], cwd=work)
            try:
                deadline = time.monotonic() + 10
                while not ready.exists():
                    if holder.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("Lock holder did not start")
                    time.sleep(.1)
                run("conflict")
            finally:
                holder.terminate()
                holder.wait(timeout=10)
                del holder
    print("Local DBFCDX SQL writes: PASS")


if __name__ == "__main__":
    main()
