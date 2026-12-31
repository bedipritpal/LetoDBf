/*
 * Leto db server core function, Harbour mt model
 *
 * Copyright 2008 Alexander S. Kresin <alex / at / belacy.belgorod.su>
 *           2014-19 Rolf 'elch' Beckmann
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

#include "hbsetup.h"

#if defined( HB_OS_WIN )
   #include <winsock2.h>
   #include <ws2tcpip.h>
   #include <windows.h>
   #if ! defined( SIO_KEEPALIVE_VALS )
      #define SIO_KEEPALIVE_VALS    2550136836
   #endif
#endif

#include <setjmp.h>
#if defined( HB_OS_UNIX )
   #include <time.h>
#endif
#define HB_CDX_DBGCODE
#include "hbrddcdx.h"
#include "srvleto.h"
#include "letotls.h"
#include "letoline.h"
#define LETO_AUTH_SERVER
#include "letoauth.h"

/* for counting statistic */
#if defined( HB_SPINLOCK_INIT ) && ! defined( HB_HELGRIND_FRIENDLY )
   static HB_SPINLOCK_T s_StatsMtx = HB_SPINLOCK_INIT;
   #define HB_GC_LOCKS()    HB_SPINLOCK_ACQUIRE( &s_StatsMtx )
   #define HB_GC_UNLOCKS()  HB_SPINLOCK_RELEASE( &s_StatsMtx )
#else
   static HB_CRITICAL_NEW( s_StatsMtx );
   #define HB_GC_LOCKS()    hb_threadEnterCriticalSection( &s_StatsMtx )
   #define HB_GC_UNLOCKS()  hb_threadLeaveCriticalSection( &s_StatsMtx )
#endif

/* for exchanging port number of second socket from main thread to thread3 */
#if defined( HB_SPINLOCK_INIT ) && ! defined( HB_HELGRIND_FRIENDLY )
   static HB_SPINLOCK_T s_SocksMtx = HB_SPINLOCK_INIT;
   #define HB_GC_LOCKX()    HB_SPINLOCK_ACQUIRE( &s_SocksMtx )
   #define HB_GC_UNLOCKX()  HB_SPINLOCK_RELEASE( &s_SocksMtx )
#else
   static HB_CRITICAL_NEW( s_SocksMtx );    // also use for s_bLockLock
   #define HB_GC_LOCKX()       hb_threadEnterCriticalSection( &s_SocksMtx )
   #define HB_GC_UNLOCKX()     hb_threadLeaveCriticalSection( &s_SocksMtx )
#endif

#if defined( HB_OS_UNIX ) && ( defined( CLOCK_MONOTONIC ) || defined( CLOCK_MONOTONIC_RAW ) )
   #define LETO_CPU_STATISTIC
#endif
#define LETO_UDP_TIMEOUT    60000
#define USMAX_AT_ONCE        100


#if defined( SIO_KEEPALIVE_VALS )
   typedef struct
   {
      HB_ULONG onoff;
      HB_ULONG keepalivetime;
      HB_ULONG keepaliveinterval;
   } LETO_KEEPALIVE;
#endif

static const char * szOk = "++++";
static const char * szErr1 = "-001";

static HB_SOCKET s_hSocketMain = HB_NO_SOCKET;
static HB_UINT * s_paSocks = NULL;
static int       s_iSocksMax = 0;
static int       s_iTimeOut = -1;
static int       s_iZombieCheck = 0;     /* dead connection check time interval */
static int       s_iServerPort = LETO_DEFAULT_PORT;
static HB_SOCKET s_hSocketUDP = HB_NO_SOCKET;
static char      s_szUDPService[ HB_PATH_MAX ] = { 0 };
static char      s_UDPServer[ HB_PATH_MAX ] = { 0 };
static char      s_szAddrSpace[ HB_PATH_MAX ] = { 0 };
static HB_BOOL   s_bCryptTraf = HB_FALSE;
static char      s_szBackupInfo[ HB_PATH_MAX ] = { 0 };

/* command description table */
static const char * s_szCmdSetDesc[ LETOCMD_SETLEN ] = { 0 };

/* statistics */
static HB_U64 s_ullOperations = 0;
static HB_U64 s_ullUDFOps = 0;
static HB_U64 s_ullBytesRead = 0;
static HB_U64 s_ullBytesSend = 0;
static HB_U64 s_ullAppBytesRead = 0;
static HB_U64 s_ullAppBytesSend = 0;
static HB_U64 s_ullCPULoad = 0;          /* sum in us of CPU load for requests */

/* Process CPU time, expressed as a percentage of one logical CPU.
 * Sample only on management requests and reuse the result for one second. */
double leto_ServerCPU( void )
{
   static HB_U64 s_lastWall = 0, s_lastCPU = 0;
   static double s_load = 0.0;
   HB_U64 wall, cpu = 0;
   HB_BOOL ok = HB_FALSE;

   HB_GC_LOCKS();
   wall = leto_MicroSec();
   if( wall && ( ! s_lastWall || wall - s_lastWall >= 1000000 ) )
   {
#if defined( HB_OS_WIN )
      FILETIME created, exited, kernel, user;
      if( GetProcessTimes( GetCurrentProcess(), &created, &exited, &kernel, &user ) )
      {
         cpu = ( ( ( HB_U64 ) kernel.dwHighDateTime << 32 ) | kernel.dwLowDateTime ) / 10 +
               ( ( ( HB_U64 ) user.dwHighDateTime << 32 ) | user.dwLowDateTime ) / 10;
         ok = HB_TRUE;
      }
#elif defined( CLOCK_PROCESS_CPUTIME_ID )
      struct timespec ts;
      if( clock_gettime( CLOCK_PROCESS_CPUTIME_ID, &ts ) == 0 )
      {
         cpu = ( HB_U64 ) ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
         ok = HB_TRUE;
      }
#endif
      if( ok )
      {
         if( s_lastWall && cpu >= s_lastCPU && wall > s_lastWall )
            s_load = ( double ) ( cpu - s_lastCPU ) * 100.0 / ( double ) ( wall - s_lastWall );
         s_lastWall = wall;
         s_lastCPU = cpu;
      }
   }
   {
      double result = s_load;
      HB_GC_UNLOCKS();
      return result;
   }
}


extern HB_USHORT leto_ActiveUser( void );
extern HB_USHORT leto_MaxUsers( void );
extern int iDebugMode( void );

/* connections which may wait to be accepted, for many clients starting at once;
   more than 200 must be asked for as negative value in Windows ( SOMAXCONN_HINT ) */
#if defined( HB_OS_WIN )
   #define LETO_LISTEN_BACKLOG  ( -4096 )
#else
   #define LETO_LISTEN_BACKLOG  4096
#endif

extern const char * leto_sDirBase( void );
extern HB_BOOL leto_ConnectIsLock( int iLock );

extern PUSERSTRU letoGetsUStru( void );
extern PUSERSTRU leto_InitUS( HB_SOCKET hSocket );
extern HB_BOOL leto_SeekUS( int iServerPort, HB_SOCKET hSocket, const char * szHello, char * szProof, int * piAnswer );
extern void leto_CloseUS( PUSERSTRU pUStru );
extern HB_BOOL leto_ParseCommand( PUSERSTRU pUStru );
extern PUSERSTRU leto_FindUserStru( HB_THREAD_ID hThreadID );
extern void leto_wUsLog( PUSERSTRU pUStru, int n, const char * s, ... );
extern HB_BOOL leto_wUsLogDelete( int iUserStru );
extern void leto_CloseAllSocket( void );
extern void leto_ForceCloseAllSocket( void );
extern int leto_PingForZombies( long lTimeInactive );
extern void leto_initSet( void );
extern void leto_ReallocUSbuff( PUSERSTRU pUStru, HB_ULONG ulNewsize );
extern void leto_FreeCurrArea( PUSERSTRU pUStru );
extern HB_BOOL leto_ConfineConnection( int iUserStru );
extern void leto_ReleaseConfinedThread( void );
extern void leto_errRecoverJump( void );
extern void leto_ReleaseHeldLocks( void );
extern HB_BOOL leto_JournalEnter( HB_BOOL exclusive );
extern void leto_JournalLeave( HB_BOOL exclusive );

extern void leto_CommandSetInit( void );
extern void leto_setTimeout( HB_ULONG iTimeOut );


void leto_SrvSetPort( int iPort, const char * szAddrSpace, HB_BOOL bCryptTraf, const char * szBackupInfo )
{
   s_iServerPort = iPort;
   if( szAddrSpace && *szAddrSpace )
      hb_strncpy( s_szAddrSpace, szAddrSpace, HB_PATH_MAX - 1 );
   s_bCryptTraf = bCryptTraf;
   if( szBackupInfo )
      hb_strncpy( s_szBackupInfo, szBackupInfo, HB_PATH_MAX - 1 );
}

HB_U64 leto_Statistics( int iEntry )
{
   HB_U64 ullRet;

   HB_GC_LOCKS();
   if( iEntry == 1 )
      ullRet = s_ullOperations;
   else if( iEntry == 2 )
      ullRet = s_ullBytesRead;
   else if( iEntry == 3 )
      ullRet = s_ullBytesSend;
   else if( iEntry == 4 )
      ullRet = s_ullCPULoad / 1000000;
   else if( iEntry == 5 )
      ullRet = s_ullAppBytesRead;
   else if( iEntry == 6 )
      ullRet = s_ullAppBytesSend;
   else
      ullRet = 0;
   HB_GC_UNLOCKS();

   return ullRet;
}

static HB_BOOL leto_IsApplicationTraffic( char cCommand )
{
   switch( cCommand )
   {
      case LETOCMD_admin:
      case LETOCMD_intro:
      case LETOCMD_mgmt:
      case LETOCMD_ping:
      case LETOCMD_quit:
      case LETOCMD_stop:
      case LETOCMD_udf_rel:
      case LETOCMD_zip:
         return HB_FALSE;
   }
   return HB_TRUE;
}

static void leto_CommandDescInit( void )
{
   /* @ A - Z */
   s_szCmdSetDesc[ LETOCMD_admin   - LETOCMD_OFFSET ] = "admin";
   s_szCmdSetDesc[ LETOCMD_close   - LETOCMD_OFFSET ] = "close";
   s_szCmdSetDesc[ LETOCMD_closall - LETOCMD_OFFSET ] = "closeall";
   s_szCmdSetDesc[ LETOCMD_creat   - LETOCMD_OFFSET ] = "create";
   s_szCmdSetDesc[ LETOCMD_creat_i - LETOCMD_OFFSET ] = "create_index";
   s_szCmdSetDesc[ LETOCMD_drop    - LETOCMD_OFFSET ] = "drop";
   s_szCmdSetDesc[ LETOCMD_exists  - LETOCMD_OFFSET ] = "exists";
   s_szCmdSetDesc[ LETOCMD_file    - LETOCMD_OFFSET ] = "file";
   s_szCmdSetDesc[ LETOCMD_vf      - LETOCMD_OFFSET ] = "vfile";
   s_szCmdSetDesc[ LETOCMD_intro   - LETOCMD_OFFSET ] = "intro";
   s_szCmdSetDesc[ LETOCMD_mgmt    - LETOCMD_OFFSET ] = "management";
   s_szCmdSetDesc[ LETOCMD_open    - LETOCMD_OFFSET ] = "open";
   s_szCmdSetDesc[ LETOCMD_open_i  - LETOCMD_OFFSET ] = "open_index";
   s_szCmdSetDesc[ LETOCMD_ping    - LETOCMD_OFFSET ] = "ping";
   s_szCmdSetDesc[ LETOCMD_rddinfo - LETOCMD_OFFSET ] = "rddinfo";
   s_szCmdSetDesc[ LETOCMD_rename  - LETOCMD_OFFSET ] = "rename";
   s_szCmdSetDesc[ LETOCMD_set     - LETOCMD_OFFSET ] = "set";
   s_szCmdSetDesc[ LETOCMD_sql     - LETOCMD_OFFSET ] = "sql";
   s_szCmdSetDesc[ LETOCMD_stop    - LETOCMD_OFFSET ] = "shutdown";
   s_szCmdSetDesc[ LETOCMD_quit    - LETOCMD_OFFSET ] = "logout";
   s_szCmdSetDesc[ LETOCMD_ta      - LETOCMD_OFFSET ] = "transaction";
   s_szCmdSetDesc[ LETOCMD_udf_fun - LETOCMD_OFFSET ] = "udf_function";
   s_szCmdSetDesc[ LETOCMD_udf_rel - LETOCMD_OFFSET ] = "udf_reload";
   s_szCmdSetDesc[ LETOCMD_var     - LETOCMD_OFFSET ] = "variable";
   s_szCmdSetDesc[ LETOCMD_mutex   - LETOCMD_OFFSET ] = "mutex";
   s_szCmdSetDesc[ LETOCMD_zip     - LETOCMD_OFFSET ] = "togglezip";

   /* a - z + more */
   s_szCmdSetDesc[ LETOCMD_add     - LETOCMD_OFFSET ] = "append";
   s_szCmdSetDesc[ LETOCMD_cmta    - LETOCMD_OFFSET ] = "appendflush";
   s_szCmdSetDesc[ LETOCMD_dbi     - LETOCMD_OFFSET ] = "dbinfo";
   s_szCmdSetDesc[ LETOCMD_dboi    - LETOCMD_OFFSET ] = "dborderinfo";
   s_szCmdSetDesc[ LETOCMD_dbeval  - LETOCMD_OFFSET ] = "dbeval";
   s_szCmdSetDesc[ LETOCMD_flush   - LETOCMD_OFFSET ] = "flush";
   s_szCmdSetDesc[ LETOCMD_goto    - LETOCMD_OFFSET ] = "goto";
   s_szCmdSetDesc[ LETOCMD_group   - LETOCMD_OFFSET ] = "group";
   s_szCmdSetDesc[ LETOCMD_islock  - LETOCMD_OFFSET ] = "islocked";
   s_szCmdSetDesc[ LETOCMD_lock    - LETOCMD_OFFSET ] = "lock";
   s_szCmdSetDesc[ LETOCMD_memo    - LETOCMD_OFFSET ] = "memo";
   s_szCmdSetDesc[ LETOCMD_ord     - LETOCMD_OFFSET ] = "order";
   s_szCmdSetDesc[ LETOCMD_pack    - LETOCMD_OFFSET ] = "pack";
   s_szCmdSetDesc[ LETOCMD_rcou    - LETOCMD_OFFSET ] = "reccount";
   s_szCmdSetDesc[ LETOCMD_rela    - LETOCMD_OFFSET ] = "relation";
   s_szCmdSetDesc[ LETOCMD_scop    - LETOCMD_OFFSET ] = "scope";
   s_szCmdSetDesc[ LETOCMD_filt    - LETOCMD_OFFSET ] = "setfilter";
   s_szCmdSetDesc[ LETOCMD_skip    - LETOCMD_OFFSET ] = "skip";
   s_szCmdSetDesc[ LETOCMD_sort    - LETOCMD_OFFSET ] = "sort";
   s_szCmdSetDesc[ LETOCMD_seek    - LETOCMD_OFFSET ] = "seek";
   s_szCmdSetDesc[ LETOCMD_locate  - LETOCMD_OFFSET ] = "locate";
   s_szCmdSetDesc[ LETOCMD_sum     - LETOCMD_OFFSET ] = "sum";
   s_szCmdSetDesc[ LETOCMD_trans   - LETOCMD_OFFSET ] = "transition";
   s_szCmdSetDesc[ LETOCMD_unlock  - LETOCMD_OFFSET ] = "unlock";
   s_szCmdSetDesc[ LETOCMD_upd     - LETOCMD_OFFSET ] = "update";
   s_szCmdSetDesc[ LETOCMD_cmtu    - LETOCMD_OFFSET ] = "updateflush";
   s_szCmdSetDesc[ LETOCMD_udf_dbf - LETOCMD_OFFSET ] = "udf_dbf";
   s_szCmdSetDesc[ LETOCMD_zap     - LETOCMD_OFFSET ] = "zap";
}

static const char * leto_CmdToHuman( const char szLetoCmd )
{
   const int iCmd = szLetoCmd - LETOCMD_OFFSET;

   if( iCmd < 0 || iCmd > LETOCMD_SETLEN - 1 || ! s_szCmdSetDesc[ iCmd ] )  /* unknown request */
      return "?";
   else
      return s_szCmdSetDesc[ iCmd ];
}

/* Returns HB_FALSE if the error can be survived by ending only the connection of the failing thread
 * (a request of a client connection is running): the caller then calls leto_errRecoverJump().
 * HB_TRUE: no connection request is running, the server process must end as before. */
HB_BOOL leto_errServerCrash( HB_ULONG ulIntCode )
{
   PUSERSTRU pUStru = leto_FindUserStru( HB_THREAD_SELF() );

   HB_SYMBOL_UNUSED( ulIntCode );
   return ! ( pUStru && pUStru->pJmpBuf );
}

/* after an internal error mid-index-operation CDX lock counters of this thread's areas stay set and the
 * area close would raise 9104 again: reset them (the file locks end with the file close) */
