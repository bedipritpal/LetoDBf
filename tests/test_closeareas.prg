/* Disposable server only. Pass host:port and optionally "old" for an older server. */
REQUEST LETO

STATIC s_address

PROCEDURE Main( cAddress, cMode )
   LOCAL threads := {}, i, result, ok := .T.
   IF Empty( cAddress )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_address := "//" + cAddress + "/"
   IF ! Seed()
      ? "Seed failed"
      ErrorLevel( 1 )
      RETURN
   ENDIF
   IF cMode == "shared" .AND. leto_Connect( s_address ) < 0
      ErrorLevel( 1 )
      RETURN
   ENDIF
   FOR i := 1 TO 4
      AAdd( threads, hb_threadStart( @Worker(), cMode == "old", cMode == "shared" ) )
   NEXT
   FOR i := 1 TO Len( threads )
      IF ! hb_threadJoin( threads[ i ], @result ) .OR. ValType( result ) != "L" .OR. ! result
         ok := .F.
      ENDIF
   NEXT
   IF cMode == "shared"
      leto_Disconnect()
   ENDIF
   IF ok .AND. cMode != "old"
      ok := ValidateWrites() .AND. Benchmark()
   ENDIF
   ? "Close areas MT:", ok
   ErrorLevel( iif( ok, 0, 1 ) )
   RETURN

STATIC FUNCTION Seed()
   LOCAL ok := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( s_address ) < 0
         BREAK
      ENDIF
      dbCreate( s_address + "batch.dbf", { { "ID", "N", 8, 0 }, { "NOTE", "M", 10, 0 } }, "LETO" )
      dbUseArea( .T., "LETO", s_address + "batch.dbf", "SEED", .F. )
      dbAppend()
      SEED->ID := 42
      SEED->NOTE := "memo closeareas"
      ordCreate( s_address + "batch.cdx", "ID", "ID", {|| SEED->ID } )
      SEED->( dbCloseArea() )
      ok := .T.
   RECOVER
      ok := .F.
   END SEQUENCE
   leto_Disconnect()
   RETURN ok

STATIC FUNCTION Worker( old, shared )
   LOCAL i := 0, ok := .F., stage := "connect", err
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF ! shared .AND. leto_Connect( s_address ) < 0
         BREAK
      ENDIF
      FOR i := 1 TO 20
         stage := "open"
         dbUseArea( .T., "LETO", s_address + "batch.dbf", "FIRST", .T., .T. )
         dbUseArea( .T., "LETO", s_address + "batch.dbf", "SECOND", .T., .T. )
         dbUseArea( .T., "LETO", s_address + "batch.dbf", "KEEP", .T., .T. )
         stage := "duplicate"
         IF leto_CloseAreas( { "FIRST", "FIRST" } ) .OR. Select( "FIRST" ) == 0
            BREAK
         ENDIF
         IF i == 1 .AND. ! old .AND. ! shared
            stage := "transaction"
            FIRST->( leto_BeginTransaction() )
            stage := "transaction close"
            IF leto_CloseAreas( { "FIRST", "SECOND" } )
               BREAK
            ENDIF
            stage := "transaction rollback"
            leto_Rollback()
            IF leto_InTransaction()
               BREAK
            ENDIF
         ENDIF
         IF i == 1
            stage := "relation"
            FIRST->( dbSetRelation( "KEEP", {|| FIRST->ID }, "ID" ) )
            IF leto_CloseAreas( { "FIRST", "SECOND" } )
               BREAK
            ENDIF
            FIRST->( dbClearRelation() )
            KEEP->( dbGoTop() )
         ENDIF
         stage := "batch"
         IF old
            IF leto_CloseAreas( { "FIRST", "SECOND" } ) .OR. Select( "FIRST" ) == 0
               BREAK
            ENDIF
            FIRST->( dbCloseArea() )
            SECOND->( dbCloseArea() )
         ELSE
            IF ! leto_CloseAreas( { "FIRST", "SECOND" } ) .OR. ;
               Select( "FIRST" ) != 0 .OR. Select( "SECOND" ) != 0
               BREAK
            ENDIF
         ENDIF
         stage := "keep"
         IF Select( "KEEP" ) == 0 .OR. KEEP->ID != 42 .OR. KEEP->NOTE != "memo closeareas"
            BREAK
         ENDIF
         KEEP->( dbCloseArea() )
      NEXT
      IF i > 20
         ok := .T.
      ENDIF
   RECOVER USING err
      OutStd( "Worker error " + stage + " " + iif( ValType( err ) == "O", err:description + " " + err:operation + " " + hb_ntos( err:subCode ), hb_ValToStr( err ) ) + hb_eol() )
      ok := .F.
   END SEQUENCE
   IF ! ok
      OutStd( "Worker failed " + stage + " iteration " + hb_ntos( i ) + hb_eol() )
   ENDIF
   dbCloseAll()
   IF ! shared
      leto_Disconnect()
   ENDIF
   RETURN ok

STATIC FUNCTION Benchmark()
   LOCAL mode, round, n, alias, names, started, elapsed, ok := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( s_address ) < 0
         BREAK
      ENDIF
      FOR mode := 1 TO 2
         elapsed := 0
         FOR round := 1 TO 20
            names := {}
            FOR n := 1 TO 21
               alias := "X" + StrZero( n, 2 )
               dbUseArea( .T., "LETO", s_address + "batch.dbf", alias, .T., .T. )
               AAdd( names, alias )
            NEXT
            started := hb_MilliSeconds()
            IF mode == 1
               FOR EACH alias IN names
                  dbSelectArea( alias )
                  dbCloseArea()
               NEXT
            ELSEIF ! leto_CloseAreas( names )
               BREAK
            ENDIF
            elapsed += ( hb_MilliSeconds() - started + 86400000 ) % 86400000
         NEXT
         OutStd( iif( mode == 1, "Individual", "Batch" ) + " 20 x 21: " + hb_ntos( elapsed ) + " ms" + hb_eol() )
      NEXT
      ok := .T.
   RECOVER
      ok := .F.
   END SEQUENCE
   dbCloseAll()
   leto_Disconnect()
   RETURN ok

STATIC FUNCTION ValidateWrites()
   LOCAL ok := .F.
   ErrorBlock( {|e| Break( e )} )
   BEGIN SEQUENCE
      IF leto_Connect( s_address ) < 0
         BREAK
      ENDIF
      dbUseArea( .T., "LETO", s_address + "batch.dbf", "EDIT", .T. )
      IF ! dbRLock()
         BREAK
      ENDIF
      EDIT->ID := 43
      IF leto_CloseAreas( { "EDIT" } ) .OR. Select( "EDIT" ) == 0
         BREAK
      ENDIF
      EDIT->ID := 42
      dbCommit()
      dbUnlock()
      EDIT->( dbCloseArea() )
      ok := .T.
   RECOVER
      ok := .F.
   END SEQUENCE
   dbCloseAll()
   leto_Disconnect()
   RETURN ok
