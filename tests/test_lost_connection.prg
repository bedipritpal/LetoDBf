/*
 * A lost connection must raise error 1000 at the first call that needs the server.
 *
 * The client connects through a small relay in this program, which is then stopped.
 * Usage: test_lost_connection [ <host> [ <port> ] ]
 */

#include "hbsocket.ch"
#include "rddleto.ch"

REQUEST LETO

#define RELAY_PORT   28120

STATIC s_aSockets := {}
STATIC s_lStop := .F.

PROCEDURE Main( cHost, cPort )

   LOCAL aTest, nFailed := 0, nPort := RELAY_PORT
   LOCAL aTests := { ;
      { "dbGoBottom", {|| dbGoBottom() } }, ;
      { "dbGoTop", {|| dbGoTop() } }, ;
      { "dbGoto", {|| dbGoto( 150 ), FIELD->NUM } }, ;
      { "dbSkip", {|| dbSkip( 150 ) } }, ;
      { "dbSeek", {|| dbSeek( 150 ) } }, ;
      { "dbExists", {|| dbExists( "lostconn.dbf" ) } }, ;
      { "dbUseArea", {|| dbUseArea( .T., "LETO", "lostconn.dbf", "LOST2", .T. ) } }, ;
      { "USE known", {|| dbUseArea( .T., "LETO", "lostconn.dbf", "LOST2", .T. ) } }, ;
      { "ordListAdd", {|| ordListAdd( "lostconn.cdx" ) } }, ;
      { "dbAppend", {|| dbAppend() } }, ;
      { "dbRLock", {|| dbRLock( 5 ) } }, ;
      { "LastRec", {|| LastRec() } }, ;
      { "dbEval", {|| dbEval( {|| FIELD->NUM } ) } } }

   hb_default( @cHost, "127.0.0.1" )
   hb_default( @cPort, "2812" )

   rddSetDefault( "LETO" )
   Set( _SET_AUTOPEN, .F. )
   SET EXCLUSIVE OFF

   IF leto_Connect( "//" + cHost + ":" + cPort + "/" ) == -1
      ? "No connection to the server"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   CreateTable()

   FOR EACH aTest IN aTests
      IF ! TestLost( aTest[ 1 ], aTest[ 2 ], cHost, Val( cPort ), nPort++ )
         nFailed++
      ENDIF
   NEXT

   ? iif( nFailed == 0, "All tests passed", hb_ntos( nFailed ) + " tests failed" )
   ErrorLevel( iif( nFailed == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE CreateTable()

   LOCAL i

   dbCreate( "lostconn.dbf", { { "NUM", "N", 8, 0 } } )
   USE lostconn.dbf EXCLUSIVE
   FOR i := 1 TO 200
      dbAppend()
      FIELD->NUM := i
   NEXT
   INDEX ON FIELD->NUM TAG NUM TO lostconn.cdx
   USE

   RETURN

STATIC FUNCTION TestLost( cName, bTest, cHost, nServerPort, nPort )

   LOCAL cAddr := "//127.0.0.1:" + hb_ntos( nPort ) + "/"
   LOCAL hListen := hb_socketOpen()
   LOCAL pThread, oError, nError := 0

   hb_socketSetReuseAddr( hListen, .T. )
   IF ! hb_socketBind( hListen, { HB_SOCKET_AF_INET, "127.0.0.1", nPort } ) .OR. ! hb_socketListen( hListen )
      ? cName, "- cannot listen at port", hb_ntos( nPort )
      RETURN .F.
   ENDIF
   s_lStop := .F.
   pThread := hb_threadStart( @Relay(), hListen, cHost, nServerPort )

   IF leto_Connect( cAddr ) != -1
      dbUseArea( .T., "LETO", cAddr + "lostconn.dbf", "LOST", .T. )
      IF !( cName == "ordListAdd" )
         ordListAdd( "lostconn.cdx" )
      ENDIF
      dbGoto( 20 )
      IF cName == "USE known"
         /* dbExists() has already opened the table for the USE that follows */
         LETOF_ExistsUse( .T. )
         dbExists( "lostconn.dbf" )
         dbUseArea( .T., "LETO", "lostconn.dbf", "LOST2", .T. )
         dbCloseArea()
         dbExists( "lostconn.dbf" )
      ENDIF

      s_lStop := .T.
      hb_threadJoin( pThread )

      BEGIN SEQUENCE WITH {| oErr | Break( oErr ) }
         Eval( bTest )
      RECOVER USING oError
         nError := oError:subCode
      END SEQUENCE

      LETOF_ExistsUse( .F. )
      ? PadR( cName, 12 ), iif( nError == 1000, "ok", "FAILED, error " + hb_ntos( nError ) )

      /* a table of a lost connection can not be closed */
      BEGIN SEQUENCE WITH {| oErr | Break( oErr ) }
         leto_Reconnect( "//" + cHost + ":" + hb_ntos( nServerPort ) + "/" )
         dbCloseAll()
      END SEQUENCE
   ELSE
      s_lStop := .T.
      hb_threadJoin( pThread )
      ? cName, "- no connection through the relay"
   ENDIF

   RETURN nError == 1000

/* the client opens two connections, one of them for errors */
STATIC PROCEDURE Relay( hListen, cHost, nPort )

   LOCAL hClient, hServer, aThreads := {}, i

   s_aSockets := {}
   DO WHILE ! s_lStop
      IF ! Empty( hClient := hb_socketAccept( hListen,, 50 ) )
         hServer := hb_socketOpen()
         IF hb_socketConnect( hServer, { HB_SOCKET_AF_INET, hb_socketResolveAddr( cHost ), nPort } )
            hb_socketSetNoDelay( hClient, .T. )
            hb_socketSetNoDelay( hServer, .T. )
            AAdd( s_aSockets, hClient )
            AAdd( s_aSockets, hServer )
            AAdd( aThreads, hb_threadStart( @Pump(), hClient, hServer ) )
            AAdd( aThreads, hb_threadStart( @Pump(), hServer, hClient ) )
         ELSE
            hb_socketClose( hClient )
         ENDIF
      ENDIF
   ENDDO

   FOR i := 1 TO Len( aThreads )
      hb_threadJoin( aThreads[ i ] )
   NEXT
   AEval( s_aSockets, {| h | hb_socketClose( h ) } )
   hb_socketClose( hListen )

   RETURN

STATIC PROCEDURE Pump( hFrom, hTo )

   LOCAL cBuffer := Space( 65536 ), nLen, nSent, nRet

   DO WHILE ! s_lStop
      nLen := hb_socketRecv( hFrom, @cBuffer,,, 50 )
      IF nLen > 0
         nSent := 0
         DO WHILE nSent < nLen
            IF ( nRet := hb_socketSend( hTo, hb_BSubStr( cBuffer, nSent + 1, nLen - nSent ) ) ) <= 0
               RETURN
            ENDIF
            nSent += nRet
         ENDDO
      ELSEIF nLen == 0 .OR. hb_socketGetError() != HB_SOCKET_ERR_TIMEOUT
         EXIT
      ENDIF
   ENDDO

   RETURN
