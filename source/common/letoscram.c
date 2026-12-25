/* SCRAM-SHA-256 primitives. Messages use the RFC 5802/7677 transcript
 * with an empty SCRAM username, as in PostgreSQL. The Leto intro carries
 * the account name separately. Passwords are treated as supplied bytes.
 */
#include "letoscram.h"
#if defined( LETO_TLS )
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define SCRAM_ITERATIONS 4096
#define SCRAM_SALT 16
#define SCRAM_KEY 32
#define SCRAM_PREFIX "SCRAM-SHA-256$"

typedef struct
{
   unsigned char salt[ SCRAM_SALT ];
   unsigned char stored[ SCRAM_KEY ];
   unsigned char server[ SCRAM_KEY ];
   int iterations;
} SCRAM_VERIFIER;

static int scram_b64( const unsigned char * src, int len, char * dst )
{
   int n = EVP_EncodeBlock( ( unsigned char * ) dst, src, len );
   if( n < 0 )
      return 0;
   dst[ n ] = 0;
   return 1;
}

static int scram_decode( const char * src, unsigned char * dst, int size )
{
   unsigned char buf[ 64 ], canonical[ 90 ];
   int len, n;
   if( ! src )
      return 0;
   len = ( int ) strlen( src );
   if( len != ( ( size + 2 ) / 3 ) * 4 || len >= ( int ) sizeof( buf ) )
      return 0;
   n = EVP_DecodeBlock( buf, ( const unsigned char * ) src, len );
   if( n < size )
      return 0;
   if( ! scram_b64( buf, size, ( char * ) canonical ) || strcmp( src, ( char * ) canonical ) )
   {
      OPENSSL_cleanse( buf, sizeof( buf ) );
      return 0;
   }
   memcpy( dst, buf, size );
   OPENSSL_cleanse( buf, sizeof( buf ) );
   return 1;
}

static int scram_hmac( const unsigned char * key, int size, const char * data,
                       unsigned char out[ SCRAM_KEY ] )
{
   unsigned int len = 0;
   return HMAC( EVP_sha256(), key, size, ( const unsigned char * ) data,
                strlen( data ), out, &len ) != NULL && len == SCRAM_KEY;
}

static int scram_hash( const unsigned char * data, unsigned char out[ SCRAM_KEY ] )
{
   unsigned int len = 0;
   return EVP_Digest( data, SCRAM_KEY, out, &len, EVP_sha256(), NULL ) == 1 && len == SCRAM_KEY;
}

static int scram_keys( const char * password, const SCRAM_VERIFIER * v,
                       unsigned char client[ SCRAM_KEY ], unsigned char stored[ SCRAM_KEY ],
                       unsigned char server[ SCRAM_KEY ] )
{
   unsigned char salted[ SCRAM_KEY ];
   int ok = password && strlen( password ) <= 1024 &&
      PKCS5_PBKDF2_HMAC( password, ( int ) strlen( password ), v->salt, SCRAM_SALT,
                         v->iterations, EVP_sha256(), SCRAM_KEY, salted ) == 1 &&
      scram_hmac( salted, SCRAM_KEY, "Client Key", client ) &&
      scram_hash( client, stored ) && scram_hmac( salted, SCRAM_KEY, "Server Key", server );
   OPENSSL_cleanse( salted, sizeof( salted ) );
   return ok;
}

static int scram_parse( const char * text, SCRAM_VERIFIER * v )
{
   char salt[ 25 ], stored[ 45 ], server[ 45 ], tail;
   int iterations = 0;
   if( ! text || strlen( text ) >= LETO_SCRAM_VERIFIER_SIZE ||
       sscanf( text, "SCRAM-SHA-256$%7d:%24[^$]$%44[^:]:%44s%c",
               &iterations, salt, stored, server, &tail ) != 4 ||
       iterations < 4096 || iterations > 1000000 )
      return 0;
   v->iterations = iterations;
   return scram_decode( salt, v->salt, SCRAM_SALT ) &&
          scram_decode( stored, v->stored, SCRAM_KEY ) &&
          scram_decode( server, v->server, SCRAM_KEY );
}

