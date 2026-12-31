/*
 * Login by auth:// for LetoDBf: read the module, and what server and worker agreed on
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

#ifndef LETO_AUTHF_H_
#define LETO_AUTHF_H_

#define LETO_AUTH_MODULE_MAX  ( 1024 * 1024 )

/* request to the worker at its standard input: one byte, then 32 bytes nonce, then
   two texts each with its length in 4 bytes, and if Auth_Data has a file for this
   login its content as a third one. The answer is at its standard output. */
#define LETO_AUTHW_PROBE      'P'    /* only this byte: load the module, answer is LETO_AUTHW_READY */
#define LETO_AUTHW_SERVER     'B'    /* transcript, path -> proof of the server */
#define LETO_AUTHW_VERIFY     'M'    /* transcript, proof of the client -> user and password */
#define LETO_AUTHW_READY      "READY2"
#define LETO_AUTHW_IN_MAX     16384
#define LETO_AUTHW_DATA_MAX   4096   /* content of a file of Auth_Data */
#define LETO_AUTHW_OUT_MAX    4363   /* 7 + 2 + 256 + 2 + 4096 */

/* the content, to be given back with free(); NULL if it is not protected, or not readable */
extern unsigned char * leto_authModule( const char * szFile, unsigned long * pulLen, char * szError, int iErrLen );

#endif
