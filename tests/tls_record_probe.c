/* Test-only TLS record counters for the current Leto connection.
 * Observe the socket BIO because record-layer callbacks can be fixed at
 * handshake time by OpenSSL. The probe is intended for single-thread tests.
 */
#include "rddleto.h"
#include "letocl.h"
#include <openssl/ssl.h>

typedef struct
{
   HB_MAXINT count, bytes, min, max;
   unsigned char header[ 5 ];
   unsigned int used, remaining;
} RECORD_STATS;

static RECORD_STATS stats[ 2 ];
static SSL * active;

static long record_bytes( BIO * bio, int op, const char * data, size_t len,
                          int argi, long argl, int ret, size_t * processed )
{
   int direction;
   RECORD_STATS * s;
   size_t i = 0, n;
   ( void ) bio;
   ( void ) len;
   ( void ) argi;
   ( void ) argl;
   if( !( op & BIO_CB_RETURN ) || ret <= 0 || ! processed || ! data )
      return ret;
   direction = op & ~BIO_CB_RETURN;
   if( direction != BIO_CB_READ && direction != BIO_CB_WRITE )
      return ret;
   s = &stats[ direction == BIO_CB_WRITE ? 1 : 0 ];
   while( i < *processed )
   {
      if( s->remaining )
      {
         n = *processed - i;
         if( n > s->remaining ) n = s->remaining;
         s->remaining -= ( unsigned int ) n;
         i += n;
      }
      else
      {
         s->header[ s->used++ ] = ( unsigned char ) data[ i++ ];
         if( s->used == 5 )
         {
            HB_MAXINT size;
            s->remaining = ( ( unsigned int ) s->header[ 3 ] << 8 ) | s->header[ 4 ];
            size = 5 + s->remaining;
            if( ! s->count || size < s->min ) s->min = size;
            if( size > s->max ) s->max = size;
            s->count++;
            s->bytes += size;
            s->used = 0;
         }
      }
   }
   return ret;
}

HB_FUNC( LETO_TEST_TLS_BEGIN )
{
   LETOCONNECTION * conn = letoGetCurrConn();
   if( active || ! conn || ! conn->pTls )
      hb_retl( HB_FALSE );
   else
   {
      memset( stats, 0, sizeof( stats ) );
      active = ( SSL * ) conn->pTls;
      BIO_set_callback_ex( SSL_get_rbio( active ), record_bytes );
      if( SSL_get_wbio( active ) != SSL_get_rbio( active ) )
         BIO_set_callback_ex( SSL_get_wbio( active ), record_bytes );
      hb_retl( HB_TRUE );
   }
}

HB_FUNC( LETO_TEST_TLS_END )
{
   PHB_ITEM result = hb_itemArrayNew( 8 );
   int i;
   if( active )
   {
      BIO_set_callback_ex( SSL_get_rbio( active ), NULL );
      if( SSL_get_wbio( active ) != SSL_get_rbio( active ) )
         BIO_set_callback_ex( SSL_get_wbio( active ), NULL );
      active = NULL;
   }
   for( i = 0; i < 2; i++ )
   {
      hb_arraySetNInt( result, i * 4 + 1, stats[ i ].count );
      hb_arraySetNInt( result, i * 4 + 2, stats[ i ].bytes );
      hb_arraySetNInt( result, i * 4 + 3, stats[ i ].min );
      hb_arraySetNInt( result, i * 4 + 4, stats[ i ].max );
   }
   hb_itemReturnRelease( result );
}
