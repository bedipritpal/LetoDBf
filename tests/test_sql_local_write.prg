/* Run only in a disposable directory created by run_sql_local_write.py. */
REQUEST DBFCDX

PROCEDURE Main(cMode,cFlag)
   LOCAL file:=hb_DirBase()+"local_items.dbf", err, n, affected, path, rows
   LOCAL source:={"ITEMS",file,"DBFCDX_EXCLUSIVE"}
   IF cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   ErrorBlock({|e| TestError(e)})
   DO CASE
   CASE cMode=="seed"
      dbCreate(file,{{"ID","N",6,0},{"QTY","N",3,0},{"SRC","N",8,0},{"NOTE","M",10,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX",file,"SEED",.F.,.F.)
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10)
      FieldPut(3,20)
      FieldPut(4,"first")
      dbAppend()
      FieldPut(1,2)
      FieldPut(2,30)
      FieldPut(3,9999999)
      FieldPut(4,"second")
      INDEX ON ID TAG ID
      dbCloseArea()
   CASE cMode=="write"
      n:=leto_SQLExec("UPDATE ITEMS SET ID = 9 WHERE ID = 1 OR ID = 2",NIL,@err,@affected,source)
      IF n!=2
         Fail("Indexed key update: "+err)
      ENDIF
      n:=leto_SQLExec("UPDATE ITEMS SET ID = 1 WHERE QTY = 10",NIL,@err,@affected,source)
      IF n!=1
         Fail("Restore first key: "+err)
      ENDIF
      n:=leto_SQLExec("UPDATE ITEMS SET ID = 2 WHERE QTY = 30",NIL,@err,@affected,source)
      IF n!=1
         Fail("Restore second key: "+err)
      ENDIF
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = 42 WHERE ID = 1",NIL,@err,@affected,source)
      IF n!=1 .OR. affected!=1
         Fail("Update: "+err)
      ENDIF
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = SRC WHERE ID >= 1",NIL,@err,@affected,source)
      IF n!=NIL
         Fail("Overflow was accepted")
      ENDIF
      rows:=leto_SQLQuery("SELECT ID, QTY, NOTE FROM ITEMS ORDER BY ID",{{"ITEMS",file,"DBFCDX"}},@err)
      IF ValType(rows)!="A"
         Fail("Query: "+err)
      ELSEIF Len(rows)!=2 .OR. rows[1][2]!=42 .OR. rows[2][2]!=30 .OR. ;
         RTrim(rows[1][3])!="first"
         Fail("Rollback did not restore data")
      ENDIF
      n:=leto_SQLExec("INSERT INTO ITEMS (ID, QTY, SRC, NOTE) VALUES (3, 50, 1, 'third')",NIL,@err,@affected,source)
      IF n!=1
         Fail("Insert: "+err)
      ENDIF
      n:=leto_SQLExec("DELETE FROM ITEMS WHERE ID = 2 OR ID = 3",NIL,@err,@affected,source)
      IF n!=2
         Fail("Delete: "+err)
      ENDIF
   CASE cMode=="delta-interrupt"
      path:=leto_LocalTxInit(file,@err,.F.,.T.)
      IF path==NIL
         Fail(err)
      ENDIF
      dbUseArea(.T.,"DBFCDX",leto_LocalTxPath(path),"CRASH",.T.,.F.)
      IF !FLock() .OR. !leto_LocalTxSeal()
         Fail("Cannot prepare incremental interruption")
      ENDIF
      dbGoTop()
      FieldPut(2,99)
      FieldPut(4,"changed")
      dbCommit()
      dbCloseArea()
      /* Exit without ending the transaction to exercise recovery. */
   CASE cMode=="interrupt"
      path:=leto_LocalTxInit(file,@err)
      IF path==NIL
         Fail(err)
      ENDIF
      dbUseArea(.T.,"DBFCDX",path,"CRASH",.T.,.F.)
      IF !FLock() .OR. !leto_LocalTxSeal()
         Fail("Cannot prepare interruption")
      ENDIF
      dbGoTop()
      FieldPut(2,99)
      FieldPut(4,"changed")
      dbCommit()
      dbCloseArea()
      /* Exit without ending the journal, as after an interrupted writer. */
   CASE cMode=="recover"
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = 0 WHERE ID = 999",NIL,@err,@affected,source)
      IF n!=0
         Fail("Recovery: "+err)
      ENDIF
      dbUseArea(.T.,"DBFCDX",file,"VERIFY",.F.,.T.)
      OrdSetFocus("ID")
      IF !dbSeek(1) .OR. FieldGet(2)!=42 .OR. RTrim(FieldGet(4))!="first" .OR. RecCount()!=3
         OutStd("Seek="+hb_ValToExp(Found())+" QTY="+hb_ValToExp(FieldGet(2))+ ;
            " NOTE="+hb_ValToExp(FieldGet(4))+" COUNT="+hb_ntos(RecCount())+Chr(10))
         Fail("Recovery did not restore DBF, memo and index")
      ENDIF
      dbCloseArea()
   CASE cMode=="hold"
      dbUseArea(.T.,"DBFCDX",file,"HOLDER",.T.,.F.)
      IF !FLock()
         Fail("Cannot hold file lock")
      ENDIF
      hb_MemoWrit(hb_DirBase()+"locked.ready","ready")
      hb_idleSleep(20)
      dbCloseArea()
   CASE cMode=="read" .OR. cMode=="readhold"
      path:=leto_LocalSQLReadBegin(file,@err)
      IF path==NIL
         Fail("Read begin: "+err)
      ENDIF
      rows:=leto_SQLQuery("SELECT ID, QTY FROM ITEMS WHERE ID = 1",{{"ITEMS",path,"DBFCDX"}},@err)
      IF ValType(rows)!="A"
         Fail("Managed read: "+err)
      ENDIF
      IF cMode=="readhold"
         hb_MemoWrit(hb_DirBase()+"locked.ready","ready")
         hb_idleSleep(20)
      ENDIF
      IF !leto_LocalSQLReadEnd(@err)
         Fail("Read end: "+err)
      ENDIF
   CASE cMode=="conflict"
      n:=leto_SQLExec("UPDATE ITEMS SET QTY = 1 WHERE ID = 1",NIL,@err,@affected,source)
      IF n!=NIL
         Fail("External file lock was ignored")
      ENDIF
   OTHERWISE
      Fail("Unknown mode")
   ENDCASE
   OutStd(cMode+" OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Fail(message)
   OutStd("FAIL: "+message+Chr(10))
   ErrorLevel(1)
   QUIT
   RETURN

STATIC FUNCTION TestError(e)
   Fail(e:Description)
   RETURN NIL
