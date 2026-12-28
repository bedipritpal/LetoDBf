/* Editable LEFT JOIN cursor. Run only with a disposable TLS server. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL endpoint, files, src, err, cur, rows, i, failures:=0
   LOCAL q:="SELECT a.ID AS AID, a.QTY AS QTY, b.ITEM AS BID, b.PRICE AS PRICE " + ;
      "FROM A a LEFT JOIN B b ON a.ID = b.ITEM ORDER BY a.ID, b.PRICE FOR UPDATE"
   ErrorBlock({|e| TestError(e)})
   IF Empty(cPort) .OR. Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   endpoint:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(endpoint)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   files:={endpoint+"leftw_a.dbf",endpoint+"leftw_b.dbf"}
   FOR i:=1 TO Len(files)
      IF leto_File(files[i])
         ErrorLevel(2)
         RETURN
      ENDIF
   NEXT
   src:={{"A",files[1],"LETO"},{"B",files[2],"LETO"}}
   dbCreate(files[1],{{"ID","N",6,0},{"QTY","N",8,0}},"LETO")
   dbUseArea(.T.,"LETO",files[1],"SEED",.T.,.F.)
   FOR i:=1 TO 3
      dbAppend()
      FieldPut(1,i)
      FieldPut(2,100*i)
   NEXT
   dbCloseArea()
   dbCreate(files[2],{{"ITEM","N",6,0},{"PRICE","N",8,0}},"LETO")
   dbUseArea(.T.,"LETO",files[2],"SEED",.T.,.F.)
   FOR i:=1 TO 3
      dbAppend()
      FieldPut(1,IIF(i<3,1,2))
      FieldPut(2,10*i)
   NEXT
   dbCloseArea()
   cur:=leto_SQLCursor(q,"CUR",@err,src)
   IF cur==NIL
      OutStd("Open: "+err+Chr(10))
      failures++
   ELSE
      FieldPut(FieldPos("QTY"),90)
      FieldPut(FieldPos("PRICE"),12)
      dbSkip()
      IF FieldGet(FieldPos("QTY"))!=90
         failures++
      ENDIF
      dbSkip(2)
      IF FieldGet(FieldPos("BID"))!=NIL .OR. FieldGet(FieldPos("PRICE"))!=NIL
         OutStd("Missing side is not NIL"+Chr(10))
         failures++
      ENDIF
      IF !RejectPut(FieldPos("PRICE"),99)
         OutStd("Missing side accepted write"+Chr(10))
         failures++
      ENDIF
      dbGoTop()
      IF !RejectPut(FieldPos("AID"),9) .OR. !RejectPut(FieldPos("BID"),9)
         OutStd("Join key accepted write"+Chr(10))
         failures++
      ENDIF
      IF !leto_SQLCursorCommit(@err)
         OutStd("Commit: "+err+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
   ENDIF
   rows:=leto_SQLQuery("SELECT a.QTY, b.PRICE FROM A a LEFT JOIN B b ON a.ID = b.ITEM ORDER BY a.ID, b.PRICE",src,@err)
   IF ValType(rows)!="A"
      OutStd("Verify: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=4 .OR. rows[1][1]!=90 .OR. rows[1][2]!=12 .OR. ;
      rows[2][1]!=90 .OR. rows[3][1]!=200 .OR. rows[4][2]!=NIL
      OutStd("Incorrect committed values"+Chr(10))
      failures++
   ENDIF
   cur:=leto_SQLCursor(q,"CUR",@err,src)
   IF cur==NIL
      failures++
   ELSE
      FieldPut(FieldPos("QTY"),77)
      IF !leto_SQLCursorRollback() .OR. FieldGet(FieldPos("QTY"))!=90
         OutStd("Rollback failed"+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
   ENDIF
   /* An enlisted cursor must leave the caller's transaction open. */
   dbUseArea(.T.,"LETO",files[1],"ANCHOR",.T.,.F.)
   leto_BeginTransaction()
   IF !leto_InTransaction()
      OutStd("Begin transaction failed"+Chr(10))
      failures++
   ELSE
      cur:=leto_SQLCursor("SELECT a.QTY, b.PRICE FROM leftw_a a LEFT JOIN leftw_b b " + ;
         "ON a.ID = b.ITEM ORDER BY a.ID, b.PRICE FOR UPDATE","CUR",@err)
      IF cur==NIL
         OutStd("Enlisted open: "+err+Chr(10))
         failures++
      ELSE
         FieldPut(FieldPos("QTY"),75)
         IF !leto_SQLCursorCommit(@err)
            OutStd("Enlisted commit: "+err+Chr(10))
            failures++
         ENDIF
         dbSelectArea("ANCHOR")
         IF !leto_InTransaction()
            OutStd("Caller transaction ended"+Chr(10))
            failures++
         ENDIF
         dbSelectArea(cur)
         dbCloseArea()
      ENDIF
      dbSelectArea("ANCHOR")
      leto_Rollback(.F.)
   ENDIF
   dbSelectArea("ANCHOR")
   dbCloseArea()
   rows:=leto_SQLQuery("SELECT a.QTY FROM A a WHERE a.ID = 1",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=90
      OutStd("Caller rollback failed"+Chr(10))
      failures++
   ENDIF
   FOR i:=1 TO Len(files)
      leto_FErase(files[i])
   NEXT
   leto_Disconnect()
   OutStd("LEFT JOIN write failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION RejectPut(field,value)
   LOCAL old:=ErrorBlock({|e| Break(e)}), rejected:=.F.
   BEGIN SEQUENCE
      FieldPut(field,value)
   RECOVER
      rejected:=.T.
   END SEQUENCE
   ErrorBlock(old)
   RETURN rejected

STATIC FUNCTION TestError(e)
   OutStd("Runtime: "+e:Description+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
