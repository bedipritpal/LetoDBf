/*
 * Leto db server
 *
 * Copyright 2008 Alexander S. Kresin <alex / at / belacy.belgorod.su>
 *
 *           2015-2018 Rolf 'elch' Beckmann
 * removing nearly anything else the pure PRG level server start functions.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 59 Temple Place, Suite 330,
 * Boston, MA 02111-1307 USA (or visit the web site http://www.gnu.org/).
 *
 * As a special exception, the Harbour Project gives permission for
 * additional uses of the text contained in its release of Harbour.
 *
 * The exception is that, if you link the Harbour libraries with other
 * files to produce an executable, this does not by itself cause the
 * resulting executable to be covered by the GNU General Public License.
 * Your use of that executable is in no way restricted on account of
 * linking the Harbour library code into it.
 *
 * This exception does not however invalidate any other reasons why
 * the executable file might be covered by the GNU General Public License.
 *
 * This exception applies only to the code released by the Harbour
 * Project under the name Harbour.  If you copy code from other
 * Harbour Project or Free Software Foundation releases into a copy of
 * Harbour, as the General Public License permits, the exception does
 * not apply to the code that you add in this way.  To avoid misleading
 * anyone as to the status of such modified files, you must delete
 * this exception notice from them.
 *
 * If you write modifications of your own for Harbour, it is your choice
 * whether to permit this exception to apply to your modifications.
 * If you do not wish that, delete this exception notice.
 *
 */

#include "hbclass.ch"
#include "dbstruct.ch"
#include "rddsys.ch"
#include "common.ch"
#include "dbinfo.ch"
#include "fileio.ch"
#include "error.ch"
#include "rddleto.ch"
#include "hbsocket.ch"

#ifndef HB_HRB_BIND_DEFAULT
   #define HB_HRB_BIND_DEFAULT 0x0
#endif
#ifndef HB_HRB_BIND_LAZY
   #define HB_HRB_BIND_LAZY    0x4
#endif

REQUEST DBFNTX
REQUEST DBFCDX
REQUEST DBFFPT
REQUEST SIXCDX
REQUEST DBFNSX
REQUEST HB_MEMIO
/* REQUEST SDF, Delim */

#ifdef __BM
   REQUEST BMDBFNTX
   REQUEST BMDBFCDX
   REQUEST BMDBFNSX
   REQUEST BM_DBSEEKWILD
#endif

/* NULL as default GT */
ANNOUNCE HB_GTSYS
REQUEST HB_GT_NUL_DEFAULT

#if ! defined( __PLATFORM__WINDOWS )
   #define DEF_SEP      '/'
   #define DEF_CH_SEP   '\'
#else
   #define DEF_SEP      '\'
   #define DEF_CH_SEP   '/'
#endif

/* zip functions for UDF usage (v12) */
REQUEST HB_ZIPOPEN, HB_ZIPCLOSE, HB_ZIPSTOREFILE, HB_UNZIPOPEN, HB_UNZIPCLOSE, HB_UNZIPFILEFIRST, HB_UNZIPFILENEXT
REQUEST HB_UNZIPFILEINFO, HB_UNZIPEXTRACTCURRENTFILE, HB_ZIPFILECREATE, HB_ZIPFILEWRITE, HB_ZIPFILECLOSE

/* full command sets for UDF usage */
#ifdef LETO_FULLCMDSET_HB
   REQUEST __HB_EXTERN__
   #include "hbextern.ch"
#endif
#ifdef LETO_FULLCMDSET_CT
   #define __HBEXTERN__HBCT__REQUEST 1
   #include "hbct.hbx"
#endif

/* following selected functions are linked into server executable with REQUEST */
REQUEST OS, VERSION, HB_VERSION
REQUEST ABS, ALLTRIM, AT, CHR, CTOD, CDOW, CMONTH, DATE, DAY, DELETED, DESCEND, DTOC, DTOS, DOW, ;
        EMPTY, I2BIN, L2BIN, LEFT, LEN, LOWER, LTRIM, MAX, MIN, MONTH, OS, PAD, PADC, ;
        PADL, PADR, RAT, RECNO, RIGHT, ROUND, RTRIM, SPACE, STOD, STR, STRZERO, ;
        SUBSTR, REPLICATE, TIME, TRANSFORM, TRIM, UPPER, VAL, VALTYPE, YEAR
REQUEST HB_DATETIME, HB_DTOT, HB_TTOD, HB_NTOT, HB_TTON, HB_CTOT, HB_TTOC, ;
        HB_TTOS, HB_STOT, HB_HOUR, HB_MINUTE, HB_SEC, HB_VALTOEXP, HB_ZCOMPRESS
REQUEST HB_HEXTONUM, HB_NUMTOHEX, HB_NTOS
#ifdef LETO_SMALLCMDSET_CT
   REQUEST DOY, WEEK, BLANK
#endif

REQUEST hb_ATokens, hb_tokenGet, hb_tokenCount, hb_strformat
REQUEST FieldPos, FieldGet, FieldPut, hb_FieldType, hb_FieldLen, hb_FieldDec
REQUEST hb_WildMatch, hb_AtX
REQUEST Deleted, Found, Bof, Eof
#ifdef _STREAMFLEX_  /* enquirer */
   REQUEST hb_HAllocate, hb_HAutoAdd, hb_HBinary, hb_HCaseMatch, hb_HDefault, hb_HKeepOrder
   REQUEST hb_Hash, hb_HClear, hb_HFill, hb_HClone, hb_HCopy, hb_HMerge, hb_HSort, hb_HEval
   REQUEST hb_HHasKey, hb_HPos, hb_HScan, hb_HValueAt, hb_HKeyAt, hb_HPairAt, hb_HKeys, hb_HValues
   REQUEST hb_HSet, hb_HGet, hb_HDel, hb_HDelAt
#endif
REQUEST Array, AClone, ASize, ADel, AIns, AAdd, AEval, AScan, ASort
REQUEST hb_idleSleep, hb_milliSeconds

REQUEST dbGoTop, dbGoBottom, dbSkip, dbGoto, dbSeek, dbEval, dbInfo, dbStruct
REQUEST dbAppend, dbDelete, dbRecall, dbCommit, dbFilter, dbSetFilter
#ifndef __HARBOUR30__
   REQUEST hb_dbGetFilter, HB_WILDMATCHI, hb_RegexHas, hb_RegexLike
#endif
REQUEST ordKeyVal, dbOrderInfo, RDDinfo, OrdSetFocus, Alias, Select, dbSelectArea

REQUEST FSEEK, FREAD, FREADSTR, FWRITE, FCLOSE, FERROR, HB_FEOF, HB_FREADLEN  /* !NO! FOPEN, FCREATE  */
REQUEST LETO_FOPEN, LETO_FCREATE, LETO_FCLOSE, LETO_FRENAME, LETO_FERASE
REQUEST LETO_FSEEK, LETO_FWRITE, LETO_FREADSTR, LETO_FREADLEN, LETO_FEOF

REQUEST LETO_VARSET, LETO_VARGET, LETO_VARINCR, LETO_VARDECR, LETO_VARDEL, LETO_VARGETLIST
REQUEST LETO_VARGETCACHED, LETO_BVALUE, LETO_BSEARCH
REQUEST LETO_SQLTXFIELD, LETO_SQLTXDELETED

