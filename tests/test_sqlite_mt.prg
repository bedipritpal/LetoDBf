/* Run only against a disposable localhost server with an inventory alias.
   Usage: test_sqlite_mt <port> --disposable */
REQUEST LETO

PROCEDURE Main( cPort, cConfirm )
   LOCAL nPort := Val( hb_DefaultValue( cPort, "" ) )
   LOCAL pShared, aThreads := {}, n, nResult, nFailures := 0

   IF cConfirm != "--disposable" .OR. nPort < 20000 .OR. nPort > 65534
      OutStd( "Usage: test_sqlite_mt <port> --disposable" + Chr( 10 ) )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF leto_Connect( "//127.0.0.1:" + LTrim( Str( nPort ) ) + "/" ) < 0
      ErrorLevel( 2 )
      RETURN
   ENDIF
   pShared := leto_sqlt_open( "inventory", 1 )
   IF Empty( pShared )
      leto_Disconnect()
      ErrorLevel( 2 )
      RETURN
   ENDIF

   FOR n := 1 TO 8
      AAdd( aThreads, hb_threadStart( @Worker(), pShared ) )
   NEXT
   FOR n := 1 TO Len( aThreads )
      IF ! hb_threadJoin( aThreads[n], @nResult ) .OR. ValType( nResult ) != "N"
         nFailures++
      ELSE
         nFailures += nResult
      ENDIF
   NEXT
   IF leto_sqlt_close( pShared ) != 0
      nFailures++
   ENDIF
   leto_Disconnect()
   OutStd( "SQLite MT failures=" + LTrim( Str( nFailures ) ) + Chr( 10 ) )
   ErrorLevel( iif( nFailures == 0, 0, 1 ) )
   RETURN

STATIC FUNCTION Worker( pShared )
   LOCAL pOwn := leto_sqlt_open( "inventory", 1 ), n, nFailures := 0

   IF Empty( pOwn )
      RETURN 1
   ENDIF
   FOR n := 1 TO 100
      IF leto_sqlt_select( pOwn, "SELECT 42" ) != 1 .OR. ;
         leto_sqlt_column_int( pOwn, 1 ) != 42
         nFailures++
      ENDIF
      IF leto_sqlt_select( pShared, "SELECT 42" ) != 1 .OR. ;
         leto_sqlt_column_int( pShared, 1 ) != 42
         nFailures++
      ENDIF
   NEXT
   IF leto_sqlt_close( pOwn ) != 0
      nFailures++
   ENDIF
   RETURN nFailures
