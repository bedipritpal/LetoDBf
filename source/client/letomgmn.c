/*
 * Harbour Leto management functions
 *
 * Copyright 2008 Pavel Tsarenko <tpe2 / at / mail.ru>
 *           2015-19 Rolf 'elch' Beckmann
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

#include "rddleto.h"
#include "letoline.h"

/* Split objects intentionally contain functions used only by other objects. */
#if defined( __GNUC__ ) || defined( __clang__ )
   #define LETOSPLIT_UNUSED __attribute__((unused))
#else
   #define LETOSPLIT_UNUSED
#endif

/* link order safety. A program may define some of these Harbour functions
   itself (some applications do). They live in own objects of the library
   (source/client/letosplit_*.c, each one includes this file and keeps only one
   function), so the linker takes such an object only when nobody else defines
   the function. In this (main) object they are static and unused. */
#ifndef LETOSPLIT_OBJECT
   #define LETOSPLIT_GLOBAL
#endif
#ifndef LETOSPLIT_LETO_FCOPY
   #define LETOSPLIT_LETO_FCOPY static LETOSPLIT_UNUSED HARBOUR HB_FUN_LETO_FCOPY ( void )
#endif
#ifndef LETOSPLIT_LETO_FCOPYTOSRV
   #define LETOSPLIT_LETO_FCOPYTOSRV static LETOSPLIT_UNUSED HARBOUR HB_FUN_LETO_FCOPYTOSRV ( void )
#endif
#ifndef LETOSPLIT_LETO_FCOPYFROMSRV
   #define LETOSPLIT_LETO_FCOPYFROMSRV static LETOSPLIT_UNUSED HARBOUR HB_FUN_LETO_FCOPYFROMSRV ( void )
#endif
#ifndef LETOSPLIT_LETO_DIRMAKE
   #define LETOSPLIT_LETO_DIRMAKE static LETOSPLIT_UNUSED HARBOUR HB_FUN_LETO_DIRMAKE ( void )
#endif
#ifndef LETOSPLIT_LETO_TOGGLEZIP
   #define LETOSPLIT_LETO_TOGGLEZIP static LETOSPLIT_UNUSED HARBOUR HB_FUN_LETO_TOGGLEZIP ( void )
#endif
#ifdef LETOSPLIT_OBJECT
   #define LETOSPLIT_GLOBAL static
   #define Leto_VarExprTest   letosplit_VarExprTest
   #define Leto_VarExprCreate letosplit_VarExprCreate
   #define Leto_VarExprSync   letosplit_VarExprSync
   #define Leto_VarExprClear  letosplit_VarExprClear
   /* split object: every other function is static */
   #undef HB_FUNC
   #define HB_FUNC( funcname ) static LETOSPLIT_UNUSED HARBOUR HB_FUN_##funcname ( void )
#endif

   #define LETOVAR_TYPES    ( HB_IT_LOGICAL | HB_IT_NUMERIC | HB_IT_STRING | HB_IT_ARRAY | HB_IT_DATE )


LETOCONNECTION * leto_getConnection( const char * szAddress );
void leto_ConnectionClose( LETOCONNECTION * pConnection );


#ifndef LETO_NO_MT
/* for TSD thread local storage last used pItem cache, e.g. for use in filter conditions */
static void leto_InitVarCache( void * cargo )
{
   PHB_ITEM * ppItemTSD = ( PHB_ITEM * ) cargo;

   *ppItemTSD = NULL;
}

static void leto_DeinitVarCache( void * cargo )
{
   PHB_ITEM * ppItemTSD = ( PHB_ITEM * ) cargo;

   if( *ppItemTSD )
   {
      hb_itemRelease( *ppItemTSD );
      *ppItemTSD = NULL;
   }
}

static HB_TSD_NEW( s_TSDitem, sizeof( PHB_ITEM * ), leto_InitVarCache, leto_DeinitVarCache );

static void leto_SetVarCache( PHB_ITEM pVarItem )
{
   PHB_ITEM * ppItemTSD = ( PHB_ITEM * ) hb_stackGetTSD( &s_TSDitem );

   if( *ppItemTSD )
      hb_itemRelease( *ppItemTSD );
   *ppItemTSD = pVarItem;
}

static void leto_ClearVarCache( void )
{
   PHB_ITEM * ppItemTSD = ( PHB_ITEM * ) hb_stackGetTSD( &s_TSDitem );

   if( ppItemTSD )
   {
      hb_itemRelease( *ppItemTSD );
      *ppItemTSD = NULL;
   }
}

#else  /* ! LETO_NO_MT */

static PHB_ITEM s_TSDitem = NULL;

static void leto_SetVarCache( PHB_ITEM pVarItem )
{
   if( s_TSDitem )
      hb_itemRelease( s_TSDitem );
   s_TSDitem = pVarItem;
}

static void leto_ClearVarCache( void )
{
   if( s_TSDitem )
   {
      hb_itemRelease( s_TSDitem );
      s_TSDitem = NULL;
   }
}

// ToDO:  static void leto_DeinitVarCache( void * cargo )
#endif

static LETOCONNECTION * letoParseFile( const char * szSource, char * szFile )
{
   LETOCONNECTION * pConnection = NULL;
   char szAddr[ 96 ];
   int  iPort = 0;

   HB_TRACE( HB_TR_DEBUG, ( "letoParseFile(%s, %s)", szSource, szFile ) );

   if( leto_getIpFromPath( szSource, szAddr, &iPort, szFile ) )
   {
       if( ( pConnection = leto_ConnectionFind( szAddr, iPort ) ) == NULL )
          pConnection = LetoConnectionNew( szAddr, iPort, NULL, NULL, 0, LETO_USE_THREAD );
   }
   else
      hb_strncpy( szFile, leto_RemoveIpFromPath( szSource ), HB_PATH_MAX - 1 );

   return pConnection;
}

static LETOCONNECTION * letoParseParam( const char * szParam, char * szFile )
{
   LETOCONNECTION * pConnection;

   if( ! szParam || ! *szParam )
   {
      pConnection = letoGetCurrConn();
      szFile[ 0 ] = '\0';
   }
   else if( strlen( szParam ) > 10 && szParam[ 0 ] == '/' && szParam[ 1 ] == '/' )
      pConnection = letoParseFile( szParam, szFile );
   else
   {
      pConnection = letoGetCurrConn();
      hb_strncpy( szFile, szParam, HB_PATH_MAX - 1 );
   }
   leto_BeautifyPath( szFile, 0 );

   return pConnection;
}

static void LETO_FERROR_impl( void );
HB_FUNC( LETO_FERROR )
{
   if( HB_ISLOG( 1 ) && hb_parl( 1 ) )
      leto_mtxLock();
   else
      leto_mtxLockCurrent();
   LETO_FERROR_impl();
   leto_TraceFn( "leto_ferror" );
   leto_mtxUnlockArea();
}
static void LETO_FERROR_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      if( HB_ISLOG( 1 ) && hb_parl( 1 ) )
      {
         PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

         if( pDo )
         {
            hb_vmPushDynSym( pDo );
            hb_vmPushNil();
            hb_vmPushString( "FError", 6 );
            hb_vmDo( 1 );
         }
         else
            hb_retni( -1 );
      }
      else
         hb_retni( pCurrentConn->iError );
   }
   else
      hb_retni( 0 );
}

/* Relative names use the current connection without changing the pool.
   Explicit server names may resolve or create a connection under the
   exclusive lock. */
static void leto_LockFileName( int iParam )
{
   const char * name = hb_parc( iParam );
   if( name && name[ 0 ] == '/' && name[ 1 ] == '/' )
      leto_mtxLock();
   else
      leto_mtxLockCurrent();
}

static void LETO_FILE_impl( void );
HB_FUNC( LETO_FILE )
{
   leto_LockFileName( 1 );
   LETO_FILE_impl();
   leto_TraceFn( "leto_file" );
   leto_mtxUnlockArea();
}
static void LETO_FILE_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      char *  szFoundPath = NULL;
      HB_BOOL fFound;

      if( hb_pcount() > 1 && HB_ISBYREF( 2 ) )
         szFoundPath = ( char * ) hb_xgrabz( HB_PATH_MAX );
      fFound = LetoFileExist( pConnection, szFile, &szFoundPath );
      if( fFound && szFoundPath )
         hb_storc( szFoundPath, 2 );
      if( szFoundPath )
         hb_xfree( szFoundPath );

      hb_retl( fFound );
   }
   else
      hb_retl( HB_FALSE );
}

static void LETO_FILEMD5_impl( void );
HB_FUNC( LETO_FILEMD5 )
{
   leto_LockFileName( 1 );
   LETO_FILEMD5_impl();
   leto_TraceFn( "leto_filemd5" );
   leto_mtxUnlockArea();
}
static void LETO_FILEMD5_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      HB_BOOL      fBinary = hb_parl( 2 );
      const char * szMd5 = LetoFileMD5( pConnection, szFile, fBinary );

      if( szMd5 )
      {
         if( fBinary )
            hb_retclen( szMd5, 16 );
         else
            hb_retc( szMd5 );
         return;
      }
   }

   hb_retc_null();
}

static void LETO_FERASE_impl( void );
HB_FUNC( LETO_FERASE )
{
   leto_LockFileName( 1 );
   LETO_FERASE_impl();
   leto_TraceFn( "leto_ferase" );
   leto_mtxUnlockArea();
}
static void LETO_FERASE_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      if( LetoFileErase( pConnection, szFile ) )
         hb_retni( 0 );
      else
         hb_retni( -1 );
   }
   else
      hb_retni( -1 );
}

static void LETO_FRENAME_impl( void );
HB_FUNC( LETO_FRENAME )
{
   leto_LockFileName( 1 );
   LETO_FRENAME_impl();
   leto_TraceFn( "leto_frename" );
   leto_mtxUnlockArea();
}
static void LETO_FRENAME_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && hb_parclen( 2 ) &&
       ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      if( LetoFileRename( pConnection, szFile, leto_RemoveIpFromPath( hb_parc( 2 ) ) ) )
         hb_retni( 0 );
      else
         hb_retni( -1 );
   }
   else
      hb_retni( -1 );
}

static void LETO_FCOPY_impl( void );
LETOSPLIT_LETO_FCOPY
{
   leto_LockFileName( 1 );
   LETO_FCOPY_impl();
   leto_TraceFn( "leto_fcopy" );
   leto_mtxUnlockArea();
}
static void LETO_FCOPY_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && hb_parclen( 2 ) &&
       ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      if( LetoFileCopy( pConnection, szFile, leto_RemoveIpFromPath( hb_parc( 2 ) ) ) )
      {
         if( hb_parl( 3 ) )  /* move action */
         {
            if( LetoFileErase( pConnection, szFile ) )
               hb_retni( 0 );
            else
               hb_retni( -1 );
         }
         else
            hb_retni( 0 );
      }
      else
         hb_retni( -1 );
   }
   else
      hb_retni( -1 );
}

static void LETO_FOPEN_impl( void );
HB_FUNC( LETO_FOPEN )
{
   LETO_FOPEN_impl();
   leto_TraceFn( "leto_fopen" );
   leto_mtxUnlock();
}
static void LETO_FOPEN_impl( void )
{
   if( hb_parclen( 1 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FOpen", 10 );
         hb_vmPushString( hb_parc( 1 ), hb_parclen( 1 ) );
         if( HB_ISNUM( 2 ) )
         {
            hb_vmPushInteger( hb_parni( 2 ) );
            hb_vmDo( 3 );
         }
         else
            hb_vmDo( 2 );
         return;
      }
   }

   hb_retni( -1 );
}

static void LETO_FCREATE_impl( void );
HB_FUNC( LETO_FCREATE )
{
   LETO_FCREATE_impl();
   leto_TraceFn( "leto_fcreate" );
   leto_mtxUnlock();
}
static void LETO_FCREATE_impl( void )
{
   if( hb_parclen( 1 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FCreate", 12 );
         hb_vmPushString( hb_parc( 1 ), hb_parclen( 1 ) );
         if( HB_ISNUM( 2 ) )
         {
            hb_vmPushInteger( hb_parni( 2 ) );
            hb_vmDo( 3 );
         }
         else
            hb_vmDo( 2 );
         return;
      }
   }

   hb_retni( -1 );
}

static void LETO_FCLOSE_impl( void );
HB_FUNC( LETO_FCLOSE )
{
   LETO_FCLOSE_impl();
   leto_TraceFn( "leto_fclose" );
   leto_mtxUnlock();
}
static void LETO_FCLOSE_impl( void )
{
   if( HB_ISNUM( 1 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FClose", 11 );
         hb_vmPushNumInt( hb_parnint( 1 ) );
         hb_vmDo( 2 );
         return;
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_FSEEK_impl( void );
HB_FUNC( LETO_FSEEK )
{
   LETO_FSEEK_impl();
   leto_TraceFn( "leto_fseek" );
   leto_mtxUnlock();
}
static void LETO_FSEEK_impl( void )
{
   if( HB_ISNUM( 1 ) && HB_ISNUM( 2 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FSeek", 10 );
         hb_vmPushNumInt( hb_parnint( 1 ) );
         hb_vmPushNumInt( hb_parnint( 2 ) );
         if( HB_ISNUM( 3 ) )
         {
            hb_vmPushInteger( hb_parni( 3 ) );
            hb_vmDo( 4 );
         }
         else
            hb_vmDo( 3 );
         return;
      }
   }

   hb_retni( -1 );
}

static void LETO_FEOF_impl( void );
HB_FUNC( LETO_FEOF )
{
   LETO_FEOF_impl();
   leto_TraceFn( "leto_feof" );
   leto_mtxUnlock();
}
static void LETO_FEOF_impl( void )
{
   if( HB_ISNUM( 1 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FEof", 9 );
         hb_vmPushNumInt( hb_parnint( 1 ) );
         hb_vmDo( 2 );
         return;
      }
   }

   hb_retl( HB_TRUE );
}

static void LETO_FREAD_impl( void );
HB_FUNC( LETO_FREAD )
{
   LETO_FREAD_impl();
   leto_TraceFn( "leto_fread" );
   leto_mtxUnlock();
}
static void LETO_FREAD_impl( void )
{
   HB_MAXINT nHandle = hb_parnint( 1 );
   HB_SIZE   nLen = hb_parns( 3 ), nRead = 0;

   if( HB_ISNUM( 1 ) && HB_ISCHAR( 2 ) && HB_ISBYREF( 2 ) && HB_ISNUM( 3 ) )
   {
      PHB_DYNS pDo = hb_dynsymFind( "LETO_UDF" );

      if( pDo && nLen <= hb_parcsiz( 2 ) )
      {
         PHB_ITEM pRefVal = hb_param( 2, HB_IT_STRING );
         PHB_ITEM pResult;
         HB_SIZE  nSize;
         char *   pBuffer;

         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FReadLen", 13 );
         hb_vmPushNumInt( nHandle );
         hb_vmPushNumInt( nLen );
         hb_vmDo( 3 );
         pResult = hb_stackReturnItem();
         if( ( hb_itemType( pResult ) & HB_IT_STRING ) &&
             hb_itemGetWriteCL( pRefVal, &pBuffer, &nSize ) )
         {
            nRead = hb_itemGetCLen( pResult );
            memcpy( pBuffer, hb_itemGetCPtr( pResult ), nRead );
         }
      }
   }

   hb_retns( nRead );
}

static void LETO_FREADSTR_impl( void );
HB_FUNC( LETO_FREADSTR )
{
   LETO_FREADSTR_impl();
   leto_TraceFn( "leto_freadstr" );
   leto_mtxUnlock();
}
static void LETO_FREADSTR_impl( void )
{
   if( HB_ISNUM( 1 ) && HB_ISNUM( 2 ) )
   {
      PHB_DYNS  pDo = hb_dynsymFind( "LETO_UDF" );
      HB_MAXINT nHandle = hb_parnint( 1 );
      HB_SIZE   nLen = hb_parns( 2 );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FReadStr", 13 );
         hb_vmPushNumInt( nHandle );
         hb_vmPushNumInt( nLen );
         hb_vmDo( 3 );
         return;
      }
   }

   hb_retc_null();
}

static void LETO_FREADLEN_impl( void );
HB_FUNC( LETO_FREADLEN )
{
   LETO_FREADLEN_impl();
   leto_TraceFn( "leto_freadlen" );
   leto_mtxUnlock();
}
static void LETO_FREADLEN_impl( void )
{
   if( HB_ISNUM( 1 ) && HB_ISNUM( 2 ) )
   {
      PHB_DYNS  pDo = hb_dynsymFind( "LETO_UDF" );
      HB_MAXINT nHandle = hb_parnint( 1 );
      HB_SIZE   nLen = hb_parns( 2 );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FReadLen", 13 );
         hb_vmPushNumInt( nHandle );
         hb_vmPushNumInt( nLen );
         hb_vmDo( 3 );
         return;
      }
   }

   hb_retc_null();
}

static void LETO_FWRITE_impl( void );
HB_FUNC( LETO_FWRITE )
{
   LETO_FWRITE_impl();
   leto_TraceFn( "leto_fwrite" );
   leto_mtxUnlock();
}
static void LETO_FWRITE_impl( void )
{
   if( HB_ISNUM( 1 ) && hb_parclen( 2 ) )
   {
      PHB_DYNS  pDo = hb_dynsymFind( "LETO_UDF" );
      HB_MAXINT nHandle = hb_parnint( 1 );

      if( pDo )
      {
         hb_vmPushDynSym( pDo );
         hb_vmPushNil();
         hb_vmPushString( "Leto_FWrite", 11 );
         hb_vmPushNumInt( nHandle );
         hb_vmPushString( hb_parc( 2 ), hb_parclen( 2 ) );
         if( HB_ISNUM( 3 ) )
         {
            hb_vmPushNumInt( hb_parns( 3 ) );
            hb_vmDo( 4 );
         }
         else
            hb_vmDo( 3 );
         return;
      }
   }

   hb_retni( 0 );
}

static void leto_BufferResize( LETOCONNECTION * pConnection )
{
   if( pConnection->ulBufCryptLen > LETO_SENDRECV_BUFFSIZE )
   {
      hb_xfree( pConnection->pBufCrypt );
      pConnection->pBufCrypt = NULL;
      pConnection->ulBufCryptLen = 0;
   }

   if( pConnection->szBuffer && pConnection->ulBufferLen > LETO_SENDRECV_BUFFSIZE )
   {
      pConnection->ulBufferLen = LETO_SENDRECV_BUFFSIZE;
      pConnection->szBuffer = ( char * ) hb_xrealloc( pConnection->szBuffer, LETO_SENDRECV_BUFFSIZE + 1 );
   }
}

static void LETO_MEMOREAD_impl( void );
HB_FUNC( LETO_MEMOREAD )
{
   leto_LockFileName( 1 );
   LETO_MEMOREAD_impl();
   leto_TraceFn( "leto_memoread" );
   leto_mtxUnlockArea();
}
static void LETO_MEMOREAD_impl( void )
{
   LETOCONNECTION * pConnection;
   char     szFile[ HB_PATH_MAX ];
   unsigned long ulMemoLen = 0;

   if( hb_parclen( 1 ) )
   {
      pConnection = letoParseParam( hb_parc( 1 ), szFile );
      if( ! pConnection )
         pConnection = letoGetCurrConn();
      if( pConnection )
      {
         const char * ptr;

         ptr = LetoMemoRead( pConnection, szFile, &ulMemoLen );
         if( ptr && ulMemoLen )
            hb_retclen( ptr, ulMemoLen );
         else
            hb_retc( "" );
         leto_BufferResize( pConnection );
         return;
      }
   }

   hb_retc( "" );
}

static void LETO_FILEREAD_impl( void );
HB_FUNC( LETO_FILEREAD )
{
   leto_LockFileName( 1 );
   LETO_FILEREAD_impl();
   leto_mtxUnlockArea();
}
static void LETO_FILEREAD_impl( void )  /* ( cFile, 0 [ nStart ], 0 == all [ nLen ], @cBuf ) */
{
   if( hb_parclen( 1 ) && HB_ISBYREF( 4 ) )
   {
      LETOCONNECTION * pConnection;
      char szFile[ HB_PATH_MAX ];

      pConnection = letoParseParam( hb_parc( 1 ), szFile );
      if( ! pConnection )
         pConnection = letoGetCurrConn();
      if( pConnection )
      {
         const char * ptr;
         unsigned long ulStart = HB_ISNUM( 2 ) && hb_parnl( 2 ) > 0 ? hb_parnl( 2 ) : 0;
         unsigned long ulLen = HB_ISNUM( 3 ) && hb_parnl( 3 ) > 0 ? hb_parnl( 3 ) : 0;

         ptr = LetoFileRead( pConnection, szFile, ulStart, &ulLen );
         if( ptr )
         {
            hb_storclen( ptr, ulLen, 4 );
            hb_retnl( ulLen );
            leto_BufferResize( pConnection );
            return;
         }
         else
         {
            hb_storclen( "", 0, 4 );
            hb_retnl( -1 );
            return;
         }
      }
   }

   hb_retnl( -1 );
}

static void LETO_MEMOWRITE_impl( void );
HB_FUNC( LETO_MEMOWRITE )
{
   leto_LockFileName( 1 );
   LETO_MEMOWRITE_impl();
   leto_TraceFn( "leto_memowrite" );
   leto_mtxUnlockArea();
}
static void LETO_MEMOWRITE_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && HB_ISCHAR( 2 ) &&
       ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      hb_retl( LetoMemoWrite( pConnection, szFile, hb_parc( 2 ), hb_parclen( 2 ) ) );
      leto_BufferResize( pConnection );
   }
   else
      hb_retl( HB_FALSE );
}

