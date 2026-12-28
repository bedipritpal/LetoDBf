/* Disjoint processes exercise server-side locks. Disposable TLS server only. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cRole,cFlag)
   LOCAL root, stock, sales, alias, err, caught, bError, ok, deadline
   ErrorBlock({|e| LockTestError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   root:="//127.0.0.1:"+cPort+"/"
   stock:=root+"lock_stock.dbf"
   sales:=root+"lock_sales.dbf"
   IF leto_Connect(root)<0
      OutStd("Connection failed"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cRole=="seed"
      IF leto_File(stock) .OR. leto_File(sales)
         OutStd("Refusing to overwrite test data"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(stock,{{"ID","N",6,0},{"QTY","N",10,0}},"LETO")
      dbUseArea(.T.,"LETO",stock,"SEED",.T.,.F.)
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,100)
      dbCloseArea()
      dbCreate(sales,{{"ITEM","N",6,0},{"PRICE","N",10,2}},"LETO")
      dbUseArea(.T.,"LETO",sales,"SEED",.T.,.F.)
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10)
      dbCloseArea()
   CASE cRole=="hold"
      dbUseArea(.T.,"LETO",sales,"HOLD",.T.,.F.)
      IF !RLock()
         OutStd("Cannot lock sales"+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      MemoWrit("lock_ready","1")
      deadline:=hb_MilliSeconds()+20000
      DO WHILE !File("lock_release") .AND. hb_MilliSeconds()<deadline
         hb_idleSleep(0.05)
      ENDDO
      dbUnlock()
      dbCloseArea()
   CASE cRole=="check"
      alias:=leto_SQLCursor("SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM FOR UPDATE", ;
         "CUR",@err,{{"STOCK",stock,"LETO"},{"SALES",sales,"LETO"}})
      IF alias==NIL
         OutStd("Cursor failed: "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      FieldPut(FieldPos("QTY"),80)
      FieldPut(FieldPos("PRICE"),20)
      ok:=leto_SQLCursorCommit(@err)
      IF ok .OR. !("locked" $ err)
         OutStd("Expected lock failure: "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      leto_SQLCursorRollback()
      dbCloseArea()
      dbUseArea(.T.,"LETO",stock,"VERIFY",.T.,.F.)
      IF FieldGet(2)!=100
         OutStd("Partial update after lock failure"+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      dbCloseArea()
   OTHERWISE
      ErrorLevel(2)
      RETURN
   ENDCASE
   leto_Disconnect()
   ErrorLevel(0)
   RETURN

STATIC FUNCTION LockTestError(e)
   OutStd("Runtime error: "+e:Description+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
