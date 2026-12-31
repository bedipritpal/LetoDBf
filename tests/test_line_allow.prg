/*
 * Test of LETOF_LineAllow(): which kinds of connections the program wants to use. The
 * server must accept all three, with the module auth_module.prg, and in letodb.ini:
 * Auth_User = ACME:secret. It runs at the PC of the server.
 *
 *    test_line_allow port ca.pem
 */

#include "rddleto.ch"

REQUEST LETO

STATIC s_nBad := 0, s_mtx, s_cServer

PROCEDURE Main( cPort, cCA )

   LOCAL cKind, cOther, cName, h, n, x

   s_mtx := hb_mutexCreate()
   hb_default( @cPort, "2812" )
   s_cServer := "127.0.0.1:" + cPort
   LETOF_TlsCA( hb_defaultValue( cCA, "" ) )

   Check( "all are allowed at the start", LETOF_LineAllow( "tcp" ) .AND. LETOF_LineAllow( "auth" ) .AND. LETOF_LineAllow( "tls" ) )
   Check( "wrong name", Fails( {|| LETOF_LineAllow( "tld", .F. ) } ) )
   Check( "wrong value", Fails( {|| LETOF_LineAllow( "tcp", 0 ) } ) .AND. LETOF_LineAllow( "tcp" ) )
   Check( "value before", LETOF_LineAllow( "TCP", .F. ) .AND. ! LETOF_LineAllow( "tcp", .T. ) .AND. LETOF_LineAllow( "tcp" ) )

   /* only one of them allowed */
   FOR EACH cKind IN { "p", "a", "t" }
      cName := Name( cKind )
      FOR EACH cOther IN { "p", "a", "t" }
         LETOF_LineAllow( Name( cOther ), cOther == cKind )
      NEXT
      FOR EACH cOther IN { "p", "a", "t" }
         IF ! cOther == cKind
            Check( "only " + cName + ": " + Name( cOther ) + " is refused", ! Connect( cOther ) .AND. IsOff( cOther ) )
         ENDIF
      NEXT
      Check( "only " + cName + ": works", Connect( cKind ) .AND. LETOF_Line() == cName )
      dbCreate( "allow_t", { { "N", "N", 8, 0 } }, "LETO" )
      USE allow_t NEW SHARED VIA "LETO"
      dbAppend()
      FIELD->N := 1
      dbCommit()
      Check( "  a thread", InThread() == cName )
      LETOF_LineAllow( cName, .F. )
      Check( "  switched off: the open table works", FIELD->N == 1 .AND. RecCount() == 1 .AND. leto_Ping() )
      Check( "  a new thread is refused", InThread() == "refused" )
      Check( "  LETO_CONNECT() does not give the old one", leto_Connect( "//" + s_cServer + "/" ) == -1 .AND. leto_Connect_Err() == LETO_ERR_OFF )
      dbCloseAll()
      Check( "  LETO_RECONNECT() is refused", leto_Reconnect() < 0 )
      leto_Disconnect()
      LETOF_LineAllow( cName, .T. )
      Check( "  allowed again", Connect( cKind ) .AND. InThread() == cName )
      dbDrop( "allow_t",, "LETO" )
      leto_Disconnect()
   NEXT

   /* tables with an address, which connect by themselves */
   LETOF_LineAllow( "tcp", .F. )
   LETOF_LineAllow( "auth", .T. )
   LETOF_LineAllow( "tls", .F. )
   Check( "no plain connection for a table", Fails( {|| dbUseArea( .T., "LETO", "//" + s_cServer + "/allow_t",, .T. ) }, @x ) )
   Check( "  reason: " + x, "switched off" $ x )
   Check( "the server is not even asked", leto_Connect( "//127.0.0.1:1/" ) == -1 .AND. leto_Connect_Err() == LETO_ERR_OFF )
   Check( "login by auth:// to localhost", Connect( "a", "localhost:" + cPort ) )
   Check( "table with another name of this server: no plain connection", ;
          Fails( {|| dbUseArea( .T., "LETO", "//" + s_cServer + "/allow_t",, .T. ) }, @x ) .AND. "switched off" $ x )
   Check( "  neither for a file function", ! hb_defaultValue( leto_File( "//" + s_cServer + "/allow_t.dbf" ), .F. ) )
   leto_Disconnect()

   /* switched off between begin and complete: this login was already asked for */
   h := NIL
   n := Begin( @h, s_cServer )
   LETOF_LineAllow( "auth", .F. )
   Check( "completes what has begun", LETOF_CompleteAuth( h, n ) > 0 )
   Check( "but no thread joins it", InThread() == "refused" )
   leto_Disconnect()

   ? iif( s_nBad == 0, "ALL RIGHT", hb_ntos( s_nBad ) + " WRONG" )
   ?
   ErrorLevel( iif( s_nBad == 0, 0, 1 ) )

   RETURN

STATIC FUNCTION IsOff( cKind )
   RETURN iif( cKind == "a", "switched off" $ LETOF_AuthError(), leto_Connect_Err() == LETO_ERR_OFF )

/* the kind of the connection which a thread gets by itself */
STATIC FUNCTION InThread()

   LOCAL cRet

   hb_threadJoin( hb_threadStart( {|| ThreadLine() } ), @cRet )

   RETURN cRet

STATIC FUNCTION ThreadLine()

   LOCAL cRet

   IF Fails( {|| dbUseArea( .T., "LETO", "allow_t",, .T. ) } ) .OR. NetErr()
      RETURN "refused"
   ENDIF
   cRet := LETOF_Line()
   dbCloseArea()

   RETURN cRet

STATIC FUNCTION Fails( bAction, cWhy )

   LOCAL oErr

   cWhy := ""
   BEGIN SEQUENCE WITH {| o | Break( o ) }
      Eval( bAction )
   RECOVER USING oErr
      cWhy := oErr:description + " " + oErr:operation
   END SEQUENCE

   RETURN oErr != NIL

STATIC FUNCTION Name( cKind )
   RETURN { "p" => "tcp", "a" => "auth", "t" => "tls" }[ cKind ]

STATIC FUNCTION Begin( h, cServer )

   LOCAL cN, cB

   IF Empty( LETOF_BeginMutual( "auth://" + cServer + "/", "ACME", @h, @cN, @cB ) )
      RETURN ""
   ENDIF

   RETURN hb_HMAC_SHA256( "client" + "OpenADS-mutual-v2" + Part( cN ) + Part( cB ) + Part( "ACME" ) + Part( "" ), ;
                          "example key, everybody can read it: change it" )

STATIC FUNCTION Connect( cKind, cServer )

   LOCAL h, cProof

   hb_default( @cServer, s_cServer )
   IF cKind == "a"
      cProof := Begin( @h, cServer )
      RETURN ! Empty( cProof ) .AND. LETOF_CompleteAuth( h, cProof ) > 0
   ENDIF

   RETURN leto_Connect( iif( cKind == "p", "tcp://", "tls://" ) + cServer + "/" ) >= 0

STATIC FUNCTION Part( cText )
   RETURN L2Bin( Len( cText ) ) + cText

STATIC PROCEDURE Check( cWhat, lOk )

   hb_mutexLock( s_mtx )
   IF ! lOk
      s_nBad++
   ENDIF
   ? iif( lOk, "ok   ", "WRONG" ), cWhat
   hb_mutexUnlock( s_mtx )

   RETURN
