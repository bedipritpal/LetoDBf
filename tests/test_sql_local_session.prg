/* Run in an empty disposable directory. */
REQUEST DBFCDX

PROCEDURE Main(cFlag)
   LOCAL cDir:=hb_DirSepAdd(hb_cwd()), cA:=cDir+"session_a.dbf", cB:=cDir+"session_b.dbf"
   LOCAL aTables:={{"A",cA},{"B",cB}}, aRead:={{"A",cA,"DBFCDX"},{"B",cB,"DBFCDX"}}
   LOCAL cError,nResult,aRows
   IF cFlag!="--disposable" .OR. File(cA) .OR. File(cB)
      ErrorLevel(2)
      RETURN
   ENDIF
   ErrorBlock({|oError| Fail(oError:Description)})
   Seed(cA,10)
   Seed(cB,20)
   IF !leto_SQLLocalBegin(aTables,@cError)
      Fail("Begin: "+cError)
   ENDIF
   nResult:=leto_SQLExec("UPDATE A SET QTY = 11 WHERE ID = 1",NIL,@cError,NIL,{"A",cA,"DBFCDX_EXCLUSIVE"})
   IF nResult!=1
      Fail("Update A: "+cError)
   ENDIF
   aRows:=leto_SQLQuery("SELECT a.QTY, b.QTY AS BQ FROM A a JOIN B b ON a.ID = b.ID",aRead,@cError)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=11
      Fail("Read own changes: "+cError)
   ENDIF
   nResult:=leto_SQLExec("UPDATE B SET QTY = 21 WHERE ID = 1",NIL,@cError,NIL,{"B",cB,"DBFCDX_EXCLUSIVE"})
   IF nResult!=1 .OR. !leto_SQLLocalCommit(@cError)
      Fail("Commit: "+cError)
   ENDIF
   IF !leto_SQLLocalBegin(aTables,@cError)
      Fail("Second begin: "+cError)
   ENDIF
   nResult:=leto_SQLExec("UPDATE A SET QTY = 99 WHERE ID = 1",NIL,@cError,NIL,{"A",cA,"DBFCDX_EXCLUSIVE"})
   IF nResult!=1
      Fail("Second update: "+cError)
   ENDIF
   nResult:=leto_SQLExec("UPDATE B SET QTY = 'bad' WHERE ID = 1",NIL,@cError,NIL,{"B",cB,"DBFCDX_EXCLUSIVE"})
   IF nResult!=NIL .OR. leto_SQLLocalCommit(@cError)
      Fail("Failed statement did not prevent commit")
   ENDIF
   Verify(cA,11)
   Verify(cB,21)
   OutStd("Local SQL session OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Seed(cFile,nQty)
   dbCreate(cFile,{{"ID","N",6,0},{"QTY","N",8,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",cFile,"SEED",.F.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,nQty)
   INDEX ON QTY TAG QTY
   dbCloseArea()
   RETURN

STATIC PROCEDURE Verify(cFile,nQty)
   dbUseArea(.T.,"DBFCDX",cFile,"CHECK",.T.,.T.)
   OrdSetFocus("QTY")
   IF !dbSeek(nQty) .OR. FieldGet(2)!=nQty
      Fail("Incorrect data or index")
   ENDIF
   dbCloseArea()
   RETURN

STATIC PROCEDURE Fail(cMessage)
   FWrite(2,cMessage+Chr(10))
   ErrorLevel(1)
   QUIT
