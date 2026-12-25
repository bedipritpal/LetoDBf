#ifndef LETO_SCRAM_H_
#define LETO_SCRAM_H_
#define LETO_SCRAM_VERIFIER_SIZE  160
#if defined( LETO_TLS )
#define LETO_SCRAM_NONCE_SIZE     25
#define LETO_SCRAM_FIRST_SIZE     128
#define LETO_SCRAM_B64_SIZE       45

int leto_scramCreate( const char * password, char verifier[ LETO_SCRAM_VERIFIER_SIZE ] );
int leto_scramValid( const char * verifier );
int leto_scramPassword( const char * password, const char * verifier );
int leto_scramNonce( char nonce[ LETO_SCRAM_NONCE_SIZE ] );
int leto_scramFirst( const char * verifier, const char * nonce,
                     char first[ LETO_SCRAM_FIRST_SIZE ] );
int leto_scramClient( const char * password, const char * nonce, const char * first,
                      char proof[ LETO_SCRAM_B64_SIZE ], char signature[ LETO_SCRAM_B64_SIZE ] );
int leto_scramVerify( const char * verifier, const char * nonce, const char * first,
                      const char * proof, char signature[ LETO_SCRAM_B64_SIZE ] );
int leto_scramEqual( const char * a, const char * b );
#endif
#endif
