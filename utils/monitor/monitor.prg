/*
 * LetoDBf server traffic monitor.
 *
 * Samples cumulative management counters. No server-side instrumentation
 * or connection/table enumeration is used.
 */

#include "hwgui.ch"
#include "hbclass.ch"
#include "rddleto.ch"

REQUEST LETO
#ifdef __PLATFORM__WINDOWS
REQUEST HB_CODEPAGE_UTF8
#endif

STATIC s_oWindow
STATIC s_oGraph
STATIC s_oStatus
STATIC s_oTitle
STATIC s_oDownload
STATIC s_oDownloadValue
STATIC s_oUpload
STATIC s_oUploadValue
STATIC s_oDetails
STATIC s_oStarted
STATIC s_oTimer
STATIC s_oUptimeTimer
STATIC s_cAddress
STATIC s_cUser
STATIC s_cPassword
STATIC s_cLanguage := "pt"
STATIC s_aTextKeys := { "windowTitle", "disconnected", "noConnection", ;
   "connected", "connections", "ratesIncoming", "ratesOutgoing", "activeConnections", ;
   "statsError", "started", "activeFor", "day", "exit", "trayToggle", ;
   "trayTooltip", "offline", "trafficTitle", "downloadRate", "uploadRate", ;
   "cpu", "samples" }
STATIC s_aTextValues := {}
STATIC s_dStarted
STATIC s_cStartedTime := ""
STATIC s_nStartedSeconds := 0
STATIC s_nInterval := 10
STATIC s_lConnected := .F.
STATIC s_nOldRead := 0
STATIC s_nOldSent := 0
STATIC s_nLastSample := 0
STATIC s_aReadRate := {}
STATIC s_aSentRate := {}
STATIC s_nSampleCount := 0
STATIC s_bPreviousErrorBlock
STATIC s_cDebugLog := ""
#ifdef __PLATFORM__WINDOWS
STATIC s_hTrayGraphIcon := Nil
#define MON_WINDOW_WIDTH 500
#define MON_WINDOW_HEIGHT 360
#define MON_STATUS_WIDTH 460
#define MON_STARTED_WIDTH 460
#define MON_GRAPH_WIDTH 460
#define MON_GRAPH_HEIGHT 170
#define MON_GRAPH_Y 76
#define MON_TITLE_Y 8
#define MON_STATUS_Y 30
#define MON_STARTED_Y 52
#define MON_DOWNLOAD_Y 250
#define MON_UPLOAD_Y 272
#define MON_DETAILS_Y 294
#define MON_BUTTON_X 390
#define MON_BUTTON_Y 320
#else
#define MON_WINDOW_WIDTH 620
#define MON_WINDOW_HEIGHT 420
#define MON_STATUS_WIDTH 570
#define MON_STARTED_WIDTH 570
#define MON_GRAPH_WIDTH 570
#define MON_GRAPH_HEIGHT 220
#define MON_GRAPH_Y 82
#define MON_TITLE_Y 8
#define MON_STATUS_Y 32
#define MON_STARTED_Y 56
#define MON_DOWNLOAD_Y 306
#define MON_UPLOAD_Y 328
#define MON_DETAILS_Y 350
#define MON_BUTTON_X 500
#define MON_BUTTON_Y 376
#endif

#ifdef __PLATFORM__WINDOWS
CLASS HMonitorWindow INHERIT HMainWindow
   METHOD onEvent( msg, wParam, lParam )
ENDCLASS

METHOD onEvent( msg, wParam, lParam ) CLASS HMonitorWindow

   IF ::lTray .AND. ( msg == WM_CLOSE .OR. ;
      ( msg == WM_SYSCOMMAND .AND. hwg_PtrToUlong( wParam ) == SC_CLOSE ) )
      ::Hide()
      RETURN 0
   ENDIF
   /* HMainWindow's WM_SIZE dispatcher calls hwg_onWndSize(), which then
    * dispatches WM_SIZE through Super. For a subclass of HMainWindow this
    * re-enters the same dispatcher indefinitely. The monitor has fixed-size
    * controls, so let Windows handle WM_SIZE without the HMainWindow path. */
   IF msg == WM_SIZE
      RETURN -1
   ENDIF
RETURN ::Super:onEvent( msg, wParam, lParam )
#endif

