/* Disposable server only. Validate Czech digraph ordering with pending keys. */
REQUEST LETO
REQUEST HB_CODEPAGE_CS852
#include "set.ch"

PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T., n, aExpected:={4,1,3,2}, owned:=.F.
   ErrorBlock({|e| CollationError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   hb_cdpSelect("CS852")
   Set(_SET_DBCODEPAGE,"CS852")
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
#ifdef TEST_NTX
   LETO_DBDRIVER("DBFNTX","DBT")
#endif
   IF leto_File(addr+"txcoll.dbf") .OR. leto_File(addr+"txcoll.cdx") .OR. leto_File(addr+"txcoll.ntx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txcoll.dbf",{{"ID","N",6,0},{"NAME","C",12,0}},"LETO")
   owned:=.T.
   dbUseArea(.T.,"LETO",addr+"txcoll.dbf","CA",.T.,.F.)
#ifdef TEST_NTX
   INDEX ON NAME TO (addr+"txcoll.ntx")
#else
   INDEX ON NAME TAG NAME
#endif
   dbAppend(.F.)
   CA->ID:=1
   CA->NAME:="Hana"
   dbAppend(.F.)
   CA->ID:=2
   CA->NAME:="Iva"
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txcoll.dbf","CB",.T.,.F.)
#ifdef TEST_NTX
   SET INDEX TO (addr+"txcoll.ntx")
#else
   OrdSetFocus("NAME")
#endif
   dbSelectArea("CA")
   leto_BeginTransaction()
   dbAppend(.F.)
   CA->ID:=3
   CA->NAME:="Chata"
   dbAppend(.F.)
   CA->ID:=4
   CA->NAME:="Cibule"
   dbCommit()
   CB->(dbGoTop())
   FOR n:=1 TO Len(aExpected)
      IF CB->(Eof()) .OR. CB->ID!=aExpected[n]
         OutStd("Czech order mismatch at "+LTrim(Str(n))+" got "+LTrim(Str(CB->ID))+" "+CB->NAME+Chr(10))
         ok:=.F.
         EXIT
      ENDIF
      CB->(dbSkip())
   NEXT
   IF !CB->(dbSeek("Ch")) .OR. CB->ID!=3
      OutStd("Czech digraph seek failed"+Chr(10))
      ok:=.F.
   ENDIF
   IF !CB->(dbSeek("Ci")) .OR. CB->ID!=4
      OutStd("Czech prefix seek failed"+Chr(10))
      ok:=.F.
   ENDIF
   IF !CB->(dbSeek("C")) .OR. CB->ID!=4
      OutStd("Czech single-letter prefix failed"+Chr(10))
      ok:=.F.
   ENDIF
   CB->(OrdScope(0,"H"))
   CB->(OrdScope(1,"Ch"))
   CB->(dbGoTop())
   IF CB->ID!=1
      OutStd("Czech scoped top failed"+Chr(10))
      ok:=.F.
   ENDIF
   CB->(dbSkip())
   IF CB->ID!=3
      OutStd("Czech scoped digraph failed"+Chr(10))
      ok:=.F.
   ENDIF
   CB->(dbSkip())
   IF !CB->(Eof())
      OutStd("Czech scope exceeded bottom"+Chr(10))
      ok:=.F.
   ENDIF
   CB->(OrdScope(0,NIL))
   CB->(OrdScope(1,NIL))
   CA->(dbGoTo(3))
   CA->NAME:="Zebra"
   CA->(dbCommit())
   CB->(OrdDescend(,,.T.))
   CB->(dbGoTop())
   IF CB->ID!=3
      OutStd("Czech changed key descending failed"+Chr(10))
      ok:=.F.
   ENDIF
   CB->(dbSkip())
   IF CB->ID!=2
      OutStd("Czech descending merge failed"+Chr(10))
      ok:=.F.
   ENDIF
   dbSelectArea("CA")
   leto_Rollback(.F.)
   CB->(dbCloseArea())
   CA->(dbCloseArea())
   IF owned
      leto_FErase(addr+"txcoll.cdx")
      leto_FErase(addr+"txcoll.ntx")
      leto_FErase(addr+"txcoll.dbf")
   ENDIF
   leto_Disconnect()
   OutStd("Czech collation "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION CollationError(e)
   OutStd("Collation error "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
