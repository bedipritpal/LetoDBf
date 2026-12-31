/*
 * Login by auth:// for LetoDBf: server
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
   #if ! defined( _WIN32_WINNT ) || _WIN32_WINNT < 0x0600
      #undef _WIN32_WINNT
      #define _WIN32_WINNT 0x0600
   #endif
   #include <winsock2.h>
   #include <ws2tcpip.h>
   #include <windows.h>
#endif
#include "srvleto.h"
#define LETO_AUTH_SERVER
#include "letoauth.h"
#include "letoauthf.h"

#if defined( LETO_AUTH )

#include <stdlib.h>
#include <string.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ec.h>
#include <openssl/x509.h>
#include <openssl/bn.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#if ! defined( HB_OS_WIN )
   #include <errno.h>
   #include <fcntl.h>
   #include <sys/stat.h>
   #include <poll.h>
   #include <signal.h>
   #include <spawn.h>
   #include <time.h>
   #include <unistd.h>
   #include <sys/types.h>
   #include <sys/wait.h>
   #include <sys/socket.h>
#endif

#define LETO_AUTH_WORKERS     4      /* calls of the module at the same time */
#define LETO_AUTH_T_QUEUE     5000   /* ms to wait for a free one */
#define LETO_AUTH_T_WORKER    5000   /* ms for one call */
#define LETO_AUTH_T_PROBE     20000  /* ms for the first one: a virus scanner may look at the new program */
#define LETO_AUTH_T_SILENT    5000   /* ms without a word: a client without auth:// */
#define LETO_AUTH_NAME_MAX    64     /* characters of a name in Auth_Data */
#define LETO_AUTH_BLOCKED     512    /* addresses with wrong logins */
#define LETO_AUTH_BLOCK_MAX   300    /* seconds */

struct _LETOAUTHLOGIN
{
   LETOAUTHSESSION         session;
   char                    szUser[ LETO_AUTH_USER_MAX + 1 ];
   int                     iUsed;       /* connections */
   struct _LETOAUTHLOGIN * pNext;
};

typedef struct
{
   char   szAddr[ 48 ];
   int    iFailed;
   HB_U64 nFree;                        /* ms, no login before */
} LETOAUTHBLOCK;

/* all below protected by this one */
static HB_CRITICAL_NEW( s_authMtx );
#define LETO_AUTH_LOCK()    hb_threadEnterCriticalSection( &s_authMtx )
#define LETO_AUTH_UNLOCK()  hb_threadLeaveCriticalSection( &s_authMtx )

static LETOAUTHLOGIN * s_pLogins = NULL;
static LETOAUTHBLOCK   s_aBlock[ LETO_AUTH_BLOCKED ];
static int             s_iWorkers = 0;

/* set once before the first connection */
static SSL_CTX *       s_pCtx = NULL;
static HB_BOOL         s_fEnabled = HB_FALSE;
static char            s_szModule[ HB_PATH_MAX ] = "";
static char            s_szWorker[ HB_PATH_MAX ] = "";
static char            s_szRoot[ HB_PATH_MAX ] = "";
static char            s_szData[ HB_PATH_MAX ] = "";  /* folder of Auth_Data, empty = not used */
static unsigned char   s_aUserKey[ LETO_AUTH_KEY ];
static unsigned char * s_pUsers = NULL;   /* the Auth_User lines as HMAC, no plain password stays in memory */
static int             s_iUsers = 0;

HB_BOOL leto_authEnabled( void )
{
   return s_fEnabled;
}

static void leto_authSleep( int iMilliSec )
{
#if defined( HB_OS_WIN )
   Sleep( iMilliSec );
#else
   struct timespec ts;

   ts.tv_sec = iMilliSec / 1000;
   ts.tv_nsec = ( iMilliSec % 1000 ) * 1000000L;
   nanosleep( &ts, NULL );
#endif
}

/* --- certificate: made at each start, only in memory --- */

static SSL_CTX * leto_authContext( void )
{
   EVP_PKEY_CTX * pGen = EVP_PKEY_CTX_new_id( EVP_PKEY_EC, NULL );
   EVP_PKEY *     pKey = NULL;
   X509 *         pCert = X509_new();
   SSL_CTX *      ctx = NULL;
   HB_BOOL        fOk = HB_FALSE;

   if( pGen && pCert && EVP_PKEY_keygen_init( pGen ) == 1 &&
       EVP_PKEY_CTX_set_ec_paramgen_curve_nid( pGen, NID_X9_62_prime256v1 ) == 1 &&
       EVP_PKEY_keygen( pGen, &pKey ) == 1 )
   {
      X509_NAME *   pName = X509_NAME_new();
      unsigned char aSerial[ 8 ];
      BIGNUM *      pBN = NULL;

      if( pName && RAND_bytes( aSerial, sizeof( aSerial ) ) == 1 )
      {
         aSerial[ 0 ] = ( aSerial[ 0 ] & 0x7F ) | 0x40;
         pBN = BN_bin2bn( aSerial, sizeof( aSerial ), NULL );
      }
      if( pBN && BN_to_ASN1_INTEGER( pBN, X509_get_serialNumber( pCert ) ) &&
          X509_set_version( pCert, 2 ) == 1 &&
          X509_gmtime_adj( X509_getm_notBefore( pCert ), -86400L ) &&
          X509_time_adj_ex( X509_getm_notAfter( pCert ), 3650, 0, NULL ) &&
          X509_NAME_add_entry_by_txt( pName, "CN", MBSTRING_ASC, ( const unsigned char * ) "LetoDBf", -1, -1, 0 ) == 1 &&
          X509_set_subject_name( pCert, pName ) == 1 &&
          X509_set_issuer_name( pCert, pName ) == 1 &&
          X509_set_pubkey( pCert, pKey ) == 1 &&
          X509_sign( pCert, pKey, EVP_sha256() ) > 0 )
         ctx = SSL_CTX_new( TLS_server_method() );
      BN_free( pBN );
      X509_NAME_free( pName );
   }
   if( ctx && SSL_CTX_set_min_proto_version( ctx, TLS1_3_VERSION ) == 1 &&
       SSL_CTX_use_certificate( ctx, pCert ) == 1 && SSL_CTX_use_PrivateKey( ctx, pKey ) == 1 &&
       SSL_CTX_check_private_key( ctx ) == 1 && SSL_CTX_set_num_tickets( ctx, 0 ) == 1 )
   {
      /* each connection makes keys of its own */
      SSL_CTX_set_options( ctx, SSL_OP_NO_TICKET );
      SSL_CTX_set_session_cache_mode( ctx, SSL_SESS_CACHE_OFF );
      SSL_CTX_set_read_ahead( ctx, 1 );
      fOk = HB_TRUE;
   }
   if( ! fOk )
   {
      SSL_CTX_free( ctx );
      ctx = NULL;
   }
   X509_free( pCert );
   EVP_PKEY_free( pKey );
   EVP_PKEY_CTX_free( pGen );
   ERR_clear_error();

   return ctx;
}

