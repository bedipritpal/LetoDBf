/* Synthetic aggregate checks on DBFCDX or a disposable TLS server. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL file:="aggregate_test.dbf", otherFile:="aggregate_other.dbf", driver:="DBFCDX", endpoint, i, rows, err, src
   LOCAL failures:=0, cur, aStats, aRow, nGroupA, nGroupB, nGroupNil
   LOCAL cEmpty:="aggregate_empty.dbf"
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
      otherFile:=endpoint+otherFile
   ENDIF
   IF IIF(driver=="LETO",leto_File(file) .OR. leto_File(otherFile),File(file) .OR. File(otherFile))
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(file,{{"ID","N",6,0},{"CAT","C",2,0},{"QTY","N",10,2}, ;
      {"DAY","D",8,0}} ,driver)
   dbUseArea(.T.,driver,file,"SEED",.T.,.F.)
   FOR i:=1 TO 4
      dbAppend()
      FieldPut(1,i)
      FieldPut(2,IIF(i<=2,"A","B"))
      FieldPut(3,i*10+0.25)
      FieldPut(4,SToD("2026010"+hb_ntos(i)))
   NEXT
   dbCommit()
   dbCloseArea()
   dbCreate(otherFile,{{"ID","N",6,0},{"CAT","C",2,0},{"QTY","N",10,2}, ;
      {"DAY","D",8,0}} ,driver)
   dbUseArea(.T.,driver,otherFile,"SEED2",.T.,.F.)
   FOR EACH i IN {1,3,4,5}
      dbAppend()
      FieldPut(1,i)
      FieldPut(2,IIF(i<=2,"A","B"))
      FieldPut(3,i*10+0.25)
      FieldPut(4,SToD("2026010"+hb_ntos(i)))
   NEXT
   dbCommit()
   dbCloseArea()
   IF driver=="LETO"
      cEmpty:=endpoint+cEmpty
   ENDIF
   IF IIF(driver=="LETO",leto_File(cEmpty),File(cEmpty))
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(cEmpty,{{"ID","N",6,0},{"CAT","C",2,0},{"QTY","N",10,2}, ;
      {"DAY","D",8,0}},driver)
   src:={{"DATASET",file,driver},{"OTHERSET",otherFile,driver},{"EMPTYSET",cEmpty,driver}}
   IF driver=="LETO"
      rows:=leto_SQLQuery("SELECT COUNT(*), SUM(b.qty) FROM EMPTYSET a FULL JOIN OTHERSET b ON a.id = b.id",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=4 .OR. rows[1][2]!=131 .OR. aStats[4]!=1
         OutStd("FULL JOIN empty left aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*), SUM(a.qty) FROM OTHERSET a FULL JOIN EMPTYSET b ON a.id = b.id",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=4 .OR. rows[1][2]!=131 .OR. aStats[4]!=1
         OutStd("FULL JOIN empty right aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT a.id, b.id FROM EMPTYSET a FULL JOIN OTHERSET b ON a.id = b.id ORDER BY b.id",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=4 .OR. rows[1][1]!=NIL .OR. rows[1][2]!=1 .OR. ;
         rows[4][1]!=NIL .OR. rows[4][2]!=5 .OR. aStats[3]!=0
         OutStd("FULL JOIN empty left detail failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT a.id, b.id FROM OTHERSET a FULL JOIN EMPTYSET b ON a.id = b.id ORDER BY a.id",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=4 .OR. rows[1][1]!=1 .OR. rows[1][2]!=NIL .OR. ;
         rows[4][1]!=5 .OR. rows[4][2]!=NIL .OR. aStats[3]!=0
         OutStd("FULL JOIN empty right detail failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*), COUNT(a.id), SUM(b.qty) FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id WHERE a.id = 2 OR b.id = 5",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=2 .OR. ;
         rows[1][2]!=1 .OR. rows[1][3]!=50.25 .OR. aStats[4]!=1
         OutStd("Filtered FULL JOIN aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT a.id, b.id FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id WHERE a.id = 2 OR b.id = 5 ORDER BY a.id",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. rows[1][1]!=2 .OR. rows[1][2]!=NIL .OR. ;
         rows[2][1]!=NIL .OR. rows[2][2]!=5 .OR. aStats[3]!=0
         OutStd("Filtered FULL JOIN detail failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*) FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id WHERE a.id IS NULL",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=1 .OR. aStats[4]!=1
         OutStd("FULL JOIN null filter failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*), SUM(b.qty) FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.qty",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=8 .OR. ;
         rows[1][2]!=131 .OR. aStats[4]!=1
         OutStd("FULL JOIN without matches failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*) FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id WHERE a.id <> 1",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=3 .OR. aStats[4]!=1
         OutStd("FULL JOIN null comparison failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
      rows:=leto_SQLQuery("SELECT COUNT(*), SUM(b.qty) FROM DATASET a FULL JOIN OTHERSET b ON a.cat = b.cat",src,@err,@aStats)
      IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=8 .OR. ;
         rows[1][2]!=262 .OR. aStats[4]!=1
         OutStd("Multiple-match FULL JOIN aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty), AVG(qty) FROM DATASET",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=4 .OR. ;
      rows[1][2]!=101 .OR. rows[1][3]!=25.25
      OutStd("Scalar aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote scalar aggregate scanned rows in the client"+Chr(10))
      failures++
   ELSEIF driver!="LETO" .AND. (aStats[2]!=1 .OR. aStats[3]!=4)
      OutStd("Local DBFCDX aggregate execution changed"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty), AVG(qty) FROM DATASET " + ;
      "WHERE id >= 2 AND id <= 3",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=2 .OR. ;
      rows[1][2]!=50.5 .OR. rows[1][3]!=25.25
      OutStd("Filtered aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote WHERE aggregate scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty) FROM DATASET " + ;
      "WHERE day >= ? AND day <= ?",src,@err,@aStats, ;
      {SToD("20260102"),SToD("20260103")})
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=2 .OR. rows[1][2]!=50.5
      OutStd("Typed date parameters failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote date predicate scanned rows in the client"+Chr(10))
      failures++
   ELSEIF driver!="LETO" .AND. (aStats[2]!=1 .OR. aStats[3]!=4)
      OutStd("Local date predicate execution changed"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT id, day FROM DATASET " + ;
      "WHERE day >= ? AND day <= ? ORDER BY day DESC",src,@err,@aStats, ;
      {SToD("20260102"),SToD("20260103")})
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. rows[1][1]!=3 .OR. ;
      rows[1][2]!=SToD("20260103") .OR. rows[2][1]!=2 .OR. ;
      rows[2][2]!=SToD("20260102")
      OutStd("Date-filtered detail query failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote date detail query scanned records in the client"+Chr(10))
      failures++
   ELSEIF driver!="LETO" .AND. (aStats[2]!=1 .OR. aStats[3]!=4)
      OutStd("Local date detail query scan statistics changed"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, id FROM DATASET ORDER BY cat ASC, id DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=4 .OR. RTrim(rows[1][1])!="A" .OR. ;
      rows[1][2]!=2 .OR. RTrim(rows[2][1])!="A" .OR. rows[2][2]!=1 .OR. ;
      RTrim(rows[3][1])!="B" .OR. rows[3][2]!=4 .OR. ;
      RTrim(rows[4][1])!="B" .OR. rows[4][2]!=3
      OutStd("Remote multi-column ORDER BY failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote multi-column ORDER BY scanned records in the client"+Chr(10))
      failures++
   ELSEIF driver!="LETO" .AND. (aStats[2]!=1 .OR. aStats[3]!=4)
      OutStd("Local multi-column ORDER BY scan statistics changed"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.id, b.qty FROM DATASET a JOIN OTHERSET b " + ;
      "ON a.id = b.id WHERE b.id >= 2 ORDER BY b.id DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. rows[1][1]!=4 .OR. ;
      rows[1][2]!=40.25 .OR. rows[2][1]!=3 .OR. rows[2][2]!=30.25
      OutStd("Remote joined detail query failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote joined detail query scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.cat, COUNT(*), SUM(b.qty), AVG(b.qty), " + ;
      "MIN(b.qty), MAX(b.qty) " + ;
      "FROM DATASET a JOIN OTHERSET b ON a.id = b.id " + ;
      "GROUP BY a.cat ORDER BY a.cat",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. ;
      rows[1][2]!=1 .OR. rows[1][3]!=10.25 .OR. rows[1][4]!=10.25 .OR. ;
      rows[1][5]!=10.25 .OR. rows[1][6]!=10.25 .OR. RTrim(rows[2][1])!="B" .OR. ;
      rows[2][2]!=2 .OR. rows[2][3]!=70.5 .OR. rows[2][4]!=35.25 .OR. ;
      rows[2][5]!=30.25 .OR. rows[2][6]!=40.25
      OutStd("Joined aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote joined aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(b.qty) FROM DATASET a " + ;
      "JOIN OTHERSET b ON a.id = b.id",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=3 .OR. rows[1][2]!=80.75
      OutStd("Scalar joined aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote scalar joined aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.cat, COUNT(*), COUNT(b.qty), SUM(b.qty) " + ;
      "FROM DATASET a LEFT JOIN OTHERSET b ON a.id = b.id " + ;
      "GROUP BY a.cat ORDER BY a.cat",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. ;
      rows[1][2]!=2 .OR. rows[1][3]!=1 .OR. rows[1][4]!=10.25 .OR. ;
      RTrim(rows[2][1])!="B" .OR. rows[2][2]!=2 .OR. rows[2][3]!=2 .OR. ;
      rows[2][4]!=70.5
      OutStd("LEFT JOIN aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote LEFT JOIN aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), COUNT(a.id), SUM(b.qty) " + ;
      "FROM DATASET a RIGHT JOIN OTHERSET b ON a.id = b.id",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=4 .OR. ;
      rows[1][2]!=3 .OR. rows[1][3]!=131
      OutStd("RIGHT JOIN scalar aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote RIGHT JOIN scalar aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.cat, COUNT(*), SUM(b.qty) " + ;
      "FROM DATASET a RIGHT JOIN OTHERSET b ON a.id = b.id " + ;
      "GROUP BY a.cat",src,@err,@aStats)
   nGroupA:=nGroupB:=nGroupNil:=0
   IF ValType(rows)!="A" .OR. Len(rows)!=3
      OutStd("RIGHT JOIN grouped aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSE
      FOR EACH aRow IN rows
         IF aRow[1]==NIL
            IF aRow[2]==1 .AND. aRow[3]==50.25
               nGroupNil++
            ENDIF
         ELSEIF RTrim(aRow[1])=="A"
            IF aRow[2]==1 .AND. aRow[3]==10.25
               nGroupA++
            ENDIF
         ELSEIF RTrim(aRow[1])=="B"
            IF aRow[2]==2 .AND. aRow[3]==70.5
               nGroupB++
            ENDIF
         ENDIF
      NEXT
      IF nGroupA!=1 .OR. nGroupB!=1 .OR. nGroupNil!=1
         OutStd("RIGHT JOIN grouped aggregate values were incorrect: "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
   ENDIF
   IF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote RIGHT JOIN grouped aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), COUNT(a.id), SUM(b.qty) " + ;
      "FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=5 .OR. ;
      rows[1][2]!=4 .OR. rows[1][3]!=131
      OutStd("FULL JOIN scalar aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote FULL JOIN scalar aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.cat, COUNT(*), SUM(b.qty) " + ;
      "FROM DATASET a FULL JOIN OTHERSET b ON a.id = b.id " + ;
      "GROUP BY a.cat",src,@err,@aStats)
   nGroupA:=nGroupB:=nGroupNil:=0
   IF ValType(rows)!="A" .OR. Len(rows)!=3
      OutStd("FULL JOIN grouped aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSE
      FOR EACH aRow IN rows
         IF aRow[1]==NIL
            IF aRow[2]==1 .AND. aRow[3]==50.25
               nGroupNil++
            ENDIF
         ELSEIF RTrim(aRow[1])=="A"
            IF aRow[2]==2 .AND. aRow[3]==10.25
               nGroupA++
            ENDIF
         ELSEIF RTrim(aRow[1])=="B"
            IF aRow[2]==2 .AND. aRow[3]==70.5
               nGroupB++
            ENDIF
         ENDIF
      NEXT
      IF nGroupA!=1 .OR. nGroupB!=1 .OR. nGroupNil!=1
         OutStd("FULL JOIN grouped aggregate values were incorrect: "+hb_ValToExp(rows)+Chr(10))
         failures++
      ENDIF
   ENDIF
   IF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote FULL JOIN grouped aggregate scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.id, b.qty FROM DATASET a LEFT JOIN OTHERSET b " + ;
      "ON a.id = b.id ORDER BY a.id DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=4 .OR. rows[1][1]!=4 .OR. ;
      rows[1][2]!=40.25 .OR. rows[2][1]!=3 .OR. rows[2][2]!=30.25 .OR. ;
      rows[3][1]!=2 .OR. rows[3][2]!=NIL .OR. rows[4][1]!=1 .OR. rows[4][2]!=10.25
      OutStd("Remote LEFT JOIN detail query failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote LEFT JOIN detail query scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.id, b.id FROM DATASET a RIGHT JOIN OTHERSET b " + ;
      "ON a.id = b.id ORDER BY b.id DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=4 .OR. rows[1][1]!=NIL .OR. ;
      rows[1][2]!=5 .OR. rows[2][1]!=4 .OR. rows[2][2]!=4 .OR. ;
      rows[3][1]!=3 .OR. rows[3][2]!=3 .OR. rows[4][1]!=1 .OR. rows[4][2]!=1
      OutStd("Remote RIGHT JOIN detail query failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote RIGHT JOIN detail query scanned records in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.id, b.id FROM DATASET a FULL JOIN OTHERSET b " + ;
      "ON a.id = b.id ORDER BY b.id ASC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=5 .OR. rows[1][1]!=1 .OR. ;
      rows[1][2]!=1 .OR. rows[2][1]!=3 .OR. rows[2][2]!=3 .OR. ;
      rows[3][1]!=4 .OR. rows[3][2]!=4 .OR. rows[4][1]!=NIL .OR. ;
      rows[4][2]!=5 .OR. rows[5][1]!=2 .OR. rows[5][2]!=NIL
      OutStd("Remote FULL JOIN detail query failed: "+err+" "+hb_ValToExp(rows)+;
         "; stats="+hb_ValToExp(aStats)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote FULL JOIN scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty) FROM DATASET WHERE cat = 'A'",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. rows[1][1]!=2 .OR. rows[1][2]!=30.5
      OutStd("Character WHERE aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote character WHERE aggregate scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), COUNT(qty), SUM(qty), AVG(qty), MIN(qty), MAX(qty) FROM DATASET",src,@err)
   IF ValType(rows)!="A"
      OutStd("Aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=4 .OR. rows[1][2]!=4 .OR. ;
      rows[1][3]!=101 .OR. rows[1][4]!=25.25 .OR. rows[1][5]!=10.25 .OR. rows[1][6]!=40.25
      OutStd("Wrong aggregate"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(qty) AS total, COUNT(*) AS n FROM DATASET GROUP BY cat ORDER BY total DESC",src,@err,@aStats)
   IF ValType(rows)!="A"
      OutStd("Group failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2 .OR. RTrim(rows[1][1])!="B" .OR. rows[1][2]!=70.5 .OR. rows[1][3]!=2 .OR. ;
      RTrim(rows[2][1])!="A" .OR. rows[2][2]!=30.5
      OutStd("Wrong groups"+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. aStats[4]!=1
      OutStd("Remote aggregate result was finalized on the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(qty) AS total FROM DATASET " + ;
      "GROUP BY cat HAVING SUM(qty) >= 31 ORDER BY total DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. RTrim(rows[1][1])!="B" .OR. rows[1][2]!=70.5
      OutStd("Remote aggregate HAVING failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. aStats[4]!=1
      OutStd("Remote aggregate HAVING ran on the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat FROM DATASET GROUP BY cat " + ;
      "HAVING SUM(qty) >= 31 ORDER BY cat DESC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=1 .OR. RTrim(rows[1][1])!="B"
      OutStd("Remote HAVING on an unprojected aggregate failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. aStats[4]!=1
      OutStd("Remote unprojected HAVING aggregate ran on the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, SUM(qty) AS total FROM DATASET " + ;
      "GROUP BY cat ORDER BY total ASC",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. ;
      rows[1][2]!=30.5 .OR. RTrim(rows[2][1])!="B" .OR. rows[2][2]!=70.5
      OutStd("Remote aggregate ORDER BY failed: "+err+" "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. aStats[4]!=1
      OutStd("Remote aggregate ORDER BY ran on the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, COUNT(*), COUNT(qty), SUM(qty), AVG(qty), " + ;
      "MIN(qty), MAX(qty) FROM DATASET WHERE id >= 2 " + ;
      "GROUP BY cat ORDER BY cat",src,@err,@aStats)
   IF ValType(rows)!="A"
      OutStd("Filtered grouped aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. rows[1][2]!=1 .OR. ;
      rows[1][3]!=1 .OR. rows[1][4]!=20.25 .OR. rows[1][5]!=20.25 .OR. ;
      rows[1][6]!=20.25 .OR. rows[1][7]!=20.25 .OR. RTrim(rows[2][1])!="B" .OR. ;
      rows[2][2]!=2 .OR. rows[2][3]!=2 .OR. rows[2][4]!=70.5 .OR. ;
      rows[2][5]!=35.25 .OR. rows[2][6]!=30.25 .OR. rows[2][7]!=40.25
      OutStd("Wrong filtered grouped aggregates"+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote GROUP BY aggregate scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, MIN(cat), MAX(cat) FROM DATASET GROUP BY cat ORDER BY cat",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. ;
      RTrim(rows[1][2])!="A" .OR. RTrim(rows[1][3])!="A" .OR. ;
      RTrim(rows[2][1])!="B" .OR. RTrim(rows[2][2])!="B" .OR. RTrim(rows[2][3])!="B"
      OutStd("Character MIN/MAX grouping failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote character MIN/MAX scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, COUNT(*) FROM DATASET " + ;
      "WHERE id = 1 OR id = 4 GROUP BY cat ORDER BY cat",src,@err,@aStats)
   IF ValType(rows)!="A" .OR. Len(rows)!=2 .OR. RTrim(rows[1][1])!="A" .OR. ;
      rows[1][2]!=1 .OR. RTrim(rows[2][1])!="B" .OR. rows[2][2]!=1
      OutStd("Remote OR filter/group failed: "+err+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote OR filter/group scanned rows in the client"+Chr(10))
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
         IF rows[i][2]!=i .OR. rows[i][3]!=i*10+0.25
            failures++
         ENDIF
      NEXT
   ENDIF
   rows:=leto_SQLQuery("SELECT COUNT(*), SUM(qty), AVG(qty), MIN(qty), MAX(qty) FROM DATASET WHERE id > 99",src,@err,@aStats)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=1 .OR. rows[1][1]!=0 .OR. rows[1][2]!=NIL .OR. ;
      rows[1][3]!=NIL .OR. rows[1][4]!=NIL .OR. rows[1][5]!=NIL
      OutStd("Wrong empty aggregate"+Chr(10))
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote empty aggregate scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT cat, COUNT(*) FROM DATASET WHERE id > 99 GROUP BY cat",src,@err,@aStats)
   IF ValType(rows)!="A"
      failures++
   ELSEIF Len(rows)!=0
      failures++
   ELSEIF driver=="LETO" .AND. (aStats[2]!=0 .OR. aStats[3]!=0)
      OutStd("Remote empty GROUP BY scanned rows in the client"+Chr(10))
      failures++
   ENDIF
   rows:=leto_SQLQuery("SELECT a.ID, COUNT(b.ID) AS n, COUNT(*) AS total FROM DATASET a " + ;
      "LEFT JOIN OTHERSET b ON a.ID = b.ID WHERE a.ID <= 3 GROUP BY a.ID ORDER BY a.ID",src,@err)
   IF ValType(rows)!="A"
      OutStd("Join aggregate failed: "+err+Chr(10))
      failures++
   ELSEIF Len(rows)!=3
      OutStd("Join aggregate row count failed "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSE
      FOR i:=1 TO 3
         IF rows[i][1]!=i .OR. rows[i][2]!=IIF(i==2,0,1) .OR. rows[i][3]!=1
            OutStd("Join aggregate values failed "+hb_ValToExp(rows)+Chr(10))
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
      OutStd("Null aggregate row count failed "+hb_ValToExp(rows)+Chr(10))
      failures++
   ELSE
      FOR i:=1 TO 4
         IF rows[i][1]!=i .OR. rows[i][2]!=0 .OR. rows[i][3]!=1
            OutStd("Null aggregate values failed "+hb_ValToExp(rows)+Chr(10))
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
      leto_FErase(otherFile)
      leto_FErase(cEmpty)
      leto_Disconnect()
   ELSE
      FErase(file)
      FErase(otherFile)
      FErase(cEmpty)
   ENDIF
   OutStd("Aggregate failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION AggregateError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+" at "+ProcName(2)+":"+hb_ntos(ProcLine(2))+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
