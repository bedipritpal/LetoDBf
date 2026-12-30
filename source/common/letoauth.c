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

#include "hbsetup.h"
#if defined( HB_OS_WIN )
   #include <winsock2.h>
   #include <ws2tcpip.h>
   #include <windows.h>
#endif
#include "hbapi.h"
#include "letoauth.h"
#include "letoline.h"

#if defined( LETO_AUTH )

#include <stdlib.h>
#include <string.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#if ! defined( HB_OS_WIN )
   #include <errno.h>
   #include <pthread.h>
   #include <time.h>
   #include <sys/time.h>
   #include <sys/types.h>
   #include <sys/socket.h>
#endif

#if OPENSSL_VERSION_NUMBER < 0x10101000L
   #error LETO_AUTH requires OpenSSL 1.1.1 or newer
#endif

/* The application links its own OpenSSL, maybe another version than the one whose
   headers are used here. So in this file only functions which have the same name
   and parameters from 1.1.1 to 4.0, no macros for renamed ones ( EVP_MD_size(),
   SSL_get_peer_certificate() ), and the few settings by SSL_CTX_ctrl(). */

struct _LETOAUTH
{
   HB_SOCKET        hSocket;
   SSL *            ssl;
   HB_BOOL          fBroken;
   HB_BOOL          fServer;
   HB_BOOL          fEnded;                     /* closed by the other side */
   HB_BOOL          fHello;                     /* the second socket has come */
   HB_BOOL          fGreeting;                  /* a plain greeting may come before TLS */
   HB_U64           nDeadline;                  /* 0 = none, else leto_authTicks() */
   unsigned char    aBinding[ LETO_AUTH_BIND ];
   /* second socket */
   unsigned char    aKeyHello[ LETO_AUTH_KEY ];
   EVP_CIPHER_CTX * pSeal;
   EVP_CIPHER_CTX * pOpen;
   HB_U64           nSeal;
   HB_U64           nOpen;
#if defined( HB_OS_WIN )
   CRITICAL_SECTION mtx;
#else
   pthread_mutex_t  mtx;
#endif
};

static BIO_METHOD * s_pMethod = NULL;
static SSL_CTX *    s_pClientCtx = NULL;
static CRYPTO_ONCE  s_onceMethod = CRYPTO_ONCE_STATIC_INIT;
static CRYPTO_ONCE  s_onceClient = CRYPTO_ONCE_STATIC_INIT;

static HB_U64 leto_authTicks( void )
{
#if defined( HB_OS_WIN )
   LARGE_INTEGER nFreq, nNow;

   QueryPerformanceFrequency( &nFreq );
   QueryPerformanceCounter( &nNow );
   return ( HB_U64 ) ( nNow.QuadPart / nFreq.QuadPart * 1000 +
                       nNow.QuadPart % nFreq.QuadPart * 1000 / nFreq.QuadPart ) + 1;
#else
   struct timespec ts;

   clock_gettime( CLOCK_MONOTONIC, &ts );
   return ( HB_U64 ) ts.tv_sec * 1000 + ts.tv_nsec / 1000000 + 1;
#endif
}

/* callers look at the error of the socket, which is stale if TLS itself failed;
   it is none if the other side has closed the socket */
static void leto_authFailed( LETOAUTH * pAuth )
{
   pAuth->fBroken = HB_TRUE;
#if defined( HB_OS_WIN )
   WSASetLastError( pAuth->fEnded ? 0 : WSAECONNRESET );
#else
   errno = pAuth->fEnded ? 0 : ECONNRESET;
#endif
}

static void leto_authSockTime( HB_SOCKET hSocket, int iMilliSec )
{
#if defined( HB_OS_WIN )
   DWORD tv = ( DWORD ) iMilliSec;
#else
   struct timeval tv;

   tv.tv_sec = iMilliSec / 1000;
   tv.tv_usec = ( iMilliSec % 1000 ) * 1000;
#endif
   setsockopt( hSocket, SOL_SOCKET, SO_RCVTIMEO, ( const char * ) &tv, sizeof( tv ) );
   setsockopt( hSocket, SOL_SOCKET, SO_SNDTIMEO, ( const char * ) &tv, sizeof( tv ) );
}

