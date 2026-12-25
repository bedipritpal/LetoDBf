/*
 * LETOF_VF*() -- Harbour's hb_vf*() file API on files at the LetoDBf server
 *
 * A Harbour file driver ( HB_FILE_FUNCS ) for names with the prefix "letof:".
 * Harbour's own hb_vf*() functions, FOpen() and every other user of the
 * Harbour file API work with such a name on the server files:
 *
 *    letof:path/name.ext                    at the current connection
 *    letof<n>:path/name.ext                 at connection n ( as leto_Connect() returned it )
 *    letof://host:port/path/name.ext        at that, already open, connection
 *
 * Paths are relative to the server DataPath and cannot leave it. The server
 * option EnableFileFunc = 1 must be set ( else every call fails with FError 100 ).
 *
 * The driver is registered when the LETO RDD starts ( REQUEST LETO ), so plain
 * hb_vf*() calls work on "letof:" names as well.
 *
 * The LETOF_VF*() functions run Harbour's own HB_VF*(), so arguments, return
 * values and FError() are those of Harbour, with two additions ( as OADS_F*() ):
 *  - an optional first argument: the connection, as leto_Connect() returned it;
 *    left out, the current connection ( Leto_SetCurrentConnection() ) is used
 *  - names need no prefix: a plain name, e.g. "C:\app\data\x.dbf", is a server
 *    name at that connection ( "letof<n>:" is added ), jailed into DataPath
 * LETOF_VFTEMPFILE() creates the file at the server. Local files: plain hb_vf*().
 * They are named LETOF_VF* to keep them apart from LetoDBf's own LETO_F*().
 *
 * Open files belong to the connection, and the connection to its thread:
 * use a file in the thread that opened it. FXO_DEFAULTS ( SET DEFAULT/ PATH )
 * and the search paths of hb_vfOpen() are not used for remote names.
 *
 * Copyright 2026 Pritpal Bedi, for the LetoDBf fork
 * www - https://harbour.github.io/
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * As a special exception, the Harbour Project gives permission for
 * additional uses of the text contained in its release of Harbour.
 * See the header of source/client/letomgmn.c for the full text.
 */

#define _HB_FILE_IMPLEMENTATION_

#include "rddleto.h"
#include "hbapifs.h"
#include "hbapierr.h"
#include "hbvm.h"
#include "hbstack.h"

#if defined( HB_OS_WIN )
   #include <windows.h>
#else
   #include <unistd.h>
#endif

#if ! defined( __HARBOUR30__ )

#define LETOF_PREFIX      "letof:"
#define LETOF_PREFIX_LEN  6

typedef struct _HB_FILE
{
   const HB_FILE_FUNCS * pFuncs;
   unsigned int          uiConn;      /* index in the connection pool of the thread */
   HB_SOCKET             hSocket;     /* to see that the connection is still the same */
   HB_ULONG              ulId;        /* file id at server */
} HB_FILE;

typedef struct
{
   HB_ERRCODE uiError;
   HB_MAXINT  nA;
   HB_MAXINT  nB;
   char *     pData;
   HB_SIZE    nSize;
} LETOVF_REPLY;

static HB_FILE_FUNCS s_letoVfFuncs;
static HB_BOOL       s_fLetoVfRegistered = HB_FALSE;
static HB_CRITICAL_NEW( s_letoVfMtx );

static void letoVf_release( LETOVF_REPLY * pReply )
{
   if( pReply->pData )
      hb_xfree( pReply->pData );
   memset( pReply, 0, sizeof( LETOVF_REPLY ) );
}

static HB_MAXINT letoVf_num( const char ** pptr )
{
   const char * ptr = *pptr;
   HB_MAXINT    nVal = 0;
   HB_BOOL      fNeg = ( *ptr == '-' );

   if( fNeg )
      ptr++;
   while( *ptr >= '0' && *ptr <= '9' )
      nVal = nVal * 10 + ( *ptr++ - '0' );
   if( *ptr == ';' )
      ptr++;
   *pptr = ptr;

   return fNeg ? -nVal : nVal;
}

/* length of a "letof:" or "letof<n>:" prefix, 0 if none; *piConn = n or -1 */
static int letoVf_prefix( const char * pszName, int * piConn )
{
   int iLen, iConn = -1;

   if( ! pszName )
      return 0;
   for( iLen = 0; iLen < LETOF_PREFIX_LEN - 1; iLen++ )  /* "letof" */
   {
      if( HB_TOLOWER( ( HB_UCHAR ) pszName[ iLen ] ) != LETOF_PREFIX[ iLen ] )
         return 0;
   }
   if( pszName[ iLen ] >= '0' && pszName[ iLen ] <= '9' )
   {
      iConn = 0;
      while( pszName[ iLen ] >= '0' && pszName[ iLen ] <= '9' )
      {
         if( iConn > 99999 )
            return 0;
         iConn = iConn * 10 + ( pszName[ iLen++ ] - '0' );
      }
   }
   if( pszName[ iLen ] != ':' )
      return 0;
   if( piConn )
      *piConn = iConn;
   return iLen + 1;
}

static HB_BOOL letoVf_accept( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_prefix( pszName, NULL ) > 0;
}

