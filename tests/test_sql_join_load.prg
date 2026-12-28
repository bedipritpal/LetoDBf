/* Synthetic data only. Run through run_sql_join_load.py on a disposable server. */
REQUEST LETO

PROCEDURE Main(cPort,cRole,cWorker,cClients,cRows,cRounds,cBatch,cPartition,cFlag)
   LOCAL root, stock, sales, nWorker:=Val(cWorker), nClients:=Val(cClients)
   LOCAL nRows:=Val(cRows), nRounds:=Val(cRounds), nBatch:=Val(cBatch)
   LOCAL i, round, n, first, last, cur, err, started, elapsed, rows, ready, deadline
   LOCAL totalRows, expected
   ErrorBlock({|e| LoadError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable" .OR. ;
      nClients<1 .OR. nRows<1 .OR. nRounds<1 .OR. nBatch<1
      ErrorLevel(2)
      RETURN
   ENDIF
   IF cPartition!="disjoint" .AND. cPartition!="shared"
      ErrorLevel(2)
      RETURN
   ENDIF
   totalRows:=IIF(cPartition=="shared",nRows,nClients*nRows)
   root:="//127.0.0.1:"+cPort+"/"
   stock:=root+"load_stock.dbf"
   sales:=root+"load_sales.dbf"
   IF leto_Connect(root)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cRole=="seed"
      IF leto_File(stock) .OR. leto_File(sales)
         OutErr("Refusing to overwrite data"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(stock,{{"ID","N",10,0},{"QTY","N",10,0}},"LETO")
      dbUseArea(.T.,"LETO",stock,"SEED",.T.,.F.)
      INDEX ON ID TAG ID
      FOR i:=1 TO totalRows
         dbAppend()
         FieldPut(1,i)
         FieldPut(2,0)
      NEXT
      dbCommit()
      dbCloseArea()
      dbCreate(sales,{{"ID","N",10,0},{"PRICE","N",10,0}},"LETO")
      dbUseArea(.T.,"LETO",sales,"SEED",.T.,.F.)
      INDEX ON ID TAG ID
      FOR i:=1 TO totalRows
         dbAppend()
         FieldPut(1,i)
         FieldPut(2,0)
      NEXT
      dbCommit()
      dbCloseArea()
   CASE cRole=="worker"
      IF nWorker<1 .OR. nWorker>nClients
         ErrorLevel(2)
         RETURN
      ENDIF
      first:=IIF(cPartition=="shared",1,(nWorker-1)*nRows+1)
      last:=IIF(cPartition=="shared",nRows,nWorker*nRows)
      ready:="ready-"+hb_ntos(nWorker)
      MemoWrit(ready,"ready")
      deadline:=hb_MilliSeconds()+60000
      DO WHILE !File("start-load") .AND. hb_MilliSeconds()<deadline
         hb_idleSleep(0.01)
      ENDDO
      IF !File("start-load")
         OutErr("Start barrier timed out"+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      IF cPartition=="shared"
         IF !LoadShared(stock,sales,nWorker,nRows,nRounds,nBatch)
            ErrorLevel(1)
            RETURN
         ENDIF
      ELSE
      FOR round:=1 TO nRounds
         cur:=leto_SQLCursor("SELECT s.ID, s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ID " + ;
            "WHERE s.ID >= "+hb_ntos(first)+" AND s.ID <= "+hb_ntos(last)+" ORDER BY s.ID FOR UPDATE", ;
            "CUR",@err,{{"STOCK",stock,"LETO"},{"SALES",sales,"LETO"}})
         IF cur==NIL
            OutErr("Open failed: "+err+Chr(10))
            ErrorLevel(1)
            RETURN
         ENDIF
         IF LastRec()!=nRows
            OutErr("Unexpected cursor size"+Chr(10))
            ErrorLevel(1)
            RETURN
         ENDIF
         n:=0
         started:=hb_MilliSeconds()
         DO WHILE !Eof()
            FieldPut(2,FieldGet(2)+1)
            FieldPut(3,FieldGet(3)+1)
            n++
            IF n==nBatch .OR. RecNo()==LastRec()
               IF !leto_SQLCursorCommit(@err)
                  OutErr("Commit failed: "+err+Chr(10))
                  ErrorLevel(1)
                  RETURN
               ENDIF
               elapsed:=hb_MilliSeconds()-started
               OutStd("BATCH "+hb_ntos(elapsed)+Chr(10))
               n:=0
               started:=hb_MilliSeconds()
            ENDIF
            dbSkip()
         ENDDO
         dbCloseArea()
      NEXT
      ENDIF
   CASE cRole=="verify"
      expected:=IIF(cPartition=="shared",nRounds*nClients,nRounds)
      rows:=leto_SQLQuery("SELECT s.ID, s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ID ORDER BY s.ID", ;
         {{"STOCK",stock,"LETO"},{"SALES",sales,"LETO"}},@err)
      IF ValType(rows)!="A"
         OutErr("Verification failed: "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      IF Len(rows)!=totalRows
         OutErr("Wrong row count"+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      FOR i:=1 TO Len(rows)
         IF rows[i][1]!=i .OR. rows[i][2]!=expected .OR. rows[i][3]!=expected
            OutErr("Integrity check failed at row "+hb_ntos(i)+Chr(10))
            ErrorLevel(1)
            RETURN
         ENDIF
      NEXT
   OTHERWISE
      ErrorLevel(2)
      RETURN
   ENDCASE
   leto_Disconnect()
   ErrorLevel(0)
   RETURN

/* Shared ranges deliberately contend. Retry only pre-write conflicts. */
STATIC FUNCTION LoadShared(stock,sales,worker,nRows,nRounds,nBatch)
   LOCAL round, first, last, cur, err, attempt, started, ok
   FOR round:=1 TO nRounds
      first:=1
      DO WHILE first<=nRows
         last:=Min(nRows,first+nBatch-1)
         started:=hb_MilliSeconds()
         attempt:=0
         DO WHILE .T.
            cur:=leto_SQLCursor("SELECT s.ID, s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ID " + ;
               "WHERE s.ID >= "+hb_ntos(first)+" AND s.ID <= "+hb_ntos(last)+" ORDER BY s.ID FOR UPDATE", ;
               "CUR",@err,{{"STOCK",stock,"LETO"},{"SALES",sales,"LETO"}})
            IF cur==NIL
               OutErr("Open failed: "+err+Chr(10))
               RETURN .F.
            ENDIF
            IF LastRec()!=last-first+1
               OutErr("Unexpected cursor size"+Chr(10))
               RETURN .F.
            ENDIF
            DO WHILE !Eof()
               FieldPut(2,FieldGet(2)+1)
               FieldPut(3,FieldGet(3)+1)
               dbSkip()
            ENDDO
            ok:=leto_SQLCursorCommit(@err)
            IF !ok
               leto_SQLCursorRollback()
            ENDIF
            dbCloseArea()
            IF ok
               EXIT
            ENDIF
            IF !(err=="Source record is locked or unavailable" .OR. ;
                 err=="Source record changed; reopen cursor")
               OutErr("Commit failed: "+err+Chr(10))
               RETURN .F.
            ENDIF
            attempt++
            IF attempt>1000
               OutErr("Conflict retry limit exceeded"+Chr(10))
               RETURN .F.
            ENDIF
            OutStd("CONFLICT"+Chr(10))
            hb_idleSleep(0.001*(1+((worker+attempt)%11)))
         ENDDO
         OutStd("BATCH "+hb_ntos(hb_MilliSeconds()-started)+Chr(10))
         first:=last+1
      ENDDO
   NEXT
   RETURN .T.

STATIC FUNCTION LoadError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
