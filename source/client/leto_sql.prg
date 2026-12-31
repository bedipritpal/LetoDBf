/*
 * Read-only SQL over Harbour DBFCDX work areas.
 * Sources are resolved by the caller. No SQL expression is compiled as Harbour.
 * See README.md for the supported grammar and limitations.
 */
REQUEST DBFCDX
REQUEST DBFNTX
REQUEST LETO_DBEVAL, LETO_VARGET, LETO_VARGETLIST, LETO_VARDEL, LETO_VARINCR, LETO_VARSET
REQUEST LETO_SQLTRANSACTIONOVERLAY

THREAD STATIC t_cRemoteTxGroup := ""
THREAD STATIC t_aLocalBatch
THREAD STATIC t_aLocalSession
THREAD STATIC t_lLocalRollback

FUNCTION leto_SQLQuery( cSql, aSources, cError, aStats, aParams )
   LOCAL s := { {}, 1 }, aTables := {}, aSelect := {}, aJoins := {}, aWhere := {}, aOrder := {}
   LOCAL aRows := {}, aRemoteRows, aOpen := {}, nOld := Select(), bOld := ErrorBlock( {|e| Break(e)} )
   LOCAL aGroups:={}, labels:={}, aggregate:=NIL, having:={}, visible, aRemoteAggregateRows
   LOCAL xError, lOk := .F., lRemoteSorted:=.F., n, lJoined, aUsed:={}
   LOCAL aExecution := {0,0,0,0} /* seeks, full scans, visited records, remote aggregate finalizer */
   cError := ""
   aStats := aExecution
   BEGIN SEQUENCE
      IF t_aLocalSession!=NIL .AND. t_lLocalRollback
         Break("Local transaction is rollback-only")
      ENDIF
      IF ! HB_ISSTRING(cSql) .OR. Len(cSql) > 65536
         Break("Invalid SQL text")
      ENDIF
      /* Use the current LETO connection when no source is specified.
         Without an active connection, resolve names through local DBFCDX. */
      IF aSources==NIL
         aSources:=leto_GetCurrentConnection()
      ENDIF
      lJoined:=leto_ConnectionInTransaction()
      IF lJoined
         IF ! leto_SQLCanJoin() .OR. ValType(aSources)!="C" .OR. aSources!=leto_GetCurrentConnection()
            Break("SQL requires the owning LETO transaction and its current connection")
         ENDIF
      ENDIF
      s[1] := LQTokens(cSql,aParams)
      LQParse(s,aSelect,aTables,aJoins,aWhere,aOrder,NIL,labels,aGroups,having)
      FOR n:=1 TO Len(aTables)
         LQOpen(aTables[n],aSources,aOpen,.F.,lJoined,aUsed)
      NEXT
      aSelect := LQResolveSelect(aSelect,aTables)
      LQResolveConditions(aJoins,aWhere,aTables)
      visible:=Len(aSelect)
      IF Len(having)>0
         IF Len(aGroups)==0 .AND. !LQHasAggregate(aSelect)
            Break("HAVING requires GROUP BY or an aggregate")
         ENDIF
         LQResolveHaving(having[1],aSelect,aGroups,labels,aTables)
      ENDIF
      IF Len(aGroups)>0 .OR. LQHasAggregate(aSelect)
         aggregate:=LQAggregatePlan(aSelect,aGroups,aOrder,labels,aTables)
         IF LQRemoteAggregate(aTables,aSelect,aJoins,aWhere,aggregate,aOrder,having,visible,aExecution,lJoined,@aRemoteAggregateRows)
            IF aRemoteAggregateRows==NIL
               aRows:=LQAggregateFinish(aggregate,aOrder,having,visible)
            ELSE
               aRows:=aRemoteAggregateRows
            ENDIF
         ELSE
            LQExecute(aTables,aSelect,aJoins,aWhere,aOrder,aRows,aExecution,aggregate)
            aRows:=LQAggregateFinish(aggregate,aOrder,having,visible)
         ENDIF
      ELSE
         LQResolveOrder(aOrder,aTables)
         aRemoteRows:=LQRemoteSelect(aTables,aSelect,aJoins,aWhere,aOrder,aExecution,lJoined)
         IF aRemoteRows==NIL
            LQExecute(aTables,aSelect,aJoins,aWhere,aOrder,aRows,aExecution)
         ELSE
            aRows:=aRemoteRows
            lRemoteSorted:=Len(aOrder)>0
         ENDIF
      ENDIF
      IF Len(aOrder)>0 .AND. !lRemoteSorted
         ASort(aRows,,,{|a,b| LQLess(a[2],b[2],aOrder)})
      ENDIF
      lOk := .T.
   RECOVER USING xError
      IF ValType(xError)=="C"
         cError := xError
      ELSEIF ValType(xError)=="O"
         cError := xError:Description
      ELSE
         cError := "SQL query failed"
      ENDIF
   END SEQUENCE
   FOR n:=Len(aOpen) TO 1 STEP -1
      dbSelectArea(aOpen[n])
      dbCloseArea()
   NEXT
   dbSelectArea(nOld)
   ErrorBlock(bOld)
   IF ! lOk
      IF t_aLocalSession!=NIL
         t_lLocalRollback:=.T.
      ENDIF
      RETURN NIL
   ENDIF
   FOR n:=1 TO Len(aRows)
      aRows[n] := aRows[n][1]
   NEXT
   RETURN aRows


/* Execute a remote LETO detail SELECT on the server. The server evaluates
 * joins, filters, projection and ordering through LETO_DBEVAL; only final
 * projected rows cross the connection. */
STATIC FUNCTION LQRemoteSelect(tables,projection,joins,wheres,orders,stats,joined)
   LOCAL nArea, cBlock, cFor, cPredicate, cFields:="", cSortBlock, cJoin:=""
   LOCAL aItem, aRows, aWrapped:={}, aValues, aSort, n, cField, nProjection:=Len(projection)
   LOCAL cTxGroup:="", aTxOverlay:={}, lTxStored:=.F., bOldError, xError
   LOCAL lFull:=.F., cReverseJoin, cReverseFor, aSecond, nOrder, nLimit
   LOCAL lOuterOverlay:=.F., lReverseOnly:=.F., lLocalRows, cJoinPart
   LOCAL cJoinType, cRequired:="", cFilter:=""
   LOCAL aLatePlan, nPivotArea

   IF Len(joins)!=Len(tables)-1 .OR. Len(tables)<1
      RETURN NIL
   ENDIF
   nArea:=tables[1][3]
   FOR n:=1 TO Len(tables)
      IF RDDNAME(tables[n][3])!="LETO"
         RETURN NIL
      ENDIF
      IF n>1 .AND. ! leto_SQLSameConnection(nArea,tables[n][3])
         RETURN NIL
      ENDIF
   NEXT
   IF joined
      aTxOverlay:=LETO_SQLTRANSACTIONOVERLAY(LQRemoteAreaList(tables))
      IF !HB_ISARRAY(aTxOverlay)
         RETURN NIL
      ENDIF
      IF Len(aTxOverlay)>0
         cTxGroup:=LQRemoteTxGroup()
      ENDIF
   ENDIF
   nPivotArea:=IIF(Len(tables)>1,tables[2][3],nArea)
   cFor:=LQRemoteAliveExpr(tables,cTxGroup)
   IF LQRemoteHasLateOuter(joins)
      aLatePlan:=LQRemoteLateOuterPlan(tables,joins,cTxGroup)
      IF !HB_ISARRAY(aLatePlan)
         RETURN NIL
      ENDIF
      cJoin:=aLatePlan[1]
      cReverseJoin:=aLatePlan[2]
      lFull:=aLatePlan[3]
      lReverseOnly:=aLatePlan[4]
      nPivotArea:=aLatePlan[5]
      cRequired:=aLatePlan[6]
      lOuterOverlay:=.T.
      IF lReverseOnly
         cFor:=LQRemoteAreaAlive(nPivotArea,cTxGroup)
      ENDIF
   ELSE
   FOR n:=1 TO Len(joins)
      aItem:=joins[n]
      /* Evaluate predicates after outer joins have positioned their areas. */
      IF aItem[4] $ "LEFT|RIGHT|FULL" .AND. Len(wheres)>0
         lOuterOverlay:=.T.
      ENDIF
      IF n==1 .AND. aItem[4]=="RIGHT"
         lReverseOnly:=.T.
         lOuterOverlay:=.T.
      ENDIF
      IF Len(aTxOverlay)>0 .AND. aItem[4]!="INNER"
         IF !LQRemoteOverlayChain(joins)
            RETURN NIL
         ENDIF
         lOuterOverlay:=.T.
         IF n==1
            lReverseOnly:=aItem[4]=="RIGHT"
         ENDIF
      ENDIF
      IF aItem[4]=="FULL"
         IF Len(joins)!=1 .AND. (Len(aTxOverlay)==0 .OR. n!=1 .OR. !LQRemoteOverlayChain(joins))
            RETURN NIL
         ENDIF
         lFull:=.T.
      ENDIF
      IF aItem[1][1]!="F" .OR. aItem[3][1]!="F"
         RETURN NIL
      ENDIF
      IF Len(aTxOverlay)>0 .AND. Len(joins)>1 .AND. !LQRemoteChainJoinValid(aItem,n)
         RETURN NIL
      ENDIF
      cJoinType:=aItem[4]
      IF Len(joins)>1 .AND. cJoinType=="INNER"
         /* Keep join order stable on the server, then require this match. */
         cJoinType:="LEFT"
         cRequired+=IIF(Empty(cRequired),""," .and. ")+"!"+Alias(tables[n+1][3])+"->(Eof())"
      ENDIF
      IF lReverseOnly .AND. n==1
         cJoin:="LEFT,"+Alias(nArea)+","+ ;
            LQRemoteValueExpr(aItem[1],tables,cTxGroup)+"=="+LQRemoteValueExpr(aItem[3],tables,cTxGroup)+ ;
            LQRemoteJoinAlive(nArea,cTxGroup,"LEFT")+";"
      ELSE
         cJoinPart:=IIF(lFull .AND. n==1,"LEFT",cJoinType)+","+Alias(tables[n+1][3])+","+ ;
            LQRemoteJoinCondition(aItem,tables,joins,cTxGroup)+ ;
            LQRemoteJoinAlive(tables[n+1][3],cTxGroup,IIF(lFull .AND. n==1,"LEFT",aItem[4]))+";"
         cJoin+=cJoinPart
         IF lFull .AND. n>1
            cReverseJoin+=cJoinPart
         ENDIF
      ENDIF
      IF lFull .AND. n==1
         /* The second LEFT JOIN adds only right-side rows without a match. */
         cReverseJoin:="LEFT,"+Alias(nArea)+","+ ;
            LQRemoteValueExpr(aItem[1],tables,cTxGroup)+"=="+LQRemoteValueExpr(aItem[3],tables,cTxGroup)+ ;
            LQRemoteJoinAlive(nArea,cTxGroup,"LEFT")+";"
      ENDIF
   NEXT
   IF lReverseOnly
      cFor:=LQRemoteAreaAlive(tables[2][3],cTxGroup)
   ENDIF
   ENDIF
   IF Len(wheres)>1
      RETURN NIL
   ENDIF
   IF Len(wheres)==1
      IF wheres[1][1]!="EXPR"
         RETURN NIL
      ENDIF
      cPredicate:=LQRemotePredicate(wheres[1][2],tables,joins,cTxGroup)
      IF Empty(cPredicate)
         RETURN NIL
      ENDIF
      cFor+=" .and. ("+cPredicate+")"
   ENDIF
   FOR n:=1 TO Len(projection)
      aItem:=projection[n]
      IF aItem[1]!="F"
         RETURN NIL
      ENDIF
      cField:=LQRemoteSelectExpr(aItem,tables,joins,cTxGroup)
      IF Empty(cField)
         RETURN NIL
      ENDIF
      IF n>1
         cFields+=","
      ENDIF
      cFields+=cField
   NEXT
   FOR n:=1 TO Len(orders)
      aItem:=orders[n][1]
      IF aItem[1]!="F"
         RETURN NIL
      ENDIF
      cField:=LQRemoteSelectExpr(aItem,tables,joins,cTxGroup)
      IF Empty(cField)
         RETURN NIL
      ENDIF
      cFields+=",{("+cField+"==NIL),IIF("+cField+"==NIL,"+LQRemoteNullValue(FieldType(aItem[3]))+","+cField+")}"
   NEXT
   IF Empty(cFields)
      RETURN NIL
   ENDIF

   cBlock:="{|| {"+cFields+"}}"
   nLimit:=100001
   lLocalRows:=lFull .OR. lOuterOverlay .OR. !Empty(cRequired)
   IF lLocalRows
      cFilter:=cRequired
      IF Len(wheres)==1
         cFilter+=IIF(Empty(cFilter),""," .and. ")+"("+cPredicate+")"
      ENDIF
   ENDIF
   IF !Empty(cFilter)
      /* Evaluate WHERE and required matches after positioning the joined areas. */
      cBlock:="{|| IIF("+cFilter+",Eval("+cBlock+"),NIL)}"
      cFor:=LQRemoteAreaAlive(IIF(lReverseOnly,nPivotArea,nArea),cTxGroup)
      nLimit:=NIL
   ENDIF
   cSortBlock:=IIF(Len(orders)>0,LQRemoteSortBlock(orders,nProjection,tables,cTxGroup),"")
   IF Len(orders)>0 .AND. Empty(cSortBlock)
      Break("Remote SQL ORDER BY does not support this field type")
   ENDIF
   dbSelectArea(IIF(lReverseOnly,nPivotArea,nArea))
   IF lFull
      cReverseFor:=LQRemoteAreaAlive(nPivotArea,cTxGroup)+" .and. "+Alias(nArea)+"->(Eof())"
   ENDIF
   IF !Empty(cTxGroup)
      IF !LQRemoteTxStore(cTxGroup,aTxOverlay)
         RETURN NIL
      ENDIF
      lTxStored:=.T.
   ENDIF
   bOldError:=ErrorBlock({|oError| Break(oError)})
   BEGIN SEQUENCE
      IF lLocalRows
         dbGoTop()
         aRows:=LETO_DBEVAL(cBlock,cFor,NIL,nLimit,NIL,.F.,.T.,.F.,.F.,.F.,cJoin)
         IF lFull
            dbSelectArea(nPivotArea)
            dbGoTop()
            aSecond:=LETO_DBEVAL(cBlock,cReverseFor,NIL,nLimit,NIL,.F.,.T.,.F.,.F.,.F.,cReverseJoin)
            IF !HB_ISARRAY(aRows) .OR. !HB_ISARRAY(aSecond)
               Break("Remote FULL JOIN failed")
            ENDIF
            AEval(aSecond,{|aRow| AAdd(aRows,aRow)})
         ENDIF
      ELSE
         aRows:=LETO_DBEVAL(cBlock,cFor,NIL,100001,NIL,.F.,.T.,.F.,.F.,.F.,cJoin,cSortBlock,nProjection)
      ENDIF
   RECOVER USING xError
      IF lTxStored
         LETO_VARDEL(cTxGroup)
      ENDIF
      ErrorBlock(bOldError)
      Break(xError)
   END SEQUENCE
   ErrorBlock(bOldError)
   IF lTxStored
      LETO_VARDEL(cTxGroup)
   ENDIF
   IF !HB_ISARRAY(aRows)
      Break("Remote SQL detail evaluation failed: "+hb_ValToExp(aRows))
   ENDIF
   FOR n:=1 TO Len(aRows)
      IF lLocalRows .AND. aRows[n]==NIL
         LOOP
      ENDIF
      IF !HB_ISARRAY(aRows[n]) .OR. Len(aRows[n])!=nProjection+IIF(lLocalRows,Len(orders),0)
         Break("Invalid remote SQL detail row")
      ENDIF
      aValues:=AClone(aRows[n])
      aSort:={}
      IF lLocalRows
         FOR nOrder:=1 TO Len(orders)
            AAdd(aSort,IIF(aValues[nProjection+nOrder][1],NIL,aValues[nProjection+nOrder][2]))
         NEXT
         ASize(aValues,nProjection)
      ENDIF
      AAdd(aWrapped,{aValues,aSort})
      IF Len(aWrapped)>100000
         Break("SQL query exceeds 100000 result rows")
      ENDIF
   NEXT
   IF lLocalRows .AND. Len(orders)>0
      ASort(aWrapped,,,{|a,b| LQLess(a[2],b[2],orders)})
   ENDIF
   stats[2]:=0
   stats[3]:=0
   RETURN aWrapped

