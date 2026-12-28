#ifndef LETO_LOCAL_UNDO_H
#define LETO_LOCAL_UNDO_H
#include "hbapi.h"
HB_BOOL leto_LocalUndoStart( const char * journal, const char * dbf );
HB_BOOL leto_LocalUndoFinish( HB_BOOL commit );
HB_BOOL leto_LocalUndoActive( void );
HB_BOOL leto_LocalUndoReady( void );
HB_BOOL leto_LocalUndoAddIndex( const char * path );
HB_BOOL leto_LocalUndoAddTable( const char * path );
HB_BOOL leto_LocalUndoRecover( const char * root );
/* Returns a virtual path only for the active transaction. */
void leto_LocalUndoPath( const char * path, char * result, size_t capacity );
#endif
