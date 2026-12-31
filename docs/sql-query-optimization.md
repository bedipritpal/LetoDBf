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

## Remote aggregate execution

For a single remote LETO table outside an active transaction,
`leto_SQLQuery()` pushes supported `WHERE` predicates and `GROUP BY`
accumulation through `LETO_DBEVAL()`. It supports `COUNT(*)`,
`COUNT(field)`, `SUM`, `AVG`, `MIN` and `MAX`, including nullable fields.
`ORDER BY` and `HAVING` are evaluated after aggregation on the client, over
the group rows only. Matching DBF rows are not copied to the client for this
path. Local DBFCDX keeps its existing execution path.

The remote predicate compiler uses resolved field names and Harbour literals;
it does not splice raw SQL text into a server macro. It preserves the SQL
comparison behavior for supported character, numeric, date and logical
values. Unsupported value types or expressions, joins and active
transactions use the existing client path. Group aggregation uses the Leto
server variable store. If that store cannot hold the complete group state,
the path detects the incomplete set, removes its temporary variables and
falls back to the client executor. Character group keys wider than 128 bytes
also use the fallback to keep generated server variable names bounded.

`tests/test_sql_aggregates.prg` checks local DBFCDX and remote LETO results for
scalar aggregates, numeric and character `WHERE`, grouped aggregates,
`COUNT(field)`, `MIN`, `MAX`, and an `OR` filter. For remote cases it also
checks that the SQL client records no table scan or visited-row count.
