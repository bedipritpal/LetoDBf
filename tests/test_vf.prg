/* LETOF_VF*(): hb_vf*() on files at the LetoDBf server ( needs EnableFileFunc = 1 )
   usage: test_vf [ //host:port/ ]   -- works in DataPath subfolders vft and vdel */
#include "fileio.ch"
REQUEST LETO
STATIC s_nOk := 0, s_nBad := 0
PROCEDURE Main( cAddr )
   /* LETOF_VF*() make every name a server name; a local side needs plain hb_vf*() */
   LOCAL h, h2, cBig, cBuf, n, aDir, tTime, nAttr, cTmp, cName, i
   hb_default( @cAddr, "//127.0.0.1:2812/" )
   IF leto_Connect( cAddr ) == -1
      ? "connect failed", leto_Connect_Err() ; QUIT
   ENDIF
   chk( LETOF_VFREGISTER(), "driver registered" )
   chk( LETOF_VFPATH( "x/y.txt" ) == "letof:x/y.txt", "vfpath" )
   chk( LETOF_VFDIRMAKE( "letof:vft" ) == 0, "dirmake" )
   chk( LETOF_VFDIREXISTS( "letof:vft" ), "direxists" )
   chk( ! LETOF_VFDIREXISTS( "letof:nope" ), "direxists no" )
   chk( ! LETOF_VFISLOCAL( "letof:vft/a.bin" ), "not local" )

   h := LETOF_VFOPEN( "letof:vft/a.bin", FO_CREAT + FO_TRUNC + FO_READWRITE )
   chk( ! Empty( h ), "open/create " + hb_ntos( FError() ) )
   cBig := ""
   FOR i := 1 TO 3 * 1024 * 1024 / 16
      cBig += Chr( i % 256 ) + Chr( 0 ) + "abcdefghijklmn"
   NEXT
   cBig += hb_randStr( 4097 )
   chk( LETOF_VFWRITE( h, cBig ) == Len( cBig ), "write 3MB+ chunked" )
   chk( LETOF_VFSIZE( h ) == Len( cBig ), "size" )
   chk( LETOF_VFEOF( h ), "eof after write" )
   chk( LETOF_VFSEEK( h, 0, FS_SET ) == 0, "seek set" )
   chk( ! LETOF_VFEOF( h ), "not eof" )
   cBuf := LETOF_VFREADLEN( h, Len( cBig ) )
   chk( cBuf == cBig, "readlen matches" )
   chk( LETOF_VFSEEK( h, -10, FS_END ) == Len( cBig ) - 10, "seek end" )
   cBuf := Space( 20 )
   chk( LETOF_VFREAD( h, @cBuf, 20 ) == 10 .AND. Left( cBuf, 10 ) == Right( cBig, 10 ), "short read at end" )
   chk( LETOF_VFSEEK( h, -5, FS_RELATIVE ) == Len( cBig ) - 5, "seek relative" )
   chk( LETOF_VFWRITEAT( h, "HELLO", , 100 ) == 5, "writeat" )
   cBuf := Space( 5 )
   chk( LETOF_VFREADAT( h, @cBuf, 5, 100 ) == 5 .AND. cBuf == "HELLO", "readat" )
   chk( LETOF_VFSEEK( h, 0, FS_RELATIVE ) == Len( cBig ) - 5, "writeat/readat keep position" )
   chk( LETOF_VFTRUNC( h, 1000 ), "trunc" )
   chk( LETOF_VFSIZE( h ) == 1000, "size after trunc" )
   LETOF_VFSEEK( h, 500, FS_SET )
   chk( LETOF_VFWRITE( h, "" ) == 0 .AND. LETOF_VFSIZE( h ) == 500, "write empty truncates at pos" )
   LETOF_VFCOMMIT( h )
   chk( LETOF_VFCONFIG( h, HB_VF_IONAME ) == "LETOF:", "config ioname" )
   chk( LETOF_VFHANDLE( h ) == -1, "no local handle" )
   chk( LETOF_VFSEEK( h, -1000, FS_SET ) == 500 .AND. FError() == 25, "negative seek refused, position kept" )
   chk( LETOF_VFCLOSE( h ), "close" )

   chk( LETOF_VFSAVE( "letof:vft/s.txt", "line1" + hb_eol() + "line2" ), "vfsave" )
   chk( LETOF_VFLOAD( "letof:vft/s.txt" ) == "line1" + hb_eol() + "line2", "vfload" )
   chk( leto_MemoRead( "vft/s.txt" ) == "line1" + hb_eol() + "line2", "same file via leto_MemoRead" )
   chk( LETOF_VFEXISTS( "letof:vft/s.txt" ), "exists" )
   chk( LETOF_VFRENAME( "letof:vft/s.txt", "letof:vft/r.txt" ) == 0 .AND. LETOF_VFEXISTS( "letof:vft/r.txt" ) .AND. ! LETOF_VFEXISTS( "letof:vft/s.txt" ), "rename" )
   chk( LETOF_VFCOPYFILE( "letof:vft/r.txt", "letof:vft/c.txt" ) == 0 .AND. LETOF_VFLOAD( "letof:vft/c.txt" ) == LETOF_VFLOAD( "letof:vft/r.txt" ), "copy at server" )
   FErase( hb_DirTemp() + "local.txt" )
   chk( hb_vfCopyFile( "letof:vft/r.txt", hb_DirTemp() + "local.txt" ) == 0 .AND. hb_MemoRead( hb_DirTemp() + "local.txt" ) == LETOF_VFLOAD( "letof:vft/r.txt" ), "copy server -> local" )
   hb_MemoWrit( hb_DirTemp() + "up.txt", "uploaded" )
   chk( hb_vfCopyFile( hb_DirTemp() + "up.txt", "letof:vft/up.txt" ) == 0 .AND. LETOF_VFLOAD( "letof:vft/up.txt" ) == "uploaded", "copy local -> server" )
   chk( LETOF_VFMOVEFILE( "letof:vft/up.txt", "letof:vft/up2.txt" ) == 0 .AND. ! LETOF_VFEXISTS( "letof:vft/up.txt" ), "move" )
   chk( LETOF_VFTIMESET( "letof:vft/r.txt", hb_SToT( "20200102030405" ) ), "timeset" )
   chk( LETOF_VFTIMEGET( "letof:vft/r.txt", @tTime ) .AND. tTime == hb_SToT( "20200102030405" ), "timeget " + hb_TToS( tTime ) )
   chk( LETOF_VFATTRGET( "letof:vft/r.txt", @nAttr ), "attrget " + hb_ntos( nAttr ) )
   aDir := LETOF_VFDIRECTORY( "letof:vft/*.txt" )
   chk( Len( aDir ) == 3, "directory count " + hb_ntos( Len( aDir ) ) )
   chk( AScan( aDir, {| a | a[ 1 ] == "r.txt" .AND. a[ 2 ] == 11 } ) > 0, "directory entry" )
   chk( AScan( LETOF_VFDIRECTORY( "letof:", "D" ), {| a | a[ 1 ] == "vft" } ) > 0, "directory of DataPath" )
   chk( LETOF_VFDIRSPACE( "letof:vft" ) > 0, "dirspace" )
   chk( LETOF_VFLINKSYM( "letof:vft/r.txt", "letof:vft/sym.txt" ) == 0, "linksym " + hb_ntos( FError() ) )
   chk( LETOF_VFLINKREAD( "letof:vft/sym.txt" ) == "vft/r.txt", "linkread " + LETOF_VFLINKREAD( "letof:vft/sym.txt" ) )
   chk( LETOF_VFLOAD( "letof:vft/sym.txt" ) == LETOF_VFLOAD( "letof:vft/r.txt" ), "read through symlink" )
   chk( LETOF_VFLINK( "letof:vft/r.txt", "letof:vft/hard.txt" ) == 0, "hard link" )
   chk( LETOF_VFERASE( "letof:vft/hard.txt" ) == 0 .AND. ! LETOF_VFEXISTS( "letof:vft/hard.txt" ), "erase" )
   chk( LETOF_VFNAMEEXISTS( "letof:vft/r.txt" ), "nameexists (prg)" )
   chk( LETOF_VFDIRBUILD( "letof:vdel/d1/d2" ) .AND. LETOF_VFDIREXISTS( "letof:vdel/d1/d2" ), "dirbuild (prg)" )
   chk( LETOF_VFDIRUNBUILD( "letof:vdel/d1/d2" ) .AND. ! LETOF_VFDIREXISTS( "letof:vdel" ), "dirunbuild (prg)" )

   /* jail */
   chk( Empty( LETOF_VFOPEN( "letof:../../etc/passwd", FO_READ ) ), "jail: ../ refused" )
   chk( ! LETOF_VFEXISTS( "letof:/etc/passwd" ), "jail: absolute is relative to DataPath" )
   chk( LETOF_VFLINKSYM( "letof:../../etc/passwd", "letof:vft/evil" ) != 0, "jail: symlink out refused" )
   chk( Empty( LETOF_VFOPEN( "letof:a;b", FO_READ ) ) .AND. FError() != 0, "';' in name refused" )

   /* locks: two opens of one file */
   h  := LETOF_VFOPEN( "letof:vft/lock.bin", FO_CREAT + FO_READWRITE + FO_SHARED )
   h2 := LETOF_VFOPEN( "letof:vft/lock.bin", FO_READWRITE + FO_SHARED )
   chk( ! Empty( h ) .AND. ! Empty( h2 ), "two opens" )
   LETOF_VFWRITE( h, Replicate( "x", 100 ) )
   cBuf := Space( 3 )
   chk( LETOF_VFREADAT( h2, @cBuf, 3, 0 ) == 3 .AND. cBuf == "xxx", "second open sees data" )
   chk( LETOF_VFLOCK( h, 10, 5 ), "lock h" )
   chk( LETOF_VFLOCKTEST( h, 10, 5 ) > 0, "locktest own > 0 (as local)" )
   chk( LETOF_VFLOCKTEST( h2, 10, 5 ) > 0, "locktest other > 0" )
   chk( ! LETOF_VFLOCK( h2, 12, 5 ), "overlap lock refused" )
   chk( ! LETOF_VFUNLOCK( h2, 10, 5 ), "other cannot unlock" )
   chk( LETOF_VFLOCK( h2, 20, 5 ), "free region lock h2" )
   chk( LETOF_VFUNLOCK( h, 10, 5 ), "unlock h" )
   chk( LETOF_VFLOCK( h2, 10, 5, hb_bitOr( HB_FLX_EXCLUSIVE, HB_FLX_WAIT ) ), "wait-lock after unlock" )
   chk( LETOF_VFCLOSE( h2 ), "close h2 drops its locks" )
   chk( LETOF_VFLOCK( h, 10, 5 ) .AND. LETOF_VFLOCK( h, 20, 5 ), "regions free after close" )
   chk( LETOF_VFCLOSE( h ), "close h" )

   /* temp file at server */
   h := LETOF_VFTEMPFILESERVER( @cName, "letof:vft", "tmp", ".tmp" )
   chk( ! Empty( h ) .AND. cName = "letof:vft/tmp" .AND. Right( cName, 4 ) == ".tmp", "tempfile server " + hb_CStr( cName ) )
   chk( LETOF_VFEXISTS( cName ), "temp exists" )
   LETOF_VFCLOSE( h )
   chk( LETOF_VFERASE( cName ) == 0, "temp erase" )

   /* plain hb_vf* work too, connection by address */
   chk( hb_vfExists( "letof:" + cAddr + "vft/r.txt" ), "hb_vfExists with address" )
   chk( ! hb_vfExists( "letof://127.0.0.1:9999/vft/r.txt" ) .AND. FError() == 3, "unknown connection" )
   cTmp := hb_vfLoad( "letof:vft/r.txt" )
   chk( cTmp == "line1" + hb_eol() + "line2", "hb_vfLoad" )

   ? "PASS", s_nOk, "FAIL", s_nBad
   RETURN

STATIC PROCEDURE chk( l, c )
   IF l
      s_nOk++
   ELSE
      s_nBad++
   ENDIF
   ? iif( l, "ok  ", "FAIL" ), c
   RETURN
