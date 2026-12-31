/*
 * Test of Auth_Data: the server hands the file of a customer to the module.
 * Runs at the PC of the server, as it changes the files in the folder. With the
 * module auth_module.prg, and in letodb.ini
 *    Auth_Data = <folder>
 *    Auth_User = ACME:secret
 *    Auth_User = demoorg_1:secret
 *
 *    test_auth_data host:port folder [ threads ]
 */
#include "rddleto.ch"

REQUEST LETO

#define KEY_COMMON  "example key, everybody can read it: change it"

STATIC s_nBad := 0, s_mtx

PROCEDURE Main( cServer, cFolder, cThreads )

   LOCAL cKey := Replicate( "k1", 20 ), cKey2 := "a" + Chr( 0 ) + hb_eol() + Replicate( Chr( 255 ), 4093 - Len( hb_eol() ) ) + Chr( 26 )
   LOCAL cFile, aT := {}, i, n, nOk := 0, h, cN, cB, cT, cP

   s_mtx := hb_mutexCreate()
   hb_default( @cServer, "127.0.0.1:2812" )
   IF ! hb_vfDirExists( hb_defaultValue( cFolder, "" ) )
      ? "Give the folder of Auth_Data"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   cFolder := hb_DirSepAdd( cFolder )
   cFile := cFolder + "demoorg_1.dat"

   hb_vfErase( cFile )
   Check( "without a file the common key", LogIn( cServer, "ACME", KEY_COMMON ) == "ok" )
   Check( "without a file no other key", ! LogIn( cServer, "demoorg_1", cKey ) == "ok" )

   hb_MemoWrit( cFile, cKey )
   Check( "the key of the file", LogIn( cServer, "demoorg_1", cKey ) == "ok" )
   Check( "not the common key", LogIn( cServer, "demoorg_1", KEY_COMMON ) == "server" )
   Check( "large letters, Auth_User decides", LogIn( cServer, "DemoOrg_1", cKey ) == "client" )
   Pause()
   Check( "others as before", LogIn( cServer, "ACME", KEY_COMMON ) == "ok" )

   hb_MemoWrit( cFile, cKey2 )
   Check( "4096 bytes with all kinds of characters, from the next login on", LogIn( cServer, "demoorg_1", cKey2 ) == "ok" )
   Check( "the key of before is refused", LogIn( cServer, "demoorg_1", cKey ) == "server" )

   /* changed between the two questions to the module */
   cP := LETOF_BeginMutual( "auth://" + cServer + "/", "demoorg_1", @h, @cN, @cB )
   cT := Transcript( cN, cB, "demoorg_1" )
   Check( "begin", cP == hb_HMAC_SHA256( "server" + cT, cKey2 ) )
   hb_MemoWrit( cFile, cKey )
   Check( "one login sees one file", LETOF_CompleteAuth( h, hb_HMAC_SHA256( "client" + cT, cKey2 ) ) > 0 )
   leto_Disconnect()

   /* proof of the server is right, that of the client is not */
   LETOF_BeginMutual( "auth://" + cServer + "/", "demoorg_1", @h, @cN, @cB )
   Check( "wrong proof of the client", LETOF_CompleteAuth( h, hb_HMAC_SHA256( "client" + Transcript( cN, cB, "demoorg_1" ), KEY_COMMON ) ) == 0 )
   Pause()

   hb_MemoWrit( cFile, cKey2 + "x" )
   Check( "4097 bytes are refused", LogIn( cServer, "demoorg_1", cKey2 + "x" ) == "refused" )
   hb_MemoWrit( cFile, "" )
   Check( "an empty file is refused", LogIn( cServer, "demoorg_1", KEY_COMMON ) == "refused" )
   hb_vfErase( cFile )
   hb_vfDirMake( cFile )
   Check( "a folder is refused", LogIn( cServer, "demoorg_1", KEY_COMMON ) == "refused" )
   hb_vfDirRemove( cFile )

   /* names which could lead elsewhere find no file: the server answers with the common key */
   hb_MemoWrit( cFile, cKey )
   hb_MemoWrit( cFolder + Replicate( "n", 64 ) + ".dat", cKey )
   hb_MemoWrit( cFolder + Replicate( "n", 65 ) + ".dat", cKey )
   hb_vfDirMake( cFolder + "sub" )
   FOR EACH i IN { "./demoorg_1", "sub/../demoorg_1", "sub\..\demoorg_1", "demoorg_1.dat", "demoorg_1 ", " demoorg_1", ;
                   "demoorg_1" + Chr( 0 ), cFolder + "demoorg_1", "demoorg?1", "*", ".", "demoorg_" + Chr( 228 ), Replicate( "n", 65 ) }
      Check( "no file for '" + StrTran( i, Chr( 0 ), "<0>" ) + "'", Server( cServer, i, KEY_COMMON ) )
   NEXT
   Check( "64 characters", Server( cServer, Replicate( "n", 64 ), cKey ) )
   hb_vfDirRemove( cFolder + "sub" )
   hb_vfErase( cFolder + Replicate( "n", 64 ) + ".dat" )
   hb_vfErase( cFolder + Replicate( "n", 65 ) + ".dat" )

   /* threads join a login with a file as any other */
   Check( "login for threads", LogIn( cServer, "demoorg_1", cKey, .T. ) == "ok" )
   n := Val( hb_defaultValue( cThreads, "8" ) )
   dbCreate( "auth_d", { { "T", "N", 4, 0 }, { "N", "N", 8, 0 } } )
   hb_vfErase( cFile )  /* not needed by them */
   FOR i := 1 TO n
      AAdd( aT, hb_threadStart( @Work(), i ) )
   NEXT
   FOR i := 1 TO n
      cT := NIL
      hb_threadJoin( aT[ i ], @cT )
      nOk += hb_defaultValue( cT, 0 )
   NEXT
   Check( "threads", nOk == n * 100 )
   Check( "drop", dbDrop( "auth_d" ) )
   leto_Disconnect()

   ? iif( s_nBad == 0, "All right", hb_ntos( s_nBad ) + " failed" )
   ErrorLevel( iif( s_nBad == 0, 0, 1 ) )

   RETURN

