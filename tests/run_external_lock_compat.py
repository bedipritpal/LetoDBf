"""Probe local DBFCDX / LETO locks on disposable tables.

Build letodb.hbp and rddleto.hbp first. No production DataPath is accepted.
"""
import argparse
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent


def wait_file(path, process):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        if path.exists():
            return
        if process.poll() is not None:
            raise RuntimeError(f"Lock owner exited with {process.returncode}")
        time.sleep(.05)
    raise TimeoutError(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", type=Path, default=ROOT / "bin" / ("letodb.exe" if os.name == "nt" else "letodb"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="letodb-lock-probe-") as temp:
        root = Path(temp).resolve()
        client = root / ("probe.exe" if os.name == "nt" else "probe")
        subprocess.run([
            "hbmk2", str(ROOT / "tests/test_external_lock_compat.prg"),
            "-L" + str(ROOT / "lib"), "-lrddleto", "-mt", "-o" + str(client),
        ], cwd=ROOT, check=True)
        for server_scheme in (3, 4, 5):
            instance = root / str(server_scheme)
            instance.mkdir()
            data = instance / "data"
            data.mkdir()
            exe = instance / ("letodb.exe" if os.name == "nt" else "letodb")
            shutil.copy2(args.server, exe)
            with socket.socket() as sock:
                sock.bind(("127.0.0.1", 0))
                port = sock.getsockname()[1]
            (instance / "letodb.ini").write_text(
                f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\n"
                f"Share_Tables = 1\nNo_Save_WA = 1\nLock_Scheme = {server_scheme}\nPass_for_Login = 0\n",
                encoding="ascii",
            )
            env = dict(os.environ)
            env.pop("LETO_TX_RECOVERY", None)
            flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
            server = None
            owner = None
            try:
                if os.name == "nt":
                    server = subprocess.Popen([str(exe)], cwd=instance, env=env, creationflags=flags)
                else:
                    from run_transaction_undo import server_pids
                    subprocess.run([str(exe)], cwd=instance, env=env, check=True, timeout=15)
                    for _ in range(100):
                        if list(server_pids(exe, instance)):
                            break
                        time.sleep(.05)
                    else:
                        raise RuntimeError("Server did not start")
                time.sleep(1)
                def command(side, action, scheme):
                    return [str(client), str(port), str(data), side, action, str(scheme)]

                subprocess.run(command("local", "seed", server_scheme), check=True, timeout=30, creationflags=flags)
                for local_scheme in (3, 4, 5):
                    for side in ("local", "remote"):
                        for action in ("hold-record", "hold-file"):
                            for name in ("ready", "release", "result"):
                                (data / name).unlink(missing_ok=True)
                            owner = subprocess.Popen(command(side, action, local_scheme), creationflags=flags)
                            wait_file(data / "ready", owner)
                            observer = "remote" if side == "local" else "local"
                            subprocess.run(command(observer, "probe", local_scheme), check=True, timeout=30, creationflags=flags)
                            result = (data / "result").read_text().strip()
                            print(f"server={server_scheme} local={local_scheme} owner={side} {action}: {result}", flush=True)
                            (data / "release").touch()
                            if owner.wait(timeout=20):
                                raise RuntimeError("Lock owner failed")
                            owner = None
                            if local_scheme == server_scheme:
                                expected = ("same=0 other=1 file=0" if action == "hold-record"
                                            else "same=0 other=0 file=0")
                                if expected not in result or f"scheme={server_scheme} " not in result:
                                    raise RuntimeError("Matching lock schemes failed to interoperate")
            finally:
                if owner is not None and owner.poll() is None:
                    owner.kill()
                    owner.wait()
                if os.name == "nt":
                    if server is not None and server.poll() is None:
                        server.kill()
                        server.wait()
                else:
                    for sig in (signal.SIGTERM, signal.SIGKILL):
                        for pid in server_pids(exe, instance):
                            try:
                                os.kill(pid, sig)
                            except ProcessLookupError:
                                pass
                        time.sleep(.2)


if __name__ == "__main__":
    main()
