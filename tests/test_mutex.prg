/*
 * Leto_Mutex*() test. The main role starts helper copies of itself as other
 * connections ( other processes ), so semantics, timeouts, wake-ups and the
 * cleanup after a dead creator/ holder are checked across connections.
 *
 * Build:  hbmk2 test_mutex.prg -mt -gtcgi rddleto.hbc ( or -L<lib> -lrddleto )
 * Set LETO_TEST_ADDR=//host:port/ to a disposable server.
 * Ends with "ALL PASSED" and errorlevel 0.
 */
REQUEST LETO
#include "rddleto.ch"

STATIC s_nFail := 0
STATIC s_cExe
STATIC s_cAddr

PROCEDURE Main( cRole, cName, cArg )
   s_cExe := hb_ProgName()
   s_cAddr := GetEnv( "LETO_TEST_ADDR" )
   IF Empty( s_cAddr )
      ? "Set LETO_TEST_ADDR to a disposable server."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF leto_Connect( s_cAddr ) == -1
      ? "connect failed" ; ErrorLevel( 2 ) ; RETURN
   ENDIF
   IF Empty( cRole )
      RunMain()
   ELSE
      RunRole( cRole, cName, cArg )
   ENDIF
   leto_DisConnect()
   RETURN

STATIC PROCEDURE RunRole( cRole, cName, cArg )
   LOCAL n
   DO CASE
   CASE cRole == "createlockdie"      /* create + lock, then exit without unlock */
      OutStd( iif( leto_MutexCreate( cName ) .AND. leto_MutexLock( cName, 1000 ), "ok", "bad" ) )
      QUIT
   CASE cRole == "createhold"         /* create, wait for marker file, exit */
      leto_MutexCreate( cName )
      OutStd( "created" )
      DO WHILE ! hb_FileExists( cArg ) ; hb_idleSleep( 0.05 ) ; ENDDO
      QUIT
   CASE cRole == "lockhold"           /* lock, hold until marker file, then unlock */
      OutStd( iif( leto_MutexLock( cName, 2000 ), "locked", "nolock" ) )
      DO WHILE ! hb_FileExists( cArg ) ; hb_idleSleep( 0.05 ) ; ENDDO
      leto_MutexUnlock( cName )
   CASE cRole == "lockholddie"        /* lock, hold until marker file, then die holding it */
      OutStd( iif( leto_MutexLock( cName, 2000 ), "locked", "nolock" ) )
      DO WHILE ! hb_FileExists( cArg ) ; hb_idleSleep( 0.05 ) ; ENDDO
      QUIT
   CASE cRole == "wait"               /* lock with timeout cArg, report result + ms */
      n := hb_MilliSeconds()
      OutStd( iif( leto_MutexLock( cName, Val( cArg ) ), "T", "F" ) + Str( hb_MilliSeconds() - n, 7 ) )
      leto_MutexUnlock( cName )
   ENDCASE
   RETURN

STATIC FUNCTION Spawn( cArgs, hProc )
   LOCAL hOut
   hProc := hb_processOpen( '"' + s_cExe + '" ' + cArgs, NIL, @hOut )
   RETURN hOut

STATIC FUNCTION ReadAll( hOut, hProc )
   LOCAL cBuf := Space( 256 ), n, cRes := ""
   hb_processValue( hProc, .T. )
   DO WHILE ( n := FRead( hOut, @cBuf, 256 ) ) > 0
      cRes += Left( cBuf, n )
   ENDDO
   FClose( hOut )
   RETURN AllTrim( cRes )

STATIC FUNCTION ReadSome( hOut, nLen )
   LOCAL cBuf := Space( nLen )
   FRead( hOut, @cBuf, nLen )
   RETURN cBuf

STATIC PROCEDURE Check( cWhat, lOk )
   ? iif( lOk, "PASS ", "FAIL " ) + cWhat
   IF ! lOk
      s_nFail++
   ENDIF
   RETURN

