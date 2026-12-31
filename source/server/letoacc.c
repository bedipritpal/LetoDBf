/*
 * Leto db server functions
 *
 * Copyright 2009 Alexander S. Kresin <alex / at / belacy.belgorod.su>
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
#include "letoscram.h"
#if defined( LETO_TLS ) && defined( HB_OS_UNIX )
#include <sys/stat.h>
#elif defined( LETO_TLS ) && defined( HB_OS_WIN )
#include <windows.h>
#endif

#define ACC_REALLOC  20

static const char * szOk = "++++";
static const char * szErr2 = "-002";
static const char * szErr3 = "-003";
static const char * szErr4 = "-004";
static const char * szErrAcc = "-ACC";

static PACCSTRU  s_acc = NULL;
static HB_USHORT s_uiAccAlloc = 0;          // Number of allocated account structures
static HB_USHORT s_uiAccCurr = 0;           // Current number of accounts
static HB_BOOL   s_fAccUpdated = HB_FALSE;
#if defined( LETO_TLS )
static HB_BOOL   s_fLegacyAccounts = HB_FALSE;
static HB_BOOL   s_fMigrationFailed = HB_FALSE;
static char      s_fakeVerifier[ LETO_SCRAM_VERIFIER_SIZE ];
#define LETO_SCRAM_FILE_HEADER "LETO-SCRAM-1\n"
#endif
static char *    s_pAccPath = NULL;

static HB_BOOL   s_fLockConnect = HB_FALSE;

#if defined( HB_SPINLOCK_INIT ) && ! defined( HB_HELGRIND_FRIENDLY )
   static HB_SPINLOCK_T s_accMtx = HB_SPINLOCK_INIT;
   #define HB_GC_LOCKA()    HB_SPINLOCK_ACQUIRE( &s_accMtx )
   #define HB_GC_UNLOCKA()  HB_SPINLOCK_RELEASE( &s_accMtx )
#else
   static HB_CRITICAL_NEW( s_accMtx );
   #define HB_GC_LOCKA()    hb_threadEnterCriticalSection( &s_accMtx )
   #define HB_GC_UNLOCKA()  hb_threadLeaveCriticalSection( &s_accMtx )
#endif

extern int iDebugMode( void );
extern int leto_GetParam( char * szData, ... );
extern void leto_SendAnswer( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen );
extern void leto_SendAnswer2( PUSERSTRU pUStru, const char * szData, HB_ULONG ulLen, HB_BOOL bAllFine, int iError );
extern HB_BOOL leto_ServerLock( PUSERSTRU pUStru, HB_BOOL bLock, int iSecs, int iDelay );
extern HB_BOOL leto_CheckPass( int iType );
extern void leto_wUsLog( PUSERSTRU pUStru, int n, const char* s, ... );
extern HB_BOOL leto_ActionSwitch( PUSERSTRU pUStru, HB_BOOL bLock );
extern void leto_ActionReplay( PUSERSTRU pUStru, const char * szFile, const char * szActions, HB_MAXUINT nUp, HB_MAXUINT nTo, int iExclude, char * pResult );
extern void leto_ActionRequest( PUSERSTRU pUStru, HB_FOFFSET fOffSet, HB_BOOL bSwitch );
extern void leto_ActionAuditRequest( PUSERSTRU pUStru, HB_BOOL bActivate );

/* 0 = query, > 0 = lock, < 0 = unlock */
HB_BOOL leto_ConnectIsLock( int iLock )
{
   if( iLock != 0 )
      s_fLockConnect = iLock > 0 ? HB_TRUE : HB_FALSE;
   return s_fLockConnect;
}

char * leto_memoread( const char * szFilename, HB_ULONG * pulLen )
{
   HB_FHANDLE fhnd;
   char *     pBuffer = NULL;

   fhnd = hb_fsOpen( szFilename, FO_READ | FO_SHARED );
   if( fhnd != FS_ERROR )
   {
      *pulLen = hb_fsSeek( fhnd, 0, FS_END );
      pBuffer = ( char * ) hb_xgrab( *pulLen + 1 );

      hb_fsSeek( fhnd, 0, FS_SET );
      if( hb_fsReadLarge( fhnd, pBuffer, *pulLen ) != *pulLen )
      {
         hb_xfree( pBuffer );
         *pulLen = 0;
         pBuffer = NULL;
      }
      else
      {
         if( *pulLen && pBuffer[ *pulLen - 1 ] == 26 )
            *pulLen -= 1;
         pBuffer[ *pulLen ] = '\0';
      }
      hb_fsClose( fhnd );
   }
   else
      *pulLen = 0;

   return pBuffer;
}

HB_BOOL leto_memowrite( const char * szFilename, const char * pBuffer, HB_ULONG ulLen )
{
   HB_FHANDLE fhnd;
   HB_BOOL    bRetVal = HB_FALSE;

   if( ulLen && ( fhnd = hb_fsCreate( szFilename, FC_NORMAL ) ) != FS_ERROR )
   {
      bRetVal = ( hb_fsWriteLarge( fhnd, pBuffer, ulLen ) == ulLen );
      if( bRetVal )
      {
         char cStrgZ[ 1 ];

         cStrgZ[ 0 ] = 26;
         bRetVal = ( hb_fsWriteLarge( fhnd, cStrgZ, 1 ) == 1 );
      }
      hb_fsClose( fhnd );
   }

   return bRetVal;
}

HB_BOOL leto_fileread( const char * szFilename, char * pBuffer, const HB_ULONG ulStart, HB_ULONG * pulLen )
{
#if defined( __HARBOUR30__ )
   HB_FHANDLE fhnd;
#else
   PHB_FILE   pFile;
#endif
   HB_BOOL    bRes = HB_FALSE;
   HB_ULONG   ulLen = *pulLen;

   pBuffer[ 0 ] = '\0';
   *pulLen = 0;

   if( ! ulLen )
      return HB_TRUE;

#if defined( __HARBOUR30__ )
   fhnd = hb_fsOpen( szFilename, FO_READ | FO_SHARED );
   if( fhnd != FS_ERROR )
   {
      if( ( HB_ULONG ) hb_fsSeekLarge( fhnd, ulStart, FS_SET ) == ulStart )
      {
         *pulLen = hb_fsReadLarge( fhnd, ( void * ) pBuffer, ulLen );
         pBuffer[ *pulLen ] = '\0';
         bRes = HB_TRUE;
      }
      hb_fsClose( fhnd );
   }
#else
   if( ( pFile = hb_fileExtOpen( szFilename, NULL, FO_READ | FO_SHARED, NULL, NULL ) ) != NULL )
   {
      if( ( HB_ULONG ) hb_fileSeek( pFile, ulStart, FS_SET ) == ulStart )
      {
         *pulLen = hb_fileRead( pFile, ( void * ) pBuffer, ulLen, -1 );
         pBuffer[ *pulLen ] = '\0';
         bRes = HB_TRUE;
      }
      hb_fileClose( pFile );
   }
#endif

   return bRes;
}

