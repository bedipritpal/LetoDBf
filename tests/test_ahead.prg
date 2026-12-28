/*
 * Answers that USE and OrdListAdd() bring ahead: index bag and bottom record
 * and with dbExists() the USE ( LETOF_OPENBAG(), LETOF_BOTTOMPREFETCH(),
 * LETOF_EXISTSUSE() ), all off by default.
 * They must never hide what another thread of the same program has written,
 * and be asked again after 100 ms. A second program is not known to the client:
 * within 100 ms DbGoBottom() may show the record that was the last one at USE;
 * a lock, or DbGoBottom() after any request, shows the current state.
 *
 * Build:  hbmk2 test_ahead.prg -mt -gtcgi rddleto.hbc ( or -L<lib> -lrddleto )
 * Set LETO_TEST_ADDR=//host:port/ to a disposable server, with
 * EnableAnyExt = 1 and No_Save_WA = 1 in letodb.ini.
 * "test_ahead" expects all off, as without a setting; "test_ahead on" expects
 * all on, by Open_Bag, Bottom_Prefetch and Exists_Use = 1 in letodb.ini or by the
 * environment. The results must be the same.
 * Ends with "ALL PASSED" and errorlevel 0.
 */
#define THREADS  6
#define ROUNDS   60

REQUEST LETO

STATIC s_nFail := 0
STATIC s_hMutex, s_hGo, s_hDone

PROCEDURE Main( cMode )

   LOCAL cAddr := GetEnv( "LETO_TEST_ADDR" ), lOn := ( hb_defaultValue( cMode, "" ) == "on" )
   LOCAL aThreads := {}, i, nLast, lDouble := .F., hSeen := { => }

   IF Empty( cAddr ) .OR. leto_Connect( cAddr ) == -1
      ? "Set LETO_TEST_ADDR to a disposable server."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   rddSetDefault( "LETO" )
   Set( _SET_AUTOPEN, .F. )
   Set( _SET_EXCLUSIVE, .F. )
   s_hMutex := hb_mutexCreate()
   s_hGo := hb_mutexCreate()
   s_hDone := hb_mutexCreate()

   Check( "open bag is " + iif( lOn, "on", "off" ), LETOF_OPENBAG() == lOn )
   Check( "bottom prefetch is " + iif( lOn, "on", "off" ), LETOF_BOTTOMPREFETCH() == lOn )
   Check( "open with dbExists() is " + iif( lOn, "on", "off" ), LETOF_EXISTSUSE() == lOn )

   dbCreate( "ahead", { { "NR", "N", 8, 0 }, { "WHO", "N", 4, 0 } } )
   USE ahead EXCLUSIVE
   dbAppend()
   FIELD->NR := 1
   INDEX ON FIELD->NR TAG NR TO "ahead.z01"
   dbCloseArea()
   Open()  /* learns the extension of the bag */
   dbCloseArea()

   /* another thread appends between USE and DbGoBottom() */
   hb_threadDetach( hb_threadStart( @Writer() ) )
   FOR i := 1 TO 20
      Open()
      hb_mutexNotify( s_hGo, i + 1 )
      hb_mutexSubscribe( s_hDone )
      dbGoBottom()
      IF FIELD->NR != i + 1
         EXIT
      ENDIF
      dbCloseArea()
   NEXT
   Check( "append by a thread before DbGoBottom() is seen", i == 21 )
   dbCloseAll()

   /* the same after USE, before OrdListAdd() */
   FOR i := 21 TO 40
      USE ahead NEW
      hb_mutexNotify( s_hGo, i + 1 )
      hb_mutexSubscribe( s_hDone )
      ordListAdd( "ahead.z01" )
      dbGoBottom()
      IF FIELD->NR != i + 1
         EXIT
      ENDIF
      dbCloseArea()
   NEXT
   Check( "append by a thread before OrdListAdd() is seen", i == 41 )
   dbCloseAll()

   /* the same between dbExists() and USE, after it has learned this USE */
   FOR i := 41 TO 60
      Learn()
      dbExists( "ahead.dbf" )
      hb_mutexNotify( s_hGo, i + 1 )
      hb_mutexSubscribe( s_hDone )
      USE ahead NEW
      IF FIELD->WHO != i + 1  /* first record, written too */
         EXIT
      ENDIF
      ordListAdd( "ahead.z01" )
      dbGoBottom()
      IF FIELD->NR != i + 1
         EXIT
      ENDIF
      dbCloseArea()
   NEXT
   Check( "write by a thread between dbExists() and USE is seen", i == 61 )
   dbCloseAll()
   hb_mutexNotify( s_hGo, 0 )
   hb_mutexSubscribe( s_hDone )

   /* next number from the last record: opened first, then the mutex, no lock */
   FOR i := 1 TO THREADS
      AAdd( aThreads, hb_threadStart( @Numbers(), i ) )
   NEXT
   AEval( aThreads, {| p | hb_threadJoin( p ) } )
   USE ahead NEW
   nLast := 0
   DO WHILE ! Eof()
      IF FIELD->NR $ hSeen
         lDouble := .T.
      ENDIF
      hSeen[ FIELD->NR ] := .T.
      nLast := Max( nLast, FIELD->NR )
      dbSkip()
   ENDDO
   Check( "numbers by " + hb_ntos( THREADS ) + " threads: none double, none lost", ! lDouble .AND. ;
          nLast == LastRec() .AND. LastRec() == 61 + THREADS * ROUNDS )
   dbCloseAll()

   /* old after 100 ms, by a second connection of this thread's program */
   Open()
   hb_idleSleep( 0.15 )
   dbGoBottom()
   Check( "right after a pause", FIELD->NR == nLast )

   /* a lock always reads the record again */
   Check( "lock", dbRLock() .AND. FIELD->NR == nLast )
   dbCloseAll()
   dbDrop( "ahead.dbf", "ahead.z01" )

   ? iif( s_nFail == 0, "ALL PASSED", hb_ntos( s_nFail ) + " FAILED" )
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )
   RETURN