static void LETO_FILEWRITE_impl( void );
HB_FUNC( LETO_FILEWRITE )
{
   leto_LockFileName( 1 );
   LETO_FILEWRITE_impl();
   leto_mtxUnlockArea();
}
static void LETO_FILEWRITE_impl( void )  /* ( cFile, 0 [ nStart ], cBuf ) */
{
   LETOCONNECTION * pConnection;
   char     szFile[ HB_PATH_MAX ];
   HB_ULONG ulBufLen = hb_parclen( 3 );

   if( hb_parclen( 1 ) && HB_ISCHAR( 3 ) && ulBufLen &&
       ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      HB_ULONG ulStart = HB_ISNUM( 2 ) && hb_parnl( 2 ) > 0 ? hb_parnl( 2 ) : 0;

      hb_retl( LetoFileWrite( pConnection, szFile, hb_parc( 3 ), ulStart, ulBufLen ) );
      leto_BufferResize( pConnection );
   }
   else
      hb_retl( HB_FALSE );
}

#if ! defined( __HARBOUR30__ )

LETOSPLIT_LETO_FCOPYTOSRV  /* ( cFileLocal, cFileServer, nStepSize ) */
{
   HB_BOOL fSuccess = HB_FALSE;

   if( hb_parclen( 1 ) && hb_parclen( 2 ) )
   {
      char szFile[ HB_PATH_MAX ];
      LETOCONNECTION * pConnection = letoParseParam( hb_parc( 2 ), szFile );

      if( pConnection )
      {
         HB_BOOL  fError = HB_FALSE;
         PHB_FILE pFile;
         HB_SIZE  nStepSize = HB_ISNUM( 3 ) && hb_parni( 3 ) > 0 ? hb_parni( 3 ) : 0x100000;

         if( ! hb_fileExists( hb_parc( 1 ), NULL ) )
            fError = HB_TRUE;
         if( ! fError && LetoFileExist( pConnection, szFile, NULL ) )
            fError = ! LetoFileErase( pConnection, szFile );

         if( ! fError && ( pFile = hb_fileExtOpen( hb_parc( 1 ), NULL, FO_READ | FO_SHARED | FO_PRIVATE, NULL, NULL ) ) != NULL )
         {
            HB_USHORT uStep = 0;
            HB_SIZE   nRead;
            char *    pBuffer = ( char * ) hb_xgrab( nStepSize );  /* 1MB */

            while( 1 )
            {
               nRead = hb_fileRead( pFile, ( void * ) pBuffer, nStepSize, -1 );
               if( nRead )
               {
                  fSuccess = HB_FALSE;
                  if( ! LetoFileWrite( pConnection, szFile, pBuffer, uStep * nStepSize, nRead ) )
                     break;
                  fSuccess = HB_TRUE;
                  uStep++;
               }
               if( nRead < nStepSize )
                  break;
            }
            hb_fileClose( pFile );

            hb_xfree( pBuffer );
            leto_BufferResize( pConnection );
         }
      }
   }

   hb_retl( fSuccess );
}

LETOSPLIT_LETO_FCOPYFROMSRV  /* ( cFileLocal, cFileServer, nStepSize ) */
{
   HB_BOOL fSuccess = HB_FALSE;

   if( hb_parclen( 1 ) && hb_parclen( 2 ) )
   {
      char szFile[ HB_PATH_MAX ];
      LETOCONNECTION * pConnection = letoParseParam( hb_parc( 2 ), szFile );

      if( pConnection )
      {
         PHB_FILE pFile;
         HB_SIZE  nStepSize = HB_ISNUM( 3 ) && hb_parni( 3 ) > 0 ? hb_parni( 3 ) : 0x100000;
         HB_FATTR nMode = FO_READWRITE | FO_DENYNONE | FXO_TRUNCATE | FXO_SHARELOCK;

         if( ! LetoFileExist( pConnection, szFile, NULL ) )
            hb_fsSetFError( 2 );
         else if( ( pFile = hb_fileExtOpen( hb_parc( 1 ), NULL, nMode, NULL, NULL ) ) != NULL )
         {
            unsigned long ulLen;
            HB_USHORT    uStep = 0;
            HB_SIZE      nWrite = 0;
            const char * ptr;

            fSuccess = HB_TRUE;
            while( fSuccess )
            {
               fSuccess = HB_FALSE;
               ulLen = nStepSize;
               ptr = LetoFileRead( pConnection, szFile, ( unsigned long ) ( uStep * nStepSize ), &ulLen );
               if( ptr )
               {
                  nWrite = hb_fileWrite( pFile, ptr, ulLen, -1 );
                  if( nWrite == ( HB_SIZE ) FS_ERROR || nWrite != ulLen )
                     break;
                  fSuccess = HB_TRUE;
               }
               else
                  hb_fsSetFError( 14 );
               if( nWrite < nStepSize )
                  break;
               uStep++;
            }
            hb_fileClose( pFile );
            leto_BufferResize( pConnection );
         }
      }
   }

   hb_retl( fSuccess );
}

#else  /* dummies for v3.0 */

static void LETO_FCOPYTOSRV_impl( void );
LETOSPLIT_LETO_FCOPYTOSRV
{
   leto_mtxLock();
   LETO_FCOPYTOSRV_impl();
   leto_TraceFn( "leto_fcopytosrv" );
   leto_mtxUnlock();
}
static void LETO_FCOPYTOSRV_impl( void )
{
   hb_retl( HB_FALSE );
}

static void LETO_FCOPYFROMSRV_impl( void );
LETOSPLIT_LETO_FCOPYFROMSRV
{
   leto_mtxLock();
   LETO_FCOPYFROMSRV_impl();
   leto_TraceFn( "leto_fcopyfromsrv" );
   leto_mtxUnlock();
}
static void LETO_FCOPYFROMSRV_impl( void )
{
   hb_retl( HB_FALSE );
}

#endif  /* __HARBOUR30__ */


static void LETO_FILESIZE_impl( void );
HB_FUNC( LETO_FILESIZE )
{
   leto_LockFileName( 1 );
   LETO_FILESIZE_impl();
   leto_mtxUnlockArea();
}
static void LETO_FILESIZE_impl( void )  /* ( cFile ) */
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      hb_retnl( LetoFileSize( pConnection, szFile ) );
      return;
   }

   hb_retnl( -1 );
}


static void LETO_FILEATTR_impl( void );
HB_FUNC( LETO_FILEATTR )
{
   leto_LockFileName( 1 );
   LETO_FILEATTR_impl();
   leto_mtxUnlockArea();
}
static void LETO_FILEATTR_impl( void )  /* ( cFile [, cnNewAttr ][, lAsNumeric] ) */
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      char         szAttr[ 21 ] = { 0 };
      const char * szAttrFound;

      if( HB_ISCHAR( 2 ) )
         hb_strncpy( szAttr, hb_parc( 2 ), 20 );
      else if( HB_ISNUM( 2 ) )
         hb_fsAttrDecode( ( HB_FATTR ) hb_parni( 2 ), szAttr );

      szAttrFound = LetoFileAttr( pConnection, szFile, *szAttr ? szAttr : NULL );
      if( HB_ISNUM( 2 ) || hb_parl( 3 ) )
      {
         if( pConnection->iError )
            hb_retni( pConnection->iError * -1 );
         else
            hb_retni( hb_fsAttrEncode( szAttrFound ) );
      }
      else
         hb_retc( szAttrFound );
      return;
   }

   hb_retc( "" );
}

static void LETO_FILETIME_impl( void );
HB_FUNC( LETO_FILETIME )
{
   leto_LockFileName( 1 );
   LETO_FILETIME_impl();
   leto_mtxUnlockArea();
}
static void LETO_FILETIME_impl( void )  /* ( cFile[, [d|ts]Date][, cTime][, nRetType] ) --> various return */
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];
   int  iRet = hb_parni( 4 );

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      long     lJulian, lMillis;
      PHB_ITEM pDate, pTime;
      HB_BOOL  fSuccess = HB_TRUE;

      if( HB_ISTIMESTAMP( 2 ) )
      {
         if( ! hb_partdt( &lJulian, &lMillis, 2 ) )
         {
            lJulian = lMillis = 0;
            fSuccess = HB_FALSE;
         }
      }
      else
      {
         pDate = hb_param( 2, HB_IT_DATE );
         pTime = hb_param( 3, HB_IT_STRING );
         lJulian = pDate ? hb_itemGetDL( pDate ) : -1;
         if( pTime )
         {
            int hour = 0, minute = 0, second = 0, msec = 0;

            hb_timeStrGet( hb_itemGetCPtr( pTime ), &hour, &minute, &second, &msec );
            lMillis = hb_timeEncode( hour, minute, second, msec );
         }
         else
            lMillis = 0;
      }
      if( ( hb_parinfo( 2 ) != HB_IT_NIL && lJulian < 1 ) ||
          ( hb_parinfo( 3 ) != HB_IT_NIL && lMillis < 1 ) )
         fSuccess = HB_FALSE;  /* invalid argument */
      if( lJulian > 0 || lMillis > 0 || ! fSuccess )
         iRet = 0;

      if( ! fSuccess || ! LetoFileTime( pConnection, szFile, &lJulian, &lMillis ) )
      {
         lJulian = 0;
         lMillis = 0;
         fSuccess = HB_FALSE;
      }

      switch( iRet )
      {
         case 0:  /* boolean */
            hb_retl( fSuccess );
            break;

         case 1:  /* timestamp */
            hb_rettdt( lJulian, lMillis );
            break;

         case 2:  /* date */
            hb_retdl( lJulian );
            break;

         case 3:  /* time with millisec */
         case 4:  /* short time */
         {
            char szTime[ 18 ];
            int  iSeconds, iMSec;
            int iHour, iMinutes;

            hb_timeDecode( lMillis, &iHour, &iMinutes, &iSeconds, &iMSec );
            sprintf( szTime, "%02d:%02d:%02d.%03d", iHour, iMinutes, iSeconds, iMSec );
            if( iRet == 4 )
               hb_retclen( szTime, 8 );
            else
               hb_retc( szTime );
            break;
         }

         case 5:  /* julian */
            hb_retnl( lJulian );
            break;
      }

      return;
   }

   hb_retl( HB_FALSE );
}

static void LETO_DIRECTORY_impl( void );
HB_FUNC( LETO_DIRECTORY )
{
   leto_LockFileName( 1 );
   LETO_DIRECTORY_impl();
   leto_mtxUnlockArea();
}
static void LETO_DIRECTORY_impl( void )  /* ( cPathSpec, cnAttributes ) */
{
   LETOCONNECTION * pConnection;
   char             szFile[ HB_PATH_MAX ];
   const char *     ptr;
   unsigned long    ulLen;

   if( ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      char szAttr[ 21 ] = { 0 };

      if( ! *szFile )
         strcpy( szFile, "." );
      if( HB_ISCHAR( 2 ) )
         hb_strncpy( szAttr, hb_parc( 2 ), 20 );
      else if( HB_ISNUM( 2 ) )
         hb_fsAttrDecode( ( HB_FATTR ) hb_parni( 2 ), szAttr );

      ptr = LetoDirectory( pConnection, szFile, *szAttr ? szAttr : NULL );
      if( ptr != NULL )
      {
         ptr = leto_DecryptText( pConnection, &ulLen, pConnection->szBuffer + 3 );
         if( ulLen )
         {
            HB_SIZE nSize = ( HB_SIZE ) ulLen;
            PHB_ITEM pArray = hb_itemDeserialize( &ptr, &nSize );
            if( pArray && HB_IS_ARRAY( pArray ) )
            {
               hb_itemReturnRelease( pArray );
               return;
            }
            if( pArray )
               hb_itemRelease( pArray );
         }
      }
   }

   hb_itemReturnRelease( hb_itemArrayNew( 0 ) );
}

static void LETO_DIRMAKE_impl( void );
LETOSPLIT_LETO_DIRMAKE
{
   leto_LockFileName( 1 );
   LETO_DIRMAKE_impl();
   leto_TraceFn( "leto_dirmake" );
   leto_mtxUnlockArea();
}
static void LETO_DIRMAKE_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      if( LetoDirMake( pConnection, szFile ) )
         hb_retni( 0 );
      else
         hb_retni( -1 );
   }
   else
      hb_retni( -1 );
}

/* compatibility to former function name */
HB_FUNC_TRANSLATE( LETO_MAKEDIR, LETO_DIRMAKE )

static void LETO_DIREXIST_impl( void );
HB_FUNC( LETO_DIREXIST )
{
   leto_LockFileName( 1 );
   LETO_DIREXIST_impl();
   leto_TraceFn( "leto_direxist" );
   leto_mtxUnlockArea();
}
static void LETO_DIREXIST_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
      hb_retl( LetoDirExist( pConnection, szFile ) );
   else
      hb_retl( HB_FALSE );
}

static void LETO_DIRREMOVE_impl( void );
HB_FUNC( LETO_DIRREMOVE )
{
   leto_LockFileName( 1 );
   LETO_DIRREMOVE_impl();
   leto_TraceFn( "leto_dirremove" );
   leto_mtxUnlockArea();
}
static void LETO_DIRREMOVE_impl( void )
{
   LETOCONNECTION * pConnection;
   char szFile[ HB_PATH_MAX ];

   if( hb_parclen( 1 ) && ( pConnection = letoParseParam( hb_parc( 1 ), szFile ) ) != NULL )
   {
      if( LetoDirRemove( pConnection, szFile ) )
         hb_retni( 0 );
      else
         hb_retni( -1 );
   }
   else
      hb_retni( -1 );
}

static int Leto_MgID( LETOCONNECTION * pConnection, HB_BOOL fRefresh )
{
   int iRet = pConnection->iConnectSrv;

   if( iRet < 0 || fRefresh )
   {
      char szData[ 6 ];

      pConnection->iConnectSrv = iRet = -1;
      eprintf( szData, "%c;08;", LETOCMD_mgmt );
      if( leto_DataSendRecv( pConnection, szData, 5 ) )
      {
         const char * ptr = leto_firstchar( pConnection );

         if( *ptr == '+' && *( ptr + 3 ) == ';' )
         {
            iRet = atoi( ptr + 4 );
            pConnection->iConnectSrv = iRet;
         }
      }
   }

   return iRet;
}

static void LETO_CONNECT_impl( void );
HB_FUNC( LETO_CONNECT )
{
   leto_mtxLock();
   LETO_CONNECT_impl();
   leto_TraceFn( "leto_connect" );
   leto_mtxUnlock();
}
static void LETO_CONNECT_impl( void )
{
   const char * szUser = hb_parclen( 2 ) ? hb_parc( 2 ) : NULL;
   const char * szPass = hb_parclen( 3 ) ? hb_parc( 3 ) : NULL;
   int          iTimeOut = ! HB_ISNUM( 4 ) ? -2 : HB_MAX( -1, hb_parni( 4 ) );  /* defaults to 0 */
   int          iRefr = ! HB_ISNUM( 5 ) ? -2 : HB_MAX( 0, hb_parni( 5 ) );
   HB_BOOL      fZombieCheck = ( HB_ISLOG( 6 ) ) ? hb_parl( 6 ) : LETO_USE_THREAD;
   int          iRet = -1;

   HB_TRACE( HB_TR_DEBUG, ( "LETO_CONNECT(%s)", hb_parc( 1 ) ) );

   if( ! hb_parclen( 1 ) )
   {
      LETOCONNECTION * pConnection = letoGetCurrConn();

      if( pConnection )
         iRet = Leto_MgID( pConnection, HB_TRUE );
   }
   else
      iRet = leto_Connect( hb_parc( 1 ), szUser, szPass, iTimeOut, iRefr, fZombieCheck );

   if( iRet >= 0 )
      hb_rddDefaultDrv( "LETO" );

   hb_retni( iRet );
}

static void LETOF_LINE_impl( void );
HB_FUNC( LETOF_LINE )
{
   leto_mtxLock();
   LETOF_LINE_impl();
   leto_mtxUnlock();
}
/* how the current connection was made: "tcp", "auth", "tls", or "" if there is none */
static void LETOF_LINE_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   hb_retc_const( ! pConnection || pConnection->hSocket == HB_NO_SOCKET ? "" :
                  pConnection->pAuth ? "auth" : pConnection->pTls ? "tls" : "tcp" );
}

/* LETOF_LineAllow( cLine [, lAllow ] ) ==> lBefore. cLine is "tcp", "auth" or "tls" */
HB_FUNC( LETOF_LINEALLOW )
{
   const char * szLine = hb_parcx( 1 );
   int          iLine = ! hb_stricmp( szLine, "tcp" ) ? LETO_LINE_TCP : ! hb_stricmp( szLine, "auth" ) ? LETO_LINE_AUTH :
                        ! hb_stricmp( szLine, "tls" ) ? LETO_LINE_TLS : 0;

   if( iLine && ( hb_pcount() < 2 || HB_ISLOG( 2 ) ) )
   {
      HB_BOOL fBefore;

      leto_mtxLock();
      fBefore = leto_LineAllowed( iLine );
      if( HB_ISLOG( 2 ) )
         leto_LineAllow( iLine, hb_parl( 2 ) );
      leto_mtxUnlock();
      hb_retl( fBefore );
   }
   else  /* a slip must not leave something open */
      hb_errRT_BASE( EG_ARG, 3012, NULL, HB_ERR_FUNCNAME, HB_ERR_ARGS_BASEPARAMS );
}

static void LETO_DISCONNECT_impl( void );
HB_FUNC( LETO_DISCONNECT )
{
   leto_mtxLock();
   LETO_DISCONNECT_impl();
   leto_TraceFn( "leto_disconnect" );
   leto_mtxUnlock();
}
static void LETO_DISCONNECT_impl( void )
{
   LETOCONNECTION * pConnection = leto_getConnection( hb_parc( 1 ) );

   if( pConnection )
   {
      if( ! HB_ISLOG( 2 ) || ! hb_parl( 2 ) )
      {
         leto_ConnectionClose( pConnection );
         hb_idleSleep( 0.005 );
      }
      else
         LetoConnectionClose( pConnection );  /* only socket shutdown */
      hb_retl( HB_TRUE );
   }
   else
      hb_retl( HB_FALSE );
}