STATIC FUNCTION LQRemoteAreaList(tables)
   LOCAL aAreas:={}, n
   FOR n:=1 TO Len(tables)
      AAdd(aAreas,tables[n][3])
   NEXT
   RETURN aAreas


STATIC FUNCTION LQRemoteTxGroup()
   RETURN "sqltx_"+DToS(Date())+StrTran(Time(),":","")+"_"+ ;
      hb_ntos(hb_threadID())+"_"+hb_ntos(hb_RandomInt(1,999999999))

STATIC FUNCTION LQRemoteTxStore(cGroup,aOverlay)
   LOCAL aRow, cName
   FOR EACH aRow IN aOverlay
      IF ValType(aRow)!="A" .OR. Len(aRow)!=6 .OR. ValType(aRow[1])!="C" .OR. ;
         ValType(aRow[2])!="N" .OR. !HB_ISARRAY(aRow[4]) .OR. !HB_ISARRAY(aRow[5])
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
      cName:="TX"+aRow[1]+"_"+hb_ntos(aRow[2])
      IF !LETO_VARSET(cGroup,cName,aRow,3)
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

STATIC FUNCTION LQRemoteAliveExpr(tables,cTxGroup)
   RETURN LQRemoteAreaAlive(tables[1][3],cTxGroup)

STATIC FUNCTION LQRemoteAreaAlive(nArea,cTxGroup)
   LOCAL cAlias:=Alias(nArea)
   IF Empty(cTxGroup)
      RETURN "!"+cAlias+"->(Deleted())"
   ENDIF
   RETURN "!LETO_SQLTXDELETED("+hb_ValToExp(cTxGroup)+","+ ;
      hb_ValToExp(cAlias)+","+cAlias+"->(RecNo()),"+cAlias+"->(Select()))"

STATIC FUNCTION LQRemoteJoinAlive(nArea,cTxGroup,cJoinType)
   LOCAL cAlias
   IF Empty(cTxGroup) .OR. !(cJoinType $ "INNER|LEFT")
      RETURN ""
   ENDIF
   cAlias:=Alias(nArea)
   RETURN " .and. !LETO_SQLTXDELETED("+hb_ValToExp(cTxGroup)+","+ ;
      hb_ValToExp(cAlias)+","+cAlias+"->(RecNo()),"+cAlias+"->(Select()))"

/* RIGHT and FULL can be the first join, followed by LEFT or INNER joins. */
STATIC FUNCTION LQRemoteOverlayChain(joins)
   LOCAL n
   FOR n:=1 TO Len(joins)
      IF joins[n][4]!="LEFT" .AND. joins[n][4]!="INNER" .AND. ;
         !(n==1 .AND. (joins[n][4]=="RIGHT" .OR. joins[n][4]=="FULL"))
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

STATIC FUNCTION LQRemoteHasLateOuter(joins)
   LOCAL n
   FOR n:=2 TO Len(joins)
      IF joins[n][4]=="RIGHT" .OR. joins[n][4]=="FULL"
         RETURN .T.
      ENDIF
   NEXT
   RETURN .F.

/* A later RIGHT or FULL can be reversed when its key comes from the
 * original table and the preceding joins preserve that table. */
STATIC FUNCTION LQRemoteLateOuterPlan(tables,joins,cTxGroup)
   LOCAL n, nPivot:=0, aJoin, cForward:="", cReverse, cPart, cRequired:=""
   LOCAL cLeft, cRight, lFull
   FOR n:=1 TO Len(joins)
      aJoin:=joins[n]
      IF aJoin[1][1]!="F" .OR. aJoin[3][1]!="F" .OR. !LQRemoteChainJoinValid(aJoin,n)
         RETURN NIL
      ENDIF
      IF aJoin[4]=="RIGHT" .OR. aJoin[4]=="FULL"
         IF n==1 .OR. nPivot!=0 .OR. !(aJoin[1][2]==1 .OR. aJoin[3][2]==1)
            RETURN NIL
         ENDIF
         nPivot:=n
      ELSEIF nPivot==0 .AND. aJoin[4]!="LEFT"
         RETURN NIL
      ELSEIF nPivot>0 .AND. aJoin[4]!="LEFT" .AND. aJoin[4]!="INNER"
         RETURN NIL
      ENDIF
   NEXT
   IF nPivot==0
      RETURN NIL
   ENDIF
   lFull:=joins[nPivot][4]=="FULL"
   aJoin:=joins[nPivot]
   cLeft:=LQRemoteSelectExpr(aJoin[1],tables,joins,cTxGroup)
   cRight:=LQRemoteSelectExpr(aJoin[3],tables,joins,cTxGroup)
   cPart:="IIF("+cLeft+"==NIL .OR. "+cRight+"==NIL,.F.,("+cLeft+"=="+cRight+"))"
   cReverse:="LEFT,"+Alias(tables[1][3])+","+cPart+ ;
      LQRemoteJoinAlive(tables[1][3],cTxGroup,"LEFT")+";"
   FOR n:=1 TO Len(joins)
      aJoin:=joins[n]
      cLeft:=LQRemoteSelectExpr(aJoin[1],tables,joins,cTxGroup)
      cRight:=LQRemoteSelectExpr(aJoin[3],tables,joins,cTxGroup)
      cPart:="LEFT,"+Alias(tables[n+1][3])+",IIF("+cLeft+"==NIL .OR. "+cRight+ ;
         "==NIL,.F.,("+cLeft+"=="+cRight+"))"+LQRemoteJoinAlive(tables[n+1][3],cTxGroup,"LEFT")+";"
      cForward+=cPart
      IF n!=nPivot
         cReverse+=cPart
      ENDIF
      IF aJoin[4]=="INNER"
         cRequired+=IIF(Empty(cRequired),""," .and. ")+"!"+Alias(tables[n+1][3])+"->(Eof())"
      ENDIF
   NEXT
   IF !lFull
      cForward:=cReverse
   ENDIF
   RETURN {cForward,cReverse,lFull,!lFull,tables[nPivot+1][3],cRequired}

STATIC FUNCTION LQRemoteChainJoinValid(aJoin,nJoin)
   RETURN (aJoin[1][2]==nJoin+1 .AND. aJoin[3][2]<=nJoin) .OR. ;
      (aJoin[3][2]==nJoin+1 .AND. aJoin[1][2]<=nJoin)

STATIC FUNCTION LQRemoteJoinCondition(aJoin,tables,joins,cTxGroup)
   LOCAL cLeft, cRight
   IF Len(joins)==1 .OR. !LQRemoteOverlayChain(joins)
      RETURN LQRemoteValueExpr(aJoin[1],tables,cTxGroup)+"=="+LQRemoteValueExpr(aJoin[3],tables,cTxGroup)
   ENDIF
   cLeft:=LQRemoteSelectExpr(aJoin[1],tables,joins,cTxGroup)
   cRight:=LQRemoteSelectExpr(aJoin[3],tables,joins,cTxGroup)
   RETURN "IIF("+cLeft+"==NIL .OR. "+cRight+"==NIL,.F.,("+cLeft+"=="+cRight+"))"

/* Build a comparator from validated field positions only. Sort values use
 * same-type sentinels so the server comparator never compares NIL to a DBF
 * value of another Harbour type. */
STATIC FUNCTION LQRemoteSortBlock(orders,nProjection,tables)
   LOCAL cCode:="{|a,b|", cA, cB, cValueA, cValueB, cEqual, cTerm
   LOCAL cNullOp, cValueOp, cType, n, nPos, nArea
   FOR n:=1 TO Len(orders)
      nPos:=nProjection+n
      cA:="a["+hb_ntos(nPos)+"][1]"
      cB:="b["+hb_ntos(nPos)+"][1]"
      nArea:=tables[orders[n][1][2]][3]
      dbSelectArea(nArea)
      cType:=FieldType(orders[n][1][3])
      IF Empty(LQRemoteNullValue(cType))
         RETURN ""
      ENDIF
      cValueA:="a["+hb_ntos(nPos)+"][2]"
      cValueB:="b["+hb_ntos(nPos)+"][2]"
      IF cType=="C"
         cValueA:="RTrim("+cValueA+")"
         cValueB:="RTrim("+cValueB+")"
      ENDIF
      cNullOp:=IIF(orders[n][2],">","<")
      cValueOp:=IIF(orders[n][2],"<",">")
      cTerm:="("+cA+cNullOp+cB+" .OR. ("+cA+"=="+cB+" .AND. "+ ;
         cValueA+cValueOp+cValueB+"))"
      cEqual:="("+cA+"=="+cB+" .AND. "+cValueA+"=="+cValueB+")"
      cCode+=cTerm+" .OR. ("+cEqual+" .AND. "
   NEXT
   RETURN cCode+".F."+Replicate(")",Len(orders))+"}"

STATIC FUNCTION LQRemoteNullValue(cType)
   DO CASE
   CASE cType=="C"
      RETURN '""'
   CASE cType=="N"
      RETURN "0"
   CASE cType=="D"
      RETURN 'SToD("")'
   CASE cType=="L"
      RETURN ".F."
   ENDCASE
   RETURN ""

STATIC FUNCTION LQTokens(c,params)
   LOCAL a := {}, i:=1, j, ch, q, v, n:=Len(c), closed, nParam:=0
   DO WHILE i<=n
      ch := SubStr(c,i,1)
      DO CASE
      CASE Asc(ch)<=32
         i++
      CASE ch=="'" .OR. ch=='"'
         q:=ch
         v:=""
         closed:=.F.
         i++
         DO WHILE i<=n
            ch:=SubStr(c,i,1)
            IF ch==q
               IF SubStr(c,i+1,1)==q
                  v+=q
                  i+=2
               ELSE
                  i++
                  closed:=.T.
                  EXIT
               ENDIF
            ELSE
               v+=ch
               i++
            ENDIF
         ENDDO
         IF ! closed
            Break("Unterminated quoted string")
         ENDIF
         IF q=='"'
            AAdd(a,{"W",Upper(v)})
         ELSE
            AAdd(a,{"L",v})
         ENDIF
      CASE (ch>="A" .AND. ch<="Z") .OR. (ch>="a" .AND. ch<="z") .OR. ch=="_"
         j:=i
         DO WHILE i<=n
            ch:=SubStr(c,i,1)
            IF !( (Upper(ch)>="A" .AND. Upper(ch)<="Z") .OR. (ch>="0" .AND. ch<="9") .OR. ch=="_" .OR. ch=="." )
               EXIT
            ENDIF
            i++
         ENDDO
         AAdd(a,{"W",Upper(SubStr(c,j,i-j))})
      CASE (ch>="0" .AND. ch<="9") .OR. (ch=="-" .AND. SubStr(c,i+1,1)>="0" .AND. SubStr(c,i+1,1)<="9")
         j:=i
         IF ch=="-"
            i++
         ENDIF
         DO WHILE i<=n .AND. SubStr(c,i,1)>="0" .AND. SubStr(c,i,1)<="9"
            i++
         ENDDO
         IF SubStr(c,i,1)=="."
            i++
            DO WHILE i<=n .AND. SubStr(c,i,1)>="0" .AND. SubStr(c,i,1)<="9"
               i++
            ENDDO
         ENDIF
         AAdd(a,{"L",Val(SubStr(c,j,i-j))})
      CASE ch $ "=<>!"
         v:=SubStr(c,i,2)
         IF v=="<=" .OR. v==">=" .OR. v=="<>" .OR. v=="!="
            AAdd(a,{"P",v})
            i+=2
         ELSE
            AAdd(a,{"P",ch})
            i++
         ENDIF
      CASE ch $ "*,;()"
         AAdd(a,{"P",ch})
         i++
      CASE ch=="?"
         nParam++
         IF ValType(params)!="A" .OR. nParam>Len(params)
            Break("Missing SQL parameter")
         ENDIF
         v:=params[nParam]
         IF !(ValType(v) $ "CNDLTMU")
            Break("Unsupported SQL parameter type")
         ENDIF
         AAdd(a,{"L",v})
         i++
      OTHERWISE
         Break("Unexpected SQL character: "+ch)
      ENDCASE
      IF Len(a)>8192
         Break("Too many SQL tokens")
      ENDIF
   ENDDO
   IF ValType(params)=="A" .AND. nParam!=Len(params)
      Break("Unused SQL parameters")
   ENDIF
   RETURN a

STATIC FUNCTION LQPeek(s)
   IF s[2]>Len(s[1])
      RETURN ""
   ENDIF
   IF s[1][s[2]][1]=="L"
      RETURN "<literal>"
   ENDIF
   RETURN s[1][s[2]][2]

STATIC FUNCTION LQTake(s)
   LOCAL t
   IF s[2]>Len(s[1])
      Break("Unexpected end of SQL")
   ENDIF
   t:=s[1][s[2]]
   s[2]++
   RETURN t

STATIC FUNCTION LQNeed(s,c)
   IF LQPeek(s)!=c
      Break("Expected "+c+" near "+LQPeek(s))
   ENDIF
   s[2]++
   RETURN NIL

STATIC FUNCTION LQWord(s)
   LOCAL t:=LQTake(s)
   IF t[1]!="W"
      Break("Expected identifier")
   ENDIF
   RETURN t[2]

STATIC FUNCTION LQReserved(c)
   RETURN c $ "|FROM|INNER|LEFT|RIGHT|FULL|OUTER|JOIN|ON|WHERE|AND|OR|GROUP|BY|HAVING|ORDER|ASC|DESC|AS|FOR|UPDATE|" .AND. ;
      At("|"+c+"|","|FROM|INNER|LEFT|RIGHT|FULL|OUTER|JOIN|ON|WHERE|AND|OR|GROUP|BY|HAVING|ORDER|ASC|DESC|AS|FOR|UPDATE|")>0

STATIC FUNCTION LQTable(s)
   LOCAL name:=LQWord(s), alias:=name
   IF "." $ name
      Break("Table names must be simple identifiers")
   ENDIF
   IF LQPeek(s)=="AS"
      s[2]++
      alias:=LQWord(s)
   ELSEIF ! Empty(LQPeek(s)) .AND. ! LQReserved(LQPeek(s)) .AND. LQPeek(s)!=";"
      alias:=LQWord(s)
   ENDIF
   IF "." $ alias
      Break("Invalid table alias")
   ENDIF
   /* name, SQL alias, work area, join tag, join field, seek operand */
   RETURN {name,alias,0,0,0,NIL}

STATIC FUNCTION LQOperand(s)
   LOCAL t:=LQTake(s)
   IF t[1]=="L"
      RETURN {"L",t[2],0}
   ELSEIF t[1]=="W"
      DO CASE
      CASE t[2]=="TRUE"
         RETURN {"L",.T.,0}
      CASE t[2]=="FALSE"
         RETURN {"L",.F.,0}
      CASE t[2]=="NULL"
         RETURN {"L",NIL,0}
      ENDCASE
      RETURN {"F",t[2],0}
   ENDIF
   RETURN Break("Expected field or literal")

/* SQL boolean expressions use AND before OR. Parentheses override precedence.
 * Bound the tree to keep parsing and evaluation safe for untrusted SQL. */
STATIC FUNCTION LQPredicateOr(s,budget,depth)
   LOCAL node:=LQPredicateAnd(s,budget,depth)
   DO WHILE LQPeek(s)=="OR"
      s[2]++
      node:={"OR",node,LQPredicateAnd(s,budget,depth)}
   ENDDO
   RETURN node

STATIC FUNCTION LQPredicateAnd(s,budget,depth)
   LOCAL node:=LQPredicateAtom(s,budget,depth)
   DO WHILE LQPeek(s)=="AND"
      s[2]++
      node:={"AND",node,LQPredicateAtom(s,budget,depth)}
   ENDDO
   RETURN node

STATIC FUNCTION LQPredicateAtom(s,budget,depth)
   LOCAL node, lhs, token, op, rhs
   IF depth>32
      Break("SQL predicate nesting exceeds 32")
   ENDIF
   IF LQPeek(s)=="("
      s[2]++
      node:=LQPredicateOr(s,budget,depth+1)
      LQNeed(s,")")
      RETURN node
   ENDIF
   budget[1]++
   IF budget[1]>128
      Break("SQL predicate exceeds 128 comparisons")
   ENDIF
   lhs:=LQPredicateOperand(s,budget)
   token:=LQTake(s)
   IF token[1]=="W" .AND. token[2]=="IS"
      op:="IS NULL"
      IF LQPeek(s)=="NOT"
         s[2]++
         op:="IS NOT NULL"
      ENDIF
      LQNeed(s,"NULL")
      rhs:={"L",NIL,0}
   ELSE
      IF token[1]!="P" .OR. AScan({"=","<>","!=","<",">","<=",">="},token[2])==0
         Break("Unsupported predicate operator")
      ENDIF
      op:=token[2]
      rhs:=LQPredicateOperand(s,budget)
   ENDIF
   RETURN {"P",lhs,{op,rhs}}

