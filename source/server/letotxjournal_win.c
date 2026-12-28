/* Windows physical undo journal for server-managed DBFCDX and DBFNTX tables.
   All journal operations run under the exclusive request gate. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include "letotxjournal.h"
#if defined( HB_OS_WIN )
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef LETO_CLIENT_JOURNAL
static void leto_writelog( const char * file, int n, const char * format, ... )
{ ( void ) file; ( void ) n; ( void ) format; }
#else
extern void leto_writelog( const char * file, int n, const char * format, ... );
#endif

#define TX_MAX_FILES 4096
#define TX_SHARE ( FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE )
static const char txmagic[ 8 ] = { 'L','E','T','O','J','0','1',0 };
static const char txseal[ 8 ] = { 'S','E','A','L','0','0','0','1' };
static SRWLOCK txgate = SRWLOCK_INIT;
static HANDLE rootlock = INVALID_HANDLE_VALUE, journal = INVALID_HANDLE_VALUE;
static char root[ MAX_PATH ], build[ MAX_PATH ], active[ MAX_PATH ], done[ MAX_PATH ];
static char ( *paths )[ MAX_PATH ];
static DWORD npaths;
static HB_BOOL enabled, poisoned, sealed;
static HB_BOOL localmode;
#if defined( LETO_CLIENT_JOURNAL )
extern HB_BOOL leto_LocalUndoRecover( const char * root );
#endif

static int joinpath( char * out, const char * base, const char * name )
{
   size_t a = strlen( base ), b = strlen( name );
   if( a + b + 2 > MAX_PATH ) return 0;
   memcpy( out, base, a );
   out[ a ] = '\\';
   memcpy( out + a + 1, name, b + 1 );
   return 1;
}

/* The configured root is trusted. Reject reparse points and alternate
   streams in every path below it. */
static int validpath( const char * full )
{
   char tmp[ MAX_PATH ], * p;
   size_t n = strlen( root );
   DWORD attr;
   if( strlen( full ) <= n + 1 || _strnicmp( full, root, n ) ||
       full[ n ] != '\\' || strlen( full ) >= sizeof( tmp ) ) return 0;
   strcpy( tmp, full );
   p = tmp + n + 1;
   while( *p )
   {
      char * end = strchr( p, '\\' );
      if( end ) *end = 0;
      if( ! *p || ! strcmp( p, "." ) || ! strcmp( p, ".." ) ||
          strchr( p, ':' ) || strchr( p, '/' ) ) return 0;
      attr = GetFileAttributesA( tmp );
      if( attr == INVALID_FILE_ATTRIBUTES || ( attr & FILE_ATTRIBUTE_REPARSE_POINT ) ||
          ( end ? ! ( attr & FILE_ATTRIBUTE_DIRECTORY ) : ( attr & FILE_ATTRIBUTE_DIRECTORY ) ) )
         return 0;
      if( ! end ) break;
      *end = '\\';
      p = end + 1;
   }
   return 1;
}

static int validroot( const char * full )
{
   char tmp[ MAX_PATH ], * p;
   if( strlen( full ) >= sizeof( tmp ) ) return 0;
   strcpy( tmp, full );
   for( p = tmp + 3; ; ++p )
   {
      if( *p == '\\' || ! *p )
      {
         char saved = *p;
         DWORD attr;
         *p = 0;
         attr = GetFileAttributesA( tmp );
         if( attr == INVALID_FILE_ATTRIBUTES || !( attr & FILE_ATTRIBUTE_DIRECTORY ) ||
             ( attr & FILE_ATTRIBUTE_REPARSE_POINT ) ) return 0;
         if( ! saved ) return 1;
         *p = saved;
      }
   }
}