REQUEST LETO_GETUSTRUID, LETO_WUSLOG, LETO_GETAPPOPTIONS
REQUEST LETO_SELECT, LETO_SELECTAREA, LETO_ALIAS, LETO_AREAID, LETO_FTS
REQUEST LETO_RECLOCK, LETO_RECUNLOCK, LETO_TABLELOCK, LETO_TABLEUNLOCK
REQUEST LETO_DBUSEAREA, LETO_DBCLOSEAREA, LETO_ORDLISTADD
REQUEST LETO_DBCREATE, LETO_ORDCREATE
REQUEST LETO_DBEVAL, LETO_DBJOIN, LETO_DBTOTAL, LETO_DBUPDATE, LETO_DBLOCATE, LETO_DBCONTINUE
REQUEST __dbTotal

REQUEST LETO_IDLESLEEP
REQUEST LETO_UDFMUSTQUIT
REQUEST LETO_PROCESSRUN
REQUEST LETO_SQLAGGFINISH
REQUEST LETO_SQLAGGLESS
REQUEST LETO_SQLAGGCMP
REQUEST hb_HGetDef, hb_HHasKey

/* don't !! use, a ToDo to remove elch special ;-) */
REQUEST MIXKEY

#ifdef __BM
REQUEST LBM_DbGetFilterArray, LBM_DbSetFilterArray, LBM_DbSetFilterArrayAdd
REQUEST LBM_DbSetFilterArrayDel, LBM_DbSetFilter
#endif

#ifdef __HB_EXT_CDP__
   /* ! all ! available codepages */
   /* #define __HBEXTERN__HBCDPAGE__REQUEST__
    * #include "hbcpage.hbx" */
   #include "hbextcdp.ch"
#else
   /* only selected codepages */
   #include "letocdp.ch"
#endif

#include "cmdleto.h"

STATIC s_cDirBase
STATIC s_pHrb
STATIC s_cIniName := "letodb.ini"

THREAD STATIC s_hWASet

PROCEDURE Main( cCommand, cData )

   LOCAL oApp

   s_cDirBase := hb_DirBase()
   leto_setDirBase( s_cDirBase )

   IF cCommand != NIL .AND. Lower( cCommand ) == "stop"

      IF ! EMPTY( cData )
         cData := LOWER( cData )
         IF .NOT. ".ini" $ cData
            cData += ".ini"
         ENDIF
         s_cIniName := cData
      ENDIF

      /* connect and send QUIT */
      oApp := HApp():New()
      AuthConfig( oApp, .T. )
      LineConfig( oApp, .T. )

      IF leto_SendMessage( oApp:nPort, LETOCMD_stop, oApp:cAddr )
         OutStd( "LetoDBf shutdown requested on port " + ;
            AllTrim( Str( oApp:nPort ) ) + "." + hb_eol() )
         IF oApp:nDebugMode > 0
            WrLog( "Have send STOP to server at port " + ALLTRIM( STR( oApp:nPort ) ) + " , should soon go down ..." )
         ENDIF
      ELSE
         OutErr( "Unable to request LetoDBf shutdown on port " + ;
            AllTrim( Str( oApp:nPort ) ) + "." + hb_eol() )
         WrLog( "Can't STOP the server at port " + ALLTRIM( STR( oApp:nPort ) ) + " ( not started ? )" )
      ENDIF

   ELSEIF cCommand != NIL .AND. Left( Lower( cCommand ), 6 ) == "reload"

      IF ! EMPTY( cData )
         cData := LOWER( cData )
         IF .NOT. ".hrb" $ cData
            IF .NOT. ".ini" $ cData
               cData += ".ini"
            ENDIF
            s_cIniName := cData
            cData := NIL
         ENDIF
      ENDIF
      /* send message to reload letoudf.hrb */
      oApp := HApp():New()
      AuthConfig( oApp, .T. )
      LineConfig( oApp, .T. )
      IF ! leto_SendMessage( oApp:nPort, LETOCMD_udf_rel, oApp:cAddr, cData )
         WrLog( "Can't reload letoudf.hrb at port " + ALLTRIM( STR( oApp:nPort ) ) )
      ENDIF

   ELSE  /* start the server */

#ifdef __WIN_SERVICE__

      IF cCommand != NIL
         IF Lower( cCommand ) $ "config|install|uninstall|test" .AND. ! EMPTY( cData )
            cData := LOWER( cData )
            IF .NOT. ".ini" $ cData
               cData += ".ini"
            ENDIF
            s_cIniName := cData
         ENDIF
         oApp := HApp():New()

         IF Lower( cCommand ) == "install"
            IF leto_serviceInstall( "The famous LetoDBf database server for data in DBF tables", oApp:cSvcName, s_cIniName )
               WrLog( "LetoDB service has been successfully installed" )
               __RUN( "net start " + oApp:cSvcName )
            ELSE
               WrLog( "Error installing LetoDB service: " + Str( letowin_GetLastError() ) )
               IF letowin_GetLastError() == 1073
                  WrLog( "LetoDBf service is already installed, uninstall before" )
               ENDIF
            ENDIF
            RETURN
         ELSEIF Lower( cCommand ) == "uninstall"
            IF leto_serviceDelete( oApp:cSvcName )
               WrLog( "LetoDB service has been deleted" )
            ELSE
               WrLog( "Error deleting LetoDB service: " + Str( letowin_GetLastError() )  )
            ENDIF
            RETURN
         ELSEIF Lower( cCommand ) == "test"
            StartServer()
            RETURN
         ELSEIF Lower( cCommand ) != "config"
            ? "LetoDB { install | uninstall }"
            RETURN
         ENDIF
      ELSE
         oApp := HApp():New()
      ENDIF

      IF ! leto_serviceStart( "StartServer", oApp:cSvcName )
         WrLog( "LetoDB service have had some problems: " + Str( letowin_GetLastError() ) )
         ErrorLevel( 1 )
      ENDIF

#else

      IF cCommand != NIL .AND. Lower( cCommand ) == "config" .AND. ! EMPTY( cData )
         cData := LOWER( cData )
         IF .NOT. ".ini" $ cData
            cData += ".ini"
         ENDIF
         s_cIniName := cData
      ENDIF

   #ifdef __LINUX_DAEMON__

      oApp := HApp():New()
      IF ! leto_Daemon( oApp:nSUserID, oApp:nSGroupID, oApp:cSUser )
         WrLog( "Error: server can't become a daemon" )
         ErrorLevel( 2 )
      ELSE
         StartServer()
      ENDIF

   #else  /* __CONSOLE__ || __WIN_DAEMON__ */

      StartServer()

   #endif

#endif

   ENDIF

   RETURN