STATIC FUNCTION LQPredicateOperand(s,budget)
   LOCAL name, field
   IF Len(budget)>1 .AND. budget[2] .AND. ;
      ASCan({"COUNT","SUM","AVG","MIN","MAX"},{|v| v==LQPeek(s)})>0
      name:=LQWord(s)
      LQNeed(s,"(")
      IF LQPeek(s)=="*"
         IF name!="COUNT"
            Break("Only COUNT accepts *")
         ENDIF
         field:="*"
         s[2]++
      ELSE
         field:=LQWord(s)
      ENDIF
      LQNeed(s,")")
      RETURN {"A",name,field}
   ENDIF
   RETURN LQOperand(s)

STATIC FUNCTION LQResolvePredicate(node,tables)
   IF node[1]=="P"
      node[2]:=LQResolve(node[2],tables)
      node[3][2]:=LQResolve(node[3][2],tables)
   ELSE
      LQResolvePredicate(node[2],tables)
      LQResolvePredicate(node[3],tables)
   ENDIF
   RETURN NIL

STATIC FUNCTION LQEvalPredicate(node,tables)
   DO CASE
   CASE node[1]=="AND"
      RETURN LQEvalPredicate(node[2],tables) .AND. LQEvalPredicate(node[3],tables)
   CASE node[1]=="OR"
      RETURN LQEvalPredicate(node[2],tables) .OR. LQEvalPredicate(node[3],tables)
   ENDCASE
   RETURN LQTest({node[2],node[3][1],node[3][2]},tables)

STATIC FUNCTION LQParse(s,aSelect,aTables,aJoins,aWhere,aOrder,lForUpdate,aLabels,aGroups,aHaving)
   LOCAL c, lInner, label, joinType, arg
   LQNeed(s,"SELECT")
   DO WHILE .T.
      c:=LQPeek(s)
      IF c=="*"
         s[2]++
         AAdd(aSelect,"*")
      ELSE
         c:=LQWord(s)
         IF LQPeek(s)=="("
            IF ValType(aGroups)!="A" .OR. !(c=="COUNT" .OR. c=="SUM" .OR. c=="AVG" .OR. c=="MIN" .OR. c=="MAX")
               Break("Unsupported SQL function "+c)
            ENDIF
            s[2]++
            IF LQPeek(s)=="*"
               IF c!="COUNT"
                  Break("Only COUNT accepts *")
               ENDIF
               arg:="*"
               s[2]++
            ELSE
               arg:=LQWord(s)
            ENDIF
            LQNeed(s,")")
            AAdd(aSelect,{"A",c,arg})
         ELSE
            AAdd(aSelect,c)
         ENDIF
      ENDIF
      label:=""
      IF LQPeek(s)=="AS"
         s[2]++
         label:=LQWord(s)
      ENDIF
      IF ValType(aLabels)=="A"
         AAdd(aLabels,label)
      ENDIF
      IF LQPeek(s)!=","
         EXIT
      ENDIF
      s[2]++
   ENDDO
   LQNeed(s,"FROM")
   AAdd(aTables,LQTable(s))
   DO WHILE !Empty(LQPeek(s)) .AND. ASCan({"INNER","LEFT","RIGHT","FULL","JOIN"},LQPeek(s))>0
      joinType:="INNER"
      IF ASCan({"LEFT","RIGHT","FULL"},LQPeek(s))>0
         joinType:=LQPeek(s)
         s[2]++
         IF LQPeek(s)=="OUTER"
            s[2]++
         ENDIF
      ELSEIF LQPeek(s)=="INNER"
         s[2]++
      ENDIF
      LQNeed(s,"JOIN")
      AAdd(aTables,LQTable(s))
      IF Len(aTables)>16
         Break("Too many joined tables")
      ENDIF
      LQNeed(s,"ON")
      AAdd(aJoins,{LQOperand(s),"=",NIL,joinType})
      LQNeed(s,"=")
      aJoins[Len(aJoins)][3]:=LQOperand(s)
   ENDDO
   IF LQPeek(s)=="WHERE"
      s[2]++
      AAdd(aWhere,{"EXPR",LQPredicateOr(s,{0},0),NIL})
   ENDIF
   IF LQPeek(s)=="GROUP"
      IF ValType(aGroups)!="A"
         Break("GROUP BY is available through SQLQuery only")
      ENDIF
      s[2]++
      LQNeed(s,"BY")
      DO WHILE .T.
         AAdd(aGroups,{"F",LQWord(s),0})
         IF LQPeek(s)!=","
            EXIT
         ENDIF
         s[2]++
      ENDDO
   ENDIF
   IF LQPeek(s)=="HAVING"
      IF ValType(aHaving)!="A"
         Break("HAVING is available through SQLQuery only")
      ENDIF
      s[2]++
      AAdd(aHaving,LQPredicateOr(s,{0,.T.},0))
   ENDIF
   IF LQPeek(s)=="ORDER"
      s[2]++
      LQNeed(s,"BY")
      DO WHILE .T.
         c:=LQWord(s)
         lInner:=.T.
         IF LQPeek(s)=="DESC" .OR. LQPeek(s)=="ASC"
            lInner:=LQPeek(s)=="ASC"
            s[2]++
         ENDIF
         AAdd(aOrder,{{"F",c,0},lInner})
         IF LQPeek(s)!=","
            EXIT
         ENDIF
         s[2]++
      ENDDO
   ENDIF
   IF ValType(lForUpdate)=="L" .AND. LQPeek(s)=="FOR"
      s[2]++
      LQNeed(s,"UPDATE")
      lForUpdate:=.T.
   ENDIF
   IF LQPeek(s)==";"
      s[2]++
   ENDIF
   IF ! Empty(LQPeek(s))
      Break("Unsupported SQL near "+LQPeek(s))
   ENDIF
   RETURN NIL

STATIC FUNCTION LQOpen(t,aSources,aOpen,lWritable,lRetain,aUsed,lInsert)
   LOCAL file:=Lower(t[1])+".dbf", driver:="DBFCDX", i, alias, k:=1, found:=.F., nArea
   IF t_aLocalSession!=NIL
      IF ValType(aSources)!="A"
         Break("A local transaction requires explicit enlisted sources")
      ENDIF
      FOR i:=1 TO Len(aSources)
         IF ValType(aSources[i])=="A" .AND. Len(aSources[i])>=2 .AND. Upper(aSources[i][1])==t[1]
            FOR k:=1 TO Len(t_aLocalBatch)
               IF t_aLocalBatch[k][1]==t[1] .AND. ;
                  (t_aLocalBatch[k][2]==aSources[i][2] .OR. t_aLocalBatch[k][6]==aSources[i][2]) .AND. ;
                  (Len(aSources[i])==2 .OR. aSources[i][3]==t_aLocalBatch[k][4] .OR. ;
                   aSources[i][3]==t_aLocalBatch[k][5])
                  IF AScan(aUsed,t_aLocalBatch[k][3])>0
                     Break("Self joins require separate work areas")
                  ENDIF
                  t[3]:=t_aLocalBatch[k][3]
                  AAdd(aUsed,t[3])
                  dbSelectArea(t[3])
                  OrdSetFocus(0)
                  RETURN NIL
               ENDIF
            NEXT
            EXIT
         ENDIF
      NEXT
      Break("Source is not enlisted in the local transaction")
   ENDIF
   IF ValType(aSources)=="C"
      IF Left(aSources,2)=="//"
         driver:="LETO"
      ENDIF
      IF ! Empty(aSources)
         IF !(Right(aSources,1)=="/" .OR. Right(aSources,1)==Chr(92))
            aSources+=Chr(47)
         ENDIF
         file:=aSources+file
      ENDIF
   ELSEIF ValType(aSources)=="A"
      FOR i:=1 TO Len(aSources)
         IF ValType(aSources[i])=="A" .AND. Len(aSources[i])>=2 .AND. Upper(aSources[i][1])==t[1]
            found:=.T.
            file:=aSources[i][2]
            IF Len(aSources[i])>=3
               driver:=Upper(aSources[i][3])
               IF driver!="DBFCDX" .AND. driver!="DBFNTX" .AND. driver!="LETO"
                  Break("Unsupported RDD "+driver)
               ENDIF
            ENDIF
            EXIT
         ENDIF
      NEXT
      IF ! found
         Break("No source mapping for "+t[1])
      ENDIF
   ENDIF
   IF lRetain==.T.
      IF driver!="LETO"
         Break("A LETO source is required for the active transaction")
      ENDIF
      nArea:=leto_SQLFindArea(file, lWritable==.T., aUsed)
      IF nArea>0
         t[3]:=nArea
         AAdd(aUsed,nArea)
         dbSelectArea(nArea)
         OrdSetFocus(0)
         IF lInsert!=.T. .AND. leto_SQLAreaHasAppends()
            Break("Pending LETO appends are visible only after commit")
         ENDIF
         RETURN NIL
      ENDIF
   ENDIF
   DO WHILE .T.
      alias:="LQ"+StrZero(k,6)
      IF Select(alias)==0
         EXIT
      ENDIF
      k++
   ENDDO
   dbUseArea(.T.,driver,file,alias,.T.,!(lWritable==.T.))
   IF Select(alias)==0
      Break("Cannot open DBFCDX table "+file)
   ENDIF
   t[3]:=Select(alias)
   AAdd(aOpen,t[3])
   IF lRetain==.T.
      IF ! leto_SQLRetainArea(file)
         Break("Cannot retain SQL work area for the active transaction")
      ENDIF
      ASize(aOpen,Len(aOpen)-1)
      AAdd(aUsed,t[3])
      IF lInsert!=.T. .AND. leto_SQLAreaHasAppends()
         Break("Pending LETO appends are visible only after commit")
      ENDIF
   ENDIF
   /* A conditional or unique default tag must not hide physical records. */
   OrdSetFocus(0)
   RETURN NIL

STATIC FUNCTION LQResolve(op,tables)
   LOCAL name:=op[2], dot, alias:="", field, i,j, found:=0, pos:=0
   IF op[1]=="L"
      RETURN op
   ENDIF
   dot:=At(".",name)
   IF dot>0
      alias:=Left(name,dot-1)
      field:=SubStr(name,dot+1)
   ELSE
      field:=name
   ENDIF
   FOR i:=1 TO Len(tables)
      IF Empty(alias) .OR. tables[i][2]==alias
         dbSelectArea(tables[i][3])
         j:=FieldPos(field)
         IF j>0
            IF found>0
               Break("Ambiguous field "+name)
            ENDIF
            found:=i
            pos:=j
         ENDIF
      ENDIF
   NEXT
   IF found==0
      Break("Unknown field "+name)
   ENDIF
   RETURN {"F",found,pos}

STATIC FUNCTION LQResolveSelect(a,tables)
   LOCAL out:={}, i,j,k
   FOR i:=1 TO Len(a)
      IF ValType(a[i])=="A"
         IF a[i][3]=="*"
            AAdd(out,{"A",a[i][2],NIL})
         ELSE
            AAdd(out,{"A",a[i][2],LQResolve({"F",a[i][3],0},tables)})
         ENDIF
      ELSEIF a[i]=="*"
         FOR j:=1 TO Len(tables)
            dbSelectArea(tables[j][3])
            FOR k:=1 TO FCount()
               AAdd(out,{"F",j,k})
            NEXT
         NEXT
      ELSE
         AAdd(out,LQResolve({"F",a[i],0},tables))
      ENDIF
   NEXT
   RETURN out

STATIC FUNCTION LQResolveConditions(joins,wheres,tables)
   LOCAL i,a,b,t,field,key,tag,expr
   IF Len(tables)>0
      AAdd(tables[1],NIL)
      AAdd(tables[1],.F.)
      AAdd(tables[1],NIL)
   ENDIF
   FOR i:=1 TO Len(joins)
      joins[i][1]:=LQResolve(joins[i][1],tables)
      joins[i][3]:=LQResolve(joins[i][3],tables)
      a:=joins[i][1]
      b:=joins[i][3]
      IF a[1]!="F" .OR. b[1]!="F" .OR. ;
         !( (a[2]==i+1 .AND. b[2]<=i) .OR. (b[2]==i+1 .AND. a[2]<=i) )
         Break("JOIN must compare the new table with an earlier table")
      ENDIF
      IF a[2]==i+1
         field:=a
         key:=b
      ELSE
         field:=b
         key:=a
      ENDIF
      t:=tables[i+1]
      t[5]:=field[3]
      t[6]:=key
      AAdd(t,NIL) /* Lazy, bounded lookup for joins without a usable tag. */
      AAdd(t,.F.) /* Null-extended row for an outer join. */
      AAdd(t,IIF(ASCan({"RIGHT","FULL"},joins[i][4])>0,{=>},NIL))
      dbSelectArea(t[3])
      expr:=Upper(FieldName(field[3]))
      FOR tag:=1 TO OrdCount()
         IF Upper(AllTrim(OrdKey(tag)))==expr .AND. Empty(OrdFor(tag)) .AND. ;
            ! OrdIsUnique(tag) .AND. ! OrdCustom(tag)
            t[4]:=tag
            t[5]:=field[3]
            t[6]:=key
            EXIT
         ENDIF
      NEXT
   NEXT
   FOR i:=1 TO Len(wheres)
      IF ValType(wheres[i][1])=="C" .AND. wheres[i][1]=="EXPR"
         LQResolvePredicate(wheres[i][2],tables)
      ELSE
         wheres[i][1]:=LQResolve(wheres[i][1],tables)
         wheres[i][3]:=LQResolve(wheres[i][3],tables)
      ENDIF
   NEXT
   RETURN NIL

STATIC FUNCTION LQResolveOrder(a,tables)
   LOCAL i
   FOR i:=1 TO Len(a)
      a[i][1]:=LQResolve(a[i][1],tables)
   NEXT
   RETURN NIL

STATIC FUNCTION LQValue(op,tables)
   IF op[1]=="L"
      RETURN op[2]
   ENDIF
   IF Len(tables[op[2]])>=8 .AND. tables[op[2]][8]
      RETURN NIL
   ENDIF
   dbSelectArea(tables[op[2]][3])
   RETURN FieldGet(op[3])

STATIC FUNCTION LQCmp(a,b)
   LOCAL ta:=ValType(a), tb:=ValType(b)
   IF ta=="C" .AND. tb=="C"
      a:=RTrim(a)
      b:=RTrim(b)
   ENDIF
   IF ta!=tb
      RETURN iif(ta<tb,-1,1)
   ENDIF
   IF ta=="U"
      RETURN 0
   ENDIF
   IF ta=="L"
      RETURN iif(a==b,0,iif(a,1,-1))
   ENDIF
   IF a==b
      RETURN 0
   ENDIF
   RETURN iif(a<b,-1,1)

STATIC FUNCTION LQTest(cond,tables)
   IF ValType(cond[1])=="C" .AND. cond[1]=="EXPR"
      RETURN LQEvalPredicate(cond[2],tables)
   ENDIF
   RETURN LQCompareTest(cond,tables)

STATIC FUNCTION LQCompareTest(cond,tables)
   LOCAL a:=LQValue(cond[1],tables), b:=LQValue(cond[3],tables), n
   IF cond[2]=="IS NULL"
      RETURN a==NIL
   ELSEIF cond[2]=="IS NOT NULL"
      RETURN a!=NIL
   ENDIF
   IF a==NIL .OR. b==NIL .OR. ValType(a)!=ValType(b)
      RETURN .F.
   ENDIF
   n:=LQCmp(a,b)
   DO CASE
   CASE cond[2]=="="
      RETURN n==0
   CASE cond[2]=="<>" .OR. cond[2]=="!="
      RETURN n!=0
   CASE cond[2]=="<"
      RETURN n<0
   CASE cond[2]==">"
      RETURN n>0
   CASE cond[2]=="<="
      RETURN n<=0
   CASE cond[2]==">="
      RETURN n>=0
   ENDCASE
   RETURN .F.

/* Normalize only the scalar types whose equality matches LQCmp. */
STATIC FUNCTION LQHashKey(value)
   DO CASE
   CASE ValType(value)=="C"
      RETURN RTrim(value)
   CASE ValType(value)$"ND"
      RETURN value
   CASE ValType(value)=="L"
      RETURN IIF(value,"T","F")
   ENDCASE
   RETURN NIL

/* Build once per inner source. Fall back to scanning if the bound is
 * exceeded, so large tables do not require an unbounded client allocation. */
