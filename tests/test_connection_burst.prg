/* Disposable TLS connection benchmark. Started by run_connection_burst.py. */
REQUEST LETO
STATIC s_mutex, s_ready := 0, s_start := .F.

PROCEDURE Main( cPort, cRole, cId, cThreads, cRounds, cFlag )
   LOCAL root, file, threads := {}, results, i, x, deadline
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   root := "//127.0.0.1:"+cPort+"/"
   file := root+"burst.dbf"
   IF cRole=="seed"
      IF leto_Connect(root)<0
         ErrorLevel(2)
         RETURN
      ENDIF
      IF leto_File(file)
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(file,{{"ID","N",8,0}},"LETO")
      dbUseArea(.T.,"LETO",file,"SEED",.T.,.F.)
      dbAppend()
      FieldPut(1,42)
      dbCommit()
      dbCloseArea()
      leto_Disconnect()
      RETURN
   ENDIF
   IF cRole!="worker" .OR. Val(cThreads)<1 .OR. Val(cThreads)>32 .OR. Val(cRounds)<1
      ErrorLevel(2)
      RETURN
   ENDIF
   s_mutex := hb_mutexCreate()
   FOR i:=1 TO Val(cThreads)
      AAdd(threads,hb_threadStart(@Worker(),root,file,Val(cRounds)))
   NEXT
   deadline:=hb_MilliSeconds()+60000
   DO WHILE .T.
      hb_mutexLock(s_mutex)
      x:=s_ready
      hb_mutexUnlock(s_mutex)
      IF x==Len(threads)
         EXIT
      ENDIF
      IF hb_MilliSeconds()>deadline
         ErrorLevel(2)
         RETURN
      ENDIF
      hb_idleSleep(0.01)
   ENDDO
   MemoWrit("ready-"+cId,"ready")
   DO WHILE !File("start-burst")
      IF hb_MilliSeconds()>deadline
         ErrorLevel(2)
         RETURN
      ENDIF
      hb_idleSleep(0.01)
   ENDDO
   hb_mutexLock(s_mutex)
   s_start:=.T.
   hb_mutexUnlock(s_mutex)
   FOR EACH x IN threads
      results:=NIL
      hb_threadJoin(x,@results)
      IF ValType(results)!="A"
         ErrorLevel(1)
         RETURN
      ENDIF
      OutStd("SAMPLE "+hb_ntos(results[1])+" "+hb_ntos(results[2])+Chr(10))
      IF !results[3]
         ErrorLevel(1)
         RETURN
      ENDIF
   NEXT
   RETURN

STATIC FUNCTION Worker(root,file,rounds)
   LOCAL ready, started, connected, i, ok := .T., bOld
   bOld:=ErrorBlock({|e| Break(e)})
   hb_mutexLock(s_mutex)
   s_ready++
   hb_mutexUnlock(s_mutex)
   DO WHILE .T.
      hb_mutexLock(s_mutex)
      ready:=s_start
      hb_mutexUnlock(s_mutex)
      IF ready
         EXIT
      ENDIF
      hb_idleSleep(0.01)
   ENDDO
   started:=hb_MilliSeconds()
   connected:=started
   BEGIN SEQUENCE
      IF leto_Connect(root)<0
         ok:=.F.
      ELSE
         connected:=hb_MilliSeconds()
         FOR i:=1 TO rounds
            dbUseArea(.T.,"LETO",file,"READ",.T.,.T.)
            IF Eof() .OR. FieldGet(1)!=42
               ok:=.F.
            ENDIF
            dbCloseArea()
         NEXT
      ENDIF
   RECOVER
      ok:=.F.
   END SEQUENCE
   IF Select("READ")>0
      READ->(dbCloseArea())
   ENDIF
   leto_Disconnect()
   ErrorBlock(bOld)
   RETURN {connected-started,hb_MilliSeconds()-started,ok}
