/* One-shot reader for desktop monitor widgets. Output is one tab-separated line. */
REQUEST LETO

FUNCTION Main( cAddress, cUser, cPassword, cNonce )
   LOCAL aInfo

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

   RddSetDefault( "LETO" )
   IF leto_Connect( cAddress, cUser, cPassword, 3000, , .T. ) == -1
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

STATIC FUNCTION EmitLine( cLine )
   LOCAL cOutput := cLine + hb_eol()

   /* Write plain UTF-8 to stdout; screen output includes terminal controls. */
   OutStd( cOutput )
RETURN Nil
