/* MT application use: worker threads without leto_Connect() open the same table and alias,
   seek on a REVERSE() index key built at server, append, detach and request areas. */
REQUEST LETO
REQUEST DBFCDX
STATIC s_mx
PROCEDURE Main()
   LOCAL aT := {}, i, nErr := 0
   s_mx := hb_mutexCreate()
   ErrorBlock( {|e| Break(e) } )
   rddSetDefault( "LETO" )
   IF Empty( GetEnv( "LETO_TEST_ADDR" ) )
      ? "Set LETO_TEST_ADDR to a disposable server."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF leto_Connect( GetEnv( "LETO_TEST_ADDR" ) ) == -1
      ErrorLevel( 2 )
      RETURN
   ENDIF
   dbCreate( "vl_acc", { {"F1","C",10,0}, {"N1","N",8,0} } )
   USE vl_acc ALIAS ACC NEW SHARED
   FOR i := 1 TO 20
      dbAppend(); ACC->F1 := "K" + StrZero(i,3); ACC->N1 := i
   NEXT
   INDEX ON REVERSE( F1 ) TAG rv
   INDEX ON F1 TAG f1
   dbCommit()
   ordSetFocus("rv"); ? "seek rev:", dbSeek( Reverse( PadR("K005",10) ) ), ACC->N1
   ? "revers():", Revers("abcdef")
   ? "detach main:", hb_dbDetach( "ACC" )
   FOR i := 1 TO 8
      AAdd( aT, hb_threadStart( @Worker(), i ) )
   NEXT
   AEval( aT, {|t| hb_threadJoin( t, @i ), nErr += i } )
   ? "request back:", hb_dbRequest( "ACC", .T.,, 5 ), Used(), Alias(), RecCount()
   ? "TOTAL ERRORS:", nErr
   dbCloseAll()
RETURN
FUNCTION Revers( c )
RETURN Reverse( c )
FUNCTION Reverse( c )
   LOCAL r := "", i
   FOR i := Len( c ) TO 1 STEP -1
      r += SubStr( c, i, 1 )
   NEXT
RETURN r
STATIC FUNCTION Worker( n )
   LOCAL oE, nErr := 0, j
   BEGIN SEQUENCE WITH {|e| Break(e)}
      /* no leto_Connect in this thread */
      USE vl_acc ALIAS ACC NEW SHARED VIA "LETO"
      ordSetFocus( "rv" )
      FOR j := 1 TO 20
         IF ! dbSeek( Reverse( PadR( "K" + StrZero( j, 3 ), 10 ) ) ) .OR. ACC->N1 != j
            nErr++
         ENDIF
      NEXT
      IF dbRLock( 0 ) .OR. .T.
         dbAppend(); ACC->F1 := "T" + StrZero(n,3); ACC->N1 := 1000+n; dbCommit(); dbUnlock()
      ENDIF
      USE vl_acc ALIAS ACC2 NEW SHARED VIA "LETO"
      IF ! Used(); nErr++; ENDIF
      ACC2->( dbCloseArea() )
      IF hb_dbDetach( "ACC" ) .AND. hb_dbRequest( "ACC", .T.,, 2 )
         IF ! Used(); nErr++; ENDIF
      ELSE
         nErr++
      ENDIF
      dbCloseAll()
   RECOVER USING oE
      hb_mutexLock( s_mx )
      ? "thread", n, "ERR:", oE:description, oE:operation, oE:subCode
      hb_mutexUnlock( s_mx )
      nErr++
   END SEQUENCE
   hb_mutexLock( s_mx ); ? "thread", n, "errors", nErr; hb_mutexUnlock( s_mx )
RETURN nErr
