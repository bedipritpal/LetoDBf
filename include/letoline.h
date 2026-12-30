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

#ifndef LETO_LINE_H_
#define LETO_LINE_H_

/* One port of the server takes plain, auth:// and tls:// connections. How they are
   told apart:

   - The server greets each new connection in plain at once, so a plain client works
     as ever, without a delay.
   - The client of an encrypted connection starts with TLS at once too. It throws that
     greeting away, reads nothing out of it, and never goes on in plain.
   - The server looks at the first bytes of the client, without taking them: TLS or not.
     The client of auth:// puts LETO_LINE_MARK into its first message, that of tls://
     does not. The mark is no secret and no proof, the login follows. */

#include "hbsocket.h"

#define LETO_LINE_TCP   1
#define LETO_LINE_AUTH  2
#define LETO_LINE_TLS   4

#define LETO_LINE_WAIT  5000              /* ms the server waits for the first word */

#define LETO_LINE_MARK  "LetoDBf auth"    /* sent as name of the protocol ( ALPN ) */

/* Server: LETO_LINE_* of the next bytes, which stay in the socket. Without a word in
   iMilliSec it is 0, and -1 if the other side is gone. */
extern int leto_lineKind( HB_SOCKET hSocket, int iMilliSec );

/* Client, before it reads the first answer to its TLS hello: takes a plain greeting
   away. 1 = TLS follows, 0 = nothing came in iMilliSec, -1 = the server ended it or
   sent a refusal. */
extern int leto_lineSkip( HB_SOCKET hSocket, int iMilliSec );

#endif  /* LETO_LINE_H_ */
