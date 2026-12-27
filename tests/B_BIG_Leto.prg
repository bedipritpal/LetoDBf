//-------------------------------------------------------------------//
//                                 .
//                          The LORD is ONE
//                                 .
//                Pritpal Bedi <bedipritpal @ hotmail.com>
//                                 .
//-------------------------------------------------------------------//
//
//  B_BIG_LETO : thread, multi-instance and data-correctness stress test.
//               B_BIG.PRG tuned and simplified for LetoDBf.
//
//  B_BIG_Leto                  one instance: adds its records in all its
//                              threads, then Browse(). F7 checks the data.
//                              Start as many as you like, by hand or .bat
//  B_BIG_Leto RUN <n> [<thr>]  empties the test folder, starts <n> hidden
//                              instances, holds them until every thread of
//                              every instance has its table open, lets them
//                              all write at once, waits, checks, verdict
//  B_BIG_Leto SPEED <n> [<thr>]  the same without holding them, and appends
//                              only: the work of B_BIG before the json came.
//                              Its time, first to last record written, is
//                              the one to compare with B_BIG on OpenADS
//  B_BIG_Leto CHECK            checks what is in the test folder
//  B_BIG_Leto RESET            empties the test folder
//
//  Environment ( all optional ):
//     B_BIG_SERVER    //127.0.0.1:3812/   address of the LetoDBf server
//     B_BIG_DIR       TestFolder          below DataPath of the server
//     B_BIG_THREADS   10                  threads per instance
//     B_BIG_RECS      10                  records per thread
//     B_BIG_JSON      1                   updates of Shared.json per thread, 0 = none
//     B_BIG_APPEND_ONLY  1                as SPEED, for instances started by hand or .bat
//     B_BIG_WAIT      600                 seconds to wait for a lock, a gate
//     USE_RDD         1                   1 = LETO, 2 = DBFCDX ( local folder )
//
//  Server, letodb.ini, enough for 700 instances * 10 threads:
//     EnableFileFunc = 1
//     EnableAnyExt   = 1
//     Users_Max      = 65534             default 99, one per thread is needed
//     Tables_Max     = 1000000           default 999, two per thread are needed
//  Each thread has a connection of its own. SET LETO_SHARED_POOL=1 gives
//  one connection per instance.
//
//  What every thread does for each record:
//     append + commit + unlock            TestIndex.dbf, 3 index tags
//     lock, +1, commit, unlock            the only record of Counter.dbf
//     lock .lck, read, +1, write, unlock  Shared.json ( first B_BIG_JSON records )
//  and at its end it must find all its own records through the index.
//
//  What the check wants ( ledgers = what the threads say they have done ):
//     every record written is there once, nothing else is, contents right
//     every index tag holds every record once and in order
//     Counter.dbf and Shared.json have counted every single +1
//-------------------------------------------------------------------//

REQUEST LETO
REQUEST DBFCDX
REQUEST HB_GT_NUL                                 // hidden instances need no screen

#include "fileio.ch"
#include "inkey.ch"
#include "hbgtinfo.ch"

#define EXIT_OK                                   0
#define EXIT_FAILED                               1
#define EXIT_NO_SERVER                            2
#define EXIT_NOT_READY                            3

STATIC s_lLeto                                    // .F. = DBFCDX
STATIC s_cDir                                     // test folder for USE
STATIC s_cVfDir                                   // the same folder for hb_vf*()
STATIC s_nInst    := 0
STATIC s_nThreads
STATIC s_nRecs
STATIC s_nWait
STATIC s_nJson
STATIC s_lCount   := .T.                          // .F. = SPEED: appends only
STATIC s_hMutex
STATIC s_hSnooze                                  // nobody ever notifies this one
STATIC s_nReady   := 0                            // threads with an open table
STATIC s_lGo      := .F.                          // threads may write now


