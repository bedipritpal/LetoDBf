/* Acceptance test for pending appends. Disposable local server only.
 * Usage: <port> --disposable
 */
REQUEST LETO
#include "set.ch"
#include "dbinfo.ch"
#ifdef TEST_PT
REQUEST HB_CODEPAGE_PTISO
#endif
PROCEDURE Main(cPort,cFlag)
   LOCAL addr, ok:=.T., nFirst, nSecond, owned:=.F., nScope:=2
   LOCAL cFirst:="Alpha", cPrefix:="Al", cSecond:="Alpine"
   LOCAL lDeleted
   ErrorBlock({|e| AppendTestError(e)})
#ifdef TEST_PT
   hb_cdpSelect("PTISO")
   Set(_SET_DBCODEPAGE,"PTISO")
   cFirst:=Chr(193)+"lpha"
   cPrefix:=Chr(193)+"l"
   cSecond:=Chr(193)+"lpine"
#endif
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
#ifdef TEST_SMT
#ifdef TEST_NTX
   LETO_DBDRIVER("DBFNTX","SMT")
#else
   LETO_DBDRIVER("DBFCDX","SMT")
#endif
#else
#ifdef TEST_NTX
   LETO_DBDRIVER("DBFNTX","DBT")
#endif
#endif
   IF leto_File(addr+"txappend_test.dbf") .OR. leto_File(addr+"txappend_test.cdx") .OR. ;
      leto_File(addr+"txappend_test.ntx") .OR. leto_File(addr+"txappend_date.ntx") .OR. ;
      leto_File(addr+"txappend_flag.ntx") .OR. leto_File(addr+"txappend_name.ntx") .OR. ;
      leto_File(addr+"txappend_expr.ntx") .OR. leto_File(addr+"txappend_u.ntx") .OR. ;
      leto_File(addr+"txnumexpr.ntx") .OR. leto_File(addr+"txstr.ntx")
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"txappend_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0},{"NOTE","M",10,0},;
      {"DVAL","D",8,0},{"FLAG","L",1,0},{"CNAME","C",8,0},{"CEND","C",2,0}},"LETO")
   owned:=.T.
   dbUseArea(.T.,"LETO",addr+"txappend_test.dbf","WA",.T.,.F.)
#ifdef TEST_NTX
   INDEX ON ID TO (addr+"txappend_test.ntx")
   INDEX ON DVAL TO (addr+"txappend_date.ntx") ADDITIVE
   INDEX ON FLAG TO (addr+"txappend_flag.ntx") ADDITIVE
   INDEX ON CNAME TO (addr+"txappend_name.ntx") ADDITIVE
   INDEX ON CNAME+CEND TO (addr+"txappend_expr.ntx") ADDITIVE
   INDEX ON Upper(CNAME) TO (addr+"txappend_u.ntx") ADDITIVE
   INDEX ON Abs(ID*10)+Int(VAL) TO (addr+"txnumexpr.ntx") ADDITIVE
   INDEX ON Str(ID,6,0) TO (addr+"txstr.ntx") ADDITIVE
   OrdSetFocus(5)
   OrdSetFocus(1)
#else
   INDEX ON ID TAG ID
   INDEX ON DVAL TAG DVAL
   INDEX ON FLAG TAG FLAG
   INDEX ON CNAME TAG CNAME
   INDEX ON CNAME+CEND TAG EXPR
   INDEX ON Upper(CNAME) TAG UPPERNAME
   INDEX ON Abs(ID*10)+Int(VAL) TAG NUMEXPR
   INDEX ON Str(ID,6,0) TAG STRID
   INDEX ON ID TAG CONDID FOR ID>=2
   INDEX ON ID TAG UNIQUEID UNIQUE
   INDEX ON ID TAG UNIQCOND UNIQUE FOR VAL>=20
   INDEX ON Upper(CNAME) TAG UNIQEXPR UNIQUE
   INDEX ON ID TAG CUSTOMID
   dbOrderInfo(DBOI_CUSTOM,,"CUSTOMID",.T.)
   OrdSetFocus("ID")
