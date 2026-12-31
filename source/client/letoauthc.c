/*
 * Login by auth:// for LetoDBf: the encrypted line, used by client and server
 *
 * Copyright 2026 Pritpal Bedi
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

/* Login by auth://, side of the client. This file is linked only by an application
   which calls LETOF_BeginMutual(), and only then OpenSSL is needed: the rest of the
   library comes here through leto_pAuthApi.

   LETOF_BeginMutual( cUrl, cFirm, @hPending, @cNonce, @cBinding ) -> cServerProof, "" = failed
         cUrl "auth://host:port/path". It opens an encrypted line, and the module at
         the server answers. The application looks at the proof and decides:
   LETOF_CompleteAuth( hPending, cClientProof ) -> number of the connection, from 1; 0 = refused
   LETOF_CancelAuth( hPending ) -> lDone
   LETOF_AuthError() -> text for the last failure in this thread */

#include "rddleto.h"
#include "letocl.h"
#include "letoauth.h"
#include "letoline.h"

#if defined( LETO_AUTH ) && ! defined( __LETO_C_API__ )

#include "hbthread.h"
#include "hbstack.h"

#define LETO_AUTH_PENDING  64

struct _LETOAUTHLOGIN
{
   LETOAUTHSESSION session;
   int             iUsed;
};

typedef struct
{
   int        iPending;   /* what the application got, 0 = free */
   LETOAUTH * pAuth;
   HB_U64     nStart;
   int        iPort;
   char       szHost[ 96 ];
} LETOAUTHPENDING;

static HB_CRITICAL_NEW( s_authMtx );
#define LETO_AUTH_LOCK()    hb_threadEnterCriticalSection( &s_authMtx )
#define LETO_AUTH_UNLOCK()  hb_threadLeaveCriticalSection( &s_authMtx )

static LETOAUTHPENDING s_aPending[ LETO_AUTH_PENDING ];
static int             s_iPending = 0;

static HB_TSD_NEW( s_authError, 128, NULL, NULL );

static void leto_authError( const char * szText )
{
   hb_strncpy( ( char * ) hb_stackGetTSD( &s_authError ), szText, 127 );
}

/* --- used by the connections, see letocl.c --- */

static void leto_authClose( LETOAUTH * pAuth )
{
   leto_authFree( pAuth );
}

static LETOAUTHLOGIN * leto_authAddRef( LETOAUTHLOGIN * pLogin )
{
   LETO_AUTH_LOCK();
   pLogin->iUsed++;
   LETO_AUTH_UNLOCK();
   return pLogin;
}

static void leto_authRelease( LETOAUTHLOGIN * pLogin )
{
   HB_BOOL fLast;

   LETO_AUTH_LOCK();
   fLast = --pLogin->iUsed == 0;
   LETO_AUTH_UNLOCK();
   if( fLast )
   {
      leto_authWipe( pLogin, sizeof( LETOAUTHLOGIN ) );
      free( pLogin );
   }
}

/* A further connection of the program joins the login. The server must show that it
   knows the secret too, before anything else is sent. Without HVM. */
static LETOAUTH * leto_authJoin( LETOAUTHLOGIN * pLogin, HB_SOCKET hSocket, int iTimeOut )
{
   LETOAUTH *    pAuth = leto_authNew( hSocket, NULL, iTimeOut );
   unsigned char aMsg[ LETO_AUTH_SID + LETO_AUTH_MAC ], aMac[ LETO_AUTH_MAC ];
   char          szAnswer[ 256 ], cType;

   if( pAuth )
   {
      memcpy( aMsg, pLogin->session.sid, LETO_AUTH_SID );
      if( ! leto_authMac( pLogin->session.key, "LetoDBf join client v1", leto_authBinding( pAuth ), aMsg + LETO_AUTH_SID ) ||
          ! leto_authMsgSend( pAuth, LETO_AUTH_JOIN, aMsg, sizeof( aMsg ) ) ||
          leto_authMsgRecv( pAuth, &cType, szAnswer, sizeof( szAnswer ) ) != LETO_AUTH_MAC || cType != LETO_AUTH_JOINED ||
          ! leto_authMac( pLogin->session.key, "LetoDBf join server v1", leto_authBinding( pAuth ), aMac ) ||
          ! leto_authSame( aMac, szAnswer, LETO_AUTH_MAC ) )
      {
         leto_authFree( pAuth );
         pAuth = NULL;
      }
   }
   return pAuth;
}

static const LETOAUTHAPI s_authApi = { leto_authRead, leto_authWrite, leto_authPending, leto_authDeadline,
                                       leto_authSocket, leto_authClose, leto_authJoin, leto_authAddRef,
                                       leto_authRelease, leto_authHello, leto_authSame, leto_authSealSend,
                                       leto_authOpen };

/* --- the calls of the application --- */

static void leto_authDrop( LETOAUTH * pAuth )
{
   HB_SOCKET hSocket = leto_authSocket( pAuth );

   leto_authFree( pAuth );
   hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR );
   hb_socketClose( hSocket );
}

