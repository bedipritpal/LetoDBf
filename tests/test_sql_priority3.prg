/* SQL OR, HAVING and outer joins on synthetic DBFs. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL files:={"p3a.dbf","p3b.dbf","p3c.dbf"}, driver:="DBFCDX"
   LOCAL src, endpoint, i, j, values:={{1,2,2,4},{2,2,3},{3,5}}, err, rows
   LOCAL failures:=0, affected, result
   ErrorBlock({|e| TestError(e)})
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
      FOR i:=1 TO Len(files)
         files[i]:=endpoint+files[i]
      NEXT
   ENDIF
   FOR i:=1 TO Len(files)
      IF IIF(driver=="LETO",leto_File(files[i]),File(files[i]))
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(files[i],{{"ID","N",6,0}},driver)
      dbUseArea(.T.,driver,files[i],"SEED",.T.,.F.)
      FOR j:=1 TO Len(values[i])
         dbAppend()
         FieldPut(1,values[i][j])
      NEXT
      INDEX ON ID TAG ID
      dbCloseArea()
   NEXT
   src:={{"A",files[1],driver},{"B",files[2],driver},{"C",files[3],driver}}
   CheckCount("SELECT a.ID FROM A a WHERE a.ID = 1 OR a.ID = 2 AND a.ID = 4",src,1,@failures)
   CheckCount("SELECT a.ID FROM A a WHERE (a.ID = 1 OR a.ID = 2) AND a.ID <> 1",src,2,@failures)
   CheckCount("SELECT a.ID FROM A a WHERE a.ID = 1 OR a.ID = 2 OR a.ID = 4",src,4,@failures)
   CheckCount("SELECT a.ID FROM A a RIGHT JOIN B b ON a.ID = b.ID",src,5,@failures)
   CheckCount("SELECT a.ID FROM A a FULL OUTER JOIN B b ON a.ID = b.ID",src,7,@failures)
   CheckCount("SELECT a.ID FROM A a FULL JOIN B b ON a.ID = b.ID WHERE a.ID IS NULL",src,1,@failures)
   CheckCount("SELECT c.ID FROM A a FULL JOIN B b ON a.ID = b.ID RIGHT JOIN C c ON b.ID = c.ID",src,2,@failures)
   rows:=leto_SQLQuery("SELECT a.ID, COUNT(*) AS N FROM A a GROUP BY a.ID HAVING COUNT(*) > 1 OR a.ID = 4 ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("HAVING failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2 .OR. rows[1][1]!=2 .OR. rows[1][2]!=2 .OR. rows[2][1]!=4
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, SUM(a.ID) AS TOTAL FROM A a GROUP BY a.ID HAVING TOTAL > 3 ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("HAVING alias failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2 .OR. rows[1][2]!=4 .OR. rows[2][2]!=4
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID FROM A a GROUP BY a.ID HAVING COUNT(*) > 1 ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("Hidden aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=1 .OR. Len(rows[1])!=1 .OR. rows[1][1]!=2
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, COUNT(b.ID) AS N FROM A a FULL JOIN B b ON a.ID = b.ID GROUP BY a.ID HAVING COUNT(b.ID) = 0",src,@err)
   IF ValType(rows)!="A"
      OutStd("Outer aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2
      failures++
   ENDIF
   IF driver=="LETO"
      result:=leto_SQLExec("UPDATE p3a SET ID = 9 WHERE ID = 1 OR ID = 4",NIL,@err,@affected)
      IF result!=2 .OR. affected!=2
         OutStd("UPDATE OR failed: "+err+Chr(10))
         failures++
      ENDIF
      result:=leto_SQLExec("DELETE FROM p3a WHERE ID = 9 OR ID = 2",NIL,@err,@affected)
      IF result!=4 .OR. affected!=4
         OutStd("DELETE OR failed: "+err+Chr(10))
         failures++
      ENDIF
   ENDIF
   FOR i:=1 TO Len(files)
      IF driver=="LETO"
         leto_FErase(files[i])
      ELSE
         FErase(files[i])
      ENDIF
   NEXT
   OutStd("SQL priority 3 failures "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC PROCEDURE CheckCount(sql,src,expected,failures)
   LOCAL err, rows:=leto_SQLQuery(sql,src,@err)
   IF ValType(rows)!="A"
      OutStd("Query failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=expected
      OutStd("Wrong row count: "+sql+Chr(10))
      failures++
   ENDIF
   RETURN

STATIC FUNCTION TestError(e)
   OutStd("SQL test error: "+e:Description+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
