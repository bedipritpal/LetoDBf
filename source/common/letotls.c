#if defined( _WIN32 )
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include "hbapi.h"
#include "funcleto.h"
#include "letotls.h"
#include "letoline.h"
#include "hbsocket.h"

#if defined( LETO_TLS )
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <openssl/pem.h>
#include <openssl/sslerr.h>
#include <openssl/crypto.h>
#include <openssl/x509_vfy.h>
#include <time.h>
#include <sys/stat.h>
#if defined( HB_OS_WIN )
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#endif

int leto_tlsStopToken( void * tls, unsigned char token[ 32 ] )
{
   static const char label[] = "EXPORTER-LetoDBf-local-shutdown-v1";
   static const unsigned char context[] = LETO_PASSWORD;
   return tls && SSL_export_keying_material( ( SSL * ) tls, token, 32,
      label, sizeof( label ) - 1, context, sizeof( context ) - 1, 1 ) == 1;
}

int leto_tlsCheckStopToken( void * tls, const unsigned char token[ 32 ] )
{
   unsigned char expected[ 32 ];
   int ok = leto_tlsStopToken( tls, expected ) &&
            CRYPTO_memcmp( expected, token, sizeof( expected ) ) == 0;
   OPENSSL_cleanse( expected, sizeof( expected ) );
   return ok;
}

/* OpenSSL's socket BIO may raise SIGPIPE on Unix when a peer disconnects. */
#if ! defined( HB_OS_WIN ) && defined( MSG_NOSIGNAL )
#include <stdint.h>
static BIO_METHOD * s_socketMethod;
static CRYPTO_ONCE s_socketOnce = CRYPTO_ONCE_STATIC_INIT;

static int leto_bioCreate( BIO * bio )
{
   BIO_set_init( bio, 1 );
   return 1;
}

static int leto_bioDestroy( BIO * bio )
{
   if( bio )
      BIO_set_data( bio, NULL );
   return 1;
}

static int leto_bioRead( BIO * bio, char * buffer, int size )
{
   int rc;
   BIO_clear_retry_flags( bio );
   rc = ( int ) recv( ( HB_SOCKET ) ( intptr_t ) BIO_get_data( bio ), buffer, size, 0 );
   if( rc < 0 && ( errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ) )
      BIO_set_retry_read( bio );
   return rc;
}

static int leto_bioWrite( BIO * bio, const char * buffer, int size )
{
   int rc;
   BIO_clear_retry_flags( bio );
   rc = ( int ) send( ( HB_SOCKET ) ( intptr_t ) BIO_get_data( bio ), buffer, size, MSG_NOSIGNAL );
   if( rc < 0 && ( errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ) )
      BIO_set_retry_write( bio );
   return rc;
}

static long leto_bioControl( BIO * bio, int command, long number, void * pointer )
{
   ( void ) bio;
   ( void ) number;
   ( void ) pointer;
   return command == BIO_CTRL_FLUSH ? 1 : 0;
}

static void leto_bioInit( void )
{
   BIO_METHOD * method = BIO_meth_new( BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "Leto socket" );
   if( method && BIO_meth_set_create( method, leto_bioCreate ) &&
       BIO_meth_set_destroy( method, leto_bioDestroy ) &&
       BIO_meth_set_read( method, leto_bioRead ) &&
       BIO_meth_set_write( method, leto_bioWrite ) &&
       BIO_meth_set_ctrl( method, leto_bioControl ) )
      s_socketMethod = method;
   else
      BIO_meth_free( method );
}
#endif

/* Client: a server which also accepts plain connections has sent its plain greeting,
   it must not be read as TLS. Called before each read until TLS follows. */
static long leto_tlsBeforeRead( BIO * bio, int operation, const char * data, size_t len, int argi,
                                long argl, int ret, size_t * processed )
{
   ( void ) data;
   ( void ) len;
   ( void ) argi;
   ( void ) argl;
   ( void ) processed;
   if( operation == BIO_CB_READ )
   {
      HB_SOCKET socket;
      int skipped;
      memcpy( &socket, BIO_get_callback_arg( bio ), sizeof( socket ) );
      skipped = leto_lineSkip( socket, 0 );
      BIO_clear_retry_flags( bio );
      if( skipped <= 0 )
      {
         if( skipped == 0 )
            BIO_set_retry_read( bio );
         return -1;
      }
      BIO_set_callback_ex( bio, NULL );  /* the next reads can begin inside of a TLS record */
   }
   return ret;
}

