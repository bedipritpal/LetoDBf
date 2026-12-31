

                              __         __        ____  ____  __
                             / /   ___  / /_____  / __ \/ __ )/ _|
                            / /   / _ \/ __/ __ \/ / / / __  | |_
                           / /___/  __/ /_/ /_/ / /_/ / /_/ /|  _|
                          /_____/\___/\__/\____/_____/_____/ |_|


### Welcome to LetoDBf

### Linux temporary files

With Linux Landlock the server can write only inside `DataPath`. If `TMPDIR` (or
`/tmp` without it) is outside, the server creates the private directory
`.letodb-tmp` in `DataPath` and puts its temporary files there. To use another
place inside `DataPath`, set `TMPDIR` for the server. For a systemd service, add
a drop-in such as:

```ini
[Service]
Environment=TMPDIR=/srv/letodb/data/mytemp
```

Create the directory with mode 0700 and ownership of the service user,
replace the example path with your actual DataPath, then reload and restart
the service. See section 7.6 of [Readme.txt](Readme.txt) for details.
 please note the trailing *f*, this is the *elch fork* of the famous LetoDB Database Server,
 for the origin see: https://sourceforge.net/p/letodb/code/ci/master/tree/
 or visit the original inventor: http://kresin.ru/en/letodb.html

 LetoDBf is like the origin a multiplatform, high performance database server with data stored in DBF
 tables. It is programmed mostly in pure 'Ansi-C' by extensively using the underlaying Harbour database
 engine ( https://harbour.github.io )

 The cause of this fork was to get the freedom of removing over many years accumulated legacy technics,
 and to continue, to improve and to enhance based on latest development status, without the strain to
 keep internal backward compatibility to older versions.
 Main goal of this fork is to use LetoDBf with newest Harbour and to max out its possibilities.

 Aside a sligthly, but overall rework of the internal communication between Client and Server,
 a bunch of new features and capabilities is added, to let Harbour DBF engine show its' muscles.
 Expect extended locking schemes, share- and lock-able DBF tables in RAM ( HbMemIO ), all DBF on demand
 combine-able with 3 memofield types, new extended field attributes like autoincrement, etc ...

 The LetoDBf server file open mode: No_Save_WA is fully reworked: now the workareas are opened in exact
 same workarea-ID and ALIAS as at client side, plus client relations are active at server:
 this will e.g. allow indexing keys/ filtering rules on relationed fields of other workareas in this mode.
 Improved and extended is the use of the server variables system, it allows really tricky filter conditions
 to be evaluated at server side, which leads to very fast 'optimized' filtering records.
 This mode shell be the mode, if you need to execute server side UDF functions, where you now even can
 start an UDF in its own thread, working from then on independent from your connection as a new
 'headless connection'

 'Under the hood' works now a *TWO-socket* TCP connection ( if client application is MultiThread compiled ),
 enabling e,g, much faster data writes to the server.
 Available is on demand an extreme fast LZ4 compress- and Blowfish-encrypt-able network traffic.
 LetoDBf client lib ( used by your application ) became fully MultiThread save, each thread opens its own
 connection to the server. Threads, threads threads .., wherever you look.

 You should be able to use this fork likely you already used LetoDB --  BUT YOU CAN NOT MIX THEM.
 As the internal communication had changed, this LetoDBf server will only 'understand' client
 applications linked with this LetoDBf client library.

 ! Most important: NO WARRANTY from me on nothing -- decide yourself if LetoDBf fulfills your needs !.
 For the case you wish ( reliable quick ) personal! support from me, we should talk about 'donation' :-)
 So far YOU are the only responsible one for all what happens with and around LetoDBf at your places.


 Check Readme.txt for detailed help. Wish much fun.
 elch

### Native DBF SQL queries and writes

`leto_SQLQuery()` runs a read-only subset of SQL directly through the
Harbour DBFCDX RDD. No SQLite or ADS library is required. Build the client
with `hbmk2 rddleto.hbp`.

```harbour
aResult := leto_SQLQuery( ;
   "SELECT c.nome, p.valor FROM clientes c " + ;
   "INNER JOIN pedidos p ON c.codigo = p.cliente " + ;
   "WHERE p.valor > 100 ORDER BY p.valor DESC" )
```

The default files are `clientes.dbf` and `pedidos.dbf`. The function returns
an array of rows, each containing the selected values in order. It returns
NIL and sets `cError` on failure. The fourth optional argument, passed by
reference, receives `{ numberOfSeeks, numberOfScans, recordsVisited }`.

When the source argument is omitted or NIL, the current LETO connection
is used. Without an active connection, names resolve to local DBFCDX
files. Table names come from FROM and JOIN and receive the .dbf extension.