PROCEDURE StartServer()

   LOCAL oApp := HApp():New()

   /* verify datapath */
   IF ! Empty( oApp:DataPath )
      IF ! hb_DirExists( oApp:DataPath )
         WrLog( "LetoDBf Server: DataPath '" + oApp:DataPath + "' does not exists .." )
         ErrorLevel( 2 )
         RETURN
      ENDIF
   ENDIF
   IF ( oApp:lPass4L .OR. oApp:lPass4M .OR. oApp:lPass4D ) .AND. ! hb_FileExists( oApp:cPassFile )
      WrLog( "LetoDBf Server: user credentials '" + oApp:cPassFile + "' does not exists .." )
      ErrorLevel( 2 )
      RETURN
   ENDIF

   leto_SetAppOptions( oApp:DataPath, oApp:nDriver, oApp:lFileFunc, oApp:lAnyExt,;
         oApp:lPass4L, oApp:lPass4M, oApp:lPass4D, oApp:cPassFile, oApp:lCryptTraffic,;
         oApp:lShare, oApp:lNoSaveWA,;
         oApp:nMaxVars, oApp:nMaxVarSize, oApp:nCacheRecords, oApp:nTables_max, oApp:nUsers_max,;
         oApp:nDebugMode, oApp:lOptimize, oApp:nAutOrder, oApp:nMemoType, oApp:lForceOpt, oApp:nBigLock,;
         oApp:lUDFEnabled, oApp:nMemoBlkSize, oApp:lLower, oApp:cTrigger, oApp:lHardCommit,;
         oApp:lSMBServer, oApp:cSMBPath, oApp:lBackupInfo, oApp:cDataLogFile, oApp:lOpenBag, oApp:lBottomPre,;
         oApp:lExistsUse )

   IF ! AuthConfig( oApp, .F. ) .OR. ! LineConfig( oApp, .F. )
      ErrorLevel( 2 )
      RETURN
   ENDIF

#ifdef LETO_SQLITE
   leto_Sqlt_Config( oApp:aSqlite )
#endif

   IF oApp:nDebugMode > 1
      WrLog( "LetoDBf Server at port " + ALLTRIM( STR( oApp:nPort ) ) + " try to start ..." )
   ENDIF
   leto_InitSet()
   IF ! leto_TxRecoveryInit()
      WrLog( "LetoDBf: transaction recovery initialization failed." )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   leto_HrbLoad()
   leto_CreateData( oApp:cAddr, oApp:nPort, oApp:cAddrSpace, oApp:cServer, oApp:lCryptTraffic, oApp:cBackupInfo )

   IF ! leto_Server( oApp:nPort, oApp:cAddr, oApp:nTimeOut, oApp:nZombieCheck, oApp:cBCService, oApp:cBCInterface, oApp:nBCPort )
      WrLog( "Socket error " + hb_socketErrorString( hb_socketGetError() ) )
      ErrorLevel( 1 )
   ELSE
      WrLog( "LetoDBf server on port " + ALLTRIM( STR( oApp:nPort ) ) + " has stopped." )
   ENDIF

   RETURN

/* login by auth://, if Auth_Module is set. With lClient only to send 'stop' or 'reload' to the server */
STATIC FUNCTION AuthConfig( oApp, lClient )

   LOCAL cModule := oApp:cAuthModule
   LOCAL cWorker := s_cDirBase + "letoauth"
   LOCAL lInside := .F.
   LOCAL cError

   IF Empty( cModule )
      IF ! Empty( oApp:aAuthUsers ) .AND. ! lClient
         WrLog( "LetoDBf Server: Auth_User without Auth_Module, there is no login by auth://" )
      ENDIF
      IF ! Empty( oApp:cAuthData ) .AND. ! lClient
         WrLog( "LetoDBf Server: Auth_Data without Auth_Module is not used" )
      ENDIF
      RETURN .T.
   ENDIF

#ifdef __PLATFORM__WINDOWS
   cWorker += ".exe"
#endif
   cModule := StrTran( cModule, DEF_CH_SEP, DEF_SEP )
   IF ! ( Left( cModule, 1 ) == DEF_SEP .OR. SubStr( cModule, 2, 1 ) == ":" )
      cModule := s_cDirBase + cModule
   ENDIF

   cError := leto_AuthConfig( cModule, cWorker, oApp:DataPath, oApp:aAuthUsers, lClient, IniFile( oApp:cAuthData ), @lInside )
   IF ! Empty( cError )
      WrLog( "LetoDBf Server: Auth_Module: " + cError )
      RETURN .F.
   ENDIF
   IF ! lClient
      WrLog( "LetoDBf Server: Auth_Module " + cModule + ", " + ;
             iif( Empty( oApp:aAuthUsers ), "no Auth_User: the module alone decides", ;
                  hb_ntos( Len( oApp:aAuthUsers ) ) + " Auth_User" ) + ;
             iif( Empty( oApp:cAuthData ), "", ", Auth_Data " + IniFile( oApp:cAuthData ) ) )
      IF lInside
         WrLog( "LetoDBf Server: WARNING: Auth_Data is inside of DataPath, clients can read and change its files" )
      ENDIF
   ENDIF

   RETURN .T.


/* which kinds of connections are accepted: Tcp, Auth, Tls, with Tls_Cert and Tls_Key */
STATIC FUNCTION LineConfig( oApp, lClient )

   LOCAL cError := leto_TlsConfig( IniFile( oApp:cTlsCert ), IniFile( oApp:cTlsKey ), lClient )
   LOCAL nLines

   IF ! Empty( cError )
      WrLog( "LetoDBf Server: Tls_Cert, Tls_Key: " + cError )
      RETURN .F.
   ENDIF

   nLines := leto_LineConfig( oApp:nTcp, oApp:nAuth, oApp:nTls )
   IF ! lClient
      IF oApp:nAuth == 1 .AND. hb_bitAnd( nLines, 2 ) == 0
         WrLog( "LetoDBf Server: Auth = 1, but auth:// is refused: Auth_Module is not set" )
      ENDIF
      IF oApp:nTls == 1 .AND. hb_bitAnd( nLines, 4 ) == 0
         WrLog( "LetoDBf Server: Tls = 1, but tls:// is refused: Tls_Cert and Tls_Key are not set" )
      ENDIF
      IF nLines == 0
         WrLog( "LetoDBf Server: Tcp, Auth and Tls: no connection would be accepted" )
         RETURN .F.
      ENDIF
      WrLog( "LetoDBf Server: accepts" + iif( hb_bitAnd( nLines, 1 ) != 0, " tcp", "" ) + ;
             iif( hb_bitAnd( nLines, 2 ) != 0, " auth", "" ) + iif( hb_bitAnd( nLines, 4 ) != 0, " tls", "" ) )
   ENDIF

   RETURN .T.


/* a file named in letodb.ini, without a path it is beside the server */
STATIC FUNCTION IniFile( cFile )

   IF ! Empty( cFile )
      cFile := StrTran( cFile, DEF_CH_SEP, DEF_SEP )
      IF ! ( Left( cFile, 1 ) == DEF_SEP .OR. SubStr( cFile, 2, 1 ) == ":" )
         cFile := s_cDirBase + cFile
      ENDIF
   ENDIF

   RETURN cFile