#endif
   dbAppend(.F.)
   FieldPut(1,1)
   FieldPut(2,10)
   FieldPut(6,"Bravo")
   dbCommit()
   dbUseArea(.T.,"LETO",addr+"txappend_test.dbf","WB",.T.,.F.)
#ifdef TEST_NTX
   SET INDEX TO (addr+"txappend_test.ntx")
   SET INDEX TO (addr+"txappend_date.ntx") ADDITIVE
   SET INDEX TO (addr+"txappend_flag.ntx") ADDITIVE
   SET INDEX TO (addr+"txappend_name.ntx") ADDITIVE
   SET INDEX TO (addr+"txappend_expr.ntx") ADDITIVE
   SET INDEX TO (addr+"txappend_u.ntx") ADDITIVE
   SET INDEX TO (addr+"txnumexpr.ntx") ADDITIVE
   SET INDEX TO (addr+"txstr.ntx") ADDITIVE
   OrdSetFocus(5)
   OrdSetFocus(1)
#else
   OrdSetFocus("ID")
#endif
   dbSelectArea("WA")
   leto_BeginTransaction()
   WA->(dbAppend(.F.))
   IF NetErr()
      OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
      ok:=.F.
   ELSE
      WA->ID:=2
      WA->VAL:=20
      WA->NOTE:="first"
         WA->DVAL:=StoD("20260102")
         WA->FLAG:=.T.
         WA->CNAME:=cFirst
         WA->CEND:="Q"
      WA->(dbCommit())
      nFirst:=WA->(RecNo())
      WA->(dbAppend(.F.))
      IF NetErr()
         OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
         ok:=.F.
      ELSE
         WA->ID:=3
         WA->VAL:=30
         WA->CNAME:="Charlie"
         WA->(dbCommit())
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXSTR"))
#else
         WB->(OrdSetFocus("STRID"))
#endif
         IF !RejectedIndex({|| WB->(dbSeek("     2"))})
            OutStd("Unsupported expression was not rejected"+Chr(10))
            ok:=.F.
         ENDIF
#ifndef TEST_NTX
         WB->(OrdSetFocus("CONDID"))
         WB->(dbGoTop())
         IF WB->ID!=2 .OR. !WB->(dbSeek(3)) .OR. WB->ID!=3 .OR. WB->(dbSeek(1))
            OutStd("Conditional order included or missed a pending record"+Chr(10))
            ok:=.F.
         ENDIF
         nSecond:=WA->(RecNo())
         WA->(dbGoto(nFirst))
         WA->ID:=0
         WA->(dbCommit())
         IF WB->(dbSeek(2)) .OR. !WB->(dbSeek(3))
            OutStd("Conditional order retained a key outside FOR"+Chr(10))
            ok:=.F.
         ENDIF
         WA->ID:=2
         WA->(dbCommit())
         IF !WB->(dbSeek(2)) .OR. WB->ID!=2
            OutStd("Conditional order missed a restored key"+Chr(10))
            ok:=.F.
         ENDIF
         WA->(dbGoto(nSecond))
         WB->(OrdSetFocus("UNIQUEID"))
         IF !RejectedIndex({|| WB->(dbSeek(2))})
            OutStd("Unique order was not rejected"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(OrdSetFocus("CUSTOMID"))
         lDeleted:=Set(_SET_DELETED,.F.)
         IF !WB->(dbOrderInfo(DBOI_CUSTOM)) .OR. WB->(dbSeek(2))
            OutStd("Custom order invented a pending key"+Chr(10))
            ok:=.F.
         ENDIF
         Set(_SET_DELETED,.T.)
         IF !RejectedIndex({|| WB->(dbGoTop())})
            OutStd("Custom order with deleted filtering was not guarded"+Chr(10))
            ok:=.F.
         ENDIF
         Set(_SET_DELETED,lDeleted)
         IF !RejectedIndex({|| WB->(dbOrderInfo(DBOI_KEYADD,,"CUSTOMID",2))}) .OR. ;
            !RejectedIndex({|| WB->(dbOrderInfo(DBOI_KEYDELETE,,"CUSTOMID",2))})
            OutStd("Custom key mutation was not rejected in transaction"+Chr(10))
            ok:=.F.
         ENDIF
#endif
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXNUMEXPR"))
#else
         WB->(OrdSetFocus("NUMEXPR"))
#endif
         IF !WB->(dbSeek(40)) .OR. WB->ID!=2 .OR. !WB->(dbSeek(60)) .OR. WB->ID!=3
            OutStd("Numeric expression missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_U"))