HB_BOOL leto_filewrite( const char * szFilename, const char * pBuffer, const HB_ULONG ulStart, HB_ULONG ulLen, HB_BOOL bTrunc )
{
   HB_BOOL bRetVal = HB_FALSE;

#if defined( __HARBOUR30__ )
   HB_FHANDLE fhnd;
   HB_USHORT  uiFlags = FO_CREAT | FO_WRITE;

   if( bTrunc )
      uiFlags |= FO_TRUNC;

   if( ( fhnd = hb_fsOpen( szFilename, uiFlags ) ) != FS_ERROR )
   {
      if( ( HB_ULONG ) hb_fsSeekLarge( fhnd, ulStart, FS_SET ) == ulStart )
         bRetVal = ( hb_fsWriteLarge( fhnd, pBuffer, ulLen ) == ulLen );
      hb_fsClose( fhnd );
   }
#else
   PHB_FILE pFile;
   HB_FATTR nMode = FO_READWRITE | FO_DENYNONE | FXO_SHARELOCK;

   if( bTrunc )
      nMode |= FXO_TRUNCATE;
   else
      nMode |= FXO_APPEND;

   if( ( pFile = hb_fileExtOpen( szFilename, NULL, nMode, NULL, NULL ) ) != NULL )
   {
      HB_SIZE nLen = hb_fileWriteAt( pFile, pBuffer, ulLen, ( HB_FOFFSET ) ulStart );

      if( nLen != ( HB_SIZE ) FS_ERROR && nLen == ulLen )
         bRetVal = HB_TRUE;
      hb_fileClose( pFile );
   }
#endif

   return bRetVal;
}

HB_BOOL leto_filesize( const char * szFilename, HB_ULONG * pulLen )
{
   HB_BOOL bRes = HB_FALSE;

#if defined( __HARBOUR30__ )
   HB_FHANDLE fhnd;

   if( szFilename )
      fhnd = hb_fsOpen( szFilename, FO_READ | FO_SHARED );
   else
      fhnd = FS_ERROR;
   if( fhnd != FS_ERROR )
   {
      *pulLen = ( HB_ULONG ) hb_fsSeekLarge( fhnd, 0L, FS_END );
      bRes = HB_TRUE;
      hb_fsClose( fhnd );
   }
#else
   PHB_FILE pFile;

   if( szFilename && ( pFile = hb_fileExtOpen( szFilename, NULL, FO_READ | FO_SHARED, NULL, NULL ) ) != NULL )
   {
      *pulLen = ( HB_ULONG ) hb_fileSeek( pFile, 0L, FS_END );
      bRes = HB_TRUE;
      hb_fileClose( pFile );
   }
   else if( szFilename )  /* perhaps excl. opened ? -- try with directory info */
   {
      PHB_ITEM pDir = hb_fileDirectory( szFilename, "" );

      if( HB_IS_ARRAY( pDir ) && hb_arrayLen( pDir ) > 0 )
      {
         PHB_ITEM pEntry = hb_itemNew( NULL );

         if( hb_arrayGet( pDir, 1, pEntry ) )
         {
            if( hb_arrayLen( pDir ) >= 4 )
            {
               *pulLen = hb_arrayGetNL( pEntry, 2 );
               bRes = HB_TRUE;
            }
         }
         hb_itemRelease( pEntry );
      }
      if( pDir )
         hb_itemRelease( pDir );
   }
#endif
   if( ! bRes )
      *pulLen = 0L;
   return bRes;
}

#if defined( LETO_TLS )
/* Convert a legacy encrypted password once, while loading the old file.
 * The old file is left untouched until an account save is requested.
 */
static HB_BOOL leto_acc_upgradePassword( PACCSTRU account )
{
   HB_ULONG len = 0;
   char verifier[ LETO_SCRAM_VERIFIER_SIZE ];
   char * password;
   HB_BOOL ok;
   if( ! account->uiPasslen )
      return HB_TRUE;
   password = ( char * ) hb_xgrab( account->uiPasslen / 2 + 1 );
   leto_hexchar2byte( account->szPass, account->uiPasslen, password );
   leto_cryptReset( HB_TRUE );
   leto_decrypt( password, account->uiPasslen / 2, password, &len, __RANDOM_STRING__, HB_TRUE );
   leto_cryptReset( HB_TRUE );
   ok = len > 0 && len <= account->uiPasslen / 2 &&
        leto_scramCreate( password, verifier );
   memset( password, 0, account->uiPasslen / 2 + 1 );
   hb_xfree( password );
   if( ok )
   {
      hb_xfree( account->szPass );
      account->szPass = hb_strdup( verifier );
      account->uiPasslen = ( HB_USHORT ) strlen( verifier );
   }
   memset( verifier, 0, sizeof( verifier ) );
   return ok;
}
#endif

