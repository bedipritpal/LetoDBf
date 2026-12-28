/* Run only in a disposable directory. Roles are coordinated by the Python runner. */
#include "fileio.ch"
REQUEST DBFCDX

PROCEDURE Main(cRole,cKind,cMode)
   LOCAL h, lLocked, deadline
   IF Empty(cRole) .OR. !(cKind=="record" .OR. cKind=="file")
      ErrorLevel(2)
      RETURN
   ENDIF
   DO CASE
   CASE cRole=="seed"
      IF File("probe.dbf")
         ErrorLevel(2)
         RETURN
      ENDIF
      dbCreate("probe.dbf",{{"ID","N",6,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX","probe.dbf","T",.T.,.F.)
      dbAppend()
      FieldPut(1,1)
      dbCloseArea()
   CASE cRole=="hold"
      dbUseArea(.T.,"DBFCDX","probe.dbf","T",.T.,.F.)
      dbGoTop()
      lLocked:=IIF(cKind=="record",dbRLock(1),FLock())
      IF !lLocked
         ErrorLevel(2)
         RETURN
      ENDIF
      hb_MemoWrit("ready","1")
      deadline:=Seconds()+20
      DO WHILE !File("close-request")
         IF Seconds()>deadline
            ErrorLevel(2)
            RETURN
         ENDIF
         hb_idleSleep(.02)
      ENDDO
      IF cMode!="external"
         h:=FOpen("probe.dbf",FO_READ+FO_SHARED)
         IF h<0
            ErrorLevel(2)
            RETURN
         ENDIF
         FClose(h)
      ENDIF
      hb_MemoWrit("closed","1")
      deadline:=Seconds()+20
      DO WHILE !File("release")
         IF Seconds()>deadline
            ErrorLevel(2)
            RETURN
         ENDIF
         hb_idleSleep(.02)
      ENDDO
      dbUnlock()
      dbCloseArea()
   CASE cRole=="probe"
      dbUseArea(.T.,"DBFCDX","probe.dbf","T",.T.,.F.)
      dbGoTop()
      lLocked:=IIF(cKind=="record",dbRLock(1),FLock())
      IF lLocked
         dbUnlock()
      ENDIF
      dbCloseArea()
      OutStd(IIF(lLocked,"ACQUIRED","BLOCKED")+Chr(10))
      ErrorLevel(IIF(lLocked,0,1))
      RETURN
   OTHERWISE
      ErrorLevel(2)
      RETURN
   ENDCASE
   ErrorLevel(0)
   RETURN