/* before each socket call: a peer sending byte by byte must not outlast the deadline */
static HB_BOOL leto_authTimeLeft( LETOAUTH * pAuth )
{
   if( pAuth->nDeadline )
   {
      HB_U64 nNow = leto_authTicks();

      if( nNow >= pAuth->nDeadline )
         return HB_FALSE;
      leto_authSockTime( pAuth->hSocket, ( int ) ( pAuth->nDeadline - nNow ) );
   }
   return HB_TRUE;
}

/* --- BIO: only send() and recv(), without a limit for the number of a socket,
       and without SIGPIPE --- */

static int leto_authBioCreate( BIO * bio )
{
   BIO_set_init( bio, 1 );
   return 1;
}

static int leto_authBioDestroy( BIO * bio )
{
   return bio != NULL;
}

static HB_BOOL leto_authIsEINTR( void )
{
#if defined( HB_OS_WIN )
   return WSAGetLastError() == WSAEINTR;
#else
   return errno == EINTR;
#endif
}

static int leto_authBioRead( BIO * bio, char * pBuffer, int iLen )
{
   LETOAUTH * pAuth = ( LETOAUTH * ) BIO_get_data( bio );
   int        iRet;

   BIO_clear_flags( bio, BIO_FLAGS_RWS | BIO_FLAGS_SHOULD_RETRY );
   if( pAuth->fGreeting )
   {
      HB_U64 nNow = leto_authTicks();

      if( leto_lineSkip( pAuth->hSocket, pAuth->nDeadline > nNow ? ( int ) ( pAuth->nDeadline - nNow ) : 0 ) <= 0 )
         return -1;
      pAuth->fGreeting = HB_FALSE;
   }
   do
   {
      if( ! leto_authTimeLeft( pAuth ) )
         return -1;
      iRet = ( int ) recv( pAuth->hSocket, pBuffer, iLen, 0 );
   }
   while( iRet < 0 && leto_authIsEINTR() );
   if( iRet == 0 )
      pAuth->fEnded = HB_TRUE;
   return iRet;
}

static int leto_authBioWrite( BIO * bio, const char * pBuffer, int iLen )
{
   LETOAUTH * pAuth = ( LETOAUTH * ) BIO_get_data( bio );
   int        iRet;
#if defined( MSG_NOSIGNAL )
   int        iFlags = MSG_NOSIGNAL;
#else
   int        iFlags = 0;
#endif

   BIO_clear_flags( bio, BIO_FLAGS_RWS | BIO_FLAGS_SHOULD_RETRY );
   do
   {
      if( ! leto_authTimeLeft( pAuth ) )
         return -1;
      iRet = ( int ) send( pAuth->hSocket, pBuffer, iLen, iFlags );
   }
   while( iRet < 0 && leto_authIsEINTR() );
   return iRet;
}

static long leto_authBioCtrl( BIO * bio, int iCmd, long lNum, void * p )
{
   HB_SYMBOL_UNUSED( bio );
   HB_SYMBOL_UNUSED( lNum );
   HB_SYMBOL_UNUSED( p );
   return iCmd == BIO_CTRL_FLUSH ? 1 : 0;
}

static void leto_authMethodInit( void )
{
   BIO_METHOD * pMethod = BIO_meth_new( BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "LetoDBf auth" );

   if( pMethod && BIO_meth_set_create( pMethod, leto_authBioCreate ) &&
       BIO_meth_set_destroy( pMethod, leto_authBioDestroy ) &&
       BIO_meth_set_read( pMethod, leto_authBioRead ) &&
       BIO_meth_set_write( pMethod, leto_authBioWrite ) &&
       BIO_meth_set_ctrl( pMethod, leto_authBioCtrl ) )
      s_pMethod = pMethod;
   else
      BIO_meth_free( pMethod );
}