static int leto_tlsSocket( SSL * ssl, HB_SOCKET socket )
{
#if ! defined( HB_OS_WIN ) && defined( MSG_NOSIGNAL )
   BIO * bio;
   if( ! CRYPTO_THREAD_run_once( &s_socketOnce, leto_bioInit ) || ! s_socketMethod )
      return 0;
   bio = BIO_new( s_socketMethod );
   if( ! bio )
      return 0;
   BIO_set_data( bio, ( void * ) ( intptr_t ) socket );
   SSL_set_bio( ssl, bio, bio );
   return 1;
#else
   #if defined( SO_NOSIGPIPE )
   int enabled = 1;
   if( setsockopt( socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof( enabled ) ) != 0 )
      return 0;
   #endif
   return SSL_set_fd( ssl, ( int ) socket );
#endif
}

int leto_tlsEnabled( void )
{
   const char * mode = getenv( "LETO_TRANSPORT" );
#if defined( LETO_TLS_OPTIONAL )
   return mode && strcmp( mode, "tls" ) == 0;
#endif
   /* Only the exact legacy value opts out. Unknown values fail closed. */
   return ! mode || strcmp( mode, "legacy" ) != 0;
}

static int leto_tlsResumeEnabled( void )
{
   const char * value = getenv( "LETO_TLS_RESUMPTION" );
   return ! value || strcmp( value, "0" ) != 0;
}

static int leto_tlsNonblocking( HB_SOCKET socket, int enable
#if ! defined( HB_OS_WIN )
                               , int * original
#endif
                               )
{
#if defined( HB_OS_WIN )
   u_long mode = enable ? 1 : 0;
   return ioctlsocket( socket, FIONBIO, &mode ) == 0;
#else
   if( enable )
   {
      *original = fcntl( socket, F_GETFL, 0 );
      return *original >= 0 && fcntl( socket, F_SETFL, *original | O_NONBLOCK ) == 0;
   }
   return fcntl( socket, F_SETFL, *original ) == 0;
#endif
}

static int leto_tlsHandshake( SSL * ssl, HB_SOCKET socket, int server, int timeout,
                              LETO_TLS_ERROR * diagnostic )
{
   int result = 0;
#if ! defined( HB_OS_WIN )
   int original = 0;
#endif
   if( ! leto_tlsNonblocking( socket, 1
#if ! defined( HB_OS_WIN )
                              , &original
#endif
                              ) )
      return 0;
   if( ! server )
   {
      BIO_set_callback_arg( SSL_get_rbio( ssl ), ( char * ) &socket );
      BIO_set_callback_ex( SSL_get_rbio( ssl ), leto_tlsBeforeRead );
   }
   for( ;; )
   {
      int rc;
      ERR_clear_error();
      rc = server ? SSL_accept( ssl ) : SSL_connect( ssl );
      int err;
#if defined( HB_OS_WIN )
      fd_set reads, writes;
      struct timeval tv;
#else
      struct pollfd wait;  /* select() is limited to the first 1024 handles */
      int ready;
#endif
      if( rc == 1 )
      {
         result = 1;
         break;
      }
      err = SSL_get_error( ssl, rc );
      if( err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE )
      {
         if( diagnostic )
         {
            diagnostic->sslError = err;
#if defined( HB_OS_WIN )
            diagnostic->systemError = WSAGetLastError();
#else
            diagnostic->systemError = errno;
#endif
            diagnostic->opensslError = ERR_peek_last_error();
            ERR_error_string_n( diagnostic->opensslError, diagnostic->opensslText,
                                sizeof( diagnostic->opensslText ) );
            hb_strncpy( diagnostic->sslState, SSL_state_string_long( ssl ),
                        sizeof( diagnostic->sslState ) - 1 );
         }
         break;
      }
#if defined( HB_OS_WIN )
      FD_ZERO( &reads );
      FD_ZERO( &writes );
      if( err == SSL_ERROR_WANT_READ )
         FD_SET( socket, &reads );
      else
         FD_SET( socket, &writes );
      tv.tv_sec = timeout / 1000;
      tv.tv_usec = ( timeout % 1000 ) * 1000;
      if( select( ( int ) socket + 1, &reads, &writes, NULL, &tv ) <= 0 )
         break;
#else
      wait.fd = socket;
      wait.events = err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT;
      wait.revents = 0;
      do
         ready = poll( &wait, 1, timeout );
      while( ready < 0 && errno == EINTR );
      if( ready <= 0 )
         break;
#endif
   }
   if( ! server )
   {
      BIO_set_callback_ex( SSL_get_rbio( ssl ), NULL );
      BIO_set_callback_arg( SSL_get_rbio( ssl ), NULL );
   }
   if( ! leto_tlsNonblocking( socket, 0
#if ! defined( HB_OS_WIN )
                               , &original
#endif
                               ) )
      result = 0;
   return result;
}

