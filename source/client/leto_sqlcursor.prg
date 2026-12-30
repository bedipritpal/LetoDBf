/*
 * Editable, single-table SQL cursor for Harbour.
 * The source area is owned by the cursor. Navigation uses the ordered
 * snapshot of source record numbers; writes are validated under a lock.
 */
#include "hbusrrdd.ch"
#include "rddsys.ch"
#include "error.ch"
#include "rddleto.ch"

#define LC_SOURCE 1
#define LC_ALIAS  2
#define LC_MAP    3
#define LC_FIELDS 4
#define LC_ROWS   5
#define LC_POS    6
#define LC_BOF    7
#define LC_LOCKS  8
#define LC_JOIN   9

THREAD STATIC t_aLetoCursorOpening

/* Returns the opened alias, or NIL and an error message. */
FUNCTION leto_SQLCursor( cSql, cAlias, cError, aSources )
   LOCAL aPlan, aPrevious := t_aLetoCursorOpening, nOld := Select()
   LOCAL bError := ErrorBlock( {|e| Break(e)} ), xError, lOpened := .F.
   cError := ""
   IF ValType(cAlias)!="C" .OR. Empty(cAlias) .OR. Select(cAlias)!=0
      cError := "A free cursor alias is required"
      ErrorBlock(bError)
      RETURN NIL
   ENDIF
   BEGIN SEQUENCE
      aPlan := leto_SQLCursorPlan(cSql,aSources,@cError)
      IF aPlan==NIL
         Break(cError)
      ENDIF
      IF Len(aPlan)<LC_LOCKS
         ASize(aPlan,LC_LOCKS)
      ENDIF
      aPlan[LC_POS] := 1
      aPlan[LC_BOF] := Len(aPlan[LC_ROWS])==0
      aPlan[LC_LOCKS] := {=>}
      t_aLetoCursorOpening := aPlan
      dbUseArea(.T.,"LETOSQLCUR","LETOSQLCUR",cAlias,.T.,.F.)
      lOpened := Select(cAlias)>0
      IF !lOpened
         Break("Cannot open SQL cursor")
      ENDIF
   RECOVER USING xError
      IF ValType(xError)=="C"
         cError := xError
      ELSEIF ValType(xError)=="O"
         cError := xError:Description
      ELSE
         cError := "Cannot open SQL cursor"
      ENDIF
   END SEQUENCE
   t_aLetoCursorOpening := aPrevious
   IF !lOpened
      IF ValType(aPlan)=="A" .AND. Select(aPlan[LC_ALIAS])==aPlan[LC_SOURCE]
         LCCloseSources(aPlan)
      ENDIF
      dbSelectArea(nOld)
   ENDIF
   ErrorBlock(bError)
   RETURN IIF(lOpened,cAlias,NIL)

FUNCTION LETOSQLCUR_GETFUNCTABLE( pCount, pTable, pSuper, nId, pSuperId )
   LOCAL aMethods[UR_METHODCOUNT]
   aMethods[UR_NEW]      := @LCNew()
   aMethods[UR_OPEN]     := @LCOpen()
   aMethods[UR_CLOSE]    := @LCClose()
   aMethods[UR_GOTO]     := @LCGoTo()
   aMethods[UR_GOTOP]    := @LCGoTop()
   aMethods[UR_GOBOTTOM] := @LCGoBottom()
   aMethods[UR_SKIP]     := @LCSkip()
   aMethods[UR_BOF]      := @LCBof()
   aMethods[UR_EOF]      := @LCEof()
   aMethods[UR_RECNO]    := @LCRecNo()
   aMethods[UR_RECID]    := @LCRecNo()
   aMethods[UR_RECCOUNT] := @LCCount()
   aMethods[UR_GETVALUE] := @LCGet()
   aMethods[UR_PUTVALUE] := @LCPut()
   aMethods[UR_LOCK]     := @LCLock()
   aMethods[UR_UNLOCK]   := @LCUnlock()
   aMethods[UR_DELETED]  := @LCDeleted()
   aMethods[UR_FLUSH]    := @LCFlush()
   aMethods[UR_GOCOLD]   := @LCFlush()
   aMethods[UR_GOHOT]    := @LCFlush()
   aMethods[UR_APPEND]   := @LCUnsupported()
   aMethods[UR_DELETE]   := @LCUnsupported()
   aMethods[UR_RECALL]   := @LCUnsupported()
   aMethods[UR_PACK]     := @LCUnsupported()
   aMethods[UR_ZAP]      := @LCUnsupported()
   RETURN USRRDD_GETFUNCTABLE(pCount,pTable,pSuper,nId,NIL,aMethods,pSuperId)

