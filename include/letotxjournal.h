#ifndef LETO_TX_JOURNAL_H
#define LETO_TX_JOURNAL_H
#include "hbapi.h"

/* The client library owns a separate journal instance when linked into an
   application that also contains the server. Both still use the directory
   lock to coordinate access on disk. */
#ifdef LETO_CLIENT_JOURNAL
#define leto_JournalInit          leto_ClientJournalInit
#define leto_JournalInitLocal     leto_ClientJournalInitLocal
#define leto_JournalCloseLocal    leto_ClientJournalCloseLocal
#define leto_JournalRollbackLocal leto_ClientJournalRollbackLocal
#define leto_JournalEnter         leto_ClientJournalEnter
#define leto_JournalLeave         leto_ClientJournalLeave
#define leto_JournalEnabled       leto_ClientJournalEnabled
#define leto_JournalBegin         leto_ClientJournalBegin
#define leto_JournalAdd           leto_ClientJournalAdd
#define leto_JournalSeal          leto_ClientJournalSeal
#define leto_JournalCancel        leto_ClientJournalCancel
#define leto_JournalFinish        leto_ClientJournalFinish
/* Local incremental journal publication uses the same directory gate. */
HB_BOOL leto_JournalDeltaBuild( char * path, size_t capacity );
HB_BOOL leto_JournalDeltaPublish( void );
HB_BOOL leto_JournalDeltaRetire( void );
void leto_JournalDeltaCancel( void );
#endif

/* Optional server-managed physical undo journal. */
HB_BOOL leto_JournalInit( const char * root, HB_BOOL shareTables, HB_BOOL noSaveWA );
HB_BOOL leto_JournalInitLocal( const char * root );
void leto_JournalCloseLocal( void );
HB_BOOL leto_JournalRollbackLocal( void );
HB_BOOL leto_JournalEnter( HB_BOOL exclusive );
void leto_JournalLeave( HB_BOOL exclusive );
HB_BOOL leto_JournalEnabled( void );
HB_BOOL leto_JournalBegin( void );
HB_BOOL leto_JournalAdd( const char * path, HB_BOOL optional );
HB_BOOL leto_JournalSeal( void );
void leto_JournalCancel( void );
HB_BOOL leto_JournalFinish( HB_BOOL success );
#endif
