/*
 * LetoDB compatibility functions built into the LetoDBf server, so applications
 * and letoudf.hrb modules written for LetoDB work unchanged.
 * A letoudf.hrb defining a function of the same name does not replace these.
 */

#include "fileio.ch"

/* leto_Zip()/ leto_UnZip() limits, as OpenADS uses for remote sessions */
#define ZIP_MAXENTRIES  100000
#define ZIP_MAXBYTES    1073741824
#define ZIP_MAXMSEC     30000
#define ZIP_BUFSIZE     65536

/* last leto_Zip()/ leto_UnZip() failure per connection: { nThreadID, cMessage } by user slot */
STATIC s_hZipError := { => }
STATIC s_mtxZip

INIT PROCEDURE leto_ZipInit()

   s_mtxZip := hb_mutexCreate()

   RETURN

/* Reverse( "abcdef" ) --> "fedcba", used in index keys */
FUNCTION Reverse( cString )

   LOCAL cRet := "", n

   IF ! HB_ISSTRING( cString )
      RETURN cString
   ENDIF
   FOR n := Len( cString ) TO 1 STEP -1
      cRet += SubStr( cString, n, 1 )
   NEXT

   RETURN cRet

/* same, under the name seen in some index keys */
FUNCTION Revers( cString )
   RETURN Reverse( cString )

/*
 * leto_Zip( [nUserStru,] cDirName, acFiles, nLevel, lOverwrite, cPassword, acExclude, lWithPath ) --> cZip | NIL
 * leto_UnZip( [nUserStru,] cDirName, cZip, cPassword, lWithPath, lOverwrite ) --> lSuccess
 * leto_ZipError() --> cMessage of the last failed leto_Zip()/ leto_UnZip() of this connection, "" after success
 *
 * Call form and defaults as LetoDB 2.19 letozip.prg: nUserStru first is accepted and ignored,
 * lWithPath defaults to .T., leto_UnZip() overwrites existing files by default ( lOverwrite .T. ).
 * The archive travels as a string: leto_Zip() returns it to the client, leto_UnZip() receives it.
 * Safety rules as OpenADS OAds_Zip()/ OAds_UnZip():
 * - cDirName and file names are mapped into DataPath like table names (data jail);
 *   a name outside DataPath fails, it does not fall back to DataPath
 * - nLevel 0..9 (0 = store), default 6; acFiles may hold wildcards; acExclude are file masks
 * - lWithPath .T. (default) keeps the sub folders, .F. stores/ extracts bare file names
 * - zip flushes the tables of this connection that cover a source file before reading it
 * - every failure is loud: a missing source, nothing to zip, a bad level, a read or write error,
 *   a source that grows while read, a bad password or CRC, an entry name with "..", a drive or a
 *   leading slash, a flat-mode name collision
 * - unzip checks all entries before it writes anything: a target that exists is replaced
 *   (lOverwrite .F.: fails), a target whose table is open by any user fails always
 * - each file is extracted to a temporary name and renamed when complete; timestamps are restored
 * - limits: 100000 entries, 1 GiB of file data, 30 seconds
 * lOverwrite of leto_Zip() is accepted and ignored: no archive file is left on the server.
 * Low level hbmzip functions only: hb_ZipFile()/hb_UnzipFile() crashed server threads.
 */

FUNCTION leto_Zip( ... )

   LOCAL aParams := hb_AParams()

   IF Len( aParams ) > 0 .AND. HB_ISNUMERIC( aParams[ 1 ] )
      hb_ADel( aParams, 1, .T. )
   ENDIF
   ASize( aParams, 7 )

   s_ZipSetError( "" )

   RETURN s_Zip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ], aParams[ 5 ], aParams[ 6 ], hb_defaultValue( aParams[ 7 ], .T. ) )

FUNCTION leto_UnZip( ... )

   LOCAL aParams := hb_AParams()

   IF Len( aParams ) > 0 .AND. HB_ISNUMERIC( aParams[ 1 ] )
      hb_ADel( aParams, 1, .T. )
   ENDIF
   ASize( aParams, 5 )

   /* LetoDB order: cPassword, lWithPath, then lOverwrite */
   RETURN s_UnZip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ], hb_defaultValue( aParams[ 5 ], .T. ), hb_defaultValue( aParams[ 4 ], .T. ) )

