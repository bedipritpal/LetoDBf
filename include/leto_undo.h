#ifndef LETO_UNDO_H
#define LETO_UNDO_H

/* Experimental local undo engine. The caller owns and locks data handles.
   All mutations must be preceded by leto_undo_capture(). */
#include <stddef.h>
#include <stdint.h>

typedef struct leto_undo leto_undo;
typedef struct
{
   void * context;
   int (*read_at)( void *, uint64_t, void *, size_t );
   int (*write_at)( void *, uint64_t, const void *, size_t );
   int (*truncate)( void *, uint64_t );
   int (*sync)( void * );
   int (*identify)( void *, uint64_t * device, uint64_t * object );
} leto_undo_io;

/* Resolve only authorized canonical files within the locked managed directory.
   The engine checks the returned handle's identity before any restoration.
   Release must close every successfully resolved handle, including on error. */
typedef int (*leto_undo_resolve)( void * context, const char * path,
                                 leto_undo_io * io );
typedef void (*leto_undo_release)( void * context, leto_undo_io * io );

/* Linux or Windows on a managed local filesystem. The journal must not exist. */
leto_undo * leto_undo_begin( const char * journal );
/* Keep the journal in its directory until the caller atomically retires
   the enclosing transaction directory. */
void leto_undo_retain( leto_undo * );
int leto_undo_add( leto_undo *, const char * identity, uint64_t size,
                   const leto_undo_io * );
/* Returns a file index from add, or -1 on failure. */
int leto_undo_capture( leto_undo *, int file, uint64_t offset, uint64_t length );
/* Truncation must capture the entire removed range before truncating. */
int leto_undo_commit( leto_undo * );
int leto_undo_rollback( leto_undo * );
/* Close without removing an unresolved journal. */
void leto_undo_close( leto_undo * );
/* Caller must hold the exclusive directory gate throughout recovery.
   Returns 1 on success, 0 on failure. Failure retains the journal. */
int leto_undo_recover( const char * journal, leto_undo_resolve,
                      leto_undo_release, void * context );
int leto_undo_recover_retained( const char * journal, leto_undo_resolve,
                               leto_undo_release, void * context );
#endif
