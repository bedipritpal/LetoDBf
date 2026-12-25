/* Disposable server only. Record sizes include the 5-byte TLS header. */
REQUEST LETO

PROCEDURE Main( cServer )
   LOCAL cFile, n, aSeek, aSkip, lOK := .F., oError
   IF Empty( cServer ) .OR. Leto_Connect( cServer, NIL, NIL, 5000, NIL, .F. ) < 0
      ErrorLevel( 1 )
      RETURN
   ENDIF
   cFile := "//" + cServer + "/tlsbrowse_" + hb_ntos( hb_RandomInt( 100000, 999999 ) ) + ".dbf"
   BEGIN SEQUENCE WITH {|e| Break( e ) }
      dbCreate( cFile, { { "ID", "N", 8, 0 } }, "LETO" )
      dbUseArea( .T., "LETO", cFile, "TLSBROWSE", .T. )
      FOR n := 1 TO 100
         dbAppend()
         FieldPut( 1, n )
         dbUnlock()
      NEXT
      INDEX ON ID TAG ID
      dbGoTop()
      IF ! Leto_Test_TLS_Begin()
         Break( "TLS indisponível" )
      ENDIF
      FOR n := 1 TO 100
         IF ! dbSeek( ( n * 37 ) % 100 + 1 )
            Break( "Seek falhou" )
         ENDIF
      NEXT
      aSeek := Leto_Test_TLS_End()
      IF aSeek[ 1 ] == 0 .OR. aSeek[ 5 ] == 0
         Break( "Nenhum registro TLS observado" )
      ENDIF
      dbGoTop()
      IF ! Leto_Test_TLS_Begin()
         Break( "TLS indisponível" )
      ENDIF
      FOR n := 1 TO 99
         dbSkip()
      NEXT
      aSkip := Leto_Test_TLS_End()
      lOK := .T.
   RECOVER USING oError
      Leto_Test_TLS_End()
      OutErr( "Falha na medição" + hb_eol() )
   END SEQUENCE
   dbCloseAll()
   dbDrop( cFile, , "LETO" )
   Leto_Disconnect()
   IF lOK
      OutStd( "DBSeek (entrada e saída, contagem/bytes/mín/máx) " + hb_ValToExp( aSeek ) + hb_eol() )
      OutStd( "DBSkip (entrada e saída, contagem/bytes/mín/máx) " + hb_ValToExp( aSkip ) + hb_eol() )
   ENDIF
   ErrorLevel( iif( lOK, 0, 1 ) )
   RETURN
