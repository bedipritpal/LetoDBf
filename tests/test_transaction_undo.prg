/* Run only against a disposable server with an injected failure on the
 * second transaction command. Usage: <port> --disposable
 * Verifies that the first write is restored and later writes are skipped.
 */
REQUEST LETO
PROCEDURE Main(cPort,cFlag)
   LOCAL addr, n, ok:=.T., committed:=.T., old, caught:=NIL
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0 .OR. leto_File(addr+"txfault_test.dbf")
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txfault_test.dbf")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txfault_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txfault_test.dbf","FAULTTEST",.T.,.F.)
   FOR n:=1 TO 3
      dbAppend(.F.)
      FieldPut(1,n)
      FieldPut(2,10)
      dbCommit()
   NEXT
   leto_BeginTransaction()
   FOR n:=1 TO 3
      dbGoTo(n)
      IF ! RLock()
         ok:=.F.
         EXIT
      ENDIF
      FieldPut(2,20)
      dbCommit()
   NEXT
   old:=ErrorBlock({|e| Break(e)})
   BEGIN SEQUENCE
      committed:=leto_CommitTransaction(.F.)
   RECOVER USING caught
      committed:=.F.
   END SEQUENCE
   ErrorBlock(old)
   IF committed
      OutStd("Fault reported success"+Chr(10))
      ok:=.F.
   ENDIF
   dbGoTo(1)
   IF FieldGet(2)!=10
      OutStd("First operation not undone"+Chr(10))
      ok:=.F.
   ENDIF
   dbGoTo(2)
   IF FieldGet(2)!=10
      OutStd("Failed operation was applied"+Chr(10))
      ok:=.F.
   ENDIF
   dbGoTo(3)
   IF FieldGet(2)!=10
      OutStd("Operation after failure was applied"+Chr(10))
      ok:=.F.
   ENDIF
   dbCloseArea()
   leto_FErase(addr+"txfault_test.dbf")
   leto_Disconnect()
   OutStd("Fault injection "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
