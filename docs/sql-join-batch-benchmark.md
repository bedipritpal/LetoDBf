# SQL JOIN batch benchmark

Three runs per configuration on local Linux with TLS over loopback.
Four independent clients updated disjoint ranges, each processing 100
joined rows twice. Every run passed the final integrity check.

| Rows per commit | Recovery | Median elapsed | Median rows/s | Median batch p95 |
| --- | --- | ---: | ---: | ---: |
| 1 | Off | 2.071 s | 386.20 | 9 ms |
| 1 | On | 2.302 s | 347.52 | 13 ms |
| 25 | Off | 1.269 s | 630.17 | 72 ms |
| 25 | On | 1.376 s | 581.57 | 112 ms |

With recovery enabled, the 25-row batch completed about 1.67 times faster
in this workload. Individual batches took longer. Batch size also affects
lock duration, memory usage and the amount of work retried after a conflict.
These results do not establish a speedup for contended workloads.

Raw measurements are in [sql-join-batch-benchmark.json](sql-join-batch-benchmark.json).

## Reproduction

Build `rddleto.hbp` and `letodb.hbp` with TLS, then compile
`tests/test_sql_join_load.prg` with `letodb.hbc` and `-mt`.
Run the following for each batch size, repeating three times.

```sh
python3 tests/run_sql_join_load.py bin/letodb /path/to/test-client \
  --clients 4 --rows-per-client 100 --rounds 2 --batch 25 \
  --recovery both --timeout 120
```

## Shared-range contention

The same workload was repeated with all four clients updating the same
100 rows. Each configuration ran three times and passed integrity checks.

| Rows per commit | Recovery | Median elapsed | Median rows/s | Median batch p95 |
| --- | --- | ---: | ---: | ---: |
| 1 | Off | 26.549 s | 30.13 | 262 ms |
| 1 | On | 32.434 s | 24.67 | 293 ms |
| 25 | Off | 1.814 s | 440.99 | 492 ms |
| 25 | On | 1.816 s | 440.45 | 513 ms |

The 25-row batch completed about 17.9 times faster with recovery enabled
in this specific workload. Each batch took longer at the 95th percentile.
Results depend on scheduling and conflicts. Measure the application's own
lock duration and retry requirements before selecting a batch size.

See [raw contention measurements](sql-join-contention-benchmark.json).

## Batch-size sweep with recovery enabled

The shared-range test was repeated three times per batch size. One initial
attempt failed during seed startup and was excluded. Its replacement passed.
All reported runs passed integrity verification.

| Rows per commit | Median elapsed | Median rows/s | Median batch p95 |
| --- | ---: | ---: | ---: |
| 5 | 6.530 s | 122.52 | 281 ms |
| 10 | 3.227 s | 247.89 | 274 ms |
| 25 | 1.816 s | 440.45 | 513 ms |
| 50 | 1.520 s | 526.36 | 684 ms |
| 100 | 1.719 s | 465.43 | 1342 ms |

Among these sizes, 50 had the highest median throughput. The 100-row batch
had higher tail latency and lower throughput. Results are specific to this
workload and scheduling. See [raw sweep results](sql-join-batch-sweep.json).