FUNCTION Main( cAddress, cInterval, cUser, cPassword )
   LOCAL oTrayIcon := Nil, oTrayMenu := Nil

#ifdef __PLATFORM__WINDOWS
   /* PRG literals are stored as UTF-8 and the Windows HwGUI library is
    * built in Unicode mode. Keep Harbour's active codepage in sync. */
   HB_CDPSELECT( "UTF8" )
#endif

   s_cLanguage := MonitorLanguage()
   SetMonitorTexts()

   s_dStarted := Date()
   s_nStartedSeconds := Seconds()
   s_cStartedTime := Left( Time(), 5 )
   s_cDebugLog := ""
   s_bPreviousErrorBlock := ErrorBlock( {|oError| MonitorErrorBlock( oError )} )
   LogMonitor( "Starting LetoDBf Monitor" )

   s_cAddress := cAddress
   s_cUser := cUser
   s_cPassword := cPassword
   IF VALTYPE( s_cAddress ) != "C" .OR. EMPTY( s_cAddress )
      s_cAddress := "127.0.0.1:2812"
   ENDIF
   IF VALTYPE( cInterval ) == "C" .AND. VAL( cInterval ) > 0
      s_nInterval := MAX( 5, VAL( cInterval ) )
   ENDIF
   IF LEFT( s_cAddress, 2 ) != "//"
      s_cAddress := "//" + s_cAddress
   ENDIF
   IF RIGHT( s_cAddress, 1 ) != "/"
      s_cAddress += "/"
   ENDIF

   RddSetDefault( "LETO" )

#ifdef __PLATFORM__WINDOWS
   s_oWindow := HMonitorWindow():New( WND_MAIN, oTrayIcon, Nil, Nil, ;
      100, 100, MON_WINDOW_WIDTH, MON_WINDOW_HEIGHT, MonitorText( "windowTitle" ) )
#else
   s_oWindow := HMainWindow():New( WND_MAIN, oTrayIcon, Nil, Nil, ;
      100, 100, MON_WINDOW_WIDTH, MON_WINDOW_HEIGHT, MonitorText( "windowTitle" ) )
#endif

#ifdef __PLATFORM__WINDOWS
   /* The default main-window background comes from COLOR_WINDOW and stays
    * light. Give the window a HwGUI dark palette brush when Windows is in
    * dark app mode; onEraseBk() then paints the client area with this brush. */
   IF hwg_ShouldAppsUseDarkMode()
      s_oWindow:SetColor( Nil, hwg_DarkThemeColor( 0 ), .T. )
   ENDIF
#endif

   @ 20, MON_TITLE_Y SAY s_oTitle CAPTION MonitorText( "trafficTitle" ) ;
      SIZE MON_STATUS_WIDTH, 20 OF s_oWindow STYLE SS_CENTER
   @ 20, MON_STATUS_Y SAY s_oStatus CAPTION MonitorText( "disconnected" ) ;
      SIZE MON_STATUS_WIDTH, 22 OF s_oWindow
   @ 20, MON_STARTED_Y SAY s_oStarted CAPTION "" ;
      SIZE MON_STARTED_WIDTH, 22 OF s_oWindow
   @ 20, MON_DOWNLOAD_Y SAY s_oDownload CAPTION "" ;
      SIZE 300, 22 OF s_oWindow COLOR 0x3DAEE9
   @ 320, MON_DOWNLOAD_Y SAY s_oDownloadValue CAPTION "" ;
      SIZE 160, 22 OF s_oWindow COLOR 0x3DAEE9 STYLE SS_RIGHT
   @ 20, MON_UPLOAD_Y SAY s_oUpload CAPTION "" ;
      SIZE 300, 22 OF s_oWindow COLOR 0xF47750
   @ 320, MON_UPLOAD_Y SAY s_oUploadValue CAPTION "" ;
      SIZE 160, 22 OF s_oWindow COLOR 0xF47750 STYLE SS_RIGHT
   @ 20, MON_DETAILS_Y SAY s_oDetails CAPTION MonitorText( "connections" ) + ": --" ;
      SIZE MON_GRAPH_WIDTH, 22 OF s_oWindow
   @ 20, MON_GRAPH_Y GRAPH s_oGraph DATA Nil SIZE MON_GRAPH_WIDTH, MON_GRAPH_HEIGHT OF s_oWindow
   s_oGraph:nGraphs := 2
   s_oGraph:aColors := { 0x3DAEE9, 0xF47750 }
   s_oGraph:lGridY := .T.
   s_oGraph:x1Def := 76
   s_oGraph:x2Def := 5
   s_oGraph:y1Def := 7
   /* Leave room for the zero-value Y-axis label below the baseline. */
   s_oGraph:y2Def := 10

   @ MON_BUTTON_X, MON_BUTTON_Y BUTTON MonitorText( "exit" ) SIZE 90, 28 OF s_oWindow ;
      ON CLICK {|| ExitMonitor() }

