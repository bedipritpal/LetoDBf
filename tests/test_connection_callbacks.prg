/* MT regression for filters, DBEval and cross-connection relations.
   Requires two disposable servers exposing bench.dbf with ID = 1..2000.
   Usage: test_connection_callbacks <port1> <port2> */
REQUEST LETO
PROCEDURE Main(p1,p2)
   LOCAL c1 := "//127.0.0.1:"+p1+"/", c2 := "//127.0.0.1:"+p2+"/", a := {}, i,n, ok := .T.
   IF Val(p1) < 20000 .OR. Val(p2) < 20000 .OR. p1 == p2
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_Connect(c1)<0 .OR. leto_Connect(c2)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   FOR i:=1 TO 8
      AAdd(a,hb_threadStart(@Worker(),iif(i%2==0,c1,c2),iif(i%2==0,c2,c1),i))
   NEXT
   FOR i:=1 TO Len(a)
      IF ! hb_threadJoin(a[i],@n) .OR. n != 1
         ok := .F.
      ENDIF
   NEXT
   OutStd("ADV "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
STATIC FUNCTION Worker(cAddr,cOther,id)
   LOCAL old := ErrorBlock({|e|Break(e)}), n := 1, j, total, cFile, created := .F., stage := "", e
   BEGIN SEQUENCE
      stage := "open"
      dbUseArea(.T.,"LETO",cAddr+"bench.dbf","MAIN",.T.,.T.)
      dbUseArea(.T.,"LETO",cOther+"bench.dbf","OTHER",.T.,.T.)
      dbSelectArea("MAIN")
      leto_SetCurrentConnection(cAddr)
      FOR j:=1 TO 4
         stage := "current-connection"
         IF leto_GetCurrentConnection() != cAddr .OR. ! leto_Ping()
            Break(NIL)
         ENDIF
         stage := "filter"
         dbSetFilter({|| FieldGet(1)%2==0 .AND. OTHER->ID>0},"")
         total := 0
         dbGoTop()
         DO WHILE ! Eof()
            total += FieldGet(1)
            dbSkip()
         ENDDO
         IF total != 1001000
            Break(NIL)
         ENDIF
         stage := "filter-result"
         dbClearFilter()
         stage := "eval"
         total := 0
         dbEval({|| total += FieldGet(1)},{|| OTHER->ID > 0 .AND. FieldGet(1)%2==0})
         IF total != 1001000
            stage := "eval-total-"+LTrim(Str(total))
            Break(NIL)
         ENDIF
      NEXT
      stage := "relation"
      dbSetRelation("OTHER",{|| FieldGet(1)},"ID")
      dbGoTo(42)
      IF OTHER->ID != 42
         Break(NIL)
      ENDIF
      dbClearRelation()
   RECOVER USING e
      OutStd("FAIL "+LTrim(Str(id))+" "+stage+" "+ValType(e)+Chr(10))
      n := 0
   END SEQUENCE
   dbCloseAll()
   ErrorBlock(old)
   RETURN n