int leto_scramCreate( const char * password, char verifier[ LETO_SCRAM_VERIFIER_SIZE ] )
{
   SCRAM_VERIFIER v;
   unsigned char client[ SCRAM_KEY ];
   char salt[ 25 ], stored[ 45 ], server[ 45 ];
   int ok;
   v.iterations = SCRAM_ITERATIONS;
   ok = RAND_bytes( v.salt, SCRAM_SALT ) == 1 &&
        scram_keys( password, &v, client, v.stored, v.server ) &&
        scram_b64( v.salt, SCRAM_SALT, salt ) &&
        scram_b64( v.stored, SCRAM_KEY, stored ) &&
        scram_b64( v.server, SCRAM_KEY, server );
   if( ok )
      snprintf( verifier, LETO_SCRAM_VERIFIER_SIZE, SCRAM_PREFIX "%d:%s$%s:%s",
                v.iterations, salt, stored, server );
   OPENSSL_cleanse( client, sizeof( client ) );
   OPENSSL_cleanse( &v, sizeof( v ) );
   return ok;
}

int leto_scramValid( const char * verifier )
{
   SCRAM_VERIFIER v;
   int ok = scram_parse( verifier, &v );
   OPENSSL_cleanse( &v, sizeof( v ) );
   return ok;
}

int leto_scramPassword( const char * password, const char * verifier )
{
   SCRAM_VERIFIER v;
   unsigned char client[ SCRAM_KEY ], stored[ SCRAM_KEY ], server[ SCRAM_KEY ];
   int ok = scram_parse( verifier, &v ) &&
      scram_keys( password, &v, client, stored, server ) &&
      CRYPTO_memcmp( stored, v.stored, SCRAM_KEY ) == 0;
   OPENSSL_cleanse( client, sizeof( client ) );
   OPENSSL_cleanse( stored, sizeof( stored ) );
   OPENSSL_cleanse( server, sizeof( server ) );
   OPENSSL_cleanse( &v, sizeof( v ) );
   return ok;
}

int leto_scramNonce( char nonce[ LETO_SCRAM_NONCE_SIZE ] )
{
   unsigned char bytes[ 18 ];
   int ok = RAND_bytes( bytes, sizeof( bytes ) ) == 1 && scram_b64( bytes, sizeof( bytes ), nonce );
   OPENSSL_cleanse( bytes, sizeof( bytes ) );
   return ok;
}

static int scram_nonceValid( const char * nonce )
{
   unsigned char buf[ 18 ];
   return nonce && scram_decode( nonce, buf, sizeof( buf ) );
}

int leto_scramFirst( const char * verifier, const char * nonce, char first[ LETO_SCRAM_FIRST_SIZE ] )
{
   SCRAM_VERIFIER v;
   char suffix[ LETO_SCRAM_NONCE_SIZE ], salt[ 25 ];
   int ok = scram_nonceValid( nonce ) && scram_parse( verifier, &v ) &&
            leto_scramNonce( suffix ) && scram_b64( v.salt, SCRAM_SALT, salt );
   if( ok )
      snprintf( first, LETO_SCRAM_FIRST_SIZE, "r=%s%s,s=%s,i=%d", nonce, suffix, salt, v.iterations );
   OPENSSL_cleanse( &v, sizeof( v ) );
   return ok;
}