FUNCTION Main( cMode, cInst, cThreads )
   LOCAL nRet := EXIT_OK

   cMode      := Upper( hb_defaultValue( cMode, "" ) )
   s_lLeto    := ! ( GetEnv( "USE_RDD" ) == "2" )
   s_cDir     := EnvStr( "B_BIG_DIR", "TestFolder" ) + "/"
   s_cVfDir   := iif( s_lLeto, "letof:", "" ) + s_cDir
   s_nThreads := Max( 1, Val( hb_defaultValue( cThreads, EnvStr( "B_BIG_THREADS", "10" ) ) ) )
   s_nRecs    := Max( 1, Val( EnvStr( "B_BIG_RECS", "10" ) ) )
   s_nWait    := Max( 1, Val( EnvStr( "B_BIG_WAIT", "600" ) ) )
   s_nJson    := Val( EnvStr( "B_BIG_JSON", "1" ) )
   s_hMutex   := hb_mutexCreate()
   s_hSnooze  := hb_mutexCreate()

   IF cMode == "SPEED" .OR. GetEnv( "B_BIG_APPEND_ONLY" ) == "1" .OR. ( cMode == "WORK" .AND. hb_defaultValue( cInst, "" ) == "SPEED" )
      s_lCount := .F.
      s_nJson  := 0
   ENDIF

   rddSetDefault( iif( s_lLeto, "LETO", "DBFCDX" ) )
   SET EXCLUSIVE OFF

   IF s_lLeto
      // An append waits at the server for its turn, longer than the default 120 s in a big storm
      IF leto_Connect( ServerAddr(),,, s_nWait * 1000 ) < 0
         IF Empty( cMode )                        // a window must not vanish without a word
            Alert( "No connection to " + ServerAddr() + " : " + leto_Connect_Err( .T. ) + ;
                   iif( leto_Connect_Err() == 6, ";Users_Max in letodb.ini of the server is too low", "" ) )
         ELSE
            ? "No connection to", ServerAddr(), ":", leto_Connect_Err( .T. )
         ENDIF
         ErrorLevel( EXIT_NO_SERVER )
         RETURN NIL
      ENDIF
   ENDIF

   DO CASE
   CASE cMode == "RUN" .OR. cMode == "SPEED"
      nRet := RunStorm( Max( 1, Val( hb_defaultValue( cInst, "1" ) ) ) )
   CASE cMode == "WORK"
      nRet := WorkInstance( s_lCount )
   CASE cMode == "CHECK"
      nRet := iif( ShowLines( CheckAll() ), EXIT_OK, EXIT_FAILED )
   CASE cMode == "RESET"
      IF ! ResetFolder() .OR. ! PrepareTables()
         IF hb_gtInfo( HB_GTI_ISGRAPHIC )         // a window: else nobody can read it
            Alert( "Nothing was emptied: a B_BIG_Leto window is still open" )
         ELSE
            ? "Could not empty the folder, is an instance still running ?"
         ENDIF
         nRet := EXIT_FAILED
      ENDIF
   OTHERWISE
      nRet := Interactive()
   ENDCASE

   dbCloseAll()
   IF s_lLeto
      leto_Disconnect()
   ENDIF
   ErrorLevel( nRet )
   RETURN NIL

//-------------------------------------------------------------------//
//                        One visible instance
//-------------------------------------------------------------------//

STATIC FUNCTION Interactive()
   LOCAL nRet, cReason := "", tStart, tEnd

   SetMode( 25, 80 )
   SetColor( "W+/B" )
   CLS
   ? "Adding", hb_ntos( s_nThreads * s_nRecs ), "records in", hb_ntos( s_nThreads ), "threads ..."

   IF ! PrepareTables()
      Alert( "Could not create the tables in " + s_cDir )
      RETURN EXIT_FAILED
   ENDIF
   tStart := hb_DateTime()
   hb_gtInfo( HB_GTI_WINTITLE, "Start " + TimeOnly( tStart ) + "  working ..." )
   nRet   := WorkInstance( .F., @cReason )
   tEnd   := hb_DateTime()
   IF nRet != EXIT_OK
      Alert( "Not everything could be written;" + cReason + ";F7 shows all" )
   ENDIF

   CLS
   @ 0, 00 SAY PadR( RddName(), 6 ) COLOR "B/GR*"
   @ 0, 07 SAY "F2 Zero  F3 Name  F4 City  F5 Inst  F6 GoTo  F7 Check  F9 Seek"

   IF Select( "STG" ) == 0
      OpenTable( "TestIndex", "STG" )
   ENDIF
   dbSelectArea( "STG" )
   // LastRec() of now: what all windows together have written when this one was ready
   hb_gtInfo( HB_GTI_WINTITLE, "#" + hb_ntos( s_nInst ) + "  Start " + TimeOnly( tStart ) + "  End " + TimeOnly( tEnd ) + ;
                               "  LastRec " + hb_ntos( LastRec() ) + iif( nRet == EXIT_OK, "", "  FAILED" ) + ;
                               "  B_BIG_LETO " + RddName() )
   dbSetOrder( 0 )
   SetKey( K_F2, {|| dbSetOrder( 0 ) } )
   SetKey( K_F3, {|| dbSetOrder( 1 ) } )
   SetKey( K_F4, {|| dbSetOrder( 2 ) } )
   SetKey( K_F5, {|| dbSetOrder( 3 ) } )
   SetKey( K_F6, {|| dbGoto( Ask( 1, "99999999" ) ) } )
   SetKey( K_F9, {|| dbSeek( iif( ordNumber() == 3, Ask( 1, "99999" ), Trim( Ask( Space( 10 ), "@!K" ) ) ) ) } )
   SetKey( K_F7, {|| ShowAlert( CheckAll() ) } )
   dbGoTop()
   // Browse() alone looks for a key 50 times a second: hundreds of ready windows
   // would take the CPU from those which still write. So about 8 times now.
   hb_idleAdd( {|| Snooze( 0.1 ) } )
   Browse( 1, 0, MaxRow(), MaxCol() )
   RETURN nRet


STATIC FUNCTION TimeOnly( tTime )
   RETURN SubStr( hb_TSToStr( tTime ), 12, 12 )


STATIC FUNCTION RddName()
   RETURN iif( s_lLeto, "LETO", "DBFCDX" )


STATIC FUNCTION Ask( xValue, cPicture )
   LOCAL GetList := {}
   @ 0, 70 GET xValue PICTURE cPicture COLOR "B/GR*,B/GR*"
   READ
   @ 0, 70 SAY Space( 10 )
   RETURN xValue

