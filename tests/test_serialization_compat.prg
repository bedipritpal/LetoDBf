/* Run against a disposable server with the updated Harbour runtime.
   Pass host:port as the first argument. */
#include "rddleto.ch"
REQUEST LETO

PROCEDURE Main( cAddress )
   LOCAL hValue := { "code" => 42 }
   LOCAL aData, xResult, aFiles, nErrors := 0

   IF Empty( cAddress ) .OR. leto_Connect( "//" + cAddress + "/" ) < 0
      ? "Connection failed"
      ErrorLevel( 1 )
      RETURN
   ENDIF

   hb_HDefault( hValue, 123 )
   aData := { hValue, hValue, { 2, 3 } }
   IF ! leto_VarSet( "serialization_regression", "array", aData, LETO_VCREAT )
      ? "Variable write failed"
      nErrors++
   ELSE
      xResult := leto_VarGet( "serialization_regression", "array" )
      IF ValType( xResult ) != "A" .OR. Len( xResult ) != 3
         ? "Variable read failed"
         nErrors++
      ELSEIF ValType( xResult[ 1 ] ) != "H" .OR. ValType( xResult[ 2 ] ) != "H"
         ? "Hash read failed"
         nErrors++
      ELSE
         xResult[ 1 ][ "code" ] := 7
         IF xResult[ 2 ][ "code" ] != 7 .OR. hb_HDefault( xResult[ 2 ] ) != 123
            ? "Shared hash reference or default mismatch"
            nErrors++
         ENDIF
      ENDIF
   ENDIF

   aFiles := leto_Directory( "*.*" )
   IF ValType( aFiles ) != "A"
      ? "Directory failed"
      nErrors++
   ENDIF
   leto_VarDel( "serialization_regression", "array" )
   leto_Disconnect()
   ? "Serialization errors:", nErrors
   ErrorLevel( iif( nErrors == 0, 0, 1 ) )
   RETURN
