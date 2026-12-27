"""Create DbEval-Windows.zip from tracked sources and current DbEval changes."""
import io
from pathlib import Path
import subprocess
import tarfile
import tempfile
import zipfile

root = Path(__file__).resolve().parent.parent
archive = subprocess.check_output(
    ["git", "archive", "HEAD", "source", "include", "rddleto.hbp",
     "letodb.hbp", "letodb.hbc"], cwd=root
)
with tempfile.TemporaryDirectory(prefix="leto-dbeval-package-") as temporary:
    work = Path(temporary)
    with tarfile.open(fileobj=io.BytesIO(archive)) as source:
        source.extractall(work, filter="data")
    for name in ("source/client/leto1.c", "tests/test_mario_dbeval_for.prg",
                 "tests/test_dbeval_nested.prg"):
        destination = work / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes((root / name).read_bytes())
    with zipfile.ZipFile(root / "DbEval-Windows.zip", "w", zipfile.ZIP_DEFLATED) as output:
        for path in work.rglob("*"):
            if path.is_file():
                output.write(path, path.relative_to(work))
