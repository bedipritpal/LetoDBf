/* Synthetic aggregate checks on DBFCDX or a disposable TLS server. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL file:="aggregate_test.dbf", driver:="DBFCDX", endpoint, i, rows, err, src
   LOCAL failures:=0, cur
   ErrorBlock({|e| AggregateError(e)})
   IF !Empty(cPort)
      IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
         ErrorLevel(2)
         RETURN
      ENDIF
      endpoint:="//127.0.0.1:"+cPort+"/"
      IF leto_Connect(endpoint)<0
         ErrorLevel(2)
         RETURN
      ENDIF
      driver:="LETO"
      file:=endpoint+file
   ENDIF
   IF IIF(driver=="LETO",leto_File(file),File(file))
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(file,{{"ID","N",6,0},{"CAT","C",2,0},{"QTY","N",10,2}} ,driver)
   dbUseArea(.T.,driver,file,"SEED",.T.,.F.)
   FOR i:=1 TO 4
      dbAppend()
      FieldPut(1,i)
      FieldPut(2,IIF(i<=2,"A","B"))
      FieldPut(3,i*10)
   NEXT
   dbCommit()
   dbCloseArea()
   src:={{"DATASET",file,driver},{"OTHERSET",file,driver}}
   rows:=leto_SQLQuery("SELECT COUNT(*), COUNT(qty), SUM(qty), AVG(qty), MIN(qty), MAX(qty) FROM DATASET",src,@err)
   IF ValType(rows)!="A"
      OutStd("Aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=4 .OR. rows[1][2]!=4 .OR. ;
      rows[1][3]!=100 .OR. rows[1][4]!=25 .OR. rows[1][5]!=10 .OR. rows[1][6]!=40
      OutStd("Wrong aggregate"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(qty) AS total, COUNT(*) AS n FROM DATASET GROUP BY cat ORDER BY total DESC",src,@err)
   IF ValType(rows)!="A"
      OutStd("Group failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2 .OR. RTrim(rows[1][1])!="B" .OR. rows[1][2]!=70 .OR. rows[1][3]!=2 .OR. ;
      RTrim(rows[2][1])!="A" .OR. rows[2][2]!=30
      OutStd("Wrong groups"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, id, SUM(qty) FROM DATASET GROUP BY cat, id ORDER BY cat, id",src,@err)
   IF ValType(rows)!="A"
      OutStd("Multiple groups failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=4
      failures++
   ELSE
      FOR i:=1 TO 4
         IF rows[i][2]!=i .OR. rows[i][3]!=i*10
            failures++
         ENDIF
      NEXT
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty), AVG(qty), MIN(qty), MAX(qty) FROM DATASET WHERE id > 99",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=0 .OR. rows[1][2]!=NIL .OR. ;
      rows[1][3]!=NIL .OR. rows[1][4]!=NIL .OR. rows[1][5]!=NIL
      OutStd("Wrong empty aggregate"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, COUNT(*) FROM DATASET WHERE id > 99 GROUP BY cat",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=0
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, COUNT(b.ID) AS n, COUNT(*) AS total FROM DATASET a " + ;
      "LEFT JOIN OTHERSET b ON a.ID = b.ID WHERE a.ID <= 3 GROUP BY a.ID ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("Join aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=3
      failures++
   ELSE
      FOR i:=1 TO 3
         IF rows[i][1]!=i .OR. rows[i][2]!=1 .OR. rows[i][3]!=1
            failures++
         ENDIF
      NEXT
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, COUNT(b.ID), COUNT(*) FROM DATASET a " + ;
      "LEFT JOIN OTHERSET b ON a.ID = b.QTY GROUP BY a.ID ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("NULL aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=4
      failures++
   ELSE
      FOR i:=1 TO 4
         IF rows[i][1]!=i .OR. rows[i][2]!=0 .OR. rows[i][3]!=1
            failures++
         ENDIF
      NEXT
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, COUNT(*) FROM DATASET GROUP BY cat, cat",src,@err)
   IF rows!=NIL
      OutStd("Duplicate GROUP BY accepted"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(cat) FROM DATASET GROUP BY cat",src,@err)
   IF rows!=NIL
      OutStd("Non-numeric SUM accepted"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(qty) FROM DATASET",src,@err)
   IF rows!=NIL
      OutStd("Ungrouped field accepted"+Chr(10))
      failures++
   ENDIF
   cur:=leto_SQLCursor("SELECT COUNT(*) FROM DATASET","CUR",@err,src)
   IF cur!=NIL
      OutStd("Aggregate cursor accepted"+Chr(10))
      failures++
      dbCloseArea()
   ENDIF
   IF driver=="LETO"
      leto_FErase(file)
      leto_Disconnect()
   ELSE
      FErase(file)
   ENDIF
   OutStd("Aggregate failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION AggregateError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+" at "+ProcName(2)+":"+hb_ntos(ProcLine(2))+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