/* as leto_ConnectionFind(), but without making it the current connection */
static LETOCONNECTION * letoVf_find( const char * szAddr, int iPort )
{
   unsigned int ui, uiCount;

   letoGetCurrConn();  /* a thread without connection may get one now */
   uiCount = letoGetConnCount();
   for( ui = 0; ui < uiCount; ui++ )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( ui );

      if( pConnection->iPort == iPort && leto_ConnectionMine( pConnection ) &&
          ( ( pConnection->pAddr && ! strcmp( pConnection->pAddr, szAddr ) ) ||
            ( pConnection->pAddrDNS && ! strcmp( pConnection->pAddrDNS, szAddr ) ) ) )
         return pConnection;
   }
   return NULL;
}

/* "letof:" name --> connection and server path ( HB_PATH_MAX ) */
static LETOCONNECTION * letoVf_resolve( const char * pszName, char * szPath )
{
   LETOCONNECTION * pConnection;
   char szAddr[ 96 ];
   int  iPort = 0;
   int  iConn = -1, iPrefix = letoVf_prefix( pszName, &iConn );

   if( ! iPrefix )
      return NULL;
   pszName += iPrefix;

   if( iConn >= 0 )  /* "letof<n>:" connection number, as leto_Connect() returned it */
   {
      pConnection = ( unsigned int ) iConn < letoGetConnCount() ? letoGetConnPool( ( unsigned int ) iConn ) : NULL;
      hb_strncpy( szPath, pszName, HB_PATH_MAX - 1 );
   }
   else if( pszName[ 0 ] == '/' && pszName[ 1 ] == '/' )
   {
      if( ! leto_getIpFromPath( pszName, szAddr, &iPort, szPath ) )
         return NULL;
      pConnection = letoVf_find( szAddr, iPort );  /* no new connection here */
   }
   else
   {
      pConnection = letoGetCurrConn();
      hb_strncpy( szPath, pszName, HB_PATH_MAX - 1 );
   }
   if( pConnection && ! pConnection->pAddr )
      pConnection = NULL;
   if( pConnection )
   {
      leto_BeautifyPath( szPath, 0 );
      if( strchr( szPath, ';' ) )  /* field separator of the protocol */
         pConnection = NULL;
   }

   return pConnection;
}

static LETOCONNECTION * letoVf_conn( PHB_FILE pFile )
{
   if( pFile->uiConn < letoGetConnCount() )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( pFile->uiConn );

      if( pConnection && pConnection->pAddr && pConnection->hSocket == pFile->hSocket )
         return pConnection;
   }
   return NULL;
}

/* one request, answer in pReply; HB_FALSE if no answer ( error set ) */
static HB_BOOL letoVf_call( LETOCONNECTION * pConnection, int iOp, HB_ULONG ulId, HB_MAXINT nA, HB_MAXINT nB,
                            HB_FATTR nFlags, const char * szPath1, const char * szPath2,
                            const void * pData, HB_SIZE nLen, LETOVF_REPLY * pReply )
{
   char *       szHead;
   HB_SIZE      nHead;
   HB_ULONG     ulData;
   long         lRes;
   HB_BOOL      fOk = HB_FALSE;
   HB_ERRCODE   uiError = 21;  /* device not ready: no answer */

   memset( pReply, 0, sizeof( LETOVF_REPLY ) );
   if( ! pConnection )
   {
      hb_fsSetError( 6 );
      return HB_FALSE;
   }
   if( ! szPath1 )
      szPath1 = "";
   if( ! szPath2 )
      szPath2 = "";
   if( strchr( szPath1, ';' ) || strchr( szPath2, ';' ) || nLen > LETOVF_CHUNK_MAX )
   {
      hb_fsSetError( 87 );
      return HB_FALSE;
   }

   nHead = strlen( szPath1 ) + strlen( szPath2 ) + 96;
   szHead = ( char * ) hb_xgrab( nHead );
   nHead = ( HB_SIZE ) hb_snprintf( szHead, nHead, "%c;%d;%lu;%" PFHL "d;%" PFHL "d;%lu;%s;%s;", LETOCMD_vf, iOp,
                                    ulId, nA, nB, ( unsigned long ) nFlags, szPath1, szPath2 );

   leto_mtxLock();
   pConnection->iError = 0;
   ulData = leto_CryptText( pConnection, ( const char * ) pData, ( HB_ULONG ) nLen, ( HB_ULONG ) nHead );
   if( ! pConnection->iError )
   {
      memcpy( pConnection->pBufCrypt, szHead, nHead );
      lRes = leto_DataSendRecv( pConnection, pConnection->pBufCrypt, ( unsigned long ) ( nHead + ulData ) );
      if( lRes > 4 && pConnection->szBuffer[ 0 ] == '+' )
      {
         const char *  ptr = pConnection->szBuffer + 1;
         const char *  pDec;
         unsigned long ulLen = 0;

         pReply->uiError = ( HB_ERRCODE ) letoVf_num( &ptr );
         pReply->nA = letoVf_num( &ptr );
         pReply->nB = letoVf_num( &ptr );
         if( ptr + 4 <= pConnection->szBuffer + lRes )
         {
            pDec = leto_DecryptText( pConnection, &ulLen, ( char * ) HB_UNCONST( ptr ) );
            if( ulLen )
            {
               pReply->pData = ( char * ) hb_xgrab( ulLen + 1 );
               memcpy( pReply->pData, pDec, ulLen );
               pReply->pData[ ulLen ] = '\0';
               pReply->nSize = ulLen;
            }
         }
         uiError = pReply->uiError;
         fOk = HB_TRUE;
      }
   }
   else
      uiError = 8;  /* too big */
   leto_mtxUnlock();
   hb_xfree( szHead );

   hb_fsSetError( uiError );
   return fOk;
}