static char s_tlsServerCert[ 4096 ];
static char s_tlsServerKey[ 4096 ];

int leto_tlsSetServerFiles( const char * cert, const char * key )
{
   if( ! cert || ! *cert || ! key || ! *key ||
       strlen( cert ) >= sizeof( s_tlsServerCert ) ||
       strlen( key ) >= sizeof( s_tlsServerKey ) )
      return 0;
   strcpy( s_tlsServerCert, cert );
   strcpy( s_tlsServerKey, key );
   return 1;
}

static const char * leto_tlsServerFile( int key )
{
   const char * path = key ? s_tlsServerKey : s_tlsServerCert;
   return *path ? path : getenv( key ? "LETO_TLS_KEY" : "LETO_TLS_CERT" );
}

static SSL_CTX * leto_tlsContextCreate( int server, const char * first, const char * second )
{
   SSL_CTX * ctx = SSL_CTX_new( server ? TLS_server_method() : TLS_client_method() );
   if( ! ctx )
      return NULL;
   if( ! SSL_CTX_set_min_proto_version( ctx, TLS1_3_VERSION ) ||
       ! SSL_CTX_set_max_proto_version( ctx, TLS1_3_VERSION ) ||
       ! SSL_CTX_set_ciphersuites( ctx, "TLS_CHACHA20_POLY1305_SHA256" ) )
      goto fail;
   if( server )
   {
      static const unsigned char sessionContext[] = "LetoDBf TLS 1";
      const char * cert = first;
      const char * key = second;
      if( ! cert || ! *cert || ! key || ! *key ||
          ! SSL_CTX_use_certificate_chain_file( ctx, cert ) ||
          ! SSL_CTX_use_PrivateKey_file( ctx, key, SSL_FILETYPE_PEM ) ||
          ! SSL_CTX_check_private_key( ctx ) )
         goto fail;
      /* Tickets allow 1-RTT resumption. Early data is never accepted. */
      if( ! SSL_CTX_set_num_tickets( ctx, leto_tlsResumeEnabled() ? 2 : 0 ) ||
          ! SSL_CTX_set_max_early_data( ctx, 0 ) ||
          ! SSL_CTX_set_session_id_context( ctx, sessionContext, sizeof( sessionContext ) - 1 ) )
         goto fail;
   }
   else
   {
      const char * ca = first;
      SSL_CTX_set_verify( ctx, SSL_VERIFY_PEER, NULL );
      if( ! SSL_CTX_set_max_early_data( ctx, 0 ) )
         goto fail;
      if( ca && *ca ? ! SSL_CTX_load_verify_locations( ctx, ca, NULL ) :
                      ! SSL_CTX_set_default_verify_paths( ctx ) )
         goto fail;
   }
   return ctx;
fail:
   SSL_CTX_free( ctx );
   return NULL;
}

typedef struct
{
   SSL_CTX * ctx;
   char * firstPath;
   char * secondPath;
   struct stat firstStat;
   struct stat secondStat;
} LETO_TLS_CONTEXT_CACHE;

static CRYPTO_ONCE s_contextOnce = CRYPTO_ONCE_STATIC_INIT;
static CRYPTO_RWLOCK * s_contextLock;
static LETO_TLS_CONTEXT_CACHE s_contextCache[ 2 ];