#ifdef __PLATFORM__WINDOWS
   CONTEXT MENU oTrayMenu
      MENUITEM MonitorText( "trayToggle" ) ACTION {|| ToggleWindow() }
      SEPARATOR
      MENUITEM MonitorText( "exit" ) ACTION {|| ExitMonitor() }
   ENDMENU
#endif

   /* Windows needs a native HICON; GTK4 takes its icon from the theme. */
#ifdef __PLATFORM__WINDOWS
   oTrayIcon := HIcon():AddResource( 32512, 0, 0, 0, .T. )
#endif
#ifdef __PLATFORM__WINDOWS
   s_oWindow:InitTray( oTrayIcon, {|| ToggleWindow() }, oTrayMenu, ;
      MonitorText( "trayTooltip" ) + " - " + s_cAddress )
#else
   s_oWindow:InitTray( oTrayIcon, {|| ToggleWindow() }, oTrayMenu, ;
      MonitorText( "trayTooltip" ) + " - " + s_cAddress, ;
      "network-transmit-receive" )
#endif

   SET TIMER s_oTimer OF s_oWindow VALUE ( s_nInterval * 1000 ) ;
      ACTION {|| SampleServer() }
   SET TIMER s_oUptimeTimer OF s_oWindow VALUE 1000 ;
      ACTION {|| UpdateUptime() }
   UpdateUptime()

   SampleServer()
   /* ACTIVATE NOSHOW: start in the tray; the first click opens the graph. */
   s_oWindow:lHide := .T.
   s_oWindow:Activate( .F., .F., .F., .F. )

   IF s_lConnected
      leto_Disconnect( s_cAddress )
      s_lConnected := .F.
   ENDIF
#ifdef __PLATFORM__WINDOWS
   IF ! Empty( s_hTrayGraphIcon )
      leto_monitor_destroyicon( s_hTrayGraphIcon )
      s_hTrayGraphIcon := Nil
   ENDIF
#endif
RETURN Nil

STATIC FUNCTION MonitorLanguage()
   LOCAL cLocale := ""
   LOCAL nPos

#ifdef __PLATFORM__WINDOWS
   cLocale := leto_monitor_language()
#else
   cLocale := hb_GetEnv( "LANGUAGE" )
   IF EMPTY( cLocale )
      cLocale := hb_GetEnv( "LC_ALL" )
   ENDIF
   IF EMPTY( cLocale )
      cLocale := hb_GetEnv( "LC_MESSAGES" )
   ENDIF
   IF EMPTY( cLocale )
      cLocale := hb_GetEnv( "LANG" )
   ENDIF
#endif

   cLocale := LOWER( ALLTRIM( cLocale ) )
   nPos := AT( ":", cLocale )
   IF nPos > 0
      cLocale := LEFT( cLocale, nPos - 1 )
   ENDIF
   nPos := AT( "_", cLocale )
   IF nPos == 0
      nPos := AT( "-", cLocale )
   ENDIF
   IF nPos == 0
      nPos := AT( ".", cLocale )
   ENDIF
   IF nPos == 0
      nPos := AT( "@", cLocale )
   ENDIF
   IF nPos > 0
      cLocale := LEFT( cLocale, nPos - 1 )
   ENDIF

   IF AScan( { "pt", "en", "zh", "fr", "es", "it", "hi", "ru" }, ;
      {|cItem| cItem == cLocale} ) == 0
      cLocale := "pt"
   ENDIF
RETURN cLocale

