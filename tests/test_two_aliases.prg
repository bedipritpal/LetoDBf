/*
 * One table open under two aliases in one program. What is written through one
 * alias must be there when the other alias moves next, as with DBFCDX, also if
 * the other one holds records which it has read ahead.
 *
 *    hbmk2 test_two_aliases ../letodb.hbc
 *    test_two_aliases [ host:port/[dir/] ] [ local dir/ ] [ runs ] [ steps ] [ first run ]
 *
 * Give the server without a leading "//". The errorlevel is 1 for a difference.
 * Each run does the same random steps with DBFCDX and with LETO. Two checks:
 *    stale   the record which an alias shows after a move is not as it was
 *            written last by this program
 *    differs LETO is at another record or has other flags than DBFCDX
 * An alias whose current record got another key through the other alias goes to
 * that record again: else DBFCDX skips from the place of the old key, and LETO
 * from the place of the new one.
 * At last two threads, each with its own connection, which take turns.
 */

#include "dbinfo.ch"
#include "ord.ch"
#include "hbthread.ch"

REQUEST LETO
REQUEST DBFCDX

STATIC s_nSeed

PROCEDURE Main( cServer, cLocal, cRuns, cSteps, cFirst )

   LOCAL nRuns := Val( hb_defaultValue( cRuns, "60" ) )
   LOCAL nSteps := Val( hb_defaultValue( cSteps, "300" ) )
   LOCAL nRun := Val( hb_defaultValue( cFirst, "1" ) )
   LOCAL nLast := nRun + nRuns - 1
   LOCAL aDbf, aLeto, n, nStale := 0, nStaleDbf := 0, nDiff := 0, nMoves := 0, nThreads

   cServer := "//" + hb_defaultValue( cServer, "127.0.0.1:2812/" )
   cLocal := hb_defaultValue( cLocal, hb_DirTemp() )

   IF leto_Connect( cServer ) < 0
      ? "no connection to", cServer, leto_Connect_Err( .T. )
      ErrorLevel( 2 )
      RETURN
   ENDIF

   FOR nRun := nRun TO nLast
      aDbf := Walk( "DBFCDX", cLocal, nRun, nSteps, @nStaleDbf )
      aLeto := Walk( "LETO", cServer, nRun, nSteps, @nStale )
      nMoves += Len( aLeto )
      FOR n := 1 TO Len( aDbf )
         IF ! aDbf[ n ] == aLeto[ n ]
            nDiff++
            IF nDiff <= 10
               ? "run", hb_ntos( nRun ), "step", hb_ntos( n )
               ? "   DBFCDX", aDbf[ n ]
               ? "   LETO  ", aLeto[ n ]
            ENDIF
            EXIT  /* what follows may only be a consequence */
         ENDIF
      NEXT
   NEXT
   ? hb_ntos( nMoves ), "steps, stale:", hb_ntos( nStale ), "( DBFCDX", hb_ntos( nStaleDbf ) + " ), runs that differ:", hb_ntos( nDiff )

   nThreads := Threads( cServer, 2000 )
   ? "two threads, stale:", hb_ntos( nThreads )

   ? iif( nStale + nDiff + nThreads == 0, "PASS", "FAIL" )
   ?
   ErrorLevel( iif( nStale + nDiff + nThreads == 0, 0, 1 ) )

   RETURN

STATIC FUNCTION Rnd( n )

   s_nSeed := hb_bitAnd( s_nSeed * 16807 + 11, 0x7FFFFFFF )

   RETURN Int( hb_bitShift( s_nSeed, -8 ) % n )

