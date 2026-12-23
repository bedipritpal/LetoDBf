"""Exercise disconnect cleanup against a disposable local LETO server."""
import argparse
import pathlib
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument("executable", type=pathlib.Path)
parser.add_argument("port", type=int)
parser.add_argument("--disposable", action="store_true", required=True)
args = parser.parse_args()
if not 20000 <= args.port <= 65534:
    parser.error("port must be between 20000 and 65534")

with tempfile.TemporaryDirectory(prefix="letodb-guard-") as directory:
    command = [str(args.executable.resolve()), str(args.port), "--disposable"]
    processes = []

    def wait_for(name):
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            if (pathlib.Path(directory) / name).exists():
                return
            time.sleep(0.05)
        raise TimeoutError(name)

    try:
        owner = subprocess.Popen(command + ["owner", directory])
        processes.append(owner)
        wait_for("active")
        observer = subprocess.Popen(command + ["observer", directory])
        processes.append(observer)
        wait_for("checked")
        owner.kill()
        owner.wait()
        if observer.wait(timeout=25):
            raise SystemExit(1)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
                process.wait()