static void leto_authClientInit( void )
{
   SSL_CTX * ctx = SSL_CTX_new( TLS_client_method() );

   static const unsigned char s_mark[] = "\xC" LETO_LINE_MARK;  /* length ahead */

   /* any certificate is accepted, see letoauth.h */
   if( ctx && SSL_CTX_ctrl( ctx, SSL_CTRL_SET_MIN_PROTO_VERSION, TLS1_3_VERSION, NULL ) == 1 &&
       SSL_CTX_set_alpn_protos( ctx, s_mark, sizeof( s_mark ) - 1 ) == 0 )
   {
      SSL_CTX_ctrl( ctx, SSL_CTRL_SET_SESS_CACHE_MODE, SSL_SESS_CACHE_OFF, NULL );
      SSL_CTX_ctrl( ctx, SSL_CTRL_SET_READ_AHEAD, 1, NULL );
      s_pClientCtx = ctx;
   }
   else
      SSL_CTX_free( ctx );
}

static int leto_authExport( LETOAUTH * pAuth, const char * szLabel, unsigned char * pOut, size_t nLen )
{
   static const unsigned char s_empty[ 1 ] = { 0 };

   return SSL_export_keying_material( pAuth->ssl, pOut, nLen, szLabel, strlen( szLabel ), s_empty, 0, 1 ) == 1;
}

static EVP_CIPHER_CTX * leto_authCipher( const unsigned char * pKey, int iEncrypt )
{
   EVP_CIPHER_CTX * ctx = EVP_CIPHER_CTX_new();

   if( ctx && EVP_CipherInit_ex( ctx, EVP_aes_256_gcm(), NULL, pKey, NULL, iEncrypt ) != 1 )
   {
      EVP_CIPHER_CTX_free( ctx );
      ctx = NULL;
   }
   return ctx;
}

LETOAUTH * leto_authNew( HB_SOCKET hSocket, void * ctx, int iTimeOut )
{
   LETOAUTH *    pAuth;
   BIO *         bio;
   unsigned char aKeys[ LETO_AUTH_KEY * 3 ];  /* hello, client to server, server to client */
   HB_BOOL       fOk = HB_FALSE;

   if( ! CRYPTO_THREAD_run_once( &s_onceMethod, leto_authMethodInit ) || ! s_pMethod )
      return NULL;
   if( ! ctx && ( ! CRYPTO_THREAD_run_once( &s_onceClient, leto_authClientInit ) || ! s_pClientCtx ) )
      return NULL;
   pAuth = ( LETOAUTH * ) OPENSSL_zalloc( sizeof( LETOAUTH ) );
   if( ! pAuth )
      return NULL;
#if defined( HB_OS_WIN )
   InitializeCriticalSection( &pAuth->mtx );
#else
   pthread_mutex_init( &pAuth->mtx, NULL );
#endif
   pAuth->hSocket = hSocket;
   pAuth->fServer = ctx != NULL;
   pAuth->fGreeting = ctx == NULL;

   ERR_clear_error();
   pAuth->ssl = SSL_new( ctx ? ( SSL_CTX * ) ctx : s_pClientCtx );
   bio = pAuth->ssl ? BIO_new( s_pMethod ) : NULL;
   if( bio )
   {
      BIO_set_data( bio, pAuth );
      SSL_set_bio( pAuth->ssl, bio, bio );
      leto_authDeadline( pAuth, iTimeOut > 0 ? iTimeOut : LETO_AUTH_T_HANDSHAKE );
      if( ( ctx ? SSL_accept( pAuth->ssl ) : SSL_connect( pAuth->ssl ) ) == 1 &&
          SSL_version( pAuth->ssl ) == TLS1_3_VERSION &&
          leto_authExport( pAuth, "EXPORTER-OpenADS-Mutual-v2", pAuth->aBinding, sizeof( pAuth->aBinding ) ) &&
          leto_authExport( pAuth, "EXPORTER-LetoDBf-Auth-Second-v1", aKeys, sizeof( aKeys ) ) )
      {
         memcpy( pAuth->aKeyHello, aKeys, LETO_AUTH_KEY );
         pAuth->pSeal = leto_authCipher( aKeys + LETO_AUTH_KEY * ( ctx ? 2 : 1 ), 1 );
         pAuth->pOpen = leto_authCipher( aKeys + LETO_AUTH_KEY * ( ctx ? 1 : 2 ), 0 );
         fOk = pAuth->pSeal && pAuth->pOpen;
      }
      OPENSSL_cleanse( aKeys, sizeof( aKeys ) );
   }
   if( ! fOk )
   {
      leto_authFree( pAuth );
      pAuth = NULL;
   }
   ERR_clear_error();

   return pAuth;
}

