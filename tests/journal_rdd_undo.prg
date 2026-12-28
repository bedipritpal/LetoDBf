/* Disposable Linux integration probe. Run in an empty temporary directory. */
REQUEST DBFCDX
PROCEDURE Main( cDir )
   LOCAL cFile := hb_DirSepAdd( cDir ) + "probe.dbf"
   LOCAL cJournal := hb_DirSepAdd( cDir ) + "undo.log"
   LOCAL cProbe := "jprobe:" + cFile
   LOCAL oError
   IF Empty( cDir ) .OR. File( cFile ) .OR. File( cJournal )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF ! JournalProbeRegister()
      ErrorLevel( 2 )
      RETURN
   ENDIF
   BEGIN SEQUENCE WITH {|e| Break( e ) }
      dbCreate( cFile, {{"ID","N",6,0},{"QTY","N",8,0},{"NOTE","M",10,0}}, "DBFCDX" )
      dbUseArea( .T., "DBFCDX", cFile, "SEED", .F., .F. )
      INDEX ON ID TAG ID
      dbAppend()
      FieldPut( 1, 1 )
      FieldPut( 2, 10 )
      FieldPut( 3, "first memo" )
      dbAppend()
      FieldPut( 1, 2 )
      FieldPut( 2, 20 )
      FieldPut( 3, "second memo" )
      dbCloseArea()

      IF ! JournalProbeBegin( cJournal )
         Break( "Cannot begin rollback probe" )
      ENDIF
      dbUseArea( .T., "DBFCDX", cProbe, "WORK", .F., .F. )
      OrdSetFocus( "ID" )
      IF ! dbSeek( 1 )
         Break( "Missing seed" )
      ENDIF
      FieldPut( 1, 3 )
      FieldPut( 3, "changed memo" )
      dbCommit()
      dbAppend()
      FieldPut( 1, 4 )
      FieldPut( 2, 40 )
      FieldPut( 3, "appended memo" )
      dbCommit()
      dbDelete()
      dbCommit()
      dbCloseArea()
      IF ! JournalProbeEnd( .F. )
         Break( "Rollback failed" )
      ENDIF
      dbUseArea( .T., "DBFCDX", cFile, "VERIFY", .F., .T. )
      OrdSetFocus( "ID" )
      IF RecCount() != 2 .OR. ! dbSeek( 1 ) .OR. RTrim( FieldGet( 3 ) ) != "first memo" .OR. dbSeek( 3 )
         Break( "Rollback verification failed" )
      ENDIF
      IF ! dbSeek( 2 ) .OR. RTrim( FieldGet( 3 ) ) != "second memo"
         Break( "Rollback index verification failed" )
      ENDIF
      dbCloseArea()

      IF ! JournalProbeBegin( cJournal )
         Break( "Cannot begin commit probe" )
      ENDIF
      dbUseArea( .T., "DBFCDX", cProbe, "WORK", .F., .F. )
      OrdSetFocus( "ID" )
      IF ! dbSeek( 1 )
         Break( "Missing record for commit" )
      ENDIF
      FieldPut( 1, 3 )
      FieldPut( 3, "committed memo" )
      dbCommit()
      dbCloseArea()
      IF ! JournalProbeEnd( .T. )
         Break( "Commit failed" )
      ENDIF
      dbUseArea( .T., "DBFCDX", cFile, "VERIFY", .F., .T. )
      OrdSetFocus( "ID" )
      IF ! dbSeek( 3 ) .OR. RTrim( FieldGet( 3 ) ) != "committed memo" .OR. dbSeek( 1 )
         Break( "Commit verification failed" )
      ENDIF
      dbCloseArea()
   RECOVER USING oError
      OutStd( "Probe failed: " + hb_ValToExp( oError ) + Chr(10) )
      ErrorLevel( 1 )
   END SEQUENCE
   RETURN
