/* Read-only SQL smoke test. Supply a small DBF and an explicit LETO endpoint. */
REQUEST DBFCDX

PROCEDURE Main(cEndpoint,cFile)
   LOCAL cPath, cError:="", cField, cSql, aRows, aStats, aStruct
   LOCAL nCount:=0, nArea, nFailures:=0, nIndex, nMatches:=0, hCounts:={=>}, xValue, cKey
   ErrorBlock({|oError| SmokeError(oError)})
   IF Empty(cEndpoint) .OR. Empty(cFile)
      OutStd("Uso: test_sql_readonly_smoke host:porta arquivo.dbf"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   cEndpoint:="//"+cEndpoint+"/"
   IF leto_Connect(cEndpoint)<0
      OutStd("Falha na conexão LETO"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   cPath:=cEndpoint+cFile
   dbUseArea(.T.,"LETO",cPath,"CHECK",.T.,.T.)
   nArea:=Select()
   aStruct:=dbStruct()
   IF Len(aStruct)==0 .OR. !(aStruct[1][2] $ "CNDL")
      OutStd("Primeiro campo deve ser C, N, D ou L"+Chr(10))
      dbCloseArea()
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   cField:=AllTrim(aStruct[1][1])
   dbGoTop()
   DO WHILE !Eof()
      IF !Deleted()
         nCount++
         xValue:=FieldGet(1)
         cKey:=hb_ValToExp(xValue)
         IF !hb_HHasKey(hCounts,cKey)
            hCounts[cKey]:=0
         ENDIF
         hCounts[cKey]++
      ENDIF
      dbSkip()
      IF nCount>1000
         OutStd("Use uma tabela de teste com até 1000 registros"+Chr(10))
         dbCloseArea()
         leto_Disconnect()
         ErrorLevel(2)
         RETURN
      ENDIF
   ENDDO
   FOR EACH cKey IN hb_HKeys(hCounts)
      nMatches+=hCounts[cKey]*hCounts[cKey]
   NEXT
   aRows:=leto_SQLQuery("SELECT COUNT(*) FROM T",{{"T",cPath,"LETO"}},@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=nCount .OR. Select()!=nArea
      OutStd("COUNT falhou: "+cError+Chr(10))
      nFailures++
   ENDIF
   cSql:="SELECT COUNT(*) FROM T a INNER JOIN T b ON a."+cField+" = b."+cField
   aRows:=leto_SQLQuery(cSql,{{"T",cPath,"LETO"}},@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=1 .OR. aRows[1][1]!=nMatches .OR. Select()!=nArea
      OutStd("JOIN falhou: "+cError+Chr(10))
      nFailures++
   ENDIF
   cSql:="SELECT a."+cField+", COUNT(*) FROM T a GROUP BY a."+cField+" ORDER BY a."+cField
   aRows:=leto_SQLQuery(cSql,{{"T",cPath,"LETO"}},@cError,@aStats)
   IF ValType(aRows)!="A" .OR. Len(aRows)!=Len(hCounts) .OR. Select()!=nArea
      OutStd("GROUP BY falhou: "+cError+Chr(10))
      nFailures++
   ELSE
      FOR nIndex:=1 TO Len(aRows)
         cKey:=hb_ValToExp(aRows[nIndex][1])
         IF !hb_HHasKey(hCounts,cKey) .OR. hCounts[cKey]!=aRows[nIndex][2]
            OutStd("Contagem de grupo incorreta"+Chr(10))
            nFailures++
         ENDIF
      NEXT
   ENDIF
   dbCloseArea()
   leto_Disconnect()
   OutStd("Falhas de leitura SQL: "+hb_ntos(nFailures)+Chr(10))
   ErrorLevel(IIF(nFailures==0,0,1))
   RETURN

STATIC FUNCTION SmokeError(oError)
   OutErr("Erro de leitura SQL: "+oError:Description+" "+oError:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
