/*
 * Login by auth:// for LetoDBf: the program that runs the module of the application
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

/* The server starts this program for each question to the module, and it ends with
   the answer. So the module can neither harm the server nor read its memory, and
   nothing of one login is left for the next one.

      letoauth <module.hrb>      question at the standard input, see letoauthf.h

   The module can use only the functions listed below. They do not reach files,
   network or other programs. The list and the calls are those of the worker of
   OpenADS ( MIT license, (c) 2026 OpenADS contributors ), so a module works in both. */

#include "hbsetup.h"
#if defined( HB_OS_WIN )
   #if ! defined( _WIN32_WINNT ) || _WIN32_WINNT < 0x0600
      #undef _WIN32_WINNT
      #define _WIN32_WINNT 0x0600
   #endif
   #include <windows.h>
   #include <bcrypt.h>
   #include <fcntl.h>
   #include <io.h>
#else
   #include <errno.h>
   #include <fcntl.h>
   #include <unistd.h>
   #include <sys/time.h>
   #include <sys/resource.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hbapi.h"
#include "hbapierr.h"
#include "hbapigt.h"
#include "hbapiitm.h"
#include "hbinit.h"
#include "hbvm.h"
#include "letoauthf.h"

/* X( name ) for each function of Harbour that a module can use */
#define LETO_AUTHW_FUNCS( X ) \
   X( AADD ) \
   X( ABS ) \
   X( ACLONE ) \
   X( ACOPY ) \
   X( ADEL ) \
   X( AFILL ) \
   X( AINS ) \
   X( ALLTRIM ) \
   X( ARRAY ) \
   X( ASC ) \
   X( ASCAN ) \
   X( ASIZE ) \
   X( AT ) \
   X( ATAIL ) \
   X( BIN2I ) \
   X( BIN2L ) \
   X( BIN2W ) \
   X( CHR ) \
   X( CTOD ) \
   X( DATE ) \
   X( DAY ) \
   X( DESCEND ) \
   X( DOW ) \
   X( DTOC ) \
   X( DTOS ) \
   X( EMPTY ) \
   X( EXP ) \
   X( HARDCR ) \
   X( HB_ADEL ) \
   X( HB_AINS ) \
   X( HB_ANSITOOEM ) \
   X( HB_ASCAN ) \
   X( HB_ASCIIISALPHA ) \
   X( HB_ASCIIISDIGIT ) \
   X( HB_ASCIIISLOWER ) \
   X( HB_ASCIIISUPPER ) \
   X( HB_ASCIILOWER ) \
   X( HB_ASCIIUPPER ) \
   X( HB_AT ) \
   X( HB_ATI ) \
   X( HB_ATOKENS ) \
   X( HB_ATX ) \
   X( HB_BASE64DECODE ) \
   X( HB_BASE64ENCODE ) \
   X( HB_BAT ) \
   X( HB_BCHAR ) \
   X( HB_BCODE ) \
   X( HB_BLEFT ) \
   X( HB_BLEN ) \
   X( HB_BLOWFISHDECRYPT ) \
   X( HB_BLOWFISHDECRYPT_CFB ) \
   X( HB_BLOWFISHENCRYPT ) \
   X( HB_BLOWFISHENCRYPT_CFB ) \
   X( HB_BLOWFISHKEY ) \
   X( HB_BPADC ) \
   X( HB_BPADL ) \
   X( HB_BPADR ) \
   X( HB_BPEEK ) \
   X( HB_BPOKE ) \
   X( HB_BRAT ) \
   X( HB_BRIGHT ) \
   X( HB_BSTUFF ) \
   X( HB_BSUBSTR ) \
   X( HB_CTOT ) \
   X( HB_DATE ) \
   X( HB_DATETIME ) \
   X( HB_DTOT ) \
   X( HB_HASH ) \
   X( HB_HCLEAR ) \
   X( HB_HCLONE ) \
   X( HB_HCOPY ) \
   X( HB_HDEL ) \
   X( HB_HEXTONUM ) \
   X( HB_HEXTOSTR ) \
   X( HB_HFILL ) \
   X( HB_HGET ) \
   X( HB_HGETDEF ) \
   X( HB_HHASKEY ) \
   X( HB_HKEYAT ) \
   X( HB_HKEYS ) \
   X( HB_HMAC_MD5 ) \
   X( HB_HMAC_SHA256 ) \
   X( HB_HMAC_SHA384 ) \
   X( HB_HMAC_SHA512 ) \
   X( HB_HOUR ) \
   X( HB_HPOS ) \
   X( HB_HSET ) \
   X( HB_HVALUEAT ) \
   X( HB_HVALUES ) \
   X( HB_ISARRAY ) \
   X( HB_ISBLOCK ) \
   X( HB_ISDATE ) \
   X( HB_ISHASH ) \
   X( HB_ISLOGICAL ) \
   X( HB_ISNIL ) \
   X( HB_ISNUMERIC ) \
   X( HB_ISPOINTER ) \
   X( HB_ISREGEX ) \
   X( HB_ISSTRING ) \
   X( HB_ISTIMESTAMP ) \
   X( HB_JSONDECODE ) \
   X( HB_JSONENCODE ) \
   X( HB_LEFTEQ ) \
   X( HB_LEFTEQI ) \
   X( HB_MD5 ) \
   X( HB_MINUTE ) \
   X( HB_MLEVAL ) \
   X( HB_NTOC ) \
   X( HB_NTOS ) \
   X( HB_NTOT ) \
   X( HB_NUMTOHEX ) \
   X( HB_OEMTOANSI ) \
   X( HB_RASCAN ) \
   X( HB_RAT ) \
   X( HB_REGEX ) \
   X( HB_REGEXALL ) \
   X( HB_REGEXATX ) \
   X( HB_REGEXCOMP ) \
   X( HB_REGEXHAS ) \
   X( HB_REGEXLIKE ) \
   X( HB_REGEXMATCH ) \
   X( HB_REGEXSPLIT ) \
   X( HB_SEC ) \
   X( HB_SHA256 ) \
   X( HB_SHA384 ) \
   X( HB_SHA512 ) \
   X( HB_STOD ) \
   X( HB_STOT ) \
   X( HB_STRCDECODE ) \
   X( HB_STRCLEAR ) \
   X( HB_STRDECODESCAPE ) \
   X( HB_STRFORMAT ) \
   X( HB_STRISUTF8 ) \
   X( HB_STRREPLACE ) \
   X( HB_STRSHRINK ) \
   X( HB_STRTOEXP ) \
   X( HB_STRTOHEX ) \
   X( HB_STRTOTS ) \
   X( HB_STRTOUTF8 ) \
   X( HB_STRXOR ) \
   X( HB_TOKENCOUNT ) \
   X( HB_TOKENGET ) \
   X( HB_TOKENPTR ) \
   X( HB_TRANSLATE ) \
   X( HB_TSTOSTR ) \
   X( HB_TSTOUTC ) \
   X( HB_TTOC ) \
   X( HB_TTOD ) \
   X( HB_TTON ) \
   X( HB_TTOS ) \
   X( HB_UAT ) \
   X( HB_UCHAR ) \
   X( HB_UCODE ) \
   X( HB_ULEFT ) \
   X( HB_ULEN ) \
   X( HB_UPADC ) \
   X( HB_UPADL ) \
   X( HB_UPADR ) \
   X( HB_UPEEK ) \
   X( HB_UPOKE ) \
   X( HB_URIGHT ) \
   X( HB_USTUFF ) \
   X( HB_USUBSTR ) \
   X( HB_UTCOFFSET ) \
   X( HB_UTCTOTS ) \
   X( HB_UTF8ASC ) \
   X( HB_UTF8AT ) \
   X( HB_UTF8CHR ) \
   X( HB_UTF8LEFT ) \
   X( HB_UTF8LEN ) \
   X( HB_UTF8PEEK ) \
   X( HB_UTF8POKE ) \
   X( HB_UTF8RAT ) \
   X( HB_UTF8RIGHT ) \
   X( HB_UTF8STRTRAN ) \
   X( HB_UTF8STUFF ) \
   X( HB_UTF8SUBSTR ) \
   X( HB_UTF8TOSTR ) \
   X( HB_VAL ) \
   X( HB_VALTOSTR ) \
   X( HB_WEEK ) \
   X( HB_WILDMATCH ) \
   X( HB_WILDMATCHI ) \
   X( I2BIN ) \
   X( INT ) \
   X( ISALPHA ) \
   X( ISDIGIT ) \
   X( ISLOWER ) \
   X( ISUPPER ) \
   X( L2BIN ) \
   X( LEFT ) \
   X( LEN ) \
   X( LOG ) \
   X( LOWER ) \
   X( LTRIM ) \
   X( MAX ) \
   X( MEMOLINE ) \
   X( MEMOTRAN ) \
   X( MIN ) \
   X( MLCOUNT ) \
   X( MLCTOPOS ) \
   X( MLPOS ) \
   X( MONTH ) \
   X( MPOSTOLC ) \
   X( PAD ) \
   X( PADC ) \
   X( PADL ) \
   X( PADR ) \
   X( RAT ) \
   X( REPLICATE ) \
   X( RIGHT ) \
   X( ROUND ) \
   X( RTRIM ) \
   X( SOUNDEX ) \
   X( SPACE ) \
   X( SQRT ) \
   X( STR ) \
   X( STRTRAN ) \
   X( STRZERO ) \
   X( STUFF ) \
   X( SUBSTR ) \
   X( TIME ) \
   X( TRANSFORM ) \
   X( TRIM ) \
   X( UPPER ) \
   X( VAL ) \
   X( VALTYPE ) \
   X( YEAR )