static void leto_errResetCdxLocks( void )
{
   int iArea, iSave = hb_rddGetCurrentWorkAreaNumber();

   for( iArea = 1; iArea <= 512; iArea++ )
   {
      AREAP pArea;
      LPCDXINDEX pIdx;

      hb_rddSelectWorkAreaNumber( iArea );
      pArea = ( AREAP ) hb_rddGetCurrentWorkAreaPointer();
      if( ! pArea )
         continue;
      if( hb_stricmp( hb_rddGetNode( pArea->rddID )->szName, "DBFCDX" ) != 0 )
         continue;
      for( pIdx = ( ( CDXAREAP ) pArea )->lpIndexes; pIdx; pIdx = pIdx->pNext )
      {
         pIdx->lockWrite = pIdx->lockRead = 0;
         pIdx->WrLck = pIdx->RdLck = HB_FALSE;
      }
      /* stopped while it made an index: the record buffer of the area points into the read
       * buffer of the sort. Closing the area would free it there, and that ends the server */
      if( ( ( CDXAREAP ) pArea )->pSort && ( ( CDXAREAP ) pArea )->pSort->pRecBuff )
      {
         DBFAREAP pDbf = &( ( CDXAREAP ) pArea )->dbfarea;

         pDbf->pRecord = ( HB_BYTE * ) hb_xgrabz( ( HB_SIZE ) pDbf->uiRecordLen + 1 );
         pDbf->fRecordChanged = HB_FALSE;
      }
   }
   hb_rddSelectWorkAreaNumber( iSave );
}

/* does not return: jump back into thread2() which closes this connection only */
void leto_errRecoverJump( void )
{
   PUSERSTRU pUStru = leto_FindUserStru( HB_THREAD_SELF() );

   if( pUStru && pUStru->pJmpBuf )
   {
      pUStru->bCloseConnection = HB_TRUE;
      pUStru->bNoAnswer = HB_TRUE;
      leto_errResetCdxLocks();
      leto_ReleaseHeldLocks();
      longjmp( *( jmp_buf * ) pUStru->pJmpBuf, 1 );
   }
}

void leto_errInternal( HB_ULONG ulIntCode, const char * szText, const char * szPar1, const char * szPar2 )
{
   FILE *     hLog;
   PUSERSTRU  pUStru;
   char       sFileDef[ HB_PATH_MAX ];
   HB_BOOL    fStack = hb_stackId() != NULL;
   char       file[ HB_PATH_MAX ];
   char       buffer[ 8192 ];
   HB_USHORT  uiLine;

   leto_writelog( NULL, 0, "!!!!! leto_errInternal -> letodbf_crash.log !!!!!" );
   leto_writelog( NULL, -1, "ERROR internal error %lu: %s %s %s", ulIntCode, szText ? szText : "", szPar1, szPar2 );

   pUStru = leto_FindUserStru( HB_THREAD_SELF() );
   strcpy( sFileDef, leto_sDirBase() );
   strcpy( sFileDef + strlen( sFileDef ), "letodbf_crash.log" );

   hLog = hb_fopen( sFileDef, "a+" );
   if( hLog )
   {
      char szTime[ 9 ];
      int  iYear, iMonth, iDay;

      hb_dateToday( &iYear, &iMonth, &iDay );
      hb_dateTimeStr( szTime );

      fprintf( hLog, HB_I_( "Breakdown at: %04d.%02d.%02d %s.%03d\n" ), iYear, iMonth, iDay, szTime, ( int ) ( hb_dateMilliSeconds() % 1000 ) );
      fprintf( hLog, "Unrecoverable error %lu: ", ulIntCode );
      if( szText )
         fprintf( hLog, "%s %s %s\n", szText, szPar1, szPar2 );
      else
         fprintf( hLog, "no description available\n" );

      fprintf( hLog, "------------------------------------------------------------------------\n" );
      if( pUStru )
      {
         fprintf( hLog, "User: %s %s %s  connection %d\n", pUStru->szAddr, pUStru->szNetname, pUStru->szExename, pUStru->iUserStru - 1 );
         if( pUStru->pBuffer )
            fprintf( hLog, "Command: %s <%s>\n", leto_CmdToHuman( *pUStru->pBuffer ), ( char * ) pUStru->pBuffer );
         if( pUStru->pCurAStru && pUStru->pCurAStru->pTStru )
         {
            fprintf( hLog, "Table  : %s\n", pUStru->pCurAStru->pTStru->szTable );
            if( pUStru->pCurAStru->pTagCurrent )
               fprintf( hLog, "Index  : %s\n", pUStru->pCurAStru->pTagCurrent->szTagName );
         }
      }

      buffer[ 0 ] = '\0';
      if( fStack && hb_stackTotalItems() )
      {
         int iLevel = 0;

         while( hb_procinfo( iLevel++, buffer, &uiLine, file ) )
         {
            char msg[ HB_SYMBOL_NAME_LEN + HB_SYMBOL_NAME_LEN + 32 ];

            hb_snprintf( msg, sizeof( msg ), "Called from %s(%hu)%s%s\n", buffer, uiLine, *file ? " in " : "", file );
            fprintf( hLog, "%s", msg );
         }
      }
      fprintf( hLog, "\n\n" );

      fclose( hLog );
   }

   /* we do not close possible open/ detached tables here */
}

/*
 * elch: all threads will read, only one set it for shutdown --> no mutex
 * Note: cannot use hb_vmRequestQuery(): thread3 is without HVM; also used in Windows leto_ServiceControlHandler()
 */
int leto_ExitGlobal( HB_BOOL fExit )
{
   static int s_iGlobalExit = 0;

   if( fExit )
      s_iGlobalExit = 1;

   return s_iGlobalExit;
}

