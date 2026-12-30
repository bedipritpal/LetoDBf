/*
 * Test of logins by auth://, with the module auth_module.prg at the server
 * and in letodb.ini: Auth_User = ACME:secret
 *
 *    test_auth host:port [ threads ] [ seconds ]
 */

#include "rddleto.ch"

REQUEST LETO

STATIC s_nBad := 0, s_mtx

PROCEDURE Main( cServer, cThreads, cWait )

   LOCAL nThreads := Val( hb_defaultValue( cThreads, "8" ) )
   LOCAL cUrl, h, cN, cB, cP, cT, h2, cN2, cB2, cP2, cT2, i, aT := {}, nConn, nSum, nTime, x

   s_mtx := hb_mutexCreate()
   hb_default( @cServer, "127.0.0.1:2812" )
   cUrl := "auth://" + cServer + "/C:/"

   Check( "wrong address", LETOF_BeginMutual( "http://" + cServer + "/", "ACME", @h, @cN, @cB ) == "" .AND. h == 0 )
   Check( "no firm", LETOF_BeginMutual( cUrl, "", @h, @cN, @cB ) == "" )
   Check( "firm too long", LETOF_BeginMutual( cUrl, Replicate( "x", 257 ), @h, @cN, @cB ) == "" )
   Check( "path with ..", LETOF_BeginMutual( "auth://" + cServer + "/a/../../b", "ACME", @h, @cN, @cB ) == "" )
   Check( "nobody there", LETOF_BeginMutual( "auth://127.0.0.1:1/", "ACME", @h, @cN, @cB ) == "" .AND. ! Empty( LETOF_AuthError() ) )
   Check( "not begun", LETOF_CompleteAuth( 4711, "x" ) == 0 .AND. ! LETOF_CancelAuth( 4711 ) )

   /* two at once: each has its own nonce and encrypted line */
   cP := LETOF_BeginMutual( cUrl, "ACME", @h, @cN, @cB )
   Check( "begin " + LETOF_AuthError(), h > 0 .AND. Len( cN ) == 32 .AND. Len( cB ) == 32 )
   cT := Transcript( cN, cB, "ACME", "C:/" )
   Check( "proof of the server", cP == Proof( "server", cT ) )
   cP2 := LETOF_BeginMutual( cUrl, "ACME", @h2, @cN2, @cB2 )
   cT2 := Transcript( cN2, cB2, "ACME", "C:/" )
   Check( "second begin", h2 > 0 .AND. h2 != h .AND. !( cN2 == cN ) .AND. !( cB2 == cB ) .AND. cP2 == Proof( "server", cT2 ) )
   Check( "nobody can use a connection before the login", leto_Connect( "//" + cServer + "/" ) < 0 .OR. LETOF_Line() == "tcp" )
   leto_Disconnect()
   Check( "cancel", LETOF_CancelAuth( h2 ) .AND. ! LETOF_CancelAuth( h2 ) )

   nConn := LETOF_CompleteAuth( h, Proof( "client", cT ) )
   Check( "login " + LETOF_AuthError(), nConn > 0 )
   Check( "only once", LETOF_CompleteAuth( h, Proof( "client", cT ) ) == 0 )
   IF nConn == 0
      Finish()
      RETURN
   ENDIF
   Check( "user is the one of the module", "ACME" $ hb_ValToExp( leto_MgGetUsers() ) )
   Check( "default driver", rddSetDefault() == "LETO" )

   dbCreate( "auth_t", { { "T", "N", 4, 0 }, { "N", "N", 8, 0 }, { "C", "C", 200, 0 }, { "M", "M", 10, 0 } } )
   Check( "create", ! NetErr() )
   USE auth_t NEW SHARED
   FOR i := 1 TO 500
      dbAppend()
      FIELD->N := i
      FIELD->C := Replicate( Chr( 65 + i % 26 ), 200 )
      FIELD->M := Replicate( "memo" + Str( i ), 400 )
   NEXT
   dbCommit()
   x := .T.
   dbGoTop()
   DO WHILE ! Eof()
      x := x .AND. FIELD->C == Replicate( Chr( 65 + FIELD->N % 26 ), 200 ) .AND. FIELD->M == Replicate( "memo" + Str( FIELD->N, 10 ), 400 )
      dbSkip()
   ENDDO
   Check( "500 records and memos", x .AND. RecCount() == 500 )

   /* threads join the login by themselves */
   nTime := hb_MilliSeconds()
   FOR i := 1 TO nThreads
      AAdd( aT, hb_threadStart( @Work(), i ) )
   NEXT
   nSum := 0
   FOR i := 1 TO nThreads
      x := NIL
      hb_threadJoin( aT[ i ], @x )
      nSum += hb_defaultValue( x, 0 )
   NEXT
   Check( "threads", nSum == nThreads * 100 )
   ? hb_ntos( nThreads ), "threads:", hb_ntos( hb_MilliSeconds() - nTime ), "ms"
   dbGoBottom()
   Check( "records of all threads", RecCount() == 500 + nThreads * 100 )

   /* encrypted traffic together with compression */
   Check( "compression", leto_ToggleZip( 1 ) == 1 )
   dbGoTop()
   x := 0
   dbEval( {|| x += Len( AllTrim( FIELD->C ) ) },, {|| RecNo() <= 500 } )
   Check( "compressed", x == 500 * 200 )

   IF ! Empty( cWait )
      hb_idleSleep( Val( cWait ) )
      Check( "after a pause", leto_Ping() )
   ENDIF

   Check( "reconnect with a second connection", ReconnectTwo() )

   dbCloseAll()
   Check( "drop", dbDrop( "auth_t" ) )
   leto_Disconnect()

   /* wrong ones, at the end: they must wait */
   cP := LETOF_BeginMutual( cUrl, "ACME", @h, @cN, @cB )
   Check( "wrong proof", LETOF_CompleteAuth( h, Proof( "client", cT ) ) == 0 )
   Check( "must wait", LETOF_BeginMutual( cUrl, "ACME", @h, @cN, @cB ) == "" .AND. "wait" $ LETOF_AuthError() )
   hb_idleSleep( 1.2 )
   cP := LETOF_BeginMutual( cUrl, "Other", @h, @cN, @cB )
   Check( "right proof, but no Auth_User line", LETOF_CompleteAuth( h, Proof( "client", Transcript( cN, cB, "Other", "C:/" ) ) ) == 0 )
   hb_idleSleep( 2.3 )
   cP := LETOF_BeginMutual( cUrl, "ACME", @h, @cN, @cB )
   Check( "again right", LETOF_CompleteAuth( h, Proof( "client", Transcript( cN, cB, "ACME", "C:/" ) ) ) > 0 )
   Finish()

   RETURN

