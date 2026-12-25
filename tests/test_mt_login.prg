/*
 * Threads get connections with the login of the application, without a
 * leto_Connect() of their own.
 *
 * Needs a disposable server with Pass_for_Login = 1. The user has to exist and
 * needs admin rights: started with the server option off, "setup" adds it.
 *
 * build: hbmk2 test_mt_login.prg ( tests/hbmk.hbm links with -mt )
 * run:   ./test_mt_login setup 127.0.0.1:2812 admin secret
 *        ( set Pass_for_Login = 1 and restart the server )
 *        ./test_mt_login 127.0.0.1:2812 admin secret [ 127.0.0.1:2820 ]
 * The optional second server has the same user and also Pass_for_Login = 1.
 */

REQUEST LETO

#include "set.ch"

STATIC s_nFail := 0
STATIC s_cAddr

PROCEDURE Main( cAddr, cUser, cPass, cAddr2 )

   LOCAL i, n, x, aThreads

   IF Lower( hb_defaultValue( cAddr, "" ) ) == "setup" .AND. PCount() == 4
      /* here the parameters are: setup, address, user, password */
      IF leto_Connect( cUser ) >= 0 .AND. leto_UserAdd( cPass, cAddr2, "YYY" ) .AND. leto_UserFlush()
         ? "user added"
         RETURN
      ENDIF
      ? "setup failed"
      ErrorLevel( 2 )
      RETURN
   ENDIF
   IF Empty( cPass )
      ? "Specify a disposable server host:port, user and password."
      ErrorLevel( 2 )
      RETURN
   ENDIF
   s_cAddr := cAddr
   Set( _SET_AUTOPEN, .F. )

   Check( leto_Connect( cAddr ) < 0, "the server refuses a connection without login" )
   Check( leto_Connect( cAddr, cUser, cPass + "x" ) < 0, "and one with a wrong password" )
   Check( ! InThread( {|| UseIt( "mtlogin" ) } ), "a thread can't do more" )
   Check( leto_Connect( cAddr, cUser, cPass ) >= 0, "login" )
   rddSetDefault( "LETO" )
   dbCreate( "mtlogin", { { "N", "N", 5, 0 } } )
   dbUseArea( .T.,, "mtlogin", "MK", .F. )
   dbAppend()
   FIELD->N := 4711
   dbCloseArea()

   Check( InThread( {|| UseIt( "mtlogin" ) } ), "USE in a thread without leto_Connect()" )
   Check( InThread( {|| UseIt( "//" + s_cAddr + "/mtlogin" ) } ), "same with the server in the name" )
   Check( InThread( {|| leto_Connect( s_cAddr ) >= 0 .AND. UseIt( "mtlogin" ) } ), "leto_Connect() without login in a thread" )

   aThreads := {}
   FOR i := 1 TO 8
      AAdd( aThreads, hb_threadStart( @InThread(), {|| UseIt( "mtlogin" ) } ) )
   NEXT
   n := 0
   FOR EACH i IN aThreads
      x := NIL
      hb_threadJoin( i, @x )
      IF hb_defaultValue( x, .F. )
         n++
      ENDIF
   NEXT
   Check( n == 8, "8 threads at once" )

   /* a thread with a user of its own: no admin and no write access.
      With one shared connection for all threads there is only one user. */
   IF Empty( GetEnv( "LETO_SHARED_POOL" ) )
      Check( leto_UserAdd( "mtguest", "guest", "NNN" ), "second user added" )
      Check( InThread( {|| leto_Connect( s_cAddr, "mtguest", "guest" ) >= 0 .AND. ;
         ! leto_UserAdd( "mtnever", "x", "YYY" ) .AND. UseIt( "mtlogin" ) } ), "a thread as this user" )
      Check( InThread( {|| UseIt( "mtlogin" ) .AND. leto_UserRights( "mtguest", "NNN" ) } ), "the next one again as the first user" )
      Check( ! InThread( {|| leto_Connect( s_cAddr, "mtguest", "wrong" ) >= 0 } ), "wrong password in a thread is refused" )
   ENDIF

   Check( leto_UserPasswd( cUser, "changed" ), "password changed" )
   Check( InThread( {|| UseIt( "mtlogin" ) } ), "a new thread uses the new one" )
   Check( leto_UserPasswd( cUser, cPass ), "password as before" )
   Check( InThread( {|| UseIt( "mtlogin" ) } ), "also for a new thread" )

   IF ! Empty( cAddr2 )
      Check( leto_Connect( cAddr2, cUser, cPass ) >= 0, "second server" )
      dbCreate( "//" + cAddr2 + "/mtlogin2", { { "N", "N", 5, 0 } } )
      dbUseArea( .T.,, "//" + cAddr2 + "/mtlogin2", "MK", .F. )
      dbAppend()
      FIELD->N := 4711
      dbCloseArea()
      Check( InThread( {|| UseIt( "//" + cAddr2 + "/mtlogin2" ) } ), "a thread at the second server" )
      Check( InThread( {|| UseIt( "//" + s_cAddr + "/mtlogin" ) .AND. UseIt( "//" + cAddr2 + "/mtlogin2" ) } ), "at both" )
      dbDrop( "//" + cAddr2 + "/mtlogin2" )
      leto_Disconnect( "//" + cAddr2 + "/" )
   ENDIF

   leto_Connect( cAddr )
   leto_UserDelete( "mtguest" )
   dbDrop( "//" + cAddr + "/mtlogin" )
   leto_Disconnect()
   Check( ! InThread( {|| UseIt( "mtlogin" ) } ), "no login is left after leto_Disconnect()" )

   ? iif( s_nFail == 0, "ALL PASSED", hb_ntos( s_nFail ) + " FAILED" )
   ErrorLevel( iif( s_nFail == 0, 0, 1 ) )

   RETURN

STATIC PROCEDURE Check( lOk, cText )

   IF ! lOk
      s_nFail++
   ENDIF
   ? iif( lOk, "ok    ", "FAIL  " ) + cText

   RETURN

STATIC FUNCTION InThread( bCode )

   LOCAL x

   hb_threadJoin( hb_threadStart( @Safe(), bCode ), @x )

   RETURN ValType( x ) == "L" .AND. x

STATIC FUNCTION Safe( bCode )

   LOCAL x := .F.

   BEGIN SEQUENCE WITH {| e | Break( e ) }
      x := Eval( bCode )
   RECOVER
      x := .F.
   END SEQUENCE

   RETURN x

STATIC FUNCTION UseIt( cTable )

   LOCAL lOk

   dbUseArea( .T., "LETO", cTable, "RD", .T. )
   lOk := FIELD->N == 4711
   dbCloseArea()

   RETURN lOk
