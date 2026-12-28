"""Exercise JOIN locks with independent clients on an isolated TLS server."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def coordinate(client, port):
    def run(role):
        subprocess.run([client, port, role, "--disposable"], check=True, timeout=15)

    run("seed")
    holder = subprocess.Popen([client, port, "hold", "--disposable"])
    try:
        deadline = time.monotonic() + 10
        while not Path("lock_ready").exists():
            if holder.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError("Lock holder did not become ready")
            time.sleep(0.05)
        run("check")
    finally:
        Path("lock_release").touch()
        try:
            holder.wait(timeout=5)
        except subprocess.TimeoutExpired:
            holder.kill()
            holder.wait()
    if holder.returncode:
        raise RuntimeError("Lock holder failed")


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--coordinate":
        coordinate(sys.argv[2], sys.argv[3])
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("client", type=Path)
    args = parser.parse_args()
    runner = Path(__file__).with_name("run_sql_cursor.py").resolve()
    with tempfile.TemporaryDirectory(prefix="leto-lock-wrapper-") as tmp:
        wrapper = Path(tmp) / "client"
        wrapper.write_text(
            f"#!{sys.executable}\nimport os, sys\n"
            f"os.execv({sys.executable!r}, [{sys.executable!r}, {str(Path(__file__).resolve())!r}, "
            f"'--coordinate', {str(args.client.resolve())!r}, sys.argv[1]])\n"
        )
        wrapper.chmod(0o700)
        subprocess.run([sys.executable, str(runner), str(args.server.resolve()), str(wrapper)],
                       check=True, timeout=60)


if __name__ == "__main__":
    main()
