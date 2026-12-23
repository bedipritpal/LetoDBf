/* Run only against a disposable local LetoDBf server:
 * test_native_sql_write <port> --disposable
 * Creates and removes sqlwr_items.dbf and its index on that server.
 */
REQUEST LETO
PROCEDURE Main(cPort, cFlag)
   LOCAL addr, n, err, affected, rows, old, ok:=.T., own:=.F.
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. cFlag!="--disposable"
      ErrorLevel(2)
      RETURN
   ENDIF
   addr:="//127.0.0.1:"+cPort+"/"
   IF leto_Connect(addr)<0
      OutStd("Connection failed"+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_File(addr+"sqlwr_items.dbf") .OR. leto_File(addr+"sqlwr_items.cdx")
      OutStd("Refusing to overwrite existing test files"+Chr(10))
      leto_Disconnect()
      ErrorLevel(2)
      RETURN
   ENDIF
   dbCreate(addr+"sqlwr_items.dbf",{{"ID","N",6,0},{"NAME","C",20,0},{"PRICE","N",10,2}},"LETO")
   own:=.T.
   dbUseArea(.T.,"LETO",addr+"sqlwr_items.dbf","WRTEST",.T.,.F.)
   INDEX ON ID TAG ID
   dbGoTop()
   old:=RecNo()
   n:=leto_SQLExec("INSERT INTO sqlwr_items (ID, NAME, PRICE) VALUES (?, ?, ?)",{1,"Ana",12.5},@err,@affected)
   IF n!=1 .OR. affected!=1
      OutStd("INSERT "+err+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("INSERT INTO sqlwr_items (ID, NAME, PRICE) VALUES (2, 'Beto', 9999999.99)",NIL,@err,@affected)
   IF n!=1
      OutStd("INSERT 2 "+err+Chr(10))
      ok:=.F.
   ENDIF
   /* The first row is buffered before the second overflows ID. */
   n:=leto_SQLExec("UPDATE sqlwr_items SET ID=PRICE WHERE ID>0",NIL,@err,@affected)
   rows:=leto_SQLQuery("SELECT ID FROM sqlwr_items ORDER BY ID",NIL,@err)
   IF n!=NIL .OR. affected!=0 .OR. ValType(rows)!="A" .OR. Len(rows)!=2 .OR. ;
      rows[1][1]!=1 .OR. rows[2][1]!=2
      OutStd("Rollback failed"+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("UPDATE sqlwr_items SET PRICE=20 WHERE ID=2",NIL,@err,@affected)
   IF n!=1
      OutStd("Restore price "+err+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("UPDATE sqlwr_items SET PRICE=? WHERE ID=?", {15,1},@err,@affected)
   IF n!=1
      OutStd("UPDATE "+err+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT ID, PRICE FROM sqlwr_items ORDER BY ID",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=2
      OutStd("SELECT "+err+Chr(10))
      ok:=.F.
   ELSEIF rows[1][2]!=15 .OR. rows[2][2]!=20
      OutStd("Wrong prices"+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("DELETE FROM sqlwr_items WHERE ID=?", {2},@err,@affected)
   IF n!=1
      OutStd("DELETE "+err+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("UPDATE sqlwr_items SET PRICE=? WHERE ID=?", {"bad",1},@err,@affected)
   IF n!=NIL .OR. Empty(err) .OR. affected!=0
      OutStd("Invalid type was not rejected"+Chr(10))
      ok:=.F.
   ENDIF
   dbSelectArea(1000)
   leto_BeginTransaction()
   IF ! leto_CommitTransaction(.F.) .OR. leto_ConnectionInTransaction()
      OutStd("Empty transaction commit failed"+Chr(10))
      ok:=.F.
   ENDIF
   leto_BeginTransaction()
   leto_Rollback(.F.)
   IF leto_ConnectionInTransaction()
      OutStd("Empty transaction rollback failed"+Chr(10))
      ok:=.F.
   ENDIF
   /* Start from an unused area, without opening a DBF explicitly. */
   dbSelectArea(1000)
   leto_BeginTransaction()
   IF ! leto_ConnectionInTransaction()
      OutStd("Begin without selected LETO area failed"+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("UPDATE sqlwr_items SET PRICE=33 WHERE ID=1",NIL,@err,@affected)
   IF n!=1
      OutStd("Joined update "+err+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT PRICE FROM sqlwr_items WHERE ID=1",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      OutStd("Joined query "+err+Chr(10))
      ok:=.F.
   ELSEIF rows[1][1]!=33
      OutStd("Joined query did not see update "+hb_ValToStr(rows[1][1])+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("INSERT INTO sqlwr_items (ID, NAME, PRICE) VALUES (3, 'Cris', 7)",NIL,@err,@affected)
   IF n!=1
      OutStd("Joined insert "+err+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("INSERT INTO sqlwr_items (ID, NAME, PRICE) VALUES (4, 'Dora', 8)",NIL,@err,@affected)
   IF n!=1
      OutStd("Second joined insert "+err+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT ID FROM sqlwr_items WHERE ID=3",NIL,@err)
   IF rows!=NIL .OR. Empty(err)
      OutStd("Pending append was not protected"+Chr(10))
      ok:=.F.
   ENDIF
   IF ! leto_CommitTransaction(.F.)
      OutStd("Joined commit failed"+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT PRICE FROM sqlwr_items WHERE ID=1",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      ok:=.F.
   ELSEIF rows[1][1]!=33
      OutStd("Commit not persisted"+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("INSERT INTO sqlwr_items (ID, NAME, PRICE) VALUES (2, 'Beto', 9999999.99)",NIL,@err,@affected)
   IF n!=1
      OutStd("Insert for rollback test "+err+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT ID FROM sqlwr_items WHERE ID=3",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      OutStd("Committed insert missing"+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT NAME, PRICE FROM sqlwr_items WHERE ID=4",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      OutStd("Second committed insert missing"+Chr(10))
      ok:=.F.
   ELSEIF RTrim(rows[1][1])!="Dora" .OR. rows[1][2]!=8
      OutStd("Second committed insert incorrect"+Chr(10))
      ok:=.F.
   ENDIF
   dbSelectArea(1000)
   leto_BeginTransaction()
   n:=leto_SQLExec("UPDATE sqlwr_items SET PRICE=44 WHERE ID=1",NIL,@err,@affected)
   IF n!=1
      OutStd("Second joined update "+err+Chr(10))
      ok:=.F.
   ENDIF
   n:=leto_SQLExec("UPDATE sqlwr_items SET ID=PRICE WHERE ID>0",NIL,@err,@affected)
   IF n!=NIL .OR. affected!=0
      OutStd("Partial failure was not reported"+Chr(10))
      ok:=.F.
   ENDIF
   IF leto_CommitTransaction(.F.) .OR. ! leto_ConnectionInTransaction()
      OutStd("Rollback-only transaction was not protected"+Chr(10))
      ok:=.F.
   ENDIF
   leto_Rollback(.F.)
   rows:=leto_SQLQuery("SELECT PRICE FROM sqlwr_items WHERE ID=1",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      ok:=.F.
   ELSEIF rows[1][1]!=33
      OutStd("Joined rollback failed"+Chr(10))
      ok:=.F.
   ENDIF
   WRTEST->(leto_BeginTransaction())
   n:=leto_SQLExec("DELETE FROM sqlwr_items WHERE ID=3",NIL,@err,@affected)
   IF n!=1
      OutStd("Joined delete "+err+Chr(10))
      ok:=.F.
   ENDIF
   rows:=leto_SQLQuery("SELECT ID FROM sqlwr_items WHERE ID=3",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=0
      OutStd("Joined delete not visible "+err+Chr(10))
      ok:=.F.
   ENDIF
   leto_Rollback(.F.)
   rows:=leto_SQLQuery("SELECT ID FROM sqlwr_items WHERE ID=3",NIL,@err)
   IF ValType(rows)!="A" .OR. Len(rows)!=1
      OutStd("Delete rollback failed "+err+Chr(10))
      ok:=.F.
   ENDIF
   IF WRTEST->(RecNo())!=old
      OutStd("Original record pointer changed"+Chr(10))
      ok:=.F.
   ENDIF
   WRTEST->(dbCloseArea())
   IF own
      leto_FErase(addr+"sqlwr_items.cdx")
      leto_FErase(addr+"sqlwr_items.dbf")
   ENDIF
   leto_Disconnect()
   OutStd("SQL write test "+iif(ok,"OK","FAIL")+Chr(10))
   ErrorLevel(iif(ok,0,1))
   RETURN
