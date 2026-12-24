/*
 * Threads of one program working on the SAME tables, opened and closed all the time
 *
 * Known results: every append is there once, the counters are the sum of all threads,
 * each report finds just the lines of its thread, each index is complete and in order.
 *
 * test_mt_tables host:port|DBFCDX seed steps threads
 */
#ifndef NO_LETO_SET
#include "rddleto.ch"
#endif
REQUEST LETO
REQUEST DBFCDX
STATIC s_drv, s_bad := 0, s_msg := "", s_mtx
THREAD STATIC s_n
STATIC FUNCTION Rnd( n )
   s_n := hb_bitAnd( s_n * 16807 + 11, 0x7FFFFFFF )
RETURN hb_bitAnd( Int( hb_bitShift( s_n, -8 ) % n ), 0xFFFFFF )
PROCEDURE Bad( c )
   hb_mutexLock( s_mtx )
   IF ++s_bad < 6
      s_msg += c + Chr( 10 )
   ENDIF
   hb_mutexUnlock( s_mtx )
RETURN
PROCEDURE Main( cPath, cSeed, cSteps, cThr )
   LOCAL i, n := Val( cThr ), a, aT := {}, x, nCnt, aSum := { 0, 0, 0 }, nDel
   s_mtx := hb_mutexCreate()
   s_drv := iif( cPath == "DBFCDX", "DBFCDX", "LETO" )
   IF s_drv == "LETO" .AND. leto_Connect( cPath ) < 0
      ? "no connect"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   rddSetDefault( s_drv )
   Set( 1004, .F. )
   x := "s" + cSeed + "_"
   dbCreate( x + "c", { { "K", "C", 4, 0 }, { "N", "N", 10, 0 } } )
   dbUseArea( .T.,, x + "c", "CNT", .F. )
   FOR i := 1 TO 10
      dbAppend()
      FIELD->K := StrZero( i, 4 )
   NEXT
   INDEX ON FIELD->K TAG K TO ( x + "c" )
   dbCloseArea()
   dbCreate( x + "l", { { "T", "N", 3, 0 }, { "I", "N", 8, 0 }, { "K", "C", 8, 0 }, { "D", "L", 1, 0 } } )
   dbUseArea( .T.,, x + "l", "LG", .F. )
   INDEX ON StrZero( FIELD->T, 3 ) + StrZero( FIELD->I, 8 ) TAG A TO ( x + "l" )
   INDEX ON FIELD->K TAG B TO ( x + "l" )
   INDEX ON FIELD->I TAG C TO ( x + "l" ) FOR FIELD->I % 2 == 0
   dbCloseArea()
   FOR i := 1 TO n
      AAdd( aT, hb_threadStart( @Work(), x, i, Val( cSeed ), Val( cSteps ) ) )
   NEXT
   FOR i := 1 TO n
      a := NIL
      hb_threadJoin( aT[ i ], @a )
      IF ! HB_ISARRAY( a )
         Bad( "thread died" )
      ELSE
         aSum[ 1 ] += a[ 1 ]
         aSum[ 2 ] += a[ 2 ]
         aSum[ 3 ] += a[ 3 ]
      ENDIF
   NEXT
   Set( _SET_DELETED, .F. )
   dbUseArea( .T.,, x + "c", "CNT", .T. )
   nCnt := 0
   dbEval( {|| nCnt += FIELD->N } )
   IF nCnt != aSum[ 1 ]
      Bad( "counters " + hb_ntos( nCnt ) + " expected " + hb_ntos( aSum[ 1 ] ) )
   ENDIF
   dbCloseArea()
   dbUseArea( .T.,, x + "l", "LG", .T. )
   ordListAdd( x + "l" )
   IF LastRec() != aSum[ 2 ]
      Bad( "records " + hb_ntos( LastRec() ) + " expected " + hb_ntos( aSum[ 2 ] ) )
   ENDIF
   nDel := 0
   ordSetFocus( 0 )
   dbGoTop()
   DO WHILE ! Eof()
      IF Deleted()
         nDel++
      ENDIF
      dbSkip()
   ENDDO
   IF nDel != aSum[ 3 ]
      Bad( "deleted " + hb_ntos( nDel ) + " expected " + hb_ntos( aSum[ 3 ] ) )
   ENDIF
   FOR i := 1 TO 3
      Keys( i )
   NEXT
   dbCloseAll()
   ? "seed", cSeed, "bad threads:", hb_ntos( s_bad ), "of", hb_ntos( n ), "dbfcdx: 0 appends", hb_ntos( aSum[ 2 ] ), "counts", hb_ntos( aSum[ 1 ] ), "deleted", hb_ntos( aSum[ 3 ] ), ""
   ? s_msg
