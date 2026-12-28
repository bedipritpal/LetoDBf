/* Run in an empty temporary directory. Uses a disposable local DBF. */
REQUEST DBFCDX

PROCEDURE Main(cEndpoint,cFlag)
   LOCAL cError, cAlias, aSource, nFails:=0, lConflict, bError, xError
   LOCAL cFile:="cursor_test.dbf", cRDD:="DBFCDX", lRemote:=!Empty(cEndpoint)
   IF lRemote
      IF Val(cEndpoint)<20000 .OR. Val(cEndpoint)>65534 .OR. cFlag!="--disposable"
         OutStd("Use a disposable local port and --disposable"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
      cFile:="//127.0.0.1:"+cEndpoint+"/cursor_test.dbf"
      cRDD:="LETO"
      IF leto_Connect("//127.0.0.1:"+cEndpoint+"/")<0
         OutStd("Connection failed"+Chr(10))
         ErrorLevel(2)
         RETURN
      ENDIF
   ENDIF
   IF IIF(lRemote,leto_File(cFile),File(cFile))
      OutStd("Refusing to overwrite cursor_test.dbf"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   RddSetDefault("DBFCDX")
   dbCreate(cFile,{{"ID","N",6,0},{"NAME","C",20,0},{"QTY","N",10,2}},cRDD)
   dbUseArea(.T.,cRDD,cFile,"SEED",.T.,.F.)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,"Alpha")
   FieldPut(3,10)
   dbAppend()
   FieldPut(1,2)
   FieldPut(2,"Beta")
   FieldPut(3,20)
   dbAppend()
   FieldPut(1,3)
   FieldPut(2,"Gamma")
   FieldPut(3,30)
   dbCloseArea()
   aSource:={{"STOCK",cFile,cRDD}}
   cAlias:=leto_SQLCursor("SELECT ID, QTY FROM STOCK WHERE QTY >= 20 ORDER BY ID DESC","CUR",@cError,aSource)
   IF cAlias==NIL
      OutStd("Open failed: "+cError+Chr(10))
      nFails++
   ELSE
      IF LastRec()!=2 .OR. FCount()!=2 .OR. FieldGet(1)!=3
         OutStd("Wrong projection/order/count"+Chr(10))
         nFails++
      ENDIF
      IF !RLock()
         OutStd("Lock failed"+Chr(10))
         nFails++
      ELSE
         FieldPut(FieldPos("QTY"),35)
         dbUnlock()
      ENDIF
      FieldPut(FieldPos("QTY"),NIL)
      IF FieldGet(FieldPos("QTY"))!=35
         OutStd("FieldPut NIL changed a DBF value"+Chr(10))
         nFails++
      ENDIF
      lConflict:=.F.
      bError:=ErrorBlock({|e| Break(e)})
      BEGIN SEQUENCE
         hb_FieldPut("QTY",NIL)
      RECOVER USING xError
         lConflict:=ValType(xError)=="O" .AND. "NULL" $ xError:Description
      END SEQUENCE
      ErrorBlock(bError)
      IF !lConflict
         OutStd("NULL was not explicitly rejected"+Chr(10))
         nFails++
      ENDIF
      dbSkip()
      REPLACE QTY WITH 25
      dbCloseArea()
      dbUseArea(.T.,cRDD,cFile,"VERIFY",.T.,.F.)
      dbGoTo(2)
      IF FieldGet(3)!=25
         OutStd("REPLACE did not persist"+Chr(10))
         nFails++
      ENDIF
      dbGoTo(3)
      IF FieldGet(3)!=35
         OutStd("FieldPut did not persist"+Chr(10))
         nFails++
      ENDIF
      dbCloseArea()
   ENDIF
   cAlias:=leto_SQLCursor("SELECT ID, QTY FROM STOCK WHERE ID = 1","CUR",@cError,aSource)
   IF cAlias!=NIL
      dbUseArea(.T.,cRDD,cFile,"OTHER",.T.,.F.)
      dbGoTo(1)
      RLock()
      FieldPut(3,11)
      dbCommit()
      dbUnlock()
      dbCloseArea()
      dbSelectArea(cAlias)
      lConflict:=.F.
      bError:=ErrorBlock({|e| Break(e)})
      BEGIN SEQUENCE
         FieldPut(2,99)
      RECOVER USING xError
         lConflict:=ValType(xError)=="O" .AND. "changed" $ xError:Description
      END SEQUENCE
      ErrorBlock(bError)
      IF !lConflict
         OutStd("Concurrent change was not rejected"+Chr(10))
         nFails++
      ENDIF
      dbCloseArea()
   ELSE
      OutStd("Second open failed: "+cError+Chr(10))
      nFails++
   ENDIF
   cAlias:=leto_SQLCursor("SELECT a.ID FROM STOCK a JOIN STOCK b ON a.ID = b.ID","CUR",@cError,aSource)
   IF cAlias!=NIL
      IF RLock()
         OutStd("Read-only JOIN unexpectedly locked"+Chr(10))
         nFails++
      ENDIF
      dbCloseArea()
   ELSE
      OutStd("Read-only JOIN failed: "+cError+Chr(10))
      nFails++
   ENDIF
   IF lRemote
      leto_FErase(cFile)
      leto_Disconnect()
   ELSE
      FErase(cFile)
   ENDIF
   OutStd("SQL cursor failures: "+hb_ntos(nFails)+Chr(10))
   ErrorLevel(IIF(nFails==0,0,1))
   RETURN