#else
         WB->(OrdSetFocus("UPPERNAME"))
#endif
         IF !WB->(dbSeek(Upper(cPrefix))) .OR. WB->ID!=2
            OutStd("Upper expression missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_E"))
#else
         WB->(OrdSetFocus("EXPR"))
#endif
         IF !WB->(dbSeek(cPrefix)) .OR. WB->ID!=2
            OutStd("Expression index missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoTop())
         IF WB->ID!=2
            OutStd("Expression index top incorrect"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_T"))
#else
         WB->(OrdSetFocus("ID"))
#endif
         nSecond:=WA->(RecNo())
         IF nFirst!=2 .OR. nSecond!=3
            OutStd("Pending record numbers are unavailable"+Chr(10))
            ok:=.F.
         ENDIF
         IF WB->(RecCount())!=3
            OutStd("Alias record count missed appends"+Chr(10))
            ok:=.F.
         ENDIF
         IF ! WB->(dbSeek(2)) .OR. WB->VAL!=20 .OR. WB->NOTE!="first"
            OutStd("Index seek missed pending append or memo"+Chr(10))
            ok:=.F.
         ENDIF
         IF ! WB->(dbSeek(3)) .OR. WB->VAL!=30
            OutStd("Index seek missed second append"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoTop())
         IF WB->ID!=1
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF WB->ID!=2
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF WB->ID!=3
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoBottom())
         WB->(dbSkip(-1))
         IF WB->ID!=2
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         IF WB->(dbSeek(0,.T.)) .OR. WB->ID!=1
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(OrdDescend(,,.T.))
         IF WB->(dbSeek(4,.T.)) .OR. WB->ID!=3
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoTop())
         WB->(dbSkip())
         IF WB->ID!=2
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip(-1))
         IF WB->ID!=3
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(OrdDescend(,,.F.))
         Set(_SET_OPTIMIZE,.F.)
         WB->(dbSetFilter({|| ID>=2},"ID>=2"))
         WB->(dbGoTop())
         IF WB->ID!=2
            OutStd("Filter top missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF WB->ID!=3
            OutStd("Filter skip missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         IF WB->(dbSeek(1)) .OR. !WB->(dbSeek(2))
            OutStd("Filter seek returned an invisible key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbClearFilter())
         Set(_SET_OPTIMIZE,.T.)
         WB->(dbSetFilter({|| ID>=2},"ID>=2"))
         WB->(dbGoTop())
         IF WB->ID!=2 .OR. WB->(dbSeek(1)) .OR. !WB->(dbSeek(2))
            OutStd("Optimized filter missed transaction image"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbClearFilter())
         WB->(OrdScope(0,{|| nScope}))
         WB->(OrdScope(1,2))
         nScope:=3
         WB->(dbGoTop())
         IF WB->ID!=2
            OutStd("Scoped top missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF !WB->(Eof()) .OR. WB->(dbSeek(3))
            OutStd("Scope included an out-of-range key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(OrdScope(0,NIL))
         WB->(OrdScope(1,NIL))
         WB->(OrdDescend(,,.T.))
         WB->(OrdScope(0,3))
         WB->(OrdScope(1,2))
         WB->(dbGoTop())
         IF WB->ID!=3
            OutStd("Descending scope top incorrect"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF WB->ID!=2
            OutStd("Descending scope skip incorrect"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF !WB->(Eof())
            OutStd("Descending scope exceeded bottom"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(OrdScope(0,NIL))
         WB->(OrdScope(1,NIL))
         WB->(OrdDescend(,,.F.))
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_D"))
#else
         WB->(OrdSetFocus("DVAL"))
#endif
         IF !WB->(dbSeek(StoD("20260102"))) .OR. WB->ID!=2
            OutStd("Date index missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_F"))
#else
         WB->(OrdSetFocus("FLAG"))
#endif
         IF !WB->(dbSeek(.T.)) .OR. WB->ID!=2
            OutStd("Logical index missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_N"))
#else
         WB->(OrdSetFocus("CNAME"))
#endif
         IF !WB->(dbSeek(cPrefix)) .OR. WB->ID!=2
            OutStd("Text prefix seek missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WA->(dbGoTo(nSecond))
         WA->CNAME:=cSecond
         WA->(dbCommit())
         IF !WB->(dbSeek(cPrefix,.F.,.T.)) .OR. WB->ID!=3
            OutStd("Text last prefix seek missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WA->(dbGoTo(nSecond))
         WA->CNAME:="Charlie"
         WA->(dbCommit())
         IF WB->(dbSeek("Bz",.T.)) .OR. WB->ID!=3
            OutStd("Text soft seek missed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoTop())
         IF WB->ID!=2
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbSkip())
         IF WB->ID!=1
            OutStd("Append check failed at line "+LTrim(Str(ProcLine()))+Chr(10))
            ok:=.F.
         ENDIF
         WB->(dbGoBottom())
         WB->(dbSkip(-1))
         IF WB->ID!=1
            OutStd("Text backward skip ID "+LTrim(Str(WB->ID))+Chr(10))
            ok:=.F.
         ENDIF
         WA->(dbGoTo(nFirst))
         WA->CNAME:="Delta"
         WA->(dbCommit())
         IF WB->(dbSeek(cFirst)) .OR. !WB->(dbSeek("Delta"))
            OutStd("Text index retained old key"+Chr(10))
            ok:=.F.
         ENDIF
#ifdef TEST_NTX
         WB->(OrdSetFocus("TXAPPEND_T"))
#else
         WB->(OrdSetFocus("ID"))
#endif
         WA->(dbGoTo(nFirst))
         WA->ID:=5
         WA->(dbCommit())
         IF WB->(dbSeek(2)) .OR. !WB->(dbSeek(5))
            OutStd("Index missed changed pending key"+Chr(10))
            ok:=.F.
         ENDIF
         WA->(dbGoTo(nFirst))
         WA->ID:=2
         WA->(dbCommit())
      ENDIF
   ENDIF
   /* Only exercise repositioning and commit after visibility is available. */
   IF ok
      WA->(dbGoTo(nFirst))
      WA->VAL:=25
      WA->(dbCommit())
      dbSelectArea("WA")
      ok:=leto_CommitTransaction(.F.)
      IF ok
         WB->(dbSeek(2))
         ok:=WB->(Found()) .AND. WB->VAL==25 .AND. WB->NOTE=="first"
         WB->(dbSeek(3))
         ok:=ok .AND. WB->(Found()) .AND. WB->VAL==30
      ENDIF
#ifndef TEST_NTX
      IF ok
         lDeleted:=Set(_SET_DELETED,.F.)
         WA->(dbGoto(nFirst))
         leto_BeginTransaction()
         WA->NOTE:="changed"
         WA->(dbCommit())
         WB->(OrdSetFocus("UNIQEXPR"))
         ok:=WB->(dbSeek(Upper(cFirst))) .AND. WB->NOTE=="changed"
         IF ok
            WA->(dbGoto(nFirst))
            WA->CNAME:="Changed"
            WA->(dbCommit())
            ok:=RejectedIndex({|| WB->(dbSeek(Upper(cFirst)))})
         ENDIF
         leto_Rollback(.F.)
         WA->(dbGoto(nFirst))
         leto_BeginTransaction()
         WA->NOTE:="changed"
         WA->(dbCommit())
         WB->(OrdSetFocus("UNIQCOND"))
         ok:=ok .AND. WB->(dbSeek(2)) .AND. WB->NOTE=="changed"
         IF ok
            WA->(dbGoto(nFirst))
            WA->ID:=77
            WA->(dbCommit())
            ok:=WB->(dbSeek(77)) .AND. WB->ID==77 .AND. !WB->(dbSeek(2))
         ENDIF
         IF ok
            WB->(dbGoBottom())
            ok:=WB->ID==77
            WB->(dbSkip(-1))
            ok:=ok .AND. WB->ID==3
         ENDIF
         IF ok
            WA->(dbGoto(nFirst))
            WA->VAL:=10
            WA->(dbCommit())
            ok:=!WB->(dbSeek(77))
         ENDIF
         IF ok
            WA->(dbGoto(nFirst))
            WA->VAL:=26
            WA->(dbCommit())
            ok:=WB->(dbSeek(77)) .AND. WB->VAL==26
         ENDIF
         IF ok
            WA->(dbGoto(nFirst))
            WA->ID:=3
            WA->(dbCommit())
            ok:=RejectedIndex({|| WB->(dbSeek(3))})
         ENDIF
         leto_Rollback(.F.)
         IF ok
            WA->(dbGoto(nFirst))
            leto_BeginTransaction()
            WA->ID:=77
            WA->(dbCommit())
            WA->(dbGoto(nSecond))
            WA->ID:=88
            WA->(dbCommit())
            ok:=WB->(dbSeek(77)) .AND. WB->ID==77 .AND. ;
               WB->(dbSeek(88)) .AND. WB->ID==88
            IF ok
               WA->(dbGoto(nSecond))
               WA->ID:=77
               WA->(dbCommit())
               ok:=RejectedIndex({|| WB->(dbSeek(77))})
            ENDIF
            leto_Rollback(.F.)
         ENDIF
         IF ok
            WA->(dbGoto(1))
            leto_BeginTransaction()
            WA->VAL:=25
            WA->(dbCommit())
            ok:=WB->(dbSeek(1)) .AND. WB->ID==1
            WA->(dbGoto(1))
            WA->VAL:=10
            WA->(dbCommit())
            ok:=ok .AND. !WB->(dbSeek(1))
            leto_Rollback(.F.)
         ENDIF
         WA->(dbGoto(nFirst))
         leto_BeginTransaction()
         WA->VAL:=26
         WA->(dbCommit())
         WB->(OrdSetFocus("UNIQUEID"))
         ok:=WB->(dbSeek(2)) .AND. WB->VAL==26
         IF !ok
            OutStd("Unique seek found "+hb_ValToStr(WB->(Found()))+ ;
               " rec "+hb_ntos(WB->(RecNo()))+" value "+hb_ValToStr(WB->VAL)+ ;
               " writer "+hb_ValToStr(WA->VAL)+Chr(10))
         ENDIF
         IF ok
            WA->(dbGoto(nFirst))
            WA->ID:=77
            WA->(dbCommit())
            ok:=WB->(dbSeek(77)) .AND. WB->ID==77 .AND. !WB->(dbSeek(2))
            IF ok
               WB->(dbGoBottom())
               ok:=WB->ID==77
               WB->(dbSkip(-1))
               ok:=ok .AND. WB->ID==3
               WB->(dbSeek(50,.T.))
               ok:=ok .AND. WB->ID==77
            ENDIF
            IF !ok
               OutStd("Unique key move failed"+Chr(10))
            ENDIF
            WA->(dbGoto(nFirst))
            WA->ID:=1
            WA->(dbCommit())
         ENDIF
         IF ok
            ok:=RejectedIndex({|| WB->(dbSeek(2))})
            IF !ok
               OutStd("Unique key collision was not guarded"+Chr(10))
            ENDIF
         ENDIF
         leto_Rollback(.F.)
         Set(_SET_DELETED,lDeleted)
         WB->(OrdSetFocus("ID"))
         IF !ok
            OutStd("Unique field order transaction check failed"+Chr(10))
         ENDIF
      ENDIF
      IF ok
         lDeleted:=Set(_SET_DELETED,.F.)
         WA->(dbGoto(1))
         ok:=WA->(dbOrderInfo(DBOI_KEYADD,,"CUSTOMID",99))
         IF !ok
            OutStd("Cannot add custom key before transaction"+Chr(10))
         ENDIF
         IF ok
            leto_BeginTransaction()
            WA->VAL:=26
            WA->(dbCommit())
            WB->(OrdSetFocus("CUSTOMID"))
            ok:=WB->(dbSeek(99)) .AND. WB->VAL==26
            IF !ok
               OutStd("Custom key navigation failed"+Chr(10))
            ENDIF
            leto_Rollback(.F.)
            WA->(dbGoto(1))
            WA->(dbOrderInfo(DBOI_KEYDELETE,,"CUSTOMID",99))
         ENDIF
         Set(_SET_DELETED,lDeleted)
         WB->(OrdSetFocus("ID"))
      ENDIF
#endif
      IF ok
         dbSelectArea("WA")
         leto_BeginTransaction()
         dbAppend(.F.)
         ok:=!NetErr()
         IF ok
            FieldPut(1,4)
            FieldPut(3,"discard")
            dbCommit()
            ok:=RecNo()==4
         ENDIF
         leto_Rollback(.F.)
         ok:=ok .AND. WA->(RecCount())==3 .AND. !WB->(dbSeek(4))
         IF ok
            dbSelectArea("WA")
            leto_BeginTransaction()
            dbAppend(.F.)
            ok:=!NetErr()
            IF ok
               FieldPut(1,4)
               FieldPut(2,40)
               dbCommit()
               ok:=leto_CommitTransaction(.F.)
            ELSE
               leto_Rollback(.F.)
            ENDIF
            ok:=ok .AND. WB->(dbSeek(4)) .AND. WB->VAL==40
         ENDIF
      ENDIF
   ELSE
      dbSelectArea("WA")
      leto_Rollback(.F.)
   ENDIF
   WB->(dbCloseArea())
   WA->(dbCloseArea())
   IF owned
      leto_FErase(addr+"txappend_test.cdx")
      leto_FErase(addr+"txappend_test.ntx")
      leto_FErase(addr+"txappend_date.ntx")
      leto_FErase(addr+"txappend_flag.ntx")
      leto_FErase(addr+"txappend_name.ntx")
      leto_FErase(addr+"txappend_expr.ntx")
      leto_FErase(addr+"txappend_u.ntx")
      leto_FErase(addr+"txnumexpr.ntx")
      leto_FErase(addr+"txstr.ntx")
      leto_FErase(addr+"txappend_test.fpt")
      leto_FErase(addr+"txappend_test.dbt")
      leto_FErase(addr+"txappend_test.dbf")
   ENDIF
   leto_Disconnect()
   OutStd("Pending appends "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION AppendTestError(e)
   OutStd("Append test error "+e:Description+" "+e:Operation+" at "+ ;
      ProcName(2)+":"+LTrim(Str(ProcLine(2)))+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL

STATIC FUNCTION RejectedIndex(bAction)
   LOCAL old:=ErrorBlock({|e| Break(e)}), caught:=NIL
   BEGIN SEQUENCE
      Eval(bAction)
   RECOVER USING caught
   END SEQUENCE
   ErrorBlock(old)
   RETURN ValType(caught)=="O" .AND. caught:subCode==1000