static void LETO_NEEDRESYNC_impl( void );
HB_FUNC( LETO_NEEDRESYNC )
{
   leto_mtxLock();
   LETO_NEEDRESYNC_impl();
   leto_TraceFn( "leto_needresync" );
   leto_mtxUnlock();
}
static void LETO_NEEDRESYNC_impl( void )
{
      LETOCONNECTION * pConnection = letoGetCurrConn();

      hb_retl( ! pConnection ||
      pConnection->hSocket == HB_NO_SOCKET ||
      pConnection->fMustResync );
}

static void LETO_SETPATH_impl( void );
HB_FUNC( LETO_SETPATH )
{
   leto_mtxLock();
   LETO_SETPATH_impl();
   leto_TraceFn( "leto_setpath" );
   leto_mtxUnlock();
}
static void LETO_SETPATH_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   HB_set_enum setId = HB_ISLOG( 2 ) && hb_parl( 2 ) ? HB_SET_DEFAULT : HB_SET_PATH;

   if( pConnection && HB_ISCHAR( 1 ) )
   {
      char *  pPaths = hb_strndup( hb_parc( 1 ), HB_PATH_MAX - 1 );
      HB_SIZE nLen = strlen( pPaths );

      if( nLen && pPaths[ nLen - 1 ] == ';' )  /* trim not allowed trailing ';' */
      {
         pPaths[ nLen - 1 ] = '\0';
         nLen--;
      }

      while( nLen )  /* convert Harbour path separator ';' to ',' */
      {
         if( pPaths[ nLen - 1 ] == ';' )
            pPaths[ nLen - 1 ] = ',';
         nLen--;
      }

      if( LetoSet( pConnection, 1000 + setId, pPaths ) == HB_SUCCESS )
      {
         nLen = strlen( pConnection->szBuffer );
         if( nLen > 4 )
         {
            HB_SIZE nPos;
            char *  pPath = pConnection->szBuffer + 4;

            for( nPos = 0; nPos < nLen; nPos++ )
            {
               if( pPath[ nPos ] == ',' )  /* transmitted pathsep --> Harbour */
                  pPath[ nPos ] = ';';
            }
            hb_retc( pPath );
         }
         else
            hb_retc( "" );
      }
      else
         hb_retc( ";" );  /* transmission failure */
      hb_xfree( pPaths );
   }
   else
      hb_retc( ";" );
}

static void LETO_SETCONNECTLOOKUP_impl( void );
HB_FUNC( LETO_SETCONNECTLOOKUP )
{
   leto_mtxLock();
   LETO_SETCONNECTLOOKUP_impl();
   leto_TraceFn( "leto_setconnectlookup" );
   leto_mtxUnlock();
}
static void LETO_SETCONNECTLOOKUP_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      hb_retl( pConnection->fTryOtherConn );
      if( HB_ISLOG( 1 ) )
         pConnection->fTryOtherConn = hb_parl( 1 );
      return;
   }

   hb_retl( HB_FALSE );
}

/* valid "//IP:port/" is needed, else no connection changed */
static void LETO_SETCURRENTCONNECTION_impl( void );
HB_FUNC( LETO_SETCURRENTCONNECTION )
{
   /* Without an address this only reads the calling thread's selection. */
   if( ! hb_parclen( 1 ) )
      leto_mtxLockCurrent();
   else
      leto_mtxLock();
   LETO_SETCURRENTCONNECTION_impl();
   leto_TraceFn( "leto_setcurrentconnection" );
   leto_mtxUnlock();
}
static void LETO_SETCURRENTCONNECTION_impl( void )
{
   LETOCONNECTION * pConnBefore = ( HB_ISLOG( 2 ) && hb_parl( 2 ) ) ? letoGetCurrConn() : NULL;
   LETOCONNECTION * pConnection = leto_getConnection( hb_parc( 1 ) );

   if( pConnection )
   {
      char szAddr[ 96 ];
      int  iLen;

      szAddr[ 0 ] = '/';
      szAddr[ 1 ] = '/';
      strcpy( szAddr + 2, pConnBefore ? pConnBefore->pAddr : pConnection->pAddr );
      iLen = strlen( szAddr );
      szAddr[ iLen++ ] = ':';
      iLen += ultostr( pConnBefore ? pConnBefore->iPort : pConnection->iPort, szAddr + iLen );
      szAddr[ iLen++ ] = '/';
      szAddr[ iLen ] = '\0';

      hb_retc( szAddr );
   }
   else
      hb_retc( "" );
}

/* simplified as Leto_SetCurrentConnection() without arguments does now the same */
HB_FUNC_TRANSLATE( LETO_GETCURRENTCONNECTION, LETO_SETCURRENTCONNECTION )

/* redirected to RDDINFO [ request in letostd.ch ]; pConnection->iLockTimeOut */
static void LETO_SETLOCKTIMEOUT_impl( void );
HB_FUNC( LETO_SETLOCKTIMEOUT )
{
   leto_mtxLock();
   LETO_SETLOCKTIMEOUT_impl();
   leto_TraceFn( "leto_setlocktimeout" );
   leto_mtxUnlock();
}
static void LETO_SETLOCKTIMEOUT_impl( void )
{
   PHB_DYNS pDo = hb_dynsymFind( "RDDINFO" );

   if( pDo )
   {
      hb_vmPushDynSym( pDo );
      hb_vmPushNil();
      hb_vmPushNumInt( RDDI_LOCKTIMEOUT );
      if( HB_ISNUM( 1 ) )
      {
         hb_vmPushNumInt( hb_parns( 1 ) );
         hb_vmDo( 2 );
      }
      else
         hb_vmDo( 1 );
   }
}

static void LETO_GETSERVERMODE_impl( void );
HB_FUNC( LETO_GETSERVERMODE )
{
   leto_mtxLockCurrent();
   LETO_GETSERVERMODE_impl();
   leto_TraceFn( "leto_getservermode" );
   leto_mtxUnlockArea();
}
static void LETO_GETSERVERMODE_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
      hb_retni( pCurrentConn->uiServerMode );
   else
      hb_retni( 0 );
}

static void LETO_GETCLIENTMODE_impl( void );
HB_FUNC( LETO_GETCLIENTMODE )
{
   leto_mtxLockCurrent();
   LETO_GETCLIENTMODE_impl();
   leto_TraceFn( "leto_getclientmode" );
   leto_mtxUnlockArea();
}
static void LETO_GETCLIENTMODE_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   char szMode[ HB_PATH_MAX ];
   int  iBit, iMT, iDualSock, iZipType;

#if ! defined( LETO_NO_THREAD )
   iDualSock = 1;
#else
   iDualSock = 0;
#endif
#if ! defined( LETO_NO_MT )
   iMT = 1;
#else
   iMT = 0;
#endif
#if defined( USE_LZ4 )
   #if defined( LZ4_DUMMY )
      iZipType = 2;
   #else
      iZipType = 1;
   #endif
#else
   iZipType = 0;
#endif

   iBit = sizeof( void * ) == 8 ? 64 : 32;
   eprintf( szMode, "%u-Bit; %s-thread; %s-socket; %s%scompression level %d in %s", iBit,
                    iMT ? "multi" : "single", iDualSock ? "dual" : "mono",
                    iZipType ? "LZ4" : "zLib", iZipType == 2 ? "-dummy-" : "-",
                    pCurrentConn ? pCurrentConn->iZipRecord : 0,
                    pCurrentConn && pCurrentConn->fZipCrypt ? "encrypted" : "plain" );
   hb_retc( szMode );
}

static void LETO_GETSERVERVERSION_impl( void );
HB_FUNC( LETO_GETSERVERVERSION )
{
   leto_mtxLockCurrent();
   LETO_GETSERVERVERSION_impl();
   leto_TraceFn( "leto_getserverversion" );
   leto_mtxUnlockArea();
}
static void LETO_GETSERVERVERSION_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
      hb_retc( ! ( HB_ISLOG( 1 ) && hb_parl( 1 ) ) ? LetoGetServerVer( pCurrentConn ) : pCurrentConn->szVerHarbour );
   else
      hb_retc( "" );
}

/* LETOF_CLIENTKIT() --> cKit, build id of the linked client library */
HB_FUNC( LETOF_CLIENTKIT )
{
   hb_retc( LETO_KIT_ID );
}

/* LETOF_SERVERKIT() --> cKit, build id of the connected server */
static void LETOF_SERVERKIT_impl( void );
HB_FUNC( LETOF_SERVERKIT )
{
   leto_mtxLockCurrent();
   LETOF_SERVERKIT_impl();
   leto_TraceFn( "letof_serverkit" );
   leto_mtxUnlockArea();
}
static void LETOF_SERVERKIT_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   hb_retc( pCurrentConn ? pCurrentConn->szKit : "" );
}

static void LETO_CPUCORES_impl( void );
HB_FUNC( LETO_CPUCORES )
{
   leto_mtxLock();
   LETO_CPUCORES_impl();
   leto_TraceFn( "leto_cpucores" );
   leto_mtxUnlock();
}
static void LETO_CPUCORES_impl( void )
{
   hb_retni( leto_CPUCores() );
}

static void LETO_CPULOAD_impl( void );
HB_FUNC( LETO_CPULOAD )
{
   leto_mtxLock();
   LETO_CPULOAD_impl();
   leto_TraceFn( "leto_cpuload" );
   leto_mtxUnlock();
}
static void LETO_CPULOAD_impl( void )
{
   hb_retni( leto_CPULoad() );
}

static void LETO_MILLISEC_impl( void );
HB_FUNC( LETO_MILLISEC )
{
   LETO_MILLISEC_impl();
   leto_TraceFn( "leto_millisec" );
   leto_mtxUnlock();
}
static void LETO_MILLISEC_impl( void )
{
   hb_retnll( leto_MilliSec() );
}

static const char * LetoFindCmdItem( const char * ptr )
{
   return ptr ? strchr( ptr, ';' ) : NULL;
}

static void LETO_MGGETINFO_impl( void );
HB_FUNC( LETO_MGGETINFO )
{
   leto_mtxLockCurrent();
   LETO_MGGETINFO_impl();
   leto_TraceFn( "leto_mggetinfo" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETINFO_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * ptr = LetoMgGetInfo( pCurrentConn );

      if( ptr != NULL )
      {
         PHB_ITEM pTmp;
         PHB_ITEM aInfo;

         if( *( ptr - 1 ) == '+' )
         {
            const char * ptr2;
            int          i, fields = 0;

            for( ptr2 = ptr; *ptr2; ptr2++ )
               if( *ptr2 == ';' )
                  fields++;

            aInfo = hb_itemArrayNew( fields );
            for( i = 1; i <= fields; i++ )
            {
               if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  break;

               pTmp = hb_itemPutCL( NULL, ptr, ptr2 - ptr );
               hb_itemArrayPut( aInfo, i, pTmp );
               hb_itemRelease( pTmp );
               ptr = ++ptr2;
            }

            hb_itemReturnRelease( aInfo );
         }
      }
   }
}

static void LETO_MGSYSINFO_impl( void );
HB_FUNC( LETO_MGSYSINFO )
{
   leto_mtxLockCurrent();
   LETO_MGSYSINFO_impl();
   leto_TraceFn( "leto_mgsysinfo" );
   leto_mtxUnlockArea();
}
static void LETO_MGSYSINFO_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * ptr = LetoMgSysInfo( pCurrentConn );

      if( ptr != NULL )
      {
         PHB_ITEM pTmp;
         PHB_ITEM aInfo;

         if( *( ptr - 1 ) == '+' )
         {
            const char * ptr2;
            int          i;

            aInfo = hb_itemArrayNew( 9 );
            for( i = 1; i <= 9; i++ )
            {
               if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  break;

               pTmp = hb_itemPutCL( NULL, ptr, ptr2 - ptr );
               hb_itemArrayPut( aInfo, i, pTmp );
               hb_itemRelease( pTmp );
               ptr = ++ptr2;
            }

            hb_itemReturnRelease( aInfo );
         }
      }
   }
}

static void LETO_MGGETUSERS_impl( void );
HB_FUNC( LETO_MGGETUSERS )
{
   leto_mtxLockCurrent();
   LETO_MGGETUSERS_impl();
   leto_TraceFn( "leto_mggetusers" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETUSERS_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * szTable;
      char         sBuffer[ HB_PATH_MAX ];
      const char * pcptr;
      const char * szList;

      if( hb_parclen( 1 ) )
         szTable = hb_parc( 1 );
      else if( HB_ISNUM( 1 ) )
      {
         eprintf( sBuffer, "%d", hb_parni( 1 ) );
         szTable = sBuffer;
      }
      else
         szTable = NULL;
      if( hb_parclen( 2 ) )
         szList = hb_parc( 2 );
      else
         szList = NULL;

      if( ( pcptr = LetoMgGetUsers( pCurrentConn, szTable, szList ) ) != NULL )
      {
         PHB_ITEM pArray, pArrayItm;

         if( *( pcptr - 1 ) == '+' )
         {
            const char * ptr = pcptr;
            const char * ptr2;
            int          iUsers, i, j;

            if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
               return;
            iUsers = atoi( ptr );
            ptr = ++ptr2;
            pArray = hb_itemArrayNew( iUsers );
            for( i = 1; i <= iUsers; i++ )
            {
               pArrayItm = hb_arrayGetItemPtr( pArray, i );
               hb_arrayNew( pArrayItm, 9 );
               for( j = 1; j <= 9; j++ )
               {
                  if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  {
                     hb_itemRelease( pArray );
                     return;
                  }
                  hb_itemPutCL( hb_arrayGetItemPtr( pArrayItm, j ), ptr, ptr2 - ptr );
                  ptr = ++ptr2;
               }
            }
            hb_itemReturnRelease( pArray );
         }
      }
   }
}

static void LETO_MGGETTABLES_impl( void );
HB_FUNC( LETO_MGGETTABLES )
{
   leto_mtxLockCurrent();
   LETO_MGGETTABLES_impl();
   leto_TraceFn( "leto_mggettables" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETTABLES_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * szUser;
      const char * szList;
      char         sBuffer[ HB_PATH_MAX ];
      const char * pcptr;

      if( hb_parclen( 1 ) )
         szUser = hb_parc( 1 );
      else if( HB_ISNUM( 1 ) )
      {
         eprintf( sBuffer, "%d", hb_parni( 1 ) );
         szUser = sBuffer;
      }
      else
         szUser = NULL;
      if( hb_parclen( 2 ) )
         szList = hb_parc( 2 );
      else
         szList = NULL;

      if( ( pcptr = LetoMgGetTables( pCurrentConn, szUser, szList ) ) != NULL )
      {
         PHB_ITEM pArray, pArrayItm;

         if( *( pcptr - 1 ) == '+' )
         {
            const char * ptr = pcptr;
            const char * ptr2;
            int          iTables, i, j;

            if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
               return;
            iTables = atoi( ptr );
            ptr = ++ptr2;
            pArray = hb_itemArrayNew( iTables );
            for( i = 1; i <= iTables; i++ )
            {
               pArrayItm = hb_arrayGetItemPtr( pArray, i );
               hb_arrayNew( pArrayItm, 7 );
               for( j = 1; j <= 7; j++ )
               {
                  if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  {
                     hb_itemRelease( pArray );
                     return;
                  }
                  if( j != 5 )
                     hb_itemPutCL( hb_arrayGetItemPtr( pArrayItm, j ), ptr, ptr2 - ptr );
                  else
                     hb_itemPutL( hb_arrayGetItemPtr( pArrayItm, j ), ( *ptr == 'T' ) ? HB_TRUE : HB_FALSE );
                  ptr = ++ptr2;
               }
            }
            hb_itemReturnRelease( pArray );
         }
      }
   }
}

static void LETO_MGGETINDEX_impl( void );
HB_FUNC( LETO_MGGETINDEX )
{
   leto_mtxLockCurrent();
   LETO_MGGETINDEX_impl();
   leto_TraceFn( "leto_mggetindex" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETINDEX_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * szUser;
      const char * szTable;
      const char * szList;
      char         sBuffer[ HB_PATH_MAX ];
      const char * pcptr;

      if( hb_parclen( 1 ) )
         szUser = hb_parc( 1 );
      else if( HB_ISNUM( 1 ) )
      {
         eprintf( sBuffer, "%d", hb_parni( 1 ) );
         szUser = sBuffer;
      }
      else
         szUser = NULL;

      if( hb_parclen( 2 ) )
         szTable = hb_parc( 2 );
      else
         szTable = NULL;

      if( hb_parclen( 3 ) )
         szList = hb_parc( 3 );
      else
         szList = NULL;

      if( ( pcptr = LetoMgGetIndex( pCurrentConn, szUser, szTable, szList ) ) != NULL )
      {
         PHB_ITEM pArray, pArrayItm;

         if( *( pcptr - 1 ) == '+' )
         {
            const char * ptr = pcptr;
            const char * ptr2;
            int          iIndex, i, j;

            if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
               return;
            iIndex = atoi( ptr );
            ptr = ++ptr2;
            pArray = hb_itemArrayNew( iIndex );
            for( i = 1; i <= iIndex; i++ )
            {
               pArrayItm = hb_arrayGetItemPtr( pArray, i );
               hb_arrayNew( pArrayItm, 4 );
               for( j = 1; j <= 4; j++ )
               {
                  if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  {
                     hb_itemRelease( pArray );
                     return;
                  }
                  hb_itemPutCL( hb_arrayGetItemPtr( pArrayItm, j ), ptr, ptr2 - ptr );
                  ptr = ++ptr2;
               }
            }
            hb_itemReturnRelease( pArray );
         }
      }
   }
}

static void LETO_MGGETLOCKS_impl( void );
HB_FUNC( LETO_MGGETLOCKS )
{
   leto_mtxLockCurrent();
   LETO_MGGETLOCKS_impl();
   leto_TraceFn( "leto_mggetlocks" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETLOCKS_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * szUser;
      const char * szTable;
      const char * szList;
      char         sBuffer[ HB_PATH_MAX ];
      const char * pcptr;

      if( hb_parclen( 1 ) )
         szUser = hb_parc( 1 );
      else if( HB_ISNUM( 1 ) )
      {
         eprintf( sBuffer, "%d", hb_parni( 1 ) );
         szUser = sBuffer;
      }
      else
         szUser = NULL;
      if( hb_parclen( 2 ) )
         szTable = hb_parc( 2 );
      else
         szTable = NULL;
      if( hb_parclen( 3 ) )
         szList = hb_parc( 3 );
      else
         szList = NULL;

      if( ( pcptr = LetoMgGetLocks( pCurrentConn, szUser, szTable, szList ) ) != NULL )
      {
         PHB_ITEM pArray, pArrayItm;

         if( *( pcptr - 1 ) == '+' )
         {
            const char * ptr = pcptr;
            const char * ptr2;
            int          iCount, i, j;

            if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
               return;
            iCount = atoi( ptr );
            ptr = ++ptr2;
            pArray = hb_itemArrayNew( iCount );
            for( i = 1; i <= iCount; i++ )
            {
               pArrayItm = hb_arrayGetItemPtr( pArray, i );
               hb_arrayNew( pArrayItm, 2 );
               for( j = 1; j <= 2; j++ )
               {
                  if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )
                  {
                     hb_itemRelease( pArray );
                     return;
                  }
                  hb_itemPutCL( hb_arrayGetItemPtr( pArrayItm, j ), ptr, ptr2 - ptr );
                  ptr = ++ptr2;
               }
            }
            hb_itemReturnRelease( pArray );
         }
      }
   }
}

