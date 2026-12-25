/*
 * Each thread has a connection of its own, also without leto_Connect().
 *
 * Covers:
 *  - USE, dbExists() and leto_File() in a thread which did not connect
 *  - a table moved to another thread with hb_dbDetach() / hb_dbRequest()
 *  - record locks, and leto_Disconnect() in one thread
 *  - Leto_MutexLock(): the owner is the application, not the thread
 *  - reads of the same tables in many threads, started and ended all the time
 *
 * With LETO_SHARED_POOL=1 all threads share one connection: the locks of
 * other threads are the own ones then, and these checks are left out.
 *
 * build: hbmk2 test_mt_connection.prg ( tests/hbmk.hbm links with -mt )
 * run:   ./test_mt_connection 127.0.0.1:2812 [ <nThreads> [ <nRounds> ] ]
 */

REQUEST LETO

#include "set.ch"

#define N_RECS  200

STATIC s_nFail := 0
STATIC s_cAddr

PROCEDURE Main( cAddr, cThreads, cRounds )

   LOCAL i, n, aThreads, x

   IF Empty( cAddr )
      ? "Specify a disposable server host:port."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_cAddr := cAddr
   Set( _SET_AUTOPEN, .F. )

   /* the first connection is made in a thread that ends */
   Check( InThread( {|| leto_Connect( s_cAddr ) >= 0 } ), "connect in a thread" )
   rddSetDefault( "LETO" )
   FOR n := 1 TO 3
      dbCreate( "mtc" + hb_ntos( n ), { { "K", "C", 10, 0 }, { "T", "N", 4, 0 }, { "N", "N", 10, 2 } } )
      dbUseArea( .T.,, "mtc" + hb_ntos( n ), "MK", .F. )
      FOR i := 1 TO N_RECS
         dbAppend()
         FIELD->K := StrZero( i * 7 % N_RECS, 10 )
         FIELD->T := n
         FIELD->N := i / 4
      NEXT
      INDEX ON FIELD->K TAG "K" TO ( "mtc" + hb_ntos( n ) )
      INDEX ON Descend( FIELD->K ) TAG "D" TO ( "mtc" + hb_ntos( n ) )
      dbCloseArea()
   NEXT
   Check( .T., "tables created by a thread without leto_Connect()" )

   Check( InThread( {|| Read1() } ), "USE in a thread without leto_Connect()" )
   Check( InThread( {|| dbExists( "mtc1.dbf" ) .AND. leto_File( "mtc1.dbf" ) } ), "file functions there" )

   dbUseArea( .T.,, "mtc1", "DET", .T. )
   dbGoto( 7 )
   hb_dbDetach( "DET" )
   Check( InThread( {|| Requested() } ), "hb_dbRequest() in another thread" )

   Check( InThread( {|| Detach2() } ), "hb_dbDetach() in a thread that ends" )
   Check( hb_dbRequest( "DE2", .T.,, .F. ) .AND. FIELD->N == 9 / 4, "its table is still usable" )
   dbCloseArea()

   dbUseArea( .T.,, "mtc1", "LCK", .T. )
   Check( dbRLock( 3 ), "record lock" )
   IF Empty( GetEnv( "LETO_SHARED_POOL" ) )
      Check( ! InThread( {|| Lock3() } ), "refused for another thread" )
      Check( InThread( {|| leto_Connect( s_cAddr ) >= 0 .AND. leto_Disconnect() } ), "leto_Disconnect() in a thread" )
   ENDIF
   dbGoto( 3 )
   FIELD->N := 3 / 4
   dbCommit()
   dbUnlock()
   Check( FIELD->N == 3 / 4, "main thread not affected" )
   dbCloseArea()

   Leto_MutexCreate( "mtc" )
   Check( Leto_MutexLock( "mtc", 500 ), "Leto_MutexLock()" )
   Check( InThread( {|| Leto_MutexLock( "mtc", 500 ) } ), "same owner in another thread" )
   Leto_MutexUnlock( "mtc" )
   Leto_MutexDestroy( "mtc" )

   aThreads := {}
   FOR i := 1 TO Val( hb_defaultValue( cThreads, "4" ) )
      AAdd( aThreads, hb_threadStart( @Starter(), i, Val( hb_defaultValue( cRounds, "30" ) ) ) )
   NEXT
   n := 0
   FOR EACH i IN aThreads
      x := NIL
      hb_threadJoin( i, @x )
      n += hb_defaultValue( x, 1000000 )
   NEXT
   Check( n == 0, "wrong records in " + hb_ntos( Len( aThreads ) ) + " threads: " + hb_ntos( n ) )

   FOR n := 1 TO 3
      dbDrop( "mtc" + hb_ntos( n ), "mtc" + hb_ntos( n ) )
   NEXT
   leto_Disconnect()

   ? iif( s_nFail == 0, "ALL PASSED", hb_ntos( s_nFail ) + " FAILED" )
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE Check( lOk, cText )

   IF ! lOk
      s_nFail++
   ENDIF
   ? iif( lOk, "ok    ", "FAIL  " ) + cText

   RETURN

