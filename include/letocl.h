/*
 * Header file for Leto RDD
 *
 * Copyright 2013 Alexander S. Kresin <alex / at / kresin.ru>
 * www - http://www.kresin.ru
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 59 Temple Place, Suite 330,
 * Boston, MA 02111-1307 USA (or visit the web site http://www.gnu.org/).
 *
 * As a special exception, the Harbour Project gives permission for
 * additional uses of the text contained in its release of Harbour.
 *
 * The exception is that, if you link the Harbour libraries with other
 * files to produce an executable, this does not by itself cause the
 * resulting executable to be covered by the GNU General Public License.
 * Your use of that executable is in no way restricted on account of
 * linking the Harbour library code into it.
 *
 * This exception does not however invalidate any other reasons why
 * the executable file might be covered by the GNU General Public License.
 *
 * This exception applies only to the code released by the Harbour
 * Project under the name Harbour.  If you copy code from other
 * Harbour Project or Free Software Foundation releases into a copy of
 * Harbour, as the General Public License permits, the exception does
 * not apply to the code that you add in this way.  To avoid misleading
 * anyone as to the status of such modified files, you must delete
 * this exception notice from them.
 *
 * If you write modifications of your own for Harbour, it is your choice
 * whether to permit this exception to apply to your modifications.
 * If you do not wish that, delete this exception notice.
 *
 */

#ifndef LETOCL_H_
#define LETOCL_H_

#include "hbdefs.h"
#include "hbsocket.h"
   #include "hbznet.h"  /* for PHB_ZNETSTREAM pointer */
   #include "hbzlib.ch"
   #include "hbthread.h"
#include "hbapirdd.h"

#define HB_MAX_FILE_EXT    10

/* equal to harbour HB_FT_TIME (8), with length 4 ôr 8 */
#if ! ( defined( HB_FT_DATETIME ) )
   #define HB_FT_DATETIME     21
#endif
#if ! ( defined( HB_FT_TIMESTAMP ) )
   #define HB_FT_TIMESTAMP    9
#endif
#if ! ( defined( HB_FT_MODTIME ) )
   #define HB_FT_MODTIME      10
#endif
#if ! ( defined( HB_FT_PICTURE ) )
   #define HB_FT_PICTURE      18
#endif

#define LETO_INDEX_UNIQ   0x0001
#define LETO_INDEX_ALL    0x0002
#define LETO_INDEX_REST   0x0004
#define LETO_INDEX_DESC   0x0008
#define LETO_INDEX_CUST   0x0010
#define LETO_INDEX_ADD    0x0020
#define LETO_INDEX_TEMP   0x0040
#define LETO_INDEX_FILT   0x0080
#define LETO_INDEX_USEI   0x0100
#define LETO_INDEX_EXCL   0x0200

#define leto_firstchar( pConnection )  pConnection->szBuffer + 1
#define LETO_DEFAULT_TIMEOUT           120000  /* two minutes */
#define LETO_INITIAL_TIMEOUT             30000  /* first answer of the server, it may be busy with others */
#define LETO_ERRSOCK_TIMEOUT             3000  /* connect of the optional error socket */
#define LETO_ERRSOCK_ACKWAIT            10000  /* then ACK of the server, it may be busy with others */

#ifndef LETO_DOPCODE_LEN
   #define LETO_DOPCODE_LEN         7
#endif


HB_EXTERN_BEGIN

typedef struct _CDPSTRU
{
   char *            szClientCdp;
   char *            szServerCdp;
   struct _CDPSTRU * pNext;
} CDPSTRU, * PCDPSTRU;

typedef struct _LETOBUFFER_
{
   unsigned char *   pBuffer;         /* Buffer for records */
   unsigned long     ulBufLen;        /* allocated buffer length */
   unsigned long     ulBufDataLen;    /* data length in buffer */
   unsigned long     ulShoots;        /* using statistic */
} LETOBUFFER;                         /* 32 */

typedef struct _LETOFIELD
{
   char              szName[ HB_SYMBOL_NAME_LEN + 1 ];
   HB_USHORT         uiType;
   HB_USHORT         uiLen;
   HB_USHORT         uiDec;
   HB_USHORT         uiFlags;
} LETOFIELD;                           /* 20 */

typedef struct _LETOTAGEXTRAINFO
{
   PHB_ITEM   pKeyItem;
   PHB_ITEM   pForItem;
   PHB_ITEM   pTopScope;
   PHB_ITEM   pBottomScope;
   PHB_ITEM   pTopScopeValue;
   PHB_ITEM   pBottomScopeValue;
   HB_USHORT  uiFCount;                /* index fields count */
   HB_USHORT * puiFields;               /* index fields array */
   HB_U64      ullUniqueEpoch;
   HB_U64      ullUniqueRevision;
   HB_U64      ullUniqueFields;
   HB_BOOL     fUniqueChecked;
   HB_BOOL     fUniqueMerge;

} LETOTAGEXTRAINFO;

typedef struct _LETOTAGINFO
{
   char *            BagName;
   char *            TagName;
   char *            KeyExpr;
   char *            ForExpr;
   char *            WhileExpr;
   char *            UseIndex;
   HB_U32            uiFlags;
   HB_BOOL           fUniqueKey;
   HB_BOOL           fProduction;     /* CDX auto opened order[s] */
   unsigned char     cKeyType;
   HB_USHORT         uiKeySize;
   HB_USHORT         uiTag;
   HB_USHORT         uiFieldTag;      /* Field number for simple (one field) key expersion */
   char *            pTopScopeAsString;
   char *            pBottomScopeAsString;
   HB_USHORT         uiTopScopeAsString;
   HB_USHORT         uiBottomScopeAsString;
   HB_BOOL           fUsrAscend;      /* user settable ascending/descending order flag */
   HB_BOOL           fCustom;         /* user settable custom order flag */
   unsigned long     ulKeyNo;         /* value for ordKeyNo(), if buffering */
   unsigned long     ulKeyCount;      /* value for ordKeyCount(), if buffering */
   void *            pExtra;
   struct _LETOTAGINFO * pNext;
} LETOTAGINFO;                        /* 112 */

