# Internal test results

Locally obtained results using synthetic records and anonymized measurements.
No customer records or generated DBF, CDX or FPT files are included.
Environment identifiers use neutral aliases. Customer names, hostnames,
addresses and credentials must never be included in test reports.

## Local SQL journal on private copies — local-linux-02

Three private DBF copies, approximately 88–195 MiB each, were tested with
one-row local SQL updates. Three runs per journal mode alternated between
snapshot and incremental. Each update and its affected count were verified.
The incremental median was 12.7% to 29.6% lower across the three copies.
Temporary copies were removed. No source paths, field names or record values
are included here.

This small sample includes SQL scan time and is sensitive to cache and
workload. It does not establish performance for bulk updates or server LETO
traffic. Keep snapshots as the default and opt in with
`LETO_LOCAL_INCREMENTAL=1` for suitable managed local writes.

## Incremental local SQL journal — 2026-12-28

| Check | Linux | Windows / Zig |
| --- | --- | --- |
| Managed SQL writes and rollback | Passed | Passed |
| Interrupted journal recovery with opt-in disabled | Passed | Passed |
| Directory exclusion between processes | Passed | Passed |

The standalone Linux test also verified that a small change to a sparse
1 GiB file generated a journal smaller than 8 KiB. These are functional
checks using synthetic data, with no throughput comparison claimed.

## Local multi-DBF journal comparison — 2026-12-28

| Platform | Snapshot median | Incremental median | Lower elapsed time |
| --- | ---: | ---: | ---: |
| Linux / ext4 | 4355 ms | 4012 ms | 7.9% |
| Windows / NTFS / Zig | 8066 ms | 6424 ms | 20.4% |

Three alternating runs per mode updated one row in each of two synthetic
180,000-row DBFCDX tables. Timings include SQL scans and batch commit.
Each run verified both updated rows. Linux snapshot times were
4355/4270/4407 ms and incremental times 4012/3744/4187 ms. Windows times
were 9532/7010/8066 ms and 6679/6175/6424 ms, respectively.

The snapshot remains the default. These results favor incremental journaling
for small updates to large tables, with noticeable timing variation on Windows.
They do not establish performance for large updates or real workloads.
Reproduce with `python3 tests/run_benchmark_local_batch.py` on Linux
or `tests/Executar-Benchmark-LocalBatch-Windows.ps1` with Zig on Windows.

## Local SQL journal comparison — local-linux-01, 2026-12-28

| Measurement | Snapshot | Incremental |
| --- | ---: | ---: |
| SQL time, three runs | 2237 / 2151 / 2116 ms | 1961 / 1880 / 1879 ms |
| Median SQL time | 2151 ms | 1880 ms |
| Observed peak journal bytes | 98,726,371 | 4,467 |

The test updated one row in a synthetic 180,000-row DBF of 97,740,163
bytes with a structural CDX and an FPT. Both modes scanned the same table
and verified the changed row. Runs alternated on ext4 with a warm cache.
The median was 12.6% lower for incremental journaling in this test.
Journal sizes are sampled peaks, including snapshot companion files.
The result includes SQL scanning and does not predict performance on
other storage, workloads or Windows.

## Local SQL journal comparison — local-windows-01, 2026-12-28

| Measurement | Snapshot | Incremental |
| --- | ---: | ---: |
| SQL time, three runs | 3513 / 3418 / 3527 ms | 3512 / 3099 / 3059 ms |
| Median SQL time | 3513 ms | 3099 ms |
| Observed peak journal bytes | 98,726,400 | 4,541 |

The Windows/Zig test used the same synthetic 180,000-row DBF, CDX and FPT
workload on a local NTFS volume. The median was 11.8% lower in this run.
The timings include SQL scanning and verification follows each update.
This measures local SQL writes, without a network connection or TLS.
Reproduce with `tests/Executar-Benchmark-Journal-Windows.ps1`.

## Managed local DBFNTX SQL — 2026-12-28