static void leto_tlsContextInit( void )
{
   s_contextLock = CRYPTO_THREAD_lock_new();
}

static int leto_tlsSameFile( const struct stat * a, const struct stat * b )
{
   return a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
          a->st_mode == b->st_mode && a->st_size == b->st_size &&
          a->st_mtime == b->st_mtime
#if defined( __linux__ )
          && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec
#endif
          ;
}

/* Share immutable contexts. Each caller receives its own reference.
 * System trust stores are loaded per connection because their paths and
 * contents are controlled outside LetoDBf.
 */
static SSL_CTX * leto_tlsContextFiles( int server, const char * first, const char * second )
{
   LETO_TLS_CONTEXT_CACHE * cache;
   struct stat firstStat, secondStat, checkFirst, checkSecond;
   SSL_CTX * result = NULL;

   if( ! first || ! *first || ( server && ( ! second || ! *second ) ) )
      return leto_tlsContextCreate( server, first, second );
   if( ! CRYPTO_THREAD_run_once( &s_contextOnce, leto_tlsContextInit ) ||
       ! s_contextLock || ! CRYPTO_THREAD_write_lock( s_contextLock ) )
      return NULL;

   cache = &s_contextCache[ server ? 1 : 0 ];
   if( stat( first, &firstStat ) != 0 || ( server && stat( second, &secondStat ) != 0 ) )
      goto invalidate;
   if( cache->ctx && strcmp( cache->firstPath, first ) == 0 &&
       ( ! server || strcmp( cache->secondPath, second ) == 0 ) &&
       leto_tlsSameFile( &cache->firstStat, &firstStat ) &&
       ( ! server || leto_tlsSameFile( &cache->secondStat, &secondStat ) ) )
   {
      if( SSL_CTX_up_ref( cache->ctx ) )
         result = cache->ctx;
      goto done;
   }

invalidate:
   SSL_CTX_free( cache->ctx );
   cache->ctx = NULL;
   if( cache->firstPath )
      hb_xfree( cache->firstPath );
   if( cache->secondPath )
      hb_xfree( cache->secondPath );
   cache->firstPath = cache->secondPath = NULL;

   if( stat( first, &firstStat ) != 0 || ( server && stat( second, &secondStat ) != 0 ) )
      goto done;
   result = leto_tlsContextCreate( server, first, second );
   if( ! result )
      goto done;
   if( stat( first, &checkFirst ) != 0 || ! leto_tlsSameFile( &firstStat, &checkFirst ) ||
       ( server && ( stat( second, &checkSecond ) != 0 ||
                     ! leto_tlsSameFile( &secondStat, &checkSecond ) ) ) ||
       ! SSL_CTX_up_ref( result ) )
   {
      SSL_CTX_free( result );
      result = NULL;
      goto done;
   }
   cache->ctx = result;
   cache->firstPath = hb_strdup( first );
   cache->firstStat = firstStat;
   if( server )
   {
      cache->secondPath = hb_strdup( second );
      cache->secondStat = secondStat;
   }
done:
   CRYPTO_THREAD_unlock( s_contextLock );
   return result;
}

static char s_tlsClientCA[ 4096 ];
static int s_tlsClientSet;

int leto_tlsSetClientCA( const char * ca )
{
   if( ! ca || strlen( ca ) >= sizeof( s_tlsClientCA ) )
      return 0;
   strcpy( s_tlsClientCA, ca );
   s_tlsClientSet = 1;
   return 1;
}

static SSL_CTX * leto_tlsContext( int server )
{
   SSL_CTX * ctx;
   char * ca;

   if( server )
      return leto_tlsContextFiles( 1, leto_tlsServerFile( 0 ), leto_tlsServerFile( 1 ) );

   if( s_tlsClientSet )
      return leto_tlsContextFiles( 0, s_tlsClientCA, NULL );

   /* Read through Harbour so hb_SetEnv() changes are visible on Windows. */
   ca = hb_getenv( "LETO_TLS_CA" );
   ctx = leto_tlsContextFiles( 0, ca, NULL );
   if( ca )
      hb_xfree( ca );
   return ctx;
}

