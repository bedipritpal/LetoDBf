# Local DBFCDX SQL writes

`leto_SQLExec()` supports a single local DBFCDX table per statement when
the caller explicitly selects `DBFCDX_EXCLUSIVE`. INSERT, UPDATE and DELETE
use the same SQL syntax and positional parameters as LETO writes.

```harbour
n := leto_SQLExec( ;
   "UPDATE ITEMS SET QTY = ? WHERE ID = ?", { 42, 1 }, @cError, @nAffected, ;
   { "ITEMS", "/data/items.dbf", "DBFCDX_EXCLUSIVE" } )
IF n == NIL
   ? cError
ENDIF
```

Without the fifth argument, SQL writes continue to use the current LETO
connection. Local statements do not enlist in LETO transactions. The return
value is the affected count or NIL on failure.

## Atomic local SQL batches

`leto_SQLExecLocalBatch()` executes a declared set of INSERT, UPDATE and
DELETE statements against one to four local DBFCDX or DBFNTX tables in one directory.
The entire batch commits or rolls back together. The return value is an array
of affected counts, or NIL with an error. For example

```harbour
aResult := leto_SQLExecLocalBatch( ;
   { { "UPDATE ITEMS SET QTY = ? WHERE ID = ?", { 42, 1 }, "ITEMS" }, ;
     { "INSERT INTO AUDIT (ID) VALUES (?)", { 1 }, "AUDIT" } }, ;
   { { "ITEMS", "/data/items.dbf" }, { "AUDIT", "/data/audit.dbf" } }, ;
   @cError, @aAffected )
```

All tables are declared and locked before the first statement. The batch
accepts an optional third mapping element, `"DBFCDX_EXCLUSIVE"` or
`"DBFNTX_EXCLUSIVE"`, for each table. Omitting it selects DBFCDX.
CDX and NTX tables may be mixed in the same batch. NTX batches open the
same-name NTX index when present. A fourth mapping element can list
additional NTX paths as in single-table writes. At most four additional
indexes may be registered across the entire batch.

```harbour
{ "ITEMS", "/data/items.dbf", "DBFNTX_EXCLUSIVE", { "/data/by_qty.ntx" } }
```

List each additional index once, under its owning table. All paths must
be in the managed directory. Same-name indexes are opened automatically.

The batch
uses a full snapshot by default. Setting `LETO_LOCAL_INCREMENTAL=1`
enables a shared incremental undo journal for all enlisted tables.
Structural CDX, same-name and declared NTX, and memo companions are included. The managed-directory contract
applies to every table. Nested batches and cross-directory batches
are currently unsupported. An uncertain commit or failed recovery requires
recovery before further access.

## Transactions across SQL calls

Use `leto_SQLLocalBegin()`, `leto_SQLLocalCommit()` and
`leto_SQLLocalRollback()` to keep a managed transaction open across calls.
Declare one to four tables in the same directory before beginning. All
tables remain locked until commit or rollback. The transaction belongs to
the calling thread. Always finish it on that thread, including on errors.

```harbour
aTables := { { "ITEMS", "/data/items.dbf" }, { "AUDIT", "/data/audit.dbf" } }
lActive := leto_SQLLocalBegin( aTables, @cError )
IF lActive
   BEGIN SEQUENCE
      nCount := leto_SQLExec( "UPDATE ITEMS SET QTY = ? WHERE ID = ?", ;
         { 42, 1 }, @cError, NIL, { "ITEMS", "/data/items.dbf", "DBFCDX_EXCLUSIVE" } )
      IF nCount == NIL
         Break()
      ENDIF
      nCount := leto_SQLExec( "INSERT INTO AUDIT (ID) VALUES (?)", ;
         { 1 }, @cError, NIL, { "AUDIT", "/data/audit.dbf", "DBFCDX_EXCLUSIVE" } )
      IF nCount == NIL
         Break()
      ENDIF
      lActive := .F.
      lCommitted := leto_SQLLocalCommit( @cError )
   ALWAYS
      IF lActive
         leto_SQLLocalRollback( @cError )
      ENDIF
   END SEQUENCE
ENDIF
```

Queries through `leto_SQLQuery()` can read the current changes. Supply
explicit mappings for the enlisted sources, using the same paths and
`DBFCDX` or `DBFNTX` driver names. A failed SQL statement marks the
transaction rollback-only. Commit then rolls it back and returns false.
Nested transactions, self joins and SQL cursors inside the local transaction
are unsupported. The batch API uses the same transaction mechanism.

The bounded multi-table comparison in `internal-test-results.md` favored
incremental journaling for small updates to large synthetic tables. Retain
the snapshot default until representative workloads justify a change.
An anonymized comparison on private copies also favored incremental writes
for single-row updates. A bounded bulk test in `internal-test-results.md`
used less journal space with incremental mode but took longer on Linux.
The snapshot remains the default.

