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
 * leto_UnZip( [nUserStru,] cDirName, cZip, cPassword, lOverwrite, lWithPath ) --> lSuccess
 * leto_ZipError() --> cMessage of the last failed leto_Zip()/ leto_UnZip() of this connection, "" after success
 *
 * LetoDB passes nUserStru first; it is accepted and ignored. The archive travels as a string:
 * leto_Zip() returns it to the client, leto_UnZip() receives it from the client.
 * Rules follow OpenADS OAds_Zip()/ OAds_UnZip():
 * - cDirName and file names are mapped into DataPath like table names (data jail);
 *   a name outside DataPath fails, it does not fall back to DataPath
 * - nLevel 0..9 (0 = store), default 6; acFiles may hold wildcards; acExclude are file masks
 * - lWithPath .F. (default) stores/ extracts bare file names, .T. keeps the sub folders
 * - zip flushes the tables of this connection that cover a source file before reading it
 * - every failure is loud: a missing source, nothing to zip, a bad level, a read or write error,
 *   a source that grows while read, a bad password or CRC, an entry name with "..", a drive or a
 *   leading slash, a flat-mode name collision
 * - unzip checks all entries before it writes anything: a target that exists fails unless
 *   lOverwrite, a target whose table is open by any user fails always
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

   RETURN s_Zip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ], aParams[ 5 ], aParams[ 6 ], aParams[ 7 ] )

FUNCTION leto_UnZip( ... )

   LOCAL aParams := hb_AParams()

   IF Len( aParams ) > 0 .AND. HB_ISNUMERIC( aParams[ 1 ] )
      hb_ADel( aParams, 1, .T. )
   ENDIF
   ASize( aParams, 5 )

   RETURN s_UnZip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ], aParams[ 4 ], aParams[ 5 ] )

FUNCTION leto_ZipError()

   LOCAL aErr

   hb_mutexLock( s_mtxZip )
   aErr := hb_HGetDef( s_hZipError, leto_GetUStruID(), { 0, "" } )
   hb_mutexUnlock( s_mtxZip )

   RETURN iif( aErr[ 1 ] == hb_threadID(), aErr[ 2 ], "" )

STATIC PROCEDURE s_ZipSetError( cMessage )

   hb_mutexLock( s_mtxZip )
   s_hZipError[ leto_GetUStruID() ] := { hb_threadID(), cMessage }
   hb_mutexUnlock( s_mtxZip )

   RETURN

STATIC FUNCTION s_Zip( cDirName, acFiles, nLevel, cPassword, acExclude, lWithPath )

   LOCAL cDir, cFN, aFile, aList := {}, aFull := {}, cFull, cZip, cTmp, hZip, nH
   LOCAL nBytes := 0, nStart := hb_MilliSeconds(), lOk, cEntry, tDate, nAttr, nCRC, nSize, nRead, nLen, cBuf

   s_ZipSetError( "" )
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
         IF Empty( cFull := s_Full( cDir, hb_FNameDir( cFN ) ) )
            RETURN s_ZipNil( "zip: path outside data directory: " + cFN )
         ENDIF
         FOR EACH aFile IN hb_vfDirectory( cFull + hb_FNameNameExt( cFN ) )
            s_ZipAdd( aList, aFull, hb_FNameDir( cFN ) + aFile[ 1 ], cFull + aFile[ 1 ], acExclude, lWithPath )
         NEXT
      ELSEIF Empty( cFull := s_Full( cDir, cFN ) )
         RETURN s_ZipNil( "zip: path outside data directory: " + cFN )
      ELSEIF ! hb_vfExists( cFull )
         RETURN s_ZipNil( "zip: source not found: " + cFN )
      ELSE
         s_ZipAdd( aList, aFull, cFN, cFull, acExclude, lWithPath )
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

   nH := hb_FTempCreateEx( @cTmp, hb_DirTemp(), "letozip", ".zip" )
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
   IF lOk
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

STATIC PROCEDURE s_ZipAdd( aList, aFull, cName, cFull, acExclude, lWithPath )

   LOCAL cEntry := iif( lWithPath, StrTran( cName, "\", "/" ), hb_FNameNameExt( cName ) )

   DO WHILE Left( cEntry, 1 ) == "/"
      cEntry := SubStr( cEntry, 2 )
   ENDDO
   IF AScan( acExclude, {| x | HB_ISSTRING( x ) .AND. hb_FileMatch( hb_FNameNameExt( cName ), x ) } ) == 0 .AND. ;
      AScan( aFull, {| x | hb_FileMatch( x, cFull ) } ) == 0
      AAdd( aList, cEntry )
      AAdd( aFull, cFull )
   ENDIF

   RETURN

STATIC FUNCTION s_UnZip( cDirName, cZip, cPassword, lOverwrite, lWithPath )

   LOCAL cDir, cTmp, nH, hUnzip, nErr, cName, tDate, nSize, lCrypted, nEntries := 0, nBytes := 0
   LOCAL aName := {}, aTarget := {}, aDate := {}, cTarget, cInUse, lOk, cBuf, nRead, nWritten, cPart
   LOCAL nStart := hb_MilliSeconds()

   s_ZipSetError( "" )
   hb_default( @lOverwrite, .F. )
   hb_default( @lWithPath, .F. )
   IF ! HB_ISSTRING( cZip ) .OR. Empty( cZip )
      RETURN s_ZipFail( "unzip: empty archive" )
   ELSEIF Empty( cDir := s_Dir( cDirName ) )
      RETURN s_ZipFail( "unzip: path outside data directory: " + hb_CStr( cDirName ) )
   ENDIF

   nH := hb_FTempCreateEx( @cTmp, hb_DirTemp(), "letozip", ".zip" )
   IF nH == F_ERROR
      RETURN s_ZipFail( "unzip: cannot create temporary archive" )
   ELSEIF FWrite( nH, cZip ) != hb_BLen( cZip )
      FClose( nH )
      FErase( cTmp )
      RETURN s_ZipFail( "unzip: cannot create temporary archive" )
   ENDIF
   FClose( nH )
   IF Empty( hUnzip := hb_unzipOpen( cTmp ) )
      FErase( cTmp )
      RETURN s_ZipFail( "unzip: not a zip archive" )
   ENDIF

   /* check every entry before anything is written */
   lOk := .T.
   nErr := hb_unzipFileFirst( hUnzip )
   DO WHILE nErr == 0
      cName := ""
      hb_unzipFileInfo( hUnzip, @cName, @tDate,,,,, @nSize,, @lCrypted )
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
               DO WHILE ( nRead := hb_unzipFileRead( hUnzip, @cBuf, ZIP_BUFSIZE ) ) > 0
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
               IF ( hb_unzipFileClose( hUnzip ) != 0 .OR. nRead < 0 ) .AND. lOk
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
   FErase( cTmp )

   RETURN lOk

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
