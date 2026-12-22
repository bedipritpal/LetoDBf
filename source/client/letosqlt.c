/* Harbour API for the optional SQLite extension. */
#include "letocl.h"
#include "cmdleto.h"
#include "hbapiitm.h"
#include "letosqlt.h"

typedef struct
{
   LETOCONNECTION * connection;
   HB_MAXINT id;
   PHB_ITEM row;
   int columns;
   HB_BOOL eof;
} LETOSQLTHANDLE;

static HB_GARBAGE_FUNC( leto_SqltRelease )
{
   LETOSQLTHANDLE * handle = ( LETOSQLTHANDLE * ) Cargo;
   if( handle->row )
      hb_itemRelease( handle->row );
}

static const HB_GC_FUNCS s_sqltGc = { leto_SqltRelease, hb_gcDummyMark };

/* Protect the entire operation, including handle state and column access.
   The connection mutex is recursive for the current thread. */
#define LETO_SQLT_LOCKED( name ) \
   static void name##_impl( void ); \
   HB_FUNC( name ) \
   { \
      leto_mtxLockCurrent(); \
      name##_impl(); \
      leto_mtxUnlockArea(); \
   } \
   static void name##_impl( void )

static LETOSQLTHANDLE * leto_SqltHandle( void )
{
   LETOSQLTHANDLE * handle = ( LETOSQLTHANDLE * ) hb_parptrGC( &s_sqltGc, 1 );
   return handle && handle->id && handle->connection == letoGetCurrConn() ? handle : NULL;
}

static HB_BOOL leto_SqltSupported( LETOCONNECTION * connection )
{
   HB_BOOL fSupported = HB_FALSE;

   if( connection )
   {
      leto_mtxLock();
      fSupported = leto_DataSendRecv( connection, LETO_SQLT_PROBE, sizeof( LETO_SQLT_PROBE ) - 1 ) ==
                      sizeof( LETO_SQLT_REPLY ) - 1 &&
                   ! memcmp( connection->szBuffer, LETO_SQLT_REPLY, sizeof( LETO_SQLT_REPLY ) - 1 );
      leto_mtxUnlock();
   }
   return fSupported;
}

static PHB_ITEM leto_SqltRequest( LETOCONNECTION * connection, char action, int mode,
                                  HB_MAXINT id, const char * value, HB_SIZE size )
{
   char * request;
   long received;
   PHB_ITEM result = NULL;

   if( size > LETO_SQLT_LIMIT )
      return NULL;

   request = ( char * ) hb_xgrab( LETO_SQLT_HEADER + size );
   request[ 0 ] = LETOCMD_sql;
   request[ 1 ] = ';';
   request[ 2 ] = action;
   request[ 3 ] = ( char ) mode;
   HB_PUT_LE_UINT64( request + 4, ( HB_U64 ) id );
   if( size )
      memcpy( request + LETO_SQLT_HEADER, value, size );

   leto_mtxLock();
   received = leto_DataSendRecv( connection, request, ( HB_ULONG ) ( LETO_SQLT_HEADER + size ) );
   hb_xfree( request );
   if( received > 1 && received <= LETO_SQLT_LIMIT + 32768 &&
       connection->szBuffer[ 0 ] == '+' )
   {
      const char * response = connection->szBuffer + 1;
      HB_SIZE length = ( HB_SIZE ) received - 1;
      result = hb_itemDeserialize( &response, &length );
   }
   leto_mtxUnlock();
   return result;
}

static void leto_SqltOpen( int mode )
{
   LETOCONNECTION * connection = letoGetCurrConn();
   const char * alias = hb_parc( 1 );
   PHB_ITEM result;

   if( ! alias || mode < 0 || mode > 255 || ! leto_SqltSupported( connection ) )
   {
      hb_retptr( NULL );
      return;
   }
   result = leto_SqltRequest( connection, 'O', mode, 0, alias, hb_parclen( 1 ) );
   if( result && hb_itemGetNInt( result ) > 0 )
   {
      LETOSQLTHANDLE * handle = ( LETOSQLTHANDLE * ) hb_gcAllocate( sizeof( *handle ), &s_sqltGc );
      memset( handle, 0, sizeof( *handle ) );
      handle->connection = connection;
      handle->id = hb_itemGetNInt( result );
      hb_retptrGC( handle );
   }
   else
      hb_retptr( NULL );

   if( result )
      hb_itemRelease( result );
}

