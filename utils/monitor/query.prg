/* One-shot reader for desktop monitor widgets. Output is one tab-separated line. */
REQUEST LETO

FUNCTION Main( cAddress, cUser, cPassword, cInterval, cTLSCA, cMode )
   LOCAL aInfo, aCred, cDownload, cUpload, nInterval

   /* Plasma passes this explicitly; plasmashell may not inherit shell vars. */
   IF ValType( cTLSCA ) == "C" .AND. ! Empty( cTLSCA )
      hb_SetEnv( "LETO_TLS_CA", cTLSCA )
   ENDIF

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
   IF ValType( cMode ) == "C" .AND. Upper( cMode ) == "WATCH"
      nInterval := Val( cInterval )
      IF nInterval < 5
         nInterval := 5
      ELSEIF nInterval > 3600
         nInterval := 3600
      ENDIF
      WatchServer( cAddress, aCred[ 1 ], aCred[ 2 ], nInterval )
      RETURN Nil
   ENDIF

   IF leto_Connect( cAddress, aCred[ 1 ], aCred[ 2 ], 3000, , .T. ) == -1
      EmitLine( "ERROR" + Chr( 9 ) + leto_Connect_Err( .T. ) )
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

   /* Prefer TCP counters when the server provides them. */
   cDownload := LTRIM( aInfo[ 7 ] )
   cUpload   := LTRIM( aInfo[ 8 ] )
   IF LEN( aInfo ) >= 20 .AND. VALTYPE( aInfo[ 19 ] ) == "C" .AND. ;
      VALTYPE( aInfo[ 20 ] ) == "C"
      cDownload := LTRIM( aInfo[ 20 ] )
      cUpload   := LTRIM( aInfo[ 19 ] )
   ENDIF
   IF LEN( aInfo ) >= 22 .AND. VALTYPE( aInfo[ 21 ] ) == "C" .AND. ;
      VALTYPE( aInfo[ 22 ] ) == "C" .AND. LTRIM( aInfo[ 21 ] ) != "-1" .AND. ;
      LTRIM( aInfo[ 22 ] ) != "-1"
      cDownload := LTRIM( aInfo[ 22 ] )
      cUpload   := LTRIM( aInfo[ 21 ] )
   ENDIF

   /* Client perspective: server sent bytes are downloads; server reads are uploads. */
   EmitLine( "OK" + Chr( 9 ) + LTRIM( aInfo[ 18 ] ) + Chr( 9 ) + ;
      LTRIM( aInfo[ 1 ] ) + Chr( 9 ) + cDownload + Chr( 9 ) + cUpload )
   ERRORLEVEL( 0 )
RETURN Nil

STATIC PROCEDURE WatchServer( cAddress, cUser, cPassword, nInterval )
   LOCAL lConnected := .F., aInfo, cDownload, cUpload, nUsers

   DO WHILE .T.
      IF ! lConnected
         IF leto_Connect( cAddress, cUser, cPassword, 3000, , .T. ) == -1
            EmitLine( "ERROR" + Chr( 9 ) + leto_Connect_Err( .T. ) )
            hb_idleSleep( nInterval )
            LOOP
         ENDIF
         lConnected := .T.
      ENDIF

      BEGIN SEQUENCE
         aInfo := leto_MgGetInfo()
      RECOVER
         aInfo := Nil
      END SEQUENCE

      IF ValType( aInfo ) == "A" .AND. Len( aInfo ) >= 18
         cDownload := LTrim( aInfo[ 7 ] )
         cUpload   := LTrim( aInfo[ 8 ] )
         IF Len( aInfo ) >= 20 .AND. ValType( aInfo[ 19 ] ) == "C" .AND. ;
            ValType( aInfo[ 20 ] ) == "C"
            cDownload := LTrim( aInfo[ 20 ] )
            cUpload   := LTrim( aInfo[ 19 ] )
         ENDIF
         IF Len( aInfo ) >= 22 .AND. ValType( aInfo[ 21 ] ) == "C" .AND. ;
            ValType( aInfo[ 22 ] ) == "C" .AND. LTrim( aInfo[ 21 ] ) != "-1" .AND. ;
            LTrim( aInfo[ 22 ] ) != "-1"
            cDownload := LTrim( aInfo[ 22 ] )
            cUpload   := LTrim( aInfo[ 21 ] )
         ENDIF

         /* Exclude this persistent monitor connection from the user count. */
         nUsers := Max( 0, Val( aInfo[ 1 ] ) - 1 )
         EmitLine( "OK" + Chr( 9 ) + LTrim( aInfo[ 18 ] ) + Chr( 9 ) + ;
            LTrim( Str( nUsers ) ) + Chr( 9 ) + cDownload + Chr( 9 ) + cUpload )
      ELSE
         EmitLine( "ERROR" + Chr( 9 ) + "STATS" )
         leto_Disconnect( cAddress )
         lConnected := .F.
      ENDIF

      hb_idleSleep( nInterval )
   ENDDO

RETURN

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
