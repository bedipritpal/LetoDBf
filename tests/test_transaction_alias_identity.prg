/* Run only against a disposable server: <port> --disposable */
REQUEST LETO

PROCEDURE Main(cPort,cFlag)
   LOCAL addr, id, ok:=.T., err, oldError, stage:="create"
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"txalias.dbf") .OR. leto_File(addr+"txalias.cdx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   oldError:=ErrorBlock({|e| Break(e)})
   BEGIN SEQUENCE
      dbCreate(addr+"txalias.dbf",{{"ID","N",6,0},{"QTY","N",8,0},{"NOTE","M",10,0}},"LETO")
      stage:="open WA"
      dbUseArea(.T.,"LETO",addr+"txalias.dbf","WA",.T.,.F.)
      stage:="index"
      INDEX ON ID TAG ID
      INDEX ON QTY TAG QTY
      stage:="seed"
      dbAppend(.F.)
      WA->ID:=1
      WA->QTY:=10
      WA->NOTE:="original"
      WA->(dbCommit())
      WA->(dbUnlock())
      dbAppend(.F.)
      WA->ID:=4
      WA->QTY:=40
      WA->NOTE:="other"
      WA->(dbCommit())
      WA->(dbUnlock())
      stage:="open WB"
      dbUseArea(.T.,"LETO",addr+"txalias.dbf","WB",.T.,.F.)
      WB->(OrdSetFocus("ID"))
      stage:="identity"
      id:=WA->(leto_TableIdentity())
      IF Empty(id) .OR. id!=WB->(leto_TableIdentity())
         Break("Different identities for the same file")
      ENDIF
      WB->(dbGoto(1))
      dbUseArea(.T.,"LETO",addr+"txalias.dbf","WC",.T.,.F.)
      WC->(dbGoto(1))
      stage:="begin"
      leto_BeginTransaction()
      WA->(dbGoto(1))
      IF !WA->(dbRLock())
         Break("Lock failed")
      ENDIF
      stage:="write"
      WA->ID:=2
      WA->QTY:=20
      WA->NOTE:="pending"
      WA->(dbCommit())
      stage:="read"
      IF WB->ID!=2 .OR. WB->QTY!=20 .OR. WB->NOTE!="pending"
         Break("Positioned alias missed pending values")
      ENDIF
      IF WB->(dbSeek(1)) .OR. !WB->(dbSeek(2)) .OR. WB->NOTE!="pending"
         Break("Alias index missed pending key")
      ENDIF
      stage:="rollback"
      leto_Rollback(.F.)
      IF !WB->(dbSeek(1)) .OR. WB->QTY!=10 .OR. WB->NOTE!="original"
         Break("Rollback did not restore alias")
      ENDIF
      stage:="late alias"
      leto_BeginTransaction()
      WA->(dbGoto(1))
      IF !WA->(dbRLock())
         Break("Writer lock failed")
      ENDIF
      WA->QTY:=25
      WA->NOTE:="late"
      WA->(dbCommit())
      dbUseArea(.T.,"LETO",addr+"txalias.dbf","WD",.T.,.F.)
      WD->(OrdSetFocus("ID"))
      IF !WD->(dbSeek(1)) .OR. WD->QTY!=25 .OR. WD->NOTE!="late"
         Break("New alias missed pending values")
      ENDIF
      leto_Rollback(.F.)
      IF !WD->(dbSeek(1)) .OR. WD->QTY!=10 .OR. WD->NOTE!="original"
         Break("New alias retained rolled back values")
      ENDIF
      stage:="interleaved aliases"
      leto_BeginTransaction()
      WA->(dbGoto(1))
      IF !WA->(dbRLock())
         Break("Writer lock failed")
      ENDIF
      WA->ID:=3
      WA->(dbCommit())
      WB->(dbGoto(2))
      IF !WB->(dbRLock())
         Break("Second alias lock failed")
      ENDIF
      WB->QTY:=30
      WB->NOTE:="second"
      WB->(dbCommit())
      WA->(dbGoto(2))
      IF WA->ID!=4 .OR. WA->QTY!=30 .OR. WA->NOTE!="second"
         Break("First alias missed second writer")
      ENDIF
      IF !WB->(dbSeek(3)) .OR. WB->QTY!=10 .OR. WB->NOTE!="original"
         Break("Index missed interleaved changes")
      ENDIF
      WA->(OrdSetFocus("QTY"))
      IF !WA->(dbSeek(30)) .OR. WA->ID!=4 .OR. WA->NOTE!="second" .OR. WA->(dbSeek(40))
         Break("Second index missed another alias's pending key")
      ENDIF
      WA->(OrdSetFocus("ID"))
      stage:="commit"
      IF !leto_CommitTransaction(.F.)
         Break("Commit failed")
      ENDIF
      IF !WA->(dbSeek(4)) .OR. WA->QTY!=30 .OR. WA->NOTE!="second" .OR. ;
         !WA->(dbSeek(3)) .OR. WA->QTY!=10
         Break("Commit did not refresh first alias")
      ENDIF
      IF WC->ID!=3 .OR. WC->QTY!=10
         Break("Idle alias retained a pre-commit record")
      ENDIF
      WA->(OrdSetFocus("QTY"))
      IF !WA->(dbSeek(30)) .OR. WA->ID!=4
         Break("Second index did not retain committed key")
      ENDIF
   RECOVER USING err
      ok:=.F.
      OutStd("FAIL "+stage+" "+IIF(ValType(err)=="C",err,"runtime error")+Chr(10))
      IF ValType(err)=="O"
         OutStd(err:Description+" "+err:Operation+Chr(10))
      ENDIF
      ErrorBlock({|e| Break(e)})
      ErrorLevel(1)
      leto_Rollback(.F.)
   END SEQUENCE
   ErrorBlock(oldError)
   IF Select("WD")>0
      WD->(dbCloseArea())
   ENDIF
   IF Select("WC")>0
      WC->(dbCloseArea())
   ENDIF
   IF Select("WB")>0
      WB->(dbCloseArea())
   ENDIF
   IF Select("WA")>0
      WA->(dbCloseArea())
   ENDIF
   leto_FErase(addr+"txalias.cdx")
   leto_FErase(addr+"txalias.fpt")
   leto_FErase(addr+"txalias.dbf")
   leto_Disconnect()
   OutStd(IIF(ok,"Alias identity OK","Alias identity FAILED")+Chr(10))
   ErrorLevel(IIF(ok,0,1))
   RETURN