//-------------------------------------------------------------------//
//                  Many hidden instances, all at once
//-------------------------------------------------------------------//

STATIC FUNCTION RunStorm( nInstances )
   LOCAL aProc := {}, aExit := { => }
   LOCAL i, h, nCode, nReady := 0, nLeft, tStart, cCmd, lPass, aInfo

   ? RddName() + ":", hb_ntos( nInstances ), "instances *", hb_ntos( s_nThreads ), "threads *", ;
     hb_ntos( s_nRecs ), "records =", hb_ntos( nInstances * s_nThreads * s_nRecs )
   ? StrTran( ServerLimits(), ";", "  " )
   IF ! ResetFolder() .OR. ! PrepareTables()
      ? "Could not empty the folder, is an instance still running ?"
      RETURN EXIT_FAILED
   ENDIF

   cCmd   := '"' + hb_ProgName() + '" WORK ' + iif( s_lCount, "FULL ", "SPEED " ) + hb_ntos( s_nThreads ) + " //GTNUL"
   tStart := hb_MilliSeconds()
   FOR i := 1 TO nInstances
      h := hb_processOpen( cCmd,,,, .T. )
      IF h == -1
         ? "The system could not start instance", hb_ntos( i )
         EXIT
      ENDIF
      AAdd( aProc, h )
   NEXT

   // The gate opens when every instance is ready, or has given up
   DO WHILE s_lCount
      nReady := Len( hb_vfDirectory( s_cVfDir + "ready.*" ) )
      nLeft  := CountRunning( aProc, aExit )
      IF nReady >= nLeft .OR. Seconds2( tStart ) > s_nWait
         EXIT
      ENDIF
      Snooze( 0.25 )
   ENDDO
   IF s_lCount
      ? "Ready at the same time:", hb_ntos( nReady ), "instances after", hb_ntos( Seconds2( tStart ) ), "s"
   ENDIF
   IF s_lCount .AND. s_lLeto .AND. HB_ISARRAY( aInfo := leto_MgGetInfo() )
      ? "At the server now:", aInfo[ 1 ], "connections,", aInfo[ 3 ], "open tables"
   ENDIF

   hb_vfSave( s_cVfDir + "go", "go" )
   DO WHILE CountRunning( aProc, aExit ) > 0
      Snooze( 0.25 )
   ENDDO
   ? "All instances ended after", hb_ntos( Seconds2( tStart ) ), "s"
   FOR EACH nCode IN aExit
      ? "Instances ended with", ExitText( nCode:__enumKey() ) + ":", hb_ntos( nCode )
   NEXT
   tStart := hb_MilliSeconds()
   lPass := ShowLines( CheckAll( nInstances ) )
   ? "Check took", hb_ntos( Seconds2( tStart ) ), "s"
   RETURN iif( lPass, EXIT_OK, EXIT_FAILED )


STATIC FUNCTION CountRunning( aProc, aExit )
   LOCAL i, nRet

   FOR i := Len( aProc ) TO 1 STEP -1
      IF ( nRet := hb_processValue( aProc[ i ], .F. ) ) != -1
         aExit[ nRet ] := hb_HGetDef( aExit, nRet, 0 ) + 1
         hb_ADel( aProc, i, .T. )
      ENDIF
   NEXT
   RETURN Len( aProc )


STATIC FUNCTION ExitText( nCode )
   SWITCH nCode
   CASE EXIT_OK        ; RETURN "all written"
   CASE EXIT_FAILED    ; RETURN "something not written"
   CASE EXIT_NO_SERVER ; RETURN "no connection to the server"
   CASE EXIT_NOT_READY ; RETURN "not ready in time"
   ENDSWITCH
   RETURN "exit code " + hb_ntos( nCode )


STATIC FUNCTION Seconds2( tFrom )
   RETURN Round( ( hb_MilliSeconds() - tFrom ) / 1000, 1 )

//-------------------------------------------------------------------//
//                     The work of one instance
//-------------------------------------------------------------------//