/* Cache one unused ticket per endpoint. A resumed handshake does not send
 * certificates, so revalidate the saved chain against the current trust
 * store and hostname before offering a ticket.
 */
#define LETO_TLS_TICKETS 16
#define LETO_TLS_HOST_SIZE 254

typedef struct
{
   SSL_SESSION * session;
   STACK_OF( X509 ) * chain;
   char host[ LETO_TLS_HOST_SIZE ];
   unsigned short port;
   unsigned long age;
} LETO_TLS_TICKET;

typedef struct
{
   STACK_OF( X509 ) * chain;
   SSL_SESSION * last;
   char host[ LETO_TLS_HOST_SIZE ];
   unsigned short port;
} LETO_TLS_CLIENT;

static CRYPTO_ONCE s_ticketOnce = CRYPTO_ONCE_STATIC_INIT;
static CRYPTO_RWLOCK * s_ticketLock;
static int s_ticketIndex = -1;
static unsigned long s_ticketAge;
static LETO_TLS_TICKET s_tickets[ LETO_TLS_TICKETS ];

static void leto_tlsTicketInit( void )
{
   s_ticketLock = CRYPTO_THREAD_lock_new();
   s_ticketIndex = SSL_get_ex_new_index( 0, NULL, NULL, NULL, NULL );
}

static void leto_tlsTicketClear( LETO_TLS_TICKET * ticket )
{
   SSL_SESSION_free( ticket->session );
   sk_X509_pop_free( ticket->chain, X509_free );
   memset( ticket, 0, sizeof( *ticket ) );
}

static unsigned short leto_tlsPeerPort( HB_SOCKET socket )
{
   struct sockaddr_storage addr;
#if defined( HB_OS_WIN )
   int len = sizeof( addr );
#else
   socklen_t len = sizeof( addr );
#endif
   if( getpeername( socket, ( struct sockaddr * ) &addr, &len ) == 0 )
   {
      if( addr.ss_family == AF_INET )
         return ntohs( ( ( struct sockaddr_in * ) &addr )->sin_port );
      if( addr.ss_family == AF_INET6 )
         return ntohs( ( ( struct sockaddr_in6 * ) &addr )->sin6_port );
   }
   return 0;
}

static int leto_tlsCheckChain( SSL * ssl, STACK_OF( X509 ) * chain )
{
   X509_STORE_CTX * store;
   int ok = 0;
   if( ! chain || sk_X509_num( chain ) < 1 )
      return 0;
   store = X509_STORE_CTX_new();
   if( store &&
       X509_STORE_CTX_init( store, SSL_CTX_get_cert_store( SSL_get_SSL_CTX( ssl ) ),
                            sk_X509_value( chain, 0 ), chain ) == 1 &&
       X509_VERIFY_PARAM_set1( X509_STORE_CTX_get0_param( store ), SSL_get0_param( ssl ) ) == 1 &&
       X509_STORE_CTX_set_purpose( store, X509_PURPOSE_SSL_SERVER ) == 1 )
      ok = X509_verify_cert( store ) == 1;
   X509_STORE_CTX_free( store );
   ERR_clear_error();
   return ok;
}

static STACK_OF( X509 ) * leto_tlsOfferTicket( SSL * ssl, const char * host, unsigned short port )
{
   STACK_OF( X509 ) * chain = NULL;
   SSL_SESSION * session = NULL;
   int i;
   if( ! port || strlen( host ) >= LETO_TLS_HOST_SIZE ||
       ! CRYPTO_THREAD_run_once( &s_ticketOnce, leto_tlsTicketInit ) ||
       ! s_ticketLock || s_ticketIndex < 0 || ! CRYPTO_THREAD_write_lock( s_ticketLock ) )
      return NULL;
   for( i = 0; i < LETO_TLS_TICKETS; i++ )
   {
      LETO_TLS_TICKET * ticket = &s_tickets[ i ];
      if( ticket->session && ticket->port == port && ! strcmp( ticket->host, host ) )
      {
         time_t created = SSL_SESSION_get_time_ex( ticket->session );
         long lifetime = SSL_SESSION_get_timeout( ticket->session );
         time_t now = time( NULL );
         if( now >= created && now - created < lifetime && SSL_SESSION_is_resumable( ticket->session ) )
         {
            session = ticket->session;
            chain = ticket->chain;
            ticket->session = NULL;
            ticket->chain = NULL;
         }
         leto_tlsTicketClear( ticket );
         break;
      }
   }
   CRYPTO_THREAD_unlock( s_ticketLock );
   if( session )
   {
      if( ! leto_tlsCheckChain( ssl, chain ) || ! SSL_set_session( ssl, session ) )
      {
         sk_X509_pop_free( chain, X509_free );
         chain = NULL;
         ERR_clear_error();
      }
      SSL_SESSION_free( session );
   }
   return chain;
}