STATIC PROCEDURE RunMain()
   LOCAL hP, hO, hP2, hO2, c, n, nT, aT
   LOCAL cMark := hb_DirTemp() + "leto_mutex_test.mark"

   FErase( cMark )
   /* basic semantics */
   Check( "create new", leto_MutexCreate( "m1" ) )
   Check( "create existing fails", ! leto_MutexCreate( "m1" ) )
   Check( "lock", leto_MutexLock( "m1", 1000 ) )
   Check( "relock by owner", leto_MutexLock( "m1", 1000 ) )
   Check( "trylock by owner", leto_MutexTryLock( "m1" ) )
   Check( "lock missing name fails", ! leto_MutexLock( "nosuch", 300 ) )
   Check( "unlock missing fails", ! leto_MutexUnlock( "nosuch" ) )
   Check( "bad name ';' fails", ! leto_MutexCreate( "a;b" ) )
   Check( "empty name fails", ! leto_MutexCreate( "" ) )

   /* another process meets the held lock */
   hO := Spawn( "wait m1 500", @hP )
   c := ReadAll( hO, hP )
   Check( "other conn times out after ~500 ms (" + c + ")", Left( c, 1 ) == "F" .AND. Val( SubStr( c, 2 ) ) >= 450 .AND. Val( SubStr( c, 2 ) ) < 1500 )

   /* waiter woken by unlock */
   hO := Spawn( "wait m1 5000", @hP )
   hb_idleSleep( 0.6 )
   Check( "unlock", leto_MutexUnlock( "m1" ) )
   c := ReadAll( hO, hP )
   Check( "waiter gets lock after unlock (" + c + ")", Left( c, 1 ) == "T" .AND. Val( SubStr( c, 2 ) ) >= 500 .AND. Val( SubStr( c, 2 ) ) < 1500 )

   /* wait forever ( 0 ) woken by unlock */
   Check( "lock again", leto_MutexLock( "m1" ) )
   hO := Spawn( "wait m1 0", @hP )
   hb_idleSleep( 1.0 )
   leto_MutexUnlock( "m1" )
   c := ReadAll( hO, hP )
   Check( "wait-forever waiter gets lock (" + c + ")", Left( c, 1 ) == "T" .AND. Val( SubStr( c, 2 ) ) >= 900 )

   /* non-owner unlock / destroy refused */
   hO := Spawn( "lockhold m1 " + cMark, @hP )
   c := ReadSome( hO, 6 )
   Check( "helper locked m1 (" + c + ")", c == "locked" )
   Check( "trylock held by other fails", ! leto_MutexTryLock( "m1" ) )
   Check( "unlock by non-owner fails", ! leto_MutexUnlock( "m1" ) )
   Check( "destroy while other holds fails", ! leto_MutexDestroy( "m1" ) )
   hb_MemoWrit( cMark, "x" )
   ReadAll( hO, hP )
   FErase( cMark )
   Check( "trylock after helper unlock", leto_MutexTryLock( "m1" ) )
   Check( "destroy by owner", leto_MutexDestroy( "m1" ) )
   Check( "destroyed name gone", ! leto_MutexTryLock( "m1" ) )

   /* destroy while somebody waits: waiter fails fast */
   leto_MutexCreate( "m5" )
   leto_MutexLock( "m5" )
   hO := Spawn( "wait m5 5000", @hP )
   hb_idleSleep( 0.5 )
   Check( "destroy own locked", leto_MutexDestroy( "m5" ) )
   c := ReadAll( hO, hP )
   Check( "waiter fails when name destroyed (" + c + ")", Left( c, 1 ) == "F" .AND. Val( SubStr( c, 2 ) ) < 1500 )

   /* creator dies holding the lock: name is reaped */
   hO := Spawn( "createlockdie m2", @hP )
   c := ReadAll( hO, hP )
   hb_idleSleep( 0.3 )
   Check( "helper created+locked m2 (" + c + ")", c == "ok" )
   Check( "m2 can be re-created after creator died", leto_MutexCreate( "m2" ) )
   Check( "and locked", leto_MutexTryLock( "m2" ) )
   leto_MutexDestroy( "m2" )

   /* creator dies while a peer holds it: name passes to the holder */
   hO := Spawn( "createhold m3 " + cMark, @hP )
   c := ReadSome( hO, 7 )
   Check( "helper created m3", c == "created" )
   Check( "we lock m3", leto_MutexLock( "m3", 1000 ) )
   hb_MemoWrit( cMark, "x" )
   ReadAll( hO, hP )
   FErase( cMark )
   hb_idleSleep( 0.3 )
   Check( "m3 still exists after creator died (create fails)", ! leto_MutexCreate( "m3" ) )
   Check( "we still own m3", leto_MutexLock( "m3", 100 ) )
   leto_MutexUnlock( "m3" )
   Check( "we may destroy m3", leto_MutexDestroy( "m3" ) )

   /* holder ( not creator ) dies holding the lock: lock released */
   leto_MutexCreate( "m4" )
   hO := Spawn( "lockholddie m4 " + cMark, @hP )
   c := ReadSome( hO, 6 )
   Check( "helper locked m4", c == "locked" )
   hO2 := Spawn( "wait m4 5000", @hP2 )
   hb_idleSleep( 0.5 )
   hb_MemoWrit( cMark, "x" )
   ReadAll( hO, hP )
   FErase( cMark )
   c := ReadAll( hO2, hP2 )
   Check( "waiter gets m4 after holder died (" + c + ")", Left( c, 1 ) == "T" )
   leto_MutexDestroy( "m4" )

   /* MT client: a waiting thread does not block other threads */
   leto_MutexCreate( "m6" )
   hO := Spawn( "lockhold m6 " + cMark, @hP )
   ReadSome( hO, 6 )
   nT := hb_MilliSeconds()
   aT := { hb_threadStart( {|| leto_MutexLock( "m6", 3000 ) } ) }
   n := hb_MilliSeconds()
   hb_idleSleep( 0.3 )
   leto_VarSet( "g", "v", 1 )
   c := leto_VarGet( "g", "v" )
   n := hb_MilliSeconds() - n
   Check( "other thread's calls not stalled while one waits (" + hb_ntos( n ) + " ms)", c == 1 .AND. n < 800 )
   hb_MemoWrit( cMark, "x" )
   ReadAll( hO, hP )
   FErase( cMark )
   hb_threadJoin( aT[ 1 ], @c )
   Check( "waiting thread got m6 (" + hb_ntos( hb_MilliSeconds() - nT ) + " ms)", c == .T. )
   leto_MutexDestroy( "m6" )

   ?
   ? iif( s_nFail == 0, "ALL PASSED", hb_ntos( s_nFail ) + " FAILED" )
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )
   RETURN
