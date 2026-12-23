"""Run the two-client test against an explicitly disposable local LETO server."""
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("executable", type=pathlib.Path)
parser.add_argument("port", type=int)
parser.add_argument("--disposable", action="store_true", required=True)
parser.add_argument("--file-lock", action="store_true",
                    help="Hold a caller-owned file lock during the writer transaction")
parser.add_argument("--reservations", action="store_true",
                    help="Verify a competing append cannot consume a pending reservation")
args = parser.parse_args()
if not 20000 <= args.port <= 65534:
    parser.error("port must be between 20000 and 65534")
with tempfile.TemporaryDirectory(prefix="letodb-isolation-") as directory:
    command = [str(args.executable.resolve()), str(args.port), "--disposable"]
    processes = []
    try:
        for role in ("writer", "reader"):
            processes.append(subprocess.Popen(command + [role, directory,
                                                        "locked" if args.file_lock else
                                                        "reserved" if args.reservations else "normal"]))
        codes = [process.wait(timeout=45) for process in processes]
        if any(codes):
            raise SystemExit(1)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
                process.wait()