static HB_BOOL letoVf_named( int iOp, const char * pszName, const char * pszSecond, HB_MAXINT nA, HB_MAXINT nB,
                             HB_FATTR nFlags, LETOVF_REPLY * pReply )
{
   char szPath1[ HB_PATH_MAX ], szPath2[ HB_PATH_MAX ];
   LETOCONNECTION * pConnection = letoVf_resolve( pszName, szPath1 );

   szPath2[ 0 ] = '\0';
   if( ! pConnection )
   {
      memset( pReply, 0, sizeof( LETOVF_REPLY ) );
      hb_fsSetError( 3 );
      return HB_FALSE;
   }
   if( pszSecond && letoVf_resolve( pszSecond, szPath2 ) != pConnection )
   {
      memset( pReply, 0, sizeof( LETOVF_REPLY ) );
      hb_fsSetError( 17 );  /* not same device */
      return HB_FALSE;
   }
   return letoVf_call( pConnection, iOp, 0, nA, nB, nFlags, szPath1, szPath2, NULL, 0, pReply );
}

static HB_BOOL letoVf_bool( int iOp, const char * pszName, const char * pszSecond, HB_MAXINT nA, HB_MAXINT nB, HB_FATTR nFlags )
{
   LETOVF_REPLY r;
   HB_BOOL      fResult = HB_FALSE;

   if( letoVf_named( iOp, pszName, pszSecond, nA, nB, nFlags, &r ) )
   {
      fResult = r.nA != 0;
      letoVf_release( &r );
   }
   return fResult;
}

static HB_BOOL letoVf_exists( PHB_FILE_FUNCS pFuncs, const char * pszName, char * pRetPath )
{
   HB_BOOL fResult = letoVf_bool( LETOVF_EXISTS, pszName, NULL, 0, 0, 0 );

   HB_SYMBOL_UNUSED( pFuncs );
   if( fResult && pRetPath )
      hb_strncpy( pRetPath, pszName, HB_PATH_MAX - 1 );
   return fResult;
}

static HB_BOOL letoVf_delete( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_ERASE, pszName, NULL, 0, 0, 0 );
}

static HB_BOOL letoVf_rename( PHB_FILE_FUNCS pFuncs, const char * pszName, const char * pszNewName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_RENAME, pszName, pszNewName, 0, 0, 0 );
}

static HB_BOOL letoVf_copy( PHB_FILE_FUNCS pFuncs, const char * pszSrc, const char * pszDst )
{
   char szPath[ HB_PATH_MAX ];

   HB_SYMBOL_UNUSED( pFuncs );
   /* both at the same server: copy there, else stream it through this client */
   if( letoVf_accept( pFuncs, pszDst ) && letoVf_resolve( pszDst, szPath ) == letoVf_resolve( pszSrc, szPath ) )
      return letoVf_bool( LETOVF_COPY, pszSrc, pszDst, 0, 0, 0 );
   return hb_fsCopy( pszSrc, pszDst );
}

static HB_BOOL letoVf_dirExists( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_DIREXISTS, pszName, NULL, 0, 0, 0 );
}

static HB_BOOL letoVf_dirMake( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_DIRMAKE, pszName, NULL, 0, 0, 0 );
}

static HB_BOOL letoVf_dirRemove( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_DIRREMOVE, pszName, NULL, 0, 0, 0 );
}

static double letoVf_dirSpace( PHB_FILE_FUNCS pFuncs, const char * pszName, HB_USHORT uiType )
{
   LETOVF_REPLY r;
   char         szPath[ HB_PATH_MAX ];
   double       dValue = 0;

   HB_SYMBOL_UNUSED( pFuncs );
   if( letoVf_call( letoVf_resolve( pszName, szPath ), LETOVF_DIRSPACE, 0, 0, 0, uiType, szPath, NULL, NULL, 0, &r ) )
   {
      dValue = ( double ) r.nA;
      letoVf_release( &r );
   }
   return dValue;
}

static PHB_ITEM letoVf_directory( PHB_FILE_FUNCS pFuncs, const char * pszDirSpec, const char * pszAttr )
{
   LETOVF_REPLY r;
   char         szPath[ HB_PATH_MAX ];
   PHB_ITEM     pArray = NULL;

   HB_SYMBOL_UNUSED( pFuncs );
   if( letoVf_call( letoVf_resolve( pszDirSpec, szPath ), LETOVF_DIRECTORY, 0, 0, 0, 0, szPath, pszAttr, NULL, 0, &r ) )
   {
      if( r.pData && ( HB_SIZE ) r.nA == r.nSize )
      {
         const char * pBuf = r.pData;
         HB_SIZE      nSize = r.nSize;

         pArray = hb_itemDeserialize( &pBuf, &nSize );
         if( pArray && ! HB_IS_ARRAY( pArray ) )
         {
            hb_itemRelease( pArray );
            pArray = NULL;
         }
      }
      letoVf_release( &r );
   }
   return pArray ? pArray : hb_itemArrayNew( 0 );
}

static HB_BOOL letoVf_timeGet( PHB_FILE_FUNCS pFuncs, const char * pszName, long * plJulian, long * plMillisec )
{
   LETOVF_REPLY r;
   HB_BOOL      fResult = HB_FALSE;

   HB_SYMBOL_UNUSED( pFuncs );
   if( letoVf_named( LETOVF_TIMEGET, pszName, NULL, 0, 0, 0, &r ) )
   {
      fResult = r.nSize == 1 && r.pData[ 0 ] == '1';
      if( fResult )
      {
         *plJulian = ( long ) r.nA;
         *plMillisec = ( long ) r.nB;
      }
      letoVf_release( &r );
   }
   return fResult;
}

