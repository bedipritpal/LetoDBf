/* Read-only regression. Pass host:port and an existing DBF name.
 * The server must support PTISO and have No_Save_WA enabled. */
REQUEST LETO
REQUEST HB_CODEPAGE_PTISO

STATIC s_address, s_table, s_ready, s_done

PROCEDURE Main( cAddress, cTable )
   LOCAL tFirst, tSecond, lFirst := .F., lSecond := .F., nPass

   IF Empty( cAddress ) .OR. Empty( cTable )
      ? "Usage: test_concurrent_codepages host:port table.dbf"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_address := "//" + StrTran( cAddress, "/", "" ) + "/"
   s_table := cTable
   FOR nPass := 1 TO 2
      s_ready := hb_mutexCreate()
      s_done := hb_mutexCreate()
      tFirst := hb_threadStart( @FirstReader(), nPass == 1 )
      tSecond := hb_threadStart( @SecondReader(), nPass != 1 )
      hb_threadJoin( tFirst, @lFirst )
      hb_threadJoin( tSecond, @lSecond )
      IF ValType( lFirst ) != "L" .OR. ValType( lSecond ) != "L"
         ErrorLevel( 1 )
         RETURN
      ENDIF
      IF ! lFirst .OR. ! lSecond
         ? "Failed pass:", nPass
         ErrorLevel( 1 )
         RETURN
      ENDIF
   NEXT
   ? "Concurrent codepages: OK"
   ErrorLevel( 0 )
RETURN

STATIC FUNCTION OpenTable( lPortuguese )
   IF lPortuguese
      hb_cdpSelect( "PTISO" )
   ELSE
      hb_cdpSelect( "EN" )
   ENDIF
RETURN leto_Connect( s_address ) >= 0 .AND. ;
   DbUseArea( .T., "LETO", s_address + s_table, "reader", .T., .T. )

STATIC PROCEDURE CloseTable()
   IF Select( "reader" ) > 0
      reader->( DbCloseArea() )
   ENDIF
   leto_Disconnect( s_address )
RETURN

STATIC FUNCTION FirstReader( lPortuguese )
   LOCAL x, lOK := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      lOK := OpenTable( lPortuguese )
      hb_mutexNotify( s_ready, lOK )
      IF ! hb_mutexSubscribe( s_done, 10, @x )
         lOK := .F.
      ENDIF
      IF lOK
         reader->( DbGoTop() )
         lOK := ! LETO_NEEDRESYNC()
      ENDIF
   RECOVER
      lOK := .F.
      hb_mutexNotify( s_ready, .F. )
   END SEQUENCE
   CloseTable()
RETURN lOK

STATIC FUNCTION SecondReader( lPortuguese )
   LOCAL x, lOK := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF hb_mutexSubscribe( s_ready, 10, @x ) .AND. x
         lOK := OpenTable( lPortuguese )
         IF lOK
            reader->( DbGoTop() )
            lOK := ! LETO_NEEDRESYNC()
         ENDIF
      ENDIF
   RECOVER
      lOK := .F.
   END SEQUENCE
   hb_mutexNotify( s_done )
   CloseTable()
RETURN lOK
