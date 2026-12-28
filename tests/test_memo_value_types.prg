/* Compare direct and assigned memo values with DBFCDX on a disposable server. */
REQUEST DBFCDX

PROCEDURE Main(cPort,cFlag)
   LOCAL cRemote, aExpected:={}, aTypes, aAssigned, x, n, f, nErrors:=0
   IF Empty(cPort) .OR. cFlag!="--disposable" .OR. ;
      Val(cPort)<20000 .OR. Val(cPort)>65534
      OutStd("Use a disposable local port and --disposable"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   cRemote:="//127.0.0.1:"+cPort+"/memo_remote.dbf"
   IF leto_Connect("//127.0.0.1:"+cPort+"/")<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF File("memo_local.dbf") .OR. leto_File(cRemote)
      OutStd("Refusing to overwrite test files"+Chr(10))
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   MakeTable("memo_local.dbf","DBFCDX")
   MakeTable(cRemote,"LETO")
   dbUseArea(.T.,"DBFCDX","memo_local.dbf","LOC",.T.,.T.)
   FOR n:=1 TO 2
      dbGoTo(n)
      aTypes:={}
      aAssigned:={}
      FOR f:=1 TO FCount()
         AAdd(aTypes,ValType(FieldGet(f)))
         x:=FieldGet(f)
         AAdd(aAssigned,{ValType(x),x})
      NEXT
      AAdd(aExpected,{aTypes,aAssigned})
   NEXT
   dbCloseArea()
   dbUseArea(.T.,"LETO",cRemote,"REM",.T.,.T.)
   FOR n:=1 TO 2
      dbGoTo(n)
      FOR f:=1 TO FCount()
         IF ValType(FieldGet(f))!=aExpected[n][1][f]
            nErrors++
         ENDIF
         x:=FieldGet(f)
         IF ValType(x)!=aExpected[n][2][f][1] .OR. !(x==aExpected[n][2][f][2])
            nErrors++
         ENDIF
      NEXT
   NEXT
   dbCloseArea()
   leto_Disconnect()
   OutStd("Memo type mismatches "+hb_ntos(nErrors)+Chr(10))
   ErrorLevel(IIF(nErrors==0,0,1))
   RETURN

STATIC PROCEDURE MakeTable(cFile,cRDD)
   dbCreate(cFile,{{"TEXT","C",12,0},{"NOTE","M",10,0}},cRDD)
   dbUseArea(.T.,cRDD,cFile,"SEED",.T.,.F.)
   dbAppend()
   FieldPut(1,"empty")
   dbAppend()
   FieldPut(1,"filled")
   FieldPut(2,"Synthetic memo text")
   dbCloseArea()
   RETURN
