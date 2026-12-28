/* Synthetic, disposable two-table SQL batch benchmark. */
REQUEST DBFCDX
PROCEDURE Main(cMode,cValue)
   LOCAL a:=hb_DirBase()+"items.dbf", b:=hb_DirBase()+"audit.dbf"
   LOCAL err, result, started, value
   IF cMode=="seed"
      Seed(a)
      Seed(b)
   ELSEIF cMode=="update"
      value:=Val(cValue)
      started:=hb_MilliSeconds()
      result:=leto_SQLExecLocalBatch({ ;
         {"UPDATE ITEMS SET QTY = "+cValue+" WHERE ID = 1",NIL,"ITEMS"}, ;
         {"UPDATE AUDIT SET QTY = "+cValue+" WHERE ID = 1",NIL,"AUDIT"} }, ;
         {{"ITEMS",a},{"AUDIT",b}},@err)
      IF ValType(result)!="A" .OR. result[1]!=1 .OR. result[2]!=1
         OutStd("FAIL "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      OutStd("SQL_MS "+hb_ntos(hb_MilliSeconds()-started)+Chr(10))
      Verify(a,value)
      Verify(b,value)
   ELSE
      ErrorLevel(2)
   ENDIF
   RETURN

STATIC PROCEDURE Seed(file)
   LOCAL i
   IF File(file)
      ErrorLevel(2)
      QUIT
   ENDIF
   dbCreate(file,{{"ID","N",10,0},{"QTY","N",10,0},{"PAD","C",512,0},{"NOTE","M",10,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",file,"SEED",.F.,.F.)
   FOR i:=1 TO 180000
      dbAppend()
      FieldPut(1,i)
      FieldPut(2,1)
      FieldPut(3,Replicate("x",512))
   NEXT
   INDEX ON ID TAG ID
   dbCloseArea()
   RETURN

STATIC PROCEDURE Verify(file,value)
   dbUseArea(.T.,"DBFCDX",file,"VERIFY",.F.,.T.)
   OrdSetFocus("ID")
   IF ! dbSeek(1) .OR. FieldGet(2)!=value
      ErrorLevel(1)
      QUIT
   ENDIF
   dbCloseArea()
   RETURN
