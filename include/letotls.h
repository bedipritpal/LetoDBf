#ifndef LETO_TLS_H_
#define LETO_TLS_H_

#if defined( LETO_TLS )
#if defined( __MINGW32__ ) && defined( __GNUC__ ) && ! defined( __clang__ ) && __GNUC__ < 14
#error LetoDBf requires MinGW GCC 14 or newer. Update the compiler.
#endif
#include <openssl/opensslv.h>
#if OPENSSL_VERSION_NUMBER < 0x30500000L
#error LetoDBf requires OpenSSL 3.5 or newer. Update the OpenSSL headers and libraries.
#endif
#include "hbsocket.h"
#include <stdlib.h>
#include <string.h>

#if ! defined( USE_LZ4 )
#error LETO_TLS requires the LZ4 transport
#endif

/* TLS is selected for the entire connection. There is no protocol fallback. */
int leto_tlsEnabled( void );
/* Optional service configuration, set before starting server workers. */
int leto_tlsSetServerFiles( const char * cert, const char * key );
typedef struct
{
   int sslError;
   int systemError;
   unsigned long opensslError;
   char opensslText[ 192 ];
   char sslState[ 48 ];
} LETO_TLS_ERROR;
void * leto_tlsConnect( HB_SOCKET socket, const char * host, int timeout );
void * leto_tlsAccept( HB_SOCKET socket, int timeout, LETO_TLS_ERROR * error );
long leto_tlsRead( void * tls, void * buffer, unsigned long size, LETO_TLS_ERROR * error );
long leto_tlsWrite( void * tls, const void * buffer, unsigned long size );
int leto_tlsPending( void * tls );
void leto_tlsClose( void * tls );
/* Session-bound token for the local shutdown command. */
int leto_tlsStopToken( void * tls, unsigned char token[ 32 ] );
int leto_tlsCheckStopToken( void * tls, const unsigned char token[ 32 ] );
#endif
#endif