#define LETO_DEFER_MAX  8

typedef struct _LETODEFER
{
   unsigned long     hTable;
   char              szTag[ 11 ];          /* LETO_MAX_TAGNAME + 1 */
   HB_BOOL           fClear;               /* OrdListClear(), comes before the order change */
   HB_BOOL           fOrder;               /* change the active order to szTag */
} LETODEFER;

#define LETO_USE_MAX  64

typedef struct _LETOUSE                    /* a USE that followed the dbExists() of its table */
{
   char *            szExists;             /* table name as given to dbExists(), NULL = not used */
   char *            szFile;               /* table name as given to USE */
   char *            szCdp;
   char              szAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];  /* alias in the application */
   HB_BOOL           fReadonly;
   HB_USHORT         uiSame;               /* so often it looked like this in a row */
   HB_USHORT         uiMiss;               /* so often another request came instead */
} LETOUSE;

typedef struct _LETOTABLE
{
   unsigned long     hTable;            /* workarea */
   HB_U64            ullTableIdentity;  /* optional server identity */
   HB_BOOL           fTransOverlay;     /* record buffer includes transaction data */
   HB_U64            ullOverlayEpoch;
   HB_U64            ullOverlayRevision;
   unsigned int      uiDriver;          /* 0 for CDX, 1 for NTX */
   char              szDriver[ HB_RDD_MAX_DRIVERNAME_LEN + 1 ];
   char              szAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];
   unsigned int      uiConnection;
   HB_USHORT         uiFieldExtent;     /* number of fields per record */
   HB_USHORT         uiFieldNameLength; /* length of field namens */
   LETOFIELD *       pFields;           /* pointer to the fields */
   HB_USHORT         uiUpdated;         /* table update state: appended/ changed/ deleted records */
   unsigned char *   pFieldUpd;         /* pointer to updated fields array */
   unsigned int *    pFieldOffset;      /* pointer to field offset array */
   unsigned char *   pFieldIsBinary;    /* pointer to array: field is a binary type */
   HB_USHORT         uiOrders;
   char *            szTags;
   char              szOrderExt[ HB_MAX_FILE_EXT + 1 ];  /* default BAG extension for RDD */
   char              szMemoExt[ HB_MAX_FILE_EXT + 1 ];   /* real used BAG extension */
   unsigned char     uiMemoType;        /* MEMO type used in DBF memo fields */
   unsigned int      uiMemoVersion;     /* MEMO file version */
   unsigned int      uiMemoBlocksize;   /* MEMO BLOCKSIZE ( > 32; <= 64K, % 32 == 0 ) */
   HB_BOOL           fHaveMemo;         /* HB_TRUE if table with memo fields */
   HB_BOOL           fHaveBinary;       /* HB_TRUE if table with binary fields */
   HB_BOOL           fHaveAutoinc;      /* HB_TRUE if table with auto incrementing fields */
   HB_BOOL           fShared;           /* shared file */
   HB_BOOL           fReadonly;         /* read only file */
   HB_BOOL           fEncrypted;        /* encrypted file */
   HB_BOOL           fBof;              /* HB_TRUE if "bof" */
   HB_BOOL           fEof;              /* HB_TRUE if "eof" */
   HB_BOOL           fFound;            /* HB_TRUE if "found" */
   HB_BOOL           fDeleted;          /* deleted record */
   HB_BOOL           fFLocked;          /* TRUE if file is locked */
   HB_BOOL           fRecLocked;        /* HB_TRUE if record is locked */
   unsigned int      uiRecordLen;       /* Size of record including delete flag*/
   unsigned long     ulRecNo;
   unsigned long     ulRecCount;        /* Count of records */
   unsigned char *   pRecord;           /* Buffer of record data */
   LETOBUFFER        Buffer;            /* skip buffer */
   unsigned char *   ptrBuf;            /* pointer into Buffer */
   unsigned int      uiRecInBuf;
   signed char       BufDirection;
   HB_BOOL           fBufDeleted;       /* SET DELETED the skip buffer was read with */
   HB_COUNTER        nBufChanges;       /* leto_TableChanges() before the skip buffer was read */
   HB_USHORT         uiChange;          /* index of its change counter, see leto_TableChanged() */
   HB_BOOL           fWritten;          /* data sent since the last unlock */
   unsigned long     lLastUpdate;       /* from dbf header: last update */
   int               iBufRefreshTime;   /* cache refresh time in 1/1000 sec */
   HB_BOOL           fTemporary;        /* temporary file */
   HB_BOOL           fMemIO;            /* 'mem:' in filename */
   HB_BOOL           fAutoRefresh;      /* if true fetch autorefresh data from server if hotbuffer elapsed */
   HB_BOOL           fModStamp;         /* table with B_FT_MODTIME/ HB_FT_ROWVER fields */
   LETOTAGINFO *     pTagInfo;
   LETOTAGINFO *     pTagCurrent;       /* current order */
   HB_ULONG *        pLocksPos;         /* List of records locked */
   unsigned long     ulLocksMax;        /* Number of records locked */
   unsigned long     ulLocksAlloc;      /* Number of records locked (allocated) */
   HB_USHORT         uiLockScheme;      /* elch new */
   HB_U64            llCentiSec;        /* timepoint last access record[-buffer] data in 1/ 1000 s */
   HB_BOOL           fReopen;           /* LETO_RECONNECT() has to open it again */
   PHB_ITEM          pFilterVar;        /* PHB_ITEM array with LETO_VAR in filter expression to sync */
   LETOTAGINFO *     pTagClosed;        /* tags just closed by OrdListClear(), see leto_ReopenBag() */
   HB_USHORT         uiTagsClosed;
   HB_BOOL           fAtTop;            /* USE/ OrdListAdd() came with the top record of the first tag */
   HB_BOOL           fTopDeleted;       /* SET DELETED it was taken with */
   HB_ULONG          ulTopSend;         /* connection request count when it arrived */
   unsigned long     ulTopRecNo;
   HB_U64            llTopTime;
   char *            pBottomRec;        /* bottom record sent with USE or ordListAdd, see LetoDbGoBottom() */
   HB_U64            llBottomTime;      /* when it arrived */
   HB_ULONG          ulBottomSend;      /* connection request count when it arrived */
   LETOTAGINFO *     pBottomTag;        /* order it belongs to */
   HB_BOOL           fBottomDeleted;    /* SET DELETED it was taken with */
} LETOTABLE;                            /* 344 */

