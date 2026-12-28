/* Run only against the isolated disposable TLS server. */
#include "rddleto.ch"
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL endpoint, files, i, err, cur, rows, count, failures:=0, anchor, q
   ErrorBlock({|e| JoinTxError(e)})
   IF Empty(cPort) .OR. Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   endpoint:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(endpoint)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   files:={endpoint+"stock.dbf",endpoint+"sales.dbf",endpoint+"anchor.dbf"}
   FOR i:=1 TO Len(files)
      IF leto_File(files[i])
         OutStd("Refusing to overwrite test data"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
   NEXT
   dbCreate(files[1],{{"ID","N",6,0},{"QTY","N",10,0}},"LETO")
   dbUseArea(.T.,"LETO",files[1],"ANCHOR",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,100)
   dbCommit()
   dbCloseArea()
   dbCreate(files[3],{{"ID","N",6,0}},"LETO")
   dbUseArea(.T.,"LETO",files[3],"ANCHOR",.T.,.F.)
   anchor:=Select()
   dbCreate(files[2],{{"ITEM","N",6,0},{"PRICE","N",10,2}},"LETO")
   dbUseArea(.T.,"LETO",files[2],"SEED",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   dbCloseArea()
   q:="SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM FOR UPDATE"
   FOR i:=1 TO 2
      dbSelectArea(anchor)
      leto_BeginTransaction()
      IF !leto_InTransaction()
         OutStd("Begin failed"+Chr(10))
         failures++
         EXIT
      ENDIF
      count:=leto_SQLExec("UPDATE STOCK SET QTY = 110 WHERE ID = 1",NIL,@err)
      IF count!=1
         OutStd("SQL update: "+err+Chr(10))
         failures++
      ENDIF
      cur:=leto_SQLCursor(q,"CUR",@err)
      IF cur==NIL
         OutStd("Open JOIN: "+err+Chr(10))
         failures++
      ELSE
         IF FieldGet(1)!=110
            OutStd("JOIN did not see pending update"+Chr(10))
            failures++
         ENDIF
         FieldPut(1,120)
         FieldPut(2,25)
         IF !leto_SQLCursorCommit(@err)
            OutStd("JOIN write: "+err+Chr(10))
            failures++
         ENDIF
         dbSelectArea(cur)
         FieldPut(1,121)
         IF !leto_SQLCursorCommit(@err)
            OutStd("Second JOIN write: "+err+Chr(10))
            failures++
         ENDIF
         dbSelectArea(anchor)
         IF !leto_InTransaction()
            OutStd("JOIN ended caller transaction"+Chr(10))
            failures++
         ENDIF
         rows:=leto_SQLQuery("SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM",NIL,@err)
         IF ValType(rows)!="A"
            OutStd("Read pending: "+err+Chr(10))
            failures++
         ELSEIF Len(rows)!=1 .OR. rows[1][1]!=121 .OR. rows[1][2]!=25
            OutStd("Pending values not visible"+Chr(10))
            failures++
         ENDIF
         dbSelectArea(cur)
      ENDIF
      IF i==2 .AND. cur!=NIL
         dbSelectArea(cur)
         dbCloseArea()
         cur:=NIL
      ENDIF
      dbSelectArea(anchor)
      IF i==1
         leto_Rollback(.F.)
      ELSEIF !leto_CommitTransaction(.F.)
         OutStd("Outer commit failed"+Chr(10))
         failures++
      ENDIF
      IF cur!=NIL
         dbSelectArea(cur)
         IF leto_SQLCursorCommit(@err)
            /* Even an empty write set must reject an expired transaction. */
            OutStd("Expired cursor accepted"+Chr(10))
            failures++
         ENDIF
         dbCloseArea()
      ENDIF
      dbSelectArea(anchor)
      rows:=leto_SQLQuery("SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM",NIL,@err)
      IF ValType(rows)!="A"
         OutStd("Verification failed: "+err+Chr(10))
         failures++
      ELSEIF Len(rows)!=1 .OR. rows[1][1]!=IIF(i==1,100,121) .OR. rows[1][2]!=IIF(i==1,10,25)
         OutStd("Outer transaction result incorrect"+Chr(10))
         failures++
      ENDIF
   NEXT
   dbCloseAll()
   FOR EACH q IN files
      leto_FErase(q)
   NEXT
   leto_Disconnect()
   OutStd("JOIN transaction failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION JoinTxError(e)
   LOCAL i
   OutErr("Runtime: "+e:Description+" "+e:Operation+Chr(10))
   FOR i:=1 TO 12
      OutErr(ProcName(i)+"("+hb_ntos(ProcLine(i))+")"+Chr(10))
   NEXT
   ErrorLevel(3)
   QUIT
   RETURN NIL