STATIC FUNCTION SetMonitorTexts()
   DO CASE
   CASE s_cLanguage == "en"
      s_aTextValues := { "LetoDBf Monitor", "Disconnected", ;
         "No connection to", "Connected to", "Connections", "In", "Out", ;
         "Active connections", "No access to management statistics", ;
         "Started", "running for", "d", "Exit", "Open/Close monitor", ;
         "LetoDBf Monitor", "offline", "LetoDBf Traffic", "Download rate", ;
         "Upload rate", "CPU", "Samples" }
   CASE s_cLanguage == "zh"
      s_aTextValues := { "LetoDBf 流量监视器", "未连接", "无法连接到", ;
         "已连接到", "连接数", "入", "出", "活动连接", "无法访问管理统计信息", ;
         "开始时间", "已运行", "天", "退出", "打开/关闭监视器", ;
         "LetoDBf 流量监视器", "离线", "LetoDBf 流量", "下载速度", ;
         "上传速度", "CPU", "采样数" }
   CASE s_cLanguage == "fr"
      s_aTextValues := { "Moniteur LetoDBf", "Déconnecté", ;
         "Connexion impossible à", "Connecté à", "Connexions", "Entrée", "Sortie", ;
         "Connexions actives", "Accès aux statistiques de gestion impossible", ;
         "Début", "actif depuis", "j", "Quitter", ;
         "Ouvrir/Fermer le moniteur", "Moniteur LetoDBf", "hors service", ;
         "Trafic LetoDBf", "Débit descendant", "Débit montant", "CPU", "Mesures" }
   CASE s_cLanguage == "es"
      s_aTextValues := { "Monitor LetoDBf", "Desconectado", ;
         "Sin conexión con", "Conectado a", "Conexiones", "Bajada", "Subida", ;
         "Conexiones activas", "Sin acceso a las estadísticas de administración", ;
         "Inicio", "activo durante", "d", "Salir", ;
         "Abrir/Cerrar monitor", "Monitor LetoDBf", "fuera de servicio", ;
         "Tráfico LetoDBf", "Tasa de descarga", "Tasa de subida", "CPU", "Muestras" }
   CASE s_cLanguage == "it"
      s_aTextValues := { "Monitor LetoDBf", "Disconnesso", ;
         "Nessuna connessione a", "Connesso a", "Connessioni", "Ricev.", "Invio", ;
         "Connessioni attive", "Statistiche di gestione non accessibili", ;
         "Avvio", "attivo da", "g", "Esci", "Apri/Chiudi monitor", ;
         "Monitor LetoDBf", "non disponibile", "Traffico LetoDBf", ;
         "Velocità di download", "Velocità di upload", "CPU", "Campioni" }
   CASE s_cLanguage == "hi"
      s_aTextValues := { "LetoDBf मॉनिटर", "डिस्कनेक्ट किया गया", ;
         "कनेक्शन नहीं है", "इससे जुड़ा है", "कनेक्शन", "डाउनलोड", "अपलोड", ;
         "सक्रिय कनेक्शन", "प्रबंधन आँकड़ों तक पहुँच नहीं है", ;
         "शुरू", "से सक्रिय", "दि.", "बाहर निकलें", ;
         "मॉनिटर खोलें/बंद करें", "LetoDBf मॉनिटर", "सेवा बंद", ;
         "LetoDBf ट्रैफ़िक", "डाउनलोड दर", "अपलोड दर", "CPU", "नमूने" }
   CASE s_cLanguage == "ru"
      s_aTextValues := { "Монитор LetoDBf", "Отключено", ;
         "Нет соединения с", "Подключено к", "Подключения", "Приём", "Отправка", ;
         "Активные подключения", "Нет доступа к статистике управления", ;
         "Запущен", "работает", "дн.", "Выход", ;
         "Открыть/закрыть монитор", "Монитор LetoDBf", "не работает", ;
         "Трафик LetoDBf", "Скорость загрузки", "Скорость отправки", "ЦП", "Замеры" }
   OTHERWISE
      s_aTextValues := { "Monitor LetoDBf", "Desconectado", ;
         "Sem conexão com", "Conectado a", "Conexões", "Entrada", "Saída", ;
         "Conexões ativas", "Sem acesso às estatísticas", "Início", ;
         "ativo há", "d", "Sair", "Abrir/Fechar monitor", ;
         "Monitor LetoDBf", "fora de serviço", "Tráfego LetoDBf", ;
         "Taxa de download", "Taxa de upload", "CPU", "Amostras" }
   ENDCASE
