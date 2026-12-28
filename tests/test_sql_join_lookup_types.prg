/* Run in an empty temporary directory. */
REQUEST DBFCDX

PROCEDURE Main()
   LOCAL files:={"typed_a.dbf","typed_b.dbf"}, src, field, rows, err, stats
   LOCAL i, d:=Date(), failures:=0, q
   ErrorBlock({|e| TypedError(e)})
   FOR EACH q IN files
      IF File(q)
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate(q,{{"TXT","C",8,0},{"DAY","D",8,0},{"FLAG","L",1,0},{"ID","N",6,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX",q,"SEED",.T.,.F.)
      FOR i:=1 TO 3
         dbAppend()
         FieldPut(1,IIF(i==3,"B","A"))
         FieldPut(2,d+IIF(i==3,1,0))
         FieldPut(3,i!=3)
         FieldPut(4,i)
      NEXT
      dbCloseArea()
   NEXT
   src:={{"A",files[1],"DBFCDX"},{"B",files[2],"DBFCDX"}}
   FOR EACH field IN {"TXT","DAY","FLAG","ID"}
      q:="SELECT a.ID, b.ID AS BID FROM A a JOIN B b ON a."+field+" = b."+field+" ORDER BY a.ID, b.ID"
      rows:=leto_SQLQuery(q,src,@err,@stats)
      IF ValType(rows)!="A"
         OutStd(field+": "+err+Chr(10))
         failures++
      ELSEIF Len(rows)!=IIF(field=="ID",3,5)
         OutStd(field+": wrong row count"+Chr(10))
         failures++
      ELSE
         FOR i:=1 TO Len(rows)
            IF field=="ID" .AND. rows[i][1]!=rows[i][2]
               failures++
            ENDIF
         NEXT
      ENDIF
   NEXT
   FOR EACH q IN files
      FErase(q)
   NEXT
   OutStd("Typed lookup failures: "+hb_ntos(failures)+Chr(10))
   ErrorLevel(IIF(failures==0,0,1))
   RETURN

STATIC FUNCTION TypedError(e)
   OutErr("Runtime: "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
