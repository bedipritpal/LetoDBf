"""Run the overlap test with a disposable TLS server and delayed relay."""
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def relay(listener, target):
    try:
        client, _ = listener.accept()
        upstream = socket.create_connection(("127.0.0.1", target), timeout=10)
        upstream.settimeout(None)
        def pump(src, dst, delay):
            try:
                while data := src.recv(65536):
                    if delay:
                        time.sleep(delay)
                    dst.sendall(data)
            except OSError:
                pass
            finally:
                try:
                    dst.shutdown(socket.SHUT_WR)
                except OSError:
                    pass
        a = threading.Thread(target=pump, args=(client, upstream, 0), daemon=True)
        a.start()
        pump(upstream, client, 0.5)
        a.join(timeout=2)
        client.close()
        upstream.close()
    finally:
        listener.close()


with tempfile.TemporaryDirectory(prefix="leto-close-parallel-") as tmp:
    root = Path(tmp)
    exe = root / "letodb"
    shutil.copy2(sys.argv[1], exe)
    (root / "data").mkdir()
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-keyout", str(root / "key.pem"), "-out", str(root / "ca.pem"),
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1"], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    port = free_port()
    (root / "letodb.ini").write_text(
        f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={root / 'data'}\n"
        "Default_Driver=CDX\nShare_Tables=0\nNo_Save_WA=1\nDebug=0\nPass_for_Login=0\n")
    env = os.environ.copy()
    env.pop("LETO_TRANSPORT", None)
    env.update(LETO_TLS_CERT=str(root / "ca.pem"), LETO_TLS_KEY=str(root / "key.pem"),
               LETO_TLS_CA=str(root / "ca.pem"))
    listener = socket.socket()
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    proxy_port = listener.getsockname()[1]
    try:
        subprocess.run([str(exe)], cwd=root, env=env, check=True, timeout=15,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.4)
        threading.Thread(target=relay, args=(listener, port), daemon=True).start()
        subprocess.run([str(Path(sys.argv[2]).resolve()), f"127.0.0.1:{port}",
                        f"127.0.0.1:{proxy_port}"], cwd=root, env=env, check=True, timeout=90)
    finally:
        listener.close()
        for entry in Path("/proc").iterdir():
            if entry.name.isdigit():
                try:
                    if os.readlink(entry / "exe") == str(exe):
                        os.kill(int(entry.name), signal.SIGTERM)
                except OSError:
                    pass
        time.sleep(0.2)