/* called only once by starting master thread over leto_acc_setPath() */
static void leto_acc_read( const char * szFilename )
{
   HB_ULONG ulLen;
   char *   pBuffer = NULL;

   leto_filesize( szFilename, &ulLen );
   if( ulLen )
   {
      pBuffer = ( char * ) hb_xgrab( ulLen + 1 );
      leto_fileread( szFilename, pBuffer, 0, &ulLen );
      if( ulLen )
         pBuffer[ ulLen ] = '\0';
   }

   if( ulLen )
   {
      const char * ptr, * ptrEnd;
      HB_USHORT    uiUsers = 0;

#if defined( LETO_TLS )
      if( ulLen >= sizeof( LETO_SCRAM_FILE_HEADER ) - 1 &&
          ! memcmp( pBuffer, LETO_SCRAM_FILE_HEADER, sizeof( LETO_SCRAM_FILE_HEADER ) - 1 ) )
      {
         ulLen -= sizeof( LETO_SCRAM_FILE_HEADER ) - 1;
         memmove( pBuffer, pBuffer + sizeof( LETO_SCRAM_FILE_HEADER ) - 1, ulLen );
         pBuffer[ ulLen ] = '\0';
      }
      else
      {
         s_fLegacyAccounts = HB_TRUE;
#endif
         leto_cryptReset( HB_TRUE );
         leto_decrypt( pBuffer, ulLen, pBuffer, &ulLen, __RANDOM_STRING__, HB_TRUE );
         leto_cryptReset( HB_TRUE );
#if defined( LETO_TLS )
         if( ! ulLen )
            s_fMigrationFailed = HB_TRUE;
      }
#endif
      ptr = pBuffer;

      while( ptr && *ptr )
      {
         if( *ptr >= '?' )
            uiUsers++;
         if( ( ptr = strchr( ptr, '\n' ) ) != NULL )
         {
            while( *ptr == '\r' || *ptr == '\n' )
               ptr++;
         }
      }

      s_uiAccAlloc = ( HB_USHORT ) ( uiUsers + ACC_REALLOC );
      s_acc = ( ACCSTRU * ) hb_xgrabz( sizeof( ACCSTRU ) * s_uiAccAlloc );

      ptr = pBuffer;
      uiUsers = 0;

      while( ptr && *ptr )
      {
         if( *ptr < '?' )
            ptr = strchr( ptr, '\n' );
         else
         {
            const char * lineEnd = strchr( ptr, '\n' );
            const char * passEnd, * accessEnd;
            HB_SIZE userLen, passLen;

            if( ! lineEnd )
               lineEnd = ptr + strlen( ptr );
            ptrEnd = ( const char * ) memchr( ptr, ';', lineEnd - ptr );
            passEnd = ptrEnd ? ( const char * ) memchr( ptrEnd + 1, ';', lineEnd - ptrEnd - 1 ) : NULL;
            accessEnd = passEnd ? ( const char * ) memchr( passEnd + 1, ';', lineEnd - passEnd - 1 ) : NULL;
            userLen = ptrEnd ? ( HB_SIZE ) ( ptrEnd - ptr ) : 0;
            passLen = passEnd ? ( HB_SIZE ) ( passEnd - ptrEnd - 1 ) : 0;

            /* Reject damaged records instead of treating them as passwordless. */
#if defined( LETO_TLS )
            if( ! accessEnd || ! userLen || userLen > LETO_MAX_USERNAME ||
                passLen >= LETO_SCRAM_VERIFIER_SIZE ||
                ( s_fLegacyAccounts && passLen && ( passLen <= 7 || ( passLen % 16 ) ) ) )
               s_fMigrationFailed = HB_TRUE;
            else if( ! s_fLegacyAccounts && passLen )
            {
               char verifier[ LETO_SCRAM_VERIFIER_SIZE ];
               memcpy( verifier, ptrEnd + 1, passLen );
               verifier[ passLen ] = 0;
               if( ! leto_scramValid( verifier ) )
                  s_fMigrationFailed = HB_TRUE;
               memset( verifier, 0, sizeof( verifier ) );
            }
#endif
            /* Allocate only after validating the complete record. */
            if( accessEnd && userLen && userLen <= LETO_MAX_USERNAME && passLen < LETO_SCRAM_VERIFIER_SIZE
#if defined( LETO_TLS )
                && ( ! s_fLegacyAccounts || ! passLen || ( passLen > 7 && !( passLen % 16 ) ) )
#endif
              )
            {
               ACCSTRU * pAcc = &s_acc[ uiUsers ];
               int i;

               pAcc->uiUslen = ( HB_USHORT ) userLen;
               pAcc->szUser = ( char * ) hb_xgrab( userLen + 1 );
               memcpy( pAcc->szUser, ptr, userLen );
               pAcc->szUser[ userLen ] = '\0';
               if( passLen > 7
#if defined( LETO_TLS )
                   || ( ! s_fLegacyAccounts && passLen > 0 )
#endif
                 )
               {
                  pAcc->uiPasslen = ( HB_USHORT ) passLen;
                  pAcc->szPass = ( char * ) hb_xgrab( passLen + 1 );
                  memcpy( pAcc->szPass, ptrEnd + 1, passLen );
                  pAcc->szPass[ passLen ] = '\0';
#if defined( LETO_TLS )
                  if( s_fLegacyAccounts && ! leto_acc_upgradePassword( pAcc ) )
                     s_fMigrationFailed = HB_TRUE;
#endif
               }
               pAcc->szAccess[ 0 ] = pAcc->szAccess[ 1 ] = '\0';
               for( i = 0; i < 8 && passEnd + 1 + i < accessEnd; i++ )
               {
                  if( passEnd[ 1 + i ] == 'y' || passEnd[ 1 + i ] == 'Y' )
                     pAcc->szAccess[ 0 ] |= ( 1 << i );
               }
               uiUsers++;
            }
            ptr = lineEnd;
         }
         while( ptr && ( *ptr == '\r' || *ptr == '\n' ) )
            ptr++;
      }
      s_uiAccCurr = uiUsers;
   }

   if( pBuffer )
      hb_xfree( pBuffer );
}

/* rights of a user who has logged in by auth://, his password was checked there */
void leto_acc_rights( PUSERSTRU pUStru )
{
   const char * szUser = ( const char * ) pUStru->szUsername;
   HB_SIZE      nUserLen = szUser ? strlen( szUser ) : 0;
   PACCSTRU     pacc;
   int          i;

   pUStru->szAccess[ 0 ] = pUStru->szAccess[ 1 ] = 0;
   HB_GC_LOCKA();
   for( i = 0, pacc = s_acc; nUserLen && pacc && i < s_uiAccCurr; i++, pacc++ )
   {
      if( nUserLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, nUserLen ) )
      {
         memcpy( pUStru->szAccess, pacc->szAccess, sizeof( pUStru->szAccess ) );
         break;
      }
   }
   HB_GC_UNLOCKA();
}

