"""Check transaction visibility across aliases in both server work-area modes."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parent.parent
if len(sys.argv) != 2:
    raise SystemExit("Usage: run_transaction_alias_identity.py /path/to/letodb")
server = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="leto-alias-") as tmp:
    client = Path(tmp) / "client"
    subprocess.run(["hbmk2", str(root / "tests/test_transaction_alias_identity.prg"),
                    str(root / "letodb.hbc"), "-mt", "-gtstd", "-o" + str(client)],
                   cwd=root, check=True)
    for flags in ([], ["--separate-workareas"]):
        subprocess.run([sys.executable, str(root / "tests/run_sql_cursor.py"),
                        str(server), str(client), *flags], check=True, timeout=65)
print("Transaction alias identity: PASS")
