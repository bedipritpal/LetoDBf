"""Prepare a disposable source archive for the Windows transaction matrix."""
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parent.parent
with ZipFile(ROOT / "tests/.transaction-matrix.zip", "w", ZIP_DEFLATED) as archive:
    for directory in ("source", "include"):
        for path in (ROOT / directory).rglob("*"):
            if path.is_file() and path.suffix in (".c", ".h", ".ch", ".prg", ".hbp", ".hbc"):
                archive.write(path, path.relative_to(ROOT))
    for pattern in ("*.hbp", "*.hbc", "tests/*transaction*.prg", "tests/*transaction*.py"):
        for path in ROOT.glob(pattern):
            archive.write(path, path.relative_to(ROOT))
