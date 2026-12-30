# SQL predicate pushdown

For queries containing only INNER JOINs, the local SQL planner evaluates
table-specific WHERE predicates before visiting subsequent join sources.
AND clauses are separated. An OR expression is pushed only when all its
fields belong to the same table. Cross-table expressions remain at the
original evaluation point.

The full WHERE expression is still checked before emitting a result.
Queries containing LEFT, RIGHT or FULL JOIN retain their previous
evaluation order to preserve null extension semantics.

The existing SQLQuery statistics report seeks, scans and visited records.
Run `tests/test_sql_filter_pushdown.prg` in an empty disposable directory
with `--disposable` to check the result and visited-record reduction.