STATIC FUNCTION WorkInstance( lGate, cReason )
   LOCAL aThreads := {}, aLedgers := {}
   LOCAL n, hDoc, cName, tStart, nRet := EXIT_OK

   s_nInst := NextInstance()
   cName   := s_cVfDir + "inst-" + StrZero( s_nInst, 5 ) + ".json"
   hDoc    := { "inst" => s_nInst, "threads" => s_nThreads, "recs" => s_nRecs, "done" => .F. }
   hb_vfSave( cName, hb_jsonEncode( hDoc ) )      // stays so if this instance crashes

   FOR n := 1 TO s_nThreads
      AAdd( aLedgers, { "thd" => n, "added" => 0, "counted" => 0, "json" => 0, "found" => -1, ;
                        "append" => 0, "lock" => 0, "maxwait" => 0, "sumwait" => 0, ;
                        "open" => 0, "errors" => {} } )
   NEXT
   FOR n := 2 TO s_nThreads                       // number 1 is this thread
      AAdd( aThreads, hb_threadStart( @Worker(), aLedgers[ n ] ) )
   NEXT

   // This thread opens its table too, then waits for the others, then for the gate
   IF OpenAll( aLedgers[ 1 ] )
      tStart := hb_MilliSeconds()
      DO WHILE s_lCount .AND. s_nReady < s_nThreads .AND. Seconds2( tStart ) < s_nWait
         Snooze( 0.05 )
      ENDDO
      IF lGate
         hb_vfSave( s_cVfDir + "ready." + hb_ntos( s_nInst ), "" )
         DO WHILE ! hb_vfExists( s_cVfDir + "go" )
            IF Seconds2( tStart ) > s_nWait
               nRet := EXIT_NOT_READY
               EXIT
            ENDIF
            Snooze( 0.5 )
         ENDDO
      ENDIF
   ENDIF
   s_lGo := .T.
   WriteAll( aLedgers[ 1 ] )
   AEval( aThreads, {| p | hb_threadJoin( p ) } )

   hDoc[ "done" ]    := .T.
   hDoc[ "cpu" ]     := hb_SecondsCPU( 3 )
   hDoc[ "srvcpu" ]  := ServerCPU()
   hDoc[ "ledgers" ] := aLedgers
   IF ! hb_vfSave( cName, hb_jsonEncode( hDoc ) )
      nRet := EXIT_FAILED
   ENDIF
   FOR n := 1 TO s_nThreads
      IF ! Empty( aLedgers[ n ][ "errors" ] ) .AND. nRet == EXIT_OK
         nRet    := EXIT_FAILED
         cReason := aLedgers[ n ][ "errors" ][ 1 ] + ";" + ServerLimits()
      ENDIF
   NEXT
   RETURN nRet


STATIC PROCEDURE Worker( hLedger )
   IF OpenAll( hLedger )
      DO WHILE ! s_lGo .AND. s_lCount
         Snooze( 0.05 )
      ENDDO
      WriteAll( hLedger )
   ENDIF
   dbCloseAll()
   RETURN


STATIC FUNCTION OpenAll( hLedger )
   LOCAL oErr, lOk := .F., tStart := hb_MilliSeconds()

   BEGIN SEQUENCE WITH {| e | Break( e ) }
      OpenTable( "Counter", "CNT" )
      OpenTable( "TestIndex", "STG" )
      dbSetOrder( 0 )
      lOk := .T.
   RECOVER USING oErr
      AddError( hLedger, "open", oErr )
   END SEQUENCE
   hLedger[ "open" ] := Seconds2( tStart )        // with the connection of this thread

   hb_mutexLock( s_hMutex )                       // also after an error: nobody waits for me
   s_nReady++
   hb_mutexUnlock( s_hMutex )
   RETURN lOk


STATIC PROCEDURE WriteAll( hLedger )
   LOCAL aData := { { "Alice"  , "Madrid"    }, ;
                    { "Bob"    , "Barcelona" }, ;
                    { "Phillip", "Panipat"   }, ;
                    { "Charlie", "Valencia"  }, ;
                    { "Linda"  , "Iris"      }, ;
                    { "Finland", "Dallas"    }, ;
                    { "Diana"  , "Sevilla"   }, ;
                    { "Lucy"   , "Sevilla"   }, ;
                    { "Jony"   , "Walker"    }, ;
                    { "Edward" , "Bilbao"    } }
   LOCAL nSeq, aRec, oErr, nThd := hLedger[ "thd" ]

   IF Select( "STG" ) == 0
      RETURN
   ENDIF
   FOR nSeq := 1 TO s_nRecs
      aRec := aData[ ( nSeq - 1 ) % Len( aData ) + 1 ]
      BEGIN SEQUENCE WITH {| e | Break( e ) }

         IF KeepTrying( {|| STG->( dbAppend() ) }, hLedger, "append" )
            REPLACE STG->NAME WITH aRec[ 1 ], ;
                    STG->CITY WITH aRec[ 2 ], ;
                    STG->AGE  WITH hb_randInt( 20, 120 ), ;
                    STG->TS   WITH hb_TSToStr( hb_DateTime() ), ;
                    STG->THD  WITH nThd, ;
                    STG->INS  WITH s_nInst, ;
                    STG->SEQ  WITH nSeq
            REPLACE STG->CHK  WITH RecordSum()
            STG->( dbCommit() )
            STG->( dbUnlock() )
            hLedger[ "added" ]++
         ELSE
            AddError( hLedger, "append refused" )
         ENDIF

         IF ! s_lCount
            // appends only
         ELSEIF KeepTrying( {|| CNT->( dbRLock( 1 ) ) }, hLedger, "lock" )
            CNT->( dbGoto( 1 ) )                  // the value of now, not of before the lock
            REPLACE CNT->TOTAL WITH CNT->TOTAL + 1
            CNT->( dbCommit() )
            CNT->( dbUnlock() )
            hLedger[ "counted" ]++
         ELSE
            AddError( hLedger, "record lock refused" )
         ENDIF

         IF nSeq <= s_nJson
            IF JsonPlusOne()
               hLedger[ "json" ]++
            ELSE
               AddError( hLedger, "json not updated, FError " + hb_ntos( FError() ) )
            ENDIF
         ENDIF

      RECOVER USING oErr
         AddError( hLedger, "record " + hb_ntos( nSeq ), oErr )
         STG->( dbUnlock() )
         CNT->( dbUnlock() )
      END SEQUENCE
   NEXT

   // Read back through the index what this thread has written
   BEGIN SEQUENCE WITH {| e | Break( e ) }
      dbSelectArea( "STG" )
      dbSetOrder( 3 )
      dbSeek( s_nInst )
      hLedger[ "found" ] := 0
      DO WHILE ! Eof() .AND. STG->INS == s_nInst
         IF STG->THD == nThd .AND. STG->CHK == RecordSum()
            hLedger[ "found" ]++
         ENDIF
         dbSkip()
      ENDDO
      dbSetOrder( 0 )
   RECOVER USING oErr
      AddError( hLedger, "read back", oErr )
   END SEQUENCE
   RETURN