static void leto_tlsRememberTicket( SSL * ssl )
{
   LETO_TLS_CLIENT * client;
   SSL_SESSION * session;
   STACK_OF( X509 ) * chain;
   int i, slot = -1;
   if( s_ticketIndex < 0 || ! s_ticketLock ||
       ! ( client = ( LETO_TLS_CLIENT * ) SSL_get_ex_data( ssl, s_ticketIndex ) ) ||
       ! client->port || ! client->chain )
      return;
   session = SSL_get_session( ssl );
   if( ! session || session == client->last || ! SSL_SESSION_is_resumable( session ) )
      return;
   if( ! SSL_SESSION_up_ref( session ) )
      return;
   SSL_SESSION_free( client->last );
   client->last = session;
   chain = X509_chain_up_ref( client->chain );
   if( ! chain )
      return;
   if( ! CRYPTO_THREAD_write_lock( s_ticketLock ) )
   {
      sk_X509_pop_free( chain, X509_free );
      return;
   }
   for( i = 0; i < LETO_TLS_TICKETS; i++ )
   {
      if( s_tickets[ i ].session && s_tickets[ i ].port == client->port &&
          ! strcmp( s_tickets[ i ].host, client->host ) )
      {
         slot = i;
         break;
      }
      if( slot < 0 || ! s_tickets[ i ].session ||
          ( s_tickets[ slot ].session && s_tickets[ i ].age < s_tickets[ slot ].age ) )
         slot = i;
   }
   leto_tlsTicketClear( &s_tickets[ slot ] );
   s_tickets[ slot ].session = SSL_SESSION_dup( session );
   if( s_tickets[ slot ].session )
   {
      s_tickets[ slot ].chain = chain;
      strcpy( s_tickets[ slot ].host, client->host );
      s_tickets[ slot ].port = client->port;
      s_tickets[ slot ].age = ++s_ticketAge;
   }
   else
      sk_X509_pop_free( chain, X509_free );
   CRYPTO_THREAD_unlock( s_ticketLock );
}

void * leto_tlsConnect( HB_SOCKET socket, const char * host, int timeout )
{
   SSL_CTX * ctx = leto_tlsContext( 0 );
   SSL * ssl = ctx ? SSL_new( ctx ) : NULL;
   STACK_OF( X509 ) * chain = NULL;
   LETO_TLS_CLIENT * client = NULL;
   unsigned short port = 0;
   ASN1_OCTET_STRING * address;
   int ip;
   if( ctx )
      SSL_CTX_free( ctx );
   if( ! ssl )
      return NULL;
   if( ! host || ! *host )
      goto fail;
   address = a2i_IPADDRESS( host );
   ip = address != NULL;
   ASN1_OCTET_STRING_free( address );
   if( ! ip )
      ERR_clear_error();
   if( ip )
   {
      if( ! X509_VERIFY_PARAM_set1_ip_asc( SSL_get0_param( ssl ), host ) )
         goto fail;
   }
   else if( ! X509_VERIFY_PARAM_set1_host( SSL_get0_param( ssl ), host, 0 ) || ! SSL_set_tlsext_host_name( ssl, host ) )
      goto fail;
   if( leto_tlsResumeEnabled() )
   {
      port = leto_tlsPeerPort( socket );
      chain = leto_tlsOfferTicket( ssl, host, port );
   }
   if( ! leto_tlsSocket( ssl, socket ) ||
       ! leto_tlsHandshake( ssl, socket, 0, timeout > 0 ? timeout : 10000, NULL ) ||
       SSL_get_verify_result( ssl ) != X509_V_OK )
      goto fail;
   if( ! SSL_session_reused( ssl ) )
   {
      sk_X509_pop_free( chain, X509_free );
      chain = SSL_get_peer_cert_chain( ssl ) ? X509_chain_up_ref( SSL_get_peer_cert_chain( ssl ) ) : NULL;
   }
   if( chain && port && strlen( host ) < LETO_TLS_HOST_SIZE && s_ticketIndex >= 0 )
   {
      client = ( LETO_TLS_CLIENT * ) hb_xgrabz( sizeof( *client ) );
      client->chain = chain;
      client->port = port;
      strcpy( client->host, host );
      if( SSL_set_ex_data( ssl, s_ticketIndex, client ) )
         chain = NULL;
      else
      {
         hb_xfree( client );
         client = NULL;
      }
   }
   sk_X509_pop_free( chain, X509_free );
   return ssl;
fail:
   sk_X509_pop_free( chain, X509_free );
   SSL_free( ssl );
   return NULL;
}

