/* LETOF_VF*( [ nConnection, ] ... ): two servers, DataPath /tmp/lsrv/data and /tmp/lsrv2/data for the legacy-path checks
   usage: test_vfconn [ //host:port1/ [ //host:port2/ ] ]  ( ports at least 2 apart: LetoDBf also uses port + 1 ) */
#include "fileio.ch"
REQUEST LETO
STATIC s_nOk := 0, s_nBad := 0
PROCEDURE Main( cAddr1, cAddr2 )
   LOCAL n1, n2, h, c, t
   hb_default( @cAddr1, GetEnv( "LETO_TEST_ADDR" ) )
   hb_default( @cAddr2, GetEnv( "LETO_TEST_ADDR2" ) )
   IF Empty( cAddr1 ) .OR. Empty( cAddr2 )
      ? "Specify two disposable servers."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   n1 := leto_Connect( cAddr1 )
   n2 := leto_Connect( cAddr2 )
   ? "connections", n1, n2
   chk( LETOF_VFSAVE( n1, "who.txt", "one" ), "save with conn 1" )
   chk( LETOF_VFSAVE( n2, "who.txt", "two" ), "save with conn 2" )
   chk( LETOF_VFLOAD( "who.txt" ) == "two", "no conn: current (last connected)" )
   Leto_SetCurrentConnection( cAddr1 )
   chk( LETOF_VFLOAD( "who.txt" ) == "one", "after Leto_SetCurrentConnection" )
   chk( LETOF_VFLOAD( n2, "who.txt" ) == "two", "explicit conn wins over current" )
   chk( LETOF_VFEXISTS( n1, "C:\tmp\lsrv\data\who.txt" ), "legacy C:\ path under DataPath" )
   chk( LETOF_VFEXISTS( n2, "C:\tmp\lsrv2\data\who.txt" ), "legacy path, other server" )
   chk( ! LETOF_VFEXISTS( 7, "who.txt" ) .AND. FError() == 3, "unknown conn number" )
   h := LETOF_VFOPEN( n2, "who.txt", FO_READWRITE )
   chk( ! Empty( h ), "open with conn" )
   chk( LETOF_VFREADLEN( n2, h, 3 ) == "two", "handle func with conn arg" )
   chk( LETOF_VFSIZE( h ) == 3, "handle func without conn arg" )
   chk( LETOF_VFCLOSE( h ), "close" )
   chk( AScan( LETOF_VFDIRECTORY( n2 ), {| a | a[ 1 ] == "who.txt" } ) > 0, "directory( n2 ) of DataPath" )
   chk( AScan( LETOF_VFDIRECTORY(), {| a | a[ 1 ] == "who.txt" } ) > 0, "directory() current" )
   chk( LETOF_VFDIRSPACE( n1 ) > 0, "dirspace( n1 )" )
   chk( LETOF_VFRENAME( n1, "who.txt", "who2.txt" ) == 0 .AND. LETOF_VFEXISTS( n1, "who2.txt" ), "rename with conn" )
   chk( LETOF_VFTIMEGET( n1, "who2.txt", @t ) .AND. ValType( t ) == "T", "byref arg kept" )
   chk( LETOF_VFCOPYFILE( n1, "who2.txt", LETOF_VFPATH( "fromone.txt", n2 ) ) == 0 .AND. LETOF_VFLOAD( n2, "fromone.txt" ) == "one", "copy between servers" )
   h := LETOF_VFTEMPFILE( n2, @c, "", "tp", ".tmp" )
   chk( ! Empty( h ) .AND. c = "letof" + hb_ntos( n2 ) + ":" .AND. LETOF_VFEXISTS( c ), "tempfile at server " + hb_CStr( c ) )
   LETOF_VFCLOSE( h )
   LETOF_VFERASE( c )
   chk( LETOF_VFPATH( "a.txt", n2 ) == "letof" + hb_ntos( n2 ) + ":a.txt", "vfpath with conn" )
   chk( hb_vfLoad( "letof" + hb_ntos( n1 ) + ":who2.txt" ) == "one", "plain hb_vf with letof<n>:" )
   ? "PASS", s_nOk, "FAIL", s_nBad
   RETURN
STATIC PROCEDURE chk( l, c )
   IF l ; s_nOk++ ; ELSE ; s_nBad++ ; ENDIF
   ? iif( l, "ok  ", "FAIL" ), c
   RETURN
