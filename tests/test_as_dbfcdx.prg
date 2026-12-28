/*
 * The same random steps with DBFCDX and with LETO: the record, the flags, the
 * related child, and the key numbers must be the same after each step.
 *
 *    hbmk2 test_as_dbfcdx ../letodb.hbc
 *    test_as_dbfcdx [ host:port/[dir/] ] [ local dir/ ] [ runs ] [ steps ] [ first run ]
 *
 * Give the server without a leading "//". The errorlevel is 1 for a difference.
 */

#include "dbinfo.ch"
#include "ord.ch"

REQUEST LETO
REQUEST DBFCDX

STATIC s_nSeed

PROCEDURE Main( cServer, cLocal, cRuns, cSteps, cFirst )

   LOCAL nRuns := Val( hb_defaultValue( cRuns, "50" ) )
   LOCAL nSteps := Val( hb_defaultValue( cSteps, "200" ) )
   LOCAL nRun := Val( hb_defaultValue( cFirst, "1" ) )
   LOCAL nLast := nRun + nRuns - 1
   LOCAL aDbf, aLeto, n, nDiff := 0

   cServer := "//" + hb_defaultValue( cServer, "127.0.0.1:2812/" )
   cLocal := hb_defaultValue( cLocal, hb_DirTemp() )

   IF leto_Connect( cServer ) < 0
      ? "no connection to", cServer, leto_Connect_Err( .T. )
      ErrorLevel( 2 )
      RETURN
   ENDIF

   FOR nRun := nRun TO nLast
      aDbf := Walk( "DBFCDX", cLocal, nRun, nSteps )
      aLeto := Walk( "LETO", cServer, nRun, nSteps )
      FOR n := 1 TO Len( aDbf )
         IF ! aDbf[ n ] == aLeto[ n ]
            nDiff++
            ? "run", hb_ntos( nRun ), "step", hb_ntos( n )
            ? "   DBFCDX", aDbf[ n ]
            ? "   LETO  ", aLeto[ n ]
            EXIT  /* what follows may only be a consequence */
         ENDIF
      NEXT
   NEXT

   IF SumKeepsFilter( cServer )
      ? "ok: Leto_Sum() keeps the filter"
   ELSE
      nDiff++
      ? "FAIL: Leto_Sum() with a filter changes the filter of the table"
   ENDIF

   IF IndexAfterTemp( cServer )
      ? "ok: an index created after the use of a temporary table stays"
   ELSE
      nDiff++
      ? "FAIL: an index created after the use of a temporary table is lost"
   ENDIF

   ? iif( nDiff == 0, "PASS", "FAIL" ), hb_ntos( nRuns ), "runs of", hb_ntos( nSteps ), "steps,", hb_ntos( nDiff ), "with a difference"
   ?
   ErrorLevel( iif( nDiff == 0, 0, 1 ) )

   RETURN

STATIC FUNCTION Rnd( n )

   s_nSeed := hb_bitAnd( s_nSeed * 16807 + 11, 0x7FFFFFFF )

   RETURN Int( hb_bitShift( s_nSeed, -8 ) % n )