typedef struct
{
   HB_ULONG          hTable;
   HB_ULONG          ulRecNo;
   HB_U64            ullTableIdentity;
   HB_U64            ullFieldsChanged;
   HB_BOOL           fFieldsOverflow;
} TRANSACTLIST;

typedef struct
{
   LETOTABLE *       pTable;
   HB_ULONG          ulRecNo;
} TRANSACTWA;

/* Pending appends on exclusively opened or file-locked tables have
   stable physical record numbers until the transaction ends. */
typedef struct _LETO_TX_APPEND_ROW
{
   HB_ULONG hTable;
   HB_U64 ullTableIdentity;
   HB_ULONG ulRecNo;
   unsigned int uiRecordLen;
   HB_BYTE * pRecord;
   struct _LETO_TX_APPEND_ROW * pNext;
} LETO_TX_APPEND_ROW;

typedef struct _LETOSQLAREA
{
   HB_USHORT uiArea;
   LETOTABLE * pTable;
   char * szKey;
   struct _LETOSQLAREA * pNext;
} LETOSQLAREA;

typedef struct _LETOCONNECTION_
{
   unsigned int      iConnection;          /* ID of connection */
   int               iConnectRes;          /* error state of connection -- just after connect */
   int               iConnectSrv;          /* ID of connection at server */
   int               iError;               /* formerly static s_iError */
   void *            pTls;                    /* TLS session, NULL for legacy */
   void *            pAuth;                   /* line of a login by auth://, else NULL */
   void *            pAuthLogin;              /* the login, shared by the connections of the program */
   int               iLine;                   /* LETO_LINE_TCP or LETO_LINE_TLS, 0 = not decided */
   HB_SOCKET         hSocket;
   HB_SOCKET         hSocketErr;
   PHB_ZNETSTREAM    zstream;
   char *            pAddrDNS;             /* server DNS name */
   char *            pAddr;                /* server IP address */
   int               iPort;                /* port at client side */
   int               iServerPort;          /* port at server side */
   int               iTimeOut;
   int               iLockTimeOut;         /* used for rlock and flock, -1 infinite, 0 = none, ms */
   char              szVersion[ 24 ];
   unsigned int      uiMajorVer;
   unsigned int      uiMinorVer;
   char *            szVerHarbour;         /* Harbour version of LetoDB server build */
   char              szAccess[ 8 ];
   char              cDopcode[ LETO_DOPCODE_LEN + 1 ];   /* bytes > 0 for mixed into LETO_PASSWORD */
   int               iCloseAreasSupport;   /* 0 unknown, 1 supported, -1 unsupported */
   HB_BOOL           fCloseAll;
   HB_BOOL           fTryOtherConn;        /* if table opening at current fails, try other available */
   PCDPSTRU          pCdpTable;
   HB_USHORT         uiBackupActive;       /* backup mode 2=active 1=wait 0=off*/
   HB_BOOL           fTransActive;         /* transaction active */
   HB_BOOL           fTxGuard;              /* registered with server */
   HB_ULONG          ulTransDepth;         /* matching BEGIN/COMMIT pairs */
   HB_U64            ullTransEpoch;
   HB_U64            ullTransRevision;
   void *            pTransOwner;          /* Harbour stack that began the transaction */
   LETOSQLAREA *     pSqlAreas;            /* temporary areas retained by SQL */
   HB_BOOL           fSqlRollbackOnly;
   HB_BOOL           fTransForce;          /* to ignore un!locks during transaction */
   HB_BYTE *         szTransBuffer;        /* buffered transaction data */
   HB_ULONG          ulTransBuffLen;       /* allocated len */
   HB_ULONG          ulTransDataLen;       /* buffered data len */
   HB_ULONG          ulRecsInTrans;        /* count of blocks of Put[memo|record] */
   HB_ULONG          ulTransBlockLen;      /* step size for [re]alloc */
   TRANSACTLIST *    pTransList;           /* ulRecNo / hTable pairs */
   HB_ULONG          ulTransListLen;       /* allocated pairs */
   HB_ULONG          ulRecsInList;         /* count of filled pairs */
   TRANSACTLIST      pRecsNotList;         /* searched pair not to be in pairs */
   TRANSACTWA *      pTransAppend;         /* WA used for transaction append */
   LETO_TX_APPEND_ROW * pLockedAppends;
   HB_USHORT         uiTransAppend;        /* count of WA for append */
   HB_USHORT         uiTransAppLen;        /* allocated for WA for append */
   HB_ULONG          ulTransLockErr;       /* temporary eperimental */
   HB_BOOL           fRefreshCount;
   HB_BOOL           fBufKeyNo;
   HB_BOOL           fBufKeyCount;
   char *            szBuffer;             /* socket communication send/ receive buffer */
   HB_ULONG          ulBufferLen;          /* len of socket send/ receive buffer, +1 for term  */
   char *            pBufCrypt;
   HB_ULONG          ulBufCryptLen;
   int               iZipRecord;
   HB_BOOL           fZipCrypt;
   HB_BOOL           fDbEvalCompat;        /* enable scope to REST if WHILE/NEXT given */
   int               iBufRefreshTime;      /* in 0.001 sec, afterwards SKIP buffer refresh */
   HB_USHORT         uiDriver;             /* default driver 0 = NTX, 1 = CDX */
   char              szDriver[ HB_RDD_MAX_DRIVERNAME_LEN + 1 ];       /* DBF driver NAME */
   HB_USHORT         uiLockSchemeExtend;   /* use default or extended lockscheme !! only info, set by server */
   HB_USHORT         uiMemoType;           /* default memo type: dbt, fpt, smt */
   HB_USHORT         uiMemoBlocksize;                    /* default memo blocksize: 512, 64, 32 or multiple of 32 */
   char              szMemoExt[ HB_MAX_FILE_EXT + 1 ];   /* default memo file extension */
   HB_USHORT         uiProto;
   HB_USHORT         uiTBufOffset;
   HB_THREAD_HANDLE  hThread;
   HB_THREAD_ID      hThreadID;
   int               iDebugMode;
   HB_USHORT         uiServerMode;         /* server file mode: 1,3 == shareTables=0, >= 3 NoSaveWa=1 */
   HB_BOOL           fLowerCase;           /* server config option Lower_Path */
   HB_BOOL           fUDFAllowed;          /* server config option Allow_UDF, set after first test */
   int               iErrorCode;
   HB_FHANDLE        hSockPipe[ 2 ];
   volatile int      iElchStop;       /* set to end the auxiliary thread, where there is no wake-up pipe (Windows) */
   HB_BYTE           uSrvLock;             /* 0 or type of server 'lock for e.g. replication' mode */
   HB_BOOL           fMustResync;          /* future idea, e.g. after missing answer for a request */
   HB_BOOL           fCryptTraf;           /* if true, server demands! for network traffic encryotion */
   PHB_ITEM          whoCares;             /* temporary tasks, e.g. collect WA relations for Leto_ReConnect() */
   HB_BOOL           fBottomPrefetch;      /* ask for the bottom record with USE and ordListAdd */
   HB_ULONG          ulSendCount;          /* requests sent, to tell if anything was asked since */
   HB_COUNTER        nChangesOwn;          /* how much of s_nChanges is from this connection, */
   HB_COUNTER        nChangesSeen;         /* and from others before the last request, see leto_AheadFresh() */
   HB_BOOL           fWriter;              /* it has sent a request that may change data */
   LETODEFER         aDefer[ LETO_DEFER_MAX ];  /* order [list] changes to send before the next request */
   HB_USHORT         uiDefer;              /* used elements in aDefer */
   HB_USHORT         uiDeferUnread;        /* order changes sent, answer not yet read */
   HB_BOOL           fDeferFailed;         /* the server refused one of them */
   HB_BOOL           fAutOpen;             /* SET AUTOPEN as the server knows it */
   int               iAutOrder;            /* SET AUTORDER as the server knows it */
   int               iDeleted;             /* SET DELETED as the server knows it, -1 if not sure */
   HB_BOOL           fExact;               /* SET EXACT as the server knows it */
   HB_BOOL           fServerExpr;          /* the server got an expression which may depend on SET EXACT */
   char              szOrdBagExt[ HB_MAX_FILE_EXT + HB_RDD_MAX_DRIVERNAME_LEN + 2 ];  /* "ext;driver" the server knows */
   char              szKit[ 32 ];          /* build id of the server, empty if it does not send one */
   HB_BOOL           fOpenBag;             /* let USE open the index bag too, see leto_BagHint() */
   char              szBagExt[ HB_MAX_FILE_EXT + 1 ];  /* its extension, as learned from OrdListAdd() */
   HB_USHORT         uiBagMiss;            /* bags opened by USE in vain, in a row */
   char *            szBagUse;             /* last USE: table name as sent, */
   unsigned long     hBagTable;            /* its workarea, */
   HB_ULONG          ulBagSend;            /* and connection request count when it was answered */
   HB_U64            llBagTime;            /* when it was answered */
   HB_BOOL           fBagDeleted;          /* SET DELETED it was taken with */
   unsigned long     ulBagRecNo;           /* record of the table after USE */
   char *            pBagAnswer;           /* answer for OrdListAdd() that came with USE */
   HB_ULONG          ulBagLen;
   HB_BOOL           fExistsUse;           /* let dbExists() open the table for a USE that follows */
   char              szUseNext[ HB_RDD_MAX_ALIAS_LEN + 1 ];  /* alias of that USE, if the application tells it */
   LETOUSE *         pUses;                /* USEs that followed a dbExists() of their table, */
   HB_USHORT         uiUses;               /* used elements, */
   HB_USHORT         uiUseNext;            /* and the one to replace next */
   char *            szExists;             /* last dbExists(): table name as sent, if it is there */
   HB_ULONG          ulExistsSend;         /* and connection request count when it was answered */
   char *            pUseAnswer;           /* answer for USE() that came with dbExists() */
   HB_ULONG          ulUseLen;
   HB_ULONG          ulUseSend;            /* connection request count when it was answered */
   HB_U64            llUseTime;            /* when it was answered */
   char *            szUseRequest;         /* the request of USE it is the answer for */
   HB_USHORT         uiUse;                /* its element in pUses */
   HB_USHORT         uiUseArea;            /* workarea and alias it got at the server */
   char              szUseAlias[ HB_RDD_MAX_ALIAS_LEN + 1 ];
   void *            pOwner;               /* thread it belongs to, NULL if shared by all threads */
   char *            szLoginUser;          /* login for the connections of other threads, */
   char *            pLoginPass;           /* the password masked, see leto_LoginKeep() */
   HB_USHORT         uiLoginPass;          /* its length */
   HB_BOOL           fZombieCheck;         /* the auxiliary thread was asked for */
} LETOCONNECTION;                          /* 408 */


