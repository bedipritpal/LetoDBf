/*
 * Leto db server functions
 *
 * Server-wide named mutexes ( Leto_Mutex*() )
 *
 * 2026 Pritpal Bedi, modelled on the OpenADS distributed mutex service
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
#include "srvleto.h"

/*
 * A named mutex is shared by all connections of the server. One connection
 * at a time owns a locked mutex; others wait ( with timeout ) or fail at once.
 *
 * Lifetime: the connection which created a name 'creates' it. When a
 * connection ends ( logout, dropped socket, killed by admin ), every lock it
 * holds is released and every name it created is destroyed -- except a name
 * currently locked by another live connection: that name passes to the
 * holder, so it still dies with its last user. A crashed client can never
 * wedge a name until server restart.
 *
 * Locking a mutex already owned by the caller succeeds at once ( not counted,
 * one unlock frees it ).
 *
 * The client never asks the server to wait longer than LETO_MUTEX_SLICE_MAX
 * per request: a longer timeout is done by the client in slices, so a waiting
 * request never holds the client lib mutex or this connection thread for long.
 */

#define LETO_MUTEX_NAME_MAX   255
#define LETO_MUTEX_ALLOC      16
#define LETO_MUTEX_MAX        65535
#define LETO_MUTEX_SLICE_MAX  2000   /* ms */

extern void leto_SendAnswer( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen );
extern int  leto_GetParam( char * szData, ... );

typedef struct
{
   char * szName;
   int    iOwner;     /* pUStru->iUserStru of lock holder, 0 = unlocked */
   int    iCreator;   /* pUStru->iUserStru of creator */
} LETO_MUTEX;

static const char * szOk      = "++++";
static const char * szErrNone = "-001";  /* no such mutex */
static const char * szErrPar  = "-002";  /* bad parameter */
static const char * szErrBusy = "-003";  /* exists already / locked by other / timeout / no room */
static const char * szErrAcc  = "-ACC";  /* not the owner */

static HB_CRITICAL_NEW( s_mtxMutex );
static HB_COND_NEW( s_condMutex );

static LETO_MUTEX * s_pMutex = NULL;
static HB_ULONG     s_ulMutexCurr = 0;
static HB_ULONG     s_ulMutexAlloc = 0;

/* caller holds s_mtxMutex */
static long leto_mutex_find( const char * szName )
{
   HB_ULONG ul;

   for( ul = 0; ul < s_ulMutexCurr; ul++ )
   {
      if( ! strcmp( s_pMutex[ ul ].szName, szName ) )
         return ( long ) ul;
   }
   return -1;
}

/* caller holds s_mtxMutex */
static void leto_mutex_drop( HB_ULONG ul )
{
   hb_xfree( s_pMutex[ ul ].szName );
   s_ulMutexCurr--;
   if( ul < s_ulMutexCurr )
      s_pMutex[ ul ] = s_pMutex[ s_ulMutexCurr ];
}

static const char * leto_mutex_create( int iUser, char ** pszName )
{
   const char * szRet;

   hb_threadEnterCriticalSection( &s_mtxMutex );
   if( leto_mutex_find( *pszName ) >= 0 || s_ulMutexCurr >= LETO_MUTEX_MAX )
      szRet = szErrBusy;
   else
   {
      if( s_ulMutexCurr == s_ulMutexAlloc )
      {
         s_ulMutexAlloc += LETO_MUTEX_ALLOC;
         s_pMutex = ( LETO_MUTEX * ) hb_xrealloc( s_pMutex, sizeof( LETO_MUTEX ) * s_ulMutexAlloc );
      }
      s_pMutex[ s_ulMutexCurr ].szName = *pszName;
      s_pMutex[ s_ulMutexCurr ].iOwner = 0;
      s_pMutex[ s_ulMutexCurr ].iCreator = iUser;
      s_ulMutexCurr++;
      *pszName = NULL;  /* now owned by the table */
      szRet = szOk;
   }
   hb_threadLeaveCriticalSection( &s_mtxMutex );

   return szRet;
}

static const char * leto_mutex_lock( int iUser, const char * szName, HB_ULONG ulWait )
{
   const char * szRet;
   HB_MAXUINT   nStart = hb_dateMilliSeconds();

   if( ulWait > LETO_MUTEX_SLICE_MAX )
      ulWait = LETO_MUTEX_SLICE_MAX;

   /* no HVM item use below: run unlocked, so a waiting thread never stalls GC */
   hb_vmUnlock();
   hb_threadEnterCriticalSection( &s_mtxMutex );
   for( ;; )
   {
      long       lPos = leto_mutex_find( szName );
      HB_MAXUINT nElapsed;

      if( lPos < 0 )
      {
         szRet = szErrNone;  /* also: destroyed while we waited */
         break;
      }
      if( s_pMutex[ lPos ].iOwner == 0 || s_pMutex[ lPos ].iOwner == iUser )
      {
         s_pMutex[ lPos ].iOwner = iUser;
         szRet = szOk;
         break;
      }
      nElapsed = hb_dateMilliSeconds() - nStart;
      if( nElapsed >= ( HB_MAXUINT ) ulWait )
      {
         szRet = szErrBusy;
         break;
      }
      hb_threadCondTimedWait( &s_condMutex, &s_mtxMutex, ( HB_ULONG ) ( ulWait - nElapsed ) );
   }
   hb_threadLeaveCriticalSection( &s_mtxMutex );
   hb_vmLock();

   return szRet;
}