static void LETO_MGLOG_impl( void );
HB_FUNC( LETO_MGLOG )
{
   leto_mtxLockCurrent();
   LETO_MGLOG_impl();
   leto_TraceFn( "leto_mglog" );
   leto_mtxUnlockArea();
}
static void LETO_MGLOG_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      char     szData[ 32 ];
      int      iConnection = pCurrentConn->iConnection;
      HB_ULONG ulLen;
      HB_BOOL  fErase = hb_parl( 3 );

      if( HB_ISNUM( 1 ) && hb_parni( 1 ) >= -1 )
         iConnection = hb_parni( 1 );
      if( iConnection < 0 )
         fErase = HB_FALSE;
      ulLen = eprintf( szData, "%c;07;%d;%d;%c;",
                               LETOCMD_mgmt, iConnection, HB_ISNUM( 2 ) ? hb_parni( 2 ) : 0, fErase ? 'T' : 'F' );
      ulLen = ( HB_ULONG ) leto_DataSendRecv( pCurrentConn, szData, ulLen );
      if( ulLen )
      {
         char * ptr = pCurrentConn->szBuffer;

         if( *ptr == '+' )
         {
            hb_retclen( ++ptr, ulLen - 1 );
            return;
         }
      }
   }

   hb_retc_null();
}

static void LETO_MGID_impl( void );
HB_FUNC( LETO_MGID )
{
   leto_mtxLockCurrent();
   LETO_MGID_impl();
   leto_TraceFn( "leto_mgid" );
   leto_mtxUnlockArea();
}
static void LETO_MGID_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   int iRet = -1;

   if( pConnection )
      iRet = Leto_MgID( pConnection, HB_ISLOG( 1 ) && ! hb_parl( 1 ) ? HB_FALSE : HB_TRUE );

   hb_retni( iRet );
}

static void LETO_MGKILL_impl( void );
HB_FUNC( LETO_MGKILL )
{
   leto_mtxLockCurrent();
   LETO_MGKILL_impl();
   leto_TraceFn( "leto_mgkill" );
   leto_mtxUnlockArea();
}
static void LETO_MGKILL_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   int iRet = -2;

   if( pCurrentConn && ( HB_ISCHAR( 1 ) || HB_ISNUM( 1 ) ) )
   {
      const char * szUserId = NULL;
      char         sBuffer[ 21 ];

      if( hb_parclen( 1 ) > 0 )
         szUserId = hb_parc( 1 );
      else if( HB_ISNUM( 1 ) )
      {
         eprintf( sBuffer, "%d", hb_parni( 1 ) );
         szUserId = sBuffer;
      }
      if( szUserId )
         iRet = LetoMgKillUser( pCurrentConn, szUserId );
   }

   hb_retni( iRet );
}

static void LETO_MGGETTIME_impl( void );
HB_FUNC( LETO_MGGETTIME )
{
   leto_mtxLockCurrent();
   LETO_MGGETTIME_impl();
   leto_TraceFn( "leto_mggettime" );
   leto_mtxUnlockArea();
}
static void LETO_MGGETTIME_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      const char * ptr = LetoMgGetTime( pCurrentConn );
      const char * ptrEnd;

      if( ptr && *( ptr - 1 ) == '+' )
      {
         PHB_ITEM pTmp = NULL;
         PHB_ITEM aInfo = hb_itemArrayNew( 3 );
         HB_ULONG ulDate;
         int      i, iOvf;

         for( i = 1; i <= 3; i++ )
         {
            ptrEnd = strchr( ptr, ';' );
            if( ! ptrEnd )
               break;
            pTmp = hb_itemPutCL( pTmp, ptr, ptrEnd - ptr );
            ptr = ptrEnd + 1;
            if( i == 1 )
            {
               ulDate = ( HB_ULONG ) hb_strValInt( hb_itemGetCPtr( pTmp ), &iOvf );
               pTmp = hb_itemPutDL( pTmp, ulDate );
            }
            else
               pTmp = hb_itemPutND( pTmp, hb_strVal( hb_itemGetCPtr( pTmp ), 10 ) );
            hb_itemArrayPut( aInfo, i, pTmp );
         }

         hb_itemRelease( pTmp );
         hb_itemReturnRelease( aInfo );
      }
   }
}

static void LETO_PING_impl( void );
HB_FUNC( LETO_PING )
{
   if( hb_parclen( 1 ) )
      leto_mtxLock();
   else
      leto_mtxLockCurrent();
   LETO_PING_impl();
   leto_TraceFn( "leto_ping" );
   leto_mtxUnlockArea();
}
static void LETO_PING_impl( void )
{
   LETOCONNECTION * pConnection = leto_getConnection( hb_parc( 1 ) );

   if( ! pConnection )
      pConnection = letoGetCurrConn();
   if( pConnection )
      hb_retl( LetoPing( pConnection ) );
   else
      hb_retl( HB_FALSE );
}

static void LETO_USERADD_impl( void );
HB_FUNC( LETO_USERADD )
{
   leto_mtxLockCurrent();
   LETO_USERADD_impl();
   leto_TraceFn( "leto_useradd" );
   leto_mtxUnlockArea();
}
static void LETO_USERADD_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   char             szData[ 128 ];
   char             szPass[ 96 ];
   const char *     szAccess = ( HB_ISCHAR( 3 ) ) ? hb_parc( 3 ) : "";
   HB_ULONG         ulLen = hb_parclen( 2 );

   if( pConnection )
   {
      if( hb_parclen( 1 ) && hb_parclen( 1 ) <= 16 && HB_ISCHAR( 2 ) && ulLen <= 32 && strlen( szAccess ) <= 3 )
      {
         if( ulLen )
         {
            if( ulLen > LETO_MAX_KEYLENGTH )
               ulLen = LETO_MAX_KEYLENGTH;

            if( pConnection->pTls )
               leto_byte2hexchar( hb_parc( 2 ), ( int ) ulLen, szPass );
            else
            {
               char * szKey = leto_localKey( pConnection->cDopcode, LETO_DOPCODE_LEN );
               leto_encrypt( hb_parc( 2 ), ulLen, szData, &ulLen, szKey, HB_FALSE );
               leto_byte2hexchar( szData, ( int ) ulLen, szPass );
               if( szKey )
                  hb_xfree( szKey );
            }
            szPass[ ulLen * 2 ] = '\0';
         }
         else
            szPass[ 0 ] = '\0';
         /* removed upper conversion -- as only for adding ? */
         /* hb_strUpper( ( char * ) szAccess, strlen( szAccess ) ); */

         hb_snprintf( szData, 128, "%c;uadd;%s;%s;%s;", LETOCMD_admin, hb_parc( 1 ), szPass, szAccess );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
            return;
         }
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_USERDELETE_impl( void );
HB_FUNC( LETO_USERDELETE )
{
   leto_mtxLockCurrent();
   LETO_USERDELETE_impl();
   leto_TraceFn( "leto_userdelete" );
   leto_mtxUnlockArea();
}
static void LETO_USERDELETE_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   char szData[ 96 ];

   if( pConnection )
   {
      if( hb_parclen( 1 ) && hb_parclen( 1 ) <= 16 )
      {
         hb_snprintf( szData, 96, "%c;udel;%s;", LETOCMD_admin, hb_parc( 1 ) );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
            return;
         }
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_USERPASSWD_impl( void );
HB_FUNC( LETO_USERPASSWD )
{
   leto_mtxLock();
   LETO_USERPASSWD_impl();
   leto_TraceFn( "leto_userpasswd" );
   leto_mtxUnlock();
}
static void LETO_USERPASSWD_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   char     szData[ 128 ];
   char     szPass[ 96 ];
   HB_ULONG ulLen = hb_parclen( 2 );

   if( pConnection )
   {
      if( hb_parclen( 1 ) && hb_parclen( 1 ) <= 16 && HB_ISCHAR( 2 ) && ulLen <= 32 )
      {
         if( ulLen )
         {
            if( ulLen > LETO_MAX_KEYLENGTH )
               ulLen = LETO_MAX_KEYLENGTH;

            if( pConnection->pTls )
               leto_byte2hexchar( hb_parc( 2 ), ( int ) ulLen, szPass );
            else
            {
               char * szKey = leto_localKey( pConnection->cDopcode, LETO_DOPCODE_LEN );
               leto_encrypt( hb_parc( 2 ), ulLen, szData, &ulLen, szKey, HB_FALSE );
               leto_byte2hexchar( szData, ( int ) ulLen, szPass );
               if( szKey )
                  hb_xfree( szKey );
            }
            szPass[ ulLen * 2 ] = '\0';
         }
         else
            szPass[ 0 ] = '\0';

         hb_snprintf( szData, 128, "%c;upsw;%s;%s;", LETOCMD_admin, hb_parc( 1 ), szPass );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            HB_BOOL fOk = *( leto_firstchar( pConnection ) ) == '+';

            if( fOk )
               leto_LoginChanged( pConnection, hb_parc( 1 ), hb_parc( 2 ) );
            hb_retl( fOk );
            return;
         }
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_USERRIGHTS_impl( void );
HB_FUNC( LETO_USERRIGHTS )
{
   leto_mtxLockCurrent();
   LETO_USERRIGHTS_impl();
   leto_TraceFn( "leto_userrights" );
   leto_mtxUnlockArea();
}
static void LETO_USERRIGHTS_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   char szData[ 96 ];

   if( pConnection )
   {
      if( hb_parclen( 1 ) && hb_parclen( 1 ) <= 16 && HB_ISCHAR( 2 ) && hb_parclen( 2 ) <= 3 )
      {
         hb_snprintf( szData, 96, "%c;uacc;%s;%s;", LETOCMD_admin, hb_parc( 1 ), hb_parc( 2 ) );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
            return;
         }
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_USERFLUSH_impl( void );
HB_FUNC( LETO_USERFLUSH )
{
   leto_mtxLockCurrent();
   LETO_USERFLUSH_impl();
   leto_TraceFn( "leto_userflush" );
   leto_mtxUnlockArea();
}
static void LETO_USERFLUSH_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   char szData[ 24 ];

   if( pConnection )
   {
      hb_snprintf( szData, 24, "%c;flush;", LETOCMD_admin );
      if( leto_DataSendRecv( pConnection, szData, 0 ) )
      {
         hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
         return;
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_USERGETRIGHTS_impl( void );
HB_FUNC( LETO_USERGETRIGHTS )
{
   leto_mtxLockCurrent();
   LETO_USERGETRIGHTS_impl();
   leto_TraceFn( "leto_usergetrights" );
   leto_mtxUnlockArea();
}
static void LETO_USERGETRIGHTS_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
      hb_retclen( pCurrentConn->szAccess, 3 );
   else
      hb_retc_null();
}

static void LETO_LOCKCONN_impl( void );
HB_FUNC( LETO_LOCKCONN )
{
   leto_mtxLockCurrent();
   LETO_LOCKCONN_impl();
   leto_TraceFn( "leto_lockconn" );
   leto_mtxUnlockArea();
}
static void LETO_LOCKCONN_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      char szData[ 24 ];

      hb_snprintf( szData, 24, "%c;lockc;%c;", LETOCMD_admin,
                   HB_ISLOG( 1 ) ? ( hb_parl( 1 ) ? 'T' : 'F' ) : '?' );
      if( leto_DataSendRecv( pConnection, szData, 0 ) )
      {
         hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
         return;
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_LOCKLOCK_impl( void );
HB_FUNC( LETO_LOCKLOCK )
{
   leto_mtxLockCurrent();
   LETO_LOCKLOCK_impl();
   leto_TraceFn( "leto_locklock" );
   leto_mtxUnlockArea();
}
static void LETO_LOCKLOCK_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      HB_USHORT uiSecs = HB_ISNUM( 2 ) ?  ( HB_USHORT ) HB_MAX( 0, hb_parni( 2 ) ) : 30;
      HB_USHORT uiWait = HB_ISNUM( 3 ) ?  ( HB_USHORT ) HB_MAX( 0, hb_parni( 3 ) ) : 15;
      char      szData[ 36 ];

      uiWait = HB_MIN( 99, uiWait );
      uiWait = HB_MIN( HB_MAX( 0, uiSecs - 5 ), uiWait );
      hb_snprintf( szData, 36, "%c;lockl;%c;%d;%d;", LETOCMD_admin,
                   HB_ISLOG( 1 ) ? ( hb_parl( 1 ) ? 'T' : 'F' ) : '?', uiSecs, uiWait );
      if( leto_DataSendRecv( pConnection, szData, 0 ) )
      {
         hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
         return;
      }
   }

   hb_retl( HB_FALSE );
}

static void LETO_LOGTOGGLE_impl( void );
HB_FUNC( LETO_LOGTOGGLE )
{
   leto_mtxLockCurrent();
   LETO_LOGTOGGLE_impl();
   leto_TraceFn( "leto_logtoggle" );
   leto_mtxUnlockArea();
}
static void LETO_LOGTOGGLE_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      char szData[ 36 ];

      hb_snprintf( szData, 36, "%c;action;%c;", LETOCMD_admin, 'X' );
      if( leto_DataSendRecv( pConnection, szData, 0 ) )
      {
         hb_retl( *( leto_firstchar( pConnection ) ) == '+' );
         return;
      }
   }

   hb_retl( HB_FALSE );
}

/* best done as solely user with a locked server -- szActions letters: +*ARMCDIOST */
static void LETO_LOGREPLAY_impl( void );
HB_FUNC( LETO_LOGREPLAY )
{
   leto_mtxLock();
   LETO_LOGREPLAY_impl();
   leto_TraceFn( "leto_logreplay" );
   leto_mtxUnlock();
}
static void LETO_LOGREPLAY_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      char         szData[ HB_PATH_MAX * 2 ];
      const char * szFile = hb_parclen( 1 ) ? hb_parc( 1 ) : "";
      const char * szActions = ( hb_parclen( 2 ) && hb_parclen( 2 ) <= 10 ) ? hb_parc( 2 ) : "";
      HB_ULONG     ulUp = ( HB_ISNUM( 3 ) && hb_parnl( 3 ) > 0 ) ? ( HB_ULONG ) hb_parnl( 3 ) : 0;
      HB_ULONG     ulTo = ( HB_ISNUM( 4 ) && hb_parnl( 4 ) > 0 ) ? ( HB_ULONG ) hb_parnl( 4 ) : 0;
      int          iEx = ( HB_ISNUM( 5 ) && hb_parni( 5 ) > 0 ) ? hb_parni( 5 ) : -1;

      hb_rddCloseAll();
      hb_snprintf( szData, sizeof( szData ), "%c;replay;%s;%s;%lu;%lu;%d;", LETOCMD_admin, szFile, szActions, ulUp, ulTo, iEx );
      if( leto_DataSendRecv( pConnection, szData, 0 ) )
      {
         hb_retnd( atof( pConnection->szBuffer ) );
         return;
      }
   }

   hb_retni( -1 );
}

static void LETO_LOGREQUEST_impl( void );
HB_FUNC( LETO_LOGREQUEST )
{
   leto_mtxLockCurrent();
   LETO_LOGREQUEST_impl();
   leto_TraceFn( "leto_logrequest" );
   leto_mtxUnlockArea();
}
static void LETO_LOGREQUEST_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   {
      char szData[ 36 ];

      if( ! HB_ISLOG( 3 ) )
      {
         HB_LONG lOffset = HB_ISNUM( 1 ) ? HB_MAX( -1, hb_parni( 1 ) ) : -1;
         HB_BOOL bToggle = hb_parldef( 2, 0 );

         if( lOffset > 0 )
            lOffset = 0;
         hb_snprintf( szData, 36, "%c;action;%c;%ld;", LETOCMD_admin,  bToggle ? 'T' : 'R', lOffset );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            if( ! memcmp( pConnection->szBuffer, "+T;", 3 ) )
            {
               unsigned long ulLen;
               const char * ptr = leto_DecryptText( pConnection, &ulLen, pConnection->szBuffer + 3 );

               if( ulLen )
               {
                  hb_retclen( ptr, ulLen );
                  return;
               }
            }
         }
      }
      else
      {
         HB_BOOL fAudit = hb_parl( 3 );
         HB_ULONG ulLen;

         hb_snprintf( szData, 36, "%c;action;%c;%c;", LETOCMD_admin, 'A', fAudit ? 'T' : 'F' );
         ulLen = leto_DataSendRecv( pConnection, szData, 0 );
         if( ulLen )
         {
            if( fAudit )
            {
               hb_retl( *pConnection->szBuffer == '+' );
               return;
            }
            else if( *pConnection->szBuffer == '+' )
            {
               hb_retclen( pConnection->szBuffer + 1, ulLen - 1 );
               return;
            }
         }
      }
   }

   hb_retc_null();
}

static void LETO_STRTOHEX_impl( void );
HB_FUNC( LETO_STRTOHEX )
{
   LETO_STRTOHEX_impl();
   leto_TraceFn( "leto_strtohex" );
   leto_mtxUnlock();
}
static void LETO_STRTOHEX_impl( void )
{
   const char * ptri = hb_parc( 1 );
   int          iLen = hb_parclen( 1 );

   if( iLen > 0 )
   {
      char * ptro = ( char * ) hb_xgrabz( iLen * 2 + 1 );

      leto_byte2hexchar( ptri, iLen, ptro );
      hb_retc_buffer( ptro );
   }
   else
      hb_retc_null();
}

static void LETO_HEXTOSTR_impl( void );
HB_FUNC( LETO_HEXTOSTR )
{
   LETO_HEXTOSTR_impl();
   leto_TraceFn( "leto_hextostr" );
   leto_mtxUnlock();
}
static void LETO_HEXTOSTR_impl( void )
{
   const char * ptri = hb_parc( 1 );
   int          iLen = hb_parclen( 1 );

   if( iLen > 1 && iLen % 2 == 0 )
   {
      char * ptro = ( char * ) hb_xgrabz( iLen / 2 + 1 );

      leto_hexchar2byte( ptri, iLen, ptro );
      hb_retc_buffer( ptro );
   }
   else
      hb_retc_null();
}

static void LETO_ENCRYPT_impl( void );
HB_FUNC( LETO_ENCRYPT )
{
   leto_mtxLockCurrent();
   LETO_ENCRYPT_impl();
   leto_TraceFn( "leto_encrypt" );
   leto_mtxUnlockArea();
}
static void LETO_ENCRYPT_impl( void )
{
   const char * psSrc = hb_parc( 1 );
   HB_ULONG     ulLen = hb_parclen( 1 );
   char *       psRet = ( char * ) hb_xgrabz( ulLen + 9 );
   char *       szKey = NULL;
   HB_BOOL      fGlobal = hb_parclen( 2 ) ? HB_TRUE : HB_FALSE;

   if( ! fGlobal )
   {
      LETOCONNECTION * pCurrentConn = letoGetCurrConn();

      if( pCurrentConn )
         szKey = leto_localKey( pCurrentConn->cDopcode, LETO_DOPCODE_LEN );
   }
   else
      szKey = hb_strdup( hb_parc( 2 ) );

   if( fGlobal )
      leto_cryptReset( HB_TRUE );
   if( szKey )
   {
      leto_encrypt( psSrc, ulLen, psRet, &ulLen, szKey, fGlobal );
      hb_retclen_buffer( psRet, ( HB_SIZE ) ulLen );
      hb_xfree( szKey );
   }
   else
   {
      hb_xfree( psRet );
      hb_retc( "" );
   }

   if( fGlobal )
      leto_cryptReset( HB_TRUE );
}