RETURN Nil

STATIC FUNCTION MonitorText( cKey )
   LOCAL nPos := AScan( s_aTextKeys, {|cText| cText == cKey} )
RETURN IIF( nPos > 0 .AND. nPos <= LEN( s_aTextValues ), ;
   s_aTextValues[ nPos ], cKey )

STATIC FUNCTION ToggleWindow()
#ifdef __PLATFORM__WINDOWS
   LOCAL aPos, nLeft, nTop, nScreenWidth, nScreenHeight
#endif

   IF s_oWindow:lHide
      LogMonitor( "ToggleWindow: opening popup" )
#ifdef __PLATFORM__WINDOWS
      /* Anchor the graph window above the notification-area icon. */
      aPos := hwg_GetCursorPos()
      nScreenWidth := hwg_GetSystemMetrics( SM_CXSCREEN )
      nScreenHeight := hwg_GetSystemMetrics( SM_CYSCREEN )
      nLeft := MAX( 0, MIN( aPos[ 1 ] - s_oWindow:nWidth + 16, ;
         nScreenWidth - s_oWindow:nWidth ) )
      nTop := MAX( 0, MIN( aPos[ 2 ] - s_oWindow:nHeight - 8, ;
         nScreenHeight - s_oWindow:nHeight ) )
      s_oWindow:Move( nLeft, nTop, s_oWindow:nWidth, s_oWindow:nHeight )
      LogMonitor( "ToggleWindow: moved window" )
#endif
      s_oWindow:Show()
      LogMonitor( "ToggleWindow: showed parent window" )
#ifdef __PLATFORM__WINDOWS
      /* Re-show native child HWNDs after the hidden main window is shown.
       * Some Windows configurations leave them hidden after ShowWindow on
       * the parent, which produces an empty popup even though the tray icon
       * and window frame are visible. */
      AEval( s_oWindow:aControls, {|oControl| ShowMonitorControl( oControl )} )
#endif
      LogMonitor( "ToggleWindow: rebuilding graph" )
      UpdateGraphScale()
      s_oGraph:Rebuild( { ACLONE( s_aSentRate ), ACLONE( s_aReadRate ) }, 1 )
      LogMonitor( "ToggleWindow: refreshing child controls" )
      AEval( s_oWindow:aControls, {|oControl| oControl:Refresh()} )
      LogMonitor( "ToggleWindow: refreshing parent window" )
      s_oWindow:Refresh()
      LogMonitor( "ToggleWindow: opened" )
   ELSE
      LogMonitor( "ToggleWindow: hiding popup" )
      s_oWindow:Hide()
   ENDIF
RETURN Nil

STATIC FUNCTION UpdateUptime()
   LOCAL nElapsed := Max( 0, ( Date() - s_dStarted ) * 86400 + ;
      Seconds() - s_nStartedSeconds )
   LOCAL nDays := Int( nElapsed / 86400 )
   LOCAL nHours := Int( ( nElapsed % 86400 ) / 3600 )
   LOCAL nMinutes := Int( ( nElapsed % 3600 ) / 60 )
   LOCAL nSeconds := Int( nElapsed % 60 )
   LOCAL cElapsed := ""

   IF nDays > 0
      cElapsed := LTrim( Str( nDays ) ) + MonitorText( "day" ) + " "
   ENDIF
   cElapsed += StrZero( nHours, 2 ) + ":" + StrZero( nMinutes, 2 ) + ;
      ":" + StrZero( nSeconds, 2 )

   s_oStarted:SetText( MonitorText( "started" ) + ": " + ;
      StrZero( Day( s_dStarted ), 2 ) + "/" + ;
      StrZero( Month( s_dStarted ), 2 ) + "/" + ;
      StrZero( Year( s_dStarted ), 4 ) + " " + ;
      s_cStartedTime + "  •  " + MonitorText( "activeFor" ) + " " + cElapsed )
RETURN Nil

