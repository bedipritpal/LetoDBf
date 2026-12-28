/* Linux-only libc I/O observer for the disposable journal probe. */
#define _GNU_SOURCE
#define _LARGEFILE64_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static void event( const char * operation, int fd )
{
   int saved = errno;
   char link[64], path[4096], line[4200];
   ssize_t n;
   snprintf( link, sizeof( link ), "/proc/self/fd/%d", fd );
   n = readlink( link, path, sizeof( path ) - 1 );
   if( n > 0 )
   {
      char * base;
      path[n] = 0;
      base = strrchr( path, '/' );
      if( base && strncmp( base + 1, "probe.", 6 ) == 0 )
      {
         int len = snprintf( line, sizeof( line ), "OS_%s %s\n", operation, path );
         syscall( SYS_write, STDERR_FILENO, line, ( size_t ) len );
      }
   }
   errno = saved;
}
ssize_t pwrite( int fd, const void * buf, size_t n, off_t off )
{
   static ssize_t (*fn)( int, const void *, size_t, off_t );
   if( ! fn ) fn = dlsym( RTLD_NEXT, "pwrite" );
   event( "WRITE", fd );
   return fn( fd, buf, n, off );
}
ssize_t pwrite64( int fd, const void * buf, size_t n, off64_t off )
{
   static ssize_t (*fn)( int, const void *, size_t, off64_t );
   if( ! fn ) fn = dlsym( RTLD_NEXT, "pwrite64" );
   event( "WRITE", fd );
   return fn( fd, buf, n, off );
}
ssize_t write( int fd, const void * buf, size_t n )
{
   static ssize_t (*fn)( int, const void *, size_t );
   if( ! fn ) fn = dlsym( RTLD_NEXT, "write" );
   event( "WRITE", fd );
   return fn( fd, buf, n );
}
int ftruncate( int fd, off_t n )
{
   static int (*fn)( int, off_t );
   if( ! fn ) fn = dlsym( RTLD_NEXT, "ftruncate" );
   event( "TRUNC", fd );
   return fn( fd, n );
}
int ftruncate64( int fd, off64_t n )
{
   static int (*fn)( int, off64_t );
   if( ! fn ) fn = dlsym( RTLD_NEXT, "ftruncate64" );
   event( "TRUNC", fd );
   return fn( fd, n );
}
