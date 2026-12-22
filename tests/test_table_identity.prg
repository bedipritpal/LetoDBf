/* Only against a disposable local server: <port> --disposable */
REQUEST LETO
PROCEDURE Main(cPort,cFlag,cMode)
   LOCAL addr, a, b, c, ok:=.T.
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txid_a.dbf") .OR. leto_File(addr+"txid_b.dbf")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txid_a.dbf",{{"ID","N",6,0}},"LETO")
   dbCreate(addr+"txid_b.dbf",{{"ID","N",6,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txid_a.dbf","IDA",.T.,.F.)
   dbUseArea(.T.,"LETO",addr+"txid_a.dbf","IDB",.T.,.F.)
   dbUseArea(.T.,"LETO",addr+"txid_b.dbf","IDC",.T.,.F.)
   a:=IDA->(leto_TableIdentity())
   b:=IDB->(leto_TableIdentity())
   c:=IDC->(leto_TableIdentity())
   IF cMode=="--legacy"
      ok:=a==NIL .AND. b==NIL .AND. c==NIL
      IDA->(dbAppend(.F.))
      IDA->ID:=1
      IDA->(dbCommit())
      IDB->(dbGoTop())
      ok:=ok .AND. IDB->ID==1
   ELSEIF ValType(a)!="C" .OR. ValType(b)!="C" .OR. ValType(c)!="C"
      ok:=.F.
   ELSEIF Len(a)!=16 .OR. a!=b .OR. a==c
      ok:=.F.
   ENDIF
   IDC->(dbCloseArea())
   IDB->(dbCloseArea())
   IDA->(dbCloseArea())
   leto_FErase(addr+"txid_a.dbf")
   leto_FErase(addr+"txid_b.dbf")
   leto_Disconnect()
   OutStd("Table identity "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