static HB_BOOL letoVf_timeSet( PHB_FILE_FUNCS pFuncs, const char * pszName, long lJulian, long lMillisec )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_TIMESET, pszName, NULL, lJulian, lMillisec, 0 );
}

static HB_BOOL letoVf_attrGet( PHB_FILE_FUNCS pFuncs, const char * pszName, HB_FATTR * pulAttr )
{
   LETOVF_REPLY r;
   HB_BOOL      fResult = HB_FALSE;

   HB_SYMBOL_UNUSED( pFuncs );
   if( letoVf_named( LETOVF_ATTRGET, pszName, NULL, 0, 0, 0, &r ) )
   {
      fResult = r.nA != 0;
      *pulAttr = ( HB_FATTR ) r.nB;
      letoVf_release( &r );
   }
   return fResult;
}

static HB_BOOL letoVf_attrSet( PHB_FILE_FUNCS pFuncs, const char * pszName, HB_FATTR ulAttr )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_ATTRSET, pszName, NULL, 0, 0, ulAttr );
}

static HB_BOOL letoVf_link( PHB_FILE_FUNCS pFuncs, const char * pszExisting, const char * pszNewName )
{
   HB_SYMBOL_UNUSED( pFuncs );
   return letoVf_bool( LETOVF_LINK, pszExisting, pszNewName, 0, 0, 0 );
}

static HB_BOOL letoVf_linkSym( PHB_FILE_FUNCS pFuncs, const char * pszTarget, const char * pszNewName )
{
   /* Harbour selects the driver by the target, so it is a "letof:" name; the new
      name is a "letof:" name at the same connection or a path relative to DataPath */
   char szTarget[ HB_PATH_MAX ], szPath[ HB_PATH_MAX ];
   LETOCONNECTION * pConnection = letoVf_resolve( pszTarget, szTarget );
   LETOVF_REPLY r;
   HB_BOOL      fResult = HB_FALSE;

   if( letoVf_accept( pFuncs, pszNewName ) )
   {
      if( letoVf_resolve( pszNewName, szPath ) != pConnection )
      {
         hb_fsSetError( 17 );
         return HB_FALSE;
      }
   }
   else
   {
      hb_strncpy( szPath, pszNewName ? pszNewName : "", HB_PATH_MAX - 1 );
      leto_BeautifyPath( szPath, 0 );
   }
   if( ! pConnection )
      hb_fsSetError( 3 );
   else if( letoVf_call( pConnection, LETOVF_LINKSYM, 0, 0, 0, 0, szTarget, szPath, NULL, 0, &r ) )
   {
      fResult = r.nA != 0;
      letoVf_release( &r );
   }
   return fResult;
}

static char * letoVf_linkRead( PHB_FILE_FUNCS pFuncs, const char * pszName )
{
   LETOVF_REPLY r;
   char *       szLink = NULL;

   HB_SYMBOL_UNUSED( pFuncs );
   if( letoVf_named( LETOVF_LINKREAD, pszName, NULL, 0, 0, 0, &r ) )
   {
      if( r.nA && r.pData )
      {
         szLink = r.pData;
         r.pData = NULL;
      }
      letoVf_release( &r );
   }
   return szLink;
}

static PHB_FILE letoVf_new( LETOCONNECTION * pConnection, HB_ULONG ulId )
{
   PHB_FILE pFile = ( PHB_FILE ) hb_xgrab( sizeof( HB_FILE ) );

   pFile->pFuncs = &s_letoVfFuncs;
   pFile->uiConn = pConnection->iConnection;
   pFile->hSocket = pConnection->hSocket;
   pFile->ulId = ulId;

   return pFile;
}

/* position of the extension in a name, or NULL */
static char * letoVf_extPos( char * szName )
{
   char * ptr = szName + strlen( szName );

   while( --ptr >= szName )
   {
      if( *ptr == '.' )
         return ptr;
      if( *ptr == '/' || *ptr == '\\' || *ptr == ':' )
         break;
   }
   return NULL;
}

