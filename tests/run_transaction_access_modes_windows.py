"""Verify recovery ownership on Windows using disposable NTFS directories."""
import os
from pathlib import Path
import shutil
import socket
import ssl
import subprocess
import tempfile
import time

from transaction_test_tls import configure_tls

ROOT = Path(__file__).resolve().parent.parent


def main():
    if os.name != "nt":
        raise SystemExit("Windows is required.")
    with tempfile.TemporaryDirectory(prefix="leto-access-") as tmp:
        root = Path(tmp).resolve()
        data = root / "data"
        data.mkdir()
        configure_tls(root)
        context = ssl.create_default_context(cafile=str(root / "ca.pem"))
        context.minimum_version = ssl.TLSVersion.TLSv1_3
        processes = []

        def start(name, recovery, share, nosave, expected):
            directory = root / name
            directory.mkdir()
            exe = directory / "letodb.exe"
            shutil.copy2(ROOT / "bin/letodb.exe", exe)
            while True:
                with socket.socket() as first, socket.socket() as second:
                    first.bind(("127.0.0.1", 0))
                    port = first.getsockname()[1]
                    if not 20000 <= port < 65534:
                        continue
                    try:
                        second.bind(("127.0.0.1", port + 1))
                    except OSError:
                        continue
                    break
            (directory / "letodb.ini").write_text(
                f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={data}\n"
                f"Share_Tables={share}\nNo_Save_WA={nosave}\nPass_for_Login=0\n",
                encoding="ascii",
            )
            env = os.environ.copy()
            for key in ("LETO_TX_RECOVERY", "LETO_TX_FAULT", "LETO_TX_RESTORE_FAULT"):
                env.pop(key, None)
            if recovery:
                env["LETO_TX_RECOVERY"] = "1"
            p = subprocess.Popen([str(exe)], cwd=directory, env=env,
                                 creationflags=subprocess.CREATE_NO_WINDOW,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            processes.append(p)
            deadline = time.monotonic() + 12
            while time.monotonic() < deadline:
                if p.poll() is not None:
                    log = directory / "letodbf.log"
                    if not expected and log.exists() and (
                        "transaction recovery initialization failed" in log.read_text(errors="replace")
                    ):
                        return p
                    raise RuntimeError(f"{name}: unexpected exit {p.returncode}")
                if expected:
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=.3) as sock:
                            with context.wrap_socket(sock, server_hostname="127.0.0.1"):
                                return p
                    except OSError:
                        pass
                time.sleep(.1)
            raise RuntimeError(f"{name}: startup timed out")

        def stop(p):
            if p.poll() is None:
                p.terminate()
                p.wait(timeout=10)

        try:
            start("reject-share", True, 1, 1, False)
            start("reject-save", True, 0, 0, False)
            owner = start("owner", True, 0, 1, True)
            start("reject-second-owner", True, 0, 1, False)
            start("reject-shared", False, 0, 1, False)
            stop(owner)
            shared = start("shared", False, 1, 1, True)
            start("reject-owner-with-shared", True, 0, 1, False)
            stop(shared)
            start("owner-after-release", True, 0, 1, True)
            print("Recovery access modes: 7 scenarios passed")
        finally:
            for p in reversed(processes):
                stop(p)


if __name__ == "__main__":
    main()
