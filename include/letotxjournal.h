#ifndef LETO_TX_JOURNAL_H
#define LETO_TX_JOURNAL_H
#include "hbapi.h"

/* Optional server-managed physical undo journal. */
HB_BOOL leto_JournalInit( const char * root, HB_BOOL shareTables, HB_BOOL noSaveWA );
HB_BOOL leto_JournalEnter( HB_BOOL exclusive );
void leto_JournalLeave( HB_BOOL exclusive );
HB_BOOL leto_JournalEnabled( void );
HB_BOOL leto_JournalBegin( void );
HB_BOOL leto_JournalAdd( const char * path, HB_BOOL optional );
HB_BOOL leto_JournalSeal( void );
void leto_JournalCancel( void );
HB_BOOL leto_JournalFinish( HB_BOOL success );
#endif