void leto_SrvShutDown( unsigned int uiWait )
{
   leto_ExitGlobal( HB_TRUE );
   hb_socketShutdown( s_hSocketMain, HB_SOCKET_SHUT_RDWR );
   if( uiWait )
      hb_idleSleep( uiWait );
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


#ifdef USE_LZ4
static HB_ULONG leto_SockSend( HB_SOCKET hSocket, const char * pBuf, HB_ULONG ulLen, int flags )
{
   HB_ULONG ulSend = 0;
   long     lTmp;

#if defined( MSG_NOSIGNAL )
   flags |= MSG_NOSIGNAL;
#endif

   do
   {
      lTmp = send( hSocket, ( const char * ) ( pBuf + ulSend ), ulLen - ulSend, flags );
      if( lTmp < 1 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         lTmp = 0;
      }

      if( lTmp > 0 )
         ulSend += lTmp;
      else if( LETO_SOCK_GETERROR() )
         break;
   }
   while( ulSend < ulLen );

   return ulSend;
}

#else  /* ! USE_LZ4 */
static HB_ULONG leto_SockSend( HB_SOCKET hSocket, const char * pBuf, HB_ULONG ulLen, PHB_ZNETSTREAM zstream, int flags )
{
   HB_ULONG ulSend = 0;
   long     lTmp;
   long     lLast = 1;

#if defined( MSG_NOSIGNAL )
   flags |= MSG_NOSIGNAL;
#endif

   do
   {
      if( zstream )
         lTmp = hb_znetWrite( zstream, hSocket, pBuf + ulSend, ulLen - ulSend, s_iTimeOut, &lLast );
      else
      {
         lTmp = send( hSocket, ( const char * ) ( pBuf + ulSend ), ulLen - ulSend, flags );
         if( lTmp < 1 )
         {
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               continue;
            lTmp = 0;
         }
      }

      if( lTmp > 0 )
         ulSend += lTmp;
      else if( zstream ? ( lLast <= 0 || hb_socketGetError() != HB_SOCKET_ERR_TIMEOUT ) : ! LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
         break;
   }
   while( ulSend < ulLen );

   if( zstream && lLast > 0 )
   {
   #if defined( __HARBOUR30__ )  /* 26.08.2015 new param --> hb_sockexFlush() */
      if( hb_znetFlush( zstream, hSocket, -1 ) != 0 )
   #else
      if( hb_znetFlush( zstream, hSocket, -1, HB_FALSE ) != 0 )
   #endif
      {
         leto_writelog( NULL, 0, "DEBUG not flushed" );
         if( hb_znetError( zstream ) != 0 )
            leto_writelog( NULL, 0, "DEBUG znet error" );
         ulSend = 0;
      }
   }

   return ulSend;
}
#endif  /* ! USE_LZ4 */


#ifdef USE_LZ4
static HB_ULONG leto_SockRecv( HB_SOCKET hSocket, char * pBuf, HB_ULONG ulLen )
#else
static HB_ULONG leto_SockRecv( HB_SOCKET hSocket, char * pBuf, HB_ULONG ulLen, PUSERSTRU pUStru )
#endif
{
   HB_ULONG ulRead = 0;
   HB_BOOL  bDoNotWait = HB_FALSE;
   long     lTmp;

   do
   {
#ifndef USE_LZ4
      if( pUStru && pUStru->zstream )  // IS EMPTY with stopping server call
         lTmp = hb_znetRead( pUStru->zstream, hSocket, pBuf + ulRead, ulLen - ulRead, -1 );
      else
#endif
      {
         lTmp = recv( hSocket, pBuf + ulRead, ulLen - ulRead, 0 );
         if( lTmp == 0 )
         {
#if defined( HB_OS_WIN )
            WSASetLastError( 0 );
#else
            errno = 0;
#endif
            bDoNotWait = HB_TRUE;
         }
         else if( lTmp < 0 )
         {
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               continue;
            lTmp = 0;
         }
      }

      if( lTmp > 0 )
      {
         ulRead += lTmp;
         bDoNotWait = HB_FALSE;
      }
      else  /* missing data not ready here, wait max approx 0.5 sec for more */
      {
         int  iChange;

         if( LETO_SOCK_GETERROR() == 0 && ! bDoNotWait )
         {
#if 1 && defined( HB_HAS_POLL )
            struct pollfd pPoll[ 1 ];

            pPoll[ 0 ].fd = hSocket;
            pPoll[ 0 ].events = POLLIN | POLLRDNORM;
            bDoNotWait = HB_TRUE;
            do
            {
               iChange = poll( pPoll, 1, 500 );
               if( iChange < 0 && LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
                  continue;
            }
            while( HB_FALSE );

            if( iChange < 0 )
            {
                  leto_writelog( NULL, 0, "ERROR leto_SockRecv() poor poll error " );
                  break;
            }
            else if( pPoll[ 0 ].revents & ( POLLERR | POLLHUP | POLLNVAL ) )
               break;
            else if( iChange == 0 )
               break;
#else
            struct timeval MicroWait;
            fd_set readfds;

            bDoNotWait = HB_TRUE;
            do
            {
               MicroWait.tv_sec = 0;
               MicroWait.tv_usec = 500000;
               FD_ZERO( &readfds );
               FD_SET( hSocket, &readfds );
               iChange = select( ( int ) hSocket + 1, &readfds, NULL, NULL, &MicroWait );
               if( iChange < 0 && LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
                  continue;
            }
            while( HB_FALSE );

            if( iChange < 0 )
            {
               leto_writelog( NULL, 0, "ERROR leto_SockRecv() poor select error " );
               break;
            }
            else if( iChange == 0 )
               break;
#endif
         }
         else  /* after one time waiting, nothing more received --> give up */
            break;
      }
   }
   while( ulRead < ulLen );

   pBuf[ ulRead ] = '\0';
   return ulRead;
}

#if defined( USE_LZ4 ) && ! defined( LETO_TLS ) && defined( LETO_AUTH )
static HB_ULONG leto_UserSend( PUSERSTRU user, const char * buffer, HB_ULONG size, int flags )
{
   return user->pAuth ? ( HB_ULONG ) leto_authWrite( ( LETOAUTH * ) user->pAuth, buffer, size ) :
                        leto_SockSend( user->hSocket, buffer, size, flags );
}

static HB_ULONG leto_AuthRecv( LETOAUTH * pAuth, char * buffer, HB_ULONG size );
static HB_ULONG leto_UserRecv( PUSERSTRU user, char * buffer, HB_ULONG size, void * unused )
{
   HB_SYMBOL_UNUSED( unused );
   return user->pAuth ? leto_AuthRecv( ( LETOAUTH * ) user->pAuth, buffer, size ) :
                        leto_SockRecv( user->hSocket, buffer, size );
}
#elif defined( USE_LZ4 ) && defined( LETO_TLS )
#if defined( LETO_AUTH )
static HB_ULONG leto_AuthRecv( LETOAUTH * pAuth, char * buffer, HB_ULONG size );
#endif
static HB_ULONG leto_UserSend( PUSERSTRU user, const char * buffer, HB_ULONG size, int flags )
{
   HB_ULONG sent = 0;
#if defined( LETO_AUTH )
   if( user->pAuth )
      return ( HB_ULONG ) leto_authWrite( ( LETOAUTH * ) user->pAuth, buffer, size );
#endif
   if( ! user->pTls )
      return leto_SockSend( user->hSocket, buffer, size, flags );
   while( sent < size )
   {
      long count = leto_tlsWrite( user->pTls, buffer + sent, size - sent );
      if( count <= 0 )
         break;
      sent += count;
   }
   return sent;
}

static HB_ULONG leto_UserRecv( PUSERSTRU user, char * buffer, HB_ULONG size, LETO_TLS_ERROR * tlsError )
{
   HB_ULONG received = 0;
#if defined( LETO_AUTH )
   if( user->pAuth )
      return leto_AuthRecv( ( LETOAUTH * ) user->pAuth, buffer, size );
#endif
   if( ! user->pTls )
      return leto_SockRecv( user->hSocket, buffer, size );
   while( received < size )
   {
      long count = leto_tlsRead( user->pTls, buffer + received, size - received, tlsError );
      if( count <= 0 )
         break;
      received += count;
   }
   buffer[ received ] = '\0';
   return received;
}
#elif defined( USE_LZ4 )
#define leto_UserSend(u,b,n,f) leto_SockSend((u)->hSocket,b,n,f)
#define leto_UserRecv(u,b,n,e) leto_SockRecv((u)->hSocket,b,n)
#endif

#if defined( LETO_AUTH )
static HB_ULONG leto_AuthRecv( LETOAUTH * pAuth, char * buffer, HB_ULONG size )
{
   HB_ULONG received = 0;

   while( received < size )
   {
      long count = leto_authRead( pAuth, buffer + received, size - received );

      if( count <= 0 )
         break;
      received += count;
   }
   buffer[ received ] = '\0';
   return received;
}

/* leto_AskAnswer() for auth://, there all at the second socket is sealed */
static HB_BOOL leto_AuthAskAnswer( LETOAUTH * pAuth, HB_SOCKET hSocket )
{
   char     szData[ 128 ] = { '+', LETOCMD_ping, ';', '\0' };
   HB_ULONG ulLen;
   HB_BOOL  bIsAlive = HB_FALSE;

   hb_vmUnlock();
   if( leto_authSealSend( pAuth, hSocket, szData, 3 ) &&
       leto_SockRecv( hSocket, szData, LETO_MSGSIZE_LEN ) == LETO_MSGSIZE_LEN )
   {
      ulLen = HB_GET_LE_UINT32( szData );
      if( ulLen > LETO_AUTH_TAG && ulLen < sizeof( szData ) && leto_SockRecv( hSocket, szData, ulLen ) == ulLen )
         bIsAlive = leto_authOpen( pAuth, szData, ulLen ) > 1 && szData[ 0 ] == '+' && szData[ 1 ] == '@';
   }
   hb_vmLock();

   return bIsAlive;
}
#endif

/* connection health check */
HB_BOOL leto_AskAnswer( PUSERSTRU pUStru )
{
   HB_SOCKET hSocket = pUStru->hSocketErr;
   HB_BOOL bIsAlive = HB_FALSE;
   char szData[ 8 ];

#if defined( LETO_AUTH )
   if( pUStru->pAuth )
      return leto_AuthAskAnswer( ( LETOAUTH * ) pUStru->pAuth, hSocket );
#endif

   szData[ 4 ] = '+';
   szData[ 5 ] = LETOCMD_ping;
   szData[ 6 ] = ';';
   szData[ 7 ] = '\0';
   HB_PUT_LE_UINT32( szData, 3 );

   hb_vmUnlock();

#ifdef USE_LZ4
   if( leto_SockSend( hSocket, szData, 7, 0 ) == 7 )
#else
   if( leto_SockSend( hSocket, szData, 7, NULL, 0 ) == 7 )
#endif
   {
      char *   pBuffer;
      HB_ULONG ulRecvLen;

#ifdef USE_LZ4
      ulRecvLen = leto_SockRecv( hSocket, szData, LETO_MSGSIZE_LEN );
#else
      ulRecvLen = leto_SockRecv( hSocket, szData, LETO_MSGSIZE_LEN, NULL );
#endif

      if( ulRecvLen == LETO_MSGSIZE_LEN )
      {
         ulRecvLen = HB_GET_LE_UINT32( szData );
         if( ulRecvLen > 0 && ulRecvLen < 1024 )
         {
            pBuffer = ( char * ) hb_xalloc( ulRecvLen + 1 );
#ifdef USE_LZ4
            if( leto_SockRecv( hSocket, pBuffer, ulRecvLen ) == ulRecvLen && ulRecvLen > 1 )
#else
            if( leto_SockRecv( hSocket, pBuffer, ulRecvLen, NULL ) == ulRecvLen && ulRecvLen > 1 )
#endif
            {
               if( pBuffer[ 0 ] == '+' && pBuffer[ 1 ] == '@' )
                  bIsAlive = HB_TRUE;
            }
            hb_xfree( pBuffer );
         }
      }
   }

   hb_vmLock();

   return bIsAlive;
}

/* for delayed errors send at second socket -- or answer at main socket if no second available */
void leto_SendAnswer2( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen, HB_BOOL bAllFine, int iError )
{
   HB_SOCKET      hSocket = HB_NO_SOCKET;
   HB_BOOL        bDelayedError = HB_FALSE;
   if( pUStru->hSocketErr != HB_NO_SOCKET )
   {
      if( bAllFine )
         pUStru->bNoAnswer = HB_TRUE;
      else
      {
         hSocket = pUStru->hSocketErr;
         bDelayedError = HB_TRUE;
      }
   }
   else
      hSocket = pUStru->hSocket;

/*
 * extern HB_EXPORT PHB_ITEM  hb_errRT_New( HB_USHORT uiSeverity,  ES_WARNING, ES_ERROR
 *                                          const char * szSubSystem,  HB_ERR_SS_DBCMD
 *                                          HB_ERRCODE errGenCode,   EG_SYNTAX, EG_UNLOCKED
 *                                          HB_ERRCODE errSubCode,   val(szdata)
 *                                          const char * szDescription, const char * leto_CmdToHuman( const char szLetoCmd )
 *                                          const char * szOperation,   pUStru->szLastRequest
 *                                          HB_ERRCODE uiOsCode,  hb_fsOsError()
 *                                          HB_USHORT uiFlags );   EF_CANRETRY, EF_CANSUBSTITUTE
 */

   if( ! pUStru->bNoAnswer )
   {

      if( pUStru->ulSndBufLen < ulLen + LETO_MSGSIZE_LEN )
      {
         pUStru->ulSndBufLen = ulLen + LETO_MSGSIZE_LEN;
         pUStru->pSendBuffer = ( HB_BYTE * ) hb_xrealloc( pUStru->pSendBuffer, pUStru->ulSndBufLen + 1 );
      }

      if( bDelayedError )
      {
         char     szOperation[ 256 ];
         char     szCommand[ 128 ];
         char     szAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];
         HB_ULONG ulElapse = ( HB_ULONG ) leto_MilliDiff( pUStru->llLastAct );
         char *   ptr2;
         HB_ULONG ulBufLen = 127;

         if( iError < 0 )
            iError *= -1;
         if( iError > 9999 )
            iError %= 10000;

         /* was there an alias available ? */
         if( pUStru->pCurAStru && *( pUStru->pCurAStru->szAlias ) )
            strcpy( szAlias, pUStru->pCurAStru->szAlias );
         else
            szAlias[ 0 ] = '\0';

         /* prepare the first 128 chars of the failed command: replace ';' with ':' */
         if( pUStru->ulDataLen < 127 )
            ulBufLen = pUStru->ulDataLen;
         memcpy( szCommand, pUStru->pBuffer, ulBufLen );
         szCommand[ ulBufLen ] = '\0';

         ptr2 = szCommand;
         ptr2 = strchr( ptr2, ';' );
         while( ptr2 )
         {
            *ptr2++ = ':';
            ptr2 = strchr( ptr2, ';' );
         }

         /* prepare a human readable description for the operation */
         szOperation[ 0 ] = '\0';
         if( ulElapse )  /* older command */
            sprintf( szOperation, " TIME <%lu> ms, ", ulElapse );
         if( *szAlias )
            sprintf( szOperation + strlen( szOperation ), "ALIAS (%s), ", szAlias );
         if( ulBufLen )
            sprintf( szOperation + strlen( szOperation ), "COMMAND (%s)", szCommand );
         else
            szOperation[ strlen( szOperation ) ] = '\0';

         /* and combine all above infos */
         ulLen = sprintf( ( char * ) ( pUStru->pSendBuffer + LETO_MSGSIZE_LEN ),
                          "----;%d;%s;%d;%d;%s;%s;%d;%d;",
                          ES_ERROR,
                          HB_ERR_SS_DBCMD,
                          iError == 1000 ? EG_SYNTAX : iError,
                          atoi( szData ),
                          iError != LETO_CLIENT_SHUTOFF ? leto_CmdToHuman( *pUStru->pBuffer ) : "shut_off",
                          ( iError == LETO_CLIENT_LOCKON || iError == LETO_CLIENT_LOCKWAIT ) ?
                             s_szBackupInfo : szOperation,
                          hb_fsOsError(),
                          EF_CANRETRY | EF_CANDEFAULT );
         HB_PUT_LE_UINT32( ( char * ) pUStru->pSendBuffer, ulLen );
         ulLen += LETO_MSGSIZE_LEN;
         pUStru->pSendBuffer[ ulLen ] = '\0';
      }
      else
      {
         /* Client lib must be compiled with LETO_NO_THREAD to let such application expect answers at the *first* socket,
          * else these would screw up the communication. For this scenario these must be compressed/ encrypted according the settings,
          * for LZ4 beforehand and for zLib internally in leto_SockSend(). Thanks A. Czajczynski for pointing out this was missing.
          * Communication over *second* socket for the very rarely, anyhow only few bytes, esp. delayed errors, is done plain! */
#ifdef USE_LZ4
         if( ! pUStru->zstream )  /* no compress or encrypt */
         {
            HB_PUT_LE_UINT32( ( char * ) pUStru->pSendBuffer, ulLen );
            memcpy( ( char * ) pUStru->pSendBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
            ulLen += LETO_MSGSIZE_LEN;
            pUStru->pSendBuffer[ ulLen ] = '\0';
         }
         else  /* at least compress, plus possible encrypt; result into pUStru->pSendBuffer */
            ulLen = hb_lz4netEncrypt( ( PHB_LZ4NET ) pUStru->zstream, ( char ** ) &pUStru->pSendBuffer, ulLen, &pUStru->ulSndBufLen, szData );
#else
         HB_PUT_LE_UINT32( ( char * ) pUStru->pSendBuffer, ulLen );
         memcpy( ( char * ) pUStru->pSendBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
         ulLen += LETO_MSGSIZE_LEN;
         pUStru->pSendBuffer[ ulLen ] = '\0';
#endif
      }

      hb_vmUnlock();
#ifdef USE_LZ4
#if defined( LETO_AUTH )
      if( bDelayedError && pUStru->pAuth )
         pUStru->ulBytesSend = leto_authSealSend( ( LETOAUTH * ) pUStru->pAuth, hSocket,
                                                  ( char * ) pUStru->pSendBuffer + LETO_MSGSIZE_LEN,
                                                  ulLen - LETO_MSGSIZE_LEN );
      else
#endif
      pUStru->ulBytesSend = bDelayedError ?
         leto_SockSend( hSocket, ( char * ) pUStru->pSendBuffer, ulLen, 0 ) :
         leto_UserSend( pUStru, ( char * ) pUStru->pSendBuffer, ulLen, 0 );
#else
      pUStru->ulBytesSend = leto_SockSend( hSocket, ( char * ) pUStru->pSendBuffer, ulLen, bDelayedError ? NULL : pUStru->zstream, 0 );
#endif
      hb_vmLock();

      if( bDelayedError )
      {
         if( pUStru->ulBytesSend )
         {
            if( iError != LETO_CLIENT_LOCKON && iError != LETO_CLIENT_LOCKWAIT && iError != LETO_CLIENT_LOCKOFF )
               leto_wUsLog( pUStru, -1, "DEBUG delayed error send: %s",
                            ( const char * ) ( pUStru->pSendBuffer + LETO_MSGSIZE_LEN ) );
         }
         else
            leto_wUsLog( pUStru, 0, "ERROR could not send error message at extra socket !" );
      }
      else if( iDebugMode() >= 15 )
      {
         if( iDebugMode() <= 20 )  /* P=plain  C=compressed  X=encrypted */
            leto_wUsLog( pUStru, -1, "DEBUG leto_SendAnswer2() %lu bytes %c", ulLen, ! pUStru->zstream ? 'P' : ( pUStru->bZipCrypt ? 'X': 'C' ) );
         else
            leto_wUsLog( pUStru, ( ( ulLen > 2048 ) ? 1024 : ulLen ), ( char * ) pUStru->pSendBuffer );
      }
   }
}

void leto_SendAnswer( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen )
{
#if ! defined( MSG_MORE )
   HB_BOOL bUseBuffer = HB_TRUE;
#else
   #ifdef USE_LZ4
      HB_BOOL bUseBuffer = hb_lz4netEncryptTest( ( PHB_LZ4NET ) pUStru->zstream, ulLen );
   #else
      HB_BOOL bUseBuffer = pUStru->zstream ? HB_TRUE : HB_FALSE;
   #endif
#endif

   /* MSG_MORE cannot coalesce SSL_write calls. Frame TLS replies together. */
   if( pUStru->pTls || pUStru->pAuth )
      bUseBuffer = HB_TRUE;

   /* free the area before sending the answer */
   if( ! pUStru->bBeQuiet && pUStru->pCurAStru )
       leto_FreeCurrArea( pUStru );

   if( iDebugMode() >= 15 )  /* debug feedback */
   {
      if( iDebugMode() <= 20 )  /* P=plain  C=compressed  X=encrypted */
         leto_wUsLog( pUStru, -1, "DEBUG leto_SendAnswer() %lu bytes %c", ulLen, ! pUStru->zstream ? 'P' : ( pUStru->bZipCrypt ? 'X': 'C' ) );
      else
         leto_wUsLog( pUStru, ( ( ulLen > 2048 ) ? 1024 : ulLen ), szData );
   }

   /* ensure buffer size for LETO_MSGSIZE_LEN(4), possible crypt(8)/ compress(8) plus reserve for non compressable */
   if( bUseBuffer )
   {
#ifdef USE_LZ4
      HB_ULONG ulWant = ( HB_ULONG ) LZ4_COMPRESSBOUND( ulLen ) + 32;
#else
      HB_ULONG ulWant = ( HB_ULONG ) hb_zlibCompressBound( ulLen ) + 32;
#endif
      if( pUStru->ulSndBufLen < ulWant )
      {
         pUStru->ulSndBufLen = ulWant;
         pUStru->pSendBuffer = ( HB_BYTE * ) hb_xrealloc( pUStru->pSendBuffer, pUStru->ulSndBufLen + 1 );
      }
   }

   hb_vmUnlock();

#if defined( USE_LZ4 ) && ( defined( LETO_TLS ) || defined( LETO_AUTH ) )
   if( pUStru->pTls || ( pUStru->pAuth && ! pUStru->zstream ) )
   {
      memmove( pUStru->pSendBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
      HB_PUT_LE_UINT32( pUStru->pSendBuffer, ulLen );
      ulLen += LETO_MSGSIZE_LEN;
      pUStru->ulBytesSend = leto_UserSend( pUStru, ( const char * ) pUStru->pSendBuffer, ulLen, 0 );
   }
   else
#endif
   if( bUseBuffer && pUStru->zstream )
   {
#ifdef USE_LZ4
      ulLen = hb_lz4netEncrypt( ( PHB_LZ4NET ) pUStru->zstream, ( char ** ) &pUStru->pSendBuffer, ulLen, &pUStru->ulSndBufLen, szData );
      pUStru->ulBytesSend = leto_UserSend( pUStru, ( const char * ) pUStru->pSendBuffer, ulLen, 0 );
#else
      HB_PUT_LE_UINT32( pUStru->pSendBuffer, ulLen );
      memcpy( pUStru->pSendBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
      ulLen += LETO_MSGSIZE_LEN;
      pUStru->pSendBuffer[ ulLen ] = '\0';
      pUStru->ulBytesSend = leto_SockSend( pUStru->hSocket, ( const char * ) pUStru->pSendBuffer, ulLen, pUStru->zstream, 0 );
#endif
   }
   else
   {
#if defined( MSG_MORE )
      char szMsgSize[ LETO_MSGSIZE_LEN ];

      HB_PUT_LE_UINT32( szMsgSize, ulLen );
   #ifdef USE_LZ4
      if( leto_UserSend( pUStru, szMsgSize, LETO_MSGSIZE_LEN, MSG_MORE ) == LETO_MSGSIZE_LEN )
      {
         pUStru->ulBytesSend = leto_UserSend( pUStru, szData, ulLen, 0 ) + LETO_MSGSIZE_LEN;
         ulLen += LETO_MSGSIZE_LEN;
      }
   #else
      if( leto_SockSend( pUStru->hSocket, szMsgSize, LETO_MSGSIZE_LEN, NULL, MSG_MORE ) == LETO_MSGSIZE_LEN )
      {
         pUStru->ulBytesSend = leto_SockSend( pUStru->hSocket, szData, ulLen, NULL, 0 ) + LETO_MSGSIZE_LEN;
         ulLen += LETO_MSGSIZE_LEN;
      }
   #endif
#else
      HB_PUT_LE_UINT32( pUStru->pSendBuffer, ulLen );
      memcpy( pUStru->pSendBuffer + LETO_MSGSIZE_LEN, szData, ulLen );
      ulLen += LETO_MSGSIZE_LEN;
   #ifdef USE_LZ4
      pUStru->ulBytesSend = leto_UserSend( pUStru, ( const char * ) pUStru->pSendBuffer, ulLen, 0 );
   #else
      pUStru->ulBytesSend = leto_SockSend( pUStru->hSocket, ( const char * ) pUStru->pSendBuffer, ulLen, NULL, 0 );
   #endif
#endif
   }

   hb_vmLock();

   if( bUseBuffer && pUStru->ulSndBufLen > LETO_SENDRECV_BUFFSIZE )
   {
      pUStru->ulSndBufLen = LETO_SENDRECV_BUFFSIZE;
      pUStru->pSendBuffer = ( HB_BYTE * ) hb_xrealloc( pUStru->pSendBuffer, LETO_SENDRECV_BUFFSIZE + 1 );
   }
   if( pUStru->ulBytesSend != ulLen )
   {
      leto_writelog( NULL, -1, "ERROR leto_SendAnswer() send %lu of %lu bytes (%d), client %s :%d %s",
                    pUStru->ulBytesSend, ulLen, LETO_SOCK_GETERROR(), pUStru->szAddr, pUStru->iPort, pUStru->szExename );
   }
}

void leto_SendError( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen )
{
   HB_ULONG ulLenAll = pUStru->szHbError ? strlen( pUStru->szHbError ) : 0;

   if( ulLenAll > ulLen )
   {
      memcpy( pUStru->szHbError, szData, ulLen );
      leto_SendAnswer( pUStru, pUStru->szHbError, ulLenAll );
   }
   else
      leto_SendAnswer( pUStru, szData, ulLen );
}

/* --- the kinds of connections which are accepted, see letoline.h --- */

/* Tcp, Auth and Tls in letodb.ini: 1 = accept, 0 = refuse, -1 = no such line */
static int     s_iTcp = -1, s_iAuth = -1, s_iTls = -1;
static HB_BOOL s_bTlsCert = HB_FALSE;  /* Tls_Cert and Tls_Key are set */

/* Without these lines plain ones are accepted always, auth:// with Auth_Module, tls://
   with a certificate. Only a server built with TLS as default accepts then no plain
   ones, unless LETO_TRANSPORT=legacy. */
static int leto_Lines( void )
{
   int     iLines = 0;
   HB_BOOL bTls = HB_FALSE;

#if defined( LETO_AUTH )
   if( s_iAuth && leto_authEnabled() )
      iLines |= LETO_LINE_AUTH;
#endif
#if defined( LETO_TLS )
   bTls = leto_tlsEnabled() != 0;
#endif
   if( s_iTls && ( bTls || s_bTlsCert ) )
      iLines |= LETO_LINE_TLS;
   if( s_iTcp < 0 ? ! bTls : s_iTcp )
      iLines |= LETO_LINE_TCP;
   return iLines;
}

/* leto_LineConfig( nTcp, nAuth, nTls ) -> bits of what is accepted: 1 tcp, 2 auth, 4 tls */
HB_FUNC( LETO_LINECONFIG )
{
   s_iTcp = hb_parnidef( 1, -1 );
   s_iAuth = hb_parnidef( 2, -1 );
   s_iTls = hb_parnidef( 3, -1 );
   hb_retni( leto_Lines() );
}

/* leto_TlsConfig( cCert, cKey, lOnlyClient ) -> "" or why it does not work */
HB_FUNC( LETO_TLSCONFIG )
{
   char szError[ 256 ] = "";

   if( hb_parclen( 1 ) || hb_parclen( 2 ) )
   {
#if defined( LETO_TLS )
      if( ! leto_tlsSetServerFiles( hb_parcx( 1 ), hb_parcx( 2 ) ) )
         hb_strncpy( szError, "both must be set", sizeof( szError ) - 1 );
      else if( hb_parl( 3 ) || leto_tlsServerReady( szError, sizeof( szError ) ) )
         s_bTlsCert = HB_TRUE;
#else
      hb_strncpy( szError, "this server was built without tls://", sizeof( szError ) - 1 );
#endif
   }
   hb_retc( szError );
}

#if defined( LETO_TLS )
static HB_ULONG leto_AdminRead( void * tls, char * buffer, HB_ULONG size )
{
   HB_ULONG count = 0;
   while( count < size )
   {
      long n = leto_tlsRead( tls, buffer + count, size - count, NULL );
      if( n <= 0 )
         break;
      count += n;
   }
   buffer[ count ] = '\0';
   return count;
}

static HB_ULONG leto_AdminWrite( void * tls, const char * buffer, HB_ULONG size )
{
   HB_ULONG count = 0;
   while( count < size )
   {
      long n = leto_tlsWrite( tls, buffer + count, size - count );
      if( n <= 0 )
         break;
      count += n;
   }
   return count;
}
#endif

HB_FUNC( LETO_SENDMESSAGE )
{
   HB_BOOL      bRetVal = HB_FALSE;
   HB_SOCKET    hSocket;
   int          iPort = hb_parni( 1 );
   const char * szMessage = hb_parc( 2 );
   const char * szData = hb_parclen( 4 ) ? hb_parc( 4 ) : NULL;
   const char * szAddr;
#if defined( LETO_TLS )
   void * tls = NULL;
#endif
#if defined( LETO_AUTH )
   LETOAUTH * pAuth = NULL;
#endif

   if( hb_parclen( 3 ) > 6 )
      szAddr = hb_parc( 3 );
   else
      szAddr = "127.0.0.1";

   /* security : allow this function executed only locally, not remote by Leto_UDF */
   if( letoGetsUStru() || hb_parclen( 2 ) > 1 || ! hb_parclen( 2 ) ||
       ! ( szMessage[ 0 ] == LETOCMD_stop || szMessage[ 0 ] == LETOCMD_udf_rel ) )
   {
      hb_retl( bRetVal );
      return;
   }

   hb_socketInit();

   if( ( hSocket = hb_socketOpen( HB_SOCKET_AF_INET, HB_SOCKET_PT_STREAM, 0 ) ) != HB_NO_SOCKET )
   {
      void *       pSockAddr;
      unsigned int uiLen;

      if( hb_socketInetAddr( &pSockAddr, &uiLen, szAddr, iPort ) )
      {
         //hb_socketSetKeepAlive( hSocketMain, HB_TRUE );
         if( hb_socketConnect( hSocket, pSockAddr, uiLen, -1 ) == 0 )
         {
            char *   pBuffer;
            char     szBuffer[ 160 ];
            HB_ULONG ulRecvLen;

            hb_socketSetNoDelay( hSocket, HB_TRUE );
#if defined( LETO_AUTH )
            if( ( leto_Lines() & ( LETO_LINE_TCP | LETO_LINE_AUTH ) ) == LETO_LINE_AUTH )
            {
               hb_vmUnlock();
               pAuth = leto_authAdmin( hSocket );
               hb_vmLock();
               if( ! pAuth )
               {
                  hb_xfree( pSockAddr );
                  hb_socketClose( hSocket );
                  hb_socketCleanup();
                  hb_retl( HB_FALSE );
                  return;
               }
            }
#if defined( LETO_TLS )
            else
#endif
#endif
#if defined( LETO_TLS )
            if( leto_Lines() == LETO_LINE_TLS )
            {
               hb_vmUnlock();
               tls = s_bTlsCert ? leto_tlsConnectOwn( hSocket, 10000 ) : leto_tlsConnect( hSocket, szAddr, 10000 );
               hb_vmLock();
               if( ! tls )
               {
                  hb_xfree( pSockAddr );
                  hb_socketClose( hSocket );
                  hb_socketCleanup();
                  hb_retl( HB_FALSE );
                  return;
               }
            }
#endif
            hb_vmUnlock();
            /* ignore server intro answer */
#ifdef USE_LZ4
#if defined( LETO_TLS )
            if( tls )
               ulRecvLen = leto_AdminRead( tls, szBuffer, LETO_MSGSIZE_LEN );
            else
#endif
#if defined( LETO_AUTH )
            if( pAuth )
               ulRecvLen = leto_AuthRecv( pAuth, szBuffer, LETO_MSGSIZE_LEN );
            else
#endif
               ulRecvLen = leto_SockRecv( hSocket, szBuffer, LETO_MSGSIZE_LEN );
#else
            ulRecvLen = leto_SockRecv( hSocket, szBuffer, LETO_MSGSIZE_LEN, NULL );
#endif
            hb_vmLock();

            if( ulRecvLen == LETO_MSGSIZE_LEN )
            {
               ulRecvLen = HB_GET_LE_UINT32( szBuffer );
               pBuffer = ( char * ) hb_xalloc( ulRecvLen + 1 );
               hb_vmUnlock();
#ifdef USE_LZ4
#if defined( LETO_TLS ) && defined( LETO_AUTH )
               if( ( tls ? leto_AdminRead( tls, pBuffer, ulRecvLen ) :
                     pAuth ? leto_AuthRecv( pAuth, pBuffer, ulRecvLen ) :
                     leto_SockRecv( hSocket, pBuffer, ulRecvLen ) ) == ulRecvLen )
#elif defined( LETO_AUTH )
               if( ( pAuth ? leto_AuthRecv( pAuth, pBuffer, ulRecvLen ) :
                     leto_SockRecv( hSocket, pBuffer, ulRecvLen ) ) == ulRecvLen )
#elif defined( LETO_TLS )
               if( ( tls ? leto_AdminRead( tls, pBuffer, ulRecvLen ) :
                     leto_SockRecv( hSocket, pBuffer, ulRecvLen ) ) == ulRecvLen )
#else
               if( leto_SockRecv( hSocket, pBuffer, ulRecvLen ) == ulRecvLen )
#endif
#else
               if( leto_SockRecv( hSocket, pBuffer, ulRecvLen, NULL ) == ulRecvLen )
#endif
               {
                  HB_ULONG ulSendLen = 2;

                  szBuffer[ LETO_MSGSIZE_LEN ] = szMessage[ 0 ];
                  szBuffer[ LETO_MSGSIZE_LEN + 1 ] = ';';
                  if( szMessage[ 0 ] == LETOCMD_stop )
                  {
#if defined( LETO_TLS )
                     if( tls )
                     {
                        unsigned char token[ 32 ];
                        if( leto_tlsStopToken( tls, token ) )
                        {
                           leto_byte2hexchar( ( const char * ) token, sizeof( token ),
                                             szBuffer + LETO_MSGSIZE_LEN + 2 );
                           ulSendLen = 2 + sizeof( token ) * 2;
                        }
                        else
                           ulSendLen = 0;
                        memset( token, 0, sizeof( token ) );
                     }
                     else
#endif
                     {
                     char *   ptr = strchr( pBuffer, ';' );
                     HB_ULONG ulLen = 0;

                     if( ptr )
                     {
                        ptr += 2;
                        ulLen = strlen( ptr );
                     }
                     if( ulLen )
                     {
                        char * szDopCode = ( char * ) hb_xgrab( ulLen );

                        leto_hexchar2byte( ptr, ulLen, szDopCode );
                        leto_decrypt( szDopCode, ulLen / 2, szDopCode, &ulLen, LETO_PASSWORD, HB_TRUE );
                        if( ulLen == LETO_DOPCODE_LEN )
                        {
                           char szPass[ 64 ];

                           leto_encrypt( "ShutDown", 8, szPass, &ulSendLen, szDopCode, HB_TRUE );
                           leto_byte2hexchar( szPass, ( int ) ulSendLen, szBuffer + LETO_MSGSIZE_LEN + 2 );
                           ulSendLen *= 2;
                           ulSendLen += 2;
                        }
                        else
                           leto_writelog( NULL, 0, "ERROR client fits not to server, different internal password" );
                        memset( szDopCode, 0, ulLen );
                        hb_xfree( szDopCode );
                     }
                     }
                  }
                  szBuffer[ LETO_MSGSIZE_LEN + ulSendLen ] = '\0';

                  if( szData )
                  {
                     int iLen = HB_MIN( strlen( szData ), 60 - LETO_MSGSIZE_LEN );

                     memcpy( szBuffer + LETO_MSGSIZE_LEN + ulSendLen, szData, iLen );
                     szBuffer[ LETO_MSGSIZE_LEN + ulSendLen + iLen ] = ';';
                     szBuffer[ LETO_MSGSIZE_LEN + ulSendLen + iLen + 1 ] = '\0';
                     ulSendLen += iLen + 1;
                  }
                  HB_PUT_LE_UINT32( szBuffer, ulSendLen );
#ifdef USE_LZ4
#if defined( LETO_AUTH )
                  if( pAuth )
                     bRetVal = ulSendLen && leto_authWrite( pAuth, szBuffer, ulSendLen + LETO_MSGSIZE_LEN );
                  else
#endif
#if defined( LETO_TLS )
                  if( ulSendLen && ( tls ? leto_AdminWrite( tls, szBuffer, ulSendLen + LETO_MSGSIZE_LEN ) :
                            leto_SockSend( hSocket, szBuffer, ulSendLen + LETO_MSGSIZE_LEN, 0 ) ) )
#else
                  if( leto_SockSend( hSocket, szBuffer, ulSendLen + LETO_MSGSIZE_LEN, 0 ) )
#endif
#else
                  if( ulSendLen && leto_SockSend( hSocket, szBuffer, ulSendLen + LETO_MSGSIZE_LEN, NULL, 0 ) )
#endif
                     bRetVal = HB_TRUE;
               }

               hb_vmLock();
               hb_xfree( pBuffer );
            }
         }
         hb_xfree( pSockAddr );
      }

#if defined( LETO_AUTH )
      leto_authFree( pAuth );
#endif
#if defined( LETO_TLS )
      leto_tlsClose( tls );
#endif
      if( hSocket != HB_NO_SOCKET )
      {
         hb_idleSleep( 0.1 );
         hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR );
         hb_idleSleep( 0.1 );
         hb_socketClose( hSocket );
      }
   }

   hb_retl( bRetVal );
}

/* Attach a thread, created by hb_threadCreate(), to the HVM; leave with hb_vmThreadQuit().
   hb_vmThreadInit( NULL ) allocates the state of the thread while it does not count as a running one.
   If another thread collects garbage in this moment, it destroys that state: runtime error BASE/1302
   "Reference to freed block". hb_vmRequestReenterExt() waits for the end of a collection first. */
void leto_vmThreadInit( void )
{
   if( ! hb_vmRequestReenterExt() )
      hb_vmThreadInit( NULL );
}

/* UDP service request answer thread loop */
static HB_THREAD_STARTFUNC( udpsvc )
{
   int          iLenRcv;
   char *       szBuffer = ( char * ) hb_xgrabz( 2048 );
   void *       pSockAddr = NULL;
   unsigned int uiLen;
   char *       szServiceName = ( char * ) hb_xgrabz( 128 );
   char *       szTmp = ( char * ) hb_xgrabz( 256 );
   char *       ptr;
   char *       ptr2, * ptr3;
   HB_BOOL      bAnswered;
   int          iLenAddr, iLenCmp;
   HB_SYMBOL_UNUSED( Cargo );

   leto_vmThreadInit();

   while( ! leto_ExitGlobal( HB_FALSE ) )
   {
      iLenRcv = hb_socketRecvFrom( s_hSocketUDP, szBuffer, 2047, 0 , &pSockAddr, &uiLen, LETO_UDP_TIMEOUT );

      if( iLenRcv < 0 && hb_socketGetError() != HB_SOCKET_ERR_TIMEOUT )
      {
         int iErr = hb_socketGetError();

         if( iErr == HB_SOCKET_ERR_TIMEOUT )
            continue;
         else if( iErr == HB_SOCKET_ERR_CONNRESET )
         {
            if( iDebugMode() > 10 )
               leto_writelog( NULL, 0, "DEBUG service request connection reset" );
            continue;
         }
         else if( iErr != HB_SOCKET_ERR_INVALIDHANDLE )  /* when closed by server shutdown */
         {
            leto_writelog( NULL, -1, "ERROR service request stop, %d, error: %d -- %s",
                           iLenRcv, iErr, hb_socketErrorStr( iErr ) );
            break;
         }
      }
      else if( iLenRcv > 0 )
      {
         char * szSendToIP = hb_socketAddrGetName( pSockAddr, uiLen );

         bAnswered = HB_FALSE;
         szBuffer[ iLenRcv ] = '\0';
         ptr = s_szUDPService;
         while( ptr && ( ptr2 = strchr( ptr, ';' ) ) != NULL )
         {
            /* extract one service identifier out of list */
            iLenCmp = HB_MIN( ptr2 - ptr, 127 );
            memcpy( szServiceName, ptr, iLenCmp );
            szServiceName[ iLenCmp ] = '\0';

            /* IP address option in szServiceName ? -> separate it */
            if( ( ptr3 = strchr( szServiceName, ':' ) ) != NULL )
            {
               iLenAddr = iLenCmp - 1 - ( ptr3 - szServiceName );
               iLenCmp = ( ptr3 - szServiceName );
               szServiceName[ iLenCmp ] = '\0';
               ptr3++;
            }
            else
               iLenAddr = 0;

            ptr = ptr2 + 1;  /* next idetifier in s_szUDPService */
            iLenCmp += 2;

            if( iLenCmp != iLenRcv ) /* different length -> try next service identifier */
               continue;

            /* compare request with actual service identifier -> send answer */
            sprintf( szTmp, "%c%s%c", '\5', szServiceName, '\0' );
            if( strncmp( szBuffer, szTmp, iLenCmp ) == 0 )
            {
               szTmp[ 0 ] = '\6';
               if( iLenAddr > 0 )  /* add optional string (address) after ':' in szServiceName */
               {
                  strncpy( szTmp + iLenCmp, ptr3, iLenAddr );
                  if( s_iServerPort != LETO_DEFAULT_PORT && ! strchr( ptr3, ':' ) )
                     iLenAddr += sprintf( szTmp + iLenCmp + iLenAddr, ":%d", s_iServerPort );
                  szTmp[ iLenCmp + iLenAddr ] = '\0';
               }
               else if( s_UDPServer[ 0 ] )  /* Uhura started for specific interface - add that IP address */
               {
                  iLenAddr = strlen( s_UDPServer );
                  strcpy( szTmp + iLenCmp, s_UDPServer );
                  if( s_iServerPort != LETO_DEFAULT_PORT )
                     iLenAddr += sprintf( szTmp + iLenCmp + iLenAddr, ":%d", s_iServerPort );
               }
               else if( s_iServerPort != LETO_DEFAULT_PORT )
                  iLenAddr += sprintf( szTmp + iLenCmp + iLenAddr, ":%d", s_iServerPort );

               hb_socketSendTo( s_hSocketUDP, szTmp, iLenCmp + iLenAddr, 0, pSockAddr, uiLen, 1000 );
               bAnswered = HB_TRUE;
               if( iDebugMode() > 10 )
                  leto_writelog( NULL, -1, "DEBUG service request <%s:%s> answered: %s", szSendToIP, szBuffer + 1, szTmp + iLenCmp );
               break;
            }
         }

         if( ! bAnswered && iDebugMode() > 20 )
            leto_writelog( NULL, -1, "DEBUG service request <%s:%s> here unknown", szSendToIP, szBuffer + 1 );

         if( szSendToIP )
            hb_xfree( szSendToIP );
      }
      if( pSockAddr )
      {
          hb_xfree( pSockAddr );
          pSockAddr = NULL;
      }
   }

   if( iDebugMode() > 0 )
      leto_writelog( NULL, 0, "DEBUG thread for UDP services shut down" );

   hb_xfree( szBuffer );
   hb_xfree( szServiceName );
   hb_xfree( szTmp );

   hb_vmThreadQuit();
   HB_THREAD_END
}


/* translate address with netmask to a valid broadcast IP4:  broadcast = ip | ( ~ subnet ) */
static HB_BOOL leto_BroadcastIP( const char * szAddr, char * szBroadcast )
{
   PHB_ITEM     pIFaces = hb_socketGetIFaces( HB_SOCKET_AF_INET, HB_TRUE );
   const char * szNetM = NULL;
   HB_BOOL      fSuccess = HB_FALSE;

   /* get the netmask */
   if( *szAddr && pIFaces && hb_arrayLen( pIFaces ) )
   {
      HB_SIZE nIFace = 1;

      while( nIFace <= hb_arrayLen( pIFaces ) )
      {
         if( ! strcmp( hb_arrayGetCPtr( hb_arrayGetItemPtr( pIFaces, nIFace ), HB_SOCKET_IFINFO_ADDR ), szAddr ) )
         {
            szNetM = hb_arrayGetCPtr( hb_arrayGetItemPtr( pIFaces, nIFace ), HB_SOCKET_IFINFO_NETMASK );
            break;
         }
         nIFace++;
      }
   }

   szBroadcast[ 0 ] = '\0';
   if( szNetM )
   {
      HB_SIZE      nTuple = 1;
      HB_SIZE      nPosIP, nPosNM, nPosBC = 0;
      const char * ptr;

      while( nTuple <= 4 )
      {
         ptr = strstr( szAddr, "." ) ;
         if( nTuple < 4 && ! ptr )  /* wrong IP */
            break;
         else
         {
            nPosIP = atoi( szAddr );
            if( ptr )
               szAddr += ( ptr - szAddr ) + 1;
         }

         ptr = strstr( szNetM, "." );
         if( nTuple < 4 && ! ptr )  /* wrong NM */
            break;
         else
         {
            nPosNM = atoi( szNetM );
            if( ptr )
               szNetM += ( ptr - szNetM ) + 1;
         }

         nPosBC += sprintf( szBroadcast + nPosBC, "%d", ( HB_USHORT ) ( ( nPosIP & 0xFF ) | ( ( ~ nPosNM ) & 0xFF ) ) );
         if( nTuple < 4 )
            szBroadcast[ nPosBC++ ] = '.';

         nTuple++;
      }
      if( nTuple > 4 )
         fSuccess = HB_TRUE;
   }

   if( pIFaces )
      hb_itemRelease( pIFaces );

   return fSuccess;
}

/* the other side has closed the connection, nothing left to read */
static HB_BOOL leto_SocketEnded( HB_SOCKET hSocket )
{
   char c;
#if 1 && defined( HB_HAS_POLL )
   struct pollfd pPoll[ 1 ];

   pPoll[ 0 ].fd = hSocket;
   pPoll[ 0 ].events = POLLIN | POLLRDNORM;
   pPoll[ 0 ].revents = 0;
   if( poll( pPoll, 1, 0 ) <= 0 )
      return HB_FALSE;
#else
   fd_set         readfds;
   struct timeval tv;

   tv.tv_sec = tv.tv_usec = 0;
   FD_ZERO( &readfds );
   FD_SET( hSocket, &readfds );
   if( select( ( int ) hSocket + 1, &readfds, NULL, NULL, &tv ) <= 0 )
      return HB_FALSE;
#endif
   return recv( hSocket, &c, 1, MSG_PEEK ) <= 0;
}

/*
 * Note: without HVM
 * Thread3 will wait max 3 second to establish a second socket for error feedback
 * Should be ever run/ sleep -- waken up by pipe from master, then dispatch one single or a set of sockets
 * to their corresponding threads already serving the regularly socket for a connection
 */
static HB_THREAD_STARTFUNC( thread3 )
{
   HB_FHANDLE *    hThreadPipe = ( HB_FHANDLE * ) Cargo;
   HB_ULONG        ulRecvLen;
   char            pBuffer[ 100 ];
      HB_USHORT       ui, uiCount, uiReadSocks, uiPoll;
      HB_USHORT       pPollIndex[ USMAX_AT_ONCE ];
      HB_UINT         pPollSocket[ USMAX_AT_ONCE ];
   int             iChange;
   HB_BOOL         fEndOfGame = HB_FALSE;
   const HB_USHORT uiMax = leto_MaxUsers();
   HB_SOCKET *     pReadSocks = ( HB_SOCKET * ) hb_xgrabz( sizeof( HB_SOCKET ) * uiMax );
#if 1 && defined(  HB_HAS_POLL )
   struct pollfd   pPoll[ USMAX_AT_ONCE ];
#else
   fd_set          readfds;
   struct timeval  MicroWait;
   unsigned int    nfds;
   #if defined( HB_OS_WIN )
   int             iPipeIn = 0;
   #endif
#endif

   HB_SYMBOL_UNUSED( Cargo );
#if defined( HB_OS_WIN )
   leto_vmThreadInit();
#endif

   if( iDebugMode() > 0 )
      leto_writelog( NULL, -1, "DEBUG thread3() with pipe handle: %d started .. ",
                     ( int ) hThreadPipe[ 0 ] );


   while( ! fEndOfGame && ! leto_ExitGlobal( HB_FALSE ) )
   {
#if 1 && ! defined( HB_HAS_POLL )
      FD_ZERO( &readfds );
      nfds = 0;
#endif

#if defined( HB_OS_WIN )
      uiCount = 1;
                  pPollIndex[ 0 ] = 0;
                  pPollSocket[ 0 ] = s_paSocks[ 0 ];
      ui = 1;
#else
      uiCount = 0;
      ui = 0;
#endif
      HB_GC_LOCKX();
      for( ; ui < uiMax; ui++ )
      {
         if( s_paSocks[ ui ] )
         {
                              pPollIndex[ uiCount ] = ui;
                              pPollSocket[ uiCount ] = s_paSocks[ ui ];
#if 1 && defined( HB_HAS_POLL )
            pPoll[ uiCount ].fd = s_paSocks[ ui ];
            pPoll[ uiCount ].events = POLLIN | POLLRDNORM;
#else
            FD_SET( s_paSocks[ ui ], &readfds );
            if( s_paSocks[ ui ] > nfds )
               nfds = s_paSocks[ ui ];
#endif
            if( ++uiCount >= s_iSocksMax || uiCount >= USMAX_AT_ONCE - 1 )
               break;
         }
      }
      HB_GC_UNLOCKX();

#if 1 && defined( HB_HAS_POLL )
      iChange = poll( pPoll, uiCount, uiCount == 1 ? -1 : 3000 );
                  if( iChange < 0 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         else
         {
            leto_writelog( NULL, 0, "ERROR thread3() poll error" );
            break;
         }
      }
#else
   #if defined( HB_OS_WIN )

      if( uiCount == 1 )  /* infinite for only the wake-up pipe */
         iChange = iPipeIn = hb_fsPipeIsData( s_paSocks[ 0 ], 1, -1 );
      else
      {
         const fd_set allfds = readfds;
         int          iRound = 0;

         iChange = 0;
         while( iChange == 0 && iRound++ < 150 )
         {
            MicroWait.tv_sec = 0;
            MicroWait.tv_usec = 20000;  /* 20 ms */
            readfds = allfds;  /* select() has emptied it, and fails for an empty one */
            iChange = select( nfds + 1, &readfds, NULL, NULL, &MicroWait );
            if( iChange == SOCKET_ERROR )
            {
               /* give up these sockets as after a timeout, but not the thread: all later clients need it */
               leto_writelog( NULL, -1, "ERROR thread3() select() error: %d", ( int ) LETO_SOCK_GETERROR() );
               FD_ZERO( &readfds );
               iPipeIn = 0;
               iChange = 0;
               break;
            }
            iPipeIn = hb_fsPipeIsData( s_paSocks[ 0 ], 1, 0 );
            if( iPipeIn < 0 )
               iChange = -1;
            else
               iChange += iPipeIn;
         }
      }
   #else
      if( uiCount == 1 )  /* infinite for only the wake-up pipe */
         iChange = select( nfds + 1, &readfds, NULL, NULL, NULL );
      else
      {
         MicroWait.tv_sec = 2;
         MicroWait.tv_usec = 0;
         iChange = select( nfds + 1, &readfds, NULL, NULL, &MicroWait );
      }
   #endif
      if( iChange < 0 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         else
         {
            leto_writelog( NULL, -1, "ERROR thread3() select() pipe: %d error", ( int ) hThreadPipe[ 0 ] );
            break;
         }
      }
#endif

      if( iChange < 0 )
         break;

                  uiReadSocks = 0;
                  HB_GC_LOCKX();
                  /* Process only descriptors included in the wait snapshot. */
                  for( uiPoll = 0; uiPoll < uiCount; uiPoll++ )
      {
                        HB_BOOL fReady, fDiscard;
                        ui = pPollIndex[ uiPoll ];
                        if( s_paSocks[ ui ] != pPollSocket[ uiPoll ] )
                              continue;
                        #if 1 && defined( HB_HAS_POLL )
                        fDiscard = ( pPoll[ uiPoll ].revents & ( POLLERR | POLLHUP | POLLNVAL ) ) != 0;
                        fReady = ( pPoll[ uiPoll ].revents & ( POLLIN | POLLRDNORM ) ) != 0;
                        #elif defined( HB_OS_WIN )
                        fDiscard = HB_FALSE;
                        fReady = ui ? FD_ISSET( s_paSocks[ ui ], &readfds ) != 0 : iPipeIn > 0;
                        #else
                        fDiscard = HB_FALSE;
                        fReady = FD_ISSET( s_paSocks[ ui ], &readfds ) != 0;
                        #endif
                        if( ui == 0 )
         {
                              if( fDiscard )
                                    fEndOfGame = HB_TRUE;
                              else if( iChange > 0 && fReady )
            {
                                    char c[ 1 ];
                                    if( hb_fsPipeRead( hThreadPipe[ 0 ], c, 1, 0 ) == 1 && c[ 0 ] == '@' )
                                          fEndOfGame = HB_TRUE;
            }
         }
                        else if( iChange == 0 || fDiscard || fEndOfGame )
                        {
                              hb_socketClose( ( HB_SOCKET ) s_paSocks[ ui ] );
                              s_paSocks[ ui ] = 0;
                              s_iSocksMax--;
      }
                        else if( fReady )
               {
                  pReadSocks[ uiReadSocks++ ] = ( HB_SOCKET ) s_paSocks[ ui ];
                  s_paSocks[ ui ] = 0;
                  s_iSocksMax--;
         }
      }
      HB_GC_UNLOCKX();

      /* ready sockets handling */
      if( uiReadSocks )
      {
         for( ui = 0; ui < uiMax; ui++ )
         {
            HB_SOCKET hSocket = pReadSocks[ ui ];
            HB_LONG   lTmp;

            lTmp = hb_socketRecv( hSocket, pBuffer, LETO_MSGSIZE_LEN, 0, 500 );
            if( lTmp == LETO_MSGSIZE_LEN )
            {
               ulRecvLen = HB_GET_LE_UINT32( pBuffer );
               if( ulRecvLen >= 2 && ulRecvLen < 100 )  // minimum request, maximum buffer
               {
                  lTmp = hb_socketRecv( hSocket, pBuffer, ulRecvLen, 0, 100 );
                  if( lTmp > 2 && *pBuffer == LETOCMD_intro )
                  {
                     const char * ptr = pBuffer + 1;

                     pBuffer[ lTmp ] = '\0';
                     if( *ptr++ == ';' )
                     {
                        int          iServerPort = atoi( ptr );
                        HB_BOOL      fConfirmed = HB_FALSE, fFound = HB_FALSE;
                        const char * szAddrPort = NULL;
                        char         szAnswer[ 4 + 16 ];  /* with auth:// a proof follows */
                        int          iAnswer = 4;

                        memcpy( szAnswer, szOk, 4 );
                        /* we seek and countercheck IPport, set hSocket for pUStru .. */
                        /* not found means client have disapeared right after LETOCMD_intro reqquest */
                        /* nor use it if client was tired of waiting and closed it: it would not get our errors,
                           and wait for ever for the answers we leave out if there is a second socket */
                        if( ! leto_SocketEnded( hSocket ) && leto_SeekUS( iServerPort, hSocket, ptr, szAnswer + 4, &iAnswer ) )
                        {
                           fConfirmed = fFound = HB_TRUE;
                           if( ( ptr = strchr( ptr, ';' ) ) != NULL )
                              szAddrPort = ++ptr;
                        }

                        if( fConfirmed )
                        {
                           if( hb_socketSend( hSocket, szAnswer, iAnswer, 0, 100 ) < iAnswer )
                              fConfirmed = HB_FALSE;
                           else if( iDebugMode() >= 10 )
                              leto_writelog( NULL, -1, "DEBUG thread3() 2. socket for client at address: %s :%d",
                                             szAddrPort ? szAddrPort : "?:?", iServerPort );
                        }

                        if( ! fConfirmed )
                        {
                           /* others don't know about socket, as so not in pUStru registered */
                           /* or we had above answer problems -- both cases socket is closed */
                           hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR  );
                           hb_socketClose( hSocket );
                           if( iDebugMode() > 0 )
                              leto_writelog( NULL, -1, "DEBUG thread3() no second socket at address: %s:%d",
                                             szAddrPort ? szAddrPort : "?:?", iServerPort );
                           if( fFound )
                              leto_SeekUS( iServerPort, HB_NO_SOCKET, NULL, NULL, NULL );
                        }
                     }
#if 0  /* 4 bytes send, and about 10 bytes received in one Op, no time for statistics, i'm in hurry */
                     HB_GC_LOCKS();
                     s_ullOperations++;
                     s_ullBytesRead += ulRecvLen + LETO_MSGSIZE_LEN;
                     s_ullBytesSend += 4;
                     HB_GC_UNLOCKS();
#endif
                  }
               }
               else  /* close that parrot */
               {
                  hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR  );
                  hb_socketClose( hSocket );
                  leto_writelog( NULL, -1, "ERROR thread3() no second socket %d -- it's a parrot", ( int ) hSocket );
               }
            }
            else
            {
               hb_socketShutdown( hSocket, HB_SOCKET_SHUT_RDWR  );
               hb_socketClose( hSocket );
               leto_writelog( NULL, -1, "ERROR thread3() - socket: %d traffic failure (bytes: %d)",
                              ( int ) hSocket, ( int ) lTmp );
            }

            /* pReadSocks[ ui ] = ( HB_SOCKET ) 0; */
            if( ! --uiReadSocks )
               break;
         }
      }
   }

            HB_GC_LOCKX();
            for( ui = 1; ui < uiMax; ui++ )
                  if( s_paSocks[ ui ] )
                        hb_socketClose( ( HB_SOCKET ) s_paSocks[ ui ] );
   hb_xfree( s_paSocks );
   s_paSocks = NULL;
      s_iSocksMax = 0;
      /* The main thread owns the pipe handles and closes them at shutdown. */
      HB_GC_UNLOCKX();
   hb_xfree( pReadSocks );
   if( iDebugMode() > 0 )
      leto_writelog( NULL, 0, "DEBUG thread3() ending .." );

#if defined( HB_OS_WIN )
   hb_vmThreadQuit();
#endif
   HB_THREAD_END
}

static HB_BOOL leto_idleSleep( double dSeconds )
{
   HB_U64  llLastCheck = leto_MilliSec();
   HB_BOOL fNoQuit = HB_TRUE;

   if( dSeconds > 0 )
   {
      dSeconds *= 1000;
      while( leto_MilliDiff( llLastCheck ) < dSeconds )
      {
         hb_releaseCPU();
         if( leto_ExitGlobal( HB_FALSE ) || hb_vmRequestQuery() != 0 )
         {
            fNoQuit = HB_FALSE;
            break;
         }
      }
   }
   return fNoQuit;
}

HB_FUNC( LETO_IDLESLEEP )
{
   double dSeconds = hb_parnd( 1 );

   if( dSeconds > 0 )
      hb_retl( leto_idleSleep( dSeconds ) );
}

/* healthy: an extra server thread for periodically testing for dead connections */
static HB_THREAD_STARTFUNC( healthy )
{
   long lTimeNextCheck = s_iZombieCheck / 3;
   HB_SYMBOL_UNUSED( Cargo );
   /* we check 3 times per interval, to more early detect if a zombie outreached it's time */

   leto_vmThreadInit();

   if( iDebugMode() > 0 )
      leto_writelog( NULL, -1, "DEBUG zombie watch thread active with %d sec interval", s_iZombieCheck );

   while( ! leto_ExitGlobal( HB_FALSE ) && hb_vmRequestQuery() == 0 )
   {
      int iZombies;

      /* special idleSleep */
      if( ! leto_idleSleep( lTimeNextCheck ) )
         break;
      iZombies = leto_PingForZombies( s_iZombieCheck );

      if( iZombies > 0 && iDebugMode() > 0 )
         leto_writelog( NULL, -1, "DEBUG %d zombies send home", iZombies );
   }

   if( iDebugMode() > 0 )
      leto_writelog( NULL, 0, "DEBUG zombie watch thread ends " );

   hb_vmThreadQuit();
   HB_THREAD_END
}

#if defined( LETO_AUTH ) || defined( LETO_TLS )
/* The encrypted line for a client which has started with it, and with auth:// the login */
static HB_BOOL leto_LineOpen( PUSERSTRU pUStru, int iKind )
{
#if defined( LETO_AUTH )
   if( iKind == LETO_LINE_AUTH )
   {
      char            szUser[ LETO_AUTH_USER_MAX + 1 ], szWhy[ 256 ];
      LETOAUTHLOGIN * pLogin = NULL;
      LETOAUTH *      pAuth;

      hb_vmUnlock();
      pAuth = leto_authServe( pUStru->hSocket, ( const char * ) pUStru->szAddr, szUser,
                              &pUStru->bAuthAdmin, &pLogin, szWhy, sizeof( szWhy ) );
      hb_vmLock();
      if( ! pAuth )
      {
         leto_writelog( NULL, -1, "INFO: auth:// login of %s:%d refused: %s", pUStru->szAddr, pUStru->iPort, szWhy );
         return HB_FALSE;
      }
      if( *szUser )
         pUStru->szUsername = ( HB_BYTE * ) hb_strdup( szUser );
      pUStru->pAuthLogin = pLogin;
      pUStru->pAuth = pAuth;
      if( iDebugMode() > 0 && ! pUStru->bAuthAdmin )
      {
         if( ! strcmp( szWhy, "joined" ) )
            leto_writelog( NULL, -1, "INFO: auth:// %s:%d joins the login of '%s'", pUStru->szAddr, pUStru->iPort, szUser );
         else
            leto_writelog( NULL, -1, "INFO: auth:// login of %s:%d as '%s'%s%s", pUStru->szAddr, pUStru->iPort, szUser,
                           *szWhy ? " with " : "", szWhy );
      }
   }
#endif
#if defined( LETO_TLS )
   if( iKind == LETO_LINE_TLS )
   {
      LETO_TLS_ERROR tlsError;

      hb_vmUnlock();
      pUStru->pTls = leto_tlsAccept( pUStru->hSocket, 10000, &tlsError );
      hb_vmLock();
      if( ! pUStru->pTls )
      {
         leto_writelog( NULL, -1,
                        "TLS handshake failed for %s (ssl=%d, errno=%d, openssl=%s, state=%s)",
                        pUStru->szAddr, tlsError.sslError, tlsError.systemError,
                        tlsError.opensslText[ 0 ] ? tlsError.opensslText : "none",
                        tlsError.sslState[ 0 ] ? tlsError.sslState : "unknown" );
         return HB_FALSE;
      }
   }
#endif
   return HB_TRUE;
}

/* What the client wants, LETO_LINE_*. With only one encrypted kind it can be nothing else.
   0 = the connection is to be closed. */
static int leto_LineAsked( PUSERSTRU pUStru )
{
   int iLines = leto_Lines(), iKind;

   if( iLines == LETO_LINE_TCP || iLines == LETO_LINE_AUTH || iLines == LETO_LINE_TLS )
      return iLines;

   hb_vmUnlock();
   iKind = leto_lineKind( pUStru->hSocket, LETO_LINE_WAIT );
   if( iKind == 0 && !( iLines & LETO_LINE_TCP ) )  /* a plain client waits for the greeting: tell it */
   {
      char szMsg[ LETO_MSGSIZE_LEN + 14 + 1 ];

      HB_PUT_LE_UINT32( szMsg, 14 );
      strcpy( szMsg + LETO_MSGSIZE_LEN, "-ERR:AUTH_ONLY" );
#ifdef USE_LZ4
      leto_SockSend( pUStru->hSocket, szMsg, LETO_MSGSIZE_LEN + 14, 0 );
#endif
   }
   hb_vmLock();
   /* an auth:// client of an older version sends no mark */
   if( iKind == LETO_LINE_TLS && !( iLines & LETO_LINE_TLS ) )
      iKind = LETO_LINE_AUTH;
   if( iKind > 0 && !( iLines & iKind ) )
   {
      leto_writelog( NULL, -1, "INFO: %s:%d refused: %s is not switched on", pUStru->szAddr, pUStru->iPort,
                     iKind == LETO_LINE_TCP ? "tcp" : iKind == LETO_LINE_AUTH ? "auth" : "tls" );
      iKind = 0;
   }
   return iKind > 0 ? iKind : 0;
}
#endif

/* initial answer for a fresh connect */
static void leto_Greeting( PUSERSTRU pUStru )
{
   HB_ULONG ulTmp;

   {
      char     szBuffer[ 128 ];
      char     szTmp[ 64 ];
      HB_ULONG ulLen;

      ulTmp = sprintf( szBuffer, "%s%s %s", LETO_RELEASE_STRING,
                       pUStru->pTls ? LETO_TLS_GREETING_SUFFIX LETO_TLS_SCRAM_SUFFIX : "", LETO_VERSION_STRING );
      szBuffer[ ulTmp++ ] = ';';
      szBuffer[ ulTmp++ ] = s_bCryptTraf && ! pUStru->pTls && ! pUStru->pAuth ? 'Y' : 'N';

      leto_random_block( pUStru->cDopcode, LETO_DOPCODE_LEN, 42 );
      if( pUStru->pTls )
      {
         memcpy( szTmp, pUStru->cDopcode, LETO_DOPCODE_LEN );
         ulLen = LETO_DOPCODE_LEN;
      }
      else
         leto_encrypt( pUStru->cDopcode, LETO_DOPCODE_LEN, szTmp, &ulLen, LETO_PASSWORD, HB_TRUE );
      leto_byte2hexchar( szTmp, ( int ) ulLen, szBuffer + ulTmp );
      ulLen *= 2;
      *( szBuffer + ulTmp + ulLen ) = '\0';
      leto_SendAnswer( pUStru, szBuffer, ulTmp + ulLen );

      HB_GC_LOCKS();
      s_ullBytesSend += pUStru->ulBytesSend;
      HB_GC_UNLOCKS();
   }
}

/* ### connection specific thread, one for each connection, this is their main loop ### */
static HB_THREAD_STARTFUNC( thread2 )
{
   PUSERSTRU pUStru = ( PUSERSTRU ) Cargo;
   HB_ULONG  ulTmp;
   volatile HB_ULONG ulRecvLen = 0;
#ifdef LETO_CPU_STATISTIC
   HB_U64    llTimePoint;
   HB_U64    ullTimeElapse;
#endif
   int       iChange;
#if defined( LETO_TLS )
   LETO_TLS_ERROR tlsError;
#endif
#if defined( LETO_AUTH ) || defined( LETO_TLS )
   volatile HB_BOOL fAsk = HB_FALSE;  /* greeted in plain, but the client may start with TLS */
#endif
#ifdef USE_LZ4
   volatile HB_BOOL bCompressed = HB_FALSE;
#else
   HB_BOOL   bCheckForNext = HB_FALSE;
#endif

#if 1 && defined( HB_HAS_POLL )
   struct pollfd pPoll[ 1 ];

   pPoll[ 0 ].fd = pUStru->hSocket;
   pPoll[ 0 ].events = POLLIN | POLLRDNORM;
#else
   fd_set readfds;
   int    nfds = pUStru->hSocket;

   #if ! defined( HB_OS_WIN )
      if( ! hb_fsPipeCreate( pUStru->hSockPipe ) )
      {
         /* without a thread will not wake up in Linux with Select() */
         pUStru->hSockPipe[ 0 ] = FS_ERROR;
         pUStru->hSockPipe[ 1 ] = FS_ERROR;
         leto_writelog( NULL, 0, "ERROR thread2() cannot create the wakeup pipe !!" );
      }
   #else
      pUStru->hSockPipe[ 0 ] = FS_ERROR;
      pUStru->hSockPipe[ 1 ] = FS_ERROR;
   #endif
#endif

   leto_vmThreadInit();
   leto_initSet();
   if( leto_Lines() & LETO_LINE_TCP )
      leto_Greeting( pUStru );  /* a client of auth:// or tls:// throws it away, see letoline.h */
#if defined( LETO_AUTH ) || defined( LETO_TLS )
   if( leto_Lines() != LETO_LINE_TCP )
      fAsk = HB_TRUE;
   if( ! ( leto_Lines() & LETO_LINE_TCP ) )
   {
      int iKind = leto_LineAsked( pUStru );

      if( ! iKind || ! leto_LineOpen( pUStru, iKind ) )
         goto close_connection;
      fAsk = HB_FALSE;
   }
   if( ! fAsk )
#endif
   {
      pUStru->bLineKnown = HB_TRUE;
      if( ! leto_ConfineConnection( pUStru->iUserStru ) )
      {
         leto_writelog( NULL, 0, "ERROR: cannot confine connection to DataPath; connection refused" );
         goto close_connection;
      }
   }
   leto_wUsLogDelete( pUStru->iUserStru );
   if( ! ( leto_Lines() & LETO_LINE_TCP ) )
      leto_Greeting( pUStru );

   while( ! leto_ExitGlobal( HB_FALSE ) && pUStru->hSocket != HB_NO_SOCKET )
   {
#ifndef USE_LZ4
      /* bCheckForNext used only for zLib! communication, as a maybe next request already read into buffer */
      if( ! bCheckForNext )
      {
#endif
#if defined( LETO_AUTH )
         if( pUStru->pAuth && leto_authPending( ( LETOAUTH * ) pUStru->pAuth ) )
         {
            hb_vmUnlock();
            iChange = 1;
         }
         else
#endif
#if defined( LETO_TLS )
         if( leto_tlsPending( pUStru->pTls ) )
         {
            hb_vmUnlock();
            iChange = 1;
         }
         else
#endif
         {
#if 1 && defined( HB_HAS_POLL )

         hb_vmUnlock();

         iChange = poll( pPoll, 1, -1 );
         if( iChange <= 0 )
         {
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            {
               hb_vmLock();
               continue;
            }
            else
            {
               hb_vmLock();
               leto_writelog( NULL, 0, "ERROR thread2() 1. poor poll error " );
               break;
            }
         }
         else if( pPoll[ 0 ].revents & ( POLLERR | POLLHUP | POLLNVAL ) )
         {
            hb_vmLock();
            if( iDebugMode() > 1 && ! leto_ExitGlobal( HB_FALSE ) )
            {
               int iErr = LETO_SOCK_GETERROR();

               if( iErr )
                  leto_writelog( NULL, -1, "DEBUG thread2() socket error %s (%d) - maybe closed ..",
                                 hb_socketErrorStr( iErr ), iErr );
            }
            break;
         }
#else
         FD_ZERO( &readfds );
         FD_SET( pUStru->hSocket, &readfds );
   #if ! defined( HB_OS_WIN )
         if( pUStru->hSockPipe[ 0 ] != FS_ERROR )
         {
            if( ( int ) pUStru->hSockPipe[ 0 ] > ( int ) pUStru->hSocket )
               nfds = ( int ) pUStru->hSockPipe[ 0 ];
            FD_SET( ( int ) ( pUStru->hSockPipe[ 0 ] ), &readfds );
         }
   #endif

         hb_vmUnlock();
         iChange = select( nfds + 1, &readfds, NULL, NULL /* &exceptfds*/, NULL /*&MicroWait*/ );
         if( iChange <= 0 )
         {
            hb_vmLock();
            if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
               continue;
            else
            {
               leto_writelog( NULL, -1, "DEBUG thread2() in select(%d) for socket: %d [pipe: %d] with error: %d",
                              nfds + 1, ( int ) pUStru->hSocket,
                              pUStru->hSockPipe[ 0 ] != FS_ERROR ? pUStru->hSockPipe[ 0 ] : -1,
                              LETO_SOCK_GETERROR() );
               break;
            }
         }
         else
         {
            if( ! FD_ISSET( ( int ) pUStru->hSocket, &readfds ) )  /* no socket read event */
            {
               hb_vmLock();
   #if ! defined( HB_OS_WIN )
               if( pUStru->hSockPipe[ 0 ] != FS_ERROR &&
                   FD_ISSET( ( int ) pUStru->hSockPipe[ 0 ], &readfds ) )
               {
                  char c[ 1 ];

                  hb_fsPipeRead( pUStru->hSockPipe[ 0 ], &c, 1, 0 );
                  break;
               }
               else
                  continue;
   #else
               /* run further to break soon below with an invalid read */
   #endif
            }
         }
#endif  /* poll() / select() */
         }
#ifndef USE_LZ4
      }
      else
      {
         hb_vmUnlock();
         iChange = 1;  /* bCheckForNext exception */
      }
#endif

      if( leto_ExitGlobal( HB_FALSE ) || hb_vmRequestQuery() != 0 )
      {
         hb_vmLock();
         if( iDebugMode() >= 10 )
            leto_wUsLog( pUStru, 0, "Thread2 exit by management shutdown" );
         break;
      }
      else if( iChange > 0 )
      {
#if defined( LETO_AUTH ) || defined( LETO_TLS )
         if( fAsk )
         {
            int iKind;

            hb_vmLock();
            iKind = leto_LineAsked( pUStru );
            if( ! iKind || ! leto_LineOpen( pUStru, iKind ) )
               break;
            fAsk = HB_FALSE;
            pUStru->bLineKnown = HB_TRUE;
            if( ! leto_ConfineConnection( pUStru->iUserStru ) )
            {
               leto_writelog( NULL, 0, "ERROR: cannot confine connection to DataPath; connection refused" );
               break;
            }
            if( iKind != LETO_LINE_TCP )
            {
               leto_Greeting( pUStru );
               continue;
            }
            hb_vmUnlock();
         }
#endif
#ifdef USE_LZ4
#if defined( LETO_TLS )
         memset( &tlsError, 0, sizeof( tlsError ) );
         ulRecvLen = leto_UserRecv( pUStru, ( char * ) pUStru->pBuffer, LETO_MSGSIZE_LEN, &tlsError );
#else
         ulRecvLen = leto_UserRecv( pUStru, ( char * ) pUStru->pBuffer, LETO_MSGSIZE_LEN, NULL );
#endif
#else
         ulRecvLen = leto_SockRecv( pUStru->hSocket, ( char * ) pUStru->pBuffer, LETO_MSGSIZE_LEN, pUStru );
         if( bCheckForNext && ! ulRecvLen )
         {
            bCheckForNext = HB_FALSE;
            hb_vmLock();
            continue;
         }
#endif
      }
      else
      {
         hb_vmLock();
         continue;
      }

      if( ulRecvLen != LETO_MSGSIZE_LEN )
      {
         hb_vmLock();

         if( pUStru->hSocket == HB_NO_SOCKET )
         {
            if( iDebugMode() > 0 )
               leto_writelog( NULL, -1, "DEBUG thread2() %s:%d terminated by mgmt(0)",
                              pUStru->szAddr, pUStru->iPort );
         }
         else if( *pUStru->szExename )
         {
            int iErr = LETO_SOCK_GETERROR();

            if( ulRecvLen )
            {
               pUStru->pBuffer[ ulRecvLen ] = '\0';
               leto_writelog( NULL, -1, "ERROR thread2() leto_SockRec(%lu) <> LETO_MSGSIZE_LEN [%s:%s (%d)]",
                              ulRecvLen, pUStru->szAddr, pUStru->szExename, iErr );
               leto_writelog( NULL, 0, ( const char * ) pUStru->pBuffer );
            }
            else if( iErr && iErr != 2 )
#if defined( LETO_TLS )
            {
               if( pUStru->pTls )
                  leto_writelog( NULL, -1, "ERROR thread2() TLS read failed: ssl_error=%d openssl=%s state=%s errno_at_read=%d errno_after=%d [%s:%s:%d, socket=%d]",
                                 tlsError.sslError, tlsError.opensslText, tlsError.sslState,
                                 tlsError.systemError, iErr, pUStru->szAddr, pUStru->szExename,
                                 pUStru->iPort, ( int ) pUStru->hSocket );
               else
                  leto_writelog( NULL, -1, "ERROR thread2() Socket error: %s [%s:%s (%d), port=%d, socket=%d]",
                                 hb_socketErrorStr( iErr ), pUStru->szAddr, pUStru->szExename,
                                 iErr, pUStru->iPort, ( int ) pUStru->hSocket );
            }
#else
               leto_writelog( NULL, -1, "ERROR thread2() Socket error: %s [%s:%s (%d)]",
                              hb_socketErrorStr( iErr ), pUStru->szAddr, pUStru->szExename, iErr );
#endif
            else if( iDebugMode() > 0 && pUStru->bCloseConnection )
               leto_writelog( NULL, -1, "DEBUG thread2() %s:%d (%s) terminated by management",
                              pUStru->szAddr, pUStru->iPort, pUStru->szExename );
            else if( iDebugMode() > 10 && s_iTimeOut > 0 )
               leto_writelog( NULL, -1, "DEBUG thread2() %s:%d (%s) probably lost network connection",
                              pUStru->szAddr, pUStru->iPort, pUStru->szExename );
         }
         else if( iDebugMode() > 0 && ulRecvLen )
            leto_writelog( NULL, -1, "DEBUG thread2() no LetoDBf client at %s:%d ! leto_SockRec(%lu) != LETO_MSGSIZE_LEN",
                           pUStru->szAddr, pUStru->iPort, ulRecvLen );
         break;
      }

#ifdef LETO_CPU_STATISTIC
      llTimePoint = leto_MicroSec();
#endif

      ulRecvLen = HB_GET_LE_UINT32( pUStru->pBuffer );
#ifdef USE_LZ4
      if( pUStru->zstream )
      {
         bCompressed = ( ulRecvLen & 0x80000000 );
         if( bCompressed )
            ulRecvLen &= 0x7FFFFFFF;
      }
#endif

      if( ! ulRecvLen )
      {
         hb_vmLock();
         if( pUStru->hSocket == HB_NO_SOCKET )
         {
            if( iDebugMode() > 0 )
               leto_writelog( NULL, 0, "DEBUG thread2() terminated by mgmt(1)" );
         }
         else if( *pUStru->szExename )
         {
            int iErr = LETO_SOCK_GETERROR();

            if( iErr && iErr != 2 )
               leto_writelog( NULL, -1, "ERROR thread2() ulRecvLen == 0 (error: %d)", iErr );
         }
         break;
      }
      else if( ulRecvLen > LETO_MAX_RECV_BLOCK ||
               ( ! pUStru->szVersion && ulRecvLen > LETO_SENDRECV_BUFFSIZE ) )
      {
         hb_vmLock();
#if defined( LETO_TLS )
         leto_writelog( NULL, -1, "ERROR thread2() oversized frame: length=%lu%s prefix=%02X%02X%02X%02X tls=%s peer=%s:%d socket=%d",
                        ulRecvLen, pUStru->szVersion ? "" : " before intro",
                        ( unsigned char ) pUStru->pBuffer[ 0 ], ( unsigned char ) pUStru->pBuffer[ 1 ],
                        ( unsigned char ) pUStru->pBuffer[ 2 ], ( unsigned char ) pUStru->pBuffer[ 3 ],
                        pUStru->pTls ? "yes" : "no", pUStru->szAddr, pUStru->iPort, ( int ) pUStru->hSocket );
#else
         leto_writelog( NULL, -1, "ERROR thread2() %s:%d too big packet size %lu%s",
                        pUStru->szAddr, pUStru->iPort, ulRecvLen,
                        pUStru->szVersion ? "" : " before intro" );
#endif
         break;
      }
      else if( pUStru->ulBufferLen <= ulRecvLen )
         leto_ReallocUSbuff( pUStru, ulRecvLen );

#ifdef USE_LZ4
      ulTmp = leto_UserRecv( pUStru, ( char * ) pUStru->pBuffer, ulRecvLen, NULL );
#else
      ulTmp = leto_SockRecv( pUStru->hSocket, ( char * ) pUStru->pBuffer, ulRecvLen, pUStru );
#endif
      if( ulTmp != ulRecvLen )
      {
         hb_vmLock();
         if( *pUStru->szExename )
         {
            leto_writelog( NULL, -1, "ERROR thread2() leto_SockRec(%lu) != ulRecvLen(%lu) [%s:%s (%d)]",
                           ulTmp, ulRecvLen, pUStru->szAddr, pUStru->szExename, LETO_SOCK_GETERROR() );
            if( ulTmp )
               leto_writelog( NULL, ulTmp, ( char * ) pUStru->pBuffer );
         }
         else if( iDebugMode() > 0 )
            leto_writelog( NULL, -1, "DEBUG thread2() no LetoDBf client at %s:%d ! leto_SockRec(%lu) != ulRecvLen(%lu)",
                           pUStru->szAddr, pUStru->iPort, ulTmp, ulRecvLen );
         break;
      }
      else  /* !! here the request is successfull complete received !! */
         hb_vmLock();

#ifdef USE_LZ4
      if( bCompressed || pUStru->bZipCrypt )  /* means compressed and/or encrypted */
         ulRecvLen = hb_lz4netDecrypt( ( PHB_LZ4NET ) pUStru->zstream, ( char ** ) &pUStru->pBuffer, ulRecvLen, &pUStru->ulBufferLen, bCompressed );
#endif

      if( ulRecvLen < 2 )  /* must be at least command char + ';' */
      {
         if( *pUStru->szExename )
         {
            leto_SendAnswer( pUStru, szErr1, 4 );
            leto_writelog( NULL, -1, "ERROR thread2() command format: %lu too short [%s:%s (%d)]",
                           ulRecvLen, pUStru->szAddr, pUStru->szExename, LETO_SOCK_GETERROR() );
            if( ulRecvLen )
               leto_writelog( NULL, ulRecvLen, ( char * ) pUStru->pBuffer );
            continue;
         }
         else
         {
            leto_writelog( NULL, -1, "DEBUG thread2() no LetoDBf client at %s:%d ! wrong command",
                           pUStru->szAddr, pUStru->iPort );
            break;
         }
      }

      pUStru->ulDataLen = ulRecvLen;

      if( iDebugMode() >= 15 )
      {
         leto_wUsLog( pUStru, -1, "<< %s: (len %lu)",
                                  leto_CmdToHuman( *pUStru->pBuffer ),
                                  pUStru->ulDataLen );
         if( iDebugMode() >= 20 && !( pUStru->pTls &&
             ( *pUStru->pBuffer == LETOCMD_intro || *pUStru->pBuffer == LETOCMD_admin ||
               *pUStru->pBuffer == LETOCMD_dbi || *pUStru->pBuffer == LETOCMD_stop ) ) )
            leto_wUsLog( pUStru, pUStru->ulDataLen, ( char * ) pUStru->pBuffer );
      }

      if( pUStru->bAuthAdmin && *pUStru->pBuffer != LETOCMD_stop && *pUStru->pBuffer != LETOCMD_udf_rel )
         break;

      if( ! pUStru->szVersion )
      {
         const char cCmd = *pUStru->pBuffer;

         /* allowed requests before LETOCMD_intro, as in LetoDB 2.18 */
         if( cCmd != LETOCMD_intro && cCmd != LETOCMD_zip && cCmd != LETOCMD_stop && cCmd != LETOCMD_udf_rel )
         {
            leto_writelog( NULL, -1, "ERROR thread2() %s:%d request %s before intro, connection closed",
                           pUStru->szAddr, pUStru->iPort, leto_CmdToHuman( cCmd ) );
            break;
         }
      }

      if( s_bCryptTraf && ! pUStru->pTls && ! pUStru->pAuth && ! pUStru->bZipCrypt )
      {
         const char cCmd = *pUStru->pBuffer;

         /* allowed unencrypted requests if encrytion is demanded to use */
         if( cCmd != LETOCMD_zip && cCmd != LETOCMD_stop && cCmd != LETOCMD_udf_rel )
         {
            if( iDebugMode() > 0 )
               leto_writelog( NULL, -1, "DEBUG thread2() LetoDBf client at %s:%d ! not using encryption",
                              pUStru->szAddr, pUStru->iPort );
            break;
         }
      }

      {
         jmp_buf jb;
         volatile HB_BOOL fParsed;
         HB_BOOL fJournalExclusive = *pUStru->pBuffer == LETOCMD_ta;

         if( ! leto_JournalEnter( fJournalExclusive ) )
         {
            leto_JournalLeave( fJournalExclusive );
            leto_SendAnswer( pUStru, szErr1, 4 );
            break;
         }
         pUStru->pJmpBuf = &jb;
         if( setjmp( jb ) == 0 )
            fParsed = leto_ParseCommand( pUStru );
         else  /* internal error (e.g. 9201, 1010) in this request: end only this connection, server goes on */
         {
            leto_writelog( NULL, -1, "ERROR internal error in request of %s:%d, connection closed, server continues",
                           pUStru->szAddr, pUStru->iPort );
            if( pUStru->pCurAStru )
            {
               jmp_buf jb2;

               pUStru->pJmpBuf = &jb2;
               if( setjmp( jb2 ) == 0 )
                  leto_FreeCurrArea( pUStru );  /* cleanup may fail again, e.g. 9104: then leak this area */
               pUStru->pJmpBuf = NULL;
            }
            pUStru->bCloseConnection = HB_TRUE;
            pUStru->bNoAnswer = HB_TRUE;
            fParsed = HB_TRUE;
         }
         pUStru->pJmpBuf = NULL;
         leto_JournalLeave( fJournalExclusive );
         if( ! fParsed )
         {
         leto_writelog( NULL, 0, "ERROR leto_ParseCommand()" );
         leto_writelog( NULL, pUStru->ulDataLen, ( char * ) pUStru->pBuffer );
         if( ! pUStru->ulBytesSend && ! pUStru->bNoAnswer )  /* else client won't expect something after given answer */
            leto_SendAnswer( pUStru, szErr1, 4 );
         /* ToDo then a leto_SendAnswer2() ? -- client shell throw RTE */
         }
      }
      if( pUStru->bNoAnswer )
      {
#ifndef USE_LZ4
         /* in ZLIB zstream mode, maybe all data from socket is read, but next request already in buffer
          * then select()/ poll() will sleep and we have to check before ... */
         if( pUStru->iZipRecord > 0 )
            bCheckForNext = HB_TRUE;
#endif
         pUStru->bNoAnswer = HB_FALSE;
      }
      if( pUStru->bCloseConnection )  /* commonly together with bNoAnswer, exception wrong Pass leto_Intro */
         break;

      /* Note: LetoDB monitor <read> these two values, maybe in a race condition with wrong content,
       *       but leto_Mgmt() ever ensures a zero terminated copy of this buffer;
       *       further these values are just used for 'fancy info' */
      pUStru->llLastAct = leto_MilliSec();
      memcpy( pUStru->szLastRequest, pUStru->pBuffer, ulRecvLen > 63 ? 63 : ulRecvLen );
      pUStru->szLastRequest[ ulRecvLen > 63 ? 63 : ulRecvLen ] = '\0';
      pUStru->iHbError = 0;  /* leave the pUStru->szHbError description for e.g. console monitor */
      /* resize to default size if last request needed big buffer */
      if( pUStru->ulBufferLen > LETO_SENDRECV_BUFFSIZE )
         leto_ReallocUSbuff( pUStru, 0 );  /* '0' means default size */
#ifdef LETO_CPU_STATISTIC
      ullTimeElapse = ( HB_U64 ) ( leto_MicroSec() - llTimePoint );
      pUStru->ullCPULoad += ullTimeElapse;
#endif

      HB_GC_LOCKS();
      s_ullOperations++;
      if( pUStru->bBeQuiet )  /* UDF executed, HVM called */
      {
         pUStru->bBeQuiet = HB_FALSE;
         if( ( ++s_ullUDFOps & 0xFF ) == 0 )  /* ToDo verify 256 */
            pUStru->bGCCollect = HB_TRUE;
      }
      s_ullBytesRead += ulRecvLen + LETO_MSGSIZE_LEN;
      s_ullBytesSend += pUStru->ulBytesSend;
      if( leto_IsApplicationTraffic( ( char ) *pUStru->pBuffer ) )
      {
         s_ullAppBytesRead += ulRecvLen + LETO_MSGSIZE_LEN;
         s_ullAppBytesSend += pUStru->ulBytesSend;
      }
#ifdef LETO_CPU_STATISTIC
      s_ullCPULoad += ullTimeElapse;  /* result in us */
#endif
      HB_GC_UNLOCKS();

      pUStru->ulBytesSend = 0;
      if( pUStru->bGCCollect )
      {
         hb_gcCollectAll( HB_FALSE );
         pUStru->bGCCollect = HB_FALSE;
      }
   }

close_connection:
   {
      jmp_buf jb3;

      pUStru->pJmpBuf = &jb3;
      if( setjmp( jb3 ) == 0 )
         leto_CloseUS( pUStru );
      else  /* closing a damaged area failed again: abandon this user slot, server goes on */
         leto_writelog( NULL, -1, "ERROR closing connection %s:%d failed, user slot abandoned", pUStru->szAddr, pUStru->iPort );
      pUStru->pJmpBuf = NULL;
   }
   if( ! *s_UDPServer )  /* HVM thread */
   {
      /* hb_gcCollectAll() stops all threads and looks at the stack of each: with many connections
         not at every disconnect, that costs the square of their number */
      static HB_UINT s_uiClosed = 0;
      HB_UINT        uiLimit = ( HB_UINT ) leto_ActiveUser() / 16;
      HB_BOOL        fCollect;

      HB_GC_LOCKS();
      fCollect = ++s_uiClosed > uiLimit;
      if( fCollect )
         s_uiClosed = 0;
      HB_GC_UNLOCKS();
      if( fCollect )
         hb_gcCollectAll( HB_FALSE );
   }
   hb_vmThreadQuit();
   leto_ReleaseConfinedThread();
   HB_THREAD_END
}

/* ### MASTER MAIN THREAD handling incoming connections, create and dispatch them to threads ### */
HB_FUNC( LETO_SERVER )
{
   HB_BOOL          bSocketErr = HB_FALSE;
   HB_SOCKET        incoming;
   void *           pSockAddr = NULL;
   char *           szAddr = NULL;
   unsigned int     uiLen = 0;
   HB_THREAD_ID     th_id;
   HB_THREAD_HANDLE th_h;
   HB_BOOL          bExtraWait;
   int              iChange;
   int              iServerPort = hb_parni( 1 );
   const char *     szServerAddr = ( hb_parclen( 2 ) > 6 ) ? hb_parc( 2 ) : NULL;
   HB_SOCKET        hSocketMain;               /* main server socket */
   HB_SOCKET        hSocketErr = HB_NO_SOCKET; /* server second socket */
   HB_FHANDLE       hThreadPipe[ 2 ] = { FS_ERROR, FS_ERROR };
   HB_FHANDLE       hReserve = FS_ERROR;       /* given back to write the log when files run out */

#if 1 && defined( HB_HAS_POLL )
   struct pollfd pPoll[ 2 ];
#else
   struct timeval MicroWait;
   fd_set readfds;
#endif

   if( iServerPort <= 0 )
      iServerPort = LETO_DEFAULT_PORT;
   if( HB_ISNUM( 3 ) )
   {
      s_iTimeOut = hb_parni( 3 );
      if( s_iTimeOut > 0 )
         s_iTimeOut *= 1000;
#if 0  /* temporary commented out */
      if( s_iTimeOut > 10000 )
         leto_setTimeout( ( HB_ULONG ) s_iTimeOut );
#endif
   }
   if( HB_ISNUM( 4 ) )
      s_iZombieCheck = HB_MAX( hb_parni( 4 ), 0 );

   hb_socketInit();
   if( ( hSocketMain = hb_socketOpen( HB_SOCKET_AF_INET, HB_SOCKET_PT_STREAM, 0 ) ) != HB_NO_SOCKET )
   {
      if( hb_socketInetAddr( &pSockAddr, &uiLen, szServerAddr, iServerPort ) )
      {
         hb_socketSetKeepAlive( hSocketMain, HB_TRUE );
         hb_socketSetNoDelay( hSocketMain, HB_TRUE );
#ifdef HB_OS_UNIX
         /* Allow a restart while accepted connections are in TIME_WAIT. */
         hb_socketSetReuseAddr( hSocketMain, HB_TRUE );
#endif
         if( hb_socketBind( hSocketMain, pSockAddr, uiLen ) != 0 ||
                        hb_socketListen( hSocketMain, LETO_LISTEN_BACKLOG ) != 0 )
         {
            int iError = hb_socketGetError();

            hb_socketClose( hSocketMain );
            hSocketMain = HB_NO_SOCKET;
            leto_writelog( NULL, -1, "ERROR to establish main socket port %d: %s",
                           iServerPort, hb_socketErrorStr( iError ) );
         }
      }

      if( pSockAddr )
      {
         hb_xfree( pSockAddr );
         pSockAddr = NULL;
      }

      /* now the socket for async error */
      if( hSocketMain != HB_NO_SOCKET &&
          ( hSocketErr = hb_socketOpen( HB_SOCKET_AF_INET, HB_SOCKET_PT_STREAM, 0 ) ) != HB_NO_SOCKET )
      {
         HB_BOOL bFail = HB_FALSE;

         if( hb_socketInetAddr( &pSockAddr, &uiLen, szServerAddr, iServerPort + 1 ) )
         {
            hb_socketSetKeepAlive( hSocketMain, HB_TRUE );
            hb_socketSetNoDelay( hSocketMain, HB_TRUE );
#ifdef HB_OS_UNIX
            hb_socketSetReuseAddr( hSocketErr, HB_TRUE );
#endif
            if( hb_socketBind( hSocketErr, pSockAddr, uiLen ) != 0 ||
                              hb_socketListen( hSocketErr, LETO_LISTEN_BACKLOG ) != 0 )
            {
               bFail = HB_TRUE;
            }
         }
         else
            bFail = HB_TRUE;
         if( bFail )
         {
            int iError = hb_socketGetError();

            hb_socketClose( hSocketMain );
            hb_socketClose( hSocketErr );
            hSocketMain = HB_NO_SOCKET;
            hSocketErr = HB_NO_SOCKET;
            leto_writelog( NULL, -1, "ERROR to establish second socket port %d: %s",
                           iServerPort + 1, hb_socketErrorStr( iError ) );
         }
         else if( iDebugMode() > 0 )
            leto_writelog( NULL, -1, "DEBUG second socket: %d for errors established", hSocketErr );

         if( pSockAddr )
         {
            hb_xfree( pSockAddr );
            pSockAddr = NULL;
         }
      }
      else if( hSocketMain != HB_NO_SOCKET )
      {
         hb_socketClose( hSocketMain );
         hSocketMain = HB_NO_SOCKET;
         leto_writelog( NULL, -1, "ERROR Server can't establish second socket port %d ...", iServerPort + 1 );
      }
   }
   else
      leto_writelog( NULL, -1, "ERROR hb_socketOpen() port %d -- often a temporary problem ", iServerPort );

   if( hSocketMain == HB_NO_SOCKET )
   {
      hb_retl( HB_FALSE );
      return;
   }
   s_hSocketMain = hSocketMain;

   /* the zombie watch thread -- socket not created if not wanted */
   if( s_iZombieCheck && hSocketErr != HB_NO_SOCKET )
   {
      th_h = hb_threadCreate( &th_id, healthy, NULL );
      if( th_h )
         hb_threadDetach( th_h );
   }

   /* the second socket advisor thread3 */
   if( hb_fsPipeCreate( hThreadPipe ) )
   {
            s_paSocks = ( HB_UINT * ) hb_xgrabz( sizeof( HB_UINT ) * leto_MaxUsers() );
            s_paSocks[ 0 ] = ( HB_UINT ) hThreadPipe[ 0 ];
            s_iSocksMax = 1;
      th_h = hb_threadCreate( &th_id, thread3, ( void * ) &hThreadPipe );
      if( th_h )
                  hb_threadDetach( th_h );
            else
      {
                  hb_xfree( s_paSocks );
                  s_paSocks = NULL;
                  s_iSocksMax = 0;
                  hb_fsClose( hThreadPipe[ 0 ] );
                  hb_fsClose( hThreadPipe[ 1 ] );
                  hThreadPipe[ 0 ] = hThreadPipe[ 1 ] = FS_ERROR;
      }
   }

   /* 'Uhura' UDP broadcast service thread */
   if( hb_parclen( 5 ) )
   {
      char szUDPBroadcast[ HB_PATH_MAX ];  /* INET_ADDRSTRLEN */

      hb_strncpy( s_szUDPService, hb_parc( 5 ), HB_PATH_MAX - 1 );
      if( hb_parclen( 6 ) )
         strcpy( s_UDPServer, hb_parc( 6 ) );
      else
         s_UDPServer[ 0 ] = '\0';

      /* calculate broadcast IP */
      if( s_UDPServer[ 0 ] )
         leto_BroadcastIP( s_UDPServer, szUDPBroadcast );
      else
         strcpy( szUDPBroadcast, "0.0.0.0" );

      if( ( s_hSocketUDP = hb_socketOpen( HB_SOCKET_AF_INET, HB_SOCKET_PT_DGRAM, 0 ) ) != HB_NO_SOCKET )
      {
         HB_SIZE nPort = HB_ISNUM( 7 ) ? hb_parni( 7 ) : LETO_DEFAULT_PORT;

#if 0
         #if ! defined( HB_OS_UNIX )
            if( strncmp( szUDPBroadcast, "0.0.0.0", 7 ) )
               strcpy( szUDPBroadcast, s_UDPServer );
         #endif
#endif
         hb_socketInetAddr( &pSockAddr, &uiLen, szUDPBroadcast, nPort );
         hb_socketSetBroadcast( s_hSocketUDP, HB_TRUE );
         if( hb_socketBind( s_hSocketUDP, pSockAddr, uiLen ) == 0 )
         {
            th_h = hb_threadCreate( &th_id, udpsvc, NULL );
            if( th_h )
               hb_threadDetach( th_h );
            leto_writelog( NULL, -1, "DEBUG UDP services <%s> broadcasted at %s", s_szUDPService, szUDPBroadcast );
         }
         else
         {
           hb_socketClose( s_hSocketUDP );
           s_hSocketUDP = HB_NO_SOCKET;
           leto_writelog( NULL, -1, "ERROR failed to start UDP services at %s", szUDPBroadcast );
         }
         if( pSockAddr )
         {
            hb_xfree( pSockAddr );
            pSockAddr = NULL;
         }
      }
      else
         leto_writelog( NULL, -1, "ERROR failed to open IFACE %s for UDP services", szUDPBroadcast );
   }

#if 1 && defined( HB_HAS_POLL )  /* using poll() instead FD_SET() for Linux */
   pPoll[ 0 ].fd = hSocketMain;
   pPoll[ 0 ].events = POLLIN | POLLRDNORM;
   pPoll[ 1 ].fd = hSocketErr;
   pPoll[ 1 ].events = POLLIN | POLLRDNORM;
   pPoll[ 1 ].revents = 0;
#endif

   leto_CommandSetInit();
   leto_CommandDescInit();

#if ! defined( HB_OS_WIN )
   hReserve = hb_fsOpen( "/dev/null", FO_READ );
#endif

   while( ! leto_ExitGlobal( HB_FALSE ) )
   {
      if( szAddr )
      {
         hb_xfree( szAddr );
         szAddr = NULL;
      }
      if( pSockAddr )
      {
         hb_xfree( pSockAddr );
         pSockAddr = NULL;
      }
      incoming = HB_NO_SOCKET;

#if 1 && defined( HB_HAS_POLL )

      hb_vmUnlock();
      iChange = poll( pPoll, hSocketErr != HB_NO_SOCKET ? 2 : 1, 250 );
      hb_vmLock();

      if( iChange == 0 )
         continue;  /* nobody came: look if the server shall end */
      else if( iChange < 0 )
      {
         if( LETO_SOCK_IS_EINTR( LETO_SOCK_GETERROR() ) )
            continue;
         else
         {
            leto_writelog( NULL, 0, "ERROR main thread socket problems" );
            break;
         }
      }
      else if( pPoll[ 0 ].revents & ( POLLERR | POLLHUP | POLLNVAL ) ||
               pPoll[ 1 ].revents & ( POLLERR | POLLHUP | POLLNVAL ) )
      {
         leto_writelog( NULL, 0, "ERROR main thread socket shutdown or problems" );
         break;
      }
      else if( iChange > 0 )
      {
         if( hSocketErr != HB_NO_SOCKET &&
             ( pPoll[ 1 ].revents & ( POLLIN | POLLRDNORM ) ) )
         {
            if( iDebugMode() > 21 )
               leto_writelog( NULL, 0, "DEBUG Server saw activity at 2. socket ..." );

            incoming = hb_socketAccept( hSocketErr, &pSockAddr, &uiLen, 3000 );
            bSocketErr = HB_TRUE;
         }
         else if( pPoll[ 0 ].revents & ( POLLIN | POLLRDNORM ) )
         {
            if( iDebugMode() > 21 )
               leto_writelog( NULL, 0, "DEBUG Server saw activity at 1. socket ..." );

            incoming = hb_socketAccept( hSocketMain, &pSockAddr, &uiLen, 3000 );
            bSocketErr = HB_FALSE;
         }
      }
#else
      MicroWait.tv_sec = 1;
      MicroWait.tv_usec = 500000;
      FD_ZERO( &readfds );
      FD_SET( hSocketMain, &readfds );
      if( hSocketErr != HB_NO_SOCKET )
         FD_SET( hSocketErr, &readfds );

      hb_vmUnlock();
      if( hSocketErr != HB_NO_SOCKET )
         iChange = select( ( int ) hSocketErr + 1, &readfds, NULL, NULL, &MicroWait );
      else
         iChange = select( ( int ) hSocketMain + 1, &readfds, NULL, NULL, &MicroWait );
      hb_vmLock();
      if( iChange > 0 )
      {
         if( hSocketErr != HB_NO_SOCKET &&
             FD_ISSET( hSocketErr, &readfds ) )
         {
            if( iDebugMode() > 21 )
               leto_writelog( NULL, 0, "DEBUG Server saw activity at 2. socket ..." );

            bSocketErr = HB_TRUE;
            incoming = hb_socketAccept( hSocketErr, &pSockAddr, &uiLen, 3000 );
         }
         else if( FD_ISSET( hSocketMain, &readfds ) )
         {
            if( iDebugMode() > 21 )
               leto_writelog( NULL, 0, "DEBUG Server saw activity at 1. socket ..." );

            bSocketErr = HB_FALSE;
            incoming = hb_socketAccept( hSocketMain, &pSockAddr, &uiLen, 3000 );
         }
      }
      else if( iChange == 0 )
         continue;
      else
      {
         leto_writelog( NULL, 0, "ERROR select() on socket error: %d", iChange );
         break;
      }
#endif

      if( pSockAddr )
      {
         szAddr = hb_socketAddrGetName( pSockAddr, uiLen );
         if( szServerAddr )
            bExtraWait = ! strncmp( szAddr, szServerAddr, strlen( szServerAddr ) );
         else
            bExtraWait = ! strncmp( szAddr, "127.0.0.1", 9 );

         if( ! bExtraWait && *s_szAddrSpace )
         {
            HB_BOOL bOutSpace = HB_TRUE;
            char *  szAddrSpace = s_szAddrSpace;
            char    szAddrPart[ 16 ], * ptr;

            while( ( ptr = strchr( szAddrSpace, ';' ) ) != NULL )
            {
               hb_strncpy( szAddrPart, szAddrSpace, HB_MIN( ptr - szAddrSpace, 15 ) );
               if( ! strncmp( szAddr, szAddrPart, strlen( szAddrPart ) ) )
               {
                  bOutSpace = HB_FALSE;
                  break;
               }
               szAddrSpace = ptr + 1;
            }

            if( bOutSpace )
            {
               leto_writelog( NULL, -1, "ERROR illegal request from %s:%d ( limited by: %s)",
                              szAddr, hb_socketAddrGetPort( pSockAddr, uiLen ), s_szAddrSpace );
               hb_socketShutdown( incoming, HB_SOCKET_SHUT_RDWR );
               hb_socketClose( incoming );
               continue;
            }
         }
      }
      else  /* poss. case of too much open files ( include Linux sockets ) */
      {
         static HB_MAXUINT s_nLastLog = 0;
         HB_MAXUINT        nNow = hb_dateMilliSeconds();

         if( nNow - s_nLastLog > 10000 )
         {
            HB_ERRCODE iError = hb_socketGetError();

            s_nLastLog = nNow;
            if( hReserve != FS_ERROR )  /* with no file handle left also the log could not be opened */
            {
               hb_fsClose( hReserve );
               hReserve = FS_ERROR;
            }
            leto_writelog( NULL, -1, "ERROR cannot accept a new connection: %s ( %d users ), clients have to wait",
                           hb_socketErrorStr( iError ), leto_ActiveUser() );
#if ! defined( HB_OS_WIN )
            hReserve = hb_fsOpen( "/dev/null", FO_READ );
#endif
         }
         hb_idleSleep( 0.05 );  /* the connection stays in the queue, don't run in circles for it */
         continue;
      }

#if defined( LETO_TLS )
      /* The legacy auxiliary socket has no TLS session. */
      if( bSocketErr && leto_Lines() == LETO_LINE_TLS )
      {
         hb_socketClose( incoming );
         continue;
      }
#endif

      /* local connection can log-in into even into locked server */
      if( leto_ConnectIsLock( 0 ) && incoming != HB_NO_SOCKET && ! bExtraWait && ! bSocketErr )
      {
         char szMsg[ LETO_MSGSIZE_LEN + 15 + 1 ];

         HB_PUT_LE_UINT32( szMsg, 15 );
         sprintf( szMsg + LETO_MSGSIZE_LEN, "%s", "-LCK:SRV_LOCKED" );
         hb_vmUnlock();
#ifdef USE_LZ4
         leto_SockSend( incoming, szMsg, LETO_MSGSIZE_LEN + 15, 0 );
#else
         leto_SockSend( incoming, szMsg, LETO_MSGSIZE_LEN + 15, NULL, 0 );
#endif
         hb_vmLock();
         if( iDebugMode() > 0 )
            leto_writelog( NULL, -1, "INFO  server locked, notice send to %s:%d",
                                     szAddr, hb_socketAddrGetPort( pSockAddr, uiLen ) );

         hb_socketClose( incoming );
      }
      else if( incoming != HB_NO_SOCKET )
      {
         PUSERSTRU pUStru;


#if 1 && defined( SIO_KEEPALIVE_VALS )
         if( ! bSocketErr && s_iTimeOut > 0 )
         {
            DWORD            dwBuffer = sizeof( LETO_KEEPALIVE );
            LETO_KEEPALIVE * keep_alive = ( LETO_KEEPALIVE * ) hb_xgrab( dwBuffer );

            /* connection closing after: KEEPALIVE_TIME + ( KEEPALIVE_INTERVAL * ( KEEPALIVE_PROBES + 1 ) )
             * defaults: KEEPALIVE_TIME = 2hour!, KEEPALIVE_INTERVAL = 1000, KEEPALIVE_PROBES = 5 */
            ( *keep_alive ).onoff = 1;
            ( *keep_alive ).keepalivetime = ( HB_ULONG ) ( s_iTimeOut / 2 );
            ( *keep_alive ).keepaliveinterval = ( HB_ULONG ) ( s_iTimeOut / 12 );
            if( WSAIoctl( incoming, SIO_KEEPALIVE_VALS, ( LPVOID ) keep_alive, dwBuffer, NULL, 0, &dwBuffer, NULL, NULL ) != SOCKET_ERROR )
            {
               if( iDebugMode() > 10 )
                  leto_writelog( NULL, -1, "DEBUG socket set %lu ms keep-alive timeout", s_iTimeOut );
            }
            else
            {
               hb_socketSetKeepAlive( incoming, HB_TRUE );
               leto_writelog( NULL, 0, "ERROR could not set socket specific keep-alive timeout ..."  );
            }
            hb_xfree( keep_alive );
         }
         else
#else
         hb_socketSetKeepAlive( incoming, HB_TRUE );
#endif
         hb_socketSetNoDelay( incoming, HB_TRUE );
         /* set 64KB send and receive buffer */
         hb_socketSetSndBufSize( incoming, 0xFFFF );
         hb_socketSetRcvBufSize( incoming, 0xFFFF );

         /* pass the second socket to thread3() to let handle him the init sequence with client */
         if( bSocketErr )
         {
            HB_USHORT  uiMax = leto_MaxUsers();
            const char cToPipe[ 1 ] = { '!' };
            HB_USHORT  ui;

            HB_GC_LOCKX();
                        for( ui = 1; s_paSocks && hThreadPipe[ 1 ] != FS_ERROR && ui < uiMax; ui++ )
            {
               if( ! s_paSocks[ ui ] )
               {
                                    s_paSocks[ ui ] = ( HB_UINT ) incoming;
                  s_iSocksMax++;
                                    hb_fsPipeWrite( hThreadPipe[ 1 ], cToPipe, 1, 0 );
                  break;
               }
            }
                        if( ! s_paSocks || hThreadPipe[ 1 ] == FS_ERROR || ui == uiMax )
                              hb_socketClose( incoming );
            HB_GC_UNLOCKX();
            continue;
         }

         pUStru = leto_InitUS( incoming );
         if( ! pUStru )
         {
            /* tell it, else the client waits for the first answer until its timeout */
#if defined( LETO_TLS )
            if( leto_Lines() != LETO_LINE_TLS )
#endif
            {
               char szMsg[ LETO_MSGSIZE_LEN + 14 + 1 ];

               HB_PUT_LE_UINT32( szMsg, 14 );
               sprintf( szMsg + LETO_MSGSIZE_LEN, "%s", "-ERR:MAX_USERS" );
               hb_vmUnlock();
#ifdef USE_LZ4
               leto_SockSend( incoming, szMsg, LETO_MSGSIZE_LEN + 14, 0 );
#else
               leto_SockSend( incoming, szMsg, LETO_MSGSIZE_LEN + 14, NULL, 0 );
#endif
               hb_vmLock();
            }
            hb_socketClose( incoming );
            continue;
         }

         pUStru->ulBufferLen = LETO_SENDRECV_BUFFSIZE;
         pUStru->pBuffer = ( HB_BYTE * ) hb_xgrab( LETO_SENDRECV_BUFFSIZE + 1 );
         pUStru->ulSndBufLen = LETO_SENDRECV_BUFFSIZE;
         pUStru->pSendBuffer = ( HB_BYTE * ) hb_xgrab( LETO_SENDRECV_BUFFSIZE + 1 );
         pUStru->szAddr = ( HB_BYTE * ) hb_strdup( szAddr );
         pUStru->iPort = hb_socketAddrGetPort( pSockAddr, uiLen );

         pUStru->hThread = hb_threadCreate( &pUStru->hThreadID, thread2, ( void * ) pUStru );
         if( ! pUStru->hThread )
         {
            leto_writelog( NULL, 0, "ERROR thread create error !" );
            leto_SendAnswer( pUStru, "-ERR:MAX_THREADS", 16 );
            leto_CloseUS( pUStru );
         }
         else
            hb_threadDetach( pUStru->hThread );
      }
      else if( hb_socketGetError() & HB_SOCKET_ERR_TIMEOUT )
      {
         leto_writelog( NULL, -1, "ERROR socket err: %d = %s",
                      hb_socketGetError(), hb_socketErrorStr( hb_socketGetError() ) );
         break;
      }

      /* no wait here: the next connections are taken at once, a shutdown command is seen
         when the wait at the top of the loop times out */
   }

   if( szAddr )
      hb_xfree( szAddr );
   if( pSockAddr )
      hb_xfree( pSockAddr );

   if( hReserve != FS_ERROR )
      hb_fsClose( hReserve );

   leto_ExitGlobal( HB_TRUE );  /* set if not ready done */

   if( hThreadPipe[ 1 ] != FS_ERROR )  /* wake up to stop thread3() */
   {
      const char cToPipe[ 1 ] = { '@' };

      hb_fsPipeWrite( hThreadPipe[ 1 ], cToPipe, 1, 0 );
   }

   if( s_hSocketUDP != HB_NO_SOCKET )
   {
      hb_socketShutdown( s_hSocketUDP, HB_SOCKET_SHUT_RDWR  );
      hb_socketClose( s_hSocketUDP );
      s_hSocketUDP = HB_NO_SOCKET;
   }

   if( hSocketErr != HB_NO_SOCKET )
   {
      hb_socketShutdown( hSocketErr, HB_SOCKET_SHUT_RDWR );
      hb_socketClose( hSocketErr );
   }
   if( hSocketMain != HB_NO_SOCKET )
   {
      hb_socketShutdown( hSocketMain, HB_SOCKET_SHUT_RDWR );
      hb_socketClose( hSocketMain );
   }

   leto_CloseAllSocket();
   hb_idleSleep( 0.5 );  /* give possible many threads a second to finalize their quit */

   iChange = 0;
   /* Note: a thread may be waiting for WA in leto_requestArea() */
   while( leto_ActiveUser() && iChange < 2 )
   {
      if( iChange++ == 0 )
         leto_writelog( NULL, -1, "DEBUG waiting about %d s for other threads ...", 2 );
      hb_idleSleep( 1 );
   }

   /* if a thread hungs ( still have not seen ), this will force all close of all sockets closed */
   if( leto_ActiveUser() )
   {
      PHB_ITEM pDetached;
      int      iLen;

      leto_ForceCloseAllSocket();
      hb_vmTerminateThreads();
      hb_idleSleep( 1 );

      /* detached areas would prevent executable from final QUIT */
      pDetached = hb_rddDetachedList();
      iLen = ( int ) hb_arrayLen( pDetached );
      if( iLen > 0 )
      {
#if 1  /* one by one request and release */
         const char * szAlias;
         int          i;
         AREAP        pArea;
         HB_BOOL      bFine = HB_TRUE;

         if( iDebugMode() > 0 )
            leto_writelog( NULL, -1, "DEBUG %d WAs still open by other connections ...", iLen );

         for( i = iLen; i > 0; --i )
         {
            szAlias = hb_arrayGetCPtr( pDetached, i );
            pArea = hb_rddRequestArea( szAlias, NULL, HB_TRUE, 0 );
            if( pArea )
            {
               hb_rddSelectWorkAreaNumber( pArea->uiArea );
               hb_rddReleaseCurrentArea();
            }
            else
               bFine = HB_FALSE;
         }
         if( bFine )
            leto_writelog( NULL, 0, "DEBUG finally closed detached workareas " );
         else
            leto_writelog( NULL, 0, "ERROR check you taskmanager for final killing LetoDB" );
#else
         /* hb_rddCloseDetachedAreas(); is in below */
         hb_rddShutDown();
#endif
      }
      if( pDetached )
         hb_itemRelease( pDetached );
   }

   if( hThreadPipe[ 1 ] != FS_ERROR )
   {
      hb_fsClose( hThreadPipe[ 1 ] );
      hThreadPipe[ 1 ] = FS_ERROR;
   }
   if( hThreadPipe[ 0 ] != FS_ERROR )
   {
      hb_fsClose( hThreadPipe[ 0 ] );
      hThreadPipe[ 0 ] = FS_ERROR;
   }

   hb_retl( HB_TRUE );
}

