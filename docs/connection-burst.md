# Connection burst benchmark

The benchmark starts isolated TLS servers on loopback with synthetic data.
Each worker process starts multiple Harbour threads. All threads connect
after a barrier, read the same synthetic record and disconnect. The runner
checks every read and records connection and session latency plus elapsed
wall time. Build the client and server from the same revision.

## Linux comparison

Baseline: 8efbf85. Candidate: e27aef3. Both use TLS and the same compiler
and host. Three runs per build were interleaved in alternating order.

| Connections | Baseline elapsed | Candidate elapsed | Speedup | Baseline connect median | Candidate connect median |
| --- | ---: | ---: | ---: | ---: | ---: |
| 128 (16 × 8) | 2.848 s | 0.534 s | 5.33× | 1293.5 ms | 171.5 ms |
| 256 (32 × 8) | 5.635 s | 0.967 s | 5.83× | 2653 ms | 320 ms |

Values are medians of three runs. All synthetic reads passed. The timing
covers connection establishment, three table opens and reads per connection,
and disconnects. It does not measure sustained query throughput or WAN latency.
The results compare complete revisions, so individual changes cannot be
credited with a precise share of the gain.

Raw results are in `connection-burst-linux-128.json` and
`connection-burst-linux-256.json`.

## Reproduction

Build `rddleto.hbp` and `letodb.hbp` in each revision, then build the
client against its matching library with `-mt`, `-lrddleto`, `-lssl`
and `-lcrypto`. Run:

```sh
python3 tests/run_connection_burst.py \\
  --build before /path/to/before/letodb /path/to/before/client \\
  --build after /path/to/after/letodb /path/to/after/client \\
  --programs 32 --threads 8 --rounds 3 --repeats 3 --output results.json
```

The Windows PowerShell runner builds a candidate in a temporary directory
and increases load in steps up to 256 connections. It samples guest CPU and
free physical memory and stops its own test process tree if CPU remains at
90% for three samples, free memory falls below 1500 MiB, or the time limit is
exceeded. It does not change existing services. Prepare
`tests/.burst-validation.zip` from the source and the two benchmark files
before running `tests/Executar-ConnectionBurst-Windows.ps1`.

## Windows baseline comparison

Baseline: 8efbf85. Candidate: 129ab2a. Both were built with Zig on the
same Windows VM and used TLS on loopback. Three runs per revision were
interleaved at each load. Each connection performed two synthetic reads.

| Connections | Baseline elapsed | Candidate elapsed | Speedup | Baseline connect median | Candidate connect median |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8 | 0.436 s | 0.265 s | 1.65× | 122.5 ms | 31 ms |
| 32 | 1.191 s | 0.374 s | 3.18× | 484.5 ms | 86 ms |
| 64 | 2.437 s | 0.604 s | 4.03× | 1020.5 ms | 119 ms |
| 128 | 4.623 s | 0.991 s | 4.66× | 2107.5 ms | 202 ms |
| 256 | 8.972 s | 1.634 s | 5.49× | 4208.5 ms | 450 ms |

All reads passed. Peak sampled guest CPU was 66% and minimum sampled free
guest memory was 3294 MiB. Host available memory stayed above 8804192 KiB.
No safety stop was triggered. These are whole-revision comparisons on
loopback, without WAN latency. Windows timings are not directly comparable
to the Linux runs, which used three reads per connection.

Raw results are in `tests/ConnectionCompare-Windows-*.json` and the
safety report is in `tests/ConnectionCompare-Windows-report.txt`.
The comparison runner is `tests/Executar-ConnectionCompare-Windows.ps1`.
It expects a ZIP containing the two matching source trees under
`before/` and `after/` and the benchmark files. Build only the required
revisions in a disposable directory. The runner samples guest CPU and
memory and stops only its own process tree at the safety limits.

For the earlier candidate-only runner, prepare its archive after committing

```sh
git archive --format=zip -o tests/.burst-validation.zip HEAD source include '*.hbp' '*.hbc' tests/test_connection_burst.prg tests/run_connection_burst.py
```