STATIC FUNCTION Walk( cRdd, cPath, nRun, nSteps )

   LOCAL cP := cPath + "asdbf_p", cC := cPath + "asdbf_c"
   LOCAL i, x, cLog, aLog := {}, lRel := .F., oErr, bFilter, cFilter

   s_nSeed := nRun * 7919 + 77
   Set( _SET_DELETED, .F. )

   dbCreate( cP, { { "ID", "N", 6, 0 }, { "NAME", "C", 8, 0 }, { "K", "N", 4, 0 } }, cRdd )
   dbCreate( cC, { { "K", "N", 4, 0 }, { "T", "C", 5, 0 } }, cRdd )

   dbUseArea( .T., cRdd, cC, "CH", .F. )
   FOR i := 1 TO 20
      dbAppend()
      FIELD->K := Rnd( 25 )
      FIELD->T := Chr( 65 + Rnd( 6 ) ) + hb_ntos( i )
   NEXT
   INDEX ON FIELD->K TAG K TO ( cC )
   dbCloseArea()

   dbUseArea( .T., cRdd, cP, "PA", .F. )
   FOR i := 1 TO 80
      dbAppend()
      FIELD->ID := i
      FIELD->NAME := Chr( 65 + Rnd( 8 ) ) + Chr( 65 + Rnd( 8 ) )
      FIELD->K := Rnd( 25 )
      IF Rnd( 6 ) == 0
         dbDelete()
      ENDIF
   NEXT
   INDEX ON FIELD->NAME TAG NAME TO ( cP )
   INDEX ON FIELD->K TAG K TO ( cP )
   dbCloseArea()

   dbUseArea( .T., cRdd, cC, "CH", .T. )
   ordListClear()
   ordListAdd( cC )
   ordSetFocus( "K" )
   dbUseArea( .T., cRdd, cP, "PA", .T. )
   ordListClear()
   ordListAdd( cP )
   ordSetFocus( 0 )

   FOR i := 1 TO nSteps
      x := Rnd( 26 )
      cLog := hb_ntos( x ) + ":"
      BEGIN SEQUENCE WITH {| oE | Break( oE ) }
         DO CASE
         CASE x == 0
            dbGoTop()
         CASE x == 1
            dbGoBottom()
         CASE x <= 4
            dbSkip( Rnd( 9 ) - 4 )
         CASE x == 5
            dbSkip( Rnd( 60 ) - 30 )
         CASE x == 6
            dbGoto( Rnd( 90 ) )
         CASE x <= 9
            IF ordSetFocus() == "NAME"
               cLog += hb_CStr( dbSeek( Left( Chr( 65 + Rnd( 9 ) ) + Chr( 65 + Rnd( 8 ) ), 1 + Rnd( 2 ) ), Rnd( 2 ) == 0, Rnd( 3 ) == 0 ) )
            ELSEIF ordSetFocus() == "K"
               cLog += hb_CStr( dbSeek( Rnd( 27 ), Rnd( 2 ) == 0, Rnd( 3 ) == 0 ) )
            ENDIF
         CASE x == 10
            ordSetFocus( Rnd( 3 ) )
         CASE x <= 12
            bFilter := cFilter := NIL
            SWITCH Rnd( 6 )
            CASE 0
               bFilter := {|| FIELD->K > 8 }
               cFilter := "K > 8"  /* done at server */
               EXIT
            CASE 1
               bFilter := {|| FIELD->K % 3 == 1 }
               EXIT
            CASE 2
               bFilter := {|| CH->T < "D" }
               EXIT
            CASE 3
               bFilter := {|| FIELD->K > 99 }  /* matches no record */
               EXIT
            ENDSWITCH
            SetFilter( bFilter, cFilter )
            IF Rnd( 3 ) == 0
               dbGoBottom()
            ELSE
               dbGoTop()
            ENDIF
         CASE x == 13
            Set( _SET_DELETED, Rnd( 2 ) == 0 )
            dbGoTop()
         CASE x == 14
            IF lRel
               dbClearRelation()
            ELSE
               dbSetRelation( "CH", {|| FIELD->K }, "K" )
            ENDIF
            lRel := ! lRel
            dbGoto( 1 + Rnd( 80 ) )
         CASE x == 15
            IF ordSetFocus() == "K"
               IF Rnd( 2 ) == 0
                  ordScope( TOPSCOPE, 5 )
                  ordScope( BOTTOMSCOPE, 15 )
               ELSE
                  ordScope( TOPSCOPE, NIL )
                  ordScope( BOTTOMSCOPE, NIL )
               ENDIF
               dbGoTop()
            ENDIF
         CASE x == 16
            /* also at Eof(), which moves to Bof() and Eof() */
            cLog += hb_CStr( dbRLock() )
            IF ! Eof()
               FIELD->K := Rnd( 25 )
            ENDIF
            dbCommit()
            dbUnlock()
         CASE x == 17
            IF dbRLock() .AND. ! Eof()
               iif( Deleted(), dbRecall(), dbDelete() )
            ENDIF
            dbCommit()
            dbUnlock()
         CASE x <= 19
            IF LastRec() < 200
               IF x == 19
                  dbGoto( 0 )  /* append from Eof(): the child follows */
               ENDIF
               dbAppend()
               FIELD->ID := LastRec()
               FIELD->NAME := Chr( 65 + Rnd( 8 ) )
               FIELD->K := Rnd( 25 )
               dbCommit()
               dbUnlock()
            ENDIF
         CASE x == 20
            cLog += hb_CStr( FLock() )
            dbUnlock()
         CASE x == 21
            x := 0
            dbEval( {|| x += FIELD->ID } )
            cLog += hb_ntos( x )
         CASE x == 22
            __dbLocate( {|| FIELD->K == 7 } )
         CASE x >= 23
            /* DBFCDX remembers key numbers, also if they were counted with another
               SET DELETED. Let it forget them, else they depend on the steps before,
               and so do the flags: it moves only when it has to count. */
            dbGoto( RecNo() )
            SetFilter( bFilter, cFilter )
            SWITCH x
            CASE 23
               cLog += "no " + hb_ntos( ordKeyNo() )
               EXIT
            CASE 24
               cLog += "count " + hb_ntos( ordKeyCount() )
               EXIT
            CASE 25
               cLog += "goto " + hb_CStr( ordKeyGoto( 1 + Rnd( 50 ) ) )
               EXIT
            ENDSWITCH
         ENDCASE
      RECOVER USING oErr
         cLog += " error " + hb_ntos( oErr:subCode )
      END SEQUENCE
      cLog += " rec " + hb_ntos( RecNo() ) + iif( Bof(), " bof", "" ) + iif( Eof(), " eof", "" ) + ;
              iif( Found(), " found", "" ) + iif( Deleted(), " del", "" ) + " " + hb_ntos( FIELD->ID ) + ;
              " " + RTrim( FIELD->NAME ) + " " + hb_ntos( FIELD->K )
      IF Rnd( 2 ) == 0  /* else the relation stays pending */
         cLog += " child " + hb_ntos( CH->( RecNo() ) ) + iif( CH->( Eof() ), " eof", "" ) + ;
                 iif( CH->( Found() ), " found", "" ) + " " + RTrim( CH->T )
      ENDIF
      AAdd( aLog, cLog )
   NEXT

   PA->( dbCloseArea() )
   CH->( dbCloseArea() )
   dbDrop( cP, cP, cRdd )
   dbDrop( cC, cC, cRdd )

   RETURN aLog