STATIC FUNCTION FormatTrafficRate( nKiBRate )
   LOCAL nBytes := nKiBRate * 1024
   LOCAL nDecimals := IIF( nBytes < 10, 1, 0 )

   IF nBytes < 1024
      RETURN LTRIM( STR( nBytes, 8, nDecimals ) ) + " B/s"
   ELSEIF nKiBRate < 1024
      RETURN LTRIM( STR( nKiBRate, 8, 1 ) ) + " KiB/s"
   ENDIF
RETURN LTRIM( STR( nKiBRate / 1024, 8, 1 ) ) + " MiB/s"

STATIC FUNCTION UpdateGraphScale()
   LOCAL nMax := 0, nRaw, nBase := 1, nFactor, nScale, nStep, i

   FOR i := 1 TO LEN( s_aReadRate )
      nMax := MAX( nMax, MAX( s_aReadRate[ i ], s_aSentRate[ i ] ) )
   NEXT
   /* Choose a readable 1/2/5 scale like the KDE widget. Rates are stored
    * in KiB/s; the labels automatically switch between B, KiB and MiB. */
   nRaw := MAX( nMax * 1.12, 1 / 1024 )
   DO WHILE nBase < nRaw / 10
      nBase *= 10
   ENDDO
   nFactor := nRaw / nBase
   nScale := IIF( nFactor <= 1, 1, IIF( nFactor <= 2, 2, ;
      IIF( nFactor <= 5, 5, 10 ) ) ) * nBase
   s_oGraph:ymaxSet := nScale
   nStep := nScale / 4
   s_oGraph:aSignY := { { 0, FormatTrafficRate( 0 ) }, ;
      { nStep, FormatTrafficRate( nStep ) }, ;
      { nStep * 2, FormatTrafficRate( nStep * 2 ) }, ;
      { nStep * 3, FormatTrafficRate( nStep * 3 ) }, ;
      { nScale, FormatTrafficRate( nScale ) } }
RETURN Nil

STATIC FUNCTION UpdateTrafficSummary( nReadRate, nSentRate, cCpu, cConnections )
   IF cCpu != "--" .AND. VAL( cCpu ) == 0
      /* The server reports whole CPU percentages and truncates fractions;
       * zero therefore means less than 1%, not necessarily no CPU use. */
      cCpu := "<1"
   ENDIF
   s_oDownload:SetText( "▌ " + MonitorText( "downloadRate" ) )
   s_oDownloadValue:SetText( FormatTrafficRate( nSentRate ) )
   s_oUpload:SetText( "▌ " + MonitorText( "uploadRate" ) )
   s_oUploadValue:SetText( FormatTrafficRate( nReadRate ) )
   s_oDetails:SetText( MonitorText( "connections" ) + " " + cConnections + ;
      "   " + MonitorText( "cpu" ) + ": " + cCpu + "%   " + ;
      MonitorText( "samples" ) + ": " + LTRIM( STR( s_nSampleCount, 8, 0 ) ) )
RETURN Nil

STATIC FUNCTION ExitMonitor()
#ifdef __PLATFORM__WINDOWS
   /* Let SC_CLOSE pass through HMonitorWindow so HwGUI removes the tray icon
    * and destroys the main window instead of treating Exit as a hide action. */
   s_oWindow:lTray := .F.
#endif
   hwg_EndWindow()
RETURN Nil

#ifdef __PLATFORM__WINDOWS
STATIC FUNCTION ShowMonitorControl( oControl )
   LogMonitor( "Showing child control " + oControl:ClassName() )
   oControl:Show()
RETURN Nil
#endif

STATIC FUNCTION MonitorErrorBlock( oError )
   LOCAL i, cProcedure, cDescription := "", cOperation := ""

   IF ValType( oError:description ) == "C"
      cDescription := oError:description
   ENDIF
   IF ValType( oError:operation ) == "C"
      cOperation := oError:operation
   ENDIF

   LogMonitor( "ERROR " + cDescription + ;
      " | operation=" + cOperation + ;
      " | code=" + LTrim( Str( oError:genCode ) ) + "/" + ;
      LTrim( Str( oError:subCode ) ) )
   FOR i := 1 TO 30
      cProcedure := ProcName( i )
      IF Empty( cProcedure )
         EXIT
      ENDIF
      LogMonitor( "STACK " + LTrim( Str( i ) ) + ": " + cProcedure + ;
         "(" + LTrim( Str( ProcLine( i ) ) ) + ")" )
   NEXT

   IF HB_ISBLOCK( s_bPreviousErrorBlock )
      RETURN Eval( s_bPreviousErrorBlock, oError )
   ENDIF