/* Validate the server-first message and construct the exact AuthMessage. */
static int scram_message( const char * nonce, const char * first, char message[ 320 ],
                          SCRAM_VERIFIER * v )
{
   char full[ 49 ], salt[ 25 ], canonical[ LETO_SCRAM_FIRST_SIZE ];
   int iterations = 0;
   if( ! scram_nonceValid( nonce ) || ! first ||
       sscanf( first, "r=%48[^,],s=%24[^,],i=%7d", full, salt, &iterations ) != 3 ||
       strlen( full ) != 48 || strncmp( full, nonce, 24 ) ||
       ! scram_nonceValid( full + 24 ) || iterations < 4096 || iterations > 1000000 ||
       ! scram_decode( salt, v->salt, SCRAM_SALT ) )
      return 0;
   snprintf( canonical, sizeof( canonical ), "r=%s,s=%s,i=%d", full, salt, iterations );
   if( strcmp( canonical, first ) )
      return 0;
   v->iterations = iterations;
   snprintf( message, 320, "n=,r=%s,%s,c=biws,r=%s", nonce, first, full );
   return 1;
}

int leto_scramClient( const char * password, const char * nonce, const char * first,
                      char proof[ LETO_SCRAM_B64_SIZE ], char signature[ LETO_SCRAM_B64_SIZE ] )
{
   SCRAM_VERIFIER v;
   unsigned char client[ SCRAM_KEY ], stored[ SCRAM_KEY ], server[ SCRAM_KEY ];
   unsigned char sig[ SCRAM_KEY ], p[ SCRAM_KEY ];
   char message[ 320 ];
   int i, ok = scram_message( nonce, first, message, &v ) &&
      scram_keys( password, &v, client, stored, server ) &&
      scram_hmac( stored, SCRAM_KEY, message, sig );
   if( ok )
   {
      for( i = 0; i < SCRAM_KEY; i++ ) p[ i ] = client[ i ] ^ sig[ i ];
      ok = scram_b64( p, SCRAM_KEY, proof ) &&
           scram_hmac( server, SCRAM_KEY, message, sig ) && scram_b64( sig, SCRAM_KEY, signature );
   }
   OPENSSL_cleanse( &v, sizeof( v ) );
   OPENSSL_cleanse( client, sizeof( client ) );
   OPENSSL_cleanse( stored, sizeof( stored ) );
   OPENSSL_cleanse( server, sizeof( server ) );
   OPENSSL_cleanse( sig, sizeof( sig ) );
   OPENSSL_cleanse( p, sizeof( p ) );
   return ok;
}

int leto_scramVerify( const char * verifier, const char * nonce, const char * first,
                      const char * proof, char signature[ LETO_SCRAM_B64_SIZE ] )
{
   SCRAM_VERIFIER v, parsed;
   unsigned char p[ SCRAM_KEY ], sig[ SCRAM_KEY ], client[ SCRAM_KEY ], stored[ SCRAM_KEY ];
   char message[ 320 ];
   int i, ok = scram_parse( verifier, &v ) && scram_message( nonce, first, message, &parsed ) &&
      v.iterations == parsed.iterations && CRYPTO_memcmp( v.salt, parsed.salt, SCRAM_SALT ) == 0 &&
      scram_decode( proof, p, SCRAM_KEY ) && scram_hmac( v.stored, SCRAM_KEY, message, sig );
   if( ok )
   {
      for( i = 0; i < SCRAM_KEY; i++ ) client[ i ] = p[ i ] ^ sig[ i ];
      ok = scram_hash( client, stored ) && CRYPTO_memcmp( stored, v.stored, SCRAM_KEY ) == 0 &&
           scram_hmac( v.server, SCRAM_KEY, message, sig ) && scram_b64( sig, SCRAM_KEY, signature );
   }
   OPENSSL_cleanse( &v, sizeof( v ) );
   OPENSSL_cleanse( &parsed, sizeof( parsed ) );
   OPENSSL_cleanse( p, sizeof( p ) );
   OPENSSL_cleanse( sig, sizeof( sig ) );
   OPENSSL_cleanse( client, sizeof( client ) );
   OPENSSL_cleanse( stored, sizeof( stored ) );
   return ok;
}

int leto_scramEqual( const char * a, const char * b )
{
   return a && b && strlen( a ) == 44 && strlen( b ) == 44 &&
          CRYPTO_memcmp( a, b, 44 ) == 0;
}
#endif
