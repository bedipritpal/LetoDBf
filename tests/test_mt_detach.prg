/*
 * hb_dbDetach() / hb_dbRequest() with LETO work areas in a multi-threaded application.
 *
 * Covers:
 *  - detaching a work area with an unsaved record change ( GoCold )
 *  - requesting it in another thread, which uses the connection of the thread that opened it
 *  - several threads using requested areas while the owning thread keeps using its own
 *    tables over the same connection
 *  - a table opened in a thread that ends, handed over to the main thread
 *
 * build: hbmk2 test_mt_detach.prg ( tests/hbmk.hbm links with -mt )
 * run:   ./test_mt_detach 127.0.0.1:2812
 */

REQUEST LETO

#define N_WORKERS  4
#define N_LOOPS    300

PROCEDURE Main( cAddr )
   LOCAL cServer, aThreads := {}, i, xCargo, nSum, lOk

   IF Empty( cAddr )
      cAddr := "127.0.0.1:2812"
   ENDIF
   cServer := "//" + cAddr + "/"

   Check( leto_Connect( cServer ) >= 0, "connect" )
   rddSetDefault( "LETO" )

   /* 1. detach with pending change, request in another thread */
   dbCreate( cServer + "mtdet", { { "N", "N", 10, 0 }, { "C", "C", 20, 0 } } )
   USE ( cServer + "mtdet" ) ALIAS MTDET SHARED NEW
   FOR i := 1 TO 10
      dbAppend()
      FIELD->N := i
      FIELD->C := "main"
   NEXT
   dbCommit()
   dbUnlock()
   dbGoto( 1 )
   Check( dbRLock(), "lock record 1" )
   FIELD->C := "pending"                /* not yet written to server */
   Check( hb_dbDetach( "MTDET", "cargo1" ), "hb_dbDetach() with pending change" )
   Check( Select( "MTDET" ) == 0, "alias gone after detach" )

   hb_threadJoin( hb_threadStart( @ReadDetached(), cServer ), @lOk )
   Check( lOk == .T., "requested area works in other thread" )

   Check( hb_dbRequest( "MTDET", .T., @xCargo, 5 ), "request back in main thread" )
   Check( xCargo == "cargo2", "cargo from worker" )
   dbGoto( 1 )
   Check( RTrim( FIELD->C ) == "worker", "change done by worker seen in main" )
   dbGoBottom()
   Check( FIELD->N == 11, "record appended by worker seen in main" )
   dbCloseArea()

   /* 2. concurrent use: workers use requested areas, main thread its own table, one connection */
   FOR i := 1 TO N_WORKERS
      dbCreate( cServer + "mtw" + hb_ntos( i ), { { "N", "N", 10, 0 } } )
      USE ( cServer + "mtw" + hb_ntos( i ) ) ALIAS ( "MTW" + hb_ntos( i ) ) SHARED NEW
      Check( hb_dbDetach( "MTW" + hb_ntos( i ) ), "detach MTW" + hb_ntos( i ) )
      AAdd( aThreads, hb_threadStart( @Hammer(), "MTW" + hb_ntos( i ), i ) )
   NEXT
   dbCreate( cServer + "mtmain", { { "N", "N", 10, 0 } } )
   USE ( cServer + "mtmain" ) ALIAS MTMAIN SHARED NEW
   FOR i := 1 TO N_LOOPS
      dbAppend()
      FIELD->N := i
      dbUnlock()
      dbGoTop()
      Check( FIELD->N == 1, "main table first record while workers run" )
      dbGoBottom()
      Check( FIELD->N == i, "main table last record while workers run" )
   NEXT
   dbCloseArea()
   FOR i := 1 TO Len( aThreads )
      hb_threadJoin( aThreads[ i ], @lOk )
      Check( lOk == .T., "worker " + hb_ntos( i ) + " consistent" )
      Check( hb_dbRequest( "MTW" + hb_ntos( i ), .T.,, 5 ), "request MTW" + hb_ntos( i ) + " back" )
      nSum := 0
      dbEval( {|| nSum += FIELD->N } )
      Check( LastRec() == N_LOOPS .AND. nSum == i * N_LOOPS, "worker " + hb_ntos( i ) + " data at server" )
      dbCloseArea()
   NEXT

   /* 3. table opened by a thread with its own connection, thread ends, main uses it */
   hb_threadJoin( hb_threadStart( @OpenAndLeave(), cServer ) )
   Check( hb_dbRequest( "LEFT", .T.,, 5 ), "request area of ended thread" )
   Check( LastRec() == 3, "area of ended thread readable" )
   dbAppend()
   FIELD->N := 4
   dbCommit()
   dbUnlock()
   Check( LastRec() == 4, "area of ended thread writable" )
   dbCloseArea()

   leto_Disconnect()
   ? "MT detach/request test passed"
   RETURN

STATIC FUNCTION ReadDetached( cServer )
   LOCAL xCargo, lOk := .T., nId

   IF ! hb_dbRequest( "MTDET", .T., @xCargo, 5 )
      RETURN .F.
   ENDIF
   lOk := lOk .AND. xCargo == "cargo1"
   dbGoto( 1 )
   lOk := lOk .AND. RTrim( FIELD->C ) == "pending"
   FIELD->C := "worker"
   dbCommit()
   dbUnlock()
   dbAppend()
   FIELD->N := 11
   dbCommit()
   dbUnlock()

   /* a second connection of this thread sees what GoCold wrote to server */
   nId := leto_Connect( cServer )
   lOk := lOk .AND. nId >= 0
   USE ( cServer + "mtdet" ) ALIAS CHECKDET SHARED NEW
   dbGoto( 1 )
   lOk := lOk .AND. RTrim( FIELD->C ) == "worker" .AND. LastRec() == 11
   dbCloseArea()
   leto_Disconnect()

   dbSelectArea( "MTDET" )
   lOk := lOk .AND. hb_dbDetach( "MTDET", "cargo2" )
   RETURN lOk

STATIC FUNCTION Hammer( cAlias, nVal )
   LOCAL i, lOk

   IF ! hb_dbRequest( cAlias, .T.,, 5 )
      RETURN .F.
   ENDIF
   lOk := .T.
   FOR i := 1 TO N_LOOPS
      dbAppend()
      FIELD->N := nVal
      dbUnlock()
      dbGoTop()
      lOk := lOk .AND. FIELD->N == nVal
      dbGoBottom()
      lOk := lOk .AND. RecNo() == i .AND. FIELD->N == nVal
   NEXT
   dbCommit()
   RETURN hb_dbDetach( cAlias ) .AND. lOk

STATIC PROCEDURE OpenAndLeave( cServer )
   LOCAL i

   IF leto_Connect( cServer ) >= 0
      dbCreate( cServer + "mtleft", { { "N", "N", 10, 0 } } )
      USE ( cServer + "mtleft" ) ALIAS LEFT SHARED NEW
      FOR i := 1 TO 3
         dbAppend()
         FIELD->N := i
      NEXT
      dbCommit()
      dbUnlock()
      hb_dbDetach( "LEFT" )
   ENDIF
   RETURN

STATIC PROCEDURE Check( lOk, cTest )
   IF ! lOk
      ? "FAIL", cTest
      ErrorLevel( 1 )
      QUIT
   ENDIF
   RETURN
