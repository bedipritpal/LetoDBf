"""Run SQL and transaction regressions against disposable Linux TLS servers."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
SQL_TESTS = (
    "sql_cursor", "sql_join_cursor", "sql_join_transaction", "sql_aggregates",
    "sql_left_join", "sql_left_cursor_write", "sql_priority3", "sql_join_lock", "memo_value_types",
)


def run(command, log, timeout):
    with log.open("w", encoding="utf-8") as output:
        try:
            subprocess.run(command, cwd=ROOT, stdout=output, stderr=subprocess.STDOUT,
                           check=True, timeout=timeout)
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            output.flush()
            print(log.read_text(errors="replace")[-3000:], file=sys.stderr)
            raise


def main():
    server = ROOT / "bin/letodb"
    with tempfile.TemporaryDirectory(prefix="leto-regression-") as tmp:
        work = Path(tmp)
        for name in SQL_TESTS:
            client = work / name
            run(["hbmk2", str(ROOT / "tests" / f"test_{name}.prg"),
                 str(ROOT / "letodb.hbc"), "-mt", "-gtstd", "-o" + str(client)],
                work / f"{name}-build.log", 120)
            runner = "run_sql_join_lock.py" if name == "sql_join_lock" else "run_sql_cursor.py"
            run([sys.executable, str(ROOT / "tests" / runner), str(server), str(client)],
                work / f"{name}.log", 120)
            print(f"{name}: PASS", flush=True)
        for name in ("run_transaction_access_modes", "run_sql_join_crash", "run_transaction_crash"):
            run([sys.executable, str(ROOT / "tests" / (name + ".py"))],
                work / f"{name}.log", 240)
            print(f"{name}: PASS", flush=True)


if __name__ == "__main__":
    main()
