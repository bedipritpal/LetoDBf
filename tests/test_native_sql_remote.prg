/* Read-only test. Pass the port of a disposable LetoDBf server exposing
   clientes.dbf and pedidos.dbf created by test_native_sql.prg. */
REQUEST LETO
PROCEDURE Main(p)
   LOCAL addr:="//127.0.0.1:"+p+"/", a, err, stats
   IF Val(p)<20000 .OR. leto_Connect(addr)<0
      ErrorLevel(2)
      RETURN
   ENDIF
   a:=leto_SQLQuery("SELECT c.nome, p.valor FROM clientes c INNER JOIN pedidos p ON c.codigo=p.cliente WHERE p.valor>100 ORDER BY p.valor DESC", ;
      NIL,@err,@stats)
   IF ValType(a)!="A"
      OutStd("ERROR "+err+Chr(10))
      ErrorLevel(1)
   ELSEIF Len(a)!=2 .OR. a[1][2]!=250 .OR. a[2][2]!=150
      OutStd("WRONG RESULT"+Chr(10))
      ErrorLevel(1)
   ELSE
      OutStd("REMOTE OK seeks="+hb_ntos(stats[1])+" scans="+hb_ntos(stats[2])+Chr(10))
      ErrorLevel(0)
   ENDIF
   a:=leto_SQLQuery("SELECT nome FROM clientes")
   IF ValType(a)!="A" .OR. Len(a)!=2
      OutStd("Current connection lookup failed"+Chr(10))
      ErrorLevel(1)
   ENDIF
   leto_Disconnect()
   RETURN
