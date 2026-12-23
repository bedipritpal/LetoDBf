/* Run with run_transaction_guard_disconnect.py on a disposable server. */
REQUEST LETO
PROCEDURE Main(cPort,cFlag,cRole,cDir)
   LOCAL addr, n, ok:=.F., owned:=.F.
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable" .OR. Empty(cDir)
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF cRole=="owner"
      leto_BeginTransaction()
      IF leto_ConnectionInTransaction()
         MemoWrit(cDir+"/active","ready")
         /* The runner terminates this process without a rollback. */
         FOR n:=1 TO 600
            hb_idleSleep(.05)
         NEXT
         leto_Rollback(.F.)
      ENDIF
   ELSEIF cRole=="observer"
      IF ! leto_File(addr+"txguard_disconnect.dbf") .AND. ! leto_File(addr+"txguard_disconnect.cdx")
         dbCreate(addr+"txguard_disconnect.dbf",{{"ID","N",6,0}},"LETO")
         owned:=.T.
         dbUseArea(.T.,"LETO",addr+"txguard_disconnect.dbf","GUARDTEST",.F.,.F.)
         INDEX ON ID TAG ID
         ok:=! OrdDestroy("ID")
         MemoWrit(cDir+"/checked","ready")
         IF ok
            ok:=.F.
            FOR n:=1 TO 400
               hb_idleSleep(.05)
               IF OrdDestroy("ID")
                  ok:=.T.
                  EXIT
               ENDIF
            NEXT
         ENDIF
         dbCloseArea()
      ENDIF
   ENDIF
   IF owned
      leto_FErase(addr+"txguard_disconnect.cdx")
      leto_FErase(addr+"txguard_disconnect.dbf")
   ENDIF
   leto_Disconnect()
   ErrorLevel(iif(ok,0,1))
   RETURN
