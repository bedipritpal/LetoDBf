/*
 * Opening tables with their index bags, one source for all drivers.
 * Plain Harbour: no function of a certain driver is called, only the REQUEST
 * of the driver depends on what is linked:
 *    hbmk2 test_open.prg                                 DBFCDX only
 *    hbmk2 test_open.prg -DUSE_LETO -L<lib> -lrddleto    DBFCDX and LETO
 *
 * usage: test_open <cDriver> <cPath> [ <nTables> [ <nRounds> ] ]
 *    test_open DBFCDX c:\temp\
 *    test_open LETO 127.0.0.1:2812/temp/
 * For LETO the server needs EnableAnyExt = 1 in letodb.ini, as the bags here
 * have the extension .z01; else ordCreate() fails with error 1021.
 * <cPath> is an existing directory. A server is given without the leading "//",
 * as Harbour keeps command line parameters that begin with it for itself.
 * Tables t_open*.dbf are created there, and
 * deleted at the end. The lines that begin with "=" must be the same for all
 * drivers, and for LETO with and without Open_Bag = 1 and Bottom_Prefetch = 1 in
 * letodb.ini, or these switches of the client:
 *    set LETO_OPEN_BAG=1
 *    set LETO_BOTTOM_PREFETCH=1
 */

#include "dbinfo.ch"

REQUEST DBFCDX
#ifdef USE_LETO
REQUEST LETO
#endif

#define BAG_EXT  ".z01"

PROCEDURE Main( cDriver, cPath, cTables, cRounds )

   LOCAL nTables, nRounds, nRound, nTable, nTime, nAll := 0, aLine

   IF Empty( cDriver ) .OR. Empty( cPath )
      ? "usage: test_open <cDriver> <cPath> [ <nTables> [ <nRounds> ] ]"
      ?
      RETURN
   ENDIF
   nTables := iif( Empty( cTables ), 10, Val( cTables ) )
   nRounds := iif( Empty( cRounds ), 3, Val( cRounds ) )

   IF At( ":", cPath ) > 2  /* server:port, no drive letter */
      cPath := "//" + cPath
   ENDIF

   rddSetDefault( Upper( cDriver ) )
   SET AUTOPEN OFF
   SET EXCLUSIVE OFF
   SET DELETED ON

   ? "Driver:", rddSetDefault(), " tables:", hb_ntos( nTables ), " rounds:", hb_ntos( nRounds )
   ? "Switches:", "OPEN_BAG", Switch( "LETO_OPEN_BAG" ), ;
      "BOTTOM_PREFETCH", Switch( "LETO_BOTTOM_PREFETCH" )
   ? "Creating the tables .."
   FOR nTable := 1 TO nTables + 1
      CreateTable( FileName( cPath, nTable ), nTable, nTable <= nTables )
   NEXT

   FOR nRound := 1 TO nRounds
      aLine := {}
      ? "Begin round", hb_ntos( nRound )
      nTime := hb_MilliSeconds()
      FOR nTable := 1 TO nTables
         AAdd( aLine, OpenTable( FileName( cPath, nTable ), "T" + hb_ntos( nTable ) ) )
      NEXT
      nTime := hb_MilliSeconds() - nTime
      nAll += nTime
      ? "End round", hb_ntos( nRound ), " time:", hb_ntos( nTime ), "ms, per table:", hb_ntos( Round( nTime / nTables, 1 ) ), "ms"
      /* one without index bag */
      AAdd( aLine, OpenTable( FileName( cPath, nTables + 1 ), "NOBAG" ) )
      IF nRound == 1
         AEval( aLine, {| cLine | QOut( cLine ) } )
      ENDIF
      dbCloseAll()
   NEXT
   ? "All rounds:", hb_ntos( nAll ), "ms, per table:", hb_ntos( Round( nAll / nTables / nRounds, 1 ) ), "ms"

   FOR nTable := 1 TO nTables + 1
      IF nTable <= nTables
         dbDrop( FileName( cPath, nTable ) + ".dbf", FileName( cPath, nTable ) + BAG_EXT )  /* bag only */
      ENDIF
      dbDrop( FileName( cPath, nTable ) + ".dbf" )
   NEXT
   ?

   RETURN

/* the way an application opens a table with SET AUTOPEN OFF */
STATIC FUNCTION OpenTable( cFile, cAlias )

   LOCAL cLine := "= " + PadR( cAlias, 6 )

   IF ! dbExists( cFile + ".dbf" )
      RETURN cLine + " table is missing"
   ENDIF
   dbUseArea( .T.,, cFile + ".dbf", cAlias, .T. )
   IF NetErr()
      RETURN cLine + " not opened"
   ENDIF
   cLine += " USE: rec " + hb_ntos( RecNo() ) + " order " + hb_ntos( IndexOrd() ) + " of " + hb_ntos( ordCount() )

   IF dbExists( cFile + BAG_EXT )
      ordListAdd( cFile + BAG_EXT )
      ordListClear()
      ordListClear()
      ordListAdd( cFile + BAG_EXT )
      SET ORDER TO 1
      cLine += ", top " + hb_ntos( RecNo() ) + " " + ordSetFocus()
   ELSE
      cLine += ", no bag"
   ENDIF
   dbGoBottom()

   RETURN cLine + ", bottom " + hb_ntos( RecNo() ) + " key " + RTrim( FIELD->CODE ) + ;
      " order " + hb_ntos( IndexOrd() ) + " of " + hb_ntos( ordCount() ) + ;
      iif( Bof(), " bof", "" ) + iif( Eof(), " eof", "" )

STATIC PROCEDURE CreateTable( cFile, nTable, lBag )

   LOCAL n

   dbCreate( cFile + ".dbf", { { "CODE", "C", 8, 0 }, { "NAME", "C", 30, 0 }, { "AMOUNT", "N", 12, 2 } } )
   dbUseArea( .T.,, cFile + ".dbf", "NEWTABLE", .F. )
   FOR n := 1 TO 12
      dbAppend()
      FIELD->CODE   := StrZero( ( n * 7 + nTable ) % 13, 4 )
      FIELD->NAME   := "Name " + StrZero( ( n * 5 ) % 13, 4 )
      FIELD->AMOUNT := n * nTable
      IF n % 5 == nTable % 5 .OR. n == 1
         dbDelete()
      ENDIF
   NEXT
   IF lBag
      ordCreate( cFile + BAG_EXT, "CODE", "CODE", {|| FIELD->CODE } )
      ordCreate( cFile + BAG_EXT, "NAME", "NAME", {|| FIELD->NAME } )
   ENDIF
   dbCloseArea()

   RETURN

STATIC FUNCTION FileName( cPath, nTable )
   RETURN cPath + "t_open" + hb_ntos( nTable )

STATIC FUNCTION Switch( cName )
   RETURN iif( Empty( GetEnv( cName ) ), "off", GetEnv( cName ) )