extern HB_EXPORT void LetoInit( void );
extern HB_EXPORT void LetoExit( unsigned int uiFull );
extern HB_EXPORT void leto_mtxLock( void );
extern HB_EXPORT void leto_mtxLockConnection( unsigned int uiConnection );
void leto_SqlForgetAreas( LETOCONNECTION * pConnection );
extern HB_EXPORT void leto_mtxLockCurrent( void );
extern HB_EXPORT void leto_mtxEnsureExclusive( void );
extern HB_EXPORT void leto_mtxCallback( void );
extern HB_EXPORT HB_ERRCODE leto_mtxUnlockArea( void );
extern HB_EXPORT HB_BOOL leto_mtxHasDelayedError( void );
extern HB_EXPORT HB_BOOL leto_ConnectionMine( LETOCONNECTION * pConnection );
extern HB_EXPORT LETOCONNECTION * leto_ConnectionProcess( void );
extern void leto_LoginChanged( LETOCONNECTION * pConnection, const char * szUser, const char * szPass );
extern HB_EXPORT HB_BOOL leto_AreaRegUsed( LETOCONNECTION * pConn );
extern HB_EXPORT void letof_vfRegister( void );  /* LETOF_VF*() file driver for "letof:" names */
extern HB_EXPORT void leto_TraceFn( const char * szName );  /* opt-in call log, env LETO_TRACE=<file> */
extern HB_EXPORT void leto_TraceRdd( const char * szName, unsigned int uiIndex, int iResult, PHB_ITEM pItem );
extern HB_EXPORT void leto_mtxUnlock( void );
extern HB_EXPORT HB_ERRCODE LetoSet( LETOCONNECTION * pConnection, int iCommand, const char * szCommand );
extern HB_EXPORT int LetoGetConnectRes( void );
extern HB_EXPORT int leto_Connect( const char * szAddress, const char * szUser, const char * szPass, int iTimeOut, int iRefr, HB_BOOL fZombieCheck );
extern HB_EXPORT void LetoConnectionOpen( LETOCONNECTION * pConnection, const char * szAddr, int iPort, const char * szUser, const char * szPass, int iTimeOut, HB_BOOL fZombieCheck );
extern HB_EXPORT LETOCONNECTION * LetoConnectionNew( const char * szAddr, int iPort, const char * szUser, const char * szPass, int iTimeOut, HB_BOOL fZombieCheck );
extern HB_EXPORT LETOCONNECTION * LetoConnectionNewAuth( void * pAuth, void * pLogin, const char * szAddr, int iPort );
extern HB_SOCKET leto_ipConnect( const char * szHost, int iPort, int iTimeOut, LETOCONNECTION * pConnection );
extern HB_BOOL leto_LineAllowed( int iLine );                /* LETO_LINE_*, see letoline.h */
extern void leto_LineAllow( int iLine, HB_BOOL fAllow );
extern HB_EXPORT void LetoConnectionClose( LETOCONNECTION * pConnection );
extern HB_EXPORT void LetoConnectionReset( LETOCONNECTION * pConnection, const char * szAddr, int iPort );
extern HB_EXPORT const char * LetoGetServerVer( LETOCONNECTION * pConnection );
extern HB_EXPORT HB_BOOL LetoPing( LETOCONNECTION * pConnection );
extern HB_EXPORT int LetoToggleZip( LETOCONNECTION * pConnection, int iZipRecord, const char * szPassword );
extern HB_EXPORT HB_BOOL LetoUdf( LETOCONNECTION * pConnection, LETOTABLE * pTable, HB_BOOL fInThread, const char * szFuncName, PHB_ITEM * pItem );

