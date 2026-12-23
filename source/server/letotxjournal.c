/* Physical undo journal for server-owned DBF files on Linux.
   The caller serializes requests while this optional mode is enabled.
   Recovery runs before the server accepts connections. */
#if defined( __linux__ ) && ! defined( _GNU_SOURCE )
#define _GNU_SOURCE
#endif
#include "letotxjournal.h"
#include "hbthread.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined( __linux__ )
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <inttypes.h>

#define BUILD ".letodb-tx-build"
#define ACTIVE ".letodb-tx-active"
#define DONE ".letodb-tx-done"
#define MAX_FILES 4096
static int rootfd = -1, buildfd = -1;
static char rootpath[ PATH_MAX ];
static HB_BOOL enabled = HB_FALSE, poisoned = HB_FALSE, sealed = HB_FALSE;
static pthread_rwlock_t journalGate = PTHREAD_RWLOCK_INITIALIZER;
static char ** files;
static size_t count;
static uint64_t hashes[ MAX_FILES ];

static int writeall( int fd, const void * data, size_t len )
{
   const char * p = ( const char * ) data;
   while( len )
   {
      ssize_t n = write( fd, p, len );
      if( n < 0 && errno == EINTR ) continue;
      if( n <= 0 ) return 0;
      p += n; len -= ( size_t ) n;
   }
   return 1;
}

static int copyfd( int from, int to, uint64_t * hash )
{
   char buf[ 65536 ];
   uint64_t h = UINT64_C( 14695981039346656037 );
   for( ;; )
   {
      ssize_t n = read( from, buf, sizeof( buf ) );
      if( n < 0 && errno == EINTR ) continue;
      if( n < 0 ) return 0;
      if( n == 0 )
      {
         if( hash ) *hash = h;
         return fsync( to ) == 0;
      }
      if( hash )
      {
         ssize_t i;
         for( i = 0; i < n; ++i )
            h = ( h ^ ( unsigned char ) buf[ i ] ) * UINT64_C( 1099511628211 );
      }
      if( ! writeall( to, buf, ( size_t ) n ) ) return 0;
   }
}

static int verifyhash( int fd, uint64_t expected )
{
   char buf[ 65536 ];
   uint64_t h = UINT64_C( 14695981039346656037 );
   for( ;; )
   {
      ssize_t n = read( fd, buf, sizeof( buf ) ), i;
      if( n < 0 && errno == EINTR ) continue;
      if( n < 0 ) return 0;
      if( ! n ) return h == expected && lseek( fd, 0, SEEK_SET ) == 0;
      for( i = 0; i < n; ++i )
         h = ( h ^ ( unsigned char ) buf[ i ] ) * UINT64_C( 1099511628211 );
   }
}

static int readexact( int fd, char * buf, size_t size )
{
   while( size )
   {
      ssize_t n = read( fd, buf, size );
      if( n < 0 && errno == EINTR ) continue;
      if( n <= 0 ) return 0;
      buf += n; size -= ( size_t ) n;
   }
   return 1;
}

static uint64_t pathhash( const char * path )
{
   uint64_t h = UINT64_C( 14695981039346656037 );
   while( *path )
      h = ( h ^ ( unsigned char ) *path++ ) * UINT64_C( 1099511628211 );
   return h;
}

/* Only canonical regular files below the configured root are journaled.
   Restore revalidates every manifest path before opening it. */
static int relativepath( const char * path, char * rel )
{
   char resolved[ PATH_MAX ];
   size_t n = strlen( rootpath );
   if( ! path || ! realpath( path, resolved ) ||
       strncmp( resolved, rootpath, n ) || resolved[ n ] != '/' ||
       ! resolved[ n + 1 ] )
      return 0;
   strcpy( rel, resolved + n + 1 );
   return 1;
}

