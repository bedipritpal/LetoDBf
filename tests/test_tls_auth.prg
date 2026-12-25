/* Disposable server only. Seed with Pass_for_Login=0, then restart with
 * Pass_for_Login=1 and run check. Use the same transport for both steps.
 */
REQUEST LETO

PROCEDURE Main( cServer, cAction )
   LOCAL nConn

   IF Empty( cServer )
      ErrorLevel( 2 )
      RETURN
   ENDIF

   IF cAction == "migrate"
      nConn := Leto_Connect( cServer, NIL, NIL, 5000, NIL, .F. )
      IF nConn < 0
         ErrorLevel( 1 )
         RETURN
      ENDIF
      IF ! Leto_UserFlush()
         OutErr( "Falha ao migrar usuarios de teste" + hb_eol() )
         ErrorLevel( 1 )
      ENDIF
      Leto_Disconnect()
      RETURN
   ENDIF

   IF cAction == "seed"
      nConn := Leto_Connect( cServer, NIL, NIL, 5000, NIL, .F. )
      IF nConn < 0
         ErrorLevel( 1 )
         RETURN
      ENDIF
      IF ! Leto_UserAdd( "benchuser", "initial-password", "Y" )
         OutErr( "Falha ao criar usuario de teste" + hb_eol() )
         ErrorLevel( 1 )
      ELSEIF ! Leto_UserPasswd( "benchuser", "test-password" )
         OutErr( "Falha ao alterar senha de teste" + hb_eol() )
         ErrorLevel( 1 )
      ELSEIF ! Leto_UserFlush()
         OutErr( "Falha ao gravar usuarios de teste" + hb_eol() )
         ErrorLevel( 1 )
      ENDIF
      Leto_Disconnect()
      RETURN
   ENDIF

   nConn := Leto_Connect( cServer, "benchuser", "wrong-password", 5000, NIL, .F. )
   IF nConn >= 0
      Leto_Disconnect()
      OutErr( "Senha incorreta aceita" + hb_eol() )
      ErrorLevel( 1 )
      RETURN
   ENDIF
   nConn := Leto_Connect( cServer, "benchuser", "test-password", 5000, NIL, .F. )
   IF nConn < 0
      OutErr( "Login valido recusado" + hb_eol() )
      ErrorLevel( 1 )
      RETURN
   ENDIF
   IF ! Leto_Ping()
      ErrorLevel( 1 )
   ENDIF
   Leto_Disconnect()
   RETURN