/* --- the module runs in a program of its own, a new one for each call --- */

#if defined( HB_OS_WIN )

static HB_BOOL leto_authRunNow( const char * pIn, int iIn, char * pOut, int * piOut, int iTimeOut )
{
   SECURITY_ATTRIBUTES  sa;
   STARTUPINFOEXA       si;
   PROCESS_INFORMATION  pi;
   JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
   HANDLE               hInR = NULL, hInW = NULL, hOutR = NULL, hOutW = NULL, hJob, aInherit[ 2 ];
   SIZE_T               nSize = 0;
   HB_U64               llStart = leto_MilliSec();
   char                 szCmd[ HB_PATH_MAX * 2 + 8 ];
   HB_BOOL              fOk = HB_FALSE, fList = HB_FALSE, fRun;
   DWORD                dw;

   sa.nLength = sizeof( sa );
   sa.lpSecurityDescriptor = NULL;
   sa.bInheritHandle = TRUE;
   if( ! CreatePipe( &hInR, &hInW, &sa, 65536 ) )
      return HB_FALSE;
   if( ! CreatePipe( &hOutR, &hOutW, &sa, 65536 ) )
   {
      CloseHandle( hInR );
      CloseHandle( hInW );
      return HB_FALSE;
   }
   SetHandleInformation( hInW, HANDLE_FLAG_INHERIT, 0 );
   SetHandleInformation( hOutR, HANDLE_FLAG_INHERIT, 0 );

   /* it gets these two handles and no other of the server */
   memset( &si, 0, sizeof( si ) );
   memset( &pi, 0, sizeof( pi ) );
   si.StartupInfo.cb = sizeof( si );
   si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
   si.StartupInfo.hStdInput = hInR;
   si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = hOutW;
   aInherit[ 0 ] = hInR;
   aInherit[ 1 ] = hOutW;
   InitializeProcThreadAttributeList( NULL, 1, 0, &nSize );
   si.lpAttributeList = ( LPPROC_THREAD_ATTRIBUTE_LIST ) malloc( nSize );
   if( si.lpAttributeList )
      fList = InitializeProcThreadAttributeList( si.lpAttributeList, 1, 0, &nSize ) != 0;

   /* 256 MB, 1 second CPU time, no further programs, and it ends with the server */
   hJob = CreateJobObjectA( NULL, NULL );
   memset( &limits, 0, sizeof( limits ) );
   limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                                             JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PROCESS_TIME;
   limits.BasicLimitInformation.ActiveProcessLimit = 1;
   limits.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart = 10000000;
   limits.ProcessMemoryLimit = 256 * 1024 * 1024;

   hb_snprintf( szCmd, sizeof( szCmd ), "\"%s\" \"%s\"", s_szWorker, s_szModule );
   fRun = fList && hJob &&
          SetInformationJobObject( hJob, JobObjectExtendedLimitInformation, &limits, sizeof( limits ) ) &&
          UpdateProcThreadAttribute( si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                     aInherit, sizeof( aInherit ), NULL, NULL ) &&
          CreateProcessA( s_szWorker, szCmd, NULL, NULL, TRUE,
                          CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                          NULL, NULL, &si.StartupInfo, &pi );
   if( fRun && ( ! AssignProcessToJobObject( hJob, pi.hProcess ) || ResumeThread( pi.hThread ) == ( DWORD ) -1 ) )
   {
      TerminateProcess( pi.hProcess, 1 );
      WaitForSingleObject( pi.hProcess, 2000 );
      CloseHandle( pi.hProcess );
      CloseHandle( pi.hThread );
      fRun = HB_FALSE;
   }
   if( fList )
      DeleteProcThreadAttributeList( si.lpAttributeList );
   free( si.lpAttributeList );
   CloseHandle( hInR );
   CloseHandle( hOutW );

   if( fRun )
   {
      HB_BOOL fEnded = HB_FALSE;

      /* the pipe takes all at once, it is larger than the largest request */
      fRun = WriteFile( hInW, pIn, ( DWORD ) iIn, &dw, NULL ) && dw == ( DWORD ) iIn;
      CloseHandle( hInW );
      hInW = NULL;
      while( fRun )
      {
         DWORD dwReady = 0;

         fEnded = WaitForSingleObject( pi.hProcess, 0 ) == WAIT_OBJECT_0;  /* before the look into the pipe */
         while( PeekNamedPipe( hOutR, NULL, 0, NULL, &dwReady, NULL ) && dwReady )
         {
            if( *piOut >= LETO_AUTHW_OUT_MAX + 1 ||
                ! ReadFile( hOutR, pOut + *piOut, ( DWORD ) HB_MIN( ( int ) dwReady, LETO_AUTHW_OUT_MAX + 1 - *piOut ), &dw, NULL ) )
            {
               fRun = HB_FALSE;
               break;
            }
            *piOut += ( int ) dw;
         }
         if( fEnded || leto_MilliDiff( llStart ) > ( HB_U64 ) iTimeOut )
            break;
         WaitForSingleObject( pi.hProcess, 2 );
      }
      if( fEnded )
      {
         dw = 1;
         fOk = fRun && GetExitCodeProcess( pi.hProcess, &dw ) && dw == 0 && *piOut <= LETO_AUTHW_OUT_MAX;
      }
      else
      {
         TerminateProcess( pi.hProcess, 1 );
         WaitForSingleObject( pi.hProcess, 2000 );
      }
      CloseHandle( pi.hProcess );
      CloseHandle( pi.hThread );
   }
   if( hJob )
      CloseHandle( hJob );
   if( hInW )
      CloseHandle( hInW );
   CloseHandle( hOutR );

   return fOk;
}

#else