// Repeats a lock or append until it works. Counts how often it was refused
// and keeps the longest wait: both are reported, neither is an error.
STATIC FUNCTION KeepTrying( bTry, hLedger, cWhat )
   LOCAL tStart := hb_MilliSeconds(), nSleep := 0.01
   LOCAL lOk

   DO WHILE ! ( lOk := Eval( bTry ) ) .AND. Seconds2( tStart ) < s_nWait
      hLedger[ cWhat ]++
      Snooze( hb_Random( nSleep ) )         // not all at the same moment, and the
      nSleep := Min( nSleep * 1.5, 2 )            // longer the queue the less often each asks
   ENDDO
   hLedger[ "maxwait" ] := Max( hLedger[ "maxwait" ], Seconds2( tStart ) )
   hLedger[ "sumwait" ] += ( hb_MilliSeconds() - tStart ) / 1000
   RETURN lOk


// hb_idleSleep() wakes up 50 times a second to look at the clock. With thousands
// of waiting threads this alone keeps the computer busy, waiting on a mutex does not.
STATIC PROCEDURE Snooze( nSeconds )
   hb_mutexSubscribe( s_hSnooze, nSeconds )
   RETURN


STATIC PROCEDURE AddError( hLedger, cWhat, oErr )
   IF HB_ISOBJECT( oErr )
      cWhat += ": " + oErr:subSystem + "/" + hb_ntos( oErr:subCode ) + " " + oErr:description + ;
               " " + oErr:operation + " OS " + hb_ntos( oErr:osCode )
   ENDIF
   AAdd( hLedger[ "errors" ], cWhat )
   RETURN


STATIC FUNCTION RecordSum()
   RETURN hb_MD5( STG->NAME + STG->CITY + Str( STG->AGE ) + STG->TS + Str( STG->THD ) + ;
                  Str( STG->INS ) + Str( STG->SEQ ) )

//-------------------------------------------------------------------//
//        Files under a lock: hb_vf*() is the same for a local name and
//        for "letof:..." at the server, so nothing is written twice
//-------------------------------------------------------------------//

STATIC FUNCTION LockOpen( cName )
   LOCAL pLock := hb_vfOpen( s_cVfDir + cName, FO_CREAT + FO_READWRITE )

   IF ! Empty( pLock ) .AND. ! hb_vfLock( pLock, 0, 1, HB_FLX_EXCLUSIVE + HB_FLX_WAIT )
      hb_vfClose( pLock )
      pLock := NIL
   ENDIF
   RETURN pLock


STATIC PROCEDURE LockClose( pLock )
   hb_vfUnlock( pLock, 0, 1 )
   hb_vfClose( pLock )
   RETURN


STATIC FUNCTION NextInstance()
   LOCAL pLock := LockOpen( "instance.lck" ), nInst := 0

   IF ! Empty( pLock )
      nInst := Val( hb_defaultValue( hb_vfLoad( s_cVfDir + "instance.no" ), "" ) ) + 1
      hb_vfSave( s_cVfDir + "instance.no", hb_ntos( nInst ) )
      LockClose( pLock )
   ENDIF
   RETURN nInst


STATIC FUNCTION JsonPlusOne()
   LOCAL pLock := LockOpen( "Shared.lck" )
   LOCAL cName := s_cVfDir + "Shared.json"
   LOCAL cKey  := "inst-" + StrZero( s_nInst, 5 )
   LOCAL cJson, hJson, lOk := .F.

   IF Empty( pLock )
      RETURN .F.
   ENDIF
   cJson := hb_vfLoad( cName )
   IF ! hb_vfExists( cName )
      hJson := { => }
   ELSEIF ! HB_ISSTRING( cJson ) .OR. hb_jsonDecode( cJson, @hJson ) != Len( cJson )
      hJson := NIL                                // damaged: leave it as evidence
   ENDIF
   IF HB_ISHASH( hJson )
      hJson[ cKey ]    := hb_HGetDef( hJson, cKey, 0 ) + 1
      hJson[ "total" ] := hb_HGetDef( hJson, "total", 0 ) + 1
      lOk := hb_vfSave( cName, hb_jsonEncode( hJson ) )
   ENDIF
   LockClose( pLock )
   RETURN lOk

//-------------------------------------------------------------------//
//                               Tables
//-------------------------------------------------------------------//

