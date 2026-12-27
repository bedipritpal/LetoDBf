/*
 * Threads of one program, compared step by step with DBFCDX
 *
 * Each thread does the same random work on its own tables, with the same aliases
 * and workarea numbers as all others: moves, seeks, filters, relations, scopes,
 * temporary tables with an index, changes, SET DELETED, SET EXACT, open and close.
 * First once with DBFCDX and once with LETO alone, then with LETO in all threads.
 *
 * test_mt_mix host:port seed steps threads
 */
#ifndef NO_LETO_SET
#include "rddleto.ch"
#endif
REQUEST LETO
REQUEST DBFCDX
THREAD STATIC s_n, s_cOut, s_drv
STATIC FUNCTION Rnd( n )
   s_n := hb_bitAnd( s_n * 16807 + 11, 0x7FFFFFFF )
RETURN hb_bitAnd( Int( hb_bitShift( s_n, -8 ) % n ), 0xFFFFFF )
PROCEDURE Main( cPath, cSeed, cSteps, cThr )
   LOCAL i, n := Val( cThr ), aRef := {}, aT := {}, x, nBad := 0, nBad1 := 0, aLeto := {}
   IF leto_Connect( cPath ) < 0
      ? "no connect"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   SET( 1004, .F. )
   FOR i := 1 TO n
      hb_threadJoin( hb_threadStart( @Walk(), "DBFCDX", "m", hb_ntos( Val( cSeed ) + i ), cSteps ), @x )
      AAdd( aRef, x )
      hb_threadJoin( hb_threadStart( @Walk(), "LETO", "a", hb_ntos( Val( cSeed ) + i ), cSteps ), @x )
      AAdd( aLeto, hb_defaultValue( x, "NIL" ) )
      nBad1 += Diff( "alone, thread " + hb_ntos( i ) + " seed " + cSeed, aRef[ i ], aLeto[ i ], .T. )
   NEXT
   FOR i := 1 TO n
      AAdd( aT, hb_threadStart( @Walk(), "LETO", "m", hb_ntos( Val( cSeed ) + i ), cSteps ) )
   NEXT
   FOR i := 1 TO n
      x := NIL
      hb_threadJoin( aT[ i ], @x )
      nBad += Diff( "THREADS, thread " + hb_ntos( i ) + " seed " + cSeed, aLeto[ i ], hb_defaultValue( x, "NIL" ), .F. )
   NEXT
   ? "seed", cSeed, "bad threads:", hb_ntos( nBad ), "alone against dbfcdx:", hb_ntos( nBad1 ), "steps", cSteps, "bytes", Len( aRef[ 1 ] ), ""
RETURN
STATIC FUNCTION Diff( cWhat, c1, c2, lCore )
   LOCAL a := hb_ATokens( c1, Chr( 10 ) ), b := hb_ATokens( c2, Chr( 10 ) ), j, x, y
   FOR j := 1 TO Max( Len( a ), Len( b ) )
      x := iif( j > Len( a ), "-", a[ j ] )
      y := iif( j > Len( b ), "-", b[ j ] )
      IF lCore
         x := Left( x, hb_At( "~", x + "~" ) - 1 )
         y := Left( y, hb_At( "~", y + "~" ) - 1 )
      ENDIF
      IF !( x == y )
         ? "DIFF", cWhat, Chr( 10 ) + " before:", iif( j > 1, a[ j - 1 ], "" ), Chr( 10 ) + " right :", x, Chr( 10 ) + " got   :", y
         RETURN 1
      ENDIF
   NEXT
