# LetoDBf roadmap closure

The roadmap covers the features and limits below. Further SQL language or
index extensions require a separate feature request.

| Priority | Delivery | Closure boundary |
| --- | --- | --- |
| 1 | Transactional CDX navigation | Conditional, unique and custom orders are supported within the documented limits in [transaction recovery](transaction-recovery-design.md). Conflicting changes, key swaps and larger unique merges remain guarded. |
| 2 | Alias visibility | Pending values, memos and indexed keys are visible across aliases of the same server table. Commit, rollback, late opening and idle aliases are covered by the alias identity test. Identity is scoped to the connection and resolved server name. |
| 3 | Incremental journal | Managed local SQL has an opt-in incremental journal on Linux and Windows. Snapshots remain the default. Performance comparisons are in [internal test results](internal-test-results.md). |
| 4 | Multi-table DBFNTX | Managed local batches support CDX, NTX and mixed tables, including declared additional NTX indexes. See [local transactions](local-dbfcdx-transactions.md) for directory and index limits. |
| 5 | SQL | OR, HAVING, equality outer joins and editable JOIN cursors are available within the existing SQL grammar and transaction rules. Inner-join predicate pushdown is documented in [SQL optimization](sql-query-optimization.md). |

Closure checks cover representative SQL queries and writes, local and remote
cursor edits, alias visibility, recovery and platform builds. Tests use
synthetic data. The roadmap does not promise full SQL standard coverage,
cross-directory local transactions or unrestricted index mutation.
