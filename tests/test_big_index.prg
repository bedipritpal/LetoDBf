/*
 * INDEX ON for a table big enough to need a temporary file at the server, a
 * REINDEX, and temporary indexes, with CDX and NTX. The keys must come in the
 * right order and none may be missing.
 *
 *    hbmk2 test_big_index ../letodb.hbc
 *    test_big_index [ host:port/[dir/] ] [ records ]
 *
 * Give the server without a leading "//". The errorlevel is 1 for a failure.
 * On Linux the server must be started without TMPDIR, or with one outside of
 * its DataPath, to test that it finds a place for these files by itself.
 */

#include "dbinfo.ch"
#include "ord.ch"

REQUEST LETO

STATIC s_nFail := 0

PROCEDURE Main( cServer, cRecs )

   LOCAL nRecs := Val( hb_defaultValue( cRecs, "60000" ) )
   LOCAL cDriver, cTable, n

   cServer := "//" + hb_defaultValue( cServer, "127.0.0.1:2812/" )
   rddSetDefault( "LETO" )
   IF leto_Connect( cServer ) < 0
      ? "no connection to", cServer, leto_Connect_Err( .T. )
      ErrorLevel( 2 )
      RETURN
   ENDIF

   FOR EACH cDriver IN { "DBFCDX", "DBFNTX" }
      leto_DbDriver( cDriver )
      cTable := cServer + "big" + Lower( cDriver )
      dbCreate( cTable, { { "ID", "N", 10, 0 }, { "TXT", "C", 200, 0 } } )
      dbUseArea( .T.,, cTable, "BIG", .F. )
      FOR n := 1 TO nRecs
         dbAppend()
         BIG->ID := n
         BIG->TXT := KeyOf( n )
      NEXT

      Try( cDriver + " INDEX ON, big", nRecs, {|| ordCreate( cTable, "T1", "TXT", {|| FIELD->TXT } ) } )
      Try( cDriver + " REINDEX, big", nRecs, {|| ordListRebuild() } )
      dbCloseArea()

      dbUseArea( .T.,, cTable, "BIG", .T. )
      ordListClear()
      Try( cDriver + " temporary, big", nRecs, {|| TempIndex( cTable + "_t" ) } )
      dbCloseArea()
      dbDrop( cTable,, "LETO" )
   NEXT

   ? iif( s_nFail == 0, "PASS", "FAIL" )
   ?
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE TempIndex( cBag )

   INDEX ON FIELD->TXT TAG T2 TO ( cBag ) TEMPORARY

   RETURN

STATIC FUNCTION KeyOf( n )

   RETURN PadR( hb_ntos( ( n * 7919 ) % 1000003 ), 180, "x" ) + "end"

STATIC PROCEDURE Try( cWhat, nRecs, bCreate )

   LOCAL oErr, nKeys := 0, cLast := "", lOrder := .T.

   BEGIN SEQUENCE WITH {| oE | Break( oE ) }
      Eval( bCreate )
      dbGoTop()
      DO WHILE ! Eof()
         IF BIG->TXT < cLast .OR. ! RTrim( BIG->TXT ) == KeyOf( BIG->ID )
            lOrder := .F.
         ENDIF
         cLast := BIG->TXT
         nKeys++
         dbSkip()
      ENDDO
      IF ! dbSeek( KeyOf( Int( nRecs / 2 ) ) ) .OR. BIG->ID != Int( nRecs / 2 )
         lOrder := .F.
      ENDIF
   RECOVER USING oErr
      s_nFail++
      ? "FAIL:", cWhat, oErr:subSystem + "/" + hb_ntos( oErr:subCode ), oErr:description
      IF oErr:subCode == 1000  /* the server has closed the connection */
         ErrorLevel( 1 )
         QUIT
      ENDIF
      RETURN
   END SEQUENCE

   IF nKeys == nRecs .AND. lOrder .AND. ! Empty( ordSetFocus() )
      ? "ok:", cWhat
   ELSE
      s_nFail++
      ? "FAIL:", cWhat, "keys", nKeys, "of", nRecs, "order right:", lOrder, "active:", ordSetFocus()
   ENDIF

   RETURN