STATIC PROCEDURE leto_hrbLoad( cData )

   LOCAL lUdfEnabled := leto_GetAppOptions( LETOOPT_UDFENABLED )
   LOCAL nDebugMode := leto_GetAppOptions( LETOOPT_DEBUGLEVEL )
   LOCAL cHrbName, pHrb, pInit, aFunc
   MEMVAR oErr

   IF VALTYPE( cData ) != "C" .OR. EMPTY( cData )
      cHrbName := s_cDirBase + "letoudf.hrb"
   ELSE
      cHrbName := s_cDirBase + cData
   ENDIF

   BEGIN SEQUENCE
      IF File( cHrbName )
         IF lUdfEnabled
            /* lazy binding: an HRB made for another server ( e.g. LetoDB ) may call functions
             * this server lacks; load it anyway, those functions fail only when called */
            pHrb := hb_hrbLoad( hb_bitOr( HB_HRB_BIND_DEFAULT, HB_HRB_BIND_LAZY ), cHrbName )
            IF ! Empty( pHrb )
               WrLog( "UDF file: " + cHrbName + " have been loaded." )

               s_pHrb = pHrb
               IF ! Empty( pInit := hb_hrbGetFunSym( s_pHrb, 'UDF_Init' ) )
                  hb_ExecFromArray( pInit )
               ELSE
                  aFunc := hb_hrbGetFunList( s_pHrb )
                  IF ! EMPTY( aFunc )
                     hb_hrbGetFunSym( s_pHrb, aFunc[ 1 ] )
                  ENDIF
               ENDIF
            ENDIF
         ELSE
            WrLog( "UDF Error: using remote functions is disabled." )
         ENDIF
      ELSEIF nDebugMode > 0 .AND. lUdfEnabled
         WrLog( "UDF file: " + cHrbName + " not present." )
      ENDIF

   RECOVER USING oErr
       WrLog( "UDF file : " + cHrbName + " contains error, not loaded." )
       WrLog( "UDF Error: " + Leto_ErrorMessage( oErr ) )
   END SEQUENCE

   RETURN


PROCEDURE leto_UdfReload( cData )

   LOCAL lUdfEnabled := leto_GetAppOptions( LETOOPT_UDFENABLED )

   IF lUdfEnabled
      IF ! Empty( s_pHrb )
         hb_hrbUnload( s_pHrb )
         s_pHrb := NIL
         WrLog( "UDF file have been unloaded." )
      ENDIF
      IF VALTYPE( cData ) == "C" .AND. RIGHT( cData, 1 ) == ";"
         cData := LEFT( cData, LEN( cData ) - 1 )
      ENDIF
      leto_hrbLoad( cData )
   ELSE
      WrLog( "UDF Error: using remote functions is disabled." )
   ENDIF

   RETURN


EXIT PROCEDURE EXITP

   LOCAL pExit

   IF ! Empty( s_pHrb ) .AND. ! Empty( pExit := hb_hrbGetFunSym( s_pHrb, 'UDF_Exit' ) )
      hb_ExecFromArray( pExit )
   ENDIF

   leto_ReleaseData()

   RETURN

CLASS HApp
#ifdef LETO_SQLITE
   DATA aSqlite INIT {}
#endif

   DATA cServer       INIT NIL
   DATA cAddr         INIT NIL
   DATA nPort         INIT 2812
   DATA nTimeOut      INIT -1
   DATA DataPath      INIT ""
   DATA LogFile       INIT ""
   DATA lLower        INIT .F.
   DATA lFileFunc     INIT .F.
   DATA lAnyExt       INIT .F.
   DATA lShare        INIT .T.
   DATA lNoSaveWA     INIT .T.
   DATA lOpenBag      INIT .F.
   DATA lBottomPre    INIT .F.
   DATA lExistsUse    INIT .F.
   DATA nDriver       INIT 0
   DATA nBigLock      INIT 0
   DATA lPass4M       INIT .F.
   DATA lPass4L       INIT .F.
   DATA lPass4D       INIT .F.
   DATA cPassFile     INIT "leto_users"
   DATA nSUserID      INIT 0
   DATA nSGroupID     INIT 0
   DATA cSUser        INIT NIL
   DATA cAuthModule   INIT ""
   DATA cAuthData     INIT ""
   DATA aAuthUsers    INIT {}
   DATA nTcp          INIT -1     /* -1 = not in letodb.ini */
   DATA nAuth         INIT -1
   DATA nTls          INIT -1
   DATA cTlsCert      INIT ""
   DATA cTlsKey       INIT ""
   DATA lCryptTraffic INIT .F.
   DATA cTrigger
   DATA nZombieCheck  INIT 0
   DATA cBCService
   DATA cBCInterface
   DATA nBCPort
   DATA nDebugMode    INIT 1
   DATA nMaxVars
   DATA nMaxVarSize
   DATA nCacheRecords INIT 10
   DATA nTables_max
   DATA nUsers_max
   DATA lOptimize     INIT .T.
   DATA nAutOrder
   DATA nMemoType     INIT 0
   DATA lForceOpt     INIT .F.
   DATA lUDFEnabled   INIT .F.
   DATA nMemoBlkSize  INIT 0
   DATA lHardCommit   INIT .F.
   DATA lSMBServer    INIT .F.
   DATA cSMBPath      INIT ""
   DATA cAddrSpace
   DATA cSvcName      INIT "LetoDBf_Service"
   DATA lBackupInfo   INIT .T.
   DATA cBackupInfo   INIT "BACK-UP,WAITING,ESC-> GO ,ESC->QUIT"
   DATA cDataLogFile  INIT ""

   METHOD New()

ENDCLASS

METHOD New() CLASS HApp

   LOCAL aIni, i, j, cValue
   LOCAL cTmp, nTmp, cPath, nDriver

#if ! defined( __PLATFORM__WINDOWS )

   IF File( "/etc/" + s_cIniName )
      aIni := rdIni( "/etc/" + s_cIniName )
   ELSEIF File( s_cDirBase + s_cIniName )
      aIni := rdIni( s_cDirBase + s_cIniName )
   ENDIF

#else

   IF File( s_cDirBase + s_cIniName )
      aIni := rdIni( s_cDirBase + s_cIniName )
   ENDIF