static void LETO_DECRYPT_impl( void );
HB_FUNC( LETO_DECRYPT )
{
   leto_mtxLockCurrent();
   LETO_DECRYPT_impl();
   leto_TraceFn( "leto_decrypt" );
   leto_mtxUnlockArea();
}
static void LETO_DECRYPT_impl( void )
{
   const char * psSrc = hb_parc( 1 );
   HB_ULONG     ulLen = hb_parclen( 1 );
   char *       psRet = ( char * ) hb_xgrabz( ulLen + 1 );
   char *       szKey = NULL;
   HB_BOOL      fGlobal = hb_parclen( 2 ) ? HB_TRUE : HB_FALSE;

   if( ! fGlobal )
   {
      LETOCONNECTION * pCurrentConn = letoGetCurrConn();

      if( pCurrentConn )
         szKey = leto_localKey( pCurrentConn->cDopcode, LETO_DOPCODE_LEN );
   }
   else
      szKey = hb_strdup( hb_parc( 2 ) );

   if( fGlobal )
      leto_cryptReset( HB_TRUE );
   if( szKey )
   {
      leto_decrypt( psSrc, ulLen, psRet, &ulLen, szKey, fGlobal );
      hb_retclen_buffer( psRet, ( HB_SIZE ) ulLen );
      hb_xfree( szKey );
   }
   else
   {
      hb_xfree( psRet );
      hb_retc( "null" );
   }

   if( fGlobal )
      leto_cryptReset( HB_TRUE );
}

static void LETO_HASH_impl( void );
HB_FUNC( LETO_HASH )
{
   LETO_HASH_impl();
   leto_TraceFn( "leto_hash" );
   leto_mtxUnlock();
}
static void LETO_HASH_impl( void )
{
   if( hb_parclen( 1 ) )
   {
      const char * szKey = hb_parc( 1 );
      HB_U32 uRet = leto_hash( szKey, hb_parclen( 1 ) );

      if( HB_ISLOG( 2 ) && hb_parl( 2 ) )
         hb_retc( szKey );
      else
         hb_retni( uRet );
   }
   else
      hb_retni( 0 );
}

static void LETO_CRYPTRESET_impl( void );
HB_FUNC( LETO_CRYPTRESET )
{
   leto_mtxLockCurrent();
   LETO_CRYPTRESET_impl();
   leto_TraceFn( "leto_cryptreset" );
   leto_mtxUnlockArea();
}
static void LETO_CRYPTRESET_impl( void )
{
   leto_cryptReset( HB_TRUE );
}

static void LETO_TOGGLEZIP_impl( void );
LETOSPLIT_LETO_TOGGLEZIP
{
   leto_mtxLock();
   LETO_TOGGLEZIP_impl();
   leto_TraceFn( "leto_togglezip" );
   leto_mtxUnlock();
}
static void LETO_TOGGLEZIP_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   /* disabled user-side changes if server demanded encryption */
   if( pConnection && ! pConnection->fCryptTraf && HB_ISNUM( 1 ) )
   {
#ifdef LZ4_DUMMY
      hb_retni( LetoToggleZip( pConnection, -1, NULL ) );
#else
      hb_retni( LetoToggleZip( pConnection, hb_parni( 1 ), hb_parc( 2 ) ) );
#endif

#ifndef LZ4_DUMMY
      if( hb_parclen( 2 ) )
      {
         char *   pDst;
         HB_SIZE nDstLen;

         hb_itemGetWriteCL( hb_param( 2, HB_IT_STRING ), &pDst, &nDstLen );
         memset( pDst, 0, nDstLen );
      }
#endif

   }
   else if( pConnection )
      hb_retni( pConnection->iZipRecord );
   else
      hb_retni( -2 );
}

static char Leto_VarSet( LETOCONNECTION * pCurrentConn, const char * szGroup, const char * szVar, PHB_ITEM pValue, HB_USHORT uiFlags, char ** pRetValue, HB_UINT * uiRes )
{
   char     cType;
   HB_ULONG ulLen;
   PHB_ITEM pVarItem;
   char     szValue[ HB_PATH_MAX ];

   *szValue = '\0';
   if( HB_IS_LOGICAL( pValue ) )
   {
      cType = LETOVAR_LOG;
      if( hb_itemGetL( pValue ) )
      {
         pVarItem = hb_itemPutL( NULL, HB_TRUE );
         *szValue = '1';
      }
      else
      {
         pVarItem = hb_itemPutL( NULL, HB_FALSE );
         *szValue = '0';
      }
      *( szValue + 1 ) = '\0';
      ulLen = 1;
   }
   else if( HB_IS_NUMERIC( pValue ) )
   {
      cType = LETOVAR_NUM;
      if( HB_IS_INTEGER( pValue ) || HB_IS_LONG( pValue ) )
      {
         pVarItem = hb_itemPutNL( NULL, hb_itemGetNL( pValue ) );
         sprintf( szValue, "%ld", hb_itemGetNL( pValue ) );
      }
      else
      {
         int iDec;

         pVarItem = hb_itemNew( NULL );
         hb_itemCopy( pVarItem, pValue );
         hb_itemGetNDDec( pVarItem, &iDec );
         sprintf( szValue, "%.*f", iDec, hb_itemGetND( pValue ) );
      }
      ulLen = strlen( szValue );
   }
   else if( HB_IS_STRING( pValue ) )
   {
      cType = LETOVAR_STR;
      ulLen = hb_itemGetCLen( pValue );
      pVarItem = hb_itemPutCL( NULL, hb_itemGetCPtr( pValue), ulLen );
   }
   else if( HB_IS_ARRAY( pValue ) )
   {
      HB_SIZE nSize = 0;
      char *  pArr = hb_itemSerialize( pValue, HB_SERIALIZE_NUMSIZE, &nSize );  //  | HB_SERIALIZE_COMPRESS

      cType = LETOVAR_ARR;
      ulLen = ( HB_ULONG ) nSize;
      pVarItem = hb_itemClone( pValue );
      *uiRes = LetoVarSet( pCurrentConn, szGroup, szVar, cType, pArr, ( HB_ULONG ) nSize, uiFlags, NULL );
      if( pArr )
         hb_xfree( pArr );
   }
   else if( HB_IS_DATE( pValue ) )
   {
      cType = LETOVAR_DAT;
      hb_itemGetDS( pValue, szValue );
      ulLen = strlen( szValue );  /* 8 */
      pVarItem = hb_itemPutDS( NULL, hb_itemGetCPtr( pValue) );
   }
   else
   {
      cType = '\0';
      ulLen = 0;
      pVarItem = NULL;
      *uiRes = 0;
   }

   if( cType && cType != LETOVAR_ARR )
      *uiRes = LetoVarSet( pCurrentConn, szGroup, szVar, cType,
                          cType == LETOVAR_STR ? hb_itemGetCPtr( pValue ) : szValue, ulLen,
                          uiFlags, pRetValue && cType < LETOVAR_STR ? pRetValue : NULL );
   if( *uiRes )  /* sucessful set */
      leto_SetVarCache( pVarItem );
   else
   {
      hb_itemRelease( pVarItem );
      cType = '\0';
   }

   return cType;
}

/*
 * LETO_VARSET( cGroupName, cVarName, xValue[, nFlags[, @xRetValue]] ) --> lSuccess
 */
static void LETO_VARSET_impl( void );
HB_FUNC( LETO_VARSET )
{
   leto_mtxLockCurrent();
   LETO_VARSET_impl();
   leto_TraceFn( "leto_varset" );
   leto_mtxUnlockArea();
}
static void LETO_VARSET_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   unsigned int     uiRes = 0;

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) && hb_parclen( 2 ) && hb_param( 3, LETOVAR_TYPES ) )
      {
         HB_USHORT uiFlags = ( ! HB_ISNUM( 4 ) ) ? 0 : ( HB_USHORT ) hb_parni( 4 );
         HB_BOOL   fPrev = HB_ISBYREF( 5 );
         char *    pRetValue = NULL;
         char      cType = '\0';

         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( hb_parc( 2 ), ';' ) )  /* illegal char in name */
            cType = Leto_VarSet( pCurrentConn, hb_parc( 1 ), hb_parc( 2 ), hb_param( 3, LETOVAR_TYPES ), uiFlags,
                                 fPrev ? &pRetValue : NULL, &uiRes );
         if( fPrev && uiRes > 3 && pRetValue && cType && cType < LETOVAR_STR )
         {
            char * ptr = pRetValue;

            cType = *ptr;
            ptr += 2;
            if( cType == LETOVAR_LOG )
               hb_storl( *ptr == '1', 5 );
            else if( cType == LETOVAR_NUM )
            {
               char * pDec = strchr( ptr, '.' );

               if( pDec )
               {
                  PHB_ITEM pItem = hb_stackItemFromBase( 5 );

                  hb_itemPutNDLen( hb_itemUnRef( pItem ), atof( ptr ), uiRes - 3, uiRes - 3 - ( pDec - ptr + 1 ) );
               }
               else
                 hb_stornl( atol( ptr ), 5 );
            }
         }
      }
   }

   hb_retl( uiRes );
}

static PHB_ITEM Leto_VarGet( LETOCONNECTION * pCurrentConn, const char * szGroup, const char * szVar )
{
   unsigned long ulLen = 0;
   const char * pData;
   PHB_ITEM     pValue = NULL;

   if( ( pData = LetoVarGet( pCurrentConn, szGroup, szVar, &ulLen ) ) != NULL )
   {
      switch( *pData )
      {
         case LETOVAR_LOG:
            pValue = hb_itemPutL( pValue, *( pData + 2 ) == '1' );
            break;

         case LETOVAR_NUM:
         {
            const char * ptr = strchr( pData + 2, '.' );

            if( ptr )
            {
               int iLen = strlen( pData + 2 );

               pValue = hb_itemPutNDLen( pValue, atof( pData + 2 ), iLen,
                                         iLen - ( int ) ( ptr - ( pData + 2 ) ) - 1 );
            }
            else
               pValue = hb_itemPutNL( pValue, atol( pData + 2 ) );
            break;
         }

         case LETOVAR_STR:
            pValue = hb_itemPutCL( pValue, pData + 2, ulLen );
            break;

         case LETOVAR_ARR:
         {
            HB_SIZE nSize = ( HB_SIZE ) ulLen;

            pData += 2;
            pValue = hb_itemDeserialize( &pData, &nSize );
            break;
         }

         case LETOVAR_DAT:
            pValue = hb_itemPutDS( pValue, pData + 2 );
            break;
      }
   }

   return pValue;
}

/*
 * LETO_VARGET( cGroupName, cVarName ) --> xValue
 */
static void LETO_VARGET_impl( void );
HB_FUNC( LETO_VARGET )
{
   leto_mtxLockCurrent();
   LETO_VARGET_impl();
   leto_TraceFn( "leto_varget" );
   leto_mtxUnlockArea();
}
static void LETO_VARGET_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   PHB_ITEM pValue = NULL;

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) && hb_parclen( 2 )  )
      {
         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( hb_parc( 2 ), ';' ) )  /* illegal char in name */
            pValue = Leto_VarGet( pCurrentConn, hb_parc( 1 ), hb_parc( 2 ) );
      }
   }

   if( pValue )
      hb_itemReturnRelease( pValue );
   else
      hb_ret();
}

#ifndef LETO_NO_MT

/* retrieves THREAD LOCAL last leto_Var[Set|Inc|Dec] *value* */
static void LETO_VARGETCACHED_impl( void );
HB_FUNC( LETO_VARGETCACHED )
{
   leto_mtxLockCurrent();
   LETO_VARGETCACHED_impl();
   leto_TraceFn( "leto_vargetcached" );
   leto_mtxUnlockArea();
}
static void LETO_VARGETCACHED_impl( void )
{
   /* hb_itemReturn( leto_GetVarCached() ); */
   hb_itemReturn( *( PHB_ITEM * ) hb_stackGetTSD( &s_TSDitem ) );   /* do not ! release */
}
#else

static void LETO_VARGETCACHED_impl( void );
HB_FUNC( LETO_VARGETCACHED )
{
   leto_mtxLockCurrent();
   LETO_VARGETCACHED_impl();
   leto_TraceFn( "leto_vargetcached" );
   leto_mtxUnlockArea();
}
static void LETO_VARGETCACHED_impl( void )
{
   hb_itemReturn( s_TSDitem );   /* do not ! release */
}

#endif

static void LETO_VARGETSAVE_impl( void );
HB_FUNC( LETO_VARGETSAVE )
{
   leto_mtxLockCurrent();
   LETO_VARGETSAVE_impl();
   leto_TraceFn( "leto_vargetsave" );
   leto_mtxUnlockArea();
}
static void LETO_VARGETSAVE_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   PHB_ITEM pValue = NULL;

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) && hb_parclen( 2 )  )
      {
         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( hb_parc( 2 ), ';' ) )  /* illegal char in name */
            pValue = Leto_VarGet( pCurrentConn, hb_parc( 1 ), hb_parc( 2 ) );
      }
   }

   if( pValue )
      hb_itemReturnRelease( pValue );
   else if( hb_param( 3, HB_IT_ANY ) )
      hb_itemMove( hb_stackReturnItem(), hb_param( 3, HB_IT_ANY ) );
   else
      hb_ret();
}

/*
 * LETO_VARINCR( cGroupName, cVarName[, nFlags, nIncr ) --> nValue
 */
static void LETO_VARINCR_impl( void );
HB_FUNC( LETO_VARINCR )
{
   leto_mtxLockCurrent();
   LETO_VARINCR_impl();
   leto_TraceFn( "leto_varincr" );
   leto_mtxUnlockArea();
}
static void LETO_VARINCR_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   HB_LONG          lValue;

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) && hb_parclen( 2 ) )
      {
         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( hb_parc( 2 ), ';' ) )  /* illegal char in name */
         {
            PHB_ITEM pIncrement = hb_param( 4, HB_IT_NUMERIC );
            char     szIncrement[ 32 ] = { 0 };
            int      iFlag = ( ! HB_ISNUM( 3 ) ) ? 0 : hb_parni( 3 );

            if( pIncrement && ( HB_IS_INTEGER( pIncrement ) || HB_IS_LONG( pIncrement ) ) )
               sprintf( szIncrement, "%d", hb_parni( 4 ) );
            else if( HB_ISNUM( 4 ) )
               sprintf( szIncrement, "%f", hb_parnd( 4 ) );
            else
               sprintf( szIncrement, "%c", '1' );
            lValue = LetoVarIncr( pCurrentConn, hb_parc( 1 ), hb_parc( 2 ), iFlag, szIncrement );
            if( ! pCurrentConn->iError )
            {
               leto_SetVarCache( hb_itemPutNL( NULL, lValue ) );
               hb_retnl( lValue );
               return;
            }
            else
               pCurrentConn->iError = 0;
         }
      }
   }
   hb_ret();
}

/*
 * LETO_VARDECR( cGroupName, cVarName[, nFlags, nDecrement ) --> nValue
 */
static void LETO_VARDECR_impl( void );
HB_FUNC( LETO_VARDECR )
{
   leto_mtxLockCurrent();
   LETO_VARDECR_impl();
   leto_TraceFn( "leto_vardecr" );
   leto_mtxUnlockArea();
}
static void LETO_VARDECR_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   HB_LONG          lValue;

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) && hb_parclen( 2 ) )
      {
         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( hb_parc( 2 ), ';' ) )  /* illegal char in name */
         {
            PHB_ITEM pDecrement = hb_param( 4, HB_IT_NUMERIC );
            char     szDecrement[ 32 ] = { 0 };
            int      iFlag = ( ! HB_ISNUM( 3 ) ) ? 0 : hb_parni( 3 );

            if( pDecrement && ( HB_IS_INTEGER( pDecrement ) || HB_IS_LONG( pDecrement ) ) )
               sprintf( szDecrement, "%d", hb_parni( 4 ) );
            else if( HB_ISNUM( 4 ) )
               sprintf( szDecrement, "%f", hb_parnd( 4 ) );
            else
               sprintf( szDecrement, "%c", '1' );
            lValue = LetoVarDecr( pCurrentConn, hb_parc( 1 ), hb_parc( 2 ), iFlag, szDecrement );
            if( ! pCurrentConn->iError )
            {
               leto_SetVarCache( hb_itemPutNL( NULL, lValue ) );
               hb_retnl( lValue );
               return;
            }
            else
               pCurrentConn->iError = 0;
         }
      }
   }
   hb_ret();
}

/* Server-wide named mutexes, shared by all connections of the server */

#define LETO_MUTEX_SLICE  200   /* ms per server request while waiting */

static HB_BOOL leto_MutexName( int iParam )
{
   return hb_parclen( iParam ) > 0 && hb_parclen( iParam ) <= 255 && ! strchr( hb_parc( iParam ), ';' );
}

static void leto_MutexTrace( const char * szName )
{
   leto_mtxLock();
   leto_TraceFn( szName );
   leto_mtxUnlock();
}

/* one request under the lock of the connection. The owner of a mutex is the
   application, not the thread: always with the connection of the process default. */
static int leto_MutexDo( char cSub, const char * szName, unsigned long ulWait )
{
   LETOCONNECTION * pCurrentConn;
   int              iRet = -2;

   leto_mtxLock();
   pCurrentConn = leto_ConnectionProcess();
   leto_mtxUnlock();
   if( pCurrentConn )
   {
      leto_mtxLockConnection( pCurrentConn->iConnection );
      if( pCurrentConn->pAddr )  /* still open */
         iRet = LetoMutex( pCurrentConn, cSub, szName, ulWait );
      leto_mtxUnlock();
   }

   return iRet;
}

/* LETO_MUTEXCREATE( cName ) ==> lOk -- .F. if it already exists */
HB_FUNC( LETO_MUTEXCREATE )
{
   hb_retl( leto_MutexName( 1 ) && leto_MutexDo( LETOSUB_mcreat, hb_parc( 1 ), 0 ) == 1 );
   leto_MutexTrace( "leto_mutexcreate" );
}

/* LETO_MUTEXLOCK( cName [, nTimeoutMs ] ) ==> lOk -- 0 or omitted = wait forever.
   Waits in short server requests, releasing the client lib mutex between them,
   so other threads of the application keep working meanwhile. */
HB_FUNC( LETO_MUTEXLOCK )
{
   HB_BOOL fRet = HB_FALSE;

   if( leto_MutexName( 1 ) )
   {
      char *         szName = hb_strdup( hb_parc( 1 ) );  /* parameter stays valid, but be safe */
      HB_MAXINT      nTimeOut = hb_parnint( 2 );
      HB_MAXUINT     nStart = hb_dateMilliSeconds();
      unsigned long  ulSlice;
      int            iRes;

      if( nTimeOut < 0 )
         nTimeOut = 0;
      for( ;; )
      {
         ulSlice = LETO_MUTEX_SLICE;
         if( nTimeOut )
         {
            HB_MAXUINT nElapsed = hb_dateMilliSeconds() - nStart;

            if( nElapsed >= ( HB_MAXUINT ) nTimeOut )
               ulSlice = 0;  /* last chance: immediate try */
            else if( ( HB_MAXUINT ) nTimeOut - nElapsed < ulSlice )
               ulSlice = ( unsigned long ) ( ( HB_MAXUINT ) nTimeOut - nElapsed );
         }
         iRes = leto_MutexDo( LETOSUB_mlock, szName, ulSlice );
         if( iRes != -1 || ( nTimeOut && ulSlice == 0 ) || hb_vmRequestQuery() )
            break;
         /* give other threads waiting for the client lib mutex a real chance,
            an immediate re-lock would starve them */
         hb_threadReleaseCPU();
      }
      fRet = ( iRes == 1 );
      hb_xfree( szName );
   }
   hb_retl( fRet );
   leto_MutexTrace( "leto_mutexlock" );
}

/* LETO_MUTEXTRYLOCK( cName ) ==> lLocked -- never waits */
HB_FUNC( LETO_MUTEXTRYLOCK )
{
   hb_retl( leto_MutexName( 1 ) && leto_MutexDo( LETOSUB_mtry, hb_parc( 1 ), 0 ) == 1 );
   leto_MutexTrace( "leto_mutextrylock" );
}

