"""Windows/NTFS acceptance test. Requires hbmk2 and a built rddleto.hbp."""
import os
from contextlib import contextmanager
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

from transaction_test_tls import configure_tls

ROOT = Path(__file__).resolve().parent.parent


@contextmanager
def disposable_directory():
    directory = Path(tempfile.mkdtemp(prefix="txwin-", dir=ROOT))
    try:
        yield directory
    finally:
        # Windows can briefly retain executable handles after process exit.
        for attempt in range(40):
            try:
                shutil.rmtree(directory)
                break
            except PermissionError:
                if attempt == 39:
                    raise
                time.sleep(.5)


def main():
    if os.name != "nt":
        raise SystemExit("This test requires Windows and local NTFS storage.")
    ntx = os.environ.get("LETO_TEST_NTX") == "1"
    smt = os.environ.get("LETO_TEST_SMT") == "1"
    pt = os.environ.get("LETO_TEST_PT") == "1"
    cs = os.environ.get("LETO_TEST_CS") == "1"
    utf8 = os.environ.get("LETO_TEST_UTF8") == "1"
    udf = os.environ.get("LETO_TEST_UDF") == "1"
    with disposable_directory() as work:
        configure_tls(work)
        project = ROOT / (work.name + ".hbp")
        server = None
        try:
            source = (ROOT / "source/server/letofunc.c").read_text(encoding="utf-8")
            anchor = "            if( bApplyFailed || pUStru->iHbError || hb_vmRequestQuery() )"
            if source.count(anchor) != 1:
                raise RuntimeError("Transaction injection site changed.")
            source = "#include <windows.h>\n" + source.replace(
                anchor,
                '            if( getenv( "LETO_TX_FAULT" ) && i == atoi( getenv( "LETO_TX_FAULT" ) ) ) '
                '{ SELF_FLUSH( pArea ); ExitProcess( 86 ); }\n' + anchor,
            )
            (work / "fault.c").write_text(source, encoding="utf-8")
            journal = (ROOT / "source/server/letotxjournal_win.c").read_text(encoding="utf-8")
            anchor = "      if( dst != INVALID_HANDLE_VALUE ) CloseHandle( dst );"
            if journal.count(anchor) != 1:
                raise RuntimeError("Recovery injection site changed.")
            journal = journal.replace(
                anchor,
                '      if( copied && getenv( "LETO_TX_RESTORE_FAULT" ) ) ExitProcess( 87 );\n' + anchor,
            )
            (work / "faultjournal.c").write_text(journal, encoding="utf-8")
            hbp = (ROOT / "letodb.hbp").read_text(encoding="utf-8")
            hbp = hbp.replace("-obin/letodb", "-o" + work.name + "/letodb_fault")
            hbp = hbp.replace("source/server/letofunc.c", work.name + "/fault.c")
            hbp = hbp.replace("source/server/letotxjournal_win.c", work.name + "/faultjournal.c")
            if pt or cs or utf8:
                server = (ROOT / "source/server/server.prg").read_text(encoding="utf-8")
                (work / "ptserver.prg").write_text(
                    server + ("\nREQUEST HB_CODEPAGE_PTISO\n" if pt else "") +
                    ("\nREQUEST HB_CODEPAGE_CS852\n" if cs else "") +
                    ("\nREQUEST HB_CODEPAGE_UTF8EX\n" if utf8 else ""), encoding="utf-8")
                hbp = hbp.replace("source/server/server.prg", work.name + "/ptserver.prg")
            if udf:
                hbp += "\ntests/transaction_test_udf.prg\n"
            project.write_text(hbp, encoding="utf-8")
            subprocess.run(["hbmk2", str(project)], cwd=ROOT, check=True)
            subprocess.run([
                "hbmk2", str(ROOT / "tests/test_transaction_crash.prg"),
                *(["-dTEST_NTX"] if ntx else []),
                *(["-dTEST_SMT"] if smt else []),
                str(ROOT / "letodb.hbc"), "-mt",
                "-o" + str(work / "test.exe"),
            ], cwd=ROOT, check=True)
            for test in ("test_transaction_appends", "test_transaction_isolation"):
                subprocess.run([
                    "hbmk2", str(ROOT / "tests" / (test + ".prg")),
                    *(["-dTEST_NTX"] if ntx and test == "test_transaction_appends" else []),
                    *(["-dTEST_PT"] if pt and test == "test_transaction_appends" else []),
                    str(ROOT / "letodb.hbc"), "-mt",
                    "-o" + str(work / (test + ".exe")),
                ], cwd=ROOT, check=True)
            for enabled, name in ((cs, "collation"), (utf8, "utf8")):
                if enabled:
                    subprocess.run([
                        "hbmk2", str(ROOT / ("tests/test_transaction_" + name + ".prg")),
                        *(["-dTEST_NTX"] if ntx else []), str(ROOT / "letodb.hbc"), "-mt", "-o" + str(work / ("test-" + name + ".exe")),
                    ], cwd=ROOT, check=True)
            if udf:
                subprocess.run([
                    "hbmk2", str(ROOT / "tests/test_transaction_udf.prg"),
                    str(ROOT / "tests/transaction_test_udf.prg"),
                    *(["-dTEST_NTX"] if ntx else []), "-L" + str(ROOT / "lib"),
                    str(ROOT / "letodb.hbc"), "-mt", "-o" + str(work / "test-udf.exe"),
                ], cwd=ROOT, check=True)
            shutil.copy2(work / "letodb_fault.exe", work / "letodb.exe")
            data = work / "data"
            data.mkdir()
            with socket.socket() as sock:
                sock.bind(("127.0.0.1", 0))
                port = sock.getsockname()[1]
            (work / "letodb.ini").write_text(
                f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\n"
                "Share_Tables = 0\nNo_Save_WA = 1\nPass_for_Login = 0\n"
                + (("Default_Driver = NTX\n" if ntx else "") + ("Memo_Type = SMT\n" if smt else "Memo_Type = DBT\n" if ntx else "")),
                encoding="ascii",
            )

            def start(fault=None, restore_fault=False):
                nonlocal server
                env = {**os.environ, "LETO_TX_RECOVERY": "1"}
                env.pop("LETO_TX_FAULT", None)
                env.pop("LETO_TX_RESTORE_FAULT", None)
                if fault is not None:
                    env["LETO_TX_FAULT"] = str(fault)
                if restore_fault:
                    env["LETO_TX_RESTORE_FAULT"] = "1"
                server = subprocess.Popen(
                    [str(work / "letodb.exe")], cwd=work, env=env,
                    creationflags=subprocess.CREATE_NO_WINDOW,
                )
                if restore_fault:
                    if server.wait(timeout=20) != 87:
                        raise RuntimeError("Recovery injection did not run.")
                    server = None
                    return
                for _ in range(200):
                    if server.poll() is not None:
                        raise RuntimeError(f"Server exited: {server.returncode}")
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=.1):
                            return
                    except OSError:
                        time.sleep(.1)
                raise RuntimeError("Server did not start.")

            def run(mode, check=True):
                return subprocess.run(
                    [str(work / "test.exe"), str(port), mode, "--disposable"],
                    cwd=work, check=check, timeout=60,
                    creationflags=subprocess.CREATE_NO_WINDOW,
                )

            def stop():
                nonlocal server
                if server is not None and server.poll() is None:
                    server.terminate()
                    server.wait(timeout=15)
                server = None

            start(0)
            run("seed")
            if ntx or smt:
                for stem in ("txcrash_test", "txcrash_other"):
                    for extension in (".dbf", ".ntx" if ntx else ".cdx", ".smt" if smt else ".dbt"):
                        if not (data / (stem + extension)).is_file():
                            raise RuntimeError(f"Missing {stem}{extension}")
            for fault in (0, 1, 4):
                if fault:
                    start(fault)
                result = run("write", check=False)
                try:
                    exitcode = server.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    logs = "\n".join(p.read_text(errors="replace") for p in work.glob("*.log"))
                    raise RuntimeError(f"Fault {fault} not reached; client={result.returncode}\n{logs}")
                if exitcode != 86:
                    raise RuntimeError("Transaction injection did not run.")
                server = None
                if fault == 0:
                    start(restore_fault=True)
                start()
                run("verify")
                stop()
            start()
            run("commit")
            stop()
            start()
            run("verify-commit")
            subprocess.run([
                str(work / "test_transaction_appends.exe"), str(port), "--disposable",
            ], cwd=work, check=True, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            for enabled, name in ((cs, "collation"), (utf8, "utf8")):
                if enabled:
                    subprocess.run([
                        str(work / ("test-" + name + ".exe")), str(port), "--disposable",
                    ], cwd=work, check=True, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            if udf:
                subprocess.run([
                    str(work / "test-udf.exe"), str(port), "--disposable",
                ], cwd=work, check=True, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            if not ntx:
                subprocess.run([
                    sys.executable, str(ROOT / "tests/run_transaction_isolation.py"),
                    str(work / "test_transaction_isolation.exe"), str(port),
                    "--disposable", "--reservations",
                ], cwd=work, check=True, timeout=60)
            stop()
            print("Windows DBF, memo and index recovery OK")
        finally:
            if server is not None and server.poll() is None:
                server.kill()
                server.wait()
            project.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