Linux and Windows/Zig passed indexed updates, inserts, deletes and recovery
with snapshot and incremental journals using synthetic DBF/NTX/DBT files.
The subsequent multi-index test used a same-name NTX plus one explicitly
listed NTX. Both platforms passed indexed writes, duplicate-path rejection
and interrupted recovery in both journal modes. No performance comparison
was made for DBFNTX.

## Managed local multi-DBF SQL batch — 2026-12-28

Linux and Windows/Zig passed a two-table synthetic DBFCDX batch with commit,
rollback after a failed second statement, and recovery after interruption.
Both tables' indexed values and memo data were checked. The initial batch
used snapshots. A subsequent run on both platforms also passed with a
shared incremental journal, including recovery after disabling the option.
The test does not establish performance or cover cross-directory transactions.

Reproduce with `python3 tests/run_benchmark_local_journal.py` after building
the RDD. Set `TMPDIR` to a directory on the filesystem being measured.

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

## Connection options integration — 2026-12-28

Linux and Windows/Zig builds of the client and server passed. On isolated
TLS servers, the navigation test and the four-thread DBFCDX comparison
passed with open-bag, bottom-prefetch and exists/use options both off and
on. The exists/use test passed with the options enabled. The JOIN
transaction test also passed with the options enabled on both platforms.
The Linux JOIN cursor test passed as well.

These were functional checks with synthetic data. No throughput gain was
measured. All three options remain off by default. In particular, exists/use
can hold a shared table open until the next request, and bottom-prefetch
can miss an append from another process during its short cache window.

## Local CDX and NTX batches — 2026-12-28

Linux and Windows/Zig passed commit, rollback and interrupted recovery
for CDX-only, NTX-only and mixed batches. Each combination ran with
snapshot and incremental journals. The tests verified the expected index
files and reopened indexed records after recovery. These are local file
tests; no network or TLS connection is involved.

## Transactional conditional CDX orders — 2026-12-28

The pending-append test passed on Linux and Windows/Zig with TLS on isolated
servers. It checks conditional navigation, seeking, and a pending key
leaving and re-entering the FOR condition. Unique and custom orders remain
guarded while changes are pending. This check does not establish full
transactional visibility for every index type.

## Transactional alias identity — 2026-12-28

Linux and Windows/Zig passed the isolated TLS alias test with both shared
and separate server work areas. It verified equal identities, pending field
and memo values, indexed seeks and rollback across aliases. This check
covers equal resolved table names and supported index orders. It does not
establish equivalence for filesystem links or custom indexes.

## Bulk local SQL journal comparison — local-linux-03, 2026-12-28

A synthetic 12,000-row DBFCDX table (6,516,163 DBF bytes) was updated
in 6,000 rows per run. Three alternating runs per mode verified all
updated and untouched rows after each statement.

| Mode | SQL time (ms) | Median (ms) | Observed peak journal bytes |
| --- | --- | ---: | ---: |
| Snapshot | 274 / 263 / 255 | 263 | 6,573,603 |
| Incremental | 285 / 291 / 282 | 285 | 3,278,195 |

Incremental mode used about 50% less observed journal space and took
about 8% longer in this workload. Journal size was sampled every 2 ms
and is a lower bound on the actual peak. These results cover one local
synthetic workload and do not justify changing the snapshot default.

Reproduce with `python3 tests/run_benchmark_local_mass.py` after
building the RDD on Linux.

## Roadmap closure — 2026-12-28

The focused SQL priority 3 suite passed against isolated TLS servers on
Linux and Windows/Zig. Linux also passed editable LEFT JOIN over TLS and
local LEFT, RIGHT and FULL cursor edits. Managed local batch tests passed
on Linux and Windows/Zig for CDX, NTX and mixed tables with declared
additional NTX indexes, using snapshot and incremental recovery.

These checks use synthetic data. Local SQL batches do not use TLS.
The documented boundaries remain in force. See
[roadmap closure](roadmap-completion.md).
