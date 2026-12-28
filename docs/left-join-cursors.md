# Editable LEFT JOIN cursors

Use `leto_SQLCursor()` with `FOR UPDATE` on a LEFT JOIN to stage changes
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

A missing right-side record is exposed as NIL. Writes to that side are
rejected; the cursor does not insert a matching record. JOIN key fields
are protected for LEFT JOIN cursors. Change keys in the source table and
reopen the cursor to obtain a new result.

Changes are staged until `leto_SQLCursorCommit()`. The existing JOIN
commit path locks and checks the original images of modified records and
uses a LETO transaction. If the caller already owns a transaction, the
cursor submits changes to it and the caller must commit or roll it back.
The result is a snapshot of the join; concurrent inserts can change join
membership. Reopen the cursor when a fresh result is required.

Local DBFCDX cursors remain read-only for JOINs. RIGHT and FULL JOIN cursors
are not supported. Use `leto_SQLQuery()` for those result sets.