/* LETO_MUTEXUNLOCK( cName ) ==> lOk -- only the owner can unlock */
HB_FUNC( LETO_MUTEXUNLOCK )
{
   hb_retl( leto_MutexName( 1 ) && leto_MutexDo( LETOSUB_munlock, hb_parc( 1 ), 0 ) == 1 );
   leto_MutexTrace( "leto_mutexunlock" );
}

/* LETO_MUTEXDESTROY( cName ) ==> lOk -- .F. if locked by another connection */
HB_FUNC( LETO_MUTEXDESTROY )
{
   hb_retl( leto_MutexName( 1 ) && leto_MutexDo( LETOSUB_mdestroy, hb_parc( 1 ), 0 ) == 1 );
   leto_MutexTrace( "leto_mutexdestroy" );
}

static void LETO_VARDEL_impl( void );
HB_FUNC( LETO_VARDEL )
{
   leto_mtxLockCurrent();
   LETO_VARDEL_impl();
   leto_TraceFn( "leto_vardel" );
   leto_mtxUnlockArea();
}
static void LETO_VARDEL_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      if( hb_parclen( 1 ) )
      {
         const char * szVar = HB_ISCHAR( 2 ) ? hb_parc( 2 ) : "";

         if( ! strchr( hb_parc( 1 ), ';' ) && ! strchr( szVar, ';' ) )  /* illegal char in name */
         {
            if( LetoVarDel( pCurrentConn, hb_parc( 1 ), szVar ) )
            {
               leto_ClearVarCache();
               hb_retl( HB_TRUE );
            }
            else
               hb_retl( HB_FALSE );
            return;
         }
      }
   }
   hb_retl( HB_FALSE );
}

static void LETO_VARGETLIST_impl( void );
HB_FUNC( LETO_VARGETLIST )
{
   leto_mtxLockCurrent();
   LETO_VARGETLIST_impl();
   leto_TraceFn( "leto_vargetlist" );
   leto_mtxUnlockArea();
}
static void LETO_VARGETLIST_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   const char * ptr;
   const char * pGroup = ( ! HB_ISCHAR( 1 ) ) ? NULL : hb_parc( 1 );
   HB_LONG      lMaxLen = ( HB_ISNUM( 2 ) ) ? hb_parnl( 2 ) : -1;

   if( pCurrentConn )
   {
      if( ( ! pGroup || ! strchr( pGroup, ';' ) ) &&  /* illegal char in name */
          ( ptr = LetoVarGetList( pCurrentConn, pGroup, lMaxLen ) ) != NULL )
      {
         PHB_ITEM     pTmp;
         PHB_ITEM     aInfo, aVar;
         const char * ptr2;
         HB_USHORT    uiItems, ui = 1;
         HB_UCHAR     uLenLen;
         HB_ULONG     ulValLength;

         uiItems = ( HB_USHORT ) atoi( ptr );
         while( *ptr && *ptr++ != ';' )
            ;
         aInfo = hb_itemArrayNew( uiItems );

         while( ui <= uiItems )
         {
            if( pGroup && lMaxLen >= 0 )
            {
               char cType;

               if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )  /* safety */
                  break;
               aVar = hb_arrayGetItemPtr( aInfo, ui );
               hb_arrayNew( aVar, 2 );

               hb_itemPutCL( hb_arrayGetItemPtr( aVar, 1 ), ptr, ptr2 - ptr );  /* var name */
               ptr = ++ptr2;

               cType = *ptr++;
               ptr++;

               if( ( uLenLen = ( ( ( HB_UCHAR ) *ptr ) & 0xFF ) ) < 10 && uLenLen )
               {
                  ulValLength = leto_b2n( ptr + 1, uLenLen );
                  ptr += uLenLen + 1;
               }
               else  /* should never happen */
               {
                  ui++;
                  continue;
               }

               switch( cType )
               {
                  case LETOVAR_LOG:
                     hb_itemPutL( hb_arrayGetItemPtr( aVar, 2 ), ( *ptr == '1' ) );
                     break;

                  case LETOVAR_NUM:  /* new: int or double value possible */
                     ptr2 = ptr;
                     while( ptr2 < ptr + ulValLength )
                     {
                        if( *ptr2 == '.' )
                           break;
                        ptr2++;
                     }
                     if( *ptr2 != '.' )
                        hb_itemPutNL( hb_arrayGetItemPtr( aVar, 2 ), atol( ptr ) );
                     else
                        hb_itemPutND( hb_arrayGetItemPtr( aVar, 2 ), atof( ptr ) );
                     break;

                  case LETOVAR_STR:
                     hb_itemPutCL( hb_arrayGetItemPtr( aVar, 2 ), ptr, ulValLength );
                     break;

                  case LETOVAR_ARR:
                     if( lMaxLen == 0 )
                     {
                        const char * ptrTmp = ptr;
                        HB_SIZE      nSize = ( HB_SIZE ) ulValLength;
                        PHB_ITEM     pArr = hb_itemDeserialize( &ptrTmp, &nSize );

                        if( pArr )
                        {
                           hb_itemMove( hb_arrayGetItemPtr( aVar, 2 ), pArr );
                           hb_itemRelease( pArr );
                        }
                        else
                           hb_itemClear( hb_arrayGetItemPtr( aVar, 2 ) );
                     }
                     else
                        hb_itemPutC( hb_arrayGetItemPtr( aVar, 2 ), "{ ... }" );
                     break;

                  case LETOVAR_DAT:
                     hb_itemPutDS( hb_arrayGetItemPtr( aVar, 2 ), ptr );
                     break;
               }
               ptr += ulValLength;
            }
            else
            {
               if( ( ptr2 = LetoFindCmdItem( ptr ) ) == NULL )  /* safety */
                  break;
               pTmp = hb_itemPutCL( NULL, ptr, ptr2 - ptr );
               ptr = ++ptr2;
               hb_itemArrayPut( aInfo, ui, pTmp );
               hb_itemRelease( pTmp );
            }
            ui++;
         }

         hb_itemReturnRelease( aInfo );
         return;
      }
   }
   hb_ret();
}

/* hb_socketGetIFaces() need two extern lib in Windows, e.g. iphlpapi and ws2_32  */
static void LETO_GETLOCALIP_impl( void );
HB_FUNC( LETO_GETLOCALIP )
{
   leto_mtxLock();
   LETO_GETLOCALIP_impl();
   leto_TraceFn( "leto_getlocalip" );
   leto_mtxUnlock();
}
static void LETO_GETLOCALIP_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
   {
      if( HB_ISLOG( 1 ) && hb_parl( 1 ) )
         hb_retc( pCurrentConn->pAddr );
      else
      {
         PHB_ITEM pIFaces = hb_socketGetIFaces( HB_SOCKET_AF_INET, HB_TRUE );

         if( pIFaces && HB_IS_ARRAY( pIFaces ) )
         {
            const char * pAddrGroupEnd = strrchr( pCurrentConn->pAddr, '.' );
            const char * pAddress;
            HB_SIZE n = 1;

            if( ! pAddrGroupEnd )
            {
               hb_itemRelease( pIFaces );
               hb_retc( "" );
               return;
            }

            while( n <=  hb_arrayLen( pIFaces ) )
            {
               pAddress = hb_itemGetCPtr( hb_arrayGetItemPtr( hb_arrayGetItemPtr( pIFaces, n ), HB_SOCKET_IFINFO_ADDR ) );
               if( ! strncmp( pCurrentConn->pAddr, pAddress, pAddrGroupEnd - pCurrentConn->pAddr + 1 ) )
               {
                  hb_retc( pAddress );
                  break;
               }
               n++;
            }

            if( n > hb_arrayLen( pIFaces ) )
               hb_retc( "" );
            hb_itemRelease( pIFaces );
         }
      }
   }
   else
      hb_retc( "" );
}

static void LETO_ADDCDPTRANSLATE_impl( void );
HB_FUNC( LETO_ADDCDPTRANSLATE )
{
   leto_mtxLockCurrent();
   LETO_ADDCDPTRANSLATE_impl();
   leto_TraceFn( "leto_addcdptranslate" );
   leto_mtxUnlockArea();
}
static void LETO_ADDCDPTRANSLATE_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn && hb_parclen( 1 ) && hb_parclen( 2 ) )
   {
      PCDPSTRU pCdps;

      if( pCurrentConn->pCdpTable )
      {
         pCdps = pCurrentConn->pCdpTable;
         while( pCdps->pNext )
            pCdps = pCdps->pNext;
         pCdps = pCdps->pNext = ( PCDPSTRU ) hb_xgrab( sizeof( CDPSTRU ) );
      }
      else
         pCdps = pCurrentConn->pCdpTable = ( PCDPSTRU ) hb_xgrab( sizeof( CDPSTRU ) );
      pCdps->szClientCdp = ( char * ) hb_xgrab( hb_parclen( 1 ) + 1 );
      strcpy( pCdps->szClientCdp, hb_parc( 1 ) );
      pCdps->szServerCdp = ( char * ) hb_xgrab( hb_parclen( 2 ) + 1 );
      strcpy( pCdps->szServerCdp, hb_parc( 2 ) );
      pCdps->pNext = NULL;

      hb_retl( HB_TRUE );
   }
   else
      hb_retl( HB_FALSE );
}

static void LETO_UDFEXIST_impl( void );
HB_FUNC( LETO_UDFEXIST )
{
   leto_LockFileName( 1 );
   LETO_UDFEXIST_impl();
   leto_TraceFn( "leto_udfexist" );
   leto_mtxUnlockArea();
}
static void LETO_UDFEXIST_impl( void )
{
   LETOCONNECTION * pConnection = NULL;
   char szFuncName[ HB_PATH_MAX ];

   if( HB_ISCHAR( 1 ) )
      pConnection = letoParseParam( hb_parc( 1 ), szFuncName );

   if( pConnection )
   {
      char         szData[ HB_SYMBOL_NAME_LEN + 9 ];
      const char * ptr = ( szFuncName[ 0 ] == '/' ) ? szFuncName + 1 : szFuncName;

      hb_snprintf( szData, HB_SYMBOL_NAME_LEN + 9, "%c;3;;;%s;", LETOCMD_udf_fun, ptr );
      if( ! leto_DataSendRecv( pConnection, szData, 0 ) )
         hb_retl( HB_FALSE );
      else
      {
         ptr = leto_firstchar( pConnection );
         hb_retl( ( *ptr == 'T' ) );
      }
   }
   else
      hb_retl( HB_FALSE );
}

static HB_BOOL leto_IsLetoArea( LETOAREAP pArea )
{
   if( pArea )
   {
      HB_USHORT uiRddID;
      LPRDDNODE pRDDNode = hb_rddFindNode( "LETO", &uiRddID );

      if( pRDDNode && pArea->area.rddID == uiRddID )
         return HB_TRUE;
   }

   return HB_FALSE;
}

static HB_BOOL leto_IsLetoAlias( const char * szRawAlias, HB_SIZE nLen )
{
   HB_BOOL fValid = HB_FALSE;

   if( szRawAlias && nLen && nLen <= HB_RDD_MAX_ALIAS_LEN )
   {
      char szAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];
      int iArea = 0;

      memcpy( szAlias, szRawAlias, nLen );
      szAlias[ nLen ] = '\0';
      if( ! hb_strnicmp( szAlias, "FIELD", nLen ) )
         iArea = hb_rddGetCurrentWorkAreaNumber();
      else
         hb_rddGetAliasNumber( szAlias, &iArea );
      if( iArea )
      {
         LETOAREAP pArea = ( LETOAREAP ) hb_rddGetWorkAreaPointer( ( HB_AREANO ) iArea );

         fValid = leto_IsLetoArea( pArea );
      }
   }

   return fValid;
}

static void leto_udp( HB_BOOL fInThread, PHB_ITEM pArray )
{
   LETOCONNECTION * pConnection;
   LETOAREAP        pArea = ( LETOAREAP ) hb_rddGetCurrentWorkAreaPointer();
   char             szFuncName[ HB_PATH_MAX ];
   HB_USHORT        uLen;
   HB_BOOL          fLetoArea = leto_IsLetoArea( pArea );

   if( ! pArray )
      pConnection = letoParseParam( hb_parc( 1 ), szFuncName );
   else if( hb_arrayLen( pArray ) )
   {
      hb_strncpy( szFuncName, hb_arrayGetCPtr( pArray, 1 ), HB_SYMBOL_NAME_LEN + 1 );
      szFuncName[ hb_arrayGetCLen( pArray, 1 ) ] = '\0';
      pConnection = letoGetCurrConn();
   }
   else
   {
      hb_ret();
      return;
   }

   uLen = ( HB_USHORT ) strlen( szFuncName );
   if( strchr( szFuncName, ';' ) != NULL || uLen > HB_PATH_MAX )  /* pDynSym is max 63 */
   {
      hb_retl( HB_FALSE );
      return;
   }  /* correct an often typo for function name without barackets */
   else if( uLen > 2 && szFuncName[ uLen - 2 ] == '(' && szFuncName[ uLen - 1 ] == ')' )
      szFuncName[ uLen - 2 ] = '\0';

   if( fLetoArea && ! pConnection )  /* ToDo: conflict with connection possible given in first param */
      pConnection = letoGetConnPool( pArea->pTable->uiConnection );

   if( fLetoArea && pConnection && pArea->pTable->uiConnection != pConnection->iConnection )
      leto_mtxEnsureExclusive();

#if 0  /* ToDo_ this limit is not forcible needed, but advised */
   if( pConnection && ! pConnection->uiServerMode >= 3 )
   {
      hb_ret();
      return;
   }
#endif

   if( pConnection )
   {
      const char * ptr;

      if( ! pArray )
      {
         pArray = hb_arrayFromParams( 0 );
      }

      uLen = ( HB_USHORT ) hb_arrayLen( pArray );
      if( uLen )  /* first item = function name/ codeblock */
      {
         hb_arrayDel( pArray, 1 );
         hb_arraySize( pArray, uLen - 1 );
      }
      else if( ! pArray )
         pArray = hb_itemArrayNew( 0 );

      ptr = ( szFuncName[ 0 ] == '/' ) ? szFuncName + 1 : szFuncName;
      LetoUdf( pConnection, fLetoArea ? pArea->pTable : NULL, fInThread, ptr, &pArray );

      hb_itemReturnRelease( pArray );
   }
   else
      hb_ret();
}

static void LETO_RPC_impl( void );
HB_FUNC( LETO_RPC )
{
   leto_LockFileName( 1 );
   LETO_RPC_impl();
   leto_TraceFn( "leto_rpc" );
   leto_mtxUnlockArea();
}
static void LETO_RPC_impl( void )
{
   if( HB_ISCHAR( 1 ) )
      leto_udp( HB_TRUE, NULL );
   else
      hb_ret();
}

static void LETO_UDF_impl( void );
HB_FUNC( LETO_UDF )
{
   leto_LockFileName( 1 );
   LETO_UDF_impl();
   leto_TraceFn( "leto_udf" );
   leto_mtxUnlockArea();
}
static void LETO_UDF_impl( void )
{
   if( HB_ISCHAR( 1 ) )
      leto_udp( HB_FALSE, NULL );
   else
      hb_ret();
}

static void LETO_PROCESSRUN_impl( void );
HB_FUNC( LETO_PROCESSRUN )
{
   leto_mtxLockCurrent();
   LETO_PROCESSRUN_impl();
   leto_TraceFn( "leto_processrun" );
   leto_mtxUnlockArea();
}
static void LETO_PROCESSRUN_impl( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection && hb_parclen( 1 ) > 0 )
   {
      PHB_ITEM  pParam = hb_itemArrayNew( 1 );
      LETOAREAP pArea = ( LETOAREAP ) hb_rddGetCurrentWorkAreaPointer();
      HB_BOOL   fSuccess;

      if( leto_IsLetoArea( pArea ) && pArea->pTable->uiConnection != pConnection->iConnection )
         leto_mtxEnsureExclusive();
      hb_arraySetC( pParam, 1, hb_parc( 1 ) );
      fSuccess = LetoUdf( pConnection, leto_IsLetoArea( pArea ) ? pArea->pTable : NULL, HB_FALSE, "LETO_PROCESSRUN", &pParam );

      if( fSuccess )
      {
         /* returned binary string: HB_I32 result, HB_U32 stdout_len, HB_U32 stderr_len, stdout, stderr */
         const char * szResult = hb_itemGetCPtr( pParam );
         HB_SIZE      nLen = hb_itemGetCLen( pParam );
         HB_U32       ulLenStdOut, ulLenStdErr;

         if( szResult && nLen >= 4 )
            hb_retni( ( HB_I32 ) HB_GET_LE_UINT32( szResult ) );
         if( nLen >= 12 )
         {
            ulLenStdOut = HB_GET_LE_UINT32( szResult + 4 );
            ulLenStdErr = HB_GET_LE_UINT32( szResult + 8 );
         }
         else
            ulLenStdOut = ulLenStdErr = 0;

         if( hb_param( 3, HB_IT_BYREF ) )
         {
            if( ulLenStdOut > 0 )
               hb_storclen( szResult + 12, ulLenStdOut, 3 );
            else
               hb_storc( NULL, 3 );
         }
         if( hb_param( 4, HB_IT_BYREF ) )
         {
            if( ulLenStdErr > 0 )
               hb_storclen( szResult + 12 + ulLenStdOut, ulLenStdErr, 4 );
            else
               hb_storc( NULL, 4 );
         }

         hb_itemRelease( pParam );
      }
      else
      {
         hb_itemRelease( pParam );
         hb_ret();
      }
   }
}

/*
 * Server-side archives, as OpenADS OAds_Zip()/ OAds_UnZip() ( needs Allow_UDF = 1 ):
 * LETOF_ZIP( [ nConnection, ] cSrcDir, acFiles, cZipDir, cZipName [, nLevel [, lOverwrite
 *            [, cPassword [, acExclude [, lWithPath ] ] ] ] ] ) --> { nFiles, nBytes, nArchiveBytes, cArchive } | NIL
 * LETOF_UNZIP( [ nConnection, ] cDir, cZip [, cPassword [, lOverwrite [, lWithPath ] ] ] ) --> { nFiles, nBytes, nArchiveBytes } | NIL
 * LETOF_UNZIP( [ nConnection, ] cZip )   extracts next to the archive
 * LETOF_ZIPERROR( [ nConnection ] ) --> why the last call failed, "" after success
 * nConnection is the number leto_Connect() returned; left out, the current connection is used.
 * The archive stays at the server: empty cZipDir puts it into <DataPath>/backup/ as <name>_YYYYMMDD.zip.
 * LETOF_ZIPFILECOUNT( [ nConnection, ] cZip ) and LETOF_ZIPFILELIST( [ nConnection, ] cZip [, lVerbose ] ) list an archive.
 * The LETO_ZIP()/ LETO_UNZIP() names are left to LetoDB's server functions ( leto_UDF( "leto_Zip", ... ) ).
 */
static LETOCONNECTION * letoZip_conn( int * piFirst )
{
   if( HB_ISNUM( 1 ) )
   {
      int iConn = hb_parni( 1 );

      *piFirst = 2;
      return iConn >= 0 && ( unsigned int ) iConn < letoGetConnCount() ? letoGetConnPool( ( unsigned int ) iConn ) : NULL;
   }
   *piFirst = 1;
   return letoGetCurrConn();
}

static void letoZip_call( LETOCONNECTION * pConnection, const char * szFunc, PHB_ITEM pParams )
{
   if( pConnection && LetoUdf( pConnection, NULL, HB_FALSE, szFunc, &pParams ) && HB_IS_ARRAY( pParams ) )
      hb_itemReturn( pParams );
   else
      hb_ret();
   hb_itemRelease( pParams );
}

