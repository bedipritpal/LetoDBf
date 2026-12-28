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
connection. Local statements do not enlist in LETO transactions or span
multiple tables. The return value is the affected count or NIL on failure.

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

## Optional incremental journal on Linux

Set `LETO_LOCAL_INCREMENTAL=1` in the application environment to opt in.
The default remains the full-file snapshot. The option applies only to
managed local SQL writes using `DBFCDX_EXCLUSIVE`. LETO server traffic and
ordinary DBFCDX work areas are unchanged.

The incremental path requires existing, same-name companion files. It rejects
unsupported file creation, truncating opens and unrecognized companions before
writing. The journal records modified 4 KiB blocks and original file sizes.
Recovery runs under the managed directory gate even if the option is later
unset. Keep all writers within the managed protocol.

Windows currently uses the snapshot path. Setting the option on Windows
returns an error until incremental support is implemented and validated there.
See [incremental-journal-plan.md](incremental-journal-plan.md).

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
