"""JOIN crash recovery acceptance test. Uses a disposable TLS server."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

from run_transaction_undo import ROOT


def main():
    windows = os.name == "nt"
    flags = subprocess.CREATE_NO_WINDOW if windows else 0
    with tempfile.TemporaryDirectory(prefix="leto-join-crash-") as tmp:
        work = Path(tmp).resolve()
        if windows:
            for name in ("source", "include"):
                shutil.copytree(ROOT / name, work / name)
        else:
            for name in ("source", "include"):
                (work / name).symlink_to(ROOT / name, target_is_directory=True)
        source = (ROOT / "source/server/letofunc.c").read_text()
        anchor = "            if( bApplyFailed || pUStru->iHbError || hb_vmRequestQuery() )"
        if source.count(anchor) != 1:
            raise RuntimeError("Transaction apply site changed")
        exit_process = "ExitProcess" if windows else "_exit"
        fault = (
            '            if( getenv( "LETO_JOIN_FAULT" ) && i == atoi( getenv( "LETO_JOIN_FAULT" ) ) )\n'
            '            {\n'
            '               FILE * mark;\n'
            '               mark = fopen( getenv( "LETO_JOIN_MARK" ), "w" );\n'
            '               if( SELF_FLUSH( pArea ) != HB_SUCCESS )\n'
            f'               {{ if( mark ) {{ fputs( "flush failed", mark ); fclose( mark ); }} {exit_process}( 88 ); }}\n'
            '               if( mark ) { fputs( "applied", mark ); fclose( mark ); }\n'
            f'               {exit_process}( 86 );\n'
            '            }\n'
        )
        header = "#include <windows.h>\n" if windows else "#include <unistd.h>\n"
        (work / "fault.c").write_text(header + source.replace(anchor, fault + anchor), encoding="utf-8")
        project = (ROOT / "letodb.hbp").read_text()
        server = work / ("letodb.exe" if windows else "letodb")
        project = project.replace("-obin/letodb", "-o" + server.as_posix())
        project = project.replace("source/server/letofunc.c", (work / "fault.c").as_posix())
        # Keep the disposable server as a child so its exit status is visible.
        project = project.replace("-prgflag={unix}-D__LINUX_DAEMON__", "# foreground test server")
        (work / "fault.hbp").write_text(project, encoding="utf-8")
        compiler = ["-comp=zig"] if windows else []
        subprocess.run(["hbmk2", str(work / "fault.hbp"), *compiler], cwd=ROOT, check=True)
        client = work / ("client.exe" if windows else "client")
        openssl_root = os.environ.get("LETO_OPENSSL_ROOT", "C:/msys64/clang64")
        extra = (["-L" + openssl_root + "/lib", "-lcrypt32", "-lbcrypt"] if windows else [])
        subprocess.run([
            "hbmk2", str(ROOT / "tests/test_sql_join_crash.prg"),
            "-L" + str(ROOT / "lib"), "-lrddleto", "-lssl", "-lcrypto",
            "-mt", *compiler, *extra, "-o" + str(client)
        ], cwd=ROOT, check=True)
        openssl = (str(Path(openssl_root) / "bin/openssl.exe") if windows
                   else shutil.which("openssl") or "openssl")
        (work / "openssl.cnf").write_text(
            "[req]\ndistinguished_name=dn\nprompt=no\n[dn]\nCN=localhost\n", encoding="ascii")
        crypto_env = {**os.environ, "OPENSSL_CONF": str(work / "openssl.cnf")}
        subprocess.run([
            openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
            "-keyout", str(work / "key.pem"), "-out", str(work / "ca.pem"),
            "-days", "1", "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1"
        ], check=True, env=crypto_env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        data = work / "data"
        data.mkdir()
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        if not 20000 <= port <= 65534:
            raise RuntimeError("Unexpected ephemeral port")
        (work / "letodb.ini").write_text(
            f"[MAIN]\nIP=127.0.0.1\nPort={port}\nDataPath={data}\n"
            "Share_Tables=0\nNo_Save_WA=1\nPass_for_Login=0\nDefault_Driver=CDX\n"
        )
        env = os.environ.copy()
        for key in ("LETO_JOIN_FAULT", "LETO_JOIN_MARK", "LETO_TX_RESTORE_FAULT", "LETO_TRANSPORT"):
            env.pop(key, None)
        env.update(LETO_TX_RECOVERY="1", LETO_TLS_CERT=str(work / "ca.pem"),
                   LETO_TLS_KEY=str(work / "key.pem"), LETO_TLS_CA=str(work / "ca.pem"))
        if windows:
            env["PATH"] = str(Path(openssl_root) / "bin") + os.pathsep + env.get("PATH", "")
        if b"LETO_JOIN_FAULT" not in server.read_bytes():
            raise RuntimeError("Fault injection missing from test executable")
        mark = data / ".join-fault-applied"

        process = None
        server_output = (work / "server-output.log").open("ab")

        def wait_stopped():
            try:
                return process.wait(timeout=10)
            except subprocess.TimeoutExpired as exc:
                raise RuntimeError("Disposable server did not stop") from exc

        def start(fault=None):
            nonlocal process
            settings = env.copy()
            if fault is not None:
                settings.update(LETO_JOIN_FAULT=str(fault), LETO_JOIN_MARK=str(mark))
            process = subprocess.Popen([str(server)], cwd=work, env=settings,
                                       stdout=server_output, stderr=server_output, creationflags=flags)
            time.sleep(1)
            if process.poll() is not None:
                raise RuntimeError(f"Disposable server exited at startup: {process.returncode}")

        def stop():
            process.terminate()
            wait_stopped()

        def run(mode, check=True):
            return subprocess.run([str(client), str(port), mode, "--disposable"],
                                  cwd=work, env=env, check=check, timeout=20, creationflags=flags)

        try:
            start()
            run("seed")
            stop()
            for point in (0, 1):
                mark.unlink(missing_ok=True)
                start(point)
                result = run("write", check=False)
                exit_code = wait_stopped()
                if not mark.exists() or mark.read_text() != "applied":
                    for log in [*work.glob("*.log"), *data.glob("*.log")]:
                        print(f"{log.name}: {log.read_text(errors='replace')[-5000:]}", flush=True)
                    detail = mark.read_text() if mark.exists() else "no marker"
                    raise RuntimeError(f"Crash at record {point}: {detail} (server {exit_code}, client {result.returncode})")
                if exit_code != 86 or result.returncode == 0:
                    raise RuntimeError(f"Unexpected crash result: server {exit_code}, client {result.returncode}")
                start()
                run("verify")
                stop()
                print(f"JOIN recovery after record {point}: OK", flush=True)
            start()
            run("write")
            stop()
            start()
            run("verify-commit")
            stop()
            print("JOIN committed data after restart: OK", flush=True)
        finally:
            if process is not None and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            server_output.close()


if __name__ == "__main__":
    main()
