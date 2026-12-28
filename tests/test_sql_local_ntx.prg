/* Disposable DBFNTX managed SQL test. */
REQUEST DBFNTX
PROCEDURE Main(cMode,cFlag)
   LOCAL file:=hb_DirBase()+"items.dbf", idx:=hb_DirBase()+"items.ntx"
   LOCAL idx2:=hb_DirBase()+"quantity.ntx"
   LOCAL src:={"ITEMS",file,"DBFNTX_EXCLUSIVE",{idx2}}, err, n, affected, path
   IF cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cMode=="seed"
      IF File(file)
         Fail("File already exists")
      ENDIF
      dbCreate(file,{{"ID","N",6,0},{"QTY","N",4,0},{"NOTE","M",10,0}},"DBFNTX")
      dbUseArea(.T.,"DBFNTX",file,"SEED",.F.,.F.)
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10)
      FieldPut(3,"first")
      dbAppend()
      FieldPut(1,2)
      FieldPut(2,20)
      FieldPut(3,"second")
      INDEX ON ID TO (idx)
      INDEX ON QTY TO (idx2)
      dbCloseArea()
   CASE cMode=="write"
      n:=leto_SQLExec("UPDATE ITEMS SET ID = 9, QTY = 42 WHERE ID = 1",NIL,@err,@affected,src)
      IF n!=1 .OR. affected!=1
         Fail("Update: "+err)
      ENDIF
      n:=leto_SQLExec("INSERT INTO ITEMS (ID, QTY, NOTE) VALUES (3, 30, 'third')",NIL,@err,@affected,src)
      IF n!=1
         Fail("Insert: "+err)
      ENDIF
      n:=leto_SQLExec("DELETE FROM ITEMS WHERE ID = 2",NIL,@err,@affected,src)
      IF n!=1
         Fail("Delete: "+err)
      ENDIF
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = 1 WHERE ID = 9",NIL,@err,@affected, ;
                      {"ITEMS",file,"DBFNTX_EXCLUSIVE",{idx2,idx2}})
      IF n!=NIL
         Fail("Duplicate index accepted")
      ENDIF
      Verify(file,idx,idx2)
   CASE cMode=="interrupt"
      path:=leto_LocalTxInit(file,@err,.F.,.T.)
      IF path==NIL
         Fail(err)
      ENDIF
      IF leto_LocalTxAddIndex(idx2)==NIL
         Fail("Cannot register second index")
      ENDIF
      dbUseArea(.T.,"DBFNTX",leto_LocalTxPath(path),"CRASH",.T.,.F.)
      OrdListAdd(leto_LocalTxPath(idx))
      OrdListAdd(leto_LocalTxPath(idx2))
      IF !FLock() .OR. !leto_LocalTxSeal()
         Fail("Cannot seal journal")
      ENDIF
      dbGoTop()
      FieldPut(1,77)
      FieldPut(3,"changed")
      dbCommit()
      dbCloseArea()
      /* Exit without ending the journal. */
   CASE cMode=="recover"
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = 0 WHERE ID = 999",NIL,@err,@affected,src)
      IF n!=0
         Fail("Recovery: "+err)
      ENDIF
      Verify(file,idx,idx2)
   OTHERWISE
      Fail("Unknown mode")
   ENDCASE
   OutStd(cMode+" OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Verify(file,idx,idx2)
   dbUseArea(.T.,"DBFNTX",file,"VERIFY",.F.,.T.)
   OrdListAdd(idx)
   IF !dbSeek(9) .OR. FieldGet(2)!=42 .OR. RTrim(FieldGet(3))!="first" .OR. !dbSeek(3)
      Fail("Index or memo mismatch")
   ENDIF
   OrdListAdd(idx2)
   OrdSetFocus(2)
   IF !dbSeek(42) .OR. FieldGet(1)!=9 .OR. !dbSeek(30) .OR. FieldGet(1)!=3
      Fail("Second index mismatch")
   ENDIF
   dbCloseArea()
   RETURN

STATIC PROCEDURE Fail(message)
   OutStd("FAIL: "+message+Chr(10))
   ErrorLevel(1)
   QUIT
   RETURN