#define LETO_AUTHW_EXTERN( f )  HB_FUNC_EXTERN( f );
#define LETO_AUTHW_SYMBOL( f )  { #f, { HB_FS_PUBLIC }, { HB_FUNCNAME( f ) }, NULL },

LETO_AUTHW_FUNCS( LETO_AUTHW_EXTERN )
HB_FUNC_EXTERN( HB_HRBLOAD );
HB_FUNC_EXTERN( HB_GT_NUL_DEFAULT );

/* Reverse( cText ) -> bytes in reversed order */
HB_FUNC( REVERSE )
{
   HB_SIZE      nLen = hb_parclen( 1 ), n;
   const char * pFrom = hb_parc( 1 );

   if( pFrom )
   {
      char * pTo = ( char * ) hb_xgrab( nLen + 1 );

      for( n = 0; n < nLen; n++ )
         pTo[ n ] = pFrom[ nLen - 1 - n ];
      hb_retclen_buffer( pTo, nLen );
   }
   else
      hb_errRT_BASE_SubstR( EG_ARG, 3012, NULL, HB_ERR_FUNCNAME, HB_ERR_ARGS_BASEPARAMS );
}

/* OADS_RandomBytes( nBytes ) -> 1 to 1024 random bytes of the system, NIL for a failure */
HB_FUNC( OADS_RANDOMBYTES )
{
   double        dLen = hb_parnd( 1 );
   int           iLen = dLen >= 1 && dLen <= 1024 ? ( int ) dLen : 0;
   unsigned char aBytes[ 1024 ];
   HB_BOOL       fOk = HB_FALSE;

   hb_ret();
   if( iLen && dLen == ( double ) iLen )
   {
#if defined( HB_OS_WIN )
      fOk = BCryptGenRandom( NULL, aBytes, ( ULONG ) iLen, BCRYPT_USE_SYSTEM_PREFERRED_RNG ) == 0;
#else
      int fd = open( "/dev/urandom", O_RDONLY | O_CLOEXEC );

      if( fd >= 0 )
      {
         fOk = read( fd, aBytes, iLen ) == iLen;
         close( fd );
      }
#endif
      if( fOk )
         hb_retclen( ( char * ) aBytes, iLen );
   }
}