void leto_authFree( LETOAUTH * pAuth )
{
   if( pAuth )
   {
      if( pAuth->ssl )
         SSL_free( pAuth->ssl );  /* the socket is closed by the caller, no goodbye by TLS */
      EVP_CIPHER_CTX_free( pAuth->pSeal );
      EVP_CIPHER_CTX_free( pAuth->pOpen );
#if defined( HB_OS_WIN )
      DeleteCriticalSection( &pAuth->mtx );
#else
      pthread_mutex_destroy( &pAuth->mtx );
#endif
      OPENSSL_cleanse( pAuth, sizeof( LETOAUTH ) );
      OPENSSL_free( pAuth );
   }
}

long leto_authRead( LETOAUTH * pAuth, void * pBuffer, unsigned long ulLen )
{
   int iRet;

   if( ! ulLen )
      return 0;
   if( pAuth->fBroken )
   {
      leto_authFailed( pAuth );
      return 0;
   }
   ERR_clear_error();
   iRet = SSL_read( pAuth->ssl, pBuffer, ulLen > 0x40000000 ? 0x40000000 : ( int ) ulLen );
   if( iRet <= 0 )
   {
      leto_authFailed( pAuth );
      return 0;
   }
   return iRet;
}

/* sends all */
long leto_authWrite( LETOAUTH * pAuth, const void * pBuffer, unsigned long ulLen )
{
   unsigned long ulSent = 0;

   if( pAuth->fBroken )
      leto_authFailed( pAuth );
   while( ulSent < ulLen && ! pAuth->fBroken )
   {
      int iRet;

      ERR_clear_error();
      iRet = SSL_write( pAuth->ssl, ( const char * ) pBuffer + ulSent,
                        ulLen - ulSent > 0x40000000 ? 0x40000000 : ( int ) ( ulLen - ulSent ) );
      if( iRet > 0 )
         ulSent += iRet;
      else
         leto_authFailed( pAuth );
   }
   return pAuth->fBroken ? 0 : ( long ) ulSent;
}

/* something is already read from the socket, so it may stay silent */
int leto_authPending( LETOAUTH * pAuth )
{
   return SSL_has_pending( pAuth->ssl );
}

void leto_authDeadline( LETOAUTH * pAuth, int iMilliSec )
{
   if( iMilliSec > 0 )
      pAuth->nDeadline = leto_authTicks() + iMilliSec;
   else
   {
      pAuth->nDeadline = 0;
      leto_authSockTime( pAuth->hSocket, 0 );
   }
}

HB_SOCKET leto_authSocket( LETOAUTH * pAuth )
{
   return pAuth->hSocket;
}

const unsigned char * leto_authBinding( LETOAUTH * pAuth )
{
   return pAuth->aBinding;
}

int leto_authSession( LETOAUTH * pAuth, LETOAUTHSESSION * pSession )
{
   unsigned char aOut[ LETO_AUTH_SID + LETO_AUTH_KEY ];
   int           iOk = leto_authExport( pAuth, "EXPORTER-LetoDBf-Auth-Login-v1", aOut, sizeof( aOut ) );

   memcpy( pSession->sid, aOut, LETO_AUTH_SID );
   memcpy( pSession->key, aOut + LETO_AUTH_SID, LETO_AUTH_KEY );
   OPENSSL_cleanse( aOut, sizeof( aOut ) );
   return iOk;
}

