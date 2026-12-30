/*
 * Test of plain, auth:// and tls:// connections to the same port of one server. It uses
 * the module auth_module.prg, and in letodb.ini: Auth_User = ACME:secret
 *
 *    test_lines host:port kinds expected [ ca.pem ] [ threads ] [ rounds ]
 *
 *       kinds:    letters, one thread logs in with each: p = plain, a = auth://, t = tls://
 *                 and then all of them work at the same time, each with further threads
 *       expected: letters of those which the server must accept
 *
 *    test_lines 127.0.0.1:2812 pat pat ca.pem 3 20
 */

#include "rddleto.ch"

REQUEST LETO

STATIC s_nBad := 0, s_mtx, s_cServer, s_nThreads, s_nRounds

PROCEDURE Main( cServer, cKinds, cWant, cCA, cThreads, cRounds )

   LOCAL aT := {}, i, x

   s_mtx := hb_mutexCreate()
   s_cServer := hb_defaultValue( cServer, "127.0.0.1:2812" )
   s_nThreads := Val( hb_defaultValue( cThreads, "3" ) )
   s_nRounds := Val( hb_defaultValue( cRounds, "10" ) )
   hb_default( @cKinds, "pat" )
   hb_default( @cWant, cKinds )

   Check( "tls:// before LETOF_TlsCA()", leto_Connect( "tls://" + s_cServer + "/" ) < 0 )
   LETOF_TlsCA( hb_defaultValue( cCA, "" ) )

   /* one after the other: what is refused, and that a wrong certificate is */
   FOR i := 1 TO 3
      x := SubStr( "pat", i, 1 )
      Check( Name( x ) + iif( x $ cWant, " accepted", " refused" ), Connect( x ) == ( x $ cWant ) )
      IF x $ cWant
         Check( Name( x ) + " is what it says: " + LETOF_Line(), LETOF_Line() == Name( x ) )
         Check( Name( x ) + ", other kind in the same thread", Other( x ) )
      ENDIF
      leto_Disconnect()
   NEXT
   IF "t" $ cWant
      LETOF_TlsCA( "" )
      Check( "tls:// with a certificate nobody trusts", leto_Connect( "tls://" + s_cServer + "/" ) < 0 )
      Check( "reason: " + leto_Connect_Err( .T. ), leto_Connect_Err() == LETO_ERR_TLS )
      LETOF_TlsCA( hb_defaultValue( cCA, "" ) )
   ENDIF

   IF ! Empty( cKinds ) .AND. cKinds != "-"
      FOR i := 1 TO Len( cKinds )
         AAdd( aT, hb_threadStart( @OneKind(), SubStr( cKinds, i, 1 ), i ) )
      NEXT
      AEval( aT, {| t | hb_threadJoin( t ) } )
   ENDIF

   ? iif( s_nBad == 0, "ALL RIGHT", hb_ntos( s_nBad ) + " WRONG" )
   ?
   ErrorLevel( iif( s_nBad == 0, 0, 1 ) )

   RETURN

STATIC FUNCTION Name( cKind )
   RETURN { "p" => "tcp", "a" => "auth", "t" => "tls" }[ cKind ]

STATIC FUNCTION Other( cKind )

   LOCAL cUrl := iif( cKind == "p", "tls://", "tcp://" )

   RETURN leto_Connect( cUrl + s_cServer + "/" ) < 0 .AND. leto_Connect_Err() == LETO_ERR_LINE .AND. ;
          leto_Connect( "//" + s_cServer + "/" ) >= 0 .AND. LETOF_Line() == Name( cKind )

/* A program of its own in small: its thread connects, writes and reads. The names of the
   tables are without server, so the further threads must find the right kind by themselves. */
STATIC PROCEDURE OneKind( cKind, nNo )

   LOCAL cFile := "line_" + hb_ntos( hb_rand32() ), i, n, lOk := .T., nTime := hb_MilliSeconds()

   IF ! Connect( cKind )
      Check( Name( cKind ) + " " + hb_ntos( nNo ) + " connect: " + leto_Connect_Err( .T. ) + LETOF_AuthError(), .F. )
      RETURN
   ENDIF
   dbCreate( cFile, { { "N", "N", 8, 0 }, { "C", "C", 100, 0 }, { "M", "M", 10, 0 } }, "LETO" )
   USE ( cFile ) NEW SHARED VIA "LETO" ALIAS ( "L" + hb_ntos( nNo ) )
   INDEX ON FIELD->N TAG N TO ( cFile )
   FOR n := 1 TO s_nRounds
      FOR i := 1 TO 20
         dbAppend()
         FIELD->N := ( n - 1 ) * 20 + i
         FIELD->C := Replicate( Chr( 65 + i ), 100 )
         FIELD->M := Replicate( Name( cKind ) + Str( i ), 300 )
      NEXT
      dbCommit()
      FOR i := 1 TO 20
         lOk := lOk .AND. dbSeek( ( n - 1 ) * 20 + i ) .AND. FIELD->C == Replicate( Chr( 65 + i ), 100 ) .AND. ;
                FIELD->M == Replicate( Name( cKind ) + Str( i, 10 ), 300 )
      NEXT
      lOk := lOk .AND. LETOF_Line() == Name( cKind )
   NEXT
   Check( Name( cKind ) + " " + hb_ntos( nNo ) + ": " + hb_ntos( LastRec() ) + " records, " + ;
          hb_ntos( hb_MilliSeconds() - nTime ) + " ms", lOk .AND. LastRec() == s_nRounds * 20 )
   USE
   dbDrop( cFile )
   leto_Disconnect()

   RETURN

STATIC FUNCTION Connect( cKind )

   LOCAL h, cN, cB, cT

   IF cKind == "p"
      RETURN leto_Connect( "tcp://" + s_cServer + "/" ) >= 0
   ELSEIF cKind == "t"
      RETURN leto_Connect( "tls://" + s_cServer + "/" ) >= 0
   ENDIF
   IF Empty( LETOF_BeginMutual( "auth://" + s_cServer + "/", "ACME", @h, @cN, @cB ) )
      RETURN .F.
   ENDIF
   cT := "client" + "OpenADS-mutual-v2" + Part( cN ) + Part( cB ) + Part( "ACME" ) + Part( "" )
   RETURN LETOF_CompleteAuth( h, hb_HMAC_SHA256( cT, "example key, everybody can read it: change it" ) ) > 0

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