#endif

   IF ! Empty( aIni )
      FOR i := 1 TO Len( aIni )
         IF aIni[ i, 1 ] == "MAIN"
            FOR j := 1 TO Len( aIni[ i, 2 ] )
               cValue := aIni[ i, 2, j, 2 ]

               SWITCH aIni[ i, 2, j, 1 ]
               CASE "SERVER"
                  ::cServer := cValue
                  EXIT
               CASE "PORT"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 1024
                     ::nPort := nTmp
                  ENDIF
                  EXIT
               CASE "IP"
                  IF ! EMPTY( cValue )
                     ::cAddr := cValue
                     IF ! leto_isValidIP4( ::cAddr )
                        ::cAddr := IPForInterface( ::cAddr )
                     ENDIF
                  ENDIF
                  EXIT
               CASE "TIMEOUT"
                  ::nTimeOut := INT( Val( cValue ) )
                  EXIT
               CASE "DATAPATH"
                  ::DataPath := StrTran( cValue, DEF_CH_SEP, DEF_SEP )
                  IF Right( ::DataPath, 1 ) $ DEF_SEP
                     ::DataPath := Left( ::DataPath, Len( ::DataPath ) - 1 )
                  ENDIF
                  EXIT
               CASE "LOGPATH"
                  ::LogFile := StrTran( cValue, DEF_CH_SEP, DEF_SEP )
                  IF ! Empty( ::LogFile )
                     IF Right( ::LogFile, 1 ) != DEF_SEP
                        ::LogFile += DEF_SEP
                     ENDIF
                     leto_setDirBase( ::LogFile )
                  ENDIF
                  EXIT
               CASE "LOWER_PATH"
                  ::lLower := ( cValue == '1' )
                  EXIT
               CASE "ENABLEFILEFUNC"
                  ::lFileFunc := ( cValue == '1' )
                  EXIT
               CASE "ENABLEANYEXT"
                  ::lAnyExt := ( cValue == '1' )
                  EXIT
               CASE "SHARE_TABLES"
                  ::lShare := ( cValue == '1' )
                  EXIT
               CASE "NO_SAVE_WA"
                  ::lNoSaveWA := ( cValue == '1' )
                  EXIT
               CASE "OPEN_BAG"
                  ::lOpenBag := ( cValue == '1' )
                  EXIT
               CASE "BOTTOM_PREFETCH"
                  ::lBottomPre := ( cValue == '1' )
                  EXIT
               CASE "EXISTS_USE"
                  ::lExistsUse := ( cValue == '1' )
                  EXIT
               CASE "DEFAULT_DRIVER"
                  ::nDriver := iif( Lower( cValue ) == "ntx", LETO_NTX, 0 )
                  EXIT
               CASE "LOCK_SCHEME"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 0 .AND. nTmp <= 6
                     ::nBigLock := nTmp
                  ENDIF
                  EXIT
               CASE "PASS_FOR_LOGIN"
                  ::lPass4L := ( cValue == '1' )
                  EXIT
               CASE "PASS_FOR_MANAGE"
                  ::lPass4M := ( cValue == '1' )
                  EXIT
               CASE "PASS_FOR_DATA"
                  ::lPass4D := ( cValue == '1' )
                  EXIT
               CASE "PASS_FILE"
                  ::cPassFile := cValue
                  EXIT
               CASE "AUTH_MODULE"
                  ::cAuthModule := cValue
                  EXIT
               CASE "AUTH_DATA"
                  ::cAuthData := cValue
                  EXIT
               CASE "AUTH_USER"  /* user:password, can be there more than once */
                  IF ! Empty( cValue )
                     AAdd( ::aAuthUsers, cValue )
                  ENDIF
                  EXIT
               CASE "TCP"
                  ::nTcp := iif( Empty( cValue ), -1, iif( cValue == '1', 1, 0 ) )
                  EXIT
               CASE "AUTH"
                  ::nAuth := iif( Empty( cValue ), -1, iif( cValue == '1', 1, 0 ) )
                  EXIT
               CASE "TLS"
                  ::nTls := iif( Empty( cValue ), -1, iif( cValue == '1', 1, 0 ) )
                  EXIT
               CASE "TLS_CERT"
                  ::cTlsCert := cValue
                  EXIT
               CASE "TLS_KEY"
                  ::cTlsKey := cValue
                  EXIT
               CASE "SERVER_USER"
                  ::cSUser := cValue
                  EXIT
               CASE "SERVER_UID"
                  ::nSUserID := INT( Val( cValue ) )
                  EXIT
               CASE "SERVER_GID"
                  ::nSGroupID := INT( Val( cValue ) )
                  EXIT
               CASE "CRYPT_TRAFFIC"
                  ::lCryptTraffic := ( cValue == '1' )
                  EXIT
               CASE "MAX_VARS_NUMBER"
                  ::nMaxVars := INT( Val( cValue ) )
                  EXIT
               CASE "MAX_VAR_SIZE"
                  ::nMaxVarSize := INT( Val( cValue ) )
                  EXIT
               CASE "CACHE_RECORDS"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp > 0
                     ::nCacheRecords := nTmp
                  ENDIF
                  EXIT
               CASE "TABLES_MAX"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp > 100
                     ::nTables_max := Min( nTmp, 1000000 )
                  ENDIF
                  EXIT
               CASE "USERS_MAX"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 9
                     ::nUsers_max := Min( nTmp, 65534 )
                  ENDIF
                  EXIT
               CASE "DEBUG"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 0
                     ::nDebugMode := nTmp
                  ENDIF
                  EXIT
               CASE "HARDCOMMIT"
                  ::lHardCommit := ( cValue == '1' )
                  EXIT
               CASE "OPTIMIZE"
                  ::lOptimize := ( cValue == '1' )
                  EXIT
               CASE "AUTORDER"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 0 .AND. nTmp < 65535
                     ::nAutOrder := nTmp
                  ENDIF
                  EXIT
               CASE "MEMO_BSIZE"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp > 65536
                     nTmp := 65536
                  ELSEIF nTmp < 32
                     nTmp := 0  /* default size for memotype */
                  ELSE
                     nTmp := Int( nTmp / 32 ) * 32
                  ENDIF
                  ::nMemoBlkSize := nTmp
                  EXIT
               CASE "MEMO_TYPE"
                  IF Lower( cValue ) $ 'dbt'
                     ::nMemoType := DB_MEMO_DBT
                  ELSEIF Lower( cValue ) $ 'fpt'
                     ::nMemoType := DB_MEMO_FPT
                  ELSEIF Lower( cValue ) $ 'smt'
                     ::nMemoType := DB_MEMO_SMT
                  ENDIF
                  EXIT
               CASE "FORCEOPT"
                  ::lForceOpt := ( cValue == '1' )
                  EXIT
               CASE "ALLOW_UDF"
                  ::lUDFEnabled := ( cValue == '1' )
                  EXIT
               CASE "TRIGGER"
                  ::cTrigger := cValue
                  EXIT
               CASE "ZOMBIE_CHECK"
                  ::nZombieCheck := INT( Val( cValue ) )
                  EXIT
               CASE "BC_SERVICES"
                  ::cBCService := cValue
                  IF Right( ::cBCService, 1 ) != ";"
                     ::cBCService += ";"
                  ENDIF
                  EXIT
               CASE "BC_INTERFACE"
                  ::cBCInterface := cValue
                  IF ! leto_isValidIP4( ::cBCInterface )
                     ::cBCInterface := IPForInterface( ::cBCInterface )
                  ENDIF
                  EXIT
               CASE "BC_PORT"
                  nTmp := INT( Val( cValue ) )
                  IF nTmp >= 1024
                     ::nBCPort := nTmp
                  ENDIF
                  EXIT
               CASE "SMB_SERVER"
                  ::lSMBServer := ( cValue == '1' )
                  EXIT
               CASE "SMB_PATH"
                  cTmp := StrTran( cValue, DEF_CH_SEP, DEF_SEP )
                  IF AT( ":", cTmp ) < 2 .OR. Right( cTmp, 1 ) == ":"
                     cTmp := ""
                  ENDIF
                  ::cSMBPath := cTmp
                  EXIT
               CASE "IP_SPACE"
                  ::cAddrSpace := cValue
                  IF Right( ::cAddrSpace, 1 ) != ";"
                     ::cAddrSpace += ";"
                  ENDIF
                  EXIT
               CASE "SVC_NAME"
                  cTmp := AllTrim( cValue )
                  IF ! Empty( cTmp ) .AND. Len( cTmp ) < 236  /* 256, but config to add */
                     ::cSvcName := cTmp
                  ENDIF
                  EXIT
               CASE "BACKUP_INFO"
                  cTmp := LEFT( AllTrim( cValue ), 255 )
                  IF LEN( cTmp ) > 2
                     ::lBackupInfo := .T.
                     ::cBackupInfo := StrTran( cTmp, ";", "," )
                  ELSE
                     ::lBackupInfo := .F.
                     ::cBackupInfo := ""
                  ENDIF
                  EXIT
               CASE "DATA_LOGFILE"
                  cTmp := LEFT( AllTrim( cValue ), 255 )
                  ::cDataLogFile := cTmp
                  EXIT
               ENDSWITCH

            NEXT
