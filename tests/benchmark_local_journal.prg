/* Synthetic, disposable benchmark. The executable must be in a new directory. */
REQUEST DBFCDX
PROCEDURE Main( cMode, cValue )
   LOCAL file:=hb_DirBase()+"bench_items.dbf", i, err, affected, result, started
   IF cMode=="seed" .OR. cMode=="mass-seed"
      IF File(file)
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(file,{{"ID","N",10,0},{"QTY","N",10,0},{"PAD","C",512,0},{"NOTE","M",10,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX",file,"SEED",.F.,.F.)
      FOR i:=1 TO IIF(cMode=="mass-seed",12000,180000)
         dbAppend()
         FieldPut(1,i)
         FieldPut(2,1)
         FieldPut(3,Replicate("x",512))
      NEXT
      INDEX ON ID TAG ID
      dbCloseArea()
      OutStd("SEED OK"+Chr(10))
   ELSEIF cMode=="update" .OR. cMode=="mass-update"
      started:=hb_MilliSeconds()
      result:=leto_SQLExec("UPDATE ITEMS SET QTY = "+cValue+ ;
                           IIF(cMode=="mass-update"," WHERE ID <= 6000"," WHERE ID = 1"),NIL,@err,@affected, ;
                           {"ITEMS",file,"DBFCDX_EXCLUSIVE"})
      IF result!=IIF(cMode=="mass-update",6000,1) .OR. affected!=result
         OutStd("FAIL "+err+Chr(10))
         ErrorLevel(1)
         RETURN
      ENDIF
      OutStd("SQL_MS "+hb_ntos(hb_MilliSeconds()-started)+Chr(10))
      dbUseArea(.T.,"DBFCDX",file,"VERIFY",.F.,.T.)
      OrdSetFocus("ID")
      IF !dbSeek(1) .OR. FieldGet(2)!=Val(cValue)
         ErrorLevel(1)
         RETURN
      ENDIF
      IF cMode=="mass-update"
         dbGoTop()
         i:=0
         DO WHILE !Eof()
            i++
            IF FieldGet(1)!=i .OR. FieldGet(2)!=IIF(i<=6000,Val(cValue),1)
               ErrorLevel(1)
               RETURN
            ENDIF
            dbSkip()
         ENDDO
         IF i!=12000
            ErrorLevel(1)
            RETURN
         ENDIF
      ENDIF
      dbCloseArea()
   ELSE
      ErrorLevel(2)
   ENDIF
   RETURN
