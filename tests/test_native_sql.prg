/* Run in an empty temporary directory. Creates clientes.dbf and pedidos.dbf. */
REQUEST DBFCDX

PROCEDURE Main()
   LOCAL a, cError, aStats, nOld, nFail:=0
   IF File("clientes.dbf") .OR. File("pedidos.dbf") .OR. File("pedidos.cdx")
      OutStd("Run this test in an empty temporary directory."+Chr(10))
      ErrorLevel(2)
      RETURN
   ENDIF
   RddSetDefault("DBFCDX")
   dbCreate("clientes",{{"CODIGO","N",6,0},{"NOME","C",20,0}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX","clientes","CLI")
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,"Ana")
   dbAppend()
   FieldPut(1,2)
   FieldPut(2,"Beto")
   dbCloseArea()
   dbCreate("pedidos",{{"CLIENTE","N",6,0},{"VALOR","N",10,2}},"DBFCDX")
   dbUseArea(.T.,"DBFCDX","pedidos","PED")
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,150)
   dbAppend()
   FieldPut(1,1)
   FieldPut(2,250)
   dbAppend()
   FieldPut(1,2)
   FieldPut(2,80)
   INDEX ON CLIENTE TAG CLIENTE
   dbCloseArea()

   nOld:=Select()
   a:=leto_SQLQuery("SELECT c.nome, p.valor FROM clientes c " + ;
      "INNER JOIN pedidos p ON c.codigo = p.cliente " + ;
      "WHERE p.valor > 100 ORDER BY p.valor DESC",NIL,@cError,@aStats)
   IF ValType(a)!="A"
      OutStd("Query error: "+cError+Chr(10))
      nFail++
   ELSEIF Len(a)!=2
      OutStd("Unexpected row count"+Chr(10))
      nFail++
   ELSEIF RTrim(a[1][1])!="Ana" .OR. a[1][2]!=250 .OR. a[2][2]!=150
      OutStd("Unexpected rows"+Chr(10))
      nFail++
   ENDIF
   IF ValType(aStats)!="A" .OR. aStats[1]<1
      OutStd("CDX seek was not used"+Chr(10))
      nFail++
   ENDIF
   IF Select()!=nOld
      OutStd("Work area not restored"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("SELECT nome FROM clientes WHERE codigo = 2",NIL,@cError)
   IF ValType(a)!="A"
      OutStd("Filter error: "+cError+Chr(10))
      nFail++
   ELSEIF Len(a)!=1 .OR. RTrim(a[1][1])!="Beto"
      OutStd("Filter result wrong"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("SELECT x.codigo, y.nome FROM clientes x JOIN clientes y ON x.codigo = y.codigo",NIL,@cError)
   IF ValType(a)!="A"
      OutStd("Self join error: "+cError+Chr(10))
      nFail++
   ELSEIF Len(a)!=2
      OutStd("Self join count wrong"+Chr(10))
      nFail++
   ENDIF
   dbUseArea(.T.,"DBFCDX","pedidos","PED")
   OrdDestroy("CLIENTE")
   INDEX ON CLIENTE TAG SOALTOS FOR VALOR > 100
   dbCloseArea()
   a:=leto_SQLQuery("SELECT c.codigo, p.valor FROM clientes c JOIN pedidos p ON c.codigo=p.cliente",NIL,@cError,@aStats)
   IF ValType(a)!="A"
      OutStd("Conditional index error: "+cError+Chr(10))
      nFail++
   ELSEIF Len(a)!=3
      OutStd("Conditional index hid records"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("SELECT nome FROM clientes",{{"clientes","clientes.dbf"}},@cError)
   IF ValType(a)!="A" .OR. Len(a)!=2
      OutStd("Source mapping failed"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("SELECT nome FROM clientes","./",@cError)
   IF ValType(a)!="A" .OR. Len(a)!=2
      OutStd("Directory prefix failed"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("DELETE FROM clientes",NIL,@cError)
   IF a!=NIL .OR. Empty(cError)
      OutStd("Invalid SQL accepted"+Chr(10))
      nFail++
   ENDIF
   a:=leto_SQLQuery("SELECT nome FROM ausente",{{"ausente","missing_table.dbf"}},@cError)
   IF a!=NIL .OR. Empty(cError) .OR. Select()!=nOld
      OutStd("Missing table cleanup failed"+Chr(10))
      nFail++
   ENDIF
   OutStd("Native SQL failures: "+hb_ntos(nFail)+Chr(10))
   ErrorLevel(iif(nFail==0,0,1))
   RETURN
