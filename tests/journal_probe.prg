/* Run only in a new disposable directory. No production journal is enabled. */
REQUEST DBFCDX
PROCEDURE Main( cDirectory )
   LOCAL cFile, cPhysical, oError
   IF Empty( cDirectory ) .OR. ! JournalProbeRegister()
      ErrorLevel( 2 )
      RETURN
   ENDIF
   cPhysical := hb_DirSepAdd( cDirectory ) + "probe.dbf"
   IF File( cPhysical ) .OR. File( hb_FNameExtSet( cPhysical, ".cdx" ) ) .OR. ;
         File( hb_FNameExtSet( cPhysical, ".fpt" ) )
      OutStd( "Probe requires an empty disposable directory." + Chr(10) )
      ErrorLevel( 2 )
      RETURN
   ENDIF
   cFile := "jprobe:" + cPhysical
   BEGIN SEQUENCE WITH {|e| Break( e ) }
      dbCreate( cFile, {{"ID","N",6,0},{"QTY","N",8,0},{"NOTE","M",10,0}}, "DBFCDX" )
      dbUseArea( .T., "DBFCDX", cFile, "PROBE", .F., .F. )
      INDEX ON ID TAG ID
      dbAppend()
      FieldPut( 1, 1 )
      FieldPut( 2, 10 )
      FieldPut( 3, "first memo" )
      dbCommit()
      dbAppend()
      FieldPut( 1, 2 )
      FieldPut( 2, 20 )
      FieldPut( 3, "second memo" )
      dbCommit()
      dbGoTop()
      FieldPut( 1, 3 )
      FieldPut( 3, "updated memo" )
      dbCommit()
      dbDelete()
      dbCommit()
      dbCloseArea()
      /* Reopen without the probe driver to verify the physical files. */
      dbUseArea( .T., "DBFCDX", cPhysical, "VERIFY", .F., .T. )
      OrdSetFocus( "ID" )
      IF ! dbSeek( 3 ) .OR. ! Deleted() .OR. RTrim( FieldGet( 3 ) ) != "updated memo"
         Break( "Physical verification failed" )
      ENDIF
      IF ! dbSeek( 2 ) .OR. RTrim( FieldGet( 3 ) ) != "second memo"
         Break( "Index or memo verification failed" )
      ENDIF
      dbCloseArea()
   RECOVER USING oError
      OutStd( "Probe failed: " + hb_ValToExp( oError ) + Chr(10) )
      ErrorLevel( 1 )
   END SEQUENCE
   RETURN
