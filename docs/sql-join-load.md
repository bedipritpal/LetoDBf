# SQL JOIN concurrent load test

The Linux runner creates a disposable TLS server on loopback and uses
synthetic DBFs in a temporary directory. It does not access application data.
Build the server and client, then run

```sh
hbmk2 letodb.hbp
hbmk2 rddleto.hbp
hbmk2 tests/test_sql_join_load.prg -Llib -lrddleto -lssl -lcrypto -o/tmp/test-sql-join-load
python3 tests/run_sql_join_load.py bin/letodb /tmp/test-sql-join-load \
  --clients 8 --rows-per-client 1000 --rounds 2 --batch 50 --recovery both
python3 tests/run_sql_join_load.py bin/letodb /tmp/test-sql-join-load \
  --clients 4 --rows-per-client 100 --rounds 2 --batch 10 --partition shared
```

Use `--output PATH` to save the JSON report. Recovery can be `on`, `off`
or `both`. Disjoint workers update separate ranges. Shared workers update
the same ranges and retry only conflicts detected before writing. Unexpected
commit errors fail the test. The final query checks every joined row and both
updated values.

## Initial measurements

Results are in [sql-join-load-results.json](sql-join-load-results.json).
Each mode was measured once. The single-client and eight-client disjoint
runs each performed 16,000 joined-row updates across 8,000 distinct rows.

| Clients | Recovery | Joined rows/s | Batch median | Batch p95 | Integrity |
| --- | --- | ---: | ---: | ---: | --- |
| 1 | Off | 401.76 | 107 ms | 118 ms | Passed |
| 1 | On | 396.23 | 109 ms | 123 ms | Passed |
| 8 | Off | 368.59 | 114.5 ms | 446 ms | Passed |
| 8 | On | 345.87 | 258.5 ms | 589 ms | Passed |

A separate four-client shared-range run retried 13 conflicts without recovery
and 16 with recovery. Both passed the final integrity check.

Elapsed throughput includes cursor opening and worker completion after the
start barrier. Disjoint batch latency excludes cursor opening. Shared batch
latency includes reopening and retries. Results are sensitive to hardware,
filesystem, workload and scheduling. Repeat runs and compare medians before
drawing capacity conclusions. Recovery mode has the server restrictions
documented in `transaction-recovery-design.md`.