STATIC PROCEDURE OpenTable( cTable, cAlias )
   dbUseArea( .T.,, s_cDir + cTable + ".dbf", cAlias, .T. )
   IF cAlias == "STG" .AND. ordCount() == 0       // DBFCDX and LETO open the .cdx by themselves
      ordListAdd( s_cDir + cTable + ".cdx" )
   ENDIF
   RETURN


// All or nothing: a table in use can't be erased, so the tables go first.
// Waits up to 10 s for instances which are just ending.
STATIC FUNCTION ResetFolder()
   LOCAL aFile, cTable, nTry

   FOR EACH cTable IN { "Counter.dbf", "TestIndex.dbf" }
      nTry := 0
      DO WHILE hb_vfExists( s_cVfDir + cTable ) .AND. hb_vfErase( s_cVfDir + cTable ) != 0
         IF ++nTry > 20
            RETURN .F.
         ENDIF
         Snooze( 0.5 )
      ENDDO
   NEXT
   FOR EACH aFile IN hb_vfDirectory( s_cVfDir + "*" )
      IF hb_vfErase( s_cVfDir + aFile[ 1 ] ) != 0
         RETURN .F.
      ENDIF
   NEXT
   RETURN .T.


// Any number of instances may come here together: the first one creates
STATIC FUNCTION PrepareTables()
   LOCAL pLock, oErr, lOk := .F.
   FIELD NAME, CITY, INS

   IF ! hb_vfDirExists( s_cVfDir )
      hb_vfDirMake( s_cVfDir )
   ENDIF
   IF Empty( pLock := LockOpen( "prepare.lck" ) )
      ? "No access to files in", s_cDir, "FError", hb_ntos( FError() )
      IF FError() == 100
         ? "Set EnableFileFunc = 1 in letodb.ini"
      ENDIF
      RETURN .F.
   ENDIF
   BEGIN SEQUENCE WITH {| e | Break( e ) }
      IF ! hb_vfExists( s_cVfDir + "Counter.dbf" )
         dbCreate( s_cDir + "TestIndex.dbf", { { "NAME", "C", 19, 0 }, ;
                                               { "CITY", "C", 15, 0 }, ;
                                               { "AGE" , "N",  3, 0 }, ;
                                               { "TS"  , "C", 23, 0 }, ;
                                               { "THD" , "N",  5, 0 }, ;
                                               { "INS" , "N",  5, 0 }, ;
                                               { "SEQ" , "N",  7, 0 }, ;
                                               { "CHK" , "C", 32, 0 } } )
         USE ( s_cDir + "TestIndex.dbf" ) ALIAS STG EXCLUSIVE NEW
         INDEX ON NAME TAG IDX01 TO ( s_cDir + "TestIndex.cdx" )
         INDEX ON CITY TAG IDX02 TO ( s_cDir + "TestIndex.cdx" )
         INDEX ON INS  TAG IDX03 TO ( s_cDir + "TestIndex.cdx" )
         dbCloseArea()
         dbCreate( s_cDir + "Counter.dbf", { { "TOTAL", "N", 10, 0 } } )
         USE ( s_cDir + "Counter.dbf" ) ALIAS CNT EXCLUSIVE NEW
         dbAppend()
         REPLACE CNT->TOTAL WITH 0
         dbCloseArea()
      ENDIF
      lOk := .T.
   RECOVER USING oErr
      ? "Prepare:", oErr:description, oErr:operation, oErr:fileName
   END SEQUENCE
   LockClose( pLock )
   RETURN lOk

//-------------------------------------------------------------------//
//                     Is everything there, and right ?
//-------------------------------------------------------------------//