HB_INIT_SYMBOLS_BEGIN( letoauthw__InitSymbols )
LETO_AUTHW_FUNCS( LETO_AUTHW_SYMBOL )
{ "REVERSE", { HB_FS_PUBLIC }, { HB_FUNCNAME( REVERSE ) }, NULL },
{ "OADS_RANDOMBYTES", { HB_FS_PUBLIC }, { HB_FUNCNAME( OADS_RANDOMBYTES ) }, NULL },
{ "LETO_AUTHLOAD", { HB_FS_PUBLIC }, { HB_FUNCNAME( HB_HRBLOAD ) }, NULL },
{ "HB_GT_NUL_DEFAULT", { HB_FS_PUBLIC }, { HB_FUNCNAME( HB_GT_NUL_DEFAULT ) }, NULL }
HB_INIT_SYMBOLS_END( letoauthw__InitSymbols )

#if defined( HB_PRAGMA_STARTUP )
   #pragma startup letoauthw__InitSymbols
#elif defined( HB_DATASEG_STARTUP )
   #define HB_DATASEG_BODY  HB_DATASEG_FUNC( letoauthw__InitSymbols )
   #include "hbiniseg.h"
#endif

/* the output goes only to the server, which writes it into its log if the start fails */
static int leto_authwFail( const char * szText, PHB_ITEM pError )
{
   fputs( szText, stdout );
   if( pError && HB_IS_OBJECT( pError ) )
   {
      const char * szDesc = hb_errGetDescription( pError );
      const char * szOper = hb_errGetOperation( pError );

      fprintf( stdout, ": %s %s", szDesc ? szDesc : "", szOper ? szOper : "" );
   }
   fflush( stdout );
   return 1;
}

