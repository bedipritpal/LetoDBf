/* Disposable server only. Compare pending UTF-8 navigation with the
 * actual index after commit, including multibyte prefixes. */
REQUEST LETO
REQUEST HB_CODEPAGE_UTF8EX
#include "set.ch"

PROCEDURE Main(cPort,cFlag)
   LOCAL addr, aBefore, aAfter, aExprBefore, aExprAfter, ok:=.T., owned:=.F.
   ErrorBlock({|e| UtfTestError(e)})
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   hb_cdpSelect("UTF8EX")
   Set(_SET_DBCODEPAGE,"UTF8EX")
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
#ifdef TEST_NTX
   LETO_DBDRIVER("DBFNTX","DBT")
#endif
   IF leto_File(addr+"txutf.dbf") .OR. leto_File(addr+"txutf.cdx") .OR. ;
      leto_File(addr+"txutf.ntx") .OR. leto_File(addr+"txutf_u.ntx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txutf.dbf",{{"ID","N",6,0},{"NAME","C",18,0}},"LETO")
   owned:=.T.
   dbUseArea(.T.,"LETO",addr+"txutf.dbf","UA",.T.,.F.)
#ifdef TEST_NTX
   INDEX ON NAME TO (addr+"txutf.ntx")
   INDEX ON Upper(NAME) TO (addr+"txutf_u.ntx") ADDITIVE
#else
   INDEX ON NAME TAG NAME
   INDEX ON Upper(NAME) TAG UPPERNAME
#endif
   dbAppend(.F.)
   UA->ID:=1
   UA->NAME:="Zebra"
   dbAppend(.F.)
   UA->ID:=2
   UA->NAME:="Éclair"
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txutf.dbf","UB",.T.,.F.)
#ifdef TEST_NTX
   SET INDEX TO (addr+"txutf.ntx")
   SET INDEX TO (addr+"txutf_u.ntx") ADDITIVE
#else
   OrdSetFocus("NAME")
#endif
   dbSelectArea("UA")
   leto_BeginTransaction()
   dbAppend(.F.)
   UA->ID:=3
   UA->NAME:="Árvore"
   dbAppend(.F.)
   UA->ID:=4
   UA->NAME:="Ångström"
   dbAppend(.F.)
   UA->ID:=5
   UA->NAME:="東京"
   dbCommit()
   aBefore:=ReadUtfIndex(.F.)
#ifdef TEST_NTX
   UB->(OrdSetFocus("TXUTF_U"))
#else
   UB->(OrdSetFocus("UPPERNAME"))
#endif
   aExprBefore:=ReadUtfIndex(.T.)
   dbSelectArea("UA")
   IF !leto_CommitTransaction(.F.)
      ok:=.F.
   ELSE
      aExprAfter:=ReadUtfIndex(.T.)
#ifdef TEST_NTX
      UB->(OrdSetFocus("TXUTF"))
#else
      UB->(OrdSetFocus("NAME"))
#endif
      aAfter:=ReadUtfIndex(.F.)
      IF Len(aBefore)<34 .OR. Len(aExprBefore)<34 .OR. ;
         !SameUtfResults(aBefore,aAfter) .OR. !SameUtfResults(aExprBefore,aExprAfter)
         OutStd("UTF-8 navigation differs from committed index"+Chr(10))
         OutStd(hb_ValToExp(aBefore)+Chr(10)+hb_ValToExp(aAfter)+Chr(10))
         OutStd(hb_ValToExp(aExprBefore)+Chr(10)+hb_ValToExp(aExprAfter)+Chr(10))
         ok:=.F.
      ENDIF
   ENDIF
   UB->(dbCloseArea())
   UA->(dbCloseArea())
   IF owned
      leto_FErase(addr+"txutf.cdx")
      leto_FErase(addr+"txutf.ntx")
      leto_FErase(addr+"txutf_u.ntx")
      leto_FErase(addr+"txutf.dbf")
   ENDIF
   leto_Disconnect()
   OutStd("UTF-8 collation "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION SameUtfResults(a,b)
   LOCAL n
   IF Len(a)!=Len(b)
      RETURN .F.
   ENDIF
   FOR n:=1 TO Len(a)
      IF a[n]!=b[n]
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

STATIC FUNCTION ReadUtfIndex(lUpper)
   LOCAL a:= {}, c, key
   UB->(dbGoTop())
   DO WHILE !UB->(Eof()) .AND. Len(a)<10
      AAdd(a,UB->ID)
      UB->(dbSkip())
   ENDDO
   UB->(dbGoBottom())
   DO WHILE !UB->(Bof()) .AND. Len(a)<20
      AAdd(a,UB->ID)
      UB->(dbSkip(-1))
   ENDDO
   FOR EACH c IN {"Ár","Å","É","東","Z","B"}
      key:=iif(lUpper,Upper(c),c)
      AAdd(a,UB->(dbSeek(key)))
      AAdd(a,UB->(RecNo()))
      AAdd(a,UB->(dbSeek(key,.T.)))
      AAdd(a,UB->(RecNo()))
   NEXT
   UB->(OrdScope(0,"Á"))
   UB->(OrdScope(1,"Z"))
   UB->(dbGoTop())
   DO WHILE !UB->(Eof()) .AND. Len(a)<60
      AAdd(a,UB->ID)
      UB->(dbSkip())
   ENDDO
   UB->(OrdScope(0,NIL))
   UB->(OrdScope(1,NIL))
   RETURN a

STATIC FUNCTION UtfTestError(e)
   OutStd("UTF-8 test error "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