/* The server forgets a login which is not completed, so do we */
static void leto_authExpire( void )
{
   int i;

   for( i = 0; i < LETO_AUTH_PENDING; i++ )
   {
      LETOAUTH * pAuth = NULL;

      LETO_AUTH_LOCK();
      if( s_aPending[ i ].iPending && s_aPending[ i ].pAuth &&
          leto_MilliDiff( s_aPending[ i ].nStart ) > LETO_AUTH_T_LOGIN )
      {
         pAuth = s_aPending[ i ].pAuth;
         memset( s_aPending + i, 0, sizeof( LETOAUTHPENDING ) );
      }
      LETO_AUTH_UNLOCK();
      if( pAuth )
         leto_authDrop( pAuth );
   }
}

/* takes a pending login out of the table */
static HB_BOOL leto_authTake( int iPending, LETOAUTHPENDING * pTaken )
{
   HB_BOOL fFound = HB_FALSE;
   int     i;

   LETO_AUTH_LOCK();
   for( i = 0; iPending > 0 && i < LETO_AUTH_PENDING; i++ )
   {
      if( s_aPending[ i ].iPending == iPending )
      {
         *pTaken = s_aPending[ i ];
         memset( s_aPending + i, 0, sizeof( LETOAUTHPENDING ) );
         fFound = HB_TRUE;
         break;
      }
   }
   LETO_AUTH_UNLOCK();
   return fFound;
}

/* "auth://host:port/path": the path is all behind the slash, as in OpenADS */
static HB_BOOL leto_authUrl( const char * szUrl, char * szHost, int iHostMax, int * piPort, const char ** pszPath )
{
   const char * ptr, * pPort;
   int          iLen;

   if( hb_strnicmp( szUrl, "auth://", 7 ) )
      return HB_FALSE;
   szUrl += 7;
   ptr = strchr( szUrl, '/' );
   if( ! ptr )
      ptr = szUrl + strlen( szUrl );
   pPort = ( const char * ) memchr( szUrl, ':', ptr - szUrl );
   iLen = ( int ) ( ( pPort ? pPort : ptr ) - szUrl );
   if( iLen < 1 || iLen >= iHostMax )
      return HB_FALSE;
   memcpy( szHost, szUrl, iLen );
   szHost[ iLen ] = '\0';
   *piPort = pPort ? atoi( pPort + 1 ) : LETO_DEFAULT_PORT;
   *pszPath = *ptr ? ptr + 1 : ptr;
   return *piPort > 0 && *piPort < 65535;
}

HB_FUNC( LETOF_BEGINMUTUAL )
{
   const char *  pFirm = hb_parc( 2 );
   unsigned long ulFirm = ( unsigned long ) hb_parclen( 2 ), ulPath;
   const char *  szPath = "";
   char          szHost[ 96 ];
   int           iPort = 0, iPending = 0, i;
   HB_SOCKET     hSocket;
   LETOAUTH *    pAuth = NULL;
   char *        pMsg, cType = 0;
   long          lLen = -1;

   leto_pAuthApi = &s_authApi;
   leto_authError( "" );
   leto_authExpire();
   hb_storni( 0, 3 );
   hb_storc( "", 4 );
   hb_storc( "", 5 );
   hb_retc( "" );

   if( ! hb_parclen( 1 ) || ! leto_authUrl( hb_parc( 1 ), szHost, sizeof( szHost ), &iPort, &szPath ) )
   {
      leto_authError( "address must be auth://host:port/path" );
      return;
   }
   if( ! leto_LineAllowed( LETO_LINE_AUTH ) )
   {
      leto_authError( "auth:// is switched off by the program" );
      return;
   }
   ulPath = ( unsigned long ) strlen( szPath );
   if( ulFirm < 1 || ulFirm > LETO_AUTH_FIRM_MAX || ulPath > LETO_AUTH_PATH_MAX )
   {
      leto_authError( "firm must have 1 to 256 bytes, the path at most 4096" );
      return;
   }

   hSocket = leto_ipConnect( szHost, iPort, LETO_AUTH_T_HANDSHAKE, NULL );
   if( hSocket == HB_NO_SOCKET )
   {
      leto_authError( "no connection to the server" );
      return;
   }

   pMsg = ( char * ) hb_xgrabz( LETO_AUTH_MSG_MAX + 1 );
   HB_PUT_LE_UINT32( pMsg, ulFirm );
   memcpy( pMsg + 4, pFirm, ulFirm );
   HB_PUT_LE_UINT32( pMsg + 4 + ulFirm, ulPath );
   memcpy( pMsg + 8 + ulFirm, szPath, ulPath );

   hb_vmUnlock();
   pAuth = leto_authNew( hSocket, NULL, LETO_AUTH_T_HANDSHAKE );
   if( pAuth )
   {
      leto_authDeadline( pAuth, LETO_AUTH_T_LOGIN );
      if( leto_authMsgSend( pAuth, LETO_AUTH_BEGIN, pMsg, 8 + ulFirm + ulPath ) )
      {
         leto_authWipe( pMsg, LETO_AUTH_MSG_MAX );
         lLen = leto_authMsgRecv( pAuth, &cType, pMsg, LETO_AUTH_MSG_MAX );
      }
   }
   hb_vmLock();

   if( ! pAuth )
   {
      leto_authError( "no encrypted line, is auth:// switched on at the server ?" );
      hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR );
      hb_socketClose( hSocket );
   }
   else
   {
      if( lLen <= LETO_AUTH_NONCE || cType != LETO_AUTH_BEGUN )
      {
         if( lLen > 0 && cType == LETO_AUTH_NO )
         {
            pMsg[ HB_MIN( lLen, 100 ) ] = '\0';
            leto_authError( pMsg );
         }
         else
            leto_authError( "no answer to the login" );
      }
      else
      {
         LETO_AUTH_LOCK();
         for( i = 0; i < LETO_AUTH_PENDING; i++ )
         {
            if( ! s_aPending[ i ].iPending )
            {
               if( ++s_iPending < 1 )
                  s_iPending = 1;
               iPending = s_aPending[ i ].iPending = s_iPending;
               s_aPending[ i ].pAuth = pAuth;
               s_aPending[ i ].nStart = leto_MilliSec();
               s_aPending[ i ].iPort = iPort;
               strcpy( s_aPending[ i ].szHost, szHost );
               break;
            }
         }
         LETO_AUTH_UNLOCK();
         if( ! iPending )
            leto_authError( "too many logins are not completed" );
      }

      if( iPending )
      {
         hb_storni( iPending, 3 );
         hb_storclen( pMsg, LETO_AUTH_NONCE, 4 );
         hb_storclen( ( const char * ) leto_authBinding( pAuth ), LETO_AUTH_BIND, 5 );
         hb_retclen( pMsg + LETO_AUTH_NONCE, lLen - LETO_AUTH_NONCE );
      }
      else
         leto_authDrop( pAuth );
   }
   leto_authWipe( pMsg, LETO_AUTH_MSG_MAX );
   hb_xfree( pMsg );
}

