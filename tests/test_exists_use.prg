/*
 * IF dbExists( t ) ; USE t : with LETOF_EXISTSUSE() both need one request.
 * Checks that the table is never open longer than the application asked for,
 * and that NetErr() and errors come at the same place as without it.
 *
 * usage: test_exists_use <server:port>
 * Set LETO_OPEN_BAG=0 and/ or LETO_BOTTOM_PREFETCH=0 to test it without them.
 * Tables t_exuse1.dbf and t_exuse2.dbf are created in the DataPath, and
 * deleted at the end.
 */

#include "dbinfo.ch"

REQUEST LETO

#define T1  "t_exuse1"
#define T2  "t_exuse2"

STATIC s_nFail := 0
STATIC s_cAddr

PROCEDURE Main( cAddr, cMode )

   LOCAL n

   s_cAddr := hb_defaultValue( cAddr, "127.0.0.1:2812" )
   rddSetDefault( "LETO" )
   SET AUTOPEN OFF
   SET EXCLUSIVE OFF
   IF leto_Connect( "//" + s_cAddr + "/" ) == -1
      ? "no connection to", s_cAddr
      ErrorLevel( 3 )
      RETURN
   ENDIF

   IF cMode != NIL  /* another program: can it open the table exclusive ? */
      dbUseArea( .T.,, cMode + ".dbf", "OTHER", .F. )
      ErrorLevel( iif( NetErr(), 1, 2 ) )
      RETURN
   ENDIF

   NewTable( T1 )
   NewTable( T2 )

   Check( "switch is off by default", ! LETOF_EXISTSUSE( .T. ) .OR. ! Empty( GetEnv( "LETO_EXISTS_USE" ) ) )
   Check( "switch is on now", LETOF_EXISTSUSE() )

   /* learn, then use it */
   FOR n := 1 TO 3
      Check( "exists " + hb_ntos( n ), dbExists( T1 + ".dbf" ) )
      USE ( T1 + ".dbf" ) ALIAS ONE NEW SHARED
      Check( "opened " + hb_ntos( n ), ! NetErr() .AND. Alias() == "ONE" .AND. RecNo() == 1 .AND. LastRec() == 5 )
      Check( "open for others too " + hb_ntos( n ), ! OtherExclusive( T1 ) )
      dbCloseArea()
      Check( "closed " + hb_ntos( n ), OtherExclusive( T1 ) )
   NEXT

   /* no USE follows: closed with the next request */
   dbExists( T1 + ".dbf" )
   Check( "check without USE keeps it until the next request", ! OtherExclusive( T1 ) )
   dbExists( T2 + ".dbf" )
   Check( "check without USE, next request closes it", OtherExclusive( T1 ) )
   dbExists( T1 + ".dbf" )
   Check( "not opened again after that", OtherExclusive( T1 ) )

   /* another USE than expected */
   Learn()
   dbExists( T1 + ".dbf" )
   USE ( T1 + ".dbf" ) ALIAS ONE NEW EXCLUSIVE
   Check( "exclusive after the check", ! NetErr() .AND. ! dbInfo( DBI_SHARED ) )
   dbCloseArea()

   Learn()
   dbExists( T1 + ".dbf" )
   USE ( T1 + ".dbf" ) ALIAS TWO NEW SHARED
   Check( "other alias", Alias() == "TWO" .AND. LastRec() == 5 )
   dbCloseArea()
   Check( "other alias, closed", OtherExclusive( T1 ) )

   /* the application tells the alias */
   Learn()
   LETOF_EXISTSUSE( .T., "TWO" )
   dbExists( T1 + ".dbf" )
   LETOF_EXISTSUSE( .F. )
   USE ( T1 + ".dbf" ) ALIAS TWO NEW SHARED
   Check( "alias told", Alias() == "TWO" .AND. LastRec() == 5 )
   dbCloseArea()
   Check( "alias told, closed", OtherExclusive( T1 ) )

   Learn()
   LETOF_EXISTSUSE( .T., "TWO" )
   dbExists( T1 + ".dbf" )
   LETOF_EXISTSUSE( .F. )
   USE ( T1 + ".dbf" ) ALIAS THREE NEW SHARED
   Check( "wrong alias told", Alias() == "THREE" .AND. LastRec() == 5 )
   dbCloseArea()
   Check( "wrong alias told, closed", OtherExclusive( T1 ) )

   Learn()
   dbExists( T1 + ".dbf" )
   USE ( T1 + ".dbf" ) ALIAS ONE NEW SHARED READONLY
   Check( "readonly", dbInfo( DBI_ISREADONLY ) )
   dbCloseArea()

   Learn()
   dbExists( T1 + ".dbf" )
   USE ( T2 + ".dbf" ) ALIAS ONE NEW SHARED
   Check( "other table", LastRec() == 5 .AND. FIELD->NAME == T2 )
   dbCloseArea()
   Check( "other table, both closed", OtherExclusive( T1 ) .AND. OtherExclusive( T2 ) )

   /* SET DELETED changes between: the first record is another */
   Learn()
   dbExists( T1 + ".dbf" )
   SET DELETED ON
   USE ( T1 + ".dbf" ) ALIAS ONE NEW SHARED
   Check( "SET DELETED ON", RecNo() == 2 )
   dbCloseArea()
   SET DELETED OFF

   /* too old */
   Learn()
   dbExists( T1 + ".dbf" )
   hb_idleSleep( 1.2 )
   USE ( T1 + ".dbf" ) ALIAS ONE NEW SHARED
   Check( "after more than 1 second", ! NetErr() .AND. LastRec() == 5 )
   dbCloseArea()
   Check( "after more than 1 second, closed", OtherExclusive( T1 ) )

   /* delete it after the check */
   Learn()
   dbExists( T1 + ".dbf" )
   Check( "dbDrop() after the check", dbDrop( T1 + ".dbf" ) )
   Check( "it is gone", ! dbExists( T1 + ".dbf" ) )
   NewTable( T1 )

   /* several areas, the number changes between */
   Learn()
   USE ( T2 + ".dbf" ) ALIAS TWO NEW SHARED
   dbExists( T1 + ".dbf" )
   dbSelectArea( 20 )
   USE ( T1 + ".dbf" ) ALIAS ONE SHARED
   Check( "other workarea number", Select() == 20 .AND. FIELD->NAME == T1 .AND. TWO->NAME == T2 )
   USE ( T2 + ".dbf" ) ALIAS THREE NEW SHARED
   ONE->( dbGoto( 3 ) )
   TWO->( dbGoto( 4 ) )
   Check( "each area its own record", ONE->ID == 3 .AND. TWO->ID == 4 .AND. THREE->ID == 1 )
   dbCloseAll()

   Learn()
   dbExists( T1 + ".dbf" )
   leto_Disconnect()
   leto_Connect( "//" + s_cAddr + "/" )
   Check( "closed with the connection", OtherExclusive( T1 ) )

   dbDrop( T1 + ".dbf" )
   dbDrop( T2 + ".dbf" )
   ? iif( s_nFail == 0, "all passed", hb_ntos( s_nFail ) + " FAILED" )
   ?
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )

   RETURN

