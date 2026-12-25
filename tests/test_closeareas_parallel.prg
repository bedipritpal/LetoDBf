/* Disposable server and delayed TCP relay only. */
REQUEST LETO
STATIC s_ready, s_go, s_started, s_done, s_slow

PROCEDURE Main( cDirect, cSlow )
   LOCAL worker, result, message, started, elapsed, overlapped, ok := .F., rows, err, affected
   IF Empty( cDirect ) .OR. Empty( cSlow )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_slow := "//" + cSlow + "/"
   s_ready := hb_mutexCreate()
   s_go := hb_mutexCreate()
   s_started := hb_mutexCreate()
   s_done := hb_mutexCreate()
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( "//" + cDirect + "/" ) < 0
         BREAK
      ENDIF
      dbCreate( "//" + cDirect + "/parallel.dbf", { { "ID", "N", 8, 0 } }, "LETO" )
      dbUseArea( .T., "LETO", "//" + cDirect + "/parallel.dbf", "DIRECT", .T. )
      dbAppend()
      DIRECT->ID := 42
      dbCommit()
      ordCreate( "//" + cDirect + "/parallel.cdx", "ID", "ID", {|| DIRECT->ID } )
      dbGoTop()
      dbCreate( "//" + cDirect + "/parallel2.dbf", { { "ID", "N", 8, 0 } }, "LETO" )
      dbUseArea( .T., "LETO", "//" + cDirect + "/parallel2.dbf", "SECOND", .T. )
      dbAppend()
      SECOND->ID := 42
      dbCommit()
      dbCloseArea()
      worker := hb_threadStart( @SlowWorker() )
      IF ! hb_mutexSubscribe( s_ready, 30, @message ) .OR. ! message
         BREAK
      ENDIF
      hb_mutexNotify( s_go )
      IF ! hb_mutexSubscribe( s_started, 10, @message )
         BREAK
      ENDIF
      started := hb_MilliSeconds()
      hb_mutexSubscribe( hb_mutexCreate(), 0.08, @message )
      started := hb_MilliSeconds()
      rows := leto_SQLQuery( "SELECT a.ID FROM parallel a INNER JOIN parallel2 b ON a.ID=b.ID WHERE a.ID=42", NIL, @err )
      IF ValType( rows ) != "A" .OR. Len( rows ) != 1 .OR. rows[ 1, 1 ] != 42
         BREAK
      ENDIF
      IF leto_SQLExec( "UPDATE parallel SET ID=43 WHERE ID=42", NIL, @err, @affected ) != 1 .OR. affected != 1
         BREAK
      ENDIF
      DIRECT->( dbSeek( 43 ) )
      IF DIRECT->ID != 43 .OR. ! DIRECT->( dbRLock() )
         BREAK
      ENDIF
      DIRECT->ID := 44
      DIRECT->( dbCommit() )
      DIRECT->( dbUnlock() )
      elapsed := ( hb_MilliSeconds() - started + 86400000 ) % 86400000
      overlapped := ! hb_mutexSubscribe( s_done, 0, @message )
      IF overlapped
         hb_mutexSubscribe( s_done, 30, @message )
      ENDIF
      hb_threadJoin( worker, @result )
      ok := overlapped .AND. result == .T. .AND. elapsed < 350
      OutStd( "SQL SELECT/UPDATE + RDD seek/update: " + hb_ntos( elapsed ) + " ms; overlapped: " + hb_ValToStr( overlapped ) + hb_eol() )
   RECOVER
      ok := .F.
   END SEQUENCE
   dbCloseAll()
   leto_Disconnect()
   ErrorLevel( iif( ok, 0, 1 ) )
   RETURN

STATIC FUNCTION SlowWorker()
   LOCAL ok := .F., t, err
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( s_slow ) < 0
         BREAK
      ENDIF
      dbUseArea( .T., "LETO", s_slow + "parallel.dbf", "WARM", .T., .T. )
      IF ! leto_CloseAreas( { "WARM" } )
         BREAK
      ENDIF
      dbUseArea( .T., "LETO", s_slow + "parallel.dbf", "SLOWA", .T., .T. )
      dbUseArea( .T., "LETO", s_slow + "parallel.dbf", "SLOWB", .T., .T. )
      hb_mutexNotify( s_ready, .T. )
      IF ! hb_mutexSubscribe( s_go, 30 )
         BREAK
      ENDIF
      hb_mutexNotify( s_started )
      t := hb_MilliSeconds()
      ok := leto_CloseAreas( { "SLOWA", "SLOWB" } )
      OutStd( "Slow close: " + hb_ValToStr( ok ) + " " + hb_ntos( ( hb_MilliSeconds() - t + 86400000 ) % 86400000 ) + " ms" + hb_eol() )
   RECOVER USING err
      OutStd( "Slow worker error " + hb_ValToStr( err ) + hb_eol() )
      ok := .F.
   END SEQUENCE
   hb_mutexNotify( s_ready, .F. )
   hb_mutexNotify( s_done )
   dbCloseAll()
   leto_Disconnect()
   RETURN ok