HB_FUNC( LETOF_COMPLETEAUTH )
{
   LETOAUTHPENDING  pending;
   LETOCONNECTION * pConnection;
   LETOAUTHLOGIN *  pLogin = NULL;
   unsigned long    ulLen = ( unsigned long ) hb_parclen( 2 );
   const char *     pProof = hb_parcx( 2 );
   char             szAnswer[ 256 ], cType = 0;
   long             lLen = -1;

   leto_authError( "" );
   hb_retni( 0 );
   if( ! leto_authTake( hb_parni( 1 ), &pending ) )
   {
      leto_authError( "no such login, or it took longer than 30 seconds" );
      return;
   }
   if( ulLen < 1 || ulLen > LETO_AUTH_PROOF_MAX )
   {
      leto_authDrop( pending.pAuth );
      leto_authError( "proof must have 1 to 4096 bytes" );
      return;
   }

   hb_vmUnlock();
   if( leto_authMsgSend( pending.pAuth, LETO_AUTH_COMPLETE, pProof, ulLen ) )
      lLen = leto_authMsgRecv( pending.pAuth, &cType, szAnswer, sizeof( szAnswer ) - 1 );
   if( lLen >= 0 && cType == LETO_AUTH_OK )
   {
      pLogin = ( LETOAUTHLOGIN * ) calloc( 1, sizeof( LETOAUTHLOGIN ) );
      if( pLogin )
      {
         pLogin->iUsed = 1;
         if( ! leto_authSession( pending.pAuth, &pLogin->session ) )
         {
            free( pLogin );
            pLogin = NULL;
         }
      }
   }
   hb_vmLock();

   if( ! pLogin )
   {
      if( lLen > 0 && cType == LETO_AUTH_NO )
      {
         szAnswer[ lLen ] = '\0';
         leto_authError( szAnswer );
      }
      else
         leto_authError( "no answer to the login" );
      leto_authDrop( pending.pAuth );
      return;
   }

   /* from here it is a connection as any other, and owns line and login */
   leto_mtxLock();
   pConnection = LetoConnectionNewAuth( pending.pAuth, pLogin, pending.szHost, pending.iPort );
   if( pConnection )
   {
      hb_rddDefaultDrv( "LETO" );
      hb_retni( ( int ) pConnection->iConnection + 1 );
   }
   else
      leto_authError( "server ended the connection after the login" );
   leto_mtxUnlock();
}

HB_FUNC( LETOF_CANCELAUTH )
{
   LETOAUTHPENDING pending;

   leto_authError( "" );
   if( leto_authTake( hb_parni( 1 ), &pending ) )
   {
      leto_authDrop( pending.pAuth );
      hb_retl( HB_TRUE );
   }
   else
      hb_retl( HB_FALSE );
}

HB_FUNC( LETOF_AUTHERROR )
{
   hb_retc( ( const char * ) hb_stackGetTSD( &s_authError ) );
}

#endif