```harbour
leto_Connect( cAddress )
aResult := leto_SQLQuery( cSql )
```

To retrieve an error, use `leto_SQLQuery( cSql, NIL, @cError )`.
An explicit address beginning with `//` selects LETO, while a local
directory such as `"./data/"` selects DBFCDX. For exceptional filenames
or mixed sources, the second argument can also be a source map with
entries `{ "sql_name", "path", "RDD" }`.

The optional fifth argument supplies positional SQL parameters. The fourth
argument remains the statistics output, so existing calls keep their meaning.
Each `?` in a supported `WHERE` comparison consumes the next value from the parameter array;
supported scalar values include character, numeric, date, logical and
timestamp values. For example, date fields can be filtered with Harbour `Date`
values without converting them to strings:

```harbour
aRows := leto_SQLQuery( ;
   "SELECT id_venda, data_emissao, cliente, valor_total " + ;
   "FROM vendas " + ;
   "WHERE codigo = ? AND data_emissao >= ? AND data_emissao <= ? " + ;
   "ORDER BY data_emissao", ;
   NIL, @cError, @aStats, { cCod, dIni, dFim } )
```

Parameters are matched in order. A missing or unused parameter causes an SQL
error. Comparisons between a date field and a date parameter preserve the date
type in local evaluation and in remote LETO evaluation. A supported detail
SELECT on LETO evaluates its WHERE predicate, joins, projection and supported
`ORDER BY` on the server and returns only final projected rows. `INNER`,
`LEFT` and `RIGHT` joins with one field equality are supported when every
source uses the same LETO connection. A single `FULL JOIN` uses two server
passes and combines the projected results. Its detail rows are sorted in
the client when ORDER BY is present. Other supported joins and aggregates
use the server. Supported one-table aggregates and
aggregates over same-connection `INNER`, `LEFT`, `RIGHT` and `FULL JOIN`s also
run on the server. Remote joins work with both `No_Save_WA=1` and
`Share_Tables=1`/`No_Save_WA=0`; the server reattaches joined work areas before
resolving aliases. The caller
receives result rows, not copies of the source DBFs. Remote `ORDER BY`
currently accepts character, numeric, date and logical fields.

The default RDD for mapped sources is DBFCDX. With LETO, the server's
configured RDD and access rules apply. Local DBFCDX sources are evaluated in
the client. Supported detail SELECTs and aggregates inside the owning LETO
transaction run on the server. Pending updates are sent as a temporary query
overlay so filters, joins and aggregates can see them before commit. A single
LEFT, RIGHT or FULL JOIN between two tables also respects pending deletions.
RIGHT JOIN uses a reversed LEFT JOIN and FULL JOIN uses two passes. Their
detail results are ordered in the client when ORDER BY is present.
Chains of LEFT and INNER JOINs also run remotely with pending changes when
each join compares a field from the new table with one from an earlier table.
RIGHT or FULL JOIN may be the first join in such a chain. A later RIGHT or
FULL JOIN is supported inside and outside transactions when all preceding
joins are LEFT joins and
the outer join compares a field of the original table with the new table.
Subsequent joins may be LEFT or INNER joins.
Queries with pending appends, changes beyond field 64, or writes through a
separate handle use the Harbour executor where supported. SQL reads of tables
with pending inserts are rejected until commit. Other chains with a later
RIGHT or FULL JOIN use the Harbour executor.
With separate server work areas, SQL uses its own client handles even when
the caller already has the same DBF open.
Unsupported query shapes use the Harbour
executor. Use a simple CDX tag on the joined field for
indexed lookups. Conditional, unique
and custom tags are not used for join lookups. When no suitable tag is
available, the client builds a bounded lookup for scalar join keys. It falls
back to scans when the lookup exceeds 32,768 entries or its estimated 4 MiB
budget per source. These limits describe the Harbour executor fallback. Remote
LETO joins use the server's indexes and join execution.

Remote aggregate scans update group accumulators on the server, then finalize
the aggregate projection, `HAVING` and aggregate `ORDER BY` there as well.
The client receives only the final projected rows. When an older server does
not provide the finalizer, the client falls back to the returned group states.

Supported syntax includes SELECT field lists or *, FROM with aliases,
INNER JOIN / JOIN, LEFT [OUTER] JOIN, RIGHT JOIN and FULL JOIN with a single
field equality, WHERE comparisons or IS [NOT] NULL joined by AND or OR, and
ORDER BY with ASC or DESC. Remote outer joins return NIL for unmatched fields.
The optional SQL execution statistics array reports server-side aggregate
finalization in item 4 (`1` means the finalizer ran on the server).
String literals use single
quotes. Each query is limited to 100,000 result rows. Deleted records are
excluded. Queries do not provide a transactional snapshot.

