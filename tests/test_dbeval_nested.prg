/* Run in an empty temporary directory. LETO requires a disposable server.
 * Usage: test_dbeval_nested DBFCDX
 *        test_dbeval_nested LETO //127.0.0.1:12822/
 */
#include "dbinfo.ch"
ANNOUNCE HB_GTSYS
REQUEST HB_GT_STD_DEFAULT
REQUEST LETO
REQUEST DBFCDX

PROCEDURE Main()
   LOCAL cDriver := hb_ArgV( 1 ), cServer := hb_ArgV( 2 )
   LOCAL cA, cB, n, nErrors := 0
   IF cDriver == "LETO"
      IF Empty( cServer ) .OR. leto_Connect( cServer ) < 0
         ? "Connection failed"
         ErrorLevel( 2 )
         RETURN
      ENDIF
      rddInfo( RDDI_AUTOLOCK, .T., "LETO" )
      cA := cServer + "nested_a.dbf"
      cB := cServer + "nested_b.dbf"
   ELSEIF cDriver == "DBFCDX"
      cA := "nested_a.dbf"
      cB := "nested_b.dbf"
   ELSE
      ? "Use: DBFCDX | LETO server"
      ErrorLevel( 2 )
      RETURN
   ENDIF

   dbCreate( cA, { { "ID", "N", 6, 0 }, { "AMOUNT", "N", 12, 2 } }, cDriver )
   dbCreate( cB, { { "ID", "N", 6, 0 }, { "AMOUNT", "N", 12, 2 } }, cDriver )
   USE ( cA ) ALIAS aaa NEW SHARED VIA ( cDriver )
   FOR n := 1 TO 4
      aaa->( dbAppend() )
      aaa->id := n
      aaa->amount := n * 10
   NEXT
   aaa->( dbCommit() )
   aaa->( dbUnlock() )
   USE ( cB ) ALIAS bbb NEW SHARED VIA ( cDriver )
   FOR n := 1 TO 3
      bbb->( dbAppend() )
      bbb->id := n
      bbb->amount := 0
   NEXT
   bbb->( dbCommit() )
   bbb->( dbUnlock() )

   BEGIN SEQUENCE WITH {|e| Break( e ) }
      aaa->( dbEval( {|| Outer() } ) )
   RECOVER
      nErrors++
   END SEQUENCE
   aaa->( dbGoTop() )
   FOR n := 1 TO 4
      IF aaa->( Eof() ) .OR. aaa->amount != n * 10 + 1
         nErrors++
      ENDIF
      aaa->( dbSkip() )
   NEXT
   bbb->( dbGoTop() )
   IF bbb->( Eof() ) .OR. bbb->amount != 104
      nErrors++
   ENDIF
   ? cDriver, "errors", nErrors
   dbCloseAll()
   IF cDriver == "LETO"
      leto_Disconnect()
   ENDIF
   ErrorLevel( iif( nErrors == 0, 0, 1 ) )
RETURN

STATIC FUNCTION Outer()
   LOCAL nRec := aaa->( RecNo() )
   IF ! aaa->( dbRLock() )
      Break( "A lock" )
   ENDIF
   aaa->amount += 1
   bbb->( dbEval( {|| Inner() }, {|| bbb->id == 1 } ) )
   aaa->( dbGoto( nRec ) )
RETURN .T.

STATIC FUNCTION Inner()
   IF ! bbb->( dbRLock() )
      Break( "B lock" )
   ENDIF
   bbb->amount += aaa->amount
RETURN .T.
