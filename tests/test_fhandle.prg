/* Leto_F*() handle checks: a handle works only for the connection that opened it ( needs EnableFileFunc = 1, Allow_UDF = 1 ) */
#define __LETO_TRANSLATE_FILE_ALL
#include "letofile.ch"
REQUEST LETO
STATIC nOk := 0, nBad := 0
PROCEDURE Main( cAddr )
   LOCAL h1, h2, h3, c := Space( 5 )
   hb_default( @cAddr, GetEnv( "LETO_TEST_ADDR" ) )
   IF Empty( cAddr )
      ? "Set LETO_TEST_ADDR to a disposable server."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF leto_Connect( cAddr ) == -1
      ? "connect failed", leto_Connect_Err() ; QUIT
   ENDIF
   leto_MemoWrite( "a.txt", "AAAAA11111" )
   leto_MemoWrite( "b.txt", "BBBBB22222" )
   leto_MemoWrite( "c.txt", "CCCCC33333" )
   h1 := leto_FOpen( "a.txt", 2 ) ; h2 := leto_FOpen( "b.txt", 2 ) ; h3 := leto_FOpen( "c.txt", 2 )
   ? "handles", h1, h2, h3
   chk( leto_FClose( h1 ), "close first (middle of list)" )
   chk( leto_FSeek( h3, 5, 0 ) == 5, "seek h3 after close h1" )
   chk( leto_FRead( h3, @c, 5 ) == 5 .AND. c == "33333", "read h3" )
   chk( leto_FSeek( h2, 0, 0 ) == 0, "seek h2" )
   chk( leto_FWrite( h2, "zz" ) == 2, "write h2" )
   chk( leto_FSeek( h1, 0, 0 ) == -1, "seek closed h1 refused" )
   chk( leto_FSeek( 0, 0, 0 ) == -1, "seek stdin refused" )
   chk( leto_FWrite( 1, "x" ) == 0, "write server stdout refused" )
   chk( leto_FReadStr( 2, 3 ) == "", "readstr foreign refused" )
   chk( leto_FEof( 5 ), "feof foreign refused" )
   chk( leto_FClose( h2 ) .AND. leto_FClose( h3 ), "close rest" )
   chk( Left( leto_MemoRead( "b.txt" ), 3 ) == "zzB", "write landed" )
   ? "PASS", nOk, "FAIL", nBad
   RETURN
STATIC PROCEDURE chk( l, c )
   ? iif( l, "ok  ", "FAIL" ), c
   IF l ; nOk++ ; ELSE ; nBad++ ; ENDIF
   RETURN
