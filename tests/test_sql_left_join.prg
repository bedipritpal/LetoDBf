/* Run in an empty temporary directory with synthetic data. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL files:={"left_a.dbf","left_b.dbf","left_c.dbf"}, src, i, q, rows, err, stats
   LOCAL failures:=0, driver:="DBFCDX", endpoint
   ErrorBlock({|e| LeftTestError(e)})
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
   FOR EACH q IN files
      IF IIF(driver=="LETO",leto_File(q),File(q))
         ErrorLevel(2)
         RETURN
      ENDIF
   NEXT
   FOR EACH q IN files
      dbCreate(q,{{"ID","N",6,0},{"REF","N",6,0}},driver)
      dbUseArea(.T.,driver,q,"SEED",.T.,.F.)
      DO CASE
      CASE q==files[1]
         FOR i:=1 TO 3
            dbAppend()
            FieldPut(1,i)
         NEXT
      CASE q==files[2]
         FOR i:=1 TO 3
            dbAppend()
            FieldPut(1,i+10)
            FieldPut(2,IIF(i==3,2,1))
         NEXT
      OTHERWISE
         dbAppend()
         FieldPut(1,100)
         FieldPut(2,11)
      ENDCASE
      dbCloseArea()
   NEXT
   src:={{"A",files[1],driver},{"B",files[2],driver},{"C",files[3],driver}}
   q:="SELECT a.ID, b.ID AS BID, c.ID AS CID FROM A a LEFT JOIN B b ON a.ID = b.REF " + ;
      "LEFT OUTER JOIN C c ON b.ID = c.REF ORDER BY a.ID, b.ID"
   rows:=leto_SQLQuery(q,src,@err,@stats)
   IF ValType(rows)!="A"
      OutStd("Query failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=4
      OutStd("Wrong row count"+Chr(10))
      failures++
   ELSE
      IF rows[1][1]!=1 .OR. rows[1][2]!=11 .OR. rows[1][3]!=100 .OR. ;
         rows[2][1]!=1 .OR. rows[2][2]!=12 .OR. rows[2][3]!=NIL .OR. ;
         rows[3][1]!=2 .OR. rows[3][2]!=13 .OR. rows[3][3]!=NIL .OR. ;
         rows[4][1]!=3 .OR. rows[4][2]!=NIL .OR. rows[4][3]!=NIL
         OutStd("Incorrect null extension"+Chr(10))
         failures++
      ENDIF
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID FROM A a LEFT JOIN B b ON a.ID = b.REF WHERE b.ID IS NULL",src,@err)
   IF ValType(rows)!="A"
      OutStd("IS NULL failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=3
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID FROM A a LEFT JOIN B b ON a.ID = b.REF WHERE b.ID IS NOT NULL",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=3
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*) FROM A a LEFT JOIN B b ON a.ID = b.REF WHERE b.ID IS NULL",src,@err)
   IF ValType(rows)!="A"
      OutStd("Filtered aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=1
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, c.ID AS CID FROM A a LEFT JOIN B b ON a.ID = b.REF " + ;
      "JOIN C c ON b.ID = c.REF",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=1 .OR. rows[1][2]!=100
      failures++
   ENDIF
   /* A WHERE rejection of a matched row must not create a null row. */
   rows:=leto_SQLQuery("SELECT a.ID FROM A a LEFT JOIN B b ON a.ID = b.REF WHERE b.ID = 99",src,@err)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=0
      failures++
   ENDIF
   dbUseArea(.T.,driver,files[2],"SEED",.T.,.F.)
   INDEX ON REF TAG REF
   dbCloseArea()
   rows:=leto_SQLQuery(q,src,@err,@stats)
   IF ValType(rows)!="A"
      OutStd("Indexed query failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=4
      failures++
   ELSEIF rows[4][2]!=NIL .OR. rows[4][3]!=NIL
      failures++
   ENDIF
   FOR EACH q IN files
      IF driver=="LETO"
         leto_FErase(q)
      ELSE
         FErase(q)
      ENDIF
   NEXT
   IF driver=="LETO"
      leto_Disconnect()
   ELSE
      FErase("left_b.cdx")
   ENDIF
   OutStd("LEFT JOIN failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION LeftTestError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
