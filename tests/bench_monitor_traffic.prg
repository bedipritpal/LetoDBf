REQUEST LETO
PROCEDURE Main(cPort,cMode,cIterations,cDelay)
   LOCAL addr := "//127.0.0.1:"+cPort+"/", n, k, total:=0, started
   LOCAL e
   ErrorBlock({|err| Break(err)})
   BEGIN SEQUENCE
   IF leto_Connect(addr)<0
      OutStd("CONNECT FAILED"+Chr(10))
      ErrorLevel(2)
      Break("CONNECT")
   ENDIF
   IF cMode=="seed"
      dbCreate(addr+"bench.dbf",{{"ID","N",8,0},{"VAL","C",40,0}},"LETO")
      dbCloseAll()
      dbUseArea(.T.,"LETO",addr+"bench.dbf","BENCHX",.F.,.F.)
      FOR n:=1 TO 1000
         dbAppend()
         BENCHX->ID:=n
         BENCHX->VAL:=Str(n,8)
      NEXT
      INDEX ON ID TAG ID
      dbCloseAll()
      OutStd("SEED OK"+Chr(10))
   ELSEIF cMode=="poll"
      started:=hb_MilliSeconds()
      FOR n:=1 TO Val(cIterations)
         leto_MgGetInfo()
         hb_idleSleep(Val(cDelay)/1000)
      NEXT
      OutStd("POLL "+hb_ntos(hb_MilliSeconds()-started)+Chr(10))
   ELSE
      dbUseArea(.T.,"LETO",addr+"bench.dbf","BENCHX",.T.,.T.)
      ordListAdd(addr+"bench.cdx")
      started:=hb_MilliSeconds()
      FOR n:=1 TO Val(cIterations)
         k:=(n*7919)%1000+1
         IF ! BENCHX->(dbSeek(k))
            ErrorLevel(3)
            Break("SEEK")
         ENDIF
         total+=BENCHX->ID
         BENCHX->(dbSkip())
      NEXT
      OutStd("RUN "+hb_ntos(hb_MilliSeconds()-started)+" "+hb_ntos(total)+Chr(10))
      dbCloseAll()
   ENDIF
   leto_Disconnect()
   RECOVER USING e
      OutStd("ERROR "+iif(ValType(e)=="O",e:description+" "+e:operation,hb_ValToStr(e))+Chr(10))
      ErrorLevel(4)
   END SEQUENCE
   RETURN
