

                              __         __        ____  ____  __
                             / /   ___  / /_____  / __ \/ __ )/ _|
                            / /   / _ \/ __/ __ \/ / / / __  | |_
                           / /___/  __/ /_/ /_/ / /_/ / /_/ /|  _|
                          /_____/\___/\__/\____/_____/_____/ |_|


### Welcome to LetoDBf

### Linux temporary files

With Linux Landlock, set the server's `TMPDIR` to a private, writable
directory inside `DataPath`. For a systemd service, add a drop-in such as:

```ini
[Service]
Environment=TMPDIR=/srv/letodb/data/.letodb-tmp
```

Create the directory with mode 0700 and ownership of the service user,
replace the example path with your actual DataPath, then reload and restart
the service. Otherwise temporary indexes in /tmp may fail with LETO/1006
(DOS error 5). See section 7.6 of [Readme.txt](Readme.txt) for details.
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

The default RDD for mapped sources is DBFCDX. With LETO, the server's
configured RDD and access rules apply. SQL execution takes place in the
client, so scans can generate network traffic. Use a simple CDX tag on the
joined field for indexed lookups. Conditional, unique and custom tags are
not used for join lookups.

Supported syntax includes SELECT field lists or *, FROM with aliases,
INNER JOIN / JOIN with a single field equality, WHERE with comparisons
joined by AND, and ORDER BY with ASC or DESC. String literals use single
quotes. Each query is limited to 100,000 result rows. Deleted records are
excluded. Queries do not provide a transactional snapshot. SQL functions,
aggregation, OR and outer joins are not yet supported.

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