STATIC PROCEDURE Learn()
   LOCAL n
   FOR n := 1 TO 3
      dbExists( "ahead.dbf" )
      USE ahead NEW
      dbCloseArea()
   NEXT
   RETURN

STATIC PROCEDURE Open()
   USE ahead NEW
   IF dbExists( "ahead.z01" )
      ordListAdd( "ahead.z01" )
      ordListClear()
      ordListAdd( "ahead.z01" )
      ordSetFocus( 1 )
   ENDIF
   RETURN

STATIC PROCEDURE Writer()
   LOCAL nNr
   Set( _SET_AUTOPEN, .F. )
   USE ahead NEW SHARED
   ordListAdd( "ahead.z01" )
   DO WHILE hb_mutexSubscribe( s_hGo, , @nNr ) .AND. nNr > 0
      dbAppend()
      FIELD->NR := nNr
      dbCommit()
      dbUnlock()
      dbGoto( 1 )
      dbRLock()
      FIELD->WHO := nNr
      dbCommit()
      dbUnlock()
      hb_mutexNotify( s_hDone )
   ENDDO
   dbCloseArea()
   hb_mutexNotify( s_hDone )
   RETURN

STATIC PROCEDURE Numbers( nWho )
   LOCAL i, nNr
   Set( _SET_AUTOPEN, .F. )
   FOR i := 1 TO ROUNDS
      Open()
      hb_mutexLock( s_hMutex )
      dbGoBottom()
      nNr := FIELD->NR + 1
      dbAppend()
      FIELD->NR := nNr
      FIELD->WHO := nWho
      dbCommit()
      dbUnlock()
      hb_mutexUnlock( s_hMutex )
      dbCloseArea()
   NEXT
   RETURN

STATIC PROCEDURE Check( cWhat, lOk )
   ? iif( lOk, "ok   ", "FAIL " ) + cWhat
   IF ! lOk
      s_nFail++
   ENDIF
   RETURN
