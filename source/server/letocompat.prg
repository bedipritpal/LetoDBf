/*
 * Functions which LetoDB servers offered for index keys and filters, built
 * into LetoDBf so applications ported from LetoDB need no letoudf.hrb for them.
 * A letoudf.hrb defining a function with the same name does not replace these.
 */

/* Revers( "abcdef" ) --> "fedcba" */
FUNCTION Revers( cString )

   LOCAL cRet := "", n

   IF ! HB_ISSTRING( cString )
      RETURN cString
   ENDIF
   FOR n := Len( cString ) TO 1 STEP -1
      cRet += SubStr( cString, n, 1 )
   NEXT

   RETURN cRet