#ifdef LETO_SQLITE
         ELSEIF aIni[ i, 1 ] == "SQLITE"
            ::aSqlite := aIni[ i, 2 ]
#endif
         ELSEIF aIni[ i, 1 ] == "DATABASE"
            cPath := nDriver := Nil
            FOR j := 1 TO Len( aIni[ i, 2 ] )
               IF aIni[ i, 2, j, 1 ] == "DATAPATH"
                  cPath := StrTran( aIni[ i, 2, j, 2 ], DEF_CH_SEP, DEF_SEP )
                  IF Right( cPath, 1 ) $ DEF_SEP
                     cPath := Left( cPath, Len( cPath ) - 1 )
                  ENDIF
               ELSEIF aIni[ i, 2, j, 1 ] == "DRIVER"
                  nDriver := iif( ( cTmp := Lower( aIni[ i, 2, j, 2 ] ) ) == "cdx", ;
                     0, iif( cTmp == "ntx", LETO_NTX, Nil ) )
               ENDIF
            NEXT
            IF cPath != Nil
               cPath := StrTran( cPath, DEF_CH_SEP, DEF_SEP )
               IF Left( cPath, 1 ) != DEF_SEP
                  cPath := DEF_SEP + cPath
               ENDIF
               IF Right( cPath, 1 ) != DEF_SEP
                  cPath += DEF_SEP
               ENDIF
               leto_AddDataBase( cPath, iif( nDriver == Nil, ::nDriver, nDriver ) )
            ENDIF
         ENDIF
      NEXT
   ENDIF

   IF ::lLower
      SET( _SET_FILECASE, 1 )
      SET( _SET_DIRCASE, 1 )
   ENDIF

   RETURN Self

/* NEW: called with non argument all relevant states are saved */
FUNCTION Leto_SetEnv( xScope, xScopeBottom, xOrder, cFilter, lDeleted )

   LOCAL cWA := ALIAS(), i

   IF EMPTY( cWA )
      RETURN NIL
   ENDIF
   IF VALTYPE( s_hWASet ) != "H"
      s_hWASet := hb_Hash()
   ENDIF
   IF hb_HPos( s_hWASet, cWA ) < 1
      s_hWASet[ cWA ] := hb_Hash()
      s_hWASet[ cWA ][ "nRecNo" ] := RECNO()
   ENDIF

   IF PCount() == 0 .AND. LEN( s_hWASet[ cWA ] ) == 1
      s_hWASet[ cWA ][ "nOldOrder" ] := OrdNumber()
      s_hWASet[ cWA ][ "cOldFilter" ] := DbFilter()
      s_hWASet[ cWA ][ "lOldDeleted" ] := SET( _SET_DELETED )
      IF OrdCount() > 0
         s_hWASet[ cWA ][ "aScopes" ] := {}
         FOR i := 1 TO OrdCount()
            ordSetFocus( i )
            AADD( s_hWASet[ cWA ][ "aScopes" ],;
                  { i, dbOrderInfo( DBOI_SCOPETOP ), dbOrderInfo( DBOI_SCOPEBOTTOM ) } )
         NEXT i
         ordSetFocus( s_hWASet[ cWA ][ "nOldOrder" ] )
      ENDIF
   ELSE
      IF hb_HPos( s_hWASet[ cWA ], "nOldOrder" ) < 1
         s_hWASet[ cWA ][ "nOldOrder" ] := OrdNumber()
      ENDIF
      IF ValType( xOrder) $ "CN"
         ordSetFocus( xOrder )
      ENDIF
      IF ValType( cFilter ) == "C"
         IF hb_HPos( s_hWASet[ cWA ], "lOldDeleted" ) < 1
            s_hWASet[ cWA ][ "cOldFilter" ] := DbFilter()
         ENDIF
         IF ! Empty( cFilter )
            dbSetFilter( &( "{||" + cFilter + "}" ), cFilter )
         ELSE
            dbClearFilter()
         ENDIF
      ENDIF
      IF VALTYPE( lDeleted ) == "L"
         IF hb_HPos( s_hWASet[ cWA ], "lOldDeleted" ) < 1
            s_hWASet[ cWA ][ "lOldDeleted" ] := SET( _SET_DELETED )
         ENDIF
         SET( _SET_DELETED, lDeleted )
      ENDIF
      IF IndexOrd() > 0 .AND. ! EMPTY( IndexKey() ) .AND. VALTYPE( xScope ) == VALTYPE( &( IndexKey() ) )
         IF hb_HPos( s_hWASet[ cWA ], "aScopes" ) < 1
            s_hWASet[ cWA ][ "aScopes" ] := {}
         ENDIF
         IF ASCAN( s_hWASet[ cWA ][ "aScopes" ], { | aItem | aItem[ 1 ] == OrdNumber() } ) < 1
            AADD( s_hWASet[ cWA ][ "aScopes" ],;
                  { OrdNumber(), dbOrderInfo( DBOI_SCOPETOP ), dbOrderInfo( DBOI_SCOPEBOTTOM ) } )
         ENDIF
         dbOrderInfo( DBOI_SCOPETOP, /*filename*/, /*iOrder*/, xScope )
      ENDIF
      IF IndexOrd() > 0 .AND. ! EMPTY( IndexKey() ) .AND. VALTYPE( xScopeBottom ) == VALTYPE( &( IndexKey() ) )
         IF hb_HPos( s_hWASet[ cWA ], "aScopes" ) < 1
            s_hWASet[ cWA ][ "aScopes" ] := {}
         ENDIF
         IF ASCAN( s_hWASet[ cWA ][ "aScopes" ], { | aItem | aItem[ 1 ] == OrdNumber() } ) < 1
            AADD( s_hWASet[ cWA ][ "aScopes" ],;
                  { OrdNumber(), dbOrderInfo( DBOI_SCOPETOP ), dbOrderInfo( DBOI_SCOPEBOTTOM ) } )
         ENDIF
         dbOrderInfo( DBOI_SCOPEBOTTOM,,, xScopeBottom )
      ENDIF
   ENDIF

   RETURN NIL