static HB_BOOL leto_authRunNow( const char * pIn, int iIn, char * pOut, int * piOut, int iTimeOut )
{
   /* A pair of sockets: send() can be told to raise no SIGPIPE, for a pipe the
      signal had to be blocked in this thread. */
   posix_spawn_file_actions_t actions;
   int     aIn[ 2 ], aOut[ 2 ];
   char *  aArg[ 3 ];
   char *  aEnv[ 1 ] = { NULL };
   HB_U64  llStart = leto_MilliSec();
   HB_BOOL fOk = HB_FALSE;
   pid_t   pid = -1;
   int     iSent = 0;

   if( socketpair( AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, aIn ) != 0 )
      return HB_FALSE;
   if( pipe2( aOut, O_CLOEXEC ) != 0 )
   {
      close( aIn[ 0 ] );
      close( aIn[ 1 ] );
      return HB_FALSE;
   }
   posix_spawn_file_actions_init( &actions );
   posix_spawn_file_actions_adddup2( &actions, aIn[ 0 ], 0 );
   posix_spawn_file_actions_adddup2( &actions, aOut[ 1 ], 1 );
   posix_spawn_file_actions_adddup2( &actions, aOut[ 1 ], 2 );
#if defined( __GLIBC__ ) && ( __GLIBC__ > 2 || __GLIBC_MINOR__ >= 34 )
   posix_spawn_file_actions_addclosefrom_np( &actions, 3 );
#endif
   /* older systems: letoauth itself closes what it was given, see its main() */
   aArg[ 0 ] = s_szWorker;
   aArg[ 1 ] = s_szModule;
   aArg[ 2 ] = NULL;
   if( posix_spawn( &pid, s_szWorker, &actions, NULL, aArg, aEnv ) != 0 )
      pid = -1;
   posix_spawn_file_actions_destroy( &actions );
   close( aIn[ 0 ] );
   close( aOut[ 1 ] );

   if( pid > 0 )
   {
      HB_BOOL fEnd = HB_FALSE, fFail = HB_FALSE;
      int     iStatus = 0;

      fcntl( aIn[ 1 ], F_SETFL, O_NONBLOCK );
      fcntl( aOut[ 0 ], F_SETFL, O_NONBLOCK );
      while( ! fEnd && ! fFail )
      {
         struct pollfd aPoll[ 2 ];
         int           iLeft = iTimeOut - ( int ) leto_MilliDiff( llStart );

         if( iLeft <= 0 )
            break;
         aPoll[ 0 ].fd = aOut[ 0 ];
         aPoll[ 0 ].events = POLLIN;
         aPoll[ 0 ].revents = 0;
         aPoll[ 1 ].fd = aIn[ 1 ];
         aPoll[ 1 ].events = POLLOUT;
         aPoll[ 1 ].revents = 0;
         if( poll( aPoll, aIn[ 1 ] >= 0 ? 2 : 1, iLeft ) < 0 && errno != EINTR )
            break;
         if( aIn[ 1 ] >= 0 && aPoll[ 1 ].revents )
         {
            ssize_t n = send( aIn[ 1 ], pIn + iSent, iIn - iSent, MSG_NOSIGNAL );

            if( n > 0 )
               iSent += ( int ) n;
            else if( n < 0 && errno != EAGAIN && errno != EINTR )
               fFail = HB_TRUE;
            if( iSent == iIn )
            {
               close( aIn[ 1 ] );
               aIn[ 1 ] = -1;
            }
         }
         if( aPoll[ 0 ].revents )
         {
            ssize_t n = read( aOut[ 0 ], pOut + *piOut, LETO_AUTHW_OUT_MAX + 1 - *piOut );

            if( n > 0 )
            {
               *piOut += ( int ) n;
               fFail = *piOut > LETO_AUTHW_OUT_MAX;
            }
            else if( n == 0 )
               fEnd = HB_TRUE;
            else if( errno != EAGAIN && errno != EINTR )
               fFail = HB_TRUE;
         }
      }
      if( fEnd )  /* it has closed its output, so it is about to end */
      {
         pid_t rc;

         while( ( rc = waitpid( pid, &iStatus, WNOHANG ) ) == 0 && leto_MilliDiff( llStart ) < ( HB_U64 ) iTimeOut )
            leto_authSleep( 1 );
         if( rc == pid )
         {
            pid = -1;
            fOk = iSent == iIn && WIFEXITED( iStatus ) && WEXITSTATUS( iStatus ) == 0;
         }
      }
      if( pid > 0 )
      {
         kill( pid, SIGKILL );
         while( waitpid( pid, &iStatus, 0 ) < 0 && errno == EINTR )
            ;
      }
   }
   if( aIn[ 1 ] >= 0 )
      close( aIn[ 1 ] );
   close( aOut[ 0 ] );

   return fOk;
}

#endif

/* pOut must have LETO_AUTHW_OUT_MAX + 1 bytes */
static HB_BOOL leto_authRun( char cType, const unsigned char * pNonce, const char * p1, int i1,
                             const char * p2, int i2, const char * p3, int i3, char * pOut, int * piOut, HB_BOOL * pfBusy )
{
   HB_U64  llStart = leto_MilliSec();
   char *  pIn;
   int     iIn = 1;
   HB_BOOL fOk;

   *piOut = 0;
   *pfBusy = HB_FALSE;
   if( i1 + i2 + i3 + 45 > LETO_AUTHW_IN_MAX )
      return HB_FALSE;

   for( ;; )  /* hundreds of programs may start at once: let them wait a while */
   {
      LETO_AUTH_LOCK();
      fOk = s_iWorkers < LETO_AUTH_WORKERS;
      if( fOk )
         s_iWorkers++;
      LETO_AUTH_UNLOCK();
      if( fOk )
         break;
      if( leto_MilliDiff( llStart ) > LETO_AUTH_T_QUEUE )
      {
         *pfBusy = HB_TRUE;
         return HB_FALSE;
      }
      leto_authSleep( 5 );
   }

   pIn = ( char * ) OPENSSL_malloc( LETO_AUTHW_IN_MAX );
   if( pIn )
   {
      pIn[ 0 ] = cType;
      if( pNonce )
      {
         memcpy( pIn + 1, pNonce, LETO_AUTH_NONCE );
         iIn += LETO_AUTH_NONCE;
         HB_PUT_LE_UINT32( pIn + iIn, i1 );
         memcpy( pIn + iIn + 4, p1, i1 );
         iIn += 4 + i1;
         HB_PUT_LE_UINT32( pIn + iIn, i2 );
         memcpy( pIn + iIn + 4, p2, i2 );
         iIn += 4 + i2;
         if( i3 )
         {
            HB_PUT_LE_UINT32( pIn + iIn, i3 );
            memcpy( pIn + iIn + 4, p3, i3 );
            iIn += 4 + i3;
         }
      }
      fOk = leto_authRunNow( pIn, iIn, pOut, piOut, pNonce ? LETO_AUTH_T_WORKER : LETO_AUTH_T_PROBE );
      OPENSSL_cleanse( pIn, iIn );
      OPENSSL_free( pIn );
   }
   else
      fOk = HB_FALSE;

   LETO_AUTH_LOCK();
   s_iWorkers--;
   LETO_AUTH_UNLOCK();

   return fOk;
}

