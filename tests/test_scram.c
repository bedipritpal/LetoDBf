/* Build with -DLETO_TLS=1 -Iinclude source/common/letoscram.c -lcrypto. */
#include "letoscram.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main( void )
{
   /* Independently calculated with Python hashlib and hmac. */
   const char * verifier = "SCRAM-SHA-256$4096:AAECAwQFBgcICQoLDA0ODw==$yERwYmHlx0VrpoYfOn54hMTjBUKWnmK42IDjnWgQWkk=:RQZr9F8QCYmmp35tAVzp0VB/kDwY283N+s24jDDliG4=";
   const char * nonce = "AAECAwQFBgcICQoLDA0ODxAR";
   const char * first = "r=AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIj,s=AAECAwQFBgcICQoLDA0ODw==,i=4096";
   char created[ LETO_SCRAM_VERIFIER_SIZE ], challenge[ LETO_SCRAM_FIRST_SIZE ];
   char proof[ LETO_SCRAM_B64_SIZE ], client[ LETO_SCRAM_B64_SIZE ], server[ LETO_SCRAM_B64_SIZE ];
   assert( leto_scramPassword( "correct horse", verifier ) );
   assert( ! leto_scramPassword( "incorrect", verifier ) );
   assert( leto_scramClient( "correct horse", nonce, first, proof, client ) );
   assert( ! strcmp( proof, "1Q+FhEV4WmkQHwddCw9mK6TTy1gPmRQTOOZxKcbrdwA=" ) );
   assert( ! strcmp( client, "v+sSDp7clLb1jo93ujPzNqrz0WjWM2enYboAeXkUv4w=" ) );
   assert( leto_scramVerify( verifier, nonce, first, proof, server ) );
   assert( leto_scramEqual( client, server ) );
   proof[ 0 ] = proof[ 0 ] == 'A' ? 'B' : 'A';
   assert( ! leto_scramVerify( verifier, nonce, first, proof, server ) );
   assert( ! leto_scramClient( "correct horse", "wrong", first, proof, client ) );
   assert( leto_scramCreate( "another password", created ) );
   assert( leto_scramNonce( proof ) );
   assert( leto_scramFirst( created, proof, challenge ) );
   assert( leto_scramClient( "another password", proof, challenge, client, server ) );
   assert( leto_scramVerify( created, proof, challenge, client, created ) );
   puts( "SCRAM tests passed" );
   return 0;
}
