#ifndef LETO_TLS_H_
#define LETO_TLS_H_

#if defined( LETO_TLS )
#if defined( __MINGW32__ ) && defined( __GNUC__ ) && ! defined( __clang__ ) && __GNUC__ < 14 && \
    ! defined( LETO_TLS_ANYGCC )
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

/* TLS is selected for the entire connection. There is no protocol fallback.
   This is what a connection is if nothing else is said: by tls:// or tcp:// at the
   client. Built with LETO_TLS_OPTIONAL it is not TLS, and a server accepts plain
   connections beside it, see letoline.h. */
int leto_tlsEnabled( void );
/* Optional service configuration, set before starting server workers. */
int leto_tlsSetServerFiles( const char * cert, const char * key );
/* 1 = certificate and key can be used, else 0 with the reason */
int leto_tlsServerReady( char * reason, unsigned long size );
/* File with the trusted certificates, instead of the environment. "" = those of the system. */
int leto_tlsSetClientCA( const char * ca );
/* For 'letodb stop': a connection to the server which uses the certificate of
   leto_tlsSetServerFiles() or the environment, whatever name is in it. */
void * leto_tlsConnectOwn( HB_SOCKET socket, int timeout );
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

#if defined( LETO_TLS_OPTIONAL )
/* The client reaches TLS only through this table. It is set by LETOF_TlsCA():
   an application without that call needs no OpenSSL. */
typedef struct
{
   void * ( * connect )( HB_SOCKET socket, const char * host, int timeout );
   long ( * read )( void * tls, void * buffer, unsigned long size, LETO_TLS_ERROR * error );
   long ( * write )( void * tls, const void * buffer, unsigned long size );
   int ( * pending )( void * tls );
   void ( * close )( void * tls );
   int ( * scramNonce )( char * nonce );
   int ( * scramClient )( const char * password, const char * nonce, const char * first, char * proof, char * signature );
   int ( * scramEqual )( const char * a, const char * b );
} LETOTLSAPI;
extern const LETOTLSAPI * leto_pTlsApi;
#endif
#endif
#endif
