# Internal test results

Locally obtained results using synthetic test records. No customer records
or generated DBF, CDX or FPT files are included in this report.
Environment identifiers use neutral aliases. Customer names, hostnames,
addresses and credentials must never be included in test reports.

## SQL JOIN lookup — local-linux-01, 2026-12-27

| Measurement | Result |
| --- | --- |
| Outer / inner rows | 300 / 600 |
| Matching rows | 600 |
| Nested scan | 268 ms |
| SQL JOIN with bounded lookup | 23 ms |
| Observed speedup | 11.7× |
| Nested scan records visited | 180,000 |
| SQL JOIN records visited | 1,500 |

The nested scan was a direct Harbour loop over the same synthetic tables.
The SQL timing includes query setup, lookup construction and result ordering.
These are single-run local measurements. Results depend on hardware, data,
indexes, cache state and network latency.

### Validation

- Duplicate keys and indexed versus unindexed results: passed.
- Character, date, logical and numeric join keys: passed.
- Lookup size limit and scan fallback: passed.
- JOIN cursor updates and caller-owned commit/rollback over TLS: passed.
- Independent-client record locking over TLS: passed.

### Reproduction

Build the client with `hbmk2 rddleto.hbp`. Build the local benchmark with:

```sh
hbmk2 tests/test_sql_join_lookup.prg -Llib -lrddleto -lssl -lcrypto -o/tmp/test-sql-join-lookup
hbmk2 tests/test_sql_join_lookup_types.prg -Llib -lrddleto -lssl -lcrypto -o/tmp/test-sql-join-lookup-types
```

Run each executable in a separate empty temporary directory. The tests
create and remove their own synthetic DBF and index files. TLS integration
tests require a disposable LetoDBf server and are run with
`tests/run_sql_cursor.py` or `tests/run_sql_join_lock.py`.

## Future comparisons

The machine-readable baseline is in
[`internal-test-results.json`](internal-test-results.json).
Use it for later reviews and automated comparisons. Preserve previous records
and add a new record for each new run with its revision, environment, workload
and measurements. Use `null` for unknown values and record limitations in
`notes`.

Compare runs with the same workload and comparable hardware, RDD, index
configuration and network conditions. Calculate speedup as baseline time
divided by candidate time. For reliable performance conclusions, collect
multiple runs and report the median and the number of runs. The baseline
above contains one reported run.


## LEFT JOIN validation — local-linux-01, 2026-12-27

Chained LEFT and INNER joins, unmatched NIL values, NULL predicates and
indexed lookups passed with synthetic data on local DBFCDX and LETO/TLS.
At that revision, the feature was available through `leto_SQLQuery()`.
Editable LEFT JOIN cursors were added later. See
[left-join-cursors.md](left-join-cursors.md).


## SQL aggregates — local-linux-01, 2026-12-27

COUNT, SUM, AVG, MIN, MAX, multiple GROUP BY fields, alias ordering,
empty inputs and LEFT JOIN null counts passed on local DBFCDX and LETO/TLS.
Invalid numeric aggregates, duplicate grouping fields and ungrouped
selections were rejected. No performance timing was collected.

## Concurrent connections — local-linux-01, 2026-12-27

The multithread connection test passed with eight reader threads and ten
rounds. Eight independent TLS JOIN writers also completed with verified
record integrity. The disposable test server enabled file functions for the
connection test only.

| Recovery journal | Joined rows | Elapsed | Rows/s | Conflicts retried |
| --- | ---: | ---: | ---: | ---: |
| Off | 1,600 | 5.989 s | 267.14 | 54 |
| On | 1,600 | 33.410 s | 47.89 | 898 |

These are single local runs after integration. They do not establish a
speedup against the previous revision. Larger connection bursts and Windows comparisons are tracked in
[connection-burst.md](connection-burst.md).

## PR 4 Windows validation — windows-test-01, 2026-12-27

The client, server and service built with Zig. TLS tests passed for
random navigation, concurrent tables, connection lifetime, detached areas
and mutexes with both separate and shared connections. SQL aggregates
also passed. Tests used synthetic data on an isolated local server.
No before/after performance measurement was collected on Windows.

## Connection comparison and transaction recovery — 2026-12-27

Windows TLS connection results are recorded in
[connection-burst.md](connection-burst.md). At 256 concurrent connections,
the median elapsed time changed from 8.972 s to 1.634 s (5.49×) across
three interleaved runs per revision. This measures connection bursts on
loopback and does not establish a general query speedup.

The recovery matrix passed on Linux and Windows using synthetic records
with TLS, in CDX/FPT, NTX/DBT, CDX/SMT and NTX/SMT configurations.
Tests cover controlled interruption of writes and recovery, committed
data, memo and index checks, and pending appends. The Windows run sampled
at most 50% guest CPU and at least 3346 MiB free guest memory.
The Windows CDX cases also ran the isolation checks. The physical recovery
guarantee requires exclusive server access with Share_Tables=0 and
No_Save_WA=1. Direct external writers are outside the tested guarantee.
See [transaction-recovery-design.md](transaction-recovery-design.md)
for reproduction and limits.

## Integrated Linux regression — 2026-12-27

The integrated runner passed SQL cursor, JOIN cursor, JOIN transaction,
aggregates, LEFT JOIN, independent JOIN locks, memo type parity, access
ownership, JOIN crash recovery and transaction crash recovery checks.
The tests used isolated temporary TLS servers and synthetic data.

After building `rddleto.hbp` and `letodb.hbp`, run
`python3 tests/run_integrated_regression.py` on Linux with Harbour and
OpenSSL available. Crash tests build instrumented servers in temporary
directories. No Windows coverage is implied by this run.

## Integrated Windows regression — 2026-12-27

The Zig-built Windows suite passed ten checks covering SQL, JOIN,
aggregates, LEFT JOIN, locks, memo types, recovery ownership and crash
recovery. TLS and synthetic data were used on temporary NTFS storage.
Peak sampled guest CPU was 49%, with at least 3325 MiB free memory.

Prepare the archive with `python3 tests/prepare_integrated_windows.py`,
then run `tests/Executar-Integrated-Windows.ps1` in PowerShell.
The runner retries temporary directory cleanup when Windows retains an
executable handle. An initial cleanup failure was resolved on the passing
repeat. See `tests/Integrated-Windows-report.txt`.
