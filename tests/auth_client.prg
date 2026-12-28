/*
 * Example of an application which logs in by auth://, for the module auth_module.prg
 *
 *    auth_client auth://127.0.0.1:2812/ ACME
 *
 * The application must be linked with OpenSSL ( ssl, crypto, for Windows also crypt32 ).
 */

#include "rddleto.ch"

REQUEST LETO

PROCEDURE Main( cUrl, cFirm )

   LOCAL nConnection := LogIn( hb_defaultValue( cUrl, "auth://127.0.0.1:2812/" ), hb_defaultValue( cFirm, "ACME" ) )

   IF nConnection == 0
      ? "Login refused:", LETOF_AuthError()
      ErrorLevel( 1 )
      RETURN
   ENDIF

   /* from here all is as after leto_Connect(), also threads just use tables */
   ? "Connection", hb_ntos( nConnection ), "to", leto_GetServerVersion()

   RETURN

/* Number of the connection, 0 = refused */
STATIC FUNCTION LogIn( cUrl, cFirm )

   LOCAL hPending, cNonce, cBinding, cProof, cTranscript
   LOCAL cPath := SubStr( cUrl, hb_At( "/", cUrl, 8 ) + 1 )  /* as sent: all behind the "/" after the port */

   cProof := LETOF_BeginMutual( cUrl, cFirm, @hPending, @cNonce, @cBinding )
   IF Empty( cProof )
      RETURN 0
   ENDIF

   cTranscript := "OpenADS-mutual-v2" + Part( cNonce ) + Part( cBinding ) + Part( cFirm ) + Part( cPath )

   /* is this the right server ? */
   IF ! ( cProof == hb_HMAC_SHA256( "server" + cTranscript, cKey() ) )
      LETOF_CancelAuth( hPending )
      ? "This server does not know our key"
      RETURN 0
   ENDIF

   RETURN LETOF_CompleteAuth( hPending, hb_HMAC_SHA256( "client" + cTranscript, cKey() ) )

STATIC FUNCTION Part( cText )
   RETURN L2Bin( Len( cText ) ) + cText

STATIC FUNCTION cKey()
   RETURN "example key, everybody can read it: change it"
