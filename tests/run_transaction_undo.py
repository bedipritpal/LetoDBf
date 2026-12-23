"""Run the undo regression on a disposable Linux server (requires hbmk2).

Build rddleto.hbp first. The injected failure exists only in a temporary
server source file. No existing server or data directory is used.
"""
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parent.parent


def server_pids(executable, directory):
    for entry in Path("/proc").iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if (entry / "exe").resolve() == executable and (entry / "cwd").resolve() == directory:
                yield int(entry.name)
        except (OSError, RuntimeError):
            continue


def main():
    if sys.argv[1:] not in ([], ["--vm-break"]):
        raise SystemExit("Usage: run_transaction_undo.py [--vm-break]")
    with tempfile.TemporaryDirectory(prefix="letodb-undo-") as temporary:
        directory = Path(temporary).resolve()
        for name in ("source", "include"):
            (directory / name).symlink_to(ROOT / name, target_is_directory=True)
        source = (ROOT / "source/server/letofunc.c").read_text()
        original = "if( SELF_PUTVALUE( pArea, pTA[ i ].puiIndex[ i1 ], pTA[ i ].pItems[ i1 ] ) != HB_SUCCESS )"
        if source.count(original) != 1:
            raise RuntimeError("Transaction write site changed; update the fault injection.")
        if sys.argv[1:]:
            replacement = "if( i == 1 ? ( hb_vmRequestBreak( NULL ), 1 ) : " + original[4:-2] + " )"
        else:
            replacement = "if( i == 1 || " + original[4:]
        (directory / "fault.c").write_text(source.replace(original, replacement))
        project = (ROOT / "letodb.hbp").read_text()
        project = project.replace("-obin/letodb", "-o" + str(directory / "letodb"))
        project = project.replace("source/server/letofunc.c", "fault.c")
        (directory / "fault.hbp").write_text(project)
        subprocess.run(["hbmk2", str(directory / "fault.hbp")], cwd=ROOT, check=True)
        for test in ("test_transaction_undo", "test_transaction_undo_append"):
            subprocess.run(
                ["hbmk2", str(ROOT / "tests" / (test + ".prg")),
                 "-L" + str(ROOT / "lib"), "-lrddleto", "-mt", "-o" + str(directory / test)],
                cwd=ROOT, check=True,
            )
        data = directory / "data"
        data.mkdir()
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        (directory / "letodb.ini").write_text(
            f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\n"
            "Share_Tables = 1\nNo_Save_WA = 1\nPass_for_Login = 0\n"
        )
        executable = directory / "letodb"
        try:
            subprocess.run([str(executable)], cwd=directory, check=True, timeout=15)
            for _ in range(100):
                if list(server_pids(executable, directory)):
                    break
                time.sleep(0.05)
            else:
                raise RuntimeError("Disposable server did not start.")
            time.sleep(1)
            for test in ("test_transaction_undo", "test_transaction_undo_append"):
                subprocess.run([str(directory / test), str(port), "--disposable"],
                               cwd=directory, check=True, timeout=60)
        finally:
            for sig in (signal.SIGTERM, signal.SIGKILL):
                for pid in server_pids(executable, directory):
                    try:
                        os.kill(pid, sig)
                    except ProcessLookupError:
                        pass
                time.sleep(0.3)


if __name__ == "__main__":
    main()
