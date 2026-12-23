#ifndef LETOTXID_H_
#define LETOTXID_H_

/* Optional server table identity capability. IDs are valid while open. */
#define LETO_TXID_PROBE "Y;LetoTxIdentity;0;"
#define LETO_TXID_REPLY "+TXID1;"
#define LETO_TXID_DBI 65535

/* Optional server-side maintenance exclusion for active client transactions. */
#define LETO_TXGUARD_PROBE "Y;LetoTxGuard;0;"
#define LETO_TXGUARD_REPLY "+TXGUARD1;"
#define LETO_TXGUARD_BEGIN "Y;LetoTxGuard;B;"
#define LETO_TXGUARD_END "Y;LetoTxGuard;E;"

/* Append reservations require server-managed tables (Share_Tables=0). */
#define LETO_TXAPP_PROBE "Y;LetoTxAppend;0;"
#define LETO_TXAPP_REPLY "+TXAPP1;"
#define LETO_TXAPP_DBI 65534

#endif
