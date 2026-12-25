"""Run the Linux TLS resumption test against a disposable TLS 1.3 peer."""
import argparse
import os
from pathlib import Path
import shutil
import signal
import socket
import ssl
import subprocess
import tempfile
import threading
import time
from run_transaction_undo import server_pids


def run_native(root, server, client, bench):
    executable = root / "letodb"
    shutil.copy2(server.resolve(), executable)
    data = root / "data"
    data.mkdir()
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    (root / "letodb.ini").write_text(
        f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\nPass_for_Login = 0\n"
    )
    env = os.environ.copy()
    env.pop("LETO_TRANSPORT", None)
    env.update(LETO_TLS_CERT=str(root / "good.pem"), LETO_TLS_KEY=str(root / "good.key"),
               LETO_TLS_CA=str(root / "good.pem"), LETO_TLS_RESUMPTION="1")
    try:
        subprocess.run([str(executable)], cwd=root, env=env, check=True, timeout=15,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            if list(server_pids(executable, root)):
                time.sleep(0.3)
                break
            time.sleep(0.05)
        else:
            raise RuntimeError("disposable server did not start")
        command = [str(client.resolve()), str(port), str(root / "good.pem"), str(root / "bad.pem")]
        if bench:
            command.append("--bench")
        subprocess.run(command, env=env, check=True, timeout=60)
    finally:
        for sig in (signal.SIGTERM, signal.SIGKILL):
            for pid in server_pids(executable, root):
                try:
                    os.kill(pid, sig)
                except ProcessLookupError:
                    pass
            time.sleep(0.2)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("client", type=Path)
    parser.add_argument("--server", type=Path)
    parser.add_argument("--bench", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="letodb-tickets-") as tmp:
        root = Path(tmp)
        for name in ("good", "bad"):
            subprocess.run(
                ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                 "-keyout", str(root / (name + ".key")),
                 "-out", str(root / (name + ".pem")), "-days", "1",
                 "-subj", f"/CN={name}", "-addext", "subjectAltName=IP:127.0.0.1"],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            )
        if args.server:
            run_native(root, args.server, args.client, args.bench)
            return
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ctx.maximum_version = ssl.TLSVersion.TLSv1_3
        ctx.load_cert_chain(root / "good.pem", root / "good.key")
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen()
            listener.settimeout(0.2)
            done = threading.Event()

            def serve():
                while not done.is_set():
                    try:
                        conn, _ = listener.accept()
                    except socket.timeout:
                        continue
                    try:
                        with conn:
                            with ctx.wrap_socket(conn, server_side=True) as tls:
                                tls.sendall(b"x")
                    except ssl.SSLError:
                        pass  # The client also tests rejected certificates.

            thread = threading.Thread(target=serve)
            thread.start()
            try:
                command = [str(args.client.resolve()), str(listener.getsockname()[1]),
                           str(root / "good.pem"), str(root / "bad.pem")]
                if args.bench:
                    command.append("--bench")
                subprocess.run(
                    command,
                    check=True, timeout=30,
                )
            finally:
                done.set()
                thread.join()


if __name__ == "__main__":
    main()
