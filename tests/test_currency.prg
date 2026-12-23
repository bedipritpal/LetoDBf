/*
 * Currency fields ( type Y ), one source for all drivers.
 *    hbmk2 test_currency.prg                                 DBFCDX only
 *    hbmk2 test_currency.prg -DUSE_LETO -L<lib> -lrddleto    DBFCDX and LETO
 *
 * usage: test_currency <cDriver> <cPath>
 *    test_currency DBFCDX /tmp/
 *    test_currency LETO 127.0.0.1:2812/
 * Needs Harbour 2026-12-22 06:51 UTC+0100 or newer, for LETO also at the server.
 * ErrorLevel is 0 if all is fine, else 1.
 */

#include "dbinfo.ch"

REQUEST DBFCDX
#ifdef USE_LETO
REQUEST LETO
#endif

STATIC s_nFailed := 0

PROCEDURE Main( cDriver, cPath )

   LOCAL nType

   IF Empty( cDriver ) .OR. Empty( cPath )
      ? "usage: test_currency <cDriver> <cPath>"
      ?
      RETURN
   ENDIF
   IF At( ":", cPath ) > 2  /* server:port, no drive letter */
      cPath := "//" + cPath
   ENDIF
   cDriver := Upper( cDriver )

   FOR EACH nType IN { DB_DBF_STD, DB_DBF_VFP }
      TestType( cDriver, cPath + "t_curr", nType )
   NEXT

   ? iif( s_nFailed == 0, "all fine", hb_ntos( s_nFailed ) + " failed" )
   ?
   ErrorLevel( iif( s_nFailed == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE TestType( cDriver, cFile, nType )

   LOCAL aValues := { 12.34, 98765.4321, -98765.4321, 1.23456, 0, 7, 2147483648 }
   LOCAL nValue

   ? "table type", iif( nType == DB_DBF_VFP, "VFP", "DBF" )
   rddInfo( RDDI_TABLETYPE, nType, cDriver )
   dbCreate( cFile, { { "CUR", "Y", 8, 4 } }, cDriver, .T., "CURR" )
   dbAppend()
   Check( "assigned after dbCreate()", Assign( 12.34 ), 12.34 )
   dbCloseArea()

   dbUseArea( .T., cDriver, cFile, "CURR", .T. )
   FOR EACH nValue IN aValues
      dbAppend()
      Check( "assigned", Assign( nValue ), Round( nValue, 4 ) )
      dbUnlock()
   NEXT
   dbCloseArea()

   dbUseArea( .T., cDriver, cFile, "CURR", .F. )
   dbGoto( 1 )
   Check( "read again", FieldGet( 1 ), 12.34 )
   FOR EACH nValue IN aValues
      dbSkip()
      Check( "read again", FieldGet( 1 ), Round( nValue, 4 ) )
   NEXT
   dbCloseArea()
   dbDrop( cFile, , cDriver )

   RETURN

STATIC FUNCTION Assign( nValue )

   LOCAL oErr, xResult

   BEGIN SEQUENCE WITH {| e | Break( e ) }
      FieldPut( 1, nValue )
      dbCommit()
      xResult := FieldGet( 1 )
   RECOVER USING oErr
      xResult := "error " + hb_ntos( oErr:subCode )
   END SEQUENCE

   RETURN xResult

STATIC PROCEDURE Check( cWhat, xValue, nExpected )

   IF ! HB_ISNUMERIC( xValue ) .OR. !( Str( xValue, 20, 4 ) == Str( nExpected, 20, 4 ) )
      s_nFailed++
      ? "  FAILED", cWhat, "expected", hb_ntos( nExpected ), "got", hb_ValToExp( xValue )
   ENDIF

   RETURN
