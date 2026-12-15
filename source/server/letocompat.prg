/*
 * LetoDB compatibility functions built into the LetoDBf server, so applications
 * and letoudf.hrb modules written for LetoDB work unchanged.
 * A letoudf.hrb defining a function of the same name does not replace these.
 */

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
 * leto_Zip( [nUserStru,] cDirName, acFiles, nLevel, lOverwrite, cPassword, acExclude ) --> cZip | NIL
 * leto_UnZip( [nUserStru,] cDirName, cZip, cPassword ) --> lSuccess
 * LetoDB passes nUserStru first; it is accepted and ignored. Paths are relative to DataPath,
 * file names are stored as given, names with "..", a leading slash or a drive are refused.
 * Low level hbmzip functions only: hb_ZipFile()/hb_UnzipFile() crashed server threads.
 */
FUNCTION leto_Zip( ... )

   LOCAL aParams := hb_AParams()

   IF Len( aParams ) > 0 .AND. HB_ISNUMERIC( aParams[ 1 ] )
      hb_ADel( aParams, 1, .T. )
   ENDIF
   ASize( aParams, 6 )

   RETURN s_Zip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ], aParams[ 4 ], aParams[ 5 ], aParams[ 6 ] )

FUNCTION leto_UnZip( ... )

   LOCAL aParams := hb_AParams()

   IF Len( aParams ) > 0 .AND. HB_ISNUMERIC( aParams[ 1 ] )
      hb_ADel( aParams, 1, .T. )
   ENDIF
   ASize( aParams, 3 )

   RETURN s_UnZip( aParams[ 1 ], aParams[ 2 ], aParams[ 3 ] )

STATIC FUNCTION s_Zip( cDirName, acFiles, nLevel, lOverwrite, cPassword, acExclude )
   LOCAL cDir := s_Dir( cDirName ), cTmp, hZip, cFN, aFile, aList := {}, aExcl := {}, cZip, lAny := .F.
   HB_SYMBOL_UNUSED( lOverwrite )
   hb_default( @nLevel, 6 )
   IF hb_IsString( acFiles ); acFiles := { acFiles }; ENDIF
   IF hb_IsString( acExclude ); acExclude := { acExclude }; ENDIF
   FOR EACH cFN IN hb_defaultValue( acExclude, {} )
      AAdd( aExcl, cFN )
   NEXT
   FOR EACH cFN IN hb_defaultValue( acFiles, {} )
      IF "?" $ cFN .OR. "*" $ cFN
         FOR EACH aFile IN Directory( cDir + cFN )
            IF AScan( aExcl, {| x | hb_FileMatch( aFile[ 1 ], x ) } ) == 0
               AAdd( aList, aFile[ 1 ] )
            ENDIF
         NEXT
      ELSEIF s_NameOk( cFN ) .AND. AScan( aExcl, {| x | hb_FileMatch( cFN, x ) } ) == 0
         AAdd( aList, cFN )
      ENDIF
   NEXT
   cTmp := cDir + "letotemp_" + hb_ntos( hb_threadID() ) + "_" + hb_ntos( hb_MilliSeconds() ) + ".zip"
   IF ! Empty( hZip := hb_zipOpen( cTmp ) )
      FOR EACH cFN IN aList
         IF hb_FileExists( cDir + cFN ) .AND. hb_zipStoreFile( hZip, cDir + cFN, cFN, cPassword ) == 0
            lAny := .T.
         ENDIF
      NEXT
      hb_zipClose( hZip )
      IF lAny .AND. hb_FileExists( cTmp )
         cZip := hb_MemoRead( cTmp )
      ENDIF
      FErase( cTmp )
   ENDIF
RETURN cZip

STATIC FUNCTION s_UnZip( cDirName, cZip, cPassword )
   LOCAL cDir := s_Dir( cDirName ), cTmp, hUnzip, nErr, cName, lOk := .F.
   IF ! hb_IsString( cZip ) .OR. Empty( cZip )
      RETURN .F.
   ENDIF
   cTmp := cDir + "letotemp_" + hb_ntos( hb_threadID() ) + "_" + hb_ntos( hb_MilliSeconds() ) + ".zip"
   IF hb_MemoWrit( cTmp, cZip ) .AND. ! Empty( hUnzip := hb_unzipOpen( cTmp ) )
      lOk := .T.
      nErr := hb_unzipFileFirst( hUnzip )
      DO WHILE nErr == 0
         hb_unzipFileInfo( hUnzip, @cName )
         IF s_NameOk( cName )
            IF hb_unzipExtractCurrentFile( hUnzip, cDir + cName, cPassword ) != 0
               lOk := .F.
            ENDIF
         ELSE
            lOk := .F.
         ENDIF
         nErr := hb_unzipFileNext( hUnzip )
      ENDDO
      hb_unzipClose( hUnzip )
   ENDIF
   FErase( cTmp )
RETURN lOk

STATIC FUNCTION s_Dir( cDirName )
   LOCAL cPath := hb_DirSepAdd( leto_GetAppOptions( 1 ) )
   IF ! Empty( cDirName ) .AND. s_NameOk( cDirName )
      cPath := hb_DirSepAdd( cPath + cDirName )
   ENDIF
RETURN cPath

/* no absolute names, no drive, no .. */
STATIC FUNCTION s_NameOk( c )
   c := StrTran( c, "\", "/" )
RETURN ! ( ".." $ c .OR. Left( c, 1 ) == "/" .OR. ":" $ c )