/* more often than a USE was expected in vain before, else dbExists() does not open the table */
STATIC PROCEDURE Learn()

   LOCAL n

   LETOF_EXISTSUSE( .T. )
   FOR n := 1 TO 20
      dbExists( T1 + ".dbf" )
      USE ( T1 + ".dbf" ) ALIAS ONE NEW SHARED
      dbCloseArea()
   NEXT

   RETURN

STATIC FUNCTION OtherExclusive( cTable )
   RETURN hb_processRun( '"' + hb_ProgName() + '" ' + s_cAddr + " " + cTable ) == 2

STATIC PROCEDURE NewTable( cTable )

   LOCAL n

   dbCreate( cTable, { { "ID", "N", 5, 0 }, { "NAME", "C", Len( cTable ), 0 } } )
   dbUseArea( .T.,, cTable, "MAKE", .F. )
   FOR n := 1 TO 5
      dbAppend()
      FIELD->ID := n
      FIELD->NAME := cTable
      IF n == 1
         dbDelete()
      ENDIF
   NEXT
   dbCloseArea()

   RETURN

STATIC PROCEDURE Check( cWhat, lOk )

   ? iif( lOk, "ok    ", "FAILED" ), cWhat
   IF ! lOk
      s_nFail++
   ENDIF

   RETURN