static void LETOF_ZIP_impl( void );
HB_FUNC( LETOF_ZIP )
{
   leto_mtxLock();
   LETOF_ZIP_impl();
   leto_TraceFn( "letof_zip" );
   leto_mtxUnlock();
}
static void LETOF_ZIP_impl( void )
{
   int              iFirst, i;
   LETOCONNECTION * pConnection = letoZip_conn( &iFirst );
   PHB_ITEM         pParams;
   int              iLevel = hb_parnidef( iFirst + 4, 6 );

   if( ! HB_ISCHAR( iFirst ) || ! HB_ISARRAY( iFirst + 1 ) || ! HB_ISCHAR( iFirst + 2 ) || ! HB_ISCHAR( iFirst + 3 ) )
   {
      hb_ret();
      return;
   }
   if( iLevel < 0 || iLevel > 9 )  /* as OAds_Zip() */
      iLevel = 6;
   pParams = hb_itemArrayNew( 9 );
   for( i = 0; i < 4; i++ )
      hb_arraySet( pParams, i + 1, hb_param( iFirst + i, HB_IT_ANY ) );
   hb_arraySetNI( pParams, 5, iLevel );
   hb_arraySetL( pParams, 6, hb_parl( iFirst + 5 ) );
   hb_arraySetC( pParams, 7, hb_parc( iFirst + 6 ) );
   if( HB_ISARRAY( iFirst + 7 ) )
      hb_arraySet( pParams, 8, hb_param( iFirst + 7, HB_IT_ARRAY ) );
   else
      hb_arrayNew( hb_arrayGetItemPtr( pParams, 8 ), 0 );
   hb_arraySetL( pParams, 9, hb_parl( iFirst + 8 ) );
   letoZip_call( pConnection, "LETO_ZIPFILES", pParams );
}

static void LETOF_UNZIP_impl( void );
HB_FUNC( LETOF_UNZIP )
{
   leto_mtxLock();
   LETOF_UNZIP_impl();
   leto_TraceFn( "letof_unzip" );
   leto_mtxUnlock();
}
static void LETOF_UNZIP_impl( void )
{
   int              iFirst;
   LETOCONNECTION * pConnection = letoZip_conn( &iFirst );
   PHB_ITEM         pParams;

   pParams = hb_itemArrayNew( 5 );
   if( hb_pcount() < iFirst + 1 )  /* only the archive: extract next to it */
   {
      hb_arraySetC( pParams, 1, "" );
      hb_arraySetC( pParams, 2, hb_parc( iFirst ) );
   }
   else
   {
      hb_arraySetC( pParams, 1, hb_parc( iFirst ) ? hb_parc( iFirst ) : "" );
      hb_arraySetC( pParams, 2, hb_parc( iFirst + 1 ) );
   }
   if( ! hb_arrayGetCLen( pParams, 2 ) )
   {
      hb_itemRelease( pParams );
      hb_ret();
      return;
   }
   hb_arraySetC( pParams, 3, hb_parc( iFirst + 2 ) );
   hb_arraySetL( pParams, 4, hb_parl( iFirst + 3 ) );
   hb_arraySetL( pParams, 5, hb_parl( iFirst + 4 ) );
   letoZip_call( pConnection, "LETO_UNZIPFILES", pParams );
}

static void LETOF_ZIPERROR_impl( void );
HB_FUNC( LETOF_ZIPERROR )
{
   leto_mtxLock();
   LETOF_ZIPERROR_impl();
   leto_TraceFn( "letof_ziperror" );
   leto_mtxUnlock();
}
static void LETOF_ZIPERROR_impl( void )
{
   int              iFirst;
   LETOCONNECTION * pConnection = letoZip_conn( &iFirst );
   PHB_ITEM         pParams = hb_itemArrayNew( 0 );

   if( pConnection && LetoUdf( pConnection, NULL, HB_FALSE, "LETO_ZIPERROR", &pParams ) && HB_IS_STRING( pParams ) )
      hb_itemReturn( pParams );
   else
      hb_retc_null();
   hb_itemRelease( pParams );
}

/* LETOF_ZIPFILELIST( [ nConnection, ] cZip [, lVerbose ] ) --> aFiles, {} on error, as OAds_ZipFileList():
   names as stored, or with lVerbose rows of
   { cName, nSize, nMethod, nCompSize, nRatio, dDate, cTime, cCRC, nInternalAttr, lCrypted, cComment } */
static void letoZip_list( HB_BOOL fCount )
{
   int              iFirst;
   LETOCONNECTION * pConnection = letoZip_conn( &iFirst );
   PHB_ITEM         pParams;

   if( ! HB_ISCHAR( iFirst ) || ! pConnection )
   {
      if( fCount )
         hb_retni( 0 );
      else
         hb_reta( 0 );
      return;
   }
   pParams = hb_itemArrayNew( 2 );
   hb_arraySetC( pParams, 1, hb_parc( iFirst ) );
   hb_arraySetL( pParams, 2, fCount ? HB_FALSE : hb_parl( iFirst + 1 ) );
   if( ! LetoUdf( pConnection, NULL, HB_FALSE, "LETO_ZIPLIST", &pParams ) || ! HB_IS_ARRAY( pParams ) )
      hb_arrayNew( pParams, 0 );
   if( fCount )
      hb_retns( hb_arrayLen( pParams ) );
   else
      hb_itemReturn( pParams );
   hb_itemRelease( pParams );
}

static void LETOF_ZIPFILELIST_impl( void );
HB_FUNC( LETOF_ZIPFILELIST )
{
   leto_mtxLock();
   LETOF_ZIPFILELIST_impl();
   leto_TraceFn( "letof_zipfilelist" );
   leto_mtxUnlock();
}
static void LETOF_ZIPFILELIST_impl( void )
{
   letoZip_list( HB_FALSE );
}

/* LETOF_ZIPFILECOUNT( [ nConnection, ] cZip ) --> nFiles, 0 on error, as OAds_ZipFileCount() */
static void LETOF_ZIPFILECOUNT_impl( void );
HB_FUNC( LETOF_ZIPFILECOUNT )
{
   leto_mtxLock();
   LETOF_ZIPFILECOUNT_impl();
   leto_TraceFn( "letof_zipfilecount" );
   leto_mtxUnlock();
}
static void LETOF_ZIPFILECOUNT_impl( void )
{
   letoZip_list( HB_TRUE );
}


/* Leto_FTS( [ cSearch[, lCaseInsensitive, [ lNoMemos ] ] ] ) */
static void LETO_FTS_impl( void );
HB_FUNC( LETO_FTS )
{
   LETOAREAP pArea = ( LETOAREAP ) hb_rddGetCurrentWorkAreaPointer();
   if( leto_IsLetoArea( pArea ) && pArea->pTable )
      leto_mtxLockConnection( pArea->pTable->uiConnection );
   else
      leto_mtxLock();
   LETO_FTS_impl();
   leto_TraceFn( "leto_fts" );
   leto_mtxUnlockArea();
}
static void LETO_FTS_impl( void )
{
   LETOAREAP   pArea = ( LETOAREAP ) hb_rddGetCurrentWorkAreaPointer();
   LETOTABLE * pTable = leto_IsLetoArea( pArea ) ? pArea->pTable : NULL;
   HB_USHORT   uiRecordLen = 0, uiSearchLen = ( HB_USHORT ) hb_parclen( 1 );
   HB_BOOL     bCaseI;
   HB_SIZE     nPos = 0;

   if( pTable && ! pTable->fEof )
   {
      uiRecordLen = ( HB_USHORT ) pTable->uiRecordLen;
      if( uiRecordLen && uiSearchLen )
      {
         const char * szSearch = hb_parc( 1 );

         bCaseI = HB_ISLOG( 2 ) && hb_parl( 2 );
         if( bCaseI )
            nPos = hb_strAtI( szSearch, uiSearchLen, ( char * ) pTable->pRecord, uiRecordLen );
         else
            nPos = hb_strAt( szSearch, uiSearchLen, ( char * ) pTable->pRecord, uiRecordLen );

         if( ! nPos && pTable->fHaveMemo && ! ( HB_ISLOG( 3 ) && hb_parl( 3 ) ) )
         {
            HB_USHORT   uiCount = pTable->uiFieldExtent;
            PHB_ITEM    pValue = hb_itemNew( NULL );
            LETOFIELD * pField;
            int         iLen;

            while( uiCount-- )
            {
               pField = pTable->pFields + uiCount;
               /* as Harbour has no HB_FF_EXTERN ... ;-) */
               if( pField->uiType == HB_FT_MEMO || pField->uiType == HB_FT_BLOB ||
                   pField->uiType == HB_FT_IMAGE || pField->uiType == HB_FT_OLE ||
                   ( pField->uiType == HB_FT_ANY && pField->uiLen >= 6 ) )
               {
                  SELF_GETVALUE( ( AREAP ) pArea, uiCount + 1, pValue );
                  if( ( iLen = hb_itemGetCLen( pValue ) ) > 0 )
                  {
                     if( bCaseI )
                         nPos = hb_strAtI( szSearch, uiSearchLen, hb_itemGetCPtr( pValue ), iLen );
                     else
                         nPos = hb_strAt( szSearch, uiSearchLen, hb_itemGetCPtr( pValue ), iLen );
                  }
               }
            }
            hb_itemRelease( pValue );
         }
      }
   }

   if( ! HB_ISCHAR( 1 ) )  /* raw record for extern process */
   {
      if( pTable && uiRecordLen )
         hb_retclen( ( char * ) pTable->pRecord, uiRecordLen );
      else
         hb_retc_null();
   }
   else
      hb_retl( nPos != 0 );
}

static HB_BOOL leto_isFieldVar( const char * szVar )
{
   LETOAREAP pArea = ( LETOAREAP ) hb_rddGetCurrentWorkAreaPointer();
   HB_BOOL   fIsField = HB_FALSE;

   if( leto_IsLetoArea( pArea ) && pArea->pTable )
   {
      HB_USHORT   uiField = 0;
      LETOFIELD * pField;

      while( uiField < pArea->pTable->uiFieldExtent )
      {
         pField = pArea->pTable->pFields + uiField;
         if( ! leto_stricmp( pField->szName, szVar ) )
         {
            fIsField = HB_TRUE;
            break;
         }
         uiField++;
      }
   }

   return fIsField;
}

/* check for allowed ? MEMVAR and not allowed LOCAL in expression */
LETOSPLIT_GLOBAL HB_BOOL Leto_VarExprTest( const char * szSrc, HB_BOOL fMemvarAllowed )
{
   HB_SIZE  nSrcLen = szSrc ? strlen( szSrc ) : 0;
   HB_SIZE  nStart = 0;
   HB_SIZE  nTmp, nTmpLen;
   HB_BOOL  fField, fAliased, fValid = HB_TRUE;
   PHB_DYNS pDyns;
   char     szVar[ HB_SYMBOL_NAME_LEN + 1 ];
   char     cTmp;

   while( nStart < nSrcLen )
   {
      if( szSrc[ nStart ] == ' ' )
      {
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && szSrc[ nTmp ] == ' ' )
         {
            nTmp++;
         }
         nStart = nTmp;
         continue;
      }
      else if( szSrc[ nStart ] == '"' || szSrc[ nStart ] == '\'' )
      {
         cTmp = szSrc[ nStart ];
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && szSrc[ nTmp++ ] != cTmp )
            ;
         nStart = nTmp;
         continue;
      }
      else if( szSrc[ nStart ] == '.' && nStart + 4 < nSrcLen && HB_ISALPHA( szSrc[ nStart + 1 ] ) )
      {
         nStart++;
         if( HB_TOUPPER( szSrc[ nStart ] ) == 'O' && HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'R' && szSrc[ nStart + 2 ] == '.' )
            nStart += 3;
         else if( szSrc[ nStart + 3 ] == '.' )
         {
            if( ( HB_TOUPPER( szSrc[ nStart ] ) == 'A' &&
                  HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'N' &&
                  HB_TOUPPER( szSrc[ nStart + 2 ] ) == 'D' ) ||
                ( HB_TOUPPER( szSrc[ nStart ] ) == 'N' &&
                  HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'O' &&
                  HB_TOUPPER( szSrc[ nStart + 2 ] ) == 'T' ) )
               nStart += 4;
         }
         continue;
      }
      else if( HB_ISFIRSTIDCHAR( szSrc[ nStart ] ) )
      {
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && HB_ISNEXTIDCHAR( szSrc[ nTmp ] ) )
         {
            nTmp++;
         }

         if( szSrc[ nTmp ] == '-' && nTmp < nSrcLen - 1 && szSrc[ nTmp + 1 ] == '>' )
         {
            fAliased = HB_TRUE;
            if( nTmp - nStart == 1 || nTmp - nStart == 6 )  /* M-> or MEMVAR-> */
            {
               fField = hb_strnicmp( szSrc + nStart, "MEMVAR",  nTmp - nStart ) == 0 ? HB_FALSE : HB_TRUE;
               if( ! fField )  /* remove memvar prefix */
               {
                  fAliased = HB_FALSE;
                  nStart = nTmp + 2;
               }
            }
            else
               fField = HB_TRUE;
            if( fField && fAliased )
            {
               if( ! leto_IsLetoAlias( szSrc + nStart, nTmp - nStart ) )
               {
                  fValid = HB_FALSE;
                  break;
               }
            }
            nTmp += 2;
            while( nTmp <= nSrcLen && HB_ISNEXTIDCHAR( szSrc[ nTmp ] ) )
            {
               nTmp++;
            }
         }
         else
            fAliased = fField = HB_FALSE;

         nTmpLen = nTmp - nStart;
         if( szSrc[ nTmp ] != '(' && ! fField && nTmpLen <= HB_SYMBOL_NAME_LEN )
         {
            memcpy( szVar, szSrc + nStart, nTmpLen );
            szVar[ nTmpLen ] = '\0';
            if( ! fAliased && ! leto_isFieldVar( szVar ) )
            {
               // memvar or local
               if( ! fMemvarAllowed )
               {
                  fValid = HB_FALSE;
                  break;
               }
               pDyns = hb_dynsymFindName( szVar );  /* converts to upper */
               if( ! ( pDyns && hb_dynsymIsMemvar( pDyns ) ) )
               {
                  fValid = HB_FALSE;
                  break;
               }
            }
         }
         nStart = nTmp;
      }
      else
         nStart++;
   }

   return fValid;
}

static void LETO_VAREXPRTEST_impl( void );
HB_FUNC( LETO_VAREXPRTEST )
{
   leto_mtxLock();
   LETO_VAREXPRTEST_impl();
   leto_TraceFn( "leto_varexprtest" );
   leto_mtxUnlock();
}
static void LETO_VAREXPRTEST_impl( void )
{
   const char * szSrc = hb_parclen( 1 ) ? hb_parc( 1 ) : NULL;
   HB_BOOL      fMemvarAllowed = HB_ISLOG( 2 ) ? hb_parl( 2 ) : HB_TRUE;

   if( szSrc )
   {
      if( ! Leto_VarExprTest( szSrc, fMemvarAllowed ) )
         hb_retl( HB_FALSE );  /* contains LOCAL or not allowed MEMVAR */
      else
         hb_retl( HB_TRUE );  /* expression optimized */
   }
   else
      hb_retl( HB_FALSE );
}

/* memvars belong to a thread, but the variables at the server to the connection: each thread
   gets an own group, "My" for the first one which needs it, then "My2", "My3", .. */
#if ! defined( LETO_NO_MT ) && ! defined( LETO_NO_THREAD ) && ! defined( __LETO_C_API__ )
static HB_TSD_NEW( s_varGroup, sizeof( int ), NULL, NULL );
static HB_CRITICAL_NEW( s_varGroupMtx );
#endif

static const char * leto_VarGroup( char * szGroup )
{
#if ! defined( LETO_NO_MT ) && ! defined( LETO_NO_THREAD ) && ! defined( __LETO_C_API__ )
   static int s_iGroups = 0;
   int * pGroup = ( int * ) hb_stackGetTSD( &s_varGroup );

   if( ! *pGroup )
   {
      hb_threadEnterCriticalSection( &s_varGroupMtx );
      *pGroup = ++s_iGroups;
      hb_threadLeaveCriticalSection( &s_varGroupMtx );
   }
   if( *pGroup > 1 )
      sprintf( szGroup, "My%d", *pGroup );
   else
#endif
      strcpy( szGroup, "My" );
   return szGroup;
}

/* with szDst == NULL test only and break with first valid memvar -- else collect also into optional 3-dim pArr */
LETOSPLIT_GLOBAL HB_BOOL Leto_VarExprCreate( LETOCONNECTION * pConnection, const char * szSrc, const HB_SIZE nSrcLen, char ** szDst, PHB_ITEM pArr )
{
   HB_SIZE  nStart = 0, nDst = 0, nDstLen = nSrcLen + 1;
   HB_SIZE  nTmp, nTmpLen;
   HB_BOOL  fField, fAliased, fValid = HB_FALSE;
   HB_UINT  uiRes;
   PHB_DYNS pDyns;
   PHB_ITEM pRefValue, pSub;
   char     szVar[ HB_SYMBOL_NAME_LEN + 1 ];
   char     szGroup[ 16 ];
   char     cTmp;

   leto_VarGroup( szGroup );
   if( szDst )
      **szDst = '\0';
   while( nStart < nSrcLen )
   {
      if( szSrc[ nStart ] == ' ' )
      {
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && szSrc[ nTmp ] == ' ' )
         {
            nTmp++;
         }
         if( szDst && nDst && nTmp < nSrcLen && HB_ISNEXTIDCHAR( *( *szDst + nDst - 1 ) ) && HB_ISFIRSTIDCHAR( szSrc[ nTmp ] ) )
            *( *szDst + nDst++ ) = ' ';
         nStart = nTmp;
         continue;
      }
      else if( szSrc[ nStart ] == '"' || szSrc[ nStart ] == '\'' )
      {
         cTmp = szSrc[ nStart ];
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && szSrc[ nTmp++ ] != cTmp )
            ;
         if( szDst )
         {
            nTmpLen = nTmp - nStart;
            memcpy( *szDst + nDst, szSrc + nStart, nTmpLen );
            nDst += nTmpLen;
         }
         nStart = nTmp;
         continue;
      }
      else if( szSrc[ nStart ] == '.' && nStart + 4 < nSrcLen && HB_ISALPHA( szSrc[ nStart + 1 ] ) )
      {
         nTmp = 1;
         if( HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'O' && HB_TOUPPER( szSrc[ nStart + 2 ] ) == 'R' && szSrc[ nStart + 3 ] == '.' )
            nTmp = 4;
         else if( szSrc[ nStart + 4 ] == '.' )
         {
            if( ( HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'A' &&
                  HB_TOUPPER( szSrc[ nStart + 2 ] ) == 'N' &&
                  HB_TOUPPER( szSrc[ nStart + 3 ] ) == 'D' ) ||
                ( HB_TOUPPER( szSrc[ nStart + 1 ] ) == 'N' &&
                  HB_TOUPPER( szSrc[ nStart + 2 ] ) == 'O' &&
                  HB_TOUPPER( szSrc[ nStart + 3 ] ) == 'T' ) )
               nTmp = 5;
         }
         if( szDst )
         {
            memcpy( *szDst + nDst, szSrc + nStart, nTmp );
            nDst += nTmp;
         }
         nStart += nTmp + 1;
         continue;
      }
      else if( HB_ISFIRSTIDCHAR( szSrc[ nStart ] ) )
      {
         nTmp = nStart + 1;
         while( nTmp < nSrcLen && HB_ISNEXTIDCHAR( szSrc[ nTmp ] ) )
         {
            nTmp++;
         }

         if( szSrc[ nTmp ] == '-' && nTmp < nSrcLen - 1 && szSrc[ nTmp + 1 ] == '>' )
         {
            fAliased = HB_TRUE;
            if( nTmp - nStart == 1 || nTmp - nStart == 6 )  /* M-> or MEMVAR-> */
            {
               fField = hb_strnicmp( szSrc + nStart, "MEMVAR",  nTmp - nStart ) == 0 ? HB_FALSE : HB_TRUE;
               if( ! fField )  /* remove memvar prefix */
               {
                  fAliased = HB_FALSE;
                  nStart = nTmp + 2;
               }
            }
            else
               fField = HB_TRUE;
            nTmp += 2;
            while( nTmp <= nSrcLen && HB_ISNEXTIDCHAR( szSrc[ nTmp ] ) )
            {
               nTmp++;
            }
         }
         else
            fAliased = fField = HB_FALSE;

         nTmpLen = nTmp - nStart;
         if( szSrc[ nTmp ] != '(' && ! fField && nTmpLen <= HB_SYMBOL_NAME_LEN )
         {
            memcpy( szVar, szSrc + nStart, nTmpLen );
            szVar[ nTmpLen ] = '\0';
            pDyns = hb_dynsymFindName( szVar );  /* converts to upper */
            if( pDyns && hb_dynsymIsMemvar( pDyns ) && ( ! fAliased ? ! leto_isFieldVar( szVar ) : HB_TRUE ) )
            {
               pRefValue = hb_memvarGetValueBySym( pDyns );
               if( pRefValue && ( hb_itemType( pRefValue ) & LETOVAR_TYPES ) )
               {
                  if( ! szDst || ! pConnection )
                  {
                     fValid = HB_TRUE;
                     break;
                  }

                  uiRes = 0;
                  if( Leto_VarSet( pConnection, szGroup, szVar, pRefValue, LETO_VCREAT | LETO_VOWN, NULL, &uiRes ) )
                  {
                     nDstLen += ( 18 + 2 ) + strlen( szGroup );
                     *szDst = ( char * ) hb_xrealloc( *szDst, nDstLen );
                     nDst += sprintf( *szDst + nDst, "Leto_VarGet('%s',%c%s%c)", szGroup, '\'', szVar, '\'' );
                     fValid = HB_TRUE;
                     if( pArr )
                     {
                        PHB_ITEM pClown;
                        pSub = hb_itemArrayNew( 4 );
                        pClown = hb_arrayGetItemPtr( pSub, 3 );
                        hb_itemCloneTo( pClown, pRefValue );
                        hb_arraySetSymbol( pSub, 4, ( PHB_SYMB ) pDyns );
                        hb_arraySetC( pSub, 1, szGroup );
                        hb_arraySetC( pSub, 2, szVar );
                        hb_arrayAdd( pArr, pSub );
                        hb_itemRelease( pSub );
                     }
                  }
               }
            }
         }
         if( szDst )
         {
            if( ! fValid )
            {
               memcpy( *szDst + nDst, szSrc + nStart, nTmpLen );
               nDst += nTmpLen;
            }
            else
               fValid = HB_FALSE;
         }
         nStart = nTmp;
      }
      else if( szDst )
         *( *szDst + nDst++ ) = *( szSrc + nStart++ );
      else
         nStart++;
   }

   if( szDst )
      *( *szDst + nDst ) = '\0';
   return fValid;
}

