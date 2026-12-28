"""Run a SQL cursor client against an isolated Linux TLS LetoDBf server."""
import argparse
import os
from pathlib import Path
import shutil
import signal
import socket
import ssl
import subprocess
import tempfile
import time

from run_transaction_undo import server_pids
from transaction_test_tls import configure_tls


def available_port():
    # LetoDBf also listens on the following port. Check both before startup.
    for _ in range(100):
        with socket.socket() as first, socket.socket() as second:
            first.bind(("127.0.0.1", 0))
            port = first.getsockname()[1]
            if not 20000 <= port < 65534:
                continue
            try:
                second.bind(("127.0.0.1", port + 1))
            except OSError:
                continue
            return port
    raise RuntimeError("No available adjacent test ports")


def stop_owned_server(exe, root):
    for sig in (signal.SIGTERM, signal.SIGKILL):
        for pid in server_pids(exe, root):
            try:
                os.kill(pid, sig)
            except ProcessLookupError:
                pass
        for _ in range(40):
            if not list(server_pids(exe, root)):
                return
            time.sleep(.05)
    raise RuntimeError("Disposable server did not stop")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("client", type=Path)
    parser.add_argument("--timeout", type=int, default=45)
    parser.add_argument("--separate-workareas", action="store_true",
                        help="Use shared tables with separate server work areas")
    args = parser.parse_args()
    if args.timeout < 1:
        parser.error("--timeout must be positive")
    server, client = args.server.resolve(), args.client.resolve()

    with tempfile.TemporaryDirectory(prefix="leto-sqlcursor-") as directory:
        root = Path(directory).resolve()
        exe = root / "letodb"
        shutil.copy2(server, exe)
        (root / "data").mkdir()
        configure_tls(root)
        env = os.environ.copy()
        context = ssl.create_default_context(cafile=str(root / "ca.pem"))
        context.minimum_version = ssl.TLSVersion.TLSv1_3
        try:
            for attempt in range(3):
                port = available_port()
                (root / "letodb.ini").write_text(
                    f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={root / 'data'}\n"
                    "Default_Driver=CDX\n" +
                    ("Share_Tables=1\nNo_Save_WA=0\n" if args.separate_workareas else
                     "Share_Tables=0\nNo_Save_WA=1\n") +
                    "Debug=0\nPass_for_Login=0\n"
                )
                subprocess.run([str(exe)], cwd=root, env=env, check=True, timeout=15,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                deadline = time.monotonic() + 8
                ready = False
                while time.monotonic() < deadline:
                    if list(server_pids(exe, root)):
                        try:
                            with socket.create_connection(("127.0.0.1", port), timeout=.3) as sock:
                                with context.wrap_socket(sock, server_hostname="127.0.0.1"):
                                    ready = True
                                    break
                        except (OSError, ssl.SSLError):
                            pass
                    time.sleep(.1)
                if ready:
                    break
                stop_owned_server(exe, root)
            else:
                log = root / "letodbf.log"
                detail = log.read_text(errors="replace")[-1500:] if log.exists() else "No server log."
                raise RuntimeError("Disposable TLS server failed to start.\n" + detail)
            subprocess.run([str(client), str(port), "--disposable"], cwd=root,
                           env=env, check=True, timeout=args.timeout)
        finally:
            stop_owned_server(exe, root)


if __name__ == "__main__":
    main()
