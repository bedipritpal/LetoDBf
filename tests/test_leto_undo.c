/* Disposable Linux test of the standalone incremental undo engine. */
#define _GNU_SOURCE
#include "leto_undo.h"
#include <assert.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

static int rd( void * c, uint64_t o, void * p, size_t n )
{ return pread( *( int * ) c, p, n, ( off_t ) o ) == ( ssize_t ) n; }
static int crash_after_writes = -1;
static int wr( void * c, uint64_t o, const void * p, size_t n )
{
   if( crash_after_writes == 0 ) _exit( 77 );
   if( crash_after_writes > 0 ) --crash_after_writes;
   return pwrite( *( int * ) c, p, n, ( off_t ) o ) == ( ssize_t ) n;
}
static int trunc_data( void * c, uint64_t n )
{ return ftruncate( *( int * ) c, ( off_t ) n ) == 0; }
static int sync_data( void * c ) { return fsync( *( int * ) c ) == 0; }
static int identify( void * c, uint64_t * device, uint64_t * object )
{
   struct stat st;
   if( fstat( *( int * ) c, &st ) ) return 0;
   *device = ( uint64_t ) st.st_dev; *object = ( uint64_t ) st.st_ino;
   return 1;
}
typedef struct { const char * a; const char * b; } allowed;
static int resolve_file( void * c, const char * path, leto_undo_io * io )
{
   allowed * roots = ( allowed * ) c;
   struct stat st;
   int * fd;
   if( strcmp( path, roots->a ) && strcmp( path, roots->b ) ) return 0;
   fd = ( int * ) malloc( sizeof( int ) );
   if( ! fd ) return 0;
   *fd = open( path, O_RDWR | O_NOFOLLOW | O_CLOEXEC );
   if( *fd < 0 || fstat( *fd, &st ) || ! S_ISREG( st.st_mode ) || st.st_nlink != 1 )
   {
      if( *fd >= 0 ) close( *fd );
      free( fd ); return 0;
   }
   *io = ( leto_undo_io ) { fd, rd, wr, trunc_data, sync_data, identify };
   return 1;
}
static void release_file( void * c, leto_undo_io * io )
{
   ( void ) c;
   close( *( int * ) io->context ); free( io->context );
}
int main( int argc, char ** argv )
{
   char data[8192], verify[8192], a[4096], b[4096], journal[4096];
   struct stat st;
   int fd, id, i;
   leto_undo * u;
   leto_undo_io io = { &fd, rd, wr, trunc_data, sync_data, identify };
   assert( argc == 2 );
   assert( snprintf( a, sizeof a, "%s/a", argv[1] ) < ( int ) sizeof a );
   assert( snprintf( b, sizeof b, "%s/b", argv[1] ) < ( int ) sizeof b );
   assert( snprintf( journal, sizeof journal, "%s/undo", argv[1] ) < ( int ) sizeof journal );
   for( i = 0; i < ( int ) sizeof data; ++i ) data[i] = ( char ) ( i % 127 );
   fd = open( a, O_CREAT | O_EXCL | O_RDWR, 0600 );
   assert( fd >= 0 && wr( &fd, 0, data, sizeof data ) );
   u = leto_undo_begin( journal );
   assert( u && ( id = leto_undo_add( u, a, sizeof data, &io ) ) == 0 );
   assert( leto_undo_capture( u, id, 100, 20 ) );
   assert( stat( journal, &st ) == 0 );
   {
      off_t size = st.st_size;
      assert( leto_undo_capture( u, id, 110, 40 ) );
      assert( stat( journal, &st ) == 0 && st.st_size == size );
   }
   assert( wr( &fd, 100, "changed", 7 ) );
   assert( leto_undo_capture( u, id, 5000, sizeof data - 5000 ) );
   assert( trunc_data( &fd, 5000 ) );
   assert( leto_undo_rollback( u ) );
   leto_undo_close( u );
   assert( rd( &fd, 0, verify, sizeof verify ) && !memcmp( data, verify, sizeof data ) );
   assert( access( journal, F_OK ) != 0 );
   u = leto_undo_begin( journal );
   assert( u && ( id = leto_undo_add( u, a, sizeof data, &io ) ) == 0 );
   assert( leto_undo_capture( u, id, 0, 3 ) && wr( &fd, 0, "new", 3 ) );
   assert( leto_undo_capture( u, id, sizeof data, 5 ) && wr( &fd, sizeof data, "extra", 5 ) );
   assert( leto_undo_commit( u ) && !leto_undo_rollback( u ) );
   leto_undo_close( u );
   assert( rd( &fd, 0, verify, 3 ) && !memcmp( verify, "new", 3 ) );
   assert( rd( &fd, sizeof data, verify, 5 ) && !memcmp( verify, "extra", 5 ) );
   close( fd );
   /* A sparse large file checks that a small edit has a small journal. */
   fd = open( b, O_CREAT | O_EXCL | O_RDWR, 0600 );
   assert( fd >= 0 && trunc_data( &fd, UINT64_C( 1073741824 ) ) );
   u = leto_undo_begin( journal );
   assert( u && !leto_undo_begin( journal ) &&
           ( id = leto_undo_add( u, b, UINT64_C( 1073741824 ), &io ) ) == 0 );
   assert( leto_undo_capture( u, id, 123456, 3 ) && wr( &fd, 123456, "abc", 3 ) );
   assert( stat( journal, &st ) == 0 && st.st_size < 8192 );
   assert( leto_undo_rollback( u ) );
   leto_undo_close( u );
   assert( rd( &fd, 123456, verify, 3 ) && !memcmp( verify, "\0\0\0", 3 ) );
   /* Closing an unresolved transaction must retain its journal. */
   u = leto_undo_begin( journal );
   assert( u );
   leto_undo_close( u );
   assert( access( journal, F_OK ) == 0 );
   close( fd );
   assert( unlink( journal ) == 0 );
   /* Simulate a writer dying after changing two files under the directory gate. */
   {
      int gate, status, other;
      pid_t child;
      allowed roots = { a, b };
      char saved[4096], value, old;
      assert( snprintf( saved, sizeof saved, "%s/saved", argv[1] ) < ( int ) sizeof saved );
      child = fork();
      assert( child >= 0 );
      if( child == 0 )
      {
         int first, second, ia, ib;
         leto_undo_io ai = io, bi = io;
         gate = open( argv[1], O_RDONLY | O_DIRECTORY );
         assert( gate >= 0 && flock( gate, LOCK_EX | LOCK_NB ) == 0 );
         first = open( a, O_RDWR ); second = open( b, O_RDWR );
         assert( first >= 0 && second >= 0 );
         ai.context = &first; bi.context = &second;
         u = leto_undo_begin( journal );
         assert( u && ( ia = leto_undo_add( u, a, sizeof data + 5, &ai ) ) == 0 );
         assert( ( ib = leto_undo_add( u, b, UINT64_C( 1073741824 ), &bi ) ) == 1 );
         assert( leto_undo_capture( u, ia, 0, 3 ) && wr( &first, 0, "BAD", 3 ) );
         assert( leto_undo_capture( u, ib, 0, 1 ) && wr( &second, 0, "X", 1 ) );
         assert( sync_data( &first ) && sync_data( &second ) );
         assert( !leto_undo_recover( journal, resolve_file, release_file, &roots ) );
         _exit( 0 );
      }
      assert( waitpid( child, &status, 0 ) == child && WIFEXITED( status ) && WEXITSTATUS( status ) == 0 );
      gate = open( argv[1], O_RDONLY | O_DIRECTORY );
      assert( gate >= 0 && flock( gate, LOCK_EX | LOCK_NB ) == 0 );
      /* A replaced inode must stop recovery before either file is modified. */
      assert( rename( b, saved ) == 0 );
      other = open( b, O_CREAT | O_EXCL | O_RDWR, 0600 );
      assert( other >= 0 ); close( other );
      assert( !leto_undo_recover( journal, resolve_file, release_file, &roots ) );
      other = open( a, O_RDONLY );
      assert( other >= 0 && rd( &other, 0, &value, 1 ) && value == 'B' ); close( other );
      assert( unlink( b ) == 0 && rename( saved, b ) == 0 );
      /* A damaged complete record fails closed. Restore it, then add a torn tail. */
      other = open( journal, O_RDWR );
      assert( other >= 0 && fstat( other, &st ) == 0 && st.st_size > 9 );
      assert( rd( &other, st.st_size - 1, &old, 1 ) );
      value = ( char ) ( old ^ 1 );
      assert( wr( &other, st.st_size - 1, &value, 1 ) );
      assert( !leto_undo_recover( journal, resolve_file, release_file, &roots ) );
      assert( wr( &other, st.st_size - 1, &old, 1 ) && wr( &other, st.st_size, "Bxx", 3 ) );
      close( other );
      /* An interrupted recovery must be safe to repeat. */
      child = fork();
      assert( child >= 0 );
      if( child == 0 )
      {
         crash_after_writes = 1;
         ( void ) leto_undo_recover( journal, resolve_file, release_file, &roots );
         _exit( 78 );
      }
      assert( waitpid( child, &status, 0 ) == child && WIFEXITED( status ) && WEXITSTATUS( status ) == 77 );
      assert( access( journal, F_OK ) == 0 );
      assert( leto_undo_recover( journal, resolve_file, release_file, &roots ) );
      other = open( a, O_RDONLY );
      assert( other >= 0 && rd( &other, 0, verify, 3 ) && !memcmp( verify, "new", 3 ) ); close( other );
      other = open( b, O_RDONLY );
      assert( other >= 0 && rd( &other, 0, &value, 1 ) && value == 0 ); close( other );
      assert( access( journal, F_OK ) != 0 );
      close( gate );
   }
   puts( "Incremental undo: rollback, deduplication, truncate, append and commit passed." );
   return 0;
}