/* "ok", or who has refused: "server" = its proof is wrong, "client" = that of the client, "refused" = no proof at all */
STATIC FUNCTION LogIn( cServer, cFirm, cKey, lStay )

   LOCAL h, cN, cB, cT, cP := LETOF_BeginMutual( "auth://" + cServer + "/", cFirm, @h, @cN, @cB )

   IF Empty( cP )
      RETURN "refused"
   ENDIF
   cT := Transcript( cN, cB, cFirm )
   IF ! ( cP == hb_HMAC_SHA256( "server" + cT, cKey ) )
      LETOF_CancelAuth( h )
      RETURN "server"
   ENDIF
   IF LETOF_CompleteAuth( h, hb_HMAC_SHA256( "client" + cT, cKey ) ) == 0
      RETURN "client"
   ENDIF
   IF Empty( lStay )
      leto_Disconnect()
   ENDIF

   RETURN "ok"

/* only looks at the proof of the server */
STATIC FUNCTION Server( cServer, cFirm, cKey )

   LOCAL h, cN, cB, cP := LETOF_BeginMutual( "auth://" + cServer + "/", cFirm, @h, @cN, @cB )

   IF Empty( cP )
      RETURN .F.
   ENDIF
   LETOF_CancelAuth( h )

   RETURN cP == hb_HMAC_SHA256( "server" + Transcript( cN, cB, cFirm ), cKey )

STATIC FUNCTION Work( nThread )

   LOCAL i, nOk := 0

   USE auth_d NEW SHARED
   FOR i := 1 TO 100
      dbAppend()
      IF ! NetErr()
         FIELD->T := nThread
         FIELD->N := i
         dbUnlock()
      ENDIF
   NEXT
   dbEval( {|| iif( FIELD->T == nThread, nOk++, NIL ) } )
   dbCloseArea()

   RETURN nOk

/* after a wrong login the address must wait */
STATIC PROCEDURE Pause()

   hb_idleSleep( 1.2 )

   RETURN

STATIC FUNCTION Transcript( cNonce, cBinding, cFirm )
   RETURN "OpenADS-mutual-v2" + Part( cNonce ) + Part( cBinding ) + Part( cFirm ) + Part( "" )

STATIC FUNCTION Part( cText )
   RETURN L2Bin( Len( cText ) ) + cText

STATIC PROCEDURE Check( cWhat, lOk )

   hb_mutexLock( s_mtx )
   IF ! lOk
      s_nBad++
   ENDIF
   ? iif( lOk, "ok    ", "FAILED" ), cWhat
   hb_mutexUnlock( s_mtx )

   RETURN