/* szLabel tells what the value is for, with its '\0' as the end mark */
int leto_authMac( const unsigned char * pKey, const char * szLabel, const unsigned char * pBinding, unsigned char * pMac )
{
   unsigned char aData[ 64 + LETO_AUTH_BIND ];
   size_t        nLen = strlen( szLabel ) + 1;
   unsigned int  uiLen = LETO_AUTH_MAC;

   if( nLen > 64 )
      return 0;
   memcpy( aData, szLabel, nLen );
   memcpy( aData + nLen, pBinding, LETO_AUTH_BIND );
   return HMAC( EVP_sha256(), pKey, LETO_AUTH_KEY, aData, nLen + LETO_AUTH_BIND, pMac, &uiLen ) != NULL &&
          uiLen == LETO_AUTH_MAC;
}

int leto_authSame( const void * p1, const void * p2, unsigned long ulLen )
{
   return CRYPTO_memcmp( p1, p2, ulLen ) == 0;
}

void leto_authWipe( void * p, unsigned long ulLen )
{
   OPENSSL_cleanse( p, ulLen );
}

int leto_authRandom( unsigned char * p, int iLen )
{
   return RAND_bytes( p, iLen ) == 1;
}

int leto_authMsgSend( LETOAUTH * pAuth, char cType, const void * pData, unsigned long ulLen )
{
   char * pMsg = ( char * ) OPENSSL_malloc( ulLen + 5 );
   int    iOk = 0;

   if( pMsg )
   {
      pMsg[ 0 ] = cType;
      HB_PUT_LE_UINT32( pMsg + 1, ulLen );
      if( ulLen )
         memcpy( pMsg + 5, pData, ulLen );
      iOk = leto_authWrite( pAuth, pMsg, ulLen + 5 ) == ( long ) ( ulLen + 5 );
      OPENSSL_cleanse( pMsg, ulLen + 5 );
      OPENSSL_free( pMsg );
   }
   return iOk;
}

static HB_BOOL leto_authReadAll( LETOAUTH * pAuth, char * pBuffer, unsigned long ulLen )
{
   while( ulLen )
   {
      long lRet = leto_authRead( pAuth, pBuffer, ulLen );

      if( lRet <= 0 )
         return HB_FALSE;
      pBuffer += lRet;
      ulLen -= lRet;
   }
   return HB_TRUE;
}

long leto_authMsgRecv( LETOAUTH * pAuth, char * pcType, char * pBuffer, unsigned long ulMax )
{
   char          aHead[ 5 ];
   unsigned long ulLen;

   *pcType = 0;
   if( ! leto_authReadAll( pAuth, aHead, sizeof( aHead ) ) )
      return -1;
   ulLen = HB_GET_LE_UINT32( aHead + 1 );
   if( ulLen > ulMax || ! leto_authReadAll( pAuth, pBuffer, ulLen ) )
      return -1;
   *pcType = aHead[ 0 ];
   return ( long ) ulLen;
}

/* --- second socket --- */

/* Proves that the first message at the second socket, and the answer to it,
   come from the two ends of the main line. */
int leto_authHello( LETOAUTH * pAuth, int iServerPort, int iAnswer, unsigned char * pTag )
{
   unsigned char aData[ 5 ], aMac[ LETO_AUTH_MAC ];
   unsigned int  uiLen = sizeof( aMac );

   aData[ 0 ] = iAnswer ? 's' : 'c';
   HB_PUT_LE_UINT32( aData + 1, iServerPort );
   if( ! HMAC( EVP_sha256(), pAuth->aKeyHello, LETO_AUTH_KEY, aData, sizeof( aData ), aMac, &uiLen ) )
      return 0;
   memcpy( pTag, aMac, LETO_AUTH_TAG );
   return 1;
}