/* --- wrong logins of one address must wait: 1, 2, 4 .. seconds, up to 5 minutes --- */

static LETOAUTHBLOCK * leto_authBlock( const char * szAddr, HB_BOOL fNew )
{
   LETOAUTHBLOCK * pOldest = s_aBlock;
   int             i;

   for( i = 0; i < LETO_AUTH_BLOCKED; i++ )
   {
      if( ! strcmp( s_aBlock[ i ].szAddr, szAddr ) )
         return s_aBlock + i;
      if( s_aBlock[ i ].nFree < pOldest->nFree )
         pOldest = s_aBlock + i;
   }
   if( ! fNew )
      return NULL;
   memset( pOldest, 0, sizeof( LETOAUTHBLOCK ) );
   hb_strncpy( pOldest->szAddr, szAddr, sizeof( pOldest->szAddr ) - 1 );
   return pOldest;
}

static HB_BOOL leto_authBlocked( const char * szAddr )
{
   LETOAUTHBLOCK * pBlock;
   HB_BOOL         fBlocked;

   LETO_AUTH_LOCK();
   pBlock = leto_authBlock( szAddr, HB_FALSE );
   fBlocked = pBlock && leto_MilliSec() < pBlock->nFree;
   LETO_AUTH_UNLOCK();
   return fBlocked;
}

static void leto_authResult( const char * szAddr, HB_BOOL fRight )
{
   LETOAUTHBLOCK * pBlock;

   LETO_AUTH_LOCK();
   pBlock = leto_authBlock( szAddr, ! fRight );
   if( pBlock && fRight )
      memset( pBlock, 0, sizeof( LETOAUTHBLOCK ) );
   else if( pBlock )
   {
      int iWait = pBlock->iFailed < 9 ? 1 << pBlock->iFailed : LETO_AUTH_BLOCK_MAX;

      pBlock->iFailed++;
      pBlock->nFree = leto_MilliSec() + ( HB_U64 ) HB_MIN( iWait, LETO_AUTH_BLOCK_MAX ) * 1000;
   }
   LETO_AUTH_UNLOCK();
}

/* --- user and password which the module returns --- */

static HB_BOOL leto_authUserMac( const char * pUser, int iUser, const char * pPass, int iPass, unsigned char * pMac )
{
   unsigned int uiLen = LETO_AUTH_MAC;
   char *       pData = ( char * ) OPENSSL_malloc( iUser + iPass + 1 );
   HB_BOOL      fOk = HB_FALSE;

   if( pData )
   {
      memcpy( pData, pUser, iUser );
      pData[ iUser ] = '\0';
      memcpy( pData + iUser + 1, pPass, iPass );
      fOk = HMAC( EVP_sha256(), s_aUserKey, sizeof( s_aUserKey ), ( unsigned char * ) pData,
                  ( size_t ) iUser + iPass + 1, pMac, &uiLen ) != NULL;
      OPENSSL_cleanse( pData, iUser + iPass + 1 );
      OPENSSL_free( pData );
   }
   return fOk;
}

/* "OAUTH", version 1, 1 = allowed, 2 bytes length + user, 2 bytes length + password */
static HB_BOOL leto_authAllowed( const char * pOut, int iOut, char * szUser, const char ** pszWhy )
{
   int           iUser, iPass, i;
   unsigned char aMac[ LETO_AUTH_MAC ];
   HB_BOOL       fFound = s_iUsers == 0;

   *pszWhy = "the module gave no valid answer";
   if( iOut < 11 || memcmp( pOut, "OAUTH\001", 6 ) || ( pOut[ 6 ] != 0 && pOut[ 6 ] != 1 ) )
      return HB_FALSE;
   iUser = HB_GET_LE_UINT16( pOut + 7 );
   if( iUser > LETO_AUTH_USER_MAX || iUser + 11 > iOut )
      return HB_FALSE;
   iPass = HB_GET_LE_UINT16( pOut + 9 + iUser );
   if( iUser + iPass + 11 != iOut || memchr( pOut + 9, '\0', iUser ) || memchr( pOut + 11 + iUser, '\0', iPass ) )
      return HB_FALSE;
   if( ! pOut[ 6 ] )
   {
      *pszWhy = "refused by the module";
      return HB_FALSE;
   }
   if( ! iUser )
      return HB_FALSE;  /* allowed, but nobody */

   if( ! fFound )
   {
      if( ! leto_authUserMac( pOut + 9, iUser, pOut + 11 + iUser, iPass, aMac ) )
         return HB_FALSE;
      for( i = 0; i < s_iUsers; i++ )
      {
         if( leto_authSame( aMac, s_pUsers + i * LETO_AUTH_MAC, LETO_AUTH_MAC ) )
            fFound = HB_TRUE;
      }
   }
   if( ! fFound )
   {
      *pszWhy = "user and password of the module are in no Auth_User line";
      return HB_FALSE;
   }
   memcpy( szUser, pOut + 9, iUser );
   szUser[ iUser ] = '\0';
   return HB_TRUE;
}

/* --- path: only told to the module, files are opened as without auth:// --- */

static HB_BOOL leto_authPath( const char * pPath, int iPath, char * szResolved, int iMax )
{
   int i, iLen = 0, iStart;

   for( i = 0; i < iPath; i++ )
   {
      if( ( unsigned char ) pPath[ i ] < ' ' )
         return HB_FALSE;
      if( pPath[ i ] == '.' && i + 1 < iPath && pPath[ i + 1 ] == '.' &&
          ( i == 0 || pPath[ i - 1 ] == '/' || pPath[ i - 1 ] == '\\' ) &&
          ( i + 2 == iPath || pPath[ i + 2 ] == '/' || pPath[ i + 2 ] == '\\' ) )
         return HB_FALSE;
   }
   if( iPath == 1 && ( *pPath == '/' || *pPath == '\\' ) )
      iPath = 0;
   if( ! iPath || ! ( *pPath == '/' || *pPath == '\\' || ( iPath > 1 && pPath[ 1 ] == ':' ) ) )
   {
      iLen = ( int ) strlen( s_szRoot );
      if( iLen + iPath + 2 > iMax )
         return HB_FALSE;
      memcpy( szResolved, s_szRoot, iLen );
      if( iPath && iLen && szResolved[ iLen - 1 ] != '/' && szResolved[ iLen - 1 ] != '\\' )
         szResolved[ iLen++ ] = '/';
   }
   if( iLen + iPath + 1 > iMax )
      return HB_FALSE;
   memcpy( szResolved + iLen, pPath, iPath );
   iLen += iPath;
   iStart = iLen > 1 && szResolved[ 1 ] == ':' ? 3 : 1;
   while( iLen > iStart && ( szResolved[ iLen - 1 ] == '/' || szResolved[ iLen - 1 ] == '\\' ) )
      iLen--;
   szResolved[ iLen ] = '\0';
   for( i = 0; i < iLen; i++ )
   {
#if defined( HB_OS_WIN )
      if( szResolved[ i ] == '/' )
         szResolved[ i ] = '\\';
#else
      if( szResolved[ i ] == '\\' )
         szResolved[ i ] = '/';
#endif
   }
   return HB_TRUE;
}

