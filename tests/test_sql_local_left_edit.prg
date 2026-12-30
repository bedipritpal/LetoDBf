/* Run in an empty disposable directory. All data is synthetic. */
REQUEST DBFCDX

PROCEDURE Main(cFlag)
   LOCAL dir:=hb_DirSepAdd(hb_cwd()), a:=dir+"left.dbf", b:=dir+"right.dbf"
   LOCAL sources:={{"A",a,"DBFCDX_EXCLUSIVE"},{"B",b,"DBFCDX_EXCLUSIVE"}}
   LOCAL q:="SELECT a.QTY, b.PRICE FROM A a LEFT JOIN B b ON a.ID = b.ITEM ORDER BY a.ID FOR UPDATE"
   LOCAL cur,err,old,caught,failed
   ErrorBlock({|e| Fail(e:Description+" "+e:Operation)})
   IF cFlag!="--disposable" .OR. File(a) .OR. File(b)
      ErrorLevel(2)
      RETURN
   ENDIF
   Seed(a,{{"ID","N",6,0},{"QTY","N",8,0}},{{1,10},{2,20}})
   Seed(b,{{"ITEM","N",6,0},{"PRICE","N",8,2}},{{1,12}})
   cur:=leto_SQLCursor(q,"CUR",@err,sources)
   IF cur==NIL
      Fail("Open: "+err)
   ENDIF
   FieldPut(1,11)
   FieldPut(2,13)
   IF !leto_SQLCursorCommit(@err)
      Fail("Commit: "+err)
   ENDIF
   IF FieldGet(1)!=11 .OR. FieldGet(2)!=13
      Fail("Cursor refresh")
   ENDIF
   dbSkip()
   old:=ErrorBlock({|e| Break(e)})
   failed:=.F.
   BEGIN SEQUENCE
      FieldPut(2,99)
   RECOVER USING caught
      failed:=.T.
   END SEQUENCE
   ErrorBlock(old)
   IF !failed
      Fail("Missing outer row accepted")
   ENDIF
   FieldPut(1,21)
   dbUseArea(.T.,"DBFCDX",a,"CHANGE",.T.,.F.)
   dbGoTo(2)
   IF !RLock()
      Fail("Cannot lock change")
   ENDIF
   FieldPut(2,22)
   dbCommit()
   dbCloseArea()
   dbSelectArea("CUR")
   IF leto_SQLCursorCommit(@err)
      Fail("Concurrent change accepted")
   ENDIF
   leto_SQLCursorRollback()
   dbCloseArea()
   dbUseArea(.T.,"DBFCDX",a,"VERIFY",.T.,.T.)
   OrdSetFocus("VAL")
   IF !dbSeek(11) .OR. FieldGet(2)!=11
      Fail("Left update missing")
   ENDIF
   OrdSetFocus(0)
   dbGoTo(2)
   IF FieldGet(2)!=22
      Fail("Conflict overwritten")
   ENDIF
   dbCloseArea()
   dbUseArea(.T.,"DBFCDX",b,"VERIFY",.T.,.T.)
   OrdSetFocus("VAL")
   IF !dbSeek(13) .OR. FieldGet(2)!=13
      Fail("Right update missing")
   ENDIF
   dbCloseArea()
   OutStd("Local LEFT JOIN edit OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Seed(file,structure,rows)
   LOCAL row,i
   dbCreate(file,structure,"DBFCDX")
   dbUseArea(.T.,"DBFCDX",file,"SEED",.F.,.F.)
   FOR EACH row IN rows
      dbAppend()
      FOR i:=1 TO Len(row)
         FieldPut(i,row[i])
      NEXT
   NEXT
   INDEX ON FieldGet(1) TAG ID
   INDEX ON FieldGet(2) TAG VAL
   dbCloseArea()
   RETURN

STATIC PROCEDURE Fail(message)
   FWrite(2,"FAIL "+message+Chr(10))
   OutStd(message+Chr(10))
   ErrorLevel(1)
   QUIT