int leto_tlsServerReady( char * reason, unsigned long size )
{
   const char * cert = leto_tlsServerFile( 0 );
   const char * key = leto_tlsServerFile( 1 );
   SSL_CTX * ctx;
   unsigned long code;
   if( ! cert || ! *cert || ! key || ! *key )
   {
      hb_strncpy( reason, "no certificate or no private key is set", size - 1 );
      return 0;
   }
   ERR_clear_error();
   ctx = leto_tlsContext( 1 );
   if( ctx )
   {
      SSL_CTX_free( ctx );
      return 1;
   }
   code = ERR_peek_last_error();
   if( code )
      ERR_error_string_n( code, reason, size );
   else
      hb_strncpy( reason, "certificate or private key not found, or they do not fit together", size - 1 );
   ERR_clear_error();
   return 0;
}

void * leto_tlsConnectOwn( HB_SOCKET socket, int timeout )
{
   const char * file = leto_tlsServerFile( 0 );
   BIO * bio = file && *file ? BIO_new_file( file, "r" ) : NULL;
   X509 * own = bio ? PEM_read_bio_X509( bio, NULL, NULL, NULL ) : NULL;
   SSL_CTX * ctx = own ? SSL_CTX_new( TLS_client_method() ) : NULL;
   SSL * ssl = NULL;
   int ok = 0;
   BIO_free( bio );
   if( ctx && SSL_CTX_set_min_proto_version( ctx, TLS1_3_VERSION ) &&
       SSL_CTX_set_ciphersuites( ctx, "TLS_CHACHA20_POLY1305_SHA256" ) )
      ssl = SSL_new( ctx );
   if( ssl && leto_tlsSocket( ssl, socket ) &&
       leto_tlsHandshake( ssl, socket, 0, timeout > 0 ? timeout : 10000, NULL ) )
   {
      X509 * peer = SSL_get1_peer_certificate( ssl );
      ok = peer && X509_cmp( peer, own ) == 0;
      X509_free( peer );
   }
   if( ! ok )
   {
      SSL_free( ssl );
      ssl = NULL;
   }
   SSL_CTX_free( ctx );
   X509_free( own );
   ERR_clear_error();
   return ssl;
}

void * leto_tlsAccept( HB_SOCKET socket, int timeout, LETO_TLS_ERROR * error )
{
   SSL_CTX * ctx;
   SSL * ssl;
   if( error )
      memset( error, 0, sizeof( *error ) );
   ERR_clear_error();
   ctx = leto_tlsContext( 1 );
   ssl = ctx ? SSL_new( ctx ) : NULL;
   if( ctx )
      SSL_CTX_free( ctx );
   if( ! ssl )
   {
      if( error )
      {
         const char * cert = leto_tlsServerFile( 0 );
         const char * key = leto_tlsServerFile( 1 );
         error->opensslError = ERR_peek_last_error();
         hb_strncpy( error->sslState, "TLS context initialization", sizeof( error->sslState ) - 1 );
         if( ! cert || ! *cert || ! key || ! *key )
            hb_strncpy( error->opensslText, "Missing server certificate or private key configuration",
                        sizeof( error->opensslText ) - 1 );
         else if( error->opensslError )
            ERR_error_string_n( error->opensslError, error->opensslText, sizeof( error->opensslText ) );
         else
            hb_strncpy( error->opensslText, "Cannot load TLS certificate or private key",
                        sizeof( error->opensslText ) - 1 );
      }
      return NULL;
   }
   if( ! leto_tlsSocket( ssl, socket ) ||
       ! leto_tlsHandshake( ssl, socket, 1, timeout > 0 ? timeout : 10000, error ) )
   {
      if( error && ! error->opensslError )
      {
         error->opensslError = ERR_peek_last_error();
         ERR_error_string_n( error->opensslError, error->opensslText,
                             sizeof( error->opensslText ) );
         if( ssl )
            hb_strncpy( error->sslState, SSL_state_string_long( ssl ),
                        sizeof( error->sslState ) - 1 );
      }
      SSL_free( ssl );
      return NULL;
   }
   return ssl;
}

