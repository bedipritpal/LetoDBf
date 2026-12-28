/* Disposable interception probe. Never use this driver for production writes. */
#define _HB_FILE_IMPLEMENTATION_
#include "hbapi.h"
#include "hbapifs.h"
#include "hbapiitm.h"
#include <stdio.h>
#include <string.h>
#if defined( PROBE_UNDO )
#include "leto_undo.h"
#include <unistd.h>
#include <sys/stat.h>
#endif

typedef struct
{
   const HB_FILE_FUNCS * funcs;
   PHB_FILE inner;
   char name[ HB_PATH_MAX ];
#if defined( PROBE_UNDO )
   int undo_id;
#endif
} PROBE_FILE;

static HB_FILE_FUNCS probeFuncs;
#if defined( PROBE_UNDO )
static leto_undo * undo;
static PROBE_FILE * retained[8];
static int retained_count;
static int undo_read( void * c, uint64_t o, void * b, size_t n )
{ return hb_fileReadAt( ( ( PROBE_FILE * ) c )->inner, b, n, o ) == n; }
static int undo_write( void * c, uint64_t o, const void * b, size_t n )
{ return hb_fileWriteAt( ( ( PROBE_FILE * ) c )->inner, b, n, o ) == n; }
static int undo_truncate( void * c, uint64_t n )
{ return hb_fileTruncAt( ( ( PROBE_FILE * ) c )->inner, n ); }
static int undo_sync( void * c )
{ return fsync( ( int ) hb_fileHandle( ( ( PROBE_FILE * ) c )->inner ) ) == 0; }
static int undo_identify( void * c, uint64_t * device, uint64_t * object )
{
   struct stat st;
   if( fstat( ( int ) hb_fileHandle( ( ( PROBE_FILE * ) c )->inner ), &st ) ) return 0;
   *device = ( uint64_t ) st.st_dev; *object = ( uint64_t ) st.st_ino;
   return 1;
}
#endif
static const char * physical( const char * name )
{
   return strncmp( name, "jprobe:", 7 ) == 0 ? name + 7 : name;
}
static HB_BOOL acceptFile( PHB_FILE_FUNCS funcs, const char * name )
{
   HB_SYMBOL_UNUSED( funcs );
   return physical( name ) != name;
}
static HB_BOOL existsFile( PHB_FILE_FUNCS funcs, const char * name, char * result )
{
   HB_SYMBOL_UNUSED( funcs );
   return hb_fileExists( physical( name ), result );
}
static HB_BOOL deleteFile( PHB_FILE_FUNCS funcs, const char * name )
{
   HB_SYMBOL_UNUSED( funcs );
   fprintf( stderr, "DELETE %s\n", physical( name ) );
   return hb_fileDelete( physical( name ) );
}
static PHB_FILE openFile( PHB_FILE_FUNCS funcs, const char * name, const char * ext,
                         HB_FATTR flags, const char * paths, PHB_ITEM error )
{
   PHB_FILE inner;
   PROBE_FILE * file;
#if defined( PROBE_UNDO )
   if( undo && ( retained_count >= 8 || ( flags & FXO_TRUNCATE ) ||
                 ! hb_fileExists( physical( name ), NULL ) ) )
      return NULL;
#endif
   inner = hb_fileExtOpen( physical( name ), ext, flags & ~FXO_COPYNAME, paths, error );
   if( ! inner )
      return NULL;
   file = ( PROBE_FILE * ) hb_xgrab( sizeof( PROBE_FILE ) );
   file->funcs = funcs;
   file->inner = inner;
   hb_strncpy( file->name, physical( name ), sizeof( file->name ) - 1 );
#if defined( PROBE_UNDO )
   file->undo_id = -1;
   if( undo )
   {
      leto_undo_io io = { file, undo_read, undo_write, undo_truncate, undo_sync, undo_identify };
      file->undo_id = leto_undo_add( undo, file->name, hb_fileSize( inner ), &io );
      if( file->undo_id < 0 ) { hb_fileClose( inner ); hb_xfree( file ); return NULL; }
      retained[retained_count++] = file;
   }
#endif
   fprintf( stderr, "OPEN %s\n", file->name );
   return ( PHB_FILE ) file;
}
#define INNER(f) ( ( ( PROBE_FILE * ) ( f ) )->inner )
#define NAME(f) ( ( ( PROBE_FILE * ) ( f ) )->name )
static void closeFile( PHB_FILE f )
{
#if defined( PROBE_UNDO )
   if( ( ( PROBE_FILE * ) f )->undo_id >= 0 ) return;
#endif
   hb_fileClose( INNER( f ) ); hb_xfree( f );
}
static HB_BOOL lockFile( PHB_FILE f, HB_FOFFSET a, HB_FOFFSET b, int t ) { return hb_fileLock( INNER( f ), a, b, t ); }
static int lockTestFile( PHB_FILE f, HB_FOFFSET a, HB_FOFFSET b, int t ) { return hb_fileLockTest( INNER( f ), a, b, t ); }
static HB_SIZE readFile( PHB_FILE f, void * b, HB_SIZE n, HB_MAXINT t ) { return hb_fileRead( INNER( f ), b, n, t ); }
static HB_SIZE readAtFile( PHB_FILE f, void * b, HB_SIZE n, HB_FOFFSET o ) { return hb_fileReadAt( INNER( f ), b, n, o ); }
static HB_SIZE writeFile( PHB_FILE f, const void * b, HB_SIZE n, HB_MAXINT t )
{
#if defined( PROBE_UNDO )
   if( undo )
   {
      HB_FOFFSET pos = hb_fileSeek( INNER( f ), 0, FS_RELATIVE );
      HB_FOFFSET size = hb_fileSize( INNER( f ) );
      if( pos < 0 || size < 0 || !leto_undo_capture( undo, ( ( PROBE_FILE * ) f )->undo_id,
            ( uint64_t ) pos, n ? ( uint64_t ) n :
            ( uint64_t ) ( pos < size ? size - pos : 0 ) ) ) return ( HB_SIZE ) FS_ERROR;
   }
#endif
   fprintf( stderr, "WRITE %s %zu\n", NAME( f ), ( size_t ) n );
   return hb_fileWrite( INNER( f ), b, n, t );
}
static HB_SIZE writeAtFile( PHB_FILE f, const void * b, HB_SIZE n, HB_FOFFSET o )
{
#if defined( PROBE_UNDO )
   if( undo && ( o < 0 || !leto_undo_capture( undo, ( ( PROBE_FILE * ) f )->undo_id, o, n ) ) )
      return ( HB_SIZE ) FS_ERROR;
#endif
   fprintf( stderr, "WRITEAT %s %lld %zu\n", NAME( f ), ( long long ) o, ( size_t ) n );
   return hb_fileWriteAt( INNER( f ), b, n, o );
}
static HB_BOOL truncFile( PHB_FILE f, HB_FOFFSET o )
{
#if defined( PROBE_UNDO )
   if( undo )
   {
      HB_FOFFSET size = hb_fileSize( INNER( f ) );
      if( o < 0 || size < 0 || !leto_undo_capture( undo, ( ( PROBE_FILE * ) f )->undo_id,
             o, size > o ? size - o : 0 ) ) return HB_FALSE;
   }
#endif
   fprintf( stderr, "TRUNC %s %lld\n", NAME( f ), ( long long ) o );
   return hb_fileTruncAt( INNER( f ), o );
}
static HB_FOFFSET seekFile( PHB_FILE f, HB_FOFFSET o, HB_USHORT t ) { return hb_fileSeek( INNER( f ), o, t ); }
static HB_FOFFSET sizeFile( PHB_FILE f ) { return hb_fileSize( INNER( f ) ); }
static HB_BOOL eofFile( PHB_FILE f ) { return hb_fileEof( INNER( f ) ); }
static void flushFile( PHB_FILE f, HB_BOOL dirty ) { hb_fileFlush( INNER( f ), dirty ); }
static void commitFile( PHB_FILE f )
{
   fprintf( stderr, "COMMIT %s\n", NAME( f ) );
   hb_fileCommit( INNER( f ) );
}
static HB_BOOL configureFile( PHB_FILE f, int i, PHB_ITEM v ) { return hb_fileConfigure( INNER( f ), i, v ); }
static HB_FHANDLE handleFile( PHB_FILE f ) { return hb_fileHandle( INNER( f ) ); }