static PHB_FILE letoVf_open( PHB_FILE_FUNCS pFuncs, const char * pszName, const char * pDefExt,
                             HB_FATTR nExFlags, const char * pPaths, PHB_ITEM pError )
{
   LETOCONNECTION * pConnection;
   char             szPath[ HB_PATH_MAX ];
   PHB_FILE         pFile = NULL;
   HB_BOOL          fExt = HB_FALSE;
   LETOVF_REPLY     r;

   HB_SYMBOL_UNUSED( pFuncs );
   HB_SYMBOL_UNUSED( pPaths );

   if( ( pConnection = letoVf_resolve( pszName, szPath ) ) == NULL )
      hb_fsSetError( 3 );
   else
   {
      if( pDefExt && *pDefExt )
      {
         char * pExt = letoVf_extPos( szPath );

         if( ! pExt || ( nExFlags & FXO_FORCEEXT ) )
         {
            if( pExt )
               *pExt = '\0';
            if( strlen( szPath ) + strlen( pDefExt ) < HB_PATH_MAX )
               strcat( szPath, pDefExt );
            fExt = HB_TRUE;
         }
      }
      if( letoVf_call( pConnection, LETOVF_OPEN, 0, 0, 0, nExFlags & ~( FXO_DEFAULTS | FXO_COPYNAME ),
                       szPath, NULL, NULL, 0, &r ) )
      {
         if( r.nA > 0 && ! r.uiError )
            pFile = letoVf_new( pConnection, ( HB_ULONG ) r.nA );
         letoVf_release( &r );
      }
   }

   if( pFile && fExt && ( nExFlags & FXO_COPYNAME ) && strlen( pszName ) < HB_PATH_MAX )
   {
      /* FXO_COPYNAME requires a writable HB_PATH_MAX buffer from the caller.
         Build the result separately so an oversized extension leaves it intact. */
      char szName[ HB_PATH_MAX ];
      char * pExt;

      hb_strncpy( szName, pszName, sizeof( szName ) - 1 );
      pExt = letoVf_extPos( szName );
      if( pExt )
         *pExt = '\0';
      if( strlen( szName ) + strlen( pDefExt ) < sizeof( szName ) )
      {
         strcat( szName, pDefExt );
         memcpy( ( char * ) HB_UNCONST( pszName ), szName, strlen( szName ) + 1 );
      }
   }

   if( pError )
   {
      hb_errPutFileName( pError, pszName );
      if( ! pFile )
      {
         hb_errPutOsCode( pError, hb_fsError() );
         hb_errPutGenCode( pError, ( HB_ERRCODE ) ( ( nExFlags & FXO_TRUNCATE ) ? EG_CREATE : EG_OPEN ) );
      }
   }

   return pFile;
}

static void letoVf_close( PHB_FILE pFile )
{
   LETOVF_REPLY r;

   if( letoVf_call( letoVf_conn( pFile ), LETOVF_CLOSE, pFile->ulId, 0, 0, 0, NULL, NULL, NULL, 0, &r ) )
      letoVf_release( &r );
   hb_xfree( pFile );
}

static HB_BOOL letoVf_lock( PHB_FILE pFile, HB_FOFFSET nStart, HB_FOFFSET nLen, int iType )
{
   LETOVF_REPLY r;
   HB_BOOL      fResult = HB_FALSE;
   int          iWait = 10;  /* ms */

   for( ;; )
   {
      HB_ERRCODE uiError = 0;

      if( ! letoVf_call( letoVf_conn( pFile ), LETOVF_LOCK, pFile->ulId, nStart, nLen,
                         ( HB_FATTR ) ( iType & ~FLX_WAIT ), NULL, NULL, NULL, 0, &r ) )
         break;
      fResult = r.nA != 0;
      uiError = r.uiError;
      letoVf_release( &r );
      /* the server never waits; FLX_WAIT repeats here while the region is busy */
      if( fResult || ! ( iType & FLX_WAIT ) || ( iType & FL_MASK ) == FL_UNLOCK ||
          ( uiError != 0 && uiError != 5 && uiError != 32 && uiError != 33 ) || hb_vmRequestQuery() != 0 )
         break;
      /* ask less often the longer it takes: many waiters would keep the server busy with refusals */
      hb_vmUnlock();
#if defined( HB_OS_WIN )
      Sleep( ( DWORD ) iWait );
#else
      usleep( iWait * 1000 );
#endif
      hb_vmLock();
      iWait = HB_MIN( iWait + iWait / 5, 500 );
   }
   return fResult;
}

static int letoVf_lockTest( PHB_FILE pFile, HB_FOFFSET nStart, HB_FOFFSET nLen, int iType )
{
   LETOVF_REPLY r;
   int          iResult = -1;

   if( letoVf_call( letoVf_conn( pFile ), LETOVF_LOCKTEST, pFile->ulId, nStart, nLen, ( HB_FATTR ) iType,
                    NULL, NULL, NULL, 0, &r ) )
   {
      iResult = ( int ) r.nA;
      letoVf_release( &r );
   }
   return iResult;
}

static HB_SIZE letoVf_readAny( PHB_FILE pFile, void * buffer, HB_SIZE nSize, HB_FOFFSET nOffset, HB_BOOL fAt )
{
   HB_SIZE nDone = 0;

   do
   {
      HB_SIZE      nAsk = nSize - nDone > LETOVF_CHUNK_MAX ? LETOVF_CHUNK_MAX : nSize - nDone;
      HB_SIZE      nGot;
      LETOVF_REPLY r;

      if( ! letoVf_call( letoVf_conn( pFile ), fAt ? LETOVF_READAT : LETOVF_READ, pFile->ulId, ( HB_MAXINT ) nAsk,
                         ( HB_MAXINT ) ( nOffset + ( HB_FOFFSET ) nDone ), 0, NULL, NULL, NULL, 0, &r ) )
         return nDone ? nDone : ( HB_SIZE ) FS_ERROR;
      if( r.nA < 0 || r.nSize > nAsk )
      {
         letoVf_release( &r );
         return nDone ? nDone : ( HB_SIZE ) FS_ERROR;
      }
      nGot = r.nSize;
      if( nGot )
         memcpy( ( char * ) buffer + nDone, r.pData, nGot );
      letoVf_release( &r );
      nDone += nGot;
      if( nGot < nAsk )
         break;
   }
   while( nDone < nSize );

   return nDone;
}

