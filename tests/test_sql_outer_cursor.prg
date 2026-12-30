/* Run in an empty disposable directory. */
REQUEST DBFCDX

PROCEDURE Main(cFlag)
   LOCAL cDir:=hb_DirSepAdd(hb_cwd()), cA:=cDir+"outer_a.dbf", cB:=cDir+"outer_b.dbf"
   LOCAL aSources:={{"A",cA,"DBFCDX_EXCLUSIVE"},{"B",cB,"DBFCDX_EXCLUSIVE"}}
   LOCAL cSql, cError, cAlias, nRows, lFailed, bError
   IF cFlag!="--disposable" .OR. File(cA) .OR. File(cB)
      ErrorLevel(2)
      RETURN
   ENDIF
   ErrorBlock({|oError| Fail(oError:Description)})
   Seed(cA,{{"ID","N",6,0},{"QTY","N",8,0}},{{1,10},{2,20}})
   Seed(cB,{{"ITEM","N",6,0},{"PRICE","N",8,2}},{{2,12},{3,30}})
   cSql:="SELECT a.ID AS AID, a.QTY, b.ITEM, b.PRICE FROM A a "
   cAlias:=leto_SQLCursor(cSql+"RIGHT JOIN B b ON a.ID = b.ITEM FOR UPDATE","CUR",@cError,aSources)
   IF cAlias==NIL
      Fail("RIGHT open: "+cError)
   ENDIF
   nRows:=0
   DO WHILE !Eof()
      nRows++
      IF FieldGet(3)==3
         IF FieldGet(1)!=NIL
            Fail("RIGHT missing left")
         ENDIF
         bError:=ErrorBlock({|oError| Break(oError)})
         lFailed:=.F.
         BEGIN SEQUENCE
            FieldPut(2,99)
         RECOVER
            lFailed:=.T.
         END SEQUENCE
         ErrorBlock(bError)
         IF !lFailed
            Fail("Missing left accepted")
         ENDIF
         FieldPut(4,33)
      ENDIF
      dbSkip()
   ENDDO
   IF nRows!=2 .OR. !leto_SQLCursorCommit(@cError)
      Fail("RIGHT commit: "+cError)
   ENDIF
   dbCloseArea()
   cAlias:=leto_SQLCursor(cSql+"FULL JOIN B b ON a.ID = b.ITEM FOR UPDATE","CUR",@cError,aSources)
   IF cAlias==NIL
      Fail("FULL open: "+cError)
   ENDIF
   nRows:=0
   DO WHILE !Eof()
      nRows++
      IF FieldGet(1)==1
         IF FieldGet(3)!=NIL
            Fail("FULL missing right")
         ENDIF
         FieldPut(2,15)
      ENDIF
      dbSkip()
   ENDDO
   IF nRows!=3 .OR. !leto_SQLCursorCommit(@cError)
      Fail("FULL commit: "+cError)
   ENDIF
   dbCloseArea()
   dbUseArea(.T.,"DBFCDX",cA,"CHECK",.T.,.T.)
   IF FieldGet(2)!=15
      Fail("FULL update missing")
   ENDIF
   dbCloseArea()
   dbUseArea(.T.,"DBFCDX",cB,"CHECK",.T.,.T.)
   dbGoTo(2)
   IF FieldGet(2)!=33
      Fail("RIGHT update missing")
   ENDIF
   dbCloseArea()
   OutStd("RIGHT and FULL cursor edits OK"+Chr(10))
   ErrorLevel(0)
   RETURN

STATIC PROCEDURE Seed(cFile,aStructure,aRows)
   LOCAL aRow,nField
   dbCreate(cFile,aStructure,"DBFCDX")
   dbUseArea(.T.,"DBFCDX",cFile,"SEED",.F.,.F.)
   FOR EACH aRow IN aRows
      dbAppend()
      FOR nField:=1 TO Len(aRow)
         FieldPut(nField,aRow[nField])
      NEXT
   NEXT
   INDEX ON FieldGet(1) TAG ID
   dbCloseArea()
   RETURN

STATIC PROCEDURE Fail(cMessage)
   FWrite(2,cMessage+Chr(10))
   ErrorLevel(1)
   QUIT