FUNCTION Leto_ClearEnv()

   LOCAL nWA := SELECT(), cWA, i

   IF VALTYPE( s_hWASet ) == "H"
      DO WHILE LEN( s_hWASet ) > 0
         cWA := hb_HKeyAt( s_hWASet, 1 )
         IF SELECT( cWA ) > 0
            SELECT ( cWA )
         ELSE
            hb_HDel( s_hWASet, cWA )
            LOOP
         ENDIF

         IF hb_HPos( s_hWASet[ cWA ], "lOldDeleted" ) > 0
            SET( _SET_DELETED, s_hWASet[ cWA ][ "lOldDeleted" ] )
            hb_HDel( s_hWASet[ cWA ], "lOldDeleted" )
         ENDIF

         /* done before restoring ordSetFocus */
         IF hb_HPos( s_hWASet[ cWA ], "aScopes" ) > 0 .AND. VALTYPE( s_hWASet[ cWA ][ "aScopes" ] ) == "A"
            i := LEN( s_hWASet[ cWA ][ "aScopes" ] )
            DO WHILE i > 0
               ordSetFocus( s_hWASet[ cWA ][ "aScopes" ][ i ][ 1 ] )
               IF VALTYPE( s_hWASet[ cWA ][ "aScopes" ][ i ][ 2 ] ) != "U"
                  dbOrderInfo( DBOI_SCOPETOP,,, s_hWASet[ cWA ][ "aScopes" ][ i ][ 2 ] )
               ELSE
                  dbOrderInfo( DBOI_SCOPETOPCLEAR )
               ENDIF
               IF VALTYPE( s_hWASet[ cWA ][ "aScopes" ][ i ][ 3 ] ) != "U"
                  dbOrderInfo( DBOI_SCOPEBOTTOM,,, s_hWASet[ cWA ][ "aScopes" ][ i ][ 3 ] )
               ELSE
                  dbOrderInfo( DBOI_SCOPEBOTTOMCLEAR )
               ENDIF
               i--
            ENDDO
            hb_HDel( s_hWASet[ cWA ], "aScopes" )
         ENDIF
         IF hb_HPos( s_hWASet[ cWA ], "nOldOrder" ) > 0
            ordSetFocus( s_hWASet[ cWA ][ "nOldOrder" ] )
            hb_HDel( s_hWASet[ cWA ], "nOldOrder" )
         ENDIF
         IF hb_HPos( s_hWASet[ cWA ], "cOldFilter" ) > 0
            IF ! Empty( s_hWASet[ cWA ][ "cOldFilter" ] )
               dbSetFilter( &( "{||" + s_hWASet[ cWA ][ "cOldFilter" ] + "}" ), s_hWASet[ cWA ][ "cOldFilter" ] )
            ELSE
               dbClearFilter()
            ENDIF
            hb_HDel( s_hWASet[ cWA ], "cOldFilter" )
         ENDIF

         IF hb_HPos( s_hWASet[ cWA ], "nRecNo" ) > 0
            DbGoto( s_hWASet[ cWA ][ "nRecNo" ] )
            hb_HDel( s_hWASet[ cWA ], "nRecNo" )
         ENDIF

         hb_HDel( s_hWASet, cWA )
      ENDDO

      IF LEN( s_hWASet ) < 1
         s_hWASet := NIL
      ENDIF
   ENDIF

   SELECT ( nWA )

   RETURN NIL

FUNCTION leto_Set( nSet, xPar1, xPar2 )
   RETURN Set( nSet, xPar1, xPar2 )

/* try to find IP address for an interface name -- or return the first found with a MAC */
STATIC FUNCTION IPForInterface( cName )

   LOCAL aIFace := hb_socketGetIFaces( HB_SOCKET_AF_INET, .T. )
   LOCAL nIFace := 0
   LOCAL cIP    := ""

   IF LEN( aIFace ) > 0
      IF ! EMPTY( cName )
         cName := UPPER( cName )
         nIFace := ASCAN( aIFace, { | aItm | UPPER( aItm[ HB_SOCKET_IFINFO_NAME ] ) == cName } )
      ELSE
         /* first interface with guilty MAC address */
         nIFace := ASCAN( aIFace, { | aItm | ! EMPTY( aItm[ HB_SOCKET_IFINFO_HWADDR ] ) .AND.;
                                             ! aItm[ HB_SOCKET_IFINFO_HWADDR ] == "00:00:00:00:00:00" } )
      ENDIF
   ENDIF
   IF nIFace > 0
      cIP := aIFace[ nIFace, HB_SOCKET_IFINFO_ADDR ]
   ENDIF

   RETURN cIP


/* don't ! use, elch historical needed mixkey */
#pragma BEGINDUMP
#include <extend.h>

HB_FUNC( MIXKEY )
{
   const char * ptr    = hb_parc( 1 );
   unsigned int iNLen  = hb_parni( 2 );
   unsigned int iZLen  = hb_parni( 3 );
   char pcRet[ 16 ], pNPart[ 16 ], pZPart[ 16 ];
   unsigned int iNPart = 0, iZPart = 0;
   unsigned int i, y, z = hb_parclen( 1 );

   if( ! ptr || hb_parni( 2 ) <= 0 || hb_parni( 3 ) <= 0 )
   {
      hb_retc_null();
      return;
   }
   if( iNLen > 16 )
      iNLen = 16;
   if( iZLen > 16 )
      iZLen = 16;
   memset( pcRet, ' ', iZLen );
   while( z > 0 )
   {
      switch( ptr[ 0 ] )
      {
         case '1':
         case '2':
         case '3':
         case '4':
         case '5':
         case '6':
         case '7':
         case '8':
         case '9':
            if( iNPart < iNLen )
               pNPart[ iNPart++ ] = ptr[ 0 ];
            break;

         case '0':
            if( iNPart < iNLen && iNPart > 0 )
               pNPart[ iNPart++ ] = ptr[ 0 ];
            break;

         case ' ':
            break;

         default :
            if( iZPart < iZLen )
               pZPart[ iZPart++ ] = ptr[ 0 ];
            break;
      }
      ptr++;
      z--;
   }

   if( iNPart > 0 )
   {
      y = 0;
      i = iNLen - iNPart;
      while( i < iNLen )
         pcRet[ i++ ] = pNPart[ y++ ];
   }
   else
      pcRet[ iNLen - 1 ] = '0';

   if( iZPart > 0 )
   {
      y = 0;
      i = iNLen;
      while( i < iZLen )
         pcRet[ i++ ] = pZPart[ y++];
   }

   hb_retclen( pcRet, iZLen );
}

#pragma ENDDUMP

/* Read a field from the per-query transaction overlay when the current
 * record was staged by this client's transaction. Otherwise read the
 * committed server workarea. No DBF record is modified by these helpers. */
FUNCTION LETO_SQLTXFIELD(cGroup,cAlias,nRec,nField,nArea)
   LOCAL aRow:=LETO_VARGET(cGroup,"TX"+cAlias+"_"+hb_ntos(nRec),NIL)
   LOCAL nOldArea:=Select(), xValue:=NIL
   IF ValType(aRow)=="A" .AND. Len(aRow)>=5 .AND. HB_ISARRAY(aRow[4]) .AND. HB_ISARRAY(aRow[5]) .AND. ;
      nField>=1 .AND. nField<=Len(aRow[4]) .AND. AScan(aRow[5],nField)>0
      RETURN aRow[4][nField]
   ENDIF
   IF nArea>0
      dbSelectArea(nArea)
      IF !Eof() .AND. nField>=1 .AND. nField<=FCount()
         xValue:=FieldGet(nField)
      ENDIF
      dbSelectArea(nOldArea)
   ENDIF
   RETURN xValue

FUNCTION LETO_SQLTXDELETED(cGroup,cAlias,nRec,nArea)
   LOCAL aRow:=LETO_VARGET(cGroup,"TX"+cAlias+"_"+hb_ntos(nRec),NIL)
   LOCAL nOldArea:=Select(), lDeleted:=.F.
   IF ValType(aRow)=="A" .AND. Len(aRow)>=3
      RETURN aRow[3]
   ENDIF
   IF nArea>0
      dbSelectArea(nArea)
      lDeleted:=!Eof() .AND. Deleted()
      dbSelectArea(nOldArea)
   ENDIF
   RETURN lDeleted

/* Finalize LetoSQL aggregate state on the server. The client scan block has
 * stored typed group keys and accumulator values in a connection-owned group. */