INIT PROCEDURE LETOSQLCUR_INIT()
   rddRegister("LETOSQLCUR",RDT_FULL)
   RETURN

STATIC FUNCTION LCNew(nWA)
   USRRDD_AREADATA(nWA,NIL)
   RETURN HB_SUCCESS

STATIC FUNCTION LCOpen(nWA,aInfo)
   LOCAL aPlan := t_aLetoCursorOpening, aField, aDef, nType
   IF ValType(aPlan)!="A" .OR. aInfo[UR_OI_NAME]!="LETOSQLCUR"
      RETURN HB_FAILURE
   ENDIF
   USRRDD_AREADATA(nWA,aPlan)
   IF UR_SUPER_SETFIELDEXTENT(nWA,Len(aPlan[LC_FIELDS]))!=HB_SUCCESS
      RETURN HB_FAILURE
   ENDIF
   FOR EACH aDef IN aPlan[LC_FIELDS]
      DO CASE
      CASE aDef[2]=="C"
         nType:=HB_FT_STRING
      CASE aDef[2]=="N"
         nType:=HB_FT_LONG
      CASE aDef[2]=="F"
         nType:=HB_FT_FLOAT
      CASE aDef[2]=="D"
         nType:=HB_FT_DATE
      CASE aDef[2]=="L"
         nType:=HB_FT_LOGICAL
      CASE aDef[2]=="M"
         nType:=HB_FT_MEMO
      CASE aDef[2]=="I"
         nType:=HB_FT_INTEGER
      CASE aDef[2]=="B"
         nType:=HB_FT_DOUBLE
      CASE aDef[2]=="Y"
         nType:=HB_FT_CURRENCY
      CASE aDef[2]=="T"
         nType:=HB_FT_TIMESTAMP
      OTHERWISE
         RETURN HB_FAILURE
      ENDCASE
      aField:={aDef[1],nType,0,aDef[3],aDef[4]}
      IF UR_SUPER_ADDFIELD(nWA,aField)!=HB_SUCCESS
         RETURN HB_FAILURE
      ENDIF
   NEXT
   RETURN UR_SUPER_OPEN(nWA,aInfo)

STATIC FUNCTION LCSourceOK(aPlan)
   RETURN ValType(aPlan)=="A" .AND. Select(aPlan[LC_ALIAS])==aPlan[LC_SOURCE]

STATIC FUNCTION LCClose(nWA)
   LOCAL aPlan := USRRDD_AREADATA(nWA)
   LCCloseSources(aPlan)
   dbSelectArea(nWA)
   USRRDD_AREADATA(nWA,NIL)
   RETURN UR_SUPER_CLOSE(nWA)

STATIC FUNCTION LCIsJoin(a)
   RETURN Len(a)>=LC_JOIN .AND. ValType(a[LC_JOIN])=="A"

STATIC FUNCTION LCCloseSources(a)
   LOCAL i, source
   IF LCIsJoin(a)
      IF Len(a[LC_JOIN])>=6
         RETURN NIL
      ENDIF
      /* The outer transaction owns retained work areas. */
      IF a[LC_JOIN][4]
         RETURN NIL
      ENDIF
      FOR i:=Len(a[LC_JOIN][1]) TO 1 STEP -1
         source:=a[LC_JOIN][1][i]
         IF Select(source[2])==source[1]
            dbSelectArea(source[1])
            dbCloseArea()
         ENDIF
      NEXT
   ELSEIF LCSourceOK(a)
      dbSelectArea(a[LC_SOURCE])
      dbUnlock()
      dbCloseArea()
   ENDIF
   RETURN NIL

STATIC FUNCTION LCGoTo(nWA,nPos)
   LOCAL a := USRRDD_AREADATA(nWA), n := Len(a[LC_ROWS])
   a[LC_BOF] := n==0 .OR. nPos<1
   IF nPos<1 .AND. n>0
      a[LC_POS] := IIF(nPos==0,n+1,1)
      a[LC_BOF] := nPos<0
   ELSE
      a[LC_POS] := Min(Max(nPos,1),n+1)
   ENDIF
   RETURN HB_SUCCESS

