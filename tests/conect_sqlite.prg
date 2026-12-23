REQUEST LETO

PROCEDURE Main()
   LOCAL pDb, nCols, nCol, nType

   IF leto_Connect( "//127.0.0.1:2812/" ) < 0
      ? "Erro de conexão:", leto_Connect_Err( .T. )
      RETURN
   ENDIF

   IF ! leto_sqlt_supported()
      ? "SQLite não habilitado."
      leto_Disconnect()
      RETURN
   ENDIF

   pDb := leto_sqlt_create( "inventory" )

   IF Empty( pDb )
      ? "Erro ao abrir ou criar SQLite."
      leto_Disconnect()
      RETURN
   ENDIF

   IF leto_sqlt_exec( pDb, "CREATE TABLE IF NOT EXISTS items (" + ;
                           "id INTEGER PRIMARY KEY, name TEXT, price REAL)" ) != 0
      ? "Erro ao criar a tabela items."
      leto_sqlt_close( pDb )
      leto_Disconnect()
      RETURN
   ENDIF

   IF leto_sqlt_exec( pDb, "INSERT OR IGNORE INTO items (id, name, price) VALUES " + ;
                           "(1, 'Produto teste', 19.90)" ) != 0
      ? "Erro ao inserir o produto de teste."
      leto_sqlt_close( pDb )
      leto_Disconnect()
      RETURN
   ENDIF

   nCols := leto_sqlt_select( pDb, "SELECT * FROM items" )

   IF nCols < 0
      ? "Erro no SELECT."
   ELSE
      DO WHILE ! leto_sqlt_eof( pDb )

         FOR nCol := 1 TO nCols
            nType := leto_sqlt_column_type( pDb, nCol )

            DO CASE
            CASE nType == 1
               ?? leto_sqlt_column_int( pDb, nCol ), "  "
            CASE nType == 2
               ?? leto_sqlt_column_double( pDb, nCol ), "  "
            CASE nType == 3
               ?? leto_sqlt_column_text( pDb, nCol ), "  "
            CASE nType == 5
               ?? "NULL  "
            OTHERWISE
               ?? "[BLOB]  "
            ENDCASE
         NEXT

         ?
         IF leto_sqlt_nextrow( pDb ) < 0
            ? "Erro ao avançar."
            EXIT
         ENDIF
      ENDDO
   ENDIF

   leto_sqlt_close( pDb )
   leto_Disconnect()
   RETURN
