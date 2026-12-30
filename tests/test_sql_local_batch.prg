REQUEST DBFCDX
REQUEST DBFNTX
PROCEDURE Main(cMode,cFlag)
   LOCAL a:=hb_DirBase()+"a.dbf", b:=hb_DirBase()+"b.dbf"
   LOCAL tables:={{"A",a},{"B",b}}, err, result, affected, path
#if defined(TEST_NTX) || defined(TEST_MIXED)
   tables:={Mapping(a),Mapping(b)}
#endif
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
      IF Driver(a)=="DBFNTX" .AND. leto_LocalTxAddIndex(ExtraIndex(a))==NIL
         Fail("Register index A")
      ENDIF
      IF Driver(b)=="DBFNTX" .AND. leto_LocalTxAddIndex(ExtraIndex(b))==NIL
         Fail("Register index B")
      ENDIF
      OpenTable(leto_LocalTxPath(a),"A1",.F.)
      IF ! FLock()
         Fail("Lock A")
      ENDIF
      OpenTable(leto_LocalTxPath(b),"B1",.F.)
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
   dbCreate(file,{{"ID","N",6,0},{"QTY","N",4,0},{"NOTE","M",10,0}},Driver(file))
   dbUseArea(.T.,Driver(file),file,"SEED",.F.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,qty)
   FieldPut(3,"memo")
   IF Driver(file)=="DBFNTX"
      INDEX ON QTY TO (Left(file,Len(file)-4)+".ntx")
      INDEX ON ID TO (ExtraIndex(file)) ADDITIVE
   ELSE
      INDEX ON QTY TAG QTY
   ENDIF
   dbCloseArea()
   RETURN

STATIC PROCEDURE Verify(file,qty,note)
   OpenTable(file,"VERIFY",.T.)
   OrdSetFocus(1)
   IF ! dbSeek(qty) .OR. FieldGet(2)!=qty .OR. RTrim(FieldGet(3))!=note
      Fail("Data or index mismatch")
   ENDIF
   IF Driver(file)=="DBFNTX"
      OrdSetFocus(2)
      IF !dbSeek(1) .OR. FieldGet(2)!=qty
         Fail("Additional index mismatch")
      ENDIF
   ENDIF
   dbCloseArea()
   RETURN

STATIC FUNCTION Driver(file)
#ifdef TEST_NTX
   RETURN "DBFNTX"
#elif defined(TEST_MIXED)
   RETURN iif(hb_FNameName(file)=="a","DBFNTX","DBFCDX")
#else
   HB_SYMBOL_UNUSED(file)
   RETURN "DBFCDX"
#endif

STATIC FUNCTION Mode(file)
   RETURN Driver(file)+"_EXCLUSIVE"

STATIC FUNCTION ExtraIndex(cFile)
   RETURN Left(cFile,Len(cFile)-4)+"_id.ntx"

STATIC FUNCTION Mapping(cFile)
   IF Driver(cFile)=="DBFNTX"
      RETURN {hb_FNameName(cFile),cFile,Mode(cFile),{ExtraIndex(cFile)}}
   ENDIF
   RETURN {hb_FNameName(cFile),cFile,Mode(cFile)}

STATIC PROCEDURE OpenTable(file,alias,readonly)
   dbUseArea(.T.,Driver(file),file,alias,.T.,readonly)
   IF Driver(file)=="DBFNTX"
      OrdListAdd(Left(file,Len(file)-4)+".ntx")
      OrdListAdd(ExtraIndex(file))
   ENDIF
   RETURN

STATIC PROCEDURE Fail(message)
   OutStd("FAIL: "+message+Chr(10))
   ErrorLevel(1)
   QUIT
   RETURN
