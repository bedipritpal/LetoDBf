/* Run in an empty disposable directory. */
REQUEST DBFCDX

PROCEDURE Main(cFlag)
   LOCAL cA:="filter_a.dbf", cB:="filter_b.dbf", cError, cFrom
   LOCAL aSources:={{"A",cA,"DBFCDX"},{"B",cB,"DBFCDX"}}
   LOCAL aRows,aAll,aStats,aBaseline,nIndex,nExpected:=0
   IF cFlag!="--disposable" .OR. File(cA) .OR. File(cB)
      ErrorLevel(2)
      RETURN
   ENDIF
   ErrorBlock({|oError| Fail(oError:Description)})
   dbCreate(cA,{{"ID","N",6,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",cA,"SEED",.F.,.F.)
   FOR nIndex:=1 TO 100
      dbAppend()
      FieldPut(1,nIndex)
   NEXT
   dbCloseArea()
   dbCreate(cB,{{"REF","N",6,0},{"QTY","N",6,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX",cB,"SEED",.F.,.F.)
   FOR nIndex:=1 TO 100
      dbAppend()
      FieldPut(1,nIndex)
      FieldPut(2,nIndex)
   NEXT
   dbCloseArea()
   cFrom:=" FROM A a JOIN B b ON a.ID = b.REF"
   aAll:=leto_SQLQuery("SELECT a.ID, b.QTY"+cFrom,aSources,@cError,@aBaseline)
   IF ValType(aAll)!="A"
      Fail(cError)
   ENDIF
   FOR nIndex:=1 TO Len(aAll)
      IF (aAll[nIndex][1]==4 .OR. aAll[nIndex][1]==5) .AND. aAll[nIndex][2]>4
         nExpected++
      ENDIF
   NEXT
   aRows:=leto_SQLQuery("SELECT a.ID, b.QTY"+cFrom+ ;
      " WHERE (a.ID = 4 OR a.ID = 5) AND b.QTY > 4",aSources,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=nExpected .OR. aStats[3]>=aBaseline[3]
      Fail("Filter pushdown: "+cError)
   ENDIF
   aRows:=leto_SQLQuery("SELECT a.ID, b.QTY FROM A a LEFT JOIN B b ON a.ID = b.REF "+ ;
      "WHERE b.QTY IS NULL",aSources,@cError)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=0
      Fail("Outer join semantics: "+cError)
   ENDIF
   OutStd("SQL filter pushdown OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Fail(cMessage)
   FWrite(2,cMessage+Chr(10))
   ErrorLevel(1)
   QUIT
