/* Read-only regression test. Pass the server address and an existing DBF name. */
REQUEST LETO

STATIC s_ready, s_closed, s_address, s_table

PROCEDURE Main( cAddress, cTable )
   LOCAL tReader, tOther, lReader := .F., lOther := .F.

   IF Empty( cAddress ) .OR. Empty( cTable )
      ? "Usage: test_thread_connection_lifetime host:port table.dbf"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_address := "//" + StrTran( cAddress, "/", "" ) + "/"
   s_table := cTable
   s_ready := hb_mutexCreate()
   s_closed := hb_mutexCreate()
   tReader := hb_threadStart( @Reader() )
   tOther := hb_threadStart( @Other() )
   hb_threadJoin( tReader, @lReader )
   hb_threadJoin( tOther, @lOther )
   ? "Reader:", lReader, "Other:", lOther
   IF ValType( lReader ) != "L" .OR. ValType( lOther ) != "L"
      ErrorLevel( 1 )
      RETURN
   ENDIF
   ErrorLevel( iif( lReader .AND. lOther, 0, 1 ) )
RETURN

STATIC FUNCTION Reader()
   LOCAL x, lOK := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( s_address ) >= 0 .AND. ;
         DbUseArea( .T., "LETO", s_address + s_table, "reader", .T., .T. )
         hb_mutexNotify( s_ready )
         IF hb_mutexSubscribe( s_closed, 5, @x ) .AND. ! LETO_NEEDRESYNC()
            reader->( DbSkip() )
            lOK := ! LETO_NEEDRESYNC()
         ENDIF
      ENDIF
   RECOVER
      lOK := .F.
   END SEQUENCE
   BEGIN SEQUENCE
      IF Select( "reader" ) > 0
         reader->( DbCloseArea() )
      ENDIF
      leto_Disconnect( s_address )
   RECOVER
      lOK := .F.
   END SEQUENCE
RETURN lOK

STATIC FUNCTION Other()
   LOCAL x, lOK := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF hb_mutexSubscribe( s_ready, 5, @x ) .AND. leto_Connect( s_address ) >= 0
         lOK := leto_Disconnect( s_address )
      ENDIF
   RECOVER
      lOK := .F.
   END SEQUENCE
   hb_mutexNotify( s_closed )
RETURN lOK