STATIC FUNCTION LQBuildLookup(t,stats)
   LOCAL lookup:={=>}, key, value, count:=0, bytes:=0
   dbSelectArea(t[3])
   OrdSetFocus(0)
   stats[2]++
   dbGoTop()
   DO WHILE ! Eof()
      IF ! Deleted()
         stats[3]++
         value:=FieldGet(t[5])
         key:=LQHashKey(value)
         IF key!=NIL
            count++
            bytes+=32
            IF ValType(key)=="C"
               bytes+=Len(key)
            ENDIF
            IF count>32768 .OR. bytes>4194304
               RETURN .F.
            ENDIF
            IF ! hb_HHasKey(lookup,key)
               lookup[key]:={}
            ENDIF
            AAdd(lookup[key],RecNo())
         ENDIF
      ENDIF
      dbSkip()
   ENDDO
   RETURN lookup

STATIC FUNCTION LQHasAggregate(projection)
   LOCAL item
   FOR EACH item IN projection
      IF item[1]=="A"
         RETURN .T.
      ENDIF
   NEXT
   RETURN .F.

STATIC FUNCTION LQGroupIndex(field,groups)
   LOCAL i
   FOR i:=1 TO Len(groups)
      IF field[1]=="F" .AND. field[2]==groups[i][2] .AND. field[3]==groups[i][3]
         RETURN i
      ENDIF
   NEXT
   RETURN 0

/* Group keys use typed scalar hashes. NULL has its own key at each level. */
STATIC FUNCTION LQGroupKey(value)
   DO CASE
   CASE value==NIL
      RETURN "U"
   CASE ValType(value)=="C"
      RETURN "C"+RTrim(value)
   CASE ValType(value)=="L"
      RETURN IIF(value,"L1","L0")
   CASE ValType(value)$"ND"
      RETURN value
   CASE ValType(value)=="T"
      RETURN "T"+hb_TSToStr(value)
   ENDCASE
   RETURN Break("Unsupported GROUP BY value type")

STATIC FUNCTION LQGroupEntry(plan,values)
   LOCAL node:=plan[3], entries:=plan[4], key, i, index, accum:={}, bytes
   IF Len(values)==0
      values:={"G"} /* The single group of an ungrouped aggregate. */
   ENDIF
   FOR i:=1 TO Len(values)
      key:=IIF(Len(plan[2])==0,"G",LQGroupKey(values[i]))
      IF i==Len(values)
         IF hb_HHasKey(node,key)
            RETURN entries[node[key]]
         ENDIF
         IF Len(entries)>=100000
            Break("SQL GROUP BY exceeds 100000 groups")
         ENDIF
         bytes:=64+Len(plan[1])*80+Len(plan[2])*32
         FOR EACH index IN values
            IF ValType(index)=="C"
               bytes+=Len(index)
            ENDIF
         NEXT
         plan[6]+=bytes
         IF plan[6]>67108864
            Break("SQL GROUP BY exceeds estimated 64 MiB")
         ENDIF
         FOR EACH index IN plan[1]
            AAdd(accum,{0,0,NIL,NIL})
         NEXT
         AAdd(entries,{IIF(Len(plan[2])==0,{},values),accum})
         node[key]:=Len(entries)
         RETURN entries[Len(entries)]
      ENDIF
      IF !hb_HHasKey(node,key)
         node[key]:={=>}
      ENDIF
      node:=node[key]
   NEXT
   RETURN NIL

/* Bind HAVING to projected or hidden aggregate/group values. */
STATIC FUNCTION LQHavingRef(op,projection,groups,labels,tables)
   LOCAL resolved, i, field, group
   IF op[1]=="L"
      RETURN op
   ENDIF
   IF op[1]=="A"
      field:=IIF(op[3]=="*",NIL,{"F",op[3],0})
      IF field!=NIL
         field:=LQResolve(field,tables)
      ENDIF
      resolved:={"A",op[2],field}
   ELSE
      FOR i:=1 TO Len(labels)
         IF !Empty(labels[i]) .AND. labels[i]==op[2]
            RETURN {"H",i,0}
         ENDIF
      NEXT
      resolved:=LQResolve(op,tables)
      group:=.F.
      FOR i:=1 TO Len(groups)
         field:=LQResolve(groups[i],tables)
         IF resolved[2]==field[2] .AND. resolved[3]==field[3]
            group:=.T.
            EXIT
         ENDIF
      NEXT
      IF !group
         Break("HAVING field must appear in GROUP BY")
      ENDIF
   ENDIF
   FOR i:=1 TO Len(projection)
      group:=projection[i]
      IF resolved[1]=="A" .AND. group[1]=="A"
         IF resolved[2]==group[2]
            IF resolved[3]==NIL .AND. group[3]==NIL
               RETURN {"H",i,0}
            ELSEIF ValType(resolved[3])=="A" .AND. ValType(group[3])=="A"
               IF resolved[3][2]==group[3][2] .AND. resolved[3][3]==group[3][3]
                  RETURN {"H",i,0}
               ENDIF
            ENDIF
         ENDIF
      ELSEIF resolved[1]=="F" .AND. group[1]=="F"
         IF resolved[2]==group[2] .AND. resolved[3]==group[3]
            RETURN {"H",i,0}
         ENDIF
      ENDIF
   NEXT
   AAdd(projection,resolved)
   AAdd(labels,"")
   RETURN {"H",Len(projection),0}

STATIC FUNCTION LQResolveHaving(node,projection,groups,labels,tables)
   IF node[1]=="P"
      node[2]:=LQHavingRef(node[2],projection,groups,labels,tables)
      node[3][2]:=LQHavingRef(node[3][2],projection,groups,labels,tables)
   ELSE
      LQResolveHaving(node[2],projection,groups,labels,tables)
      LQResolveHaving(node[3],projection,groups,labels,tables)
   ENDIF
   RETURN NIL

STATIC FUNCTION LQHavingTest(node,values)
   LOCAL lhs, rhs
   IF node[1]=="AND"
      RETURN LQHavingTest(node[2],values) .AND. LQHavingTest(node[3],values)
   ELSEIF node[1]=="OR"
      RETURN LQHavingTest(node[2],values) .OR. LQHavingTest(node[3],values)
   ENDIF
   lhs:=node[2]
   rhs:=node[3][2]
   IF lhs[1]=="H"
      lhs:={"L",values[lhs[2]],0}
   ENDIF
   IF rhs[1]=="H"
      rhs:={"L",values[rhs[2]],0}
   ENDIF
   RETURN LQCompareTest({lhs,node[3][1],rhs},{})

STATIC FUNCTION LQAggregatePlan(projection,groups,orders,labels,tables)
   LOCAL plan:={projection,groups,{=>},{},{},0}, i, j, item, field, idx, label
   FOR i:=1 TO Len(groups)
      groups[i]:=LQResolve(groups[i],tables)
      FOR j:=1 TO i-1
         IF groups[i][2]==groups[j][2] .AND. groups[i][3]==groups[j][3]
            Break("Duplicate GROUP BY field")
         ENDIF
      NEXT
      dbSelectArea(tables[groups[i][2]][3])
      IF !(FieldType(groups[i][3]) $ "CNDLT")
         Break("Unsupported GROUP BY field type")
      ENDIF
   NEXT
   FOR i:=1 TO Len(projection)
      item:=projection[i]
      IF item[1]=="A"
         IF (item[2]=="SUM" .OR. item[2]=="AVG")
            field:=item[3]
            dbSelectArea(tables[field[2]][3])
            IF FieldType(field[3])!="N"
               Break(item[2]+" requires a numeric field")
            ENDIF
         ENDIF
         AAdd(plan[5],0)
      ELSE
         idx:=LQGroupIndex(item,groups)
         IF idx==0
            Break("Selected fields must appear in GROUP BY")
         ENDIF
         AAdd(plan[5],idx)
      ENDIF
   NEXT
   FOR i:=1 TO Len(orders)
      field:=orders[i][1]
      idx:=0
      IF Len(labels)==Len(projection)
         FOR j:=1 TO Len(labels)
            label:=labels[j]
            IF !Empty(label) .AND. field[2]==label
               idx:=j
               EXIT
            ENDIF
         NEXT
      ENDIF
      IF idx>0
         orders[i][1]:={"O",idx,0}
      ELSE
         field:=LQResolve(field,tables)
         idx:=LQGroupIndex(field,groups)
         IF idx==0
            Break("Aggregate ORDER BY requires a group field or SELECT alias")
         ENDIF
         orders[i][1]:={"G",idx,0}
      ENDIF
   NEXT
   IF Len(groups)==0
      LQGroupEntry(plan,{})
   ENDIF
   RETURN plan

/* Push supported LETO one-table, INNER, LEFT, RIGHT and FULL JOIN aggregates
 * through LETO_DBEVAL. WHERE is compiled from the resolved SQL tree, and
 * GROUP BY states stay in the server variable store. Pending-write
 * transactions and unsupported expressions retain the
 * Harbour fallback. */
