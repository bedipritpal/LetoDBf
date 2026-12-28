/*
 * Login by auth:// for LetoDBf, declarations for client and server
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

#ifndef LETO_AUTH_H_
#define LETO_AUTH_H_

/* auth:// in short:
   - The line is encrypted by TLS 1.3. The server makes its certificate itself
     when it starts, nobody has to install one. So the certificate does not tell
     who the server is: that is the job of the proofs.
   - The application and a module ( .hrb ) at the server prove to each other that
     they know the same rule. Both proofs are made for this one encrypted line.
   - The first connection logs in. Further connections of the program ( threads )
     join that login with a secret that both sides derive from the first line.

   The proofs are the same as for auth:// of OpenADS, so the same module works. */

#if defined( LETO_AUTH )

#if ! defined( USE_LZ4 )
   #error LETO_AUTH requires the LZ4 transport
#endif

#include "hbsocket.h"

#define LETO_AUTH_BIND        32     /* bytes: value that is the same at both ends of a line */
#define LETO_AUTH_NONCE       32
#define LETO_AUTH_FIRM_MAX    256
#define LETO_AUTH_PATH_MAX    4096
#define LETO_AUTH_PROOF_MAX   4096
#define LETO_AUTH_SID         16
#define LETO_AUTH_KEY         32
#define LETO_AUTH_MAC         32
#define LETO_AUTH_TAG         16     /* added to each message at the second socket */
#define LETO_AUTH_USER_MAX    256
#define LETO_AUTH_MSG_MAX     ( 4 + LETO_AUTH_FIRM_MAX + 4 + LETO_AUTH_PATH_MAX )

#define LETO_AUTH_TRANSCRIPT  "OpenADS-mutual-v2"

#define LETO_AUTH_T_HANDSHAKE 10000  /* ms for the encrypted line */
#define LETO_AUTH_T_LOGIN     30000  /* ms between begin and complete */

/* messages of the login: type, 4 bytes length, data. They come before the
   greeting of the server, after it all is as without auth:// */
#define LETO_AUTH_BEGIN       'B'    /* client: 4 bytes length + firm, 4 bytes length + path */
#define LETO_AUTH_BEGUN       'b'    /* server: nonce, proof of the server */
#define LETO_AUTH_COMPLETE    'C'    /* client: proof of the client */
#define LETO_AUTH_JOIN        'J'    /* client: number of the login, proof of the secret */
#define LETO_AUTH_JOINED      'j'    /* server: proof of the secret */
#define LETO_AUTH_ADMIN       'S'    /* 'letodb stop' and 'letodb reload' at the server */
#define LETO_AUTH_OK          'k'    /* server: the greeting follows */
#define LETO_AUTH_NO          'x'    /* server: refused, with a text */

typedef struct _LETOAUTH LETOAUTH;   /* one encrypted line */

/* the login which further connections join */
typedef struct
{
   unsigned char sid[ LETO_AUTH_SID ];
   unsigned char key[ LETO_AUTH_KEY ];
} LETOAUTHSESSION;

/* source/common/letoauth.c. All return 0 / NULL for a failure. After the first
   failure a line is unusable. None of them needs the HVM. */
extern LETOAUTH * leto_authNew( HB_SOCKET hSocket, void * ctx, int iTimeOut );  /* ctx: SSL_CTX of the server, NULL = client */
extern void leto_authFree( LETOAUTH * pAuth );                                  /* does not close the socket */
extern long leto_authRead( LETOAUTH * pAuth, void * pBuffer, unsigned long ulLen );
extern long leto_authWrite( LETOAUTH * pAuth, const void * pBuffer, unsigned long ulLen );
extern int  leto_authPending( LETOAUTH * pAuth );
extern void leto_authDeadline( LETOAUTH * pAuth, int iMilliSec );               /* for all what follows, 0 = none */
extern HB_SOCKET leto_authSocket( LETOAUTH * pAuth );
extern const unsigned char * leto_authBinding( LETOAUTH * pAuth );
extern int  leto_authSession( LETOAUTH * pAuth, LETOAUTHSESSION * pSession );
extern int  leto_authMac( const unsigned char * pKey, const char * szLabel, const unsigned char * pBinding, unsigned char * pMac );
extern int  leto_authSame( const void * p1, const void * p2, unsigned long ulLen );
extern void leto_authWipe( void * p, unsigned long ulLen );
extern int  leto_authRandom( unsigned char * p, int iLen );
extern int  leto_authMsgSend( LETOAUTH * pAuth, char cType, const void * pData, unsigned long ulLen );
extern long leto_authMsgRecv( LETOAUTH * pAuth, char * pcType, char * pBuffer, unsigned long ulMax );  /* -1 = failure */

/* second socket: no TLS, but each message is sealed with keys of the main line */
extern int  leto_authHello( LETOAUTH * pAuth, int iServerPort, int iAnswer, unsigned char * pTag );
extern int  leto_authHelloOnce( LETOAUTH * pAuth );
extern unsigned long leto_authSealSend( LETOAUTH * pAuth, HB_SOCKET hSocket, const char * pData, unsigned long ulLen );
extern long leto_authOpen( LETOAUTH * pAuth, char * pData, unsigned long ulLen );  /* length without tag, -1 = failure */

/* The client reaches the above only through this table. It is set by the first
   LETOF_BeginMutual(): an application without that call needs no OpenSSL. */
typedef struct _LETOAUTHLOGIN LETOAUTHLOGIN;
typedef struct
{
   long ( * read )( LETOAUTH *, void *, unsigned long );
   long ( * write )( LETOAUTH *, const void *, unsigned long );
   int ( * pending )( LETOAUTH * );
   void ( * deadline )( LETOAUTH *, int );
   HB_SOCKET ( * socket )( LETOAUTH * );
   void ( * close )( LETOAUTH * );
   LETOAUTH * ( * join )( LETOAUTHLOGIN *, HB_SOCKET, int );
   LETOAUTHLOGIN * ( * addref )( LETOAUTHLOGIN * );
   void ( * release )( LETOAUTHLOGIN * );
   int ( * hello )( LETOAUTH *, int, int, unsigned char * );
   int ( * same )( const void *, const void *, unsigned long );
   unsigned long ( * sealsend )( LETOAUTH *, HB_SOCKET, const char *, unsigned long );
   long ( * open )( LETOAUTH *, char *, unsigned long );
} LETOAUTHAPI;
extern const LETOAUTHAPI * leto_pAuthApi;

#if defined( LETO_AUTH_SERVER )
/* source/server/letoauths.c */
extern HB_BOOL leto_authEnabled( void );
extern LETOAUTH * leto_authServe( HB_SOCKET hSocket, const char * szAddr, char * szUser, HB_BOOL * pfAdmin,
                                  LETOAUTHLOGIN ** ppLogin, char * szLog, int iLogLen );
extern void leto_authLeave( LETOAUTHLOGIN * pLogin );
extern LETOAUTH * leto_authAdmin( HB_SOCKET hSocket );
#endif

#endif  /* LETO_AUTH */
#endif  /* LETO_AUTH_H_ */
