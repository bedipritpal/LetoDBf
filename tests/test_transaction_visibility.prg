/* Disposable LETO server only. Usage: <port> --disposable [--require-visibility]
 * The optional flag turns the desired visibility into a regression gate.
 */
REQUEST LETO
PROCEDURE Main(cPort,cFlag,cStrict)
   LOCAL addr, err:="", rows, updated:=.F., appended:=.F., sqlAppend:=.F., sqlUpdate:=.F.
   LOCAL ok:=.T., owned:=.F., strict:=cStrict=="--require-visibility"
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txvis_test.dbf") .OR. leto_File(addr+"txvis_test.cdx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txvis_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0}},"LETO")
   owned:=.T.
   dbUseArea(.T.,"LETO",addr+"txvis_test.dbf","TXA",.T.,.F.)
   INDEX ON ID TAG ID
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txvis_test.dbf","TXB",.T.,.F.)
   TXB->(OrdSetFocus("ID"))
   TXA->(dbGoTop())
   TXA->(leto_BeginTransaction())
   IF ! TXA->(RLock())
      ok:=.F.
   ELSE
      TXA->VAL:=20
      TXA->(dbCommit())
      TXB->(dbGoTop())
      updated:=TXB->VAL==20
      rows:=leto_SQLQuery("SELECT VAL FROM txvis_test WHERE ID=1",NIL,@err)
      IF ValType(rows)=="A" .AND. Len(rows)==1
         sqlUpdate:=rows[1][1]==20
      ENDIF
      TXA->(dbAppend(.F.))
      IF NetErr()
         ok:=.F.
      ELSE
         TXA->ID:=2
         TXA->VAL:=30
         TXA->(dbCommit())
         TXB->(dbSeek(2))
         appended:=TXB->(Found()) .AND. TXB->VAL==30
         rows:=leto_SQLQuery("SELECT VAL FROM txvis_test WHERE ID=2",NIL,@err)
         sqlAppend:=ValType(rows)=="A" .AND. Len(rows)==1
      ENDIF
   ENDIF
   TXA->(leto_Rollback(.F.))
   TXB->(dbGoTop())
   IF TXB->VAL!=10 .OR. TXB->(dbSeek(2))
      OutStd("Rollback failed"+Chr(10))
      ok:=.F.
   ENDIF
   OutStd("Independent update visible: "+iif(updated,"yes","no")+Chr(10))
   OutStd("Independent append visible: "+iif(appended,"yes","no")+Chr(10))
   OutStd("SQL sees RDD update: "+iif(sqlUpdate,"yes","no")+Chr(10))
   OutStd("SQL sees RDD append: "+iif(sqlAppend,"yes","no")+Chr(10))
   TXB->(dbCloseArea())
   TXA->(dbCloseArea())
   IF owned
      leto_FErase(addr+"txvis_test.cdx")
      leto_FErase(addr+"txvis_test.dbf")
   ENDIF
   leto_Disconnect()
   ErrorLevel(iif(ok .AND. (!strict .OR. (updated .AND. appended .AND. sqlUpdate .AND. sqlAppend)),0,1))
   RETURN
