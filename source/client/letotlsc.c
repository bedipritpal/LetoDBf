/*
 * LetoDBf: tls:// for applications which ask for it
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

/* This file is linked only by an application which calls LETOF_TlsCA(), and only then
   OpenSSL is needed: the rest of the library comes here through leto_pTlsApi.
   A library built with TLS as default ( without LETO_TLS_OPTIONAL ) needs it anyway.

   LETOF_TlsCA( [ cFile ] ) -> lDone
         File ( PEM ) with the certificates to trust: the one which signed that of the
         server, or that of the server itself if nobody else signed it. Without cFile
         those of the system. It is for all tls:// connections of the program that are
         opened from now on. */

#include "rddleto.h"
#include "letocl.h"
#include "letotls.h"
#include "letoscram.h"

#if defined( LETO_TLS ) && ! defined( __LETO_C_API__ )

#if defined( LETO_TLS_OPTIONAL )
static const LETOTLSAPI s_tlsApi = { leto_tlsConnect, leto_tlsRead, leto_tlsWrite, leto_tlsPending, leto_tlsClose,
                                     leto_scramNonce, leto_scramClient, leto_scramEqual };
#endif

HB_FUNC( LETOF_TLSCA )
{
#if defined( LETO_TLS_OPTIONAL )
   leto_pTlsApi = &s_tlsApi;
#endif
   hb_retl( leto_tlsSetClientCA( hb_parcx( 1 ) ) );
}

#endif
