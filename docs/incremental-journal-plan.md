# Incremental journal for local DBFCDX SQL

## Goal and estimate

Replace full-file recovery copies for managed local SQL writes with an undo
journal proportional to the data modified. Keep the existing SQL API and
exclusive-directory contract. The Linux opt-in path is available for
validation. The default remains the snapshot implementation. The original
estimate was 3–6 weeks, depending on file I/O coverage and recovery tests.

## Checkpoint 1 — Analysis

The local Harbour sources show that writes occur below field assignment:

- `src/rdd/dbf1.c` in Harbour writes records in `hb_dbfGoCold()` and updates
  headers and file size separately.
- `src/rdd/dbfcdx/dbfcdx1.c` writes index pages and headers, truncates index
  files and commits them separately.
- `src/rdd/dbffpt/dbffpt1.c` writes memo blocks and headers and can truncate
  memo files.
- Harbour's `HB_FILE_FUNCS` provides write, positional write, truncate and
  commit callbacks. `source/client/letovf.c` already demonstrates a custom
  file driver. Whether all companion files and write paths can be routed
  through such a driver remains to be demonstrated.

**Stop here before changing production writes.** The next checkpoint is a
bounded prototype of file interception using disposable DBF/CDX/FPT files.
If any relevant write bypasses interception, record the gap and stop before
enabling the journal.

## Checkpoint 2 — Prove interception (2–4 working days)

Linux prototype results are available in `tests/journal_probe.prg` and
`tests/journal_probe_driver.c`. Run `python3 tests/run_journal_probe.py`.
The probe observed positional writes, truncation and commits for all three
file types during creation, indexed updates, inserts and deletion. A normal
DBFCDX reopen verified the index and memo contents.

The Linux libc observer in `tests/journal_probe_audit.c` independently counted
physical writes. The counts matched the callbacks for all three file types
in this workload. System-call tracing was unavailable because ptrace was
denied. Full interception coverage remains unproven. In particular, opening
with truncate can mutate a file before a write callback, and generated or
reopened companion paths and direct file handles need a production design.
The probe is not a journal and must not be used for production writes.

- Route managed files through a dedicated Harbour file driver or an equally
  complete RDD integration. Confirm that generated companion filenames,
  positional and sequential writes, truncation, flush and close are covered.
- Check file creation, replacement, aliases, canonical paths and any direct
  filesystem I/O. Reject unsupported operations before mutation.
- Stop with a trace showing coverage for one insert, update, delete and indexed
  memo update. Keep the existing snapshot path unchanged.
- Current stop: the bounded callback and libc write probe passed. Before
  enabling durable undo,
  establish how to prevent unjournaled mutations at open and through bypasses.
  Do not enable incremental writes until this is resolved.

## Checkpoint 3 — Implement durable undo (5–8 working days)

The Linux prototype in `source/client/leto_undo.c` stores checksummed
4 KiB before-images and original sizes. It deduplicates blocks, syncs the
journal before returning from capture, and syncs data before recording the
commit decision. It uses caller-owned file handles to avoid opening and
closing extra descriptors while RDD locks are held.

Run `python3 tests/run_journal_undo.py` on Linux. The disposable tests cover
rollback, overlapping writes, truncation, append and commit. A sparse 1 GiB
file confirms a small edit produces a journal below 8 KiB. The Harbour probe
also verifies DBF, CDX and FPT contents after rollback and commit by reopening
with ordinary DBFCDX.

**Stop at the prototype boundary.** The driver is test-only, rejects truncating
opens and requires existing files. It is not registered by production SQL.
Crash recovery, validation of persisted paths and records, directory ownership,
lock lifetime and Windows support remain for checkpoint 4. Keep the existing
snapshot implementation active until those requirements are met.

- Record original file sizes and checksummed before-images of each affected
  range before the first modification. Deduplicate overlapping ranges within a
  transaction. Appended data is undone by restoring the original length.
- Preserve bytes removed by truncation before truncating. Track newly created
  files and reject unsupported rename or replacement operations initially.
- Make journal records durable before the corresponding data writes. Flush
  data and index files before recording a durable commit. Retire the journal
  only after the commit is durable.
- Stop when ordinary writes and rollback work on disposable DBF/CDX/FPT files.

## Checkpoint 4 — Recovery and locking (6–10 working days)

Linux recovery is implemented in the standalone prototype. The journal
records device and inode identities. Recovery validates the record sequence,
checksums and file identities before replay. It recognizes a durable commit,
and accepts an incomplete final record as a torn tail. A complete record with
an invalid checksum fails closed. Recovery requires a caller-held exclusive
directory gate and an authorized path resolver. The journal itself also
uses a nonblocking file lock.

The Linux test simulates a writer exiting after changing two files, a replaced
file, journal corruption, a torn tail and interruption during recovery.
It verifies that recovery can be repeated. Run
`python3 tests/run_journal_undo.py`.

**Current stop:** recovery is proven only in the disposable prototype.
Production integration still needs the existing directory gate, a canonical
path resolver, correct RDD lock lifetime and a Windows implementation.
The prototype limits files to 1 TiB and eight existing files per journal.
Do not enable it in SQL until those requirements are met.

- Recover incomplete transactions idempotently under the existing managed
  directory exclusion. Validate checksums, paths and journal boundaries before
  applying undo. Keep a failed recovery visible and prevent further writes.
- Account for application transactions and ensure competing processes obey
  the managed-directory gate. Do not promise safety for external writers that
  bypass the gate.
- Stop after targeted interruption tests show consistent records, indexes and
  memos after recovery, including interruption during recovery itself.

## Checkpoint 5 — Release validation (3–5 working days)

The Linux integration now uses the existing directory gate and publishes an
incremental journal under the existing active-transaction marker. Older
snapshot readers fail closed on this marker. The file driver rejects missing
companions, truncating opens and unexpected files. Enable it with
`LETO_LOCAL_INCREMENTAL=1` for managed local SQL writes.

Run `python3 tests/run_sql_incremental.py /path/to/librddleto.a` after
building the RDD. It checks SQL writes, interrupted recovery with the option
disabled, and directory exclusion. The default snapshot path remains available.

**Current stop:** Linux integration is validated on disposable data. Windows
incremental support and validation remain open. The option is rejected on
Windows until that implementation is ready. Production rollout should follow
the platform validation below.

- Validate Linux and Windows with the supported DBF formats and access modes.
  Compare bytes journaled and elapsed time for small updates on a large file.
- Enable the incremental path only for verified operations. Preserve the
  snapshot mode for unsupported cases. Document limitations and results.
- Stop after this bounded validation and report remaining issues. Additional
  format support requires a separate decision.