FUNCTION leto_ZipError()

   LOCAL aErr

   hb_mutexLock( s_mtxZip )
   aErr := hb_HGetDef( s_hZipError, leto_GetUStruID(), { 0, "" } )
   hb_mutexUnlock( s_mtxZip )

   RETURN iif( aErr[ 1 ] == hb_threadID(), aErr[ 2 ], "" )

/*
 * Server-side archives, called by the client functions LETOF_ZIP() and LETOF_UNZIP(),
 * same arguments and results as OpenADS OAds_Zip()/ OAds_UnZip():
 * leto_ZipFiles( cSrcDir, acFiles, cZipDir, cZipName, nLevel, lOverwrite, cPassword, acExclude, lWithPath )
 *    --> { nFiles, nBytes, nArchiveBytes, cArchive } | NIL
 *    empty cZipDir (and no folder in cZipName): <DataPath>/backup/<name>_YYYYMMDD.zip,
 *    else <DataPath>/<cZipDir>/<cZipName> as given; cArchive is relative to DataPath.
 *    An existing archive fails unless lOverwrite.
 * leto_UnZipFiles( cDir, cZip, cPassword, lOverwrite, lWithPath ) --> { nFiles, nBytes, nArchiveBytes } | NIL
 *    a bare cZip is looked up in <DataPath>/backup/ first; empty cDir extracts next to the archive.
 */
