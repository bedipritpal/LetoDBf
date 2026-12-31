/*
 * Harbour Leto client
 *
 * Copyright 2013 Alexander S. Kresin <alex / at / kresin.ru>
 * www - http://www.kresin.ru
 *
 *           2015-19,23 Rolf 'elch' Beckmann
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

#include <stdio.h>
#include <stdlib.h>
#include "rddleto.h"
#include "letotls.h"
#include "letoline.h"
#include "letoauth.h"
#include "letoscram.h"
#include "letotxid.h"

#if defined( LETO_TLS_OPTIONAL )
   /* else each application would have to link OpenSSL, see letotls.h */
   #define leto_tlsConnect( s, h, t )             leto_pTlsApi->connect( s, h, t )
   #define leto_tlsRead( t, b, n, e )             leto_pTlsApi->read( t, b, n, e )
   #define leto_tlsWrite( t, b, n )               leto_pTlsApi->write( t, b, n )
   #define leto_tlsPending( t )                   ( ( t ) && leto_pTlsApi->pending( t ) )
   #define leto_tlsClose( t )                     do { if( t ) leto_pTlsApi->close( t ); } while( 0 )
   #define leto_scramNonce( n )                   leto_pTlsApi->scramNonce( n )
   #define leto_scramClient( w, n, f, p, s )      leto_pTlsApi->scramClient( w, n, f, p, s )
   #define leto_scramEqual( a, b )                leto_pTlsApi->scramEqual( a, b )
   #define leto_tlsEnabled()                      leto_tlsDefault()

   static HB_BOOL leto_tlsDefault( void )
   {
      const char * szMode = getenv( "LETO_TRANSPORT" );

      return szMode && ! strcmp( szMode, "tls" );
   }
#endif

#if defined( HB_OS_UNIX )
   #if defined( HB_OS_LINUX ) && ! defined( __USE_GNU )
      #define __USE_GNU
   #endif
   #include <unistd.h>
   #include <sys/socket.h>   /* only with above __USE_GNU: MSG_MORE flag */
   #if defined( HB_OS_BSD ) || ( defined( _POSIX_C_SOURCE ) && _POSIX_C_SOURCE >= 200112L )
      #define HB_HAS_POLL
      #include <poll.h>
      #ifndef POLLRDNORM
         #define POLLRDNORM  0x0040
      #endif
   #endif
   #include <errno.h>
#endif

#if ! defined( K_ESC )
   #define K_ESC   27
#endif

#define LETO_EXCL_HOTBUFFER  1  /* no timeout data from server for exclusive workarea */

#ifndef LETO_NO_THREAD
   static PHB_ITEM s_pError = NULL;   /* elch's prepared GLOBAL error object from second thread */

   #if defined( HB_SPINLOCK_INIT ) && ! defined( HB_HELGRIND_FRIENDLY )
      static HB_SPINLOCK_T s_ErrorMtx = HB_SPINLOCK_INIT;
      #define HB_GC_LOCKE()    HB_SPINLOCK_ACQUIRE( &s_ErrorMtx )
      #define HB_GC_UNLOCKE()  HB_SPINLOCK_RELEASE( &s_ErrorMtx )
   #else
      static HB_CRITICAL_NEW( s_ErrorMtx );
      #define HB_GC_LOCKE()    hb_threadEnterCriticalSection( &s_ErrorMtx )
      #define HB_GC_UNLOCKE()  hb_threadLeaveCriticalSection( &s_ErrorMtx )
   #endif
#endif

#if defined( __LETO_C_API__ )

#if defined( HB_OS_WIN ) && defined( LETO_DYNLIB )

/* minGw may need libgcc_s_dw2-1.dll + libwinpthread-1.dll at place of exe */
BOOL WINAPI DllMain( HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved )
{
   static int s_fHVMIsInit = 0;

   HB_SYMBOL_UNUSED( hinstDLL );
   HB_SYMBOL_UNUSED( lpvReserved );

   switch( fdwReason )
   {
      case DLL_PROCESS_ATTACH:
         if( ! s_fHVMIsInit )
         {

   #ifdef LETO_CLIENTLOG
            MessageBox( 0, "We entered DLLMain", "1", 0 );
   #endif
            s_fHVMIsInit = 1;
         }
         break;

      case DLL_PROCESS_DETACH:
         if( s_fHVMIsInit )
         {
   #ifdef LETO_CLIENTLOG
            MessageBox( 0, "We exit DLLMain", "1", 0 );
   #endif
            s_fHVMIsInit = 0;
         }
         break;

      case DLL_THREAD_ATTACH:
         break;
      case DLL_THREAD_DETACH:
         break;
   }
   return TRUE;
}
#endif  /* HB_OS_WIN && LETO_DYNLIB */

LETOCONNECTION * LetoConnection( unsigned int uiConnection, LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection;

   if( pTable )
      pConnection = letoGetConnPool( pTable->uiConnection );
   else
      pConnection = letoGetConnPool( uiConnection );

   if( pConnection )
      return pConnection;
   else
      return NULL;
}

#endif  /* __LETO_C_API__ */

static HB_BOOL leto_EnvSwitch( const char * szName, HB_BOOL fDefault );
static HB_BOOL leto_BagExists( LETOCONNECTION * pConnection, const char * szBag );
static void leto_BagForget( LETOCONNECTION * pConnection );
static LETODEFER * leto_DeferNote( LETOCONNECTION * pConnection, LETOTABLE * pTable );
static void leto_DeferForget( LETOCONNECTION * pConnection, unsigned long hTable );
static void leto_TopKeep( LETOCONNECTION * pConnection, LETOTABLE * pTable );
static HB_BOOL leto_UseRelease( LETOCONNECTION * pConnection );
static void leto_UseFree( LETOCONNECTION * pConnection );

/* Each thread works with connections of its own, so an explicit disconnect does not
   close the one of another thread. They are kept in one list for the process: a
   workarea keeps its connection when hb_dbDetach() / hb_dbRequest() move it to
   another thread. A thread without leto_Connect() gets its own connection to the
   server of the process default with the first request, see leto_ThreadConnect().
   One connection shared by all threads: define LETO_SHARED_POOL, or without a
   new build set the environment variable LETO_SHARED_POOL=1. */
#if ! defined( LETO_NO_MT ) && ! defined( LETO_NO_THREAD ) && ! defined( LETO_SHARED_POOL ) && defined( __LETO_C_API__ )
   #define LETO_POOL_TSD
#endif
#ifndef LETO_POOL_TSD
   #define LETO_POOL_GLOBAL
#endif
#define LETO_POOL_CAPACITY  256

/* the request for USE, see leto_UseRequest() */
#define LETO_USEREQUEST_MAX  ( HB_PATH_MAX + HB_RDD_MAX_ALIAS_LEN + HB_RDD_MAX_DRIVERNAME_LEN + HB_MAX_FILE_EXT + 96 )

#if ! defined( LETO_NO_MT ) && ! defined( LETO_NO_THREAD ) && ! defined( __LETO_C_API__ )
   #define LETO_CONNECTION_LOCKING
#endif

HB_ERRCODE delayedError( void );
#ifndef LETO_NO_THREAD
static HB_BOOL leto_hasDelayedError( void )
{
   /* only a look, without the lock: it is asked for each field, and an error
      just being set is seen by the next call. delayedError() takes the lock. */
   return * ( PHB_ITEM volatile * ) &s_pError != NULL;
}
#endif

#if ! defined( LETO_NO_MT ) && ! defined( LETO_NO_THREAD )
#if defined( LETO_CONNECTION_LOCKING )
   /* Isolated work areas reserve a connection slot. Operations that can
      touch process-wide state retain the exclusive gate. */
   static HB_CRITICAL_NEW( s_letoMtx );
   static HB_COND_NEW( s_letoMtxChanged );
   static HB_TSD_NEW( s_letoDepth, sizeof( int ) * 3, NULL, NULL );  /* depth, slot or < 0, see leto_mtxCallback() */
   static unsigned int s_activeConnections = 0, s_waitingLegacy = 0;
   static HB_BOOL s_legacyActive = HB_FALSE;
   static LETOCONNECTION * s_connectionBusy[ LETO_POOL_CAPACITY ];

   /* Connection numbers are local to a thread's pool. Reserve by address so
      separate pools using the same number can proceed independently. */
   static int leto_mtxFreeSlot( LETOCONNECTION * connection )
   {
      int i, available = -1;
      for( i = 0; i < LETO_POOL_CAPACITY; ++i )
      {
         if( s_connectionBusy[ i ] == connection )
            return -1;
         if( ! s_connectionBusy[ i ] && available < 0 )
            available = i;
      }
      return available;
   }

   static void leto_mtxWait( void )
   {
      hb_vmUnlock();
      hb_threadCondWait( &s_letoMtxChanged, &s_letoMtx );
      hb_threadLeaveCriticalSection( &s_letoMtx );
      hb_vmLock();
      hb_threadEnterCriticalSectionGC( &s_letoMtx );
   }

   static HB_BOOL leto_PoolShared( void );

   void leto_mtxLock( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( state[ 0 ] && state[ 2 ] )  /* asked by application code, see leto_mtxCallback() */
         leto_mtxEnsureExclusive();
      if( state[ 0 ]++ == 0 )
      {
         hb_threadEnterCriticalSectionGC( &s_letoMtx );
         ++s_waitingLegacy;
         while( s_legacyActive || s_activeConnections )
            leto_mtxWait();
         --s_waitingLegacy;
         s_legacyActive = HB_TRUE;
         state[ 1 ] = -1;
         hb_threadLeaveCriticalSection( &s_letoMtx );
      }
   }

   void leto_mtxLockConnection( unsigned int uiConnection )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      LETOCONNECTION * connection;
      int slot;
      if( state[ 0 ] && state[ 2 ] && ( connection = letoGetConnPool( uiConnection ) ) != NULL &&
          leto_ConnectionMine( connection ) )
      {
         ++state[ 0 ];
         return;
      }
      if( state[ 0 ] || !( connection = letoGetConnPool( uiConnection ) ) )
      {
         leto_mtxLock();
         return;
      }
      hb_threadEnterCriticalSectionGC( &s_letoMtx );
      while( s_legacyActive || s_waitingLegacy || ( slot = leto_mtxFreeSlot( connection ) ) < 0 )
         leto_mtxWait();
      s_connectionBusy[ slot ] = connection;
      ++s_activeConnections;
      state[ 0 ] = 1;
      state[ 1 ] = slot;
      hb_threadLeaveCriticalSection( &s_letoMtx );
   }

   void leto_mtxLockCurrent( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      LETOCONNECTION * connection;
      int slot;
      if( state[ 0 ] )
      {
         if( state[ 2 ] && letoGetCurrConn() )
            ++state[ 0 ];
         else
            leto_mtxLock();
         return;
      }
      hb_threadEnterCriticalSectionGC( &s_letoMtx );
      for( ;; )
      {
         if( ! s_legacyActive && ! s_waitingLegacy )
         {
            connection = letoGetCurrConn();
            if( ! connection )
               break;
            slot = leto_mtxFreeSlot( connection );
            if( slot >= 0 )
            {
               s_connectionBusy[ slot ] = connection;
               ++s_activeConnections;
               state[ 0 ] = 1;
               state[ 1 ] = slot;
               hb_threadLeaveCriticalSection( &s_letoMtx );
               return;
            }
         }
         leto_mtxWait();
      }
      hb_threadLeaveCriticalSection( &s_letoMtx );
      leto_mtxLock();
   }

   /* Release the slot before invoking application error handlers. */
   void leto_mtxEnsureExclusive( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( state[ 0 ] && state[ 1 ] >= 0 )
      {
         hb_threadEnterCriticalSectionGC( &s_letoMtx );
         s_connectionBusy[ state[ 1 ] ] = NULL;
         --s_activeConnections;
         ++s_waitingLegacy;
         hb_threadCondBroadcast( &s_letoMtxChanged );
         while( s_legacyActive || s_activeConnections )
            leto_mtxWait();
         --s_waitingLegacy;
         s_legacyActive = HB_TRUE;
         state[ 1 ] = -2;
         state[ 2 ] = 0;
         hb_threadLeaveCriticalSection( &s_letoMtx );
      }
   }

   /* Before a call of application code: blocks, expressions, error handlers.
      It may use any workarea. If all are on connections of this thread, others
      have not to wait for it, else as leto_mtxEnsureExclusive(). What this code
      asks for a connection of another thread, or for the process, still waits. */
   void leto_mtxCallback( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( state[ 0 ] && state[ 1 ] >= 0 )
      {
         if( ! leto_PoolShared() && leto_ConnectionMine( s_connectionBusy[ state[ 1 ] ] ) )
            state[ 2 ] = 1;
         else
            leto_mtxEnsureExclusive();
      }
   }

   static HB_BOOL leto_mtxConnectionScoped( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      return state[ 0 ] && state[ 1 ] >= 0;
   }

   void leto_mtxUnlock( void )
   {
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( state[ 0 ] > 0 && --state[ 0 ] == 0 )
      {
         state[ 2 ] = 0;
         hb_threadEnterCriticalSectionGC( &s_letoMtx );
         if( state[ 1 ] < 0 )
            s_legacyActive = HB_FALSE;
         else
         {
            s_connectionBusy[ state[ 1 ] ] = NULL;
            --s_activeConnections;
         }
         hb_threadCondBroadcast( &s_letoMtxChanged );
         hb_threadLeaveCriticalSection( &s_letoMtx );
      }
   }
#else
   static HB_CRITICAL_NEW( s_letoMtx );
   static HB_TSD_NEW( s_letoDepth, sizeof( int ), NULL, NULL );
   void leto_mtxLock( void )
   {
      int * depth = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( ( *depth )++ == 0 )
         hb_threadEnterCriticalSectionGC( &s_letoMtx );
   }
   void leto_mtxUnlock( void )
   {
      int * depth = ( int * ) hb_stackGetTSD( &s_letoDepth );
      if( *depth > 0 && --( *depth ) == 0 )
         hb_threadLeaveCriticalSection( &s_letoMtx );
   }
   void leto_mtxLockConnection( unsigned int uiConnection ) { HB_SYMBOL_UNUSED( uiConnection ); leto_mtxLock(); }
   void leto_mtxLockCurrent( void ) { leto_mtxLock(); }
   void leto_mtxEnsureExclusive( void ) { }
   void leto_mtxCallback( void ) { }
#endif

   HB_ERRCODE leto_mtxUnlockArea( void )
   {
#if defined( LETO_CONNECTION_LOCKING )
      int * state = ( int * ) hb_stackGetTSD( &s_letoDepth );
      HB_BOOL scoped = state[ 0 ] == 1 && state[ 1 ] != -1;
      HB_ERRCODE result = 0;
      leto_mtxUnlock();
      if( scoped && leto_hasDelayedError() )
      {
         leto_mtxLock();
         result = delayedError();
         leto_mtxUnlock();
      }
      return result;
#else
      leto_mtxUnlock();
      return 0;
#endif
   }
#else
   void leto_mtxLock( void ) { }
   void leto_mtxUnlock( void ) { }
   void leto_mtxLockConnection( unsigned int uiConnection ) { HB_SYMBOL_UNUSED( uiConnection ); }
   void leto_mtxLockCurrent( void ) { }
   void leto_mtxEnsureExclusive( void ) { }
   void leto_mtxCallback( void ) { }
   HB_ERRCODE leto_mtxUnlockArea( void ) { return 0; }
#endif

/* A read-only work-area query can avoid entering the connection gate when
   there is no delayed error to deliver. Keep the legacy path for other builds. */
HB_BOOL leto_mtxHasDelayedError( void )
{
#if defined( LETO_CONNECTION_LOCKING )
   return leto_hasDelayedError();
#else
   return HB_TRUE;
#endif
}

/* opt-in call trace. Off unless the environment variable LETO_TRACE is set
   (to a file name, or 1 for leto_trace.log). Only logs, changes no behaviour. */
static int    s_iTrace = -1;
static char   s_szTraceFile[ 256 ];
static int    s_iTraceValues = 0;  /* values only with LETO_TRACE_VALUES=1 */
static HB_CRITICAL_NEW( s_traceMtx );

static int leto_TraceOn( void )
{
   int iTrace = s_iTrace;
   if( iTrace >= 0 )  /* decided once; no lock on every call */
      return iTrace;
   hb_threadEnterCriticalSectionGC( &s_traceMtx );
   if( s_iTrace < 0 )
   {
      char * szEnv = hb_getenv( "LETO_TRACE" );

      s_iTrace = 0;
      if( szEnv && *szEnv && strcmp( szEnv, "0" ) )
      {
         hb_strncpy( s_szTraceFile, strcmp( szEnv, "1" ) ? szEnv : "leto_trace.log", sizeof( s_szTraceFile ) - 1 );
         s_iTrace = 1;
      }
      if( szEnv )
         hb_xfree( szEnv );
      szEnv = hb_getenv( "LETO_TRACE_VALUES" );
      if( szEnv && *szEnv && strcmp( szEnv, "0" ) )
         s_iTraceValues = 1;
      if( szEnv )
         hb_xfree( szEnv );
   }
   iTrace = s_iTrace;
   hb_threadLeaveCriticalSection( &s_traceMtx );
   return iTrace;
}

static void leto_TraceDesc( char * szBuf, HB_SIZE nSize, PHB_ITEM pItem )
{
   if( ! pItem )
      hb_snprintf( szBuf, nSize, "-" );
   else if( HB_IS_NIL( pItem ) )
      hb_snprintf( szBuf, nSize, "NIL" );
   else if( HB_IS_ARRAY( pItem ) )
      hb_snprintf( szBuf, nSize, "A[%lu]", ( unsigned long ) hb_arrayLen( pItem ) );
   else if( HB_IS_STRING( pItem ) )
   {
      if( s_iTraceValues )
         hb_snprintf( szBuf, nSize, "C(%lu)\"%.30s\"", ( unsigned long ) hb_itemGetCLen( pItem ), hb_itemGetCPtr( pItem ) );
      else
         hb_snprintf( szBuf, nSize, "C(%lu)", ( unsigned long ) hb_itemGetCLen( pItem ) );
   }
   else if( HB_IS_LOGICAL( pItem ) )
      hb_snprintf( szBuf, nSize, s_iTraceValues ? "L(%s)" : "L%.0s", hb_itemGetL( pItem ) ? ".T." : ".F." );
   else if( HB_IS_NUMERIC( pItem ) )
   {
      if( s_iTraceValues )
         hb_snprintf( szBuf, nSize, "N(%.10g)", hb_itemGetND( pItem ) );
      else
         hb_snprintf( szBuf, nSize, "N" );
   }
   else if( HB_IS_BLOCK( pItem ) )
      hb_snprintf( szBuf, nSize, "B" );
   else if( HB_IS_HASH( pItem ) )
      hb_snprintf( szBuf, nSize, "H" );
   else if( HB_IS_DATETIME( pItem ) )
      hb_snprintf( szBuf, nSize, "D/T" );
   else
      hb_snprintf( szBuf, nSize, "other" );
}

static void leto_TraceWrite( const char * szLine )
{
   FILE *      f = fopen( s_szTraceFile, "a" );
   HB_MAXUINT  ms = ( HB_MAXUINT ) hb_dateMilliSeconds() % 86400000;

   if( f )
   {
      fprintf( f, "%02u:%02u:%02u.%03u t%lx %s\n", ( unsigned ) ( ms / 3600000 ), ( unsigned ) ( ms / 60000 % 60 ),
               ( unsigned ) ( ms / 1000 % 60 ), ( unsigned ) ( ms % 1000 ), ( unsigned long ) ( HB_PTRUINT ) hb_stackId(), szLine );
      fclose( f );
   }
}

void leto_TraceFn( const char * szName )
{
   if( leto_TraceOn() )
   {
      char szLine[ 512 ], szTmp[ 128 ];
      int  i, iPar = hb_pcount();
      HB_SIZE n;

      n = ( HB_SIZE ) hb_snprintf( szLine, sizeof( szLine ), "%s(", szName );
      for( i = 1; i <= iPar && i <= 6 && n < 300; i++ )
      {
         leto_TraceDesc( szTmp, sizeof( szTmp ), hb_param( i, HB_IT_ANY ) );
         n += ( HB_SIZE ) hb_snprintf( szLine + n, sizeof( szLine ) - n, "%s%s", i > 1 ? "," : "", szTmp );
      }
      if( iPar > 6 )
         n += ( HB_SIZE ) hb_snprintf( szLine + n, sizeof( szLine ) - n, ",+%d", iPar - 6 );
      leto_TraceDesc( szTmp, sizeof( szTmp ), hb_stackReturnItem() );
      hb_snprintf( szLine + n, sizeof( szLine ) - n, ") -> %s", szTmp );
      leto_TraceWrite( szLine );
   }
}

void leto_TraceRdd( const char * szName, unsigned int uiIndex, int iResult, PHB_ITEM pItem )
{
   if( leto_TraceOn() )
   {
      char szLine[ 256 ], szTmp[ 128 ];

      leto_TraceDesc( szTmp, sizeof( szTmp ), pItem );
      hb_snprintf( szLine, sizeof( szLine ), "rdd %s(idx %u) err=%d result %s", szName, uiIndex, iResult, szTmp );
      leto_TraceWrite( szLine );
   }
}

#if defined( LETO_POOL_TSD )
   typedef struct
   {
      unsigned int     uiConnCount;   /* count of items in letoConnPool */
      LETOCONNECTION * letoConnPool;  /* array of connections */
      LETOCONNECTION * pCurrentConn;  /* pointer into letoConnPool list */
   } LETOPOOL;
#else
   void leto_BFExit( void );

   static unsigned int     s_uiConnCount = 0;
   static LETOCONNECTION * s_letoConnPool = NULL;
   static LETOCONNECTION * s_pCurrentConn = NULL;
#if defined( LETO_CONNECTION_LOCKING )
   /* A selected connection belongs to the calling thread. Generations reject
      reused slots. The address of this struct identifies the thread. */
   typedef struct
   {
      unsigned int slot;
      unsigned long generation;
      HB_BOOL      fNoConnect;    /* do not open one by itself: disconnected, failed or just doing it */
      int          iConnectRes;   /* why the last try to connect has failed */
   } LETOTHREADCONN;
   static void leto_ThreadConnExit( void * cargo );
   static HB_TSD_NEW( s_threadConn, sizeof( LETOTHREADCONN ), NULL, leto_ThreadConnExit );
   static unsigned long s_connGeneration[ LETO_POOL_CAPACITY ];
   #if defined( LETO_SHARED_POOL )
      static HB_BOOL s_fSharedPool = HB_TRUE;
   #else
      static HB_BOOL s_fSharedPool = HB_FALSE;
   #endif

   static HB_BOOL leto_PoolShared( void )
   {
      return s_fSharedPool;
   }

   static void leto_SetThreadConn( LETOCONNECTION * connection )
   {
      LETOTHREADCONN * selected = ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn );
      selected->slot = connection ? connection->iConnection + 1 : 0;
      selected->generation = connection ? s_connGeneration[ connection->iConnection ] : 0;
   }

   /* The process default is the pattern for threads without a connection: the
      first one opened, then what its thread selects. */
   static void leto_SetDefaultConn( LETOCONNECTION * connection )
   {
      if( s_fSharedPool || ! s_pCurrentConn || ! s_pCurrentConn->pAddr ||
          s_pCurrentConn->pOwner == hb_stackGetTSD( &s_threadConn ) )
         s_pCurrentConn = connection;
   }
#endif
#endif

static int      s_iSessions = 0;   /* a counter to control hb_socketInit() */

#ifdef LETO_SMBSERVER
   static LETOCONNECTION * s_pExclusiveConn = NULL;
   static char             s_szSMBServer[ 42 ] = { 0 };
   static int              s_iSMBPort = 0;
#endif

/* for backward compatibility to older Harbour */
#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )

   static char * s_szModName = NULL;

   char * LetoSetModName( char * szModule )
   {
      unsigned int uiLen;

      if( szModule )
      {
         if( s_szModName )
            hb_xfree( s_szModName );

         uiLen = strlen( szModule );
         s_szModName = ( char * ) hb_xgrab( uiLen + 1 );
         memcpy( s_szModName, szModule, uiLen );
         s_szModName[ uiLen ] = '\0';
      }
      return ( char * ) s_szModName;
   }

   #if defined( __HARBOUR30__ )
      HB_SIZE hb_fsPipeWrite( HB_FHANDLE hPipeHandle, const void * buffer, HB_SIZE nSize, HB_MAXINT nTimeOut );
   #endif

#endif  /* __HARBOUR30__ || __LETO_C_API__ */

static char * leto_strdup( const char * pszText )
{
   HB_SIZE nLen = strlen( pszText ) + 1;
   char *  pszDup = ( char * ) hb_xgrab( nLen );

   memcpy( pszDup, pszText, nLen );
   return pszDup;
}

static void leto_strncpy( char * pDest, const char * pSource, HB_SIZE nLen )
{
   pDest[ nLen ] = '\0';
   while( nLen && ( *pDest++ = *pSource++ ) != '\0' )
      nLen--;
}

#if defined( __LETO_C_API__ )
   typedef struct
   {
      HB_BOOL  SoftSeek;                /* HB_FALSE */
      HB_BOOL  Deleted;                 /* HB_FALSE */
      HB_BOOL  Exclusive;               /* HB_TRUE */
      HB_BOOL  AutOpen;                 /* HB_TRUE */
      int      AutOrder;                /* 0 */
      char     DateFormat[ 16 ];        /* "mm/dd/yy" */
      HB_SIZE  Epoch;                   /* 1900 */
      char     Default[ HB_PATH_MAX ];
      char     Path[ HB_PATH_MAX ];
      char     id[ 8 ];                 /* "EN" */

   } LETOSETGET, * PLETOSETGET;

   static PLETOSETGET s_pLetoSetGet = NULL;

   void LetoSetGetSoftSeek( unsigned int * iSet )     { *iSet = ( int ) s_pLetoSetGet->SoftSeek; }
   void LetoSetGetDeleted( unsigned int * iSet )      { *iSet = ( int ) s_pLetoSetGet->Deleted; }
   void LetoSetGetExclusive( unsigned int * iSet )    { *iSet = ( int ) s_pLetoSetGet->Exclusive; }
   void LetoSetGetAutOpen( unsigned int * iSet )      { *iSet = ( int ) s_pLetoSetGet->AutOpen; }
   void LetoSetGetAutOrder( unsigned int * iSet )     { *iSet = ( int ) s_pLetoSetGet->AutOrder; }
   void LetoSetGetDateFormat( char * pSet )           { strcpy( pSet, s_pLetoSetGet->DateFormat ); }
   void LetoSetGetEpoch( unsigned int * iSet )        { *iSet = ( int ) s_pLetoSetGet->Epoch; }
   void LetoSetGetDefault( char * pSet )              { strcpy( pSet, s_pLetoSetGet->Default ); }
   void LetoSetGetPath( char * pSet )                 { strcpy( pSet, s_pLetoSetGet->Path ); }
   void LetoSetGetCodepage( char * pSet )             { strcpy( pSet, s_pLetoSetGet->id ); }

   #define hb_setGetSoftSeek()     ( s_pLetoSetGet->SoftSeek )
   #define hb_setGetDeleted()      ( s_pLetoSetGet->Deleted )
   #define hb_setGetExclusive()    ( s_pLetoSetGet->Exclusive )
   #define hb_setGetAutOpen()      ( s_pLetoSetGet->AutOpen )
   #define hb_setGetAutOrder()     ( s_pLetoSetGet->AutOrder )
   #define hb_setGetDateFormat()   ( s_pLetoSetGet->DateFormat )
   #define hb_setGetEpoch()        ( s_pLetoSetGet->Epoch )
   #define hb_setGetDefault()      ( s_pLetoSetGet->Default )
   #define hb_setGetPath()         ( s_pLetoSetGet->Path )
   #define hb_setGetCodepage()     ( s_pLetoSetGet->id )

   void LetoSetSetSoftseek( HB_BOOL fSet )        { s_pLetoSetGet->SoftSeek = fSet; }
   void LetoSetSetDeleted( HB_BOOL fSet )         { s_pLetoSetGet->Deleted = fSet; }
   void LetoSetSetExclusive( HB_BOOL fSet )       { s_pLetoSetGet->Exclusive = fSet; }
   void LetoSetSetAutOpen( HB_BOOL fSet )         { s_pLetoSetGet->AutOpen = fSet; }
   void LetoSetSetAutOrder( int iSet )            { s_pLetoSetGet->AutOrder = iSet; }
   void LetoSetSetDateFormat( const char * pSet ) { leto_strncpy( s_pLetoSetGet->DateFormat, pSet, 16 - 1 ); }
   void LetoSetSetEpoch( HB_SIZE nSet )           { s_pLetoSetGet->Epoch = nSet; }
   void LetoSetSetDefault( const char * pSet )    { leto_strncpy( s_pLetoSetGet->Default, pSet, HB_PATH_MAX - 1 ); }
   void LetoSetSetPath( const char * pSet )       { leto_strncpy( s_pLetoSetGet->Path, pSet, HB_PATH_MAX - 1 ); }
   void LetoSetSetCodepage( const char * pSet )   { leto_strncpy( s_pLetoSetGet->id, pSet, sizeof( s_pLetoSetGet->id ) - 1 ); }
#endif


#ifdef LETO_POOL_TSD

/* functions using Harbour Thread Local Storage technics */
static void leto_TSDInit( void * cargo )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) cargo;

   pLetoPool->uiConnCount  = 0;
   pLetoPool->letoConnPool = NULL;
   pLetoPool->pCurrentConn = NULL;
}

static void leto_TSDExit( void * cargo )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) cargo;

   if( pLetoPool->letoConnPool )
   {
      LETOCONNECTION * pConnection;
      unsigned int i;

      for( i = 0; i < pLetoPool->uiConnCount; i++ )
      {
         pConnection = pLetoPool->letoConnPool + i;
         if( pConnection->pAddr )
            LetoConnectionClose( pConnection );
      }
      hb_xfree( pLetoPool->letoConnPool );
      pLetoPool->letoConnPool = NULL;
   }
   pLetoPool->uiConnCount = 0;
}

static HB_TSD_NEW( s_TSData, sizeof( LETOPOOL ), leto_TSDInit, leto_TSDExit );

/* helper functions for easy global access elements of TSD struct */
LETOCONNECTION * letoGetConnPool( HB_UINT uiConnection )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   if( uiConnection < pLetoPool->uiConnCount )
      return pLetoPool->letoConnPool + uiConnection;
   else
      return pLetoPool->letoConnPool;  /* UGLY try to pacify MinGW GNU C 6.2 warning: return NULL; */
}

/* _HB_INLINE_ */
LETOCONNECTION * letoGetCurrConn( void )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   return pLetoPool->pCurrentConn;
}

unsigned int letoGetConnCount( void )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   return pLetoPool->uiConnCount;
}

void letoClearCurrConn( void )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   pLetoPool->pCurrentConn = NULL;
}

HB_BOOL leto_ConnectionMine( LETOCONNECTION * pConnection )
{
   HB_SYMBOL_UNUSED( pConnection );
   return HB_TRUE;
}

LETOCONNECTION * leto_ConnectionProcess( void )
{
   return letoGetCurrConn();
}

#else  /* helper funtions without Harbour TSD technic - for non MT usage */

LETOCONNECTION * letoGetConnPool( HB_UINT uiConnection )
{
   if( uiConnection < s_uiConnCount )
      return s_letoConnPool + uiConnection;
   else
      return s_letoConnPool;  /* UGLY try to pacify MinGW GNU C 6.2 warning: return NULL; */
}

#if defined( LETO_CONNECTION_LOCKING )
/* The thread has no connection: open one as the process default. Only in a function
   which holds the exclusive gate, what is always the case without a connection.
   User and password are those of the default, see leto_LoginSource(). */
static LETOCONNECTION * leto_ThreadConnect( LETOTHREADCONN * selected )
{
   int *            state = ( int * ) hb_stackGetTSD( &s_letoDepth );
   LETOCONNECTION * pDefault = s_pCurrentConn;
   LETOCONNECTION * pConnection;
   PCDPSTRU         pCdps, * ppNext;
   char             szAddr[ 96 ];

   if( selected->fNoConnect || ! state[ 0 ] || state[ 1 ] >= 0 ||
       ! pDefault || ! pDefault->pAddr )
      return NULL;

   selected->fNoConnect = HB_TRUE;
   hb_strncpy( szAddr, pDefault->pAddrDNS ? pDefault->pAddrDNS : pDefault->pAddr, sizeof( szAddr ) - 1 );
   pConnection = LetoConnectionNew( szAddr, pDefault->iPort, NULL, NULL, pDefault->iTimeOut, pDefault->fZombieCheck );
   if( pConnection )
   {
      pConnection->iLockTimeOut = pDefault->iLockTimeOut;
      pConnection->iBufRefreshTime = pDefault->iBufRefreshTime;
      pConnection->fRefreshCount = pDefault->fRefreshCount;
      pConnection->fBufKeyNo = pDefault->fBufKeyNo;
      pConnection->fBufKeyCount = pDefault->fBufKeyCount;
      pConnection->fDbEvalCompat = pDefault->fDbEvalCompat;
      pConnection->fTryOtherConn = pDefault->fTryOtherConn;
      pConnection->fBottomPrefetch = pDefault->fBottomPrefetch;
      pConnection->fOpenBag = pDefault->fOpenBag;
      pConnection->fExistsUse = pDefault->fExistsUse;
      pConnection->uiDriver = pDefault->uiDriver;
      strcpy( pConnection->szDriver, pDefault->szDriver );
      pConnection->uiMemoType = pDefault->uiMemoType;
      pConnection->uiMemoBlocksize = pDefault->uiMemoBlocksize;
      strcpy( pConnection->szMemoExt, pDefault->szMemoExt );
      ppNext = &pConnection->pCdpTable;
      for( pCdps = pDefault->pCdpTable; pCdps && ! *ppNext; pCdps = pCdps->pNext )
      {
         *ppNext = ( PCDPSTRU ) hb_xgrabz( sizeof( CDPSTRU ) );
         ( *ppNext )->szClientCdp = leto_strdup( pCdps->szClientCdp );
         ( *ppNext )->szServerCdp = leto_strdup( pCdps->szServerCdp );
         ppNext = &( *ppNext )->pNext;
      }
      selected->fNoConnect = HB_FALSE;
   }

   return pConnection;
}

/* The thread ends, its workareas are closed. Not closed are the connections of
   detached workareas and the process default, as a pattern for other threads. */
static void leto_ThreadConnExit( void * cargo )
{
   unsigned int ui;

   if( s_fSharedPool || ! s_letoConnPool )
      return;
   for( ui = 0; ui < s_uiConnCount; ui++ )
   {
      LETOCONNECTION * pConnection = s_letoConnPool + ui;

      if( pConnection->pOwner == cargo )
      {
         if( pConnection->pAddr && pConnection != s_pCurrentConn && ! leto_AreaRegUsed( pConnection ) )
            LetoConnectionClose( pConnection );
         pConnection->pOwner = NULL;  /* last, now the slot is free */
      }
   }
}
#endif

/* HB_FALSE for the connection of another thread */
HB_BOOL leto_ConnectionMine( LETOCONNECTION * pConnection )
{
#if defined( LETO_CONNECTION_LOCKING )
   return s_fSharedPool || pConnection->pOwner == hb_stackGetTSD( &s_threadConn );
#else
   HB_SYMBOL_UNUSED( pConnection );
   return HB_TRUE;
#endif
}

LETOCONNECTION * letoGetCurrConn( void )
{
#if defined( LETO_CONNECTION_LOCKING )
   LETOTHREADCONN * selected = ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn );
   if( selected->slot && selected->slot <= s_uiConnCount &&
       selected->generation == s_connGeneration[ selected->slot - 1 ] &&
       s_letoConnPool && s_letoConnPool[ selected->slot - 1 ].pAddr )
      return s_letoConnPool + selected->slot - 1;
   if( ! s_fSharedPool )
      return leto_ThreadConnect( selected );
#endif
   return s_pCurrentConn;
}

/* For what belongs to the application and not to one thread: the process default,
   if it is one to the server of the current connection */
LETOCONNECTION * leto_ConnectionProcess( void )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection && s_pCurrentConn && s_pCurrentConn->pAddr && s_pCurrentConn->iPort == pConnection->iPort &&
       ! strcmp( s_pCurrentConn->pAddr, pConnection->pAddr ) )
      return s_pCurrentConn;
   return pConnection;
}

void letoClearCurrConn( void )
{
#if defined( LETO_CONNECTION_LOCKING )
   leto_SetThreadConn( NULL );
   if( ! s_fSharedPool )
   {
      /* the thread doesn't want one any more */
      ( ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn ) )->fNoConnect = HB_TRUE;
      if( s_pCurrentConn && s_pCurrentConn->pAddr )
         return;
   }
#endif
   s_pCurrentConn = NULL;
}

unsigned int letoGetConnCount( void )
{
   return s_uiConnCount;
}

#endif  /* LETO_NO_MT */


static char * leto_AddLen( char * pData, HB_ULONG * ulLen, HB_BOOL fBefore )
{
   if( *ulLen < 256 )
   {
      if( fBefore )
      {
         *( --pData ) = ( char ) *ulLen & 0xFF;
         *( --pData ) = '\1';
      }
      else
      {
         *( pData++ ) = '\1';
         *( pData++ ) = ( char ) *ulLen & 0xFF;
      }
      *ulLen += 2;
   }
   else
   {
      HB_UCHAR uiLenLen, ui;
      char     sNum[ 4 ];

      uiLenLen = leto_n2b( sNum, *ulLen );
      if( fBefore )
      {
         ui = uiLenLen;
         while( ui-- )
         {
            *( --pData ) = sNum[ ui ];
         }
         *( --pData ) = ( char ) uiLenLen;
      }
      else
      {
         *( pData++ ) = ( char ) uiLenLen;
         ui = 0;
         while( ui < uiLenLen )
         {
            *( pData++ ) = sNum[ ui++ ];
         }
      }
      *ulLen += uiLenLen + 1;
   }

   return pData;
}


#ifdef LETO_CLIENTLOG

void leto_clientlog( const char * sFile, int n, const char * s, ... )
{
   HB_FHANDLE handle;
#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )
   char * sFileDefault = LetoSetModName( NULL );
#else
   char * sFileDefault = hb_cmdargProgName();
#endif
   char * sFileDef;

   if( sFileDefault )
   {
      int i = strlen( sFileDefault ) - 1;

      while( i >= 0 && sFileDefault[ i ] != '\\' && sFileDefault[ i ] != '/' )
         i--;
      if( i < 0 )
         i = 0;
      if( sFileDefault[ i ] == '/' || sFileDefault[ i ] == '\\' )
         i++;
      sFileDef = ( char * ) hb_xgrab( strlen( sFileDefault ) - i + 5 );
      strcpy( sFileDef, sFileDefault + i );
#if defined( HB_OS_WIN_32 ) || defined( HB_OS_WIN )
      i = strlen( sFileDef ) - 1;
      while( i >= 0 && sFileDef[ i ] != '.' )
         i--;
      if( i > 0 && sFileDef[ i ] == '.' )
         sFileDef[ i ] = '\0';
#endif
      strcpy( sFileDef + strlen( sFileDef ), ".log" );
   }
   else
   {
      sFileDef = ( char * ) hb_xgrab( 11 );
      strcpy( sFileDef, "client.log" );
   }

   handle = hb_fsOpen( ( sFile ) ? sFile : ( const char * ) sFileDef, FO_WRITE | FO_CREAT );
   if( handle != FS_ERROR )
   {
      hb_fsSeek( handle, 0, SEEK_END );
      if( n > 0 )
         hb_fsWrite( handle, s, n < ( int ) strlen( s ) ? ( HB_USHORT ) n : ( HB_USHORT ) strlen( s ) );
      else
      {
         char    message[ 1024 ];
         va_list ap;

         va_start( ap, s );
         hb_vsnprintf( message, sizeof( message ), s, ap );
         va_end( ap );
         hb_fsWrite( handle, message, ( HB_USHORT ) strlen( message ) );
      }
#if defined( HB_OS_UNIX ) && ! defined( HB_EOL_CRLF )
      hb_fsWrite( handle, "\n", 1 );
#else
      hb_fsWrite( handle, "\r\n", 2 );
#endif
      hb_fsClose( handle );
   }

   hb_xfree( sFileDef );
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )
   if( sFileDefault )
      hb_xfree( sFileDefault );
#endif
}

#endif  /* LETO_CLIENTLOG */

#ifndef LETO_NO_THREAD

static PHB_ITEM leto_cloneError( PHB_ITEM pSourceError )
{
   PHB_ITEM pDestError = hb_errNew();

   hb_errPutCargo( pDestError, hb_errGetCargo( pSourceError ) );
   hb_errPutDescription( pDestError, hb_errGetDescription( pSourceError ) );
   hb_errPutFileName( pDestError, hb_errGetFileName( pSourceError ) );
   hb_errPutFlags( pDestError, hb_errGetFlags( pSourceError ) );
   hb_errPutGenCode( pDestError, hb_errGetGenCode( pSourceError ) );
   hb_errPutOperation( pDestError, hb_errGetOperation( pSourceError ) );
   hb_errPutOsCode( pDestError, hb_errGetOsCode( pSourceError ) );
   hb_errPutSeverity( pDestError, hb_errGetSeverity( pSourceError ) );
   hb_errPutSubCode( pDestError, hb_errGetSubCode( pSourceError ) );
   hb_errPutSubSystem( pDestError, hb_errGetSubSystem( pSourceError ) );
   hb_errPutTries( pDestError, hb_errGetTries( pSourceError ) );

   return pDestError;
}

#if ! defined( __LETO_C_API__ ) && ! defined( LETO_NO_MT )

static HB_ERRCODE leto_BackupStart( HB_BOOL fClose, int iDelay, PHB_ITEM pMsgLines );

static void leto_BackupStop( HB_BOOL fOff )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();

   if( pConnection )
   pConnection->uiBackupActive = ( fOff ? 0 : 1 );
}

#endif

/* check for thread global s_pError; clone into local var to keep mutex lock short */
HB_ERRCODE delayedError( void )
{
   PHB_ITEM pError = NULL;
   HB_GC_LOCKE();
   if( s_pError )
   {
      pError = leto_cloneError( s_pError );
      hb_errRelease( s_pError );
      s_pError = NULL;
   }
   HB_GC_UNLOCKE();
   if( pError )
   {
      HB_ERRCODE errCode = 0;

#if ! defined( __LETO_C_API__ ) && ! defined( LETO_NO_MT )
      if( pError )
      {
         errCode = hb_errGetGenCode( pError );
         if( errCode == LETO_CLIENT_LOCKON || errCode == LETO_CLIENT_LOCKWAIT || errCode == LETO_CLIENT_LOCKOFF )
         {
            HB_ERRCODE errSubCode = hb_errGetSubCode( pError );
            PHB_ITEM   pMsgLines = NULL;

            if( errCode == LETO_CLIENT_LOCKON )
            {
               pMsgLines = hb_itemArrayNew( 1 );
               hb_arraySetC( pMsgLines, 1, hb_errGetOperation( pError ) );
            }
            hb_errRelease( pError );
            pError = NULL;

   #ifdef LETO_CLIENTLOG
            leto_clientlog( NULL, 0, "delayedError( %d ) for backup [%d]", errCode, errSubCode );
   #endif
            if( errCode == LETO_CLIENT_LOCKON )
            {
               int     iDelay = ( errSubCode * -1 ) / 10;
               HB_BOOL fClose = ( errSubCode % 10 == ( HB_ERRCODE ) -4 );

               errCode = leto_BackupStart( fClose, iDelay, pMsgLines );
               /* pMsgLines free-ed in leto_BackupStart() */
            }
            else
            {
               leto_BackupStop( ( errCode == LETO_CLIENT_LOCKOFF ) );
               errCode = 0;
            }
            if( errCode )
            {
               hb_vmQuit();
               exit( 0 );
            }
         }
         else
            errCode = 0;
      }
#endif

      if( pError )
      {
         HB_USHORT uiAction;

         if( hb_errGetGenCode( pError ) == LETO_CLIENT_SHUTOFF )  /* shut-down by management */
         {
            hb_vmQuit();
            exit( 0 );
         }
         uiAction = hb_errLaunch( pError );
         if( ! ( uiAction == E_RETRY || uiAction == E_DEFAULT ) )
            errCode = hb_errGetSubCode( pError );
         hb_errRelease( pError );
         if( uiAction == E_BREAK )
            hb_vmRequestQuit();
#ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "delayedError( %d )", uiAction );
#endif
      }
      return errCode;
   }
   else
      return 0;
}

#if ! defined( __LETO_C_API__ ) && ! defined( LETO_NO_MT )

extern PHB_ITEM leto_SaveWAEnv( LETOCONNECTION * pConnection, HB_BOOL fClose );
extern HB_ERRCODE leto_RestoreWAEnv( LETOCONNECTION * pConnection );

static void leto_BackupBox( int iTop, int iLeft, int iBottom, int iRight, HB_BOOL fWait, PHB_ITEM pMsgLines )
{
   char    szOldColor[ HB_CLRSTR_LEN ];
   HB_SIZE nPos = 1, nLen = pMsgLines ? hb_arrayLen( pMsgLines ) : 0;
   int     iWidth = iRight - iLeft - 1;
   int     iMsgLen;

   hb_gtGetColorStr( szOldColor );

   hb_gtSetColorStr( fWait ? "W+/G" : "W+/R" );
   hb_gtBoxD( iTop, iLeft, iBottom, iRight );
   hb_gtScroll( iTop + 1, iLeft + 1, iBottom - 1, iRight - 1, 0, 0 );
   hb_gtSetColorStr( fWait ? "B/G" : "G+/R" );
   while( nLen > 2 && nPos <= nLen - 2 )
   {
      iMsgLen = ( int ) hb_arrayGetCLen( pMsgLines, nPos );
      hb_gtWriteAt( ++iTop, iLeft + 1 + ( ( iWidth - iMsgLen ) / 2 ),
                    hb_arrayGetCPtr( pMsgLines, nPos ), iMsgLen );
      nPos++;
   }
   hb_gtSetColorStr( "B/G" );
   if( nPos < nLen && ! fWait )  /* different lines for GO/QUIT */
      nPos = nLen;
   if( nPos <= nLen )
   {
      const char * pEscPos = strstr( hb_arrayGetCPtr( pMsgLines, nPos ), "ESC" );

      iMsgLen = ( int ) hb_arrayGetCLen( pMsgLines, nPos );
      hb_gtWriteAt( --iBottom, iLeft + 1 + ( ( iWidth - iMsgLen ) / 2 ),
                    hb_arrayGetCPtr( pMsgLines, nPos ), iMsgLen );
      if( pEscPos )
         hb_gtSetPos( iBottom, iLeft + 2 + ( ( iWidth - iMsgLen ) / 2 ) +
                      pEscPos - hb_arrayGetCPtr( pMsgLines, nPos ) );
      else
         hb_gtSetPos( iBottom, iLeft + 1 + ( ( iWidth - iMsgLen ) / 2 ) );
   }

   hb_gtSetColorStr( szOldColor );
}

static HB_ERRCODE leto_InfoLocks( LETOCONNECTION * pConnection, char cRequest )
{
   HB_ERRCODE    errCode = HB_SUCCESS;
   char          szData[ 16 ];

   eprintf( szData, "%c;locks;%c;", LETOCMD_admin, cRequest );
   if( ! leto_SendRecv2( pConnection, szData, 10, 1021 ) )
      errCode = HB_FAILURE;

   return errCode;
}

static void leto_ReleaseWAEnv( PHB_ITEM pSavedLocks )
{
   HB_SIZE  nPos = 0;
   PHB_ITEM pSubArr;

   if( pSavedLocks )
   {
      while( ++nPos <= hb_arrayLen( pSavedLocks ) )
      {
         pSubArr = hb_arrayGetItemPtr( pSavedLocks, nPos );
         if( pSubArr && ( hb_arrayGetType( pSubArr, 5 ) & HB_IT_POINTER ) )
            hb_xfree( hb_arrayGetPtr( pSubArr, 5 ) );
      }
      hb_itemRelease( pSavedLocks );
   }
}

static HB_ERRCODE leto_BackupStart( HB_BOOL fClose, int iDelay, PHB_ITEM pMsgLines )
{
   LETOCONNECTION * pConnection = letoGetCurrConn();
   HB_ERRCODE       errCode = LETO_CLIENT_LOCKON;

   if( pConnection )
   {
      HB_SIZE  nSize;
      PHB_ITEM pSavedLocks = NULL;
      HB_BOOL  fContinueWork = HB_FALSE, fWaitForEsc = HB_FALSE;
      HB_U64   llLastAct = iDelay > 0 ? leto_MilliSec() : 0;
      char     szDriver[ HB_RDD_MAX_DRIVERNAME_LEN + 1 ];
      int      iYMiddle = ( ( hb_gtMaxRow() + 1 ) / 2 );
      int      iXMiddle = ( ( hb_gtMaxCol() + 1 ) / 2 );
      int      iWidth = 0, iHeight = 0;
      int      iTop, iLeft, iBottom, iRight;
      int      iEventMask = hb_setGetEventMask();
      int      iOldY, iOldX;
      int      iInkey;
      int      iArea;
      char *   pBuffer;
      const char *   ptrStart = ( pMsgLines && hb_arrayLen( pMsgLines ) ) ? hb_arrayGetCPtr( pMsgLines, 1 ) : NULL;
      const char *   ptrEnd;

      while( ptrStart && *ptrStart )
      {
         ptrEnd = strchr( ptrStart, ',' );
         if( ! ptrEnd )
            ptrEnd = ptrStart + HB_MIN( strlen( ptrStart ), 60 );
         iHeight++;
         iWidth = HB_MAX( iWidth, ptrEnd - ptrStart );
         hb_arraySize( pMsgLines, iHeight + 1 );
         hb_arraySetCL( pMsgLines, iHeight + 1, ptrStart, ptrEnd - ptrStart );
         if( *ptrEnd )
            ptrEnd++;
         ptrStart = ptrEnd;
      }
      if( pMsgLines && hb_arrayLen( pMsgLines ) > 1 )
      {
         hb_arrayDel( pMsgLines, 1 );
         hb_arraySize( pMsgLines, iHeight );
      }
      if( iHeight > 1 )
         iHeight--;
      iTop = iYMiddle - ( int ) ( iHeight / 2 ) - 1;
      iBottom = iYMiddle + ( int ) ( iHeight / 2 ) + 1;
      iLeft = iXMiddle - ( int ) ( iWidth / 2 ) - 1;
      iRight = iXMiddle + ( int ) ( iWidth / 2 ) + 1;

      hb_gtGetPos( &iOldY, &iOldX );
      hb_gtRectSize( iTop, iLeft, iBottom, iRight, &nSize );
      pBuffer = ( char * ) hb_xgrab( nSize + 1 );
      hb_gtSave( iTop, iLeft, iBottom, iRight, pBuffer );
      leto_BackupBox( iTop, iLeft, iBottom, iRight, ( iDelay > 0 ), pMsgLines );
      while( iDelay > 0 )
      {
         hb_releaseCPU();
         iInkey = hb_inkeyNext( iEventMask );
         if( iInkey != 0 )
            hb_inkey( HB_FALSE, 0, iEventMask );
         if( iInkey == K_ESC )
         {
            leto_InfoLocks( pConnection, 'X' );
            fContinueWork = HB_TRUE;
            break;
         }
         else
            hb_releaseCPU();
         delayedError();
         if( ( int ) ( leto_MilliDiff( llLastAct ) / 1000 ) >= iDelay )
            break;
         else if( pConnection->uiBackupActive > 0 )
            break;
      }
      if( fContinueWork )
      {
         hb_gtRest( iTop, iLeft, iBottom, iRight, pBuffer );
         hb_gtSetPos( iOldY, iOldX );
         hb_itemRelease( pMsgLines );
         hb_xfree( pBuffer );

         return 0;
      }
      else if( pConnection->uiBackupActive > 0 )
         fContinueWork = HB_TRUE;
      else if( iDelay > 0 )
         leto_BackupBox( iTop, iLeft, iBottom, iRight, HB_FALSE, pMsgLines );
      hb_itemRelease( pMsgLines );

      strcpy( szDriver, pConnection->szDriver );
      iArea = hb_rddGetCurrentWorkAreaNumber();
      if( ! fContinueWork )
      {
         if( ! iDelay )
         {
            fClose = HB_TRUE;
            pConnection->iDebugMode = 1;
         }
         pSavedLocks = leto_SaveWAEnv( pConnection, fClose );
         leto_InfoLocks( pConnection, 'T' );
         pConnection->uiBackupActive = 2;
         pConnection->iDebugMode = 0;
      }

      iInkey = 0;
      llLastAct = leto_MilliSec();
      while( pConnection->uiBackupActive > 1 )
      {
         hb_releaseCPU();
         /* avoid a shortly too late typed K_ESC to complain */
         if( leto_MilliDiff( llLastAct ) > 999 )
         {
            if( ! fWaitForEsc )
            {
                fWaitForEsc = HB_TRUE;
                hb_inkey( HB_FALSE, 0, iEventMask );
            }
            iInkey = hb_inkeyNext( iEventMask );
            if( iInkey != 0 )
               hb_inkey( HB_FALSE, 0, iEventMask );
         }
         else
            hb_releaseCPU();
         if( iInkey == K_ESC )
            break;
         hb_releaseCPU();
         delayedError();
      }

      if( pConnection->uiBackupActive < 2 )
      {
         if( iInkey == K_ESC )
         {
            hb_itemRelease( pSavedLocks );
            pSavedLocks = NULL;
         }
         else if( pSavedLocks )
         {
            if( leto_RestoreWAEnv( pConnection ) == HB_SUCCESS )
            {
               errCode = 0;
               pSavedLocks = NULL;  /* already released */
            }
         }
         else
            errCode = 0;

         leto_InfoLocks( pConnection, 'F' );
         /* wait before proceeding, that all have restored their WA env */
         while( ! errCode && pConnection->uiBackupActive )
         {
            /* removed inkey to exit, wait for: LETO_CLIENT_LOCKOFF */
            hb_releaseCPU();
            hb_releaseCPU();
            delayedError();
         }

         strcpy( pConnection->szDriver, szDriver );
         hb_rddSelectWorkAreaNumber( iArea );
      }

      leto_ReleaseWAEnv( pSavedLocks );
      hb_gtRest( iTop, iLeft, iBottom, iRight, pBuffer );
      hb_gtSetPos( iOldY, iOldX );
      hb_xfree( pBuffer );
   }

   return errCode;
}

#endif  /* ! __LETO_C_API__ */

#endif  /* ! LETO_NO_THREAD */

void leto_AddKeyToBuf( char * szData, const char * szKey, unsigned int uiKeyLen, unsigned long * pulLen )
{
   char * pData = szData + *pulLen;

   *pData++ = ( ( HB_BYTE ) uiKeyLen ) & 0xFF;
   memcpy( pData, szKey, uiKeyLen );
   pData += uiKeyLen;
   *pData = '\0';

   *pulLen = pData - szData;
}

/* search reversed as at least for transactions expected to be a lastly added one */
HB_BOOL leto_IsRecLocked( LETOTABLE * pTable, unsigned long ulRecNo )
{
   if( pTable->pLocksPos && pTable->ulLocksMax )
   {
      unsigned long ul = pTable->ulLocksMax - 1;

      do
      {
         if( pTable->pLocksPos[ ul ] == ulRecNo )
            return HB_TRUE;
      }
      while( ul-- );
   }
   return HB_FALSE;
}

int LetoGetConnectRes( void )
{
   LETOCONNECTION * pCurrentConn;

#if defined( LETO_CONNECTION_LOCKING ) && ! defined( LETO_POOL_TSD )
   /* the last try of this thread, before letoGetCurrConn() can connect it as the others are */
   if( ( ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn ) )->iConnectRes )
      return ( ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn ) )->iConnectRes;
#endif
   pCurrentConn = letoGetCurrConn();
   return pCurrentConn ? pCurrentConn->iConnectRes : 1;
}

int LetoGetError( void )
{
   LETOCONNECTION * pCurrentConn = letoGetCurrConn();

   if( pCurrentConn )
      return pCurrentConn->iError;
   else
      return -1;
}

const char * LetoGetServerVer( LETOCONNECTION * pConnection )
{
   return pConnection->szVersion;
}

static const char * LetoParseItemEnd( const char * ptr )
{
   while( *ptr )
   {
      if( *ptr == ';' )
         return ptr;
      ptr++;
   }

   return ptr;
}

static void leto_ipInit( void )
{
   if( s_iSessions )
      s_iSessions++;
   else
   {
#if ! defined( __LETO_C_API__ )
      hb_socketInit();
#else
   #if defined( HB_OS_WIN )
      WSADATA wsadata;
      WSAStartup( HB_MKUSHORT( 1, 1 ), &wsadata );
   #endif
#endif
      s_iSessions = 1;
   }
}

static void leto_ipCleanup( void )
{
   if( --s_iSessions == 0 )
   {
#if ! defined( __LETO_C_API__ )
      hb_socketCleanup();
#else
   #if defined( HB_OS_WIN )
      WSACleanup();
   #endif
#endif
   }
}

HB_SOCKET leto_ipConnect( const char * szHost, int iPort, int iTimeOut, LETOCONNECTION * pConnection )
{
   HB_SOCKET sd;
   char *    pszIpAddres;
   int       iErrorCode = 0;

   pszIpAddres = hb_socketResolveAddr( szHost, HB_SOCKET_AF_INET );
   if( pszIpAddres == NULL )
      {
            if( pConnection )
                  pConnection->iErrorCode = hb_socketGetError();

      return HB_NO_SOCKET;
      }

   sd = hb_socketOpen( HB_SOCKET_PF_INET, HB_SOCKET_PT_STREAM, 0 );

   if( sd != HB_NO_SOCKET )
   {
      HB_BOOL  fOk = HB_FALSE;
            void *   pSockAddr = NULL;
            unsigned uiLen = 0;

      if( hb_socketInetAddr( &pSockAddr, &uiLen, pszIpAddres, iPort ) )
      {
                  int iSize = 0;

         hb_socketSetKeepAlive( sd, HB_TRUE );

                  /* Set 64KB send and receive buffers */
         hb_socketGetSndBufSize( sd, &iSize );
         if( iSize < 0xFFFF )
            hb_socketSetSndBufSize( sd, 0xFFFF );

                  iSize = 0;
         hb_socketGetRcvBufSize( sd, &iSize );
         if( iSize < 0xFFFF )
                        hb_socketSetRcvBufSize( sd, 0xFFFF );

         if( hb_socketConnect( sd, pSockAddr, uiLen, iTimeOut ) == 0 )
         {
            fOk = HB_TRUE;
            hb_socketSetNoDelay( sd, HB_TRUE );

                        if( pConnection && ! pConnection->pAddrDNS &&
                              strcmp( pszIpAddres, szHost ) )
               pConnection->pAddrDNS = leto_strdup( szHost );
         }
      }

      if( ! fOk )
      {
         iErrorCode = hb_socketGetError();
                  hb_socketShutdown( sd, HB_SOCKET_SHUT_RDWR );
         hb_socketClose( sd );
         sd = HB_NO_SOCKET;
      }

      if( pSockAddr )
         hb_xfree( pSockAddr );
   }
   else
      iErrorCode = hb_socketGetError();

   hb_xfree( pszIpAddres );

   if( pConnection )
      pConnection->iErrorCode = iErrorCode;

   return sd;
}

/* hb_xinit(), hb_threadInit( hb_threadStateNew() ) */

void LetoInit( void )
{
#if defined( __LETO_C_API__ )
   #if defined( __LETO_C_API_HVM__ )
      hb_vmInit( HB_FALSE );
   #else
      hb_xinit();
   #endif
#endif

#ifdef LETO_POOL_TSD
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   pLetoPool->uiConnCount = 1;
   pLetoPool->letoConnPool = ( LETOCONNECTION * ) hb_xgrabz( sizeof( LETOCONNECTION ) );
#else
   s_letoConnPool = ( LETOCONNECTION * ) hb_xgrabz( sizeof( LETOCONNECTION ) * LETO_POOL_CAPACITY );
   s_uiConnCount = 1;
#if defined( LETO_CONNECTION_LOCKING )
   if( leto_EnvSwitch( "LETO_SHARED_POOL", HB_FALSE ) )
      s_fSharedPool = HB_TRUE;
#endif
#endif

   leto_ipInit();
#if defined( __LETO_C_API__ )
   s_pLetoSetGet = ( PLETOSETGET ) hb_xgrabz( sizeof( LETOSETGET ) );
   s_pLetoSetGet->Exclusive = HB_TRUE;
   s_pLetoSetGet->AutOpen = HB_TRUE;
   s_pLetoSetGet->Epoch = 1900;
   memcpy( s_pLetoSetGet->DateFormat, "mm/dd/yy", 8 );
   memcpy( s_pLetoSetGet->id, "EN", 2 );
#endif
}

/*  hb_stackDestroyTSD(), hb_stackRelease(), hb_threadExit(), hb_xexit() */

#ifdef LETO_POOL_TSD
void LetoExit( unsigned int uiFull )
{
   LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

   if( pLetoPool->letoConnPool )
   {
      LETOCONNECTION * pConnection;
      unsigned int     ui;

      for( ui = 0; ui < pLetoPool->uiConnCount; ui++ )
      {
         pConnection = pLetoPool->letoConnPool + ui;
         if( pConnection->pAddr )
            LetoConnectionClose( pConnection );
      }
      hb_xfree( pLetoPool->letoConnPool );
      pLetoPool->letoConnPool = NULL;
   }
   pLetoPool->uiConnCount = 0;

#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )
   if( s_szModName )
   {
      hb_xfree( s_szModName );
      s_szModName = NULL;
   }
#endif

   if( uiFull )
   {
#ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "LetoExit( full )" );
#endif
      leto_ipCleanup();
#if defined( __LETO_C_API__ )
   #if defined( __LETO_C_API_HVM__ )
      hb_vmQuit();
   #else
      hb_xexit();
   #endif
#endif
   }
}

#else  /* LETO_NO_MT */

void LetoExit( unsigned int uiFull )
{
   if( s_letoConnPool )
   {
      LETOCONNECTION * pConnection;
      unsigned int     i;

      for( i = 0; i < s_uiConnCount; i++ )
      {
         pConnection = s_letoConnPool + i;
         if( pConnection->pAddr )
            LetoConnectionClose( pConnection );
      }
      hb_xfree( s_letoConnPool );
      s_letoConnPool = NULL;
      s_pCurrentConn = NULL;
   }
   s_uiConnCount = 0;

#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )
   if( s_szModName )
   {
      hb_xfree( s_szModName );
      s_szModName = NULL;
   }
#endif

   if( uiFull )
   {
      leto_ipCleanup();
#ifdef LETO_NO_MT
      leto_BFExit();
#endif
#if defined( __LETO_C_API__ )
      if( s_pLetoSetGet )
         hb_xfree( s_pLetoSetGet );
   #if defined( __LETO_C_API_HVM__ )
      hb_vmQuit();
   #else
      hb_xexit();
   #endif
#endif
   }
}
#endif

#if defined( LETO_AUTH )
/* set by the first LETOF_BeginMutual(), see letoauthc.c */
const LETOAUTHAPI * leto_pAuthApi = NULL;
#endif
#if defined( LETO_TLS_OPTIONAL )
/* set by LETOF_TlsCA(), see letotlsc.c */
const LETOTLSAPI * leto_pTlsApi = NULL;
#endif

static long leto_ClientRead( LETOCONNECTION * connection, char * buffer, unsigned long size )
{
#if defined( LETO_AUTH )
   if( connection->pAuth )
      return leto_pAuthApi->read( ( LETOAUTH * ) connection->pAuth, buffer, size );
#endif
#if defined( LETO_TLS )
   if( connection->pTls )
      return leto_tlsRead( connection->pTls, buffer, size, NULL );
#endif
   return recv( connection->hSocket, buffer, size, 0 );
}

static long leto_ClientWrite( LETOCONNECTION * connection, const char * buffer, unsigned long size, int flags )
{
#if defined( LETO_AUTH )
   if( connection->pAuth )
      return leto_pAuthApi->write( ( LETOAUTH * ) connection->pAuth, buffer, size );
#endif
#if defined( LETO_TLS )
   if( connection->pTls )
      return leto_tlsWrite( connection->pTls, buffer, size );
#endif
   return send( connection->hSocket, buffer, size, flags );
}

/* Note: first answer from server is never compressed, no pConnection->zstream matters */
static void leto_RecvFirst( LETOCONNECTION * pConnection, const char * szPass )
{
   HB_SOCKET hSocket = pConnection->hSocket;
   long      lRet;
   char      szRet[ LETO_MSGSIZE_LEN + 1 ];
   char *    ptr = pConnection->szBuffer;
   HB_U32    ulMsgLen;
   int       iTimeOut;

   if( pConnection->iTimeOut <= 0 || pConnection->iTimeOut == LETO_DEFAULT_TIMEOUT )
      iTimeOut = LETO_INITIAL_TIMEOUT;
   else
      iTimeOut = HB_MAX( 100, pConnection->iTimeOut );
   iTimeOut = HB_MIN( LETO_DEFAULT_TIMEOUT, iTimeOut );

#if defined( LETO_AUTH )
   if( pConnection->pAuth )
   {
      leto_pAuthApi->deadline( ( LETOAUTH * ) pConnection->pAuth, iTimeOut );
      lRet = 0;
      while( lRet < LETO_MSGSIZE_LEN )
      {
         long count = leto_ClientRead( pConnection, szRet + lRet, LETO_MSGSIZE_LEN - lRet );
         if( count <= 0 )
            break;
         lRet += count;
      }
   }
   else
#endif
   #if defined( LETO_TLS )
   if( pConnection->pTls )
   {
      lRet = 0;
      while( lRet < LETO_MSGSIZE_LEN )
      {
         long count = leto_tlsRead( pConnection->pTls, szRet + lRet, LETO_MSGSIZE_LEN - lRet, NULL );
         if( count <= 0 )
            break;
         lRet += count;
      }
   }
   else
#endif
      lRet = hb_socketRecv( hSocket, szRet, LETO_MSGSIZE_LEN, 0, iTimeOut );

   if( lRet < LETO_MSGSIZE_LEN )
      pConnection->iConnectRes = LETO_ERR_RECV;
   else if( ( ulMsgLen = HB_GET_LE_UINT32( szRet ) ) < 1 )
      pConnection->iConnectRes = LETO_ERR_RECV;
   else if( ulMsgLen > pConnection->ulBufferLen )
      pConnection->iConnectRes = LETO_ERR_RECV;
   else
   {
      do
      {
#if defined( LETO_AUTH )
         if( pConnection->pAuth )
            lRet = leto_ClientRead( pConnection, ptr, ulMsgLen );
         else
#endif
         #if defined( LETO_TLS )
         if( pConnection->pTls )
            lRet = leto_tlsRead( pConnection->pTls, ptr, ulMsgLen, NULL );
         else
#endif
            lRet = hb_socketRecv( hSocket, ptr, ulMsgLen, 0, iTimeOut );
         if( lRet <= 0 )
         {
            pConnection->iConnectRes = LETO_ERR_RECV;
            break;
         }
         else
         {
            ptr += lRet;
            ulMsgLen -= lRet;
         }
      }
      while( ulMsgLen );

      *ptr = '\0';
   }
#if defined( LETO_AUTH )
   if( pConnection->pAuth )
      leto_pAuthApi->deadline( ( LETOAUTH * ) pConnection->pAuth, 0 );
#endif

   if( ! pConnection->iConnectRes )
   {
      ptr = strchr( pConnection->szBuffer, ';' );
      if( ptr )
      {
         HB_ULONG ulLen = ( HB_ULONG ) ( ptr - pConnection->szBuffer );

         if( ulLen < 24 )
         {
            memcpy( pConnection->szVersion, pConnection->szBuffer, ulLen );
            pConnection->szVersion[ ulLen ] = '\0';
            pConnection->fCryptTraf = ( *( ptr + 1 ) == 'Y' );
            ptr += 2;
            ulLen = strlen( ptr );
         }
         else
            ulLen = 0;

         if( ulLen )
         {
            char * szPassTmp = ( char * ) hb_xgrab( ulLen );

            leto_hexchar2byte( ptr, ulLen, szPassTmp );
            if( pConnection->pTls )
            {
               if( ! strstr( pConnection->szVersion, LETO_TLS_GREETING_SUFFIX ) )
               {
                  pConnection->iConnectRes = LETO_ERR_PROTO;
                  ulLen = 0;
               }
               else
                  ulLen /= 2;
            }
            else
               leto_decrypt( szPassTmp, ulLen / 2, szPassTmp, &ulLen, szPass ? szPass : LETO_PASSWORD, HB_TRUE );
            if( ulLen == LETO_DOPCODE_LEN )  /* we urgent need that for encryption of user password */
               memcpy( pConnection->cDopcode, szPassTmp, LETO_DOPCODE_LEN );
            else  /* LETO_PASSWORD different to server --> leto_decrypt() fail about padded bytes -> 0 */
               pConnection->iConnectRes = LETO_ERR_ACCESS;
            memset( szPassTmp, 0, ulLen );
            hb_xfree( szPassTmp );
         }
         else
            pConnection->iConnectRes = LETO_ERR_PROTO;

         ptr = pConnection->szVersion;
         while( *ptr && ! HB_ISDIGIT( *ptr ) )
            ptr++;
         if( *ptr )
            sscanf( ptr, "%u.%u", &pConnection->uiMajorVer, &pConnection->uiMinorVer );
      }
      else if( ( ptr = strchr( pConnection->szBuffer, ':' ) ) != NULL && ptr - pConnection->szBuffer == 4 )
      {
         ptr = pConnection->szBuffer + 1;
         if( ! strncmp( ptr, "LCK", 3 ) )
            pConnection->iConnectRes = LETO_ERR_LOCKED;
         else if( ! strncmp( ptr, "ERR:AUTH_ONLY", 13 ) )
            pConnection->iConnectRes = LETO_ERR_LOGIN;  /* the server accepts only auth:// */
         else if( ! strncmp( ptr, "ERR", 3 ) )
            pConnection->iConnectRes = LETO_ERR_MANY_CONN;
         else
            pConnection->iConnectRes = LETO_ERR_PROTO;
      }
      else
         pConnection->iConnectRes = LETO_ERR_PROTO;
   }
}

/* close a half-opened error socket and its pipe; no auxiliary thread is running */
static void leto_ErrSocketRelease( LETOCONNECTION * pConnection )
{
   if( pConnection->hSocketErr != HB_NO_SOCKET )
   {
      hb_socketShutdown( pConnection->hSocketErr, HB_SOCKET_SHUT_RDWR );
      hb_socketClose( pConnection->hSocketErr );
      pConnection->hSocketErr = HB_NO_SOCKET;
   }
#if ! defined( HB_OS_WIN )
   if( pConnection->hSockPipe[ 0 ] != FS_ERROR )
   {
      hb_fsClose( pConnection->hSockPipe[ 0 ] );
      pConnection->hSockPipe[ 0 ] = FS_ERROR;
   }
   if( pConnection->hSockPipe[ 1 ] != FS_ERROR )
   {
      hb_fsClose( pConnection->hSockPipe[ 1 ] );
      pConnection->hSockPipe[ 1 ] = FS_ERROR;
   }
#endif
}

/* will get a 4 bytes ACK or NIO; fRefused: the server closed the socket, so it does not use it */
static HB_BOOL leto_RecvSecond( LETOCONNECTION * pConnection, HB_BOOL * fRefused )
{
   long lRet;
   char sRet[ 5 ];

   /* '-' plus max. 4 digit error number or '++++' */
   lRet = hb_socketRecv( pConnection->hSocketErr, sRet, 4, 0, LETO_ERRSOCK_ACKWAIT );
   *fRefused = ( lRet == 0 );

   /* we may in future analyse error number ... */
   if( lRet < 4 || sRet[ 0 ] != '+' )
      return HB_FALSE;
#if defined( LETO_AUTH )
   else if( pConnection->pAuth )  /* the server proves that it is the one of the first socket */
   {
      unsigned char aGot[ LETO_AUTH_TAG ], aWant[ LETO_AUTH_TAG ];
      int           iGot = 0;

      while( iGot < LETO_AUTH_TAG &&
             ( lRet = hb_socketRecv( pConnection->hSocketErr, aGot + iGot, LETO_AUTH_TAG - iGot, 0, LETO_ERRSOCK_ACKWAIT ) ) > 0 )
         iGot += ( int ) lRet;
      return iGot == LETO_AUTH_TAG &&
             leto_pAuthApi->hello( ( LETOAUTH * ) pConnection->pAuth, pConnection->iServerPort, 1, aWant ) &&
             leto_pAuthApi->same( aGot, aWant, LETO_AUTH_TAG );
   }
#endif
   else
      return HB_TRUE;
}

#if defined( HB_OS_WIN )
#  define LETO_SOCK_GETERROR()       WSAGetLastError()
#  define LETO_SOCK_IS_EINTR( err )  ( ( err ) == WSAEINTR )
#  define LETO_SOCK_IS_EAGAIN( err ) ( ( err ) == WSAEAGAIN )
#else
#  define LETO_SOCK_GETERROR()       errno
#  define LETO_SOCK_IS_EINTR( err )  ( ( err ) == EINTR )
#  define LETO_SOCK_IS_EAGAIN( err ) ( ( err ) == EAGAIN )
#endif

static int leto_socketSelectRead( HB_SOCKET hSocket, HB_MAXINT lTimeOut )
{
   int    iChange;
   HB_U64 llMilliSec;

#if 1 && defined( HB_HAS_POLL )
   struct pollfd pPoll[ 1 ];

   pPoll[ 0 ].fd = hSocket;
   pPoll[ 0 ].events = POLLIN | POLLRDNORM;

   HB_SYMBOL_UNUSED( llMilliSec );

   do
   {
      iChange = poll( pPoll, 1, lTimeOut );
      if( iChange > 0 && pPoll[ 0 ].revents & ( POLLERR | POLLHUP | POLLNVAL ) )
      {
         iChange = -1;  /* socket closed or else serious .. */
         break;
      }
      else if( iChange < 0 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         break;
      }
      else if( iChange == 0 )
      {
         char c;

         /* timeout: same as the select() variant below, a late answer is still read */
         if( recv( hSocket, &c, 1, MSG_PEEK ) <= 0 )
            iChange = -1;
         else
            iChange = 1;
         break;
      }
      else
         break;
   }
   while( 1 );

#else
   fd_set readfds;
   struct timeval MicroWait;

   HB_SYMBOL_UNUSED( llMilliSec );

   do
   {
      if( lTimeOut > 0 )
      {
         MicroWait.tv_sec = ( long ) ( lTimeOut / 1000 );
         MicroWait.tv_usec = ( long ) ( ( lTimeOut % 1000 ) * 1000 );
      }

      FD_ZERO( &readfds );
      FD_SET( hSocket, &readfds );

      iChange = select( ( int ) hSocket + 1, &readfds, NULL, NULL, lTimeOut > 0 ? &MicroWait : NULL );
      if( iChange < 0 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         break;
      }
      else if( iChange == 0 )
      {
         char c;

         /* Timeout. Do not look at the socket error here: it is stale from an
            earlier call when select() just timed out. The blocking peek waits
            for the answer and fails only if the socket was closed. When the
            answer comes after the timeout (slow WAN/VPN link) report it as
            readable: a timeout here left the answer unread, and every later
            request then read the previous answer. */
         if( recv( hSocket, &c, 1, MSG_PEEK ) <= 0 )
            iChange = -1;
         else
            iChange = 1;
         break;
      }
      else
         break;
   }
   while( HB_TRUE );

#endif

   return iChange;
}

/*
 * -1 == timed out or socket err
 * -2 == received less bytes as 4 ( LETO_MSGSIZE_LEN )
 * -3 == invalid LETO_MSGSIZE_LEN
 * -4 == received less than expected
 */
static long leto_Recv( LETOCONNECTION * pConnection )
{
   HB_ULONG ulMsgLen, ulRead = 0;
   long     lRet;
#ifdef USE_LZ4
   HB_BOOL  fCompressed = HB_FALSE;
#endif
#ifdef __SOCKET_EAGAIN__
   HB_U64   llMilliSec;

   if( pConnection->iTimeOut > 0 )
      llMilliSec = leto_MilliSec();
   else
      llMilliSec = 0;
   pConnection->iTimeOut
#endif

#if defined( LETO_AUTH )
   if( ! pConnection->pAuth || ! leto_pAuthApi->pending( ( LETOAUTH * ) pConnection->pAuth ) )
#endif
#if defined( LETO_TLS )
   if( ! leto_tlsPending( pConnection->pTls ) )
#endif
   if( ( lRet = leto_socketSelectRead( pConnection->hSocket, pConnection->iTimeOut ) ) <= 0 )
      return lRet;

   do
   {
#ifndef USE_LZ4
      if( pConnection->zstream )
         lRet = hb_znetRead( pConnection->zstream, pConnection->hSocket, pConnection->szBuffer + ulRead, LETO_MSGSIZE_LEN - ulRead, -1 );
      else
#endif
      {
         lRet = leto_ClientRead( pConnection, pConnection->szBuffer + ulRead, LETO_MSGSIZE_LEN - ulRead );
         if( lRet < 0 )
         {
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               continue;
         }
      }
      if( lRet > 0 )
         ulRead += lRet;
#ifndef __SOCKET_EAGAIN__
      else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
         break;
#else
      else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) && ! LETO_SOCK_IS_EAGAIN( LETO_SOCK_GETERROR() ) )
         break;
      else if( llMilliSec != 0 && leto_MilliDiff( llMilliSec ) > pConnection->iTimeOut )
         break;
#endif
   }
   while( ulRead < LETO_MSGSIZE_LEN );

   if( ulRead < LETO_MSGSIZE_LEN )
      return -2;

   ulMsgLen = HB_GET_LE_UINT32( pConnection->szBuffer );
#ifdef USE_LZ4
   if( pConnection->zstream )
   {
      fCompressed = ( ulMsgLen & 0x80000000 );
      if( fCompressed )
         ulMsgLen &= 0x7FFFFFFF;
   }
#endif
   if( ! ulMsgLen || ulMsgLen > LETO_MAX_RECV_BLOCK )
      return -3;

   /* ensure space enough for possible blowfish decrypt in same buffer + termination char */
   if( ulMsgLen + 9 > pConnection->ulBufferLen )
   {
      pConnection->ulBufferLen = HB_MAX( ulMsgLen + 9, LETO_SENDRECV_BUFFSIZE );
      pConnection->szBuffer = ( char * ) hb_xrealloc( pConnection->szBuffer, pConnection->ulBufferLen + 1 );
   }

   ulRead = 0;
   do
   {
#ifndef USE_LZ4
      if( pConnection->zstream )
         lRet = hb_znetRead( pConnection->zstream, pConnection->hSocket, pConnection->szBuffer + ulRead, ulMsgLen - ulRead, -1 );
      else
#endif
      {
         lRet = leto_ClientRead( pConnection, pConnection->szBuffer + ulRead, ulMsgLen - ulRead );
         if( lRet < 0 )
         {
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               continue;
         }
      }

      if( lRet > 0 )
         ulRead += lRet;
#ifndef __SOCKET_EAGAIN__
      else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
         break;
#else
      else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) && ! LETO_SOCK_IS_EAGAIN( LETO_SOCK_GETERROR() ) )
         break;
      else if( llMilliSec != 0 && leto_MilliDiff( llMilliSec ) > pConnection->iTimeOut )
         break;
#endif
      else
      {
#if defined( LETO_AUTH )
         if( ! pConnection->pAuth || ! leto_pAuthApi->pending( ( LETOAUTH * ) pConnection->pAuth ) )
#endif
#if defined( LETO_TLS )
         if( ! leto_tlsPending( pConnection->pTls ) )
#endif
         if( leto_socketSelectRead( pConnection->hSocket, 1000 ) <= 0 )  // come on !, one ! tiny pause ...
            break;
      }
   }
   while( ulRead < ulMsgLen );

   *( pConnection->szBuffer + ulRead ) = '\0';

   if( ulRead != ulMsgLen )
      return -4;

#ifdef USE_LZ4
   if( fCompressed || pConnection->fZipCrypt )  /* means compressed and/or encrypted */
      ulRead = hb_lz4netDecrypt( ( PHB_LZ4NET ) pConnection->zstream, &pConnection->szBuffer, ulRead, &pConnection->ulBufferLen, fCompressed );
#endif

#ifdef LETO_CLIENTLOG
   leto_clientlog( NULL, 0, "read (%d):%s", ulRead, pConnection->szBuffer );
#endif

   return ( long ) ulRead;
}

/* non-blocking socket will not fail of EINTR  ?? */
/* http://stackoverflow.com/questions/14134440/eintr-and-non-blocking-calls */

/* MSG_MORE: a unix socket flag: data will *NOT* immediately send out, even not in NoDelay mode.
 * => no need to memcpy() data in a temp buffer to add data-length beforehand
 *    only use such buffer always for hb_znet connection
 * EXCEPTION for zipped traffic, here to do it 'old style' using receive buffer */

/* this are 4! variants in one: LZ4 or ZLib compression (hb_znet) --- with and without MSG_MORE flag */
#define LETO_ONESEND_MAX 2048
static long leto_Send( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen )
{
   HB_ULONG ulSent;
   long     lTmp;
   int      iFlags, iErr = 0;
#ifdef MSG_MORE
   char     szFrame[ LETO_MSGSIZE_LEN + LETO_ONESEND_MAX ];
   HB_ULONG ulFrameHeader = 0;
#endif
#ifndef USE_LZ4
   long     lLast = 1;
   int      iTimeOut = pConnection->iTimeOut;
#else
   HB_BOOL  fUseLZ4Buffer;
#endif

#if defined( MSG_NOSIGNAL )
   iFlags = MSG_NOSIGNAL;
#else
   iFlags = 0;
#endif

#ifndef USE_LZ4
   ulSent = LETO_MSGSIZE_LEN + ulLen + 9;
#else
   ulSent = LZ4_COMPRESSBOUND( ulLen ) + 32;
#endif
   pConnection->ulSendCount++;
   if( ulSent > pConnection->ulBufferLen )
   {
      pConnection->ulBufferLen = ulSent;
      pConnection->szBuffer = ( char * ) hb_xrealloc( pConnection->szBuffer, pConnection->ulBufferLen + 1 );
   }

#ifdef MSG_MORE
   #ifndef USE_LZ4
   if( pConnection->zstream )
   {
      HB_PUT_LE_UINT32( pConnection->szBuffer, ulLen );
      memcpy( pConnection->szBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
      ulLen += LETO_MSGSIZE_LEN;
      pConnection->szBuffer[ ulLen ] = '\0';
   }
   else
   #else
   fUseLZ4Buffer = hb_lz4netEncryptTest( ( PHB_LZ4NET ) pConnection->zstream, ulLen );
   if( ! fUseLZ4Buffer )
   #endif
   {
      if( ulLen <= LETO_ONESEND_MAX )
      {
         HB_PUT_LE_UINT32( szFrame, ulLen );
         memcpy( szFrame + LETO_MSGSIZE_LEN, szData, ulLen );
         szData = szFrame;
         ulFrameHeader = LETO_MSGSIZE_LEN;
         ulLen += ulFrameHeader;
      }
      else
      {
         char szMsgSize[ LETO_MSGSIZE_LEN ];

         ulSent = 0;
         HB_PUT_LE_UINT32( szMsgSize, ulLen );
         do
         {
            lTmp = leto_ClientWrite( pConnection, szMsgSize + ulSent, LETO_MSGSIZE_LEN - ulSent, iFlags | MSG_MORE );
            if( lTmp > 0 )
               ulSent += lTmp;
            else
            {
               iErr = LETO_SOCK_GETERROR();
               if( LETO_SOCK_IS_EINTR( iErr ) )
               {
                  iErr = 0;
                  continue;
               }
               else if( iErr )
                  return 0;
            }
         }
         while( ulSent < LETO_MSGSIZE_LEN );
      }
   }

#else  /* _!_ MSG_MORE */

   #ifdef USE_LZ4
   fUseLZ4Buffer = hb_lz4netEncryptTest( ( PHB_LZ4NET ) pConnection->zstream, ulLen );
   if( ! fUseLZ4Buffer )
   #endif
   {
      HB_PUT_LE_UINT32( pConnection->szBuffer, ulLen );
      memcpy( pConnection->szBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
      ulLen += LETO_MSGSIZE_LEN;
      pConnection->szBuffer[ ulLen ] = '\0';
   }
#endif  /* ! MSG_MORE */

#ifdef USE_LZ4
   if( fUseLZ4Buffer )
      ulLen = hb_lz4netEncrypt( ( PHB_LZ4NET ) pConnection->zstream, &pConnection->szBuffer, ulLen, &pConnection->ulBufferLen, szData );
#endif

   /* data length send/ processed, now main data */
   ulSent = 0;
   do
   {
#ifndef USE_LZ4
      if( pConnection->zstream )
      {
         lLast = 1;  /* lLast == 1 as start value -- EXTREME important else no send */
         lTmp = hb_znetWrite( pConnection->zstream, pConnection->hSocket, pConnection->szBuffer + ulSent, ulLen - ulSent, -1, &lLast );
      }
      else
#endif
#ifdef MSG_MORE
   #ifdef USE_LZ4
         if( fUseLZ4Buffer )
            lTmp = leto_ClientWrite( pConnection, pConnection->szBuffer + ulSent, ulLen - ulSent, iFlags );
         else
   #endif
            lTmp = leto_ClientWrite( pConnection, szData + ulSent, ulLen - ulSent, iFlags );
#else  /* _!_ MSG_MORE */
         lTmp = leto_ClientWrite( pConnection, pConnection->szBuffer + ulSent, ulLen - ulSent, iFlags );
#endif

      /* ToDo -- add a timer here for the former iTimeCount and break after that */
      if( lTmp > 0 )
         ulSent += lTmp;
#ifdef MSG_MORE
      else if( lTmp == 0 && ulFrameHeader )
         break;
#endif
      else
      {
#ifndef USE_LZ4
         if( pConnection->zstream )
            iErr = hb_socketGetError();
         else
            iErr = LETO_SOCK_GETERROR();
#else
         iErr = LETO_SOCK_GETERROR();
#endif
         if( LETO_SOCK_IS_EINTR( iErr ) )
         {
            iErr = 0;
            continue;
         }
#ifndef USE_LZ4
         else if( iErr || hb_vmRequestQuery() != 0 || lLast <= 0 )
            break;
#else
         else if( iErr )
            break;
#endif
      }
   }
   while( ulSent < ulLen );

#ifndef USE_LZ4
   if( pConnection->zstream && lLast > 0 && ! iErr )
   {
   #if defined( __HARBOUR30__ )  /* 26.08.2015 new param --> hb_sockexFlush() */
      if( ( lTmp = hb_znetFlush( pConnection->zstream, pConnection->hSocket, iTimeOut ) ) != 0 )
   #else
      if( ( lTmp = hb_znetFlush( pConnection->zstream, pConnection->hSocket, iTimeOut, HB_FALSE ) ) != 0 )
   #endif
      {
   #ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "ERROR leto_Send() not flushed: %ld", lTmp );
   #endif
         iErr = hb_socketGetError();
      }
   }
#endif

   if( iErr || ulSent < ulLen )
   {
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )  /* new function since 2015/08/17 */
      if( iErr )
         hb_socketSetError( iErr );
#endif
      ulSent = 0;
   }
#ifdef MSG_MORE
   else
      ulSent -= ulFrameHeader;
#endif
   return ( long ) ulSent;
}

/* read the answers of sent order changes; returns HB_FALSE for a connection error */
static HB_BOOL leto_DeferRecv( LETOCONNECTION * pConnection )
{
   while( pConnection->uiDeferUnread )
   {
      if( leto_Recv( pConnection ) <= 0 )
         return HB_FALSE;
      pConnection->uiDeferUnread--;
      if( *pConnection->szBuffer == '-' )
         pConnection->fDeferFailed = HB_TRUE;
   }
   return HB_TRUE;
}

/* send one order change as own message. With encryption both directions share one initialization vector,
 * so there the answer must be read before anything else is sent. */
static HB_BOOL leto_DeferSingle( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen )
{
   if( ! leto_Send( pConnection, szData, ulLen ) )
      return HB_FALSE;
   pConnection->uiDeferUnread++;
   return ! pConnection->fZipCrypt || leto_DeferRecv( pConnection );
}

/* send complete messages, each already with its length, over a connection without compression/ encryption */
static HB_BOOL leto_SendPlain( LETOCONNECTION * pConnection, const char * szFrames, HB_ULONG ulLen )
{
   HB_ULONG ulSent = 0;
   long     lTmp;
   int      iErr;
#if defined( MSG_NOSIGNAL )
   int      iFlags = MSG_NOSIGNAL;
#else
   int      iFlags = 0;
#endif

   while( ulSent < ulLen )
   {
      lTmp = leto_ClientWrite( pConnection, szFrames + ulSent, ulLen - ulSent, iFlags );
      if( lTmp > 0 )
         ulSent += lTmp;
      else
      {
         iErr = LETO_SOCK_GETERROR();
         if( lTmp == 0 || ! LETO_SOCK_IS_EINTR( iErr ) )
         {
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )  /* new function since 2015/08/17 */
            if( iErr )
               hb_socketSetError( iErr );
#endif
            return HB_FALSE;
         }
      }
   }
   return HB_TRUE;
}

/* add a message with its length to several to send at once */
static HB_ULONG leto_DeferAdd( char * szFrames, HB_ULONG ulPos, const char * szData, unsigned long ulLen )
{
   HB_PUT_LE_UINT32( szFrames + ulPos, ulLen );
   memcpy( szFrames + ulPos + LETO_MSGSIZE_LEN, szData, ulLen );
   return ulPos + LETO_MSGSIZE_LEN + ulLen;
}

/* send the noted order [list] changes together with the request szData; their answers are read by leto_DeferRecv().
 * On a connection without compression/ encryption all go in one send(), so mostly in one network packet. */
static long leto_DeferSend( LETOCONNECTION * pConnection, const char * szRequest, unsigned long ulRequest )
{
   HB_USHORT ui;
   HB_BOOL   fOneSend = ! pConnection->zstream;
   HB_ULONG  ulPos = 0;
   char      szFrames[ LETO_DEFER_MAX * 2 * ( LETO_MSGSIZE_LEN + 42 + LETO_MAX_TAGNAME ) + LETO_ONESEND_MAX ];

   for( ui = 0; ui < pConnection->uiDefer; ui++ )
   {
      char          szData[ 42 + LETO_MAX_TAGNAME ];
      unsigned long ulLen;

      if( pConnection->aDefer[ ui ].fClear )
      {
         ulLen = eprintf( szData, "%c;%lu;04;", LETOCMD_ord, pConnection->aDefer[ ui ].hTable );
         if( fOneSend )
         {
            ulPos = leto_DeferAdd( szFrames, ulPos, szData, ulLen );
            pConnection->uiDeferUnread++;
         }
         else if( ! leto_DeferSingle( pConnection, szData, ulLen ) )
            return 0;
      }
      if( pConnection->aDefer[ ui ].fOrder )
      {
         ulLen = eprintf( szData, "%c;%lu;11;%s;0;", LETOCMD_ord, pConnection->aDefer[ ui ].hTable,
                          pConnection->aDefer[ ui ].szTag );
         if( fOneSend )
         {
            ulPos = leto_DeferAdd( szFrames, ulPos, szData, ulLen );
            pConnection->uiDeferUnread++;
         }
         else if( ! leto_DeferSingle( pConnection, szData, ulLen ) )
            return 0;
      }
   }
   pConnection->uiDefer = 0;

   if( fOneSend )
   {
      HB_BOOL fAll = ulRequest <= LETO_ONESEND_MAX - LETO_MSGSIZE_LEN;

      if( fAll )
         ulPos = leto_DeferAdd( szFrames, ulPos, szRequest, ulRequest );
      if( ! leto_SendPlain( pConnection, szFrames, ulPos ) )
         return 0;
      if( fAll )
      {
         pConnection->ulSendCount++;
         return ( long ) ulRequest;
      }
   }

   return leto_Send( pConnection, szRequest, ulRequest );
}

/* SET DELETED and SET EXACT belong to a thread, but the server has one of each for the connection.
   Requests to move in a table carry SET DELETED; before one which doesn't and depends on it, tell the
   server if it changed. SET EXACT matters only for expressions evaluated at the server. */
static void leto_SyncSets( LETOCONNECTION * pConnection, const char * szData )
{
   int iDeleted = hb_setGetDeleted() ? 1 : 0;

   if( *szData == LETOCMD_set )
      return;
#if ! defined( __LETO_C_API__ )
   if( ! pConnection->fServerExpr )
      pConnection->fServerExpr = ( *szData == LETOCMD_filt || *szData == LETOCMD_locate || *szData == LETOCMD_dbeval ||
                                   *szData == LETOCMD_rela || *szData == LETOCMD_creat_i || *szData == LETOCMD_trans ||
                                   *szData == LETOCMD_group || *szData == LETOCMD_sum );
   if( pConnection->fServerExpr && pConnection->fExact != ( hb_setGetExact() ? HB_TRUE : HB_FALSE ) )
      LetoSet( pConnection, 1000 + HB_SET_EXACT, hb_setGetExact() ? "T" : "F" );
#endif
   if( iDeleted == pConnection->iDeleted )
      return;
   switch( *szData )
   {
      case LETOCMD_creat_i:
      case LETOCMD_udf_fun:
      case LETOCMD_udf_rel:
      case LETOCMD_udf_dbf:
      case LETOCMD_dboi:
      case LETOCMD_ord:
      case LETOCMD_filt:
      case LETOCMD_locate:
      case LETOCMD_dbeval:
      case LETOCMD_rela:
         LetoSet( pConnection, 1000 + HB_SET_DELETED, iDeleted ? "T" : "F" );
         break;
      default:  /* maybe it carries the setting */
         pConnection->iDeleted = -1;
   }
}

/* Data changed by any connection of this program.
   Each thread has its own connection. An answer that came ahead ( bottom record,
   index bag ) must not hide what another thread of the program wrote meanwhile:
   the threads can know the order, e.g. by a mutex. So all requests of a
   connection count from the first one on that is not known to only read. They
   count when done: a request that is answered ahead was sent before that, or
   sees the change. A program that only reads counts nothing. */
static HB_COUNTER s_nChanges = 0;

/* the own ones need no check: any own request ends an answer that came ahead */
static HB_COUNTER leto_ChangesOfOthers( LETOCONNECTION * pConnection )
{
   return HB_ATOM_GET( &s_nChanges ) - pConnection->nChangesOwn;
}

static void leto_ChangeBegin( LETOCONNECTION * pConnection, char cCommand )
{
   pConnection->nChangesSeen = leto_ChangesOfOthers( pConnection );
   if( pConnection->fWriter )
      return;
   switch( cCommand )
   {
      case LETOCMD_close:
      case LETOCMD_closall:
      case LETOCMD_dbi:
      case LETOCMD_dboi:
      case LETOCMD_exists:
      case LETOCMD_filt:
      case LETOCMD_goto:
      case LETOCMD_group:
      case LETOCMD_intro:
      case LETOCMD_islock:
      case LETOCMD_locate:
      case LETOCMD_lock:
      case LETOCMD_mgmt:
      case LETOCMD_mutex:
      case LETOCMD_open:
      case LETOCMD_open_i:
      case LETOCMD_ord:
      case LETOCMD_ping:
      case LETOCMD_quit:
      case LETOCMD_rcou:
      case LETOCMD_rddinfo:
      case LETOCMD_rela:
      case LETOCMD_scop:
      case LETOCMD_seek:
      case LETOCMD_set:
      case LETOCMD_skip:
      case LETOCMD_sum:
      case LETOCMD_unlock:
      case LETOCMD_var:
      case LETOCMD_zip:
         break;
      default:
         pConnection->fWriter = HB_TRUE;
   }
}

/* Records read ahead for SKIP and GOTO must not hide what this program has written
   to the same table through another alias, also in another thread. So each write
   counts for its table, and a skip buffer is used only if nothing was counted since.
   A counter belongs to the plain file name: two tables may share one, then a buffer is
   read once more than needed. The last one is for requests that can write any table. */
#define LETO_CHANGE_SLOTS  256
static HB_COUNTER s_nTableChanges[ LETO_CHANGE_SLOTS + 1 ];

static HB_USHORT leto_TableChangeSlot( const char * szFile )
{
   const char * ptr;
   HB_UINT      uiHash = 5381;

   for( ptr = szFile; *ptr; ptr++ )
   {
      if( *ptr == '/' || *ptr == '\\' || *ptr == ':' )
         szFile = ptr + 1;
   }
   for( ptr = szFile; *ptr && ( *ptr != '.' || ptr == szFile ); ptr++ )
      uiHash = uiHash * 33 + ( HB_UINT ) HB_TOLOWER( ( HB_UCHAR ) *ptr );

   return ( HB_USHORT ) ( uiHash % LETO_CHANGE_SLOTS );
}

static HB_COUNTER leto_TableChanges( LETOTABLE * pTable )
{
   return HB_ATOM_GET( &s_nTableChanges[ pTable->uiChange ] ) +
          HB_ATOM_GET( &s_nTableChanges[ LETO_CHANGE_SLOTS ] );
}

/* the own skip buffer is kept up to date by the caller */
static void leto_TableChanged( LETOTABLE * pTable )
{
   HB_ATOM_INC( &s_nTableChanges[ pTable->uiChange ] );
   pTable->nBufChanges++;
}

/* A write may be sent without waiting for the server. Another thread can have read ahead
   before the server had it: such a buffer ends with the unlock. */
static void leto_TableReleased( LETOTABLE * pTable )
{
   if( pTable->fWritten )
   {
      pTable->fWritten = HB_FALSE;
      leto_TableChanged( pTable );
   }
}

static void leto_ChangeEnd( LETOCONNECTION * pConnection, char cCommand )
{
   if( pConnection->fWriter )
   {
      HB_ATOM_INC( &s_nChanges );
      pConnection->nChangesOwn++;
   }
   switch( cCommand )
   {
      case LETOCMD_dbeval:
      case LETOCMD_sql:
      case LETOCMD_ta:
      case LETOCMD_trans:
      case LETOCMD_udf_dbf:
      case LETOCMD_udf_fun:
         HB_ATOM_INC( &s_nTableChanges[ LETO_CHANGE_SLOTS ] );
   }
}

/* May an answer that came ahead of its question still be used? llTime is when it came.
   The refresh time of the skip buffer is the limit, but at most LETO_AHEAD_MAX ms: it
   is for the calls that directly follow an USE, a longer time saves no more requests. */
#define LETO_AHEAD_MAX  100
static HB_BOOL leto_AheadFresh( LETOCONNECTION * pConnection, HB_U64 llTime, int iRefresh )
{
   if( iRefresh < 0 || leto_ChangesOfOthers( pConnection ) != pConnection->nChangesSeen )
      return HB_FALSE;
   if( iRefresh == 0 || iRefresh > LETO_AHEAD_MAX )
      iRefresh = LETO_AHEAD_MAX;
   return ( int ) leto_MilliDiff( llTime ) < iRefresh;
}

/* splitted send and receive -- this func calls both after another */
long leto_DataSendRecv( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen )
{
   long    lRecv;
   char    cCommand = *szData;  /* the answer may overwrite it */
#ifndef LETO_NO_THREAD
   int     iDelayed;
#endif

      /* Do not send requests through an invalid connection */
      if( pConnection->hSocket == HB_NO_SOCKET ||
            pConnection->fMustResync )
      {
            pConnection->fMustResync = HB_TRUE;
            pConnection->iError = 1000;
            return 0;
      }

   if( ! ulLen )
      ulLen = strlen( szData );

   if( pConnection->pUseAnswer && ! leto_UseRelease( pConnection ) )
      return 0;
   leto_SyncSets( pConnection, szData );
   leto_ChangeBegin( pConnection, *szData );

   if( pConnection->uiDefer )
      lRecv = leto_DeferSend( pConnection, szData, ulLen );
   else
      lRecv = leto_Send( pConnection, szData, ulLen );
#ifndef LETO_NO_THREAD
#if defined( LETO_CONNECTION_LOCKING )
   /* Read the reply before releasing the slot; dispatch errors afterward. */
   iDelayed = leto_mtxConnectionScoped() ? 0 : delayedError();
#else
   iDelayed = delayedError();
#endif
   pConnection->iError = 0;
   if( ! lRecv )
#else
   pConnection->iError = 0;
   if( ! lRecv )
#endif
   {
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )  /* new function since 2015/08/17 */
      hb_socketSetError( LETO_SOCK_GETERROR() );
#endif
      pConnection->fMustResync = HB_TRUE;
      pConnection->iError = 1000;
   }

   if( lRecv > 0 )  /* only receive in case of no above send errors */
   {
      if( ! pConnection->fMustResync && leto_DeferRecv( pConnection ) )
         lRecv = leto_Recv( pConnection );
      else
         lRecv = 0;

      if( lRecv <= 0 )
      {
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )  /* new function since 2015/08/17 */
         hb_socketSetError( LETO_SOCK_GETERROR() );
#endif
#ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "leto_DataSendRecv() read error %ld sockerr %d", lRecv, ( int ) LETO_SOCK_GETERROR() );
#endif
         lRecv = 0;
         pConnection->fMustResync = HB_TRUE;
         pConnection->iError = 1000;
      }
      if( lRecv > 0 && pConnection->fDeferFailed )  /* the request was done with a wrong order */
      {
         pConnection->fDeferFailed = HB_FALSE;
         lRecv = 0;
         pConnection->iError = 1021;
      }
   }
#ifdef LETO_CLIENTLOG
   else
      leto_clientlog( NULL, 0, "leto_DataSendRecv() write error %ld", lRecv );
#endif
   leto_ChangeEnd( pConnection, cCommand );
#ifndef LETO_NO_THREAD
   if( iDelayed && ! pConnection->iError )  /* the reply is read, else the next request would get it */
   {
      pConnection->iError = iDelayed;
      lRecv = 0;
   }
#endif

   return lRecv;
}

/* if no second socket for asynchronous error is available send it the over first socket, wait for response */
unsigned long leto_SendRecv2( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen, int iErr )
{
   unsigned long ulRet;

      /* Do not send requests through an invalid connection */
      if( pConnection->hSocket == HB_NO_SOCKET ||
            pConnection->fMustResync )
      {
            pConnection->fMustResync = HB_TRUE;
            pConnection->iError = 1000;
            return 0;
      }

   if( ! ulLen )
      ulLen = strlen( szData );

   if( pConnection->pUseAnswer && ! leto_UseRelease( pConnection ) )
      return 0;

   if( pConnection->hSocketErr != HB_NO_SOCKET )
   {
      leto_SyncSets( pConnection, szData );
      leto_ChangeBegin( pConnection, *szData );
      if( pConnection->uiDefer )
         ulRet = leto_DeferSend( pConnection, szData, ulLen );
      else
         ulRet = leto_Send( pConnection, szData, ulLen );
      leto_ChangeEnd( pConnection, *szData );

#ifndef LETO_NO_THREAD
      /* also check for deleayed error */
      pConnection->iError = delayedError();
      if( pConnection->iError )
         ulRet = 0;
      else if( ! ulRet )
#else
      pConnection->iError = 0;
      if( ! ulRet )
#endif
      {
         pConnection->fMustResync = HB_TRUE;
         pConnection->iError = 1000;
      }
   }
   else
   {
      ulRet = leto_DataSendRecv( pConnection, szData, ulLen );

      if( ulRet && *( pConnection->szBuffer ) == '-' && iErr )
      {
         pConnection->iError = iErr;
         ulRet = 0;
      }
   }

   return ulRet;
}

static _HB_INLINE_ unsigned long leto_SendRecv( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen, int iErr )
{
   unsigned long ulRet;

   ulRet = leto_DataSendRecv( pConnection, szData, ulLen );
   if( ulRet && iErr && *( pConnection->szBuffer ) == '-' )
   {
      pConnection->iError = iErr;
      ulRet = 0;
   }

   return ulRet;
}

HB_ERRCODE LetoSet( LETOCONNECTION * pConnection, int iCommand, const char * szCommand )
{
   char          szData[ 32 + HB_RDD_MAX_DRIVERNAME_LEN ];
   unsigned long ulLen;

   ulLen = eprintf( szData, "%c;%d;%s;", LETOCMD_set, iCommand, szCommand );
   if( iCommand == 1000 + HB_SET_PATH || iCommand == 1000 + HB_SET_DEFAULT )
   {
      if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) )
         return HB_FAILURE;
   }
   else if( ! leto_SendRecv2( pConnection, szData, ulLen, 0 ) )
      return HB_FAILURE;
   if( iCommand == 1000 + HB_SET_DELETED )
      pConnection->iDeleted = ( *szCommand == 'T' ) ? 1 : 0;
   else if( iCommand == 1000 + HB_SET_EXACT )
      pConnection->fExact = ( *szCommand == 'T' );
   else if( iCommand == 1000 + HB_SET_AUTOPEN )
      pConnection->fAutOpen = ( *szCommand == 'T' );
   else if( iCommand == 1000 + HB_SET_AUTORDER )
      pConnection->iAutOrder = atoi( szCommand );

   return HB_SUCCESS;
}

#ifdef LETO_POOL_TSD
LETOCONNECTION * leto_ConnectionFind( const char * szAddr, int iPort )
{
   LETOPOOL *   pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );
   unsigned int ui;

   for( ui = 0; ui < pLetoPool->uiConnCount; ui++ )
   {
      if( pLetoPool->letoConnPool[ ui ].iPort == iPort )
      {
         if( ( pLetoPool->letoConnPool[ ui ].pAddr &&
               ! strcmp( pLetoPool->letoConnPool[ ui ].pAddr, szAddr ) ) ||
             ( pLetoPool->letoConnPool[ ui ].pAddrDNS &&
               ! strcmp( pLetoPool->letoConnPool[ ui ].pAddrDNS, szAddr ) ) )
         {
            pLetoPool->pCurrentConn = pLetoPool->letoConnPool + ui;
            return pLetoPool->pCurrentConn;
         }
      }
   }
   return NULL;
}

#else  /* LETO_NO_MT */

LETOCONNECTION * leto_ConnectionFind( const char * szAddr, int iPort )
{
   unsigned int i;

   for( i = 0; i < s_uiConnCount; i++ )
   {
      if( s_letoConnPool[ i ].iPort == iPort && leto_ConnectionMine( s_letoConnPool + i ) )
      {
         if( ( s_letoConnPool[ i ].pAddr &&
               ! strcmp( s_letoConnPool[ i ].pAddr, szAddr ) ) ||
             ( s_letoConnPool[ i ].pAddrDNS &&
               ! strcmp( s_letoConnPool[ i ].pAddrDNS, szAddr ) ) )
         {
#if defined( LETO_CONNECTION_LOCKING )
            leto_SetDefaultConn( s_letoConnPool + i );
            leto_SetThreadConn( s_letoConnPool + i );
#else
            s_pCurrentConn = s_letoConnPool + i;
#endif
            return s_letoConnPool + i;
         }
      }
   }
   return NULL;
}
#endif

static const char * leto_GetServerCdp( LETOCONNECTION * pConnection, const char * szCdp )
{
   PCDPSTRU pCdps = pConnection->pCdpTable;

   while( szCdp && pCdps )
   {
      if( ! strcmp( szCdp, pCdps->szClientCdp ) )
      {
         szCdp = pCdps->szServerCdp;
         break;
      }
      pCdps = pCdps->pNext;
   }
   return szCdp;
}

#if 0  /* do not remove -- for future use */
int leto_CheckServerVer( LETOCONNECTION * pConnection, HB_USHORT uiVer )
{
   return ( int ) ( pConnection->uiMajorVer * 100 + pConnection->uiMinorVer ) >= uiVer;
}
#endif

const char * leto_RemoveIpFromPath( const char * szPath )
{
   if( szPath && strlen( szPath ) >= 5 && szPath[ 0 ] == '/' && szPath[ 1 ] == '/' )
   {
      const char * ptr = strchr( szPath + 2, '/' );

      if( ptr &&  ptr - szPath <= 71 )  /* "//123.123.123.123:12345/" or //DNS63:12345/ */
         return ptr + 1;
   }

   return szPath;
}

/* remove drive letter and duplicated path separator at beginning */
void leto_BeautifyPath( char * szPath, const char cReplace )
{
   char *  ptr = szPath;
   int     iLen = strlen( ptr );

   if( *ptr && ptr[ 1 ] == ':' )  /* C:... */
   {
      memmove( szPath, ptr + 2, iLen - 1 );  /* including '\0' */
      iLen -= 2;
   }
   if( *ptr == '.' && ( ptr[ 1 ] == '/' || ptr[ 1 ] == '\\' ) )
   {
      memmove( szPath, ptr + 2, iLen - 1 );  /* including '\0' */
      iLen -= 2;
   }

   if( *ptr == '/' || *ptr == '\\' )
   {
      if( cReplace )
         *ptr = cReplace;
      iLen = strlen( ptr++ );

      while( *ptr == '/' || *ptr == '\\' )
      {
         memmove( ptr, ptr + 1, iLen-- );  /* including '\0' */
      }
   }

   if( cReplace )
   {
      while( iLen-- )
      {
         if( *ptr == '/' || *ptr == '\\' )
            *ptr = cReplace;
         ptr++;
      }
   }
}

/* LETO_LINE_* which the program does not want to use, for all its threads. Only
   LETOF_LineAllow() sets it: no address, environment or .ini can change it. */
static volatile int s_iLinesOff = 0;

HB_BOOL leto_LineAllowed( int iLine )
{
   return ( s_iLinesOff & iLine ) == 0;
}

void leto_LineAllow( int iLine, HB_BOOL fAllow )
{
   if( fAllow )
      s_iLinesOff &= ~iLine;
   else
      s_iLinesOff |= iLine;
}

#if defined( LETO_TLS )
/* Asked for by tls:// or tcp://, else as another connection of the program to this
   server, else as is the default. */
static int leto_LineSource( LETOCONNECTION * pNew, const char * szAddr, int iPort )
{
   unsigned int ui, uiCount = letoGetConnCount();

   for( ui = 0; ui < uiCount; ui++ )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( ui );

      if( pConnection != pNew && pConnection->iLine && pConnection->pAddr && pConnection->iPort == iPort &&
          ( ! strcmp( pConnection->pAddr, szAddr ) ||
            ( pConnection->pAddrDNS && ! strcmp( pConnection->pAddrDNS, szAddr ) ) ) )
         return pConnection->iLine;
   }
   return leto_tlsEnabled() ? LETO_LINE_TLS : LETO_LINE_TCP;
}

static HB_BOOL leto_LineIsTls( int iLine, const char * szAddr, int iPort )
{
   return ( iLine ? iLine : leto_LineSource( NULL, szAddr, iPort ) ) == LETO_LINE_TLS;
}
#endif

static HB_BOOL leto_getIpOfLine( const char * szSource, char * szAddr, int * piPort, char * szPath, int iLine )
{
   const char * ptrPort = szSource;
   const char * ptr = szSource;
   int          iLen = ptr ? strlen( ptr ) : 0;
   HB_BOOL      fWithPort = HB_TRUE, fWithIP = iLen >= 5 ? HB_TRUE : HB_FALSE;

   HB_SYMBOL_UNUSED( iLine );
   szAddr[ 0 ] = '\0';
   while( iLen >= 5 )  /* "//1.1.1.1/" len 10-18 or "//lh/" len 5-66 */
   {
      if( ptr[ 0 ] != '/' || ptr[ 1 ] != '/' )
      {
         fWithIP = HB_FALSE;
         break;
      }
      ptr += 2;
      if( ( ptrPort = strchr( ptr, ':' ) ) == NULL )  /* no port */
      {
         if( ( ptrPort = strchr( ptr, '/' ) ) == NULL )
         {
            fWithIP = HB_FALSE;
            break;
         }
         else if( ptrPort - ptr > 63 || ptrPort - ptr < 2 )
         {
            fWithIP = HB_FALSE;
            break;
         }
         fWithPort = HB_FALSE;
         if( ! *piPort )
            *piPort = LETO_DEFAULT_PORT;
      }
      else if( strchr( ptrPort, '/' ) == NULL )  /* no ... / */
      {
         fWithIP = HB_FALSE;
         break;
      }
      else if( ptrPort - ptr < 2 )  /* address or hostname min len */
      {
         fWithIP = HB_FALSE;
         break;
      }
      else
         *piPort = atoi( ptrPort + 1 );

      memcpy( szAddr, ptr, ptrPort - ptr );
      szAddr[ ptrPort - ptr ] = '\0';
      /* TLS verifies the name supplied by the caller. Keep DNS names
       * intact until leto_ipConnect resolves the socket address. */
      if( atoi( szAddr ) == 0
#if defined( LETO_TLS )
          && ! leto_LineIsTls( iLine, szAddr, fWithPort && *piPort ? *piPort : LETO_DEFAULT_PORT )
#endif
        )  /* hostname in the legacy transport */
      {
         LETOCONNECTION * pFoundConn = leto_ConnectionFind( szAddr, fWithPort && *piPort ? *piPort : LETO_DEFAULT_PORT );
         char * szIP;

         if( pFoundConn )
         {
            szIP = leto_strdup( pFoundConn->pAddr );
#ifdef LETO_CLIENTLOG
            leto_clientlog( NULL, 0, "DEBUG leto_getIpFromPath(%s) found IP:%s", szAddr, szIP );
#endif
         }
         else
         {
            szIP = hb_socketResolveAddr( szAddr, HB_SOCKET_AF_INET );
            if( szIP && strcmp( szIP, szAddr ) )
               pFoundConn = leto_ConnectionFind( szIP, fWithPort && *piPort ? *piPort : LETO_DEFAULT_PORT );
            if( pFoundConn && ! pFoundConn->pAddrDNS )
            {
               pFoundConn->pAddrDNS = leto_strdup( szAddr );
#ifdef LETO_CLIENTLOG
               leto_clientlog( NULL, 0, "DEBUG leto_getIpFromPath(%s) set IP:%s", szAddr, szIP );
#endif
            }
         }

         if( szIP )
         {
            if( atoi( szIP ) == 0 )
            {
               szAddr[ 0 ] = '\0';
               fWithIP = HB_FALSE;
               hb_xfree( szIP );
               break;
            }
            else
            {
               strcpy( szAddr, szIP );
               hb_xfree( szIP );
            }
         }
      }

      if( fWithPort )
      {
         ptrPort++;
         while( *ptrPort && *ptrPort >= '0' && *ptrPort <= '9' )
            ptrPort++;
      }
      ptrPort++;

      break;
   }

   /* ptrPort positioned after '//IP:port/' or at start of szSource */
   if( szPath && ptrPort )
   {
      if( *ptrPort )
         strcpy( szPath, ptrPort );
   }

   return fWithIP;
}

HB_BOOL leto_getIpFromPath( const char * szSource, char * szAddr, int * piPort, char * szPath )
{
   return leto_getIpOfLine( szSource, szAddr, piPort, szPath, 0 );
}

void leto_getFileFromPath( const char * szSource, char * szFile, HB_USHORT uLenMax )
{
   const char * ptrEnd = szSource + strlen( szSource ) - 1;
   const char * ptr = ptrEnd;
   HB_USHORT    uLen;

   while( ptr >= szSource && *ptr != '/' && *ptr != '\\' )
   {
      if( ptr > szSource )
         ptr--;
      else
         break;
   }
   if( *ptr == '/' || *ptr == '\\' )
      ptr++;
   uLen = ( HB_USHORT ) ( ptrEnd - ptr + 1 );
   if( uLen > uLenMax - 1 )
      uLen = uLenMax - 1;
   strncpy( szFile, ptr, uLen );
   szFile[ uLen ] = '\0';
}

static LETOCONNECTION * leto_ConnectionNew( const char * szAddr, int iPort, const char * szUser, const char * szPass,
                                            int iTimeOut, HB_BOOL fZombieCheck, void * pAuth, void * pLogin, int iLine );

static void leto_ConnectResult( int iConnectRes )
{
#if defined( LETO_CONNECTION_LOCKING ) && ! defined( LETO_POOL_TSD )
   ( ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn ) )->iConnectRes = iConnectRes;
#else
   HB_SYMBOL_UNUSED( iConnectRes );
#endif
}

/* "tcp://host:port/" and "tls://host:port/" tell how to connect, "//host:port/" leaves it open */
int leto_Connect( const char * szAddress, const char * szUser, const char * szPass, int iTimeOut, int iRefr, HB_BOOL fZombieCheck )
{
   LETOCONNECTION * pConnection;
   char szAddr[ 96 ];
   char szPath[ 96 ] = { 0 };
   int  iPort = 0;
   int  iRet = -1;
   int  iLine = 0;

   leto_ConnectResult( 0 );
   if( szAddress && ! hb_strnicmp( szAddress, "tcp://", 6 ) )
      iLine = LETO_LINE_TCP;
   else if( szAddress && ! hb_strnicmp( szAddress, "tls://", 6 ) )
      iLine = LETO_LINE_TLS;
   if( iLine )
      szAddress += 4;
#if ! defined( LETO_TLS )
   if( iLine == LETO_LINE_TLS )
   {
      leto_ConnectResult( LETO_ERR_TLS );
      return -1;
   }
#endif

   if( szAddress )
      leto_strncpy( szPath, szAddress, 95 );
   if( iLine && ! strchr( szPath + 2, '/' ) && strlen( szPath ) < 95 )
      strcat( szPath, "/" );

   if( szPath[ 0 ] != '/' )  /* add "//.../" */
   {
      memmove( szPath + 2, szPath, 94 );
      szPath[ 0 ] = '/';
      szPath[ 1 ] = '/';
      szPath[ HB_MIN( 94, strlen( szPath ) ) ] = '/';
   }

   if( leto_getIpOfLine( szPath, szAddr, &iPort, NULL, iLine ) &&
       ( ( ( pConnection = leto_ConnectionFind( szAddr, iPort ) ) != NULL ) ||
         ( ( pConnection = leto_ConnectionNew( szAddr, iPort, szUser, szPass, iTimeOut, fZombieCheck, NULL, NULL, iLine ) ) != NULL ) ) )
   {
      int iIs = pConnection->pAuth ? LETO_LINE_AUTH : pConnection->pTls ? LETO_LINE_TLS : LETO_LINE_TCP;

      /* never pretend that an existing connection is what was asked for */
      if( iLine && iIs != iLine )
      {
         leto_ConnectResult( LETO_ERR_LINE );
         return -1;
      }
      if( ! leto_LineAllowed( iIs ) )  /* made before it was switched off */
      {
         leto_ConnectResult( LETO_ERR_OFF );
         return -1;
      }
      if( iTimeOut > -2 )  /* -2 == not determined */
      {
         if( iTimeOut == 0 )
            iTimeOut = LETO_DEFAULT_TIMEOUT;
         pConnection->iTimeOut = iTimeOut;
      }
      if( iRefr > -2 )
         pConnection->iBufRefreshTime = HB_MAX( iRefr * 10, -1 );

      iRet = pConnection->iConnection;
   }

   return iRet;
}

#ifdef USE_LZ4
static _HB_INLINE_ void leto_lz4Uncompress( char * pDst, HB_SIZE * pnDst, const char * pSrc, HB_SIZE nSrc )
{
   /* basically we can verify decompression with: return length == *pnDst */
   if( LZ4_decompress_safe( pSrc, pDst, nSrc, *pnDst ) <= 0 )
      *pnDst = 0;
}

static _HB_INLINE_ void leto_lz4Compress( char * pDst, HB_SIZE * pnDst, const char * pSrc, HB_SIZE nLen, int iLevel )
{
   *pnDst = ( HB_SIZE ) LZ4_compress_fast( pSrc, pDst, nLen, *pnDst, iLevel );
}
#endif

const char * leto_DecryptText( LETOCONNECTION * pConnection, unsigned long * pulLen, char * ptr )
{
   HB_BOOL fCompressed;

   *pulLen = HB_GET_LE_UINT32( ( HB_BYTE * ) ptr );
   fCompressed = ( *pulLen & 0x80000000 );
   if( fCompressed )
      *pulLen &= 0x7FFFFFFF;
   ptr += 4;

   if( fCompressed )
   {
      HB_SIZE nDest;
      HB_SIZE nSize = HB_GET_LE_UINT32( ( HB_BYTE * ) ptr + *pulLen - 8 );

      *pulLen = HB_GET_LE_UINT32( ( HB_BYTE * ) ptr + *pulLen - 4 );
      if( *pulLen > pConnection->ulBufCryptLen )
      {
         if( ! pConnection->ulBufCryptLen )
            pConnection->pBufCrypt = ( char * ) hb_xgrab( *pulLen + 1 );
         else
            pConnection->pBufCrypt = ( char * ) hb_xrealloc( pConnection->pBufCrypt, *pulLen + 1 );
         pConnection->ulBufCryptLen = ( HB_ULONG ) *pulLen;
      }

      nDest = ( HB_SIZE ) *pulLen;
#ifdef USE_LZ4
      leto_lz4Uncompress( pConnection->pBufCrypt, &nDest, ( const char * ) ptr, nSize );
#else
      hb_zlibUncompress( pConnection->pBufCrypt, &nDest, ( const char * ) ptr, nSize );
#endif
      *pulLen = ( unsigned long ) nDest;
      ptr = pConnection->pBufCrypt;
   }

   /* ptr[ *pulLen ] = '\0'; */
   return ptr;
}

HB_ULONG leto_CryptText( LETOCONNECTION * pConnection, const char * pData, HB_ULONG ulLen, HB_ULONG ulPrelead )
{
   HB_ULONG ulBufLen;
   HB_SIZE  nDest;
   HB_BOOL  fCompress;

#ifdef USE_LZ4
   fCompress = ( pConnection->iZipRecord < 1 && ulLen > LETO_LZ4_COMPRESS_MIN ) ? HB_TRUE : HB_FALSE;
   if( fCompress )
   {
      nDest = ( HB_SIZE ) LZ4_COMPRESSBOUND( ulLen );
      if( ! nDest )  /* too big > 0x7E000000 */
      {
         pConnection->iError = 1021;
         ulLen = 0;
         ulBufLen = 5 + ulPrelead;
      }
      else
         ulBufLen = nDest + 21 + ulPrelead;  /* encrypt +8, zip-lengths +8, length +4, termination + 1  */
   }
#else
   fCompress = ( pConnection->iZipRecord < 1 && ulLen > LETO_ZIP_MINLENGTH ) ? HB_TRUE : HB_FALSE;
   if( fCompress )
   {
      nDest = hb_zlibCompressBound( ulLen );
      ulBufLen = nDest + 21 + ulPrelead;  /* encrypt +8, zip-lengths +8, length +4, termination + 1  */
   }
#endif
   else
   {
      nDest = 0;
      ulBufLen = ulLen + 21 + ulPrelead;
   }

   if( ulBufLen > pConnection->ulBufCryptLen )
   {
      if( ! pConnection->ulBufCryptLen )
         pConnection->pBufCrypt = ( char * ) hb_xgrab( ulBufLen + 1 );
      else
         pConnection->pBufCrypt = ( char * ) hb_xrealloc( pConnection->pBufCrypt, ulBufLen + 1 );
      pConnection->ulBufCryptLen = ( HB_ULONG ) ulBufLen;
   }

   if( ulLen )
   {
      /* compress here, if not later done by compressed traffic */
      if( fCompress )
      {
#ifdef USE_LZ4
         leto_lz4Compress( ( char * ) pConnection->pBufCrypt + 4 + ulPrelead, &nDest, ( const char * ) pData, ulLen,
                          HB_ZLIB_COMPRESSION_SPEED );
#else
         hb_zlibCompress( ( char * ) pConnection->pBufCrypt + 4 + ulPrelead, &nDest, ( const char * ) pData, ulLen,
                          HB_ZLIB_COMPRESSION_SPEED );
#endif
         HB_PUT_LE_UINT32( pConnection->pBufCrypt + 4 + nDest + ulPrelead, nDest );
         HB_PUT_LE_UINT32( pConnection->pBufCrypt + 4 + nDest + 4 + ulPrelead, ulLen );
         ulLen = ( nDest + 8 );
         HB_PUT_LE_UINT32( pConnection->pBufCrypt + ulPrelead, ulLen | 0x80000000 );
      }
      else
      {
         memcpy( pConnection->pBufCrypt + 4 + ulPrelead, pData, ulLen );
         HB_PUT_LE_UINT32( pConnection->pBufCrypt + ulPrelead, ulLen );
      }
   }
   else  /* ulLen == 0 */
      memset( pConnection->pBufCrypt + ulPrelead, '\0', 4 );

   ulLen += 4;
   pConnection->pBufCrypt[ ulLen + ulPrelead ] = '\0';

   return ulLen;
}

static _HB_INLINE_ unsigned int leto_IsBinaryField( unsigned int uiType, unsigned int uiLen )
{
   return ( ( uiType == HB_FT_MEMO || uiType == HB_FT_BLOB ||
              uiType == HB_FT_IMAGE || uiType == HB_FT_OLE ) && uiLen != 10 ) ||
          ( uiType == HB_FT_DATE && uiLen != 8 ) ||
          uiType == HB_FT_TIME ||
          uiType == HB_FT_DATETIME ||
          uiType == HB_FT_TIMESTAMP ||
          uiType == HB_FT_MODTIME ||
          uiType == HB_FT_ANY ||
          uiType == HB_FT_INTEGER ||
          uiType == HB_FT_ROWVER ||
          uiType == HB_FT_AUTOINC ||
          uiType == HB_FT_DOUBLE ||
          uiType == HB_FT_CURDOUBLE ||
          uiType == HB_FT_VARLENGTH ||
          uiType == HB_FT_CURRENCY;
}

/* blanks all fields content to ' ', then only binary fields to '\0' */
static void leto_SetBlankRecord( LETOTABLE * pTable )
{
   /* set all to white space, revert later for binary fields to '\0' */
   memset( pTable->pRecord, ' ', pTable->uiRecordLen );
   if( pTable->fHaveBinary )
   {
      LETOFIELD * pField = pTable->pFields;
      HB_USHORT   uiCount;

      for( uiCount = 0; uiCount < pTable->uiFieldExtent; uiCount++, pField++ )
      {
         if( pTable->pFieldIsBinary[ uiCount ] )
            memset( pTable->pRecord + pTable->pFieldOffset[ uiCount ], '\0', pField->uiLen );
#if 0  /* ToDo ? unicode support */
         else if( pField->uiFlags & HB_FF_UNICODE )
         {
            HB_USHORT uiLen = pField->uiLen;

            while( uiLen-- )
            {
               HB_PUT_LE_UINT16( pPtr, 0x0020 );
               pPtr += 2;
            }
         }
#endif
      }
   }
}

/* optimized: hb_setGetDeleted() change checked with LETO_SET() */
static _HB_INLINE_ HB_BOOL leto_HotBuffer( LETOTABLE * pTable )
{
#ifdef LETO_EXCL_HOTBUFFER
   return ( ! pTable->iBufRefreshTime || ! pTable->fShared ||
            ( int ) leto_MilliDiff( pTable->llCentiSec ) < pTable->iBufRefreshTime );
#else
   return ( ( int ) leto_MilliDiff( pTable->llCentiSec ) < pTable->iBufRefreshTime || pTable->iBufRefreshTime == 0 );
#endif
}

/* may the skip buffer be used: hot, and nothing written to the table by this program since */
static _HB_INLINE_ HB_BOOL leto_SkipBufValid( LETOTABLE * pTable )
{
   return pTable->ptrBuf && pTable->nBufChanges == leto_TableChanges( pTable ) && leto_HotBuffer( pTable );
}

static _HB_INLINE_ HB_BOOL leto_OutBuffer( LETOBUFFER * pLetoBuf, char * ptr )
{
   return ( ( unsigned long ) ( ptr - ( char * ) pLetoBuf->pBuffer ) ) >= pLetoBuf->ulBufDataLen - 1;
}

static _HB_INLINE_ void leto_setSkipBuf( LETOTABLE * pTable, const char * ptr, unsigned long ulDataLen )
{
   LETOBUFFER * pLetoBuf = &pTable->Buffer;

   if( ulDataLen > pLetoBuf->ulBufLen )
   {
      if( ! pLetoBuf->ulBufLen )
         pLetoBuf->pBuffer = ( HB_BYTE * ) hb_xgrab( ulDataLen );
      else
         pLetoBuf->pBuffer = ( HB_BYTE * ) hb_xrealloc( pLetoBuf->pBuffer, ulDataLen );
      pLetoBuf->ulBufLen = ulDataLen;
   }
   pLetoBuf->ulBufDataLen = ulDataLen;

   memcpy( ( char * ) pTable->Buffer.pBuffer, ptr, ulDataLen );
   pTable->ptrBuf = pTable->Buffer.pBuffer;
   pTable->uiRecInBuf = 0;
   pTable->llCentiSec = leto_MilliSec();
}

/* pTable->ptrBuf must be pre-checked to be not NULL */
static void leto_refrSkipBuf( LETOTABLE * pTable )
{
   HB_ULONG ulRemove = pTable->ptrBuf - pTable->Buffer.pBuffer;

   if( ulRemove )
   {
      memmove( pTable->Buffer.pBuffer, pTable->ptrBuf, pTable->Buffer.ulBufDataLen - ulRemove );
      pTable->Buffer.ulBufDataLen -= ulRemove;
      pTable->ptrBuf = pTable->Buffer.pBuffer;
#ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "DEBUG leto_refrSkipBuf new record %lu restlen %lu (%lu)",
                      HB_GET_LE_UINT32( pTable->ptrBuf + 4 ), pTable->Buffer.ulBufDataLen, ulRemove );
#endif
   }
   pTable->uiRecInBuf = 0;
}

/* search ulRecNo in buffer to replace data if <= old size -- else pPos indicate to destroy buffer */
static unsigned char * leto_replSkipBuf( LETOTABLE * pTable, unsigned long ulRecNo, const char * pNewData )
{
   unsigned char * pPos = NULL;

   if( ulRecNo && leto_SkipBufValid( pTable ) )
   {
      HB_UCHAR * ptrBuf = pTable->Buffer.pBuffer;
      HB_ULONG   ulRecLen;

      do
      {
         if( HB_GET_LE_UINT32( ptrBuf + 4 ) == ulRecNo )
         {
            pPos = ptrBuf;
            break;
         }
         ulRecLen = HB_GET_LE_UINT24( ptrBuf );
         if( ! ulRecLen || ulRecLen > 0xFFFF )  /* malicious data in buffer */
            break;
         ptrBuf += ulRecLen + 3;
      }
      while( ! leto_OutBuffer( &pTable->Buffer, ( char * ) ptrBuf ) );

   }

   if( pPos && pNewData && ulRecNo == HB_GET_LE_UINT32( pNewData + 4 ) )
   {
      HB_ULONG ulOldLen = HB_GET_LE_UINT24( pPos );
      HB_ULONG ulNewLen = HB_GET_LE_UINT24( pNewData );
      HB_LONG  lDiffLen = ulNewLen - ulOldLen;

      if( lDiffLen <= 0 )  /* dislike! to re-alloc this! temporary buffer */
      {
         HB_LONG lRestLen = pTable->Buffer.ulBufDataLen - ( pPos + ulOldLen - pTable->ptrBuf );

         memcpy( pPos, pNewData, ulNewLen );
         if( lDiffLen < 0 )
         {
            if( lRestLen > 0 )
               memmove( pPos + ulNewLen, pPos + ulNewLen - lDiffLen, lRestLen );
            pTable->Buffer.ulBufDataLen += lDiffLen;
         }
         pPos = NULL;
#ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "leto_replSkipBuf() new record %lu in buffer (size += %l", ulRecNo, lDiffLen );
#endif
      }
   }

   return pPos;
}

static _HB_INLINE_ HB_ULONG leto_TransBlockLen( LETOCONNECTION * pConnection, HB_ULONG ulLen )
{
   return pConnection->ulTransBlockLen ? pConnection->ulTransBlockLen : ( ulLen < 512 ) ? 8192 : ulLen * 16;
}

static void leto_AddTransBuffer( LETOCONNECTION * pConnection, const char * pData, HB_ULONG ulLen )
{
   if( ! pConnection->szTransBuffer )
   {
      pConnection->ulTransBuffLen = leto_TransBlockLen( pConnection, ulLen );
      pConnection->szTransBuffer = ( HB_BYTE * ) hb_xgrab( pConnection->ulTransBuffLen );
      pConnection->szTransBuffer[ 0 ] = LETOCMD_ta;
      pConnection->szTransBuffer[ 1 ] = ';';
   }
   if( ! pConnection->ulTransDataLen )
      pConnection->ulTransDataLen = pConnection->uiTBufOffset;

   if( pConnection->ulTransBuffLen - pConnection->ulTransDataLen <= ulLen )
   {
      pConnection->ulTransBuffLen = pConnection->ulTransDataLen + leto_TransBlockLen( pConnection, ulLen );
      pConnection->szTransBuffer = ( HB_BYTE * ) hb_xrealloc( pConnection->szTransBuffer, pConnection->ulTransBuffLen );
   }
   memcpy( pConnection->szTransBuffer + pConnection->ulTransDataLen, pData, ulLen );
   pConnection->ulTransDataLen += ulLen;
   pConnection->ulRecsInTrans++;
   ++pConnection->ullTransRevision;
}

/* The server identity is scoped to this open table and connection. */
void leto_TableIdInit( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   char request[ 64 ];
   if( ! pConnection || ! pTable || pTable->ullTableIdentity )
      return;
   if( leto_DataSendRecv( pConnection, LETO_TXID_PROBE, sizeof( LETO_TXID_PROBE ) - 1 ) != sizeof( LETO_TXID_REPLY ) - 1 ||
       memcmp( pConnection->szBuffer, LETO_TXID_REPLY, sizeof( LETO_TXID_REPLY ) - 1 ) )
      return;
   sprintf( request, "%c;%lu;%d;", LETOCMD_dbi, pTable->hTable, LETO_TXID_DBI );
   if( leto_DataSendRecv( pConnection, request, 0 ) == 18 &&
       pConnection->szBuffer[ 0 ] == '+' && pConnection->szBuffer[ 17 ] == ';' )
   {
      HB_U64 id = 0;
      int i;
      for( i = 1; i <= 16; ++i )
      {
         char c = pConnection->szBuffer[ i ];
         if( c >= '0' && c <= '9' )
            id = ( id << 4 ) | ( c - '0' );
         else if( c >= 'a' && c <= 'f' )
            id = ( id << 4 ) | ( c - 'a' + 10 );
         else
            return;
      }
      pTable->ullTableIdentity = id;
      pConnection->pRecsNotList.ulRecNo = pConnection->pRecsNotList.hTable = 0;
   }
}

static HB_BOOL leto_TransTableMatches( LETOCONNECTION * pConnection, LETOTABLE * pTable, HB_ULONG hTable )
{
   HB_ULONG i;
   if( pTable->hTable == hTable )
      return HB_TRUE;
   if( pTable->ullTableIdentity )
      for( i = 0; i < pConnection->ulRecsInList; ++i )
         if( pConnection->pTransList[ i ].hTable == hTable &&
             pConnection->pTransList[ i ].ullTableIdentity == pTable->ullTableIdentity )
            return HB_TRUE;
   return HB_FALSE;
}

static HB_BOOL leto_SearchTransList( LETOCONNECTION * pConnection, LETOTABLE * pTable, HB_ULONG ulRecNo )
{
   /* recently searched to be not in list */
   if( pConnection->pRecsNotList.ulRecNo != ulRecNo ||
       pConnection->pRecsNotList.hTable != pTable->hTable )
   {
      HB_ULONG ul = 0;

      while( ul < pConnection->ulRecsInList )
      {
         if( pConnection->pTransList[ ul ].ulRecNo == ulRecNo &&
             ( pConnection->pTransList[ ul ].hTable == pTable->hTable ||
               ( pTable->ullTableIdentity &&
                 pConnection->pTransList[ ul ].ullTableIdentity == pTable->ullTableIdentity ) ) )
            return HB_TRUE;
         ul++;
      }
      pConnection->pRecsNotList.ulRecNo = ulRecNo;
      pConnection->pRecsNotList.hTable = pTable->hTable;
   }

   return HB_FALSE;
}

static TRANSACTLIST * leto_AddTransList( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   HB_ULONG i;
   /* Keep each writing handle, even when another alias touched this row.
      The wire log still refers to the handle that produced each operation. */
   for( i = 0; i < pConnection->ulRecsInList; ++i )
      if( pConnection->pTransList[ i ].hTable == pTable->hTable &&
          pConnection->pTransList[ i ].ulRecNo == pTable->ulRecNo )
         return &pConnection->pTransList[ i ];
   {
      if( ! pConnection->pTransList )
      {
         pConnection->pTransList = ( TRANSACTLIST * ) hb_xgrab( sizeof( TRANSACTLIST ) * 32 );
         pConnection->ulTransListLen = 32;
      }
      else if( pConnection->ulRecsInList >= pConnection->ulTransListLen )
      {
         pConnection->ulTransListLen += 32;
         pConnection->pTransList = ( TRANSACTLIST * ) hb_xrealloc( pConnection->pTransList,
                                                                   sizeof( TRANSACTLIST ) * pConnection->ulTransListLen );
      }
#if 0  /* experimental verify */
      if( ! ( ! pTable->fShared || pTable->fFLocked || leto_IsRecLocked( pTable, pTable->ulRecNo ) ) )
         pConnection->ulTransLockErr++;
#endif

      pConnection->pTransList[ pConnection->ulRecsInList ].hTable = pTable->hTable;
      pConnection->pTransList[ pConnection->ulRecsInList ].ulRecNo = pTable->ulRecNo;
      pConnection->pTransList[ pConnection->ulRecsInList ].ullTableIdentity = pTable->ullTableIdentity;
      pConnection->pTransList[ pConnection->ulRecsInList ].ullFieldsChanged = 0;
      pConnection->pTransList[ pConnection->ulRecsInList ].fFieldsOverflow = HB_FALSE;
      pConnection->ulRecsInList++;

      pConnection->pRecsNotList.ulRecNo = pConnection->pRecsNotList.hTable = 0;
      pTable->fTransOverlay = HB_TRUE;
      pTable->ullOverlayEpoch = pConnection->ullTransEpoch;
      pTable->ullOverlayRevision = 0;
   }
   return &pConnection->pTransList[ pConnection->ulRecsInList - 1 ];
}

static void leto_AddTransAppend( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   HB_USHORT ui = 0;

   while( ui < pConnection->uiTransAppend )
   {
      if( pConnection->pTransAppend[ ui ].pTable == pTable )
         break;
      ui++;
   }

   if( ui >= pConnection->uiTransAppend )
   {
      if( ! pConnection->pTransAppend )
      {
         pConnection->pTransAppend = ( TRANSACTWA * ) hb_xgrab( sizeof( TRANSACTWA ) * 16 );
         pConnection->uiTransAppLen = 16;
      }
      else if( pConnection->uiTransAppend >= pConnection->uiTransAppLen )
      {
         pConnection->uiTransAppLen += 16;
         pConnection->pTransAppend = ( TRANSACTWA * ) hb_xrealloc( pConnection->pTransAppend,
                                                                   sizeof( TRANSACTWA ) * pConnection->uiTransAppLen );
      }

      pConnection->pTransAppend[ ui ].pTable = pTable;
      pConnection->pTransAppend[ ui ].ulRecNo = 0;
      pConnection->uiTransAppend++;
   }

   if( ! pConnection->pTransAppend[ ui ].ulRecNo )
   {
      if( ! pTable->fShared || pTable->fFLocked )
         pConnection->pTransAppend[ ui ].ulRecNo = 999999999;
      else if( pTable->ulLocksMax )
         pConnection->pTransAppend[ ui ].ulRecNo = pTable->pLocksPos[ pTable->ulLocksMax - 1 ];
   }
}

static HB_BOOL leto_AppendRowMatches( LETO_TX_APPEND_ROW * pRow, LETOTABLE * pTable )
{
   return pRow->hTable == pTable->hTable ||
          ( pTable->ullTableIdentity && pRow->ullTableIdentity == pTable->ullTableIdentity );
}

static LETO_TX_APPEND_ROW * leto_LockedAppendFind( LETOCONNECTION * pConnection,
                                                       LETOTABLE * pTable, HB_ULONG ulRecNo )
{
   LETO_TX_APPEND_ROW * pRow;
   if( pConnection->fTransActive )
      for( pRow = pConnection->pLockedAppends; pRow; pRow = pRow->pNext )
         if( pRow->ulRecNo == ulRecNo && leto_AppendRowMatches( pRow, pTable ) )
            return pRow;
   return NULL;
}

static HB_ULONG leto_LockedAppendLast( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   LETO_TX_APPEND_ROW * pRow;
   HB_ULONG ulLast = 0;
   if( pConnection->fTransActive )
      for( pRow = pConnection->pLockedAppends; pRow; pRow = pRow->pNext )
         if( leto_AppendRowMatches( pRow, pTable ) && pRow->ulRecNo > ulLast )
            ulLast = pRow->ulRecNo;
   return ulLast;
}

HB_BOOL leto_HasLockedAppends( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   return pConnection && leto_LockedAppendLast( pConnection, pTable ) != 0;
}

void leto_FreeLockedAppends( LETOCONNECTION * pConnection )
{
   while( pConnection->pLockedAppends )
   {
      LETO_TX_APPEND_ROW * pRow = pConnection->pLockedAppends;
      pConnection->pLockedAppends = pRow->pNext;
      hb_xfree( pRow->pRecord );
      hb_xfree( pRow );
   }
}

#if ! defined( __LETO_C_API__ )
static void LetoDbFreeTagExtra( LETOTAGINFO * pTagInfo )
{
   LETOTAGEXTRAINFO * pExtra = ( LETOTAGEXTRAINFO * ) pTagInfo->pExtra;

   if( pExtra->pKeyItem != NULL )
      hb_vmDestroyBlockOrMacro( pExtra->pKeyItem );
   if( pExtra->pForItem != NULL )
      hb_vmDestroyBlockOrMacro( pExtra->pForItem );
   if( pExtra->pTopScope )
      hb_itemRelease( pExtra->pTopScope );
   if( pExtra->pBottomScope )
      hb_itemRelease( pExtra->pBottomScope );
   if( pExtra->pTopScopeValue )
      hb_itemRelease( pExtra->pTopScopeValue );
   if( pExtra->pBottomScopeValue )
      hb_itemRelease( pExtra->pBottomScopeValue );
   if( pExtra->puiFields )
      hb_xfree( pExtra->puiFields );
   hb_xfree( pTagInfo->pExtra );
}
#endif

static void LetoDbFreeTag( LETOTAGINFO * pTagInfo )
{
   if( pTagInfo->BagName )
      hb_xfree( pTagInfo->BagName );
   if( pTagInfo->TagName )
      hb_xfree( pTagInfo->TagName );
   if( pTagInfo->KeyExpr )
      hb_xfree( pTagInfo->KeyExpr );
   if( pTagInfo->ForExpr )
      hb_xfree( pTagInfo->ForExpr );
   if( pTagInfo->WhileExpr )
      hb_xfree( pTagInfo->WhileExpr );
   if( pTagInfo->UseIndex )
      hb_xfree( pTagInfo->UseIndex );
   if( pTagInfo->pTopScopeAsString )
      hb_xfree( pTagInfo->pTopScopeAsString );
   if( pTagInfo->pBottomScopeAsString )
      hb_xfree( pTagInfo->pBottomScopeAsString );

#if ! defined( __LETO_C_API__ )
   if( pTagInfo->pExtra )
      LetoDbFreeTagExtra( pTagInfo );
#endif
   hb_xfree( pTagInfo );
}

static void leto_FreeTagList( LETOTAGINFO * pTagInfo )
{
   while( pTagInfo )
   {
      LETOTAGINFO * pTagNext = pTagInfo->pNext;

      LetoDbFreeTag( pTagInfo );
      pTagInfo = pTagNext;
   }
}

static void letoDbClearTagInfos( LETOTABLE * pTable )
{
   leto_FreeTagList( pTable->pTagInfo );
   pTable->uiOrders = 0;
   pTable->pTagInfo = NULL;
   pTable->pTagCurrent = NULL;
}

static unsigned int leto_checkLockError( LETOCONNECTION * pConnection )
{
   char * ptr = pConnection->szBuffer;

   if( *ptr == '-' )
   {
      if( *( ptr + 3 ) != '4' )
         pConnection->iError = 1038;
      return 1;
   }
   return 0;
}

const char * leto_ParseTagInfo( LETOTABLE * pTable, const char * pBuffer )
{
   HB_USHORT    uiOrders = ( HB_USHORT ) atoi( pBuffer );
   const char * ptr = pBuffer;

   while( *ptr && *ptr++ != ';' )
      ;
   if( pTable->pTagInfo && pTable->uiOrders > uiOrders )  /* safety - should not happen */
      letoDbClearTagInfos( pTable );
   if( ! pTable->pTagInfo || ! uiOrders )
      pTable->pTagCurrent = NULL;

   if( uiOrders )
   {
      LETOTAGINFO * pTagInfo = pTable->pTagInfo;
      const char *  ptr2;
      HB_USHORT     uiCount, uiActive;
      int           iLen;

      uiActive = ( HB_USHORT ) atoi( ptr );
      if( ! uiActive )
         pTable->pTagCurrent = NULL;
      while( *ptr && *ptr++ != ';' )
         ;

      for( uiCount = 1; uiCount <= uiOrders; uiCount++ )
      {
         if( ! pTagInfo )
         {
            LETOTAGINFO * pTagNew = ( LETOTAGINFO * ) hb_xgrabz( sizeof( LETOTAGINFO ) );

            if( uiCount == 1 )
            {
               pTable->pTagInfo = pTagNew;
               pTagInfo = pTable->pTagInfo;
               if( uiActive == uiCount )
                  pTable->pTagCurrent = pTagInfo;
            }
            else
            {
               pTagInfo = pTable->pTagInfo;
               while( pTagInfo->pNext )
                  pTagInfo = pTagInfo->pNext;
               pTagInfo->pNext = pTagNew;
               pTagInfo = pTagInfo->pNext;
            }
            pTagInfo->uiTag = uiCount;
            if( uiActive == uiCount )
               pTable->pTagCurrent = pTagInfo;
         }
         else  /* Tag is registered, skip  */
         {
            int i;

            if( uiActive == uiCount )
               pTable->pTagCurrent = pTagInfo;
            for( i = 0; i < 9; i++ )
            {
               while( *ptr && *ptr++ != ';' )
                  ;
            }
            pTagInfo = pTagInfo->pNext;
            continue;
         }

         ptr2 = LetoParseItemEnd( ptr );
         if( ( iLen = ptr2 - ptr ) > 1 )  /* pre-leading '*' for production index */
         {
            char * ptrTran;

            pTagInfo->fProduction = ( *ptr == '*' );
            pTagInfo->BagName = ( char * ) hb_xgrab( iLen );
            memcpy( pTagInfo->BagName, ptr + 1, iLen - 1 );
            pTagInfo->BagName[ iLen - 1 ] = '\0';
            ptrTran = pTagInfo->BagName;
            while( *ptrTran )
            {
               if( *ptrTran == DEF_CH_SEP )
                  *ptrTran = DEF_SEP;
               ptrTran++;
            }
         }
         else
            pTagInfo->BagName = NULL;

         ptr = ptr2 + 1;
         ptr2 = LetoParseItemEnd( ptr );
         if( ( iLen = ptr2 - ptr ) > 0 )
         {
            if( iLen > LETO_MAX_TAGNAME )
               iLen = LETO_MAX_TAGNAME;
            pTagInfo->TagName = ( char * ) hb_xgrab( iLen + 1 );
            memcpy( pTagInfo->TagName, ptr, iLen );
            pTagInfo->TagName[ iLen ] = '\0';
         }
         else
            pTagInfo->TagName = NULL;

         ptr = ptr2 + 1;
         ptr2 = LetoParseItemEnd( ptr );
         iLen = ptr2 - ptr;
         pTagInfo->KeyExpr = ( char * ) hb_xgrab( iLen + 1 );
         if( iLen )
            memcpy( pTagInfo->KeyExpr, ptr, iLen );
         pTagInfo->KeyExpr[ iLen ] = '\0';

         ptr = ptr2 + 1;
         ptr2 = LetoParseItemEnd( ptr );
         if( ( iLen = ptr2 - ptr ) > 0 )
         {
            pTagInfo->ForExpr = ( char * ) hb_xgrab( iLen + 1 );
            memcpy( pTagInfo->ForExpr, ptr, iLen );
            pTagInfo->ForExpr[ iLen ] = '\0';
         }
         else
            pTagInfo->ForExpr = NULL;

         ptr = ptr2 + 1;
         pTagInfo->cKeyType = *ptr;
         ptr += 2;

         if( pTagInfo->cKeyType == 'T' )  /* T-imestamp, 'N|C|L|D' */
            pTagInfo->uiKeySize = 18;
         else
            pTagInfo->uiKeySize = ( HB_USHORT ) atoi( ptr );
         while( *ptr && *ptr++ != ';' )
            ;

         pTagInfo->fUsrAscend = ! ( *ptr == 'T' );
         ptr += 2;

         pTagInfo->fUniqueKey = ( *ptr == 'T' );
         ptr += 2;

         pTagInfo->fCustom = ( *ptr == 'T' );
         ptr += 2;

         if( uiCount < uiOrders )
            pTagInfo = pTagInfo->pNext;
      }
   }
   pTable->uiOrders = uiOrders;

   return ptr;
}

void leto_AddTagInfo( LETOTABLE * pTable, const char * szTag, unsigned int uiFlags, const char * szWhile, const char * szUseIndex )
{
   LETOTAGINFO * pTagInfo = pTable->pTagInfo;

   while( pTagInfo )
   {
      if( ! strcmp( szTag, pTagInfo->TagName ) )
      {
         if( szWhile )
            pTagInfo->WhileExpr = leto_strdup( szWhile );
         if( szUseIndex )
            pTagInfo->UseIndex = leto_strdup( szUseIndex );
         pTagInfo->uiFlags = uiFlags;
#ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "leto_AddTagInfo() registered order %s with flags %d", pTagInfo->TagName, uiFlags );
#endif
         break;

      }
      pTagInfo = pTagInfo->pNext;
   }
}

void leto_SetUpdated( LETOTABLE * pTable, HB_USHORT uiUpdated )
{
   pTable->uiUpdated = uiUpdated;
   memset( pTable->pFieldUpd, 0, pTable->uiFieldExtent * sizeof( HB_UCHAR ) );
}

HB_ERRCODE leto_RefreshTransRecord( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   if( pConnection && pTable && ! pTable->uiUpdated )
   {
      if( pTable->fTransOverlay &&
          ( ! pConnection->fTransActive || pTable->ullOverlayEpoch != pConnection->ullTransEpoch ) )
      {
         /* Discard a cached transaction image after commit or rollback. */
         pTable->fTransOverlay = HB_FALSE;
         pTable->ptrBuf = NULL;  /* force a server read, even with a hot skip buffer */
         if( LetoDbGoTo( pTable, pTable->ulRecNo ) != HB_SUCCESS )
         {
            pTable->fTransOverlay = HB_TRUE;
            return HB_FAILURE;
         }
         return HB_SUCCESS;
      }
      if( pTable->fTransOverlay && pTable->ullOverlayRevision == pConnection->ullTransRevision )
         return HB_SUCCESS;
      /* Apply buffered updates in order, including updates made via another alias. */
      if( pConnection->fTransActive && leto_SearchTransList( pConnection, pTable, pTable->ulRecNo ) )
      {
         char * ptr;
         HB_ULONG  ulLen, ulIndex;
         HB_UCHAR  uLenLen;
         HB_USHORT uiSpace, uiLen;
         char *    ptrPar;

         pTable->fTransOverlay = HB_TRUE;
         pTable->ullOverlayEpoch = pConnection->ullTransEpoch;
         pTable->ullOverlayRevision = pConnection->ullTransRevision;
         ptr = ( char * ) ( pConnection->szTransBuffer + pConnection->uiTBufOffset );
         for( ulIndex = 0; ulIndex < pConnection->ulRecsInTrans; ulIndex++ )
         {
            if( ( uLenLen = ( ( ( HB_UCHAR ) *ptr ) & 0xFF ) ) < 10 )
            {
               ulLen = leto_b2n( ++ptr, uLenLen );
               ptr += uLenLen;

               /* first: check for update action in transaction buffer */
               if( ptr[ 0 ] == LETOCMD_upd )
               {
                  /* second: verify the same WA */
                  if( leto_TransTableMatches( pConnection, pTable, strtoul( ptr + 2, &ptrPar, 10 ) ) )
                  {
                     /* third: check for RecNo behind WA + ';' */
                     if( strtoul( ++ptrPar, &ptrPar, 10 ) == pTable->ulRecNo )
                     {
                        LETOFIELD *  pField;
                        HB_UCHAR     n255 = ( pTable->uiFieldExtent > 255 ? 2 : 1 );
                        HB_USHORT    uiField;
                        long         lUpd, l;
                        char *       ptrRec;

                        lUpd = strtol( ++ptrPar, &ptrPar, 10 );
   #ifdef LETO_CLIENTLOG
                        leto_clientlog( NULL, 0, "leto_ParseRecord transaction recno %lu WA %lu fields %ld", pTable->ulRecNo, pTable->hTable, lUpd );
   #endif
                        ptrPar++;
                        if( *ptrPar == '1' )
                        {
                           pTable->fDeleted = HB_TRUE;
                           pTable->pRecord[ 0 ] = '*';
                        }
                        else if( *ptrPar == '2' )
                        {
                           pTable->fDeleted = HB_FALSE;
                           pTable->pRecord[ 0 ] = ' ';
                        }
                        ptrPar += 2;  /* followed by a ';' */

                        for( l = 0; l < lUpd; l++ )
                        {
                           uiField = ( HB_USHORT ) leto_b2n( ptrPar, n255 );
                           if( ! uiField || uiField > pTable->uiFieldExtent )
                              break;  /* malicious data, ToDo: we shell leave a note */
                           pField = pTable->pFields + --uiField;
                           ptrPar += n255;

                           ptrRec = ( char * ) pTable->pRecord + pTable->pFieldOffset[ uiField ];

                           switch( pField->uiType )
                           {
                              case HB_FT_STRING:
                                 if( pField->uiLen < 256 )
                                 {
                                    uiLen = ( ( HB_UCHAR ) *ptrPar ) & 0xFF;
                                    ptrPar++;
                                 }
                                 else
                                 {
                                    uLenLen = ( ( HB_UCHAR ) *ptrPar ) & 0xFF;
                                    uiLen = ( HB_USHORT ) leto_b2n( ptrPar + 1, uLenLen );
                                    ptrPar += uLenLen + 1;
                                 }
                                 memcpy( ptrRec, ptrPar, uiLen );
                                 ptrPar += uiLen;
                                 if( uiLen < pField->uiLen )
                                    memset( ptrRec + uiLen, ' ', pField->uiLen - uiLen );
                                 break;

                              case HB_FT_LOGICAL:
                                 *ptrRec = *ptrPar++;
                                 break;

                              case HB_FT_LONG:
                              case HB_FT_FLOAT:
                                 uiLen = ( ( HB_UCHAR ) *ptrPar ) & 0xFF;
                                 ptrPar++;

                                 if( ( uiSpace = ( pField->uiLen - uiLen ) ) > 0 )
                                 {
                                    memset( ptrRec, ' ', uiSpace );
                                    ptrRec += uiSpace;
                                 }
                                 memcpy( ptrRec, ptrPar, uiLen );
                                 ptrPar += uiLen;
                                 break;

                              case HB_FT_INTEGER:
                              case HB_FT_CURRENCY:
                              case HB_FT_DOUBLE:
                              case HB_FT_CURDOUBLE:
                              case HB_FT_TIME:
                              case HB_FT_DATETIME:
                              case HB_FT_MODTIME:
                              case HB_FT_TIMESTAMP:
                              case HB_FT_DATE:
                              case HB_FT_AUTOINC:
                              case HB_FT_ROWVER:
                                 memcpy( ptrRec, ptrPar, pField->uiLen );
                                 ptrPar += pField->uiLen;
                                 break;

                              case HB_FT_ANY:
                                 if( pField->uiLen == 3 || pField->uiLen == 4 )
                                 {
                                    memcpy( ptrRec, ptrPar, pField->uiLen );
                                    ptrPar += pField->uiLen;
                                 }
                                 else
                                 {
                                    *ptrRec++ = *ptrPar;
                                    switch( *ptrPar++ )
                                    {
                                       case 'D':
                                          memcpy( ptrRec, ptrPar, 8 );
                                          ptrPar += 8;
                                          break;

                                       case 'L':
                                          *ptrRec = *ptrPar++;
                                          break;

                                       case 'N':
                                          uiLen = ( ( HB_UCHAR ) *ptrPar ) & 0xFF;
                                          memset( ptrRec, ' ', pField->uiLen - uiLen );
                                          memcpy( ptrRec + ( pField->uiLen - uiLen ), ptrPar, uiLen );
                                          ptrPar += uiLen + 1;
                                          break;

                                       case 'C':
                                          uiLen = ( HB_USHORT ) leto_b2n( ptrPar, 2 );
                                          memcpy( ptrRec, ptrPar, uiLen + 2 );
                                          ptrPar += uiLen + 2;
                                          break;
                                    }
                                 }
                                 break;
                           }
                        }
                     }
                  }
               }
               ptr += ulLen;
            }
            else
               break;  /* malicious data, shell leave a note */
         }
      }
   }
   return HB_SUCCESS;
}

void leto_ParseRecord( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szData )
{
   const char * ptr = szData + 3;  /* after leading UINT24 */

   if( *ptr == 0x40 )
      pTable->fBof = pTable->fEof = pTable->fRecLocked = pTable->fDeleted = pTable->fFound = HB_FALSE;
   else
   {
      pTable->fBof = ( *ptr & LETO_FLG_BOF );
      pTable->fEof = ( *ptr & LETO_FLG_EOF );
      pTable->fRecLocked = ( *ptr & LETO_FLG_LOCKED );
      pTable->fDeleted = ( *ptr & LETO_FLG_DEL );
      pTable->fFound = ( *ptr & LETO_FLG_FOUND );
   }
   pTable->ulRecNo = HB_GET_LE_UINT32( ( const HB_BYTE * ) ( ptr + 1 ) );
   ptr += 6;  /* data above + ';' */

   if( pConnection->iZipRecord >= 0 )
   {
      memcpy( pTable->pRecord, ptr, pTable->uiRecordLen );   /* new: WITH delete flag */
      ptr += pTable->uiRecordLen;
   }
   else if( pTable->fEof )
   {
      leto_SetBlankRecord( pTable );
      ptr += pTable->uiFieldExtent;
   }
   else
   {
      LETOFIELD * pField = pTable->pFields;
      HB_UCHAR    uLenLen;
      HB_USHORT   uiLen, uiCount;
      char *      ptrRec;

      /* blank whole record with most common ' ' to spare these tiny memset's in loop */
      memset( pTable->pRecord, ' ', pTable->uiRecordLen );
      if( pTable->fDeleted )
         pTable->pRecord[ 0 ] = '*';

      for( uiCount = 0; uiCount < pTable->uiFieldExtent; uiCount++, pField++ )
      {
         ptrRec = ( char * ) pTable->pRecord + pTable->pFieldOffset[ uiCount ];
         uLenLen = ( ( HB_UCHAR ) *ptr ) & 0xFF;

         if( ! uLenLen && ! pTable->pFieldIsBinary[ uiCount ] )
         {
            if( pField->uiType == HB_FT_LOGICAL )
               *ptrRec = 'F';

            ptr++;
            if( pField->uiType == HB_FT_STRING && pField->uiLen > 255 )
               ptr++;
         }
         else  /* not empty field or binary type */
         {
            switch( pField->uiType )
            {
               case HB_FT_STRING:
                  ptr++;
                  if( pField->uiLen < 256 )
                  {
                     memcpy( ptrRec, ptr, uLenLen );
                     ptr += uLenLen;
                  }
                  else
                  {
                     uiLen = ( HB_USHORT ) leto_b2n( ptr, uLenLen );
                     ptr += uLenLen;
                     memcpy( ptrRec, ptr, uiLen );
                     ptr += uiLen;
                  }
                  break;

               case HB_FT_LONG:
               case HB_FT_FLOAT:
                  ptr++;
                  ptrRec += ( pField->uiLen - uLenLen );
                  memcpy( ptrRec, ptr, uLenLen );
                  ptr += uLenLen;
                  break;

               case HB_FT_DATE:
                  memcpy( ptrRec, ptr, pField->uiLen );
                  ptr += pField->uiLen;
                  break;

               case HB_FT_LOGICAL:
                  *ptrRec = *ptr++;
                  break;

               case HB_FT_MEMO:
               case HB_FT_BLOB:
               case HB_FT_PICTURE:
               case HB_FT_OLE:
                  /* empty memo field allready sorted out */
                  if( pField->uiLen == 4 )
                  {
                     memcpy( ptrRec, ptr, pField->uiLen );
                     ptr += pField->uiLen;
                  }
                  else  /* changed to be conform with ZIP traffic: using rightmost char */
                  {
                     ptrRec[ pField->uiLen - 1 ] = '1';
                     ptr++;
                  }
                  break;

               /* binary fields */
               case HB_FT_INTEGER:
               case HB_FT_CURRENCY:
               case HB_FT_DOUBLE:
               case HB_FT_CURDOUBLE:
               case HB_FT_TIME:
               case HB_FT_DATETIME:
               case HB_FT_MODTIME:
               case HB_FT_TIMESTAMP:
               case HB_FT_AUTOINC:
               case HB_FT_ROWVER:
                  memcpy( ptrRec, ptr, pField->uiLen );
                  ptr += pField->uiLen;
                  break;

               case HB_FT_ANY:
                  if( pField->uiLen == 3 || pField->uiLen == 4 )
                  {
                     memcpy( ptrRec, ptr, pField->uiLen );
                     ptr += pField->uiLen;
                  }
                  else
                  {
                     *ptrRec++ = *ptr;
                     switch( *ptr++ )
                     {
                        case 'D':
                           memcpy( ptrRec, ptr, 8 );  /* reverse for hb_itemGetDS() */
                           ptr += 8;
                           break;

                        case 'L':
                           *ptrRec = *ptr++;
                           break;

                        case 'N':
                           uiLen = ( ( HB_UCHAR ) *ptr ) & 0xFF;
                           memcpy( ptrRec + ( pField->uiLen - uiLen ), ptr, uiLen );
                           ptr += uiLen + 1;
                           break;

                        case 'C':
                           uiLen = ( HB_USHORT ) leto_b2n( ptr, 2 );
                           memcpy( ptrRec, ptr, uiLen + 2 );
                           ptr += uiLen + 2;
                           break;
                     }
                  }
                  break;
            }
         }
      }
   }

   pTable->ulRecCount = HB_GET_LE_UINT32( ( const HB_BYTE * ) ptr + 1 );  /* after a ';' */

#ifdef LETO_CLIENTLOG
   leto_clientlog( NULL, 0, "leto_ParseRecord() processed record %lu of %lu", pTable->ulRecNo, pTable->ulRecCount );
#endif

   if( pTable->pTagCurrent )
   {
      ptr += 5;  /* see above: behind ulRecCount */
      if( *ptr == '%' )
      {
         pTable->pTagCurrent->ulKeyNo = HB_GET_LE_UINT32( ( const HB_BYTE * ) ptr + 1 );
         ptr += 5;
      }
      else
         pTable->pTagCurrent->ulKeyNo = 0;

      if( *ptr == '$' )
         pTable->pTagCurrent->ulKeyCount = HB_GET_LE_UINT32( ( const HB_BYTE * ) ptr + 1 );
      else
         pTable->pTagCurrent->ulKeyCount = 0;
   }

   pTable->fTransOverlay = HB_FALSE;
   leto_RefreshTransRecord( pConnection, pTable );
}

/* counterpart to leto_MemoInfo() at server */
static const char * leto_ReadMemoInfo( LETOTABLE * pTable, const char * ptr )
{
   const char * ptr2 = ptr ? strchr( ptr, ';' ) : NULL;

   if( ptr2 != NULL )
   {
      if( ptr2 - ptr )
         memcpy( pTable->szOrderExt, ptr, ptr2 - ptr );
      pTable->szOrderExt[ ptr2 - ptr ] = '\0';

      ptr = ptr2 + 1;
      ptr2 = LetoParseItemEnd( ptr );
      if( ptr2 - ptr )
         memcpy( pTable->szMemoExt, ptr, ptr2 - ptr );
      pTable->szMemoExt[ ptr2 - ptr ] = '\0';

      ptr = ptr2 + 1;
      pTable->uiMemoType = ( HB_BYTE ) atoi( ptr );
      ptr += 2;

      pTable->uiMemoVersion = ( HB_USHORT ) atoi( ptr );
      ptr += 2;

      ptr2 = LetoParseItemEnd( ptr );
      pTable->uiMemoBlocksize = ( HB_USHORT ) atoi( ptr );

      ptr = ptr2 + 1;
      pTable->uiLockScheme = ( HB_USHORT ) atoi( ptr );
      ptr += 2;
   }

   return ptr;
}


#ifndef LETO_NO_THREAD

typedef struct
{
      HB_SOCKET     hSocket;
      HB_FHANDLE    hPipe;
      volatile int * piStop;
      unsigned int  uiConnection;
      void *        pAuth;                /* lives longer than the thread */
} LETOELCHDATA;

static HB_THREAD_STARTFUNC( leto_elch )
{
      LETOELCHDATA *   pData = ( LETOELCHDATA * ) Cargo;
      HB_SOCKET        hSocket = pData->hSocket;
      HB_FHANDLE       hPipe = pData->hPipe;
#if defined( HB_OS_WIN )
      volatile int *   piStop = pData->piStop;
#endif
      HB_BOOL          fPipeControl = hPipe != FS_ERROR;
   int              iChange;
   char             szBuffer[ 256 + 16 ];  /* with auth:// a message is 16 bytes longer */
   fd_set           readfds;
#if defined( LETO_AUTH )
      LETOAUTH *       pAuth = ( LETOAUTH * ) pData->pAuth;
#endif
   int              nfds = ( int ) hSocket;
#ifdef LETO_CLIENTLOG
      unsigned int     uiConnection = pData->uiConnection;
   #endif

      hb_xfree( pData );

   #ifdef LETO_CLIENTLOG
   leto_clientlog( NULL, 0, "DEBUG thread leto_elch( %u ) started", uiConnection );
#endif

   /* without HVM ! */

   szBuffer[ 0 ] = '\0';

   while( hSocket != HB_NO_SOCKET )
   {
      FD_ZERO( &readfds );
      FD_SET( hSocket, &readfds );
      if( fPipeControl )
      {
         if( ( int ) hPipe > ( int ) hSocket )
            nfds = ( int ) hPipe;
                  FD_SET( ( unsigned int ) hPipe, &readfds );
      }

#if defined( HB_OS_WIN )
      {  /* no wake-up pipe here, and a local shutdown() does not reliably end select(): poll the stop flag */
         struct timeval tv;

         tv.tv_sec = 0;
         tv.tv_usec = 250000;
         iChange = select( nfds + 1, &readfds, NULL, NULL, &tv );
         if( iChange == 0 && piStop && *piStop )
            break;
      }
#else
      iChange = select( nfds + 1, &readfds, NULL, NULL, NULL );
#endif
      if( iChange <= 0 )
      {
         if( iChange == 0 )
            continue;
         else
            break;
      }
      else /* if( iChange > 0 ) */
      {
         char *   ptr = szBuffer;
         HB_ULONG ulRead = 0;
         HB_ULONG ulMsgLen;
         long     lRet;

         if( fPipeControl )  /* each action at pipe means to end this thread */
         {
            if( FD_ISSET( ( int ) hPipe, &readfds ) )
            {
               char c[ 1 ];

               hb_fsPipeRead( hPipe, &c, 1, 0 );
               break;
            }
         }

         do
         {
            lRet = hb_socketRecv( hSocket, ptr + ulRead, LETO_MSGSIZE_LEN - ulRead, 0, -1 );

            if( lRet > 0 )
               ulRead += lRet;
                        else if( lRet == 0 )
                              break;
#ifndef __SOCKET_EAGAIN__
            else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               break;
#else
            else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) &&
                     ! LETO_SOCK_IS_EAGAIN( LETO_SOCK_GETERROR() ) )
               break;
#endif
         }
         while( ulRead < LETO_MSGSIZE_LEN );

                  if( ulRead != LETO_MSGSIZE_LEN )
            break;

         ulMsgLen = HB_GET_LE_UINT32( ptr );

         if( ! ulMsgLen )
            continue;

                  /* Reserve one byte for the terminating null character. */
                  if( ulMsgLen >= sizeof( szBuffer ) )
                        break;

         ulRead = 0;
         do
         {
            lRet = hb_socketRecv( hSocket, ptr + ulRead, ulMsgLen - ulRead, 0, -1 );

            if( lRet > 0 )
               ulRead += lRet;
                        else if( lRet == 0 )
                              break;
#ifndef __SOCKET_EAGAIN__
                        else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               break;
#else
            else if( ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) &&
                     ! LETO_SOCK_IS_EAGAIN( LETO_SOCK_GETERROR() ) )
               break;
#endif
         }
         while( ulRead < ulMsgLen );

                  if( ulRead != ulMsgLen )
                        break;

#if defined( LETO_AUTH )
         if( pAuth )
         {
            lRet = leto_pAuthApi->open( pAuth, ptr, ulRead );
            if( lRet < 0 )  /* not from our server */
               break;
            ulRead = ( HB_ULONG ) lRet;
         }
#endif
         *( ptr + ulRead ) = '\0';

                  if( ulRead < 2 )
            continue;

                  if( *ptr == '+' && *( ptr + 1 ) == LETOCMD_ping )
         {
#if defined( LETO_AUTH )
            if( pAuth )
            {
               if( leto_pAuthApi->sealsend( pAuth, hSocket, "+@;", 3 ) )
                  continue;
               else
                  break;
            }
#endif
            szBuffer[ 4 ] = '+';
            szBuffer[ 5 ] = '@';
            szBuffer[ 6 ] = ';';
            szBuffer[ 7 ] = '\0';
            HB_PUT_LE_UINT32( szBuffer, 3 );
            if( hb_socketSend( hSocket, szBuffer, 7, 0, -1 ) == 7 )
               continue;
            else
               break;
         }
         else if( *ptr == '-' )  /* should be an error */
         {
            int    iError = 0;
#ifdef LETO_CLIENTLOG
            int    iErrorCode = 0;
#else
            int    iErrorCode;
#endif
            char * pTmp, * pTmp2;
            char * pp[ 9 ];
            int    i, iCount = 0;

            for( i = 0; i <= 8; ++i )
               pp[ i ] = NULL;
            pTmp = strchr( ptr, ';' );

                        while( pTmp && iCount < 9 )
            {
               pTmp++;
               if( *pTmp != ';' && *pTmp != '\0' )
               {
                  pTmp2 = strchr( pTmp, ';' );
                  if( pTmp2 )
                  {
                     *pTmp2 = '\0';
                     pp[ iCount++ ] = pTmp;
                     pTmp = pTmp2;
                  }
                  else
                     break;
               }
               else if( *pTmp == '\0' )
                  break;
               else
                  iCount++;
            }

                        /* Validate the message before acquiring the error lock. */
                        if( iCount < 4 )
                              continue;

            HB_GC_LOCKE();

               s_pError = hb_errNew();

            for( i = 0; i <= 8; ++i )
            {
               switch( i )
               {
                  case 0:
                     if( pp[ i ] )
                        hb_errPutSeverity( s_pError, ( HB_USHORT ) atoi( pp[ i ] ) );
                     break;

                  case 1:
                     if( pp[ i ] )
                        hb_errPutSubSystem( s_pError, ( const char * ) pp[ i ] );
                     break;

                  case 2:
                     if( pp[ i ] )
                     {
                        iErrorCode = atoi( pp[ i ] );
                        hb_errPutGenCode( s_pError, iErrorCode );
                     }
                     break;

                  case 3:
                     if( pp[ i ] )
                     {
                        iError = atoi( pp[ i ] );
                        hb_errPutSubCode( s_pError, iError );
                     }
                     break;

                  case 4:
                     if( pp[ i ] )
                        hb_errPutDescription( s_pError, ( const char * ) pp[ i ] );
                     break;

                  case 5:
                     if( pp[ i ] )
                        hb_errPutOperation( s_pError, ( const char * ) pp[ i ] );
                     break;

                  case 6:
                     if( pp[ i ] )
                        hb_errPutOsCode( s_pError, atoi( pp[ i ] ) );
                     break;

                  case 7:
                     if( pp[ i ] )
                        hb_errPutFlags( s_pError, ( HB_USHORT ) atoi( pp[ i ] ) );
                     break;

                  case 8:
                     if( pp[ i ] )
                        hb_errPutFileName( s_pError, ( const char * ) pp[ i ] );
                     break;
               }
            }

            if( ! iError )
            {
               hb_errRelease( s_pError );
               s_pError = NULL;
            }

            HB_GC_UNLOCKE();

#ifdef LETO_CLIENTLOG
            if( ! iError )
               leto_clientlog( NULL, 0, "invalid error received : %d (%d)", iError, iErrorCode );
            else
               leto_clientlog( NULL, 0, "valid error received : %d (%d)", iError, iErrorCode );
#endif
         }
      }
   }

#ifdef LETO_CLIENTLOG
   leto_clientlog( NULL, 0, "DEBUG thread leto_elch( %u ) ended", uiConnection );
#endif

   HB_THREAD_END
}

#endif  /* LETO_NO_THREAD */



/* the only open one of this thread, or of the process if shared */
static HB_BOOL leto_FirstConnection( LETOCONNECTION * pConnection )
{
   unsigned int ui;

   for( ui = 0; ui < letoGetConnCount(); ui++ )
   {
      LETOCONNECTION * pOther = letoGetConnPool( ui );

      if( pOther != pConnection && leto_ConnectionMine( pOther ) && pOther->pAddr )
         return HB_FALSE;
   }
   return HB_TRUE;
}

/* For a password: not left out by the compiler as memset() before hb_xfree() may be */
static void leto_Wipe( char * pData, HB_SIZE nLen )
{
   volatile char * ptr = pData;

   while( nLen-- )
      *ptr++ = '\0';
}

/* Only that a password is not to read as text in the memory, it is no encryption */
static void leto_LoginMask( LETOCONNECTION * pConnection, char * pDest, const char * pSrc, HB_USHORT uiLen )
{
   HB_USHORT ui;

   for( ui = 0; ui < uiLen; ui++ )
      pDest[ ui ] = ( char ) ( pSrc[ ui ] ^ pConnection->cDopcode[ ui % LETO_DOPCODE_LEN ] ^ ( 0xA5 + ui * 7 ) );
}

static void leto_LoginForget( LETOCONNECTION * pConnection )
{
   if( pConnection->pLoginPass )
   {
      leto_Wipe( pConnection->pLoginPass, pConnection->uiLoginPass );
      hb_xfree( pConnection->pLoginPass );
      pConnection->pLoginPass = NULL;
   }
   pConnection->uiLoginPass = 0;
   if( pConnection->szLoginUser )
   {
      hb_xfree( pConnection->szLoginUser );
      pConnection->szLoginUser = NULL;
   }
}

/* Keep the login the server accepted, as long as the connection is open */
static void leto_LoginKeep( LETOCONNECTION * pConnection, const char * szUser, const char * szPass )
{
#if defined( LETO_CONNECTION_LOCKING )
   leto_LoginForget( pConnection );
   if( szUser && *szUser )
      pConnection->szLoginUser = leto_strdup( szUser );
   if( szPass && *szPass )
   {
      pConnection->uiLoginPass = ( HB_USHORT ) HB_MIN( strlen( szPass ), 0xFFFF );
      pConnection->pLoginPass = ( char * ) hb_xgrab( pConnection->uiLoginPass );
      leto_LoginMask( pConnection, pConnection->pLoginPass, szPass, pConnection->uiLoginPass );
   }
#else
   HB_SYMBOL_UNUSED( pConnection );
   HB_SYMBOL_UNUSED( szUser );
   HB_SYMBOL_UNUSED( szPass );
#endif
}

#if defined( LETO_CONNECTION_LOCKING )
static HB_BOOL leto_SameServer( LETOCONNECTION * pConnection, const char * szAddr, int iPort )
{
   return pConnection->pAddr && pConnection->iPort == iPort &&
          ( ! strcmp( pConnection->pAddr, szAddr ) ||
            ( pConnection->pAddrDNS && ! strcmp( pConnection->pAddrDNS, szAddr ) ) );
}

/* The connection to this server with the login of the application: the process
   default, else the first one in the pool. NULL if there is none with a login. */
static LETOCONNECTION * leto_LoginSource( const char * szAddr, int iPort )
{
   unsigned int ui;

   if( s_pCurrentConn && leto_SameServer( s_pCurrentConn, szAddr, iPort ) )
      return s_pCurrentConn->szLoginUser || s_pCurrentConn->pLoginPass ? s_pCurrentConn : NULL;
   for( ui = 0; ui < s_uiConnCount; ui++ )
   {
      if( ( s_letoConnPool[ ui ].szLoginUser || s_letoConnPool[ ui ].pLoginPass ) &&
          leto_SameServer( s_letoConnPool + ui, szAddr, iPort ) )
         return s_letoConnPool + ui;
   }
   return NULL;
}
#endif

/* The application changed the password of a user at the server of pConnection */
void leto_LoginChanged( LETOCONNECTION * pConnection, const char * szUser, const char * szPass )
{
#if defined( LETO_CONNECTION_LOCKING )
   unsigned int ui;

   for( ui = 0; ui < s_uiConnCount; ui++ )
   {
      LETOCONNECTION * pOther = s_letoConnPool + ui;

      if( pOther->szLoginUser && ! strcmp( pOther->szLoginUser, szUser ) &&
          leto_SameServer( pOther, pConnection->pAddr, pConnection->iPort ) )
         leto_LoginKeep( pOther, szUser, szPass );
   }
#else
   HB_SYMBOL_UNUSED( pConnection );
   HB_SYMBOL_UNUSED( szUser );
   HB_SYMBOL_UNUSED( szPass );
#endif
}

#if defined( LETO_AUTH )
/* the login by auth:// which a new connection to this server joins, NULL = there is none */
static LETOAUTHLOGIN * leto_AuthSource( LETOCONNECTION * pNew, const char * szAddr, int iPort )
{
   LETOCONNECTION * pFound = NULL;
   unsigned int     ui, uiCount = letoGetConnCount();

   for( ui = 0; leto_pAuthApi && ui < uiCount; ui++ )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( ui );

      if( pConnection != pNew && pConnection->pAuthLogin && pConnection->pAddr && pConnection->iPort == iPort &&
          ( ! strcmp( pConnection->pAddr, szAddr ) ||
            ( pConnection->pAddrDNS && ! strcmp( pConnection->pAddrDNS, szAddr ) ) ) )
      {
         if( ! pFound )
            pFound = pConnection;
#if ! defined( LETO_POOL_TSD )
         if( pConnection == s_pCurrentConn )
            pFound = pConnection;
#endif
      }
   }
   return pFound ? leto_pAuthApi->addref( ( LETOAUTHLOGIN * ) pFound->pAuthLogin ) : NULL;
}
#endif

void LetoConnectionOpen( LETOCONNECTION * pConnection, const char * szAddr, int iPort, const char * szUser, const char * szPass, int iTimeOut, HB_BOOL fZombieCheck )
{
   HB_SOCKET        hSocket;
   char             szData[ 512 ];
   HB_ULONG         ulLen;
#ifndef LETO_NO_THREAD
   HB_BOOL          fUnsure = HB_FALSE;
#endif

      /* Initialize descriptors before attempting to connect */
      pConnection->pTls = NULL;
      pConnection->hSocket = HB_NO_SOCKET;
      pConnection->hSocketErr = HB_NO_SOCKET;
      pConnection->hSockPipe[ 0 ] = FS_ERROR;
      pConnection->hSockPipe[ 1 ] = FS_ERROR;

   if( szUser && szPass && strlen( szPass ) > LETO_MAX_KEYLENGTH )
   {
      pConnection->iConnectRes = LETO_ERR_LOGIN;
      return;
   }

#if defined( LETO_AUTH )
   if( ! pConnection->pAuthLogin && ! pConnection->iLine )
      pConnection->pAuthLogin = leto_AuthSource( pConnection, szAddr, iPort );
#endif
   /* All connections come through here: of LETO_CONNECT(), of a thread, for a table with
      an address, and again after a loss. A login by auth:// was asked before it began. */
   if( ! pConnection->pAuth )
   {
      int iLine = pConnection->pAuthLogin ? LETO_LINE_AUTH : pConnection->iLine;

      if( ! iLine )
#if defined( LETO_TLS )
         iLine = leto_LineSource( pConnection, szAddr, iPort );
#else
         iLine = LETO_LINE_TCP;
#endif
      if( ! leto_LineAllowed( iLine ) )
      {
         pConnection->iConnectRes = LETO_ERR_OFF;
         return;
      }
   }
#if defined( LETO_AUTH )
   if( pConnection->pAuth )  /* line of LETOF_CompleteAuth() */
   {
      hSocket = leto_pAuthApi->socket( ( LETOAUTH * ) pConnection->pAuth );
      pConnection->iErrorCode = 0;
   }
   else
#endif
   hSocket = leto_ipConnect( szAddr, iPort, iTimeOut, pConnection );
#if defined( LETO_AUTH )
   if( pConnection->pAuthLogin )
   {
      szUser = szPass = NULL;  /* that login is the only one */
      if( hSocket != HB_NO_SOCKET && ! pConnection->iErrorCode && ! pConnection->pAuth )
      {
         hb_vmUnlock();
         pConnection->pAuth = leto_pAuthApi->join( ( LETOAUTHLOGIN * ) pConnection->pAuthLogin, hSocket, LETO_AUTH_T_HANDSHAKE );
         hb_vmLock();
         if( ! pConnection->pAuth )
         {
            hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR );
            hb_socketClose( hSocket );
            pConnection->iConnectRes = LETO_ERR_LOGIN;
            return;
         }
      }
   }
#endif
#if defined( LETO_TLS )
#if defined( LETO_AUTH )
   if( ! pConnection->pAuth )
#endif
   if( hSocket != HB_NO_SOCKET && ! pConnection->iErrorCode )
   {
      if( ! pConnection->iLine )
         pConnection->iLine = leto_LineSource( pConnection, szAddr, iPort );
      if( pConnection->iLine == LETO_LINE_TLS )
      {
#if defined( LETO_TLS_OPTIONAL )
         if( leto_pTlsApi )
#endif
            pConnection->pTls = leto_tlsConnect( hSocket, szAddr, iTimeOut );
         if( ! pConnection->pTls )
         {
            hb_socketClose( hSocket );
            pConnection->iConnectRes = LETO_ERR_TLS;
            return;
         }
         fZombieCheck = HB_FALSE;
      }
   }
#endif

   if( hSocket != HB_NO_SOCKET && ! pConnection->iErrorCode )
   {
      unsigned int uiAddrLen = strlen( szAddr );
#ifdef LETO_POOL_TSD
      LETOPOOL * pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );

      pLetoPool->pCurrentConn = pConnection;
#else
#if defined( LETO_CONNECTION_LOCKING )
      leto_SetDefaultConn( pConnection );
      leto_SetThreadConn( pConnection );
#else
      s_pCurrentConn = pConnection;
#endif
#endif

      pConnection->iConnectSrv = -1;
      pConnection->iConnectRes = 0;
      pConnection->hSocket = hSocket;
      pConnection->hSocketErr = HB_NO_SOCKET;
      pConnection->iPort = iPort;
      pConnection->iTimeOut = iTimeOut;
      pConnection->pAddr = ( char * ) hb_xgrab( uiAddrLen + 1 );
      memcpy( pConnection->pAddr, szAddr, uiAddrLen );
      pConnection->pAddr[ uiAddrLen ] = '\0';
      pConnection->iZipRecord = -1;
      pConnection->fDbEvalCompat = HB_TRUE;
      pConnection->fRefreshCount = HB_TRUE;
      pConnection->iBufRefreshTime = 1000;
      pConnection->fBottomPrefetch = leto_EnvSwitch( "LETO_BOTTOM_PREFETCH", HB_FALSE );
      pConnection->fOpenBag = leto_EnvSwitch( "LETO_OPEN_BAG", HB_FALSE );
      pConnection->szBagExt[ 0 ] = '\0';
      pConnection->uiBagMiss = 0;
      pConnection->szBagUse = pConnection->pBagAnswer = NULL;
      pConnection->fWriter = HB_FALSE;
      pConnection->nChangesOwn = HB_ATOM_GET( &s_nChanges );
      pConnection->fExistsUse = leto_EnvSwitch( "LETO_EXISTS_USE", HB_FALSE );
      pConnection->szUseNext[ 0 ] = '\0';
      pConnection->pUses = NULL;
      pConnection->uiUses = pConnection->uiUseNext = 0;
      pConnection->szExists = pConnection->pUseAnswer = pConnection->szUseRequest = NULL;
      pConnection->uiDefer = pConnection->uiDeferUnread = 0;
      pConnection->fDeferFailed = HB_FALSE;
      memset( pConnection->cDopcode, 0, LETO_DOPCODE_LEN + 1 );
      pConnection->hSockPipe[ 0 ] = FS_ERROR;
      pConnection->hSockPipe[ 1 ] = FS_ERROR;
      pConnection->ulBufferLen = LETO_SENDRECV_BUFFSIZE;
      pConnection->szBuffer = ( char * ) hb_xgrabz( pConnection->ulBufferLen + 1 );
      pConnection->uiProto = 3;
      pConnection->uiTBufOffset = 7;
      pConnection->szVersion[ 0 ] = '\0';
      pConnection->szKit[ 0 ] = '\0';
      pConnection->uiMajorVer = 0;
      pConnection->uiMinorVer = 0;
      pConnection->fMustResync = HB_FALSE;
      pConnection->fCryptTraf = HB_FALSE;
      pConnection->iError = 0;

      leto_RecvFirst( pConnection, ( ! szUser && szPass && strlen( szPass ) ) ? szPass : NULL );
      if( ! pConnection->iConnectRes )
      {
         char * ptr = szData + LETO_MSGSIZE_LEN;
         char   szNetName[ 64 ] = { 0 };
         char * szModName;
         int    iMod = 0;
#if defined( LETO_TLS )
         HB_BOOL fScram = pConnection->pTls && szUser && *szUser &&
                          strstr( pConnection->szVersion, LETO_TLS_SCRAM_SUFFIX );
         char nonce[ LETO_SCRAM_NONCE_SIZE ], expected[ LETO_SCRAM_B64_SIZE ];
         char * scramField = NULL;
         if( fScram && ! leto_scramNonce( nonce ) )
         {
            pConnection->iConnectRes = LETO_ERR_LOGIN;
            LetoConnectionClose( pConnection );
            return;
         }
#endif

#if defined( HB_OS_UNIX ) || ( defined( HB_OS_OS2 ) && defined( __GNUC__ ) )
         gethostname( szNetName, 63 );
#elif defined( HB_OS_WIN_32 ) || defined( HB_OS_WIN )
         DWORD  uiLen = 63;

         GetComputerName( szNetName, &uiLen );
#endif

#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )
         szModName = s_szModName;
#else
         szModName = hb_cmdargProgName();
#endif
         if( szModName )
         {
            iMod = strlen( szModName ) - 1;

            while( iMod >= 0 && szModName[ iMod ] != '\\' && szModName[ iMod ] != '/' )
               iMod--;
            if( iMod < 0 )
               iMod = 0;
            if( szModName[ iMod ] == '\\' || szModName[ iMod ] == '/' )
               iMod++;
         }

         /* "3.00+kit:<id>": servers read only the leading major.minor */
         ptr += eprintf( ptr, "%c;%s%s%s+kit:%s;%s;%s;", LETOCMD_intro,
                         LETO_VERSION_STRING, pConnection->pTls ? LETO_TLS_CLIENT_SUFFIX : "",
#if defined( LETO_TLS )
                         fScram ? LETO_TLS_SCRAM_CLIENT : "",
#else
                         "",
#endif
                         LETO_KIT_ID, szNetName,
                         szModName ? szModName + iMod : "LetoClient" );
#if ! defined( __HARBOUR30__ ) && ! defined( __LETO_C_API__ )
         if( szModName )
            hb_xfree( szModName );
#endif

         if( szUser )
         {
            if( ( ulLen = strlen( szUser ) ) > LETO_MAX_USERNAME )
               ulLen = LETO_MAX_USERNAME;
            memcpy( ptr, szUser, ulLen );
            ptr += ulLen;
         }
         *ptr++ = ';';

#if defined( LETO_TLS )
         if( fScram )
         {
            scramField = ptr;
            ptr += eprintf( ptr, "S1:%s", nonce );
         }
         else
#endif
         if( szUser && szPass && ( ulLen = strlen( szPass ) ) > 0 )
         {
            if( pConnection->pTls )
               leto_byte2hexchar( szPass, ( int ) ulLen, ptr );
            else
            {
               char * szKey = leto_localKey( pConnection->cDopcode, LETO_DOPCODE_LEN );
               char * szBuf = ( char * ) hb_xgrab( ( ulLen + 9 ) * 2 );
               leto_encrypt( szPass, ulLen, szBuf, &ulLen, szKey, HB_FALSE );
               leto_byte2hexchar( szBuf, ( int ) ulLen, ptr );
               if( szKey )
                  hb_xfree( szKey );
               hb_xfree( szBuf );
            }
            ptr += ulLen * 2;
         }
         *ptr++ = ';';

         pConnection->iDeleted = hb_setGetDeleted() ? 1 : 0;
         pConnection->fExact = pConnection->fServerExpr = HB_FALSE;
         pConnection->fAutOpen = hb_setGetAutOpen();
         pConnection->iAutOrder = hb_setGetAutOrder();
         pConnection->szOrdBagExt[ 0 ] = '\0';
         ptr += eprintf( ptr, "%s;%c%c%c%d;%s;%d;",
#if defined( __LETO_C_API__ )
                       leto_GetServerCdp( pConnection, s_pLetoSetGet->id ),
#else
                       leto_GetServerCdp( pConnection, HB_CDP_PAGE() ? HB_CDP_PAGE()->id : "" ),
#endif
                       hb_setGetSoftSeek() ? 'T' : 'F', hb_setGetDeleted() ? 'T' : 'F',
                       hb_setGetAutOpen() ? 'T' : 'F', hb_setGetAutOrder(),
                       hb_setGetDateFormat(), hb_setGetEpoch() );
         if( leto_FirstConnection( pConnection ) )  /* set paths only for the first connection */
            eprintf( ptr, "%s;%s", hb_setGetDefault(), hb_setGetPath() );
         else
            eprintf( ptr, "%s;%s", "", "" );

         ulLen = strlen( szData + LETO_MSGSIZE_LEN );
         HB_PUT_LE_UINT32( szData, ulLen );

         if( pConnection->fCryptTraf )
         {
            char szRandomPW[ 32 ] = { 0 };
            int  iLevel = 1;

            leto_random_block( szRandomPW, 31, 42 );
            LetoToggleZip( pConnection, iLevel, szRandomPW );
#ifdef LETO_CLIENTLOG
            if( pConnection->iZipRecord == iLevel )
               leto_clientlog( NULL, 0, "CRYPT : server demanded network encryption, activated" );
            else
               leto_clientlog( NULL, 0, "CRYPT : FAIL to enable server demanded network encryption" );
#endif
            memset( szRandomPW, 0, 32 );
         }

#ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "INTRO" );
#endif
         if( ! leto_DataSendRecv( pConnection, szData + LETO_MSGSIZE_LEN, ulLen ) )
         {
            if( szPass )
               pConnection->iConnectRes = LETO_ERR_LOGIN;
            else
               pConnection->iConnectRes = LETO_ERR_RECV;
            LetoConnectionClose( pConnection );
            return;
         }

         ptr = leto_firstchar( pConnection );
#if defined( LETO_TLS )
         if( fScram && ! strncmp( ptr, "SCRAM;", 6 ) )
         {
            char first[ LETO_SCRAM_FIRST_SIZE ], proof[ LETO_SCRAM_B64_SIZE ];
            char * end = strchr( ptr + 6, ';' );
            HB_BOOL ok = end && ( HB_SIZE ) ( end - ( ptr + 6 ) ) < sizeof( first );
            if( ok )
            {
               memcpy( first, ptr + 6, end - ( ptr + 6 ) );
               first[ end - ( ptr + 6 ) ] = 0;
               if( ! strcmp( first, "none" ) )
               {
                  strcpy( proof, "none" );
                  strcpy( expected, "none" );
               }
               else
                  ok = leto_scramClient( szPass ? szPass : "", nonce, first, proof, expected );
            }
            if( ok )
            {
               HB_SIZE proofLen = strlen( proof );
               if( ( scramField - ( szData + LETO_MSGSIZE_LEN ) ) + 3 + proofLen +
                   strlen( scramField + 3 + strlen( nonce ) ) + 1 >= sizeof( szData ) - LETO_MSGSIZE_LEN )
                  ok = HB_FALSE;
               else
               {
                  memmove( scramField + 3 + proofLen, scramField + 3 + strlen( nonce ),
                           strlen( scramField + 3 + strlen( nonce ) ) + 1 );
                  memcpy( scramField, "S2:", 3 );
                  memcpy( scramField + 3, proof, proofLen );
                  ulLen = strlen( szData + LETO_MSGSIZE_LEN );
                  HB_PUT_LE_UINT32( szData, ulLen );
                  ok = leto_DataSendRecv( pConnection, szData + LETO_MSGSIZE_LEN, ulLen ) != 0;
               }
            }
            memset( proof, 0, sizeof( proof ) );
            if( ok )
            {
               char * sig;
               ptr = leto_firstchar( pConnection );
               sig = strstr( ptr, ";scram:" );
               if( sig )
               {
                  char * endSig = strchr( sig + 7, ';' );
                  if( endSig && endSig - ( sig + 7 ) == 44 )
                  {
                     char received[ LETO_SCRAM_B64_SIZE ];
                     memcpy( received, sig + 7, 44 );
                     received[ 44 ] = 0;
                     ok = leto_scramEqual( received, expected );
                  }
                  else
                     ok = ! strcmp( expected, "none" ) && endSig && endSig - ( sig + 7 ) == 4 &&
                          ! strncmp( sig + 7, "none", 4 );
               }
               else
                  ok = HB_FALSE;
            }
            memset( expected, 0, sizeof( expected ) );
            if( ! ok )
            {
               pConnection->iConnectRes = LETO_ERR_LOGIN;
               LetoConnectionClose( pConnection );
               return;
            }
         }
#endif
         if( ! strncmp( ptr, "ACC", 3 ) )
            pConnection->iConnectRes = LETO_ERR_ACCESS;
         else
         {
            char * pName = strchr( ptr, ';' );

            if( pName != NULL && ( pName - ptr ) >= 3 )
            {
               memcpy( pConnection->szAccess, ptr, ( pName - ptr > 3 ) ? 3 : pName - ptr );
               ptr = pName + 1;
               if( ( pName = strchr( ptr, ';' ) ) != NULL )
               {
                  pConnection->szVerHarbour = ( char * ) hb_xgrab( pName - ptr + 1 );
                  memcpy( pConnection->szVerHarbour, ptr, pName - ptr );
                  pConnection->szVerHarbour[ pName - ptr ] = '\0';

                  if( *( ptr = pName + 1 ) != '\0' )
                  {
                     unsigned int uiMemoType, uiMemoBlocksize, uiLockScheme;
                     unsigned int uiServerPort, uiSrvMode, uiLowerCase, uiAutOrder;
                     char *       ptr2 = pName + 1, * pRest;

                     while( *ptr2 != ';' )
                        ptr2++;
                     *ptr2++ = '\0';

                     memcpy( pConnection->szDriver, pName + 1, ptr2 - ( pName + 2 ) );
                     pConnection->szDriver[ ptr2 - ( pName + 2 ) ] = '\0';
                     pConnection->uiDriver = ( strstr( pConnection->szDriver, "NTX" ) != NULL ) ? 1 : 0;

                     pRest = ptr2;
                     sscanf( ptr2, "%u;%u;%u;%u;%u;%u;%u",
                             &uiMemoType, &uiMemoBlocksize, &uiLockScheme,
                             &uiServerPort, &uiAutOrder, &uiSrvMode, &uiLowerCase );

                     pConnection->uiLockSchemeExtend = ( HB_USHORT ) uiLockScheme;  /* extended or normal */
                     pConnection->uiMemoType = ( HB_USHORT ) uiMemoType;
                     pConnection->uiMemoBlocksize = ( HB_USHORT ) uiMemoBlocksize;
                     pConnection->iServerPort = uiServerPort;  /* port at server side, after accept() */
                     pConnection->uiServerMode = ( HB_USHORT ) uiSrvMode;
                     pConnection->fLowerCase = uiLowerCase ? HB_TRUE : HB_FALSE;

                     /* "kit:<id>;" is missing in the answer of older servers */
                     if( ( ptr2 = strstr( ptr2, ";kit:" ) ) != NULL )
                     {
                        char * pEnd = strchr( ptr2 += 5, ';' );

                        if( pEnd != NULL )
                        {
                           HB_SIZE nLen = pEnd - ptr2;

                           if( nLen >= sizeof( pConnection->szKit ) )
                              nLen = sizeof( pConnection->szKit ) - 1;
                           memcpy( pConnection->szKit, ptr2, nLen );
                           pConnection->szKit[ nLen ] = '\0';
                        }
                     }

                     /* "ahead:<BottomPrefetch><OpenBag><ExistsUse>;", 1 for one switched on in letodb.ini;
                        missing in the answer of older servers. The environment has priority. */
                     if( ( ptr2 = strstr( pRest, ";ahead:" ) ) != NULL && ptr2[ 7 ] && ptr2[ 8 ] )
                     {
                        pConnection->fBottomPrefetch = leto_EnvSwitch( "LETO_BOTTOM_PREFETCH", ptr2[ 7 ] == '1' );
                        pConnection->fOpenBag = leto_EnvSwitch( "LETO_OPEN_BAG", ptr2[ 8 ] == '1' );
                        pConnection->fExistsUse = leto_EnvSwitch( "LETO_EXISTS_USE", ptr2[ 9 ] == '1' );
                     }

                     /* now the second socket for errors if MT is supported */
#ifndef LETO_NO_THREAD
      #ifdef LETO_CLIENTLOG
                     leto_clientlog( NULL, 0,
                                     "DEBUG: multithread want %d can %d",
                                     ( int ) fZombieCheck,
                                     ( int ) hb_vmIsMt() );
      #endif
                     fZombieCheck = ( fZombieCheck && hb_vmIsMt() );

                     if( fZombieCheck )
                     {
                           pConnection->hSocketErr =
                           leto_ipConnect( szAddr, iPort + 1, LETO_ERRSOCK_TIMEOUT, NULL );

                           if( pConnection->hSocketErr == HB_NO_SOCKET )
                           {
                                 pConnection->iConnectRes = LETO_ERR_SOCKET;

#ifdef LETO_CLIENTLOG
                                 leto_clientlog( NULL, 0, "%s",
                                                 "ERROR: creating second socket failed" );
#endif
                     }
                           else
                     {
                        HB_BOOL fRefused = HB_FALSE;

                        /* intro for error socket is different */
                                 ulLen = eprintf( szData + LETO_MSGSIZE_LEN,
                                                  "%c;%d;%s:%d",
                                         LETOCMD_intro,
                                         pConnection->iServerPort,
                                         pConnection->pAddr,
                                         pConnection->iPort );
#if defined( LETO_AUTH )
                                 if( pConnection->pAuth )
                                 {
                                       unsigned char aTag[ LETO_AUTH_TAG ];
                                       char          szTag[ LETO_AUTH_TAG * 2 + 1 ] = { 0 };

                                       leto_pAuthApi->hello( ( LETOAUTH * ) pConnection->pAuth, pConnection->iServerPort, 0, aTag );
                                       leto_byte2hexchar( ( const char * ) aTag, LETO_AUTH_TAG, szTag );
                                       ulLen = eprintf( szData + LETO_MSGSIZE_LEN, "%c;%d;%s;",
                                                        LETOCMD_intro, pConnection->iServerPort, szTag );
                                 }
#endif

                        HB_PUT_LE_UINT32( szData, ulLen );

                                 fUnsure = HB_TRUE;
                                 if( hb_socketSend( pConnection->hSocketErr,
                                       szData,
                                       ulLen + LETO_MSGSIZE_LEN,
                                       0, -1 ) !=
                                       ( long ) ( ulLen + LETO_MSGSIZE_LEN ) )
                        {
                                       pConnection->iConnectRes = LETO_ERR_SOCKET;

#ifdef LETO_CLIENTLOG
                                       leto_clientlog( NULL, 0, "%s",
                                                       "ERROR with send to error-socket" );
#endif
                           }
                                 else if( ! leto_RecvSecond( pConnection, &fRefused ) )
                                 {
                                       fUnsure = ! fRefused;
                                       pConnection->iConnectRes = LETO_ERR_SOCKET;

                                       #ifdef LETO_CLIENTLOG
                                       leto_clientlog( NULL, 0, "%s",
                                                       "leto_elch() error after errsock intro send" );
                                       #endif
                                 }
   #if ! defined( HB_OS_WIN )
                                 else if( ! hb_fsPipeCreate( pConnection->hSockPipe ) )
                                 {
                                       pConnection->iConnectRes = LETO_ERR_SOCKET;

                                       #ifdef LETO_CLIENTLOG
                                       leto_clientlog( NULL, 0, "%s",
                                                       "ERROR: creating auxiliary pipe failed" );
   #endif
                           }
#endif
                        else
                        {
                                       LETOELCHDATA * pData =
                                       ( LETOELCHDATA * )
                                       hb_xgrab( sizeof( LETOELCHDATA ) );

                                       pData->hSocket = pConnection->hSocketErr;
                                       pData->hPipe = pConnection->hSockPipe[ 0 ];
                                       pData->piStop = &pConnection->iElchStop;
                                       pData->pAuth = pConnection->pAuth;
                                       pConnection->iElchStop = 0;
                                       pData->uiConnection = pConnection->iConnection;

                                       pConnection->hThread = hb_threadCreate(
                                             &pConnection->hThreadID,
                                             leto_elch,
                                             ( void * ) pData );

                                       if( ! pConnection->hThread )
                                       {
                                             hb_xfree( pData );
                                             pConnection->iConnectRes = LETO_ERR_SOCKET;

#ifdef LETO_CLIENTLOG
                                             leto_clientlog( NULL, 0, "%s",
                                                             "ERROR: creating auxiliary thread failed" );
#endif
                        }
                     }
                           }

                           /* The error socket is optional: over a VPN or WAN the
                              server's port+1 is often firewalled or slow to answer.
                              Continue on the main connection without it instead of
                              failing the whole login. */
                           if( pConnection->iConnectRes == LETO_ERR_SOCKET )
                           {
                                 leto_ErrSocketRelease( pConnection );
                                 pConnection->iConnectRes = 0;
                                 /* The server may have registered the second socket after
                                    we gave it up. Then it would send no answer to a flush,
                                    for which we would wait for ever. So start again with a
                                    new connection, for which it never hears of a second. */
                                 if( fUnsure )
                                 {
                                       void * pOwner = pConnection->pOwner;
#if defined( LETO_AUTH )
                                       void * pLogin = pConnection->pAuthLogin;
                                       void * pAuth = NULL;

                                       /* the login lives at the server as long as it has a connection:
                                          join it with the new one before the old one ends */
                                       if( pLogin )
                                       {
                                             HB_SOCKET hNew = leto_ipConnect( szAddr, iPort, iTimeOut, NULL );

                                             leto_pAuthApi->addref( ( LETOAUTHLOGIN * ) pLogin );
                                             if( hNew != HB_NO_SOCKET )
                                             {
                                                   hb_vmUnlock();
                                                   pAuth = leto_pAuthApi->join( ( LETOAUTHLOGIN * ) pLogin, hNew, LETO_AUTH_T_HANDSHAKE );
                                                   hb_vmLock();
                                                   if( ! pAuth )
                                                         hb_socketClose( hNew );
                                             }
                                       }
#endif

                                       LetoConnectionClose( pConnection );
                                       pConnection->pOwner = pOwner;
#if defined( LETO_AUTH )
                                       pConnection->pAuth = pAuth;
                                       pConnection->pAuthLogin = pLogin;
#endif
                                       LetoConnectionOpen( pConnection, szAddr, iPort, szUser, szPass,
                                                           iTimeOut, HB_FALSE );
                                       return;
                                 }
#ifdef LETO_CLIENTLOG
                                 leto_clientlog( NULL, 0, "%s",
                                                 "WARN: error socket unavailable, continuing without it" );
#endif
                           }
                     }
                     #else
                     fZombieCheck = HB_FALSE;
                     #endif
                  }
                  else
                     pConnection->iConnectRes = LETO_ERR_PROTO;
               }
               else
                  pConnection->iConnectRes = LETO_ERR_PROTO;
            }
            else
               pConnection->iConnectRes = LETO_ERR_PROTO;
         }
      }
   }
   else
      pConnection->iConnectRes = LETO_ERR_SOCKET;

   if( ! pConnection->iConnectRes )
      leto_LoginKeep( pConnection, szUser, szPass );
}

static LETOCONNECTION * leto_ConnectionNew( const char * szAddr, int iPort, const char * szUser, const char * szPass, int iTimeOut, HB_BOOL fZombieCheck, void * pAuth, void * pLogin, int iLine )
{
#ifdef LETO_POOL_TSD
   LETOPOOL *       pLetoPool = ( LETOPOOL * ) hb_stackGetTSD( &s_TSData );
#endif
   LETOCONNECTION * pConnection;
   unsigned int     ui, uiLast = 0;
#if defined( LETO_CONNECTION_LOCKING )
   LETOCONNECTION * pSource = NULL;
   char *           szLoginUser = NULL;
   char *           szLoginPass = NULL;
   HB_USHORT        uiLoginPass = 0;

   /* without a login use the one of the application, if it has one at this server */
   if( ! ( szUser && *szUser ) && ! ( szPass && *szPass ) && ! s_fSharedPool )
      pSource = leto_LoginSource( szAddr, iPort );
   if( pSource )
   {
      if( pSource->szLoginUser )
         szUser = szLoginUser = leto_strdup( pSource->szLoginUser );
      if( pSource->pLoginPass )
      {
         uiLoginPass = pSource->uiLoginPass;
         szLoginPass = ( char * ) hb_xgrabz( uiLoginPass + 1 );
         leto_LoginMask( pSource, szLoginPass, pSource->pLoginPass, uiLoginPass );
         szPass = szLoginPass;
      }
   }
#endif

#ifdef LETO_POOL_TSD

   for( ui = 0; ui < pLetoPool->uiConnCount; ui++ )
   {
      if( ! pLetoPool->letoConnPool[ ui ].pAddr )
         break;
   }
   if( ui == pLetoPool->uiConnCount )
   {
      if( pLetoPool->pCurrentConn )
         uiLast = pLetoPool->pCurrentConn->iConnection + 1;
      pLetoPool->letoConnPool = ( LETOCONNECTION * ) hb_xrealloc( pLetoPool->letoConnPool, sizeof( LETOCONNECTION ) * ( pLetoPool->uiConnCount + 1 ) );
      memset( pLetoPool->letoConnPool + ui, 0, sizeof( LETOCONNECTION ) );
      pLetoPool->uiConnCount++;
      if( uiLast )
         pLetoPool->pCurrentConn = pLetoPool->letoConnPool + uiLast - 1;
   }
   pConnection = pLetoPool->letoConnPool + ui;
   memset( pConnection, 0, sizeof( LETOCONNECTION ) );

#else

   for( ui = 0; ui < s_uiConnCount; ui++ )
   {
      if( ! s_letoConnPool[ ui ].pAddr && ! s_letoConnPool[ ui ].pOwner )
         break;
   }

   if( ui == s_uiConnCount )
   {
      if( ui >= LETO_POOL_CAPACITY )
      {
#if defined( LETO_CONNECTION_LOCKING )
         if( szLoginUser )
            hb_xfree( szLoginUser );
         if( szLoginPass )
         {
            leto_Wipe( szLoginPass, uiLoginPass );
            hb_xfree( szLoginPass );
         }
#endif
#if defined( LETO_AUTH )
         if( pAuth )
         {
            HB_SOCKET hSocket = leto_pAuthApi->socket( ( LETOAUTH * ) pAuth );

            leto_pAuthApi->close( ( LETOAUTH * ) pAuth );
            leto_pAuthApi->release( ( LETOAUTHLOGIN * ) pLogin );
            hb_socketClose( hSocket );
         }
#endif
         return NULL;
      }
      if( s_pCurrentConn )
         uiLast = s_pCurrentConn->iConnection + 1;
      s_uiConnCount++;
      if( uiLast )
         s_pCurrentConn = s_letoConnPool + uiLast - 1;
   }
   pConnection = s_letoConnPool + ui;
   memset( pConnection, 0, sizeof( LETOCONNECTION ) );
#if defined( LETO_CONNECTION_LOCKING )
   ++s_connGeneration[ ui ];
   if( ! s_fSharedPool )
      pConnection->pOwner = hb_stackGetTSD( &s_threadConn );
#endif

#endif

   /* Initialize descriptors before attempting to connect */
   pConnection->hSocket = HB_NO_SOCKET;
   pConnection->hSocketErr = HB_NO_SOCKET;
   pConnection->hSockPipe[ 0 ] = FS_ERROR;
   pConnection->hSockPipe[ 1 ] = FS_ERROR;

   if( iTimeOut == 0 )
   {
      iTimeOut = LETO_DEFAULT_TIMEOUT;  /* two minutes */
   }
   pConnection->iConnection = ui;
   pConnection->fZombieCheck = fZombieCheck;
   pConnection->pAuth = pAuth;
   pConnection->pAuthLogin = pLogin;
   pConnection->iLine = iLine;
   LetoConnectionOpen( pConnection, szAddr, iPort, szUser, szPass, iTimeOut, fZombieCheck );
#if defined( LETO_CONNECTION_LOCKING )
   if( szLoginUser )
      hb_xfree( szLoginUser );
   if( szLoginPass )
   {
      leto_Wipe( szLoginPass, uiLoginPass );
      hb_xfree( szLoginPass );
   }
#endif

   if( pConnection->iConnectRes )
   {
#ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "ERROR LetoConnectionNew(%d)", pConnection->iConnectRes );
#endif
#if defined( LETO_CONNECTION_LOCKING ) && ! defined( LETO_POOL_TSD )
      ( ( LETOTHREADCONN * ) hb_stackGetTSD( &s_threadConn ) )->iConnectRes = pConnection->iConnectRes;
#endif
      LetoConnectionClose( pConnection );
      return NULL;
   }
   leto_ConnectResult( 0 );
   return pConnection;
}

LETOCONNECTION * LetoConnectionNew( const char * szAddr, int iPort, const char * szUser, const char * szPass, int iTimeOut, HB_BOOL fZombieCheck )
{
   return leto_ConnectionNew( szAddr, iPort, szUser, szPass, iTimeOut, fZombieCheck, NULL, NULL, 0 );
}

#if defined( LETO_AUTH )
/* the login by auth:// is completed, both pointers belong to the connection from now on */
LETOCONNECTION * LetoConnectionNewAuth( void * pAuth, void * pLogin, const char * szAddr, int iPort )
{
   LETOCONNECTION * pConnection = NULL;

   if( szAddr && *szAddr )
      pConnection = leto_ConnectionNew( szAddr, iPort, NULL, NULL, 0, LETO_USE_THREAD, pAuth, pLogin, 0 );
   return pConnection;
}
#endif

/* close, to open again to the given server: a login by auth:// is kept to join it again,
   that works while the program has another connection in it */
void LetoConnectionReset( LETOCONNECTION * pConnection, const char * szAddr, int iPort )
{
   HB_BOOL fSame = pConnection->pAddr && ! strcmp( pConnection->pAddr, szAddr ) && pConnection->iPort == iPort;
#if defined( LETO_AUTH )
   void *  pLogin = NULL;

   if( pConnection->pAuthLogin && fSame )
      pLogin = leto_pAuthApi->addref( ( LETOAUTHLOGIN * ) pConnection->pAuthLogin );
#endif
   if( ! fSame )
      pConnection->iLine = 0;  /* another server, tls:// or tcp:// was not said for it */
   LetoConnectionClose( pConnection );
#if defined( LETO_AUTH )
   pConnection->pAuthLogin = pLogin;
#endif
}

HB_ERRCODE LetoDbCloseAll( LETOCONNECTION * pConnection )
{
   char szData[ 4 ];

   eprintf( szData, "%c;", LETOCMD_closall );
   if( ! leto_SendRecv2( pConnection, szData, 3, 1021 ) )
      return HB_FAILURE;
   else
      return HB_SUCCESS;
}

void leto_SqlForgetAreas( LETOCONNECTION * pConnection )
{
   LETOSQLAREA * pArea = pConnection->pSqlAreas;
   while( pArea )
   {
      LETOSQLAREA * pNext = pArea->pNext;
      hb_xfree( pArea->szKey );
      hb_xfree( pArea );
      pArea = pNext;
   }
   pConnection->pSqlAreas = NULL;
   pConnection->fSqlRollbackOnly = HB_FALSE;
   pConnection->pTransOwner = NULL;
}

/* called from both version with 'LETO_NO_MT' and without MT */
void LetoConnectionClose( LETOCONNECTION * pConnection )
{
   leto_SqlForgetAreas( pConnection );
      #ifndef LETO_NO_THREAD

      /* Wake up and terminate the auxiliary thread before releasing resources */
      if( pConnection->hThread )
      {
            HB_BOOL fJoined;

            if( pConnection->hSockPipe[ 1 ] != FS_ERROR )
            {
                  const char cToPipe[ 1 ] = { ' ' };

                  hb_fsPipeWrite( pConnection->hSockPipe[ 1 ],
                                  cToPipe, 1, 0 );
            }

            pConnection->iElchStop = 1;
            /* Interrupt a pending socket receive or send */
            if( pConnection->hSocketErr != HB_NO_SOCKET )
            {
                  hb_socketShutdown( pConnection->hSocketErr,
                                     HB_SOCKET_SHUT_RDWR );
            }
                  hb_vmUnlock();
            fJoined = hb_threadJoin( pConnection->hThread );
            hb_vmLock();

            if( ! fJoined )
            {
                  /* Do not release resources still possibly used by the thread */
                  fprintf( stderr, "LETO: auxiliary thread join failed\n" );
                  fflush( stderr );
                  abort();
            }

            pConnection->hThread = 0;
            pConnection->hThreadID = 0;
      }

      /* The auxiliary thread is no longer using these descriptors */
      if( pConnection->hSocketErr != HB_NO_SOCKET )
      {
            hb_socketShutdown( pConnection->hSocketErr,
                               HB_SOCKET_SHUT_RDWR );
            hb_socketClose( pConnection->hSocketErr );
            pConnection->hSocketErr = HB_NO_SOCKET;
      }

      if( pConnection->hSockPipe[ 1 ] != FS_ERROR )
      {
            hb_fsClose( pConnection->hSockPipe[ 1 ] );
            pConnection->hSockPipe[ 1 ] = FS_ERROR;
      }

      if( pConnection->hSockPipe[ 0 ] != FS_ERROR )
      {
            hb_fsClose( pConnection->hSockPipe[ 0 ] );
            pConnection->hSockPipe[ 0 ] = FS_ERROR;
      }

      #endif  /* LETO_NO_THREAD */

   if( pConnection->pAddr )
   {
      hb_xfree( pConnection->pAddr );
      pConnection->pAddr = NULL;
   }

   if( pConnection->pAddrDNS )
   {
      hb_xfree( pConnection->pAddrDNS );
      pConnection->pAddrDNS = NULL;
   }

   if( pConnection->szVerHarbour )
   {
      hb_xfree( pConnection->szVerHarbour );
      pConnection->szVerHarbour = NULL;
   }

   leto_cryptReset( HB_FALSE );

#if defined( LETO_AUTH )
   if( pConnection->pAuth )
   {
      leto_pAuthApi->close( ( LETOAUTH * ) pConnection->pAuth );
      pConnection->pAuth = NULL;
   }
   if( pConnection->pAuthLogin )
   {
      leto_pAuthApi->release( ( LETOAUTHLOGIN * ) pConnection->pAuthLogin );
      pConnection->pAuthLogin = NULL;
   }
#endif
#if defined( LETO_TLS )
   leto_tlsClose( pConnection->pTls );
   pConnection->pTls = NULL;
#endif
   if( pConnection->hSocket != HB_NO_SOCKET )
   {
            hb_socketShutdown( pConnection->hSocket,
                               HB_SOCKET_SHUT_RDWR );
      hb_socketClose( pConnection->hSocket );
      pConnection->hSocket = HB_NO_SOCKET;
   }

   if( pConnection->zstream )
   {
#ifdef USE_LZ4
      hb_lz4netClose( ( PHB_LZ4NET ) pConnection->zstream );
#else
      hb_znetClose( pConnection->zstream );
#endif
      pConnection->zstream = NULL;
   }

   if( pConnection->szBuffer )
   {
      hb_xfree( pConnection->szBuffer );
      pConnection->szBuffer = NULL;
   }
   leto_BagForget( pConnection );
   leto_UseFree( pConnection );
   leto_LoginForget( pConnection );

   if( pConnection->pCdpTable )
   {
      PCDPSTRU pNext = pConnection->pCdpTable, pCdps;

      while( pNext )
      {
         pCdps = pNext;
         hb_xfree( pCdps->szClientCdp );
         hb_xfree( pCdps->szServerCdp );
         pNext = pCdps->pNext;
         hb_xfree( pCdps );
      }

      pConnection->pCdpTable = NULL;
   }

   if( pConnection->szTransBuffer )
   {
      hb_xfree( pConnection->szTransBuffer );
      pConnection->szTransBuffer = NULL;
   }

   if( pConnection->pTransList )
   {
      hb_xfree( pConnection->pTransList );
      pConnection->pTransList = NULL;
   }

   if( pConnection->pTransAppend )
   {
      hb_xfree( pConnection->pTransAppend );
      pConnection->pTransAppend = NULL;
   }
   leto_FreeLockedAppends( pConnection );

   if( pConnection->pBufCrypt )
   {
      hb_xfree( pConnection->pBufCrypt );
      pConnection->pBufCrypt = NULL;
   }
   pConnection->pOwner = NULL;  /* last, now the slot is free */
}

/* unused */
unsigned int LetoConnectionInfo( LETOCONNECTION * pConnection, unsigned int * iError, unsigned int * iZipLevel, char * szVersion )
{
   if( ! pConnection )
      return 1;

   if( iError )
   {
      *iError = pConnection->iError;
   #ifndef LETO_NO_THREAD
      if( ! pConnection->iError && pConnection->hSocketErr != HB_NO_SOCKET && leto_hasDelayedError() )
         *iError = 1111;
   #endif
   }
   if( iZipLevel )
      *iZipLevel = pConnection->iZipRecord;
   if( szVersion )
      leto_strncpy( szVersion, pConnection->szVersion, 23 );

   return 0;
}

static const char * leto_AddFields( LETOTABLE * pTable, HB_USHORT uiFields, const char * szFields )
{
   HB_USHORT    uiCount;
   unsigned int uiLen;
   const char * ptr = szFields;
   const char * ptrStart;
   char         cType;
   LETOFIELD *  pField;

   pTable->uiFieldExtent = uiFields;
   pTable->uiRecordLen = 1;
   if( uiFields )
   {
      pTable->pFieldOffset = ( unsigned int * ) hb_xgrab( uiFields * sizeof( unsigned int ) );
      pTable->pFieldUpd = ( HB_BYTE * ) hb_xgrabz( uiFields * sizeof( HB_BYTE ) );
      pTable->pFieldIsBinary = ( HB_BYTE * ) hb_xgrabz( uiFields * sizeof( HB_BYTE ) );

      /* no hb_xgrabz() as every item is guaranteed filled below */
      pTable->pFields = ( LETOFIELD * ) hb_xgrab( sizeof( LETOFIELD ) * uiFields );
   }

   for( uiCount = 0; uiCount < uiFields; uiCount++ )
   {
      pField = pTable->pFields + uiCount;
      ptrStart = ptr;
      while( *ptr && *ptr++ != ';' )
         ;
      uiLen = ptr - ptrStart - 1;
      if( uiLen > ( unsigned int ) pTable->uiFieldNameLength )
      {
         uiLen = HB_MIN( uiLen, HB_SYMBOL_NAME_LEN );
         pTable->uiFieldNameLength = HB_SYMBOL_NAME_LEN;
      }
      memcpy( pField->szName, ptrStart, uiLen );
      pField->szName[ uiLen ] = '\0';

      cType = *ptr;
      switch( cType )
      {
         case 'C':
            pField->uiType = HB_FT_STRING;
            break;
         case 'N':
            pField->uiType = HB_FT_LONG;
            break;
         case 'L':
            pField->uiType = HB_FT_LOGICAL;
            break;
         case 'D':
            pField->uiType = HB_FT_DATE;
            break;
         case 'M':
            pField->uiType = HB_FT_MEMO;
            pTable->fHaveMemo = HB_TRUE;
            break;
         case 'W':
            pField->uiType = HB_FT_BLOB;
            pTable->fHaveMemo = HB_TRUE;
            break;
         case 'P':
            pField->uiType = HB_FT_IMAGE;
            pTable->fHaveMemo = HB_TRUE;
            break;
         case 'G':
            pField->uiType = HB_FT_OLE;
            pTable->fHaveMemo = HB_TRUE;
            break;
         case 'V':
            pField->uiType = HB_FT_ANY;
            break;
         case 'I':
         case '2':
         case '4':
            pField->uiType = HB_FT_INTEGER;
            break;
         case 'F':
            pField->uiType = HB_FT_FLOAT;
            break;
         case 'Y':
            pField->uiType = HB_FT_CURRENCY;
            break;
         case '8':
         case 'B':
            pField->uiType = HB_FT_DOUBLE;
            break;
         case '=':
            pField->uiType = HB_FT_MODTIME;
            pTable->fHaveAutoinc = HB_TRUE;
            pTable->fModStamp = HB_TRUE;
            break;
         case '@':
            pField->uiType = HB_FT_TIMESTAMP;
            break;
         case 'T':
            pField->uiType = HB_FT_TIME;
            break;
         case '^':
            pField->uiType = HB_FT_ROWVER;
            pTable->fHaveAutoinc = HB_TRUE;
            pTable->fModStamp = HB_TRUE;
            break;
         case '+':
            pField->uiType = HB_FT_AUTOINC;
            pTable->fHaveAutoinc = HB_TRUE;
            break;
         case 'Q':
            pField->uiType = HB_FT_VARLENGTH;
            break;
         case 'Z':
            pField->uiType = HB_FT_CURDOUBLE;
            break;
         /* case '\x1A':   unicode HB_FT_STRING, len / 2 */
         /* case '\x1B':   unicode HB_FT_VARLENGTH, len / 2 - 1 */
         case '\x1C':
            pField->uiType = HB_FT_MEMO;
            pTable->fHaveMemo = HB_TRUE;
            pField->uiFlags |= HB_FF_UNICODE;
            break;
         default:  /* ToDo -- we should throw an error */
            pField->uiType = HB_FT_NONE;
            break;
      }

      pField->uiFlags = 0;
      /* extended field attributes after a ':' */
      if( *( ++ptr ) == ':' )
      {
         ptr++;
         while( *ptr != ';' )
         {
            switch( *ptr++ )
            {
#if ! defined( __HARBOUR30__ )
               case '+':
                  pField->uiFlags |= HB_FF_AUTOINC;
                  pTable->fHaveAutoinc = HB_TRUE;
                  break;
#endif
               case 'B':
                  pField->uiFlags |= HB_FF_BINARY;
                  break;

               case 'E':
                  pField->uiFlags |= HB_FF_ENCRYPTED;
                  break;

               case 'N':
                  pField->uiFlags |= HB_FF_NULLABLE;
                  break;

               case 'U':
                  pField->uiFlags |= HB_FF_UNICODE;
#if 0  /* ToDo ? unicode support */
                  pTable->fHaveBinary = HB_TRUE;
#endif
                  break;

               case 'Z':
                  pField->uiFlags |= HB_FF_COMPRESSED;
                  break;
            }
         }
      }
      else
      {
         while( *ptr != ';' )
            ptr++;
      }
      ptr++;
      pField->uiLen = ( HB_USHORT ) atoi( ptr );
      if( cType == 'T' && pField->uiLen == 8 )
         pField->uiType = HB_FT_DATETIME;
      if( leto_IsBinaryField( pField->uiType, pField->uiLen ) )
      {
         pTable->fHaveBinary = HB_TRUE;
         pTable->pFieldIsBinary[ uiCount ] = HB_TRUE;
         if( pField->uiType == HB_FT_ANY && pField->uiLen >= 6 )
            pTable->fHaveMemo = HB_TRUE;
      }

      pTable->pFieldOffset[ uiCount ] = pTable->uiRecordLen;
      pTable->uiRecordLen += pField->uiLen;
      while( *ptr++ != ';' )
         ;
      pField->uiDec = ( HB_USHORT ) atoi( ptr );
      while( *ptr++ != ';' )
         ;
   }

   return ptr;
}

#ifdef LETO_SMBSERVER
static HB_BOOL LetoSetExclConn( LETOCONNECTION * pConnection )
{
   HB_BOOL fValid = HB_FALSE;

   HB_GC_LOCKE();

   if( ! s_pExclusiveConn && *s_szSMBServer )
   {
      LETOCONNECTION * pFoundConn;
      const char * szSrv = NULL;
      char *       szIP = NULL;
      const char * szOldAddr = pConnection ? pConnection->pAddr : NULL;
      const int    iOldPort = pConnection? pConnection->iPort : 0;

      HB_GC_UNLOCKE();

      if( atoi( s_szSMBServer ) == 0 )  /* DNS name */
      {
         szIP = hb_socketResolveAddr( s_szSMBServer, HB_SOCKET_AF_INET );
         if( szIP )
            szSrv = szIP;
      }

      if( ! szSrv )
         szSrv = s_szSMBServer;
      pFoundConn = leto_ConnectionFind( szSrv, s_iSMBPort );

      HB_GC_LOCKE();

      if( pFoundConn )
      {
         fValid = HB_TRUE;
         s_pExclusiveConn = pFoundConn;
         if( szOldAddr )
            leto_ConnectionFind( szOldAddr, iOldPort );  /* reset current connection */
      }

      #ifdef LETO_CLIENTLOG
         if( ! s_pExclusiveConn )
            leto_clientlog( NULL, 0, "LetoSetExclConn() failed to find connection! " );
      #endif

      if( szIP )
         hb_xfree( szIP );
   }
   else if( s_pExclusiveConn )
      fValid = HB_TRUE;

   HB_GC_UNLOCKE();

   return fValid;
}

void LetoSetExclAddr( const char * szServer, int iPort, LETOCONNECTION * pConnection )
{
   leto_strncpy( s_szSMBServer, szServer, 41 );
   s_iSMBPort = iPort;
   if( pConnection )
      LetoSetExclConn( pConnection );
}
#endif

void LetoDbCreateAlias( const char * szFile, char * szAlias )
{
   const char * ptrBeg, * ptrEnd, *ptrWin;
   const char   cUpperDiff = 'a' - 'A';  /* 32 */
   char * ptr;

   ptrEnd = strrchr( szFile, '.' );
   if( ! ptrEnd || ( ptrEnd > szFile && *( ptrEnd - 1 ) == '.' ) )  /* .. */
       ptrEnd = szFile + strlen( szFile );

   ptrBeg = strchr( szFile, ':' );
   if( ptrBeg )  /* mem:... */
   {
      const char * ptrTmp;

      ptrBeg++;
      ptrTmp = strrchr( szFile, '/' );
      ptrWin = strrchr( szFile, '\\' );
      if( ptrWin )
      {
         if( ( ! ptrTmp || ptrWin > ptrTmp ) )
            ptrTmp = ptrWin;
      }
      if( ptrTmp )
      {
         if( ++ptrTmp > ptrBeg )
            ptrBeg = ptrTmp;
      }
   }
   else
   {
      ptrBeg = strrchr( szFile, '/' );
      ptrWin = strrchr( szFile, '\\' );
      if( ptrWin )
      {
         if( ! ptrBeg || ptrWin > ptrBeg )
            ptrBeg = ptrWin;
      }
      if( ! ptrBeg )
         ptrBeg = szFile;
      else
         ptrBeg++;
   }

   /* convert to upper case */
   ptr = szAlias;
   ptrEnd = ptr + ( ( ( ptrEnd - ptrBeg ) < ( HB_RDD_MAX_ALIAS_LEN ) ) ?
                      ( ptrEnd - ptrBeg ) : ( HB_RDD_MAX_ALIAS_LEN ) );
   while( ptr < ptrEnd )
   {
      if( *ptrBeg >= 'a' && *ptrBeg <= 'z' )
         *ptr++ = *ptrBeg++ - cUpperDiff;
      else
      {
         if( ( *ptr++ = *ptrBeg++ ) == '\0' )
            break;
      }
   }
   *ptr = '\0';
}

LETOTABLE * LetoDbCreateTable( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias,
                               const char * szFields, unsigned int uiArea, const char * szCdpage, HB_BOOL fTemporary )
{
   LETOCONNECTION * pCallerConn = pConnection;
   LETOTABLE *   pTable;
   char *        szData;
   const char *  ptr = szFields;
   char *        ptrTmp;
   HB_USHORT     uiFields = 0;
   unsigned long ulLen;
   char          szNewAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];

#ifdef LETO_SMBSERVER

   if( LetoSetExclConn( pConnection ) )
      pConnection = s_pExclusiveConn;
   else
      return NULL;

   #ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "LetoDbCreateTable() redirect to server %s:%d", pConnection->pAddr, pConnection->iPort );
   #endif
#endif

   /* count and low verify field definitions */
   while( *ptr )
   {
      if( *ptr++ == ';' )
         ++uiFields;
   }
   if( uiFields < 4 || uiFields % 4 )
   {
      pConnection->iError = 1;
      return NULL;
   }
   else
      uiFields /= 4;

   szData = ( char * ) hb_xgrab( strlen( szFields ) + 30 +        /* uiFields * 24 --> strlen() */
                                 HB_PATH_MAX + HB_RDD_MAX_ALIAS_LEN + HB_RDD_MAX_DRIVERNAME_LEN );
   if( ! szAlias || ! *szAlias )
   {
      if( ! szFile || ! *szFile )
         eprintf( szNewAlias, "TmpWA%u", uiArea );
      else
         LetoDbCreateAlias( szFile, szNewAlias );
   }
   else
      leto_strncpy( szNewAlias, szAlias, HB_RDD_MAX_ALIAS_LEN );

   ulLen = eprintf( szData, "%c;%s;%s;%s;%d;%s;%d;%d;%s;%d;%s;%s;%c;", LETOCMD_creat, szFile,
                    szNewAlias, pCallerConn->szDriver,
                    pCallerConn->uiMemoType,  pCallerConn->szMemoExt, pCallerConn->uiMemoBlocksize,
                    uiFields, szFields, uiArea, szCdpage ? szCdpage : "", hb_setGetDateFormat(),
                    fTemporary ? 'T' : 'F' );
   if( ! leto_DataSendRecv( pConnection, szData, ulLen ) )
   {
      hb_xfree( szData );
      return NULL;
   }
   hb_xfree( szData );

   ptr = pConnection->szBuffer;
   if( *ptr == '-' )
   {
      unsigned int  ui;

      if( ptr[ 4 ] == ':' )
         sscanf( ptr + 5, "%u-%d-", &ui, &pConnection->iError );
      else
         pConnection->iError = 1021;

#ifdef LETO_SMBSERVER
      if( pCallerConn && pCallerConn != pConnection )
         pCallerConn->iError = pConnection->iError;
#endif

      return NULL;
   }

   pTable = ( LETOTABLE * ) hb_xgrabz( sizeof( LETOTABLE ) );
   strcpy( pTable->szAlias, szNewAlias );
   pTable->uiConnection = pConnection->iConnection;
   pTable->iBufRefreshTime = pConnection->iBufRefreshTime;
   pTable->fShared = pTable->fReadonly = pTable->fEncrypted = HB_FALSE;
   pTable->fTemporary = fTemporary;
   pTable->fMemIO = strstr( szFile, "mem:" ) != NULL;
   pTable->uiChange = leto_TableChangeSlot( szFile );

   pTable->pLocksPos = NULL;
   pTable->ulLocksMax = pTable->ulLocksAlloc = 0;
   strcpy( pTable->szDriver, pConnection->szDriver );

   pTable->uiFieldNameLength = 10;
   leto_AddFields( pTable, uiFields, szFields );
   pTable->pRecord = ( HB_UCHAR * ) hb_xgrab( pTable->uiRecordLen + 1 );

   ptr = leto_firstchar( pConnection );
   pTable->hTable = strtoul( ptr, &ptrTmp, 10 );
   ptr = ++ptrTmp;
   if( *ptr == '1' )
      pTable->uiDriver = LETO_NTX;
   ptr += 2;

   /* update MemoType, MemoFileExt, MemoVersion, LockScheme .. */
   ptr = leto_ReadMemoInfo( pTable, ptr );

   /* for DBI_LASTUPDATE */
   pTable->lLastUpdate = strtoul( ptr, &ptrTmp, 10 );
   ptr = ++ptrTmp;

   leto_ParseRecord( pConnection, pTable, ptr );

   return pTable;
}

HB_ERRCODE LetoDbDrop( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName )
{
   LETOCONNECTION * pCallerConn = pConnection;
   char     szData[ ( 2 * HB_PATH_MAX ) + 16 ];
   HB_ULONG ulLen = eprintf( szData, "%c;%s;%s;%s;", LETOCMD_drop, szTFileName, szIFileName, pConnection->szMemoExt );

#ifdef LETO_SMBSERVER
   if( LetoSetExclConn( pConnection ) )
   {
      if( szTFileName && strstr( szTFileName, "mem:" ) != NULL )
         pConnection = s_pExclusiveConn;
   #ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "LetoDbExists() redirect to server %s:%d", pConnection->pAddr, pConnection->iPort );
   #endif
   }
   else
      return HB_FAILURE;
#endif

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *ptr == 'F' && *( ptr + 2 ) == '1' )
         pCallerConn->iError = EDBF_SHARED;
      else if( *ptr == 'T' )
         return HB_SUCCESS;
   }

   return HB_FAILURE;
}

/* dbExists() was answered with .T.: LetoUseLearn() looks if a USE follows */
static void leto_UseExists( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName )
{
   if( pConnection->szExists )
   {
      hb_xfree( pConnection->szExists );
      pConnection->szExists = NULL;
   }
   if( pConnection->fExistsUse && szTFileName && *szTFileName && ! ( szIFileName && *szIFileName ) )
   {
      pConnection->szExists = hb_strdup( szTFileName );
      pConnection->ulExistsSend = pConnection->ulSendCount;
   }
}

HB_ERRCODE LetoDbExists( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName )
{
   char     szData[ ( 2 * HB_PATH_MAX ) + 16 ];
   HB_ULONG ulLen = eprintf( szData, "%c;%s;%s;", LETOCMD_exists, szTFileName, szIFileName );

#ifdef LETO_SMBSERVER
   if( LetoSetExclConn( pConnection ) )
   {
      if( szTFileName && strstr( szTFileName, "mem:" ) != NULL )
         pConnection = s_pExclusiveConn;
   #ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "LetoDbExists() redirect to server %s:%d", pConnection->pAddr, pConnection->iPort );
   #endif
   }
   else
      return HB_FAILURE;
#endif

   if( leto_BagExists( pConnection, szIFileName && *szIFileName ? szIFileName : szTFileName ) )
      return HB_SUCCESS;

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
   {
      if( *( leto_firstchar( pConnection ) ) == 'T' )
      {
         leto_UseExists( pConnection, szTFileName, szIFileName );
         return HB_SUCCESS;
      }
   }

   return HB_FAILURE;
}

/* Bottom record prefetch.
   With LETOF_BOTTOMPREFETCH() the client asks the server to add the bottom
   record of the active order to the USE and ordListAdd answers, so a
   dbGoBottom() that follows can be answered without a round trip.
   The answer is used once, and only while all of these hold:
   - no request went to the server on this connection since it arrived
     (any write, lock, filter, scope or order change sends one),
   - the active order and SET DELETED are the ones it was taken with,
   - no transaction is active,
   - no other connection of this program has changed data since it was asked for,
   - it is not older than 100 ms, see leto_AheadFresh().
   OFF by default. On with Bottom_Prefetch = 1 in letodb.ini for all clients of the
   server. LETOF_BOTTOMPREFETCH(), or environment LETO_BOTTOM_PREFETCH=0/1 at the
   client, have priority over it, in this order. */
static HB_BOOL leto_EnvSwitch( const char * szName, HB_BOOL fDefault )
{
   char *  szEnv = hb_getenv( szName );
   HB_BOOL fOn = fDefault;

   if( szEnv )
   {
      if( *szEnv )
         fOn = ( *szEnv == '1' || *szEnv == 'T' || *szEnv == 't' || *szEnv == 'Y' || *szEnv == 'y' );
      hb_xfree( szEnv );
   }
   return fOn;
}

static void leto_BottomForget( LETOTABLE * pTable )
{
   if( pTable->pBottomRec )
   {
      hb_xfree( pTable->pBottomRec );
      pTable->pBottomRec = NULL;
   }
}

/* ptr points to the record that ends an answer of ulLen bytes in the connection
   buffer; a bottom record may follow it, marked with 'B' */
static void leto_BottomKeep( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * ptr, unsigned long ulLen )
{
   const char * ptrEnd = pConnection->szBuffer + ulLen;
   HB_ULONG     ulRecLen;

   leto_BottomForget( pTable );
   if( ! pConnection->fBottomPrefetch || ptr + 3 >= ptrEnd )
      return;
   ptr += HB_GET_LE_UINT24( ( const HB_BYTE * ) ptr ) + 3;  /* skip current record */
   if( ptr + 4 >= ptrEnd || *ptr != 'B' )
      return;
   ptr++;
   ulRecLen = HB_GET_LE_UINT24( ( const HB_BYTE * ) ptr ) + 3;
   if( ulRecLen < 10 || ptr + ulRecLen > ptrEnd )
      return;
   pTable->pBottomRec = ( char * ) hb_xgrab( ulRecLen + 1 );
   memcpy( pTable->pBottomRec, ptr, ulRecLen );
   pTable->pBottomRec[ ulRecLen ] = '\0';
   pTable->llBottomTime = leto_MilliSec();
   pTable->ulBottomSend = pConnection->ulSendCount;
   pTable->pBottomTag = pTable->pTagCurrent;
   pTable->fBottomDeleted = hb_setGetDeleted();
}

static HB_BOOL leto_BottomValid( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   if( ! pTable->pBottomRec || pConnection->fTransActive ||
       pTable->ulBottomSend != pConnection->ulSendCount ||
       pTable->pBottomTag != pTable->pTagCurrent ||
       pTable->fBottomDeleted != hb_setGetDeleted() )
      return HB_FALSE;
#ifdef LETO_EXCL_HOTBUFFER
   if( ! pTable->fShared )
      return HB_TRUE;
#endif
   return leto_AheadFresh( pConnection, pTable->llBottomTime, pTable->iBufRefreshTime );
}

/* USE opens the index bag too.
   With SET AUTOPEN OFF an application opens the bag of a table by itself:
      USE t, [ dbExists( "t.z01" ) ], [ ordListClear() ], ordListAdd( "t.z01" )
   and each of these is a request. With LETOF_OPENBAG() the client notes the
   extension of a bag that has the name of the table just opened, and next USE
   names it to the server. If the bag is there, the server opens it as for
   OrdListAdd() and adds that answer, marked with 'I', to the one for USE.
   For the application no order is open after USE, as before. The client keeps
   the answer, and notes to close the bag before any other request it sends.
   dbExists() and OrdListAdd() of this bag are answered from it, only while all
   of these hold:
   - no request went to the server on this connection since USE was answered,
     so the server has the bag open: its existence is not assumed,
   - the table is still at its record, SET DELETED is the same,
   - no transaction is active,
   - no other connection of this program has changed data since it was asked for,
   - it is not older than 100 ms, see leto_AheadFresh().
   For a missing or damaged bag nothing is added, then the application asks the
   server as before, and gets the same result or error at the same place.
   OFF by default. On with Open_Bag = 1 in letodb.ini, LETOF_OPENBAG(), LETO_OPEN_BAG=1,
   as for the bottom record. */
static void leto_BagForget( LETOCONNECTION * pConnection )
{
   if( pConnection->pBagAnswer )
   {
      hb_xfree( pConnection->pBagAnswer );
      pConnection->pBagAnswer = NULL;
      pConnection->uiBagMiss++;
   }
   if( pConnection->szBagUse )
   {
      hb_xfree( pConnection->szBagUse );
      pConnection->szBagUse = NULL;
   }
}

static HB_BOOL leto_IsPathSep( char c )
{
   return c == '/' || c == '\\';
}

/* extension of szBag, if it is the name of the table last opened, else NULL.
   Without any path it is for the server in the directory of the table, too. */
static const char * leto_BagOfTable( LETOCONNECTION * pConnection, const char * szBag, HB_BOOL fAnyPath )
{
   const char * szTable = pConnection->szBagUse;
   const char * szExt = szBag + strlen( szBag );
   const char * szTableExt, * ptr;
   HB_BOOL      fFold = pConnection->fLowerCase;
   HB_BOOL      fPath = HB_FALSE;
   HB_SIZE      nLen;

#if defined( HB_OS_WIN )
   fFold = HB_TRUE;
#endif
   for( ptr = szBag; *ptr; ptr++ )
   {
      if( leto_IsPathSep( *ptr ) )
         fPath = HB_TRUE;
   }
   while( szExt > szBag && *szExt != '.' && ! leto_IsPathSep( *szExt ) )
      szExt--;
   if( ! szTable || *szExt != '.' || strlen( szExt ) < 2 || strlen( szExt ) > HB_MAX_FILE_EXT || strchr( szExt, ';' ) )
      return NULL;

   szTableExt = szTable + strlen( szTable );
   ptr = szTableExt;
   while( ptr > szTable && *ptr != '.' && ! leto_IsPathSep( *ptr ) )
      ptr--;
   if( *ptr == '.' )
      szTableExt = ptr;
   if( ! fPath )
   {
      for( ptr = szTable; ptr < szTableExt; ptr++ )
      {
         if( leto_IsPathSep( *ptr ) )
         {
            if( ! fAnyPath )
               return NULL;
            szTable = ptr + 1;
         }
      }
   }

   nLen = szExt - szBag;
   if( ! nLen || nLen != ( HB_SIZE ) ( szTableExt - szTable ) )
      return NULL;
   while( nLen-- )
   {
      char c1 = szBag[ nLen ], c2 = szTable[ nLen ];

      if( fFold )
      {
         c1 = ( char ) HB_TOLOWER( c1 );
         c2 = ( char ) HB_TOLOWER( c2 );
      }
      if( c1 != c2 && ! ( leto_IsPathSep( c1 ) && leto_IsPathSep( c2 ) ) )
         return NULL;
   }
   return szExt;
}

/* HB_TRUE if the bag which USE has opened is szBag, and its answer may be used */
static HB_BOOL leto_BagValid( LETOCONNECTION * pConnection, const char * szBag, HB_BOOL fAnyPath )
{
   const char * szExt;

   if( ! pConnection->pBagAnswer || pConnection->ulBagSend != pConnection->ulSendCount ||
       pConnection->fTransActive || pConnection->fBagDeleted != hb_setGetDeleted() || hb_setGetAutOpen() ||
       ! leto_AheadFresh( pConnection, pConnection->llBagTime, pConnection->iBufRefreshTime ) )
      return HB_FALSE;
   szExt = leto_BagOfTable( pConnection, szBag, fAnyPath );
   return szExt && ! strcmp( szExt, pConnection->szBagExt );
}

/* dbExists() of the bag the server has just opened */
static HB_BOOL leto_BagExists( LETOCONNECTION * pConnection, const char * szBag )
{
   return pConnection->pBagAnswer && szBag && leto_BagValid( pConnection, szBag, HB_FALSE );
}

/* USE was answered: keep the answer for OrdListAdd(), if there is one */
static void leto_BagKeep( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szFile,
                          const char * ptr, unsigned long ulLen, HB_BOOL fHint )
{
   const char * ptrEnd = pConnection->szBuffer + ulLen;
   LETODEFER *  pDefer;

   pConnection->szBagUse = hb_strdup( szFile );
   pConnection->hBagTable = pTable->hTable;
   pConnection->ulBagSend = pConnection->ulSendCount;
   if( ! fHint || ptr + 3 >= ptrEnd )
      return;

   ptr += HB_GET_LE_UINT24( ( const HB_BYTE * ) ptr ) + 3;  /* skip current record */
   if( ptr + 5 >= ptrEnd || *ptr != 'I' )
      return;
   ptr++;
   pConnection->ulBagLen = HB_GET_LE_UINT24( ( const HB_BYTE * ) ptr );
   ptr += 3;
   if( pConnection->ulBagLen < 4 || ptr + pConnection->ulBagLen > ptrEnd )
      return;
   if( ( pDefer = leto_DeferNote( pConnection, pTable ) ) == NULL )  /* never, just answered: none is noted */
      return;
   pDefer->fClear = HB_TRUE;
   pConnection->pBagAnswer = ( char * ) hb_xgrab( pConnection->ulBagLen + 1 );
   memcpy( pConnection->pBagAnswer, ptr, pConnection->ulBagLen );
   pConnection->pBagAnswer[ pConnection->ulBagLen ] = '\0';
   pConnection->llBagTime = leto_MilliSec();
   pConnection->fBagDeleted = hb_setGetDeleted();
   pConnection->ulBagRecNo = pTable->ulRecNo;
}

/* OrdListAdd() of the bag which USE has opened: put the answer into the
   connection buffer as if it was received now, returns its length or 0 */
static unsigned long leto_BagTake( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szBag )
{
   if( ! pConnection->pBagAnswer || pConnection->hBagTable != pTable->hTable ||
       pTable->pTagInfo || pTable->pTagClosed || pTable->ulRecNo != pConnection->ulBagRecNo ||
       ! leto_BagValid( pConnection, szBag, HB_TRUE ) )
      return 0;

   leto_DeferForget( pConnection, pTable->hTable );
   if( pConnection->ulBagLen > pConnection->ulBufferLen )
   {
      pConnection->ulBufferLen = pConnection->ulBagLen;
      pConnection->szBuffer = ( char * ) hb_xrealloc( pConnection->szBuffer, pConnection->ulBufferLen + 1 );
   }
   memcpy( pConnection->szBuffer, pConnection->pBagAnswer, pConnection->ulBagLen + 1 );
   pConnection->iError = 0;
   leto_BagForget( pConnection );
   pConnection->uiBagMiss = 0;

   return pConnection->ulBagLen;
}

/* OrdListAdd() has asked the server: next USE may do it, if this one could have,
   that is with at most the request of a dbExists() in between */
static void leto_BagLearn( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szBag, HB_ULONG ulSendCount )
{
   const char * szExt;

   if( ! pConnection->fOpenBag || hb_setGetAutOpen() || pConnection->hBagTable != pTable->hTable ||
       ulSendCount - pConnection->ulBagSend > 1 || ! pTable->fShared || pTable->fMemIO )
      return;
   if( ( szExt = leto_BagOfTable( pConnection, szBag, HB_TRUE ) ) != NULL )
   {
      leto_strncpy( pConnection->szBagExt, szExt, HB_MAX_FILE_EXT );
      pConnection->uiBagMiss = 0;
   }
}

static void leto_AutOpenSend( LETOCONNECTION * pConnection )
{
   if( pConnection->fAutOpen != hb_setGetAutOpen() )
      LetoSet( pConnection, 1000 + HB_SET_AUTOPEN, hb_setGetAutOpen() ? "T" : "F" );
}

/* tell the server the settings that count for USE, if they differ; not waiting for an answer */
static void leto_UseSetsSend( LETOCONNECTION * pConnection )
{
   /* SET AUTOPEN/ AUTORDER changed by plain Set(), or different in this thread */
   leto_AutOpenSend( pConnection );
   if( pConnection->iAutOrder != hb_setGetAutOrder() )
   {
      char szData[ 16 ];

      eprintf( szData, "%d", hb_setGetAutOrder() );
      LetoSet( pConnection, 1000 + HB_SET_AUTORDER, szData );
   }
}

/* the request for USE, returns its length; *pfBagHint is set if it asks for the index bag too */
static HB_ULONG leto_UseRequest( LETOCONNECTION * pConnection, char * szData, const char * szFile, const char * szAlias,
                                 HB_BOOL fShared, HB_BOOL fReadOnly, const char * szCdp, const char * szDriver,
                                 unsigned int uiArea, HB_BOOL fMemIO, HB_BOOL * pfBagHint )
{
   HB_ULONG ulLen = eprintf( szData, "%c;%s;%s;%c%c;%s;%s;%d;%s;", LETOCMD_open, szFile, szAlias,
                             ( fShared ) ? 'T' : 'F', ( fReadOnly ) ? 'T' : 'F',
                             szCdp, szDriver, uiArea, hb_setGetDateFormat() );

   ulLen += eprintf( szData + ulLen, "%c%c;", pConnection->fBottomPrefetch ? 'B' : 'D', hb_setGetDeleted() ? '1' : '0' );
   *pfBagHint = pConnection->fOpenBag && pConnection->szBagExt[ 0 ] && pConnection->uiBagMiss < 3 &&
                fShared && ! fMemIO && ! pConnection->fTransActive && ! hb_setGetAutOpen() &&
                pConnection->iBufRefreshTime >= 0;
   if( *pfBagHint )
      ulLen += eprintf( szData + ulLen, "I%s;", pConnection->szBagExt );

   return ulLen;
}

/* dbExists() opens the table for the USE that follows.
   An application often looks for a table before it opens it:
      IF dbExists( "t.dbf" ) ; USE t ... ; ENDIF
   and each of both is a request. With LETOF_EXISTSUSE() the client notes for
   each table how the USE looked which directly followed its dbExists(). The next
   dbExists() of this table names that USE to the server. If the table is there,
   the server opens it as for USE and adds that answer, marked with 'U', to the
   one for dbExists(). The USE is answered from it, only while all of these hold:
   - no request went to the server on this connection since dbExists() was
     answered, so the server has the table open: nothing is assumed,
   - USE would send the very same request: same table, alias, shared, readonly,
     codepage, driver, SET DATE FORMAT and SET DELETED,
   - no transaction is active,
   - no other connection of this program has changed data since then,
   - it is not older than 100 ms, see leto_AheadFresh().
   Else the table is closed at the server before the next request is sent, and
   this dbExists() asks for no USE until the same one directly followed it more
   often in a row than it was expected in vain. So a table which is opened with
   changing aliases is not opened twice again and again. If the
   server can not open the table, nothing is added: USE asks as before, and gets
   the same NetErr() or error at the same place.
   Only for shared USE, and not for an alias already used in this thread.
   OFF by default. On with Exists_Use = 1 in letodb.ini, LETOF_EXISTSUSE(), or
   environment LETO_EXISTS_USE=1. */
static void leto_UseForget( LETOUSE * pUse )
{
   if( pUse->szExists )
      hb_xfree( pUse->szExists );
   if( pUse->szFile )
      hb_xfree( pUse->szFile );
   if( pUse->szCdp )
      hb_xfree( pUse->szCdp );
   memset( pUse, 0, sizeof( LETOUSE ) );
}

/* free the answer for a USE; the table is still open at the server */
static void leto_UseAnswerFree( LETOCONNECTION * pConnection )
{
   if( pConnection->pUseAnswer )
   {
      hb_xfree( pConnection->pUseAnswer );
      pConnection->pUseAnswer = NULL;
   }
   if( pConnection->szUseRequest )
   {
      hb_xfree( pConnection->szUseRequest );
      pConnection->szUseRequest = NULL;
   }
}

/* the connection is closed */
static void leto_UseFree( LETOCONNECTION * pConnection )
{
   leto_UseAnswerFree( pConnection );
   if( pConnection->szExists )
   {
      hb_xfree( pConnection->szExists );
      pConnection->szExists = NULL;
   }
   if( pConnection->pUses )
   {
      while( pConnection->uiUses )
         leto_UseForget( pConnection->pUses + --pConnection->uiUses );
      hb_xfree( pConnection->pUses );
      pConnection->pUses = NULL;
   }
}

/* another request than the expected USE is about to be sent: close the table first.
   HB_FALSE if the connection is lost, or for a delayed error of an earlier request */
static HB_BOOL leto_UseRelease( LETOCONNECTION * pConnection )
{
   LETOUSE *     pUse = pConnection->pUses + pConnection->uiUse;
   char          szData[ 32 ];
   unsigned long ulLen = eprintf( szData, "%c;%lu;", LETOCMD_close, strtoul( pConnection->pUseAnswer + 1, NULL, 10 ) );

   leto_UseAnswerFree( pConnection );  /* first, as sending looks for it */
   pUse->uiSame = 0;
   if( pUse->uiMiss < 0xFFFF )
      pUse->uiMiss++;
   return leto_SendRecv2( pConnection, szData, ulLen, 1021 ) != 0;
}

/* the USE expected after this dbExists(), or NULL */
const LETOUSE * LetoUseFind( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName )
{
   HB_USHORT ui;

   if( pConnection->fExistsUse && pConnection->uiServerMode >= 3 && ! pConnection->fTransActive &&
       pConnection->iBufRefreshTime >= 0 && szTFileName && ! ( szIFileName && *szIFileName ) )
   {
      for( ui = 0; ui < pConnection->uiUses; ui++ )
      {
         if( pConnection->pUses[ ui ].szExists && ! strcmp( pConnection->pUses[ ui ].szExists, szTFileName ) )
         {
            LETOUSE * pUse = pConnection->pUses + ui;

            if( pConnection->szUseNext[ 0 ] )
               strcpy( pUse->szAlias, pConnection->szUseNext );
            return pUse->uiSame > pUse->uiMiss ? pUse : NULL;
         }
      }
   }
   return NULL;
}

/* dbExists() which lets the server open the table too, in workarea uiArea with szAlias */
HB_ERRCODE LetoDbExistsUse( LETOCONNECTION * pConnection, const char * szTFileName, const LETOUSE * pUse,
                            const char * szAlias, unsigned int uiArea )
{
   char         szRequest[ LETO_USEREQUEST_MAX ];
   char         szData[ HB_PATH_MAX + 16 + LETO_USEREQUEST_MAX ];
   HB_USHORT    uiUse = ( HB_USHORT ) ( pUse - pConnection->pUses );
   HB_BOOL      fBagHint;
   HB_ULONG     ulLen;
   long         lRecv;
   const char * ptr;

   leto_UseSetsSend( pConnection );
   leto_BagForget( pConnection );
   leto_UseRequest( pConnection, szRequest, pUse->szFile, szAlias, HB_TRUE, pUse->fReadonly, pUse->szCdp,
                    pConnection->szDriver, uiArea, HB_FALSE, &fBagHint );
   ulLen = eprintf( szData, "%c;%s;;U%s", LETOCMD_exists, szTFileName, szRequest + 2 );
   lRecv = leto_DataSendRecv( pConnection, szData, ulLen );
   if( lRecv <= 0 || *( leto_firstchar( pConnection ) ) != 'T' )
      return HB_FAILURE;

   leto_UseExists( pConnection, szTFileName, NULL );
   ptr = pConnection->szBuffer + 5;
   if( lRecv > 9 && *ptr == 'U' )
   {
      ulLen = HB_GET_LE_UINT24( ( const HB_BYTE * ) ptr + 1 );
      ptr += 4;
      if( ulLen + 9 == ( HB_ULONG ) lRecv && *ptr == '+' )
      {
         pConnection->pUseAnswer = ( char * ) hb_xgrab( ulLen + 1 );
         memcpy( pConnection->pUseAnswer, ptr, ulLen );
         pConnection->pUseAnswer[ ulLen ] = '\0';
         pConnection->ulUseLen = ulLen;
         pConnection->ulUseSend = pConnection->ulSendCount;
         pConnection->llUseTime = leto_MilliSec();
         pConnection->szUseRequest = hb_strdup( szRequest );
         pConnection->uiUse = uiUse;
         pConnection->uiUseArea = ( HB_USHORT ) uiArea;
         leto_strncpy( pConnection->szUseAlias, szAlias, HB_RDD_MAX_ALIAS_LEN );
      }
   }
   return HB_SUCCESS;
}

/* HB_TRUE if a USE with this alias is expected: gives the workarea and alias it has at the server */
HB_BOOL LetoUseArea( LETOCONNECTION * pConnection, const char * szAlias, HB_USHORT * puiArea, char * szSendAlias )
{
   if( ! pConnection->pUseAnswer || leto_stricmp( pConnection->pUses[ pConnection->uiUse ].szAlias, szAlias ) )
      return HB_FALSE;
   *puiArea = pConnection->uiUseArea;
   strcpy( szSendAlias, pConnection->szUseAlias );
   return HB_TRUE;
}

/* USE: if the server has done just this request with dbExists(), put the answer into
   the connection buffer as if it was received now, and return its length, else 0 */
static long leto_UseTake( LETOCONNECTION * pConnection, const char * szRequest )
{
   if( ! pConnection->pUseAnswer || pConnection->ulUseSend != pConnection->ulSendCount ||
       pConnection->fTransActive ||
       ! leto_AheadFresh( pConnection, pConnection->llUseTime, pConnection->iBufRefreshTime ) ||
       strcmp( pConnection->szUseRequest, szRequest ) )
      return 0;

   /* nothing is to come: readable means that the connection is lost, then USE must fail */
   if( hb_socketSelectRead( pConnection->hSocket, 0 ) != 0 )
      return 0;

   if( pConnection->ulUseLen > pConnection->ulBufferLen )
   {
      pConnection->ulBufferLen = pConnection->ulUseLen;
      pConnection->szBuffer = ( char * ) hb_xrealloc( pConnection->szBuffer, pConnection->ulBufferLen + 1 );
   }
   memcpy( pConnection->szBuffer, pConnection->pUseAnswer, pConnection->ulUseLen + 1 );
   pConnection->iError = 0;
   leto_UseAnswerFree( pConnection );

   return ( long ) pConnection->ulUseLen;
}

/* a USE was done directly after a dbExists(): note it, or that it can not be expected */
void LetoUseLearn( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias,
                   HB_BOOL fShared, HB_BOOL fReadonly, const char * szCdp )
{
   LETOUSE * pUse = NULL;
   HB_USHORT ui, uiMiss = 0;

   if( ! pConnection->szExists )
      return;

   if( pConnection->pUses == NULL )
      pConnection->pUses = ( LETOUSE * ) hb_xgrabz( sizeof( LETOUSE ) * LETO_USE_MAX );
   for( ui = 0; ui < pConnection->uiUses && ! pUse; ui++ )
   {
      if( pConnection->pUses[ ui ].szExists && ! strcmp( pConnection->pUses[ ui ].szExists, pConnection->szExists ) )
         pUse = pConnection->pUses + ui;
   }

   if( ! fShared || strstr( szFile, "mem:" ) != NULL )
   {
      if( pUse )
         pUse->uiSame = 0;
      return;
   }
   if( pUse && pUse->fReadonly == fReadonly && ! strcmp( pUse->szFile, szFile ) &&
       ! strcmp( pUse->szCdp, szCdp ) && ! strcmp( pUse->szAlias, szAlias ) )
   {
      if( pUse->uiSame < 0xFFFF )
         pUse->uiSame++;
      return;
   }
   if( pUse )
      uiMiss = pUse->uiMiss;

   if( ! pUse )
   {
      if( pConnection->uiUses < LETO_USE_MAX )
         pUse = pConnection->pUses + pConnection->uiUses++;
      else
      {
         pUse = pConnection->pUses + pConnection->uiUseNext;
         pConnection->uiUseNext = ( pConnection->uiUseNext + 1 ) % LETO_USE_MAX;
      }
   }
   leto_UseForget( pUse );
   pUse->szExists = hb_strdup( pConnection->szExists );
   pUse->szFile = hb_strdup( szFile );
   pUse->szCdp = hb_strdup( szCdp );
   leto_strncpy( pUse->szAlias, szAlias, HB_RDD_MAX_ALIAS_LEN );
   pUse->fReadonly = fReadonly;
   pUse->uiSame = 1;
   pUse->uiMiss = uiMiss;
}

LETOTABLE * LetoDbOpenTable( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias,
                                       HB_BOOL fShared, HB_BOOL fReadOnly, const char * szCdp, unsigned int uiArea )
{
   LETOCONNECTION * pCallerConn = pConnection;
   HB_BOOL      fMemIO = strstr( szFile, "mem:" ) != NULL;
   char         szData[ LETO_USEREQUEST_MAX ];
   HB_BOOL      fBagHint;
   HB_U64       llUseTime = 0;
   const char * ptr;
   char *       ptrTmp;
   LETOTABLE *  pTable;
   HB_ULONG     ulLen;
   long         ulRecv;
   char         szNewAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];

   if( ! szAlias || ! *szAlias )
      LetoDbCreateAlias( szFile, szNewAlias );
   else
      leto_strncpy( szNewAlias, szAlias, HB_RDD_MAX_ALIAS_LEN );

#ifdef LETO_SMBSERVER
   if( LetoSetExclConn( pConnection ) )
   {
      if( ! fShared || fMemIO )
      {
         pConnection = s_pExclusiveConn;

   #ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "LetoDbOpenTable() redirect to server %s:%d", pConnection->pAddr, pConnection->iPort );
   #endif
      }
   }
   else
      return NULL;

   if( fShared && ! fMemIO )
   {
   #ifdef LETO_CLIENTLOG
      leto_clientlog( NULL, 0, "LetoDbOpenTable() duplicate to server %s:%d", s_pExclusiveConn->pAddr, s_pExclusiveConn->iPort );
   #endif

      ulLen = eprintf( szData, "%c;%s;%s;%c%c;%s;%s;%d;%s;", LETOCMD_open, szFile, szAlias,
                       ( fShared ) ? 'T' : 'F', ( fReadOnly ) ? 'T' : 'F',
                       szCdp, pCallerConn->szDriver, uiArea, hb_setGetDateFormat() );
      if( ! leto_DataSendRecv( s_pExclusiveConn, szData, ulLen ) )
         return NULL;
      ptr = s_pExclusiveConn->szBuffer;
      if( *ptr == '-' )
      {
         if( *( ptr + 3 ) == '4' )
            pCallerConn->iError = EDBF_SHARED;
         else if( ptr[ 4 ] == ':' )
         {
            unsigned int uErr, uOsErr;

            sscanf( ptr + 5, "%u-%d-%u-", &uErr, &pConnection->iError, &uOsErr );
            if( uOsErr == 5 || uOsErr == 16 )
               pCallerConn->iError = EDBF_SHARED;
         }
         else
            pCallerConn->iError = 1021;

         return NULL;
      }
   }
#endif

   leto_UseSetsSend( pConnection );
   leto_BagForget( pConnection );
   ulLen = leto_UseRequest( pConnection, szData, szFile, szAlias, fShared, fReadOnly, szCdp,
                            pCallerConn->szDriver, uiArea, fMemIO, &fBagHint );
   if( ( ulRecv = leto_UseTake( pConnection, szData ) ) != 0 )  /* opened with dbExists() */
      llUseTime = pConnection->llUseTime;
   else if( ( ulRecv = leto_DataSendRecv( pConnection, szData, ulLen ) ) == 0 )
      return NULL;

   ptr = pConnection->szBuffer;
   if( *ptr == '-' )
   {
      if( *( ptr + 3 ) == '4' )
         pConnection->iError = EDBF_SHARED;
      else if( ptr[ 4 ] == ':' )
      {
         unsigned int uErr, uOsErr;

         sscanf( ptr + 5, "%u-%d-%u-", &uErr, &pConnection->iError, &uOsErr );
#ifdef LETO_SMBSERVER
         if( ( uOsErr == 5 || uOsErr == 16 ) && ! fShared )
            pConnection->iError = EDBF_SHARED;
#endif
      }
      else
         pConnection->iError = 1021;

      if( pCallerConn && pCallerConn != pConnection )
         pCallerConn->iError = pConnection->iError;

      return NULL;
   }
   ptr++;  /* ptr = leto_firstchar(); */

   pTable = ( LETOTABLE * ) hb_xgrabz( sizeof( LETOTABLE ) );
   pTable->uiConnection = pConnection->iConnection;
   strcpy( pTable->szAlias, szNewAlias );

   pTable->fMemIO = fMemIO;
   pTable->uiChange = leto_TableChangeSlot( szFile );
   pTable->fShared = fShared;
   pTable->fReadonly = fReadOnly;
   pTable->fEncrypted = HB_FALSE;
   pTable->llCentiSec = leto_MilliSec();
   pTable->iBufRefreshTime = pConnection->iBufRefreshTime;

   pTable->pLocksPos = NULL;
   pTable->ulLocksMax = pTable->ulLocksAlloc = 0;
   strcpy( pTable->szDriver, pConnection->szDriver );

   pTable->hTable = strtoul( ptr, &ptrTmp, 10 );
   ptr = ++ptrTmp;
   pTable->uiDriver = *ptr - '0';  /* LETO_CDX = '0', LETO_NTX = '1' */
   ptr += 2;

   /* update MemoType, MemoFileExt, MemoVersion, LockScheme .. */
   ptr = leto_ReadMemoInfo( pTable, ptr );

   /* for DBI_LASTUPDATE */
   pTable->lLastUpdate = strtoul( ptr, &ptrTmp, 10 );  /* long Julian type */
   ptr = ++ptrTmp;

   pTable->uiFieldNameLength = 10;
   ptr = leto_AddFields( pTable, ( HB_USHORT ) atoi( ptr ), LetoParseItemEnd( ptr ) + 1 );
   pTable->pRecord = ( HB_UCHAR * ) hb_xgrab( pTable->uiRecordLen + 1 );

   ptr = leto_ParseTagInfo( pTable, ptr );
   leto_ParseRecord( pConnection, pTable, ptr );
   leto_BottomKeep( pConnection, pTable, ptr, ( unsigned long ) ulRecv );
   if( pTable->pTagCurrent )  /* SET AUTORDER */
      leto_TopKeep( pConnection, pTable );
   if( pConnection->fOpenBag )
      leto_BagKeep( pConnection, pTable, szFile, ptr, ( unsigned long ) ulRecv, fBagHint );
   if( llUseTime )  /* the age of these counts from the answer for dbExists() */
      pTable->llCentiSec = pTable->llBottomTime = pTable->llTopTime = pConnection->llBagTime = llUseTime;

   return pTable;
}

HB_ERRCODE LetoDbCloseTable( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   if( pConnection->fTransActive )
   {
      pConnection->iError = 1031;
      return HB_FAILURE;
   }
   if( pTable->hTable )
   {
      char szData[ 32 ];

      leto_DeferForget( pConnection, pTable->hTable );
      if( pConnection->szBagUse && pConnection->hBagTable == pTable->hTable )
         leto_BagForget( pConnection );
      if( ! pConnection->fCloseAll )
      {
         HB_ULONG ulLen = eprintf( szData, "%c;%lu;", LETOCMD_close, pTable->hTable );

#ifdef LETO_SMBSERVER
         if( pTable->fShared && ! pTable->fMemIO )
         {
            if( LetoSetExclConn( pConnection ) )
               leto_SendRecv2( s_pExclusiveConn, szData, ulLen, 1021 );
         }
#endif

         if( ! leto_SendRecv2( pConnection, szData, ulLen, 1021 ) )
            return HB_FAILURE;
      }
      pTable->hTable = 0;
   }
   leto_BottomForget( pTable );

   if( pTable->pFieldOffset )
   {
      hb_xfree( pTable->pFieldOffset );
      pTable->pFieldOffset = NULL;
   }
   if( pTable->pFieldIsBinary )
   {
      hb_xfree( pTable->pFieldIsBinary );
      pTable->pFieldIsBinary = NULL;
   }
   if( pTable->pFieldUpd )
   {
      hb_xfree( pTable->pFieldUpd );
      pTable->pFieldUpd = NULL;
   }

   if( pTable->pRecord )
   {
      hb_xfree( pTable->pRecord );
      pTable->pRecord = NULL;
   }

   if( pTable->pFields )
   {
      hb_xfree( pTable->pFields );
      pTable->pFields = NULL;
   }
   if( pTable->szTags )
   {
      hb_xfree( pTable->szTags );
      pTable->szTags = NULL;
   }
   if( pTable->Buffer.pBuffer )
   {
      hb_xfree( pTable->Buffer.pBuffer );
      pTable->Buffer.pBuffer = NULL;
   }
   if( pTable->pLocksPos )
   {
      hb_xfree( pTable->pLocksPos );
      pTable->pLocksPos = NULL;
      pTable->ulLocksMax = pTable->ulLocksAlloc = 0;
   }
   if( pTable->pTagInfo )
      letoDbClearTagInfos( pTable );
   leto_FreeTagList( pTable->pTagClosed );

   hb_xfree( pTable );
   return HB_SUCCESS;
}

HB_ERRCODE LetoRddInfo( LETOCONNECTION * pConnection, HB_USHORT uiIndex, const char * szNewSet )
{
   HB_ERRCODE errCode = HB_SUCCESS;

   if( uiIndex )
   {
      char          szData[ 32 ];
      unsigned long ulLen;

      ulLen = eprintf( szData, "%c;%s;%d;", LETOCMD_rddinfo, pConnection->szDriver, uiIndex );
      if( szNewSet )
         ulLen += eprintf( szData + ulLen, "%s;", szNewSet );
      if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
         errCode = HB_FAILURE;
   }
   else
      errCode = HB_FAILURE;

   return errCode;
}

/* unused */
unsigned int LetoDbAreaFlags( LETOTABLE * pTable, unsigned int * uiFlags )
{
   if( ! pTable || ! uiFlags )
      return 1;

   *uiFlags = 0;
   if( pTable->fBof )
      *uiFlags |= 0x01;
   if( pTable->fEof )
      *uiFlags |= 0x02;
   if( pTable->fFound )
      *uiFlags |= 0x04;

   return 0;
}

const char * LetoDbGetMemo( LETOTABLE * pTable, unsigned int uiIndex, unsigned long * ulLenMemo )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char             szData[ 32 ];
   unsigned long    ulLen;

   if( leto_RefreshTransRecord( pConnection, pTable ) != HB_SUCCESS )
      return NULL;
   if( ! pTable->ulRecNo )
   {
      *ulLenMemo = 0;
      return "";
   }
   if( ! uiIndex || ( ( HB_USHORT ) uiIndex ) > pTable->uiFieldExtent )
      return NULL;

   if( pConnection->fTransActive && leto_SearchTransList( pConnection, pTable, pTable->ulRecNo ) )
   {
      HB_ULONG ulTransex;
      const char * pResult = NULL;
      unsigned long ulResultLen = 0;
      HB_UCHAR uLenLen;
      char *   ptr, * ptrPar;

      ptr = ( char * ) ( pConnection->szTransBuffer + pConnection->uiTBufOffset );
      for( ulTransex = 0; ulTransex < pConnection->ulRecsInTrans; ulTransex++ )
      {
         if( ( uLenLen = ( ( ( HB_UCHAR ) *ptr ) & 0xFF ) ) < 10 )
         {
            ulLen = leto_b2n( ++ptr, uLenLen );
            ptr += uLenLen;

            /* first: check for memo update action in transaction buffer */
            if( ptr[ 0 ] == LETOCMD_memo )
            {
               /* second: verify the same WA */
               if( leto_TransTableMatches( pConnection, pTable, strtoul( ptr + 2, &ptrPar, 10 ) ) )
               {
                  /* third: check for RecNo behind WA + ';p;' */
                  if( strtoul( ptrPar + 3, &ptrPar, 10 ) == pTable->ulRecNo )
                  {
                     /* forth: check field index the same */
                     if( ( unsigned int ) atoi( ++ptrPar ) == uiIndex )
                     {
                        ptrPar = strchr( ++ptrPar, ';' );
                        ptrPar++;
                        if( ( uLenLen = ( ( ( HB_UCHAR ) *ptrPar ) & 0xFF ) ) < 10 )
                        {
                           ulResultLen = leto_b2n( ++ptrPar, uLenLen );
                           ptrPar += uLenLen;
#ifdef LETO_CLIENTLOG
                           leto_clientlog( NULL, 0, "LetoDbGetMemo transaction recno %lu WA %lu field %ld len %lu",
                                                    pTable->ulRecNo, pTable->hTable, uiIndex, ulResultLen );
#endif
                           pResult = ptrPar;  /* later writes supersede earlier ones */
                        }
                     }
                  }
               }
            }
            ptr += ulLen;
         }
         else
            break;  /* malicious data, shell leave a note */
      }
      if( pResult )
      {
         *ulLenMemo = ulResultLen;
         return pResult;
      }
   }

   if( leto_LockedAppendFind( pConnection, pTable, pTable->ulRecNo ) )
   {
      *ulLenMemo = 0;
      return "";
   }

   ulLen = eprintf( szData, "%c;%lu;%c;%lu;%d;",
                    LETOCMD_memo, pTable->hTable, LETOSUB_get, pTable->ulRecNo, uiIndex );
   if( leto_SendRecv( pConnection, szData, ulLen, 0 ) )
      return leto_DecryptText( pConnection, ulLenMemo, pConnection->szBuffer );
   else
      return NULL;
}

/* unused */
unsigned int LetoDbGetField( LETOTABLE * pTable, HB_USHORT uiIndex, char * szRet, unsigned long * ulLen )
{
   LETOFIELD * pField;
   HB_ULONG    ulFldLen;
   HB_BOOL     fFullContent = HB_TRUE;

   if( ! pTable || ! ulLen || ! *ulLen || ! uiIndex || uiIndex > pTable->uiFieldExtent )
   {
      if( ulLen && *ulLen && szRet )
         *szRet = '\0';
      if( ulLen )
         *ulLen = 0;
      return 1;
   }

   if( leto_RefreshTransRecord( letoGetConnPool( pTable->uiConnection ), pTable ) != HB_SUCCESS )
      return 1;

   pField = pTable->pFields + uiIndex - 1;
   if( pField->uiType == HB_FT_MEMO || pField->uiType == HB_FT_BLOB ||
       pField->uiType == HB_FT_PICTURE || pField->uiType == HB_FT_OLE )
   {
      const char * szResult = LetoDbGetMemo( pTable, uiIndex, ( unsigned long * ) &ulFldLen );

      if( szResult )
      {
         if( *ulLen < ulFldLen + 1 )
         {
            fFullContent = HB_FALSE;
            ulFldLen = *ulLen - 1;
         }
         memcpy( szRet, szResult, ulFldLen );
         *( szRet + ulFldLen ) = '\0';
         *ulLen = ulFldLen;

         return fFullContent ? 0 : 1;
      }

      *szRet = '\0';
      *ulLen = 0;
      return 1;
   }

   ulFldLen = pField->uiLen;
   if( *ulLen < ulFldLen + 1 )
   {
      fFullContent = HB_FALSE;
      ulFldLen = *ulLen - 1;
   }
   *ulLen = ulFldLen;

   memcpy( szRet, pTable->pRecord + pTable->pFieldOffset[ uiIndex - 1 ], ulFldLen );
   *( szRet + ulFldLen ) = '\0';

   return fFullContent ? 0 : 1;
}

/* unused */
unsigned int LetoDbGetFieldLen( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned long * ulContentLen )
{
   LETOFIELD * pField;

   if( ! pTable || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;

   pField = pTable->pFields + uiIndex - 1;
   if( pField->uiType == HB_FT_MEMO || pField->uiType == HB_FT_BLOB ||
       pField->uiType == HB_FT_PICTURE || pField->uiType == HB_FT_OLE )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
      char     szData[ 42 ];
      HB_ULONG ulLen = eprintf( szData, "%c;%lu;%d;%d;", LETOCMD_dbi, pTable->hTable, DBS_BLOB_LEN, uiIndex );

      if( leto_SendRecv( pConnection, szData, ulLen, 0 ) )
      {
         if( *pConnection->szBuffer == '+' )
         {
            *ulContentLen = strtoul( pConnection->szBuffer + 1, NULL, 10 );
            return 0;
         }
      }
      return 1;
   }
   else
      *ulContentLen = ( pTable->pFields + uiIndex - 1 )->uiLen;

   return 0;
}

HB_ERRCODE LetoDbPutMemo( LETOTABLE * pTable, unsigned int uiIndex, const char * szMemoText, unsigned long ulLenMemo )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char *           szData, * ptr;
   HB_ULONG         ulLen = ulLenMemo;
   HB_BOOL          fAppend = ( pTable->uiUpdated & LETO_FLAG_UPD_APPEND );
   LETOFIELD *      pField;

   if( pTable->fReadonly || ! uiIndex || ( ( HB_USHORT ) uiIndex ) > pTable->uiFieldExtent )
      return HB_FAILURE;

   szData = ( char * ) hb_xgrab( ulLenMemo + 42 );
   pField = pTable->pFields + uiIndex - 1;
   if( pField->uiLen == 4 )
      HB_PUT_LE_UINT32( &pTable->pRecord[ pTable->pFieldOffset[ uiIndex - 1 ] ], ( ulLenMemo ) ? 1 : 0 );
   else
      pTable->pRecord[ pTable->pFieldOffset[ uiIndex - 1 ] + pField->uiLen - 1 ] = ( ulLenMemo ) ? '1' : ' ';

   if( pConnection->fTransActive && fAppend )
   {
      pTable->uiUpdated &= ~LETO_FLAG_UPD_APPEND;  /* fixed, was : &= ( ! 1 ) ==> 0 */
      ptr = szData + 4 + eprintf( szData + 4, "%c;%lu;%c;%lu;%d;", LETOCMD_memo, pTable->hTable, LETOSUB_add,
                                  pTable->ulRecNo, uiIndex );
   }
   else
      ptr = szData + 4 + eprintf( szData + 4, "%c;%lu;%c;%lu;%d;", LETOCMD_memo, pTable->hTable, LETOSUB_put,
                                  pTable->ulRecNo, uiIndex );

   ptr = leto_AddLen( ptr, &ulLen, HB_FALSE );  /* after eprintf, before szMemoText */
   memcpy( ptr, szMemoText, ulLenMemo );
   ptr += ulLenMemo;
   *ptr = '\0';
   ulLen = ptr - ( szData + 4 );

   if( pConnection->fTransActive )
   {
      ptr = leto_AddLen( ( szData + 4 ), &ulLen, HB_TRUE );  /* before */
      leto_AddTransBuffer( pConnection, ptr, ulLen );
      if( ! fAppend && pTable->ulRecNo )
         leto_AddTransList( pConnection, pTable );
      else
         leto_AddTransAppend( pConnection, pTable );
   }
   else
   {
      if( pTable->ptrBuf )
         leto_refrSkipBuf( pTable );

      /* send without pre-leading length */
      if( ! leto_SendRecv2( pConnection, szData + 4, ulLen, 1021 ) )
      {
         hb_xfree( szData );
         return 1;
      }
      leto_TableChanged( pTable );
      pTable->fWritten = HB_TRUE;
   }
   hb_xfree( szData );
   return 0;
}

/* unused */
unsigned int LetoDbPutField( LETOTABLE * pTable, HB_USHORT uiIndex, const char * szValue, unsigned long ulLen )
{
   LETOFIELD * pField;
   HB_UCHAR *  ptr;

   if( ! pTable || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;
   if( pTable->fReadonly )
      return 0;
   pField = pTable->pFields + uiIndex - 1;

   if( pField->uiType == HB_FT_MEMO || pField->uiType == HB_FT_BLOB ||
       pField->uiType == HB_FT_PICTURE || pField->uiType == HB_FT_OLE )
   {
      return LetoDbPutMemo( pTable, uiIndex, szValue, ulLen );
   }
   if( ! ulLen || ulLen > ( unsigned long ) pField->uiLen )  /* poss. binary ! */
      return 1;

   ptr = pTable->pRecord + pTable->pFieldOffset[ uiIndex - 1 ];

   if( pField->uiType == HB_FT_DATE )
   {
      char * ptrv;

      /* removed leto_dateEncStr( szValue ) -- no verification for valid date */
      if( ( ( HB_USHORT ) ulLen ) != pField->uiLen )
         return 1;
      else if( pField->uiLen == 8 &&  /* 3 and 4 byte dates are binary */
               ( strtoul( szValue, &ptrv, 10 ) < 101 || ! ptrv || ( ( HB_USHORT ) ( ptrv - szValue ) ) != pField->uiLen ) )
         return 1;
      memcpy( ptr, szValue, ulLen );
   }
   else if( pField->uiType == HB_FT_LOGICAL )
   {
      if( *szValue != 'T' && *szValue != 'F' )
         return 1;
      memcpy( ptr, szValue, ulLen );
   }
   else if( pField->uiType == HB_FT_LONG || pField->uiType == HB_FT_FLOAT )
   {
      unsigned int uiDot = 0;
      const char * ptrv = szValue;

      while( ( ( HB_ULONG ) ( ptrv - szValue ) ) < ulLen && *ptrv == ' ' )
         ptrv++;
      if( *ptrv == '-' || *ptrv == '+' )
         ptrv++;
      if( ( ( HB_ULONG ) ( ptrv - szValue ) ) < ulLen )
      {
         while( ( ( HB_ULONG ) ( ptrv - szValue ) ) < ulLen )
         {
            if( *ptrv == '.' )
            {
               if( uiDot || ! pField->uiDec || szValue + ulLen - pField->uiDec - 1 != ptrv )
                  return 1;
               uiDot = 1;
            }
            else if( *ptrv < '0' || *ptrv > '9' )
               return 1;
            ptrv++;
         }
         if( pField->uiDec && ! uiDot )
            return 1;
      }
      if( ( ( HB_USHORT ) ulLen ) < pField->uiLen )
      {
         memset( ptr, ' ', pField->uiLen - ulLen );
         ptr += ( pField->uiLen - ulLen );
      }
      memcpy( ptr, szValue, ulLen );
   }
   else if( pField->uiType == HB_FT_STRING )
   {
      memcpy( ptr, szValue, ulLen );
      if( ( ( HB_USHORT ) ulLen ) < pField->uiLen )
      {
         ptr += ulLen;
         memset( ptr, ' ', pField->uiLen - ulLen );
      }
   }
   else if( ( HB_USHORT ) ulLen == pField->uiLen )  /* binary fields: integer, double, currency, time, ... */
      memcpy( ptr, szValue, ulLen );
   else
      return 1;

   pTable->uiUpdated |= LETO_FLAG_UPD_CHANGE;
   *( pTable->pFieldUpd + uiIndex - 1 ) = 1;

   return 0;
}

/* unused */
unsigned int LetoDbRecNo( LETOTABLE * pTable, unsigned long * ulRecNo )
{
   if( ! pTable )
      return 1;

   *ulRecNo = pTable->ulRecNo;
   return 0;
}

/* unused */
unsigned int LetoDbAlias( LETOTABLE * pTable, char * szAlias )
{
   if( ! pTable || ! szAlias )
      return 1;

   strcpy( szAlias, pTable->szAlias );

   return 0;
}

HB_ERRCODE LetoDbRecCount( LETOTABLE * pTable, unsigned long * ulCount )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   if( ( pConnection->fRefreshCount && pTable->fShared ) || ! pTable->ulRecCount )
   {
      char          szData[ 32 ];
      unsigned long ulLen;

      ulLen = eprintf( szData, "%c;%lu;", LETOCMD_rcou, pTable->hTable );
      if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
         return 1;

      pTable->ulRecCount = *ulCount = ( unsigned long ) atol( leto_firstchar( pConnection ) );
   }
   else
      *ulCount = pTable->ulRecCount;

   if( pConnection->fTransActive )
   {
      HB_ULONG ulLast = leto_LockedAppendLast( pConnection, pTable );
      if( ulLast > *ulCount )
         *ulCount = ulLast;
   }
   return 0;
}

/* unused */
unsigned int LetoDbFieldCount( LETOTABLE * pTable, unsigned int * uiCount )
{
   if( ! pTable || ! uiCount )
      return 1;

   *uiCount = ( unsigned int ) pTable->uiFieldExtent;
   return 0;
}

/* unused */
unsigned int LetoDbFieldInfo( LETOTABLE * pTable, HB_USHORT uiIndex, char * szInfoList )
{
   const char * cTypes = " CLDNFIBT@=^+YZQMVPWG?";
   LETOFIELD *  pField;

   if( ! pTable || ! uiIndex || uiIndex > pTable->uiFieldExtent || ! szInfoList  )
      return 1;

   pField = pTable->pFields + uiIndex - 1;
   if( pField->uiType < 21 )
   {
       eprintf( szInfoList, "%s,%c,%u,%u", pField->szName, cTypes[ pField->uiType ], pField->uiLen, pField->uiDec );
       return 0;
   }

   return 1;
}

/* unused */
unsigned int LetoDbFieldNameLength( LETOTABLE * pTable, unsigned int * uiLength )
{
   if( ! pTable || ! uiLength )
      return 1;

   *uiLength = pTable->uiFieldNameLength;
   return 0;
}

/* unused */
unsigned int LetoDbFieldPos( LETOTABLE * pTable, const char * szField, unsigned int * uiIndex )
{
   HB_USHORT uiPos;

   if( ! pTable || ! szField || ! *szField )
      return 1;

   uiPos = 0;
   while( uiPos < pTable->uiFieldExtent )
   {
      if( ! strcmp( szField, ( pTable->pFields + uiPos++ )->szName ) )
      {
         *uiIndex = uiPos;
         return 0;
      }
   }

   return 1;
}

/* unused */
unsigned int LetoDbFieldName( LETOTABLE * pTable, HB_USHORT uiIndex, char * szName )
{
   if( ! szName || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;

   strcpy( szName, ( pTable->pFields + uiIndex - 1 )->szName );
   return 0;
}

/* unused */
unsigned int LetoDbFieldType( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiType )
{
   if( ! uiType || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;

   *uiType = ( pTable->pFields + uiIndex - 1 )->uiType;
   return 0;
}

/* unused */
unsigned int LetoDbFieldLen( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiLen )
{
   if( ! uiLen || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;

   *uiLen = ( pTable->pFields + uiIndex - 1 )->uiLen;
   return 0;
}

/* unused */
unsigned int LetoDbFieldDec( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiDec )
{
   if( ! uiDec || ! uiIndex || uiIndex > pTable->uiFieldExtent )
      return 1;

   *uiDec = ( pTable->pFields + uiIndex - 1 )->uiDec;
   return 0;
}

HB_ERRCODE LetoDbHot( LETOTABLE * pTable )
{
   if( leto_HotBuffer( pTable ) )
      return HB_SUCCESS;
   else
      return HB_FAILURE;
}

/* look for ulRecNo in the hot skip buffer, and make it the current record */
static HB_BOOL leto_GoToBuffer( LETOCONNECTION * pConnection, LETOTABLE * pTable, unsigned long ulRecNo )
{
   HB_BOOL fFound = HB_FALSE;

   /* check hotbuffer also for same ulRecno */
   if( ulRecNo && ulRecNo <= pTable->ulRecCount && leto_SkipBufValid( pTable ) )
   {
      HB_UCHAR * ptrBuf = pTable->Buffer.pBuffer;
      HB_ULONG   ulRecLen;

      do
      {
         if( HB_GET_LE_UINT32( ptrBuf + 4 ) == ulRecNo )  /* fix: + 4 */
         {
            /* the blank record of Eof() has the number that the next appended record gets */
            if( ptrBuf[ 3 ] & LETO_FLG_EOF )
               break;
            if( ptrBuf != pTable->ptrBuf )  /* not re-read active record */
            {
               pTable->ptrBuf = ptrBuf;
               leto_refrSkipBuf( pTable );
               leto_ParseRecord( pConnection, pTable, ( char * ) pTable->ptrBuf );
            }
            else
               pTable->fBof = pTable->fEof = HB_FALSE;
            pTable->fFound = HB_FALSE;
#ifdef LETO_CLIENTLOG
            leto_clientlog( NULL, 0, "LetoDbGoTo found record %lu in skip buffer", pTable->ulRecNo );
#endif
            pTable->Buffer.ulShoots++;
            fFound = HB_TRUE;
            break;
         }
         ulRecLen = HB_GET_LE_UINT24( ptrBuf );
         if( ! ulRecLen || ulRecLen > 0xFFFF )  /* malicious data in buffer */
            break;
         ptrBuf += ulRecLen + 3;
      }
      while( ! leto_OutBuffer( &pTable->Buffer, ( char * ) ptrBuf ) );

   }

   return fFound;
}

HB_ERRCODE LetoDbGoTo( LETOTABLE * pTable, unsigned long ulRecNo )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   LETO_TX_APPEND_ROW * pRow = leto_LockedAppendFind( pConnection, pTable, ulRecNo );

   if( pRow && pRow->uiRecordLen == pTable->uiRecordLen )
   {
      HB_USHORT ui;
      HB_ERRCODE err;
      memcpy( pTable->pRecord, pRow->pRecord, pTable->uiRecordLen );
      pTable->ulRecNo = ulRecNo;
      pTable->fBof = pTable->fEof = pTable->fFound = pTable->fDeleted = HB_FALSE;
      pTable->ptrBuf = NULL;
      pTable->fTransOverlay = HB_FALSE;
      err = leto_RefreshTransRecord( pConnection, pTable );
      /* Memo payloads live in the transaction buffer. Restore the memo
         presence bits so the RDD knows to request those payloads. */
      for( ui = 0; err == HB_SUCCESS && ui < pTable->uiFieldExtent; ++ui )
      {
         LETOFIELD * pField = &pTable->pFields[ ui ];
         if( pField->uiType == HB_FT_MEMO || pField->uiType == HB_FT_BLOB ||
             pField->uiType == HB_FT_PICTURE || pField->uiType == HB_FT_OLE )
         {
            unsigned long ulLen = 0;
            if( ! LetoDbGetMemo( pTable, ui + 1, &ulLen ) )
               return HB_FAILURE;
            if( pField->uiLen == 4 )
               HB_PUT_LE_UINT32( pTable->pRecord + pTable->pFieldOffset[ ui ], ulLen ? 1 : 0 );
            else
               pTable->pRecord[ pTable->pFieldOffset[ ui ] + pField->uiLen - 1 ] = ulLen ? '1' : ' ';
         }
      }
      return err;
   }

   Leto_VarExprSync( pConnection, pTable->pFilterVar, HB_FALSE );

   if( ! leto_GoToBuffer( pConnection, pTable, ulRecNo ) )
   {
      char     szData[ 32 ];
      HB_ULONG ulLen;

      ulLen = eprintf( szData, "%c;%lu;%lu;%c;", LETOCMD_goto, pTable->hTable, ulRecNo,
                               ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ) );
      if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
         return 1;
      leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
      pTable->ptrBuf = NULL;
      if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();
   }

   if( pTable->fEof )
   {
      HB_ULONG ulLast = leto_LockedAppendLast( pConnection, pTable );
      if( ulLast && pTable->ulRecNo <= ulLast )
         pTable->ulRecNo = ulLast + 1;
   }
   return 0;
}

/* element to note a change for the next request, NULL if it must be sent now */
/* OrdListClear() needs no answer: it is noted here and sent together with the
   next request of the connection, see leto_DeferSend(), so the server gets all
   requests in the same sequence. */
static LETODEFER * leto_DeferNote( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   HB_USHORT ui;

   if( pConnection->fTransActive || pConnection->uiDeferUnread >= LETO_DEFER_MAX )
      return NULL;

   for( ui = 0; ui < pConnection->uiDefer; ui++ )
   {
      if( pConnection->aDefer[ ui ].hTable == pTable->hTable )
         break;
   }
   if( ui == LETO_DEFER_MAX )
      return NULL;
   if( ui == pConnection->uiDefer )
   {
      memset( &pConnection->aDefer[ ui ], 0, sizeof( LETODEFER ) );
      pConnection->aDefer[ ui ].hTable = pTable->hTable;
      pConnection->uiDefer++;
   }
   return &pConnection->aDefer[ ui ];
}

static void leto_DeferForget( LETOCONNECTION * pConnection, unsigned long hTable )
{
   HB_USHORT ui;

   for( ui = 0; ui < pConnection->uiDefer; ui++ )
   {
      if( pConnection->aDefer[ ui ].hTable == hTable )
      {
         pConnection->uiDefer--;
         if( ui < pConnection->uiDefer )
            memmove( &pConnection->aDefer[ ui ], &pConnection->aDefer[ ui + 1 ],
                     ( pConnection->uiDefer - ui ) * sizeof( LETODEFER ) );
         break;
      }
   }
}

/* Natural-order navigation for locked tables with pending appends.
   The caller excludes active filters and orders. */
HB_ERRCODE leto_SkipLockedAppends( LETOTABLE * pTable, HB_LONG lSkip )
{
   HB_ULONG ulCount, ulPos;
   int iDirection = lSkip > 0 ? 1 : -1;
   if( LetoDbRecCount( pTable, &ulCount ) != HB_SUCCESS )
      return HB_FAILURE;
   ulPos = pTable->fEof ? ulCount + 1 : pTable->ulRecNo;
   while( lSkip )
   {
      if( iDirection > 0 )
      {
         if( ulPos > ulCount )
            return HB_SUCCESS;
         ++ulPos;
      }
      else
      {
         if( ulPos <= 1 )
         {
            if( ulCount && LetoDbGoTo( pTable, 1 ) != HB_SUCCESS )
               return HB_FAILURE;
            pTable->fBof = HB_TRUE;
            return HB_SUCCESS;
         }
         --ulPos;
      }
      if( ulPos > ulCount )
      {
         if( LetoDbGoTo( pTable, 0 ) != HB_SUCCESS )
            return HB_FAILURE;
         pTable->ulRecNo = ulCount + 1;
         pTable->fEof = HB_TRUE;
         pTable->fBof = ulCount == 0;
         return HB_SUCCESS;
      }
      if( LetoDbGoTo( pTable, ulPos ) != HB_SUCCESS )
         return HB_FAILURE;
      if( ! hb_setGetDeleted() || ! pTable->fDeleted )
         lSkip -= iDirection;
   }
   return HB_SUCCESS;
}

HB_ERRCODE LetoDbGoBottom( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          sData[ 32 ];
   unsigned long ulLen;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   Leto_VarExprSync( pConnection, pTable->pFilterVar, HB_FALSE );

   /* bottom record that came with USE or ordListAdd, see leto_BottomValid() */
   if( pTable->pBottomRec )
   {
      if( leto_BottomValid( pConnection, pTable ) )
      {
         leto_ParseRecord( pConnection, pTable, pTable->pBottomRec );
         pTable->ptrBuf = NULL;
         leto_BottomForget( pTable );
#ifdef LETO_CLIENTLOG
         leto_clientlog( NULL, 0, "LetoDbGoBottom answered from prefetched record %lu", pTable->ulRecNo );
#endif
         return 0;
      }
      leto_BottomForget( pTable );
   }

   ulLen = eprintf( sData, "%c;%lu;-2;%c;", LETOCMD_goto, pTable->hTable,
                           ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ) );
   if( ! leto_SendRecv( pConnection, sData, ulLen, 1021 ) )
      return 1;

   leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
   pTable->ptrBuf = NULL;
   if( pTable->fAutoRefresh )
      pTable->llCentiSec = leto_MilliSec();

   return 0;
}

HB_ERRCODE LetoDbGoTop( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          sData[ 32 ];
   unsigned long ulLen;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   Leto_VarExprSync( pConnection, pTable->pFilterVar, HB_FALSE );

   ulLen = eprintf( sData, "%c;%lu;-1;%c;", LETOCMD_goto, pTable->hTable,
                           ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ) );
   if( ! leto_SendRecv( pConnection, sData, ulLen, 1021 ) )
      return 1;

   leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
   pTable->ptrBuf = NULL;
   if( pTable->fAutoRefresh )
      pTable->llCentiSec = leto_MilliSec();

   return 0;
}

HB_ERRCODE LetoDbSkip( LETOTABLE * pTable, long lToSkip )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   HB_ULONG         ulDataLen;
   const char *     ptr;
   char             sData[ 42 ];
   const HB_BOOL    fBof = pTable->fBof, fEof = pTable->fEof;
   HB_COUNTER       nChanges;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   Leto_VarExprSync( pConnection, pTable->pFilterVar, HB_FALSE );

   /* read ahead with another SET DELETED: the buffer holds the wrong records to skip to */
   if( lToSkip && pTable->ptrBuf && pTable->fBufDeleted != hb_setGetDeleted() )
      pTable->ptrBuf = NULL;

   if( leto_SkipBufValid( pTable ) )
   {
      if( ! lToSkip )
         return 0;
      else
      {
         HB_ULONG       ul = 0;
         const HB_ULONG ulSkips = ( HB_ULONG ) ( lToSkip > 0 ? lToSkip : -lToSkip );

         if( pTable->BufDirection == ( lToSkip > 0 ? 1 : -1 ) )
         {
            while( ul < ulSkips )
            {
               pTable->ptrBuf += HB_GET_LE_UINT24( pTable->ptrBuf ) + 3;
               if( leto_OutBuffer( &pTable->Buffer, ( char * ) pTable->ptrBuf ) )
               {
                  ul = 0;
                  break;
               }
               else
                  ul++;
            }
            pTable->uiRecInBuf += ul;
         }
         else if( pTable->uiRecInBuf >= ulSkips )
         {
            HB_BOOL fFound = HB_TRUE;

            pTable->ptrBuf = pTable->Buffer.pBuffer;
            while( ul < pTable->uiRecInBuf - ulSkips )
            {
               pTable->ptrBuf += HB_GET_LE_UINT24( pTable->ptrBuf ) + 3;
               if( leto_OutBuffer( &pTable->Buffer, ( char * ) pTable->ptrBuf ) )
               {
                  fFound = HB_FALSE;
                  break;
               }
               else
                  ul++;
            }
            pTable->uiRecInBuf -= ulSkips;
            if( fFound )
               ul = ulSkips;
            else
               ul = 0;
         }

         if( ul == ulSkips )
         {
            leto_ParseRecord( pConnection, pTable, ( char * ) pTable->ptrBuf );
            pTable->Buffer.ulShoots++;
            return 0;
         }
      }
   }

   /* if( lToSkip == 0 || pTable->iBufRefreshTime < 0 ) will fetch only one record */
   /* At Eof() of an order record number 0 keeps the server there: the number after the last
      record may be a real record meanwhile, appended by another alias or program. */
   ulDataLen = eprintf( sData, "%c;%lu;%ld;%lu;%c;%c;", LETOCMD_skip, pTable->hTable, lToSkip,
                        lToSkip && fEof && pTable->pTagCurrent ? 0UL : pTable->ulRecNo, ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ),
                        pTable->iBufRefreshTime >= 0 ? 'T' : 'F'  );
   nChanges = leto_TableChanges( pTable );
   ulDataLen = leto_SendRecv( pConnection, sData, ulDataLen, 1020 );
   if( ! ulDataLen-- )  /* first char is '+' */
      return 1;

   ptr = leto_firstchar( pConnection );
   leto_ParseRecord( pConnection, pTable, ptr );
   if( lToSkip )
   {
      leto_setSkipBuf( pTable, ptr, ulDataLen );
      pTable->nBufChanges = nChanges;
      pTable->BufDirection = ( lToSkip > 0 ? 1 : -1 );
      pTable->fBufDeleted = hb_setGetDeleted();
      pTable->uiRecInBuf = 0;
   }
   else
   {
      /* only refreshes the record: DBFCDX keeps both flags */
      pTable->fBof = fBof;
      pTable->fEof = fEof;
      pTable->ptrBuf = NULL;
      if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();
   }

   return 0;
}

HB_ERRCODE LetoDbSeek( LETOTABLE * pTable, const char * szKey, HB_USHORT uiKeyLen, HB_BOOL fSoftSeek, HB_BOOL fFindLast )
{
   if( szKey )
   {
      LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
      char          szData[ LETO_MAX_KEY + LETO_MAX_TAGNAME + 56 ];
      unsigned long ulLen;

      if( pTable->uiUpdated )
         LetoDbPutRecord( pTable );
      Leto_VarExprSync( pConnection, pTable->pFilterVar, HB_FALSE );

      ulLen = eprintf( szData, "%c;%lu;%c;", LETOCMD_seek, pTable->hTable,
                       ( char ) ( ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 )
                                  | ( fSoftSeek ? 0x10 : 0 )
                                  | ( fFindLast ? 0x20 : 0 ) ) );
      leto_AddKeyToBuf( szData, szKey,  uiKeyLen ? uiKeyLen : strlen( szKey ), &ulLen );  /* trailing */
      if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
         return 1;

      leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
      pTable->ptrBuf = NULL;
      if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();
   }

   return 0;
}

HB_ERRCODE LetoDbLocate( LETOTABLE * pTable, HB_BOOL fContinue, const char * szFor, const char * szWhile,
                         HB_LONG lNext, HB_LONG lRecNo, HB_LONG lRest )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   if( pConnection )
   {
      HB_ULONG ulLen = ( szFor ? strlen( szFor ) : 0 ) + ( szWhile ? strlen( szWhile ) : 0 ) + 64;
      char *   szData = ( char * ) hb_xgrab( ulLen );

      if( ! fContinue )
         ulLen = eprintf( szData, "%c;%lu;F;%lu;%s;%s;%ld;%ld;%ld;", LETOCMD_locate, pTable->hTable, pTable->ulRecNo,
                                                                     szFor, szWhile, lNext, lRecNo, lRest );
      else
         ulLen = eprintf( szData, "%c;%lu;T;%lu;", LETOCMD_locate, pTable->hTable, pTable->ulRecNo );

      if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) )
      {
         hb_xfree( szData );
         return HB_FAILURE;
      }
      hb_xfree( szData );

      if( strncmp( pConnection->szBuffer, "-00", 3 ) )
      {
         leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
         pTable->ptrBuf = NULL;
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = leto_MilliSec();

         return *pConnection->szBuffer == '+' ? HB_SUCCESS : HB_FAILURE;
      }
   }

   return HB_FAILURE;
}

HB_ERRCODE LetoDbClearFilter( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ 24 ];
   unsigned long ulLen;

   pTable->ptrBuf = NULL;
   ulLen = eprintf( szData, "%c;%lu;X;", LETOCMD_filt, pTable->hTable );
   if( ! leto_SendRecv2( pConnection, szData, ulLen, 1026 ) )
   {
      pConnection->iError = 1026;
      return 1;
   }

   return 0;
}

HB_ERRCODE LetoDbSetFilter( LETOTABLE * pTable, const char * szFilter, HB_BOOL fForceOpt )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char *        pData;
   unsigned long ulLen;

   if( szFilter && ( ulLen = strlen( szFilter ) ) > 0 )
   {
      pTable->ptrBuf = NULL;
      pData = ( char * ) hb_xgrab( ulLen + 36 );
      ulLen = eprintf( pData, "%c;%lu;%c;%s", LETOCMD_filt, pTable->hTable, fForceOpt ? 'T' : 'F', szFilter );
      if( ! leto_SendRecv( pConnection, pData, ulLen, 1026 ) )
      {
         hb_xfree( pData );
         return 1;
      }
      hb_xfree( pData );

      if( *( pConnection->szBuffer + 1 ) == '-' )  /* ok, '-' indicates not optimized */
         return 1;
   }
   else  /* also pre-checked in letoSetFilter */
   {
      pConnection->iError = 1026;
      return 1;
   }

   return 0;
}

/* unused */
unsigned int LetoDbSetRelation( LETOTABLE * pTable, HB_USHORT uiChildArea, const char * szRelation )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   if( pConnection && pConnection->uiServerMode >= 3 && szRelation )
   {
      char *        pData = ( char * ) hb_xgrab( strlen( szRelation ) + 32 );
      unsigned long ulLen = eprintf( pData, "%c;%lu;01;%u;%s;", LETOCMD_rela, pTable->hTable,
                                            uiChildArea, szRelation );
      if( ! leto_SendRecv( pConnection, pData, ulLen, 1026 ) )
      {
         hb_xfree( pData );
         return 1;
      }
      hb_xfree( pData );
      return 0;
   }

   return 1;
}

/* unused */
unsigned int LetoDbClearRelation( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   if( pConnection && pConnection->uiServerMode >= 3 )
   {
      char     szData[ 24 ];
      HB_ULONG ulLen = eprintf( szData, "%c;%lu;02;", LETOCMD_rela, pTable->hTable );

      if( leto_SendRecv( pConnection, szData, ulLen, 1026 ) )
         return 0;
   }

   return 1;
}

HB_ERRCODE LetoDbCommit( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ 32 ];
   unsigned long ulLen;

   if( pConnection->fTransActive || pTable->fReadonly )
   {
      pConnection->iError = 1;
      return HB_FAILURE;
   }

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   ulLen = eprintf( szData, "%c;%lu;%lu;", LETOCMD_flush, pTable->hTable, pTable->ulRecNo );
   if( pTable->fModStamp )  /* server answer with record with updated values */
   {
      if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      {
         if( *( pConnection->szBuffer ) != '+' )
         {
            pConnection->iError = 1011;
            return 1;
         }
         leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
         pTable->ptrBuf = NULL;
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = leto_MilliSec();
      }
      else
         return 1;
   }
   else if( ! leto_SendRecv2( pConnection, szData, ulLen, 1011 ) )
      return 1;
   else if( pConnection->hSocketErr != HB_NO_SOCKET )
   {
      /* MT client: flush was sent without waiting for an answer. Wait for a ping answer so
         dbCommit() returns only after the server has processed the flush (same connection, same order). */
      if( ! LetoPing( pConnection ) )
      {
         pConnection->fMustResync = HB_TRUE;
         pConnection->iError = 1000;
         return 1;
      }
   }

   return HB_SUCCESS;
}

HB_ERRCODE LetoDbPutRecord( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   HB_BOOL       fAppend = ( pTable->uiUpdated & LETO_FLAG_UPD_APPEND );
   HB_USHORT     ui, uiUpd = 0;
   char *        szData, * pData, * ptr;
   HB_ULONG      ulLen;
   HB_U64        ullFieldsChanged = 0;
   HB_BOOL       fFieldsOverflow = HB_FALSE;
   int           iRet = 0;
   char          cUnlockFlag;

   if( fAppend )
      cUnlockFlag = ( pTable->uiUpdated & LETO_FLAG_UPD_UNLOCK ) ? '1' : '0';
   else
      cUnlockFlag = ( pTable->uiUpdated & LETO_FLAG_UPD_UNLOCK ) ? '0' : ' ';

   if( pTable->fReadonly )
      return HB_FAILURE;

   for( ui = 0; ui < pTable->uiFieldExtent; ui++ )
   {
      if( ( pTable->uiUpdated & LETO_FLAG_UPD_ALL ) )  /* pTable->fHaveMemo */
      {
         switch( ( pTable->pFields + ui )->uiType )
         {
            case HB_FT_MEMO:
            case HB_FT_BLOB:
            case HB_FT_PICTURE:
            case HB_FT_OLE:
               break;

            default:
               uiUpd++;
         }
      }
      else if( pTable->pFieldUpd[ ui ] )
         uiUpd++;
   }
   szData = ( char * ) hb_xgrab( pTable->uiRecordLen + ( uiUpd * 8 ) + 20 );
   pData = szData + 4;

   if( fAppend )
      pData += eprintf( pData, "%c;%lu;%c%c;%d;", LETOCMD_add, pTable->hTable, pTable->fHaveAutoinc ? '0' : ' ', cUnlockFlag, uiUpd );
   else
      pData += eprintf( pData, "%c;%lu;%c%lu;%d;", LETOCMD_upd, pTable->hTable, cUnlockFlag, pTable->ulRecNo, uiUpd );

   *pData++ = ( pTable->uiUpdated & LETO_FLAG_UPD_DELETE ) ? ( ( pTable->fDeleted ) ? '1' : '2' ) : '0';
   *pData++ = ';';

   if( ( pTable->uiUpdated & LETO_FLAG_UPD_FLUSH ) && ! pConnection->fTransActive )
   {
      if( fAppend )
         szData[ 4 ] = LETOCMD_cmta;
      else
         szData[ 4 ] = LETOCMD_cmtu;
   }

   if( uiUpd )  /* updated fields, no memo */
   {
      LETOFIELD *  pField;
      HB_BOOL      fTwoBytes = ( pTable->uiFieldExtent > 255 );
      unsigned int uiLen, uiRealLen;
      char *       ptrEnd;

      for( ui = 0; ui < pTable->uiFieldExtent; ui++ )
      {
         if( pTable->pFieldUpd[ ui ] || ( pTable->uiUpdated & LETO_FLAG_UPD_ALL ) )
         {
            pField = pTable->pFields + ui;
            ptr = ( char * ) ( pTable->pRecord + pTable->pFieldOffset[ ui ] );
            if( ! fTwoBytes )
               *pData++ = ( HB_BYTE ) ( ui + 1 ) & 0xFF;
            else
            {
               uiLen = ui + 1;
               *pData++ = ( HB_BYTE ) uiLen & 0xFF;
               uiLen >>= 8;
               *pData++ = ( HB_BYTE ) uiLen & 0xFF;
            }

            switch( pField->uiType )
            {
               case HB_FT_STRING:
                  if( pField->uiFlags )  /* binary, compressed, encrypted, ... */
                     uiRealLen = pField->uiLen;
                  else  /* Trimmed field length */
                  {
                     ptrEnd = ptr + pField->uiLen - 1;
                     while( ptrEnd > ptr && *ptrEnd == ' ' )
                        ptrEnd--;
                     uiRealLen = ptrEnd - ptr + ( *ptrEnd == ' ' ? 0 : 1 );
                  }
                  if( pField->uiLen < 256 )
                  {
                     *pData = ( HB_BYTE ) uiRealLen & 0xFF;
                     uiLen = 1;
                  }
                  else
                  {
                     uiLen = leto_n2b( pData + 1, uiRealLen );
                     *pData = ( HB_BYTE ) uiLen & 0xFF;
                     uiLen++;
                  }
                  pData += uiLen;
                  memcpy( pData, ptr, uiRealLen );
                  pData += uiRealLen;
                  break;

               case HB_FT_LONG:
               case HB_FT_FLOAT:
                  ptrEnd = ptr + pField->uiLen - 1;
                  while( ptrEnd > ptr && *ptr == ' ' )
                     ptr++;
                  uiRealLen = ptrEnd - ptr + 1;
                  *pData = ( HB_BYTE ) uiRealLen & 0xFF;
                  pData++;
                  memcpy( pData, ptr, uiRealLen );
                  pData += uiRealLen;
                  break;

               case HB_FT_DATE:
                  memcpy( pData, ptr, pField->uiLen );
                  pData += pField->uiLen;
                  break;

               case HB_FT_LOGICAL:
                  *pData++ = *ptr;
                  break;

               /* binary fields */
               case HB_FT_INTEGER:
               case HB_FT_CURRENCY:
               case HB_FT_DOUBLE:
               case HB_FT_CURDOUBLE:
               case HB_FT_TIME:
               case HB_FT_MODTIME:
               case HB_FT_TIMESTAMP:
               case HB_FT_AUTOINC:
               case HB_FT_ROWVER:
                  memcpy( pData, ptr, pField->uiLen );
                  pData += pField->uiLen;
                  break;

               case HB_FT_ANY:
                  if( pField->uiLen == 3 || pField->uiLen == 4 )
                  {
                     memcpy( pData, ptr, pField->uiLen );
                     pData += pField->uiLen;
                  }
                  else
                  {
                     *pData++ = *ptr;
                     switch( *ptr++ )
                     {
                        case 'D':
                           memcpy( pData, ptr, 8 );
                           pData += 8;
                           break;

                        case 'L':
                           *pData++ = *ptr;
                           break;

                        case 'N':
                           uiLen = ( ( HB_UCHAR ) *ptr ) & 0xFF;
                           memset( pData, ' ', pField->uiLen - uiLen );
                           memcpy( pData + ( pField->uiLen - uiLen ), ptr, uiLen );
                           pData += uiLen + 1;
                           break;

                        case 'C':
                           uiLen = leto_b2n( ptr, 2 );
                           memcpy( pData, ptr, uiLen + 2 );
                           pData += uiLen + 2;
                           break;
                     }
                  }
                  break;
            }
            if( ! --uiUpd )  /* done, skip remaining fields of table */
               break;
         }
      }
   }
   ulLen = pData - szData - 4;
   if( pConnection->fTransActive && ! fAppend )
   {
      for( ui = 0; ui < pTable->uiFieldExtent; ++ui )
         if( pTable->pFieldUpd[ ui ] || ( pTable->uiUpdated & LETO_FLAG_UPD_ALL ) )
         {
            if( ui < 64 )
               ullFieldsChanged |= ( ( HB_U64 ) 1 << ui );
            else
               fFieldsOverflow = HB_TRUE;
         }
   }
   leto_SetUpdated( pTable, LETO_FLAG_UPD_NONE );

   if( pConnection->fTransActive )
   {
      pData = leto_AddLen( szData + 4, &ulLen, HB_TRUE );  /* before */
      leto_AddTransBuffer( pConnection, pData, ulLen );
      if( ! fAppend && pTable->ulRecNo )
      {
         TRANSACTLIST * pEntry = leto_AddTransList( pConnection, pTable );
         pEntry->ullFieldsChanged |= ullFieldsChanged;
         pEntry->fFieldsOverflow |= fFieldsOverflow;
      }
      else
         leto_AddTransAppend( pConnection, pTable );
   }
   else  /* send without extra pre-leading length */
   {
      int iOk;

      /* The skip buffer can still contain the record image from before the write. */
      pTable->ptrBuf = NULL;

      if( fAppend )  /* wait for answer */
         iOk = leto_SendRecv( pConnection, szData + 4, ulLen, 0 );
      else
         iOk = leto_SendRecv2( pConnection, szData + 4, ulLen, 1021 );
      leto_TableChanged( pTable );
      pTable->fWritten = HB_TRUE;

      ptr = pConnection->szBuffer;
      if( ! iOk )
      {
         if( *ptr == '-' )
         {
            unsigned int uErr;

            if( ptr[ 4 ] == ':' )
               sscanf( ptr + 5, "%u-%d-", &uErr, &pConnection->iError );
            else
               pConnection->iError = 1021;
         }
         iRet = 1;
      }
      else if( fAppend && *ptr == '+' )
      {
         ptr++;
         if( ! pTable->fHaveAutoinc )
            pTable->ulRecNo = strtoul( ptr, NULL, 10 );
         else
            leto_ParseRecord( pConnection, pTable, ptr );
      }
      else if( fAppend )
      {
         unsigned int uErr;

         if( ptr[ 4 ] == ':' )
            sscanf( ptr + 5, "%u-%d-", &uErr, &pConnection->iError );
         else
            pConnection->iError = 1021;
         iRet = 1;
      }
   }
   hb_xfree( szData );

   return iRet;
}

static void leto_AddRecLock( LETOTABLE * pTable, HB_ULONG ulRecNo )
{
   HB_ULONG ulPos = 0;

   /* [re-]allocate locks array for the table */
   if( ! pTable->pLocksPos )
   {
      pTable->ulLocksAlloc = 64;
      pTable->pLocksPos = ( HB_ULONG * ) hb_xgrab( sizeof( HB_ULONG ) * pTable->ulLocksAlloc );
      pTable->ulLocksMax = 0;
   }
   else if( pTable->ulLocksMax == pTable->ulLocksAlloc )
   {
      pTable->pLocksPos = ( HB_ULONG * ) hb_xrealloc( pTable->pLocksPos, sizeof( HB_ULONG ) * ( pTable->ulLocksAlloc + 64 ) );
      pTable->ulLocksAlloc += 64;
   }

   /* search if already registered */
   while( ulPos < pTable->ulLocksMax )
   {
      if( pTable->pLocksPos[ ulPos ] == ulRecNo )
         break;
      ulPos++;
   }

   if( ulPos == pTable->ulLocksMax )
      pTable->pLocksPos[ pTable->ulLocksMax++ ] = ulRecNo;
}

void leto_DelRecLock( LETOTABLE * pTable, HB_ULONG ulRecNo )
{
   HB_ULONG ulPos;

   for( ulPos = 0; ulPos < pTable->ulLocksMax; ulPos++ )
   {
      if( pTable->pLocksPos[ ulPos ] == ulRecNo )
      {
         pTable->ulLocksMax--;
         if( ulPos < pTable->ulLocksMax )
         {
            HB_ULONG * pList = pTable->pLocksPos + ulPos;

            memmove( pList, pList + 1, ( pTable->ulLocksMax - ulPos ) * sizeof( HB_ULONG ) );
         }
         break;
      }
   }
}

#if ! defined( __LETO_C_API__ )
/* 1 = reserved, 0 = unsupported server, -1 = reservation rejected. */
static int leto_ReserveAppend( LETOCONNECTION * pConnection, LETOTABLE * pTable,
                               HB_ULONG * pulRecNo )
{
   char request[ 48 ], * end;
   HB_ULONG len, rec;
   int n;
   len = leto_DataSendRecv( pConnection, LETO_TXAPP_PROBE, sizeof( LETO_TXAPP_PROBE ) - 1 );
   if( ! len )
      return -1;
   if( len != sizeof( LETO_TXAPP_REPLY ) - 1 ||
       memcmp( pConnection->szBuffer, LETO_TXAPP_REPLY, len ) )
      return 0;
   n = sprintf( request, "%c;%lu;%d;", LETOCMD_dbi, pTable->hTable, LETO_TXAPP_DBI );
   len = leto_DataSendRecv( pConnection, request, n );
   if( len < 3 || pConnection->szBuffer[ 0 ] != '+' )
      return -1;
   rec = strtoul( pConnection->szBuffer + 1, &end, 10 );
   if( ! rec || *end != ';' || rec > 0xffffffffUL )
      return -1;
   *pulRecNo = rec;
   return 1;
}
#endif

HB_ERRCODE LetoDbAppend( LETOTABLE * pTable, unsigned int fUnLockAll )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
#if ! defined( __LETO_C_API__ )
   HB_ULONG ulReserved = 0;
#endif

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
#if ! defined( __LETO_C_API__ )
   if( pConnection->fTransActive && pConnection->fTxGuard &&
       pTable->fShared && ! pTable->fFLocked && ! pTable->fHaveAutoinc )
   {
      int status = leto_ReserveAppend( pConnection, pTable, &ulReserved );
      if( status < 0 )
      {
         pConnection->iError = 201;
         /* The server may have granted a reservation before a lost reply. */
         pConnection->fSqlRollbackOnly = HB_TRUE;
         return HB_FAILURE;
      }
      if( ulReserved && ! leto_LockedAppendLast( pConnection, pTable ) )
         pTable->ulRecCount = ulReserved - 1;
   }
   /* A shared table with a caller-owned file lock has a stable physical
      count. Refresh it under that lock before assigning the first append. */
   if( pConnection->fTransActive && pTable->fShared && pTable->fFLocked &&
       ! pTable->fHaveAutoinc && ! leto_LockedAppendLast( pConnection, pTable ) )
   {
      HB_ULONG ulCount;
      pTable->ulRecCount = 0;
      if( LetoDbRecCount( pTable, &ulCount ) != HB_SUCCESS )
         return HB_FAILURE;
   }
#endif
   if( pConnection->fTransActive && fUnLockAll )
      fUnLockAll = HB_FALSE;  /* changed: leave! other locks */
   if( fUnLockAll )
      leto_SetUpdated( pTable, LETO_FLAG_UPD_APPEND | LETO_FLAG_UPD_UNLOCK );
   else
      leto_SetUpdated( pTable, LETO_FLAG_UPD_APPEND );
   if( pTable->fModStamp )
      pTable->uiUpdated |= LETO_FLAG_UPD_FLUSH;
   pTable->fBof = pTable->fEof = pTable->fFound = pTable->fDeleted = HB_FALSE;
   pTable->ptrBuf = NULL;
   pTable->ulRecCount++;
   pTable->ulRecNo = 0;  /* needed at server side for transactions to be zero*/

   /* if pTable->fHaveAutoinc, autoinc-values will be received in LetoDbPutRecord() */
   leto_SetBlankRecord( pTable );
   if( LetoDbPutRecord( pTable ) == HB_SUCCESS )
   {
      /* Exclusive opens and caller-owned file locks protect the count
         until commit. Autoincrement still requires the server response. */
#if ! defined( __LETO_C_API__ )
      if( pConnection->fTransActive && ( ! pTable->fShared || pTable->fFLocked || ulReserved ) &&
          ! pTable->fHaveAutoinc )
      {
         LETO_TX_APPEND_ROW * pRow = ( LETO_TX_APPEND_ROW * ) hb_xgrab( sizeof( LETO_TX_APPEND_ROW ) );
         HB_ULONG ulLast = leto_LockedAppendLast( pConnection, pTable );
         --pTable->ulRecCount;  /* keep the cached server count unchanged */
         if( ulLast < pTable->ulRecCount )
            ulLast = pTable->ulRecCount;
         pRow->hTable = pTable->hTable;
         pRow->ullTableIdentity = pTable->ullTableIdentity;
         pRow->ulRecNo = ulReserved ? ulReserved : ulLast + 1;
         pRow->uiRecordLen = pTable->uiRecordLen;
         pRow->pRecord = ( HB_BYTE * ) hb_xgrab( pTable->uiRecordLen );
         memcpy( pRow->pRecord, pTable->pRecord, pTable->uiRecordLen );
         pRow->pNext = pConnection->pLockedAppends;
         pConnection->pLockedAppends = pRow;
         pTable->ulRecNo = pRow->ulRecNo;
         leto_AddTransList( pConnection, pTable );
         if( ulReserved )
         {
            HB_USHORT ui;
            for( ui = 0; ui < pConnection->uiTransAppend; ++ui )
               if( pConnection->pTransAppend[ ui ].pTable == pTable )
                  pConnection->pTransAppend[ ui ].ulRecNo = ulReserved;
         }
      }
#endif
      if( ! pTable->fFLocked && pTable->fShared && ! pTable->fReadonly )
         pTable->fRecLocked = HB_TRUE;
      if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();

      if( pTable->ulRecNo && ! leto_LockedAppendFind( pConnection, pTable, pTable->ulRecNo ) )
      {
         if( fUnLockAll )
            pTable->ulLocksMax = 0;
         leto_AddRecLock( pTable, pTable->ulRecNo );
      }

      return HB_SUCCESS;
   }

#if ! defined( __LETO_C_API__ )
   if( ulReserved )
      pConnection->fSqlRollbackOnly = HB_TRUE;
#endif
   return HB_FAILURE;
}

HB_ERRCODE LetoDbEvalSort( LETOTABLE * pTable, const char * szBlock, const char * szFor, const char * szWhile,
                           long lNext, long lRecNo, int iRest, HB_BOOL fResultSet, HB_BOOL fNeedLock, HB_BOOL fBackward, HB_BOOL fStay,
                           PHB_ITEM * pParams, const char * szJoins, const char * szSortBlock, HB_U32 ulResultFields )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   const char * aszExpr[] = { szBlock, szFor, szWhile };
   HB_SIZE anExprLen[ 3 ];
   HB_SIZE nLenJoins = szJoins ? strlen( szJoins ) : 0;
   HB_SIZE nLenSort = szSortBlock ? strlen( szSortBlock ) : 0;
   char szHeader[ 32 ], szOptions[ 96 ];
   int iHeader = hb_snprintf( szHeader, sizeof( szHeader ), "%c;%lu;", LETOCMD_dbeval, pTable->hTable );
   int iOptions = hb_snprintf( szOptions, sizeof( szOptions ), "%ld;%ld;%d;%c;%c;%c;%c;%lu;",
                               lNext, lRecNo, iRest, fResultSet ? 'T' : 'F', fNeedLock ? 'T' : 'F',
                               fBackward ? 'T' : 'F', fStay ? 'T' : 'F', pTable->ulRecNo );
   HB_U64 nLen = ( HB_U64 ) ( iHeader + iOptions + 16 );  /* expression lengths and separators, plus join separator */
   char * szData, * ptr;
   HB_ULONG ulReplyLen, ulRecLen, ulRecNo = pTable->ulRecNo;
   unsigned int ui;

   if( nLenJoins > LETO_MAX_RECV_BLOCK )
      return 1;
   nLen += nLenJoins;
   if( nLenSort && ! fResultSet )
      return 1;
   if( nLenSort > LETO_MAX_RECV_BLOCK )
      return 1;
   if( nLenSort )
   {
      if( ! ulResultFields )
         return 1;
      nLen += 20 + nLenSort;
   }
   for( ui = 0; ui < 3; ++ui )
   {
      anExprLen[ ui ] = aszExpr[ ui ] ? strlen( aszExpr[ ui ] ) : 0;
      if( anExprLen[ ui ] > LETO_MAX_RECV_BLOCK )
         return 1;
      nLen += anExprLen[ ui ];
   }
   if( nLen > LETO_MAX_RECV_BLOCK )
      return 1;

   ptr = szData = ( char * ) hb_xgrab( ( HB_SIZE ) nLen );
   memcpy( ptr, szHeader, ( HB_SIZE ) iHeader );
   ptr += iHeader;
   for( ui = 0; ui < 3; ++ui )
   {
      HB_PUT_LE_UINT32( ptr, ( HB_U32 ) anExprLen[ ui ] );
      ptr += 4;
      if( anExprLen[ ui ] )
      {
         memcpy( ptr, aszExpr[ ui ], anExprLen[ ui ] );
         ptr += anExprLen[ ui ];
      }
      *ptr++ = ';';
   }
   memcpy( ptr, szOptions, ( HB_SIZE ) iOptions );
   ptr += iOptions;
   if( nLenJoins )
   {
      memcpy( ptr, szJoins, nLenJoins );
      ptr += nLenJoins;
   }
   *ptr++ = ';';
   if( nLenSort )
   {
      memcpy( ptr, "LSRT", 4 );
      ptr += 4;
      HB_PUT_LE_UINT32( ptr, ( HB_U32 ) nLenSort );
      ptr += 4;
      HB_PUT_LE_UINT32( ptr, ulResultFields );
      ptr += 4;
      memcpy( ptr, szSortBlock, nLenSort );
      ptr += nLenSort;
      HB_PUT_LE_UINT32( ptr, ( HB_U32 ) nLenSort );
      ptr += 4;
      memcpy( ptr, "TRSL", 4 );
      ptr += 4;
   }

   ulReplyLen = leto_SendRecv( pConnection, szData, ( HB_ULONG ) ( ptr - szData ), 0 );
   hb_xfree( szData );
   if( ! ulReplyLen || *pConnection->szBuffer != '+' )
      return 1;

   ulRecLen = ulReplyLen >= 4 ? HB_GET_LE_UINT24( pConnection->szBuffer + 1 ) : 0;
   if( ulRecLen < 11 || ulRecLen > ulReplyLen - 4 )
   {
      pConnection->iError = 1021;
      return 1;
   }

#if ! defined( __LETO_C_API__ )
   if( pParams )
   {
      HB_ULONG ulAvailable = ulReplyLen - 4 - ulRecLen;
      char * pResult = pConnection->szBuffer + 4 + ulRecLen;
      HB_U32 ulStored = ulAvailable >= 4 ? HB_GET_LE_UINT32( pResult ) : 0;
      HB_U32 ulPayload = ulStored & 0x7FFFFFFF;
      HB_ULONG ulDataLen;
      HB_SIZE nSerLen;
      const char * pPar;

      if( ! ulPayload || ulPayload > ulAvailable - 4 ||
          ( ( ulStored & 0x80000000 ) &&
            ( ulPayload < 8 || HB_GET_LE_UINT32( pResult + ulPayload - 4 ) != ulPayload - 8 ||
              HB_GET_LE_UINT32( pResult + ulPayload ) > LETO_MAX_RECV_BLOCK ) ) )
      {
         pConnection->iError = 1021;
         return 1;
      }
      pPar = leto_DecryptText( pConnection, &ulDataLen, pResult );
      nSerLen = ( HB_SIZE ) ulDataLen;
      if( ! nSerLen || ! ( *pParams = hb_itemDeserialize( &pPar, &nSerLen ) ) )
      {
         pConnection->iError = 1021;
         return 1;
      }
      if( nLenSort )
      {
         PHB_ITEM pMarker = HB_IS_ARRAY( *pParams ) ? hb_arrayGetItemPtr( *pParams, 1 ) : NULL;

         if( ! HB_IS_ARRAY( *pParams ) || hb_arrayLen( *pParams ) != 2 || ! pMarker ||
             ! HB_IS_STRING( pMarker ) || hb_itemGetCLen( pMarker ) != 21 ||
             memcmp( hb_itemGetCPtr( pMarker ), "LETO_DBEVAL_SORTED_V1", 21 ) != 0 ||
             ! HB_IS_ARRAY( hb_arrayGetItemPtr( *pParams, 2 ) ) )
         {
            hb_itemRelease( *pParams );
            *pParams = NULL;
            pConnection->iError = 1022;  /* server does not support remote sorting */
            return 1;
         }
         {
            PHB_ITEM pSorted = hb_itemNew( hb_arrayGetItemPtr( *pParams, 2 ) );
            hb_itemRelease( *pParams );
            *pParams = pSorted;
         }
      }
   }
#elif ! defined( __LETO_C_API__ )
   if( pParams )
      *pParams = hb_itemNew( NULL );
#endif

   leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );

   if( pTable->ptrBuf && ( ulRecNo != pTable->ulRecNo || fNeedLock ) )
      pTable->ptrBuf = NULL;
   if( pTable->fAutoRefresh )
      pTable->llCentiSec = leto_MilliSec();

   return 0;
}

HB_ERRCODE LetoDbEval( LETOTABLE * pTable, const char * szBlock, const char * szFor, const char * szWhile,
                       long lNext, long lRecNo, int iRest, HB_BOOL fResultSet, HB_BOOL fNeedLock, HB_BOOL fBackward, HB_BOOL fStay,
                       PHB_ITEM * pParams, const char * szJoins )
{
   return LetoDbEvalSort( pTable, szBlock, szFor, szWhile, lNext, lRecNo, iRest,
                          fResultSet, fNeedLock, fBackward, fStay, pParams, szJoins, NULL, 0 );
}

HB_ERRCODE LetoDbOrderCreate( LETOTABLE * pTable, const char * szBagName, const char * szTag,
                                        const char * szKey, unsigned int uiFlags,
                                        const char * szFor, const char * szWhile, unsigned long ulNext )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ LETO_IDXINFOBLOCK ];
   unsigned long ulLen;
   const char *  ptr;
   char *        pUseIndex = NULL;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   if( ! ( uiFlags & ( LETO_INDEX_REST | LETO_INDEX_CUST | LETO_INDEX_FILT ) )
       && ( ! szFor || ! *szFor ) && ( ! szWhile || ! *szWhile ) && ! ulNext )
      uiFlags |= LETO_INDEX_ALL;

   ulLen = eprintf( szData, "%c;%lu;%s;%s;%s;%c;%s;%s;%c;%lu;%lu;%s;%c;%c;%c;%c;%c%c%c;", LETOCMD_creat_i,
                    pTable->hTable,
                    szBagName ? szBagName : "",
                    szTag ? szTag : "",
                    szKey,
                    ( uiFlags & LETO_INDEX_UNIQ ) ? 'T' : 'F',
                    szFor ? szFor : "",
                    szWhile ? szWhile : "",
                    ( uiFlags & LETO_INDEX_ALL )  ? 'T' : 'F',
                    pTable->ulRecNo,
                    ulNext,
                    "",
                    ( uiFlags & LETO_INDEX_REST ) ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_DESC ) ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_CUST ) ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_ADD )  ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_TEMP ) ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_EXCL ) ? 'T' : 'F',
                    ( uiFlags & LETO_INDEX_FILT ) ? 'T' : 'F' );
   if( ( uiFlags & LETO_INDEX_USEI ) && pTable->pTagCurrent )
   {
      ulLen += eprintf( szData + ulLen, "%s;", pTable->pTagCurrent->TagName );
      pUseIndex = leto_strdup( pTable->pTagCurrent->TagName );
   }

   if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) || *pConnection->szBuffer != '+' )
      return 1;

   /* close all index order, re-register the orders reported by server after creating the new order */
   if( pTable->pTagInfo )
      letoDbClearTagInfos( pTable );

   ptr = leto_ParseTagInfo( pTable, leto_firstchar( pConnection ) );
   if( pTable->fTemporary )
      uiFlags |= LETO_INDEX_TEMP;
   if( szTag && ( szWhile || uiFlags ) )
      leto_AddTagInfo( pTable, szTag, uiFlags, szWhile, pUseIndex );
   leto_ParseRecord( pConnection, pTable, ptr );
   pTable->ptrBuf = NULL;
   if( pTable->fAutoRefresh )
      pTable->llCentiSec = leto_MilliSec();
   if( pUseIndex )
      hb_xfree( pUseIndex );

   return 0;
}

HB_ERRCODE LetoDbOrderDestroy( LETOTABLE * pTable, const char * szTagName, const char * szBagName )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szTag[ LETO_MAX_TAGNAME + 1 ];
   char          szData[ HB_PATH_MAX ];
   unsigned long ulLen;

   if( pConnection->fTransActive )
   {
      pConnection->iError = 1;
      return HB_FAILURE;
   }
   if( ! szTagName || ! *szTagName )
      return HB_FAILURE;
   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );

   leto_strncpy( szTag, szTagName, LETO_MAX_TAGNAME );
   ulLen = eprintf( szData, "%c;%lu;13;%s;%s;", LETOCMD_ord, pTable->hTable, szTag, szBagName );
   ulLen = leto_SendRecv( pConnection, szData, ulLen, 0 );
   if( ! ulLen || *pConnection->szBuffer != '+' )
      return HB_FAILURE;

   leto_ParseTagInfo( pTable, leto_firstchar( pConnection ) );
   pTable->ptrBuf = NULL;

   return HB_SUCCESS;
}

/* HB_TRUE when szBag names a bag with tags in the given list.
   Leading separators are ignored, case too where the server folds paths. */
static HB_BOOL leto_BagInList( LETOCONNECTION * pConnection, LETOTAGINFO * pTagInfo, const char * szBag )
{
   HB_BOOL          fFold = pConnection->fLowerCase;

#if defined( HB_OS_WIN )
   fFold = HB_TRUE;
#endif
   while( *szBag == '/' || *szBag == '\\' )
      szBag++;
   while( pTagInfo )
   {
      const char * szName = pTagInfo->BagName;

      if( szName )
      {
         const char * p1 = szName, * p2 = szBag;

         while( *p1 == '/' || *p1 == '\\' )
            p1++;
         while( *p1 && *p2 )
         {
            char c1 = ( *p1 == '\\' ) ? '/' : *p1;
            char c2 = ( *p2 == '\\' ) ? '/' : *p2;

            if( fFold )
            {
               c1 = ( char ) HB_TOLOWER( c1 );
               c2 = ( char ) HB_TOLOWER( c2 );
            }
            if( c1 != c2 )
               break;
            p1++;
            p2++;
         }
         if( ! *p1 && ! *p2 )
            return HB_TRUE;
      }
      pTagInfo = pTagInfo->pNext;
   }
   return HB_FALSE;
}

/* USE or OrdListAdd() just made the first tag active and came with its top record */
static void leto_TopKeep( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   pTable->fAtTop = ( pTable->pTagCurrent && pTable->pTagCurrent == pTable->pTagInfo &&
                      ! pTable->fBof && ! pTable->fEof );
   pTable->fTopDeleted = hb_setGetDeleted();
   pTable->ulTopSend = pConnection->ulSendCount;
   pTable->ulTopRecNo = pTable->ulRecNo;
   pTable->llTopTime = leto_MilliSec();
}

/* OrdListAdd() of the bag which OrdListClear() has just closed.
   DBFCDX opens the bag again, makes its first tag active and goes to its top.
   If that is the state before the clear, and the clear was not yet sent, then
   the clear is forgotten and both need no request. Only while all of these hold:
   - no request went to the server on this connection since USE or OrdListAdd()
     answered with that top record ( any write, lock, filter, scope or order
     change sends one ), and the table is still at this record,
   - SET DELETED is the same, no transaction is active,
   - the skip buffer would still be hot ( RDDI_BUFREFRESHTIME, default 1 s ),
   - the bag was the only one, without scopes.
   The bag never got closed at the server, so its existence is not assumed. */
static HB_BOOL leto_ReopenBag( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szBag )
{
   LETOTAGINFO * pList = pTable->pTagClosed ? pTable->pTagClosed : pTable->pTagInfo;
   LETOTAGINFO * pTagInfo;
   int           iRefresh = pTable->iBufRefreshTime;
   HB_USHORT     ui;

   if( ! pTable->fAtTop || ! pList || pTable->pTagCurrent || ( pTable->pTagClosed && pTable->pTagInfo ) ||
       pTable->ulTopSend != pConnection->ulSendCount || pConnection->fTransActive ||
       pTable->ulTopRecNo != pTable->ulRecNo || pTable->fBof || pTable->fEof ||
       pTable->fTopDeleted != hb_setGetDeleted() )
      return HB_FALSE;
   if( iRefresh < 0 || ( iRefresh > 0 && ( int ) leto_MilliDiff( pTable->llTopTime ) >= iRefresh ) )
      return HB_FALSE;
   for( pTagInfo = pList; pTagInfo; pTagInfo = pTagInfo->pNext )
   {
      if( ! pTagInfo->BagName || strcmp( pTagInfo->BagName, pList->BagName ) ||
          pTagInfo->pTopScopeAsString || pTagInfo->pBottomScopeAsString )
         return HB_FALSE;
   }
   if( ! leto_BagInList( pConnection, pList, szBag ) )
      return HB_FALSE;
   for( ui = 0; ui < pConnection->uiDefer; ui++ )
   {
      if( pConnection->aDefer[ ui ].hTable == pTable->hTable && pConnection->aDefer[ ui ].fClear )
         break;
   }
   if( ui == pConnection->uiDefer )
      return HB_FALSE;

   leto_DeferForget( pConnection, pTable->hTable );
   if( pTable->pTagClosed )
   {
      pTable->pTagInfo = pTable->pTagClosed;
      pTable->uiOrders = pTable->uiTagsClosed;
      pTable->pTagClosed = NULL;
   }
   pTable->pTagCurrent = pTable->pTagInfo;
   pTable->fFound = HB_FALSE;
   return HB_TRUE;
}

HB_ERRCODE LetoDbOrderListAdd( LETOTABLE * pTable, const char * szIFileName )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   unsigned long ulLen;
   char          szData[ HB_PATH_MAX + 24 ];
   char          szBagName[ HB_PATH_MAX ];
   const char *  ptr;
   HB_BOOL       fActive;
   HB_ULONG      ulSendCount;
   HB_U64        llTime = 0;

   if( ! szIFileName || ! *szIFileName )
      return HB_FAILURE;
   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );

   leto_strncpy( szBagName, szIFileName, HB_PATH_MAX - 1 );
   leto_BeautifyPath( szBagName, 0 );

   /* Bag already open with an active order: DBFCDX does nothing here, so save
      the round trip (a repeated add also made the server register the tags twice). */
   if( pTable->pTagCurrent && leto_BagInList( pConnection, pTable->pTagInfo, szBagName ) )
      return HB_SUCCESS;
   if( leto_ReopenBag( pConnection, pTable, szBagName ) )
      return HB_SUCCESS;

   leto_FreeTagList( pTable->pTagClosed );
   pTable->pTagClosed = NULL;
   pTable->fAtTop = HB_FALSE;
   fActive = ( pTable->pTagCurrent != NULL );
   leto_BottomForget( pTable );
   ulSendCount = pConnection->ulSendCount;
   if( ( ulLen = leto_BagTake( pConnection, pTable, szBagName ) ) != 0 )
      llTime = pConnection->llBagTime;
   else
   {
      ulLen = eprintf( szData, "%c;%lu;%s;", LETOCMD_open_i, pTable->hTable, szBagName );
      ulLen += eprintf( szData + ulLen, "%c%c;", pConnection->fBottomPrefetch ? 'B' : 'D', hb_setGetDeleted() ? '1' : '0' );
      ulLen = leto_SendRecv( pConnection, szData, ulLen, 0 );
      if( ! ulLen || *pConnection->szBuffer != '+' )
         return HB_FAILURE;
      leto_BagLearn( pConnection, pTable, szBagName, ulSendCount );
   }

   ptr = leto_ParseTagInfo( pTable, leto_firstchar( pConnection ) );
   if( ulLen >= 4 && ulLen - 4 > ( unsigned long ) ( ptr - pConnection->szBuffer ) )
   {
      /* with an active order the record stays; the one the server sends may be
         another, as it does not know of moves inside the skip buffer */
      if( ! fActive )
      {
         leto_ParseRecord( pConnection, pTable, ptr );
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = leto_MilliSec();
         leto_TopKeep( pConnection, pTable );
      }
      else  /* DBFCDX goes to an empty record and back when it opens the bag */
      {
         pTable->fBof = pTable->fEof;
         pTable->fFound = HB_FALSE;
      }
      leto_BottomKeep( pConnection, pTable, ptr, ulLen );
      if( llTime )  /* came with USE, it is of that age */
      {
         pTable->llTopTime = pTable->llBottomTime = llTime;
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = llTime;
      }
   }
   pTable->ptrBuf = NULL;

   return HB_SUCCESS;
}

HB_ERRCODE LetoDbOrderListDelete( LETOTABLE * pTable, const char * szIFileName )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ HB_PATH_MAX + 16 ];
   char          szBagName[ HB_PATH_MAX ];
   unsigned long ulLen;

   if( ! szIFileName || ! *szIFileName )
      return HB_FAILURE;
   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );

   leto_strncpy( szBagName, szIFileName, HB_PATH_MAX - 1 );
   leto_BeautifyPath( szBagName, 0 );

   ulLen = eprintf( szData, "%c;%lu;10;%s;", LETOCMD_ord, pTable->hTable, szBagName );
   ulLen = leto_SendRecv( pConnection, szData, ulLen, 0 );
   if( ! ulLen || *pConnection->szBuffer != '+' )
      return HB_FAILURE;

   leto_ParseTagInfo( pTable, leto_firstchar( pConnection ) );
   pTable->ptrBuf = NULL;

   return HB_SUCCESS;
}

/* the bag which OrdListClear() leaves open, as DBFCDX: with SET AUTOPEN ON the
   first one, if it has the name of the table and the default extension */
static const char * leto_BagToKeep( LETOCONNECTION * pConnection, LETOTABLE * pTable )
{
   LETOTAGINFO * pTagInfo = pTable->pTagInfo;
   char          szExt[ sizeof( pConnection->szOrdBagExt ) ];
   const char *  ptr;

   if( ! pTagInfo || ! pTagInfo->fProduction || ! pTagInfo->BagName || pTable->uiDriver == 1 || ! hb_setGetAutOpen() )
      return NULL;
   if( pConnection->szOrdBagExt[ 0 ] )  /* "ext;driver" */
   {
      strcpy( szExt, pConnection->szOrdBagExt );
      *strchr( szExt, ';' ) = '\0';
   }
   else
      strcpy( szExt, strstr( pTable->szDriver, "NSX" ) != NULL ? ".nsx" : ".cdx" );
   if( ( ptr = strrchr( pTagInfo->BagName, '.' ) ) == NULL || leto_stricmp( ptr, szExt ) )
      return NULL;

   return pTagInfo->BagName;
}

/* As DBFCDX: no order is active, the record stays, bags are closed but a production one, see above.
   Not waiting for an answer: sent with the next request, see leto_DeferSend(). */
HB_ERRCODE LetoDbOrderListClear( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   LETOTAGINFO *    pTagInfo, * pTagLast = NULL;
   LETODEFER *      pDefer;
   const char *     szKeep;
   HB_BOOL          fActive = ( pTable->pTagCurrent != NULL );
   HB_USHORT        uiKeep = 0;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   if( ! pTable->pTagInfo )
      return HB_SUCCESS;
   leto_AutOpenSend( pConnection );

   szKeep = leto_BagToKeep( pConnection, pTable );
   pTagInfo = pTable->pTagInfo;
   while( szKeep && pTagInfo && pTagInfo->BagName && ! strcmp( pTagInfo->BagName, szKeep ) )
   {
      uiKeep++;
      pTagLast = pTagInfo;
      pTagInfo = pTagInfo->pNext;
   }
   if( ! pTagInfo && ! fActive )  /* nothing to close, no active order */
      return HB_SUCCESS;

   if( ( pDefer = leto_DeferNote( pConnection, pTable ) ) != NULL )
   {
      pDefer->fClear = HB_TRUE;
      if( fActive )
         pDefer->fOrder = HB_TRUE;  /* needed for older servers only, these kept the active order */
      pDefer->szTag[ 0 ] = '\0';
   }
   else
   {
      char          szData[ 32 ];
      unsigned long ulLen = eprintf( szData, "%c;%lu;04;", LETOCMD_ord, pTable->hTable );

      if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) || *pConnection->szBuffer != '+' )
         return HB_FAILURE;
      if( fActive )
      {
         ulLen = eprintf( szData, "%c;%lu;11;;0;", LETOCMD_ord, pTable->hTable );
         if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
            return HB_FAILURE;
      }
   }

   leto_FreeTagList( pTable->pTagClosed );
   pTable->pTagClosed = NULL;
   if( pTagLast )
   {
      if( pTagInfo )
      {
         pTagLast->pNext = NULL;
         leto_FreeTagList( pTagInfo );
         pTable->uiOrders = uiKeep;
         pTable->fAtTop = HB_FALSE;
      }
   }
   else if( pTable->fAtTop && pTable->pTagCurrent == pTable->pTagInfo )
   {
      pTable->pTagClosed = pTable->pTagInfo;
      pTable->uiTagsClosed = pTable->uiOrders;
      pTable->pTagInfo = NULL;
      pTable->uiOrders = 0;
   }
   else
      letoDbClearTagInfos( pTable );
   if( pTable->pTagCurrent )
      pTable->pTagCurrent = NULL;
   pTable->ptrBuf = NULL;

   return HB_SUCCESS;
}

/* unused */
const char * LetoDbOrder( LETOTABLE * pTable, unsigned int uiNameKeyTagBag )
{
   if( pTable && pTable->pTagCurrent )
   {
      switch( uiNameKeyTagBag )
      {
         case 0:
            return pTable->pTagCurrent->TagName;
         case 1:
            return pTable->pTagCurrent->KeyExpr;
         case 2:
            return pTable->pTagCurrent->TagName;
         case 3:
            return pTable->pTagCurrent->BagName;
      }
   }

   return "";
}

/* note: szTagName must be converted to UPPER case by caller */
HB_ERRCODE LetoDbOrderFocus( LETOTABLE * pTable, const char * szTagName, unsigned int uiOrder )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   LETOTAGINFO * pTagInfo;
   char          szData[ 42 + LETO_MAX_TAGNAME ];
   unsigned long ulLen;

   LETOTAGINFO * pTagWant = NULL;

   /* same order as now: DBFCDX does not move or re-read, so skip the round trip */
   pTagInfo = pTable->pTagInfo;
   if( szTagName )
   {
      if( *szTagName )
      {
         for( ; pTagInfo; pTagInfo = pTagInfo->pNext )
         {
            if( ! strcmp( pTagInfo->TagName, szTagName ) )
               break;
         }
         pTagWant = pTagInfo;
      }
   }
   else if( uiOrder && uiOrder <= ( unsigned int ) pTable->uiOrders )
   {
      while( pTagInfo && --uiOrder )
         pTagInfo = pTagInfo->pNext;
      pTagWant = pTagInfo;
      uiOrder = 0;  /* consumed; pTagWant holds the result */
      szTagName = pTagWant ? pTagWant->TagName : "";
   }
   if( pTagWant && pTagWant == pTable->pTagCurrent )
      return 0;

   pTagInfo = pTable->pTagInfo;
   if( pTable->pTagCurrent )
      pTable->pTagCurrent->ulKeyNo = pTable->pTagCurrent->ulKeyCount = 0;  /* leto_ClearTagBuf( pTable->pTagCurrent ); */

   if( szTagName )
   {
      if( ! *szTagName )
         pTable->pTagCurrent = NULL;
      else if( pTagInfo )
      {
         while( pTagInfo )
         {
            if( ! strcmp( pTagInfo->TagName, szTagName ) )
               break;
            pTagInfo = pTagInfo->pNext;
         }
         pTable->pTagCurrent = pTagInfo;
      }
   }
   else
   {
      if( ! uiOrder || uiOrder > ( unsigned int ) pTable->uiOrders )
         pTable->pTagCurrent = NULL;
      else if( pTagInfo )
      {
         while( --uiOrder )
         {
            pTagInfo = pTagInfo->pNext;
         }
         pTable->pTagCurrent = pTagInfo;
      }
   }

   ulLen = eprintf( szData, "%c;%lu;11;%s;%lu;", LETOCMD_ord, pTable->hTable,
                    pTable->pTagCurrent ? pTable->pTagCurrent->TagName : "", pTable->ulRecNo );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
      return 1;
   else
   {
      /* no move: the flags stay as they are, as in DBFCDX */
      const HB_BOOL fBof = pTable->fBof, fEof = pTable->fEof, fFound = pTable->fFound;

      leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
      pTable->fBof = fBof;
      pTable->fEof = fEof;
      pTable->fFound = fFound;
   }
   pTable->ptrBuf = NULL;
   if( pTable->fAutoRefresh )
      pTable->llCentiSec = leto_MilliSec();

   return 0;
}

/* unused */
unsigned int LetoDbOrdCount( LETOTABLE * pTable, unsigned int * iOrdCount )
{
   LETOTAGINFO * pTag;
   int           iCount = 0;

   if( ! pTable || ! iOrdCount )
      return 1;

   pTag = pTable->pTagInfo;
   while( pTag )
   {
      iCount++;
      pTag = pTag->pNext;
   }

   *iOrdCount = iCount;
   return 0;
}

/* unused */
unsigned int LetoDbOrdInfo( LETOTABLE * pTable, HB_BOOL fActive, char * szOrdInfo, unsigned int uiAlloc )
{
   LETOTAGINFO * pTag;
   unsigned int  iNew, iRes = 0;
   char *        ptr;
   unsigned int  iCurrent = 0, iMax = 0;
   char          cTmpInfo[ LETO_MAX_TAGNAME + LETO_MAX_KEY + 4 + 13 ];

   if( ! pTable || ! szOrdInfo || uiAlloc < 13 )
      return 1;

   ptr = szOrdInfo;
   pTag = pTable->pTagInfo;
   while( pTag )
   {
      iMax++;
      if( pTag == pTable->pTagCurrent )
         iCurrent = iMax;
      pTag = pTag->pNext;
   }
   ptr += eprintf( ptr, "%u;%u;", iCurrent, iMax );

   iMax = 0;
   pTag = pTable->pTagInfo;
   while( pTag )
   {
      iMax++;
      if( ! fActive || iCurrent == iMax )
      {
         iNew = eprintf( cTmpInfo, "%s;%c;%s;", pTag->TagName, pTag->cKeyType, pTag->KeyExpr );
         if( iNew + 1 + ( ptr - szOrdInfo ) <= uiAlloc )
         {
            memcpy( ptr, cTmpInfo, iNew + 1 );  /* incl. '\0' */
            ptr += iNew;
         }
         else
         {
            iRes = 1;
            break;
         }
      }
      pTag = pTag->pNext;
   }

   return iRes;
}

HB_ERRCODE LetoDbIsRecLocked( LETOTABLE * pTable, unsigned long ulRecNo, unsigned int * uiRes )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );

   pConnection->iError = 0;
   if( ulRecNo != 0 && ulRecNo != pTable->ulRecNo && ! pTable->fReadonly )
   {
      if( ! pTable->fShared || leto_IsRecLocked( pTable, ulRecNo ) )
         *uiRes = 1;
      else
      {
         char     szData[ 32 ], * ptr;
         HB_ULONG ulLen;

         ulLen = eprintf( szData, "%c;%lu;%lu;", LETOCMD_islock, pTable->hTable, ulRecNo );
         if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) || leto_checkLockError( pConnection ) )
            return 1;

         ptr = leto_firstchar( pConnection );
         *uiRes = ( *ptr == 'T' );
      }
   }
   else
      *uiRes = ! pTable->fReadonly && ( ! pTable->fShared || pTable->fRecLocked );

   return 0;
}

HB_ERRCODE LetoDbRecLock( LETOTABLE * pTable, unsigned long ulRecNo )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char             szData[ 48 ];
   unsigned long    ulLen;

   if( ! ulRecNo )
      ulRecNo = pTable->ulRecNo;
   if( pTable->fReadonly )
      return HB_FAILURE;
   else if( ! pTable->fShared || ( ulRecNo == pTable->ulRecNo ? pTable->fRecLocked : leto_IsRecLocked( pTable, ulRecNo ) ) )
      return HB_SUCCESS;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   if( pTable->fFLocked )  /* release file lock beforehand */
      LetoDbFileUnLock( pTable );

   ulLen = eprintf( szData, "%c;%lu;r;%lu;%d;", LETOCMD_lock, pTable->hTable, ulRecNo, pConnection->iLockTimeOut );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) || leto_checkLockError( pConnection ) )
      return 1;

   if( ulRecNo == pTable->ulRecNo )
   {
      leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
      if( pTable->ptrBuf )
         leto_refrSkipBuf( pTable );
      else if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();
   }
   else if( leto_replSkipBuf( pTable, ulRecNo, leto_firstchar( pConnection ) ) )
      pTable->ptrBuf = NULL;      /* locked rec in buffer failed ? to refresh */

   leto_AddRecLock( pTable, ulRecNo );

   return 0;
}

HB_ERRCODE LetoDbRecUnLock( LETOTABLE * pTable, unsigned long ulRecNo )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char             szData[ 48 ];
   unsigned long    ulLen;

   if( ! ulRecNo )
      ulRecNo = pTable->ulRecNo;
   if( ! pTable->fShared || pTable->fFLocked || pTable->fReadonly ||
      ( ulRecNo == pTable->ulRecNo ? ! pTable->fRecLocked : ! leto_IsRecLocked( pTable, ulRecNo ) ) )
      return 0;

   if( pConnection->fTransActive )
   {
      pConnection->iError = 1031;
      return 1;
   }

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   ulLen = eprintf( szData, "%c;%lu;r;%lu;", LETOCMD_unlock, pTable->hTable, ulRecNo );
   if( pTable->fModStamp )  /* server answer with record with updated values */
   {
      if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      {
         if( *( pConnection->szBuffer ) != '+' )
         {
            pConnection->iError = 1038;
            return 1;
         }
         leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
         pTable->ptrBuf = NULL;
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = leto_MilliSec();
      }
      else
         return 1;
   }
   else if( ! leto_SendRecv2( pConnection, szData, ulLen, 1038 ) )
      return 1;

   leto_TableReleased( pTable );
   if( ulRecNo == pTable->ulRecNo )
      pTable->fRecLocked = HB_FALSE;
   if( pTable->pLocksPos )
      leto_DelRecLock( pTable, ulRecNo );

   return 0;
}

HB_ERRCODE LetoDbFileLock( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char             szData[ 48 ];
   HB_ULONG         ulLen;
   const char *     ptr;

   if( pTable->fReadonly )
      return HB_FAILURE;
   else if( ! pTable->fShared || pTable->fFLocked  )
      return HB_SUCCESS;

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   if( pTable->ulLocksMax )  /* release all our record locks */
      LetoDbFileUnLock( pTable );

   ulLen = eprintf( szData, "%c;%lu;f;%lu;%d;", LETOCMD_lock, pTable->hTable, pTable->ulRecNo, pConnection->iLockTimeOut );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 0 ) || leto_checkLockError( pConnection ) )
      return 1;

   ptr = leto_firstchar( pConnection );
   if( *( ptr + 2 ) != '+' )  /* "+++" as ACK indicates no new record data to read, else it is a LE_UINT24 */
   {
      leto_ParseRecord( pConnection, pTable, ptr );
      if( pTable->ptrBuf )
         leto_refrSkipBuf( pTable );
      else if( pTable->fAutoRefresh )
         pTable->llCentiSec = leto_MilliSec();
   }
   pTable->fFLocked = HB_TRUE;

   return 0;
}

HB_ERRCODE LetoDbFileUnLock( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char             szData[ 48 ];
   unsigned long    ulLen;

   if( ! pTable->fShared || pTable->fReadonly )
      return HB_SUCCESS;

   if( pConnection->fTransActive )
   {
      pConnection->iError = 1031;
      return 1;
   }

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   ulLen = eprintf( szData, "%c;%lu;f;", LETOCMD_unlock, pTable->hTable );
   if( pTable->fModStamp )  /* server answer with record with updated values */
   {
      if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      {
         if( *( pConnection->szBuffer ) != '+' )
         {
            pConnection->iError = 1038;
            return 1;
         }
         leto_ParseRecord( pConnection, pTable, leto_firstchar( pConnection ) );
         pTable->ptrBuf = NULL;
         if( pTable->fAutoRefresh )
            pTable->llCentiSec = leto_MilliSec();
      }
      else
         return 1;
   }
   else if( ! leto_SendRecv2( pConnection, szData, ulLen, 1038 ) )
      return 1;

   leto_TableReleased( pTable );
   pTable->fFLocked = pTable->fRecLocked = HB_FALSE;
   pTable->ulLocksMax = 0;  /* maybe better in letoUnLock() */

   return 0;
}

HB_ERRCODE LetoDbPack( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ 32 ];
   unsigned long ulLen;

   if( pConnection->fTransActive || pTable->fReadonly || pTable->fShared )
   {
      pConnection->iError = 1;
      return 1;
   }

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   ulLen = eprintf( szData, "%c;%lu;", LETOCMD_pack, pTable->hTable );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
      return 1; /* 2; */
   leto_TableChanged( pTable );
   pTable->ptrBuf = NULL;

   return 0;
}

HB_ERRCODE LetoDbZap( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ 32 ];
   unsigned long ulLen;

   if( pConnection->fTransActive || pTable->fReadonly || pTable->fShared )
   {
      pConnection->iError = 1;
      return 1;
   }

   if( pTable->uiUpdated )
      LetoDbPutRecord( pTable );
   ulLen = eprintf( szData, "%c;%lu;", LETOCMD_zap, pTable->hTable );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 1021 ) )
      return 1;  /* 2; */
   leto_TableChanged( pTable );
   pTable->ptrBuf = NULL;

   return 0;
}

HB_ERRCODE LetoDbReindex( LETOTABLE * pTable )
{
   LETOCONNECTION * pConnection = letoGetConnPool( pTable->uiConnection );
   char          szData[ 32 ];
   unsigned long ulLen;

   if( pConnection->fTransActive || pTable->fReadonly || pTable->fShared )
   {
      pConnection->iError = 1;
      return 1;
   }

   ulLen = eprintf( szData, "%c;%lu;03;", LETOCMD_ord, pTable->hTable );
   if( ! leto_SendRecv( pConnection, szData, ulLen, 1006 ) )
      return 1; /* 2; */
   pTable->ptrBuf = NULL;

   return 0;
}

const char * LetoMgGetInfo( LETOCONNECTION * pConnection )
{
   char szData[ 6 ];

   eprintf( szData, "%c;00;", LETOCMD_mgmt );
   if( leto_DataSendRecv( pConnection, szData, 5 ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

const char * LetoMgSysInfo( LETOCONNECTION * pConnection )
{
   char szData[ 6 ];

   eprintf( szData, "%c;05;", LETOCMD_mgmt );
   if( leto_DataSendRecv( pConnection, szData, 5 ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

const char * LetoMgGetUsers( LETOCONNECTION * pConnection, const char * szTable, const char * szList )
{
   unsigned long ulLen;
   char          szData[ HB_PATH_MAX + 64 ];

   if( szTable )
      ulLen = eprintf( szData, "%c;01;%s;", LETOCMD_mgmt, szTable );
   else
      ulLen = eprintf( szData, "%c;01;-1;", LETOCMD_mgmt );
   if( szList )
      ulLen = eprintf( szData + ulLen, "%s;", szList );

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

const char * LetoMgGetTables( LETOCONNECTION * pConnection, const char * szUser, const char * szList )
{
   unsigned long ulLen;
   char          szData[ HB_PATH_MAX + 64 ];

   if( szUser )
      ulLen = eprintf( szData, "%c;02;%s;", LETOCMD_mgmt, szUser );
   else
      ulLen = eprintf( szData, "%c;02;-1;", LETOCMD_mgmt );
   if( szList )
      ulLen += eprintf( szData + ulLen, "%s;", szList );

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

const char * LetoMgGetIndex( LETOCONNECTION * pConnection, const char * szUser, const char * szTable, const char * szList )
{
   unsigned long ulLen;
   char          szData[ HB_PATH_MAX + 64 ];

   if( szUser )
   {
      if( szTable )
         ulLen = eprintf( szData, "%c;06;%s;%s;", LETOCMD_mgmt, szUser, szTable );
      else
         ulLen = eprintf( szData, "%c;06;%s;;", LETOCMD_mgmt, szUser );
   }
   else
   {
      if( szTable )
         ulLen = eprintf( szData, "%c;06;-1;%s;", LETOCMD_mgmt, szTable );
      else
         ulLen = eprintf( szData, "%c;06;-1;;", LETOCMD_mgmt );
   }
   if( szList )
      ulLen += eprintf( szData + ulLen, "%s;", szList );

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

const char * LetoMgGetLocks( LETOCONNECTION * pConnection, const char * szUser, const char * szTable, const char * szList )
{
   unsigned long ulLen;
   char          szData[ HB_PATH_MAX + 64 ];

   if( szUser )
      ulLen = eprintf( szData, "%c;04;%s;", LETOCMD_mgmt, szUser );
   else
      ulLen = eprintf( szData, "%c;04;-1;", LETOCMD_mgmt );
   if( szTable )
      ulLen += eprintf( szData + ulLen, "%s", szTable );
   if( szList )
      ulLen += eprintf( szData + ulLen, ";%s;", szList );

   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

int LetoMgKillUser( LETOCONNECTION * pConnection, const char * szUserId )
{
   unsigned long ulLen;
   char          szData[ 32 ];
   int           iRet = -2;

   ulLen = eprintf( szData, "%c;09;%s;", LETOCMD_mgmt, szUserId );
   if( leto_DataSendRecv( pConnection, szData, ulLen ) )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *ptr == '+' && *( ptr + 3 ) == ';' )
         iRet = atoi( ptr + 4 );
      else
         iRet = -2;
   }

   return iRet;
}

const char * LetoMgGetTime( LETOCONNECTION * pConnection )
{
   char szData[ 6 ];

   eprintf( szData, "%c;03;", LETOCMD_mgmt );
   if( leto_DataSendRecv( pConnection, szData, 5 ) )
      return leto_firstchar( pConnection );
   else
      return NULL;
}

/* new param uilLength: set to 0 for auto determing by strlen(), > 0 for binary data */
int LetoVarSet( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, char cType,
                          const char * pValue, unsigned int uiLength, unsigned int uiFlags, char ** pRetValue )
{
   HB_ULONG      ulLen = 24 + strlen( szGroup ) + strlen( szVar ) + ( uiLength ? uiLength : strlen( pValue ) );
   char *        pData, * ptr;
   char          cFlag1 = ( ' ' | LETO_VCREAT ), cFlag2 = ' ';  /* LETO_VCREAT now default */
   unsigned int  uiRes;

   cFlag1 |= ( uiFlags & ( LETO_VCREAT | LETO_VOWN | LETO_VDENYWR | LETO_VDENYRD ) );
   if( ( uiFlags & LETO_VNOCREAT ) )
      cFlag1 &= ~LETO_VCREAT;
   if( pRetValue )
      cFlag2 |= LETO_VPREVIOUS;

   if( ! uiLength )
      uiLength = strlen( pValue );
   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;%s;%c%c%c;", LETOCMD_var, LETOSUB_set, szGroup, szVar, cType, cFlag1, cFlag2 );
   ptr = pData + ulLen;
   ulLen = uiLength;
   ptr = leto_AddLen( ptr, &ulLen, HB_FALSE );  /* after */
   memcpy( ptr, pValue, uiLength );
   ptr += uiLength;
   *ptr = '\0';
   uiRes = leto_DataSendRecv( pConnection, pData, ( ptr - pData ) );
   hb_xfree( pData );

   if( uiRes )
   {
      ptr = leto_firstchar( pConnection );
      if( *( ptr - 1 ) != '+' )
         uiRes = 0;
   }

   if( uiRes && pRetValue )
   {
      if( uiRes < 3 )
         uiRes = 0;
      else
         *pRetValue = ptr;
   }

   return uiRes;
}

/* new param pulLen receives length of [ possible binary char ] data */
const char * LetoVarGet( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned long * pulLen )
{
   HB_ULONG      ulLen = 24 + strlen( szGroup ) + strlen( szVar );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;%s;", LETOCMD_var, LETOSUB_get, szGroup, szVar );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = pConnection->szBuffer;

      if( *ptr++ == '+' && uiRes >= 3 )
      {
         if( pulLen )
            *pulLen = ( HB_ULONG ) uiRes - 3;
         return ptr;
      }
   }

   return NULL;
}

/* unused */
unsigned int LetoVarGetC( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, void * xValue, unsigned long * pulLen )
{
   unsigned long ulLen;
   const char *  szRaw = LetoVarGet( pConnection, szGroup, szVar, &ulLen );

   if( szRaw )
   {
      switch( szRaw[ 0 ] )
      {
         case LETOVAR_STR:
         {
            /* one in reserve for temination */
            unsigned long ulAlloc = ( pulLen && *pulLen ) ? *pulLen - 1 : 0;
            unsigned long ulToDo = HB_MIN( ulAlloc ? ulAlloc - 1 : 0, ulLen );

            if( ulToDo )
            {
               /* there are 2 bytes length leading */
               memcpy( ( char * ) xValue, szRaw + 2, ulToDo );
               ( ( char * ) xValue )[ ulToDo ] = '\0';
               if( pulLen )
                  *pulLen = ulToDo;
            }
            if( ! ulToDo || ulToDo + 1 > ulAlloc )
               return 0;
            break;
         }

         case LETOVAR_NUM:
            if( strstr( szRaw + 2, "." ) )
               *( (  double * ) xValue ) = strtod( szRaw + 2, NULL );
            else
               *( ( long * ) xValue ) = strtol( szRaw + 2, NULL, 0 );
            break;

         case LETOVAR_DAT:
            /* *( ( long * ) xValue ) = hb_dateEncStr( szRaw + 2 ); */
            memcpy( ( char * ) xValue, szRaw + 2, 8 );
            ( ( char * ) xValue )[ 8 ] = '\0';
            break;

         case LETOVAR_LOG:
            *( ( int * ) xValue ) = atoi( szRaw + 2 );
            break;

         default:  /* LETOVAR_ARR is HB specific with any (mixed) types */
            return 0;
      }
   }

   return 1;
}

long LetoVarIncr( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned int uiFlags, const char * szIncrement )
{
   unsigned long ulLen = 36 + strlen( szGroup ) + strlen( szVar );
   char *        pData;
   char          cFlag1 = ' ', cFlag2 = ' ';
   unsigned int  uiRes;

   cFlag1 |= ( uiFlags & ( LETO_VCREAT | LETO_VOWN | LETO_VDENYWR | LETO_VDENYRD ) );
   cFlag2 |= ( uiFlags & LETO_VPREVIOUS );

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;%s;2%c%c;%s;", LETOCMD_var, LETOSUB_inc, szGroup, szVar, cFlag1, cFlag2, szIncrement );
   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
         return strtol( ptr + 2, NULL, 10 );
      else
      {
         pConnection->iError = ( unsigned int ) atoi( ptr );
         return 0;
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = 1;

   return 0;
}

long LetoVarDecr( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned int uiFlags, const char * szDecrement )
{
   unsigned long ulLen = 36 + strlen( szGroup ) + strlen( szVar );
   char *        pData;
   char          cFlag1 = ' ', cFlag2 = ' ';
   unsigned int  uiRes;

   cFlag1 |= ( uiFlags & ( LETO_VCREAT | LETO_VOWN | LETO_VDENYWR | LETO_VDENYRD ) );
   cFlag2 |= ( uiFlags & LETO_VPREVIOUS );

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;%s;2%c%c;%s", LETOCMD_var, LETOSUB_dec, szGroup, szVar, cFlag1, cFlag2, szDecrement );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
         return strtol( ptr + 2, NULL, 10 );
      else
      {
         pConnection->iError = ( unsigned int ) atoi( ptr );
         return 0;
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = 1;

   return 0;
}

int LetoVarDel( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar )
{
   unsigned long ulLen = 24 + strlen( szGroup ) + strlen( szVar );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;%s;", LETOCMD_var, LETOSUB_del, szGroup, szVar );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
         return 1;
   }

   return 0;
}

/* server-wide named mutex request; cSub: LETOSUB_m*, ulWait: ms the server
   may wait for LETOSUB_mlock ( server caps it ). Returns 1 = done, 0 = refused
   ( not existing, not owner, already existing ), -1 = busy ( locked by
   another connection, or no room ), -2 = no answer from server */
int LetoMutex( LETOCONNECTION * pConnection, char cSub, const char * szName, unsigned long ulWait )
{
   unsigned long ulLen = 40 + strlen( szName );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   if( cSub == LETOSUB_mlock )
      ulLen = eprintf( pData, "%c;%c;%s;%lu;", LETOCMD_mutex, cSub, szName, ulWait );
   else
      ulLen = eprintf( pData, "%c;%c;%s;", LETOCMD_mutex, cSub, szName );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes >= 4 )
   {
      const char * ptr = pConnection->szBuffer;

      if( *ptr == '+' )
         return 1;
      if( ! strncmp( ptr, "-003", 4 ) )
         return -1;
      return 0;
   }

   return -2;
}

const char * LetoVarGetList( LETOCONNECTION * pConnection, const char * szGroup, HB_LONG lMaxLen )
{
   unsigned long ulLen = 32 + ( ( szGroup ) ? strlen( szGroup ) : 0 );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;%c;%s;;%ld;", LETOCMD_var, LETOSUB_list, ( szGroup ) ? szGroup : "", lMaxLen );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
         return ptr;
      else
         return NULL;
   }

   return NULL;
}

/* pRetPath not NULL lead to PATH search at server, filled with path where found */
HB_BOOL LetoFileExist( LETOCONNECTION * pConnection, const char * szFile, char ** pRetPath )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;01;%s;%c", LETOCMD_file, szFile, pRetPath && *pRetPath ? ';' : ' ' );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && *ptr == 'T' )
      {
         HB_SIZE nPos = 0;

         if( pRetPath && *pRetPath )
         {
            leto_strncpy( *pRetPath, ptr + 2, HB_PATH_MAX - 1 );
            while( *( *pRetPath + nPos ) )
            {
               if( *( *pRetPath + nPos ) == DEF_CH_SEP )
                  *( *pRetPath + nPos ) = DEF_SEP;
               nPos++;
            }
         }
         return HB_TRUE;
      }

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return HB_FALSE;
}

HB_BYTE LetoFileErase( LETOCONNECTION * pConnection, const char * szFile )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;02;%s;", LETOCMD_file, szFile );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && ( *ptr == 'T' ) )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

HB_BYTE LetoFileRename( LETOCONNECTION * pConnection, const char * szFile, const char * szFileNew )
{
   unsigned long ulLen = 24 + strlen( szFile ) + strlen( szFileNew );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;03;%s;%s;", LETOCMD_file, szFile, szFileNew );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && ( *ptr == 'T' ) )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

HB_BYTE LetoFileCopy( LETOCONNECTION * pConnection, const char * szFile, const char * szFileNew )
{
   unsigned long ulLen = 24 + strlen( szFile ) + strlen( szFileNew );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;17;%s;%s;", LETOCMD_file, szFile, szFileNew );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && ( *ptr == 'T' ) )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

const char * LetoFileMD5( LETOCONNECTION * pConnection, const char * szFile, HB_BOOL fBinary )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;08;%s;%c;", LETOCMD_file, szFile, fBinary ? 'T' : 'F' );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && ( *ptr == 'T' ) )
         return ptr + 2;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return NULL;
}

const char * LetoMemoRead( LETOCONNECTION * pConnection, const char * szFile, unsigned long * ulMemoLen )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned long ulRes;

   pConnection->iError = 0;

   pData = ( char * ) hb_xgrab( ulLen );
   ulRes = eprintf( pData, "%c;04;%s;", LETOCMD_file, szFile );

   ulRes = leto_DataSendRecv( pConnection, pData, ulRes );
   hb_xfree( pData );
   if( ulRes > 3 && ! memcmp( pConnection->szBuffer, "+F;", 3 ) )
      pConnection->iError = atoi( pConnection->szBuffer + 3 );
   else if( ulRes > 3 )
      return leto_DecryptText( pConnection, ulMemoLen, pConnection->szBuffer + 3 );
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   *ulMemoLen = 0;
   return NULL;
}

HB_BOOL LetoMemoWrite( LETOCONNECTION * pConnection, const char * szFile, const char * szValue, unsigned long ulLen )
{
   char *        pData;
   unsigned long ulRes;
   HB_ULONG      ulBufLen = 32 + strlen( szFile ) + ulLen;

   if( ulBufLen > pConnection->ulBufCryptLen )
   {
      if( ! pConnection->ulBufCryptLen )
         pConnection->pBufCrypt = ( char * ) hb_xgrab( ulBufLen + 1 );
      else
         pConnection->pBufCrypt = ( char * ) hb_xrealloc( pConnection->pBufCrypt, ulBufLen + 1 );
      pConnection->ulBufCryptLen = ( HB_ULONG ) ulBufLen;
   }
   pData = pConnection->pBufCrypt;

   pConnection->iError = 0;
   ulRes = eprintf( pData, "%c;13;%s;;0;", LETOCMD_file, szFile );
   ulRes += leto_CryptText( pConnection, szValue, ulLen, ulRes );
   pData = pConnection->pBufCrypt;

   if( pConnection->iError )
      ulRes = 0;
   else
      ulRes = leto_DataSendRecv( pConnection, pData, ulRes );
   if( ulRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
      {
         if( *ptr == 'T' )
            return HB_TRUE;
         else
            pConnection->iError = atoi( ptr + 2 );
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return HB_FALSE;
}

const char * LetoFileRead( LETOCONNECTION * pConnection, const char * szFile, unsigned long ulStart, unsigned long * ulLen )
{
   char *        pData;
   unsigned long ulRes;

   pData = ( char * ) hb_xgrab( 32 + strlen( szFile ) );
   ulRes = eprintf( pData, "%c;10;%s;%lu;%lu;", LETOCMD_file, szFile, ulStart, *ulLen );

   ulRes = leto_DataSendRecv( pConnection, pData, ulRes );
   hb_xfree( pData );
   if( ulRes > 3 && ! memcmp( pConnection->szBuffer, "+F;", 3 ) )
      pConnection->iError = atoi( pConnection->szBuffer + 3 );
   else if( ulRes > 3 )
      return leto_DecryptText( pConnection, ulLen, pConnection->szBuffer + 3 );
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   *ulLen = 0;
   return NULL;
}

HB_BOOL LetoFileWrite( LETOCONNECTION * pConnection, const char * szFile, const char * szValue, unsigned long ulStart, unsigned long ulLen )
{
   char *        pData;
   unsigned long ulRes;
   HB_ULONG      ulBufLen = 48 + strlen( szFile ) + ulLen;

   if( ulBufLen > pConnection->ulBufCryptLen )
   {
      if( ! pConnection->ulBufCryptLen )
         pConnection->pBufCrypt = ( char * ) hb_xgrab( ulBufLen + 1 );
      else
         pConnection->pBufCrypt = ( char * ) hb_xrealloc( pConnection->pBufCrypt, ulBufLen + 1 );
      pConnection->ulBufCryptLen = ( HB_ULONG ) ulBufLen;
   }
   pData = pConnection->pBufCrypt;

   pConnection->iError = 0;
   ulRes = eprintf( pData, "%c;14;%s;%lu;%lu;", LETOCMD_file, szFile, ulStart, ulLen );
   ulRes += leto_CryptText( pConnection, szValue, ulLen, ulRes );
   pData = pConnection->pBufCrypt;

   if( pConnection->iError )
      ulRes = 0;
   else
      ulRes = leto_DataSendRecv( pConnection, pData, ulRes );
   if( ulRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
      {
         if( *ptr == 'T' )
            return HB_TRUE;
         else
            pConnection->iError = atoi( ptr + 2 );
      }
      else
         pConnection->iError = -2;
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return HB_FALSE;
}

long LetoFileSize( LETOCONNECTION * pConnection, const char * szFile )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned long ulRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;11;%s;", LETOCMD_file, szFile );

   ulRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( ulRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
      {
         if( *ptr == 'T' )
         {
            ulLen = strtoul( ptr + 2, NULL, 10 );
            return ulLen;
         }
         else
            pConnection->iError = atoi( ptr + 2 );
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return -1;
}

HB_BOOL LetoFileTime( LETOCONNECTION * pConnection, const char * szFile, long * lJulian, long * lMillis )
{
   unsigned long ulLen = 48 + strlen( szFile );
   char *        pData;
   unsigned long ulRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;18;%s;%ld;%ld;", LETOCMD_file, szFile, *lJulian, *lMillis );

   ulRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( ulRes )
   {
      char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
      {
         if( *ptr == 'T' )
         {
            char * ptrPar;

            *lJulian = strtol( ptr + 2, &ptrPar, 10 );
            if( ptrPar && *lJulian > 0 )
               *lMillis = strtol( ptrPar + 1, NULL, 10 );
            else
            {
               *lJulian = 0;
               *lMillis = 0;
            }

            return HB_TRUE;
         }
         else
            pConnection->iError = atoi( ptr + 2 );
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return HB_FALSE;
}

const char * LetoFileAttr( LETOCONNECTION * pConnection, const char * szFile, const char * szAttr )
{
   unsigned long ulLen = 25 + strlen( szFile ) + ( szAttr ? strlen( szAttr ) : 0 );
   char *        pData;
   unsigned long ulRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;15;%s;%s;", LETOCMD_file, szFile, ( szAttr ? szAttr : "" ) );

   ulRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( ulRes )
   {
      char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' )
      {
         if( *ptr == 'T' )
         {
            char * pEnd = strchr( ptr + 2, ';' );

            if( pEnd )
            {
               *pEnd = '\0';
               return ptr + 2;
            }
         }
         else
            pConnection->iError = atoi( ptr + 2 );
      }
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return "";
}

const char * LetoDirectory( LETOCONNECTION * pConnection, const char * szDir, const char * szAttr )
{
   unsigned long ulLen = 48 + strlen( szDir );
   char *        pData;
   unsigned long ulRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;12;%s;%s;", LETOCMD_file, szDir, ( ( szAttr ) ? szAttr : "" ) );

   ulRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( ulRes )
   {
      const char * ptr = pConnection->szBuffer;

      if( ! strncmp( ptr, "+F;", 3 ) )
         pConnection->iError = atoi( ptr + 3 );
      else
         return ptr + 3;
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return NULL;
}

HB_BYTE LetoDirMake( LETOCONNECTION * pConnection, const char * szFile )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;05;%s;", LETOCMD_file, szFile );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && *ptr == 'T' )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

HB_BYTE LetoDirExist( LETOCONNECTION * pConnection, const char * szFile )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;06;%s;", LETOCMD_file, szFile );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && *ptr == 'T' )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

HB_BYTE LetoDirRemove( LETOCONNECTION * pConnection, const char * szFile )
{
   unsigned long ulLen = 24 + strlen( szFile );
   char *        pData;
   unsigned int  uiRes;

   pData = ( char * ) hb_xgrab( ulLen );
   ulLen = eprintf( pData, "%c;07;%s;", LETOCMD_file, szFile );

   uiRes = leto_DataSendRecv( pConnection, pData, ulLen );
   hb_xfree( pData );
   if( uiRes )
   {
      const char * ptr = leto_firstchar( pConnection );

      if( *( ptr - 1 ) == '+' && *ptr == 'T' )
         return 1;

      pConnection->iError = ( unsigned int ) atoi( ptr + 2 );
   }
   else if( ! pConnection->iError )
      pConnection->iError = -1;

   return 0;
}

HB_BOOL LetoPing( LETOCONNECTION * pConnection )
{
   HB_BOOL fPong = HB_FALSE;

   if( pConnection )
   {
      char szData[ 3 ];

      szData[ 0 ] = LETOCMD_ping;
      szData[ 1 ] = ';';
      szData[ 2 ] = '\0';
      if( leto_DataSendRecv( pConnection, szData, 2 ) && *( pConnection->szBuffer + 1 ) == '@' )
         fPong = HB_TRUE;
   }

   return fPong;
}

int LetoToggleZip( LETOCONNECTION * pConnection, int iZipRecord, const char * szPassword )
{
   if( ! pConnection )
      pConnection = letoGetCurrConn();
   if( pConnection && iZipRecord >= -1 && ( pConnection->fCryptTraf ? pConnection->iZipRecord < 0 : HB_TRUE ) )
   {
#ifdef USE_LZ4
      if( iZipRecord <= 15 )
#else
      if( iZipRecord <= 9 )
#endif
      {
         int    iKeyLen = szPassword && ! pConnection->pTls ? strlen( szPassword ) : 0;
         char * szPass = ( char * ) hb_xgrab( ( iKeyLen + 9 ) * 2 );
         char   szData[ 96 ];

         if( iKeyLen > 0 && iZipRecord >= 0 )
         {
            char *    szKey = leto_localKey( pConnection->cDopcode, LETO_DOPCODE_LEN );
            HB_ULONG  ulLen;

            if( iKeyLen > LETO_MAX_KEYLENGTH )  /* 96 == max pass 37 */
               iKeyLen = LETO_MAX_KEYLENGTH;

            leto_encrypt( szPassword, ( HB_ULONG ) iKeyLen, szData, &ulLen, szKey, HB_FALSE );
            leto_byte2hexchar( szData, ( int ) ulLen, szPass );
            szPass[ ulLen * 2 ] = '\0';
            if( szKey )
               hb_xfree( szKey );
         }
         else
            szPass[ 0 ] = '\0';

         eprintf( szData, "%c;%d;%s;", LETOCMD_zip, iZipRecord, szPass );
         hb_xfree( szPass );
         if( leto_DataSendRecv( pConnection, szData, 0 ) )
         {
            const char * ptr = leto_firstchar( pConnection );

            if( *ptr == '+' )
            {
               if( pConnection->zstream )
               {
#ifdef USE_LZ4
                  hb_lz4netClose( ( PHB_LZ4NET ) pConnection->zstream );
#else
                  hb_znetClose( pConnection->zstream );
#endif
                  pConnection->zstream = NULL;
                  pConnection->fZipCrypt = HB_FALSE;
               }

               pConnection->iZipRecord = iZipRecord;
#ifdef USE_LZ4
               if( pConnection->iZipRecord >= 0 && ! pConnection->zstream )
                  pConnection->zstream = hb_lz4netOpen( pConnection->iZipRecord, HB_ZLIB_STRATEGY_DEFAULT );
#else
               if( pConnection->iZipRecord > 0 && ! pConnection->zstream )
                  pConnection->zstream = hb_znetOpen( pConnection->iZipRecord, HB_ZLIB_STRATEGY_DEFAULT );
#endif
               if( pConnection->zstream && iKeyLen > 0 )
               {
                  int    i;
                  char * szPW = ( char * ) hb_xgrabz( iKeyLen + 1 );

                  memcpy( szPW, szPassword, iKeyLen );
                  for( i = 0; i < HB_MIN( LETO_DOPCODE_LEN, iKeyLen ); i++ )
                  {
                     szPW[ i ] ^= pConnection->cDopcode[ i ];
                  }
#ifdef USE_LZ4
                  hb_lz4netEncryptKey( ( PHB_LZ4NET ) pConnection->zstream, szPW, iKeyLen );
#else
                  hb_znetEncryptKey( pConnection->zstream, szPW, iKeyLen );
#endif
                  pConnection->fZipCrypt = HB_TRUE;
                  memset( szPW, 0, iKeyLen );
                  hb_xfree( szPW );
               }

               if( pConnection->iZipRecord > 0 && ! pConnection->zstream )
                  return -5;
               else
                  return pConnection->iZipRecord;
            }
            else
               return -4;
         }
         else
            return -3;
      }
      else
         return -2;
   }
   else if( pConnection )
      return pConnection->iZipRecord;
   else
      return -2;
}

HB_BOOL LetoUdf( LETOCONNECTION * pConnection, LETOTABLE * pTable, HB_BOOL fInThread, const char * szFuncName, PHB_ITEM * pItem )
{
   HB_ULONG ulMemSize = szFuncName ? strlen( szFuncName ) : 0;
   HB_BOOL  fLetoArea = pTable ? HB_TRUE : HB_FALSE;
   HB_BOOL  fSuccess = HB_FALSE;

   if( ! szFuncName || strchr( szFuncName, ';' ) != NULL || ulMemSize > HB_PATH_MAX )  /* pDynSym is max 63 */
      return HB_FALSE;

   if( pConnection )
   {
      char *  szData;
      char *  pParam = NULL, * ptr;
      HB_SIZE nSize = 0;
      HB_BOOL fExclusive = hb_setGetExclusive();

#if ! defined( __LETO_C_API__ )
      if( pItem && hb_arrayLen( *pItem ) )
      {
         pParam = hb_itemSerialize( *pItem, HB_SERIALIZE_NUMSIZE, &nSize );  //  | HB_SERIALIZE_COMPRESS
      }
#else
      HB_SYMBOL_UNUSED( pItem );
#endif

      ulMemSize += nSize + 64;
      szData = ( char * ) hb_xgrab( ulMemSize );
      if( fLetoArea )  /* valid LETOAREA pArea */
         eprintf( szData, "%c;%lu;%c;%c;%lu;%s;%c;%lu;", LETOCMD_udf_dbf, pTable->hTable,
                  fInThread ? '9' : '1', ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ),
                  pTable->ulRecNo, szFuncName, fExclusive ? 'T' : 'F', nSize );
      else
         eprintf( szData, "%c;%c;%c;%lu;%s;%c;%lu;", LETOCMD_udf_fun,
                  fInThread ? '9' : '2', ( char ) ( ( hb_setGetDeleted() ) ? 0x41 : 0x40 ),
                  0L, szFuncName, fExclusive ? 'T' : 'F', nSize );
      ptr = szData + strlen( szData );
      if( pParam )
      {
         memcpy( ptr, pParam, nSize );
         hb_xfree( pParam );
      }

      pConnection->iError = 0;
      if( leto_DataSendRecv( pConnection, szData, ( ptr - szData ) + nSize ) )
      {
         ptr = pConnection->szBuffer;
         if( fInThread )
         {
            fSuccess = ( ! strncmp( ptr, "+321", 4 ) );
            if( pItem )
               hb_itemPutL( *pItem, fSuccess );
         }
         else if( ptr[ 0 ] == '+' )  /* NEW: pre-leading '+' before valid [ zero ] result */
         {
            fSuccess = HB_TRUE;
#if ! defined( __LETO_C_API__ )
            if( pItem )
            {
               PHB_ITEM     pResult;
               HB_ULONG     ulLen;
               const char * ptrTmp = leto_DecryptText( pConnection, &ulLen, pConnection->szBuffer + 1 );

               if( ulLen )
               {
                  HB_SIZE nSize = ( HB_SIZE ) ulLen;
                  pResult = hb_itemDeserialize( &ptrTmp, &nSize );
                  hb_itemSetNil( *pItem );
                  if( ! pResult )
                  {
                     fSuccess = HB_FALSE;
                     pConnection->iError = 1021;
                  }
                  else if( ! HB_IS_NIL( pResult ) )
                     hb_itemCloneTo( *pItem , pResult );
                  else
                     hb_itemPutL( *pItem, HB_TRUE );
                  if( pResult )
                     hb_itemRelease( pResult );
               }
               else
                  hb_itemSetNil( *pItem );
            }
#endif
         }
         else
         {
#if 0   /* throw RTE ? */
            if( ptr[ 0 ] == '-' )
            {
               if( ! strncmp( ptr + 1, "ACC", 3 ) )       /* no data access rights */
                  pConnection->iError = -11;
               else if( ! strncmp( ptr + 1, "002", 3 ) )  /* unknown command */
                  pConnection->iError = -2;
               else if( ! strncmp( ptr + 1, "004", 3 ) )  /* error during exec on server */
                  pConnection->iError = -4;
               else
                  pConnection->iError = -1;
            }
#else
            if( ptr[ 0 ] == '-' && ! strncmp( ptr + 1, "004", 3 ) )
               hb_itemSetNil( * pItem );
            else
               hb_itemPutL( *pItem, HB_FALSE );
#endif
         }
      }
      else if( pItem && *pItem )  /* connection lost / no answer: do not hand back the parameter array as 'result' */
         hb_itemSetNil( *pItem );

      hb_xfree( szData );
   }

   return fSuccess;
}

/* unused */
void LetoFreeStr( char * szStr )
{
   hb_xfree( szStr );
}

void LetoSetAddress( int argc, char * argv[], char * szAddr, int * iPort )
{
   *iPort = LETO_DEFAULT_PORT;

#if defined( __LETO_C_API__ )
   if( argc )
      LetoSetModName( argv[ 0 ] );
#endif
   if( argc < 2 )
      strcpy( szAddr, "127.0.0.1" );
   else
   {
      char * ptr = argv[ 1 ], * ptrPort;
      unsigned int uiLen;

      if( ! strncmp( ptr, "//", 2 ) )
         ptr += 2;
      if( ( ptrPort = strchr( ptr, ':' ) ) != NULL )
      {
         uiLen = ptrPort - ptr;
         *iPort = atol( ptrPort + 1 );
      }
      else
         uiLen = strlen( ptr );
      memcpy( szAddr, ptr, uiLen );
      ptr = szAddr + uiLen;
      if( *( ptr - 1 ) == '/' || *( ptr -1 ) == '\\' )
        ptr--;
      *ptr = '\0';
   }
}