STATIC FUNCTION LCGoTop(nWA)
   RETURN LCGoTo(nWA,1)

STATIC FUNCTION LCGoBottom(nWA)
   LOCAL a := USRRDD_AREADATA(nWA)
   RETURN LCGoTo(nWA,Max(1,Len(a[LC_ROWS])))

STATIC FUNCTION LCSkip(nWA,nSkip)
   LOCAL a := USRRDD_AREADATA(nWA), n := Len(a[LC_ROWS]), p := a[LC_POS]
   IF nSkip!=0
      p+=nSkip
      a[LC_BOF] := n==0 .OR. p<1
      a[LC_POS] := Min(Max(p,1),n+1)
   ENDIF
   RETURN HB_SUCCESS

STATIC FUNCTION LCBof(nWA,lValue)
   LOCAL a := USRRDD_AREADATA(nWA)
   lValue := a[LC_BOF]
   RETURN HB_SUCCESS

STATIC FUNCTION LCEof(nWA,lValue)
   LOCAL a := USRRDD_AREADATA(nWA)
   lValue := a[LC_POS]>Len(a[LC_ROWS])
   RETURN HB_SUCCESS

STATIC FUNCTION LCRecNo(nWA,nValue)
   LOCAL a := USRRDD_AREADATA(nWA)
   nValue := a[LC_POS]
   RETURN HB_SUCCESS

STATIC FUNCTION LCCount(nWA,nValue)
   LOCAL a := USRRDD_AREADATA(nWA)
   nValue := Len(a[LC_ROWS])
   RETURN HB_SUCCESS

STATIC FUNCTION LCGet(nWA,nField,xValue)
   LOCAL a := USRRDD_AREADATA(nWA), p := a[LC_POS], m, ref, key, dirty
   IF nField<1 .OR. nField>Len(a[LC_MAP])
      RETURN HB_FAILURE
   ENDIF
   IF p>Len(a[LC_ROWS])
      DO CASE
      CASE a[LC_FIELDS][nField][2]=="C" .OR. a[LC_FIELDS][nField][2]=="M"
         xValue := Space(IIF(a[LC_FIELDS][nField][2]=="C",a[LC_FIELDS][nField][3],0))
      CASE a[LC_FIELDS][nField][2]=="D"
         xValue := CToD("")
      CASE a[LC_FIELDS][nField][2]=="L"
         xValue := .F.
      CASE a[LC_FIELDS][nField][2]=="T"
         xValue := hb_SToT("")
      OTHERWISE
         xValue := 0
      ENDCASE
   ELSEIF LCIsJoin(a)
      m:=a[LC_MAP][nField]
      ref:=a[LC_ROWS][p][4][m[1]]
      IF ref[1]==0
         xValue:=NIL
      ELSE
         key:=LCJoinKey(m[1],ref[1])
         dirty:=a[LC_JOIN][2]
         IF hb_HHasKey(dirty,key)
            xValue:=dirty[key][4][m[2]]
         ELSE
            xValue:=ref[2][m[2]]
         ENDIF
      ENDIF
   ELSE
      xValue := a[LC_ROWS][p][3][a[LC_MAP][nField]]
   ENDIF
   RETURN HB_SUCCESS

/* Check the original snapshot while holding the source record lock. */
STATIC FUNCTION LCAcquire(nWA,a,p)
   LOCAL row, i, ok := .F., acquired := .F.
   IF !LCSourceOK(a) .OR. p<1 .OR. p>Len(a[LC_ROWS]) .OR. leto_ConnectionInTransaction()
      RETURN .F.
   ENDIF
   IF hb_HHasKey(a[LC_LOCKS],p)
      RETURN .T.
   ENDIF
   row := a[LC_ROWS][p]
   BEGIN SEQUENCE
      dbSelectArea(a[LC_SOURCE])
      dbGoTo(row[1])
      IF !Eof() .AND. RecNo()==row[1] .AND. dbRLock(row[1])
         acquired := .T.
         /* The LETO record buffer may predate a write by another client. */
         IF RddName()=="LETO"
            dbInfo(DBI_CLEARBUFFER)
         ENDIF
         dbGoTo(row[1])
         ok := !Eof() .AND. !Deleted()
         IF ok
            FOR i:=1 TO Len(row[3])
               IF !(FieldGet(i)==row[3][i])
                  ok:=.F.
                  EXIT
               ENDIF
            NEXT
         ENDIF
         IF ok
            a[LC_LOCKS][p] := row[1]
         ENDIF
      ENDIF
   ALWAYS
      IF acquired .AND. !ok
         dbSelectArea(a[LC_SOURCE])
         dbRUnlock(row[1])
      ENDIF
      dbSelectArea(nWA)
   END SEQUENCE
   RETURN ok