### SQL aggregates

`leto_SQLQuery()` supports `COUNT(*)`, `COUNT(field)`, `SUM(field)`,
`AVG(field)`, `MIN(field)` and `MAX(field)`, with optional `GROUP BY`.
For example

```harbour
aRows := leto_SQLQuery( "SELECT category, SUM(qty) AS total " + ;
   "FROM stock GROUP BY category ORDER BY total DESC", NIL, @cError )
```

Use `ORDER BY` with a grouped field or a SELECT alias. Selected fields
outside an aggregate must appear in GROUP BY. SUM and AVG require numeric
fields. COUNT(field) ignores NIL, including unmatched LEFT JOIN fields.
An ungrouped empty input returns one row with zero counts and NIL for the
other aggregates. Empty grouped input returns no rows.

Supported single-table and same-connection `INNER`, `LEFT`, `RIGHT` and
`FULL JOIN` LETO aggregates run on the server. Other unsupported aggregate
query shapes run in the Harbour executor; groups are
limited to 100,000 and an estimated 64 MiB of group state. Numeric arithmetic
uses Harbour numeric semantics. `HAVING` supports comparisons on grouped
fields, aggregate values and SELECT aliases, combined with AND or OR.
Aggregate expressions and aggregate cursors are unsupported.

### Editable SQL cursors

`leto_SQLCursor()` opens a Harbour work area for a single-table SELECT.
It supports field lists, WHERE comparisons joined by AND, and ORDER BY.
The returned alias is selected on success. On failure it returns NIL and
sets the error argument. The optional fourth argument uses the same source
mapping as `leto_SQLQuery()`.

```harbour
cAlias := leto_SQLCursor( ;
   "SELECT CODIGO, QUANTIDADE FROM ESTOQUE WHERE QUANTIDADE < 10", ;
   "CUR", @cError )
IF cAlias != NIL
   IF ! Eof() .AND. RLock()
      FieldPut( FieldPos( "QUANTIDADE" ), 80 )
      // Alternatively, REPLACE QUANTIDADE WITH 80
      dbUnlock()
   ENDIF
   dbCloseArea()
ELSE
   ? cError
ENDIF
```

FieldPut and REPLACE write to the original DBF. Each write obtains a record
lock if one is not already held, compares the source record with the
opening snapshot under the lock, and commits the field change. A changed,
deleted or locked record is rejected with an RDD error. An explicit
RLock can retain the lock across several field writes. Close the cursor to
release its source area and locks. The cursor keeps its original membership
and ordering until reopened.

Harbour's `FieldPut( n, NIL )` does nothing. `hb_FieldPut( n, NIL )` forwards
NIL to the RDD. This DBF cursor rejects NIL with a datatype error because
it does not represent SQL NULL.

JOIN cursors are also supported. A plain JOIN is read-only. To stage
updates to source fields, add `FOR UPDATE` to the query:

```harbour
cAlias := leto_SQLCursor( ;
   "SELECT s.QTY, p.PRICE FROM STOCK s JOIN PRICES p ON s.ID = p.ITEM FOR UPDATE", ;
   "CUR", @cError )
IF cAlias != NIL
   FieldPut( FieldPos( "QTY" ), 80 )
   IF ! leto_SQLCursorCommit( @cError )
      ? cError
   ENDIF
   dbCloseArea()
ENDIF
```

JOIN edits are staged in the cursor. `leto_SQLCursorCommit(@cError)` locks
and validates the changed source records, then writes them in one LETO
transaction, or submits them to an existing caller-owned transaction.
`leto_SQLCursorRollback()` discards staged edits. Closing
the cursor also discards uncommitted edits. JOIN cursors do not support
RLock or dbCommit as a substitute for the explicit commit function.
If the connection fails during commit, the outcome may be unknown; close
and reopen the cursor to verify the data before retrying.

Writable JOINs require distinct tables on the same LETO connection and
server support for table identity. Local DBFCDX, mixed connections and
self-joins remain read-only. Select unique output names with `AS` when
necessary. A JOIN opened inside an active LETO transaction uses the
caller's connection and transaction. `leto_SQLCursorCommit(@cError)`
validates and submits its staged changes to that transaction. The caller
must still call `leto_CommitTransaction()` or `leto_Rollback()`.
A write failure after submission begins makes the transaction rollback-only.
Locks and retained source areas remain under the caller's transaction
until it ends. Close the cursor and reopen it after the transaction ends.
`leto_SQLCursorRollback()` discards only edits still staged in the cursor.
It cannot undo changes already submitted to the outer transaction.

