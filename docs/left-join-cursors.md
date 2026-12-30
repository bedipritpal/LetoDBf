# Editable outer JOIN cursors

Use `leto_SQLCursor()` with `FOR UPDATE` on a LEFT, RIGHT or FULL JOIN to stage changes
to existing records on a single LETO connection.

```harbour
cAlias := leto_SQLCursor( ;
   "SELECT a.ID AS AID, a.QTY, b.PRICE FROM STOCK a " + ;
   "LEFT JOIN PRICES b ON a.ID = b.ITEM FOR UPDATE", "CUR", @cError )
IF cAlias != NIL
   FieldPut( FieldPos( "QTY" ), 25 )
   IF !leto_SQLCursorCommit( @cError )
      leto_SQLCursorRollback()
   ENDIF
   dbCloseArea()
ENDIF
```

A missing record on either side is exposed as NIL. Writes to that side are
rejected; the cursor does not insert a matching record. JOIN key fields
are protected for outer JOIN cursors. Change keys in the source table and
reopen the cursor to obtain a new result.

Changes are staged until `leto_SQLCursorCommit()`. The existing JOIN
commit path locks and checks the original images of modified records and
uses a LETO transaction. If the caller already owns a transaction, the
cursor submits changes to it and the caller must commit or roll it back.
The result is a snapshot of the join; concurrent inserts can change join
membership. Reopen the cursor when a fresh result is required.

Local DBFCDX JOIN cursors can also use `FOR UPDATE` with explicit managed
sources. Supply absolute paths to distinct DBFs in the same directory, up
to four tables.

```harbour
aSources := { ;
   { "STOCK", "/srv/data/stock.dbf", "DBFCDX_EXCLUSIVE" }, ;
   { "PRICES", "/srv/data/prices.dbf", "DBFCDX_EXCLUSIVE" } }
cAlias := leto_SQLCursor( ;
   "SELECT a.ID AS AID, a.QTY, b.PRICE FROM STOCK a " + ;
   "LEFT JOIN PRICES b ON a.ID = b.ITEM FOR UPDATE", "CUR", @cError, aSources )
```

The local cursor closes its source areas after taking the snapshot.
`leto_SQLCursorCommit()` reopens and locks the complete table set,
validates the original records and structures, and applies the changes
through the managed local recovery journal. Other open handles can prevent
exclusive access. A conflict leaves the staged changes in the cursor;
roll back and reopen it to obtain a fresh snapshot. Missing outer rows
and join keys remain protected. Ordinary local mappings without
`DBFCDX_EXCLUSIVE` remain read-only. RIGHT and FULL JOIN use the same
snapshot, locking and commit rules. Unmatched rows cannot create records
on the missing side.
