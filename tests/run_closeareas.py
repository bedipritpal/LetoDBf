"""Run against disposable TLS servers only. Usage: run_closeareas.py server client [--old-server PATH] [--shared]."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def run(server, client, old=False, shared=False):
    with tempfile.TemporaryDirectory(prefix="leto-closeareas-") as tmp:
        root = Path(tmp)
        exe = root / "letodb"
        shutil.copy2(server, exe)
        data = root / "data"
        data.mkdir()
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-keyout", str(root / "key.pem"), "-out", str(root / "ca.pem"),
                        "-days", "1", "-subj", "/CN=localhost", "-addext",
                        "subjectAltName=IP:127.0.0.1"], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        (root / "letodb.ini").write_text(
            f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={data}\n"
            "Default_Driver=CDX\nShare_Tables=0\nNo_Save_WA=1\nDebug=0\nPass_for_Login=0\n")
        env = os.environ.copy()
        env.pop("LETO_TRANSPORT", None)
        env.update(LETO_TLS_CERT=str(root / "ca.pem"), LETO_TLS_KEY=str(root / "key.pem"),
                   LETO_TLS_CA=str(root / "ca.pem"))
        def pids():
            for entry in Path("/proc").iterdir():
                if entry.name.isdigit():
                    try:
                        if os.readlink(entry / "exe") == str(exe):
                            yield int(entry.name)
                    except OSError:
                        pass
        try:
            subprocess.run([str(exe)], cwd=root, env=env, check=True, timeout=15,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(0.4)
            subprocess.run([str(Path(client).resolve()), f"127.0.0.1:{port}"] +
                           (["old"] if old else ["shared"] if shared else []), cwd=root, env=env, check=True, timeout=90)
        finally:
            import signal
            for pid in pids():
                try:
                    os.kill(pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
            time.sleep(0.2)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server")
    parser.add_argument("client")
    parser.add_argument("--old-server")
    parser.add_argument("--shared", action="store_true")
    args = parser.parse_args()
    run(args.server, args.client, shared=args.shared)
    if args.old_server:
        run(args.old_server, args.client, old=True)
