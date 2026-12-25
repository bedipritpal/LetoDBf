/* Linux transport test. Build with the command in docs/transporte-tls.md.
 * The allocator shims keep this test independent of the Harbour VM.
 */
#include "hbapi.h"
#include "letotls.h"
#include <openssl/ssl.h>
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>

void * hb_xgrab( HB_SIZE size )
{
   void * p = malloc( size );
   if( ! p ) abort();
   return p;
}
void hb_xfree( void * p ) { free( p ); }
char * hb_strdup( const char * s )
{
   char * p = ( char * ) hb_xgrab( strlen( s ) + 1 );
   strcpy( p, s );
   return p;
}

static double handshake_ms, greeting_ms;

static double now_ms( void )
{
   struct timespec t;
   clock_gettime( CLOCK_MONOTONIC, &t );
   return t.tv_sec * 1000.0 + t.tv_nsec / 1000000.0;
}

static int connect_test( int port, const char * host )
{
   int fd = socket( AF_INET, SOCK_STREAM, 0 ), reused = -1;
   struct sockaddr_in addr;
   void * tls;
   char byte;
   int no_delay = 1;
   double start, ready;
   assert( fd >= 0 );
   assert( setsockopt( fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof( no_delay ) ) == 0 );
   memset( &addr, 0, sizeof( addr ) );
   addr.sin_family = AF_INET;
   addr.sin_port = htons( port );
   addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
   assert( connect( fd, ( struct sockaddr * ) &addr, sizeof( addr ) ) == 0 );
   start = now_ms();
   tls = leto_tlsConnect( fd, host, 5000 );
   ready = now_ms();
   handshake_ms = ready - start;
   if( tls )
   {
      reused = SSL_session_reused( ( SSL * ) tls );
      assert( leto_tlsRead( tls, &byte, 1 ) == 1 );
      greeting_ms = now_ms() - ready;
      leto_tlsClose( tls );
   }
   close( fd );
   return reused;
}

static int compare_time( const void * a, const void * b )
{
   double x = *( const double * ) a, y = *( const double * ) b;
   return x < y ? -1 : x > y;
}

static void benchmark( int port )
{
   enum { COUNT = 51 };
   double times[ 2 ][ COUNT ], handshakes[ 2 ][ COUNT ], greetings[ 2 ][ COUNT ];
   int mode, i;
   for( mode = 0; mode < 2; mode++ )
   {
      assert( setenv( "LETO_TLS_RESUMPTION", mode ? "1" : "0", 1 ) == 0 );
      if( mode )
         assert( connect_test( port, "127.0.0.1" ) >= 0 );
      for( i = 0; i < COUNT; i++ )
      {
         struct timespec start, end;
         int reused;
         clock_gettime( CLOCK_MONOTONIC, &start );
         reused = connect_test( port, "127.0.0.1" );
         clock_gettime( CLOCK_MONOTONIC, &end );
         assert( reused == mode );
         times[ mode ][ i ] = ( end.tv_sec - start.tv_sec ) * 1000.0 +
                              ( end.tv_nsec - start.tv_nsec ) / 1000000.0;
         handshakes[ mode ][ i ] = handshake_ms;
         greetings[ mode ][ i ] = greeting_ms;
      }
      qsort( times[ mode ], COUNT, sizeof( double ), compare_time );
      qsort( handshakes[ mode ], COUNT, sizeof( double ), compare_time );
      qsort( greetings[ mode ], COUNT, sizeof( double ), compare_time );
   }
   printf( "Median of %d connections, full %.3f ms, resumed %.3f ms\n",
           COUNT, times[ 0 ][ COUNT / 2 ], times[ 1 ][ COUNT / 2 ] );
   printf( "TLS handshake %.3f / %.3f ms, greeting %.3f / %.3f ms (full / resumed)\n",
           handshakes[ 0 ][ COUNT / 2 ], handshakes[ 1 ][ COUNT / 2 ],
           greetings[ 0 ][ COUNT / 2 ], greetings[ 1 ][ COUNT / 2 ] );
}

int main( int argc, char ** argv )
{
   int port;
   assert( argc == 4 || ( argc == 5 && ! strcmp( argv[ 4 ], "--bench" ) ) );
   port = atoi( argv[ 1 ] );
   assert( setenv( "LETO_TLS_RESUMPTION", "1", 1 ) == 0 );
   assert( setenv( "LETO_TLS_CA", argv[ 2 ], 1 ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == 1 );
   assert( connect_test( port, "127.0.0.1" ) == 1 );
   assert( setenv( "LETO_TLS_CA", argv[ 3 ], 1 ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == -1 );
   assert( setenv( "LETO_TLS_CA", argv[ 2 ], 1 ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == 0 );
   assert( connect_test( port, "wrong.example" ) == -1 );
   /* A fresh default trust store must also be checked on resumption. */
   assert( unsetenv( "LETO_TLS_CA" ) == 0 );
   assert( setenv( "SSL_CERT_FILE", argv[ 2 ], 1 ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == 1 );
   assert( setenv( "SSL_CERT_FILE", argv[ 3 ], 1 ) == 0 );
   assert( connect_test( port, "127.0.0.1" ) == -1 );
   assert( setenv( "SSL_CERT_FILE", argv[ 2 ], 1 ) == 0 );
   assert( setenv( "LETO_TLS_CA", argv[ 2 ], 1 ) == 0 );
   puts( "TLS resumption and trust checks passed" );
   if( argc == 5 )
      benchmark( port );
   return 0;
}
