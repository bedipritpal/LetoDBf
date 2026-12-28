/* Exclusive, opt-in local DBFCDX SQL transactions. The server journal
   supplies the durable undo protocol. All access to the managed directory
   must follow the ownership contract in docs/local-dbfcdx-transactions.md. */
#if defined( __linux__ ) && ! defined( _GNU_SOURCE )
#define _GNU_SOURCE
#endif
#include "hbapi.h"
#include "hbthread.h"
#include "letotxjournal.h"
#include "letolocalundo.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#if defined( HB_OS_WIN )
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#define LOCAL_PATH_MAX MAX_PATH
#elif defined( __linux__ )
#include <sys/stat.h>
#include <sys/vfs.h>
#include <limits.h>
#include <pthread.h>
#include <unistd.h>
#define LOCAL_PATH_MAX PATH_MAX
#else
#define LOCAL_PATH_MAX 4096
#endif

static HB_CRITICAL_NEW( s_localMutex );
static HB_BOOL s_active, s_started, s_sealed, s_readonly;
static char s_file[ LOCAL_PATH_MAX ];
#if defined( HB_OS_WIN )
static DWORD s_owner;
#elif defined( __linux__ )
static pthread_t s_owner;
#endif

static void setowner( void )
{
#if defined( HB_OS_WIN )
   s_owner = GetCurrentThreadId();
#elif defined( __linux__ )
   s_owner = pthread_self();
#endif
}
static HB_BOOL isowner( void )
{
#if defined( HB_OS_WIN )
   return s_owner == GetCurrentThreadId();
#elif defined( __linux__ )
   return pthread_equal( s_owner, pthread_self() );
#else
   return HB_FALSE;
#endif
}

static void localerror( const char * message )
{
   hb_storc( message, 2 );
}

/* Resolve the existing file and reject aliases to the same inode. */
static int localpath( const char * input, char * output )
{
   size_t len;
   if( ! input || ! *input ) return 0;
#if defined( HB_OS_WIN )
   {
      HANDLE h;
      BY_HANDLE_FILE_INFORMATION info;
      char full[ LOCAL_PATH_MAX + 8 ];
      DWORD n;
      h = CreateFileA( input, FILE_READ_ATTRIBUTES,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );
      if( h == INVALID_HANDLE_VALUE ) return 0;
      if( ! GetFileInformationByHandle( h, &info ) ||
          ( info.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) ||
          info.nNumberOfLinks != 1 )
      { CloseHandle( h ); return 0; }
      n = GetFinalPathNameByHandleA( h, full, sizeof( full ), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS );
      CloseHandle( h );
      if( ! n || n >= sizeof( full ) || strncmp( full, "\\\\?\\", 4 ) ||
          ! isalpha( ( unsigned char ) full[ 4 ] ) || full[ 5 ] != ':' ||
          strlen( full + 4 ) >= LOCAL_PATH_MAX ) return 0;
      strcpy( output, full + 4 );
   }
#elif defined( __linux__ )
   {
      struct stat st;
      struct statfs fs;
      if( lstat( input, &st ) || ! S_ISREG( st.st_mode ) || st.st_nlink != 1 ||
          ! realpath( input, output ) || statfs( output, &fs ) ) return 0;
      /* Local filesystems only. Network filesystems cannot provide the
         required advisory-lock and directory-sync contract. */
      switch( ( unsigned long ) fs.f_type )
      {
         case 0xEF53UL:       /* ext */
         case 0x58465342UL:   /* XFS */
         case 0x9123683EUL:   /* Btrfs */
         case 0x2FC12FC1UL:   /* ZFS */
         case 0xF2F52010UL:   /* F2FS */
         case 0x01021994UL:   /* tmpfs */
         case 0x794C7630UL:   /* overlayfs */
            break;
         default: return 0;
      }
   }
#else
   return 0;
#endif
   len = strlen( output );
   return len > 4 && output[ len - 4 ] == '.' &&
          tolower( ( unsigned char ) output[ len - 3 ] ) == 'd' &&
          tolower( ( unsigned char ) output[ len - 2 ] ) == 'b' &&
          tolower( ( unsigned char ) output[ len - 1 ] ) == 'f';
}

/* Companion files must not redirect recovery to another file. */
static int localcompanion( const char * path )
{
#if defined( HB_OS_WIN )
   HANDLE h = CreateFileA( path, FILE_READ_ATTRIBUTES,
               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   BY_HANDLE_FILE_INFORMATION info;
   int ok;
   if( h == INVALID_HANDLE_VALUE ) return GetLastError() == ERROR_FILE_NOT_FOUND;
   ok = GetFileInformationByHandle( h, &info ) && info.nNumberOfLinks == 1 &&
        !( info.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) );
   CloseHandle( h );
   return ok;
#elif defined( __linux__ )
   struct stat st;
   if( lstat( path, &st ) ) return errno == ENOENT;
   return S_ISREG( st.st_mode ) && st.st_nlink == 1;
#else
   ( void ) path;
   return 0;
#endif
}

/* Return the canonical DBF path and hold the directory journal lock.
   Recovery is performed before the caller opens any RDD work area. */
