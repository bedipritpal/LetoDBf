"""Linux integration test using disposable servers and account files.

Build the TLS server, rddleto.hbp and test_tls_auth.prg first.
Optionally supply an older server and matching auth test for migration.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import tempfile
import time

from run_transaction_undo import server_pids


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", type=Path, required=True)
    parser.add_argument("--auth", type=Path, required=True)
    parser.add_argument("--old-server", type=Path)
    parser.add_argument("--old-auth", type=Path)
    args = parser.parse_args()
    if bool(args.old_server) != bool(args.old_auth):
        parser.error("provide both --old-server and --old-auth")

    with tempfile.TemporaryDirectory(prefix="letodb-scram-test-") as tmp:
        root = Path(tmp).resolve()
        cert, key = root / "cert.pem", root / "key.pem"
        subprocess.run(
            ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
             "-keyout", str(key), "-out", str(cert), "-days", "1",
             "-subj", "/CN=localhost",
             "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost"],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        key.chmod(0o600)
        env = os.environ.copy()
        for name in ("LETO_TRANSPORT", "LETO_TLS_CERT", "LETO_TLS_KEY", "LETO_TLS_CA"):
            env.pop(name, None)
        env.update(LETO_TLS_CERT=str(cert), LETO_TLS_KEY=str(key), LETO_TLS_CA=str(cert))

        def scenario(name, transport, migrate=False):
            directory = root / name
            directory.mkdir()
            data = directory / "data"
            data.mkdir()
            users = data / "users"
            executable = directory / "letodb"
            with socket.socket() as sock:
                sock.bind(("127.0.0.1", 0))
                port = sock.getsockname()[1]
            server_env = env.copy()
            if transport == "legacy":
                server_env["LETO_TRANSPORT"] = "legacy"

            def stop():
                for sig in (signal.SIGTERM, signal.SIGKILL):
                    for pid in server_pids(executable, directory):
                        try:
                            os.kill(pid, sig)
                        except ProcessLookupError:
                            pass
                    time.sleep(0.2)

            def start(binary, login):
                stop()
                executable.unlink(missing_ok=True)
                shutil.copy2(binary, executable)
                (directory / "letodb.ini").write_text(
                    f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\n"
                    f"Pass_for_Login = {login}\nPass_File = {users}\n"
                )
                subprocess.run([str(executable)], cwd=directory, env=server_env,
                               check=True, timeout=15, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
                for _ in range(100):
                    if list(server_pids(executable, directory)):
                        time.sleep(0.3)
                        return
                    time.sleep(0.05)
                raise RuntimeError("disposable server did not start")

            def auth(binary, action):
                subprocess.run([str(binary.resolve()), f"127.0.0.1:{port}", action],
                               cwd=directory, env=server_env, check=True, timeout=30)

            try:
                start(args.old_server if migrate else args.server, 0)
                auth(args.old_auth if migrate else args.auth, "seed")
                stop()
                if migrate:
                    original = users.read_bytes()
                    start(args.server, 0)
                    auth(args.auth, "migrate")
                    stop()
                    assert users.read_bytes().startswith(b"LETO-SCRAM-1\n")
                    assert Path(str(users) + ".pre-scram").read_bytes() == original
                    assert users.stat().st_mode & 0o077 == 0
                start(args.server, 1)
                auth(args.auth, "check")
                with ThreadPoolExecutor(max_workers=8) as pool:
                    list(pool.map(lambda _: auth(args.auth, "check"), range(16)))
                if migrate:
                    auth(args.old_auth, "check")
                print(name, "OK", flush=True)
            finally:
                stop()

        scenario("tls", "tls")
        scenario("legacy", "legacy")
        if args.old_server:
            scenario("migration", "tls", migrate=True)


if __name__ == "__main__":
    main()
