/* Disposable DBFCDX lock interoperability probe.
 * Run only through run_external_lock_compat.py.
 */
#include "dbinfo.ch"
REQUEST DBFCDX
REQUEST LETO

STATIC FUNCTION WaitRelease(cDir)
   LOCAL n
   FOR n:=1 TO 600
      IF File(cDir+hb_ps()+"release")
         RETURN .T.
      ENDIF
      hb_idleSleep(.05)
   NEXT
   RETURN .F.

PROCEDURE Main(cPort,cDir,cSide,cAction,cScheme)
   LOCAL path, scheme:=Val(cScheme), ok:=.T., same, other, whole, cResult
   IF Val(cPort)<20000 .OR. Val(cPort)>65534 .OR. Empty(cDir)
      ErrorLevel(2)
      RETURN
   ENDIF
   ErrorBlock({|e| LockProbeError(e)})
   rddInfo(RDDI_LOCKSCHEME,scheme,"DBFCDX")
   IF cSide=="remote"
      IF leto_Connect("//127.0.0.1:"+cPort+"/")<0
         ErrorLevel(2)
         RETURN
      ENDIF
      path:="//127.0.0.1:"+cPort+"/lockprobe.dbf"
   ELSE
      path:=cDir+hb_ps()+"lockprobe.dbf"
   ENDIF
   IF cAction=="seed"
      dbCreate(path,{{"ID","N",6,0}},"DBFCDX")
      dbUseArea(.T.,"DBFCDX",path,"P",.T.,.F.)
      INDEX ON ID TAG ID
      dbAppend(.F.)
      FieldPut(1,1)
      dbAppend(.F.)
      FieldPut(1,2)
      dbCommit()
   ELSE
      dbUseArea(.T.,iif(cSide=="remote","LETO","DBFCDX"),path,"P",.T.,.F.)
      cResult:="scheme="+LTrim(Str(dbInfo(DBI_LOCKSCHEME)))
      IF cAction=="hold-record"
         dbGoTo(1)
         ok:=RLock()
      ELSEIF cAction=="hold-file"
         ok:=FLock()
      ELSE
         dbGoTo(1)
         same:=RLock()
         dbUnlock()
         dbGoTo(2)
         other:=RLock()
         dbUnlock()
         whole:=FLock()
         dbUnlock()
         cResult+=" same="+iif(same,"1","0")+" other="+iif(other,"1","0")+" file="+iif(whole,"1","0")
         MemoWrit(cDir+hb_ps()+"result",cResult)
      ENDIF
      IF Left(cAction,4)=="hold"
         IF ok
            MemoWrit(cDir+hb_ps()+"ready",cResult)
            ok:=WaitRelease(cDir)
         ENDIF
         dbUnlock()
      ENDIF
   ENDIF
   dbCloseArea()
   IF cSide=="remote"
      leto_Disconnect()
   ENDIF
   ErrorLevel(iif(ok,0,1))
   RETURN

STATIC FUNCTION LockProbeError(e)
   OutStd("Lock probe error "+e:Description+" "+e:Operation+Chr(10))
   ErrorLevel(3)
   QUIT
   RETURN NIL
