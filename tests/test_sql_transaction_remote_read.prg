/* Run only against the isolated disposable TLS server. */
#include "rddleto.ch"

PROCEDURE Main(cPort,cFlag)
   LOCAL cEndpoint, aFiles, nIndex, cError:="", aRows, aStats
   LOCAL nCount, nFailures:=0, aRow, nNullGroups, nStockGroups, aCommands, cCommand
   ErrorBlock({|e| RemoteReadError(e)})
   IF Empty(cPort) .OR. Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   cEndpoint:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(cEndpoint)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   aFiles:={cEndpoint+"stock.dbf",cEndpoint+"sales.dbf",cEndpoint+"anchor.dbf",cEndpoint+"links.dbf"}
   FOR nIndex:=1 TO Len(aFiles)
      IF leto_File(aFiles[nIndex])
         OutStd("Refusing to overwrite test data"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
   NEXT
   dbCreate(aFiles[1],{{"ID","N",6,0},{"QTY","N",10,0}},"LETO")
   dbUseArea(.T.,"LETO",aFiles[1],"STOCK",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,100)
   dbCommit()
   dbCloseArea()
   dbCreate(aFiles[4],{{"ITEM","N",6,0},{"CODE","N",6,0}},"LETO")
   dbUseArea(.T.,"LETO",aFiles[4],"LINKS",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,99)
   dbAppend()
   FieldPut(1,0)
   FieldPut(2,88)
   dbAppend()
   FieldPut(1,3)
   FieldPut(2,77)
   dbCommit()
   dbCloseArea()
   dbCreate(aFiles[2],{{"ITEM","N",6,0},{"PRICE","N",10,2}},"LETO")
   dbUseArea(.T.,"LETO",aFiles[2],"SALES",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,10)
   dbCommit()
   dbCloseArea()
   dbCreate(aFiles[3],{{"ID","N",6,0}},"LETO")
   dbUseArea(.T.,"LETO",aFiles[3],"ANCHOR",.T.,.F.)
   FOR EACH nCount IN {77,88,99}
      dbAppend()
      FieldPut(1,nCount)
   NEXT
   dbCommit()
   /* Keep the caller's area open while SQL opens its own aliases. */
   dbGoTop()
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM RIGHT JOIN LINKS x ON s.ID = x.ITEM ORDER BY x.CODE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=3 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][3]!=77 .OR. aRows[2][1]!=NIL .OR. aRows[2][3]!=88 .OR. ;
      aRows[3][1]!=1 .OR. aRows[3][2]!=10 .OR. aRows[3][3]!=99 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Late RIGHT without transaction failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), COUNT(a.ID), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON v.ITEM = s.ID LEFT JOIN ANCHOR a ON a.ID = s.ID FULL JOIN LINKS x ON x.ITEM = s.ID",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=3 .OR. ;
      aRows[1][2]!=1 .OR. aRows[1][3]!=0 .OR. aRows[1][4]!=264 .OR. aStats[4]!=1
      OutStd("Late FULL multiple prefixes without transaction failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   IF Alias()!="ANCHOR" .OR. FieldGet(1)!=77
      OutStd("SQL changed the caller work area"+Chr(10))
      nFailures++
   ENDIF
   leto_BeginTransaction()
   aRows:=leto_SQLQuery("SELECT s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=100 .OR. ;
      aRows[1][2]!=10 .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Empty transaction JOIN failed: "+cError+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("UPDATE STOCK SET ID = 2, QTY = 110 WHERE ID = 1",NIL,@cError)
   IF nCount!=1
      OutStd("SQL update failed: "+cError+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(QTY), AVG(QTY), MIN(QTY), MAX(QTY) FROM STOCK",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=1 .OR. ;
      aRows[1][2]!=110 .OR. aRows[1][3]!=110 .OR. aRows[1][4]!=110 .OR. ;
      aRows[1][5]!=110 .OR. aStats[4]!=1
      OutStd("Pending scalar aggregates failed: "+cError+"; rows="+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("UPDATE SALES SET ITEM = 2 WHERE ITEM = 1",NIL,@cError)
   IF nCount!=1
      OutStd("Pending second JOIN-key update failed: "+cError+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, s.QTY, v.PRICE FROM STOCK s JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. aRows[1][2]!=110 .OR. ;
      aRows[1][3]!=10 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending transaction JOIN was not evaluated remotely: "+cError+;
         "; rows="+hb_ValToExp(aRows)+;
         "; stats="+hb_ValToExp(aStats)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("UPDATE LINKS SET ITEM = 2 WHERE ITEM = 1",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=2 .OR. aRows[1][2]!=10 .OR. aRows[1][3]!=99 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending LEFT JOIN chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=10 .OR. aRows[1][3]!=99 .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending RIGHT JOIN chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(x.CODE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=1 .OR. ;
      aRows[1][2]!=99 .OR. aStats[4]!=1
      OutStd("Pending matched FULL chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=1 .OR. ;
      aRows[1][2]!=99 .OR. aStats[4]!=1
      OutStd("Pending LEFT JOIN chain aggregate failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.QTY FROM STOCK s WHERE s.QTY = 110",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=110 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending transaction WHERE was not evaluated remotely: "+cError+;
         "; rows="+hb_ValToExp(aRows)+;
         "; stats="+hb_ValToExp(aStats)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT SUM(QTY) FROM STOCK",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=110 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0 .OR. aStats[4]!=1
      OutStd("Pending transaction aggregate was not evaluated remotely: "+cError+;
         "; rows="+hb_ValToExp(aRows)+;
         "; stats="+hb_ValToExp(aStats)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT ID, SUM(QTY) FROM STOCK GROUP BY ID",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=110 .OR. aStats[4]!=1
      OutStd("Pending grouped aggregate failed: "+cError+"; rows="+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("UPDATE SALES SET ITEM = 3 WHERE ITEM = 2",NIL,@cError)
   IF nCount!=1
      OutStd("Second pending key change failed: "+cError+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM RIGHT JOIN LINKS x ON s.ID = x.ITEM ORDER BY x.CODE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=3 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][3]!=77 .OR. aRows[2][1]!=NIL .OR. aRows[2][3]!=88 .OR. ;
      aRows[3][1]!=2 .OR. aRows[3][2]!=NIL .OR. aRows[3][3]!=99 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending late RIGHT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), COUNT(v.PRICE), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM FULL JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=3 .OR. ;
      aRows[1][2]!=1 .OR. aRows[1][3]!=0 .OR. aRows[1][4]!=264 .OR. aStats[4]!=1
      OutStd("Pending late FULL JOIN aggregate failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM FULL JOIN LINKS x ON s.ID = x.CODE WHERE s.ID IS NULL ORDER BY x.CODE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=3 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=NIL .OR. aRows[1][3]!=77 .OR. aRows[3][3]!=99 .OR. aStats[3]!=0
      OutStd("Pending late FULL JOIN filter failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(a.ID), SUM(a.ID) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM FULL JOIN LINKS x ON s.ID = x.CODE LEFT JOIN ANCHOR a ON x.CODE = a.ID",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=4 .OR. ;
      aRows[1][2]!=3 .OR. aRows[1][3]!=264 .OR. aStats[4]!=1
      OutStd("Pending late FULL chain with suffix failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM RIGHT JOIN LINKS x ON s.ID = x.CODE INNER JOIN ANCHOR a ON x.CODE = a.ID",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=3 .OR. aStats[4]!=1
      OutStd("Pending late RIGHT chain with suffix failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN ANCHOR a ON s.ID = a.ID FULL JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=3 .OR. ;
      aRows[1][2]!=1 .OR. aRows[1][3]!=264 .OR. aStats[4]!=1
      OutStd("Pending late FULL chain with multiple prefixes failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=10 .OR. aRows[1][3]!=NIL .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending unmatched RIGHT chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON s.ID = x.ITEM ORDER BY s.ID",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=2 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=NIL .OR. aRows[1][3]!=99 .OR. aRows[2][1]!=NIL .OR. ;
      aRows[2][2]!=10 .OR. aRows[2][3]!=NIL .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending unmatched FULL chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), COUNT(x.CODE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=1 .OR. aRows[1][3]!=1 .OR. aStats[4]!=1
      OutStd("Pending FULL chain aggregate failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(x.CODE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=77 .OR. aStats[4]!=1
      OutStd("Pending right-side FULL chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(x.CODE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM INNER JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=1 .OR. ;
      aRows[1][2]!=77 .OR. aStats[4]!=1
      OutStd("Pending FULL and INNER chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.ITEM, x.CODE FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM WHERE x.CODE = 77",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=3 .OR. aRows[1][3]!=77 .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending filtered FULL chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM INNER JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=0 .OR. aStats[4]!=1
      OutStd("Pending RIGHT and INNER chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=NIL .OR. aRows[1][3]!=NIL .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending unmatched LEFT JOIN chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM INNER JOIN LINKS x ON v.ITEM = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=0 .OR. aStats[4]!=1
      OutStd("Pending mixed JOIN chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM INNER JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=99 .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending root-key JOIN chain failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, x.CODE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM LEFT JOIN LINKS x ON v.ITEM = x.ITEM WHERE x.CODE IS NULL",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=NIL .OR. aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Pending chained null filter failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=NIL .OR. aStats[3]!=0
      OutStd("Pending LEFT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=10 .OR. aStats[3]!=0
      OutStd("Pending RIGHT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM WHERE s.ID IS NULL ORDER BY v.PRICE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=10 .OR. aStats[3]!=0
      OutStd("Pending filtered RIGHT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), SUM(v.PRICE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=2 .OR. ;
      aRows[1][2]!=1 .OR. aRows[1][3]!=10 .OR. aStats[4]!=1
      OutStd("Pending FULL JOIN aggregate failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, COUNT(*) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM GROUP BY s.ID HAVING COUNT(*) >= 1",NIL,@cError,@aStats)
   nNullGroups:=nStockGroups:=0
   IF ValType(aRows)=="A"
      FOR EACH aRow IN aRows
         IF aRow[1]==NIL .AND. aRow[2]==1
            nNullGroups++
         ELSEIF aRow[1]==2 .AND. aRow[2]==1
            nStockGroups++
         ENDIF
      NEXT
   ENDIF
   IF nNullGroups!=1 .OR. nStockGroups!=1 .OR. aStats[4]!=1
      OutStd("Pending FULL JOIN groups failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM WHERE v.PRICE > 0",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=10 .OR. aStats[3]!=0
      OutStd("Pending filtered FULL JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("DELETE FROM STOCK WHERE ID = 2",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=0 .OR. aStats[4]!=1
      OutStd("Pending delete failed: "+cError+"; rows="+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM RIGHT JOIN LINKS x ON s.ID = x.ITEM",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=3 .OR. aRows[1][2]!=0 .OR. aStats[4]!=1
      OutStd("Pending deleted late RIGHT prefix failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=10 .OR. aStats[3]!=0
      OutStd("Pending deleted left side failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("DELETE FROM SALES WHERE ITEM = 3",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=0 .OR. aStats[4]!=1
      OutStd("Pending deleted both sides failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("DELETE FROM LINKS WHERE ITEM = 0",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT COUNT(*), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM FULL JOIN LINKS x ON s.ID = x.CODE",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=2 .OR. aRows[1][2]!=176 .OR. aStats[4]!=1
      OutStd("Pending deleted late FULL side failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   leto_Rollback(.F.)
   aRows:=leto_SQLQuery("SELECT QTY FROM STOCK",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=100
      OutStd("Rollback visibility failed: "+cError+"; rows="+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   /* Duplicate matches must survive both passes of a later FULL JOIN. */
   leto_BeginTransaction()
   nCount:=leto_SQLExec("UPDATE LINKS SET ITEM = 1 WHERE ITEM = 3",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), COUNT(v.PRICE), SUM(x.CODE) FROM STOCK s LEFT JOIN SALES v ON v.ITEM = s.ID FULL JOIN LINKS x ON x.ITEM = s.ID",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=3 .OR. aRows[1][2]!=2 .OR. aRows[1][3]!=2 .OR. ;
      aRows[1][4]!=264 .OR. aStats[4]!=1
      OutStd("Duplicate late FULL matches failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE, x.CODE FROM STOCK s LEFT JOIN SALES v ON v.ITEM = s.ID FULL JOIN LINKS x ON x.ITEM = s.ID WHERE s.ID IS NOT NULL ORDER BY x.CODE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=2 .OR. aRows[1][1]!=1 .OR. ;
      aRows[1][2]!=10 .OR. aRows[1][3]!=77 .OR. aRows[2][3]!=99 .OR. ;
      aStats[2]!=0 .OR. aStats[3]!=0
      OutStd("Duplicate late FULL detail failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   leto_Rollback(.F.)
   leto_BeginTransaction()
   nCount:=leto_SQLExec("UPDATE SALES SET PRICE = 20 WHERE ITEM = 1",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=1 .OR. aRows[1][2]!=20 .OR. aStats[3]!=0
      OutStd("Pending matched LEFT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   nCount:=leto_SQLExec("DELETE FROM SALES WHERE ITEM = 1",NIL,@cError)
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s LEFT JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF nCount!=1 .OR. ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. ;
      aRows[1][1]!=1 .OR. aRows[1][2]!=NIL .OR. aStats[3]!=0
      OutStd("Pending deleted right side failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM STOCK s RIGHT JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=0 .OR. aStats[4]!=1
      OutStd("Pending deleted RIGHT JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   leto_Rollback(.F.)
   aCommands:={ "INSERT INTO STOCK (ID, QTY) VALUES (4, 40)", ;
      "INSERT INTO STOCK (ID, QTY) VALUES (5, 50)", ;
      "INSERT INTO SALES (ITEM, PRICE) VALUES (4, 40)", ;
      "INSERT INTO SALES (ITEM, PRICE) VALUES (6, 60)", ;
      "INSERT INTO SALES (ITEM, PRICE) VALUES (7, 70)" }
   FOR EACH cCommand IN aCommands
      IF leto_SQLExec(cCommand,NIL,@cError)!=1
         OutStd("Seed failed: "+cError+Chr(10))
         nFailures++
      ENDIF
   NEXT
   leto_BeginTransaction()
   aCommands:={ "UPDATE STOCK SET ID = 2 WHERE ID = 1", ;
      "UPDATE SALES SET ITEM = 2 WHERE ITEM = 1", ;
      "DELETE FROM STOCK WHERE ID = 4", "DELETE FROM SALES WHERE ITEM = 6" }
   FOR EACH cCommand IN aCommands
      IF leto_SQLExec(cCommand,NIL,@cError)!=1
         OutStd("Pending change failed: "+cError+Chr(10))
         nFailures++
      ENDIF
   NEXT
   aRows:=leto_SQLQuery("SELECT COUNT(*), COUNT(s.ID), COUNT(v.ITEM), SUM(v.PRICE) FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=4 .OR. ;
      aRows[1][2]!=2 .OR. aRows[1][3]!=3 .OR. aRows[1][4]!=120 .OR. aStats[4]!=1
      OutStd("Multiple pending FULL JOIN failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   aRows:=leto_SQLQuery("SELECT s.ID, v.PRICE FROM STOCK s FULL JOIN SALES v ON s.ID = v.ITEM WHERE s.ID IS NULL ORDER BY v.PRICE",NIL,@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=2 .OR. aRows[1][1]!=NIL .OR. ;
      aRows[1][2]!=40 .OR. aRows[2][1]!=NIL .OR. aRows[2][2]!=70 .OR. aStats[3]!=0
      OutStd("Multiple pending unmatched rows failed: "+cError+" "+hb_ValToExp(aRows)+Chr(10))
      nFailures++
   ENDIF
   leto_Rollback(.F.)
   dbCloseAll()
   FOR nIndex:=1 TO Len(aFiles)
      leto_FErase(aFiles[nIndex])
   NEXT
   leto_Disconnect()
   OutStd("Remote transaction read failures: "+hb_ntos(nFailures)+Chr(10))
   ErrorLevel(IIF(nFailures==0,0,1))
   RETURN

STATIC FUNCTION RemoteReadError(oError)
   LOCAL nIndex
   OutErr("Runtime: "+oError:Description+" "+oError:Operation+Chr(10))
   FOR nIndex:=1 TO 10
      OutErr(ProcName(nIndex)+"("+hb_ntos(ProcLine(nIndex))+")"+Chr(10))
   NEXT
   ErrorLevel(3)
   QUIT
   RETURN NIL
