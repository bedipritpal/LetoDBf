/*
 * Login by auth:// for LetoDBf: read the module, only if it is protected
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

/* Used by the server and by the worker program. Who can change the module could
   let anyone in, who can read it knows the rule. So only the account that runs
   the server may have access, in Windows also SYSTEM and the Administrators.
   The rules are those of OpenADS ( MIT license, (c) 2026 OpenADS contributors ). */

#include "hbsetup.h"
#if defined( HB_OS_WIN )
   #if ! defined( _WIN32_WINNT ) || _WIN32_WINNT < 0x0600
      #undef _WIN32_WINNT
      #define _WIN32_WINNT 0x0600
   #endif
   #include <windows.h>
   #include <aclapi.h>
#else
   #include <errno.h>
   #include <fcntl.h>
   #include <unistd.h>
   #include <sys/types.h>
   #include <sys/stat.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "letoauthf.h"

#if defined( HB_OS_WIN )

static BOOL leto_authOwnSid( PSID pSid, TOKEN_USER * pUser )
{
   return EqualSid( pSid, pUser->User.Sid ) || IsWellKnownSid( pSid, WinLocalSystemSid ) ||
          IsWellKnownSid( pSid, WinBuiltinAdministratorsSid );
}

unsigned char * leto_authModule( const char * szFile, unsigned long * pulLen, char * szError, int iErrLen )
{
   HANDLE                     hFile, hToken = NULL;
   BY_HANDLE_FILE_INFORMATION fi;
   PSECURITY_DESCRIPTOR       pSD = NULL;
   PACL                       pAcl = NULL;
   TOKEN_USER *               pUser = NULL;
   unsigned char *            pData = NULL;
   DWORD                      dw = 0, i;

   *pulLen = 0;
   *szError = '\0';
   hFile = CreateFileA( szFile, GENERIC_READ | READ_CONTROL, FILE_SHARE_READ, NULL,
                        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   if( hFile == INVALID_HANDLE_VALUE )
   {
      snprintf( szError, iErrLen, "cannot be opened (Windows error %lu)", GetLastError() );
      return NULL;
   }

   if( ! GetFileInformationByHandle( hFile, &fi ) ||
       ( fi.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) )
      snprintf( szError, iErrLen, "is not a regular file" );
   else if( fi.nFileSizeHigh || ! fi.nFileSizeLow || fi.nFileSizeLow > LETO_AUTH_MODULE_MAX )
      snprintf( szError, iErrLen, "is empty or larger than 1 MB" );
   else if( GetSecurityInfo( hFile, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
                             &pAcl, NULL, &pSD ) != ERROR_SUCCESS || ! pAcl )
      snprintf( szError, iErrLen, "has no readable list of permissions" );
   else if( ! OpenProcessToken( GetCurrentProcess(), TOKEN_QUERY, &hToken ) )
      snprintf( szError, iErrLen, "own account not readable (Windows error %lu)", GetLastError() );
   else
   {
      GetTokenInformation( hToken, TokenUser, NULL, 0, &dw );
      pUser = ( TOKEN_USER * ) malloc( dw + 1 );
      if( ! pUser || ! GetTokenInformation( hToken, TokenUser, pUser, dw, &dw ) )
         snprintf( szError, iErrLen, "own account not readable (Windows error %lu)", GetLastError() );
   }

   for( i = 0; ! *szError && i < pAcl->AceCount; i++ )
   {
      ACE_HEADER * pAce = NULL;

      if( ! GetAce( pAcl, i, ( LPVOID * ) &pAce ) ||
          ( pAce->AceType != ACCESS_ALLOWED_ACE_TYPE && pAce->AceType != ACCESS_DENIED_ACE_TYPE ) )
         snprintf( szError, iErrLen, "has permissions of an unknown kind" );
      else if( pAce->AceType == ACCESS_ALLOWED_ACE_TYPE &&
               ! leto_authOwnSid( ( PSID ) &( ( ACCESS_ALLOWED_ACE * ) pAce )->SidStart, pUser ) )
      {
         char  szName[ 128 ], szDomain[ 128 ];
         DWORD dwName = sizeof( szName ), dwDomain = sizeof( szDomain );
         SID_NAME_USE use;

         if( ! LookupAccountSidA( NULL, ( PSID ) &( ( ACCESS_ALLOWED_ACE * ) pAce )->SidStart,
                                  szName, &dwName, szDomain, &dwDomain, &use ) )
            strcpy( szName, "?" );
         snprintf( szError, iErrLen, "is not protected, '%s' has access to it", szName );
      }
   }

   if( ! *szError )
   {
      pData = ( unsigned char * ) malloc( fi.nFileSizeLow );
      if( ! pData || ! ReadFile( hFile, pData, fi.nFileSizeLow, &dw, NULL ) || dw != fi.nFileSizeLow )
      {
         snprintf( szError, iErrLen, "cannot be read (Windows error %lu)", GetLastError() );
         free( pData );
         pData = NULL;
      }
      else
         *pulLen = dw;
   }

   free( pUser );
   if( hToken )
      CloseHandle( hToken );
   if( pSD )
      LocalFree( pSD );
   CloseHandle( hFile );

   return pData;
}

#else

unsigned char * leto_authModule( const char * szFile, unsigned long * pulLen, char * szError, int iErrLen )
{
   unsigned char * pData = NULL;
   struct stat     st;
   int             fd = open( szFile, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK );

   *pulLen = 0;
   *szError = '\0';
   if( fd < 0 )
   {
      snprintf( szError, iErrLen, "cannot be opened (%s)", strerror( errno ) );
      return NULL;
   }
   if( fstat( fd, &st ) != 0 || ! S_ISREG( st.st_mode ) )
      snprintf( szError, iErrLen, "is not a regular file" );
   else if( st.st_size <= 0 || st.st_size > LETO_AUTH_MODULE_MAX )
      snprintf( szError, iErrLen, "is empty or larger than 1 MB" );
   else if( st.st_uid != geteuid() || ( st.st_mode & ( S_IRWXG | S_IRWXO ) ) )
      snprintf( szError, iErrLen, "is not protected, it must belong to the user of the server, with mode 600" );
   else
   {
      size_t nRead = 0;

      pData = ( unsigned char * ) malloc( st.st_size );
      while( pData && nRead < ( size_t ) st.st_size )
      {
         ssize_t n = read( fd, pData + nRead, st.st_size - nRead );

         if( n > 0 )
            nRead += n;
         else if( n == 0 || errno != EINTR )
            break;
      }
      if( ! pData || nRead != ( size_t ) st.st_size )
      {
         snprintf( szError, iErrLen, "cannot be read" );
         free( pData );
         pData = NULL;
      }
      else
         *pulLen = ( unsigned long ) nRead;
   }
   close( fd );

   return pData;
}

#endif
