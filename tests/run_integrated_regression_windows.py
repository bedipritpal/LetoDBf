"""Run SQL and transaction regressions on disposable Windows TLS servers."""
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import time

from run_integrated_regression import SQL_TESTS, ROOT
from transaction_test_tls import configure_tls


@contextmanager
def disposable_workspace():
    directory = Path(tempfile.mkdtemp(prefix="leto-regression-"))
    try:
        yield directory
    finally:
        # Windows may retain an executable handle briefly after process exit.
        for attempt in range(40):
            try:
                shutil.rmtree(directory)
                break
            except PermissionError:
                if attempt == 39:
                    raise
                time.sleep(.5)


def run(command, cwd, env, timeout=240):
    subprocess.run(command, cwd=cwd, env=env, check=True, timeout=timeout,
                   creationflags=subprocess.CREATE_NO_WINDOW)


def main():
    if os.name != "nt":
        raise SystemExit("Windows is required.")
    if sys.argv[1:] not in ([], ["--priority3-only"], ["--left-cursor-only"]):
        raise SystemExit("Usage: run_integrated_regression_windows.py [--priority3-only | --left-cursor-only]")
    focused_only = bool(sys.argv[1:])
    focused_test = "sql_left_cursor_write" if sys.argv[1:] == ["--left-cursor-only"] else "sql_priority3"
    env = os.environ.copy()
    env["HB_COMPILER"] = "zig"
    run(["hbmk2", "rddleto.hbp", "-comp=zig", "-rebuild"], ROOT, env)
    run(["hbmk2", "letodb.hbp", "-comp=zig", "-rebuild"], ROOT, env)

    with disposable_workspace() as work:
        configure_tls(work)
        env.update({k: os.environ[k] for k in
                    ("LETO_TLS_CERT", "LETO_TLS_KEY", "LETO_TLS_CA")})
        env.pop("LETO_TRANSPORT", None)
        env.pop("LETO_TX_RECOVERY", None)
        context = ssl.create_default_context(cafile=str(work / "ca.pem"))
        context.minimum_version = ssl.TLSVersion.TLSv1_3
        for name in ((focused_test,) if focused_only else SQL_TESTS):
            case = work / name
            case.mkdir()
            client = case / "client.exe"
            run(["hbmk2", str(ROOT / "tests" / f"test_{name}.prg"),
                 str(ROOT / "letodb.hbc"), "-comp=zig", "-mt", "-gtstd",
                 "-o" + str(client)], ROOT, env)
            server = case / "letodb.exe"
            shutil.copy2(ROOT / "bin/letodb.exe", server)
            data = case / "data"
            data.mkdir()
            process = None
            with (case / "server-output.log").open("wb") as log:
                try:
                    for attempt in range(3):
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
                        (case / "letodb.ini").write_text(
                            f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={data}\n"
                            "Default_Driver=CDX\nShare_Tables=0\nNo_Save_WA=1\n"
                            "Debug=0\nPass_for_Login=0\n", encoding="ascii")
                        process = subprocess.Popen([str(server)], cwd=case, env=env,
                                                   stdout=log, stderr=log,
                                                   creationflags=subprocess.CREATE_NO_WINDOW)
                        ready = False
                        deadline = time.monotonic() + 8
                        while process.poll() is None and time.monotonic() < deadline:
                            try:
                                with socket.create_connection(("127.0.0.1", port), timeout=.3) as sock:
                                    with context.wrap_socket(sock, server_hostname="127.0.0.1"):
                                        ready = True
                                        break
                            except OSError:
                                time.sleep(.1)
                        if ready:
                            break
                        if process.poll() is None:
                            process.terminate()
                        process.wait(timeout=10)
                    else:
                        raise RuntimeError(f"{name}: TLS server did not start")
                    if name == "sql_join_lock":
                        run([sys.executable, str(ROOT / "tests/run_sql_join_lock.py"),
                             "--coordinate", str(client), str(port)], case, env, 60)
                    else:
                        run([str(client), str(port), "--disposable"], case, env, 60)
                finally:
                    if process is not None and process.poll() is None:
                        process.terminate()
                        process.wait(timeout=10)
            print(f"{name}: PASS", flush=True)

    if focused_only:
        return
    for script in ("run_transaction_access_modes_windows.py", "run_sql_join_crash.py",
                   "run_transaction_crash_windows.py"):
        run([sys.executable, str(ROOT / "tests" / script)], ROOT, env, 300)
        print(f"{script}: PASS", flush=True)


if __name__ == "__main__":
    main()
