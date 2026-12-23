/* Transaction nesting and maintenance guards. Disposable local server only. */
REQUEST LETO

STATIC FUNCTION Rejected(bAction)
   LOCAL old:=ErrorBlock({|e| Break(e)}), eCaught:=NIL
   BEGIN SEQUENCE
      Eval(bAction)
   RECOVER USING eCaught
   END SEQUENCE
   ErrorBlock(old)
   RETURN ValType(eCaught)=="O" .AND. eCaught:subCode==1031

PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T.
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txrules_test.dbf") .OR. leto_File(addr+"txrules_test.cdx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txrules_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txrules_test.dbf","T",.T.,.F.)
   INDEX ON ID TAG ID
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   leto_BeginTransaction()
   dbGoTop()
   IF ! RLock()
      ok:=.F.
   ELSE
      FieldPut(2,20)
      dbCommit()
      leto_BeginTransaction()
      ok:=leto_CommitTransaction(.F.) .AND. leto_InTransaction()
      ok:=Rejected({|| __dbPack()}) .AND. ok
      ok:=Rejected({|| __dbZap()}) .AND. ok
      ok:=Rejected({|| OrdListRebuild()}) .AND. ok
      ok:=Rejected({|| OrdDestroy("ID")}) .AND. ok
      leto_BeginTransaction()
      leto_Rollback(.F.)
      dbGoTop()
      ok:=ok .AND. ! leto_InTransaction() .AND. FieldGet(2)==10
      leto_BeginTransaction()
      IF RLock()
         FieldPut(2,30)
         dbCommit()
         leto_BeginTransaction()
         ok:=leto_CommitTransaction(.F.) .AND. ok
         ok:=leto_CommitTransaction(.F.) .AND. ok
         dbGoTop()
         ok:=ok .AND. ! leto_InTransaction() .AND. FieldGet(2)==30
      ELSE
         leto_Rollback(.F.)
         ok:=.F.
      ENDIF
   ENDIF
   dbCloseArea()
   leto_FErase(addr+"txrules_test.cdx")
   leto_FErase(addr+"txrules_test.dbf")
   leto_Disconnect()
   OutStd("Transaction rules "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
