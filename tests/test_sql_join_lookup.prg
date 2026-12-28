/* Run in an empty temporary directory. */
REQUEST DBFCDX

PROCEDURE Main()
   LOCAL files:={"lookup_outer.dbf","lookup_inner.dbf"}, i, rows, stats, err
   LOCAL src, q, failures:=0, start, elapsed, baseline, scans:=0, outerId, matches:=0
   ErrorBlock({|e| LookupError(e)})
   FOR EACH q IN files
      IF File(q)
         OutStd("Refusing to overwrite existing files"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
   NEXT
   RddSetDefault("DBFCDX")
   dbCreate(files[1],{{"ID","N",6,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",files[1],"OUTER",.T.,.F.)
   FOR i:=1 TO 300
      dbAppend()
      FieldPut(1,i)
   NEXT
   dbCloseArea()
   dbCreate(files[2],{{"REF","N",6,0},{"VAL","N",6,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",files[2],"INNER",.T.,.F.)
   FOR i:=1 TO 600
      dbAppend()
      FieldPut(1,Int((i-1)/2)+1)
      FieldPut(2,i)
   NEXT
   dbCloseArea()
   src:={{"A",files[1],"DBFCDX"},{"B",files[2],"DBFCDX"}}
   q:="SELECT a.ID, b.VAL FROM A a JOIN B b ON a.ID = b.REF ORDER BY b.VAL"
   /* Measure the former nested scan with the same data. */
   dbUseArea(.T.,"DBFCDX",files[1],"OA",.T.,.T.)
   dbUseArea(.T.,"DBFCDX",files[2],"IB",.T.,.T.)
   start:=hb_MilliSeconds()
   OA->(dbGoTop())
   DO WHILE !OA->(Eof())
      outerId:=OA->ID
      IB->(dbGoTop())
      DO WHILE !IB->(Eof())
         scans++
         IF IB->REF==outerId
            matches++
         ENDIF
         IB->(dbSkip())
      ENDDO
      OA->(dbSkip())
   ENDDO
   elapsed:=hb_MilliSeconds()-start
   dbCloseArea()
   dbSelectArea("OA")
   dbCloseArea()
   OutStd("Nested scan: "+hb_ntos(elapsed)+" ms, visited "+hb_ntos(scans)+Chr(10))
   start:=hb_MilliSeconds()
   rows:=leto_SQLQuery(q,src,@err,@stats)
   elapsed:=hb_MilliSeconds()-start
   IF ValType(rows)!="A"
      OutStd("Query failed: "+err+Chr(10))
      failures++
   ELSE
      baseline:=AClone(rows)
      IF Len(rows)!=matches .OR. stats[2]>2 .OR. stats[3]>1800
         OutStd("Unexpected scan count or result size"+Chr(10))
         failures++
      ENDIF
      FOR i:=1 TO Len(rows)
         IF rows[i][1]!=Int((i-1)/2)+1 .OR. rows[i][2]!=i
            OutStd("Incorrect join row"+Chr(10))
            failures++
            EXIT
         ENDIF
      NEXT
      OutStd("Unindexed JOIN: "+hb_ntos(elapsed)+" ms, scans "+hb_ntos(stats[2])+ ;
         ", visited "+hb_ntos(stats[3])+Chr(10))
      dbUseArea(.T.,"DBFCDX",files[2],"INNER",.T.,.F.)
      INDEX ON REF TAG REF
      dbCloseArea()
      rows:=leto_SQLQuery(q,src,@err,@stats)
      IF ValType(rows)!="A"
         OutStd("Indexed query failed: "+err+Chr(10))
         failures++
      ELSEIF Len(rows)!=Len(baseline)
         failures++
      ELSE
         FOR i:=1 TO Len(rows)
            IF rows[i][1]!=baseline[i][1] .OR. rows[i][2]!=baseline[i][2]
               failures++
               EXIT
            ENDIF
         NEXT
      ENDIF
   ENDIF
   FOR EACH q IN files
      FErase(q)
   NEXT
   FErase("lookup_inner.cdx")
   IF !LookupLimitTest()
      failures++
   ENDIF
   OutStd("Lookup failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION LookupError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL

STATIC FUNCTION LookupLimitTest()
   LOCAL files:={"limit_a.dbf","limit_b.dbf"}, q, i, rows, err, stats, ok
   FOR EACH q IN files
      IF File(q)
         OutStd("Refusing to overwrite "+q+Chr(10))
         RETURN .F.
      ENDIF
   NEXT
   FOR EACH q IN files
      dbCreate(q,{{"ID","N",8,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX",q,"SEED",.T.,.F.)
      IF q==files[1]
         dbAppend()
         FieldPut(1,1)
         dbAppend()
         FieldPut(1,32769)
      ELSE
         FOR i:=1 TO 32769
            dbAppend()
            FieldPut(1,i)
         NEXT
      ENDIF
      dbCloseArea()
   NEXT
   rows:=leto_SQLQuery("SELECT a.ID FROM A a JOIN B b ON a.ID = b.ID ORDER BY a.ID", ;
      {{"A",files[1],"DBFCDX"},{"B",files[2],"DBFCDX"}},@err,@stats)
   ok:=ValType(rows)=="A"
   IF ok
      ok:=Len(rows)==2 .AND. rows[1][1]==1 .AND. rows[2][1]==32769 .AND. stats[2]>=4
   ENDIF
   IF !ok
      OutStd("Lookup limit fallback failed: "+err+Chr(10))
   ENDIF
   FOR EACH q IN files
      FErase(q)
   NEXT
   RETURN ok