STATIC FUNCTION LQRemoteAggregate(tables,projection,joins,wheres,plan,orders,having,visible,stats,joined,aResult)
   LOCAL cGroup, cBlock, cFor, cKeyExpr, cGroupExpr, cNameExpr, cValue, cField, cJoin:=""
   LOCAL cCurrent, cCompare, cName, aItem, aVars, aVar, aEntry, aAcc
   LOCAL aGroupValues, hValues:={=>}, nArea, n, nDecimals, nZero, nRemoteRows, nGroupRows, aFinishPlan
   LOCAL cFinishBlock, bOldError, aTxOverlay:={}, cTxExprGroup:=""
   LOCAL lGrouped:=Len(plan[2])>0
   LOCAL lFull:=.F., cReverseJoin, cReverseFor, cPredicate:=""
   LOCAL lOuterOverlay:=.F., lReverseOnly:=.F., nScanArea, cJoinPart
   LOCAL cJoinType, cRequired:="", cFilter:=""
   LOCAL aLatePlan, nPivotArea


   IF Len(tables)<1 .OR. Len(joins)!=Len(tables)-1 .OR. Len(wheres)>1
      RETURN .F.
   ENDIF
   nArea:=tables[1][3]
   FOR n:=1 TO Len(tables)
      IF RDDNAME(tables[n][3])!="LETO" .OR. ;
         (n>1 .AND. !leto_SQLSameConnection(nArea,tables[n][3]))
         RETURN .F.
      ENDIF
   NEXT
   cGroup:="sqlagg_"+DToS(Date())+StrTran(Time(),":","")+"_"+ ;
      hb_ntos(hb_threadID())+"_"+hb_ntos(hb_RandomInt(1,999999999))
   IF joined
      aTxOverlay:=LETO_SQLTRANSACTIONOVERLAY(LQRemoteAreaList(tables))
      IF !HB_ISARRAY(aTxOverlay)
         RETURN .F.
      ENDIF
      IF Len(aTxOverlay)>0
         cTxExprGroup:=cGroup
      ENDIF
   ENDIF
   nPivotArea:=IIF(Len(tables)>1,tables[2][3],nArea)
   IF LQRemoteHasLateOuter(joins)
      aLatePlan:=LQRemoteLateOuterPlan(tables,joins,cTxExprGroup)
      IF !HB_ISARRAY(aLatePlan)
         RETURN .F.
      ENDIF
      cJoin:=aLatePlan[1]
      cReverseJoin:=aLatePlan[2]
      lFull:=aLatePlan[3]
      lReverseOnly:=aLatePlan[4]
      nPivotArea:=aLatePlan[5]
      cRequired:=aLatePlan[6]
      lOuterOverlay:=.T.
   ELSE
   FOR n:=1 TO Len(joins)
      aItem:=joins[n]
      IF n==1 .AND. aItem[4]=="RIGHT"
         lReverseOnly:=.T.
      ENDIF
      IF aItem[4] $ "LEFT|RIGHT|FULL" .AND. Len(wheres)>0
         lOuterOverlay:=.T.
      ENDIF
      IF Len(aTxOverlay)>0 .AND. aItem[4]!="INNER"
         IF !LQRemoteOverlayChain(joins)
            RETURN .F.
         ENDIF
         lOuterOverlay:=.T.
         IF n==1
            lReverseOnly:=aItem[4]=="RIGHT"
         ENDIF
      ENDIF
      IF aItem[4]=="FULL"
         IF Len(joins)!=1 .AND. (Len(aTxOverlay)==0 .OR. n!=1 .OR. !LQRemoteOverlayChain(joins))
            RETURN .F.
         ENDIF
         lFull:=.T.
      ENDIF
      IF !(aItem[4] $ "INNER|LEFT|RIGHT|FULL") .OR. aItem[1][1]!="F" .OR. aItem[3][1]!="F"
         RETURN .F.
      ENDIF
      IF Len(aTxOverlay)>0 .AND. Len(joins)>1 .AND. !LQRemoteChainJoinValid(aItem,n)
         RETURN .F.
      ENDIF
      cJoinType:=aItem[4]
      IF Len(joins)>1 .AND. cJoinType=="INNER"
         /* Apply the required match after all joined areas are positioned. */
         cJoinType:="LEFT"
         cRequired+=IIF(Empty(cRequired),""," .and. ")+"!"+Alias(tables[n+1][3])+"->(Eof())"
      ENDIF
      IF lReverseOnly .AND. n==1
         cJoin:="LEFT,"+Alias(nArea)+","+ ;
            LQRemoteValueExpr(aItem[1],tables,cTxExprGroup)+"=="+LQRemoteValueExpr(aItem[3],tables,cTxExprGroup)+ ;
            LQRemoteJoinAlive(nArea,cTxExprGroup,"LEFT")+";"
      ELSE
         cJoinPart:=IIF(lFull .AND. n==1,"LEFT",cJoinType)+","+Alias(tables[n+1][3])+","+ ;
            LQRemoteJoinCondition(aItem,tables,joins,cTxExprGroup)+ ;
            LQRemoteJoinAlive(tables[n+1][3],cTxExprGroup,IIF(lFull .AND. n==1,"LEFT",aItem[4]))+";"
         cJoin+=cJoinPart
         IF lFull .AND. n>1
            cReverseJoin+=cJoinPart
         ENDIF
      ENDIF
      IF lFull .AND. n==1
         cReverseJoin:="LEFT,"+Alias(nArea)+","+ ;
            LQRemoteValueExpr(aItem[1],tables,cTxExprGroup)+"=="+LQRemoteValueExpr(aItem[3],tables,cTxExprGroup)+ ;
            LQRemoteJoinAlive(nArea,cTxExprGroup,"LEFT")+";"
      ENDIF
   NEXT
   ENDIF
   nScanArea:=IIF(lReverseOnly,nPivotArea,nArea)
   cFor:=LQRemoteAreaAlive(nScanArea,cTxExprGroup)
   IF Len(wheres)==1
      IF wheres[1][1]!="EXPR"
         RETURN .F.
      ENDIF
      cPredicate:=LQRemotePredicate(wheres[1][2],tables,joins,cTxExprGroup)
      IF Empty(cPredicate)
         RETURN .F.
      ENDIF
      cFor+=" .and. ("+cPredicate+")"
   ENDIF
   IF lFull
      cReverseFor:=LQRemoteAreaAlive(nPivotArea,cTxExprGroup)+" .and. "+Alias(nArea)+"->(Eof())"
   ENDIF

   cGroupExpr:="{"
   FOR n:=1 TO Len(plan[2])
      aItem:=plan[2][n]
      IF aItem[1]!="F" .OR. aItem[2]<1 .OR. aItem[2]>Len(tables)
         RETURN .F.
      ENDIF
      dbSelectArea(tables[aItem[2]][3])
      IF FieldType(aItem[3]) $ "C"
         /* Avoid oversized generated variable names on unusually wide keys. */
         IF FieldLen(aItem[3])>128
            RETURN .F.
         ENDIF
      ENDIF
      IF n>1
         cGroupExpr+=","
      ENDIF
      cField:=LQRemoteSelectExpr(aItem,tables,joins,cTxExprGroup)
      IF Empty(cField)
         RETURN .F.
      ENDIF
      cGroupExpr+=cField
   NEXT
   cGroupExpr+="}"
   cKeyExpr:=IIF(lGrouped,"hb_StrToHex(hb_ValToExp("+cGroupExpr+"))","'S'")

   FOR n:=1 TO Len(projection)
      aItem:=projection[n]
      IF aItem[1]!="A"
         IF !lGrouped .OR. plan[5][n]==0
            RETURN .F.
         ENDIF
         LOOP
      ELSEIF !(aItem[2] $ "|COUNT|SUM|AVG|MIN|MAX|")
         RETURN .F.
      ENDIF
      IF aItem[3]!=NIL
         IF aItem[3][1]!="F" .OR. aItem[3][2]<1 .OR. aItem[3][2]>Len(tables)
            RETURN .F.
         ENDIF
         dbSelectArea(tables[aItem[3][2]][3])
         cField:=FieldType(aItem[3][3])
         IF aItem[2]=="SUM" .OR. aItem[2]=="AVG"
            IF cField!="N"
               RETURN .F.
            ENDIF
         ELSEIF aItem[2]=="MIN" .OR. aItem[2]=="MAX"
            IF !(cField $ "CNDL")
               RETURN .F.
            ENDIF
         ENDIF
      ELSEIF aItem[2]!="COUNT"
         RETURN .F.
      ENDIF
   NEXT

   cBlock:="{|| "
   cNameExpr:="'G'+"+cKeyExpr
   IF lGrouped
      cBlock+="LETO_VARSET('"+cGroup+"',"+cNameExpr+","+cGroupExpr+",3)"
      cBlock+=", LETO_VARINCR('"+cGroup+"','_R',3,1)"
      cBlock+=", LETO_VARINCR('"+cGroup+"','R'+"+cKeyExpr+",3,1)"
   ELSE
      cBlock+=".T."
   ENDIF
   FOR n:=1 TO Len(projection)
      aItem:=projection[n]
      IF aItem[1]!="A"
         LOOP
      ENDIF
      cNameExpr:="'C"+hb_ntos(n)+"'+"+cKeyExpr
      IF aItem[2]=="COUNT"
         IF aItem[3]==NIL
            cValue:="1"
         ELSE
            cField:=LQRemoteSelectExpr(aItem[3],tables,joins,cTxExprGroup)
            IF Empty(cField)
               RETURN .F.
            ENDIF
            cValue:="IIF("+cField+"==NIL,0,1)"
         ENDIF
         cBlock+=", LETO_VARINCR('"+cGroup+"',"+cNameExpr+",3,"+cValue+")"
      ELSEIF aItem[2]=="SUM" .OR. aItem[2]=="AVG"
         dbSelectArea(tables[aItem[3][2]][3])
         cField:=LQRemoteSelectExpr(aItem[3],tables,joins,cTxExprGroup)
         IF Empty(cField)
            RETURN .F.
         ENDIF
         nDecimals:=FieldDec(aItem[3][3])
         nZero:=0
         IF nDecimals>0
            nZero:=Val("0."+Replicate("0",nDecimals))
         ENDIF
         cValue:=IIF(aItem[2]=="SUM","'S","'A")+hb_ntos(n)+"'+"+cKeyExpr
         cBlock+=", LETO_VARSET('"+cGroup+"',"+cValue+",IIF(LETO_VARGET('"+cGroup+"',"+cValue+",NIL)==NIL,"+hb_ValToExp(nZero)+",LETO_VARGET('"+cGroup+"',"+cValue+",NIL)),3)"
         cBlock+=", LETO_VARINCR('"+cGroup+"',"+cValue+",3,IIF("+cField+"==NIL,0,"+cField+"))"
         cNameExpr:="'N"+hb_ntos(n)+"'+"+cKeyExpr
         cBlock+=", LETO_VARINCR('"+cGroup+"',"+cNameExpr+",3,IIF("+cField+"==NIL,0,1))"
      ELSE
         dbSelectArea(tables[aItem[3][2]][3])
         cField:=LQRemoteSelectExpr(aItem[3],tables,joins,cTxExprGroup)
         IF Empty(cField)
            RETURN .F.
         ENDIF
         cNameExpr:=IIF(aItem[2]=="MIN","'M","'X")+hb_ntos(n)+"'+"+cKeyExpr
         cCurrent:="LETO_VARGET('"+cGroup+"',"+cNameExpr+",NIL)"
         cCompare:=IIF(FieldType(aItem[3][3])=="C","RTrim("+cField+")","("+cField+")")+ ;
            IIF(aItem[2]=="MIN","<",">")+IIF(FieldType(aItem[3][3])=="C","RTrim("+cCurrent+")","("+cCurrent+")")
         cBlock+=", LETO_VARINCR('"+cGroup+"','N"+hb_ntos(n)+"'+"+cKeyExpr+",3,IIF("+cField+"==NIL,0,1))"
         cBlock+=", IIF("+cField+"==NIL,.T.,LETO_VARSET('"+cGroup+"',"+cNameExpr+",IIF("+cCurrent+"==NIL,"+cField+",IIF("+cCompare+","+cField+","+cCurrent+")),3))"
      ENDIF
   NEXT
   cBlock+=", .T.}"

   IF lFull .OR. lOuterOverlay .OR. !Empty(cRequired)
      cFilter:=cRequired
      IF !Empty(cPredicate)
         cFilter+=IIF(Empty(cFilter),""," .and. ")+"("+cPredicate+")"
      ENDIF
      IF !Empty(cFilter)
         /* Apply WHERE after the join has positioned both work areas. */
         cBlock:="{|| IIF("+cFilter+",Eval("+cBlock+"),.T.)}"
         cFor:=LQRemoteAreaAlive(nScanArea,cTxExprGroup)
      ENDIF
   ENDIF

   IF !lGrouped
      IF !LETO_VARSET(cGroup,"GS",{"G"},3)
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
      FOR n:=1 TO Len(projection)
         aItem:=projection[n]
         IF aItem[1]!="A"
            LOOP
         ENDIF
         cName:=IIF(aItem[2]=="COUNT","C",IIF(aItem[2]=="AVG","A", ;
            IIF(aItem[2]=="MIN","M",IIF(aItem[2]=="MAX","X","S"))))+hb_ntos(n)+"S"
         nZero:=0
         IF aItem[2]=="SUM" .OR. aItem[2]=="AVG"
            dbSelectArea(tables[aItem[3][2]][3])
            nDecimals:=FieldDec(aItem[3][3])
            IF nDecimals>0
               nZero:=Val("0."+Replicate("0",nDecimals))
            ENDIF
         ENDIF
         IF aItem[2]=="COUNT" .OR. aItem[2]=="SUM" .OR. aItem[2]=="AVG"
            IF !LETO_VARSET(cGroup,cName,nZero,3)
               LETO_VARDEL(cGroup)
               RETURN .F.
            ENDIF
         ENDIF
         IF aItem[2]=="SUM" .OR. aItem[2]=="AVG" .OR. aItem[2]=="MIN" .OR. aItem[2]=="MAX"
            IF !LETO_VARSET(cGroup,"N"+hb_ntos(n)+"S",0,3)
               LETO_VARDEL(cGroup)
               RETURN .F.
            ENDIF
         ENDIF
      NEXT
   ELSEIF !LETO_VARSET(cGroup,"_R",0,3)
      LETO_VARDEL(cGroup)
      RETURN .F.
   ENDIF
   aFinishPlan:={projection,plan[2],plan[5],orders,having,visible}
   IF !LETO_VARSET(cGroup,"_P",aFinishPlan,3)
      LETO_VARDEL(cGroup)
      RETURN .F.
   ENDIF
   IF !Empty(cTxExprGroup)
      IF !LQRemoteTxStore(cGroup,aTxOverlay)
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
   ENDIF


   dbSelectArea(nScanArea)
   dbGoTop()
   bOldError:=ErrorBlock({|oError| Break(oError)})
   BEGIN SEQUENCE
      IF !Eof()
         /* DBEVAL may return NIL when a valid FOR expression matches no rows.
          * The seeded scalar values and group row counter distinguish that case
          * from an incomplete grouped variable set below. */
         LETO_DBEVAL(cBlock,cFor,NIL,NIL,NIL,.F.,.F.,.F.,.F.,.F.,cJoin)
      ENDIF
      IF lFull
         dbSelectArea(nPivotArea)
         dbGoTop()
         IF !Eof()
            LETO_DBEVAL(cBlock,cReverseFor,NIL,NIL,NIL,.F.,.F.,.F.,.F.,.F.,cReverseJoin)
         ENDIF
      ENDIF
   RECOVER
      LETO_VARDEL(cGroup)
      ErrorBlock(bOldError)
      RETURN .F.
   END SEQUENCE
   ErrorBlock(bOldError)
   /* Finalize HAVING, projection and ORDER BY where the group states live.
    * Older servers may lack this helper; preserve their aggregate fallback. */
   dbSelectArea(nScanArea)
   dbGoTop()
   IF Eof() .AND. lFull
      dbSelectArea(nPivotArea)
      dbGoTop()
   ENDIF
   IF !Eof()
      IF joined .AND. !lGrouped .AND. Len(having)==0 .AND. Len(orders)==0
         cFinishBlock:=LQRemoteScalarFinish(cGroup,projection)
      ENDIF
      IF Empty(cFinishBlock)
         cFinishBlock:="{|| LETO_SQLAGGFINISH("+hb_ValToExp(cGroup)+") }"
      ENDIF
      bOldError:=ErrorBlock({|oError| Break(oError)})
      BEGIN SEQUENCE
         LETO_DBEVAL(cFinishBlock,NIL,NIL,1,1,.F.,.F.,.F.,.F.,.F.)
         aResult:=LETO_VARGET(cGroup,"_RESULT")
      RECOVER
         aResult:=NIL
      END SEQUENCE
      ErrorBlock(bOldError)
      IF HB_ISARRAY(aResult)
         stats[2]:=0
         stats[3]:=0
         stats[4]:=1
         LETO_VARDEL(cGroup)
         RETURN .T.
      ENDIF
   ENDIF
   aVars:=LETO_VARGETLIST(cGroup,0)
   IF !HB_ISARRAY(aVars)
      LETO_VARDEL(cGroup)
      RETURN .F.
   ENDIF
   FOR EACH aVar IN aVars
      hValues[aVar[1]]:=aVar[2]
   NEXT
   IF lGrouped
      nRemoteRows:=hb_HGetDef(hValues,"_R",NIL)
      IF nRemoteRows==NIL
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
      nGroupRows:=0
   ENDIF
   FOR EACH aVar IN aVars
      IF Left(aVar[1],1)!="G"
         LOOP
      ENDIF
      aGroupValues:=aVar[2]
      IF !HB_ISARRAY(aGroupValues) .OR. (lGrouped .AND. Len(aGroupValues)!=Len(plan[2]))
         LETO_VARDEL(cGroup)
         RETURN .F.
      ENDIF
      aEntry:=LQGroupEntry(plan,IIF(lGrouped,aGroupValues,{}))
      cName:=SubStr(aVar[1],2)
      IF lGrouped
         nGroupRows+=hb_HGetDef(hValues,"R"+cName,0)
      ENDIF
      FOR n:=1 TO Len(projection)
         aItem:=projection[n]
         IF aItem[1]!="A"
            LOOP
         ENDIF
         aAcc:=aEntry[2][n]
         DO CASE
         CASE aItem[2]=="COUNT"
            aAcc[1]:=hb_HGetDef(hValues,"C"+hb_ntos(n)+cName,0)
         CASE aItem[2]=="SUM" .OR. aItem[2]=="AVG"
            aAcc[1]:=hb_HGetDef(hValues,"N"+hb_ntos(n)+cName,0)
            aAcc[2]:=hb_HGetDef(hValues,IIF(aItem[2]=="AVG","A","S")+hb_ntos(n)+cName,NIL)
         CASE aItem[2]=="MIN"
            IF hb_HGetDef(hValues,"N"+hb_ntos(n)+cName,0)>0 .AND. ;
               !hb_HHasKey(hValues,"M"+hb_ntos(n)+cName)
               LETO_VARDEL(cGroup)
               RETURN .F.
            ENDIF
            aAcc[3]:=hb_HGetDef(hValues,"M"+hb_ntos(n)+cName,NIL)
         OTHERWISE
            IF hb_HGetDef(hValues,"N"+hb_ntos(n)+cName,0)>0 .AND. ;
               !hb_HHasKey(hValues,"X"+hb_ntos(n)+cName)
               LETO_VARDEL(cGroup)
               RETURN .F.
            ENDIF
            aAcc[4]:=hb_HGetDef(hValues,"X"+hb_ntos(n)+cName,NIL)
         ENDCASE
      NEXT
   NEXT
   IF lGrouped .AND. nGroupRows!=nRemoteRows
      LETO_VARDEL(cGroup)
      RETURN .F.
   ENDIF
   stats[2]:=0
   stats[3]:=0
   LETO_VARDEL(cGroup)
   RETURN .T.

STATIC FUNCTION LQRemoteScalarFinish(cGroup,projection)
   LOCAL cValues:="", cCount, cValue, aItem, n
   FOR n:=1 TO Len(projection)
      aItem:=projection[n]
      IF aItem[1]!="A"
         RETURN ""
      ENDIF
      cCount:="'N"+hb_ntos(n)+"S'"
      DO CASE
      CASE aItem[2]=="COUNT"
         cValue:="LETO_VARGET("+hb_ValToExp(cGroup)+",'C"+hb_ntos(n)+"S')"
      CASE aItem[2]=="SUM"
         cValue:="IIF(LETO_VARGET("+hb_ValToExp(cGroup)+","+cCount+")>0,"+ ;
            "LETO_VARGET("+hb_ValToExp(cGroup)+",'S"+hb_ntos(n)+"S'),NIL)"
      CASE aItem[2]=="AVG"
         cValue:="IIF(LETO_VARGET("+hb_ValToExp(cGroup)+","+cCount+")>0,"+ ;
            "LETO_VARGET("+hb_ValToExp(cGroup)+",'A"+hb_ntos(n)+"S')/LETO_VARGET("+ ;
            hb_ValToExp(cGroup)+","+cCount+"),NIL)"
      CASE aItem[2]=="MIN"
         cValue:="IIF(LETO_VARGET("+hb_ValToExp(cGroup)+","+cCount+")>0,"+ ;
            "LETO_VARGET("+hb_ValToExp(cGroup)+",'M"+hb_ntos(n)+"S'),NIL)"
      CASE aItem[2]=="MAX"
         cValue:="IIF(LETO_VARGET("+hb_ValToExp(cGroup)+","+cCount+")>0,"+ ;
            "LETO_VARGET("+hb_ValToExp(cGroup)+",'X"+hb_ntos(n)+"S'),NIL)"
      OTHERWISE
         RETURN ""
      ENDCASE
      IF n>1
         cValues+=","
      ENDIF
      cValues+=cValue
   NEXT
   RETURN "{|| LETO_VARSET("+hb_ValToExp(cGroup)+",'_RESULT',{{{"+cValues+"},{}}},3) }"

/* Compile only resolved field references and Harbour literals. No SQL text is
 * copied into the macro sent to LETO_DBEVAL. */
STATIC FUNCTION LQRemotePredicate(node,tables,joins,cTxGroup)
   LOCAL cLeft,cRight,cType,cOp,cNullGuard:=""
   IF node[1]=="AND" .OR. node[1]=="OR"
      cLeft:=LQRemotePredicate(node[2],tables,joins,cTxGroup)
      cRight:=LQRemotePredicate(node[3],tables,joins,cTxGroup)
      IF Empty(cLeft) .OR. Empty(cRight)
         RETURN ""
      ENDIF
      RETURN "("+cLeft+") ."+node[1]+". ("+cRight+")"
   ENDIF
   cLeft:=LQRemoteSelectExpr(node[2],tables,joins,cTxGroup)
   IF Empty(cLeft)
      RETURN ""
   ENDIF
   IF node[3][1]=="IS NULL"
      RETURN "("+cLeft+"==NIL)"
   ELSEIF node[3][1]=="IS NOT NULL"
      RETURN "("+cLeft+"!=NIL)"
   ENDIF
   IF (node[2][1]=="L" .AND. node[2][2]==NIL) .OR. ;
      (node[3][2][1]=="L" .AND. node[3][2][2]==NIL)
      RETURN ".F."
   ENDIF
   cRight:=LQRemoteSelectExpr(node[3][2],tables,joins,cTxGroup)
   IF Empty(cRight)
      RETURN ""
   ENDIF
   cType:=LQRemoteValueType(node[2],tables)
   IF cType!=LQRemoteValueType(node[3][2],tables)
      RETURN ".F."
   ENDIF
   IF !(cType $ "CNDL")
      RETURN ""
   ENDIF
   IF Left(cLeft,4)=="IIF(" .OR. Left(cRight,4)=="IIF("
      cNullGuard:=cLeft+"==NIL .OR. "+cRight+"==NIL"
   ENDIF
   IF cType=="C"
      cLeft:="RTrim("+cLeft+")"
      cRight:="RTrim("+cRight+")"
   ENDIF
   cOp:=node[3][1]
   IF cOp=="="
      cOp:="=="
   ELSEIF cOp=="<>" .OR. cOp=="!="
      cOp:="!="
   ENDIF
   IF !Empty(cNullGuard)
      RETURN "IIF("+cNullGuard+",.F.,("+cLeft+cOp+cRight+"))"
   ENDIF
   RETURN "("+cLeft+cOp+cRight+")"

