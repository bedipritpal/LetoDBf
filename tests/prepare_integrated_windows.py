"""Package the sources needed by the Windows integrated regression runner."""
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parent.parent
with ZipFile(ROOT / "tests/.integrated-windows.zip", "w", ZIP_DEFLATED) as archive:
    added = set()
    for directory in ("source", "include"):
        for path in (ROOT / directory).rglob("*"):
            if path.is_file() and path.suffix in (".c", ".h", ".ch", ".prg", ".hbp", ".hbc"):
                archive.write(path, path.relative_to(ROOT))
                added.add(path)
    for pattern in ("*.hbp", "*.hbc", "tests/test_sql_*.prg", "tests/*transaction*.prg",
                    "tests/*transaction*.py", "tests/test_memo_value_types.prg",
                    "tests/run_sql_join_crash.py", "tests/run_sql_join_lock.py",
                    "tests/run_integrated_regression*.py"):
        for path in ROOT.glob(pattern):
            if path not in added:
                archive.write(path, path.relative_to(ROOT))
                added.add(path)
