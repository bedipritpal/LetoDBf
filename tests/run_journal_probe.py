"""Run the disposable Harbour file-driver interception probe on Linux."""
from pathlib import Path
from collections import Counter
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

with tempfile.TemporaryDirectory(prefix="leto-journal-probe-") as temp:
    work = Path(temp)
    executable = work / "probe"
    subprocess.run([
        "hbmk2", str(ROOT / "tests/journal_probe.prg"),
        str(ROOT / "tests/journal_probe_driver.c"),
        "-mt", "-gtstd", "-o" + str(executable)
    ], cwd=work, check=True)
    audit = work / "audit.so"
    subprocess.run(["cc", "-shared", "-fPIC", "-O2",
                    str(ROOT / "tests/journal_probe_audit.c"), "-ldl",
                    "-o", str(audit)], check=True)
    env = dict(os.environ, LD_PRELOAD=str(audit))
    result = subprocess.run(
        [str(executable), str(work)], cwd=work,
        env=env, capture_output=True, text=True, timeout=30, check=True
    )
    for extension in (".dbf", ".cdx", ".fpt"):
        for operation in ("WRITEAT", "COMMIT", "TRUNC"):
            if not any(line.startswith(operation + " ") and extension in line
                       for line in result.stderr.splitlines()):
                raise RuntimeError(f"Missing {operation} for {extension}")
    counts = Counter()
    for line in result.stderr.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0] in ("WRITEAT", "WRITE", "OS_WRITE"):
            counts[(parts[0], Path(parts[1]).suffix)] += 1
    for extension in (".dbf", ".cdx", ".fpt"):
        if counts["OS_WRITE", extension] != (counts["WRITEAT", extension] +
                                               counts["WRITE", extension]):
            raise RuntimeError(f"Physical write count differs for {extension}: {counts}")
    print("Physical writes match callbacks for DBF/CDX/FPT; index and memo verified.")