STATIC FUNCTION LQRemoteValueExpr(op,tables,cTxGroup)
   LOCAL xValue, cAlias, cExpr
   IF op[1]=="F"
      dbSelectArea(tables[op[2]][3])
      cAlias:=Alias()
      cExpr:=cAlias+"->"+AllTrim(FieldName(op[3]))
      IF !Empty(cTxGroup)
         cExpr:="LETO_SQLTXFIELD("+hb_ValToExp(cTxGroup)+","+hb_ValToExp(cAlias)+","+ ;
            cAlias+"->(RecNo()),"+hb_ntos(op[3])+","+cAlias+"->(Select()))"
      ENDIF
      RETURN cExpr
   ENDIF
   xValue:=op[2]
   IF xValue==NIL
      RETURN "NIL"
   ENDIF
   IF !(ValType(xValue) $ "CNDL")
      RETURN ""
   ENDIF
   IF ValType(xValue)=="D"
      /* Keep remote macro date literals portable across the server parser. */
      RETURN "SToD("+hb_ValToExp(DToS(xValue))+")"
   ENDIF
   RETURN hb_ValToExp(xValue)

STATIC FUNCTION LQRemoteSelectExpr(op,tables,joins,cTxGroup)
   LOCAL cExpr, cAlias, lNullable:=.F., nJoin
   cExpr:=LQRemoteValueExpr(op,tables,cTxGroup)
   IF op[1]!="F"
      RETURN cExpr
   ENDIF
   FOR nJoin:=1 TO Len(joins)
      IF (op[2]==nJoin+1 .AND. joins[nJoin][4] $ "LEFT|FULL") .OR. ;
         (op[2]<=nJoin .AND. joins[nJoin][4] $ "RIGHT|FULL")
         lNullable:=.T.
         EXIT
      ENDIF
   NEXT
   IF lNullable
      cAlias:=Alias(tables[op[2]][3])
      RETURN "IIF("+cAlias+"->(Eof()),NIL,"+cExpr+")"
   ENDIF
   RETURN cExpr

STATIC FUNCTION LQRemoteValueType(op,tables)
   IF op[1]=="F"
      dbSelectArea(tables[op[2]][3])
      RETURN FieldType(op[3])
   ENDIF
   IF op[2]==NIL
      RETURN "U"
   ENDIF
   RETURN ValType(op[2])

STATIC FUNCTION LQAggregateAdd(plan,tables)
   LOCAL values:={}, entry, i, item, acc, value
   FOR i:=1 TO Len(plan[2])
      AAdd(values,LQValue(plan[2][i],tables))
   NEXT
   entry:=LQGroupEntry(plan,values)
   FOR i:=1 TO Len(plan[1])
      item:=plan[1][i]
      IF item[1]=="A"
         acc:=entry[2][i]
         IF item[3]==NIL
            value:=1
         ELSE
            value:=LQValue(item[3],tables)
         ENDIF
         IF value!=NIL
            acc[1]++
            DO CASE
            CASE item[2]=="SUM" .OR. item[2]=="AVG"
               acc[2]+=value
            CASE item[2]=="MIN"
               IF acc[3]==NIL .OR. LQCmp(value,acc[3])<0
                  acc[3]:=value
               ENDIF
            CASE item[2]=="MAX"
               IF acc[4]==NIL .OR. LQCmp(value,acc[4])>0
                  acc[4]:=value
               ENDIF
            ENDCASE
         ENDIF
      ENDIF
   NEXT
   RETURN NIL

STATIC FUNCTION LQAggregateFinish(plan,orders,having,visible)
   LOCAL rows:={}, entry, vals, sort, i, item, acc, value, ref
   FOR EACH entry IN plan[4]
      vals:={}
      sort:={}
      FOR i:=1 TO Len(plan[1])
         item:=plan[1][i]
         acc:=entry[2][i]
         IF item[1]!="A"
            value:=entry[1][plan[5][i]]
         ELSE
            DO CASE
            CASE item[2]=="COUNT"
               value:=acc[1]
            CASE item[2]=="SUM"
               value:=IIF(acc[1]==0,NIL,acc[2])
            CASE item[2]=="AVG"
               value:=NIL
               IF acc[1]>0
                  value:=acc[2]/acc[1]
               ENDIF
            CASE item[2]=="MIN"
               value:=acc[3]
            OTHERWISE
               value:=acc[4]
            ENDCASE
         ENDIF
         AAdd(vals,value)
      NEXT
      IF Len(having)>0
         IF !LQHavingTest(having[1],vals)
            LOOP
         ENDIF
      ENDIF
      FOR i:=1 TO Len(orders)
         ref:=orders[i][1]
         AAdd(sort,IIF(ref[1]=="O",vals[ref[2]],entry[1][ref[2]]))
      NEXT
      ASize(vals,visible)
      AAdd(rows,{vals,sort})
   NEXT
   RETURN rows

/* Emit unmatched right rows after the corresponding left-prefix scan.
 * Earlier outer joins are completed first, so chained joins see their rows. */
/* Push only table-local predicates through inner joins. Outer joins retain
 * their original evaluation order and null extension semantics. */
STATIC FUNCTION LQPrepareFilters(aTables,aJoins,aWheres)
   LOCAL nIndex
   IF Len(aJoins)==0 .OR. Len(aWheres)==0
      RETURN NIL
   ENDIF
   FOR nIndex:=1 TO Len(aJoins)
      IF aJoins[nIndex][4]!="INNER"
         RETURN NIL
      ENDIF
   NEXT
   FOR nIndex:=1 TO Len(aTables)
      IF Len(aTables[nIndex])<10
         AAdd(aTables[nIndex],{})
      ELSE
         aTables[nIndex][10]:={}
      ENDIF
   NEXT
   FOR nIndex:=1 TO Len(aWheres)
      IF aWheres[nIndex][1]=="EXPR"
         LQDistributeFilter(aWheres[nIndex][2],aTables)
      ENDIF
   NEXT
   RETURN NIL

STATIC FUNCTION LQDistributeFilter(aNode,aTables)
   LOCAL nTable
   IF aNode[1]=="AND"
      LQDistributeFilter(aNode[2],aTables)
      LQDistributeFilter(aNode[3],aTables)
   ELSE
      nTable:=LQPredicateTable(aNode)
      IF nTable>0
         AAdd(aTables[nTable][10],aNode)
      ENDIF
   ENDIF
   RETURN NIL

/* Zero means a literal, minus one means more than one source. */
STATIC FUNCTION LQPredicateTable(aNode)
   LOCAL nLeft,nRight
   IF aNode[1]=="P"
      nLeft:=IIF(aNode[2][1]=="F",aNode[2][2],0)
      nRight:=IIF(aNode[3][2][1]=="F",aNode[3][2][2],0)
   ELSE
      nLeft:=LQPredicateTable(aNode[2])
      nRight:=LQPredicateTable(aNode[3])
   ENDIF
   IF nLeft<0 .OR. nRight<0 .OR. (nLeft>0 .AND. nRight>0 .AND. nLeft!=nRight)
      RETURN -1
   ENDIF
   RETURN Max(nLeft,nRight)

STATIC FUNCTION LQExecute(tables,sel,joins,wheres,orders,rows,stats,aggregate,lCapture)
   LOCAL i,j,t,oldNull
   LQPrepareFilters(tables,joins,wheres)
   LQWalk(1,tables,sel,joins,wheres,orders,rows,stats,lCapture==.T.,aggregate)
   FOR i:=2 TO Len(tables)
      IF ASCan({"RIGHT","FULL"},joins[i-1][4])==0
         LOOP
      ENDIF
      t:=tables[i]
      oldNull:={}
      FOR j:=1 TO i-1
         AAdd(oldNull,tables[j][8])
         tables[j][8]:=.T.
      NEXT
      dbSelectArea(t[3])
      OrdSetFocus(0)
      dbGoTop()
      DO WHILE !Eof()
         IF !Deleted() .AND. !hb_HHasKey(t[9],RecNo())
            LQWalk(i+1,tables,sel,joins,wheres,orders,rows,stats,lCapture==.T.,aggregate)
         ENDIF
         dbSelectArea(t[3])
         dbSkip()
      ENDDO
      FOR j:=1 TO i-1
         tables[j][8]:=oldNull[j]
      NEXT
   NEXT
   RETURN NIL