HB_BOOL leto_acc_find( PUSERSTRU pUStru, const char * szPass )
{
   const char * szUser = ( const char * ) pUStru->szUsername;
   HB_SIZE      nUserLen = szUser ? strlen( szUser ) : 0;
   HB_USHORT    uiPassLen = 0;
   char *       szStored = NULL;
   char         szAccess[ 2 ] = { 0, 0 };
   HB_BOOL      fFound = HB_FALSE, fAccepted = HB_FALSE;
   PACCSTRU     pacc;
   int          i;

   if( ! nUserLen || nUserLen > LETO_MAX_USERNAME || ! szPass )
      return HB_FALSE;

   /* Take a snapshot while the account list is protected. Decryption and
    * password comparison do not need to hold the account-list lock.
    */
   HB_GC_LOCKA();
   for( i = 0, pacc = s_acc; pacc && i < s_uiAccCurr; i++, pacc++ )
   {
      if( nUserLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, nUserLen ) )
      {
         fFound = HB_TRUE;
         uiPassLen = pacc->uiPasslen;
         memcpy( szAccess, pacc->szAccess, sizeof( szAccess ) );
         if( uiPassLen )
         {
            szStored = ( char * ) hb_xgrab( uiPassLen + 1 );
            memcpy( szStored, pacc->szPass, uiPassLen );
            szStored[ uiPassLen ] = '\0';
         }
         break;
      }
   }
   HB_GC_UNLOCKA();

   if( fFound && ! uiPassLen )
      fAccepted = HB_TRUE;
   else if( szStored )
   {
#if defined( LETO_TLS )
      if( ! strncmp( szStored, "SCRAM-SHA-256$", 14 ) )
         fAccepted = leto_scramPassword( szPass, szStored );
      else
         fAccepted = HB_FALSE;
#else
      HB_ULONG ulLen = 0;
      char * pBuf = ( char * ) hb_xgrab( ( uiPassLen / 2 ) + 1 );

      leto_hexchar2byte( szStored, uiPassLen, pBuf );
      leto_cryptReset( HB_TRUE );
      leto_decrypt( pBuf, uiPassLen / 2, pBuf, &ulLen, __RANDOM_STRING__, HB_TRUE );
      leto_cryptReset( HB_TRUE );
      if( ulLen && ulLen == strlen( szPass ) && ! strncmp( szPass, pBuf, ulLen ) )
         fAccepted = HB_TRUE;
      memset( pBuf, 0, uiPassLen / 2 );
      hb_xfree( pBuf );
#endif
      hb_xfree( szStored );
   }

   if( ! fAccepted && iDebugMode() > 0 )
      leto_writelog( NULL, -1, fFound ? "INFO: user %s : wrong password, access denied" :
                     "INFO: unknown user %s access denied", szUser );
   if( fAccepted )
      memcpy( pUStru->szAccess, szAccess, sizeof( szAccess ) );
   return fAccepted;
}

#if defined( LETO_TLS )
/* Copy the verifier and permissions under the lock. Cryptography runs outside it. */
static HB_BOOL leto_acc_scramLookup( const char * user, char * verifier, char * access )
{
   HB_BOOL found = HB_FALSE;
   HB_SIZE len = user ? strlen( user ) : 0;
   int i;
   PACCSTRU pacc;
   if( ! len || len > LETO_MAX_USERNAME )
      return HB_FALSE;
   HB_GC_LOCKA();
   for( i = 0, pacc = s_acc; pacc && i < s_uiAccCurr; i++, pacc++ )
   {
      if( len == pacc->uiUslen && ! memcmp( user, pacc->szUser, len ) )
      {
         found = HB_TRUE;
         if( pacc->uiPasslen && pacc->uiPasslen < LETO_SCRAM_VERIFIER_SIZE )
            memcpy( verifier, pacc->szPass, pacc->uiPasslen + 1 );
         else if( ! pacc->uiPasslen )
            verifier[ 0 ] = 0;
         else
            found = HB_FALSE;
         memcpy( access, pacc->szAccess, 2 );
         break;
      }
   }
   HB_GC_UNLOCKA();
   return found;
}

HB_BOOL leto_acc_scramFirst( const char * user, const char * nonce, char * first )
{
   char verifier[ LETO_SCRAM_VERIFIER_SIZE ] = { 0 }, access[ 2 ];
   HB_BOOL found = leto_acc_scramLookup( user, verifier, access );
   HB_BOOL ok = leto_scramFirst( found && verifier[ 0 ] ? verifier : s_fakeVerifier, nonce, first );
   if( ok && found && ! verifier[ 0 ] )
      strcpy( first, "none" );
   memset( verifier, 0, sizeof( verifier ) );
   return ok;
}

HB_BOOL leto_acc_scramVerify( PUSERSTRU user, const char * name, const char * nonce,
                              const char * first, const char * proof, char * signature )
{
   char verifier[ LETO_SCRAM_VERIFIER_SIZE ] = { 0 }, access[ 2 ];
   HB_BOOL ok = leto_acc_scramLookup( name, verifier, access );
   if( ok )
   {
      if( ! verifier[ 0 ] )
      {
         ok = ! strcmp( first, "none" ) && ! strcmp( proof, "none" );
         if( ok )
            strcpy( signature, "none" );
      }
      else
         ok = leto_scramVerify( verifier, nonce, first, proof, signature );
   }
   if( ok )
      memcpy( user->szAccess, access, 2 );
   memset( verifier, 0, sizeof( verifier ) );
   return ok;
}
#endif