HB_FUNC( JOURNALPROBEREGISTER )
{
   static HB_BOOL registered = HB_FALSE;
   if( ! registered )
   {
      probeFuncs.Accept = acceptFile;
      probeFuncs.Exists = existsFile;
      probeFuncs.Delete = deleteFile;
      probeFuncs.Open = openFile;
      probeFuncs.Close = closeFile;
      probeFuncs.Lock = lockFile;
      probeFuncs.LockTest = lockTestFile;
      probeFuncs.Read = readFile;
      probeFuncs.Write = writeFile;
      probeFuncs.ReadAt = readAtFile;
      probeFuncs.WriteAt = writeAtFile;
      probeFuncs.TruncAt = truncFile;
      probeFuncs.Seek = seekFile;
      probeFuncs.Size = sizeFile;
      probeFuncs.Eof = eofFile;
      probeFuncs.Flush = flushFile;
      probeFuncs.Commit = commitFile;
      probeFuncs.Configure = configureFile;
      probeFuncs.Handle = handleFile;
      registered = hb_fileRegisterPart( &probeFuncs );
   }
   hb_retl( registered );
}

#if defined( PROBE_UNDO )
HB_FUNC( JOURNALPROBEBEGIN )
{
   if( ! undo && hb_parc( 1 ) ) undo = leto_undo_begin( hb_parc( 1 ) );
   hb_retl( undo != NULL );
}
HB_FUNC( JOURNALPROBEEND )
{
   int i, ok = 0;
   if( undo )
   {
      ok = hb_parl( 1 ) ? leto_undo_commit( undo ) : leto_undo_rollback( undo );
      leto_undo_close( undo );
      undo = NULL;
      for( i = 0; i < retained_count; ++i )
      {
         hb_fileClose( retained[i]->inner );
         hb_xfree( retained[i] );
      }
      retained_count = 0;
   }
   hb_retl( ok );
}
#endif