/* Walk each component without following symlinks. */
static int openrelative( const char * rel, int flags )
{
   char path[ PATH_MAX ], * p, * next;
   int dir = dup( rootfd ), fd = -1;
   if( dir < 0 || ! rel || ! *rel || strlen( rel ) >= sizeof( path ) )
   { if( dir >= 0 ) close( dir ); return -1; }
   strcpy( path, rel );
   p = path;
   while( p )
   {
      next = strchr( p, '/' );
      if( next ) *next++ = 0;
      if( ! *p || ! strcmp( p, "." ) || ! strcmp( p, ".." ) ) break;
      if( next )
      {
         fd = openat( dir, p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC );
         close( dir );
         if( fd < 0 ) return -1;
         dir = fd; fd = -1;
      }
      else
         fd = openat( dir, p, flags | O_NOFOLLOW | O_CLOEXEC );
      p = next;
   }
   close( dir );
   if( fd >= 0 )
   {
      struct stat st;
      if( fstat( fd, &st ) || ! S_ISREG( st.st_mode ) )
      { close( fd ); fd = -1; }
   }
   return fd;
}

/* Journal directories contain only numbered snapshots and a manifest. */
static int cleandir( const char * name )
{
   int fd = openat( rootfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC );
   DIR * dir;
   struct dirent * e;
   struct stat st;
   int ok = 1;
   if( fd < 0 ) return errno == ENOENT;
   if( fstat( fd, &st ) || st.st_uid != geteuid() || ( st.st_mode & 0077 ) )
   { close( fd ); return 0; }
   dir = fdopendir( fd );
   if( ! dir ) { close( fd ); return 0; }
   /* Never delete unexpected entries from a directory with a reserved name. */
   while( ( e = readdir( dir ) ) != NULL )
   {
      const char * p = e->d_name;
      if( ! strcmp( p, "." ) || ! strcmp( p, ".." ) ) continue;
      if( strcmp( p, "manifest" ) )
      {
         while( *p >= '0' && *p <= '9' ) ++p;
         if( *p || ! *e->d_name ) { ok = 0; break; }
      }
      if( fstatat( fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW ) || ! S_ISREG( st.st_mode ) )
      { ok = 0; break; }
   }
   if( ! ok ) { closedir( dir ); return 0; }
   rewinddir( dir );
   while( ( e = readdir( dir ) ) != NULL )
   {
      if( ! strcmp( e->d_name, "." ) || ! strcmp( e->d_name, ".." ) ) continue;
      if( unlinkat( fd, e->d_name, 0 ) ) { ok = 0; break; }
   }
   closedir( dir );
   return ok && unlinkat( rootfd, name, AT_REMOVEDIR ) == 0 && fsync( rootfd ) == 0;
}

static void freefiles( void )
{
   size_t i;
   for( i = 0; i < count; ++i ) free( files[ i ] );
   free( files ); files = NULL; count = 0;
}

/* Manifest: NUL-terminated path and 16 hexadecimal checksum digits per snapshot.
   The directory is published only after all snapshots and the manifest
   have been synchronized. */
static int restore( void )
{
   int dir = openat( rootfd, ACTIVE, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC );
   int manifest, ok = 1;
   struct stat directory;
   size_t i = 0, used = 0;
   char path[ PATH_MAX ], c;
   if( dir < 0 ) return errno == ENOENT;
   if( fstat( dir, &directory ) || directory.st_uid != geteuid() || ( directory.st_mode & 0077 ) )
   { close( dir ); return 0; }
   manifest = openat( dir, "manifest", O_RDONLY | O_NOFOLLOW | O_CLOEXEC );
   if( manifest < 0 ) { close( dir ); return 0; } /* read entire manifest before changing data */
   while( ok )
   {
      ssize_t n = read( manifest, &c, 1 );
      if( n < 0 && errno == EINTR ) continue;
      if( n < 0 ) { ok = 0; break; }
      if( ! n ) { if( used ) ok = 0; break; }
      if( used >= sizeof( path ) || i >= MAX_FILES ) { ok = 0; break; }
      path[ used++ ] = c;
      if( ! c )
      {
         char name[ 32 ], checksum[ 17 ], * end;
         uint64_t expected;
         int src, dst;
         struct stat st;
         if( used <= 1 ) { ok = 0; break; }
         if( ! readexact( manifest, checksum, 16 ) ) { ok = 0; break; }
         checksum[ 16 ] = 0;
         if( strspn( checksum, "0123456789abcdef" ) != 16 ) { ok = 0; break; }
         expected = ( uint64_t ) strtoull( checksum, &end, 16 ) ^ pathhash( path );
         if( *end ) { ok = 0; break; }
         snprintf( name, sizeof( name ), "%zu", i++ );
         src = openat( dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC );
         dst = openrelative( path, O_WRONLY );
         if( src < 0 || fstat( src, &st ) || ! S_ISREG( st.st_mode ) ||
             ! verifyhash( src, expected ) || dst < 0 || ftruncate( dst, 0 ) ||
             ! copyfd( src, dst, NULL ) )
            ok = 0;
         if( src >= 0 ) close( src );
         if( dst >= 0 ) close( dst );
         used = 0;
      }
   }
   close( manifest ); close( dir );
   if( ! ok || ! i ) return 0;
   if( renameat( rootfd, ACTIVE, rootfd, DONE ) || fsync( rootfd ) ) return 0;
   return cleandir( DONE );
}