STATIC FUNCTION LCRelease(nWA,a,p)
   IF hb_HHasKey(a[LC_LOCKS],p)
      IF LCSourceOK(a)
         dbSelectArea(a[LC_SOURCE])
         dbRUnlock(a[LC_LOCKS][p])
         dbSelectArea(nWA)
      ENDIF
      hb_HDel(a[LC_LOCKS],p)
   ENDIF
   RETURN NIL

STATIC FUNCTION LCLock(nWA,aInfo)
   LOCAL a := USRRDD_AREADATA(nWA), p := a[LC_POS]
   IF LCIsJoin(a)
      /* JOIN writes use explicit commit, which locks the complete write set. */
      aInfo[UR_LI_RESULT]:=.F.
      RETURN HB_SUCCESS
   ENDIF
   IF aInfo[UR_LI_METHOD]==DBLM_FILE
      aInfo[UR_LI_RESULT] := .F.
      RETURN HB_SUCCESS
   ENDIF
   IF aInfo[UR_LI_METHOD]==DBLM_EXCLUSIVE
      LCUnlock(nWA,NIL)
   ENDIF
   IF ValType(aInfo[UR_LI_RECORD])=="N" .AND. aInfo[UR_LI_RECORD]>0
      p := aInfo[UR_LI_RECORD]
   ENDIF
   aInfo[UR_LI_RESULT] := LCAcquire(nWA,a,p)
   RETURN HB_SUCCESS

STATIC FUNCTION LCUnlock(nWA,nRec)
   LOCAL a := USRRDD_AREADATA(nWA), keys, p
   IF ValType(nRec)=="N" .AND. nRec>0
      LCRelease(nWA,a,nRec)
   ELSE
      keys := hb_HKeys(a[LC_LOCKS])
      FOR EACH p IN keys
         LCRelease(nWA,a,p)
      NEXT
   ENDIF
   RETURN HB_SUCCESS

STATIC FUNCTION LCPut(nWA,nField,xValue)
   LOCAL a := USRRDD_AREADATA(nWA), p := a[LC_POS], temporary, ok := .F., i
   IF nField<1 .OR. nField>Len(a[LC_MAP]) .OR. p>Len(a[LC_ROWS])
      RETURN LCError(nWA,EG_BOUND,"Invalid cursor field or position")
   ENDIF
   /* FieldPut(NIL) is ignored by Harbour itself. hb_FieldPut(NIL)
    * reaches the RDD; DBF fields here do not represent SQL NULL. */
   IF ValType(xValue)=="U"
      RETURN LCError(nWA,EG_DATATYPE,"DBF cursor cannot store NULL")
   ENDIF
   IF LCIsJoin(a)
      RETURN LCJoinPut(nWA,a,nField,xValue)
   ENDIF
   temporary := !hb_HHasKey(a[LC_LOCKS],p)
   IF !LCAcquire(nWA,a,p)
      RETURN LCError(nWA,EG_LOCK,"Source record changed, locked or unavailable")
   ENDIF
   BEGIN SEQUENCE
      dbSelectArea(a[LC_SOURCE])
      dbGoTo(a[LC_ROWS][p][1])
      NetErr(.F.)
      hb_FieldPut(a[LC_MAP][nField],xValue)
      dbCommit()
      ok := !NetErr()
      IF ok
         FOR i:=1 TO Len(a[LC_ROWS][p][3])
            a[LC_ROWS][p][3][i] := FieldGet(i)
         NEXT
      ENDIF
   ALWAYS
      dbSelectArea(nWA)
      IF temporary
         LCRelease(nWA,a,p)
      ENDIF
   END SEQUENCE
   IF !ok
      RETURN LCError(nWA,EG_WRITE,"Source record update failed")
   ENDIF
   RETURN HB_SUCCESS

