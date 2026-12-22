/*
 * LETOF_CLIENTKIT() / LETOF_SERVERKIT(): do client library and server match?
 * usage: test_kit [ <cServer:port> ]
 */

REQUEST LETO

PROCEDURE Main( cAddress )

   hb_default( @cAddress, "127.0.0.1:2812" )
   cAddress := "//" + StrTran( cAddress, "/", "" ) + "/"

   ? "Client kit:", LETOF_CLIENTKIT()
   ? "Server kit, not connected:", "[" + LETOF_SERVERKIT() + "]"

   IF leto_Connect( cAddress ) < 0
      ? "No connection to", cAddress, "error", leto_Connect_Err()
      ErrorLevel( 1 )
      RETURN
   ENDIF

   ? "Server:", leto_GetServerVersion(), "at", cAddress
   IF Empty( LETOF_SERVERKIT() )
      ? "Server kit: unknown, the server is older than LETOF_SERVERKIT()"
   ELSE
      ? "Server kit:", LETOF_SERVERKIT()
      ? iif( LETOF_CLIENTKIT() == LETOF_SERVERKIT(), "Same kit", "DIFFERENT KITS" )
   ENDIF
   leto_Disconnect()
   ? "Server kit, disconnected:", "[" + LETOF_SERVERKIT() + "]"
   ?

   RETURN
