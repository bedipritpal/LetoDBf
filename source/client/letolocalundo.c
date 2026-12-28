/* Managed local DBFCDX file interception. Linux only until Windows support
   has been validated. The caller holds the managed directory gate. */
#define _HB_FILE_IMPLEMENTATION_
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "letolocalundo.h"
#include "leto_undo.h"
#include "hbapifs.h"
#include <string.h>
#include <stdio.h>
#if defined(__linux__)
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include <stdlib.h>
#include <strings.h>

#define PREFIX "letodelta:"
#define PREFIX_LEN 10
#define MAX_HANDLES 8
typedef struct
{
   const HB_FILE_FUNCS * funcs;
   PHB_FILE inner;
   int id;
   char path[HB_PATH_MAX];
} delta_file;
static HB_FILE_FUNCS funcs;
static HB_BOOL registered, failed;
static leto_undo * undo;
static delta_file * handles[MAX_HANDLES];
static int nhandles;
static pthread_t owner;
static char table[HB_PATH_MAX];

static int mine( void ) { return undo && pthread_equal( owner, pthread_self() ); }
static const char * physical( const char * p )
{ return !strncmp( p, PREFIX, PREFIX_LEN ) ? p + PREFIX_LEN : NULL; }
static int allowed( const char * p )
{
   size_t n = strlen( table );
   if( !p || n < 4 || strlen( p ) != n || strncmp( p, table, n - 4 ) ) return 0;
   return !strcasecmp( p + n - 4, ".dbf" ) || !strcasecmp( p + n - 4, ".cdx" ) ||
          !strcasecmp( p + n - 4, ".fpt" ) || !strcasecmp( p + n - 4, ".dbt" ) ||
          !strcasecmp( p + n - 4, ".smt" );
}
static int identify( void * c, uint64_t * dev, uint64_t * ino )
{
   struct stat st;
   if( fstat( (int) hb_fileHandle( ((delta_file *)c)->inner ), &st ) ||
       !S_ISREG(st.st_mode) || st.st_nlink != 1 ) return 0;
   *dev = (uint64_t)st.st_dev; *ino = (uint64_t)st.st_ino;
   return 1;
}
static int read_at( void * c, uint64_t o, void * b, size_t n )
{ return hb_fileReadAt( ((delta_file *)c)->inner, b, n, o ) == n; }
static int write_at( void * c, uint64_t o, const void * b, size_t n )
{ return hb_fileWriteAt( ((delta_file *)c)->inner, b, n, o ) == n; }
static int truncate_at( void * c, uint64_t n )
{ return hb_fileTruncAt( ((delta_file *)c)->inner, n ); }
static int sync_file( void * c )
{ return fsync( (int)hb_fileHandle( ((delta_file *)c)->inner ) ) == 0; }
static leto_undo_io make_io( delta_file * f )
{
   leto_undo_io io = { f, read_at, write_at, truncate_at, sync_file, identify };
   return io;
}
static HB_BOOL accept_file( PHB_FILE_FUNCS f, const char * p )
{ HB_SYMBOL_UNUSED(f); return physical(p) != NULL; }
static HB_BOOL exists_file( PHB_FILE_FUNCS f, const char * p, char * out )
{
   const char * path = physical(p);
   HB_SYMBOL_UNUSED(f);
   return mine() && allowed(path) && hb_fileExists(path, out);
}
static HB_BOOL deny_file( PHB_FILE_FUNCS f, const char * p )
{ HB_SYMBOL_UNUSED(f); HB_SYMBOL_UNUSED(p); if(mine()) failed = HB_TRUE; return HB_FALSE; }
static HB_BOOL deny_rename( PHB_FILE_FUNCS f, const char * a, const char * b )
{ HB_SYMBOL_UNUSED(b); return deny_file(f,a); }
static PHB_FILE open_file( PHB_FILE_FUNCS f, const char * p, const char * ext,
                           HB_FATTR flags, const char * paths, PHB_ITEM error )
{
   const char * path = physical(p);
   struct stat before, after;
   delta_file * file;
   leto_undo_io io;
   PHB_FILE inner;
   if( !mine() || failed || !allowed(path) || nhandles >= MAX_HANDLES ||
       (flags & FXO_TRUNCATE) || lstat(path, &before) || !S_ISREG(before.st_mode) ||
       before.st_nlink != 1 )
      goto fail;
   inner = hb_fileExtOpen( path, ext, flags & ~FXO_COPYNAME, paths, error );
   if( !inner ) goto fail;
   if( fstat((int)hb_fileHandle(inner), &after) || before.st_dev != after.st_dev ||
       before.st_ino != after.st_ino || after.st_nlink != 1 )
   { hb_fileClose(inner); goto fail; }
   file = (delta_file *)hb_xgrab(sizeof(*file));
   file->funcs = f; file->inner = inner;
   hb_strncpy(file->path, path, sizeof(file->path)-1);
   io = make_io(file);
   file->id = leto_undo_add(undo, path, (uint64_t)hb_fileSize(inner), &io);
   if( file->id < 0 ) { hb_fileClose(inner); hb_xfree(file); goto fail; }
   handles[nhandles++] = file;
   return (PHB_FILE)file;
fail:
   if(mine()) failed = HB_TRUE;
   hb_fsSetError(5);
   return NULL;
}
#define DF(f) ((delta_file *)(f))
#define INNER(f) (DF(f)->inner)
/* Retain the physical handles until the journal decision is durable. */
static void close_file( PHB_FILE f ) { HB_SYMBOL_UNUSED(f); }
static HB_BOOL lock_file( PHB_FILE f, HB_FOFFSET a, HB_FOFFSET b, int t )
{ return hb_fileLock(INNER(f),a,b,t); }
static int lock_test( PHB_FILE f, HB_FOFFSET a, HB_FOFFSET b, int t )
{ return hb_fileLockTest(INNER(f),a,b,t); }
static HB_SIZE read_file( PHB_FILE f, void * b, HB_SIZE n, HB_MAXINT t )
{ return hb_fileRead(INNER(f),b,n,t); }
static HB_SIZE read_at_file( PHB_FILE f, void * b, HB_SIZE n, HB_FOFFSET o )
{ return hb_fileReadAt(INNER(f),b,n,o); }
static HB_SIZE write_at_file( PHB_FILE f, const void * b, HB_SIZE n, HB_FOFFSET o )
{
   HB_SIZE written;
   if( !mine() || failed || o < 0 || !leto_undo_capture(undo,DF(f)->id,o,n) )
   { failed = HB_TRUE; return (HB_SIZE)FS_ERROR; }
   written=hb_fileWriteAt(INNER(f),b,n,o);
   if(written!=n) failed=HB_TRUE;
   return written;
}
static HB_BOOL trunc_file( PHB_FILE f, HB_FOFFSET o )
{
   HB_FOFFSET size = hb_fileSize(INNER(f));
   if( !mine() || failed || o < 0 || size < 0 ||
       !leto_undo_capture(undo,DF(f)->id,o,size > o ? size-o : 0) )
   { failed = HB_TRUE; return HB_FALSE; }
   if(!hb_fileTruncAt(INNER(f),o)) { failed=HB_TRUE; return HB_FALSE; }
   return HB_TRUE;
}
static HB_SIZE write_file( PHB_FILE f, const void * b, HB_SIZE n, HB_MAXINT t )
{
   HB_FOFFSET o = hb_fileSeek(INNER(f),0,FS_RELATIVE);
   HB_SIZE written;
   if(!n) return o >= 0 && trunc_file(f,o) ? 0 : (HB_SIZE)FS_ERROR;
   if( !mine() || failed || o < 0 || !leto_undo_capture(undo,DF(f)->id,o,n) )
   { failed = HB_TRUE; return (HB_SIZE)FS_ERROR; }
   written=hb_fileWrite(INNER(f),b,n,t);
   if(written!=n) failed=HB_TRUE;
   return written;
}
static HB_FOFFSET seek_file( PHB_FILE f, HB_FOFFSET o, HB_USHORT t )
{ return hb_fileSeek(INNER(f),o,t); }
static HB_FOFFSET size_file( PHB_FILE f ) { return hb_fileSize(INNER(f)); }
static HB_BOOL eof_file( PHB_FILE f ) { return hb_fileEof(INNER(f)); }
static void flush_file( PHB_FILE f, HB_BOOL dirty ) { hb_fileFlush(INNER(f),dirty); }
static void commit_file( PHB_FILE f ) { if(!sync_file(DF(f))) failed = HB_TRUE; }
static HB_BOOL configure_file( PHB_FILE f, int i, PHB_ITEM v )
{ return hb_fileConfigure(INNER(f),i,v); }
static HB_FHANDLE handle_file( PHB_FILE f ) { HB_SYMBOL_UNUSED(f); return FS_ERROR; }
static HB_BOOL register_driver( void )
{
   if(registered) return HB_TRUE;
   funcs.Accept=accept_file; funcs.Exists=exists_file; funcs.Delete=deny_file;
   funcs.Rename=deny_rename; funcs.Copy=deny_rename;
   funcs.Open=open_file; funcs.Close=close_file; funcs.Lock=lock_file; funcs.LockTest=lock_test;
   funcs.Read=read_file; funcs.ReadAt=read_at_file; funcs.Write=write_file;
   funcs.WriteAt=write_at_file; funcs.TruncAt=trunc_file; funcs.Seek=seek_file;
   funcs.Size=size_file; funcs.Eof=eof_file; funcs.Flush=flush_file; funcs.Commit=commit_file;
   funcs.Configure=configure_file; funcs.Handle=handle_file;
   registered=hb_fileRegisterPart(&funcs);
   return registered;
}
HB_BOOL leto_LocalUndoStart( const char * journal, const char * dbf )
{
   if(undo || !dbf || strlen(dbf)>=sizeof(table) || !register_driver()) return HB_FALSE;
   strcpy(table,dbf);
   undo=leto_undo_begin(journal);
   if(!undo) return HB_FALSE;
   leto_undo_retain(undo);
   owner=pthread_self(); failed=HB_FALSE; nhandles=0;
   return HB_TRUE;
}
HB_BOOL leto_LocalUndoActive( void ) { return mine(); }
HB_BOOL leto_LocalUndoReady( void )
{
   static const char * extensions[] = { ".dbf", ".DBF", ".cdx", ".CDX",
      ".fpt", ".FPT", ".dbt", ".DBT", ".smt", ".SMT" };
   size_t n, i;
   char path[HB_PATH_MAX];
   if(!mine() || failed || !nhandles) return HB_FALSE;
   n=strlen(table)-4;
   for(i=0;i<sizeof(extensions)/sizeof(extensions[0]);++i)
   {
      struct stat st;
      int j, found=0;
      memcpy(path,table,n); strcpy(path+n,extensions[i]);
      if(lstat(path,&st)) { if(errno==ENOENT) continue; return HB_FALSE; }
      if(!S_ISREG(st.st_mode) || st.st_nlink!=1) return HB_FALSE;
      for(j=0;j<nhandles;++j) if(!strcmp(handles[j]->path,path)) { found=1; break; }
      if(!found) return HB_FALSE;
   }
   return HB_TRUE;
}
void leto_LocalUndoPath( const char * path, char * out, size_t cap )
{
   int n;
   if(!out || !cap) return;
   n=snprintf(out,cap,"%s%s",mine() ? PREFIX : "",path);
   if(n<0 || (size_t)n>=cap) out[0]=0;
}
HB_BOOL leto_LocalUndoFinish( HB_BOOL commit )
{
   int i, ok;
   if(!mine()) return HB_FALSE;
   ok = commit ? (!failed && leto_undo_commit(undo)) : leto_undo_rollback(undo);
   leto_undo_close(undo); undo=NULL;
   for(i=0;i<nhandles;++i) { hb_fileClose(handles[i]->inner); hb_xfree(handles[i]); }
   nhandles=0; table[0]=0;
   return ok;
}
/* Recovery runs before any RDD area is opened, under the directory gate. */
static int raw_read( void * c, uint64_t o, void * b, size_t n )
{ return pread(*(int *)c,b,n,(off_t)o)==(ssize_t)n; }
static int raw_write( void * c, uint64_t o, const void * b, size_t n )
{ return pwrite(*(int *)c,b,n,(off_t)o)==(ssize_t)n; }
static int raw_truncate( void * c, uint64_t n ) { return ftruncate(*(int *)c,(off_t)n)==0; }
static int raw_sync( void * c ) { return fsync(*(int *)c)==0; }
static int raw_id( void * c, uint64_t * d, uint64_t * i )
{
   struct stat st;
   if(fstat(*(int *)c,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=1) return 0;
   *d=(uint64_t)st.st_dev; *i=(uint64_t)st.st_ino; return 1;
}
static int resolve( void * c, const char * path, leto_undo_io * io )
{
   const char * root=(const char *)c;
   size_t n=strlen(root);
   char * canonical;
   const char * ext;
   int * fd;
   if(strncmp(path,root,n) || path[n]!='/' || !path[n+1] || strchr(path+n+1,'/')) return 0;
   ext=strrchr(path,'.');
   if(!ext || (strcasecmp(ext,".dbf") && strcasecmp(ext,".cdx") &&
               strcasecmp(ext,".fpt") && strcasecmp(ext,".dbt") && strcasecmp(ext,".smt"))) return 0;
   canonical=realpath(path,NULL);
   if(!canonical) return 0;
   if(strcmp(path,canonical)) { free(canonical); return 0; }
   free(canonical);
   fd=(int *)malloc(sizeof(int));
   if(!fd) return 0;
   *fd=open(path,O_RDWR|O_NOFOLLOW|O_CLOEXEC);
   if(*fd<0) { free(fd); return 0; }
   *io=(leto_undo_io){fd,raw_read,raw_write,raw_truncate,raw_sync,raw_id};
   return 1;
}
static void release( void * c, leto_undo_io * io )
{ HB_SYMBOL_UNUSED(c); close(*(int *)io->context); free(io->context); }
HB_BOOL leto_LocalUndoRecover( const char * root )
{
   char path[HB_PATH_MAX];
   int n=snprintf(path,sizeof(path),"%s/.letodb-tx-active/undo",root);
   return n>0 && (size_t)n<sizeof(path) && leto_undo_recover_retained(path,resolve,release,(void *)root);
}
#else
HB_BOOL leto_LocalUndoStart( const char * j, const char * d ) { (void)j; (void)d; return HB_FALSE; }
HB_BOOL leto_LocalUndoFinish( HB_BOOL c ) { (void)c; return HB_FALSE; }
HB_BOOL leto_LocalUndoActive( void ) { return HB_FALSE; }
HB_BOOL leto_LocalUndoReady( void ) { return HB_FALSE; }
HB_BOOL leto_LocalUndoRecover( const char * r ) { (void)r; return HB_FALSE; }
void leto_LocalUndoPath( const char * p, char * out, size_t n )
{ if(n) { size_t len=strlen(p); if(len<n) memcpy(out,p,len+1); else out[0]=0; } }
#endif
