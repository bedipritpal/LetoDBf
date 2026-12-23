/* One-shot reader for desktop monitor widgets. Output is one tab-separated line. */
REQUEST LETO

FUNCTION Main( cAddress, cUser, cPassword, cNonce )
   LOCAL aInfo, aCred

   HB_SYMBOL_UNUSED( cNonce )

   IF VALTYPE( cAddress ) != "C" .OR. EMPTY( cAddress )
      cAddress := "127.0.0.1:2812"
   ENDIF
   IF LEFT( cAddress, 2 ) != "//"
      cAddress := "//" + cAddress
   ENDIF
   IF RIGHT( cAddress, 1 ) != "/"
      cAddress += "/"
   ENDIF

   /* O widget não envia senhas pela linha de comando. */
   IF ValType( cUser ) == "C" .AND. ! Empty( cUser ) .AND. ;
      ValType( cPassword ) == "C" .AND. ! Empty( cPassword )
      aCred := { cUser, cPassword }
   ELSE
      aCred := QueryCredentials()
   ENDIF

   RddSetDefault( "LETO" )
   IF leto_Connect( cAddress, aCred[ 1 ], aCred[ 2 ], 3000, , .T. ) == -1
      EmitLine( "ERROR" + Chr( 9 ) + "CONNECT" )
      ERRORLEVEL( 1 )
      RETURN Nil
   ENDIF

   aInfo := leto_MgGetInfo()
   leto_Disconnect( cAddress )
   IF VALTYPE( aInfo ) != "A" .OR. LEN( aInfo ) < 18
      EmitLine( "ERROR" + Chr( 9 ) + "STATS" )
      ERRORLEVEL( 1 )
      RETURN Nil
   ENDIF

   /* Client perspective: server sent bytes are downloads; server reads are uploads. */
   EmitLine( "OK" + Chr( 9 ) + LTRIM( aInfo[ 18 ] ) + Chr( 9 ) + ;
      LTRIM( aInfo[ 1 ] ) + Chr( 9 ) + LTRIM( aInfo[ 7 ] ) + ;
      Chr( 9 ) + LTRIM( aInfo[ 8 ] ) )
   ERRORLEVEL( 0 )
RETURN Nil

STATIC FUNCTION QueryCredentials()
   LOCAL cIni := GetEnv( "SCIWEB_INI" )
   LOCAL cConfig, hIni, hLeto, cUser, cPassword

   IF Empty( cIni )
      cConfig := GetEnv( "XDG_CONFIG_HOME" )
      IF Empty( cConfig )
         cConfig := GetEnv( "HOME" )
         IF ! Empty( cConfig )
            cConfig := hb_DirSepAdd( cConfig ) + ".config"
         ENDIF
      ENDIF
      IF ! Empty( cConfig )
         cIni := hb_DirSepAdd( cConfig ) + "sciweb/sciweb.ini"
      ENDIF
   ENDIF

   IF Empty( cIni ) .OR. ! hb_FileExists( cIni )
      RETURN { Nil, Nil }
   ENDIF
   hIni := hb_iniRead( cIni, .F. )
   IF ValType( hIni ) != "H"
      RETURN { Nil, Nil }
   ENDIF
   hLeto := hb_HGetDef( hIni, "LETO", { => } )
   IF ValType( hLeto ) != "H"
      RETURN { Nil, Nil }
   ENDIF
   cUser := hb_HGetDef( hLeto, "USUARIO", "" )
   cPassword := hb_HGetDef( hLeto, "SENHA", "" )
   IF ValType( cUser ) != "C" .OR. ValType( cPassword ) != "C" .OR. ;
      Empty( cUser ) .OR. Empty( cPassword )
      RETURN { Nil, Nil }
   ENDIF
RETURN { cUser, cPassword }

STATIC FUNCTION EmitLine( cLine )
   LOCAL cOutput := cLine + hb_eol()

   /* Write plain UTF-8 to stdout; screen output includes terminal controls. */
   OutStd( cOutput )
RETURN Nil
