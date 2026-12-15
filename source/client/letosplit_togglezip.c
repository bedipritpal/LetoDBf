/*
 * Link order safety ( see top of letomgmn.c ): this object exports only
 * LETO_TOGGLEZIP, so the linker takes it only if the application does not define
 * that Harbour function itself.
 */
#define LETOSPLIT_OBJECT
#define LETOSPLIT_LETO_TOGGLEZIP  HB_EXTERN_C_ HB_EXPORT HARBOUR HB_FUN_LETO_TOGGLEZIP ( void )

#include "letomgmn.c"