HB_BOOL leto_JournalInit( const char * root, HB_BOOL shareTables, HB_BOOL noSaveWA )
{
   const char * opt = getenv( "LETO_TX_RECOVERY" );
   HB_BOOL requested = opt && ! strcmp( opt, "1" );
   if( ! root || ! *root || ! realpath( root, rootpath ) || ! strcmp( rootpath, "/" ) )
      return ! requested;
   if( requested && ( shareTables || ! noSaveWA ) ) return HB_FALSE;
   rootfd = open( rootpath, O_RDONLY | O_DIRECTORY | O_CLOEXEC );
   if( rootfd < 0 ) return HB_FALSE;
   /* Other LetoDBf instances sharing this root hold a shared directory lock.
      Recovery requires exclusive ownership for the server's lifetime. */
   if( flock( rootfd, ( requested ? LOCK_EX : LOCK_SH ) | LOCK_NB ) ) return HB_FALSE;
   if( ! requested )
   {
      struct stat st;
      return fstatat( rootfd, ACTIVE, &st, AT_SYMLINK_NOFOLLOW ) != 0 && errno == ENOENT;
   }
   if( ! cleandir( BUILD ) || ! cleandir( DONE ) || ! restore() ) return HB_FALSE;
   files = ( char ** ) calloc( MAX_FILES, sizeof( char * ) );
   if( ! files ) return HB_FALSE;
   enabled = HB_TRUE;
   return HB_TRUE;
}