static HB_BOOL leto_acc_add( const char * szUser, const char * szPass, const char * szAccess )
{
   int       i;
   HB_USHORT uiLen = szUser ? ( HB_USHORT ) strlen( szUser ) : 0;
   PACCSTRU  pacc;
   HB_BOOL   fRes = HB_TRUE;
#if defined( LETO_TLS )
   char verifier[ LETO_SCRAM_VERIFIER_SIZE ];
   if( szPass && *szPass && ! leto_scramCreate( szPass, verifier ) )
      return HB_FALSE;
#endif

   if( ! uiLen )
      return HB_FALSE;

   HB_GC_LOCKA();
   if( s_acc )
   {
      for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
      {
         if( uiLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, uiLen ) )
         {
            fRes = HB_FALSE;
            break;
         }
      }
   }

   if( fRes )
   {
      char * szUsername = ( char * ) hb_xgrab( uiLen + 1 );

      if( ! s_acc )
      {
         s_uiAccAlloc = ACC_REALLOC;
         s_acc = ( ACCSTRU * ) hb_xgrabz( sizeof( ACCSTRU ) * s_uiAccAlloc );
      }
      if( s_uiAccCurr == s_uiAccAlloc )
      {
         s_acc = ( ACCSTRU * ) hb_xrealloc( s_acc, sizeof( ACCSTRU ) * ( s_uiAccAlloc + ACC_REALLOC ) );
         memset( s_acc + s_uiAccAlloc, 0, sizeof( ACCSTRU ) * ACC_REALLOC );
         s_uiAccAlloc += ACC_REALLOC;
      }
      pacc = s_acc + s_uiAccCurr;
      pacc->uiUslen = uiLen;
      strcpy( szUsername, szUser );
      pacc->szUser = szUsername;

      uiLen = szPass ? ( HB_USHORT ) strlen( szPass ) : 0;
      if( uiLen > 0 )
      {
#if defined( LETO_TLS )
         pacc->szPass = hb_strdup( verifier );
         pacc->uiPasslen = ( HB_USHORT ) strlen( verifier );
         memset( verifier, 0, sizeof( verifier ) );
#else
         char *   pBuf = ( char * ) hb_xgrab( uiLen + 8 );
         char *   szPassword;
         HB_ULONG ulLen;

         leto_cryptReset( HB_TRUE );
         leto_encrypt( szPass, uiLen, pBuf, &ulLen, __RANDOM_STRING__, HB_TRUE );
         leto_cryptReset( HB_TRUE );
         szPassword = ( char * ) hb_xgrab( ( ulLen * 2 ) + 1 );
         leto_byte2hexchar( pBuf, ( int ) ulLen, szPassword );
         pacc->uiPasslen = ( HB_USHORT ) ulLen * 2;
         szPassword[ pacc->uiPasslen ] = '\0';
         pacc->szPass = szPassword;

         hb_xfree( pBuf );
#endif
      }
#if 0
      else
      {
         pacc->szPass = NULL;
         pacc->szPass[ uiLen ] = '\0';
      }
#endif

      pacc->szAccess[ 0 ] = pacc->szAccess[ 1 ] = '\0';
      if( szAccess && *szAccess )
      {
         for( i = 0; i < 8 && *szAccess; i++, szAccess++ )
         {
            if( *szAccess == 'Y' || *szAccess == 'y' || *szAccess == 't' || *szAccess == 'T' )
               pacc->szAccess[ 0 ] |= ( 1 << i );
         }
      }

      s_uiAccCurr++;
      s_fAccUpdated = HB_TRUE;
      fRes = HB_TRUE;
   }
   HB_GC_UNLOCKA();

   return fRes;
}

static HB_BOOL leto_acc_accdel( const char * szUser )
{
   HB_USHORT uiLen = ( HB_USHORT ) strlen( szUser );
   PACCSTRU  pacc;
   HB_BOOL   fRes = HB_FALSE;

   HB_GC_LOCKA();
   if( s_acc )
   {
      int i;

      for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
      {
         if( uiLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, uiLen ) )
         {
            hb_xfree( pacc->szUser );
            if( pacc->szPass )
               hb_xfree( pacc->szPass );
            pacc->uiUslen = 0;
            pacc->uiPasslen = 0;
            s_fAccUpdated = HB_TRUE;
            fRes = HB_TRUE;
            break;
         }
      }

      if( fRes && i < s_uiAccCurr - 1 )
      {
         PACCSTRU paccMove = pacc;

         while( i < s_uiAccCurr - 1 )
         {
            pacc++;
            paccMove->uiUslen = pacc->uiUslen;
            paccMove->uiPasslen = pacc->uiPasslen;
            paccMove->szUser = pacc->szUser;
            paccMove->szPass = pacc->szPass;
            paccMove->szAccess[ 0 ] = pacc->szAccess[ 0 ];
            paccMove = pacc;
            i++;
         }
         paccMove->uiUslen = 0;
         paccMove->uiPasslen = 0;
         paccMove->szUser = NULL;
         paccMove->szPass = NULL;
         paccMove->szAccess[ 0 ] = '\0';
      }

      if( fRes )
         s_uiAccCurr--;

   }
   HB_GC_UNLOCKA();

   return fRes;
}

/* Volatile writes keep the clearing of sensitive buffers from being removed. */
static void leto_acc_clearsecret( char * pData, HB_SIZE nLen )
{
   volatile char * p = pData;

   while( nLen-- )
      *p++ = '\0';
}

static HB_BOOL leto_acc_setpass( const char * szUser, const char * szPass )
{
   HB_USHORT uiLen = ( HB_USHORT ) strlen( szUser );
   PACCSTRU  pacc;
   HB_BOOL   fRes = HB_FALSE;
#if defined( LETO_TLS )
   char verifier[ LETO_SCRAM_VERIFIER_SIZE ];
   if( szPass && *szPass && ! leto_scramCreate( szPass, verifier ) )
   {
      leto_acc_clearsecret( verifier, sizeof( verifier ) );
      return HB_FALSE;
   }
#endif

   HB_GC_LOCKA();
   if( s_acc )
   {
      int i;

      for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
      {
         if( uiLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, uiLen ) )
         {
            if( pacc->szPass )
            {
               leto_acc_clearsecret( pacc->szPass, pacc->uiPasslen );
               hb_xfree( pacc->szPass );
            }
            uiLen = szPass ? ( HB_USHORT ) strlen( szPass ) : 0;
            if( uiLen )
            {
#if defined( LETO_TLS )
               pacc->szPass = hb_strdup( verifier );
               pacc->uiPasslen = ( HB_USHORT ) strlen( verifier );
#else
               char *   pBuf = ( char * ) hb_xgrab( uiLen + 8 );
               char *   szPassword;
               HB_ULONG ulLen;

               leto_cryptReset( HB_TRUE );
               leto_encrypt( szPass, uiLen, pBuf, &ulLen, __RANDOM_STRING__, HB_TRUE );
               leto_cryptReset( HB_TRUE );
               szPassword = ( char * ) hb_xgrab( ( ulLen * 2 ) + 1 );
               leto_byte2hexchar( pBuf, ( int ) ulLen, szPassword );
               pacc->uiPasslen = ( HB_USHORT ) ulLen * 2;
               szPassword[ pacc->uiPasslen ] = '\0';
               pacc->szPass = szPassword;
               leto_acc_clearsecret( pBuf, ulLen );
               hb_xfree( pBuf );
#endif
            }
            else
            {
               pacc->szPass = NULL;
               pacc->uiPasslen = 0;
            }
            s_fAccUpdated = HB_TRUE;
            fRes = HB_TRUE;
            break;
         }
      }
   }
   HB_GC_UNLOCKA();

