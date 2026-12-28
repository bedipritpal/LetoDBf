"""Measure DBFCDX lock retention after closing a second file descriptor on Linux."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent


def main():
    if not sys.platform.startswith("linux"):
        raise SystemExit("Linux is required.")
    with tempfile.TemporaryDirectory(prefix="leto-lock-retention-") as tmp:
        root = Path(tmp)
        client = root / "probe"
        subprocess.run(["hbmk2", str(ROOT / "tests/test_local_dbf_lock_retention.prg"),
                        "-gtstd", "-o" + str(client)], cwd=ROOT, check=True,
                       stdout=subprocess.DEVNULL)
        for kind in ("record", "file"):
            for mode in ("same-process", "external"):
                case = root / f"{kind}-{mode}"
                case.mkdir()

                def run(role):
                    return subprocess.run([str(client), role, kind, mode], cwd=case,
                                          timeout=25, stdout=subprocess.PIPE,
                                          stderr=subprocess.PIPE, text=True)

                if run("seed").returncode:
                    raise RuntimeError("Seed failed")
                holder = subprocess.Popen([str(client), "hold", kind, mode], cwd=case,
                                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                try:
                    def wait_for(name):
                        deadline = time.monotonic() + 10
                        while not (case / name).exists():
                            if holder.poll() is not None or time.monotonic() > deadline:
                                raise RuntimeError(f"{kind}: holder did not reach {name}")
                            time.sleep(.02)

                    wait_for("ready")
                    before = run("probe")
                    if before.returncode != 1 or before.stdout.strip() != "BLOCKED":
                        raise RuntimeError(f"{kind}: initial lock was not respected")
                    if mode == "external":
                        with (case / "probe.dbf").open("rb") as file:
                            file.read(1)
                    (case / "close-request").touch()
                    wait_for("closed")
                    probe = run("probe")
                    after = probe.returncode
                    if (after, probe.stdout.strip()) not in ((0, "ACQUIRED"), (1, "BLOCKED")):
                        raise RuntimeError(f"{kind}: probe failed ({after})")
                    if mode == "external" and after != 1:
                        raise RuntimeError(f"{kind}: external read released the lock")
                    print(f"{kind} {mode}: initial=blocked after_descriptor_close=" +
                          ("blocked" if after == 1 else "acquired"), flush=True)
                finally:
                    (case / "release").touch()
                    try:
                        holder.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        holder.kill()
                        holder.wait()
                if holder.returncode:
                    raise RuntimeError(f"{kind}: holder failed")


if __name__ == "__main__":
    main()
