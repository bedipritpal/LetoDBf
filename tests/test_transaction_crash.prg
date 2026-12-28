/* Disposable server only. Usage: <port> <seed|write|verify> --disposable */
REQUEST LETO
PROCEDURE Main(cPort,cMode,cFlag)
   LOCAL addr, ok:=.T., n, old, expected, absent, cExpectedMemo
   ErrorBlock({|e| CrashTestError(e)})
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
   DO CASE
   CASE cMode=="seed"
      IF leto_File(addr+"txcrash_test.dbf")
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(addr+"txcrash_test.dbf",{{"ID","N",6,0},{"VAL","N",8,0},{"NOTE","M",10,0}},"LETO")
      dbUseArea(.T.,"LETO",addr+"txcrash_test.dbf","CRASH",.T.,.F.)
#ifdef TEST_NTX
      INDEX ON VAL TO (addr+"txcrash_test.ntx")
#else
      INDEX ON VAL TAG VAL
#endif
      FOR n:=1 TO 2
         dbAppend(.F.)
         FieldPut(1,n)
         FieldPut(2,10)
         FieldPut(3,"original")
         dbCommit()
      NEXT
      dbCloseArea()
      dbCreate(addr+"txcrash_other.dbf",{{"ID","N",6,0},{"VAL","N",8,0},{"NOTE","M",10,0}},"LETO")
      dbUseArea(.T.,"LETO",addr+"txcrash_other.dbf","OTHER",.T.,.F.)
#ifdef TEST_NTX
      INDEX ON VAL TO (addr+"txcrash_other.ntx")
#else
      INDEX ON VAL TAG VAL
#endif
      dbAppend(.F.)
      FieldPut(1,1)
      FieldPut(2,10)
      FieldPut(3,"original")
      dbCommit()
   CASE cMode=="write" .OR. cMode=="commit"
      dbUseArea(.T.,"LETO",addr+"txcrash_test.dbf","CRASH",.T.,.F.)
      dbUseArea(.T.,"LETO",addr+"txcrash_other.dbf","OTHER",.T.,.F.)
#ifdef TEST_NTX
      SET INDEX TO (addr+"txcrash_other.ntx")
      dbSelectArea("CRASH")
      SET INDEX TO (addr+"txcrash_test.ntx")
#endif
      dbSelectArea("CRASH")
      leto_BeginTransaction()
      FOR n:=1 TO 2
         dbGoTo(n)
         IF !RLock()
            ErrorLevel(2)
            RETURN
         ENDIF
         FieldPut(2,20)
         FieldPut(3,"changed")
         dbCommit()
      NEXT
      dbSelectArea("OTHER")
      dbGoTo(1)
      IF !RLock()
         ErrorLevel(2)
         RETURN
      ENDIF
      FieldPut(2,20)
      FieldPut(3,"changed")
      dbCommit()
      dbSelectArea("CRASH")
      IF cMode=="commit"
         ok:=leto_CommitTransaction(.F.)
      ELSE
         old:=ErrorBlock({|e| Break(e)})
         BEGIN SEQUENCE
            leto_CommitTransaction(.F.)
         RECOVER
         END SEQUENCE
         ErrorBlock(old)
      ENDIF
   CASE cMode=="verify" .OR. cMode=="verify-commit"
      expected:=iif(cMode=="verify",10,20)
      absent:=iif(cMode=="verify",20,10)
      cExpectedMemo:=iif(cMode=="verify","original","changed")
      dbUseArea(.T.,"LETO",addr+"txcrash_test.dbf","CRASH",.T.,.T.)
#ifdef TEST_NTX
      SET INDEX TO (addr+"txcrash_test.ntx")
      OrdSetFocus(1)
#else
      OrdSetFocus("VAL")
#endif
      IF ! dbSeek(expected)
         ok:=.F.
      ENDIF
      IF dbSeek(absent)
         ok:=.F.
      ENDIF
      FOR n:=1 TO 2
         dbGoTo(n)
         IF FieldGet(2)!=expected .OR. FieldGet(3)!=cExpectedMemo
            OutStd("Uncommitted value at record "+LTrim(Str(n))+Chr(10))
            ok:=.F.
         ENDIF
      NEXT
      dbCloseArea()
      dbUseArea(.T.,"LETO",addr+"txcrash_other.dbf","OTHER",.T.,.T.)
#ifdef TEST_NTX
      SET INDEX TO (addr+"txcrash_other.ntx")
      OrdSetFocus(1)
#else
      OrdSetFocus("VAL")
#endif
      IF !dbSeek(expected) .OR. dbSeek(absent)
         ok:=.F.
      ENDIF
      dbGoTo(1)
      IF FieldGet(2)!=expected .OR. FieldGet(3)!=cExpectedMemo
         ok:=.F.
      ENDIF
   OTHERWISE
      ok:=.F.
   ENDCASE
   dbCloseAll()
   leto_Disconnect()
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION CrashTestError(e)
   OutStd("Error "+e:Description+" "+e:Operation+" at "+ProcName(2)+":"+LTrim(Str(ProcLine(2)))+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