STATIC FUNCTION LCDeleted(nWA,lValue)
   HB_SYMBOL_UNUSED(nWA)
   lValue := .F.
   RETURN HB_SUCCESS

STATIC FUNCTION LCFlush(nWA)
   HB_SYMBOL_UNUSED(nWA)
   RETURN HB_SUCCESS

STATIC FUNCTION LCUnsupported(nWA)
   RETURN LCError(nWA,EG_UNSUPPORTED,"Operation is not supported by SQL cursor")

STATIC FUNCTION LCError(nWA,nCode,cMessage)
   LOCAL e := ErrorNew()
   e:SubSystem := "LETOSQLCUR"
   e:GenCode := nCode
   e:Description := cMessage
   UR_SUPER_ERROR(nWA,e)
   RETURN HB_FAILURE

STATIC FUNCTION LCJoinKey(nTable,nRec)
   RETURN StrZero(nTable,3)+":"+StrZero(nRec,20)

/* JOIN edits stay in the cursor until an explicit commit. */
STATIC FUNCTION LCJoinPut(nWA,a,nField,xValue)
   LOCAL meta:=a[LC_JOIN], m:=a[LC_MAP][nField], ref, key, dirty:=meta[2]
   LOCAL source, err, ok:=.F., bError:=ErrorBlock({|e| Break(e)})
   IF !meta[3] .OR. !LCJoinSourcesOK(a) .OR. !LCJoinTransactionOK(a)
      ErrorBlock(bError)
      RETURN LCError(nWA,EG_UNSUPPORTED,"JOIN requires FOR UPDATE and distinct tables on one LETO connection")
   ENDIF
   IF a[LC_POS]<1 .OR. a[LC_POS]>Len(a[LC_ROWS])
      ErrorBlock(bError)
      RETURN LCError(nWA,EG_BOUND,"Invalid cursor position")
   ENDIF
   ref:=a[LC_ROWS][a[LC_POS]][4][m[1]]
   IF ref[1]==0
      ErrorBlock(bError)
      RETURN LCError(nWA,EG_UNSUPPORTED,"Cannot update a missing outer join record")
   ENDIF
   IF Len(m)>=3 .AND. m[3]
      ErrorBlock(bError)
      RETURN LCError(nWA,EG_UNSUPPORTED,"Cannot change an outer join key; update the source table and reopen the cursor")
   ENDIF
   key:=LCJoinKey(m[1],ref[1])
   source:=meta[1][m[1]]
   BEGIN SEQUENCE
      IF Len(meta)>=6
         leto_SQLCursorCheckValue(m[2],xValue,meta[7][m[1]])
      ELSE
         dbSelectArea(source[1])
         leto_SQLCursorCheckValue(m[2],xValue)
      ENDIF
      IF !hb_HHasKey(dirty,key)
         dirty[key]:={m[1],ref[1],AClone(ref[2]),AClone(ref[2])}
      ELSEIF !LCEqual(dirty[key][3],ref[2])
         Break("Inconsistent JOIN snapshot; reopen cursor")
      ENDIF
      dirty[key][4][m[2]]:=xValue
      ok:=.T.
   RECOVER USING err
   ALWAYS
      dbSelectArea(nWA)
   END SEQUENCE
   ErrorBlock(bError)
   IF !ok
      RETURN LCError(nWA,EG_DATATYPE,IIF(ValType(err)=="C",err,"Invalid JOIN field value"))
   ENDIF
   RETURN HB_SUCCESS

STATIC FUNCTION LCEqual(a,b)
   LOCAL i
   IF Len(a)!=Len(b)
      RETURN .F.
   ENDIF
   FOR i:=1 TO Len(a)
      IF !(a[i]==b[i])
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

STATIC FUNCTION LCJoinSourcesOK(a)
   LOCAL sources:=a[LC_JOIN][1], s
   IF Len(a[LC_JOIN])>=6
      RETURN .T.
   ENDIF
   FOR EACH s IN sources
      IF Select(s[2])!=s[1]
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

/* A cursor enlisted in a transaction cannot outlive that transaction. */
STATIC FUNCTION LCJoinTransactionOK(a)
   LOCAL meta:=a[LC_JOIN], token
   IF !meta[4]
      RETURN .T.
   ENDIF
   IF !LCJoinSourcesOK(a)
      RETURN .F.
   ENDIF
   token:=leto_SQLTransactionToken(meta[1][1][1])
   IF ValType(token)!="A" .OR. ValType(meta[5])!="A"
      RETURN .F.
   ENDIF
   RETURN LCEqual(token,meta[5])