#if defined( LETO_TLS )
   leto_acc_clearsecret( verifier, sizeof( verifier ) );
#endif
   return fRes;
}

static HB_BOOL leto_acc_setacc( const char * szUser, const char * szAccess )
{
   HB_USHORT uiLen = ( HB_USHORT ) strlen( szUser );
   PACCSTRU  pacc;
   HB_BOOL   fRes = HB_FALSE;

   HB_GC_LOCKA();
   if( s_acc )
   {
      int i;

      for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
      {
         if( uiLen == pacc->uiUslen && ! strncmp( szUser, pacc->szUser, uiLen ) )
         {
            if( szAccess && *szAccess )
            {
               pacc->szAccess[ 0 ] = '\0';
               for( i = 0; i < 8 && *szAccess; i++, szAccess++ )
               {
                  if( *szAccess == 'y' || *szAccess == 'Y' || *szAccess == 't' || *szAccess == 'T' )
                     pacc->szAccess[ 0 ] |= ( 1 << i );
               }
            }
            s_fAccUpdated = HB_TRUE;
            fRes = HB_TRUE;
            break;
         }
      }
   }
   HB_GC_UNLOCKA();

   return fRes;
}

/* called only once by starting master thread */
void leto_acc_setPath( const char * szPath )
{
   if( szPath )
   {
      HB_USHORT uiLen = ( HB_USHORT ) strlen( szPath );

      if( uiLen > 0 )
      {
         s_pAccPath = ( char * ) hb_xgrab( uiLen + 1 );
         memcpy( s_pAccPath, szPath, uiLen );
         s_pAccPath[ uiLen ] = '\0';
#if defined( LETO_TLS )
         if( ! s_fakeVerifier[ 0 ] && ! leto_scramCreate( "unused random account verifier", s_fakeVerifier ) )
            s_fMigrationFailed = HB_TRUE;
#endif
         leto_acc_read( szPath );
      }
   }
}

static void leto_acc_clear( void )
{
   PACCSTRU pacc;
   int      i;

   for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
   {
      hb_xfree( pacc->szUser );
      if( pacc->szPass )
         hb_xfree( pacc->szPass );
   }

   hb_xfree( s_acc );
   s_acc = NULL;
   s_uiAccAlloc = 0;
}