static HB_SIZE letoVf_writeAny( PHB_FILE pFile, const void * buffer, HB_SIZE nSize, HB_FOFFSET nOffset, HB_BOOL fAt )
{
   HB_SIZE nDone = 0;

   do  /* nSize == 0 once: FWrite( h, "" ) truncates at the position */
   {
      HB_SIZE      nPut = nSize - nDone > LETOVF_CHUNK_MAX ? LETOVF_CHUNK_MAX : nSize - nDone;
      HB_SIZE      nWritten;
      LETOVF_REPLY r;

      if( ! letoVf_call( letoVf_conn( pFile ), fAt ? LETOVF_WRITEAT : LETOVF_WRITE, pFile->ulId, 0,
                         ( HB_MAXINT ) ( nOffset + ( HB_FOFFSET ) nDone ), 0, NULL, NULL,
                         nPut ? ( const char * ) buffer + nDone : NULL, nPut, &r ) )
         return nDone ? nDone : ( HB_SIZE ) FS_ERROR;
      if( r.nA < 0 || ( HB_SIZE ) r.nA > nPut )
      {
         letoVf_release( &r );
         return nDone ? nDone : ( HB_SIZE ) FS_ERROR;
      }
      nWritten = ( HB_SIZE ) r.nA;
      letoVf_release( &r );
      nDone += nWritten;
      if( nWritten < nPut )
         break;
   }
   while( nDone < nSize );

   return nDone;
}

static HB_SIZE letoVf_read( PHB_FILE pFile, void * buffer, HB_SIZE nSize, HB_MAXINT nTimeout )
{
   HB_SYMBOL_UNUSED( nTimeout );
   return letoVf_readAny( pFile, buffer, nSize, 0, HB_FALSE );
}

static HB_SIZE letoVf_write( PHB_FILE pFile, const void * buffer, HB_SIZE nSize, HB_MAXINT nTimeout )
{
   HB_SYMBOL_UNUSED( nTimeout );
   return letoVf_writeAny( pFile, buffer, nSize, 0, HB_FALSE );
}

static HB_SIZE letoVf_readAt( PHB_FILE pFile, void * buffer, HB_SIZE nSize, HB_FOFFSET nOffset )
{
   return letoVf_readAny( pFile, buffer, nSize, nOffset, HB_TRUE );
}

static HB_SIZE letoVf_writeAt( PHB_FILE pFile, const void * buffer, HB_SIZE nSize, HB_FOFFSET nOffset )
{
   return letoVf_writeAny( pFile, buffer, nSize, nOffset, HB_TRUE );
}

static HB_MAXINT letoVf_handleOp( PHB_FILE pFile, int iOp, HB_MAXINT nA, HB_FATTR nFlags, HB_MAXINT nDefault )
{
   LETOVF_REPLY r;
   HB_MAXINT    nResult = nDefault;

   if( letoVf_call( letoVf_conn( pFile ), iOp, pFile->ulId, nA, 0, nFlags, NULL, NULL, NULL, 0, &r ) )
   {
      nResult = r.nA;
      letoVf_release( &r );
   }
   return nResult;
}

static HB_BOOL letoVf_truncAt( PHB_FILE pFile, HB_FOFFSET nOffset )
{
   return letoVf_handleOp( pFile, LETOVF_TRUNC, ( HB_MAXINT ) nOffset, 0, 0 ) != 0;
}

static HB_FOFFSET letoVf_seek( PHB_FILE pFile, HB_FOFFSET nOffset, HB_USHORT uiFlags )
{
   return ( HB_FOFFSET ) letoVf_handleOp( pFile, LETOVF_SEEK, ( HB_MAXINT ) nOffset, uiFlags, 0 );
}

static HB_FOFFSET letoVf_size( PHB_FILE pFile )
{
   return ( HB_FOFFSET ) letoVf_handleOp( pFile, LETOVF_SIZE, 0, 0, 0 );
}

static HB_BOOL letoVf_eof( PHB_FILE pFile )
{
   return letoVf_handleOp( pFile, LETOVF_EOF, 0, 0, 1 ) != 0;
}

static void letoVf_flush( PHB_FILE pFile, HB_BOOL fDirty )
{
   HB_SYMBOL_UNUSED( pFile );
   HB_SYMBOL_UNUSED( fDirty );
}

static void letoVf_commit( PHB_FILE pFile )
{
   letoVf_handleOp( pFile, LETOVF_COMMIT, 0, 0, 0 );
}

static HB_BOOL letoVf_configure( PHB_FILE pFile, int iIndex, PHB_ITEM pValue )
{
   HB_SYMBOL_UNUSED( pFile );
   if( iIndex == 7 )  /* HB_VF_IONAME */
   {
      hb_itemPutC( pValue, "LETOF:" );
      return HB_TRUE;
   }
   return HB_FALSE;
}

static HB_FHANDLE letoVf_handle( PHB_FILE pFile )
{
   HB_SYMBOL_UNUSED( pFile );
   return FS_ERROR;
}