static HANDLE openfile( const char * path, DWORD access )
{
   BY_HANDLE_FILE_INFORMATION info;
   HANDLE h;
   if( ! validpath( path ) ) return INVALID_HANDLE_VALUE;
   h = CreateFileA( path, access, TX_SHARE, NULL, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   if( h != INVALID_HANDLE_VALUE &&
       ( ! GetFileInformationByHandle( h, &info ) ||
         ( info.dwFileAttributes & ( FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY ) ) ) )
   { CloseHandle( h ); h = INVALID_HANDLE_VALUE; }
   return h;
}

static int writeall( HANDLE h, const void * data, DWORD n )
{
   const BYTE * p = ( const BYTE * ) data;
   while( n )
   {
      DWORD w = 0;
      if( ! WriteFile( h, p, n, &w, NULL ) || ! w ) return 0;
      p += w; n -= w;
   }
   return 1;
}
static int readall( HANDLE h, void * data, DWORD n )
{
   BYTE * p = ( BYTE * ) data;
   while( n )
   {
      DWORD r = 0;
      if( ! ReadFile( h, p, n, &r, NULL ) || ! r ) return 0;
      p += r; n -= r;
   }
   return 1;
}
static int seekto( HANDLE h, uint64_t offset )
{
   LARGE_INTEGER pos;
   pos.QuadPart = ( LONGLONG ) offset;
   return SetFilePointerEx( h, pos, NULL, FILE_BEGIN ) != 0;
}
static int tellpos( HANDLE h, uint64_t * offset )
{
   LARGE_INTEGER zero, pos;
   zero.QuadPart = 0;
   if( ! SetFilePointerEx( h, zero, &pos, FILE_CURRENT ) ) return 0;
   *offset = ( uint64_t ) pos.QuadPart;
   return 1;
}
static uint64_t hashbytes( uint64_t h, const BYTE * p, DWORD n )
{
   DWORD i;
   for( i = 0; i < n; ++i ) h = ( h ^ p[ i ] ) * UINT64_C( 1099511628211 );
   return h;
}
static uint64_t hashpath( const char * p )
{
   return hashbytes( UINT64_C( 14695981039346656037 ), ( const BYTE * ) p, ( DWORD ) strlen( p ) );
}
/* Missing reserved files are harmless. Never remove directories or links. */
static int removefile( const char * path )
{
   DWORD attr = GetFileAttributesA( path );
   if( attr == INVALID_FILE_ATTRIBUTES )
      return GetLastError() == ERROR_FILE_NOT_FOUND;
   if( attr & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) return 0;
   return DeleteFileA( path ) != 0;
}

typedef struct
{
   char path[ MAX_PATH ];
   uint64_t size, offset, hash;
} SNAPSHOT;

/* Validate the complete journal before restoring any file. */
static int restorejournal( void )
{
   HANDLE h = CreateFileA( active, GENERIC_READ, 0, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   SNAPSHOT * entries = NULL;
   DWORD count, i;
   char magic[ 8 ];
   int ok = 0;
   BYTE buf[ 65536 ];
   BY_HANDLE_FILE_INFORMATION info;
   if( h == INVALID_HANDLE_VALUE )
      return GetLastError() == ERROR_FILE_NOT_FOUND;
   if( ! GetFileInformationByHandle( h, &info ) ||
       ( info.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) ||
       ! readall( h, magic, 8 ) || memcmp( magic, txmagic, 8 ) ||
       ! readall( h, &count, sizeof( count ) ) || ! count || count > TX_MAX_FILES )
      goto cleanup;
   entries = ( SNAPSHOT * ) calloc( count, sizeof( SNAPSHOT ) );
   if( ! entries ) goto cleanup;
   for( i = 0; i < count; ++i )
   {
      DWORD len;
      char rel[ MAX_PATH ];
      uint64_t left, hash = UINT64_C( 14695981039346656037 );
      if( ! readall( h, &len, sizeof( len ) ) || ! len || len >= MAX_PATH ||
          ! readall( h, rel, len ) ) goto cleanup;
      rel[ len ] = 0;
      if( strlen( rel ) != len || ! joinpath( entries[ i ].path, root, rel ) ||
          ! validpath( entries[ i ].path ) ||
          ! readall( h, &entries[ i ].size, sizeof( uint64_t ) ) ||
          ! readall( h, &entries[ i ].hash, sizeof( uint64_t ) ) ||
          ! tellpos( h, &entries[ i ].offset ) ) goto cleanup;
      left = entries[ i ].size;
      while( left )
      {
         DWORD part = left > sizeof( buf ) ? sizeof( buf ) : ( DWORD ) left;
         if( ! readall( h, buf, part ) ) goto cleanup;
         hash = hashbytes( hash, buf, part );
         left -= part;
      }
      if( ( hash ^ hashpath( rel ) ) != entries[ i ].hash ) goto cleanup;
   }
   if( ! readall( h, magic, 8 ) || memcmp( magic, txseal, 8 ) ) goto cleanup;
   {
      DWORD extra;
      if( ! ReadFile( h, buf, 1, &extra, NULL ) || extra ) goto cleanup;
   }
   for( i = 0; i < count; ++i )
   {
      HANDLE dst = openfile( entries[ i ].path, GENERIC_WRITE );
      uint64_t left = entries[ i ].size;
      int copied = dst != INVALID_HANDLE_VALUE && seekto( h, entries[ i ].offset );
      if( copied ) copied = SetEndOfFile( dst ) != 0;
      while( copied && left )
      {
         DWORD part = left > sizeof( buf ) ? sizeof( buf ) : ( DWORD ) left;
         copied = readall( h, buf, part ) && writeall( dst, buf, part );
         left -= part;
      }
      if( copied ) copied = FlushFileBuffers( dst ) != 0;
      if( dst != INVALID_HANDLE_VALUE ) CloseHandle( dst );
      if( ! copied ) goto cleanup;
   }
   ok = 1;
cleanup:
   free( entries );
   CloseHandle( h );
   if( ! ok ) return 0;
   return MoveFileExA( active, done, MOVEFILE_WRITE_THROUGH ) && removefile( done );
}

static HB_BOOL journalinit( const char * configured, HB_BOOL shareTables, HB_BOOL noSaveWA, HB_BOOL requested )
{
   char drive[ 4 ], fs[ 32 ], lockpath[ MAX_PATH ];
   DWORD len, attr;
   BY_HANDLE_FILE_INFORMATION info;
   if( rootlock != INVALID_HANDLE_VALUE ) return HB_FALSE;
   if( ! configured || ! *configured ) return ! requested;
   len = GetFullPathNameA( configured, MAX_PATH, root, NULL );
   if( ! len || len >= MAX_PATH ) return ! requested;
   while( len > 3 && ( root[ len - 1 ] == '\\' || root[ len - 1 ] == '/' ) ) root[ --len ] = 0;
   if( len <= 3 || root[ 1 ] != ':' ) return ! requested;
   if( requested && ( shareTables || ! noSaveWA ) ) return HB_FALSE;
   if( requested )
   {
      memcpy( drive, root, 3 ); drive[ 3 ] = 0;
      if( ! validroot( root ) || GetDriveTypeA( drive ) != DRIVE_FIXED ||
          ! GetVolumeInformationA( drive, NULL, 0, NULL, NULL, NULL, fs, sizeof( fs ) ) ||
          _stricmp( fs, "NTFS" ) ) return HB_FALSE;
   }
   if( ! joinpath( lockpath, root, ".letodb-tx-lock" ) ) return HB_FALSE;
   rootlock = CreateFileA( lockpath, requested ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ,
               requested ? 0 : FILE_SHARE_READ | FILE_SHARE_WRITE,
               NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   if( rootlock == INVALID_HANDLE_VALUE || ! GetFileInformationByHandle( rootlock, &info ) ||
       ( info.dwFileAttributes & ( FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY ) ) ) return HB_FALSE;
   if( ! joinpath( build, root, ".letodb-tx-build" ) ||
       ! joinpath( active, root, ".letodb-tx-active" ) ||
       ! joinpath( done, root, ".letodb-tx-done" ) ) return HB_FALSE;
   if( ! requested )
   {
      attr = GetFileAttributesA( active );
      return attr == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
   }
   if( ! removefile( build ) || ! removefile( done ) ) return HB_FALSE;
#if defined( LETO_CLIENT_JOURNAL )
   if( localmode && GetFileAttributesA( active ) != INVALID_FILE_ATTRIBUTES )
   {
      HANDLE h = CreateFileA( active, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );
      BYTE magic[9];
      DWORD n = 0;
      BY_HANDLE_FILE_INFORMATION st;
      int valid = h != INVALID_HANDLE_VALUE && GetFileInformationByHandle( h, &st ) &&
                  !( st.dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) ) &&
                  st.nNumberOfLinks == 1 && ReadFile( h, magic, sizeof( magic ), &n, NULL );
      if( h != INVALID_HANDLE_VALUE ) CloseHandle( h );
      if( ! valid ) return HB_FALSE;
      if( n == sizeof( magic ) && ! memcmp( magic, "LETOUNDO2", sizeof( magic ) ) )
      {
         if( ! leto_LocalUndoRecover( root ) || ! leto_JournalDeltaRetire() ) return HB_FALSE;
      }
   }
#endif
   if( ! restorejournal() ) return HB_FALSE;
   paths = ( char ( * )[ MAX_PATH ] ) calloc( TX_MAX_FILES, MAX_PATH );
   if( ! paths ) return HB_FALSE;
   enabled = HB_TRUE;
   return HB_TRUE;
}

#if defined( LETO_CLIENT_JOURNAL )
HB_BOOL leto_JournalDeltaBuild( char * path, size_t capacity )
{
   if( ! localmode || rootlock == INVALID_HANDLE_VALUE || ! path ||
       strlen( build ) + 1 > capacity ) return HB_FALSE;
   strcpy( path, build );
   return HB_TRUE;
}
HB_BOOL leto_JournalDeltaPublish( void )
{ return localmode && MoveFileExA( build, active, MOVEFILE_WRITE_THROUGH ) != 0; }
HB_BOOL leto_JournalDeltaRetire( void )
{
   return localmode && MoveFileExA( active, done, MOVEFILE_WRITE_THROUGH ) && removefile( done );
}
void leto_JournalDeltaCancel( void ) { if( localmode ) removefile( build ); }
#endif
HB_BOOL leto_JournalInit( const char * configured, HB_BOOL shareTables, HB_BOOL noSaveWA )
{
   const char * opt = getenv( "LETO_TX_RECOVERY" );
   return journalinit( configured, shareTables, noSaveWA, opt && ! strcmp( opt, "1" ) );
}
HB_BOOL leto_JournalInitLocal( const char * configured )
{
   if( rootlock != INVALID_HANDLE_VALUE ) return HB_FALSE;
   localmode = HB_TRUE;
   if( journalinit( configured, HB_FALSE, HB_TRUE, HB_TRUE ) ) return HB_TRUE;
   leto_JournalCloseLocal();
   return HB_FALSE;
}
void leto_JournalCloseLocal( void )
{
   if( ! localmode ) return;
   if( journal != INVALID_HANDLE_VALUE ) { CloseHandle( journal ); journal = INVALID_HANDLE_VALUE; }
   if( rootlock != INVALID_HANDLE_VALUE ) { CloseHandle( rootlock ); rootlock = INVALID_HANDLE_VALUE; }
   free( paths ); paths = NULL;
   npaths = 0;
   enabled = poisoned = sealed = localmode = HB_FALSE;
}
HB_BOOL leto_JournalRollbackLocal( void )
{
   HB_BOOL ok;
   if( ! localmode || ! sealed ) return HB_FALSE;
   ok = restorejournal();
   if( ok ) { sealed = poisoned = HB_FALSE; npaths = 0; }
   return ok;
}
HB_BOOL leto_JournalEnabled( void ) { return enabled; }
HB_BOOL leto_JournalEnter( HB_BOOL exclusive )
{
   if( enabled )
   {
      if( exclusive ) AcquireSRWLockExclusive( &txgate );
      else AcquireSRWLockShared( &txgate );
   }
   return ! poisoned;
}
void leto_JournalLeave( HB_BOOL exclusive )
{
   if( enabled )
   {
      if( exclusive )
      {
         if( sealed ) poisoned = HB_TRUE;
         else if( journal != INVALID_HANDLE_VALUE ) leto_JournalCancel();
         ReleaseSRWLockExclusive( &txgate );
      }
      else ReleaseSRWLockShared( &txgate );
   }
}
HB_BOOL leto_JournalBegin( void )
{
   DWORD zero = 0;
   if( ! enabled ) return HB_TRUE;
   if( poisoned || sealed ) return HB_FALSE;
   journal = CreateFileA( build, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   if( journal == INVALID_HANDLE_VALUE ) return HB_FALSE;
   npaths = 0;
   if( ! writeall( journal, txmagic, 8 ) || ! writeall( journal, &zero, sizeof( zero ) ) )
   { leto_JournalCancel(); return HB_FALSE; }
   return HB_TRUE;
}
HB_BOOL leto_JournalAdd( const char * path, HB_BOOL optional )
{
   char full[ MAX_PATH ];
   const char * rel;
   DWORD len, i, attr;
   HANDLE src;
   LARGE_INTEGER size;
   uint64_t hash, hashpos, end, left;
   BYTE buf[ 65536 ];
   if( ! enabled ) return HB_TRUE;
   if( ! path || strlen( path ) >= MAX_PATH ) return HB_FALSE;
   strcpy( full, path );
   for( i = 0; full[ i ]; ++i ) if( full[ i ] == '/' ) full[ i ] = '\\';
   attr = GetFileAttributesA( full );
   if( optional && attr == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND )
      return HB_TRUE;
   if( ! validpath( full ) || journal == INVALID_HANDLE_VALUE )
   {
      leto_writelog( NULL, -1, "ERROR transaction journal: invalid path %s (root %s)", full, root );
      return HB_FALSE;
   }
   for( i = 0; i < npaths; ++i ) if( ! _stricmp( paths[ i ], full ) ) return HB_TRUE;
   if( npaths >= TX_MAX_FILES ) return HB_FALSE;
   src = openfile( full, GENERIC_READ );
   if( src == INVALID_HANDLE_VALUE )
   {
      leto_writelog( NULL, -1, "ERROR transaction journal: open %s failed (%lu)", full, GetLastError() );
      return HB_FALSE;
   }
   if( ! GetFileSizeEx( src, &size ) || size.QuadPart < 0 )
   { CloseHandle( src ); return HB_FALSE; }
   rel = full + strlen( root ) + 1;
   len = ( DWORD ) strlen( rel );
   left = ( uint64_t ) size.QuadPart;
   hash = 0;
   if( ! writeall( journal, &len, sizeof( len ) ) || ! writeall( journal, rel, len ) ||
       ! writeall( journal, &left, sizeof( left ) ) || ! tellpos( journal, &hashpos ) ||
       ! writeall( journal, &hash, sizeof( hash ) ) ) goto fail;
   hash = UINT64_C( 14695981039346656037 );
   while( left )
   {
      DWORD part = left > sizeof( buf ) ? sizeof( buf ) : ( DWORD ) left;
      if( ! readall( src, buf, part ) || ! writeall( journal, buf, part ) ) goto fail;
      hash = hashbytes( hash, buf, part );
      left -= part;
   }
   hash ^= hashpath( rel );
   if( ! tellpos( journal, &end ) || ! seekto( journal, hashpos ) ||
       ! writeall( journal, &hash, sizeof( hash ) ) || ! seekto( journal, end ) ) goto fail;
   CloseHandle( src );
   strcpy( paths[ npaths++ ], full );
   return HB_TRUE;
fail:
   CloseHandle( src );
   return HB_FALSE;
}
HB_BOOL leto_JournalSeal( void )
{
   if( ! enabled ) return HB_TRUE;
   if( journal == INVALID_HANDLE_VALUE || ! npaths ||
       ! writeall( journal, txseal, 8 ) || ! seekto( journal, 8 ) ||
       ! writeall( journal, &npaths, sizeof( npaths ) ) || ! FlushFileBuffers( journal ) )
   {
      leto_writelog( NULL, -1, "ERROR transaction journal: seal failed (%lu)", GetLastError() );
      return HB_FALSE;
   }
   CloseHandle( journal ); journal = INVALID_HANDLE_VALUE;
   if( ! MoveFileExA( build, active, MOVEFILE_WRITE_THROUGH ) )
   {
      leto_writelog( NULL, -1, "ERROR transaction journal: publish failed (%lu)", GetLastError() );
      return HB_FALSE;
   }
   sealed = HB_TRUE;
   return HB_TRUE;
}
void leto_JournalCancel( void )
{
   if( ! enabled ) return;
   if( journal != INVALID_HANDLE_VALUE ) { CloseHandle( journal ); journal = INVALID_HANDLE_VALUE; }
   if( sealed || ! removefile( build ) ) poisoned = HB_TRUE;
   npaths = 0;
}
HB_BOOL leto_JournalFinish( HB_BOOL success )
{
   DWORD i;
   if( ! enabled ) return success;
   if( ! success ) { poisoned = HB_TRUE; return HB_FALSE; }
   for( i = 0; i < npaths; ++i )
   {
      HANDLE h = openfile( paths[ i ], GENERIC_WRITE );
      int ok = h != INVALID_HANDLE_VALUE && FlushFileBuffers( h );
      if( h != INVALID_HANDLE_VALUE ) CloseHandle( h );
      if( ! ok ) { poisoned = HB_TRUE; return HB_FALSE; }
   }
   if( ! MoveFileExA( active, done, MOVEFILE_WRITE_THROUGH ) )
   { poisoned = HB_TRUE; return HB_FALSE; }
   sealed = HB_FALSE;
   npaths = 0;
   if( ! removefile( done ) ) poisoned = HB_TRUE;
   return HB_TRUE;
}
#endif
