REQUEST DBFCDX
PROCEDURE Main(cMode,cFlag)
   LOCAL a:=hb_DirBase()+"a.dbf", b:=hb_DirBase()+"b.dbf"
   LOCAL tables:={{"A",a},{"B",b}}, err, result, affected, path
   IF cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cMode=="seed"
      Seed(a,10)
      Seed(b,20)
   CASE cMode=="commit"
      result:=leto_SQLExecLocalBatch({ ;
         {"UPDATE A SET QTY = 11, NOTE = 'alpha' WHERE ID = 1",NIL,"A"}, ;
         {"UPDATE B SET QTY = 21, NOTE = 'beta' WHERE ID = 1",NIL,"B"} },tables,@err,@affected)
      IF ValType(result)!="A"
         Fail("Commit: "+err)
      ENDIF
      Verify(a,11,"alpha")
      Verify(b,21,"beta")
   CASE cMode=="rollback"
      result:=leto_SQLExecLocalBatch({ ;
         {"UPDATE A SET QTY = 99, NOTE = 'wrong' WHERE ID = 1",NIL,"A"}, ;
         {"UPDATE B SET QTY = 'invalid' WHERE ID = 1",NIL,"B"} },tables,@err,@affected)
      IF result!=NIL .OR. affected!=NIL
         Fail("Invalid batch accepted")
      ENDIF
      Verify(a,11,"alpha")
      Verify(b,21,"beta")
   CASE cMode=="interrupt"
      path:=leto_LocalTxInit(a,@err,.F.,.T.,.T.)
      IF path==NIL .OR. leto_LocalTxAddTable(b)==NIL
         Fail("Prepare: "+err)
      ENDIF
      dbUseArea(.T.,"DBFCDX",leto_LocalTxPath(a),"A1",.T.,.F.)
      IF ! FLock()
         Fail("Lock A")
      ENDIF
      dbUseArea(.T.,"DBFCDX",leto_LocalTxPath(b),"B1",.T.,.F.)
      IF ! FLock() .OR. ! leto_LocalTxSeal()
         Fail("Seal")
      ENDIF
      FieldPut(2,99)
      FieldPut(3,"broken")
      dbCommit()
      A1->(FieldPut(2,88))
      A1->(FieldPut(3,"broken"))
      A1->(dbCommit())
      dbCloseAll()
      /* Leave the published journal for the next managed access. */
   CASE cMode=="recover"
      result:=leto_SQLExecLocalBatch({{"UPDATE A SET QTY = 11 WHERE ID = 1",NIL,"A"}}, ;
                                    tables,@err,@affected)
      IF ValType(result)!="A"
         Fail("Recover: "+err)
      ENDIF
      Verify(a,11,"alpha")
      Verify(b,21,"beta")
   OTHERWISE
      Fail("Unknown mode")
   ENDCASE
   OutStd(cMode+" OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Seed(file,qty)
   IF File(file)
      Fail("File exists")
   ENDIF
   dbCreate(file,{{"ID","N",6,0},{"QTY","N",4,0},{"NOTE","M",10,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",file,"SEED",.F.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,qty)
   FieldPut(3,"memo")
   INDEX ON QTY TAG QTY
   dbCloseArea()
   RETURN

STATIC PROCEDURE Verify(file,qty,note)
   dbUseArea(.T.,"DBFCDX",file,"VERIFY",.F.,.T.)
   OrdSetFocus("QTY")
   IF ! dbSeek(qty) .OR. FieldGet(2)!=qty .OR. RTrim(FieldGet(3))!=note
      Fail("Data or index mismatch")
   ENDIF
   dbCloseArea()
   RETURN

STATIC PROCEDURE Fail(message)
   OutStd("FAIL: "+message+Chr(10))
   ErrorLevel(1)
   QUIT
   RETURN
