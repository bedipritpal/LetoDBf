"""Verify Linux recovery ownership using isolated servers and directories."""
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import tempfile
import time

from run_transaction_undo import ROOT, server_pids
from transaction_test_tls import configure_tls


def main():
    with tempfile.TemporaryDirectory(prefix="leto-access-modes-") as tmp:
        root = Path(tmp).resolve()
        executable = root / "letodb"
        shutil.copy2(ROOT / "bin/letodb", executable)
        data = root / "data"
        data.mkdir()
        configure_tls(root)
        instances = []

        def stop(directory):
            for sig in (signal.SIGTERM, signal.SIGKILL):
                for pid in server_pids(directory / "letodb", directory):
                    os.kill(pid, sig)
                for _ in range(20):
                    if not list(server_pids(directory / "letodb", directory)):
                        return
                    time.sleep(.05)
            raise RuntimeError("Disposable server did not stop")

        def start(name, recovery, share, nosave, expected):
            directory = root / name
            directory.mkdir()
            instances.append(directory)
            shutil.copy2(executable, directory / "letodb")
            while True:
                with socket.socket() as sock:
                    sock.bind(("127.0.0.1", 0))
                    port = sock.getsockname()[1]
                if 20000 <= port <= 65534:
                    break
            (directory / "letodb.ini").write_text(
                f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={data}\n"
                f"Share_Tables={share}\nNo_Save_WA={nosave}\nPass_for_Login=0\n"
            )
            env = os.environ.copy()
            for key in ("LETO_TX_RECOVERY", "LETO_TX_FAULT", "LETO_TX_RESTORE_FAULT"):
                env.pop(key, None)
            if recovery:
                env["LETO_TX_RECOVERY"] = "1"
            subprocess.run([str(directory / "letodb")], cwd=directory, env=env, timeout=15,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            for _ in range(100):
                log = directory / "letodbf.log"
                if expected:
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=.1):
                            return directory
                    except OSError:
                        pass
                elif log.exists() and "transaction recovery initialization failed" in log.read_text(errors="replace"):
                    time.sleep(.1)
                    if list(server_pids(directory / "letodb", directory)):
                        raise RuntimeError(f"{name}: rejected server still running")
                    return directory
                time.sleep(.05)
            raise RuntimeError(f"{name}: unexpected startup result")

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
            for directory in reversed(instances):
                stop(directory)


if __name__ == "__main__":
    main()