RETURN 0
STATIC PROCEDURE Fill( cFile, cAlias, nRec )
   LOCAL i
   dbCreate( cFile, { { "ID", "N", 6, 0 }, { "NAME", "C", 6, 0 }, { "K", "N", 4, 0 }, { "V", "N", 8, 0 } }, s_drv )
   dbUseArea( .T., s_drv, cFile, cAlias, .F. )
   FOR i := 1 TO nRec
      dbAppend()
      FIELD->ID := i
      FIELD->NAME := Chr( 65 + Rnd( 8 ) ) + iif( Rnd( 3 ) == 0, "", Chr( 65 + Rnd( 8 ) ) )
      FIELD->K := Rnd( 25 )
      FIELD->V := Rnd( 1000 )
      IF Rnd( 5 ) == 0
         dbDelete()
      ENDIF
   NEXT
   INDEX ON FIELD->ID TAG ID TO ( cFile )
   INDEX ON FIELD->NAME + Str( FIELD->ID, 6 ) TAG NAME TO ( cFile )
   INDEX ON Str( FIELD->K, 4 ) + Str( FIELD->ID, 6 ) TAG K TO ( cFile ) FOR FIELD->K > 3
   dbCloseArea()
RETURN
STATIC PROCEDURE Opn( cPath )
   dbUseArea( .T., s_drv, cPath + "c", "CH", .T. )
   ordListAdd( cPath + "c" )
   ordSetFocus( "ID" )
   dbUseArea( .T., s_drv, cPath + "p", "PA", .T. )
   ordListAdd( cPath + "p" )
RETURN
/* every tag against the table itself, all records */
STATIC FUNCTION Check()
   LOCAL c := "", i, n, nKeys, xLast, xKey, lDel := Set( _SET_DELETED ), nBad := 0, nFor
   SET( _SET_DELETED, .F. )
   dbClearFilter()
   FOR i := 1 TO 3
      ordSetFocus( 0 )
      nFor := 0
      dbGoTop()
      DO WHILE ! Eof()
         IF i < 3 .OR. FIELD->K > 3
            nFor++
         ENDIF
         dbSkip()
      ENDDO
      ordSetFocus( i )
      ordScope( 0, NIL )
      ordScope( 1, NIL )
      nKeys := 0
      xLast := NIL
      dbGoTop()
      DO WHILE ! Eof()
         xKey := iif( i == 1, FIELD->ID, iif( i == 2, FIELD->NAME, Str( FIELD->K, 4 ) ) )
         IF xLast != NIL .AND. xLast > xKey
            nBad++
         ENDIF
         xLast := xKey
         nKeys++
         dbSkip()
      ENDDO
      c += hb_ntos( nKeys ) + iif( nKeys == nFor, " ok ", " KEYS MISSING OR DOUBLE " + hb_ntos( nFor ) + " " )
   NEXT
   SET( _SET_DELETED, lDel )