static const char * leto_mutex_unlock( int iUser, const char * szName )
{
   const char * szRet;
   long         lPos;

   hb_threadEnterCriticalSection( &s_mtxMutex );
   if( ( lPos = leto_mutex_find( szName ) ) < 0 )
      szRet = szErrNone;
   else if( s_pMutex[ lPos ].iOwner != iUser )
      szRet = szErrAcc;
   else
   {
      s_pMutex[ lPos ].iOwner = 0;
      hb_threadCondBroadcast( &s_condMutex );
      szRet = szOk;
   }
   hb_threadLeaveCriticalSection( &s_mtxMutex );

   return szRet;
}

static const char * leto_mutex_destroy( int iUser, const char * szName )
{
   const char * szRet;
   long         lPos;

   hb_threadEnterCriticalSection( &s_mtxMutex );
   if( ( lPos = leto_mutex_find( szName ) ) < 0 )
      szRet = szErrNone;
   else if( s_pMutex[ lPos ].iOwner && s_pMutex[ lPos ].iOwner != iUser )
      szRet = szErrAcc;  /* locked by someone else */
   else
   {
      leto_mutex_drop( ( HB_ULONG ) lPos );
      hb_threadCondBroadcast( &s_condMutex );  /* waiters see it gone */
      szRet = szOk;
   }
   hb_threadLeaveCriticalSection( &s_mtxMutex );

   return szRet;
}

/* connection teardown, from leto_CloseUS() */
void leto_mutex_release( PUSERSTRU pUStru )
{
   int      iUser = pUStru->iUserStru;
   HB_ULONG ul;
   HB_BOOL  fWake = HB_FALSE;

   if( iUser <= 0 )
      return;

   hb_threadEnterCriticalSection( &s_mtxMutex );
   ul = 0;
   while( ul < s_ulMutexCurr )
   {
      LETO_MUTEX * pMutex = s_pMutex + ul;

      if( pMutex->iOwner == iUser )
      {
         pMutex->iOwner = 0;
         fWake = HB_TRUE;
      }
      if( pMutex->iCreator == iUser )
      {
         if( pMutex->iOwner )  /* locked by another live connection */
            pMutex->iCreator = pMutex->iOwner;
         else
         {
            leto_mutex_drop( ul );
            fWake = HB_TRUE;
            continue;  /* last entry moved into slot 'ul' */
         }
      }
      ul++;
   }
   if( fWake )
      hb_threadCondBroadcast( &s_condMutex );
   hb_threadLeaveCriticalSection( &s_mtxMutex );
}

/* server shutdown */
void leto_mutex_free( void )
{
   hb_threadEnterCriticalSection( &s_mtxMutex );
   while( s_ulMutexCurr )
      leto_mutex_drop( s_ulMutexCurr - 1 );
   if( s_pMutex )
   {
      hb_xfree( s_pMutex );
      s_pMutex = NULL;
   }
   s_ulMutexAlloc = 0;
   hb_threadLeaveCriticalSection( &s_mtxMutex );
}

/* request: "G;<sub>;<name>;[<wait ms>;]" -- szData points to <sub> */
void leto_Mutex( PUSERSTRU pUStru, char * szData )
{
   char *       pName, * pWait = NULL;
   int          nParam = leto_GetParam( szData, &pName, &pWait, NULL );
   const char * szRet;
   HB_SIZE      nLen;

   if( nParam < 2 || ! pName || ( nLen = strlen( pName ) ) == 0 || nLen > LETO_MUTEX_NAME_MAX )
      szRet = szErrPar;
   else
   {
      switch( *szData )
      {
         case LETOSUB_mcreat:
         {
            char * szName = hb_strndup( pName, nLen );

            szRet = leto_mutex_create( pUStru->iUserStru, &szName );
            if( szName )
               hb_xfree( szName );
            break;
         }
         case LETOSUB_mlock:
            szRet = leto_mutex_lock( pUStru->iUserStru, pName,
                                     ( nParam > 2 && pWait ) ? strtoul( pWait, NULL, 10 ) : 0 );
            break;
         case LETOSUB_mtry:
            szRet = leto_mutex_lock( pUStru->iUserStru, pName, 0 );
            break;
         case LETOSUB_munlock:
            szRet = leto_mutex_unlock( pUStru->iUserStru, pName );
            break;
         case LETOSUB_mdestroy:
            szRet = leto_mutex_destroy( pUStru->iUserStru, pName );
            break;
         default:
            szRet = szErrPar;
      }
   }

   leto_SendAnswer( pUStru, szRet, 4 );
}