STATIC FUNCTION LCJoinIdentityOK(a)
   LOCAL sources:=a[LC_JOIN][1], s, ok:=.T., old:=Select()
   IF !LCJoinSourcesOK(a)
      RETURN .F.
   ENDIF
   FOR EACH s IN sources
      dbSelectArea(s[1])
      IF RddName()!="LETO" .OR. Empty(s[3]) .OR. leto_TableIdentity()!=s[3] .OR. ;
         !leto_SQLSameConnection(sources[1][1],s[1])
         ok:=.F.
         EXIT
      ENDIF
   NEXT
   dbSelectArea(old)
   RETURN ok

/* Commit all staged JOIN changes in one LETO transaction. No automatic
 * retry after an uncertain commit outcome. Returns .T. or .F. with cError. */
FUNCTION leto_SQLCursorCommit(cError)
   LOCAL nWA:=Select(), a, meta, dirty, keys, key, item, source, i
   LOCAL locks:={}, started:=.F., committing:={.F.}, ok:=.F., err
   LOCAL enlisted:=.F., writing:=.F.
   LOCAL bError:=ErrorBlock({|e| Break(e)})
   cError:=""
   IF RddName()=="LETOSQLCUR"
      a:=USRRDD_AREADATA(nWA)
      IF LCIsJoin(a) .AND. Len(a[LC_JOIN])>=6
         RETURN LCJoinLocalCommit(nWA,a,@cError)
      ENDIF
   ENDIF
   BEGIN SEQUENCE
      IF RddName()!="LETOSQLCUR"
         Break("Select a SQL cursor first")
      ENDIF
      a:=USRRDD_AREADATA(nWA)
      IF !LCIsJoin(a)
         Break("Explicit cursor commit is only for JOIN cursors")
      ENDIF
      meta:=a[LC_JOIN]
      enlisted:=meta[4]
      IF !meta[3] .OR. !LCJoinTransactionOK(a) .OR. !LCJoinIdentityOK(a)
         Break("JOIN is not writable or its sources are unavailable")
      ENDIF
      dirty:=meta[2]
      IF Len(dirty)==0
         ok:=.T.
      ELSE
         keys:=hb_HKeys(dirty)
         ASort(keys)
         /* Lock and validate the complete write set before beginning. */
         FOR EACH key IN keys
            item:=dirty[key]
            source:=meta[1][item[1]]
            dbSelectArea(source[1])
            IF !enlisted .AND. leto_InTransaction()
               Break("An active LETO transaction is not supported")
            ENDIF
            dbGoTo(item[2])
            IF Eof() .OR. RecNo()!=item[2] .OR. !dbRLock(item[2])
               Break("Source record is locked or unavailable")
            ENDIF
            AAdd(locks,{source[1],item[2]})
            /* Refresh the server image; FieldGet reapplies the transaction overlay. */
            dbInfo(DBI_CLEARBUFFER)
            dbGoTo(item[2])
            IF Eof() .OR. Deleted()
               Break("Source record was deleted")
            ENDIF
            FOR i:=1 TO FCount()
               IF !(FieldGet(i)==item[3][i])
                  Break("Source record changed; reopen cursor")
               ENDIF
            NEXT
         NEXT
         dbSelectArea(meta[1][1][1])
         IF !enlisted
            leto_BeginTransaction()
            started:=leto_InTransaction()
            IF !started
               Break("Cannot begin LETO transaction")
            ENDIF
         ENDIF
         FOR EACH key IN keys
            item:=dirty[key]
            dbSelectArea(meta[1][item[1]][1])
            dbGoTo(item[2])
            NetErr(.F.)
            writing:=.T.
            FOR i:=1 TO FCount()
               IF !(item[3][i]==item[4][i])
                  hb_FieldPut(i,item[4][i])
               ENDIF
            NEXT
            dbCommit()
            IF NetErr()
               Break("Source record update failed")
            ENDIF
         NEXT
         dbSelectArea(meta[1][1][1])
         IF !enlisted
            committing[1]:=.T.
            IF !leto_CommitTransaction(.F.)
               Break("LETO commit failed")
            ENDIF
            committing[1]:=.F.
            started:=.F.
         ENDIF
         ok:=.T.
         /* Read back stored values, including DBF padding and rounding. */
         BEGIN SEQUENCE
            LCJoinRebase(a,dirty)
         RECOVER
            meta[3]:=.F.
            cError:=IIF(enlisted,"Changes submitted to the transaction","Commit succeeded")+ ;
               "; close and reopen cursor to refresh"
         END SEQUENCE
         meta[2]:={=>}
      ENDIF
   RECOVER USING err
      IF ValType(err)=="C"
         cError:=err
      ELSEIF ValType(err)=="O"
         cError:=err:Description
      ELSE
         cError:="JOIN commit failed"
      ENDIF
   ALWAYS
      IF started
         BEGIN SEQUENCE
            dbSelectArea(meta[1][1][1])
            IF leto_InTransaction()
               leto_Rollback(.F.)
            ENDIF
         RECOVER
            /* A disconnected server cannot acknowledge a rollback. */
         END SEQUENCE
      ENDIF
      IF enlisted .AND. writing .AND. !ok
         BEGIN SEQUENCE
            dbSelectArea(meta[1][1][1])
            IF LCJoinTransactionOK(a)
               leto_SQLMarkRollback()
            ENDIF
         RECOVER
         END SEQUENCE
      ENDIF
      /* The caller keeps locks until its transaction ends. */
      IF !enlisted
         FOR EACH source IN locks
            BEGIN SEQUENCE
               dbSelectArea(source[1])
               dbRUnlock(source[2])
            RECOVER
               /* Cleanup must not mask the original commit error. */
            END SEQUENCE
         NEXT
      ENDIF
      dbSelectArea(nWA)
      ErrorBlock(bError)
   END SEQUENCE
   IF committing[1]
      cError:="Commit outcome may be unknown; close and reopen cursor: "+cError
      IF ValType(meta)=="A"
         meta[3]:=.F.
      ENDIF
   ENDIF
   RETURN ok