STATIC FUNCTION Walk( cRdd, cPath, nRun, nSteps, nStale )

   LOCAL cT := cPath + "twoalias"
   LOCAL i, x, n, cLog, aLog := {}, aData := {}, lMoved

   s_nSeed := nRun * 7919 + 77
   Set( _SET_DELETED, .F. )

   dbCreate( cT, { { "ID", "N", 6, 0 }, { "K", "N", 4, 0 }, { "V", "N", 8, 0 } }, cRdd )
   dbUseArea( .T., cRdd, cT, "AA", .F. )
   FOR i := 1 TO 60
      dbAppend()
      FIELD->ID := i
      FIELD->K := Rnd( 50 )
      FIELD->V := 0
      AAdd( aData, { FIELD->K, 0, .F. } )
   NEXT
   INDEX ON FIELD->K TAG K TO ( cT )
   dbCloseArea()

   FOR i := 1 TO 2
      dbUseArea( .T., cRdd, cT, iif( i == 1, "AA", "BB" ), .T. )
      ordListClear()
      ordListAdd( cT )
      ordSetFocus( iif( nRun % 2 == 0, "K", 0 ) )
      dbGoTop()
   NEXT

   FOR i := 1 TO nSteps
      dbSelectArea( iif( Rnd( 2 ) == 0, "AA", "BB" ) )
      x := Rnd( 20 )
      cLog := hb_ntos( i ) + " " + Alias() + " " + hb_ntos( x ) + ":"
      lMoved := .T.
      DO CASE
      CASE x == 0
         dbGoTop()
      CASE x == 1
         dbGoBottom()
      CASE x <= 6
         n := Rnd( 7 ) - 3
         dbSkip( iif( n == 0 .AND. Eof(), 1, n ) )
      CASE x <= 9
         dbGoto( 1 + Rnd( LastRec() ) )
      CASE x == 10
         IF ! Eof()  /* DBFCDX would stay Eof(), but at the record which another alias appended */
            dbSkip( 0 )
         ENDIF
      CASE x == 11
         cLog += hb_CStr( LastRec() ) + "," + hb_CStr( ordKeyCount() )
      CASE x == 12
         IF dbAppend()
            FIELD->ID := RecNo()
            FIELD->K := Rnd( 50 )
            FIELD->V := i
            AAdd( aData, { FIELD->K, i, .F. } )
            Done( Rnd( 3 ) )
         ENDIF
      OTHERWISE
         n := RecNo()
         IF ! Eof() .AND. dbRLock( n )
            IF x <= 16
               FIELD->V := i
               aData[ n, 2 ] := i
            ELSEIF x == 17
               FIELD->K := Rnd( 50 )
               aData[ n, 1 ] := FIELD->K
            ELSEIF aData[ n, 3 ]
               dbRecall()
               aData[ n, 3 ] := .F.
            ELSE
               dbDelete()
               aData[ n, 3 ] := .T.
            ENDIF
            Done( Rnd( 3 ) )
            IF x == 17
               dbSelectArea( iif( Alias() == "AA", "BB", "AA" ) )
               IF ! Eof() .AND. RecNo() == n
                  dbGoto( n )
               ENDIF
            ENDIF
         ENDIF
         lMoved := .F.
      ENDCASE
      IF lMoved
         cLog += iif( Eof(), "E", hb_ntos( RecNo() ) ) + iif( Bof(), "B", "" )
         IF ! Eof() .AND. x != 11
            n := RecNo()
            IF FIELD->K != aData[ n, 1 ] .OR. FIELD->V != aData[ n, 2 ] .OR. Deleted() != aData[ n, 3 ]
               nStale++
               cLog += " stale"
            ENDIF
         ENDIF
      ENDIF
      AAdd( aLog, cLog )
   NEXT

   dbSelectArea( "BB" )
   dbCloseArea()
   dbSelectArea( "AA" )
   dbCloseArea()
   dbDrop( cT,, cRdd )

   RETURN aLog

/* ways to end a change; all of them make it visible to others */
STATIC PROCEDURE Done( n )

   DO CASE
   CASE n == 0
      dbCommit()
      dbUnlock()
   CASE n == 1
      dbUnlock()
   OTHERWISE
      dbCommit()
      dbRUnlock( RecNo() )
   ENDCASE

   RETURN

/* the main thread writes, the other one reads after it: both know the order */
STATIC FUNCTION Threads( cServer, nSteps )

   LOCAL cT := cServer + "twothread"
   LOCAL hGo := hb_mutexCreate(), hBack := hb_mutexCreate()
   LOCAL i, nRec, nStale := 0, xAnswer, pThread

   dbCreate( cT, { { "V", "N", 8, 0 } }, "LETO" )
   dbUseArea( .T., "LETO", cT, "TT", .T. )
   FOR i := 1 TO 20
      dbAppend()
      FIELD->V := 0
   NEXT
   dbCommit()
   dbUnlock()

   pThread := hb_threadStart( HB_THREAD_INHERIT_PUBLIC, @Reader(), cServer, cT, hGo, hBack )
   FOR i := 1 TO nSteps
      nRec := 1 + i % 20
      dbGoto( nRec )
      dbRLock( nRec )
      FIELD->V := i
      dbCommit()
      dbRUnlock( nRec )
      hb_mutexNotify( hGo, { nRec, i } )
      hb_mutexSubscribe( hBack,, @xAnswer )
      IF xAnswer != i
         nStale++
      ENDIF
   NEXT
   hb_mutexNotify( hGo, NIL )
   hb_threadJoin( pThread )
   TT->( dbCloseArea() )
   dbDrop( cT,, "LETO" )

   RETURN nStale

STATIC PROCEDURE Reader( cServer, cT, hGo, hBack )

   LOCAL xWhat, xValue

   leto_Connect( cServer )
   dbUseArea( .T., "LETO", cT, "TR", .T. )
   DO WHILE hb_mutexSubscribe( hGo,, @xWhat ) .AND. xWhat != NIL
      dbGoto( xWhat[ 1 ] )
      xValue := FIELD->V
      dbGoTop()
      dbSkip( 1 )                     /* reads ahead, before the next change */
      hb_mutexNotify( hBack, xValue )
   ENDDO
   dbCloseArea()

   RETURN