void letof_vfRegister( void )
{
   hb_threadEnterCriticalSection( &s_letoVfMtx );
   if( ! s_fLetoVfRegistered )
   {
      s_letoVfFuncs.Accept    = letoVf_accept;
      s_letoVfFuncs.Exists    = letoVf_exists;
      s_letoVfFuncs.Delete    = letoVf_delete;
      s_letoVfFuncs.Rename    = letoVf_rename;
      s_letoVfFuncs.Copy      = letoVf_copy;
      s_letoVfFuncs.DirExists = letoVf_dirExists;
      s_letoVfFuncs.DirMake   = letoVf_dirMake;
      s_letoVfFuncs.DirRemove = letoVf_dirRemove;
      s_letoVfFuncs.DirSpace  = letoVf_dirSpace;
      s_letoVfFuncs.Directory = letoVf_directory;
      s_letoVfFuncs.TimeGet   = letoVf_timeGet;
      s_letoVfFuncs.TimeSet   = letoVf_timeSet;
      s_letoVfFuncs.AttrGet   = letoVf_attrGet;
      s_letoVfFuncs.AttrSet   = letoVf_attrSet;
      s_letoVfFuncs.Link      = letoVf_link;
      s_letoVfFuncs.LinkSym   = letoVf_linkSym;
      s_letoVfFuncs.LinkRead  = letoVf_linkRead;
      s_letoVfFuncs.Open      = letoVf_open;
      s_letoVfFuncs.Close     = letoVf_close;
      s_letoVfFuncs.Lock      = letoVf_lock;
      s_letoVfFuncs.LockTest  = letoVf_lockTest;
      s_letoVfFuncs.Read      = letoVf_read;
      s_letoVfFuncs.Write     = letoVf_write;
      s_letoVfFuncs.ReadAt    = letoVf_readAt;
      s_letoVfFuncs.WriteAt   = letoVf_writeAt;
      s_letoVfFuncs.TruncAt   = letoVf_truncAt;
      s_letoVfFuncs.Seek      = letoVf_seek;
      s_letoVfFuncs.Size      = letoVf_size;
      s_letoVfFuncs.Eof       = letoVf_eof;
      s_letoVfFuncs.Flush     = letoVf_flush;
      s_letoVfFuncs.Commit    = letoVf_commit;
      s_letoVfFuncs.Configure = letoVf_configure;
      s_letoVfFuncs.Handle    = letoVf_handle;
      s_fLetoVfRegistered = hb_fileRegisterFull( &s_letoVfFuncs );
   }
   hb_threadLeaveCriticalSection( &s_letoVfMtx );
}

/* "letof<n>:" or "letof:" + name, as a new string */
static char * letoVf_name( int iConn, const char * szName )
{
   HB_SIZE nLen = strlen( szName ) + 24;
   char *  szFull = ( char * ) hb_xgrab( nLen );

   if( letoVf_prefix( szName, NULL ) )
      hb_strncpy( szFull, szName, nLen - 1 );
   else if( iConn >= 0 )
      hb_snprintf( szFull, nLen, "letof%d:%s", iConn, szName );
   else
      hb_snprintf( szFull, nLen, "%s%s", LETOF_PREFIX, szName );
   return szFull;
}

static void letoVf_pushName( int iConn, const char * szName )
{
   char * szFull = letoVf_name( iConn, szName );

   hb_vmPushString( szFull, strlen( szFull ) );
   hb_xfree( szFull );
}

/* optional first parameter: connection number ( as leto_Connect() returned it ),
   else the current connection ( Leto_SetCurrentConnection() ) */
static int letoVf_connParam( int * piFirst )
{
   LETOCONNECTION * pConnection;

   if( HB_ISNUM( 1 ) )
   {
      *piFirst = 2;
      return hb_parni( 1 );
   }
   *piFirst = 1;
   pConnection = letoGetCurrConn();
   return pConnection ? ( int ) pConnection->iConnection : -1;
}

#define LETOVF_N1   1   /* first argument is a name */
#define LETOVF_N2   2   /* second argument is a name */
#define LETOVF_OPT  4   /* first argument may be left out: DataPath */

/* call Harbour's HB_VF*() with the connection argument removed and plain names
   made "letof<n>:" names, by-reference arguments stay by reference */
static void letoVf_exec( PHB_SYMB pSym, int iFlags )
{
   int iFirst, iConn = letoVf_connParam( &iFirst ), iPCount = hb_pcount(), i;
   HB_USHORT uiArgs = 0;

   letof_vfRegister();
   hb_vmPushSymbol( pSym );
   hb_vmPushNil();
   for( i = iFirst; i <= iPCount; i++, uiArgs++ )
   {
      int iPos = i - iFirst + 1;

      if( ( ( iPos == 1 && ( iFlags & LETOVF_N1 ) ) || ( iPos == 2 && ( iFlags & LETOVF_N2 ) ) ) && HB_ISCHAR( i ) )
         letoVf_pushName( iConn, hb_parc( i ) );
      else if( iPos == 1 && ( iFlags & LETOVF_OPT ) && HB_ISNIL( i ) )
         letoVf_pushName( iConn, "" );
      else
         hb_vmPush( hb_stackItemFromBase( i ) );
   }
   if( uiArgs == 0 && ( iFlags & LETOVF_OPT ) )
   {
      letoVf_pushName( iConn, "" );
      uiArgs++;
   }
   hb_vmDo( uiArgs );
}

/* LETOF_VFREGISTER() --> lRegistered : plain hb_vf*() calls then work on "letof:" names too */
HB_FUNC( LETOF_VFREGISTER )
{
   letof_vfRegister();
   hb_retl( s_fLetoVfRegistered );
}

/* LETOF_VFPATH( cPath [, nConnection ] ) --> "letof<n>:" name, without nConnection
   "letof:", which is the current connection at the time it is used */
HB_FUNC( LETOF_VFPATH )
{
   const char * szPath = hb_parc( 1 );

   letof_vfRegister();
   if( ! szPath )
      hb_errRT_BASE_SubstR( EG_ARG, 2021, NULL, HB_ERR_FUNCNAME, HB_ERR_ARGS_BASEPARAMS );
   else
      hb_retc_buffer( letoVf_name( HB_ISNUM( 2 ) ? hb_parni( 2 ) : -1, szPath ) );
}