// { lPass, { line, ... } }
STATIC FUNCTION CheckAll( nStarted )
   LOCAL aLines := {}, aBad := {}, hWant := { => }, hErrors := { => }
   LOCAL aFile, cText, hDoc, hLed, cErr, cKey, xPrev, xKey, nOrder, hSeen, hJson
   LOCAL nInst := 0, nAdded := 0, nCounted := 0, nJson := 0, nMaxWait := 0, nAppend := 0, nLock := 0
   LOCAL nMaxOpen := 0, nOpen := 0, nWait := 0, nCPU := 0, nServer := 0, nThreads := 0
   LOCAL cFirst := "9", cLast := "0", cRowF := "", cRowL := "", nSpan
   LOCAL nRecs := 0, nTwice := 0, nWrong := 0, nMissing := 0, nUnknown := 0, nSort, nTimes, nValue

   // 1. What the threads say
   FOR EACH aFile IN hb_vfDirectory( s_cVfDir + "inst-*.json" )
      cText := hb_vfLoad( s_cVfDir + aFile[ 1 ] )
      hDoc  := NIL
      IF ! HB_ISSTRING( cText ) .OR. hb_jsonDecode( cText, @hDoc ) == 0
         AAdd( aBad, aFile[ 1 ] + " cannot be read" )
         LOOP
      ENDIF
      nInst++
      IF ! hDoc[ "done" ]
         AAdd( aBad, aFile[ 1 ] + ": still running, or crashed" )
         LOOP
      ENDIF
      nCPU    += hDoc[ "cpu" ]
      nServer += hDoc[ "srvcpu" ]
      FOR EACH hLed IN hDoc[ "ledgers" ]
         nThreads++
         nOpen    += hLed[ "open" ]
         nWait    += hLed[ "sumwait" ]
         nMaxOpen := Max( nMaxOpen, hLed[ "open" ] )
         nAdded   += hLed[ "added" ]
         nCounted += hLed[ "counted" ]
         nJson    += hLed[ "json" ]
         nAppend  += hLed[ "append" ]
         nLock    += hLed[ "lock" ]
         nMaxWait := Max( nMaxWait, hLed[ "maxwait" ] )
         hWant[ hb_ntos( hDoc[ "inst" ] ) + "/" + hb_ntos( hLed[ "thd" ] ) ] := hLed[ "added" ]
         IF hLed[ "found" ] != hLed[ "added" ] .AND. hLed[ "found" ] >= 0
            AAdd( aBad, "instance " + hb_ntos( hDoc[ "inst" ] ) + " thread " + hb_ntos( hLed[ "thd" ] ) + " wrote " + ;
                        hb_ntos( hLed[ "added" ] ) + " but found " + hb_ntos( hLed[ "found" ] ) + " through the index" )
         ENDIF
         FOR EACH cErr IN hLed[ "errors" ]
            hErrors[ cErr ] := hb_HGetDef( hErrors, cErr, 0 ) + 1
         NEXT
      NEXT
   NEXT
   IF HB_ISNUMERIC( nStarted ) .AND. nInst < nStarted
      AAdd( aBad, hb_ntos( nStarted - nInst ) + " of " + hb_ntos( nStarted ) + " instances never got to work" )
   ENDIF
   FOR EACH nTimes IN hErrors
      AAdd( aBad, hb_ntos( nTimes ) + " * " + nTimes:__enumKey() )
   NEXT

   // 2. Every record once, contents right
   OpenTable( "TestIndex", "CHK" )
   ordListAdd( s_cDir + "TestIndex.cdx" )
   dbSetOrder( 0 )
   hSeen := { => }
   dbGoTop()
   DO WHILE ! Eof()
      nRecs++
      IF ! ( CHK->CHK == CHK->( hb_MD5( FIELD->NAME + FIELD->CITY + Str( FIELD->AGE ) + FIELD->TS + ;
                                Str( FIELD->THD ) + Str( FIELD->INS ) + Str( FIELD->SEQ ) ) ) )
         nWrong++
      ENDIF
      IF CHK->TS < cFirst .AND. ! Empty( CHK->TS )
         cFirst := CHK->TS
         cRowF  := RecordRow()
      ENDIF
      IF CHK->TS > cLast
         cLast := CHK->TS
         cRowL := RecordRow()
      ENDIF
      cKey := hb_ntos( CHK->INS ) + "/" + hb_ntos( CHK->THD )
      IF ! cKey $ hWant
         nUnknown++
      ELSE
         IF ! cKey $ hSeen
            hSeen[ cKey ] := { => }
         ENDIF
         IF CHK->SEQ $ hSeen[ cKey ]
            nTwice++
         ENDIF
         hSeen[ cKey ][ CHK->SEQ ] := .T.
      ENDIF
      dbSkip()
   ENDDO
   FOR EACH nValue IN hWant
      cKey := nValue:__enumKey()
      nMissing += Max( 0, nValue - iif( cKey $ hSeen, Len( hSeen[ cKey ] ), 0 ) )
   NEXT
   AAdd( aLines, ServerLimits() )
   AAdd( aLines, "Instances " + hb_ntos( nInst ) + ", longest wait for one append or lock " + hb_ntos( nMaxWait ) + " s" )
   IF nThreads > 0
      AAdd( aLines, "Connect and open: longest " + hb_ntos( nMaxOpen ) + " s, average " + hb_ntos( Round( nOpen / nThreads, 2 ) ) + ;
                    " s; all appends of a thread: average " + hb_ntos( Round( nWait / nThreads, 2 ) ) + " s" )
      AAdd( aLines, "CPU time of the programs " + hb_ntos( Int( nCPU ) ) + " s, server used " + ;
                    hb_ntos( Int( nServer / nInst ) ) + "% of one CPU" )
   ENDIF
   AAdd( aLines, "Refused and repeated: appends " + hb_ntos( nAppend ) + ", record locks " + hb_ntos( nLock ) )
   AAdd( aLines, "Records   written " + hb_ntos( nAdded ) + ", in the table " + hb_ntos( nRecs ) )
   IF nRecs > 0
      nSpan := Max( 0.001, ( hb_CToT( cLast, "yyyy-mm-dd", "hh:mm:ss.fff" ) - hb_CToT( cFirst, "yyyy-mm-dd", "hh:mm:ss.fff" ) ) * 86400 )
      AAdd( aLines, cRowF )
      AAdd( aLines, cRowL )
      AAdd( aLines, "First to last record " + hb_ntos( Round( nSpan, 3 ) ) + " s, " + ;
                    hb_ntos( Int( nRecs / nSpan ) ) + " records/s" )
   ENDIF
   BadIf( aBad, nMissing, "records are missing" )
   BadIf( aBad, nTwice,   "records are there twice" )
   BadIf( aBad, nUnknown, "records nobody has written" )
   BadIf( aBad, nWrong,   "records with wrong contents" )
   BadIf( aBad, Abs( LastRec() - nAdded ), "difference of LastRec() to the records written" )

   // 3. Every index tag has every record once, in order
   FOR nOrder := 1 TO 3
      dbSetOrder( nOrder )
      hSeen  := { => }
      nSort  := 0
      xPrev  := NIL
      dbGoTop()
      DO WHILE ! Eof()
         xKey := FieldGet( FieldPos( { "NAME", "CITY", "INS" }[ nOrder ] ) )
         IF xPrev != NIL .AND. xKey < xPrev
            nSort++
         ENDIF
         xPrev := xKey
         hSeen[ RecNo() ] := .T.
         dbSkip()
      ENDDO
      AAdd( aLines, "Index " + ordName( nOrder ) + " has " + hb_ntos( Len( hSeen ) ) + " records" )
      BadIf( aBad, Abs( nRecs - Len( hSeen ) ), "records differ between table and index " + ordName( nOrder ) )
      BadIf( aBad, nSort, "keys out of order in index " + ordName( nOrder ) )
   NEXT
   dbCloseArea()

   // 4. The two counters
   OpenTable( "Counter", "CHK" )
   nValue := CHK->TOTAL
   dbCloseArea()
   AAdd( aLines, "Counter   " + hb_ntos( nValue ) + " of " + hb_ntos( nCounted ) )
   BadIf( aBad, nCounted - nValue, "updates of Counter.dbf lost" )
   IF nJson > 0
      cText := hb_vfLoad( s_cVfDir + "Shared.json" )
      IF HB_ISSTRING( cText ) .AND. hb_jsonDecode( cText, @hJson ) == Len( cText )
         nValue := hJson[ "total" ]
         AAdd( aLines, "Json      " + hb_ntos( nValue ) + " of " + hb_ntos( nJson ) )
         BadIf( aBad, nJson - nValue, "updates of Shared.json lost" )
         nTimes := 0
         FOR EACH nValue IN hJson
            IF ! ( nValue:__enumKey() == "total" )
               nTimes += nValue
            ENDIF
         NEXT
         BadIf( aBad, nJson - nTimes, "updates of single instances lost in Shared.json" )
      ELSE
         AAdd( aBad, "Shared.json is damaged" )
      ENDIF
   ENDIF

   IF nAdded == 0
      AAdd( aBad, "nothing was written" )
   ENDIF
   AEval( aBad, {| c, i | iif( i <= 20, AAdd( aLines, "BAD: " + c ), NIL ) } )
   IF Len( aBad ) > 20
      AAdd( aLines, "BAD: and " + hb_ntos( Len( aBad ) - 20 ) + " more" )
   ENDIF
   AAdd( aLines, "VERDICT: " + iif( Empty( aBad ), "PASS", "FAIL" ) )
   RETURN { Empty( aBad ), aLines }


