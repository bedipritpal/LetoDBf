/*
 * Link order safety ( see top of letomgmn.c ): this object exports only
 * LETO_FCOPY, so the linker takes it only if the application does not define
 * that Harbour function itself.
 */
#define LETOSPLIT_OBJECT
#define LETOSPLIT_LETO_FCOPY  HB_EXTERN_C_ HB_EXPORT HARBOUR HB_FUN_LETO_FCOPY ( void )

#include "letomgmn.c"
