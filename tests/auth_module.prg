/*
 * Example of a module for logins by auth:// ( Auth_Module in letodb.ini ):
 *
 *    harbour auth_module.prg -gh -n -oletoauth.hrb
 *
 * The rule here is a simple one: application and module have a common key. The
 * application sends only the name of the customer, and both show with a hash that
 * they know the key. Make a rule of your own, at least change cKey().
 * Keep this source and the .hrb private, the .hrb belongs only on the server.
 *
 * The transcript is made new by server and client for each login, and both must
 * have the same: "OpenADS-mutual-v2", then nonce, binding of the encrypted line,
 * firm and path, each with 4 bytes length ahead. A module for auth:// of OpenADS
 * works as it is.
 *
 * It also shows the use of Auth_Data in letodb.ini: if there is a file of the
 * customer, demoorg_1.dat for "demoorg_1", its content comes as fourth parameter
 * and is the key of this customer alone. Without a file the common key counts.
 * Here the file holds the key as it is. Better encrypt it, the module can decrypt.
 *
 * It runs in a program of its own ( letoauth ) with 256 MB memory and 1 second CPU
 * time. It has no functions for files, network or other programs.
 */

/* Shows the client that this is the right server. Return "" if it shall not answer. */
#xtranslate HB_SYMBOL_UNUSED( <x> ) => ( <x> )

FUNCTION OADS_AUTH_SERVER_V2( cNonce, cTranscript, cResolvedPath, cData )

   HB_SYMBOL_UNUSED( cNonce )
   HB_SYMBOL_UNUSED( cResolvedPath )

   RETURN hb_HMAC_SHA256( "server" + cTranscript, cKey( cData ) )

/* Looks at the proof of the client. The user and password which it returns must be
   in one of the Auth_User lines of letodb.ini, here: Auth_User = ACME:secret
   and for the customer with a file: Auth_User = demoorg_1:secret */
FUNCTION OADS_AUTH_VERIFY_V2( cNonce, cTranscript, cClientProof, cData )

   LOCAL cUser := cFirm( cTranscript )
   LOCAL cPassword := "secret"

   HB_SYMBOL_UNUSED( cNonce )

   IF ! ( cClientProof == hb_HMAC_SHA256( "client" + cTranscript, cKey( cData ) ) )
      RETURN "OAUTH" + Chr( 1 ) + Chr( 0 ) + I2Bin( 0 ) + I2Bin( 0 )
   ENDIF

   RETURN "OAUTH" + Chr( 1 ) + Chr( 1 ) + I2Bin( Len( cUser ) ) + cUser + I2Bin( Len( cPassword ) ) + cPassword

/* third part of the transcript, behind nonce and binding of 32 bytes each */
STATIC FUNCTION cFirm( cTranscript )

   LOCAL nPos := Len( "OpenADS-mutual-v2" ) + 4 + 32 + 4 + 32

   RETURN SubStr( cTranscript, nPos + 5, Bin2L( SubStr( cTranscript, nPos + 1, 4 ) ) )

STATIC FUNCTION cKey( cData )
   RETURN iif( HB_ISSTRING( cData ), cData, "example key, everybody can read it: change it" )