/* Save the new file beside the original before replacing it. */
#if defined( LETO_TLS )
static HB_BOOL leto_acc_writeScram( const char * data, HB_ULONG len )
{
   HB_SIZE n = strlen( s_pAccPath );
   char * temp = ( char * ) hb_xgrab( n + 16 );
   char * backup = ( char * ) hb_xgrab( n + 16 );
   HB_FHANDLE file;
   HB_BOOL ok = HB_FALSE;
   memcpy( temp, s_pAccPath, n );
   strcpy( temp + n, ".scram-tmp" );
   memcpy( backup, s_pAccPath, n );
   strcpy( backup + n, ".pre-scram" );
   file = hb_fsCreateEx( temp, FC_NORMAL, FO_WRITE | FO_EXCLUSIVE | FO_EXCL );
   if( file != FS_ERROR )
   {
#if defined( HB_OS_UNIX )
      /* Verifiers are sensitive even though they are not passwords. */
      ok = chmod( temp, S_IRUSR | S_IWUSR ) == 0;
#else
      ok = HB_TRUE; /* Windows uses the directory's inherited ACL. */
#endif
      if( ok )
         ok = hb_fsWriteLarge( file, data, len ) == len;
      if( ok )
         hb_fsCommit( file );
      hb_fsClose( file );
      if( ok && s_fLegacyAccounts && hb_fsFileExists( s_pAccPath ) )
      {
         /* Never overwrite an existing recovery copy. */
         ok = ! hb_fsFileExists( backup ) && hb_fsCopy( s_pAccPath, backup );
#if defined( HB_OS_UNIX )
         if( ok )
            ok = chmod( backup, S_IRUSR | S_IWUSR ) == 0;
#endif
      }
      if( ok )
      {
#if defined( HB_OS_WIN )
         HB_WCHAR * oldName = hb_fsNameConvU16( temp );
         HB_WCHAR * newName = hb_fsNameConvU16( s_pAccPath );
         ok = oldName && newName && MoveFileExW( ( LPCWSTR ) oldName, ( LPCWSTR ) newName,
                                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
         if( oldName )
            hb_xfree( oldName );
         if( newName )
            hb_xfree( newName );
#else
         ok = hb_fsRename( temp, s_pAccPath );
#endif
      }
      if( ! ok )
         hb_fsDelete( temp );
   }
   hb_xfree( backup );
   hb_xfree( temp );
   return ok;
}
#endif

static HB_BOOL leto_acc_flush( HB_BOOL force )
{
   PACCSTRU pacc;
   char szBuf[ LETO_SCRAM_VERIFIER_SIZE + LETO_MAX_USERNAME + 32 ], * ptr;
   char * pData = NULL;
   HB_ULONG ulLen, ulLenLen = 0;
   HB_BOOL fRes = HB_FALSE;
#if ! defined( LETO_TLS )
   ( void ) force;
#endif

   HB_GC_LOCKA();
   if( s_acc && ( s_fAccUpdated
#if defined( LETO_TLS )
                  || ( force && s_fLegacyAccounts )
#endif
                ) && s_pAccPath
#if defined( LETO_TLS )
                && ! s_fMigrationFailed
#endif
              )
   {
      int i, j;
#if defined( LETO_TLS )
      ulLenLen = sizeof( LETO_SCRAM_FILE_HEADER ) - 1;
      pData = ( char * ) hb_xgrab( ulLenLen );
      memcpy( pData, LETO_SCRAM_FILE_HEADER, ulLenLen );
#endif
      for( i = 0, pacc = s_acc; i < s_uiAccCurr; i++, pacc++ )
      {
         if( pacc->uiUslen > LETO_MAX_USERNAME ||
             pacc->uiPasslen >= LETO_SCRAM_VERIFIER_SIZE )
            goto cleanup;
         memcpy( szBuf, pacc->szUser, pacc->uiUslen );
         ptr = szBuf + pacc->uiUslen;
         *ptr++ = ';';
         if( pacc->uiPasslen )
         {
            memcpy( ptr, pacc->szPass, pacc->uiPasslen );
            ptr += pacc->uiPasslen;
         }
         *ptr++ = ';';
         for( j = 0; j < 8; j++ )
            *ptr++ = ( pacc->szAccess[ 0 ] & ( 1 << j ) ) ? 'Y' : 'N';
         *ptr++ = ';';
#if defined( HB_OS_WIN_32 ) || defined( HB_OS_WIN )
         *ptr++ = '\r';
#endif
         *ptr++ = '\n';
         ulLen = ptr - szBuf;
         pData = pData ? ( char * ) hb_xrealloc( pData, ulLenLen + ulLen ) :
                         ( char * ) hb_xgrab( ulLen );
         memcpy( pData + ulLenLen, szBuf, ulLen );
         ulLenLen += ulLen;
      }
#if defined( LETO_TLS )
      fRes = leto_acc_writeScram( pData, ulLenLen );
      if( fRes )
         s_fLegacyAccounts = HB_FALSE;
#else
      if( ulLenLen )
      {
         pData = ( char * ) hb_xrealloc( pData, ulLenLen + 9 );
         leto_cryptReset( HB_TRUE );
         leto_encrypt( pData, ulLenLen, pData, &ulLenLen, __RANDOM_STRING__, HB_TRUE );
         leto_cryptReset( HB_TRUE );
         fRes = leto_filewrite( s_pAccPath, pData, 0, ulLenLen, HB_TRUE );
      }
      else
      {
         leto_filesize( s_pAccPath, &ulLen );
         fRes = ulLen ? hb_fileDelete( s_pAccPath ) : HB_TRUE;
      }
#endif
      if( fRes )
         s_fAccUpdated = HB_FALSE;
   }
cleanup:
   if( pData )
      hb_xfree( pData );
   HB_GC_UNLOCKA();
   return fRes;
}

/* called only once by master thread EXIT procedure */
void leto_acc_release( void )
{
   leto_acc_flush( HB_FALSE );

   if( s_acc )
      leto_acc_clear();
   if( s_pAccPath )
      hb_xfree( s_pAccPath );
}

void leto_Admin( PUSERSTRU pUStru, char * szData )
{
   const char * pData;
   char         * pp1, * pp2, * pp3;
   HB_ULONG     ulLen;
   int          nParam = leto_GetParam( szData, &pp1, &pp2, &pp3, NULL );

   if( leto_CheckPass( 2 ) || ( pUStru->szAccess[ 0 ] & 1 ) )
   {
      if( ! nParam )
         pData = szErr2;
      else
      {
         if( ! strncmp( szData, "uadd", 4 ) || ! strncmp( szData, "upsw", 4 ) )
         {
            if( ( *( szData + 1 ) == 'a' && nParam < 3 ) || nParam < 2 )
               pData = szErr4;
            else
            {
               ulLen = strlen( pp2 );
               if( ulLen <= 80 )
               {
                  char * szPass = NULL;

                  if( ulLen )
                  {
                     szPass = ( char * ) hb_xgrab( ( ulLen / 2 ) + 1 );
                     leto_hexchar2byte( pp2, ulLen, szPass );
                     if( pUStru->pTls )
                        szPass[ ulLen / 2 ] = '\0';
                     else
                     {
                        char * szKey = leto_localKey( pUStru->cDopcode, LETO_DOPCODE_LEN );
                        leto_decrypt( szPass, ulLen / 2, szPass, &ulLen, szKey, HB_FALSE );
                        if( szKey )
                           hb_xfree( szKey );
                     }
                  }
                  if( *( szData + 1 ) == 'a' )
                  {
                     if( leto_acc_add( pp1, szPass, pp3 ) )
                        pData = szOk;
                     else
                        pData = szErr4;
                  }
                  else
                  {
                     if( leto_acc_setpass( pp1, szPass ) )
                        pData = szOk;
                     else
                        pData = szErr4;
                  }
                  if( szPass )
                     hb_xfree( szPass );
               }
               else
                  pData = szErr4;
            }
         }
         else if( ! strncmp( szData, "uacc", 4 ) )
         {
            if( nParam < 3 )
               pData = szErr4;
            else
            {
               if( leto_acc_setacc( pp1, pp2 ) )
                  pData = szOk;
               else
                  pData = szErr4;
            }
         }
         else if( ! strncmp( szData, "udel", 4 ) )
         {
            if( nParam < 2 )
               pData = szErr4;
            else
            {
               if( leto_acc_accdel( pp1 ) )
                  pData = szOk;
               else
                  pData = szErr4;
            }
         }
         else if( ! strncmp( szData, "flush", 5 ) )
         {
            if( leto_acc_flush( HB_TRUE ) )
               pData = szOk;
            else
               pData = szErr4;
         }
         else if( ! strncmp( szData, "lockc", 5 ) )
         {
            if( *pp1 == 'T' || *pp1 == 'F' )
            {
               s_fLockConnect = ( *pp1 == 'T' );
               pData = szOk;
            }
            else if( s_fLockConnect )
              pData = szOk;
            else
              pData = szErr4;
         }
         else if( ! strncmp( szData, "lockl", 5 ) )
         {
            HB_BOOL bLock;

            if( *pp1 != '?' )
            {
               int iWait = pp2 ? atoi( pp2 ) : 1;
               int iDelay = pp3 ? atoi( pp3 ) : 0;

               bLock = ( *pp1 == 'T' );
               bLock = leto_ServerLock( pUStru, bLock, iWait, iDelay );
               if( *pp1 == 'T' )
                  pData = bLock ? szOk : szErr4;
               else
                  pData = ! bLock ? szOk : szErr4;
            }
            else
            {
               bLock = leto_ServerLock( NULL, HB_FALSE, 0, 0 );
               pData = bLock ? szOk : szErr4;
            }
         }
         else if( ! strncmp( szData, "locks", 5 ) )
         {
            if( *pp1 == 'X' )
            {
               pUStru->bHaveUrgentTask = HB_TRUE;
               pData = szOk;
            }
            else if( *pp1 == 'T' || *pp1 == 'F' )
            {
               pUStru->bNeedRestoreLock = ( *pp1 == 'T' );
               pData = szOk;
            }
            else
               pData = szErr4;

            leto_SendAnswer2( pUStru, pData, 4, HB_TRUE, 1000 );
            return;
         }
         else if( ! strncmp( szData, "replay", 6 ) )
         {
            char         szResult[ 64 ] = { 0 };
            const char * szFile = *pp1 ? pp1 : NULL;
            const char * szActions = *pp2 ? pp2 : NULL;
            int          iExclude = -1;
            HB_ULONG     ulUp, ulTo;
            char *       ptr;

            ulUp = strtoul( pp3, &ptr, 10 );
            if( *ptr == ';' )
            {
               char * start = ++ptr;
               ulTo = strtoul( start, &ptr, 10 );
               if( ptr != start && ( *ptr == ';' || *ptr == '\0' ) )
               {
                  if( *ptr == ';' && HB_ISDIGIT( *( ptr + 1 ) ) )
                     iExclude = strtoul( ptr + 1, NULL, 10 );
                  leto_ActionReplay( pUStru, szFile, szActions, ulUp, ulTo, iExclude, szResult );
               }
               else
                  strcpy( szResult, "-002" );
            }
            else
               strcpy( szResult, "-002" );

            leto_SendAnswer( pUStru, szResult, strlen( szResult ) );
            return;
         }
         else if( ! strncmp( szData, "action", 6 ) )
         {
            if( *pp1 == 'X' )  /* Leto_LogToggle */
            {
               if( leto_ActionSwitch( pUStru, HB_TRUE ) )
                  pData = szOk;
               else
                  pData = szErr4;
            }
            else if( *pp1 == 'R' || *pp1 == 'T' )  /* Leto_LogRequest */
            {
               int        iTestOffset = atoi( pp2 );
               HB_FOFFSET fOffSet = ( HB_FOFFSET ) strtoul( pp2, NULL, 10 );

               fOffSet = iTestOffset < 0 ? ( HB_FOFFSET ) -1 : fOffSet;
               leto_ActionRequest( pUStru, fOffSet, ( *pp1 == 'T' ) );
               return;  /* answer is send there */
            }
            else if( *pp1 == 'A' )  /* Leto_LogRequest */
            {
               leto_ActionAuditRequest( pUStru, ( *pp2 == 'T' ) );
               return;  /* answer is send there */
            }
            else
               pData = szErr4;
         }
         else
            pData = szErr3;
      }
   }
   else
      pData = szErrAcc;

   leto_SendAnswer( pUStru, pData, 4 );
}

void leto_ToggleZip( PUSERSTRU pUStru, char * szData )
{
   int      iZipRecord = atoi( szData );
   HB_ULONG ulLen;
   char *   pp1;

   leto_GetParam( szData, &pp1, NULL );

#ifdef USE_LZ4
   if( iZipRecord >= -1 && iZipRecord <= 15 )
#else
   if( iZipRecord >= -1 && iZipRecord <= 9 )
#endif
   {
      /* must send answer with *old* setting !! */
      leto_SendAnswer( pUStru, szOk, 4 );
      if( pUStru->zstream )
      {
#ifdef USE_LZ4
         hb_lz4netClose( ( PHB_LZ4NET ) pUStru->zstream );
#else
         hb_znetClose( pUStru->zstream );
#endif
         pUStru->zstream = NULL;
         pUStru->bZipCrypt = HB_FALSE;
      }

      pUStru->iZipRecord = iZipRecord;
#ifdef USE_LZ4
      if( pUStru->iZipRecord >= 0 && ! pUStru->zstream )
         pUStru->zstream = hb_lz4netOpen( pUStru->iZipRecord, HB_ZLIB_STRATEGY_DEFAULT );
#else
      if( pUStru->iZipRecord > 0 && ! pUStru->zstream )
         pUStru->zstream = hb_znetOpen( pUStru->iZipRecord, HB_ZLIB_STRATEGY_DEFAULT );
#endif

      ulLen = pp1 ? strlen( pp1 ) : 0;
      if( pUStru->zstream && ulLen && ! pUStru->pTls )
      {
         char * szKey = leto_localKey( pUStru->cDopcode, LETO_DOPCODE_LEN );
         char * szPass = ( char * ) hb_xgrabz( ( ulLen / 2 ) + 1 );
         int    i;

         leto_hexchar2byte( pp1, ( int ) ulLen, szPass );
         leto_decrypt( szPass, ulLen / 2, szPass, &ulLen, szKey, HB_FALSE );
         for( i = 0; i < HB_MIN( LETO_DOPCODE_LEN, ( int ) ulLen ); i++ )
         {
            szPass[ i ] ^= pUStru->cDopcode[ i ];
         }

#ifdef USE_LZ4
         hb_lz4netEncryptKey( ( PHB_LZ4NET ) pUStru->zstream, szPass, ( int ) ulLen );
#else
         hb_znetEncryptKey( pUStru->zstream, szPass, ulLen );
#endif
         memset( szPass, 0, ulLen );
         if( szKey )
         {
            memset( szKey, 0, LETO_DOPCODE_LEN );
            hb_xfree( szKey );
         }
         hb_xfree( szPass );

         pUStru->bZipCrypt = HB_TRUE;
      }

      return;
   }

   leto_SendAnswer( pUStru, szErr2, 4 );
}

