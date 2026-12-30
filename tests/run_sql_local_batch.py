"""Validate atomic managed local SQL batches on disposable Linux DBFs."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parent.parent
library = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "lib/librddleto.a"
if not sys.platform.startswith("linux"):
    raise SystemExit("Use Executar-SQLLocalBatch-Windows.ps1 on Windows.")
with tempfile.TemporaryDirectory(prefix="leto-batch-") as temp:
    work = Path(temp)
    for format_name, flags in (("cdx", []), ("ntx", ["-dTEST_NTX"]),
                               ("mixed", ["-dTEST_MIXED"])):
        client = work / ("client-" + format_name)
        subprocess.run(["hbmk2", str(root / "tests/test_sql_local_batch.prg"),
                        str(library), "-lssl", "-lcrypto", "-mt", "-gtstd",
                        *flags, "-o" + str(client)], cwd=root, check=True)
        for mode in ("snapshot", "incremental"):
            directory = work / (format_name + "-" + mode)
            directory.mkdir()
            executable = directory / "client"
            shutil.copy2(client, executable)
            env = os.environ.copy()
            env.pop("LETO_LOCAL_INCREMENTAL", None)
            if mode == "incremental":
                env["LETO_LOCAL_INCREMENTAL"] = "1"
            for step in ("seed", "commit", "rollback", "interrupt", "recover"):
                run_env = env.copy()
                if step == "recover":
                    run_env.pop("LETO_LOCAL_INCREMENTAL", None)
                subprocess.run([str(executable), step, "--disposable"], cwd=directory,
                               env=run_env, check=True, timeout=60)
                if step == "seed":
                    expected = ("a.ntx", "b.ntx") if format_name == "ntx" else (
                        ("a.ntx", "b.cdx") if format_name == "mixed" else ("a.cdx", "b.cdx"))
                    expected += ("a_id.ntx", "b_id.ntx") if format_name == "ntx" else (
                        ("a_id.ntx",) if format_name == "mixed" else ())
                    for index in expected:
                        if not (directory / index).is_file():
                            raise RuntimeError("Missing expected index: " + index)
                if step == "interrupt":
                    active = directory / ".letodb-tx-active"
                    if not active.is_dir() or (active / "incremental").exists() != (mode == "incremental"):
                        raise RuntimeError("Unexpected journal mode")
            if (directory / ".letodb-tx-active").exists():
                raise RuntimeError("Journal not retired")
        print(format_name + ": PASS", flush=True)
print("Managed local SQL batch: PASS")