FUNCTION LETO_SQLAGGFINISH(cGroup)
   LOCAL aPlan:=LETO_VARGET(cGroup,"_P"), aVars, hValues:={=>}, aVar, aItem
   LOCAL aProjection, aGroups, aProjectionGroups, aOrders, aHaving, nVisible
   LOCAL aRows:={}, aValues, aSort, aGroupValues, cGroupKey, xValue, aAcc
   LOCAL n, nGroupRows:=0, nRemoteRows, lGrouped

   IF ValType(aPlan)!="A" .OR. Len(aPlan)!=6
      RETURN .F.
   ENDIF
   aProjection:=aPlan[1]
   aGroups:=aPlan[2]
   aProjectionGroups:=aPlan[3]
   aOrders:=aPlan[4]
   aHaving:=aPlan[5]
   nVisible:=aPlan[6]
   lGrouped:=Len(aGroups)>0
   aVars:=LETO_VARGETLIST(cGroup,.T.)
   IF ValType(aVars)!="A"
      RETURN .F.
   ENDIF
   FOR EACH aVar IN aVars
      IF ValType(aVar)=="A" .AND. Len(aVar)==2
         hValues[aVar[1]]:=aVar[2]
      ENDIF
   NEXT
   nRemoteRows:=hb_HGetDef(hValues,"_R",NIL)
   IF lGrouped .AND. nRemoteRows==NIL
      RETURN .F.
   ENDIF
   FOR EACH aVar IN aVars
      IF ValType(aVar[1])!="C" .OR. Left(aVar[1],1)!="G"
         LOOP
      ENDIF
      cGroupKey:=SubStr(aVar[1],2)
      aGroupValues:=aVar[2]
      IF ValType(aGroupValues)!="A" .OR. (lGrouped .AND. Len(aGroupValues)!=Len(aGroups))
         RETURN .F.
      ENDIF
      IF lGrouped
         nGroupRows+=hb_HGetDef(hValues,"R"+cGroupKey,0)
      ENDIF
      aValues:={}
      FOR n:=1 TO Len(aProjection)
         aItem:=aProjection[n]
         IF aItem[1]!="A"
            IF !lGrouped .OR. aProjectionGroups[n]<1 .OR. aProjectionGroups[n]>Len(aGroupValues)
               RETURN .F.
            ENDIF
            xValue:=aGroupValues[aProjectionGroups[n]]
         ELSE
            DO CASE
            CASE aItem[2]=="COUNT"
               xValue:=hb_HGetDef(hValues,"C"+hb_ntos(n)+cGroupKey,0)
            CASE aItem[2]=="SUM"
               xValue:=NIL
               IF hb_HGetDef(hValues,"N"+hb_ntos(n)+cGroupKey,0)>0
                  xValue:=hb_HGetDef(hValues,"S"+hb_ntos(n)+cGroupKey,NIL)
               ENDIF
            CASE aItem[2]=="AVG"
               xValue:=NIL
               aAcc:=hb_HGetDef(hValues,"N"+hb_ntos(n)+cGroupKey,0)
               IF aAcc>0
                  xValue:=hb_HGetDef(hValues,"A"+hb_ntos(n)+cGroupKey,0)/aAcc
               ENDIF
            CASE aItem[2]=="MIN"
               xValue:=hb_HGetDef(hValues,"M"+hb_ntos(n)+cGroupKey,NIL)
            OTHERWISE
               xValue:=hb_HGetDef(hValues,"X"+hb_ntos(n)+cGroupKey,NIL)
            ENDCASE
         ENDIF
         AAdd(aValues,xValue)
      NEXT
      IF ValType(aHaving)=="A" .AND. Len(aHaving)>0 .AND. ;
         !LETO_SQLAGGHASTEST(aHaving[1],aValues)
         LOOP
      ENDIF
      aSort:={}
      FOR n:=1 TO Len(aOrders)
         aItem:=aOrders[n][1]
         IF aItem[1]=="O"
            AAdd(aSort,aValues[aItem[2]])
         ELSEIF aItem[1]=="G"
            AAdd(aSort,aGroupValues[aItem[2]])
         ELSE
            RETURN .F.
         ENDIF
      NEXT
      ASize(aValues,nVisible)
      AAdd(aRows,{aValues,aSort})
   NEXT
   IF lGrouped .AND. nGroupRows!=nRemoteRows
      RETURN .F.
   ENDIF
   IF Len(aOrders)>0
      ASort(aRows,,, {|aLeft,aRight| LETO_SQLAGGLESS(aLeft[2],aRight[2],aOrders)})
   ENDIF
   RETURN HB_ISARRAY(LETO_VARSET(cGroup,"_RESULT",aRows,3))

FUNCTION LETO_SQLAGGHASTEST(aNode,aValues)
   LOCAL aLeft, aRight, xLeft, xRight, nCompare, cOperator
   IF aNode[1]=="AND"
      RETURN LETO_SQLAGGHASTEST(aNode[2],aValues) .AND. LETO_SQLAGGHASTEST(aNode[3],aValues)
   ELSEIF aNode[1]=="OR"
      RETURN LETO_SQLAGGHASTEST(aNode[2],aValues) .OR. LETO_SQLAGGHASTEST(aNode[3],aValues)
   ELSEIF aNode[1]!="P"
      RETURN .F.
   ENDIF
   aLeft:=aNode[2]
   aRight:=aNode[3][2]
   xLeft:=IIF(aLeft[1]=="H",aValues[aLeft[2]],aLeft[2])
   xRight:=IIF(aRight[1]=="H",aValues[aRight[2]],aRight[2])
   cOperator:=aNode[3][1]
   IF cOperator=="IS NULL"
      RETURN xLeft==NIL
   ELSEIF cOperator=="IS NOT NULL"
      RETURN xLeft!=NIL
   ELSEIF xLeft==NIL .OR. xRight==NIL .OR. ValType(xLeft)!=ValType(xRight)
      RETURN .F.
   ENDIF
   nCompare:=LETO_SQLAGGCMP(xLeft,xRight)
   DO CASE
   CASE cOperator=="="
      RETURN nCompare==0
   CASE cOperator=="<>" .OR. cOperator=="!="
      RETURN nCompare!=0
   CASE cOperator=="<"
      RETURN nCompare<0
   CASE cOperator==">"
      RETURN nCompare>0
   CASE cOperator=="<="
      RETURN nCompare<=0
   CASE cOperator==">="
      RETURN nCompare>=0
   ENDCASE
   RETURN .F.

FUNCTION LETO_SQLAGGLESS(aLeft,aRight,aOrders)
   LOCAL n, nCompare
   FOR n:=1 TO Len(aOrders)
      nCompare:=LETO_SQLAGGCMP(aLeft[n],aRight[n])
      IF nCompare!=0
         RETURN IIF(aOrders[n][2],nCompare<0,nCompare>0)
      ENDIF
   NEXT
   RETURN .F.

FUNCTION LETO_SQLAGGCMP(xLeft,xRight)
   LOCAL cLeftType:=ValType(xLeft), cRightType:=ValType(xRight)
   IF cLeftType=="C" .AND. cRightType=="C"
      xLeft:=RTrim(xLeft)
      xRight:=RTrim(xRight)
   ENDIF
   IF cLeftType!=cRightType
      RETURN IIF(cLeftType<cRightType,-1,1)
   ENDIF
   IF cLeftType=="U" .OR. xLeft==xRight
      RETURN 0
   ENDIF
   IF cLeftType=="L"
      RETURN IIF(xLeft,1,-1)
   ENDIF
   RETURN IIF(xLeft<xRight,-1,1)