STATIC FUNCTION InThread( bCode )

   LOCAL x

   hb_threadJoin( hb_threadStart( @Safe(), bCode ), @x )

   RETURN ValType( x ) == "L" .AND. x

STATIC FUNCTION Safe( bCode )

   LOCAL x := .F., oErr

   BEGIN SEQUENCE WITH {| e | Break( e ) }
      x := Eval( bCode )
   RECOVER USING oErr
      ? "error", oErr:SubSystem, oErr:SubCode, oErr:Description, oErr:Operation
   END SEQUENCE

   RETURN x

STATIC FUNCTION Read1()

   dbUseArea( .T., "LETO", "mtc2", "RD", .T. )
   dbGoto( 9 )

   RETURN FIELD->N == 9 / 4 .AND. FIELD->T == 2

STATIC FUNCTION Requested()

   LOCAL lOk

   IF ! hb_dbRequest( "DET", .T.,, .F. )
      RETURN .F.
   ENDIF
   lOk := FIELD->N == 7 / 4
   dbSkip()
   lOk := lOk .AND. FIELD->N == 8 / 4
   dbCloseArea()

   RETURN lOk

STATIC FUNCTION Detach2()

   dbUseArea( .T., "LETO", "mtc1", "DE2", .T. )
   dbGoto( 9 )

   RETURN hb_dbDetach( "DE2" )

STATIC FUNCTION Lock3()

   dbUseArea( .T., "LETO", "mtc1", "LC3", .T. )

   RETURN dbRLock( 3 )

/* threads one after the other, as windows opened and closed by the user */
STATIC FUNCTION Starter( nThread, nRounds )

   LOCAL i, x, nBad := 0

   FOR i := 1 TO nRounds
      x := NIL
      hb_threadJoin( hb_threadStart( @Reader(), nThread * 1000 + i ), @x )
      nBad += hb_defaultValue( x, 1000000 )
   NEXT

   RETURN nBad

STATIC FUNCTION Reader( nSeed )

   LOCAL i, k, n, nRec, nBad := 0

   rddSetDefault( "LETO" )
   Set( _SET_AUTOPEN, .F. )
   FOR i := 1 TO 6
      n := ( nSeed + i ) % 3 + 1
      dbUseArea( .T.,, "mtc" + hb_ntos( Int( n ) ), "R" + hb_ntos( Int( i % 2 ) ), .T. )
      ordListAdd( "mtc" + hb_ntos( Int( n ) ) )
      FOR k := 1 TO 10
         ordSetFocus( iif( k % 3 == 0, "D", "K" ) )
         nRec := Int( ( nSeed * 31 + k * 17 ) % N_RECS ) + 1
         dbGoto( nRec )
         nBad += Bad( n )
         dbSkip()
         nBad += Bad( n )
         ordSetFocus( "K" )
         IF ! dbSeek( StrZero( nRec % N_RECS, 10 ) )
            nBad++
         ENDIF
         nBad += Bad( n )
      NEXT
      dbCloseArea()
   NEXT

   RETURN nBad

STATIC FUNCTION Bad( n )
   RETURN iif( Eof() .OR. ( FIELD->T == n .AND. FIELD->N == RecNo() / 4 .AND. ;
      FIELD->K == StrZero( RecNo() * 7 % N_RECS, 10 ) ), 0, 1 )