HB_BOOL leto_JournalEnabled( void ) { return enabled; }
HB_BOOL leto_JournalEnter( HB_BOOL exclusive )
{
   if( enabled )
   {
      if( exclusive ) pthread_rwlock_wrlock( &journalGate );
      else pthread_rwlock_rdlock( &journalGate );
   }
   return ! poisoned;
}
void leto_JournalLeave( HB_BOOL exclusive )
{
   ( void ) exclusive;
   if( enabled )
   {
      /* An exception escaped after publication. Require restart and recovery. */
      if( sealed ) poisoned = HB_TRUE;
      else if( buildfd >= 0 ) leto_JournalCancel();
      pthread_rwlock_unlock( &journalGate );
   }
}
HB_BOOL leto_JournalBegin( void )
{
   if( ! enabled ) return HB_TRUE;
   if( ! files )
      files = ( char ** ) calloc( MAX_FILES, sizeof( char * ) );
   if( ! files ) return HB_FALSE;
   if( poisoned || mkdirat( rootfd, BUILD, 0700 ) ) return HB_FALSE;
   buildfd = openat( rootfd, BUILD, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC );
   if( buildfd < 0 ) { cleandir( BUILD ); return HB_FALSE; }
   return HB_TRUE;
}
HB_BOOL leto_JournalAdd( const char * path, HB_BOOL optional )
{
   char rel[ PATH_MAX ], name[ 32 ];
   int src, dst;
   size_t i;
   if( ! enabled ) return HB_TRUE;
   if( optional && path && access( path, F_OK ) && errno == ENOENT ) return HB_TRUE;
   if( buildfd < 0 || ! relativepath( path, rel ) ) return HB_FALSE;
   for( i = 0; i < count; ++i ) if( ! strcmp( files[ i ], rel ) ) return HB_TRUE;
   if( count >= MAX_FILES ) return HB_FALSE;
   src = openrelative( rel, O_RDONLY );
   if( src < 0 ) return HB_FALSE;
   snprintf( name, sizeof( name ), "%zu", count );
   dst = openat( buildfd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600 );
   if( dst < 0 || ! copyfd( src, dst, &hashes[ count ] ) )
   { if( dst >= 0 ) close( dst ); close( src ); return HB_FALSE; }
   close( src ); close( dst );
   files[ count ] = strdup( rel );
   if( ! files[ count ] ) return HB_FALSE;
   ++count;
   return HB_TRUE;
}
HB_BOOL leto_JournalSeal( void )
{
   int fd, ok = 1;
   size_t i;
   if( ! enabled ) return HB_TRUE;
   if( ! count || buildfd < 0 ) return HB_FALSE;
   fd = openat( buildfd, "manifest", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600 );
   if( fd < 0 ) return HB_FALSE;
   for( i = 0; i < count && ok; ++i )
   {
      char checksum[ 17 ];
      snprintf( checksum, sizeof( checksum ), "%016" PRIx64, hashes[ i ] ^ pathhash( files[ i ] ) );
      ok = writeall( fd, files[ i ], strlen( files[ i ] ) + 1 ) &&
           writeall( fd, checksum, 16 );
   }
   if( fsync( fd ) ) ok = 0;
   close( fd );
   if( fsync( buildfd ) ) ok = 0;
   close( buildfd ); buildfd = -1;
   if( ! ok || renameat( rootfd, BUILD, rootfd, ACTIVE ) ) return HB_FALSE;
   sealed = HB_TRUE;
   if( fsync( rootfd ) ) { poisoned = HB_TRUE; return HB_FALSE; }
   return HB_TRUE;
}
void leto_JournalCancel( void )
{
   if( ! enabled ) return;
   if( buildfd >= 0 ) { close( buildfd ); buildfd = -1; }
   if( sealed ) poisoned = HB_TRUE;
   else if( ! cleandir( BUILD ) ) poisoned = HB_TRUE;
   freefiles();
}
HB_BOOL leto_JournalFinish( HB_BOOL success )
{
   size_t i;
   if( ! enabled ) return success;
   if( ! success ) { poisoned = HB_TRUE; freefiles(); return HB_FALSE; }
   for( i = 0; i < count; ++i )
   {
      int fd = openrelative( files[ i ], O_RDWR );
      if( fd < 0 || fsync( fd ) )
      { if( fd >= 0 ) close( fd ); poisoned = HB_TRUE; freefiles(); return HB_FALSE; }
      close( fd );
   }
   if( renameat( rootfd, ACTIVE, rootfd, DONE ) || fsync( rootfd ) )
   { poisoned = HB_TRUE; freefiles(); return HB_FALSE; }
   sealed = HB_FALSE;
   freefiles();
   /* The commit is durable even if deleting the retired journal fails. */
   if( ! cleandir( DONE ) ) poisoned = HB_TRUE;
   return HB_TRUE;
}
#elif ! defined( HB_OS_WIN )
HB_BOOL leto_JournalInit( const char * root, HB_BOOL shareTables, HB_BOOL noSaveWA )
{ ( void ) root; ( void ) shareTables; ( void ) noSaveWA; return getenv( "LETO_TX_RECOVERY" ) == NULL || strcmp( getenv( "LETO_TX_RECOVERY" ), "1" ); }
HB_BOOL leto_JournalEnabled( void ) { return HB_FALSE; }
HB_BOOL leto_JournalEnter( HB_BOOL exclusive ) { ( void ) exclusive; return HB_TRUE; }
void leto_JournalLeave( HB_BOOL exclusive ) { ( void ) exclusive; }
HB_BOOL leto_JournalBegin( void ) { return HB_TRUE; }
HB_BOOL leto_JournalAdd( const char * path, HB_BOOL optional ) { ( void ) path; ( void ) optional; return HB_TRUE; }
HB_BOOL leto_JournalSeal( void ) { return HB_TRUE; }
void leto_JournalCancel( void ) {}
HB_BOOL leto_JournalFinish( HB_BOOL success ) { return success; }
#endif
