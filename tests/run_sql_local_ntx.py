"""Run managed DBFNTX SQL and recovery in disposable directories on Linux."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parent.parent
library = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "lib/librddleto.a"
if not sys.platform.startswith("linux"):
    raise SystemExit("Use Executar-SQLLocalNTX-Windows.ps1 on Windows.")

with tempfile.TemporaryDirectory(prefix="leto-ntx-") as temp:
    work = Path(temp)
    client = work / "client"
    subprocess.run(["hbmk2", str(root / "tests/test_sql_local_ntx.prg"),
                    str(library), "-lssl", "-lcrypto", "-mt", "-gtstd",
                    "-o" + str(client)], cwd=root, check=True)
    for mode in ("snapshot", "incremental"):
        directory = work / mode
        directory.mkdir()
        executable = directory / "client"
        shutil.copy2(client, executable)
        env = os.environ.copy()
        env.pop("LETO_LOCAL_INCREMENTAL", None)
        if mode == "incremental":
            env["LETO_LOCAL_INCREMENTAL"] = "1"
        for step in ("seed", "write", "interrupt", "recover"):
            run_env = env.copy()
            if step == "recover":
                run_env.pop("LETO_LOCAL_INCREMENTAL", None)
            subprocess.run([str(executable), step, "--disposable"], cwd=directory,
                           env=run_env, check=True, timeout=30)
            if mode == "incremental" and step == "interrupt":
                if not (directory / ".letodb-tx-active/incremental").is_file():
                    raise RuntimeError("Incremental marker missing")
    print("Managed DBFNTX SQL and recovery: PASS")
