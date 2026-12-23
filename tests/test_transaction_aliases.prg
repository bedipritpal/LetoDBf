/* Disposable local server only. Usage: <port> --disposable */
REQUEST LETO
PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T., rows, err:=""
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txalias_test.dbf") .OR. leto_File(addr+"txalias_test.cdx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txalias_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0},{"OTHER","N",8,0},{"NOTE","M",10,0},{"DVAL","D",8,0},{"FLAG","L",1,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txalias_test.dbf","A1",.T.,.F.)
   INDEX ON ID TAG ID
   INDEX ON DVAL TAG DVAL
   INDEX ON FLAG TAG FLAG
   OrdSetFocus("ID")
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   FieldPut(3,100)
   FieldPut(4,"original")
   FieldPut(5,StoD("20260101"))
   FieldPut(6,.F.)
   dbCommit()
   dbAppend(.F.)
   FieldPut(1,2)
   FieldPut(2,11)
   FieldPut(3,101)
   FieldPut(5,StoD("20260102"))
   FieldPut(6,.F.)
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txalias_test.dbf","A2",.T.,.F.)
   dbUseArea(.T.,"LETO",addr+"txalias_test.dbf","A3",.T.,.F.)
   A1->(dbGoTop())
   A2->(dbGoTop())
   A3->(dbGoTop())
   A1->(leto_BeginTransaction())
   IF ! A1->(RLock())
      ok:=.F.
   ELSE
      A1->VAL:=20
      A1->(dbCommit())
      IF A2->VAL!=20 .OR. A3->VAL!=20
         OutStd("Cached aliases missed update"+Chr(10))
         ok:=.F.
      ENDIF
      rows:=leto_SQLQuery("SELECT VAL, OTHER FROM txalias_test WHERE ID=1",NIL,@err)
      IF ValType(rows)!="A" .OR. Len(rows)!=1
         OutStd("SQL failed "+err+Chr(10))
         ok:=.F.
      ELSEIF rows[1][1]!=20 .OR. rows[1][2]!=100
         OutStd("SQL missed alias updates"+Chr(10))
         ok:=.F.
      ENDIF
      /* The server CDX still contains the old key until commit. */
      A1->NOTE:="first"
      A1->(dbCommit())
      A1->NOTE:="latest"
      A1->(dbCommit())
      IF A3->NOTE!="latest"
         OutStd("Memo overlay missed latest value"+Chr(10))
         ok:=.F.
      ENDIF
      A1->ID:=9
      A1->(dbCommit())
      A2->(OrdSetFocus("ID"))
      IF ! A2->(dbSeek(9)) .OR. A2->(RecNo())!=1
         OutStd("CDX seek missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      IF A2->(dbSeek(1))
         OutStd("CDX seek returned obsolete key"+Chr(10))
         ok:=.F.
      ENDIF
      IF A2->(dbSeek(3,.T.)) .OR. A2->ID!=9
         OutStd("CDX soft seek missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      IF A2->(dbSeek(1,.T.)) .OR. A2->ID!=2
         OutStd("CDX soft seek returned obsolete key"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      IF A2->(RecNo())!=2
         OutStd("CDX top missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoBottom())
      IF A2->(RecNo())!=1
         OutStd("CDX bottom missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      A2->(dbSkip())
      IF A2->(RecNo())!=1
         OutStd("CDX forward skip missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip(-1))
      IF A2->(RecNo())!=2
         OutStd("CDX backward skip missed pending key"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip(-1))
      IF ! A2->(Bof()) .OR. A2->(RecNo())!=2
         OutStd("CDX BOF incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      A2->(dbSkip(2))
      IF ! A2->(Eof())
         OutStd("CDX EOF incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip(-1))
      IF A2->(RecNo())!=1
         OutStd("CDX skip from EOF incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(OrdDescend("ID",,.T.))
      IF A2->(dbSeek(5,.T.)) .OR. A2->ID!=2
         OutStd("Descending CDX soft seek incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      IF A2->(RecNo())!=1
         OutStd("Descending CDX top incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip())
      IF A2->(RecNo())!=2
         OutStd("Descending CDX skip incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip(-1))
      IF A2->(RecNo())!=1
         OutStd("Descending CDX backward skip incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(OrdDescend("ID",,.F.))
      rows:=leto_SQLQuery("SELECT a.ID FROM txalias_test a INNER JOIN txalias_test b ON a.ID=b.ID WHERE a.ID=9",NIL,@err)
      IF ValType(rows)!="A" .OR. Len(rows)!=1
         OutStd("SQL missed pending indexed key "+err+Chr(10))
         ok:=.F.
      ENDIF
      A1->(dbGoTo(2))
      IF A1->(RLock())
         A1->ID:=9
         A1->(dbCommit())
         IF ! A2->(dbSeek(9,.F.,.F.)) .OR. A2->(RecNo())!=1
            OutStd("CDX first duplicate incorrect"+Chr(10))
            ok:=.F.
         ENDIF
         IF ! A2->(dbSeek(9,.F.,.T.)) .OR. A2->(RecNo())!=2
            OutStd("CDX last duplicate incorrect"+Chr(10))
            ok:=.F.
         ENDIF
         A1->(dbGoTo(1))
         A2->(dbGoTo(1))
      ELSE
         ok:=.F.
      ENDIF
   ENDIF
   A1->(leto_Rollback(.F.))
   IF A1->VAL!=10 .OR. A2->VAL!=10 .OR. A3->VAL!=10 .OR. A1->ID!=1 .OR. A3->ID!=1
      OutStd("Cached aliases after rollback incorrect"+Chr(10))
      ok:=.F.
   ENDIF
   /* One matching key is in the server index and the other is buffered. */
   A1->(dbGoTo(1))
   A1->(leto_BeginTransaction())
   IF A1->(RLock())
      A1->ID:=2
      A1->(dbCommit())
      IF ! A2->(dbSeek(2,.F.,.F.)) .OR. A2->(RecNo())!=1
         OutStd("CDX mixed first duplicate incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      IF ! A2->(dbSeek(2,.F.,.T.)) .OR. A2->(RecNo())!=2
         OutStd("CDX mixed last duplicate incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      A2->(dbSkip())
      IF A2->(RecNo())!=2
         OutStd("CDX duplicate forward skip incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbSkip(-1))
      IF A2->(RecNo())!=1
         OutStd("CDX duplicate backward skip incorrect"+Chr(10))
         ok:=.F.
      ENDIF
   ELSE
      ok:=.F.
   ENDIF
   A1->(leto_Rollback(.F.))
   A1->(dbGoTo(1))
   A2->(dbGoTo(1))
   A3->(dbGoTo(1))
   A1->(leto_BeginTransaction())
   IF A1->(RLock())
      A1->VAL:=30
      A1->(dbCommit())
      IF A3->VAL!=30
         ok:=.F.
      ENDIF
   ELSE
      ok:=.F.
   ENDIF
   IF ! A1->(leto_CommitTransaction(.F.))
      ok:=.F.
   ENDIF
   IF A2->VAL!=30 .OR. A3->VAL!=30
      OutStd("Cached aliases after commit incorrect"+Chr(10))
      ok:=.F.
   ENDIF
   A1->(dbGoTo(1))
   A1->(leto_BeginTransaction())
   IF A1->(RLock())
      A1->DVAL:=StoD("20260103")
      A1->FLAG:=.T.
      A1->(dbCommit())
      A2->(OrdSetFocus("DVAL"))
      IF ! A2->(dbSeek(StoD("20260103"))) .OR. A2->(RecNo())!=1
         OutStd("Date CDX seek incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      IF A2->(RecNo())!=2
         OutStd("Date CDX order incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(OrdSetFocus("FLAG"))
      IF ! A2->(dbSeek(.T.)) .OR. A2->(RecNo())!=1
         OutStd("Logical CDX seek incorrect"+Chr(10))
         ok:=.F.
      ENDIF
      A2->(dbGoTop())
      IF A2->(RecNo())!=2
         OutStd("Logical CDX order incorrect"+Chr(10))
         ok:=.F.
      ENDIF
   ELSE
      ok:=.F.
   ENDIF
   A1->(leto_Rollback(.F.))
   A2->(OrdSetFocus("ID"))
   A1->(leto_BeginTransaction())
   A1->(dbAppend(.F.))
   IF NetErr()
      ok:=.F.
   ELSE
      A1->ID:=3
      A1->(dbCommit())
      rows:=leto_SQLQuery("SELECT ID FROM txalias_test WHERE ID=3",NIL,@err)
      IF rows!=NIL .OR. Empty(err)
         OutStd("Pending append was not protected"+Chr(10))
         ok:=.F.
      ENDIF
   ENDIF
   A1->(leto_Rollback(.F.))
   IF A3->NOTE!="original"
      OutStd("Memo rollback failed"+Chr(10))
      ok:=.F.
   ENDIF
   A3->(dbCloseArea())
   A2->(dbCloseArea())
   A1->(dbCloseArea())
   leto_FErase(addr+"txalias_test.cdx")
   leto_FErase(addr+"txalias_test.fpt")
   leto_FErase(addr+"txalias_test.dbt")
   leto_FErase(addr+"txalias_test.dbf")
   leto_Disconnect()
   OutStd("Transaction aliases "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