RETURN c + iif( nBad == 0, "", "WRONG ORDER " + hb_ntos( nBad ) )
STATIC FUNCTION Walk( cDrv, cPath, cSeed, cSteps )
   LOCAL cX, i, op, x, y, nSteps := Val( cSteps ), cL, lRel := .F., o, cT, lFlt := .F.
   PRIVATE m_nMin := 0
   s_drv := cDrv
   rddSetDefault( cDrv )
   s_n := hb_bitAnd( Int( Val( cSeed ) ) * 7919 + 77, 0xFFFFFF )
   s_cOut := ""
   cPath += cSeed + "_"
   SET( _SET_DELETED, .F. )
   Fill( cPath + "c", "CH", 25 )
   Fill( cPath + "p", "PA", 120 )
   Opn( cPath )
   FOR i := 1 TO nSteps
      op := Rnd( 34 )
      cX := ""
      cL := hb_ntos( i ) + ":" + hb_ntos( op ) + " [" + iif( Set( _SET_DELETED ), "D", "" ) + iif( Set( _SET_EXACT ), "X", "" ) + iif( lRel, "R", "" ) + " o" + hb_ntos( ordNumber() ) + iif( Empty( dbFilter() ) .AND. lFlt, "blk", iif( "m_nMin" $ dbFilter(), " memvar", " " + dbFilter() ) ) + "]"
      BEGIN SEQUENCE WITH {| e | Break( e ) }
      DO CASE
      CASE op == 0
         dbGoTop()
      CASE op == 1
         dbGoBottom()
      CASE op <= 4
         x := Rnd( 9 ) - 4
         dbSkip( x )
      CASE op == 5
         dbSkip( Rnd( 60 ) - 30 )
      CASE op == 6 .AND. "m_nMin" $ dbFilter()
         m_nMin := Rnd( 20 )
         dbGoTop()
      CASE op <= 7
         dbGoto( 1 + Rnd( 118 ) )
      CASE op <= 9
         IF ordNumber() == 2
            x := Chr( 65 + Rnd( 8 ) )
            y := dbSeek( x, .T. )
            cX += hb_CStr( y )
         ELSEIF ordNumber() == 1
            y := dbSeek( Rnd( 130 ), .T. )
            cX += hb_CStr( y )
         ELSEIF ordNumber() == 3
            y := dbSeek( Str( Rnd( 26 ), 4 ), .T. )
            cX += hb_CStr( y )
         ENDIF
      CASE op == 10
         ordSetFocus( Rnd( 4 ) )
         dbGoTop()
      CASE op == 11
         x := Rnd( 8 )
         lFlt := x == 2 .OR. x == 4    /* evaluated by the client: ordKeyNo() at the server can't know it */
         DO CASE
         CASE x == 0
            SET FILTER TO K > 8
         CASE x == 1
            SET FILTER TO PA->K > 8 .AND. PA->V < 800
         CASE x == 2
            dbSetFilter( {|| FIELD->K % 3 == 1 } )
         CASE x == 3
            SET FILTER TO NAME = "B"
         CASE x == 4
            SET FILTER TO CH->V < 500
         CASE x == 5          /* memvar of this thread, evaluated by the server */
            SET( _SET_FORCEOPT, .T. )
            m_nMin := Rnd( 20 )
            SET FILTER TO K > m_nMin
            SET( _SET_FORCEOPT, .F. )
         OTHERWISE
            dbClearFilter()
         ENDCASE
         dbGoTop()
      CASE op == 12
         x := Rnd( 2 ) == 0
         SET( _SET_DELETED, x )
         dbGoTop()
      CASE op == 13
         IF lRel
            SET RELATION TO
         ELSE
            x := Rnd( 2 )
            IF x == 0
               SET RELATION TO K INTO CH
            ELSE
               SET RELATION TO PA->K INTO CH
            ENDIF
         ENDIF
         lRel := ! lRel
         dbGoto( 1 + Rnd( 100 ) )
      CASE op == 14
         IF ordNumber() == 3
            IF Rnd( 2 ) == 0
               ordScope( 0, Str( 5, 4 ) )
               ordScope( 1, Str( 15, 4 ) )
            ELSE
               ordScope( 0, NIL )
               ordScope( 1, NIL )
            ENDIF
            dbGoTop()
         ENDIF
      CASE op <= 16
         IF ! Eof() .AND. RecNo() <= LastRec() .AND. dbRLock()
            FIELD->K := Rnd( 25 )
            FIELD->NAME := Chr( 65 + Rnd( 8 ) )
            dbCommit()
            dbUnlock()
         ENDIF
         dbGoto( RecNo() )
      CASE op == 17
         IF ! Eof() .AND. RecNo() <= LastRec() .AND. dbRLock()
            iif( Deleted(), dbRecall(), dbDelete() )
            dbCommit()
            dbUnlock()
         ENDIF
         dbGoTop()
      CASE op == 18
         IF LastRec() < 200
            dbAppend()
            FIELD->ID := LastRec()
            FIELD->NAME := Chr( 65 + Rnd( 8 ) )
            FIELD->K := Rnd( 25 )
            dbCommit()
            dbUnlock()
            dbGoto( LastRec() )
         ENDIF
      CASE op == 19
         dbSkip( 1 )
         dbSkip( 1 )
      CASE op == 20
         SET( _SET_EXACT, Rnd( 2 ) == 0 )
         dbGoTop()
      CASE op == 21
         CH->( dbGoto( 1 + Rnd( 25 ) ) )
      CASE op == 22
         x := 0
         dbEval( {|| x += PA->V } )
         cL += " s" + hb_ntos( x )
         dbGoTop()
      CASE op == 23
         COUNT TO x FOR PA->K > 10 .AND. V > 100
         cL += " n" + hb_ntos( x )
         dbGoTop()
         SUM V TO x FOR PA->K > 10 .AND. V > 100
         cL += " s" + hb_ntos( x )
         dbGoTop()
         AVERAGE V TO y FOR PA->K > 10 .AND. V > 100
         cL += " a" + hb_ntos( y )
         dbGoTop()
      CASE op == 24
         LOCATE FOR PA->V > 700
         cL += " f" + hb_CStr( Found() )
      CASE op == 25
         LOCATE FOR CH->V > 500
         cL += " f" + hb_CStr( Found() )
      CASE op == 26
         dbGoTop()
         IF ordNumber() > 0 .AND. ! Eof() .AND. ! lFlt
            cX += " kn" + hb_ntos( ordKeyNo() ) + " kc" + hb_ntos( ordKeyCount() )
         ENDIF
      CASE op == 27        /* temporary table with an index, filled from PA */
         cT := cPath + "t"
         x := { PA->( RecNo() ) }
         dbCreate( cT, { { "N", "N", 6, 0 }, { "C", "C", 6, 0 } }, s_drv )
         dbUseArea( .T., s_drv, cT, "TMP", .F. )
         FOR y := 1 TO 12
            dbAppend()
            TMP->N := Rnd( 100 )
            TMP->C := Chr( 65 + Rnd( 20 ) )
            IF Rnd( 3 ) == 0
               dbDelete()
            ENDIF
         NEXT
         INDEX ON TMP->C + Str( TMP->N, 6 ) TAG A TO ( cT ) FOR TMP->N > 20
         dbGoTop()
         cL += " tmp"
         DO WHILE ! TMP->( Eof() )
            cL += " " + RTrim( TMP->C ) + hb_ntos( TMP->N )
            TMP->( dbSkip() )
         ENDDO
         dbCloseArea()
         hb_dbDrop( cT, cT, s_drv )
         dbSelectArea( "PA" )
      CASE op == 28        /* same table once more */
         dbUseArea( .T., s_drv, cPath + "p", "PB", .T. )
         ordListAdd( cPath + "p" )
         ordSetFocus( "NAME" )
         dbGoTop()
         cL += " pb" + hb_ntos( PB->ID )
         dbSkip( 3 )
         cL += " " + hb_ntos( PB->ID )
         dbCloseArea()
         dbSelectArea( "PA" )
      CASE op == 29        /* close and open again, as Vouch does all the time */
         dbCloseAll()
         lRel := lFlt := .F.
         Opn( cPath )
      CASE op == 30        /* index rebuilt while it is open here only */
         IF Rnd( 4 ) == 0
            dbCloseAll()
            lRel := lFlt := .F.
            hb_dbDrop( cPath + "c",, s_drv )
            Fill( cPath + "c", "CH", 25 )
            Opn( cPath )
         ENDIF
      CASE op == 31
         ordSetFocus( 1 + Rnd( 3 ) )
         dbGoBottom()
         dbSkip( -2 )
      CASE op == 32        /* unlocked write must fail, in this thread */
         cL += " l" + hb_CStr( dbRLock( 1 + Rnd( 50 ) ) ) + hb_ntos( Len( dbRLockList() ) )
         dbUnlock()
      CASE op == 33
         IF Rnd( 5 ) == 0
            x := ordNumber()
            lRel := .F.
            SET RELATION TO
            cL += " check " + Check()
            lFlt := .F.
            ordSetFocus( x )
            dbGoTop()
         ENDIF
      ENDCASE
      RECOVER USING o
         cL += " ERR" + hb_ntos( o:subCode ) + hb_CStr( o:Description )
      END SEQUENCE
      s_cOut += cL + " | " + hb_ntos( RecNo() ) + " " + hb_CStr( Eof() ) + " " + hb_CStr( Deleted() ) + " " + hb_ntos( FIELD->ID ) + " " + FIELD->NAME + " " + hb_ntos( FIELD->K ) + " " + hb_ntos( CH->( RecNo() ) ) + " " + CH->NAME + "~" + cX + Chr( 10 )
   NEXT
   dbSelectArea( "PA" )
   SET RELATION TO
   s_cOut += "end p " + Check()
   dbSelectArea( "CH" )
   s_cOut += " c " + Check() + Chr( 10 )
   dbCloseAll()
RETURN s_cOut