HB_FUNC( LETO_LOCALTXINIT )
{
   char file[ LOCAL_PATH_MAX ], root[ LOCAL_PATH_MAX ], * slash;
   const char * input = hb_parc( 1 );
   hb_threadEnterCriticalSection( &s_localMutex );
   if( s_active )
   {
      localerror( "Another local SQL transaction is active" );
      hb_ret();
   }
   else if( ! localpath( input, file ) )
   {
      localerror( "A regular local DBF on a supported filesystem is required" );
      hb_ret();
   }
   else
   {
      strcpy( root, file );
      slash = strrchr( root, '/' );
#if defined( HB_OS_WIN )
      if( ! slash ) slash = strrchr( root, '\\' );
#endif
      if( ! slash || slash == root
#if defined( HB_OS_WIN )
          || slash == root + 2
#endif
        )
      {
         localerror( "The DBF must be in a managed directory" );
         hb_ret();
      }
      else
      {
         *slash = 0;
         if( ! leto_JournalInitLocal( root ) )
         {
            localerror( "Cannot lock or recover the local SQL directory" );
            hb_ret();
         }
         else
         {
            strcpy( s_file, file );
            s_active = HB_TRUE;
            setowner();
            s_started = s_sealed = HB_FALSE;
            s_readonly = hb_parl( 3 );
            if( ! s_readonly && hb_parl( 4 ) )
            {
               const char * opt = getenv( "LETO_LOCAL_INCREMENTAL" );
               if( opt && ! strcmp( opt, "1" ) )
               {
                  char journal[ LOCAL_PATH_MAX + 64 ];
#if defined( __linux__ )
                  HB_BOOL built = leto_JournalDeltaBuild( journal, sizeof( journal ) );
                  HB_BOOL started = built && leto_LocalUndoStart( journal, file );
                  HB_BOOL published = started && leto_JournalDeltaPublish();
                  if( ! published )
                  {
                     if( started ) leto_LocalUndoFinish( HB_FALSE );
                     if( built ) leto_JournalDeltaCancel();
                     leto_JournalCloseLocal();
                     s_active = HB_FALSE;
                     s_file[0] = 0;
                     localerror( "Cannot start incremental local journal" );
                     hb_ret();
                     hb_threadLeaveCriticalSection( &s_localMutex );
                     return;
                  }
#else
                  ( void ) journal;
                  leto_JournalCloseLocal();
                  s_active = HB_FALSE;
                  s_file[0] = 0;
                  localerror( "Incremental local journal is unavailable on this platform" );
                  hb_ret();
                  hb_threadLeaveCriticalSection( &s_localMutex );
                  return;
#endif
               }
            }
            localerror( "" );
            hb_retc( file );
         }
      }
   }
   hb_threadLeaveCriticalSection( &s_localMutex );
}

HB_FUNC( LETO_LOCALTXPATH )
{
   const char * path = hb_parc( 1 );
   char result[ LOCAL_PATH_MAX + 32 ];
   if( ! path || ! s_active || ! isowner() ) { hb_ret(); return; }
   leto_LocalUndoPath( path, result, sizeof( result ) );
   hb_retc( result );
}

/* The caller holds an RDD file lock before taking the snapshot. */
HB_FUNC( LETO_LOCALTXSEAL )
{
   static const char * extensions[] = { ".cdx", ".CDX", ".fpt", ".FPT",
                                          ".dbt", ".DBT", ".smt", ".SMT" };
   char path[ LOCAL_PATH_MAX ];
   HB_BOOL ok = HB_FALSE;
   size_t i, n;
   hb_threadEnterCriticalSection( &s_localMutex );
   if( s_active && isowner() && ! s_readonly && leto_LocalUndoActive() )
   {
      s_sealed = leto_LocalUndoReady();
      hb_threadLeaveCriticalSection( &s_localMutex );
      hb_retl( s_sealed );
      return;
   }
   if( s_active && isowner() && ! s_readonly && ! s_started && leto_JournalBegin() )
   {
      s_started = HB_TRUE;
      ok = leto_JournalAdd( s_file, HB_FALSE );
      n = strlen( s_file ) - 4;
      for( i = 0; ok && i < sizeof( extensions ) / sizeof( extensions[ 0 ] ); ++i )
      {
         memcpy( path, s_file, n );
         strcpy( path + n, extensions[ i ] );
         ok = localcompanion( path ) && leto_JournalAdd( path, HB_TRUE );
      }
      if( ok ) ok = leto_JournalSeal();
      if( ok ) s_sealed = HB_TRUE;
   }
   hb_threadLeaveCriticalSection( &s_localMutex );
   hb_retl( ok );
}

/* Call after closing the RDD area. The root lock remains held until the
   commit or restoration is durable. Never discard an uncertain journal. */
HB_FUNC( LETO_LOCALTXEND )
{
   HB_BOOL commit = hb_parl( 1 ), ok = HB_FALSE;
   const char * error = "";
   hb_threadEnterCriticalSection( &s_localMutex );
   if( s_active && ! isowner() )
      error = "Local SQL access belongs to another thread";
   else if( s_active && s_readonly != hb_parl( 3 ) )
      error = "Local SQL access mode mismatch";
   else if( s_active )
   {
      if( leto_LocalUndoActive() )
      {
         ok = leto_LocalUndoFinish( commit && s_sealed );
#if defined( __linux__ )
         if( ok ) ok = leto_JournalDeltaRetire();
#else
         ok = HB_FALSE;
#endif
         if( ! ok ) error = "Incremental journal requires recovery before further access";
      }
      else if( s_sealed )
      {
         ok = commit ? leto_JournalFinish( HB_TRUE ) : leto_JournalRollbackLocal();
         if( ! ok )
            error = commit ? "Local commit outcome is uncertain; recover before use" :
                             "Local rollback failed; recover before use";
      }
      else
      {
         if( s_started ) leto_JournalCancel();
         ok = ! commit;
         if( ! ok ) error = "Local journal was not sealed";
      }
      leto_JournalCloseLocal();
      s_active = s_started = s_sealed = s_readonly = HB_FALSE;
      s_file[ 0 ] = 0;
   }
   else error = "No local SQL transaction is active";
   hb_storc( error, 2 );
   hb_threadLeaveCriticalSection( &s_localMutex );
   hb_retl( ok );
}