The cursor excludes appends, deletes and file locks. Single-table cursors
cannot be opened inside an active LETO transaction. The cursor is local to
the opening thread and connection. The snapshot is limited to 100,000 rows
and an estimated 64 MiB of field data. It reads all source fields for
conflict detection, including memo fields. For large updates use SQLExec.

Build and test with `hbmk2 rddleto.hbp` and
`hbmk2 tests/test_sql_cursor.prg -Llib -lrddleto -lssl -lcrypto`.
Run the test in an empty temporary directory. The TLS integration test
can be run with `python3 tests/run_sql_cursor.py /path/to/letodb /path/to/test_sql_cursor`.

For independent-client lock validation, build
`tests/test_sql_join_lock.prg` with the same libraries and run
`python3 tests/run_sql_join_lock.py /path/to/letodb /path/to/test_sql_join_lock`.
The test uses a temporary TLS server and verifies that a locked record
prevents the entire JOIN update.

### SQL writes through LETO

With an active LETO connection, use `leto_SQLExec()` for INSERT, UPDATE
and DELETE. Values can be passed as positional parameters.

```harbour
n := leto_SQLExec( ;
   "UPDATE clientes SET CLIENTE = ? WHERE COD_CLIENT = ?", ;
   { "JOAO", "000001" }, @cError, @nAffected )
IF n == NIL
   ? cError
ENDIF
```

INSERT supports one VALUES list. UPDATE supports field assignments and
DELETE marks records as deleted. WHERE supports comparisons joined by AND.
Omitting WHERE updates or deletes all non-deleted records.

Outside an existing transaction, each write opens a shared writable LETO
area, starts a LETO transaction, locks records as needed and commits.
The returned value is the affected count, or NIL on error. A communication
failure during commit can leave the outcome unknown, in which case
nAffected is NIL. Verify the data before retrying.

SQL can also participate in a transaction on the current LETO connection:

```harbour
leto_BeginTransaction()
n := leto_SQLExec("UPDATE clientes SET CLIENTE = ? WHERE COD_CLIENT = ?", ;
                  { "JOAO", "000001" }, @cError, @nAffected)
IF n == NIL
   leto_Rollback(.F.)
ELSEIF ! leto_CommitTransaction(.F.)
   /* Check whether the transaction is still active before rolling back. */
   IF leto_ConnectionInTransaction()
      leto_Rollback(.F.)
   ENDIF
ENDIF
```

SQL retains its own work areas until commit or rollback. Statements must
run on the transaction's owning thread and current connection. A failure
after a write starts makes the transaction rollback-only. Commit then
returns false and the caller must roll back. Validation failures before
a write starts leave the transaction usable. Nested transactions and
savepoints are not supported.

LETO assigns record numbers for buffered appends at commit. SQL rejects
reads and updates of a table with pending SQL inserts until commit.
Separate LETO work areas have separate transaction buffers keyed by
server table handle. Changes made through an independently opened area
are not guaranteed to be visible to SQL before commit. Use SQL consistently
for a table within the transaction when read-your-writes is needed.
SQL writes require LETO. Local DBFCDX remains available for reads.
LETO transaction buffering does not by itself guarantee crash recovery
or isolation equivalent to a transactional SQL server.

### Optional SQLite support

Build the server with `hbmk2 letodb.hbp -env:LETO_SQLITE=yes` and SQLite 3.31
or later (headers and linker library). Rebuild the client with
`hbmk2 rddleto.hbp` to get the Harbour `leto_sqlt_*` API. Existing 3.00
clients can continue to use DBF tables.

SQLite is disabled in the default server build. Even in a SQLite-enabled
build, access requires at least one database alias in the server's
`letodb.ini`. Use a server-controlled absolute filename for each alias.

```ini
[SQLITE]
inventory = /srv/leto/sqlite/inventory.sqlite
```

Restart the server after changing the aliases. The names passed to
`leto_sqlt_create()` or `leto_sqlt_open()` are aliases, matched without
regard to case. `leto_sqlt_open()` accepts the default mode (0), read-only
(1), read/write (2), or read/write with creation (6). Creation requires
an existing parent directory and permission to write. When the server
requires data access rights, clients without write permission can only
open databases read-only. All authorized clients share the configured
alias list.

Check availability with `leto_sqlt_supported()` after connecting.
`leto_sqlt_select()` loads the first row and `leto_sqlt_nextrow()`
advances one row. Column indexes are 1-based. Close handles with
`leto_sqlt_close()`. The server also closes them at disconnect.
SQL cannot attach databases, use PRAGMA statements, access virtual tables,
or load extensions.