FUNCTION leto_ZipFiles( cSrcDir, acFiles, cZipDir, cZipName, nLevel, lOverwrite, cPassword, acExclude, lWithPath )

   LOCAL cRoot := hb_DirSepAdd( leto_GetAppOptions( 1 ) ), cDir, cBase, nPos, cArchive, aRet

   s_ZipSetError( "" )
   hb_default( @lOverwrite, .F. )
   IF ! HB_ISSTRING( cSrcDir ) .OR. ! HB_ISSTRING( cZipDir ) .OR. ! HB_ISSTRING( cZipName )
      RETURN s_ZipNil( "zip: bad arguments" )
   ENDIF
   cZipName := StrTran( cZipName, "\", "/" )
   cBase := cZipName
   IF ( nPos := RAt( "/", cZipName ) ) > 0
      cZipDir := hb_DirSepAdd( cZipDir ) + Left( cZipName, nPos - 1 )
      cBase := SubStr( cZipName, nPos + 1 )
   ENDIF
   IF Empty( cBase ) .OR. cBase == "." .OR. cBase == ".." .OR. ":" $ cBase
      RETURN s_ZipNil( "zip: bad archive name" )
   ENDIF
   IF Empty( cZipDir )
      /* dated backup repository, name minted here */
      IF Lower( Right( cBase, 4 ) ) == ".zip" .AND. Len( cBase ) > 4
         cBase := hb_StrShrink( cBase, 4 )
      ENDIF
      cDir := cRoot + "backup" + hb_ps()
      cBase += "_" + DToS( Date() ) + ".zip"
   ELSEIF Empty( cDir := s_Dir( cZipDir ) )
      RETURN s_ZipNil( "zip: path outside data directory: " + cZipDir )
   ENDIF
   IF ! hb_DirExists( cDir ) .AND. ! hb_DirBuild( cDir )
      RETURN s_ZipNil( "zip: cannot create archive dir: " + cDir )
   ENDIF
   cArchive := cDir + cBase
   IF ! lOverwrite .AND. hb_vfExists( cArchive )
      RETURN s_ZipNil( "zip: archive exists (overwrite off): " + s_Rel( cArchive ) )
   ENDIF
   IF ( aRet := s_Zip( cSrcDir, acFiles, nLevel, cPassword, acExclude, lWithPath, cArchive ) ) == NIL
      RETURN NIL
   ENDIF

   RETURN { aRet[ 1 ], aRet[ 2 ], hb_vfSize( cArchive ), s_Rel( cArchive ) }

FUNCTION leto_UnZipFiles( cDir, cZip, cPassword, lOverwrite, lWithPath )

   LOCAL cArchive, cDest := "", aRet

   s_ZipSetError( "" )
   IF HB_ISSTRING( cDir ) .AND. ! Empty( cDir ) .AND. Empty( cDest := s_Dir( cDir ) )
      RETURN s_ZipNil( "unzip: path outside data directory: " + cDir )
   ENDIF
   IF Empty( cArchive := s_ZipArchive( cZip, "unzip" ) )
      RETURN NIL
   ENDIF
   IF Empty( cDest )
      cDest := hb_FNameDir( cArchive )
   ENDIF
   IF ( aRet := s_UnZipFile( cDest, cArchive, cPassword, lOverwrite, lWithPath ) ) == NIL
      RETURN NIL
   ENDIF

   RETURN { aRet[ 1 ], aRet[ 2 ], hb_vfSize( cArchive ) }

/*
 * leto_ZipList( cZip [, lVerbose ] ) --> aFiles, {} on error; called by LETOF_ZIPFILELIST()/ LETOF_ZIPFILECOUNT()
 * as OpenADS OAds_ZipFileList(): names as stored, or with lVerbose rows of
 * { cName, nSize, nMethod, nCompSize, nRatio, dDate, cTime, cCRC, nInternalAttr, lCrypted, cComment }.
 * cZip resolves like leto_UnZipFiles(); needs no password.
 */
FUNCTION leto_ZipList( cZip, lVerbose )

   LOCAL aRet := {}, cArchive, hUnzip, nErr, cName, tDate, cTime, nIntAttr, nMethod, nSize, nComp, lCrypted, cComment, nCRC

   s_ZipSetError( "" )
   hb_default( @lVerbose, .F. )
   IF ! Empty( cArchive := s_ZipArchive( cZip, "ziplist" ) )
      IF Empty( hUnzip := hb_unzipOpen( cArchive ) )
         s_ZipFail( "ziplist: not a zip archive: " + cZip )
      ELSE
         nErr := hb_unzipFileFirst( hUnzip )
         DO WHILE nErr == 0 .AND. Len( aRet ) < ZIP_MAXENTRIES
            cName := ""
            cComment := ""
            hb_unzipFileInfo( hUnzip, @cName, @tDate, @cTime, @nIntAttr,, @nMethod, @nSize, @nComp, @lCrypted, @cComment, @nCRC )
            IF lVerbose
               AAdd( aRet, { cName, nSize, nMethod, nComp, iif( nSize > 0, Round( nComp * 100 / nSize, 0 ), 0 ), ;
                             hb_TToD( tDate ), cTime, hb_NumToHex( nCRC, 8 ), nIntAttr, lCrypted, hb_defaultValue( cComment, "" ) } )
            ELSE
               AAdd( aRet, cName )
            ENDIF
            nErr := hb_unzipFileNext( hUnzip )
         ENDDO
         hb_unzipClose( hUnzip )
      ENDIF
   ENDIF

   RETURN aRet

/* archive name --> full name: a bare name is looked up in <DataPath>/backup/ first; "" on failure */
STATIC FUNCTION s_ZipArchive( cZip, cWhat )

   LOCAL cRoot := hb_DirSepAdd( leto_GetAppOptions( 1 ) ), cArchive

   IF ! HB_ISSTRING( cZip ) .OR. Empty( cZip )
      s_ZipFail( cWhat + ": bad archive name" )
      RETURN ""
   ENDIF
   IF ! ( "/" $ cZip .OR. "\" $ cZip .OR. ":" $ cZip ) .AND. hb_vfExists( cRoot + "backup" + hb_ps() + cZip )
      cArchive := cRoot + "backup" + hb_ps() + cZip
   ELSEIF Empty( cArchive := leto_ZipPath( cZip ) )
      s_ZipFail( cWhat + ": path outside data directory: " + cZip )
      RETURN ""
   ENDIF
   IF ! hb_vfExists( cArchive )
      s_ZipFail( cWhat + ": archive not found: " + cZip )
      RETURN ""
   ENDIF

   RETURN cArchive

/* full name --> relative to DataPath, "/" separated */
STATIC FUNCTION s_Rel( cFull )

   LOCAL cRoot := hb_DirSepAdd( leto_GetAppOptions( 1 ) )

   IF hb_FileMatch( Left( cFull, Len( cRoot ) ), cRoot )
      cFull := SubStr( cFull, Len( cRoot ) + 1 )
   ENDIF

   RETURN StrTran( cFull, "\", "/" )

STATIC PROCEDURE s_ZipSetError( cMessage )

   hb_mutexLock( s_mtxZip )
   s_hZipError[ leto_GetUStruID() ] := { hb_threadID(), cMessage }
   hb_mutexUnlock( s_mtxZip )

   RETURN

/* cOut NIL: archive in a temporary file, returned as string;
   cOut a full name: archive written there, { nFiles, nBytes } returned */
STATIC FUNCTION s_Zip( cDirName, acFiles, nLevel, cPassword, acExclude, lWithPath, cOut )

   LOCAL cDir, cFN, aFile, aList := {}, aFull := {}, cFull, cZip, cTmp, hZip, nH
   LOCAL nBytes := 0, nStart := hb_MilliSeconds(), lOk, cEntry, tDate, nAttr, nCRC, nSize, nRead, nLen, cBuf

   hb_default( @nLevel, 6 )
   hb_default( @lWithPath, .F. )
   IF HB_ISSTRING( acFiles )
      acFiles := { acFiles }
   ENDIF
   IF HB_ISSTRING( acExclude )
      acExclude := { acExclude }
   ENDIF
   IF ! HB_ISARRAY( acExclude )
      acExclude := {}
   ENDIF
   IF ! HB_ISNUMERIC( nLevel ) .OR. nLevel < 0 .OR. nLevel > 9 .OR. Int( nLevel ) != nLevel
      RETURN s_ZipNil( "zip: level must be 0..9" )
   ELSEIF ! HB_ISARRAY( acFiles ) .OR. Empty( acFiles )
      RETURN s_ZipNil( "zip: empty file list" )
   ELSEIF Empty( cDir := s_Dir( cDirName ) )
      RETURN s_ZipNil( "zip: path outside data directory: " + hb_CStr( cDirName ) )
   ELSEIF ! hb_DirExists( cDir )
      RETURN s_ZipNil( "zip: source dir not found: " + hb_CStr( cDirName ) )
   ENDIF

   /* resolve the sources: wildcards expand, explicit names must exist */
   FOR EACH cFN IN acFiles
      IF ! HB_ISSTRING( cFN ) .OR. Empty( cFN )
         RETURN s_ZipNil( "zip: bad file name" )
      ENDIF
      IF "?" $ cFN .OR. "*" $ cFN
         IF Empty( cFull := s_Src( cDir, hb_FNameDir( cFN ) ) )
            RETURN s_ZipNil( "zip: path outside data directory: " + cFN )
         ENDIF
         FOR EACH aFile IN hb_vfDirectory( cFull + hb_FNameNameExt( cFN ) )
            s_ZipAdd( aList, aFull, cDir, cFull + aFile[ 1 ], acExclude, lWithPath, cOut )
         NEXT
      ELSEIF Empty( cFull := s_Src( cDir, cFN ) )
         RETURN s_ZipNil( "zip: path outside data directory: " + cFN )
      ELSEIF ! hb_vfExists( cFull )
         RETURN s_ZipNil( "zip: source not found: " + cFN )
      ELSE
         s_ZipAdd( aList, aFull, cDir, cFull, acExclude, lWithPath, cOut )
      ENDIF
   NEXT
   IF Empty( aList )
      RETURN s_ZipNil( "zip: nothing left after excludes" )
   ELSEIF Len( aList ) > ZIP_MAXENTRIES
      RETURN s_ZipNil( "zip: resource budget exceeded" )
   ENDIF
   FOR EACH cFull IN aFull
      IF ( nSize := hb_vfSize( cFull ) ) < 0
         RETURN s_ZipNil( "zip: cannot read source: " + aList[ cFull:__enumIndex() ] )
      ENDIF
      nBytes += nSize
   NEXT
   IF nBytes > ZIP_MAXBYTES
      RETURN s_ZipNil( "zip: resource budget exceeded" )
   ENDIF

   /* flush-and-go: buffered writes of this connection reach the files first */
   IF ! leto_ZipFlush( aFull )
      RETURN s_ZipNil( "zip: flush of an open table failed" )
   ENDIF

   IF cOut == NIL
      nH := hb_FTempCreateEx( @cTmp, hb_DirSepAdd( leto_GetAppOptions( 1 ) ), "letozip", ".zip" )
   ELSE
      nH := FCreate( cTmp := cOut + ".letotmp" )
   ENDIF
   IF nH == F_ERROR
      RETURN s_ZipNil( "zip: cannot create temporary archive" )
   ENDIF
   FClose( nH )
   IF Empty( hZip := hb_zipOpen( cTmp ) )
      FErase( cTmp )
      RETURN s_ZipNil( "zip: cannot create temporary archive" )
   ENDIF

   lOk := .T.
   cBuf := Space( ZIP_BUFSIZE )
   FOR EACH cEntry IN aList
      cFull := aFull[ cEntry:__enumIndex() ]
      nSize := hb_vfSize( cFull )
      IF hb_MilliSeconds() - nStart > ZIP_MAXMSEC
         lOk := s_ZipFail( "zip: execution deadline" )
         EXIT
      ELSEIF ( nH := FOpen( cFull, FO_READ + FO_SHARED ) ) == F_ERROR
         lOk := s_ZipFail( "zip: cannot read source: " + cEntry )
         EXIT
      ENDIF
      /* a password needs the CRC before the data */
      nCRC := 0
      IF ! Empty( cPassword )
         nRead := s_ZipCrc( nH, nSize, @nCRC, cBuf, nStart )
         IF ! nRead == nSize
            FClose( nH )
            lOk := s_ZipFail( iif( nRead == -2, "zip: execution deadline", ;
                              iif( nRead > nSize, "zip: source grew during archive: ", "zip: cannot read source: " ) + cEntry ) )
            EXIT
         ENDIF
         FSeek( nH, 0, FS_SET )
      ENDIF
      hb_FGetDateTime( cFull, @tDate )
      hb_FGetAttr( cFull, @nAttr )
      IF hb_zipFileCreate( hZip, cEntry, tDate,, 0, nAttr, iif( nLevel == 0, 0, 8 ), nLevel, ;
                           iif( Empty( cPassword ), NIL, cPassword ), nCRC ) != 0
         FClose( nH )
         lOk := s_ZipFail( "zip: cannot add entry: " + cEntry )
         EXIT
      ENDIF
      nRead := 0
      DO WHILE .T.
         nLen := FRead( nH, @cBuf, ZIP_BUFSIZE )
         IF nLen <= 0
            EXIT
         ENDIF
         nRead += nLen
         IF nRead > nSize
            lOk := s_ZipFail( "zip: source grew during archive: " + cEntry )
            EXIT
         ELSEIF hb_zipFileWrite( hZip, cBuf, nLen ) != 0
            lOk := s_ZipFail( "zip: write failed for entry: " + cEntry )
            EXIT
         ELSEIF hb_MilliSeconds() - nStart > ZIP_MAXMSEC
            lOk := s_ZipFail( "zip: execution deadline" )
            EXIT
         ENDIF
      ENDDO
      IF lOk .AND. ( FError() != 0 .OR. nRead != nSize )
         lOk := s_ZipFail( "zip: cannot read source: " + cEntry )
      ENDIF
      FClose( nH )
      IF hb_zipFileClose( hZip ) != 0 .AND. lOk
         lOk := s_ZipFail( "zip: write failed for entry: " + cEntry )
      ENDIF
      IF ! lOk
         EXIT
      ENDIF
   NEXT
   IF hb_zipClose( hZip ) != 0 .AND. lOk
      lOk := s_ZipFail( "zip: cannot finalize archive" )
   ENDIF
   IF lOk .AND. cOut != NIL
      /* publish the complete archive under its name */
      IF hb_vfExists( cOut ) .AND. FErase( cOut ) == F_ERROR
         s_ZipFail( "zip: cannot replace archive: " + cOut )
      ELSEIF FRename( cTmp, cOut ) == F_ERROR
         s_ZipFail( "zip: cannot write archive: " + cOut )
      ELSE
         cZip := { Len( aList ), nBytes }
      ENDIF
   ELSEIF lOk
      cZip := hb_MemoRead( cTmp )
      IF Empty( cZip )
         cZip := NIL
         s_ZipFail( "zip: cannot read temporary archive" )
      ENDIF
   ENDIF
   FErase( cTmp )

   RETURN cZip

/* CRC of the whole file: bytes read, -1 read error, -2 deadline */
STATIC FUNCTION s_ZipCrc( nH, nSize, nCRC, cBuf, nStart )

   LOCAL nRead := 0, nLen

   nCRC := 0
   DO WHILE ( nLen := FRead( nH, @cBuf, ZIP_BUFSIZE ) ) > 0
      nCRC := hb_crc32( Left( cBuf, nLen ), nCRC )
      nRead += nLen
      IF nRead > nSize
         EXIT
      ELSEIF hb_MilliSeconds() - nStart > ZIP_MAXMSEC
         RETURN -2
      ENDIF
   ENDDO

   RETURN iif( FError() != 0, -1, nRead )

/* entry name: bare name, or with lWithPath the path below cDir ( bare name for a file outside cDir ) */
STATIC PROCEDURE s_ZipAdd( aList, aFull, cDir, cFull, acExclude, lWithPath, cSkip )

   LOCAL cName := hb_FNameNameExt( cFull ), cEntry := cName

   IF lWithPath .AND. hb_FileMatch( Left( cFull, Len( cDir ) ), cDir )
      cEntry := StrTran( SubStr( cFull, Len( cDir ) + 1 ), "\", "/" )
   ENDIF
   IF AScan( acExclude, {| x | HB_ISSTRING( x ) .AND. hb_FileMatch( cName, x ) } ) == 0 .AND. ;
      AScan( aFull, {| x | hb_FileMatch( x, cFull ) } ) == 0 .AND. ;
      ( cSkip == NIL .OR. ! ( hb_FileMatch( cFull, cSkip ) .OR. hb_FileMatch( cFull, cSkip + ".letotmp" ) ) )
      AAdd( aList, cEntry )
      AAdd( aFull, cFull )
   ENDIF

   RETURN

STATIC FUNCTION s_UnZip( cDirName, cZip, cPassword, lOverwrite, lWithPath )

   LOCAL cDir, cTmp, nH, lOk

   s_ZipSetError( "" )
   IF ! HB_ISSTRING( cZip ) .OR. Empty( cZip )
      RETURN s_ZipFail( "unzip: empty archive" )
   ELSEIF Empty( cDir := s_Dir( cDirName ) )
      RETURN s_ZipFail( "unzip: path outside data directory: " + hb_CStr( cDirName ) )
   ENDIF

   nH := hb_FTempCreateEx( @cTmp, hb_DirSepAdd( leto_GetAppOptions( 1 ) ), "letozip", ".zip" )
   IF nH == F_ERROR
      RETURN s_ZipFail( "unzip: cannot create temporary archive" )
   ELSEIF FWrite( nH, cZip ) != hb_BLen( cZip )
      FClose( nH )
      FErase( cTmp )
      RETURN s_ZipFail( "unzip: cannot create temporary archive" )
   ENDIF
   FClose( nH )
   lOk := s_UnZipFile( cDir, cTmp, cPassword, lOverwrite, lWithPath ) != NIL
   FErase( cTmp )

   RETURN lOk

/* extract archive file cArchive into folder cDir (full names): { nFiles, nBytes } | NIL */
STATIC FUNCTION s_UnZipFile( cDir, cArchive, cPassword, lOverwrite, lWithPath )

   LOCAL hUnzip, nH, nErr, cName, tDate, nSize, lCrypted, nEntries := 0, nBytes := 0
   LOCAL aName := {}, aTarget := {}, aDate := {}, aSize := {}, aCRC := {}, cTarget, cInUse, lOk, cBuf, nRead, nWritten, cPart
   LOCAL nCRC, nActualCRC, nActualSize
   LOCAL nStart := hb_MilliSeconds()

   hb_default( @lOverwrite, .F. )
   hb_default( @lWithPath, .F. )
   IF Empty( hUnzip := hb_unzipOpen( cArchive ) )
      RETURN s_ZipNil( "unzip: not a zip archive" )
   ENDIF

   /* check every entry before anything is written */
   lOk := .T.
   nErr := hb_unzipFileFirst( hUnzip )
   DO WHILE nErr == 0
      cName := ""
      hb_unzipFileInfo( hUnzip, @cName, @tDate,,,,, @nSize,, @lCrypted,, @nCRC )
      cName := StrTran( cName, "\", "/" )
      IF ++nEntries > ZIP_MAXENTRIES .OR. ( nBytes += nSize ) > ZIP_MAXBYTES
         lOk := s_ZipFail( "unzip: resource budget exceeded" )
         EXIT
      ELSEIF ! s_NameOk( cName ) .OR. Left( cName, 1 ) == "/"
         lOk := s_ZipFail( "unzip: refusing entry name: " + cName )
         EXIT
      ELSEIF lCrypted .AND. Empty( cPassword )
         lOk := s_ZipFail( "unzip: invalid or missing encryption password: " + cName )
         EXIT
      ENDIF
      IF ! Right( cName, 1 ) == "/"  /* folder entries are created on demand */
         cPart := iif( lWithPath, cName, hb_FNameNameExt( cName ) )
         IF Empty( cTarget := s_Full( cDir, cPart ) )
            lOk := s_ZipFail( "unzip: target outside extraction directory: " + cName )
            EXIT
         ELSEIF AScan( aTarget, {| x | hb_FileMatch( x, cTarget ) } ) > 0
            lOk := s_ZipFail( "unzip: flat-mode name collision: " + cName )
            EXIT
         ELSEIF ! lOverwrite .AND. hb_vfExists( cTarget )
            lOk := s_ZipFail( "unzip: target exists (overwrite off): " + cPart )
            EXIT
         ENDIF
         AAdd( aName, cName )
         AAdd( aTarget, cTarget )
         AAdd( aDate, tDate )
         AAdd( aSize, nSize )
         AAdd( aCRC, nCRC )
      ENDIF
      nErr := hb_unzipFileNext( hUnzip )
   ENDDO
   IF lOk .AND. ! Empty( cInUse := leto_ZipInUse( aTarget ) )
      lOk := s_ZipFail( "unzip: target open: " + cInUse )
   ENDIF

   /* extract: each file to a temporary name, renamed when complete and CRC checked */
   IF lOk
      cBuf := Space( ZIP_BUFSIZE )
      nErr := hb_unzipFileFirst( hUnzip )
      DO WHILE nErr == 0 .AND. lOk
         cName := ""
         hb_unzipFileInfo( hUnzip, @cName )
         cName := StrTran( cName, "\", "/" )
         IF ( nSize := AScan( aName, {| x | x == cName } ) ) > 0
            cTarget := aTarget[ nSize ]
            cPart := cTarget + ".letotmp"
            IF ! hb_DirBuild( hb_FNameDir( cTarget ) )
               lOk := s_ZipFail( "unzip: cannot create directory: " + hb_FNameDir( cTarget ) )
            ELSEIF hb_unzipFileOpen( hUnzip, iif( Empty( cPassword ), NIL, cPassword ) ) != 0
               lOk := s_ZipFail( "unzip: cannot open entry (bad password?): " + cName )
            ELSEIF ( nH := FCreate( cPart ) ) == F_ERROR
               hb_unzipFileClose( hUnzip )
               lOk := s_ZipFail( "unzip: cannot write target: " + cName )
            ELSE
               nActualSize := 0
               nActualCRC := 0
               DO WHILE ( nRead := hb_unzipFileRead( hUnzip, @cBuf, ZIP_BUFSIZE ) ) > 0
                  nActualSize += nRead
                  nActualCRC := hb_crc32( Left( cBuf, nRead ), nActualCRC )
                  nWritten := FWrite( nH, cBuf, nRead )
                  IF nWritten != nRead
                     lOk := s_ZipFail( "unzip: cannot write target: " + cName )
                     EXIT
                  ELSEIF hb_MilliSeconds() - nStart > ZIP_MAXMSEC
                     lOk := s_ZipFail( "unzip: execution deadline" )
                     EXIT
                  ENDIF
               ENDDO
               IF ! FClose( nH ) .AND. lOk
                  lOk := s_ZipFail( "unzip: cannot write target: " + cName )
               ENDIF
               /* close reports a CRC mismatch when the whole entry was read */
               IF ( hb_unzipFileClose( hUnzip ) != 0 .OR. nRead < 0 .OR. ;
                    nActualSize != aSize[ nSize ] .OR. nActualCRC != aCRC[ nSize ] ) .AND. lOk
                  lOk := s_ZipFail( "unzip: entry failed (bad password or corrupt data): " + cName )
               ENDIF
               IF lOk
                  IF hb_vfExists( cTarget ) .AND. FErase( cTarget ) == F_ERROR
                     lOk := s_ZipFail( "unzip: cannot replace target: " + cName )
                  ELSEIF FRename( cPart, cTarget ) == F_ERROR
                     lOk := s_ZipFail( "unzip: cannot write target: " + cName )
                  ELSE
                     hb_FSetDateTime( cTarget, aDate[ nSize ] )
                  ENDIF
               ENDIF
               IF ! lOk
                  FErase( cPart )
               ENDIF
            ENDIF
         ENDIF
         nErr := hb_unzipFileNext( hUnzip )
      ENDDO
   ENDIF
   hb_unzipClose( hUnzip )

   RETURN iif( lOk, { Len( aTarget ), nBytes }, NIL )

STATIC FUNCTION s_ZipFail( cMessage )

   s_ZipSetError( cMessage )
   leto_wUsLog( "ERROR " + cMessage )

   RETURN .F.

STATIC FUNCTION s_ZipNil( cMessage )

   s_ZipFail( cMessage )

   RETURN NIL

/* DataPath based folder with trailing separator, "" when outside the data jail */
STATIC FUNCTION s_Dir( cDirName )

   LOCAL cRoot := hb_DirSepAdd( leto_GetAppOptions( 1 ) ), cDir

   IF Empty( cDirName )
      RETURN cRoot
   ELSEIF ! HB_ISSTRING( cDirName )
      RETURN ""
   ENDIF
   cDir := leto_ZipPath( cDirName )

   RETURN iif( Empty( cDir ), "", hb_DirSepAdd( cDir ) )

/* full name of cName below cDir, "" when it leaves cDir */
STATIC FUNCTION s_Full( cDir, cName )

   LOCAL cRoot := hb_DirSepAdd( leto_GetAppOptions( 1 ) ), cFull

   IF Empty( cName )
      RETURN cDir
   ELSEIF ! s_NameOk( cName )
      RETURN ""
   ENDIF
   cFull := leto_ZipPath( SubStr( cDir, Len( cRoot ) + 1 ) + cName )
   IF Right( cName, 1 ) $ "/\"
      cFull := hb_DirSepAdd( cFull )
   ENDIF

   RETURN iif( hb_FileMatch( Left( cFull, Len( cDir ) ), cDir ) .AND. Len( cFull ) >= Len( cDir ), cFull, "" )

/* source name for zip: relative to cDir, or a full name ( "C:\data\x.dbf", "\data\x.dbf" ) mapped
   into DataPath like table names, as OAds_Zip() accepts; "" when outside */
STATIC FUNCTION s_Src( cDir, cName )

   LOCAL cFull

   IF ! Empty( cName ) .AND. ( SubStr( cName, 2, 1 ) == ":" .OR. Left( cName, 1 ) $ "/\" )
      IF Empty( cFull := leto_ZipPath( cName ) )
         RETURN ""
      ENDIF
      RETURN iif( Right( cName, 1 ) $ "/\", hb_DirSepAdd( cFull ), cFull )
   ENDIF

   RETURN s_Full( cDir, cName )

/* no drive, no .. segment */
STATIC FUNCTION s_NameOk( c )

   LOCAL cPart

   c := StrTran( c, "\", "/" )
   IF ":" $ c
      RETURN .F.
   ENDIF
   FOR EACH cPart IN hb_ATokens( c, "/" )
      IF cPart == ".."
         RETURN .F.
      ENDIF
   NEXT

   RETURN .T.