LETO_SQLT_LOCKED( LETO_SQLT_SUPPORTED ) { hb_retl( leto_SqltSupported( letoGetCurrConn() ) ); }
/* LETO_SQLT_CREATE is also an open-mode macro, so keep its export direct. */
HB_FUNC( LETO_SQLT_CREATE )
{
   leto_mtxLockCurrent();
   leto_SqltOpen( LETO_SQLT_READWRITE | LETO_SQLT_CREATE );
   leto_mtxUnlockArea();
}
LETO_SQLT_LOCKED( LETO_SQLT_OPEN ) { leto_SqltOpen( hb_parni( 2 ) ); }

LETO_SQLT_LOCKED( LETO_SQLT_DB_ID )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   hb_retnint( handle ? handle->id : -1 );
}

static void leto_SqltNumeric( char action )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   const char * value = action == 'E' ? hb_parc( 2 ) : NULL;
   int status = -1;

   if( handle && ( action != 'E' || value ) )
   {
      PHB_ITEM response = leto_SqltRequest( handle->connection, action, 0, handle->id,
                                           value, value ? hb_parclen( 2 ) : 0 );
      if( response )
      {
         if( HB_IS_NUMERIC( response ) )
            status = hb_itemGetNI( response );
         hb_itemRelease( response );
      }
      if( action == 'C' && status == 0 )
      {
         handle->id = 0;
         if( handle->row )
         {
            hb_itemRelease( handle->row );
            handle->row = NULL;
         }
      }
   }
   hb_retni( status );
}

LETO_SQLT_LOCKED( LETO_SQLT_CLOSE ) { leto_SqltNumeric( 'C' ); }
LETO_SQLT_LOCKED( LETO_SQLT_EXEC ) { leto_SqltNumeric( 'E' ); }
LETO_SQLT_LOCKED( LETO_SQLT_CHANGES ) { leto_SqltNumeric( 'H' ); }

static void leto_SqltReadRow( char action )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   const char * query = action == 'S' ? hb_parc( 2 ) : NULL;
   int status = -1;

   /* SourceForge advances one row per call, even with the optional count. */
   if( handle && ( action == 'N' || query ) )
   {
      PHB_ITEM response = leto_SqltRequest( handle->connection, action, 0, handle->id,
                                           query, query ? hb_parclen( 2 ) : 0 );
      if( handle->row )
      {
         hb_itemRelease( handle->row );
         handle->row = NULL;
      }
      if( action == 'S' )
         handle->columns = 0;
      handle->eof = HB_FALSE;

      if( response )
      {
         if( HB_IS_ARRAY( response ) )
         {
            handle->row = response;
            handle->columns = ( int ) hb_arrayLen( response );
            status = action == 'S' ? handle->columns : 0;
         }
         else
         {
            if( HB_IS_NUMERIC( response ) )
               status = hb_itemGetNI( response );
            handle->eof = status == 0;
            hb_itemRelease( response );
         }
      }
   }
   hb_retni( status );
}

LETO_SQLT_LOCKED( LETO_SQLT_SELECT ) { leto_SqltReadRow( 'S' ); }
LETO_SQLT_LOCKED( LETO_SQLT_NEXTROW ) { leto_SqltReadRow( 'N' ); }

LETO_SQLT_LOCKED( LETO_SQLT_EOF )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   hb_retl( handle && handle->eof );
}

LETO_SQLT_LOCKED( LETO_SQLT_COLUMN_COUNT )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   hb_retni( handle ? handle->columns : -1 );
}

static PHB_ITEM leto_SqltColumn( void )
{
   LETOSQLTHANDLE * handle = leto_SqltHandle();
   int column = hb_parni( 2 );
   return handle && handle->row && column > 0 && column <= handle->columns ?
          hb_arrayGetItemPtr( handle->row, column ) : NULL;
}

LETO_SQLT_LOCKED( LETO_SQLT_COLUMN_TYPE )
{
   PHB_ITEM column = leto_SqltColumn();
   hb_retni( column ? hb_arrayGetNI( column, 1 ) : -1 );
}

LETO_SQLT_LOCKED( LETO_SQLT_COLUMN_INT )
{
   PHB_ITEM column = leto_SqltColumn();
   hb_retnint( column ? hb_arrayGetNInt( column, 2 ) : -1 );
}

LETO_SQLT_LOCKED( LETO_SQLT_COLUMN_DOUBLE )
{
   PHB_ITEM column = leto_SqltColumn();
   hb_retnd( column ? hb_arrayGetND( column, 2 ) : -1 );
}

LETO_SQLT_LOCKED( LETO_SQLT_COLUMN_TEXT )
{
   PHB_ITEM column = leto_SqltColumn();
   PHB_ITEM value = column ? hb_arrayGetItemPtr( column, 2 ) : NULL;
   if( value && HB_IS_STRING( value ) )
      hb_itemReturn( value );
}