Run `python3 tests/run_sql_local_batch.py` on Linux or
`tests/Executar-SQLLocalBatch-Windows.ps1` with Zig on Windows after building
the RDD. The tests cover commit, rollback after a failed statement and
interrupted recovery across two DBFs.

## Ownership and recovery

Use a dedicated local directory. All processes accessing its files must
participate in the managed protocol. Do not mix direct DBF writers, other
applications, or a running LetoDBf server with managed local SQL access.
The directory lock coordinates cooperating processes, while the DBFCDX
file lock also excludes ordinary RDD writers that honor Harbour locks.
Unmanaged readers can observe intermediate changes and are outside the
guarantee.

Each write holds the directory lock, takes a DBFCDX file lock, and publishes
a checksummed undo journal for the DBF and its same-name CDX and memo files
before changing data. The files are flushed before the commit decision.
On an error, the journal restores the original files. On interruption,
the next managed access performs recovery before opening a work area.
A damaged journal or unavailable lock causes access to fail. An uncertain
commit or failed recovery must be investigated before continuing.

Use the read guard for queries or direct DBFCDX reads in the managed directory.
It also runs pending recovery. Close all work areas before ending the guard,
including on error, and end it on the same thread that started it.

```harbour
cFile := leto_LocalSQLReadBegin( "/data/items.dbf", @cError )
IF cFile != NIL
   BEGIN SEQUENCE
      aRows := leto_SQLQuery( "SELECT ID, QTY FROM ITEMS", ;
         { { "ITEMS", cFile, "DBFCDX" } }, @cError )
   ALWAYS
      leto_LocalSQLReadEnd( @cError )
   END SEQUENCE
ENDIF
```

The guard serializes managed access to the directory, including readers.
Lock acquisition is nonblocking. Retry only after the other access ends.
The implementation supports regular DBF files on local Linux filesystems
and fixed NTFS volumes on Windows. Network shares, hard-linked files,
reparse-point files and unsupported platforms are rejected. The journal
covers structural CDX and same-name FPT, DBT and SMT companions. Independently
named indexes are unsupported. Durability depends on the filesystem honoring
flush and rename requests. A full snapshot is made per statement, so cost
grows with the size of the table and its companions.

## Optional incremental journal

Set `LETO_LOCAL_INCREMENTAL=1` in the application environment to opt in on
Linux or Windows with a managed local NTFS directory.
The default remains the full-file snapshot. The option applies only to
managed single-table SQL writes using `DBFCDX_EXCLUSIVE` or `DBFNTX_EXCLUSIVE`. LETO server traffic and
ordinary DBFCDX work areas are unchanged.

The incremental path requires existing companion files. It rejects
unsupported file creation, truncating opens and unrecognized companions before
writing. The journal records modified 4 KiB blocks and original file sizes.
Recovery runs under the managed directory gate even if the option is later
unset. Keep all writers within the managed protocol.

Validate Windows with `tests/Executar-SQLIncremental-Windows.ps1` using
PowerShell and the Zig Harbour toolchain. Linux validation uses
`python3 tests/run_sql_incremental.py` after building the RDD.
The journal and managed directory must remain protected by the operating
system's permissions.
See [incremental-journal-plan.md](incremental-journal-plan.md).

## Local DBFNTX

Managed SQL writes also accept `{"ITEMS", "/data/items.dbf", "DBFNTX_EXCLUSIVE"}`
as the fifth argument to `leto_SQLExec()`. The same directory ownership,
locking and recovery rules apply. The same-name NTX, such as `items.ntx`,
is opened automatically when present. Pass a fourth element containing up
to four additional existing NTX paths in the same directory.

```harbour
{ "ITEMS", "/data/items.dbf", "DBFNTX_EXCLUSIVE", ;
  { "/data/by_qty.ntx", "/data/by_name.ntx" } }
```

Exclude the automatically opened same-name index from the list. Duplicate
paths, missing files and paths outside the managed directory are rejected.
The caller must list all additional indexes used by the table.
Snapshot remains the default, and
`LETO_LOCAL_INCREMENTAL=1` also enables incremental journaling for this mode.

Use `python3 tests/run_sql_local_ntx.py` on Linux or
`tests/Executar-SQLLocalNTX-Windows.ps1` with Zig on Windows after building
the RDD. The tests cover indexed writes, memo data and interrupted recovery
with both journal modes.

## Validation

After building `rddleto.hbp`, run `python tests/run_sql_local_write.py`.
The disposable test covers SQL writes, rollback after a value error,
recovery after an interrupted write, memo and index verification, and
cross-process locking. The server recovery journal is documented in
[transaction-recovery-design.md](transaction-recovery-design.md).

The earlier Linux lock-retention experiment showed that closing another
descriptor in the lock-owning process can release POSIX record and file
locks. Local journal snapshots therefore run in a child process on Linux.
The experiment can be repeated with
`python3 tests/run_local_dbf_lock_retention.py`.