long leto_tlsRead( void * tls, void * buffer, unsigned long size, LETO_TLS_ERROR * error )
{
   ERR_clear_error();
   int rc = SSL_read( ( SSL * ) tls, buffer, ( int ) ( size > 16384 ? 16384 : size ) );
   if( rc > 0 )
   {
      if( ! SSL_is_server( ( SSL * ) tls ) )
         leto_tlsRememberTicket( ( SSL * ) tls );
      return rc;
   }
   {
      int sslError = SSL_get_error( ( SSL * ) tls, rc );
      unsigned long opensslError = ERR_peek_last_error();
#if defined( HB_OS_WIN )
      int systemError = WSAGetLastError();
#else
      int systemError = errno;
#endif

      if( error )
      {
         error->sslError = sslError;
         error->systemError = systemError;
         error->opensslError = opensslError;
         ERR_error_string_n( opensslError, error->opensslText, sizeof( error->opensslText ) );
         hb_strncpy( error->sslState, SSL_state_string_long( ( SSL * ) tls ), sizeof( error->sslState ) - 1 );
      }
      if( sslError == SSL_ERROR_ZERO_RETURN ||
          ( SSL_is_server( ( SSL * ) tls ) && sslError == SSL_ERROR_SSL && opensslError &&
            ERR_GET_LIB( opensslError ) == ERR_LIB_SSL &&
#if defined( SSL_R_UNEXPECTED_EOF_WHILE_READING )
            ERR_GET_REASON( opensslError ) == SSL_R_UNEXPECTED_EOF_WHILE_READING
#else
            HB_FALSE
#endif
          ) )
      {
         hb_socketSetError( 0 );
#if defined( HB_OS_WIN )
         WSASetLastError( 0 );
#else
         errno = 0;
#endif
         return 0;
      }
   }
#if defined( HB_OS_WIN )
   WSASetLastError( WSAECONNRESET );
#else
   errno = EIO;
#endif
   return -1;
}

long leto_tlsWrite( void * tls, const void * buffer, unsigned long size )
{
   ERR_clear_error();
   int rc = SSL_write( ( SSL * ) tls, buffer, ( int ) ( size > 16384 ? 16384 : size ) );
   if( rc > 0 )
      return rc;
#if defined( HB_OS_WIN )
   WSASetLastError( WSAECONNRESET );
#else
   errno = EIO;
#endif
   return -1;
}

int leto_tlsPending( void * tls )
{
   return tls && SSL_pending( ( SSL * ) tls ) > 0;
}

void leto_tlsClose( void * tls )
{
   if( tls )
   {
      SSL * ssl = ( SSL * ) tls;
      if( ! SSL_is_server( ssl ) &&
          CRYPTO_THREAD_run_once( &s_ticketOnce, leto_tlsTicketInit ) && s_ticketIndex >= 0 )
      {
         LETO_TLS_CLIENT * client = ( LETO_TLS_CLIENT * ) SSL_get_ex_data( ssl, s_ticketIndex );
         if( client )
         {
            sk_X509_pop_free( client->chain, X509_free );
            SSL_SESSION_free( client->last );
            hb_xfree( client );
         }
      }
      if( ! SSL_is_server( ssl ) && SSL_is_init_finished( ssl ) )
         SSL_shutdown( ssl );
      SSL_free( ( SSL * ) tls );
   }
}
#endif
