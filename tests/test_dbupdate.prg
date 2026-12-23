/* Run only against a disposable LetoDBf server with Allow_UDF enabled.
 * Set LETO_TEST_ADDR to //127.0.0.1:port/ (port above 20000).
 * The test creates masterreg and slavereg tables in DataPath.
 */
REQUEST LETO
REQUEST DBFCDX
PROCEDURE Main()
   LOCAL cAddr := GetEnv("LETO_TEST_ADDR"), cKey, i, xResult
   IF Left(cAddr,12) != "//127.0.0.1:" .OR. Val(SubStr(cAddr,13)) < 20000
      ErrorLevel(2)
      RETURN
   ENDIF
   IF leto_Connect(cAddr) == -1
      ? "connect failed"
      ErrorLevel(2)
      RETURN
   ENDIF
   rddSetDefault("LETO")
   dbCreate(cAddr+"masterreg", {{"ID","N",8,0},{"VAL","N",8,0}}, "LETO")
   dbCreate(cAddr+"slavereg", {{"ID","N",8,0},{"VAL","N",8,0}}, "LETO")
   USE (cAddr+"slavereg") ALIAS SLV NEW EXCLUSIVE VIA "LETO"
   INDEX ON ID TAG id
   FOR i := 1 TO 3
      dbAppend()
      FIELD->ID := i
      FIELD->VAL := i * 10
   NEXT
   dbCommit()
   USE (cAddr+"masterreg") ALIAS MST NEW EXCLUSIVE VIA "LETO"
   INDEX ON ID TAG id
   FOR i := 1 TO 3
      dbAppend()
      FIELD->ID := i
      FIELD->VAL := 0
   NEXT
   dbCommit()
   cKey := "ID" + Replicate("+0", 256)
   xResult := leto_dbUpdate("SLV", cKey, .F., {"VAL"}, {"VAL"})
   dbGoTop()
   FOR i := 1 TO 3
      IF FIELD->VAL != i * 10
         ? "FAIL", i, FIELD->VAL, xResult
         ErrorLevel(1)
         dbCloseAll()
         leto_DisConnect()
         RETURN
      ENDIF
      dbSkip()
   NEXT
   IF ! xResult
      ? "FAIL: DBUPDATE returned false"
      ErrorLevel(1)
      dbCloseAll()
      leto_DisConnect()
      RETURN
   ENDIF
   ? "DBUPDATE PASS", xResult
   dbCloseAll()
   leto_DisConnect()
   RETURN