RETURN Break( oError )

STATIC FUNCTION LogMonitor( cText )
   s_cDebugLog += DToC( Date() ) + " " + Time() + " " + cText + hb_eol()
   hb_MemoWrit( hb_DirBase() + "Error.log", s_cDebugLog )
RETURN Nil

#ifdef __PLATFORM__WINDOWS
STATIC FUNCTION UpdateTrayGraph()
   LOCAL hNewIcon := leto_monitor_graphicon( s_aSentRate, s_aReadRate, ;
      ! s_lConnected )

   IF ! Empty( hNewIcon )
      hwg_ShellModifyIcon( s_oWindow:handle, hNewIcon, ;
         MonitorText( "trayTooltip" ) + " - " + ;
         IIF( s_lConnected, s_cAddress, MonitorText( "offline" ) ) )
      IF ! Empty( s_hTrayGraphIcon )
         leto_monitor_destroyicon( s_hTrayGraphIcon )
      ENDIF
      s_hTrayGraphIcon := hNewIcon
   ENDIF
RETURN Nil
#endif

STATIC FUNCTION SampleServer()
   LOCAL aInfo
   LOCAL nNow := hb_MilliSeconds()
   LOCAL nRead, nSent, nElapsed
   LOCAL nReadRate := 0
   LOCAL nSentRate := 0

   IF ! s_lConnected
      IF leto_Connect( s_cAddress, s_cUser, s_cPassword, 3000, , .T. ) == -1
         s_oStatus:SetText( MonitorText( "noConnection" ) + " " + s_cAddress )
         UpdateTrafficSummary( 0, 0, "--", "--" )
#ifdef __PLATFORM__WINDOWS
         UpdateTrayGraph()
#endif
         RETURN .F.
      ENDIF
      s_lConnected := .T.
      s_nLastSample := 0
      s_oStatus:SetText( MonitorText( "connected" ) + " " + s_cAddress )
   ENDIF

   aInfo := leto_MgGetInfo()
   IF VALTYPE( aInfo ) != "A" .OR. LEN( aInfo ) < 18
      leto_Disconnect( s_cAddress )
      s_lConnected := .F.
      s_nOldRead := s_nOldSent := s_nLastSample := 0
      s_aReadRate := {}
      s_aSentRate := {}
      UpdateTrafficSummary( 0, 0, "--", "--" )
      s_oStatus:SetText( MonitorText( "statsError" ) )
#ifdef __PLATFORM__WINDOWS
      UpdateTrayGraph()
#endif
      RETURN .F.
   ENDIF

   nRead := VAL( aInfo[ 8 ] )
   nSent := VAL( aInfo[ 7 ] )

   IF s_nLastSample > 0 .AND. nNow > s_nLastSample
      nElapsed := ( nNow - s_nLastSample ) / 1000
      nReadRate := MAX( 0, nRead - s_nOldRead ) / nElapsed / 1024
      nSentRate := MAX( 0, nSent - s_nOldSent ) / nElapsed / 1024
   ENDIF
   s_nOldRead := nRead
   s_nOldSent := nSent
   s_nLastSample := nNow

   s_nSampleCount++
   UpdateTrafficSummary( nReadRate, nSentRate, LTRIM( aInfo[ 18 ] ), ;
      LTRIM( aInfo[ 1 ] ) )
   AADD( s_aReadRate, nReadRate )
   AADD( s_aSentRate, nSentRate )
   IF LEN( s_aReadRate ) > 60
      ADEL( s_aReadRate, 1 )
      ASIZE( s_aReadRate, LEN( s_aReadRate ) - 1 )
      ADEL( s_aSentRate, 1 )
      ASIZE( s_aSentRate, LEN( s_aSentRate ) - 1 )
   ENDIF
   UpdateGraphScale()
   s_oGraph:Rebuild( { ACLONE( s_aSentRate ), ACLONE( s_aReadRate ) }, 1 )
#ifdef __PLATFORM__WINDOWS
   UpdateTrayGraph()
#endif
RETURN .T.