extern HB_EXPORT HB_ERRCODE LetoRddInfo( LETOCONNECTION * pConnection, HB_USHORT uiIndex, const char * szNewSet );
extern HB_EXPORT HB_ERRCODE LetoDbCloseAll( LETOCONNECTION * pConnection );
extern HB_EXPORT HB_ERRCODE LetoDbCloseTable( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbDrop( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName );
extern HB_EXPORT HB_ERRCODE LetoDbExists( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName );
extern HB_EXPORT LETOTABLE * LetoDbCreateTable( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias, const char * szFields, unsigned int uiArea, const char * szCdpage, HB_BOOL fTemporary );
extern HB_EXPORT LETOTABLE * LetoDbOpenTable( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias, int iShared, int iReadOnly, const char * szCdp, unsigned int uiArea );
extern HB_EXPORT const LETOUSE * LetoUseFind( LETOCONNECTION * pConnection, const char * szTFileName, const char * szIFileName );
extern HB_EXPORT HB_ERRCODE LetoDbExistsUse( LETOCONNECTION * pConnection, const char * szTFileName, const LETOUSE * pUse, const char * szAlias, unsigned int uiArea );
extern HB_EXPORT HB_BOOL LetoUseArea( LETOCONNECTION * pConnection, const char * szAlias, HB_USHORT * puiArea, char * szSendAlias );
extern HB_EXPORT void LetoUseLearn( LETOCONNECTION * pConnection, const char * szFile, const char * szAlias, HB_BOOL fShared, HB_BOOL fReadonly, const char * szCdp );
extern HB_EXPORT const char * LetoDbGetMemo( LETOTABLE * pTable, unsigned int uiIndex, unsigned long * ulLen );
extern HB_EXPORT HB_ERRCODE LetoDbRecCount( LETOTABLE * pTable, unsigned long * ulCount );
extern HB_EXPORT HB_ERRCODE LetoDbHot( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbGoTo( LETOTABLE * pTable, unsigned long ulRecNo );
extern void leto_FreeLockedAppends( LETOCONNECTION * pConnection );
extern HB_BOOL leto_HasLockedAppends( LETOTABLE * pTable );
extern HB_ERRCODE leto_SkipLockedAppends( LETOTABLE * pTable, HB_LONG lSkip );
extern HB_EXPORT HB_ERRCODE LetoDbGoTop( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbGoBottom( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbSkip( LETOTABLE * pTable, long lToSkip );
extern HB_EXPORT HB_ERRCODE LetoDbPutRecord( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbPutMemo( LETOTABLE * pTable, unsigned int uiIndex, const char * szValue, unsigned long ulLenMemo );
extern HB_EXPORT HB_ERRCODE LetoDbAppend( LETOTABLE * pTable, unsigned int fUnLockAll );
extern HB_EXPORT HB_ERRCODE LetoDbEval( LETOTABLE * pTable, const char * szBlock, const char * szFor, const char * szWhile, long lNext, long lRecNo, int iRest, HB_BOOL fResultSet, HB_BOOL fNeedLock, HB_BOOL fBackward, HB_BOOL fStay, PHB_ITEM * pParams, const char * szJoins );
extern HB_EXPORT HB_ERRCODE LetoDbEvalSort( LETOTABLE * pTable, const char * szBlock, const char * szFor, const char * szWhile, long lNext, long lRecNo, int iRest, HB_BOOL fResultSet, HB_BOOL fNeedLock, HB_BOOL fBackward, HB_BOOL fStay, PHB_ITEM * pParams, const char * szJoins, const char * szSortBlock, HB_U32 ulResultFields );
extern HB_EXPORT HB_ERRCODE LetoDbOrderCreate( LETOTABLE * pTable, const char * szBagName, const char * szTag, const char * szKey, unsigned int uiFlags, const char * szFor, const char * szWhile, unsigned long ulNext );
extern HB_EXPORT HB_ERRCODE LetoDbOrderDestroy( LETOTABLE * pTable, const char * szTagName, const char * szBagname );
extern HB_EXPORT HB_ERRCODE LetoDbOrderListAdd( LETOTABLE * pTable, const char * szIFileName );
extern HB_EXPORT HB_ERRCODE LetoDbOrderListDelete( LETOTABLE * pTable, const char * szIFileName );
extern HB_EXPORT HB_ERRCODE LetoDbOrderListClear( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbOrderFocus( LETOTABLE * pTable, const char * szTagName, unsigned int uiOrder );
extern HB_EXPORT HB_ERRCODE LetoDbSeek( LETOTABLE * pTable, const char * szKey, HB_USHORT uiKeyLen, HB_BOOL fSoftSeek, HB_BOOL fFindLast );
extern HB_EXPORT HB_ERRCODE LetoDbLocate( LETOTABLE * pTable, HB_BOOL fContinue, const char * szFor, const char * szWhile, HB_LONG lNext, HB_LONG lRecNo, HB_LONG lRest );
extern HB_EXPORT HB_ERRCODE LetoDbClearFilter( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbSetFilter( LETOTABLE * pTable, const char * szFilter, HB_BOOL fForceOpt );
extern HB_EXPORT HB_ERRCODE LetoDbCommit( LETOTABLE * pTable );
extern HB_BOOL leto_IsRecLocked( LETOTABLE * pTable, unsigned long ulRecNo );
extern HB_EXPORT HB_ERRCODE LetoDbIsRecLocked( LETOTABLE * pTable, unsigned long ulRecNo, unsigned int * uiRes );
extern HB_EXPORT HB_ERRCODE LetoDbRecLock( LETOTABLE * pTable, unsigned long ulRecNo );
extern HB_EXPORT HB_ERRCODE LetoDbRecUnLock( LETOTABLE * pTable, unsigned long ulRecNo );
extern HB_EXPORT HB_ERRCODE LetoDbFileLock( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbFileUnLock( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbPack( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbZap( LETOTABLE * pTable );
extern HB_EXPORT HB_ERRCODE LetoDbReindex( LETOTABLE * pTable );

/* additional pure C access API */
extern HB_EXPORT LETOCONNECTION * LetoConnection( unsigned int uiConnection, LETOTABLE * pTable );
extern HB_EXPORT unsigned int LetoConnectionInfo( LETOCONNECTION * pConnection, unsigned int * iError, unsigned int * iZipLevel, char * szVersion );
extern HB_EXPORT unsigned int LetoDbSetRelation( LETOTABLE * pTable, HB_USHORT uiChildArea, const char * szRelation );
extern HB_EXPORT unsigned int LetoDbClearRelation( LETOTABLE * pTable );
extern HB_EXPORT const char * LetoDbOrder( LETOTABLE * pTable, unsigned int uiNameKeyTagBag );
extern HB_EXPORT unsigned int LetoDbOrdCount( LETOTABLE * pTable, unsigned int * iOrdCount );
extern HB_EXPORT unsigned int LetoDbOrdInfo( LETOTABLE * pTable, HB_BOOL fActive, char * szOrdInfo, unsigned int uiAlloc );
extern HB_EXPORT unsigned int LetoDbAreaFlags( LETOTABLE * pTable, unsigned int * uiFlags );
extern HB_EXPORT unsigned int LetoDbGetField( LETOTABLE * pTable, HB_USHORT uiIndex, char * szRet, unsigned long * ulLen );
extern HB_EXPORT unsigned int LetoDbGetFieldLen( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned long * ulContentLen );
extern HB_EXPORT unsigned int LetoDbPutField( LETOTABLE * pTable, HB_USHORT uiIndex, const char * szValue, unsigned long ulLen );
extern HB_EXPORT unsigned int LetoDbAlias( LETOTABLE * pTable, char * szAlias );
extern HB_EXPORT unsigned int LetoDbRecNo( LETOTABLE * pTable, unsigned long * ulRecNo );
extern HB_EXPORT unsigned int LetoDbFieldCount( LETOTABLE * pTable, unsigned int * uiCount );
extern HB_EXPORT unsigned int LetoDbFieldName( LETOTABLE * pTable, HB_USHORT uiIndex, char * szName );
extern HB_EXPORT unsigned int LetoDbFieldNameLength( LETOTABLE * pTable, unsigned int * uiLength );
extern HB_EXPORT unsigned int LetoDbFieldPos( LETOTABLE * pTable, const char * szField, unsigned int * uiIndex );
extern HB_EXPORT unsigned int LetoDbFieldInfo( LETOTABLE * pTable, HB_USHORT uiIndex, char * szInfoList );
extern HB_EXPORT unsigned int LetoDbFieldType( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiType );
extern HB_EXPORT unsigned int LetoDbFieldLen( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiLen );
extern HB_EXPORT unsigned int LetoDbFieldDec( LETOTABLE * pTable, HB_USHORT uiIndex, unsigned int * uiDec );
extern HB_EXPORT void LetoFreeStr( char * szStr );
extern HB_EXPORT void LetoSetAddress( int argc, char * argv[], char * szAddr, int * iPort );
extern HB_EXPORT unsigned int LetoVarGetC( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, void * xValue, unsigned long * pulLen );

long leto_DataSendRecv( LETOCONNECTION * pConnection, const char * sData, unsigned long ulLen );
unsigned long leto_SendRecv2( LETOCONNECTION * pConnection, const char * szData, unsigned long ulLen, int iErr );
LETOCONNECTION * letoGetConnPool( unsigned int uiConnection );
LETOCONNECTION * letoGetCurrConn( void );
unsigned int letoGetConnCount( void );
void letoClearCurrConn( void );
LETOCONNECTION * leto_ConnectionFind( const char * szAddr, int iPort );
/* int leto_CheckServerVer( LETOCONNECTION * pConnection, HB_USHORT uiVer ); */
const char * leto_RemoveIpFromPath( const char * szPath );
void leto_BeautifyPath( char * szPath, const char cReplace );
HB_BOOL leto_getIpFromPath( const char * sSource, char * szAddr, int * piPort, char * szPath );
void leto_getFileFromPath( const char * sSource, char * szFile, HB_USHORT uLenMax );
int leto_Connect( const char * szAddress, const char * szUser, const char * szPass, int iTimeOut, int iRefr, HB_BOOL fZombieCheck );
void LetoDbCreateAlias( const char * szFile, char * szAlias );
void leto_DelRecLock( LETOTABLE * pTable, HB_ULONG ulRecNo );

const char * leto_DecryptText( LETOCONNECTION * pConnection, unsigned long * pulLen, char * ptr );
HB_ULONG leto_CryptText( LETOCONNECTION * pConnection, const char * pData, HB_ULONG ulLen, HB_ULONG ulPrelead );

extern HB_EXPORT const char * LetoMgGetInfo( LETOCONNECTION * pConnection );
extern HB_EXPORT const char * LetoMgSysInfo( LETOCONNECTION * pConnection );
extern HB_EXPORT const char * LetoMgGetUsers( LETOCONNECTION * pConnection, const char * szTable, const char * szList );
extern HB_EXPORT const char * LetoMgGetTables( LETOCONNECTION * pConnection, const char * szUser, const char * szList );
extern HB_EXPORT const char * LetoMgGetIndex( LETOCONNECTION * pConnection, const char * szUser, const char * szTable, const char * szList );
extern HB_EXPORT const char * LetoMgGetLocks( LETOCONNECTION * pConnection, const char * szUser, const char * szTable, const char * szList );
extern HB_EXPORT int LetoMgKillUser( LETOCONNECTION * pConnection, const char * szUserId );
extern HB_EXPORT const char * LetoMgGetTime( LETOCONNECTION * pConnection );

extern HB_EXPORT int LetoGetError( void );
extern HB_EXPORT int LetoVarSet( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, char cType, const char * szValue, unsigned int uilLength, unsigned int uiFlags, char ** pRetValue );
extern HB_EXPORT const char * LetoVarGet( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned long * pulLen );
extern HB_EXPORT long LetoVarIncr( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned int uiFlags, const char * szIncrement );
extern HB_EXPORT long LetoVarDecr( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar, unsigned int uiFlags, const char * szDecrement );
extern HB_EXPORT int LetoVarDel( LETOCONNECTION * pConnection, const char * szGroup, const char * szVar );
extern HB_EXPORT const char * LetoVarGetList( LETOCONNECTION * pConnection, const char * szGroup, HB_LONG lMaxLen );
extern HB_EXPORT int LetoMutex( LETOCONNECTION * pConnection, char cSub, const char * szName, unsigned long ulWait );

extern HB_EXPORT HB_BOOL LetoFileExist( LETOCONNECTION * pConnection, const char * szFile, char ** pRetPath );
extern HB_EXPORT HB_BYTE LetoFileErase( LETOCONNECTION * pConnection, const char * szFile );
extern HB_EXPORT HB_BYTE LetoFileRename( LETOCONNECTION * pConnection, const char * szFile, const char * szFileNew );
extern HB_EXPORT HB_BYTE LetoFileCopy( LETOCONNECTION * pConnection, const char * szFile, const char * szFileNew );
extern HB_EXPORT const char * LetoFileMD5( LETOCONNECTION * pConnection, const char * szFile, HB_BOOL fBinary );
extern HB_EXPORT const char * LetoMemoRead( LETOCONNECTION * pConnection, const char * szFile, unsigned long * ulMemoLen );
extern HB_EXPORT HB_BOOL LetoMemoWrite( LETOCONNECTION * pConnection, const char * szFile, const char * szValue, unsigned long ulLen );
extern HB_EXPORT const char * LetoFileRead( LETOCONNECTION * pConnection, const char * szFile, unsigned long ulStart, unsigned long * ulLen );
extern HB_EXPORT HB_BOOL LetoFileWrite( LETOCONNECTION * pConnection, const char * szFile, const char * szValue, unsigned long ulStart, unsigned long ulLen );
extern HB_EXPORT long LetoFileSize( LETOCONNECTION * pConnection, const char * szFile );
extern HB_EXPORT HB_BOOL LetoFileTime( LETOCONNECTION * pConnection, const char * szFile, long * lJulian, long * lMillis );
extern HB_EXPORT const char * LetoFileAttr( LETOCONNECTION * pConnection, const char * szFile, const char * szAttr );
extern HB_EXPORT const char * LetoDirectory( LETOCONNECTION * pConnection, const char * szDir, const char * szAttr );
extern HB_EXPORT HB_BYTE LetoDirMake( LETOCONNECTION * pConnection, const char * szFile );
extern HB_EXPORT HB_BYTE LetoDirExist( LETOCONNECTION * pConnection, const char * szFile );
extern HB_EXPORT HB_BYTE LetoDirRemove( LETOCONNECTION * pConnection, const char * szFile );

void leto_ParseRecord( LETOCONNECTION * pConnection, LETOTABLE * pTable, const char * szData );
void leto_TableIdInit( LETOCONNECTION * pConnection, LETOTABLE * pTable );
HB_ERRCODE leto_RefreshTransRecord( LETOCONNECTION * pConnection, LETOTABLE * pTable );
void leto_SetUpdated( LETOTABLE * pTable, HB_USHORT uiUpdated );
const char * leto_ParseTagInfo( LETOTABLE * pTable, const char * pBuffer );
void leto_AddKeyToBuf( char * szData, const char * szKey, unsigned int uiKeyLen, unsigned long * pulLen );

#ifdef LETO_CLIENTLOG
   extern HB_EXPORT void leto_clientlog( const char * sFile, int n, const char * s, ... );
#endif

#if ! defined( __LETO_C_API__ )
   HB_BOOL Leto_VarExprTest( const char * szSrc, HB_BOOL fMemvarAllowed );
   HB_BOOL Leto_VarExprCreate( LETOCONNECTION * pConnection, const char * szSrc, const HB_SIZE nSrcLen, char ** szDst, PHB_ITEM pArr );
   HB_ERRCODE Leto_VarExprSync( LETOCONNECTION * pConnection, PHB_ITEM pArr, HB_BOOL fReSync );
   HB_ERRCODE Leto_VarExprClear( LETOCONNECTION * pConnection, PHB_ITEM pArr );
#else
   #define Leto_VarExprTest( szExpression, fMemvar )    ( HB_FALSE )
   #define Leto_VarExprSync( connection, arr, resync )  do { } while( 0 )
   #define Leto_VarExprClear( connection, pArr )        /* do { } while( 0 ) */
#endif

#if defined( __HARBOUR30__ ) || defined( __LETO_C_API__ )
   extern HB_EXPORT char * LetoSetModName( char * szModule );
#endif

#if defined( __LETO_C_API__ )
   extern HB_EXPORT void LetoSetGetSoftSeek( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetDeleted( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetExclusive( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetAutOpen( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetAutOrder( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetDateFormat( char * pSet );
   extern HB_EXPORT void LetoSetGetEpoch( unsigned int * iSet );
   extern HB_EXPORT void LetoSetGetDefault( char * pSet );
   extern HB_EXPORT void LetoSetGetPath( char * pSet );
   extern HB_EXPORT void LetoSetGetCodepage( char * pSet );

   extern HB_EXPORT void LetoSetSetSoftseek( HB_BOOL fSet );
   extern HB_EXPORT void LetoSetSetDeleted( HB_BOOL fSet );
   extern HB_EXPORT void LetoSetSetExclusive( HB_BOOL fSet );
   extern HB_EXPORT void LetoSetSetAutOpen( HB_BOOL fSet );
   extern HB_EXPORT void LetoSetSetAutOrder( int iSet );
   extern HB_EXPORT void LetoSetSetDateFormat( const char * pSet );
   extern HB_EXPORT void LetoSetSetEpoch( HB_SIZE nSet );
   extern HB_EXPORT void LetoSetSetDefault( const char * pSet );
   extern HB_EXPORT void LetoSetSetPath( const char * pSet );
#endif

HB_EXTERN_END

#endif  /* LETOCL_H_ */