/* Managed local sources are closed after the snapshot. Reopen the complete
 * write set under the same exclusive journal protocol as local SQL batches. */
STATIC FUNCTION LCJoinLocalCommit(nWA,a,cError)
   LOCAL meta:=a[LC_JOIN], sources:=meta[6], dirty:=meta[2], keys:=hb_HKeys(dirty)
   LOCAL paths:={}, areas:={}, opened:={}, stored:={=>}, active:=.F., success:=.F.
   LOCAL closeFailed:=.F., oldError:=ErrorBlock({|e| Break(e)})
   LOCAL i,j,path,err,failure,key,item,alias,area,idx,values,structure
   cError:=""
   IF Len(keys)==0
      ErrorBlock(oldError)
      RETURN .T.
   ENDIF
   ASort(keys)
   BEGIN SEQUENCE
      FOR i:=1 TO Len(sources)
         IF i==1
            path:=leto_LocalTxInit(sources[i][2],@err,.F.,.T.,.T.)
            IF path==NIL
               Break(err)
            ENDIF
            active:=.T.
         ELSE
            path:=leto_LocalTxAddTable(sources[i][2])
            IF path==NIL
               Break("Managed JOIN requires distinct DBFs in one directory")
            ENDIF
         ENDIF
         AAdd(paths,path)
      NEXT
      FOR i:=1 TO Len(paths)
         j:=1
         DO WHILE Select("LJ"+StrZero(j,6))!=0
            j++
         ENDDO
         alias:="LJ"+StrZero(j,6)
         dbUseArea(.T.,"DBFCDX",leto_LocalTxPath(paths[i]),alias,.T.,.F.)
         area:=Select(alias)
         IF area==0
            Break("Cannot open managed JOIN source")
         ENDIF
         AAdd(opened,area)
         AAdd(areas,area)
         IF !FLock()
            Break("Cannot lock managed JOIN source")
         ENDIF
         structure:=dbStruct()
         IF Len(structure)!=Len(meta[7][i])
            Break("Source structure changed; reopen cursor")
         ENDIF
         FOR j:=1 TO Len(structure)
            IF !LCEqual(structure[j],meta[7][i][j])
               Break("Source structure changed; reopen cursor")
            ENDIF
         NEXT
         idx:=Left(paths[i],Len(paths[i])-4)+".cdx"
         IF !File(idx)
            idx:=Left(paths[i],Len(paths[i])-4)+".CDX"
         ENDIF
         IF File(idx) .AND. OrdCount()==0
            OrdListAdd(leto_LocalTxPath(idx))
            IF OrdCount()==0
               Break("Cannot open managed JOIN index")
            ENDIF
         ENDIF
         OrdSetFocus(0)
      NEXT
      IF !leto_LocalTxSeal()
         Break("Cannot seal managed JOIN journal")
      ENDIF
      /* Check every original image before applying any change. */
      FOR EACH key IN keys
         item:=dirty[key]
         dbSelectArea(areas[item[1]])
         dbGoTo(item[2])
         IF Eof() .OR. RecNo()!=item[2] .OR. Deleted() .OR. FCount()!=Len(item[3])
            Break("Source record changed; reopen cursor")
         ENDIF
         FOR i:=1 TO FCount()
            IF !(FieldGet(i)==item[3][i])
               Break("Source record changed; reopen cursor")
            ENDIF
         NEXT
      NEXT
      FOR EACH key IN keys
         item:=dirty[key]
         dbSelectArea(areas[item[1]])
         dbGoTo(item[2])
         NetErr(.F.)
         FOR i:=1 TO FCount()
            IF !(item[3][i]==item[4][i])
               hb_FieldPut(i,item[4][i])
            ENDIF
         NEXT
         dbCommit()
         IF NetErr()
            Break("Managed JOIN update failed")
         ENDIF
         values:={}
         FOR i:=1 TO FCount()
            AAdd(values,FieldGet(i))
         NEXT
         stored[key]:=values
      NEXT
      success:=.T.
   RECOVER USING failure
      IF ValType(failure)=="C"
         cError:=failure
      ELSEIF ValType(failure)=="O"
         cError:=failure:Description
      ELSE
         cError:="Managed JOIN failed"
      ENDIF
   END SEQUENCE
   FOR i:=Len(opened) TO 1 STEP -1
      BEGIN SEQUENCE
         dbSelectArea(opened[i])
         dbCloseArea()
      RECOVER
         closeFailed:=.T.
      END SEQUENCE
   NEXT
   IF closeFailed
      success:=.F.
      cError:="Cannot close managed JOIN areas; restart before recovery"
   ELSEIF active
      IF !leto_LocalTxEnd(success,@err)
         success:=.F.
         cError:="Managed JOIN outcome requires recovery: "+err
         meta[3]:=.F.
      ENDIF
   ENDIF
   IF success
      FOR EACH key IN keys
         dirty[key][4]:=stored[key]
      NEXT
      LCJoinRebaseRows(a,dirty)
      meta[2]:={=>}
   ENDIF
   dbSelectArea(nWA)
   ErrorBlock(oldError)
   RETURN success