STATIC FUNCTION LQWalk(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
   LOCAL t, i, j, ok, vals, sort, refs, values, value
   IF depth>Len(tables)
      FOR i:=1 TO Len(wheres)
         IF ! LQTest(wheres[i],tables)
            RETURN NIL
         ENDIF
      NEXT
      IF ValType(aggregate)=="A"
         LQAggregateAdd(aggregate,tables)
         RETURN NIL
      ENDIF
      IF Len(rows)>=100000
         Break("SQL result exceeds 100000 rows")
      ENDIF
      vals:={}
      sort:={}
      FOR i:=1 TO Len(sel)
         AAdd(vals,LQValue(sel[i],tables))
      NEXT
      FOR i:=1 TO Len(orders)
         AAdd(sort,LQValue(orders[i][1],tables))
      NEXT
      IF lCapture==.T.
         refs:={}
         FOR i:=1 TO Len(tables)
            /* An outer-join row has no physical record on this side. */
            IF tables[i][8]
               AAdd(refs,{0,NIL})
               LOOP
            ENDIF
            dbSelectArea(tables[i][3])
            values:={}
            FOR j:=1 TO FCount()
               value:=FieldGet(j)
               stats[4]+=16
               IF ValType(value)$"CM"
                  stats[4]+=Len(value)
               ENDIF
               IF stats[4]>67108864
                  Break("SQL cursor snapshot exceeds 64 MiB")
               ENDIF
               AAdd(values,value)
            NEXT
            AAdd(refs,{RecNo(),values})
         NEXT
         AAdd(rows,{vals,sort,refs})
      ELSE
         AAdd(rows,{vals,sort})
      ENDIF
      RETURN NIL
   ENDIF
   t:=tables[depth]
   ok:=LQWalkRows(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
   IF depth>1 .AND. !ok .AND. ASCan({"LEFT","FULL"},joins[depth-1][4])>0
      t[8]:=.T.
      LQWalk(depth+1,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
      t[8]:=.F.
   ENDIF
   RETURN NIL

/* A match is determined by ON before WHERE or any subsequent join. */
STATIC FUNCTION LQWalkMatch(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
   LOCAL t, nFilter
   IF depth>1 .AND. !LQTest(joins[depth-1],tables)
      RETURN .F.
   ENDIF
   t:=tables[depth]
   IF Len(t)>=10
      FOR nFilter:=1 TO Len(t[10])
         IF !LQEvalPredicate(t[10][nFilter],tables)
            RETURN .F.
         ENDIF
      NEXT
   ENDIF
   IF depth>1 .AND. ASCan({"RIGHT","FULL"},joins[depth-1][4])>0
      t:=tables[depth]
      dbSelectArea(t[3])
      IF Len(t[9])>=100000 .AND. !hb_HHasKey(t[9],RecNo())
         Break("Outer join exceeds 100000 matched right rows")
      ENDIF
      t[9][RecNo()]:=.T.
   ENDIF
   LQWalk(depth+1,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
   RETURN .T.

STATIC FUNCTION LQWalkRows(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
   LOCAL t:=tables[depth], area:=t[3], i, key:=NIL, indexed:=.F., ok
   LOCAL lookup, matches, matched:=.F.
   dbSelectArea(area)
   /* CDX on the server does not contain buffered key changes. */
   IF depth>1 .AND. (t[4]==0 .OR. leto_ConnectionInTransaction()) .AND. ;
      FieldType(t[5]) $ "CNDL"
      IF t[7]==NIL
         t[7]:=LQBuildLookup(t,stats)
      ENDIF
      lookup:=t[7]
      IF ValType(lookup)=="H"
         key:=LQValue(t[6],tables)
         dbSelectArea(area)
         IF ValType(key)!=FieldType(t[5])
            RETURN .F.
         ENDIF
         key:=LQHashKey(key)
         IF key==NIL .OR. ! hb_HHasKey(lookup,key)
            RETURN .F.
         ENDIF
         matches:=lookup[key]
         FOR EACH i IN matches
            dbSelectArea(area)
            dbGoTo(i)
            IF ! Eof() .AND. ! Deleted()
               stats[3]++
               IF LQWalkMatch(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
                  matched:=.T.
               ENDIF
            ENDIF
         NEXT
         RETURN matched
      ENDIF
   ENDIF
   IF t[4]>0 .AND. ! leto_ConnectionInTransaction()
      key:=LQValue(t[6],tables)
      dbSelectArea(area)
      OrdSetFocus(t[4])
      /* Only seek compatible scalar keys. String keys are padded to field width. */
      IF ValType(key)==FieldType(t[5])
         IF ValType(key)=="C"
            key:=PadR(RTrim(key),FieldLen(t[5]))
         ENDIF
         indexed:=.T.
         stats[1]++
         ok:=dbSeek(key,.F.)
      ENDIF
   ENDIF
   IF ! indexed
      dbSelectArea(area)
      stats[2]++
      dbGoTop()
   ENDIF
   DO WHILE .T.
      dbSelectArea(area)
      IF Eof()
         EXIT
      ENDIF
      IF indexed
         IF ! ok .OR. LQCmp(FieldGet(t[5]),key)!=0
            EXIT
         ENDIF
      ENDIF
      IF ! Deleted()
         stats[3]++
         IF LQWalkMatch(depth,tables,sel,joins,wheres,orders,rows,stats,lCapture,aggregate)
            matched:=.T.
         ENDIF
      ENDIF
      dbSelectArea(area)
      dbSkip()
   ENDDO
   RETURN matched

STATIC FUNCTION LQLess(a,b,orders)
   LOCAL i,n
   FOR i:=1 TO Len(orders)
      n:=LQCmp(a[i],b[i])
      IF n!=0
         RETURN iif(orders[i][2],n<0,n>0)
      ENDIF
   NEXT
   RETURN .F.

/* Hold the managed directory lock while reading local SQL or DBFCDX data.
 * Close all opened work areas before ending the read. */
FUNCTION leto_LocalSQLReadBegin(cFile,cError)
   RETURN leto_LocalTxInit(cFile,@cError,.T.)

FUNCTION leto_LocalSQLReadEnd(cError)
   RETURN leto_LocalTxEnd(.F.,@cError,.T.)

/* SQL writes use a transaction on the current LETO connection, or an
 * explicitly managed local DBFCDX file. A failed enlisted write marks the
 * caller's transaction rollback-only. Parameters are positional values.
 * Returns the affected count or NIL on error. An uncertain commit has NIL
 * nAffected. */
FUNCTION leto_SQLExec(cSql,aParams,cError,nAffected,aLocal)
   LOCAL s:={ {},1 }, tables:={}, assignments:={}, wheres:={}, opened:={}
   LOCAL name, op, fields:={}, vals:={}, t, i, j, field, value, row, rec
   LOCAL oldArea:=Select(), oldError:=ErrorBlock({|e| Break(e)})
   LOCAL address, err, own:=.F., joined:=.F., started:=.F.
   LOCAL committing:=.F., success:=.F., count:=0, used:={}
   LOCAL localMode:=ValType(aLocal)=="A", localActive:=.F., localFile, localError, indexFile, localDriver:="DBFCDX", indexExt:=".cdx"
   LOCAL extraIndexes:={}, indexPath, indexPos, orderCount, batchArea:=0
   LOCAL localCloseFailed:=.F.
   cError:=""
   nAffected:=0
   BEGIN SEQUENCE
      IF t_aLocalSession!=NIL .AND. t_lLocalRollback
         Break("Local transaction is rollback-only")
      ENDIF
      IF ! HB_ISSTRING(cSql) .OR. Len(cSql)>65536
         Break("Invalid SQL text")
      ENDIF
      IF aLocal!=NIL .AND. !localMode
         Break("Local SQL requires { table, path, 'DBFCDX_EXCLUSIVE' }")
      ENDIF
      IF localMode
         IF (Len(aLocal)!=3 .AND. Len(aLocal)!=4) .OR. ValType(aLocal[1])!="C" .OR. ;
            ValType(aLocal[2])!="C" .OR. ;
            !(aLocal[3]=="DBFCDX_EXCLUSIVE" .OR. aLocal[3]=="DBFNTX_EXCLUSIVE")
            Break("Local SQL requires DBFCDX_EXCLUSIVE or DBFNTX_EXCLUSIVE")
         ENDIF
         IF aLocal[3]=="DBFNTX_EXCLUSIVE"
            localDriver:="DBFNTX"
            indexExt:=".ntx"
         ENDIF
         IF Len(aLocal)==4
            IF localDriver!="DBFNTX" .OR. ValType(aLocal[4])!="A"
               Break("Additional indexes require DBFNTX_EXCLUSIVE and an array of paths")
            ENDIF
            IF Len(aLocal[4])>4
               Break("At most four additional NTX indexes are supported")
            ENDIF
         ENDIF
         IF leto_ConnectionInTransaction()
            Break("Local SQL cannot join a LETO transaction")
         ENDIF
      ELSE
         address:=leto_GetCurrentConnection()
         IF Empty(address)
            Break("An active LETO connection is required for SQL writes")
         ENDIF
         joined:=leto_ConnectionInTransaction()
         IF joined .AND. ! leto_SQLCanJoin()
            Break("The active LETO transaction cannot accept SQL")
         ENDIF
      ENDIF
      IF t_aLocalBatch!=NIL
         IF ! localMode
            Break("The local batch accepts only enlisted local tables")
         ENDIF
         FOR i:=1 TO Len(t_aLocalBatch)
            IF Upper(aLocal[1])==t_aLocalBatch[i][1] .AND. ;
               (aLocal[2]==t_aLocalBatch[i][2] .OR. aLocal[2]==t_aLocalBatch[i][6]) .AND. ;
               localDriver==t_aLocalBatch[i][4] .AND. Len(aLocal)==3
               batchArea:=t_aLocalBatch[i][3]
               EXIT
            ENDIF
         NEXT
         IF batchArea==0
            Break("Table is not enlisted in the local batch")
         ENDIF
      ENDIF
      s[1]:=LQTokens(cSql,aParams)
      op:=LQWord(s)
      DO CASE
      CASE op=="UPDATE"
         name:=LQWord(s)
         LQNeed(s,"SET")
         DO WHILE .T.
            AAdd(fields,LQWord(s))
            LQNeed(s,"=")
            AAdd(vals,LQOperand(s))
            IF LQPeek(s)!=","
               EXIT
            ENDIF
            s[2]++
         ENDDO
      CASE op=="INSERT"
         LQNeed(s,"INTO")
         name:=LQWord(s)
         LQNeed(s,"(")
         DO WHILE .T.
            AAdd(fields,LQWord(s))
            IF LQPeek(s)!=","
               EXIT
            ENDIF
            s[2]++
         ENDDO
         LQNeed(s,")")
         LQNeed(s,"VALUES")
         LQNeed(s,"(")
         DO WHILE .T.
            AAdd(vals,LQOperand(s))
            IF LQPeek(s)!=","
               EXIT
            ENDIF
            s[2]++
         ENDDO
         LQNeed(s,")")
         IF Len(fields)!=Len(vals)
            Break("INSERT field and value counts differ")
         ENDIF
      CASE op=="DELETE"
         LQNeed(s,"FROM")
         name:=LQWord(s)
      OTHERWISE
         Break("Only UPDATE, INSERT and DELETE are supported")
      ENDCASE
      IF "." $ name
         Break("Expected a simple table name")
      ENDIF
      IF op!="INSERT" .AND. LQPeek(s)=="WHERE"
         s[2]++
         AAdd(wheres,{"EXPR",LQPredicateOr(s,{0},0),NIL})
      ENDIF
      IF LQPeek(s)==";"
         s[2]++
      ENDIF
      IF ! Empty(LQPeek(s))
         Break("Unsupported SQL near "+LQPeek(s))
      ENDIF
      t:={name,name,0,0,0,NIL}
      AAdd(tables,t)
      IF localMode .AND. Upper(aLocal[1])!=name
         Break("Local SQL table mapping does not match "+name)
      ENDIF
      IF localMode .AND. batchArea==0
         IF Upper(aLocal[1])!=name
            Break("Local SQL table mapping does not match "+name)
         ENDIF
         localFile:=leto_LocalTxInit(aLocal[2],@localError,.F.,.T.)
         IF localFile==NIL
            Break(localError)
         ENDIF
         localActive:=.T.
         IF Len(aLocal)==4
            FOR indexPos:=1 TO Len(aLocal[4])
               IF ValType(aLocal[4][indexPos])!="C"
                  Break("Invalid NTX path")
               ENDIF
               indexPath:=leto_LocalTxAddIndex(aLocal[4][indexPos])
               IF indexPath==NIL
                  Break("Invalid, duplicate or unsupported NTX path")
               ENDIF
               AAdd(extraIndexes,indexPath)
            NEXT
         ENDIF
         address:={{name,leto_LocalTxPath(localFile),localDriver}}
      ENDIF
      IF batchArea>0
         t[3]:=batchArea
         dbSelectArea(batchArea)
      ELSE
         LQOpen(t,address,opened,.T.,joined,used,op=="INSERT")
      ENDIF
      dbSelectArea(t[3])
      IF localMode .AND. batchArea==0
         IF ! FLock()
            Break("Cannot acquire exclusive DBFCDX file lock")
         ENDIF
         indexFile:=Left(localFile,Len(localFile)-4)+indexExt
         IF ! File(indexFile)
            indexFile:=Left(localFile,Len(localFile)-4)+Upper(indexExt)
         ENDIF
         IF File(indexFile) .AND. OrdCount()==0
            OrdListAdd(leto_LocalTxPath(indexFile))
            IF OrdCount()==0
               Break("Cannot open local index")
            ENDIF
         ENDIF
         FOR indexPos:=1 TO Len(extraIndexes)
            orderCount:=OrdCount()
            OrdListAdd(leto_LocalTxPath(extraIndexes[indexPos]))
            IF OrdCount()!=orderCount+1
               Break("Cannot open additional NTX index")
            ENDIF
         NEXT
         IF ! leto_LocalTxSeal()
            Break("Cannot seal local SQL recovery journal")
         ENDIF
         /* Scan physical records so updates to an index key cannot move
          * the current row ahead of or behind the scan. Keep the CDX open. */
         OrdSetFocus(0)
      ENDIF
      FOR i:=1 TO Len(fields)
         field:=FieldPos(fields[i])
         IF field==0
            Break("Unknown field "+fields[i])
         ENDIF
         FOR j:=1 TO Len(assignments)
            IF assignments[j][1]==field
               Break("Duplicate field "+fields[i])
            ENDIF
         NEXT
         value:=LQResolve(vals[i],tables)
         IF op=="INSERT" .AND. value[1]!="L"
            Break("INSERT values must be literals or parameters")
         ENDIF
         IF value[1]=="L"
            LQCheckValue(field,value[2])
         ENDIF
         AAdd(assignments,{field,value})
      NEXT
      LQResolveConditions({},wheres,tables)
      dbSelectArea(t[3])
      IF ! joined .AND. !localMode
         leto_BeginTransaction()
         own:=leto_InTransaction()
         IF ! own
            Break("Cannot begin LETO transaction")
         ENDIF
      ENDIF
      started:=.T.
      IF op=="INSERT"
         NetErr(.F.)
         dbAppend(.F.)
         IF NetErr()
            Break("Append failed")
         ENDIF
         FOR i:=1 TO Len(assignments)
            FieldPut(assignments[i][1],assignments[i][2][2])
         NEXT
         dbCommit()
         IF NetErr()
            Break("Append failed")
         ENDIF
         count++
      ELSE
         dbGoTop()
         DO WHILE ! Eof()
            dbSelectArea(t[3])
            IF ! Deleted() .AND. LQMatches(wheres,tables)
               dbSelectArea(t[3])
               rec:=RecNo()
               IF ! localMode .AND. ! RLock()
                  Break("Record lock failed at "+hb_ntos(rec))
               ENDIF
               dbGoTo(rec)
               IF ! Deleted() .AND. LQMatches(wheres,tables)
                  row:={}
                  FOR i:=1 TO Len(assignments)
                     value:=LQValue(assignments[i][2],tables)
                     dbSelectArea(t[3])
                     LQCheckValue(assignments[i][1],value)
                     AAdd(row,value)
                  NEXT
                  dbSelectArea(t[3])
                  IF op=="DELETE"
                     dbDelete()
                  ELSE
                     FOR i:=1 TO Len(assignments)
                        FieldPut(assignments[i][1],row[i])
                     NEXT
                  ENDIF
                  dbCommit()
                  IF NetErr()
                     Break("Record update failed at "+hb_ntos(rec))
                  ENDIF
                  count++
               ENDIF
            ENDIF
            dbSelectArea(t[3])
            dbSkip()
         ENDDO
      ENDIF
      IF localMode
         dbSelectArea(t[3])
         dbCommit()
         IF NetErr()
            Break("Local DBFCDX flush failed")
         ENDIF
      ELSEIF ! joined
         dbSelectArea(t[3])
         committing:=.T.
         IF ! leto_CommitTransaction(.F.)
            Break("Commit failed; outcome may be unknown")
         ENDIF
         committing:=.F.
         own:=.F.
      ENDIF
      success:=.T.
   RECOVER USING err
      IF ValType(err)=="C"
         cError:=err
      ELSEIF ValType(err)=="O"
         cError:=err:Description
      ELSE
         cError:="SQL write failed"
      ENDIF
   END SEQUENCE
   IF joined .AND. started .AND. ! success
      dbSelectArea(t[3])
      leto_SQLMarkRollback()
   ENDIF
   IF own .AND. leto_ConnectionInTransaction()
      dbSelectArea(t[3])
      leto_Rollback(.F.)
   ENDIF
   FOR i:=Len(opened) TO 1 STEP -1
      IF localMode
         BEGIN SEQUENCE
            dbSelectArea(opened[i])
            dbCloseArea()
         RECOVER
            localCloseFailed:=.T.
         END SEQUENCE
      ELSE
         dbSelectArea(opened[i])
         dbCloseArea()
      ENDIF
   NEXT
   IF localCloseFailed
      /* Keep the directory locked until process exit. Recovery must not run
       * while a failed RDD area may still hold buffered data. */
      success:=.F.
      nAffected:=NIL
      cError:="Cannot close local DBFCDX area; restart before recovery"
   ELSEIF localActive
      IF ! leto_LocalTxEnd(success,@localError)
         IF success
            committing:=.T.
         ENDIF
         success:=.F.
         nAffected:=NIL
         cError:=localError
      ENDIF
   ENDIF
   IF committing
      nAffected:=NIL
      cError:="Commit outcome may be unknown: "+cError
   ELSEIF success
      nAffected:=count
   ENDIF
   IF t_aLocalSession!=NIL .AND. !success
      t_lLocalRollback:=.T.
      nAffected:=NIL
   ENDIF
   dbSelectArea(oldArea)
   ErrorBlock(oldError)
   RETURN iif(success,count,NIL)

/* Begin a thread-owned managed transaction across SQL calls. All tables
 * must be declared and locked before any statement is executed. */
FUNCTION leto_SQLLocalBegin(aTables,cError)
   LOCAL aMappings:={}, aOpened:={}, nOldArea:=Select(), bError:=ErrorBlock({|xError| Break(xError)})
   LOCAL nIndex,nOther,nArea,cName,cPath,cMode,cDriver,cExt,cIndex,cAlias,cDetail,xError
   LOCAL nIndexPos,nOrderCount,cExtra
   LOCAL lActive:=.F., lSuccess:=.F.
   cError:=""
   IF t_aLocalBatch!=NIL
      cError:="Nested local transactions are unsupported"
      ErrorBlock(bError)
      RETURN .F.
   ENDIF
   BEGIN SEQUENCE
      IF leto_ConnectionInTransaction()
         Break("Local transactions cannot join a LETO transaction")
      ENDIF
      IF ValType(aTables)!="A" .OR. Len(aTables)<1 .OR. Len(aTables)>4
         Break("A local transaction requires one to four tables")
      ENDIF
      FOR nIndex:=1 TO Len(aTables)
         IF ValType(aTables[nIndex])!="A" .OR. !(Len(aTables[nIndex])>=2 .AND. Len(aTables[nIndex])<=4) .OR. ;
            ValType(aTables[nIndex][1])!="C" .OR. ValType(aTables[nIndex][2])!="C"
            Break("Invalid local table mapping")
         ENDIF
         cName:=Upper(aTables[nIndex][1])
         cMode:=IIF(Len(aTables[nIndex])>=3,aTables[nIndex][3],"DBFCDX_EXCLUSIVE")
         IF Empty(cName) .OR. AScan(aMappings,{|aMapping| aMapping[1]==cName})>0
            Break("Empty or duplicate local table name")
         ENDIF
         DO CASE
         CASE cMode=="DBFCDX_EXCLUSIVE"
            cDriver:="DBFCDX"
         CASE cMode=="DBFNTX_EXCLUSIVE"
            cDriver:="DBFNTX"
         OTHERWISE
            Break("Invalid local table driver")
         ENDCASE
         IF nIndex==1
            cPath:=leto_LocalTxInit(aTables[nIndex][2],@cDetail,.F.,.T.,.T.)
            IF cPath==NIL
               Break(cDetail)
            ENDIF
            lActive:=.T.
         ELSE
            cPath:=leto_LocalTxAddTable(aTables[nIndex][2])
            IF cPath==NIL
               Break("Tables must be distinct local DBFs in one directory")
            ENDIF
         ENDIF
         IF Len(aTables[nIndex])==4
            IF cDriver!="DBFNTX" .OR. ValType(aTables[nIndex][4])!="A" .OR. Len(aTables[nIndex][4])>4
               Break("Additional indexes require DBFNTX_EXCLUSIVE and up to four paths")
            ENDIF
         ENDIF
         AAdd(aMappings,{cName,cPath,0,cDriver,cMode,aTables[nIndex][2],{}})
      NEXT
      FOR nIndex:=1 TO Len(aMappings)
         IF Len(aTables[nIndex])==4
            FOR nIndexPos:=1 TO Len(aTables[nIndex][4])
               IF ValType(aTables[nIndex][4][nIndexPos])!="C"
                  Break("Invalid NTX path")
               ENDIF
               cExtra:=leto_LocalTxAddIndex(aTables[nIndex][4][nIndexPos])
               IF cExtra==NIL
                  Break("Invalid or duplicate NTX path")
               ENDIF
               FOR nOther:=1 TO Len(aMappings)
                  cIndex:=Left(aMappings[nOther][2],Len(aMappings[nOther][2])-4)+".ntx"
                  IF Upper(cExtra)==Upper(cIndex)
                     Break("Same-name NTX is opened automatically")
                  ENDIF
               NEXT
               AAdd(aMappings[nIndex][7],cExtra)
            NEXT
         ENDIF
      NEXT
      FOR nIndex:=1 TO Len(aMappings)
         nOther:=1
         DO WHILE Select("LT"+StrZero(nOther,6))!=0
            nOther++
         ENDDO
         cAlias:="LT"+StrZero(nOther,6)
         dbUseArea(.T.,aMappings[nIndex][4],leto_LocalTxPath(aMappings[nIndex][2]),cAlias,.T.,.F.)
         nArea:=Select(cAlias)
         IF nArea==0
            Break("Cannot open local transaction table")
         ENDIF
         AAdd(aOpened,nArea)
         aMappings[nIndex][3]:=nArea
         IF !FLock()
            Break("Cannot lock local transaction table")
         ENDIF
         cExt:=IIF(aMappings[nIndex][4]=="DBFNTX",".ntx",".cdx")
         cIndex:=Left(aMappings[nIndex][2],Len(aMappings[nIndex][2])-4)+cExt
         IF !File(cIndex)
            cIndex:=Left(aMappings[nIndex][2],Len(aMappings[nIndex][2])-4)+Upper(cExt)
         ENDIF
         IF File(cIndex) .AND. OrdCount()==0
            OrdListAdd(leto_LocalTxPath(cIndex))
            IF OrdCount()==0
               Break("Cannot open local transaction index")
            ENDIF
         ENDIF
         FOR nIndexPos:=1 TO Len(aMappings[nIndex][7])
            nOrderCount:=OrdCount()
            OrdListAdd(leto_LocalTxPath(aMappings[nIndex][7][nIndexPos]))
            IF OrdCount()!=nOrderCount+1
               Break("Cannot open additional NTX index")
            ENDIF
         NEXT
         OrdSetFocus(0)
      NEXT
      IF !leto_LocalTxSeal()
         Break("Cannot seal local transaction journal")
      ENDIF
      lSuccess:=.T.
   RECOVER USING xError
      cError:=IIF(ValType(xError)=="C",xError,"Cannot begin local transaction")
      IF ValType(xError)=="O"
         cError:=xError:Description
      ENDIF
   END SEQUENCE
   IF lSuccess
      t_aLocalBatch:=aMappings
      t_aLocalSession:={aOpened,nOldArea}
      t_lLocalRollback:=.F.
   ELSEIF lActive
      LQLocalClose(aOpened,.F.,@cDetail)
      IF !Empty(cDetail)
         cError+="; "+cDetail
      ENDIF
   ENDIF
   dbSelectArea(nOldArea)
   ErrorBlock(bError)
   RETURN lSuccess

/* Close RDD handles before releasing or restoring the journal. */
STATIC FUNCTION LQLocalClose(aOpened,lCommit,cError)
   LOCAL nIndex,lClosed:=.T.,cDetail
   cError:=""
   FOR nIndex:=Len(aOpened) TO 1 STEP -1
      BEGIN SEQUENCE
         dbSelectArea(aOpened[nIndex])
         dbCloseArea()
      RECOVER
         lClosed:=.F.
      END SEQUENCE
   NEXT
   IF !lClosed
      cError:="Cannot close local areas; restart before recovery"
      RETURN .F.
   ENDIF
   IF !leto_LocalTxEnd(lCommit,@cDetail)
      cError:="Local transaction outcome requires recovery: "+cDetail
      RETURN .F.
   ENDIF
   RETURN .T.

FUNCTION leto_SQLLocalCommit(cError)
   RETURN LQLocalFinish(.T.,@cError)

FUNCTION leto_SQLLocalRollback(cError)
   RETURN LQLocalFinish(.F.,@cError)

STATIC FUNCTION LQLocalFinish(lCommit,cError)
   LOCAL aSession:=t_aLocalSession, lRollbackOnly:=t_lLocalRollback, lSuccess
   LOCAL bError:=ErrorBlock({|xError| Break(xError)})
   cError:=""
   IF aSession==NIL
      cError:="No local transaction is active on this thread"
      ErrorBlock(bError)
      RETURN .F.
   ENDIF
   t_aLocalSession:=NIL
   t_aLocalBatch:=NIL
   t_lLocalRollback:=.F.
   lSuccess:=LQLocalClose(aSession[1],lCommit .AND. !lRollbackOnly,@cError)
   IF lCommit .AND. lRollbackOnly .AND. lSuccess
      cError:="Local transaction was rolled back after a failed statement"
      lSuccess:=.F.
   ENDIF
   dbSelectArea(aSession[2])
   ErrorBlock(bError)
   RETURN lSuccess

/* Execute a bounded set of local statements using the same managed session. */
FUNCTION leto_SQLExecLocalBatch(aStatements,aTables,cError,aAffected)
   LOCAL aResults:={}, nIndex,nTable,nResult,cDetail,xError,lSuccess:=.F.
   LOCAL bError:=ErrorBlock({|xFailure| Break(xFailure)})
   cError:=""
   aAffected:=NIL
   IF ValType(aStatements)!="A" .OR. Len(aStatements)==0
      cError:="A local batch requires at least one statement"
      ErrorBlock(bError)
      RETURN NIL
   ENDIF
   IF !leto_SQLLocalBegin(aTables,@cError)
      ErrorBlock(bError)
      RETURN NIL
   ENDIF
   BEGIN SEQUENCE
      FOR nIndex:=1 TO Len(aStatements)
         IF ValType(aStatements[nIndex])!="A" .OR. Len(aStatements[nIndex])!=3 .OR. ;
            ValType(aStatements[nIndex][1])!="C" .OR. ValType(aStatements[nIndex][3])!="C"
            Break("Invalid local batch statement")
         ENDIF
         nTable:=AScan(t_aLocalBatch,{|aMapping| aMapping[1]==Upper(aStatements[nIndex][3])})
         IF nTable==0
            Break("Statement table is not enlisted")
         ENDIF
         nResult:=leto_SQLExec(aStatements[nIndex][1],aStatements[nIndex][2],@cDetail,NIL, ;
                     {t_aLocalBatch[nTable][1],t_aLocalBatch[nTable][2],t_aLocalBatch[nTable][5]})
         IF nResult==NIL
            Break(cDetail)
         ENDIF
         AAdd(aResults,nResult)
      NEXT
      lSuccess:=.T.
   RECOVER USING xError
      cError:=IIF(ValType(xError)=="C",xError,"Local batch failed")
      IF ValType(xError)=="O"
         cError:=xError:Description
      ENDIF
   END SEQUENCE
   IF lSuccess
      lSuccess:=leto_SQLLocalCommit(@cDetail)
   ELSE
      IF !leto_SQLLocalRollback(@cDetail)
         cError+="; "+cDetail
      ENDIF
   ENDIF
   IF !lSuccess .AND. !Empty(cDetail)
      cError:=cDetail
   ENDIF
   ErrorBlock(bError)
   IF lSuccess
      aAffected:=aResults
      RETURN aResults
   ENDIF
   RETURN NIL

STATIC FUNCTION LQMatches(wheres,tables)
   LOCAL i
   FOR i:=1 TO Len(wheres)
      IF ! LQTest(wheres[i],tables)
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.

STATIC FUNCTION LQCheckValue(field,value,structure)
   LOCAL spec:=IIF(ValType(structure)=="A",structure[field],NIL)
   LOCAL typ:=IIF(spec==NIL,FieldType(field),spec[2]), vtype:=ValType(value), width, dec, text
   LOCAL name:=IIF(spec==NIL,FieldName(field),spec[1])
   DO CASE
   CASE typ=="C" .OR. typ=="M" .OR. typ=="V"
      IF !(vtype=="C" .OR. vtype=="M")
         Break("Expected character value for "+name)
      ENDIF
      IF typ=="C" .AND. Len(value)>IIF(spec==NIL,FieldLen(field),spec[3])
         Break("Character value too long for "+name)
      ENDIF
   CASE typ=="N" .OR. typ=="F"
      IF vtype!="N"
         Break("Expected numeric value for "+name)
      ENDIF
      width:=IIF(spec==NIL,FieldLen(field),spec[3])
      dec:=IIF(spec==NIL,FieldDec(field),spec[4])
      text:=Str(value,width,dec)
      IF "*" $ text
         Break("Numeric value too wide for "+name)
      ENDIF
   CASE typ=="D"
      IF vtype!="D"
         Break("Expected date value for "+name)
      ENDIF
   CASE typ=="L"
      IF vtype!="L"
         Break("Expected logical value for "+name)
      ENDIF
   CASE typ=="T" .OR. typ=="@"
      IF vtype!="T"
         Break("Expected timestamp value for "+name)
      ENDIF
   OTHERWISE
      Break("Unsupported field type for "+name)
   ENDCASE
   RETURN NIL

/* Internal plan for LETOSQLCUR. The source area remains open until the
 * cursor closes. Rows contain the source RecNo, sort keys and a full
 * snapshot used for optimistic validation under the source record lock.
 */
FUNCTION leto_SQLCursorPlan( cSql, aSources, cError )
   LOCAL s := { {}, 1 }, tables := {}, projection := {}, joins := {}, wheres := {}, orders := {}
   LOCAL opened := {}, used := {}, rows := {}, fields := {}, mapping := {}, structure, t
   LOCAL oldArea := Select(), oldError := ErrorBlock( {|e| Break(e)} ), failure, result := NIL
   LOCAL i, j, values, keys, area, seen := {}, bytes := 0, value, lForUpdate:=.F., labels:={}, joined
   cError := ""
   BEGIN SEQUENCE
      IF t_aLocalSession!=NIL
         Break("Close the local transaction before opening a SQL cursor")
      ENDIF
      IF ! HB_ISSTRING(cSql) .OR. Len(cSql)>65536
         Break("Invalid SQL text")
      ENDIF
      IF aSources==NIL
         aSources:=leto_GetCurrentConnection()
      ENDIF
      joined:=leto_ConnectionInTransaction()
      IF joined .AND. (!leto_SQLCanJoin() .OR. ValType(aSources)!="C" .OR. ;
         aSources!=leto_GetCurrentConnection())
         Break("The active LETO transaction cannot accept this cursor")
      ENDIF
      s[1]:=LQTokens(cSql)
      LQParse(s,projection,tables,joins,wheres,orders,@lForUpdate,labels)
      IF Len(tables)>1
         result:=LQJoinCursorPlan(tables,projection,joins,wheres,orders,aSources,lForUpdate,labels,joined)
      ELSE
      IF joined
         Break("Close the active LETO transaction before opening a single-table cursor")
      ENDIF
      IF lForUpdate
         Break("FOR UPDATE currently requires a JOIN cursor")
      ENDIF
      LQOpen(tables[1],aSources,opened,.T.,.F.,used)
      t:=tables[1]
      area:=t[3]
      dbSelectArea(area)
      structure:=dbStruct()
      projection:=LQResolveSelect(projection,tables)
      LQResolveConditions(joins,wheres,tables)
      LQResolveOrder(orders,tables)
      FOR i:=1 TO Len(projection)
         j:=projection[i][3]
         IF Len(labels)==Len(projection) .AND. !Empty(labels[i])
            structure[j][1]:=labels[i]
         ENDIF
         IF AScan(seen,j)>0
            Break("Duplicate cursor field "+structure[j][1])
         ENDIF
         AAdd(seen,j)
         AAdd(mapping,j)
         AAdd(fields,structure[j])
      NEXT
      dbGoTop()
      DO WHILE ! Eof()
         IF ! Deleted() .AND. LQMatches(wheres,tables)
            IF Len(rows)>=100000
               Break("SQL cursor exceeds 100000 rows")
            ENDIF
            dbSelectArea(area)
            values:={}
            keys:={}
            FOR i:=1 TO Len(structure)
               value:=FieldGet(i)
               bytes+=16
               IF ValType(value) $ "CM"
                  bytes+=Len(value)
               ENDIF
               IF bytes>67108864
                  Break("SQL cursor snapshot exceeds 64 MiB")
               ENDIF
               AAdd(values,value)
            NEXT
            FOR i:=1 TO Len(orders)
               AAdd(keys,LQValue(orders[i][1],tables))
            NEXT
            dbSelectArea(area)
            AAdd(rows,{RecNo(),keys,values})
         ENDIF
         dbSelectArea(area)
         dbSkip()
      ENDDO
      IF Len(orders)>0
         ASort(rows,,,{|a,b| LQLess(a[2],b[2],orders)})
      ENDIF
      result:={area,Alias(),mapping,fields,rows}
      ENDIF
   RECOVER USING failure
      cError:=iif(ValType(failure)=="C",failure,"Cannot open SQL cursor")
   END SEQUENCE
   IF result==NIL .AND. Len(opened)>0
      dbSelectArea(opened[1])
      dbCloseArea()
   ENDIF
   dbSelectArea(oldArea)
   ErrorBlock(oldError)
   RETURN result

/* All source areas belong to the cursor. Writes are enabled only when
 * every area belongs to the same LETO connection. */
STATIC FUNCTION LQJoinCursorPlan(tables,projection,joins,wheres,orders,sources,lForUpdate,labels,joined)
   LOCAL opened:={}, used:={}, rows:={}, fields:={}, mapping:={}, areas:={}
   LOCAL names:={}, identities:={}, identity, stats:={0,0,0,0}, i,j,t, writable:=lForUpdate, err, result, token:=NIL
   LOCAL outer:=.F., protected:={=>}, operand, localSources:={}, structures:={}, localMode:=.F., normalized:={}, s
   /* Local writes require explicit managed paths for every source. */
   IF lForUpdate .AND. ValType(sources)=="A"
      FOR EACH s IN sources
         IF ValType(s)=="A" .AND. Len(s)==3 .AND. s[3]=="DBFCDX_EXCLUSIVE"
            localMode:=.T.
         ENDIF
      NEXT
      IF localMode
         FOR EACH s IN sources
            IF ValType(s)!="A" .OR. Len(s)!=3 .OR. s[3]!="DBFCDX_EXCLUSIVE"
               Break("Managed local JOIN requires DBFCDX_EXCLUSIVE for every source")
            ENDIF
            IF ValType(s[2])!="C" .OR. !(Left(s[2],1)=="/" .OR. SubStr(s[2],2,2)==":"+Chr(92) .OR. SubStr(s[2],2,2)==":/")
               Break("Managed local JOIN requires absolute paths")
            ENDIF
            AAdd(normalized,{s[1],s[2],"DBFCDX"})
         NEXT
      ENDIF
   ENDIF
   BEGIN SEQUENCE
      FOR i:=1 TO Len(tables)
         LQOpen(tables[i],IIF(localMode,normalized,sources),opened,lForUpdate .AND. !localMode,joined,used)
         t:=tables[i]
         dbSelectArea(t[3])
         identity:=NIL
         AAdd(areas,{t[3],Alias(),identity})
         IF localMode
            IF RddName()!="DBFCDX"
               Break("Managed local JOIN requires DBFCDX")
            ENDIF
            FOR EACH s IN normalized
               IF Upper(s[1])==t[1]
                  AAdd(localSources,{t[1],s[2],"DBFCDX_EXCLUSIVE"})
                  EXIT
               ENDIF
            NEXT
            AAdd(structures,dbStruct())
         ELSEIF RddName()!="LETO" .OR. !leto_SQLSameConnection(tables[1][3],t[3])
            writable:=.F.
         ELSEIF leto_InTransaction() .AND. !joined
            Break("Unexpected active LETO transaction")
         ELSEIF joined .AND. Empty(leto_SQLTransactionToken(t[3]))
            Break("The source does not belong to the active LETO transaction")
         ELSEIF writable
            identity:=leto_TableIdentity()
            areas[i][3]:=identity
            IF Empty(identity) .OR. AScan(identities,identity)>0
               writable:=.F.
            ELSE
               AAdd(identities,identity)
            ENDIF
         ENDIF
      NEXT
      IF localMode .AND. Len(localSources)>4
         Break("Managed local JOIN supports at most four tables")
      ENDIF
      IF lForUpdate .AND. !writable
         Break("FOR UPDATE requires distinct tables on one LETO connection with table identity support")
      ENDIF
      projection:=LQResolveSelect(projection,tables)
      LQResolveConditions(joins,wheres,tables)
      FOR i:=1 TO Len(joins)
         IF joins[i][4]!="INNER"
            outer:=.T.
         ENDIF
         FOR EACH operand IN {joins[i][1],joins[i][3]}
            protected[hb_ntos(operand[2])+":"+hb_ntos(operand[3])]:=.T.
         NEXT
      NEXT
      LQResolveOrder(orders,tables)
      FOR i:=1 TO Len(projection)
         t:=projection[i]
         dbSelectArea(tables[t[2]][3])
         j:=FieldName(t[3])
         IF Len(labels)==Len(projection) .AND. !Empty(labels[i])
            j:=labels[i]
         ENDIF
         IF AScan(names,j)>0
            Break("Duplicate cursor field "+j+"; select unique field names")
         ENDIF
         AAdd(names,j)
         AAdd(fields,dbStruct()[t[3]])
         fields[Len(fields)][1]:=j
         AAdd(mapping,{t[2],t[3],outer .AND. ;
            hb_HHasKey(protected,hb_ntos(t[2])+":"+hb_ntos(t[3]))})
      NEXT
      LQExecute(tables,projection,joins,wheres,orders,rows,stats,NIL,.T.)
      IF Len(orders)>0
         ASort(rows,,,{|a,b| LQLess(a[2],b[2],orders)})
      ENDIF
      FOR i:=1 TO Len(rows)
         /* Keep the existing cursor row layout for navigation. */
         rows[i]:={i,rows[i][2],rows[i][1],rows[i][3]}
      NEXT
      IF joined
         token:=leto_SQLTransactionToken(areas[1][1])
      ENDIF
      result:={areas[1][1],areas[1][2],mapping,fields,rows,NIL,NIL,NIL,{areas,{=>},writable,joined,token}}
      IF localMode
         AAdd(result[9],localSources)
         AAdd(result[9],structures)
         FOR i:=Len(opened) TO 1 STEP -1
            dbSelectArea(opened[i])
            dbCloseArea()
         NEXT
         opened:={}
      ENDIF
   RECOVER USING err
      FOR i:=Len(opened) TO 1 STEP -1
         dbSelectArea(opened[i])
         dbCloseArea()
      NEXT
      Break(err)
   END SEQUENCE
   RETURN result

FUNCTION leto_SQLCursorCheckValue(field,value,structure)
   RETURN LQCheckValue(field,value,structure)