STATIC FUNCTION ReconnectTwo()

   LOCAL lOk := .F., mtx := hb_mutexCreate(), mtx2 := hb_mutexCreate(), p, cAlias := Alias()

   p := hb_threadStart( {|| dbUseArea( .T.,, "auth_t", "OTHER", .T. ), hb_mutexNotify( mtx ), hb_mutexSubscribe( mtx2 ), dbCloseArea() } )
   hb_mutexSubscribe( mtx )
   IF leto_Reconnect() >= 0
      lOk := Alias() == cAlias .AND. RecCount() > 500
   ENDIF
   hb_mutexNotify( mtx2 )
   hb_threadJoin( p )

   RETURN lOk

STATIC FUNCTION Work( nThread )

   LOCAL i, nOk := 0

   USE auth_t NEW SHARED
   FOR i := 1 TO 100
      dbAppend()
      IF ! NetErr()
         FIELD->T := nThread
         FIELD->N := i
         FIELD->M := Replicate( hb_ntos( nThread ), 3000 )
         dbUnlock()
      ENDIF
   NEXT
   dbGoTop()
   DO WHILE ! Eof()
      IF FIELD->T == nThread .AND. FIELD->M == Replicate( hb_ntos( nThread ), 3000 )
         nOk++
      ENDIF
      dbSkip()
   ENDDO
   dbCloseArea()

   RETURN nOk

STATIC FUNCTION Transcript( cNonce, cBinding, cFirm, cPath )
   RETURN "OpenADS-mutual-v2" + Part( cNonce ) + Part( cBinding ) + Part( cFirm ) + Part( cPath )

STATIC FUNCTION Part( cText )
   RETURN L2Bin( Len( cText ) ) + cText

STATIC FUNCTION Proof( cWho, cTranscript )
   RETURN hb_HMAC_SHA256( cWho + cTranscript, "example key, everybody can read it: change it" )

STATIC PROCEDURE Check( cWhat, lOk )

   hb_mutexLock( s_mtx )
   IF ! lOk
      s_nBad++
   ENDIF
   ? iif( lOk, "ok    ", "FAILED" ), cWhat
   hb_mutexUnlock( s_mtx )

   RETURN

STATIC PROCEDURE Finish()

   ? iif( s_nBad == 0, "All right", hb_ntos( s_nBad ) + " failed" )
   ErrorLevel( iif( s_nBad == 0, 0, 1 ) )

   RETURN
