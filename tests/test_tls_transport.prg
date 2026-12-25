/* Usage: test_tls_transport 127.0.0.1:32972 [reject|zip]
 * Build with the TLS-enabled rddleto library, -lssl -lcrypto.
 * Uses a disposable table on the specified server.
 */
REQUEST LETO

PROCEDURE Main( cServer, cExpect )
   LOCAL nConnection, cFile, n, lOK := .T., oError, cStage := "create"
   IF Empty( cServer )
      OutErr( "Informe servidor:porta" + hb_eol() )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   nConnection := Leto_Connect( cServer, NIL, NIL, 3000, NIL, .F. )
   IF Lower( hb_defaultValue( cExpect, "" ) ) == "reject"
      OutStd( "Conexão recusada: " + hb_ValToStr( nConnection < 0 ) + hb_eol() )
      ErrorLevel( iif( nConnection < 0, 0, 1 ) )
      IF nConnection >= 0
         Leto_Disconnect()
      ENDIF
      RETURN
   ENDIF
   IF nConnection < 0
      OutErr( "Conexão falhou" + hb_eol() )
      ErrorLevel( 1 )
      RETURN
   ENDIF
   IF Lower( hb_defaultValue( cExpect, "" ) ) == "zip"
      IF Leto_ToggleZip( 1 ) != 1
         OutErr( "Falha ao ativar compactação" + hb_eol() )
         Leto_Disconnect()
         ErrorLevel( 1 )
         RETURN
      ENDIF
   ENDIF
   cFile := "//" + cServer + "/tls_" + hb_ntos( hb_RandomInt( 100000, 999999 ) ) + ".dbf"
   BEGIN SEQUENCE WITH {|e| Break( e ) }
      dbCreate( cFile, { { "ID", "N", 8, 0 }, { "TEXT", "M", 10, 0 } }, "LETO" )
      cStage := "open"
      dbUseArea( .T., "LETO", cFile, "TLSTEST", .T. )
      cStage := "write"
      FOR n := 1 TO 100
         dbAppend()
         FieldPut( 1, n )
         FieldPut( 2, Replicate( "x", 32768 ) + hb_ntos( n ) )
         dbUnlock()
      NEXT
      cStage := "read"
      dbGoTop()
      FOR n := 1 TO 100
         IF Eof() .OR. FieldGet( 1 ) != n .OR. FieldGet( 2 ) != Replicate( "x", 32768 ) + hb_ntos( n )
            lOK := .F.
            EXIT
         ENDIF
         dbSkip()
      NEXT
   RECOVER USING oError
      OutErr( "Erro em " + cStage + " " + oError:description + " " + hb_ntos( oError:subCode ) + " " + oError:operation + hb_eol() )
      lOK := .F.
   END SEQUENCE
   BEGIN SEQUENCE WITH {|e| Break( e ) }
      dbCloseAll()
      IF lOK
         dbDrop( cFile, , "LETO" )
      ENDIF
      Leto_Disconnect()
   RECOVER
      lOK := .F.
   END SEQUENCE
   OutStd( "Teste de transporte: " + hb_ValToStr( lOK ) + hb_eol() )
   ErrorLevel( iif( lOK, 0, 1 ) )
   RETURN
