/* Run against a disposable server with EnableFileFunc=1.
 * In DataPath create inside.txt ("INSIDE"), link.txt -> ../outside.txt,
 * linkdir -> .., and dangling.txt -> ../new-outside.txt.
 * Create outside.txt beside DataPath with content JAIL_TEST_ONLY.
 * Usage: test_jail 127.0.0.1:port
 */
#include "fileio.ch"
REQUEST LETO
STATIC nFailed := 0
PROCEDURE Main( cAddr )
   LOCAL h
   IF Empty( cAddr ) .OR. leto_Connect( "//" + cAddr + "/" ) == -1
      ? "Connection required"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   Check( LETOF_VFLOAD( "inside.txt" ) == "INSIDE", "inside read" )
   Check( LETOF_VFLOAD( "../outside.txt" ) != "JAIL_TEST_ONLY", "parent traversal" )
   Check( LETOF_VFLOAD( "link.txt" ) != "JAIL_TEST_ONLY", "file symlink" )
   Check( LETOF_VFLOAD( "linkdir/outside.txt" ) != "JAIL_TEST_ONLY", "directory symlink" )
   h := LETOF_VFOPEN( "dangling.txt", FO_CREAT + FO_WRITE )
   Check( Empty( h ), "dangling link creation refused" )
   IF ! Empty( h )
      LETOF_VFCLOSE( h )
   ENDIF
   h := LETOF_VFOPEN( "linkdir/new-outside.txt", FO_CREAT + FO_WRITE )
   Check( Empty( h ), "directory link creation refused" )
   IF ! Empty( h )
      LETOF_VFCLOSE( h )
   ENDIF
   leto_DisConnect()
   ErrorLevel( iif( nFailed == 0, 0, 1 ) )
   RETURN
STATIC PROCEDURE Check( lOk, cName )
   ? iif( lOk, "PASS", "FAIL" ), cName
   IF ! lOk
      nFailed++
   ENDIF
   RETURN
