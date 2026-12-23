/* Disposable server only. Test explicitly trusted index functions. */
REQUEST LETO

PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T., old, caught, before, after
   ErrorBlock({|e| UdfTestError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
#ifdef TEST_NTX
   LETO_DBDRIVER("DBFNTX","DBT")
#endif
   IF leto_File(addr+"txudf.dbf") .OR. leto_File(addr+"txudf.cdx") .OR. ;
      leto_File(addr+"txudf.ntx") .OR. leto_File(addr+"txudf_n.ntx") .OR. leto_File(addr+"txudf_k.ntx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txudf.dbf",{{"ID","N",6,0},{"VAL","N",6,0},{"NAME","C",12,0}},"LETO")
   dbUseArea(.T.,"LETO",addr+"txudf.dbf","DA",.T.,.F.)
#ifdef TEST_NTX
   INDEX ON ID TO (addr+"txudf.ntx")
   INDEX ON TxTestKey(ID,VAL) TO (addr+"txudf_k.ntx") ADDITIVE
   INDEX ON TxTestName(NAME) TO (addr+"txudf_n.ntx") ADDITIVE
#else
   INDEX ON ID TAG ID
   INDEX ON TxTestKey(ID,VAL) TAG UDFKEY
   INDEX ON TxTestName(NAME) TAG UDFNAME
#endif
   dbAppend(.F.)
   DA->ID:=1
   DA->VAL:=10
   DA->NAME:="Bravo"
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txudf.dbf","DB",.T.,.F.)
#ifdef TEST_NTX
   SET INDEX TO (addr+"txudf.ntx")
   SET INDEX TO (addr+"txudf_k.ntx") ADDITIVE
   SET INDEX TO (addr+"txudf_n.ntx") ADDITIVE
   DB->(OrdSetFocus("TXUDF_K"))
#else
   DB->(OrdSetFocus("UDFKEY"))
#endif
   dbSelectArea("DA")
   leto_BeginTransaction()
   dbAppend(.F.)
   DA->ID:=2
   DA->VAL:=20
   DA->NAME:="Alpha"
   dbCommit()
   dbAppend(.F.)
   DA->ID:=3
   DA->VAL:=30
   DA->NAME:="Charlie"
   dbCommit()
   IF !UdfRejected({|| DB->(dbSeek(40))})
      OutStd("Unregistered function was accepted"+Chr(10))
      ok:=.F.
   ENDIF
   IF !Leto_TransKeyFunction("TXTESTKEY") .OR. !Leto_TransKeyFunction("TXTESTNAME")
      OutStd("Function registration failed"+Chr(10))
      ok:=.F.
   ENDIF
   IF !DB->(dbSeek(40)) .OR. DB->ID!=2 .OR. !DB->(dbSeek(60)) .OR. DB->ID!=3
      OutStd("Numeric UDF seek failed"+Chr(10))
      ok:=.F.
   ENDIF
#ifdef TEST_NTX
   DB->(OrdSetFocus("TXUDF_N"))
#else
   DB->(OrdSetFocus("UDFNAME"))
#endif
   IF !DB->(dbSeek("ALP")) .OR. DB->ID!=2
      OutStd("Character UDF seek failed"+Chr(10))
      ok:=.F.
   ENDIF
   DA->(dbGoTo(3))
   DA->NAME:="Aaron"
   DA->(dbCommit())
   DB->(dbGoTop())
   IF DB->ID!=3
      OutStd("Changed UDF key failed"+Chr(10))
      ok:=.F.
   ENDIF
   IF !Leto_TransKeyFunction("TXTESTNAME",.F.) .OR. !UdfRejected({|| DB->(dbGoTop())})
      OutStd("Function revocation failed"+Chr(10))
      ok:=.F.
   ENDIF
   Leto_TransKeyFunction("TXTESTNAME")
   DB->(dbGoTop())
   before:=DB->ID
   dbSelectArea("DA")
   IF !leto_CommitTransaction(.F.)
      ok:=.F.
   ELSE
      DB->(dbGoTop())
      after:=DB->ID
      IF before!=after
         ok:=.F.
      ENDIF
   ENDIF
   Leto_TransKeyFunction("TXTESTKEY",.F.)
   Leto_TransKeyFunction("TXTESTNAME",.F.)
   DB->(dbCloseArea())
   DA->(dbCloseArea())
   leto_FErase(addr+"txudf.cdx")
   leto_FErase(addr+"txudf.ntx")
   leto_FErase(addr+"txudf_k.ntx")
   leto_FErase(addr+"txudf_n.ntx")
   leto_FErase(addr+"txudf.dbf")
   leto_Disconnect()
   OutStd("Trusted UDF "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION UdfRejected(bAction)
   LOCAL old:=ErrorBlock({|e| Break(e)}), caught:=NIL
   BEGIN SEQUENCE
      Eval(bAction)
   RECOVER USING caught
   END SEQUENCE
   ErrorBlock(old)
   RETURN ValType(caught)=="O" .AND. caught:subCode==1000

STATIC FUNCTION UdfTestError(e)
   OutStd("UDF test error "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
