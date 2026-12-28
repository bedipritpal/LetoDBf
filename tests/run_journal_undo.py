"""Validate the standalone Linux undo prototype using disposable files."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix="leto-undo-") as temporary:
    work = Path(temporary)
    unit = work / "unit"
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-I" + str(root / "include"), str(root / "source/client/leto_undo.c"),
        str(root / "tests/test_leto_undo.c"), "-o", str(unit)
    ], check=True)
    unit_dir = work / "unit-data"
    unit_dir.mkdir()
    subprocess.run([str(unit), str(unit_dir)], check=True, timeout=30)
    probe = work / "rdd-probe"
    subprocess.run([
        "hbmk2", str(root / "tests/journal_rdd_undo.prg"),
        str(root / "tests/journal_probe_driver.c"),
        str(root / "source/client/leto_undo.c"), "-cflag=-DPROBE_UNDO",
        "-i" + str(root / "include"), "-mt", "-gtstd", "-o" + str(probe)
    ], cwd=work, check=True)
    probe_dir = work / "rdd-data"
    probe_dir.mkdir()
    result = subprocess.run([str(probe), str(probe_dir)], cwd=work,
                            capture_output=True, text=True, timeout=30)
    if result.returncode:
        raise RuntimeError(result.stdout + "\n" + result.stderr)
    for extension in (".dbf", ".cdx", ".fpt"):
        if not any(line.startswith("WRITEAT ") and extension in line
                   for line in result.stderr.splitlines()):
            raise RuntimeError("Missing write coverage for " + extension)
    print("DBF/CDX/FPT rollback and commit verified by native DBFCDX reopen.")