static HB_BOOL leto_authwCall( const char * szFunc, PHB_ITEM p1, PHB_ITEM p2, PHB_ITEM p3, PHB_ITEM p4, PHB_ITEM * ppResult )
{
   PHB_ITEM pName = hb_itemPutC( NULL, szFunc );
   HB_BOOL  fOk;

   *ppResult = NULL;
   if( p4 )
      fOk = hb_vmTryEval( ppResult, pName, 4, p1, p2, p3, p4 );
   else if( p3 )
      fOk = hb_vmTryEval( ppResult, pName, 3, p1, p2, p3 );
   else
      fOk = hb_vmTryEval( ppResult, pName, 1, p1 );
   hb_itemRelease( pName );
   return fOk;
}

static HB_BOOL leto_authwHas( const char * szFunc )
{
   PHB_DYNS pDyns = hb_dynsymFindName( szFunc );

   return pDyns && hb_dynsymIsFunction( pDyns );
}

#if defined( HB_OS_WIN )
/* the HVM asks for the main() of Harbour by these names, here is an own one */
extern void hb_forceLinkMainStd( void );
extern void hb_forceLinkMainWin( void );
void hb_forceLinkMainStd( void ) {}
void hb_forceLinkMainWin( void ) {}
   #if defined( __MINGW32__ )
int _dowildcard = 0;  /* else the runtime takes it, and main(), from Harbour's library */
   #endif
#endif