// 3812 is the port of the author's server, the LetoDBf default is 2812
STATIC FUNCTION ServerAddr()
   RETURN EnvStr( "B_BIG_SERVER", "//127.0.0.1:3812/" )


// Kits of both sides and what letodb.ini of the running server allows
STATIC FUNCTION ServerLimits()
   LOCAL aInfo, cText

   IF ! s_lLeto
      RETURN "DBFCDX, no server"
   ENDIF
   cText := ServerAddr() + ";Kit client " + LETOF_CLIENTKIT() + ", server " + LETOF_SERVERKIT()
   aInfo := leto_MgGetInfo()
   IF HB_ISARRAY( aInfo ) .AND. Len( aInfo ) >= 24
      cText += ", Users_Max " + aInfo[ 23 ] + ", Tables_Max " + aInfo[ 24 ]
   ENDIF
   RETURN cText


// Percent of one CPU, since the instance before has asked
STATIC FUNCTION ServerCPU()
   LOCAL aInfo := iif( s_lLeto, leto_MgGetInfo(), NIL )
   RETURN iif( HB_ISARRAY( aInfo ) .AND. Len( aInfo ) >= 18, Val( aInfo[ 18 ] ), 0 )


STATIC FUNCTION RecordRow()
   RETURN CHK->NAME + " " + CHK->CITY + " " + Str( CHK->AGE ) + " " + CHK->TS + " " + ;
          Str( CHK->THD ) + " " + Str( CHK->INS )


STATIC PROCEDURE BadIf( aBad, nCount, cText )
   IF nCount != 0
      AAdd( aBad, hb_ntos( nCount ) + " " + cText )
   ENDIF
   RETURN


STATIC FUNCTION ShowLines( aCheck )
   AEval( aCheck[ 2 ], {| c | QOut( StrTran( c, ";", "  " ) ) } )
   RETURN aCheck[ 1 ]


STATIC FUNCTION ShowAlert( aCheck )
   LOCAL cMsg := "", nArea := Select( "STG" )
   AEval( aCheck[ 2 ], {| c | cMsg += c + ";" } )
   dbSelectArea( nArea )
   RETURN Alert( cMsg )


STATIC FUNCTION EnvStr( cName, cDefault )
   LOCAL cValue := GetEnv( cName )
   RETURN iif( Empty( cValue ), cDefault, cValue )
