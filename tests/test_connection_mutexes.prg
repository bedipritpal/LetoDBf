/* Read-only concurrency test.
   Run with two disposable LetoDBf server ports, thread count and iterations.
   Both servers must expose bench.dbf with 2000 rows, ID = 1..2000.
   Build with hbmk2 -mt and the rddleto library under test. */
REQUEST LETO
PROCEDURE Main(cPort1,cPort2,cThreads,cCount)
   LOCAL a := {}, i, n, nSum := 0, c1 := "//127.0.0.1:"+cPort1+"/", c2 := "//127.0.0.1:"+cPort2+"/", t
   IF Val(cPort1) < 20000 .OR. Val(cPort2) < 20000 .OR. cPort1 == cPort2 .OR. ;
      Val(cThreads) < 1 .OR. Val(cThreads) > 16 .OR. Val(cCount) < 1
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_Connect(c1) < 0 .OR. leto_Connect(c2) < 0
      ErrorLevel(2)
      RETURN
   ENDIF
   t := hb_MilliSeconds()
   FOR i := 1 TO Val(cThreads)
      AAdd(a,hb_threadStart(@Worker(),iif(i % 2 == 0,c1,c2),Val(cCount)))
   NEXT
   FOR i := 1 TO Len(a)
      IF ! hb_threadJoin(a[i],@n) .OR. ValType(n) != "N" .OR. n < 0
         nSum := -1
      ELSEIF nSum >= 0
         nSum += n
      ENDIF
   NEXT
   OutStd("RESULT "+LTrim(Str(nSum))+" "+LTrim(Str(hb_MilliSeconds()-t))+Chr(10))
   leto_Disconnect()
   ErrorLevel(iif(nSum < 0,1,0))
   RETURN
STATIC FUNCTION Worker(cAddr,nCount)
   LOCAL i,nId,nSum := 0, old := ErrorBlock({|e| Break(e)})
   BEGIN SEQUENCE
      dbUseArea(.T.,"LETO",cAddr+"bench.dbf","BENCH",.T.,.T.)
      IF ! Used()
         Break(NIL)
      ENDIF
      FOR i := 1 TO nCount
         nId := (i * 7919 % 2000) + 1
         dbGoTo(nId)
         IF FieldGet(1) != nId
            Break(NIL)
         ENDIF
         nSum += FieldGet(1)
         IF i % 100 == 0
            dbGoTop()
            IF FieldGet(1) != 1
               Break(NIL)
            ENDIF
            dbGoBottom()
            IF FieldGet(1) != 2000
               Break(NIL)
            ENDIF
         ENDIF
      NEXT
   RECOVER
      nSum := -1
   END SEQUENCE
   IF Used()
      dbCloseArea()
   ENDIF
   ErrorBlock(old)
   RETURN nSum