int main( int argc, char * argv[] )
{
   static char     s_aIn[ LETO_AUTHW_IN_MAX + 1 ];
   static const char s_aSig[ 4 ] = { ( char ) 192, 'H', 'R', 'B' };
   unsigned char * pModule;
   unsigned long   ulModule;
   char            szError[ 256 ];
   size_t          nIn, nPos, nLen;
   PHB_ITEM        pItem, pResult, aArg[ 4 ] = { NULL, NULL, NULL, NULL };
   int             i;

#if defined( HB_OS_WIN )
   /* no window which waits for somebody to press a key */
   SetErrorMode( SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX );
   _setmode( _fileno( stdin ), _O_BINARY );
   _setmode( _fileno( stdout ), _O_BINARY );
   /* memory and CPU time are limited by the server */
#else
   struct rlimit rMemory = { 256 * 1024 * 1024, 256 * 1024 * 1024 };
   struct rlimit rCPU = { 1, 1 };
   struct rlimit rCore = { 0, 0 };

   for( i = 3; i < 1024; i++ )
      close( i );
   if( setrlimit( RLIMIT_AS, &rMemory ) || setrlimit( RLIMIT_CPU, &rCPU ) || setrlimit( RLIMIT_CORE, &rCore ) )
      return leto_authwFail( "limits cannot be set", NULL );
#endif

   if( argc != 2 )
   {
      puts( "This program is started by the LetoDBf server, see Auth_Module in letodb.ini." );
      return 1;
   }
   pModule = leto_authModule( argv[ 1 ], &ulModule, szError, sizeof( szError ) );
   if( ! pModule )
      return leto_authwFail( szError, NULL );
   if( ulModule < sizeof( s_aSig ) || memcmp( pModule, s_aSig, sizeof( s_aSig ) ) )
      return leto_authwFail( "is not a .hrb file", NULL );

   nIn = fread( s_aIn, 1, sizeof( s_aIn ), stdin );
   if( ! nIn || nIn > LETO_AUTHW_IN_MAX )
      return leto_authwFail( "question without valid length", NULL );

   hb_gtSetDefault( "NUL" );
   hb_vmInit( HB_FALSE );
   pItem = hb_itemPutCL( NULL, ( const char * ) pModule, ulModule );
   if( ! leto_authwCall( "LETO_AUTHLOAD", pItem, NULL, NULL, NULL, &pResult ) || ! pResult || ! HB_IS_POINTER( pResult ) )
      return leto_authwFail( "module does not load", pResult );
   if( ! leto_authwHas( "OADS_AUTH_SERVER_V2" ) || ! leto_authwHas( "OADS_AUTH_VERIFY_V2" ) )
      return leto_authwFail( "module needs the functions OADS_AUTH_SERVER_V2() and OADS_AUTH_VERIFY_V2()", NULL );

   if( nIn == 1 && s_aIn[ 0 ] == LETO_AUTHW_PROBE )
   {
      fputs( LETO_AUTHW_READY, stdout );
      return fflush( stdout ) ? 1 : 0;
   }
   if( nIn < 41 || ( s_aIn[ 0 ] != LETO_AUTHW_SERVER && s_aIn[ 0 ] != LETO_AUTHW_VERIFY ) )
      return leto_authwFail( "unknown question", NULL );

   aArg[ 0 ] = hb_itemPutCL( NULL, s_aIn + 1, 32 );
   nPos = 33;
   /* the fourth only if there is one: a module sees the difference by HB_ISSTRING() */
   for( i = 1; i < 3 || ( i == 3 && nPos < nIn ); i++ )
   {
      if( nPos + 4 > nIn || ( nLen = HB_GET_LE_UINT32( s_aIn + nPos ) ) > nIn - nPos - 4 )
         return leto_authwFail( "question is not complete", NULL );
      aArg[ i ] = hb_itemPutCL( NULL, s_aIn + nPos + 4, nLen );
      nPos += 4 + nLen;
   }
   if( nPos != nIn )
      return leto_authwFail( "question is too long", NULL );

   if( ! leto_authwCall( s_aIn[ 0 ] == LETO_AUTHW_SERVER ? "OADS_AUTH_SERVER_V2" : "OADS_AUTH_VERIFY_V2",
                         aArg[ 0 ], aArg[ 1 ], aArg[ 2 ], aArg[ 3 ], &pResult ) )
      return leto_authwFail( "module stopped with an error", pResult );
   if( ! pResult || ! HB_IS_STRING( pResult ) || hb_itemGetCLen( pResult ) > LETO_AUTHW_OUT_MAX )
      return leto_authwFail( "module returned no text, or a too long one", NULL );

   nLen = ( size_t ) hb_itemGetCLen( pResult );
   if( fwrite( hb_itemGetCPtr( pResult ), 1, nLen, stdout ) != nLen || fflush( stdout ) )
      return 1;
   /* no cleanup: all memory of this program is gone in a moment */
   return 0;
}