/* A recorded hello must not take the place of the real one. */
int leto_authHelloOnce( LETOAUTH * pAuth )
{
   int iFirst = ! pAuth->fHello;

   pAuth->fHello = HB_TRUE;
   return iFirst;
}

static void leto_authCount( unsigned char * pIV, HB_U64 nCount )
{
   memset( pIV, 0, 12 );
   HB_PUT_LE_UINT64( pIV + 4, nCount );
}

/* length, encrypted message, tag. Several threads of the server may send there:
   the lock keeps the order of the numbers the same as that of the messages. */
unsigned long leto_authSealSend( LETOAUTH * pAuth, HB_SOCKET hSocket, const char * pData, unsigned long ulLen )
{
   unsigned long   ulAll = 4 + ulLen + LETO_AUTH_TAG, ulSent = 0;
   unsigned char * pMsg = ( unsigned char * ) OPENSSL_malloc( ulAll );
   unsigned char   aIV[ 12 ];
   int             iLen = 0, iLast = 0;
#if defined( MSG_NOSIGNAL )
   int             iFlags = MSG_NOSIGNAL;
#else
   int             iFlags = 0;
#endif

   if( ! pMsg )
      return 0;
   HB_PUT_LE_UINT32( pMsg, ulLen + LETO_AUTH_TAG );
#if defined( HB_OS_WIN )
   EnterCriticalSection( &pAuth->mtx );
#else
   pthread_mutex_lock( &pAuth->mtx );
#endif
   leto_authCount( aIV, pAuth->nSeal++ );
   if( EVP_CipherInit_ex( pAuth->pSeal, NULL, NULL, NULL, aIV, -1 ) == 1 &&
       EVP_CipherUpdate( pAuth->pSeal, pMsg + 4, &iLen, ( const unsigned char * ) pData, ( int ) ulLen ) == 1 &&
       iLen == ( int ) ulLen &&
       EVP_CipherFinal_ex( pAuth->pSeal, pMsg + 4 + ulLen, &iLast ) == 1 && iLast == 0 &&
       EVP_CIPHER_CTX_ctrl( pAuth->pSeal, EVP_CTRL_GCM_GET_TAG, LETO_AUTH_TAG, pMsg + 4 + ulLen ) == 1 )
   {
      while( ulSent < ulAll )
      {
         long lRet = ( long ) send( hSocket, ( const char * ) pMsg + ulSent, ulAll - ulSent, iFlags );

         if( lRet > 0 )
            ulSent += lRet;
         else if( lRet == 0 || ! leto_authIsEINTR() )
            break;
      }
   }
#if defined( HB_OS_WIN )
   LeaveCriticalSection( &pAuth->mtx );
#else
   pthread_mutex_unlock( &pAuth->mtx );
#endif
   OPENSSL_free( pMsg );
   return ulSent == ulAll ? ulAll : 0;
}

long leto_authOpen( LETOAUTH * pAuth, char * pData, unsigned long ulLen )
{
   unsigned char aIV[ 12 ];
   int           iLen = 0, iLast = 0;

   if( ulLen < LETO_AUTH_TAG )
      return -1;
   ulLen -= LETO_AUTH_TAG;
   leto_authCount( aIV, pAuth->nOpen++ );
   if( EVP_CipherInit_ex( pAuth->pOpen, NULL, NULL, NULL, aIV, -1 ) != 1 ||
       EVP_CIPHER_CTX_ctrl( pAuth->pOpen, EVP_CTRL_GCM_SET_TAG, LETO_AUTH_TAG, pData + ulLen ) != 1 ||
       EVP_CipherUpdate( pAuth->pOpen, ( unsigned char * ) pData, &iLen, ( const unsigned char * ) pData, ( int ) ulLen ) != 1 ||
       iLen != ( int ) ulLen ||
       EVP_CipherFinal_ex( pAuth->pOpen, ( unsigned char * ) pData + ulLen, &iLast ) != 1 )
      return -1;
   return ( long ) ulLen;
}

#endif  /* LETO_AUTH */
