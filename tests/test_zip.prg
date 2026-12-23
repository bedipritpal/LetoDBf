/*
 * leto_Zip()/ leto_UnZip() test: run against a LetoDBf server with Allow_UDF = 1,
 * started with an empty DataPath folder used only for this test.
 * A failed leto_Zip() returns NIL on the server, which leto_UDF() hands to the
 * client as .T., so a failure is "not a string".
 * test_zip [ host[:port] ]
 */
REQUEST LETO
REQUEST DBFCDX

STATIC s_nFail := 0, s_nPass := 0

PROCEDURE Main( cAddr )

   LOCAL cPath, cZip, cZip2, xRet, n, nConn, cDay

   IF Empty( cAddr ) .OR. !( ":" $ cAddr )
      ? "Specify a disposable server host:port."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   cPath := "//" + cAddr + "/"
   IF ( nConn := leto_Connect( cPath ) ) == -1
      ? "no connection to", cPath
      ErrorLevel( 2 )
      RETURN
   ENDIF
   rddSetDefault( "LETO" )

   leto_DirMake( "zsrc" )
   leto_DirMake( "zsrc/sub" )
   /* source data: an open table with appends, plus a text file */
   dbCreate( cPath + "zsrc/cust", { { "NAME", "C", 20, 0 }, { "N", "N", 6, 0 } } )
   USE ( cPath + "zsrc/cust" ) NEW SHARED
   INDEX ON field->NAME TAG name
   FOR n := 1 TO 200
      dbAppend()
      field->NAME := "name" + hb_ntos( n )
      field->N := n
   NEXT
   leto_MemoWrite( "zsrc/note.txt", Replicate( "abc", 1000 ) )
   leto_MemoWrite( "zsrc/skip.tmp", "x" )

   /* zip while the table is open: flush-and-go must capture all 200 records */
   cZip := leto_UDF( "leto_Zip", "zsrc", { "*.*" }, 9, , , { "*.tmp" } )
   Check( "zip returns a string", HB_ISSTRING( cZip ) .AND. ! Empty( cZip ), leto_UDF( "leto_ZipError" ) )
   cZip2 := leto_UDF( "leto_Zip", "zsrc", { "*.*" }, 0, , , { "*.tmp" } )
   Check( "level 0 stores, larger than level 9", HB_ISSTRING( cZip2 ) .AND. hb_BLen( cZip2 ) > hb_BLen( cZip ) )
   Check( "exclude mask honoured", HB_ISSTRING( cZip ) .AND. ! "skip.tmp" $ cZip )

   /* failures are loud */
   Check( "missing source fails", ! HB_ISSTRING( leto_UDF( "leto_Zip", "zsrc", { "nothere.dbf" } ) ) )
   Check( "  message", "source not found" $ leto_UDF( "leto_ZipError" ), leto_UDF( "leto_ZipError" ) )
   Check( "bad level fails", ! HB_ISSTRING( leto_UDF( "leto_Zip", "zsrc", { "note.txt" }, 12 ) ) )
   Check( "dir outside DataPath fails", ! HB_ISSTRING( leto_UDF( "leto_Zip", "../..", { "*.*" } ) ) )
   Check( "nothing to zip fails", ! HB_ISSTRING( leto_UDF( "leto_Zip", "zsrc", { "*.tmp" }, , , , { "*.tmp" } ) ) )
   Check( "LetoDB form with nUserStru", HB_ISSTRING( leto_UDF( "leto_Zip", 0, "zsrc", { "note.txt" } ) ) )

   /* unzip into a new folder */
   xRet := leto_UDF( "leto_UnZip", "zdst", cZip, , , .F. )
   Check( "unzip to new folder", xRet == .T., leto_UDF( "leto_ZipError" ) )
   Check( "  text file equal", leto_MemoRead( "zdst/note.txt" ) == Replicate( "abc", 1000 ) )
   Check( "  excluded file absent", ! leto_File( "zdst/skip.tmp" ) )
   USE ( cPath + "zdst/cust" ) NEW SHARED ALIAS dst
   Check( "  table has 200 records", dst->( LastRec() ) == 200, dst->( LastRec() ) )
   dst->( ordSetFocus( "name" ) )
   Check( "  index usable", dst->( dbSeek( "name150" ) ) .AND. dst->N == 150 )

   /* overwrite rules */
   Check( "existing target fails with lOverwrite .F.", leto_UDF( "leto_UnZip", "zdst", cZip, , , .F. ) == .F. )
   Check( "  message", "target" $ leto_UDF( "leto_ZipError" ), leto_UDF( "leto_ZipError" ) )
   Check( "open target fails even with overwrite (default)", leto_UDF( "leto_UnZip", "zdst", cZip ) == .F. )
   Check( "  message", "target open" $ leto_UDF( "leto_ZipError" ), leto_UDF( "leto_ZipError" ) )
   dst->( dbCloseArea() )
   Check( "closed target overwritten by default (LetoDB)", leto_UDF( "leto_UnZip", "zdst", cZip ) == .T., leto_UDF( "leto_ZipError" ) )

   /* passwords */
   cZip2 := leto_UDF( "leto_Zip", "zsrc", { "note.txt" }, 6, , "secret" )
   Check( "zip with password", HB_ISSTRING( cZip2 ) )
   Check( "unzip without password fails", leto_UDF( "leto_UnZip", "zpw", cZip2 ) == .F. )
   Check( "unzip with wrong password fails", leto_UDF( "leto_UnZip", "zpw", cZip2, "wrong" ) == .F. )
   Check( "  no partial file left", ! leto_File( "zpw/note.txt" ) .AND. ! leto_File( "zpw/note.txt.letotmp" ) )
   Check( "unzip with password", leto_UDF( "leto_UnZip", "zpw", cZip2, "secret" ) == .T., leto_UDF( "leto_ZipError" ) )
   Check( "  content equal", leto_MemoRead( "zpw/note.txt" ) == Replicate( "abc", 1000 ) )

   /* paths */
   leto_MemoWrite( "zsrc/sub/deep.txt", "deep" )
   cZip2 := leto_UDF( "leto_Zip", "zsrc", { "note.txt", "sub/deep.txt" } )
   Check( "zip with path (default, LetoDB)", HB_ISSTRING( cZip2 ) .AND. "sub/deep.txt" $ cZip2 )
   Check( "unzip with path (default)", leto_UDF( "leto_UnZip", "zwp", cZip2 ) == .T. .AND. leto_MemoRead( "zwp/sub/deep.txt" ) == "deep" )
   Check( "unzip flat (lWithPath .F., 5th)", leto_UDF( "leto_UnZip", "zflat", cZip2, , .F. ) == .T. .AND. leto_MemoRead( "zflat/deep.txt" ) == "deep" )
   Check( "zip without path stores bare names", HB_ISSTRING( cZip2 := leto_UDF( "leto_Zip", "zsrc", { "sub/deep.txt" }, , , , , .F. ) ) .AND. ! "sub/" $ cZip2 )
   Check( "zip-slip entry refused", leto_UDF( "leto_UnZip", "zevil", hb_StrReplace( cZip2, { "deep.txt" => "../x.txt" } ) ) == .F. )
   Check( "  message", "refusing" $ leto_UDF( "leto_ZipError" ) .OR. "not a zip" $ leto_UDF( "leto_ZipError" ), leto_UDF( "leto_ZipError" ) )
   Check( "garbage archive fails", leto_UDF( "leto_UnZip", "zbad", "not a zip at all" ) == .F. )

   /* server-side archives: LETOF_ZIP()/ LETOF_UNZIP(), same as OAds_Zip()/ OAds_UnZip() */
   cDay := DToS( Date() )
   xRet := LETOF_ZIP( "zsrc", { "*.*" }, "", "nightly.zip", 6, , , { "*.tmp" } )
   Check( "LETOF_ZIP to backup/", HB_ISARRAY( xRet ) .AND. xRet[ 4 ] == "backup/nightly_" + cDay + ".zip" .AND. xRet[ 1 ] == 3, ;
          iif( HB_ISARRAY( xRet ), xRet, LETOF_ZIPERROR() ) )
   Check( "  archive at the server", leto_File( "backup/nightly_" + cDay + ".zip" ) )
   Check( "  sizes reported", HB_ISARRAY( xRet ) .AND. xRet[ 2 ] > 0 .AND. xRet[ 3 ] > 0 )
   Check( "existing archive fails without lOverwrite", LETOF_ZIP( "zsrc", { "*.*" }, "", "nightly" ) == NIL )
   Check( "  message", "exists" $ LETOF_ZIPERROR(), LETOF_ZIPERROR() )
   Check( "existing archive replaced with lOverwrite", HB_ISARRAY( LETOF_ZIP( "zsrc", { "*.*" }, "", "nightly", 6, .T., , { "*.tmp" } ) ) )
   xRet := LETOF_ZIP( nConn, "zsrc", { "note.txt" }, "bkp", "my.zip" )
   Check( "LETOF_ZIP with connection to explicit folder", HB_ISARRAY( xRet ) .AND. xRet[ 4 ] == "bkp/my.zip" .AND. xRet[ 1 ] == 1, xRet )
   Check( "LETOF_ZIPFILECOUNT bare name from backup/", LETOF_ZIPFILECOUNT( "nightly_" + cDay + ".zip" ) == 3 )
   xRet := LETOF_ZIPFILELIST( nConn, "backup/nightly_" + cDay + ".zip" )
   Check( "LETOF_ZIPFILELIST names", HB_ISARRAY( xRet ) .AND. Len( xRet ) == 3 .AND. AScan( xRet, "note.txt" ) > 0, xRet )
   xRet := LETOF_ZIPFILELIST( "bkp/my.zip", .T. )
   Check( "LETOF_ZIPFILELIST verbose row", HB_ISARRAY( xRet ) .AND. Len( xRet ) == 1 .AND. Len( xRet[ 1 ] ) == 11 .AND. ;
          xRet[ 1, 1 ] == "note.txt" .AND. xRet[ 1, 2 ] >= 3000 .AND. xRet[ 1, 6 ] == Date() .AND. Len( xRet[ 1, 8 ] ) == 8, xRet )
   Check( "LETOF_ZIPFILECOUNT missing archive is 0", LETOF_ZIPFILECOUNT( "nothere.zip" ) == 0 )
   /* Typical application call: full source names, cZipDir from hb_FNameSplit() with drive and trailing slash, NIL password */
   xRet := LETOF_ZIP( "C:\zsrc", { "C:\zsrc\cust.dbf", "\zsrc\note.txt", "c:\zsrc\sub\deep.txt" }, "c:\creative.bkp\", "full.zip", -1, .F., NIL, , .T. )
   Check( "LETOF_ZIP with full names, drive zip dir", HB_ISARRAY( xRet ) .AND. xRet[ 1 ] == 3 .AND. xRet[ 4 ] == "creative.bkp/full.zip", ;
          iif( HB_ISARRAY( xRet ), xRet, LETOF_ZIPERROR() ) )
   xRet := LETOF_ZIPFILELIST( "creative.bkp/full.zip" )
   Check( "  entries relative to the source dir", HB_ISARRAY( xRet ) .AND. AScan( xRet, "sub/deep.txt" ) > 0 .AND. AScan( xRet, "cust.dbf" ) > 0, xRet )
   Check( "archive folder outside DataPath fails", LETOF_ZIP( "zsrc", { "note.txt" }, "../..", "x.zip" ) == NIL )
   xRet := LETOF_UNZIP( "zun", "nightly_" + cDay + ".zip" )
   Check( "LETOF_UNZIP bare name from backup/", HB_ISARRAY( xRet ) .AND. xRet[ 1 ] == 3, iif( HB_ISARRAY( xRet ), xRet, LETOF_ZIPERROR() ) )
   USE ( cPath + "zun/cust" ) NEW SHARED ALIAS un
   Check( "  table has 200 records", un->( LastRec() ) == 200 )
   un->( dbCloseArea() )
   Check( "LETOF_UNZIP again fails without lOverwrite", LETOF_UNZIP( "zun", "nightly_" + cDay + ".zip" ) == NIL )
   xRet := LETOF_UNZIP( "bkp/my.zip" )
   Check( "LETOF_UNZIP next to the archive", HB_ISARRAY( xRet ) .AND. leto_MemoRead( "bkp/note.txt" ) == Replicate( "abc", 1000 ), ;
          iif( HB_ISARRAY( xRet ), xRet, LETOF_ZIPERROR() ) )
   Check( "LETOF_UNZIP missing archive fails", LETOF_UNZIP( "zun", "nothere.zip" ) == NIL .AND. "not found" $ LETOF_ZIPERROR() )

   dbCloseAll()
   ? hb_ntos( s_nPass ) + " passed, " + hb_ntos( s_nFail ) + " failed"
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE Check( cWhat, lOk, xInfo )

   IF HB_ISLOGICAL( lOk ) .AND. lOk
      s_nPass++
      ? "PASS", cWhat
   ELSE
      s_nFail++
      ? "FAIL", cWhat, iif( xInfo == NIL, "", hb_ValToExp( xInfo ) )
   ENDIF

   RETURN
