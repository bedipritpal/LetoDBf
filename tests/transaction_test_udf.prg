/* Pure functions linked into both disposable test server and client. */
FUNCTION TxTestKey(nId,nValue)
   RETURN Abs(nId*10)+nValue

FUNCTION TxTestName(cName)
   RETURN Upper(Left(cName,3))