RETURN
STATIC PROCEDURE Keys( i )
   LOCAL n := 0, nExp := 0, xLast, xKey
   ordSetFocus( 0 )
   dbGoTop()
   DO WHILE ! Eof()
      IF i < 3 .OR. FIELD->I % 2 == 0
         nExp++
      ENDIF
      dbSkip()
   ENDDO
   ordSetFocus( i )
   dbGoTop()
   DO WHILE ! Eof()
      xKey := iif( i == 1, StrZero( FIELD->T, 3 ) + StrZero( FIELD->I, 8 ), iif( i == 2, FIELD->K, FIELD->I ) )
      IF xLast != NIL .AND. xLast > xKey
         Bad( "tag " + hb_ntos( i ) + " wrong order at " + hb_ntos( RecNo() ) )
      ENDIF
      xLast := xKey
      n++
      dbSkip()
   ENDDO
   IF n != nExp
      Bad( "tag " + hb_ntos( i ) + " keys " + hb_ntos( n ) + " expected " + hb_ntos( nExp ) )
   ENDIF
RETURN
STATIC FUNCTION Work( x, nT, nSeed, nSteps )
   LOCAL i, op, k, n, nCnt := 0, nApp := 0, nDel := 0, oE
   s_n := hb_bitAnd( nSeed * 7919 + nT * 104729, 0xFFFFFF )
   rddSetDefault( s_drv )
   BEGIN SEQUENCE WITH {| e | Break( e ) }
   FOR i := 1 TO nSteps
      op := Rnd( 6 )
      Set( _SET_DELETED, Rnd( 2 ) == 0 )
      DO CASE
      CASE op <= 1        /* voucher number */
         dbUseArea( .T.,, x + "c", "CNT", .T. )
         ordListAdd( x + "c" )
         k := StrZero( 1 + Rnd( 10 ), 4 )
         IF ! dbSeek( k )
            Bad( "seek counter" )
         ENDIF
         DO WHILE ! dbRLock()
            hb_idleSleep( 0.001 )
         ENDDO
         n := FIELD->N
         FIELD->N := n + 1
         dbCommit()
         dbUnlock()
         nCnt++
         dbCloseArea()
      CASE op <= 3        /* voucher lines */
         dbUseArea( .T.,, x + "l", "LG", .T. )
         ordListAdd( x + "l" )
         FOR k := 1 TO 3
            dbAppend()
            IF NetErr()
               Bad( "append" )
            ENDIF
            FIELD->T := nT
            FIELD->I := ++nApp
            FIELD->K := Chr( 65 + Rnd( 26 ) ) + StrZero( Rnd( 9999 ), 4 )
            dbCommit()
            dbUnlock()
         NEXT
         dbCloseArea()
      CASE op == 4        /* change of a key, or delete, of an own line */
         IF nApp > 0
            dbUseArea( .T.,, x + "l", "LG", .T. )
            ordListAdd( x + "l" )
            k := 1 + Rnd( nApp )
            Set( _SET_DELETED, .F. )
            IF ! dbSeek( StrZero( nT, 3 ) + StrZero( k, 8 ) )
               Bad( "own line not found " + hb_ntos( k ) )
            ELSEIF dbRLock()
               IF FIELD->T != nT .OR. FIELD->I != k
                  Bad( "other record" )
               ENDIF
               FIELD->K := Chr( 65 + Rnd( 26 ) ) + StrZero( Rnd( 9999 ), 4 )
               IF Rnd( 3 ) == 0 .AND. ! Deleted()
                  dbDelete()
                  nDel++
               ENDIF
               dbCommit()
               dbUnlock()
            ELSE
               Bad( "own line locked" )
            ENDIF
            dbCloseArea()
         ENDIF
      CASE op == 5        /* report over the own lines */
         dbUseArea( .T.,, x + "l", "LG", .T. )
         ordListAdd( x + "l" )
         dbSeek( StrZero( nT, 3 ), .T. )
         n := 0
         DO WHILE ! Eof() .AND. FIELD->T == nT
            n++
            dbSkip()
         ENDDO
         IF n != iif( Set( _SET_DELETED ), nApp - nDel, nApp )
            Bad( "report " + hb_ntos( n ) + " of " + hb_ntos( nApp ) + " deleted " + hb_ntos( nDel ) + iif( Set( _SET_DELETED ), " D", "" ) )
         ENDIF
         dbCloseArea()
      ENDCASE
   NEXT
   RECOVER USING oE
      Bad( "error " + hb_CStr( oE:Description ) + " " + hb_CStr( oE:Operation ) + " " + hb_ntos( oE:SubCode ) )
   END SEQUENCE
   dbCloseAll()
RETURN { nCnt, nApp, nDel }