STATIC PROCEDURE SetFilter( bFilter, cFilter )

   IF bFilter == NIL
      dbClearFilter()
   ELSE
      dbSetFilter( bFilter, cFilter )
   ENDIF

   RETURN

STATIC FUNCTION SumKeepsFilter( cPath )

   LOCAL cT := cPath + "asdbf_s", i, n := 0, nSum, lOk

   Set( _SET_DELETED, .F. )
   dbCreate( cT, { { "K", "N", 4, 0 }, { "N", "N", 8, 0 } }, "LETO" )
   dbUseArea( .T., "LETO", cT, "SU", .F. )
   FOR i := 1 TO 50
      dbAppend()
      FIELD->K := i % 10
      FIELD->N := i
   NEXT
   INDEX ON FIELD->N TAG N TO ( cT )
   dbSetFilter( {|| FIELD->K < 5 }, "K<5" )
   dbGoTop()
   nSum := Leto_Sum( "N", "K==7" )
   dbGoTop()
   DO WHILE ! Eof()
      n++
      dbSkip()
   ENDDO
   lOk := nSum == 135 .AND. n == 25 .AND. ordKeyCount() == 25
   dbCloseArea()
   dbDrop( cT, cT, "LETO" )

   RETURN lOk

/* the server uses the place of a closed table again for the next one */
STATIC FUNCTION IndexAfterTemp( cPath )

   LOCAL cT := cPath + "asdbf_i", lOk

   rddSetDefault( "LETO" )
   IF ! leto_dbCreateTemp( "asdbf_t", { { "N", "N", 8, 0 } } )
      RETURN .F.
   ENDIF
   dbCloseArea()

   dbCreate( cT, { { "N", "N", 8, 0 } }, "LETO" )
   dbUseArea( .T., "LETO", cT, "IT", .F. )
   dbAppend()
   INDEX ON FIELD->N TAG N TO ( cT )
   dbCloseArea()
   lOk := dbExists( cT, cT, "LETO" )
   dbDrop( cT, cT, "LETO" )

   RETURN lOk
