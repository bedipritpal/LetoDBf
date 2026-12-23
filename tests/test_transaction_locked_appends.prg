/* Shared table with a caller-owned file lock. Disposable server only.
 * Usage: <port> --disposable
 */
#include "dbinfo.ch"
REQUEST LETO
PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T., n
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txexclusive_test.dbf")
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txexclusive_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0},{"NOTE","M",10,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txexclusive_test.dbf","WA",.T.,.F.)
   INDEX ON ID TAG ID
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   IF !FLock()
      ErrorLevel(2)
      RETURN
   ENDIF
   leto_BeginTransaction()
   dbAppend(.F.)
   FieldPut(1,2)
   FieldPut(2,20)
   FieldPut(3,"first")
   dbCommit()
   dbAppend(.F.)
   FieldPut(1,3)
   FieldPut(2,30)
   dbCommit()
   dbGoTo(2)
   ok:=FieldGet(1)==2 .AND. FieldGet(3)=="first" .AND. RecCount()==3
   FieldPut(2,25)
   dbCommit()
   IF dbSeek(3)
      ok:=ok .AND. FieldGet(1)==3
   ELSE
      ok:=.F.
   ENDIF
   OrdSetFocus(0)
   dbGoBottom()
   ok:=ok .AND. RecNo()==3 .AND. FieldGet(1)==3
   dbSkip(-1)
   ok:=ok .AND. RecNo()==2 .AND. FieldGet(3)=="first"
   dbGoTop()
   ok:=ok .AND. RecNo()==1
   dbSkip(2)
   ok:=ok .AND. RecNo()==3
   IF ok
      ok:=leto_CommitTransaction(.F.)
   ELSE
      leto_Rollback(.F.)
   ENDIF
   IF ok
      dbGoTo(2)
      ok:=FieldGet(1)==2 .AND. FieldGet(2)==25 .AND. FieldGet(3)=="first"
      dbGoTo(3)
      ok:=ok .AND. FieldGet(1)==3 .AND. FieldGet(2)==30
   ENDIF
   IF ok
      leto_BeginTransaction()
      dbAppend(.F.)
      FieldPut(1,4)
      FieldPut(2,40)
      dbCommit()
      ok:=RecCount()==4
      leto_Rollback(.F.)
      dbGoTop()
      ok:=ok .AND. RecCount()==3
   ENDIF
   ok:=ok .AND. DbInfo(DBI_ISFLOCK)
   dbUnlock()
   dbCloseArea()
   leto_FErase(addr+"txexclusive_test.cdx")
   leto_FErase(addr+"txexclusive_test.fpt")
   leto_FErase(addr+"txexclusive_test.dbf")
   leto_Disconnect()
   OutStd("File-locked "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
