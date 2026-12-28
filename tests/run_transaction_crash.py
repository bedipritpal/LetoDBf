"""Linux acceptance test for server-managed transaction crash recovery.

Build rddleto.hbp first. Uses only a temporary DataPath and server.
"""
import os
from pathlib import Path
import signal
import socket
import subprocess
import tempfile
import time

from run_transaction_undo import ROOT, server_pids
from transaction_test_tls import configure_tls


def main():
    with tempfile.TemporaryDirectory(prefix="letodb-crash-") as temporary:
        directory = Path(temporary).resolve()
        configure_tls(directory)
        for name in ("source", "include"):
            (directory / name).symlink_to(ROOT / name, target_is_directory=True)
        source = (ROOT / "source/server/letofunc.c").read_text()
        anchor = "            if( bApplyFailed || pUStru->iHbError || hb_vmRequestQuery() )"
        if source.count(anchor) != 1:
            raise RuntimeError("Transaction apply site changed.")
        source = "#include <unistd.h>\n" + source.replace(
            anchor,
            '            if( getenv( "LETO_TX_FAULT" ) && i == atoi( getenv( "LETO_TX_FAULT" ) ) ) '
            '{ SELF_FLUSH( pArea ); _exit( 86 ); }\n' + anchor,
        )
        (directory / "fault.c").write_text(source)
        journal = (ROOT / "source/server/letotxjournal.c").read_text()
        restore_anchor = "         if( src >= 0 ) close( src );"
        if journal.count(restore_anchor) != 1:
            raise RuntimeError("Recovery injection site changed.")
        journal = "#include <unistd.h>\n" + journal.replace(
            restore_anchor,
            '         if( ok && getenv( "LETO_TX_RESTORE_FAULT" ) ) _exit( 87 );\n' + restore_anchor,
        )
        (directory / "faultjournal.c").write_text(journal)
        project = (ROOT / "letodb.hbp").read_text()
        project = project.replace("-obin/letodb", "-o" + str(directory / "letodb"))
        project = project.replace("source/server/letofunc.c", "fault.c")
        project = project.replace("source/server/letotxjournal.c", "faultjournal.c")
        pt = os.environ.get("LETO_TEST_PT") == "1"
        cs = os.environ.get("LETO_TEST_CS") == "1"
        utf8 = os.environ.get("LETO_TEST_UTF8") == "1"
        udf = os.environ.get("LETO_TEST_UDF") == "1"
        if pt or cs or utf8:
            server = (ROOT / "source/server/server.prg").read_text()
            (directory / "ptserver.prg").write_text(server + ("\nREQUEST HB_CODEPAGE_PTISO\n" if pt else "") +
                                                       ("\nREQUEST HB_CODEPAGE_CS852\n" if cs else "") +
                                                       ("\nREQUEST HB_CODEPAGE_UTF8EX\n" if utf8 else ""))
            project = project.replace("source/server/server.prg", str(directory / "ptserver.prg"))
        if udf:
            project += "\n" + str(ROOT / "tests/transaction_test_udf.prg") + "\n"
        (directory / "fault.hbp").write_text(project)
        subprocess.run(["hbmk2", str(directory / "fault.hbp")], cwd=ROOT, check=True)
        ntx = os.environ.get("LETO_TEST_NTX") == "1"
        smt = os.environ.get("LETO_TEST_SMT") == "1"
        subprocess.run(
            ["hbmk2", str(ROOT / "tests/test_transaction_crash.prg"),
             *(["-dTEST_NTX"] if ntx else []),
             *(["-dTEST_SMT"] if smt else []),
             str(ROOT / "letodb.hbc"), "-mt", "-o" + str(directory / "test")],
            cwd=ROOT, check=True,
        )
        subprocess.run(
            ["hbmk2", str(ROOT / "tests/test_transaction_appends.prg"),
             *(["-dTEST_NTX"] if ntx else []),
             *(["-dTEST_SMT"] if smt else []),
             *(["-dTEST_PT"] if pt else []),
             str(ROOT / "letodb.hbc"), "-mt",
             "-o" + str(directory / "test-appends")],
            cwd=ROOT, check=True,
        )
        for enabled, name in ((cs, "collation"), (utf8, "utf8")):
            if enabled:
                subprocess.run(
                    ["hbmk2", str(ROOT / ("tests/test_transaction_" + name + ".prg")),
                     *(["-dTEST_NTX"] if ntx else []),
                     str(ROOT / "letodb.hbc"), "-mt", "-o" + str(directory / ("test-" + name))],
                    cwd=ROOT, check=True,
                )
        if udf:
            subprocess.run([
                "hbmk2", str(ROOT / "tests/test_transaction_udf.prg"),
                str(ROOT / "tests/transaction_test_udf.prg"),
                *(["-dTEST_NTX"] if ntx else []),
                str(ROOT / "letodb.hbc"), "-mt", "-o" + str(directory / "test-udf"),
            ], cwd=ROOT, check=True)
        data = directory / "data"
        data.mkdir()
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        (directory / "letodb.ini").write_text(
            f"[MAIN]\nIP = 127.0.0.1\nPort = {port}\nDataPath = {data}\n"
            "Share_Tables = 0\nNo_Save_WA = 1\nPass_for_Login = 0\n"
            + (("Default_Driver = NTX\n" if ntx else "") + ("Memo_Type = SMT\n" if smt else "Memo_Type = DBT\n" if ntx else ""))
        )
        executable = directory / "letodb"

        def start(fault=None):
            env = {**os.environ, "LETO_TX_RECOVERY": "1"}
            env.pop("LETO_TX_FAULT", None)
            env.pop("LETO_TX_RESTORE_FAULT", None)
            if fault is not None:
                env["LETO_TX_FAULT"] = str(fault)
            subprocess.run([str(executable)], cwd=directory, check=True, timeout=15, env=env)
            for _ in range(100):
                if list(server_pids(executable, directory)):
                    time.sleep(1)
                    return
                time.sleep(0.05)
            raise RuntimeError("Disposable server did not start.")

        def run(mode, check=True):
            return subprocess.run([str(directory / "test"), str(port), mode, "--disposable"],
                                  cwd=directory, check=check, timeout=60)

        try:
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
                run("write", check=False)
                for _ in range(100):
                    if not list(server_pids(executable, directory)):
                        break
                    time.sleep(0.05)
                else:
                    raise RuntimeError("Injected crash did not occur.")
                if fault == 0:
                    # A damaged snapshot must prevent startup and remain
                    # available for diagnosis.
                    snapshot = data / ".letodb-tx-active" / "0"
                    original = snapshot.read_bytes()
                    snapshot.write_bytes(bytes([original[0] ^ 1]) + original[1:])
                    env = {**os.environ, "LETO_TX_RECOVERY": "1"}
                    env.pop("LETO_TX_RESTORE_FAULT", None)
                    subprocess.run([str(executable)], cwd=directory, env=env, timeout=15)
                    time.sleep(1)
                    if list(server_pids(executable, directory)) or not snapshot.exists():
                        raise RuntimeError("Corrupt journal was accepted.")
                    snapshot.write_bytes(original)
                    # Interrupt recovery itself, then verify that restarting
                    # recovery restores the same snapshots successfully.
                    env = {**os.environ, "LETO_TX_RECOVERY": "1",
                           "LETO_TX_RESTORE_FAULT": "1"}
                    subprocess.run([str(executable)], cwd=directory, env=env, timeout=15)
                    time.sleep(1)
                    if list(server_pids(executable, directory)):
                        raise RuntimeError("Recovery fault did not terminate the server.")
                    if not (data / ".letodb-tx-active").is_dir():
                        raise RuntimeError("Recovery journal was retired prematurely.")
                start()
                run("verify")
                # Stop cleanly before starting the next fault-injection run.
                for pid in server_pids(executable, directory):
                    os.kill(pid, signal.SIGTERM)
                for _ in range(100):
                    if not list(server_pids(executable, directory)):
                        break
                    time.sleep(0.05)
                else:
                    raise RuntimeError("Disposable server did not stop.")
            start()
            run("commit")
            for pid in server_pids(executable, directory):
                os.kill(pid, signal.SIGTERM)
            for _ in range(100):
                if not list(server_pids(executable, directory)):
                    break
                time.sleep(0.05)
            else:
                raise RuntimeError("Disposable server did not stop.")
            start()
            run("verify-commit")
            subprocess.run([str(directory / "test-appends"), str(port), "--disposable"],
                           cwd=directory, check=True, timeout=60)
            for enabled, name in ((cs, "collation"), (utf8, "utf8")):
                if enabled:
                    subprocess.run([str(directory / ("test-" + name)), str(port), "--disposable"],
                                   cwd=directory, check=True, timeout=60)
            if udf:
                subprocess.run([str(directory / "test-udf"), str(port), "--disposable"],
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
