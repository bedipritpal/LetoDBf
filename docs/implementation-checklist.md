# LetoDBf implementation priorities

This checklist tracks the five agreed priorities. Completed evaluations do not
imply that the evaluated features have been enabled.

- [x] 1. Compare performance before and after the PR on Windows with TLS.
  The Windows loopback connection benchmark compared revisions 8efbf85 and
  129ab2a. At 256 connections, median elapsed time was 8.972 s and 1.634 s
  respectively (5.49x). This is a connection burst measurement, not a
  general SQL or WAN speedup. See [connection-burst.md](connection-burst.md).
- [x] 2. Expand transaction recovery checks across supported DBF formats and
  access modes. The Linux and Windows matrix covers CDX/FPT, NTX/DBT,
  CDX/SMT and NTX/SMT, including controlled interruption and recovery.
  Physical recovery requires exclusive server ownership with Share_Tables=0
  and No_Save_WA=1. External writers are outside this guarantee. See
  [transaction-recovery-design.md](transaction-recovery-design.md).
- [x] 3. Implement SQL OR, RIGHT JOIN, FULL JOIN and HAVING.
  OR and AND support parentheses and precedence in WHERE and SQL writes.
  RIGHT/FULL support equality joins in SQLQuery. HAVING supports grouped
  fields, projected aliases and COUNT, SUM, AVG, MIN and MAX in SQLQuery.
  RIGHT and FULL joins are available through SQLQuery. See
  `tests/test_sql_priority3.prg`.
- [x] 4. Implement editable LEFT JOIN cursors for existing records on one
  LETO connection. Missing right-side records and JOIN key writes are
  rejected. The existing transactional commit path handles staged changes.
  See [left-join-cursors.md](left-join-cursors.md).
- [x] 5. Implement opt-in local DBFCDX SQL writes with exclusive managed
  access, a durable undo journal and recovery. Each statement targets one
  table. See [local-dbfcdx-transactions.md](local-dbfcdx-transactions.md)
  for the ownership contract and limitations.

## Priority 3 validation

Synthetic data passed on Linux with local DBFCDX and an isolated LETO/TLS
server. The focused SQL regression also passed cursor, JOIN, transaction,
aggregate, LEFT JOIN, lock and memo checks. The priority 3 test passed on
Windows with Zig and TLS on 2026-12-27. Peak sampled guest CPU was 52%,
with at least 3336 MiB of free guest memory. No additional Windows matrix
was run for this change.

Run `hbmk2 rddleto.hbp`, then build `tests/test_sql_priority3.prg` with
`letodb.hbc -mt -gtstd`. Run it in an empty temporary directory for local
DBFCDX or use `tests/run_sql_cursor.py` with the built server and client.
On Windows, with Zig, Harbour, Python and OpenSSL available, run
`python tests/run_integrated_regression_windows.py --priority3-only`.

## Editable LEFT JOIN validation

`tests/test_sql_left_cursor_write.prg` passed against isolated LETO/TLS
servers on Linux and Windows on 2026-12-27. It covers staged writes,
missing-side and key rejection, duplicate source references, commit,
rollback and enlistment in a caller transaction. Windows peak sampled CPU
was 59%, with at least 3349 MiB free. On Windows, run
`python tests/run_integrated_regression_windows.py --left-cursor-only`.

## Remote SQL aggregation — implemented

For a single remote LETO table outside an active transaction, `leto_SQLQuery()`
pushes typed `WHERE` predicates and `GROUP BY` accumulation through
`LETO_DBEVAL()`. Supported aggregates are `COUNT(*)`, `COUNT(field)`, `SUM`,
`AVG`, `MIN` and `MAX`; `ORDER BY` and `HAVING` run over the returned group
rows. The client receives aggregate rows rather than the matching table rows.
Local DBFCDX execution remains unchanged.

Expressions that cannot be represented safely, joined queries, active
transactions and group sets that exceed the server variable capacity use the
existing client execution path. Group capacity is checked against a server
row counter so a partial variable set cannot be returned as a complete result.
The regression compares scalar, filtered, grouped and OR-filtered results and
checks that the LETO path visits no result rows in the client.

See [SQL query optimization](sql-query-optimization.md) for the exact scope.
