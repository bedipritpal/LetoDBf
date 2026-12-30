/*
 * LetoDBf: which kind of connection is it - plain, auth:// or tls://
 *
 * Copyright 2026 Pritpal Bedi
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

/* without HVM and without OpenSSL, see letoline.h */

#include "hbsetup.h"
#if defined( HB_OS_WIN )
   #include <winsock2.h>
   #include <ws2tcpip.h>
   #include <windows.h>
#else
   #include <errno.h>
   #include <poll.h>
   #include <time.h>
   #include <sys/types.h>
   #include <sys/socket.h>
#endif
#include <string.h>
#include "hbapi.h"
#include "letoline.h"

#define LETO_LINE_HELLO     4096  /* so far the first message of TLS is looked at */
#define LETO_LINE_GREETING  1024  /* larger than any greeting */

static HB_U64 leto_lineTicks( void )
{
#if defined( HB_OS_WIN )
   LARGE_INTEGER nFreq, nNow;

   QueryPerformanceFrequency( &nFreq );
   QueryPerformanceCounter( &nNow );
   return ( HB_U64 ) ( nNow.QuadPart / nFreq.QuadPart * 1000 +
                       nNow.QuadPart % nFreq.QuadPart * 1000 / nFreq.QuadPart );
#else
   struct timespec ts;

   clock_gettime( CLOCK_MONOTONIC, &ts );
   return ( HB_U64 ) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

/* > 0 = something to read, or the end; 0 = time is over */
static int leto_lineWait( HB_SOCKET hSocket, HB_U64 nEnd )
{
   for( ;; )
   {
      HB_U64 nNow = leto_lineTicks();
      int    iLeft = nNow < nEnd ? ( int ) ( nEnd - nNow ) : 0, iRet;
#if defined( HB_OS_WIN )
      fd_set         readfds;  /* here the number of a socket does not matter */
      struct timeval tv;

      tv.tv_sec = iLeft / 1000;
      tv.tv_usec = ( iLeft % 1000 ) * 1000;
      FD_ZERO( &readfds );
      FD_SET( hSocket, &readfds );
      iRet = select( 0, &readfds, NULL, NULL, &tv );
#else
      struct pollfd aPoll[ 1 ];

      aPoll[ 0 ].fd = hSocket;
      aPoll[ 0 ].events = POLLIN;
      aPoll[ 0 ].revents = 0;
      iRet = poll( aPoll, 1, iLeft );
      if( iRet < 0 && errno == EINTR )
         continue;
#endif
      return iRet;
   }
}

/* Bytes read, or only looked at with fPeek; 0 = time is over, -1 = no more will come */
static int leto_lineRecv( HB_SOCKET hSocket, unsigned char * pBuffer, int iLen, HB_BOOL fPeek, HB_U64 nEnd )
{
   for( ;; )
   {
      int iRet = leto_lineWait( hSocket, nEnd );

      if( iRet <= 0 )
         return iRet;
      iRet = ( int ) recv( hSocket, ( char * ) pBuffer, iLen, fPeek ? MSG_PEEK : 0 );
      if( iRet > 0 )
         return iRet;
      if( iRet == 0 )
         return -1;
#if defined( HB_OS_WIN )
      iRet = WSAGetLastError();
      if( iRet != WSAEWOULDBLOCK && iRet != WSAETIMEDOUT )
         return -1;
#else
      if( errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR )
         return -1;
#endif
   }
}

/* Looks at the next bytes until iWant are there. The wait for the rest can only be a
   pause: the socket already has something to read. */
static int leto_linePeek( HB_SOCKET hSocket, unsigned char * pBuffer, int iWant, HB_U64 nEnd )
{
   int iBefore = 0;

   for( ;; )
   {
      int iRet = leto_lineRecv( hSocket, pBuffer, iWant, HB_TRUE, nEnd );

      if( iRet <= 0 || iRet >= iWant )
         return iRet;
      if( leto_lineTicks() >= nEnd )
         return 0;
      if( iRet == iBefore )
      {
#if defined( HB_OS_WIN )
         Sleep( 1 );
#else
         struct timespec ts = { 0, 1000000 };

         nanosleep( &ts, NULL );
#endif
      }
      iBefore = iRet;
   }
}

int leto_lineKind( HB_SOCKET hSocket, int iMilliSec )
{
   HB_U64        nEnd = leto_lineTicks() + iMilliSec;
   unsigned char aHello[ LETO_LINE_HELLO ];
   int           iRet, iLen, i, iMark = ( int ) strlen( LETO_LINE_MARK );

   /* A plain request starts with its length, the lowest byte first, and the first one is
      shorter than 768 bytes. TLS starts with 22, 3 and then a length. */
   iRet = leto_linePeek( hSocket, aHello, 1, nEnd );
   if( iRet > 0 && aHello[ 0 ] == 22 )
      iRet = leto_linePeek( hSocket, aHello, 5, nEnd );
   if( iRet <= 0 )
      return iRet;
   if( aHello[ 0 ] != 22 || aHello[ 1 ] != 3 )
      return LETO_LINE_TCP;

   iLen = HB_MIN( ( aHello[ 3 ] << 8 | aHello[ 4 ] ) + 5, LETO_LINE_HELLO );
   iRet = leto_linePeek( hSocket, aHello, iLen, nEnd );
   if( iRet <= 0 )
      return iRet;
   for( i = 0; i + iMark <= iLen; i++ )
   {
      if( ! memcmp( aHello + i, LETO_LINE_MARK, iMark ) )
         return LETO_LINE_AUTH;
   }
   return LETO_LINE_TLS;
}

int leto_lineSkip( HB_SOCKET hSocket, int iMilliSec )
{
   HB_U64        nEnd = leto_lineTicks() + iMilliSec;
   unsigned char aData[ 256 ];
   unsigned long ulLen = 4, ulGot = 0;
   int           iRet = leto_linePeek( hSocket, aData, 2, nEnd );

   if( iRet <= 0 )
      return iRet;
   if( aData[ 1 ] == 3 )  /* of TLS, a greeting is shorter */
      return 1;

   /* part of the greeting is here, so the rest is under way */
   nEnd = leto_lineTicks() + HB_MAX( iMilliSec, 10000 );
   while( ulGot < 4 )
   {
      iRet = leto_lineRecv( hSocket, aData + ulGot, ( int ) ( 4 - ulGot ), HB_FALSE, nEnd );
      if( iRet <= 0 )
         return -1;
      ulGot += iRet;
   }
   ulLen = HB_GET_LE_UINT32( aData );
   if( ! ulLen || ulLen > LETO_LINE_GREETING )
      return -1;
   for( ulGot = 0; ulGot < ulLen; ulGot += iRet )
   {
      iRet = leto_lineRecv( hSocket, aData, ( int ) HB_MIN( ulLen - ulGot, sizeof( aData ) ), HB_FALSE, nEnd );
      if( iRet <= 0 || ( ! ulGot && aData[ 0 ] == '-' ) )  /* locked, or too many users */
         return -1;
   }
   /* and now the answer to the TLS hello */
   iRet = leto_linePeek( hSocket, aData, 2, leto_lineTicks() + iMilliSec );
   return iRet > 0 && aData[ 1 ] != 3 ? -1 : iRet;
}
