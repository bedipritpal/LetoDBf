/* Disposable server only. Verify joined DBF, memo and index after recovery. */
REQUEST LETO
PROCEDURE Main(cPort,cMode,cFlag)
   LOCAL root, stock, sales, alias, err, expected, cExpectedNote, ok:=.T., found, actual, cMemoVal, absent
   ErrorBlock({|e| JoinCrashError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   root:="//127.0.0.1:"+cPort+"/"
   stock:=root+"jc_stock.dbf"
   sales:=root+"jc_sales.dbf"
   IF leto_Connect(root)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cMode=="seed"
      IF leto_File(stock) .OR. leto_File(sales)
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(stock,{{"ID","N",6,0},{"QTY","N",8,0},{"NOTE","M",10,0}},"LETO")
      dbUseArea(.T.,"LETO",stock,"SEED",.T.,.F.)
      INDEX ON QTY TAG QTY
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10)
      FieldPut(3,"original stock")
      dbCommit()
      dbCloseArea()
      dbCreate(sales,{{"ITEM","N",6,0},{"PRICE","N",8,0},{"NOTE","M",10,0}},"LETO")
      dbUseArea(.T.,"LETO",sales,"SEED",.T.,.F.)
      INDEX ON PRICE TAG PRICE
      dbAppend()
      FieldPut(1,1)
      FieldPut(2,10)
      FieldPut(3,"original sale")
      dbCommit()
      dbCloseArea()
   CASE cMode=="write"
      alias:=leto_SQLCursor("SELECT s.QTY, s.NOTE AS STOCK_NOTE, v.PRICE, v.NOTE AS SALE_NOTE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM FOR UPDATE", ;
         "CUR",@err,{{"STOCK",stock,"LETO"},{"SALES",sales,"LETO"}})
      IF alias==NIL
         OutStd("Open failed: "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      FieldPut(FieldPos("QTY"),20)
      FieldPut(FieldPos("STOCK_NOTE"),"changed stock")
      FieldPut(FieldPos("PRICE"),20)
      FieldPut(FieldPos("SALE_NOTE"),"changed sale")
      ok:=leto_SQLCursorCommit(@err)
      IF !ok
         OutStd("Commit failed: "+err+Chr(10))
         /* Release local areas for this lost, disposable connection. */
         leto_Disconnect()
         ErrorLevel(1)
         RETURN
      ENDIF
      dbCloseArea()
   CASE cMode=="verify" .OR. cMode=="verify-commit"
      expected:=IIF(cMode=="verify",10,20)
      dbUseArea(.T.,"LETO",stock,"CHECK",.T.,.T.)
      OrdSetFocus("QTY")
      found:=dbSeek(expected)
      dbGoTo(1)
      actual:=FieldGet(2)
      cMemoVal:=FieldGet(3)
      cExpectedNote:=IIF(cMode=="verify","original stock","changed stock")
      absent:=dbSeek(IIF(expected==10,20,10))
      IF !found .OR. actual!=expected .OR. cMemoVal!=cExpectedNote .OR. absent
         OutStd("Stock: found="+hb_ValToStr(found)+" value="+hb_ValToStr(actual)+ ;
            " memo length="+hb_ntos(Len(cMemoVal))+" expected="+hb_ntos(Len(cExpectedNote))+" absent="+hb_ValToStr(absent)+Chr(10))
         ok:=.F.
      ENDIF
      dbCloseArea()
      dbUseArea(.T.,"LETO",sales,"CHECK",.T.,.T.)
      OrdSetFocus("PRICE")
      found:=dbSeek(expected)
      dbGoTo(1)
      actual:=FieldGet(2)
      cMemoVal:=FieldGet(3)
      cExpectedNote:=IIF(cMode=="verify","original sale","changed sale")
      absent:=dbSeek(IIF(expected==10,20,10))
      IF !found .OR. actual!=expected .OR. cMemoVal!=cExpectedNote .OR. absent
         OutStd("Sales: found="+hb_ValToStr(found)+" value="+hb_ValToStr(actual)+ ;
            " memo length="+hb_ntos(Len(cMemoVal))+" expected="+hb_ntos(Len(cExpectedNote))+" absent="+hb_ValToStr(absent)+Chr(10))
         ok:=.F.
      ENDIF
      dbCloseArea()
   OTHERWISE
      ok:=.F.
   ENDCASE
   leto_Disconnect()
   ErrorLevel(IIF(ok,0,1))
   RETURN

STATIC FUNCTION JoinCrashError(e)
   OutStd("Runtime error: "+e:Description+" "+e:Operation+" at "+ProcName(2)+":"+hb_ntos(ProcLine(2))+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