STATIC FUNCTION LCJoinRebase(a,dirty)
   LOCAL keys:=hb_HKeys(dirty), key, item, values, i
   FOR EACH key IN keys
      item:=dirty[key]
      dbSelectArea(a[LC_JOIN][1][item[1]][1])
      dbInfo(DBI_CLEARBUFFER)
      dbGoTo(item[2])
      IF Eof() .OR. RecNo()!=item[2]
         Break("Cannot refresh source record")
      ENDIF
      values:={}
      FOR i:=1 TO FCount()
         AAdd(values,FieldGet(i))
      NEXT
      item[4]:=values
   NEXT
   LCJoinRebaseRows(a,dirty)
   RETURN NIL

STATIC FUNCTION LCJoinRebaseRows(a,dirty)
   LOCAL key, i, p
   FOR p:=1 TO Len(a[LC_ROWS])
      FOR i:=1 TO Len(a[LC_JOIN][1])
         IF a[LC_ROWS][p][4][i][1]==0
            LOOP
         ENDIF
         key:=LCJoinKey(i,a[LC_ROWS][p][4][i][1])
         IF hb_HHasKey(dirty,key)
            a[LC_ROWS][p][4][i][2]:=AClone(dirty[key][4])
         ENDIF
      NEXT
   NEXT
   RETURN NIL

FUNCTION leto_SQLCursorRollback()
   LOCAL a
   IF RddName()!="LETOSQLCUR"
      RETURN .F.
   ENDIF
   a:=USRRDD_AREADATA(Select())
   IF !LCIsJoin(a)
      RETURN .F.
   ENDIF
   a[LC_JOIN][2]:={=>}
   RETURN .T.
