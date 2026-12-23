/* Disposable fault-injection server only. Usage: <port> --disposable */
REQUEST LETO
PROCEDURE Main(cPort,cFlag)
   LOCAL addr, old, committed:=.T., ok:=.T., n
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txundo_append.dbf")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   SET DELETED OFF
   dbCreate(addr+"txundo_append.dbf",{{"ID","N",6,0},{"VAL","N",8,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txundo_append.dbf","UNDO",.T.,.F.)
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   leto_BeginTransaction()
   dbAppend(.F.)
   FieldPut(1,2)
   FieldPut(2,20)
   dbCommit()
   old:=ErrorBlock({|e| Break(e)})
   BEGIN SEQUENCE
      committed:=leto_CommitTransaction(.F.)
   RECOVER
      committed:=.F.
   END SEQUENCE
   ErrorBlock(old)
   IF committed
      ok:=.F.
   ENDIF
   dbGoTo(1)
   IF FieldGet(1)!=1 .OR. FieldGet(2)!=10 .OR. Deleted()
      ok:=.F.
   ENDIF
   n:=RecCount()
   IF n!=2
      ok:=.F.
   ELSE
      dbGoTo(2)
      IF !Deleted()
         ok:=.F.
      ENDIF
   ENDIF
   dbCloseArea()
   leto_FErase(addr+"txundo_append.dbf")
   leto_Disconnect()
   OutStd("Append undo "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