/* parse into pArr if ! NULL  *_or_*  Leto_VarDel() */
static void Leto_VarExprParse( LETOCONNECTION * pConnection, const char * szSrc, PHB_ITEM pArr, HB_BOOL fOnlySynVar )
{
   HB_SIZE  nStart = 0, nLen;
   PHB_ITEM pSub;
   PHB_DYNS pDyns;
   PHB_ITEM pRefValue;
   char *   ptr, * szUpper;
   char     cChar;
   char     szGroup[ HB_SYMBOL_NAME_LEN + 1 ];
   char     szVar[ HB_SYMBOL_NAME_LEN + 1 ];

   szUpper = hb_strupr( hb_strdup( szSrc ) );
   while( ( ptr = strstr( szUpper + nStart, "LETO_VARGET(" ) ) != NULL )
   {
      *szGroup = '\0';
      *szVar = '\0';
      nStart += ( ptr - ( szUpper + nStart ) ) + 12;
      do
      {
         cChar = *( szUpper + nStart );
         if( ! cChar || cChar == '\'' || cChar == '"' )
            break;
         nStart++;
      } while( HB_TRUE );
      if( cChar )
         ptr = strchr( szUpper + ++nStart, cChar );
      else
         ptr = NULL;
      if( ptr )
      {
         nLen = ptr - ( szUpper + nStart );
         if( nLen > HB_SYMBOL_NAME_LEN )
            continue;
         memcpy( szGroup, szUpper + nStart, nLen );
         szGroup[ nLen ] = '\0';
         nStart += nLen + 1;

         do
         {
            cChar = *( szUpper + nStart );
            if( ! cChar || cChar == '\'' || cChar == '"' )
               break;
            nStart++;
         } while( HB_TRUE );
         if( cChar )
            ptr = strchr( szUpper + ++nStart, cChar );
         else
            ptr = NULL;
         if( ptr )
         {
            nLen = ptr - ( szUpper + nStart );
            if( nLen > HB_SYMBOL_NAME_LEN )
               continue;
            memcpy( szVar, szUpper + nStart, nLen );
            szVar[ nLen ] = '\0';
            nStart += nLen + 1;
            if( ! pArr )
            {
               if( pConnection && LetoVarDel( pConnection, szGroup, szVar ) )
                  leto_ClearVarCache();
            }
            else  /* collect into return array */
            {
               pDyns = hb_dynsymFind( szVar );
               if( pDyns && hb_dynsymIsMemvar( pDyns ) )
                  pRefValue = hb_memvarGetValueBySym( pDyns );
               else
                  pRefValue = NULL;
               if( ! pRefValue ? ! fOnlySynVar : HB_TRUE )
               {
                  if( pRefValue && ( hb_itemType( pRefValue ) & LETOVAR_TYPES ) )
                  {
                     PHB_ITEM pClown;
                     pSub = hb_itemArrayNew( 4 );
                     pClown = hb_arrayGetItemPtr( pSub, 3 );
                     hb_itemCloneTo( pClown, pRefValue );
                     hb_arraySetSymbol( pSub, 4, ( PHB_SYMB ) pDyns );
                  }
                  else
                     pSub = hb_itemArrayNew( 2 );
                  hb_arraySetC( pSub, 1, szGroup );
                  hb_arraySetC( pSub, 2, szVar );
                  hb_arrayAdd( pArr, pSub );
                  hb_itemRelease( pSub );
               }
            }
         }
      }
   }
   if( szUpper )
      hb_xfree( szUpper );
}

/* if type is different, return sync is 'TRUE' aka do not sync in that case */
static HB_BOOL Leto_VarExprIsSync( PHB_ITEM pRef, PHB_ITEM pArr )
{
   HB_BOOL fSync = HB_TRUE;
   HB_SIZE nLen;
   HB_TYPE nType;

   if( ! pRef || ! pArr )
      return fSync;
   else if( ( nType = hb_itemType( pRef ) ) != hb_itemType( pArr ) )
   {
      if( ( nType & ( HB_IT_INTEGER | HB_IT_LONG ) ) && ( hb_itemType( pArr ) & ( HB_IT_INTEGER | HB_IT_LONG ) ) )
         nType = HB_IT_LONG;
      else
         return fSync;
   }

   switch( nType )
   {
      case HB_IT_STRING:
         nLen = hb_itemGetCLen( pRef );
         fSync = hb_itemGetCLen( pArr ) == nLen;
         if( fSync && nLen )
            fSync = ! memcmp( hb_itemGetCPtr( pRef ), hb_itemGetCPtr( pArr ), nLen );
         break;

      case HB_IT_INTEGER:
         fSync = hb_itemGetNI( pRef ) == hb_itemGetNI( pArr );
         break;

      case HB_IT_LONG:
         fSync = hb_itemGetNL( pRef ) == hb_itemGetNL( pArr );
         break;

      case HB_IT_DATE:
         fSync = hb_itemGetDL( pRef ) == hb_itemGetDL( pArr );
         break;

      case HB_IT_LOGICAL:
         fSync = hb_itemGetL( pRef ) == hb_itemGetL( pArr );
         break;

      case HB_IT_DOUBLE:
         fSync = hb_itemGetND( pRef ) == hb_itemGetND( pArr );
         break;
      case HB_IT_TIMESTAMP:
         fSync = hb_itemGetTD( pRef ) == hb_itemGetTD( pArr );
         break;
      case HB_IT_ARRAY:
         nLen = hb_arrayLen( pRef );
         fSync = hb_arrayLen( pArr ) == nLen;
         if( fSync )
         {
            while( nLen )
            {
               fSync = Leto_VarExprIsSync( hb_arrayGetItemPtr( pRef, nLen ), hb_arrayGetItemPtr( pArr, nLen ) );
               if( ! fSync )
                  break;
               nLen--;
            }
         }
         break;
   }

   return fSync;
}

/* without incrementing reference counters of pSrc */
static void Leto_VarExprClone( PHB_ITEM pDst, PHB_ITEM pSrc )
{
   switch( hb_itemType( pSrc ) )
   {
      case HB_IT_STRING:
         hb_itemPutCL( pDst, hb_itemGetCPtr( pSrc ), hb_itemGetCLen( pSrc ) );
         break;

      case HB_IT_INTEGER:
         hb_itemPutNI( pDst, hb_itemGetNI( pSrc ) );
         break;

      case HB_IT_LONG:
         hb_itemPutNL( pDst, hb_itemGetNL( pSrc ) );
         break;

      case HB_IT_DATE:
         hb_itemPutDL( pDst,  hb_itemGetDL( pSrc ) );
         break;

      case HB_IT_LOGICAL:
         hb_itemPutL( pDst, hb_itemGetL( pSrc ) );
         break;

      case HB_IT_DOUBLE:
         hb_itemPutND( pDst, hb_itemGetND( pSrc ) );
         break;
      case HB_IT_TIMESTAMP:
         hb_itemPutTD( pDst, hb_itemGetTD( pSrc ) );
         break;
      case HB_IT_ARRAY:
         hb_arrayCloneTo( pDst, pSrc );
         break;
   }
}

LETOSPLIT_GLOBAL HB_ERRCODE Leto_VarExprSync( LETOCONNECTION * pConnection, PHB_ITEM pArr, HB_BOOL fReSync )
{
   HB_ERRCODE errCode = HB_FAILURE;

   if( pConnection && pArr && ( hb_itemType( pArr ) & HB_IT_ARRAY ) )
   {
      HB_SIZE  n = 0;
      HB_UINT  uiRes = 0;
      HB_SIZE  nLen = hb_arrayLen( pArr );
      PHB_ITEM pSub, pRefValue, pValue;
      PHB_DYNS pDyns;

      while( ++n <= nLen )
      {
         pSub = hb_arrayGetItemPtr( pArr, n );  /* { pGroup, pVar, pValue } */
         if( ( hb_itemType( pSub ) & HB_IT_ARRAY ) && hb_arrayLen( pSub ) >= 3 &&
             ( hb_itemType( hb_arrayGetItemPtr( pSub, 1 ) ) & HB_IT_STRING ) &&
             ( hb_itemType( hb_arrayGetItemPtr( pSub, 2 ) ) & HB_IT_STRING ) )
         {
            if( hb_arrayLen( pSub ) >= 4 && ( hb_itemType( hb_arrayGetItemPtr( pSub, 4 ) ) & HB_IT_SYMBOL ) )
               pDyns = ( PHB_DYNS ) hb_arrayGetSymbol( pSub, 4 );
            else
            {
               pDyns = hb_dynsymFindName( hb_arrayGetCPtr( pSub, 2 ) );
               if( pDyns && ! hb_dynsymIsMemvar( pDyns ) )
                  pDyns = NULL;
            }
            if( pDyns )
            {
               pRefValue = hb_memvarGetValueBySym( pDyns );
               if( ! fReSync )
               {
                  pValue = hb_arrayGetItemPtr( pSub, 3 );
                  if( ! Leto_VarExprIsSync( pRefValue, pValue ) )
                  {
                     Leto_VarSet( pConnection, hb_arrayGetCPtr( pSub, 1 ), hb_arrayGetCPtr( pSub, 2 ), pRefValue, 0, NULL, &uiRes );
                     if( uiRes )
                     {
                        errCode = HB_SUCCESS;
                        Leto_VarExprClone( pValue, pRefValue );  /* like hb_itemCloneTo() */
                     }
                  }
               }
               else
               {
                  pValue = Leto_VarGet( pConnection, hb_arrayGetCPtr( pSub, 1 ), hb_arrayGetCPtr( pSub, 2 ) );
                  if( ! Leto_VarExprIsSync( pRefValue, pValue ) )
                  {
                     PHB_ITEM pClown = hb_arrayGetItemPtr( pSub, 3 );
                     errCode = HB_SUCCESS;
                     hb_itemCloneTo( pRefValue, pValue );
                     hb_itemCloneTo( pClown, pValue );
                  }
                  if( pValue )
                     hb_itemRelease( pValue );
               }
            }
         }
      }
   }

   return errCode;
}

/* pArr{ { pGroup, pVar, pValue } } */
LETOSPLIT_GLOBAL HB_ERRCODE Leto_VarExprClear( LETOCONNECTION * pConnection, PHB_ITEM pArr )
{
   HB_ERRCODE errCode = HB_SUCCESS;

   if( pConnection && pArr && ( hb_itemType( pArr ) & HB_IT_ARRAY ) )
   {
      HB_SIZE  nLen = hb_arrayLen( pArr );
      HB_SIZE  n = 0;
      PHB_ITEM pSub;

      while( ++n <= nLen )
      {
         pSub = hb_arrayGetItemPtr( pArr, n );
         if( ( hb_itemType( pSub ) & HB_IT_ARRAY ) && hb_arrayLen( pSub ) >= 2 &&
             ( hb_itemType( hb_arrayGetItemPtr( pSub, 1 ) ) & HB_IT_STRING ) &&
             ( hb_itemType( hb_arrayGetItemPtr( pSub, 2 ) ) & HB_IT_STRING ) )
         {
            if( LetoVarDel( pConnection, hb_arrayGetCPtr( pSub, 1 ), hb_arrayGetCPtr( pSub, 2 ) ) )
               leto_ClearVarCache();
         }
         else
            errCode = HB_FAILURE;
      }
   }

   return errCode;
}

/* search for PRIVATE/ PUBLIC var in expression; unique replace them with Leto_VarGet();
 * call Leto_VarCreate() with LETO_VCREAT | LETO_VOWN flag for them */
static void LETO_VAREXPRCREATE_impl( void );
HB_FUNC( LETO_VAREXPRCREATE )
{
   leto_mtxLockCurrent();
   LETO_VAREXPRCREATE_impl();
   leto_TraceFn( "leto_varexprcreate" );
   leto_mtxUnlockArea();
}
static void LETO_VAREXPRCREATE_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   const char *     szSrc = hb_parclen( 1 ) ? hb_parc( 1 ) : NULL;
   char *           szDst = NULL;
   PHB_ITEM         pArr;

   if( pCurrentConn && szSrc )
   {
      szDst = ( char * ) hb_xgrab( hb_parclen( 1 ) + 1 );
      pArr = hb_itemArrayNew( 0 );
      Leto_VarExprCreate( pCurrentConn, szSrc, hb_parclen( 1 ), &szDst, pArr );

      if( HB_ISBYREF( 2 ) )
         hb_itemParamStoreRelease( 2, pArr );
      else
         hb_itemRelease( pArr );
      hb_retc_buffer( szDst );

      return;
   }

   hb_retc_null();
}

/* search for LETO_VARGET in expression and return 2-dim array about them */
static void LETO_VAREXPRVARS_impl( void );
HB_FUNC( LETO_VAREXPRVARS )
{
   leto_mtxLockCurrent();
   LETO_VAREXPRVARS_impl();
   leto_TraceFn( "leto_varexprvars" );
   leto_mtxUnlockArea();
}
static void LETO_VAREXPRVARS_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   const char *     szSrc = hb_parclen( 1 ) ? hb_parc( 1 ) : NULL;
   HB_BOOL          fOnlySynVar = hb_parldef( 2, 0 );
   PHB_ITEM         pArr = hb_itemArrayNew( 0 );

   if( pCurrentConn && szSrc )
      Leto_VarExprParse( pCurrentConn, szSrc, pArr, fOnlySynVar );

   hb_itemReturnRelease( pArr );
}

/* search for LETO_VARGET in expression and call Leto_VarDel() for them */
static void LETO_VAREXPRCLEAR_impl( void );
HB_FUNC( LETO_VAREXPRCLEAR )
{
   leto_mtxLockCurrent();
   LETO_VAREXPRCLEAR_impl();
   leto_TraceFn( "leto_varexprclear" );
   leto_mtxUnlockArea();
}
static void LETO_VAREXPRCLEAR_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   const char *     szSrc = hb_parclen( 1 ) ? hb_parc( 1 ) : NULL;
   PHB_ITEM         pArr = hb_param( 1, HB_IT_ARRAY );
   HB_BOOL          fOnlySynVar = hb_parldef( 2, 0 );

   if( pCurrentConn && ( szSrc || pArr ) )
   {
      if( szSrc )
         Leto_VarExprParse( pCurrentConn, szSrc, NULL, fOnlySynVar );
      else if( pArr )
         Leto_VarExprClear( pCurrentConn, pArr );
      hb_retl( HB_TRUE );
   }
   else
      hb_retl( HB_FALSE );
}

/* two way sync PRIVATE/ PUBLIC variables with Leto_Var's; array collected by LETO_EXPRVARS */
static void LETO_VAREXPRSYNC_impl( void );
HB_FUNC( LETO_VAREXPRSYNC )
{
   leto_mtxLockCurrent();
   LETO_VAREXPRSYNC_impl();
   leto_TraceFn( "leto_varexprsync" );
   leto_mtxUnlockArea();
}
static void LETO_VAREXPRSYNC_impl( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();
   PHB_ITEM         pArr = hb_param( 1, HB_IT_ARRAY );
   HB_BOOL          fReSync = hb_parldef( 2, 0 );
   HB_BOOL          fSuccess = HB_FALSE;

   if( pCurrentConn && pArr )
      fSuccess = Leto_VarExprSync( pCurrentConn, pArr, fReSync ) == HB_SUCCESS;

   hb_retl( fSuccess );
}
#ifdef LETO_SMBSERVER
   HB_BOOL LetoSetExclAddr( const char * szServer, int iPort, LETOCONNECTION * pConnection );
#endif

static void LETO_SMBSERVER_impl( void );
HB_FUNC( LETO_SMBSERVER )
{
   leto_mtxLock();
   LETO_SMBSERVER_impl();
   leto_TraceFn( "leto_smbserver" );
   leto_mtxUnlock();
}
static void LETO_SMBSERVER_impl( void )
{
#ifdef LETO_SMBSERVER
   static char s_szSMBServer[ 64 ] = { 0 };

   if( hb_parclen( 1 ) && HB_ISNUM( 2 ) )
   {
      LETOCONNECTION * pCurrentConn;
      HB_BOOL          fSet;

      memset( s_szSMBServer, 0, 64 );
      sprintf( s_szSMBServer, "//%.40s:%d/", hb_parc( 1 ), hb_parni( 2 ) );

      if( HB_ISNUM( 3 ) && hb_parni( 3 ) >= 0 )
         pCurrentConn = letoGetCurrConn();
      else
         pCurrentConn = NULL;
      fSet = LetoSetExclAddr( hb_parc( 1 ), hb_parni( 2 ), pCurrentConn );
      hb_retl( fSet );
   }
   else
      hb_retc( s_szSMBServer );
#else
   hb_retc_null();
#endif
}