/* [ nConnection, ] @cFileName, [ cDir ], [ cPrefix ], [ cExt ], [ nAttr ] --> pHandle | NIL */
static void letoVf_tempFile( void )
{
   int              iFirst, iConn = letoVf_connParam( &iFirst );
   char *           szDir = letoVf_name( iConn, hb_parc( iFirst + 1 ) ? hb_parc( iFirst + 1 ) : "" );
   const char *     szPrefix = hb_parc( iFirst + 2 );
   const char *     szExt = hb_parc( iFirst + 3 );
   char             szPath[ HB_PATH_MAX ];
   LETOCONNECTION * pConnection;
   LETOVF_REPLY     r;

   letof_vfRegister();
   hb_storc( NULL, iFirst );
   hb_ret();
   if( ( pConnection = letoVf_resolve( szDir, szPath ) ) == NULL )
      hb_fsSetError( 3 );
   else if( letoVf_call( pConnection, LETOVF_TEMPFILE, 0, 0, 0, ( HB_FATTR ) hb_parnldef( iFirst + 4, FC_NORMAL ),
                         szPath, szPrefix ? szPrefix : "", szExt, szExt ? strlen( szExt ) : 0, &r ) )
   {
      if( ! r.uiError && r.nA > 0 && r.pData )
      {
         HB_SIZE nDir = strlen( szDir );
         HB_BOOL fSep = nDir > 0 && szDir[ nDir - 1 ] != '/' && szDir[ nDir - 1 ] != '\\' && szDir[ nDir - 1 ] != ':';
         char *  szName = ( char * ) hb_xgrab( nDir + 1 + r.nSize + 1 );

         memcpy( szName, szDir, nDir );
         if( fSep )
            szName[ nDir++ ] = '/';
         memcpy( szName + nDir, r.pData, r.nSize );
         szName[ nDir + r.nSize ] = '\0';
         hb_fileItemPut( hb_stackReturnItem(), letoVf_new( pConnection, ( HB_ULONG ) r.nA ) );
         hb_storc( szName, iFirst );
         hb_xfree( szName );
      }
      letoVf_release( &r );
   }
   hb_xfree( szDir );
   hb_fsSetFError( hb_fsError() );
}

/* LETOF_VFTEMPFILE(): unlike hb_vfTempFile() the file is created at the server */
HB_FUNC( LETOF_VFTEMPFILE )
{
   letoVf_tempFile();
}

HB_FUNC( LETOF_VFTEMPFILESERVER )  /* former name */
{
   letoVf_tempFile();
}

/* the hb_vf*() family with prefix LETOF_ and an optional connection as first argument */
#define LETOF_VF( name, flags ) \
   HB_FUNC_EXTERN( HB_##name ); \
   static HB_SYMB s_sym_##name = { "HB_" #name, { HB_FS_PUBLIC }, { HB_FUNCNAME( HB_##name ) }, NULL }; \
   HB_FUNC( LETOF_##name ) { letoVf_exec( &s_sym_##name, flags ); }

LETOF_VF( VFISLOCAL,    LETOVF_N1 )
LETOF_VF( VFEXISTS,     LETOVF_N1 )
LETOF_VF( VFERASE,      LETOVF_N1 )
LETOF_VF( VFRENAME,     LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFCOPYFILE,   LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFCOPYFILEEX, LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFMOVEFILE,   LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFDIREXISTS,  LETOVF_N1 )
LETOF_VF( VFDIRMAKE,    LETOVF_N1 )
LETOF_VF( VFDIRREMOVE,  LETOVF_N1 )
LETOF_VF( VFDIRECTORY,  LETOVF_N1 | LETOVF_OPT )
LETOF_VF( VFDIRSPACE,   LETOVF_N1 | LETOVF_OPT )
LETOF_VF( VFATTRGET,    LETOVF_N1 )
LETOF_VF( VFATTRSET,    LETOVF_N1 )
LETOF_VF( VFTIMEGET,    LETOVF_N1 )
LETOF_VF( VFTIMESET,    LETOVF_N1 )
LETOF_VF( VFLINK,       LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFLINKSYM,    LETOVF_N1 | LETOVF_N2 )
LETOF_VF( VFLINKREAD,   LETOVF_N1 )
LETOF_VF( VFOPEN,       LETOVF_N1 )
LETOF_VF( VFCLOSE,      0 )
LETOF_VF( VFLOCK,       0 )
LETOF_VF( VFUNLOCK,     0 )
LETOF_VF( VFLOCKTEST,   0 )
LETOF_VF( VFREAD,       0 )
LETOF_VF( VFREADLEN,    0 )
LETOF_VF( VFWRITE,      0 )
LETOF_VF( VFREADAT,     0 )
LETOF_VF( VFWRITEAT,    0 )
LETOF_VF( VFSEEK,       0 )
LETOF_VF( VFTRUNC,      0 )
LETOF_VF( VFSIZE,       0 )
LETOF_VF( VFEOF,        0 )
LETOF_VF( VFFLUSH,      0 )
LETOF_VF( VFCOMMIT,     0 )
LETOF_VF( VFCONFIG,     0 )
LETOF_VF( VFHANDLE,     0 )
LETOF_VF( VFLOAD,       LETOVF_N1 )
LETOF_VF( VFSAVE,       LETOVF_N1 )
LETOF_VF( VFDIRBUILD,   LETOVF_N1 )
LETOF_VF( VFDIRUNBUILD, LETOVF_N1 )
LETOF_VF( VFNAMEEXISTS, LETOVF_N1 )

#endif /* ! __HARBOUR30__ */
