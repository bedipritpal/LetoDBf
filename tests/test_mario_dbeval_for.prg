/* Reproducao isolada do caso Mario.
 * Requer servidor LetoDBf de TESTE em 127.0.0.1:12822.
 * Cria e apaga apenas mrepro_jb.dbf e mrepro_gl.dbf nesse servidor.
 * Execute com argumento "for" ou "block".
 * O segundo argumento opcional indica o arquivo de rastreamento.
 */
#include "dbinfo.ch"
ANNOUNCE HB_GTSYS
REQUEST HB_GT_STD_DEFAULT
REQUEST LETO
PROCEDURE Main()
   LOCAL cServer := hb_GetEnv("LETO_REPRO_SERVER")
   LOCAL cMode := hb_ArgV(1), i, nRec := 0, nChecked := 0
   IF Empty(cServer)
      cServer := "//127.0.0.1:12822/"
   ENDIF
   IF !(cMode == "for" .OR. cMode == "block")
      ? "Use: repro for|block [arquivo-log]"
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_Connect(cServer) == -1
      ? "CONNECT FAILED", leto_Connect_Err()
      ErrorLevel(2)
      RETURN
   ENDIF
   rddInfo(RDDI_AUTOLOCK,.T.,"LETO")
   leto_FErase("mrepro_jb.dbf")
   leto_FErase("mrepro_gl.dbf")
   dbCreate(cServer+"mrepro_jb.dbf",{{"STORE_CODE","C",4,0},{"BOOK_TYPE","C",2,0},{"TR_TYPE","C",2,0},{"AMOUNT","N",12,2},{"BALANCE","N",12,2}},"LETO")
   dbCreate(cServer+"mrepro_gl.dbf",{{"STORE_CODE","C",4,0},{"AMOUNT","N",12,2}},"LETO")
   USE (cServer+"mrepro_jb.dbf") ALIAS jbtran SHARED NEW VIA "LETO"
   FOR i := 1 TO 10
      jbtran->(dbAppend())
      REPLACE jbtran->store_code WITH "0001", jbtran->book_type WITH "AR", ;
         jbtran->tr_type WITH "01", jbtran->amount WITH 100
   NEXT
   jbtran->(dbCommit())
   jbtran->(dbUnlock())
   USE (cServer+"mrepro_gl.dbf") ALIAS gltran SHARED NEW VIA "LETO"
   jbtran->(dbGoTop())
   ErrorBlock({|e| LogLine("ERR "+e:subSystem+"/"+hb_ntos(e:subCode)+" "+e:description+" "+e:operation), Break(e)})
   LogLine("MODE "+cMode)
   ? "MODE", cMode
   BEGIN SEQUENCE WITH {|e| Break(e)}
      IF cMode == "for"
         jbtran->(DbEval({|| nRec := jbtran->(RecNo())}, ;
            {|| jbtran->store_code+jbtran->book_type+jbtran->tr_type=="0001AR01" .AND. PostGL()}))
      ELSE
         jbtran->(DbEval({|| nRec := jbtran->(RecNo()), PostGL()}, ;
            {|| jbtran->store_code+jbtran->book_type+jbtran->tr_type=="0001AR01"}))
      ENDIF
   RECOVER USING i
      LogLine("RECOVER "+i:subSystem+"/"+hb_ntos(i:subCode)+" "+i:description+" "+i:operation)
      ? "ERROR", i:subSystem, i:subCode, i:description, i:operation
      ErrorLevel(1)
   END SEQUENCE
   LogLine("AFTER EVAL count "+hb_ntos(gltran->(LastRec()))+" last "+hb_ntos(nRec))
   hb_idleSleep(0.5)
   LogLine("AFTER SLEEP")
   ? "COUNT", gltran->(LastRec()), "LAST", nRec
   IF gltran->(LastRec()) != 10
      ? "ERROR: unexpected GL count"
      ErrorLevel(1)
   ENDIF
   jbtran->(dbGoTop())
   DO WHILE ! jbtran->(Eof())
      IF jbtran->balance != 100
         ? "ERROR: unexpected balance", jbtran->(RecNo()), jbtran->balance
         ErrorLevel(1)
      ENDIF
      nChecked++
      jbtran->(dbSkip())
   ENDDO
   IF nChecked != 10
      ? "ERROR: unexpected transaction count", nChecked
      ErrorLevel(1)
   ENDIF
   dbCloseAll()
   leto_Disconnect()
RETURN
FUNCTION PostGL()
   LOCAL lLock
   LogLine("POST "+hb_ntos(jbtran->(RecNo())))
   lLock := jbtran->(RLock())
   IF ! lLock
      ? "JBTRAN RLOCK FAILED", jbtran->(RecNo())
      RETURN .F.
   ENDIF
   jbtran->balance := 0
   gltran->(dbAppend())
   gltran->store_code := jbtran->store_code
   gltran->amount := jbtran->amount
   jbtran->balance += gltran->amount
   RETURN .T.

FUNCTION LogLine(c)
   LOCAL cLog := hb_ArgV(2), h
   IF Empty(cLog)
      cLog := "mario-dbeval-trace.log"
   ENDIF
   h := FOpen(cLog, 2)
   IF h < 0
      h := FCreate(cLog)
   ENDIF
   FSeek(h, 0, 2)
   FWrite(h, c+hb_eol())
   FClose(h)
RETURN NIL
