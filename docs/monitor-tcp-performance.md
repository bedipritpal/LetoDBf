# TCP monitor performance

The Linux test compared two builds from the same source. The baseline disabled
the calls to `leto_SocketTraffic()` and `leto_SocketCounters()` at connection
close. The updated build enabled both. Both used TLS on loopback.

Each worker performed 5,000 indexed seeks and skips against a disposable DBF.
Each case ran three times in shuffled order. Times are median wall times,
including client startup. The checksum was identical in all 36 runs.

| Clients | Monitor interval | Baseline | Updated | Time change |
| ---: | --- | ---: | ---: | ---: |
| 1 | Off | 1.034 s | 1.067 s | +3.20% |
| 1 | 10 s | 1.106 s | 1.078 s | -2.48% |
| 1 | 10 ms | 1.072 s | 1.060 s | -1.11% |
| 12 | Off | 12.358 s | 12.342 s | -0.13% |
| 12 | 10 s | 12.449 s | 12.523 s | +0.59% |
| 12 | 10 ms | 12.220 s | 12.408 s | +1.54% |

The 12-client, 10-second runs ranged from 12.290 to 12.547 seconds for the
baseline and 12.321 to 12.771 seconds for the updated build. Three runs do
not establish a statistically reliable speed difference. These results cover
Linux loopback on an Intel Core i5-3470T and do not establish performance on
Windows, WAN links, or with hundreds of connections.

## Reproducing

Build the server with `letodb.hbp` and the client RDD with `rddleto.hbp`.
Build the worker with `hbmk2 tests/bench_monitor_traffic.prg letodb.hbc`.
Prepare a second server build from a temporary source copy with the two
statistics calls disabled as described above. Set `LETO_BENCH_BASELINE`,
`LETO_BENCH_UPDATED`, `LETO_BENCH_CLIENT` and `LETO_BENCH_CERT_DIR` to absolute
paths. The certificate directory must contain `ca.pem`, `server.pem` and
`server-key.pem`, with a certificate valid for 127.0.0.1. Run
`python3 tests/bench_monitor_traffic.py 3` on Linux. The runner creates temporary
servers and DBFs and writes results to `LETO_BENCH_RESULTS` or `/tmp`.