/* --- Auth_Data: the file <firm>.dat, handed to the module --- */

/* length of the content in pData, 0 = there is no file for this firm, -1 = it is not usable.
   szName gets the name of the file, and only if it is there: firm may be a secret. */
static int leto_authData( const char * pFirm, int iFirm, char * pData, char * szName, char * szError, int iErrLen )
{
   char szFile[ HB_PATH_MAX + LETO_AUTH_NAME_MAX + 8 ];
   char szDat[ LETO_AUTH_NAME_MAX + 5 ];
   int  i, iLen = -1;

   *szName = '\0';
   if( ! *s_szData || iFirm > LETO_AUTH_NAME_MAX )
      return 0;
   /* only characters which can not lead to another folder, small ones as the same on all systems */
   for( i = 0; i < iFirm; i++ )
   {
      char c = pFirm[ i ];

      if( c >= 'A' && c <= 'Z' )
         c += 'a' - 'A';
      if( ! ( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '-' || c == '_' ) )
         return 0;
      szDat[ i ] = c;
   }
   strcpy( szDat + i, ".dat" );
   hb_snprintf( szFile, sizeof( szFile ), "%s%s", s_szData, szDat );

   {
#if defined( HB_OS_WIN )
      BY_HANDLE_FILE_INFORMATION fi;
      DWORD  dw = 0;
      HANDLE hFile = CreateFileA( szFile, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                  OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );

      if( hFile == INVALID_HANDLE_VALUE )
      {
         dw = GetLastError();
         if( dw == ERROR_FILE_NOT_FOUND )
            return 0;
         hb_snprintf( szError, iErrLen, "a .dat file cannot be opened (Windows error %lu)", dw );
         return -1;
      }
      /* the name of a device, as con or nul, ends here too */
      if( GetFileType( hFile ) != FILE_TYPE_DISK || ! GetFileInformationByHandle( hFile, &fi ) ||
          ( fi.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) )
         hb_snprintf( szError, iErrLen, "%s is not a regular file", szDat );
      else if( fi.nFileSizeHigh || ! fi.nFileSizeLow || fi.nFileSizeLow > LETO_AUTHW_DATA_MAX )
         hb_snprintf( szError, iErrLen, "%s is empty or larger than %d bytes", szDat, LETO_AUTHW_DATA_MAX );
      else if( ! ReadFile( hFile, pData, fi.nFileSizeLow, &dw, NULL ) || dw != fi.nFileSizeLow )
         hb_snprintf( szError, iErrLen, "%s cannot be read (Windows error %lu)", szDat, GetLastError() );
      else
         iLen = ( int ) dw;
      CloseHandle( hFile );
#else
      struct stat st;
      int         fd = open( szFile, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK );

      if( fd < 0 )
      {
         if( errno == ENOENT )
            return 0;
         hb_snprintf( szError, iErrLen, "a .dat file cannot be opened (%s)", strerror( errno ) );
         return -1;
      }
      if( fstat( fd, &st ) != 0 || ! S_ISREG( st.st_mode ) )
         hb_snprintf( szError, iErrLen, "%s is not a regular file", szDat );
      else if( st.st_size <= 0 || st.st_size > LETO_AUTHW_DATA_MAX )
         hb_snprintf( szError, iErrLen, "%s is empty or larger than %d bytes", szDat, LETO_AUTHW_DATA_MAX );
      else if( read( fd, pData, st.st_size ) != ( ssize_t ) st.st_size )
         hb_snprintf( szError, iErrLen, "%s cannot be read", szDat );
      else
         iLen = ( int ) st.st_size;
      close( fd );
#endif
   }
   if( iLen > 0 )
      strcpy( szName, szDat );
   return iLen;
}

