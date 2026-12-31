/* Run in an empty directory or against the isolated TLS test server. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL files:={"jc_stock.dbf","jc_sales.dbf"}, src, c, i, err, alias
   LOCAL failures:=0, oldError, caught, failed, q, k, lOtherLocked
   ErrorBlock({|e| JoinTestError(e)})
   IF !Empty(cPort)
      IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
         ErrorLevel(2)
         RETURN
      ENDIF
      IF leto_Connect("//127.0.0.1:"+cPort+"/")<0
         ErrorLevel(2)
         RETURN
      ENDIF
      FOR i:=1 TO Len(files)
         files[i]:="//127.0.0.1:"+cPort+"/"+files[i]
      NEXT
   ENDIF
   RddSetDefault("DBFCDX")
   src:=Array(2)
   FOR i:=1 TO 2
      c:=files[i]
      IF IIF(Empty(cPort),File(c),leto_File(c))
         OutStd("Refusing to overwrite "+c+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
      src[i]:={IIF(i==1,"STOCK","SALES"),c,IIF(Empty(cPort),"DBFCDX","LETO")}
   NEXT
   dbCreate(files[1],{{"ID","N",6,0},{"QTY","N",10,0}},src[1][3])
   dbUseArea(.T.,src[1][3],files[1],"SEED",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,100)
   dbCloseArea()
   dbCreate(files[2],{{"ITEM","N",6,0},{"PRICE","N",10,2}},src[2][3])
   dbUseArea(.T.,src[2][3],files[2],"SEED",.T.,.F.)
   FOR i:=1 TO 2
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10*i)
   NEXT
   dbCloseArea()
   q:="SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM ORDER BY v.PRICE FOR UPDATE"
   IF Empty(cPort)
      alias:=leto_SQLCursor("SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM","CUR",@err,src)
   ELSE
      alias:=leto_SQLCursor(q,"CUR",@err,src)
   ENDIF
   IF alias==NIL
      OutStd("Open failed: "+err+Chr(10))
      failures++
   ELSEIF Empty(cPort)
      /* Local DBFCDX has no cross-file atomic transaction. */
      oldError:=ErrorBlock({|e| Break(e)})
      failed:=.F.
      BEGIN SEQUENCE
         FieldPut(FieldPos("QTY"),90)
      RECOVER USING caught
         failed:=ValType(caught)=="O"
      END SEQUENCE
      ErrorBlock(oldError)
      IF !failed
         OutStd("Local JOIN write was not rejected"+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
      IF leto_SQLCursor(q,"CUR",@err,src)!=NIL
         OutStd("Local FOR UPDATE was not rejected"+Chr(10))
         failures++
         dbCloseArea()
      ENDIF
   ELSE
      FieldPut(FieldPos("QTY"),90)
      dbSkip()
      IF FieldGet(FieldPos("QTY"))!=90
         OutStd("Shared source staging failed"+Chr(10))
         failures++
      ENDIF
      REPLACE PRICE WITH 25
      IF !leto_SQLCursorRollback() .OR. FieldGet(FieldPos("QTY"))!=100
         OutStd("Rollback failed"+Chr(10))
         failures++
      ENDIF
      dbGoTop()
      FieldPut(FieldPos("QTY"),80)
      FieldPut(FieldPos("PRICE"),12)
      dbSkip()
      FieldPut(FieldPos("PRICE"),22)
      IF !leto_SQLCursorCommit(@err)
         OutStd("Commit failed: "+err+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
      dbUseArea(.T.,src[1][3],files[1],"VERIFY",.T.,.F.)
      IF FieldGet(2)!=80
         OutStd("Stock not committed"+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
      dbUseArea(.T.,src[2][3],files[2],"VERIFY",.T.,.F.)
      IF FieldGet(2)!=12
         OutStd("First sale not committed"+Chr(10))
         failures++
      ENDIF
      dbSkip()
      IF FieldGet(2)!=22
         OutStd("Second sale not committed"+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
      alias:=leto_SQLCursor(q,"CUR",@err,src)
      IF alias!=NIL
         FieldPut(FieldPos("QTY"),70)
         FieldPut(FieldPos("PRICE"),99)
         dbUseArea(.T.,src[1][3],files[1],"OTHER",.T.,.F.)
         dbGoTop()
         lOtherLocked:=RLock()
         IF lOtherLocked
            FieldPut(2,60)
            dbCommit()
            dbUnlock()
         ENDIF
         dbCloseArea()
         dbSelectArea(alias)
         /* Shared physical areas can reject the competing lock immediately. */
         IF lOtherLocked
            failed:=!leto_SQLCursorCommit(@err)
            IF !failed
               OutStd("Concurrent update not rejected"+Chr(10))
               failures++
            ENDIF
         ENDIF
         leto_SQLCursorRollback()
         dbCloseArea()
         dbUseArea(.T.,src[2][3],files[2],"VERIFY",.T.,.F.)
         IF FieldGet(2)!=12
            OutStd("Conflict caused a partial update"+Chr(10))
            failures++
         ENDIF
         dbCloseArea()
      ELSE
         failures++
      ENDIF
   ENDIF
   alias:=leto_SQLCursor("SELECT s.ID AS STOCK_ID, v.ITEM AS SALE_ID FROM STOCK s JOIN SALES v ON s.ID = v.ITEM","CUR",@err,src)
   IF alias==NIL
      OutStd("Field aliases failed: "+err+Chr(10))
      failures++
   ELSE
      IF FieldPos("STOCK_ID")==0 .OR. FieldPos("SALE_ID")==0
         OutStd("Field aliases missing"+Chr(10))
         failures++
      ENDIF
      dbCloseArea()
   ENDIF
   IF Empty(cPort)
      FOR EACH k IN files
         FErase(k)
      NEXT
   ELSE
      FOR EACH k IN files
         leto_FErase(k)
      NEXT
      leto_Disconnect()
   ENDIF
   OutStd("JOIN cursor failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION JoinTestError(e)
   OutStd("Runtime error: "+e:Description+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
