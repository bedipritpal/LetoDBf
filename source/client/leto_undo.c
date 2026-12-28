/* Experimental incremental undo for managed local files.
   Used by managed local SQL. The server keeps its separate journal. */
#if defined( __linux__ ) && !defined( _GNU_SOURCE )
#define _GNU_SOURCE
#endif
#include "leto_undo.h"
#if defined( __linux__ ) || defined( _WIN32 )
#if defined( _WIN32 )
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/file.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>

/* Journal handles are separate from the caller's locked data handles. */
#if defined( _WIN32 )
#define strdup _strdup
static HANDLE jhandle( int fd ) { return ( HANDLE ) _get_osfhandle( fd ); }
static int jopen( const char * path, int create )
{
   HANDLE h = CreateFileA( path, GENERIC_READ | GENERIC_WRITE,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
      create ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   int fd;
   if( h == INVALID_HANDLE_VALUE ) return -1;
   fd = _open_osfhandle( ( intptr_t ) h, _O_RDWR | _O_BINARY );
   if( fd < 0 ) CloseHandle( h );
   return fd;
}
static int jlock( int fd )
{
   OVERLAPPED ov;
   memset( &ov, 0, sizeof( ov ) );
   return LockFileEx( jhandle( fd ), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                      0, 1, 0, &ov ) != 0;
}
static int jinfo( HANDLE h, BY_HANDLE_FILE_INFORMATION * info )
{
   return GetFileInformationByHandle( h, info ) && info->nNumberOfLinks == 1 &&
          !( info->dwFileAttributes & ( FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT ) );
}
static int jvalid( int fd ) { BY_HANDLE_FILE_INFORMATION info; return jinfo( jhandle( fd ), &info ); }
static int jsize( int fd, uint64_t * size )
{
   LARGE_INTEGER n;
   if( ! GetFileSizeEx( jhandle( fd ), &n ) || n.QuadPart < 0 ) return 0;
   *size = ( uint64_t ) n.QuadPart; return 1;
}
static int jsame( int fd, const char * path )
{
   BY_HANDLE_FILE_INFORMATION a, b;
   HANDLE h = CreateFileA( path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL );
   int ok = h != INVALID_HANDLE_VALUE && jinfo( jhandle( fd ), &a ) && jinfo( h, &b ) &&
            a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
            a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
   if( h != INVALID_HANDLE_VALUE ) CloseHandle( h );
   return ok;
}
static int jread( int fd, void * p, size_t n ) { return _read( fd, p, ( unsigned ) n ); }
static int jwrite( int fd, const void * p, size_t n ) { return _write( fd, p, ( unsigned ) n ); }
static int jrewind( int fd ) { return _lseeki64( fd, 0, SEEK_SET ) >= 0; }
static int jflush( int fd ) { return FlushFileBuffers( jhandle( fd ) ) != 0; }
static void jclose( int fd ) { _close( fd ); }
static int jremove( const char * p ) { return DeleteFileA( p ) != 0; }
/* Publication is performed by MoveFileEx with MOVEFILE_WRITE_THROUGH. */
static int sync_parent( const char * p ) { ( void ) p; return 1; }
#else
static int jopen( const char * path, int create )
{
   return open( path, O_RDWR | O_CLOEXEC | O_NOFOLLOW | ( create ? O_CREAT | O_EXCL : 0 ), 0600 );
}
static int jlock( int fd ) { return flock( fd, LOCK_EX | LOCK_NB ) == 0; }
static int jvalid( int fd )
{
   struct stat st;
   return ! fstat( fd, &st ) && S_ISREG( st.st_mode ) && st.st_nlink == 1 &&
          st.st_uid == geteuid() && !( st.st_mode & 0077 );
}
static int jsize( int fd, uint64_t * size )
{
   struct stat st;
   if( fstat( fd, &st ) || st.st_size < 0 ) return 0;
   *size = ( uint64_t ) st.st_size; return 1;
}
static int jsame( int fd, const char * path )
{
   struct stat a, b;
   return ! fstat( fd, &a ) && ! lstat( path, &b ) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
static int jread( int fd, void * p, size_t n ) { return ( int ) read( fd, p, n ); }
static int jwrite( int fd, const void * p, size_t n ) { return ( int ) write( fd, p, n ); }
static int jrewind( int fd ) { return lseek( fd, 0, SEEK_SET ) >= 0; }
static int jflush( int fd ) { return fsync( fd ) == 0; }
static void jclose( int fd ) { close( fd ); }
static int jremove( const char * p ) { return unlink( p ) == 0; }
#endif

#define BLOCK 4096
#define FILES 32
#define NAME_MAXIMUM 4096
#define MAX_FILE_SIZE ( UINT64_C( 1 ) << 40 )
typedef struct
{
   leto_undo_io io;
   uint64_t size;
   unsigned char * seen;
   char * name;
   uint64_t device, object;
} undo_file;

struct leto_undo
{
   int fd, count, failed, finished, retain;
   undo_file files[ FILES ];
   char * path;
};
void leto_undo_retain( leto_undo * u ) { if( u ) u->retain = 1; }

/* The on-disk format uses little-endian integers and CRC-32. */
static void put64( unsigned char * p, uint64_t n )
{
   int i;
   for( i = 0; i < 8; ++i ) { p[i] = ( unsigned char ) n; n >>= 8; }
}
static uint64_t get64( const unsigned char * p )
{
   uint64_t n = 0;
   int i;
   for( i = 7; i >= 0; --i ) n = ( n << 8 ) | p[i];
   return n;
}
static uint32_t crc32bytes( const unsigned char * p, size_t n )
{
   uint32_t c = 0xffffffffU;
   size_t i;
   int j;
   for( i = 0; i < n; ++i )
   {
      c ^= p[i];
      for( j = 0; j < 8; ++j ) c = ( c >> 1 ) ^ ( ( 0U - ( c & 1U ) ) & 0xedb88320U );
   }
   return ~c;
}
static int write_all( int fd, const void * buf, size_t n )
{
   const unsigned char * p = ( const unsigned char * ) buf;
   while( n )
   {
      int r = jwrite( fd, p, n );
      if( r < 0 && errno == EINTR ) continue;
      if( r <= 0 ) return 0;
      p += r; n -= ( size_t ) r;
   }
   return 1;
}
static int read_all( int fd, void * buf, size_t n )
{
   unsigned char * p = ( unsigned char * ) buf;
   while( n )
   {
      int r = jread( fd, p, n );
      if( r < 0 && errno == EINTR ) continue;
      if( r <= 0 ) return 0;
      p += r; n -= ( size_t ) r;
   }
   return 1;
}
#if ! defined( _WIN32 )
static int sync_parent( const char * path )
{
   char * copy = strdup( path ), * slash;
   int fd, ok;
   if( ! copy ) return 0;
   slash = strrchr( copy, '/' );
   if( slash ) { if( slash == copy ) slash[1] = 0; else *slash = 0; }
   else { free( copy ); copy = strdup( "." ); if( ! copy ) return 0; }
   fd = open( copy, O_RDONLY | O_DIRECTORY | O_CLOEXEC );
   free( copy );
   if( fd < 0 ) return 0;
   ok = fsync( fd ) == 0;
   close( fd );
   return ok;
}
#endif
/* Record = type, file id, offset, payload length, payload, checksum. */
static int record( leto_undo * u, unsigned char type, int id, uint64_t offset,
                   const void * data, size_t len )
{
   unsigned char buf[ 18 + BLOCK + NAME_MAXIMUM + 4 ];
   uint32_t crc;
   size_t total = 18 + len;
   if( u->failed || u->finished || len > NAME_MAXIMUM ) return 0;
   buf[0] = type; buf[1] = ( unsigned char ) id;
   put64( buf + 2, offset ); put64( buf + 10, len );
   if( len ) memcpy( buf + 18, data, len );
   crc = crc32bytes( buf, total );
   buf[total++] = ( unsigned char ) crc;
   buf[total++] = ( unsigned char ) ( crc >> 8 );
   buf[total++] = ( unsigned char ) ( crc >> 16 );
   buf[total++] = ( unsigned char ) ( crc >> 24 );
   if( ! write_all( u->fd, buf, total ) ) { u->failed = 1; return 0; }
   return 1;
}
static int sync_journal( leto_undo * u )
{
   if( ! jflush( u->fd ) ) { u->failed = 1; return 0; }
   return 1;
}
leto_undo * leto_undo_begin( const char * path )
{
   leto_undo * u;
   if( ! path || ! *path ) return NULL;
   u = ( leto_undo * ) calloc( 1, sizeof( *u ) );
   if( ! u ) return NULL;
   u->path = strdup( path );
   if( ! u->path ) { free( u ); return NULL; }
   u->fd = jopen( path, 1 );
   if( u->fd < 0 ) { free( u->path ); free( u ); return NULL; }
   if( ! jvalid( u->fd ) || ! jlock( u->fd ) ||
       ! write_all( u->fd, "LETOUNDO2", 9 ) || ! jflush( u->fd ) || ! sync_parent( path ) )
   {
      jclose( u->fd ); jremove( path ); free( u->path ); free( u ); return NULL;
   }
   return u;
}
int leto_undo_add( leto_undo * u, const char * name, uint64_t size, const leto_undo_io * io )
{
   undo_file * f;
   unsigned char payload[ NAME_MAXIMUM ];
   uint64_t device, object;
   size_t name_len;
   uint64_t blocks = size / BLOCK + ( size % BLOCK != 0 ), bytes = blocks / 8 + ( blocks % 8 != 0 );
   int id, i;
   if( ! u || ! name || ! *name || strlen( name ) > NAME_MAXIMUM ||
       ! io || ! io->read_at || ! io->write_at || ! io->truncate || ! io->sync || ! io->identify ||
       u->count >= FILES || size > MAX_FILE_SIZE || bytes > SIZE_MAX ||
       u->failed || u->finished ) return -1;
   name_len = strlen( name );
   if( name_len > sizeof( payload ) - 16 || ! io->identify( io->context, &device, &object ) ) return -1;
   for( i = 0; i < u->count; ++i )
      if( u->files[i].device == device && u->files[i].object == object ) return -1;
   put64( payload, device ); put64( payload + 8, object );
   memcpy( payload + 16, name, name_len );
   id = u->count;
   f = &u->files[id];
   f->seen = ( unsigned char * ) calloc( bytes ? ( size_t ) bytes : 1, 1 );
   if( ! f->seen ) return -1;
   f->io = *io; f->size = size; f->device = device; f->object = object;
   if( ! record( u, 'F', id, size, payload, name_len + 16 ) || ! sync_journal( u ) )
   { free( f->seen ); f->seen = NULL; return -1; }
   ++u->count;
   return id;
}
int leto_undo_capture( leto_undo * u, int id, uint64_t offset, uint64_t length )
{
   undo_file * f;
   uint64_t end, block, last;
   int changed = 0;
   unsigned char data[BLOCK];
   if( ! u || id < 0 || id >= u->count || u->failed || u->finished ) return 0;
   f = &u->files[id];
   if( ! length || offset >= f->size ) return 1;
   end = length > f->size - offset ? f->size : offset + length;
   last = ( end - 1 ) / BLOCK;
   for( block = offset / BLOCK; block <= last; ++block )
   {
      uint64_t pos = block * BLOCK;
      size_t n = f->size - pos < BLOCK ? ( size_t ) ( f->size - pos ) : BLOCK;
      unsigned char mask = ( unsigned char ) ( 1U << ( block % 8 ) );
      if( !( f->seen[block / 8] & mask ) )
      {
         if( ! f->io.read_at( f->io.context, pos, data, n ) ||
             ! record( u, 'B', id, pos, data, n ) ) { u->failed = 1; return 0; }
         f->seen[block / 8] |= mask;
         changed = 1;
      }
   }
   return ! changed || sync_journal( u );
}
/* Validate the complete journal before restoring any data. A torn tail
   remains on disk for the recovery implementation to handle. */
static int replay( leto_undo * u, int apply )
{
   unsigned char magic[9], buf[18 + NAME_MAXIMUM + 4], tail[4];
   if( ! jrewind( u->fd ) || ! read_all( u->fd, magic, 9 ) ||
       memcmp( magic, "LETOUNDO2", 9 ) ) return 0;
   for( ;; )
   {
      int r = jread( u->fd, buf, 1 );
      uint64_t offset, len;
      uint32_t crc, expected;
      int id;
      if( r == 0 ) return 1;
      if( r < 0 || ! read_all( u->fd, buf + 1, 17 ) ) return 0;
      id = buf[1]; offset = get64( buf + 2 ); len = get64( buf + 10 );
      if( id >= u->count || len > NAME_MAXIMUM ||
          ! read_all( u->fd, buf + 18, ( size_t ) len ) || ! read_all( u->fd, tail, 4 ) ) return 0;
      crc = crc32bytes( buf, 18 + ( size_t ) len );
      expected = ( uint32_t ) tail[0] | ( ( uint32_t ) tail[1] << 8 ) |
                 ( ( uint32_t ) tail[2] << 16 ) | ( ( uint32_t ) tail[3] << 24 );
      if( crc != expected ) return 0;
      if( buf[0] == 'F' ) { if( offset != u->files[id].size || len < 17 ) return 0; }
      else if( buf[0] == 'B' )
      {
         if( ! len || len > BLOCK || offset > u->files[id].size ||
             len > u->files[id].size - offset ) return 0;
         if( apply && ! u->files[id].io.write_at( u->files[id].io.context, offset, buf + 18, ( size_t ) len ) ) return 0;
      }
      else return 0;
   }
}
static int retire( leto_undo * u )
{
   u->finished = 1;
   if( u->retain ) return 1;
   if( ! jsame( u->fd, u->path ) ) return 0;
   return jremove( u->path ) && sync_parent( u->path );
}
int leto_undo_rollback( leto_undo * u )
{
   int i;
   if( ! u || u->finished || u->failed || ! replay( u, 0 ) || ! replay( u, 1 ) ) return 0;
   for( i = 0; i < u->count; ++i )
      if( ! u->files[i].io.truncate( u->files[i].io.context, u->files[i].size ) ||
          ! u->files[i].io.sync( u->files[i].io.context ) ) return 0;
   return retire( u );
}
int leto_undo_commit( leto_undo * u )
{
   int i;
   if( ! u || ! u->count || u->failed || u->finished ) return 0;
   for( i = 0; i < u->count; ++i )
      if( ! u->files[i].io.sync( u->files[i].io.context ) ) return 0;
   /* The durable decision precedes journal removal. A future recovery
      reader must recognize C and must never undo a committed journal. */
   if( ! record( u, 'C', 0, 0, NULL, 0 ) || ! sync_journal( u ) ) return 0;
   u->finished = 1;
   ( void ) retire( u );
   return 1;
}

/* Scan twice: first validate the complete durable prefix and all identities,
   then replay. An incomplete final record could not have authorized a write.
   A complete record with a bad checksum is never treated as a torn tail. */
static int recovery_scan( leto_undo * u, int apply, int * committed )
{
   unsigned char magic[9], buf[18 + NAME_MAXIMUM], tail[4];
   uint64_t size, remaining;
   int count = 0;
   if( ! jsize( u->fd, &size ) || size < 9 ||
       ! jrewind( u->fd ) || ! read_all( u->fd, magic, 9 ) ||
       memcmp( magic, "LETOUNDO2", 9 ) ) return 0;
   remaining = size - 9;
   *committed = 0;
   while( remaining )
   {
      uint64_t offset, len;
      uint32_t crc, expected;
      int id, type;
      undo_file * f;
      if( remaining < 18 ) break;
      if( ! read_all( u->fd, buf, 18 ) ) return 0;
      remaining -= 18;
      type = buf[0]; id = buf[1]; offset = get64( buf + 2 ); len = get64( buf + 10 );
      if( ( type != 'F' && type != 'B' && type != 'C' ) || len > NAME_MAXIMUM ||
          id >= FILES ) return 0;
      if( remaining < len + 4 ) break;
      if( ! read_all( u->fd, buf + 18, ( size_t ) len ) || ! read_all( u->fd, tail, 4 ) ) return 0;
      remaining -= len + 4;
      crc = crc32bytes( buf, 18 + ( size_t ) len );
      expected = ( uint32_t ) tail[0] | ( ( uint32_t ) tail[1] << 8 ) |
                 ( ( uint32_t ) tail[2] << 16 ) | ( ( uint32_t ) tail[3] << 24 );
      if( crc != expected ) return 0;
      if( type == 'F' )
      {
         uint64_t blocks, bytes;
         if( id != count || len <= 16 || offset > MAX_FILE_SIZE ||
             memchr( buf + 34, 0, ( size_t ) len - 16 ) ) return 0;
         f = &u->files[id];
         if( ! apply )
         {
            int i;
            for( i = 0; i < count; ++i )
               if( u->files[i].device == get64( buf + 18 ) &&
                   u->files[i].object == get64( buf + 26 ) ) return 0;
            f->device = get64( buf + 18 ); f->object = get64( buf + 26 ); f->size = offset;
            f->name = ( char * ) malloc( ( size_t ) len - 16 + 1 );
            if( ! f->name ) return 0;
            u->count = count + 1;
            memcpy( f->name, buf + 34, ( size_t ) len - 16 );
            f->name[len - 16] = 0;
            blocks = offset / BLOCK + ( offset % BLOCK != 0 );
            bytes = blocks / 8 + ( blocks % 8 != 0 );
            if( bytes > SIZE_MAX ) return 0;
            f->seen = ( unsigned char * ) calloc( bytes ? ( size_t ) bytes : 1, 1 );
            if( ! f->seen ) return 0;
         }
         else if( f->size != offset || f->device != get64( buf + 18 ) ||
                  f->object != get64( buf + 26 ) || strlen( f->name ) != len - 16 ||
                  memcmp( f->name, buf + 34, ( size_t ) len - 16 ) ) return 0;
         ++count;
      }
      else if( type == 'B' )
      {
         uint64_t block, expected_len;
         unsigned char mask;
         if( id >= count ) return 0;
         f = &u->files[id];
         if( offset % BLOCK || offset >= f->size ) return 0;
         expected_len = f->size - offset < BLOCK ? f->size - offset : BLOCK;
         if( len != expected_len ) return 0;
         block = offset / BLOCK; mask = ( unsigned char ) ( 1U << ( block % 8 ) );
         if( ! apply )
         {
            if( f->seen[block / 8] & mask ) return 0;
            f->seen[block / 8] |= mask;
         }
         else if( ! f->io.write_at( f->io.context, offset, buf + 18, ( size_t ) len ) ) return 0;
      }
      else
      {
         if( ! count || id || offset || len || remaining ) return 0;
         *committed = 1;
         return 1;
      }
   }
   return ! apply || count == u->count;
}

static int recover( const char * path, leto_undo_resolve resolve,
                    leto_undo_release release, void * context, int retain )
{
   leto_undo * u;
   int i, ok = 0, committed = 0, second = 0, opened = 0;
   if( ! path || ! resolve || ! release ) return 0;
   u = ( leto_undo * ) calloc( 1, sizeof( *u ) );
   if( ! u ) return 0;
   u->fd = -1;
   u->retain = retain;
   u->path = strdup( path );
   if( ! u->path ) goto done;
   u->fd = jopen( path, 0 );
   if( u->fd < 0 || ! jvalid( u->fd ) || ! jlock( u->fd ) ) goto done;
   if( ! recovery_scan( u, 0, &committed ) ) goto done;
   if( ! committed )
   {
      for( i = 0; i < u->count; ++i )
      {
         uint64_t device, object;
         leto_undo_io * io = &u->files[i].io;
         if( ! resolve( context, u->files[i].name, io ) ) goto done;
         ++opened;
         if( ! io->read_at || ! io->write_at || ! io->truncate || ! io->sync ||
             ! io->identify || ! io->identify( io->context, &device, &object ) ||
             device != u->files[i].device || object != u->files[i].object ) goto done;
      }
      if( ! recovery_scan( u, 1, &second ) || second ) goto done;
      for( i = 0; i < u->count; ++i )
      {
         leto_undo_io * io = &u->files[i].io;
         if( ! io->truncate( io->context, u->files[i].size ) || ! io->sync( io->context ) ) goto done;
      }
   }
   ok = retire( u );
done:
   for( i = 0; i < opened; ++i ) release( context, &u->files[i].io );
   if( u->fd >= 0 ) jclose( u->fd );
   for( i = 0; i < u->count; ++i ) { free( u->files[i].seen ); free( u->files[i].name ); }
   free( u->path ); free( u );
   return ok;
}
int leto_undo_recover( const char * path, leto_undo_resolve resolve,
                       leto_undo_release release, void * context )
{ return recover( path, resolve, release, context, 0 ); }
int leto_undo_recover_retained( const char * path, leto_undo_resolve resolve,
                                leto_undo_release release, void * context )
{ return recover( path, resolve, release, context, 1 ); }
void leto_undo_close( leto_undo * u )
{
   int i;
   if( ! u ) return;
   jclose( u->fd );
   for( i = 0; i < u->count; ++i ) { free( u->files[i].seen ); free( u->files[i].name ); }
   free( u->path ); free( u );
}
#else
/* Unsupported platforms fail closed. */
leto_undo * leto_undo_begin( const char * p ) { ( void ) p; return NULL; }
void leto_undo_retain( leto_undo * u ) { ( void ) u; }
int leto_undo_add( leto_undo * u, const char * n, uint64_t s, const leto_undo_io * i )
{ ( void ) u; ( void ) n; ( void ) s; ( void ) i; return -1; }
int leto_undo_capture( leto_undo * u, int i, uint64_t o, uint64_t n )
{ ( void ) u; ( void ) i; ( void ) o; ( void ) n; return 0; }
int leto_undo_commit( leto_undo * u ) { ( void ) u; return 0; }
int leto_undo_rollback( leto_undo * u ) { ( void ) u; return 0; }
int leto_undo_recover( const char * p, leto_undo_resolve r, leto_undo_release f, void * c )
{ ( void ) p; ( void ) r; ( void ) f; ( void ) c; return 0; }
int leto_undo_recover_retained( const char * p, leto_undo_resolve r, leto_undo_release f, void * c )
{ ( void ) p; ( void ) r; ( void ) f; ( void ) c; return 0; }
void leto_undo_close( leto_undo * u ) { ( void ) u; }
#endif