/* the real name of a folder, with a separator at its end */
static HB_BOOL leto_authFolder( const char * szFolder, char * szReal, int iMax )
{
   int iLen;
#if defined( HB_OS_WIN )
   HANDLE hFolder = CreateFileA( szFolder, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                 OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL );
   BY_HANDLE_FILE_INFORMATION fi;

   if( hFolder == INVALID_HANDLE_VALUE )
      return HB_FALSE;
   iLen = ( int ) GetFinalPathNameByHandleA( hFolder, szReal, iMax - 2, 0 );
   if( ! GetFileInformationByHandle( hFolder, &fi ) || ! ( fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
      iLen = 0;
   CloseHandle( hFolder );
   if( iLen <= 0 || iLen >= iMax - 2 )
      return HB_FALSE;
   if( szReal[ iLen - 1 ] != '\\' )
      strcpy( szReal + iLen, "\\" );
#else
   struct stat st;
   char *      ptr = realpath( szFolder, NULL );

   if( ! ptr )
      return HB_FALSE;
   iLen = ( int ) strlen( ptr );
   if( stat( ptr, &st ) != 0 || ! S_ISDIR( st.st_mode ) || iLen >= iMax - 2 )
      iLen = 0;
   else
      strcpy( szReal, ptr );
   free( ptr );
   if( ! iLen )
      return HB_FALSE;
   if( szReal[ iLen - 1 ] != '/' )
      strcpy( szReal + iLen, "/" );
#endif
   return HB_TRUE;
}

/* --- logins --- */

static LETOAUTHLOGIN * leto_authEnter( LETOAUTH * pAuth, const char * szUser )
{
   LETOAUTHLOGIN * pLogin = ( LETOAUTHLOGIN * ) OPENSSL_zalloc( sizeof( LETOAUTHLOGIN ) );

   if( pLogin )
   {
      if( ! leto_authSession( pAuth, &pLogin->session ) )
      {
         OPENSSL_clear_free( pLogin, sizeof( LETOAUTHLOGIN ) );
         return NULL;
      }
      hb_strncpy( pLogin->szUser, szUser, LETO_AUTH_USER_MAX );
      pLogin->iUsed = 1;
      LETO_AUTH_LOCK();
      pLogin->pNext = s_pLogins;
      s_pLogins = pLogin;
      LETO_AUTH_UNLOCK();
   }
   return pLogin;
}

/* a connection ends; with the last one the secret is gone */
void leto_authLeave( LETOAUTHLOGIN * pLogin )
{
   if( pLogin )
   {
      LETO_AUTH_LOCK();
      if( --pLogin->iUsed == 0 )
      {
         LETOAUTHLOGIN ** pp = &s_pLogins;

         while( *pp && *pp != pLogin )
            pp = &( *pp )->pNext;
         if( *pp )
            *pp = pLogin->pNext;
      }
      else
         pLogin = NULL;
      LETO_AUTH_UNLOCK();
      if( pLogin )
         OPENSSL_clear_free( pLogin, sizeof( LETOAUTHLOGIN ) );
   }
}

static LETOAUTHLOGIN * leto_authJoined( LETOAUTH * pAuth, const unsigned char * pMsg, unsigned char * pMac )
{
   LETOAUTHLOGIN * pLogin;
   LETOAUTHSESSION session;
   unsigned char   aMac[ LETO_AUTH_MAC ];

   LETO_AUTH_LOCK();
   for( pLogin = s_pLogins; pLogin; pLogin = pLogin->pNext )
   {
      if( leto_authSame( pLogin->session.sid, pMsg, LETO_AUTH_SID ) )
      {
         pLogin->iUsed++;
         session = pLogin->session;
         break;
      }
   }
   LETO_AUTH_UNLOCK();

   if( pLogin )
   {
      if( ! leto_authMac( session.key, "LetoDBf join client v1", leto_authBinding( pAuth ), aMac ) ||
          ! leto_authSame( aMac, pMsg + LETO_AUTH_SID, LETO_AUTH_MAC ) ||
          ! leto_authMac( session.key, "LetoDBf join server v1", leto_authBinding( pAuth ), pMac ) )
      {
         leto_authLeave( pLogin );
         pLogin = NULL;
      }
      OPENSSL_cleanse( &session, sizeof( session ) );
   }
   return pLogin;
}

/* 'letodb stop' knows the server, because it can read the protected module */
static HB_BOOL leto_authAdminMac( LETOAUTH * pAuth, unsigned char * pMac, char * szError, int iErrLen )
{
   unsigned long   ulLen;
   unsigned char * pModule = leto_authModule( s_szModule, &ulLen, szError, iErrLen );
   unsigned char   aKey[ SHA256_DIGEST_LENGTH ];
   unsigned int    uiLen = 0;
   HB_BOOL         fOk = HB_FALSE;

   if( pModule )
   {
      fOk = EVP_Digest( pModule, ulLen, aKey, &uiLen, EVP_sha256(), NULL ) == 1 &&
            leto_authMac( aKey, "LetoDBf admin v1", leto_authBinding( pAuth ), pMac );
      OPENSSL_cleanse( aKey, sizeof( aKey ) );
      OPENSSL_cleanse( pModule, ulLen );
      free( pModule );
   }
   return fOk;
}

/* side of 'letodb stop' */
LETOAUTH * leto_authAdmin( HB_SOCKET hSocket )
{
   LETOAUTH *    pAuth = leto_authNew( hSocket, NULL, LETO_AUTH_T_HANDSHAKE );
   unsigned char aMac[ LETO_AUTH_MAC ];
   char          szError[ 256 ], cType;

   if( pAuth )
   {
      if( ! leto_authAdminMac( pAuth, aMac, szError, sizeof( szError ) ) ||
          ! leto_authMsgSend( pAuth, LETO_AUTH_ADMIN, aMac, sizeof( aMac ) ) ||
          leto_authMsgRecv( pAuth, &cType, szError, sizeof( szError ) ) < 0 || cType != LETO_AUTH_OK )
      {
         leto_authFree( pAuth );
         pAuth = NULL;
      }
   }
   return pAuth;
}

/* a client without auth:// waits for the greeting: tell it instead of letting it wait */
static HB_BOOL leto_authSilent( HB_SOCKET hSocket )
{
   int iReady;
#if defined( HB_HAS_POLL ) || ! defined( HB_OS_WIN )
   struct pollfd aPoll[ 1 ];

   aPoll[ 0 ].fd = hSocket;
   aPoll[ 0 ].events = POLLIN;
   aPoll[ 0 ].revents = 0;
   iReady = poll( aPoll, 1, LETO_AUTH_T_SILENT );
#else
   fd_set         readfds;  /* Windows: the number of a socket does not matter */
   struct timeval tv;

   tv.tv_sec = LETO_AUTH_T_SILENT / 1000;
   tv.tv_usec = 0;
   FD_ZERO( &readfds );
   FD_SET( hSocket, &readfds );
   iReady = select( 0, &readfds, NULL, NULL, &tv );
#endif
   if( iReady == 0 )
   {
      static const char s_szText[] = "-ERR:AUTH_ONLY";
      char              szMsg[ 4 + sizeof( s_szText ) ];

      HB_PUT_LE_UINT32( szMsg, sizeof( s_szText ) - 1 );
      memcpy( szMsg + 4, s_szText, sizeof( s_szText ) );
#if defined( MSG_NOSIGNAL )
      send( hSocket, szMsg, 3 + sizeof( s_szText ), MSG_NOSIGNAL );
#else
      send( hSocket, szMsg, 3 + sizeof( s_szText ), 0 );
#endif
      return HB_TRUE;
   }
   return HB_FALSE;
}

static int leto_authPut( char * pTo, const void * pData, int iLen )
{
   HB_PUT_LE_UINT32( pTo, iLen );
   memcpy( pTo + 4, pData, iLen );
   return iLen + 4;
}

/* The whole login of one connection, up to the greeting. Without HVM: it waits for
   the network and for the module. NULL = refused, szLog tells why; the client is
   told only what helps nobody to guess. Accepted: szLog is "joined" if a further
   connection joined a login, else empty or the name of the file from Auth_Data. */
LETOAUTH * leto_authServe( HB_SOCKET hSocket, const char * szAddr, char * szUser, HB_BOOL * pfAdmin,
                           LETOAUTHLOGIN ** ppLogin, char * szLog, int iLogLen )
{
   LETOAUTH *      pAuth;
   LETOAUTHLOGIN * pLogin = NULL;
   const char *    szTell = "login refused";
   const char *    szWhy = NULL;
   char *          pMsg, * pTrans, * pOut, * pData;
   char            szName[ LETO_AUTH_NAME_MAX + 5 ] = "";
   char            szPath[ HB_PATH_MAX + LETO_AUTH_PATH_MAX ];
   unsigned char   aNonce[ LETO_AUTH_NONCE ], aMac[ LETO_AUTH_MAC ];
   char            cType;
   int             iTrans = 0, iOut, iData = 0;
   long            lLen;
   HB_BOOL         fBusy = HB_FALSE, fOk = HB_FALSE;

   *szUser = '\0';
   *pfAdmin = HB_FALSE;
   *ppLogin = NULL;
   *szLog = '\0';

   if( leto_authSilent( hSocket ) )
   {
      hb_snprintf( szLog, iLogLen, "a client without auth://" );
      return NULL;
   }
   pAuth = leto_authNew( hSocket, s_pCtx, LETO_AUTH_T_HANDSHAKE );
   if( ! pAuth )
   {
      hb_snprintf( szLog, iLogLen, "no encrypted line, not an auth:// client" );
      return NULL;
   }

   pMsg = ( char * ) OPENSSL_zalloc( LETO_AUTH_MSG_MAX );
   pTrans = ( char * ) OPENSSL_zalloc( 64 + 4 * 4 + LETO_AUTH_NONCE + LETO_AUTH_BIND + LETO_AUTH_FIRM_MAX + LETO_AUTH_PATH_MAX );
   pOut = ( char * ) OPENSSL_zalloc( LETO_AUTH_NONCE + LETO_AUTHW_OUT_MAX + 1 );

   pData = ( char * ) OPENSSL_zalloc( LETO_AUTHW_DATA_MAX );

   lLen = pMsg && pTrans && pOut && pData ? leto_authMsgRecv( pAuth, &cType, pMsg, LETO_AUTH_MSG_MAX ) : -1;
   if( lLen < 0 )
      szWhy = "no login request came";
   else if( cType == LETO_AUTH_JOIN && lLen == LETO_AUTH_SID + LETO_AUTH_MAC )
   {
      pLogin = leto_authJoined( pAuth, ( unsigned char * ) pMsg, aMac );
      if( ! pLogin )
         szWhy = "wants to join an unknown login";
      else if( ! leto_authMsgSend( pAuth, LETO_AUTH_JOINED, aMac, sizeof( aMac ) ) )
         szWhy = "lost while it joined a login";
      else
      {
         fOk = HB_TRUE;
         hb_strncpy( szLog, "joined", iLogLen - 1 );
      }
   }
   else if( cType == LETO_AUTH_ADMIN && lLen == LETO_AUTH_MAC )
   {
      if( ! leto_authAdminMac( pAuth, aMac, szLog, iLogLen ) || ! leto_authSame( aMac, pMsg, LETO_AUTH_MAC ) )
         szWhy = "wrong key for stop or reload";
      else
         fOk = *pfAdmin = leto_authMsgSend( pAuth, LETO_AUTH_OK, NULL, 0 ) != 0;
   }
   else if( cType == LETO_AUTH_BEGIN && lLen >= 8 )
   {
      unsigned long ulFirm = HB_GET_LE_UINT32( pMsg ), ulPath = 0;

      if( ulFirm >= 1 && ulFirm <= LETO_AUTH_FIRM_MAX && ulFirm + 8 <= ( unsigned long ) lLen )
         ulPath = HB_GET_LE_UINT32( pMsg + 4 + ulFirm );
      else
         ulFirm = 0;

      if( leto_authBlocked( szAddr ) )
      {
         szWhy = "too early after a wrong login";
         szTell = "wait after wrong login";
      }
      else if( ! ulFirm || ulPath > LETO_AUTH_PATH_MAX || ulFirm + ulPath + 8 != ( unsigned long ) lLen ||
               ! leto_authPath( pMsg + 8 + ulFirm, ( int ) ulPath, szPath, LETO_AUTH_PATH_MAX ) )
         szWhy = "firm or path are not valid";
      else if( ! leto_authRandom( aNonce, sizeof( aNonce ) ) )
         szWhy = "no random numbers";
      /* read once, so both calls of the module see the same if the file is changed meanwhile */
      else if( ( iData = leto_authData( pMsg + 4, ( int ) ulFirm, pData, szName, szLog, iLogLen ) ) < 0 )
         szWhy = szLog;
      else
      {
         iTrans = ( int ) strlen( LETO_AUTH_TRANSCRIPT );
         memcpy( pTrans, LETO_AUTH_TRANSCRIPT, iTrans );
         iTrans += leto_authPut( pTrans + iTrans, aNonce, LETO_AUTH_NONCE );
         iTrans += leto_authPut( pTrans + iTrans, leto_authBinding( pAuth ), LETO_AUTH_BIND );
         iTrans += leto_authPut( pTrans + iTrans, pMsg + 4, ( int ) ulFirm );
         iTrans += leto_authPut( pTrans + iTrans, pMsg + 8 + ulFirm, ( int ) ulPath );

         leto_authDeadline( pAuth, LETO_AUTH_T_LOGIN );
         memcpy( pOut, aNonce, LETO_AUTH_NONCE );
         if( ! leto_authRun( LETO_AUTHW_SERVER, aNonce, pTrans, iTrans, szPath, ( int ) strlen( szPath ),
                             pData, iData, pOut + LETO_AUTH_NONCE, &iOut, &fBusy ) ||
             iOut < 1 || iOut > LETO_AUTH_PROOF_MAX )
            szWhy = fBusy ? "server is busy with other logins" : "no proof from OADS_AUTH_SERVER_V2()";
         else if( ! leto_authMsgSend( pAuth, LETO_AUTH_BEGUN, pOut, LETO_AUTH_NONCE + iOut ) )
            szWhy = "lost during login";
         else if( ( lLen = leto_authMsgRecv( pAuth, &cType, pMsg, LETO_AUTH_PROOF_MAX ) ) < 1 || cType != LETO_AUTH_COMPLETE )
            szWhy = "login cancelled by the application, or no answer in 30 seconds";
         else if( ! leto_authRun( LETO_AUTHW_VERIFY, aNonce, pTrans, iTrans, pMsg, ( int ) lLen,
                                  pData, iData, pOut, &iOut, &fBusy ) )
         {
            szWhy = fBusy ? "server is busy with other logins" : "OADS_AUTH_VERIFY_V2() failed";
            if( ! fBusy )
               leto_authResult( szAddr, HB_FALSE );
         }
         else if( ! leto_authAllowed( pOut, iOut, szUser, &szWhy ) )
            leto_authResult( szAddr, HB_FALSE );
         else if( ( pLogin = leto_authEnter( pAuth, szUser ) ) == NULL )
            szWhy = "out of memory";
         else
         {
            szWhy = NULL;
            leto_authResult( szAddr, HB_TRUE );
            fOk = leto_authMsgSend( pAuth, LETO_AUTH_OK, NULL, 0 ) != 0;
            if( ! fOk )
               szWhy = "lost during login";
         }
         if( fBusy )
            szTell = "server busy";
      }
   }
   else
      szWhy = "unknown request";

   OPENSSL_clear_free( pMsg, LETO_AUTH_MSG_MAX );
   OPENSSL_clear_free( pTrans, iTrans );
   OPENSSL_clear_free( pOut, LETO_AUTH_NONCE + LETO_AUTHW_OUT_MAX + 1 );
   OPENSSL_clear_free( pData, LETO_AUTHW_DATA_MAX );

   if( fOk )
   {
      leto_authDeadline( pAuth, 0 );
      if( pLogin )
         hb_strncpy( szUser, pLogin->szUser, LETO_AUTH_USER_MAX );
      if( *szName )
         hb_strncpy( szLog, szName, iLogLen - 1 );
      *ppLogin = pLogin;
   }
   else
   {
      leto_authMsgSend( pAuth, LETO_AUTH_NO, szTell, ( unsigned long ) strlen( szTell ) );
      leto_authLeave( pLogin );
      leto_authFree( pAuth );
      pAuth = NULL;
      *szUser = '\0';
      if( ! *szLog )
         hb_snprintf( szLog, iLogLen, "%s%s%s", szWhy ? szWhy : "?", *szName ? ", with " : "",
                      *szName ? szName : iTrans && *s_szData ? ", without a .dat file" : "" );
   }
   return pAuth;
}

/* leto_AuthConfig( cModule, cWorker, cDataPath, aUsers, lOnlyClient, cData, @lInside )
   -> "" or why it does not work. lInside = .T. if clients can reach the folder cData */
HB_FUNC( LETO_AUTHCONFIG )
{
   PHB_ITEM        pUsers = hb_param( 4, HB_IT_ARRAY );
   HB_SIZE         n, nUsers = pUsers ? hb_arrayLen( pUsers ) : 0;
   char            szError[ 512 ] = "", szWhy[ 256 ];
   char            szOut[ LETO_AUTHW_OUT_MAX + 1 ];
   unsigned char * pModule;
   unsigned long   ulLen;
   int             iOut;
   HB_BOOL         fBusy;

   hb_strncpy( s_szModule, hb_parcx( 1 ), sizeof( s_szModule ) - 1 );
   hb_strncpy( s_szWorker, hb_parcx( 2 ), sizeof( s_szWorker ) - 1 );
   hb_strncpy( s_szRoot, hb_parcx( 3 ), sizeof( s_szRoot ) - 1 );
   if( ! hb_parl( 5 ) )
   {
      pModule = leto_authModule( s_szModule, &ulLen, szWhy, sizeof( szWhy ) );
      if( ! pModule )
         hb_snprintf( szError, sizeof( szError ), "module '%s' %s", s_szModule, szWhy );
      else if( ! leto_authRandom( s_aUserKey, sizeof( s_aUserKey ) ) || ( s_pCtx = leto_authContext() ) == NULL )
         hb_snprintf( szError, sizeof( szError ), "OpenSSL cannot make the certificate" );
      else if( ! leto_authRun( LETO_AUTHW_PROBE, NULL, NULL, 0, NULL, 0, NULL, 0, szOut, &iOut, &fBusy ) ||
               iOut != ( int ) strlen( LETO_AUTHW_READY ) || memcmp( szOut, LETO_AUTHW_READY, iOut ) )
         hb_snprintf( szError, sizeof( szError ), "'%s' cannot run the module '%s': %.*s", s_szWorker, s_szModule,
                      iOut > 0 ? HB_MIN( iOut, 200 ) : 9, iOut > 0 ? szOut : "no answer" );
      if( pModule )
      {
         OPENSSL_cleanse( pModule, ulLen );
         free( pModule );
      }
      s_szData[ 0 ] = '\0';
      if( ! *szError && hb_parclen( 6 ) )
      {
         char szRoot[ HB_PATH_MAX ];
         int  iRoot;

         if( ! leto_authFolder( hb_parc( 6 ), s_szData, sizeof( s_szData ) ) )
         {
            s_szData[ 0 ] = '\0';
            hb_snprintf( szError, sizeof( szError ), "Auth_Data '%s' is not a folder, or not reachable", hb_parc( 6 ) );
         }
         else if( ! *s_szRoot )
            hb_storl( HB_TRUE, 7 );
         else if( leto_authFolder( s_szRoot, szRoot, sizeof( szRoot ) ) )
         {
            iRoot = ( int ) strlen( szRoot );
#if defined( HB_OS_WIN )
            hb_storl( ! hb_strnicmp( s_szData, szRoot, iRoot ), 7 );
#else
            hb_storl( ! strncmp( s_szData, szRoot, iRoot ), 7 );
#endif
         }
      }
      if( ! *szError && nUsers )
      {
         s_pUsers = ( unsigned char * ) hb_xgrabz( nUsers * LETO_AUTH_MAC );
         for( n = 1; n <= nUsers && ! *szError; n++ )
         {
            const char * szLine = hb_arrayGetCPtr( pUsers, n );
            const char * ptr = strchr( szLine, ':' );

            if( ! ptr || ptr == szLine || ptr - szLine > LETO_AUTH_USER_MAX || hb_arrayGetCLen( pUsers, n ) > LETO_AUTH_PROOF_MAX ||
                ! leto_authUserMac( szLine, ( int ) ( ptr - szLine ), ptr + 1, ( int ) strlen( ptr + 1 ),
                                    s_pUsers + s_iUsers++ * LETO_AUTH_MAC ) )
               hb_snprintf( szError, sizeof( szError ), "Auth_User line %d is not user:password", ( int ) n );
         }
      }
   }
   s_fEnabled = ! *szError;
   hb_retc( szError );
}

#else

HB_FUNC( LETO_AUTHCONFIG )
{
   hb_retc( "this server was built without auth://" );
}

#endif  /* LETO_AUTH */
