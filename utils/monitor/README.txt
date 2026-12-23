README / README
===============

Este arquivo contém as instruções de instalação e uso em português e inglês.
This file contains installation and usage instructions in Portuguese and English.

ÍNDICE / CONTENTS
-----------------
Português
  1. Monitor nativo HwGUI para GTK4 e Windows
  2. Monitor LetoDBf para KDE Plasma 6
  3. Requisitos do Plasmoid
  4. Compilar e instalar o auxiliar
  5. Instalar o Plasmoid
  6. Adicionar ao painel
  7. Configurar
  8. Monitor para GNOME Shell: requisitos, instalação e uso

English
  1. Native HwGUI monitor for GTK4 and Windows
  2. LetoDBf Monitor for KDE Plasma 6
  3. Plasmoid requirements
  4. Build and install the helper
  5. Install the Plasmoid
  6. Add it to the panel
  7. Configuration
  8. GNOME Shell monitor: requirements, installation and use


MONITOR NATIVO HWGUI PARA GTK4 E WINDOWS
========================================

O monitor nativo é um aplicativo HwGUI. No Linux, ele usa o backend GTK4; no
Windows, usa o backend WinAPI. Ele consulta os contadores agregados do protocolo
LetoDBf, não o tráfego total das placas de rede.
Os textos acompanham o idioma do sistema quando há tradução disponível:
português, inglês, chinês simplificado, francês, espanhol, italiano, hindi e
russo. Português é usado como alternativa.

REQUISITOS
----------
- Harbour e cliente LetoDBf compilados.
- HwGUI compilada para GTK4 no Linux ou para WinAPI no Windows.
- No Ubuntu/GNOME, suporte a itens StatusNotifier/AppIndicator para mostrar o
  ícone na bandeja. Se o ambiente não mostrar ícones de bandeja, use a extensão
  GNOME descrita adiante para ter o gráfico compacto no painel.
- Acesso de gerenciamento permitido pelo servidor LetoDBf.

COMPILAR NO UBUNTU COM GTK4
--------------------------
Se a HwGUI GTK4 ainda não estiver compilada, compile-a primeiro:

    cd ~/dev/hwgui
    hbmk2 hwguiGTK4.hbp

Defina `HWGUI_DIR` com o caminho da HwGUI e compile o monitor:

    export HWGUI_DIR=~/dev/hwgui
    cd ~/dev/LetoDBf/utils/monitor
    hbmk2 monitor.hbp

O executável será criado em `~/dev/LetoDBf/bin/leto_monitor`.

COMPILAR NO WINDOWS
-------------------
Defina `HWGUI_DIR` para a pasta da HwGUI com backend WinAPI e compile no
diretório `utils/monitor`:

    hbmk2 monitor.hbp

O executável será criado em `bin\\leto_monitor.exe`.

EXECUTAR E USAR
---------------
No Ubuntu, a partir de `utils/monitor`, execute:

    ../../bin/leto_monitor [servidor:porta] [intervalo] [usuário] [senha]
    ../../bin/leto_monitor 192.168.1.20:2812 10

Sem argumentos, o monitor tenta `127.0.0.1:2812` e consulta a cada 10 segundos.
O intervalo mínimo é 5 segundos. Informe o endereço do servidor LetoDBf quando
ele estiver em outra máquina. O usuário e a senha são opcionais e dependem da
configuração de acesso de gerenciamento do servidor.

O aplicativo inicia minimizado na bandeja. Clique no ícone para abrir ou
ocultar a janela; fechar a janela mantém o monitor ativo, e o botão “Sair”
encerra o aplicativo. Quando a conexão falhar, a janela informa o endereço sem
conexão e o gráfico não recebe amostras até o servidor voltar.

No GNOME, o ícone nativo da HwGUI depende de uma extensão compatível com
StatusNotifier/AppIndicator. Para ver o gráfico compacto diretamente no painel
GNOME, use a extensão LetoDBf descrita na seção correspondente.

No Windows, o monitor também inicia na área de notificação; clique no ícone
para abrir o painel do gráfico. Fechar a janela a oculta, e “Sair” encerra o
monitor.


MONITOR LETODBF PARA KDE PLASMA 6
=================================

O Plasmoid mostra o tráfego de entrada e saída do servidor LetoDBf no painel
KDE. Ao expandir o widget, exibe o gráfico, as taxas atuais, conexões e CPU.

Quando o servidor não responde, o gráfico compacto muda para um indicador
vermelho “OFF”; o tooltip e o painel expandido informam a falha. Ao reconectar,
o gráfico volta a ser exibido. Os textos seguem o idioma do sistema quando
traduzidos: português, inglês, chinês simplificado, francês, espanhol, italiano,
hindi e russo. Português é usado como alternativa.

O monitor consulta os contadores de gerenciamento do LetoDBf. O intervalo
padrão é 10 segundos e o mínimo permitido é 5 segundos. A consulta não enumera
tabelas e não grava dados no servidor.

REQUISITOS
----------
- KDE Plasma 6.
- Harbour e o cliente LetoDBf compilados.
- Acesso de gerenciamento permitido pelo servidor LetoDBf.

COMPILAR E INSTALAR O AUXILIAR
------------------------------
No terminal:

    cd ~/dev/LetoDBf/utils/monitor
    hbmk2 query.hbp
    install -Dm755 ../../bin/leto_monitor_query ~/.local/bin/leto_monitor_query

INSTALAR O PLASMOID
-------------------
Na primeira instalação:

    cd ~/dev/LetoDBf
    kpackagetool6 --type Plasma/Applet --install utils/monitor/plasmoid

Para atualizar uma instalação existente:

    kpackagetool6 --type Plasma/Applet --upgrade utils/monitor/plasmoid

ADICIONAR AO PAINEL
-------------------
1. Clique com o botão direito no painel e entre no modo de edição.
2. Escolha “Adicionar widgets”.
3. Procure “Monitor LetoDBf” e adicione-o ao painel.

CONFIGURAR
----------
Nas configurações do widget, informe:
- Servidor: endereço e porta, por exemplo 127.0.0.1:2812.
- Intervalo: padrão 10 segundos; mínimo 5.
- Caminho do auxiliar: caminho completo, por exemplo
  /home/usuario/.local/bin/leto_monitor_query.

O auxiliar lê [LETO], USUARIO e SENHA de ~/.config/sciweb/sciweb.ini.
SCIWEB_INI pode indicar outro caminho. Sem credenciais completas, conecta
sem senha. Proteja o arquivo com chmod 600. O widget não passa a senha na
linha de comando.

O widget compacto mostra o mini gráfico de tráfego quando conectado e o
indicador “OFF” quando o servidor está indisponível. Clique para abrir o gráfico
completo. A data e o tempo desde o início do monitor aparecem no popup e no
tooltip.

MONITOR PARA GNOME SHELL
=======================

A extensão GNOME Shell exibe o mini gráfico diretamente no painel superior e
abre um popup com o histórico, taxas atuais, conexões, CPU e tempo de execução.
Quando o servidor está indisponível, o gráfico compacto mostra “OFF”. Ela usa o
mesmo auxiliar `leto_monitor_query` do Plasmoid e consulta os mesmos contadores.

Requisitos: GNOME Shell 45 a 51, Harbour e cliente LetoDBf compilados. Primeiro
compile e instale o auxiliar seguindo “Compilar e instalar o auxiliar” acima.
Depois, a partir da raiz do repositório, instale e habilite a extensão:

    cd ~/dev/LetoDBf
    sh utils/monitor/install-gnome-extension.sh

Se a extensão não aparecer, encerre a sessão GNOME e entre novamente. No Wayland,
isso é necessário para carregar uma extensão recém-instalada. No X11, Alt+F2, r,
Enter recarrega o Shell. Para desativar:

    gnome-extensions disable letodb-monitor@letodb.org

Clique no gráfico no painel para abrir o popup. Nele é possível ajustar servidor,
intervalo (mínimo de 5 segundos) e caminho do auxiliar; clique em “Aplicar”. Se o
auxiliar não estiver em `PATH`, informe, por exemplo,
`/home/usuario/.local/bin/leto_monitor_query`.


NATIVE HWGUI MONITOR FOR GTK4 AND WINDOWS
=========================================

The native monitor is a HwGUI application. On Linux it uses the GTK4 backend;
on Windows it uses the WinAPI backend. It reads aggregate LetoDBf protocol
counters, not total network-interface traffic.
Labels follow the system locale when a translation is available: Portuguese,
English, Simplified Chinese, French, Spanish, Italian, Hindi, and Russian.
Portuguese is the fallback.

REQUIREMENTS
------------
- Harbour and the compiled LetoDBf client library.
- HwGUI built with GTK4 on Linux or WinAPI on Windows.
- On Ubuntu/GNOME, StatusNotifier/AppIndicator support is required to show the
  tray icon. If the desktop does not show tray icons, use the GNOME extension
  described below to get the compact panel graph.
- Management access enabled for the client on the LetoDBf server.

BUILD ON UBUNTU WITH GTK4
------------------------
If the GTK4 HwGUI library is not built yet, build it first:

    cd ~/dev/hwgui
    hbmk2 hwguiGTK4.hbp

Set `HWGUI_DIR` to the HwGUI checkout and build the monitor:

    export HWGUI_DIR=~/dev/hwgui
    cd ~/dev/LetoDBf/utils/monitor
    hbmk2 monitor.hbp

The executable is created at `~/dev/LetoDBf/bin/leto_monitor`.

BUILD ON WINDOWS
---------------
Set `HWGUI_DIR` to the HwGUI folder with the WinAPI backend and build from
`utils/monitor`:

    hbmk2 monitor.hbp

The executable is created at `bin\\leto_monitor.exe`.

RUN AND USE
-----------
On Ubuntu, from `utils/monitor`, run:

    ../../bin/leto_monitor [server:port] [interval] [username] [password]
    ../../bin/leto_monitor 192.168.1.20:2812 10

Without arguments, the monitor connects to `127.0.0.1:2812` and polls every 10
seconds. The minimum interval is 5 seconds. Specify the server address when it
runs on another machine. Username and password are optional and depend on the
server's management-access configuration.

The application starts minimized in the system tray. Click its icon to show or
hide the window. Closing the window keeps the monitor running; the “Exit” button
terminates it. If the connection fails, the window reports the unreachable
address and the graph stops receiving samples until the server reconnects.

On GNOME, the native HwGUI tray icon requires a StatusNotifier/AppIndicator
extension. To show a compact graph directly in the GNOME panel, use the LetoDBf
GNOME extension described in its section below.

On Windows, the monitor also starts in the notification area. Click its icon to
open the graph panel. Closing the window hides it; “Exit” shuts down the
monitor.


LETODOBF MONITOR FOR KDE PLASMA 6
=================================

The Plasmoid displays incoming and outgoing traffic from a LetoDBf server in
the KDE panel. Expanding the widget shows the traffic graph, current rates,
connection count, and CPU usage.

When the server does not respond, the compact graph changes to a red “OFF”
indicator. The tooltip and expanded view also report the failure. The graph
returns when the server reconnects. The interface follows the system locale
when a translation is available: Portuguese, English, Simplified Chinese,
French, Spanish, Italian, Hindi, and Russian. Portuguese is the fallback.

The monitor reads the management counters already exposed by LetoDBf. The
default polling interval is 10 seconds; the minimum is 5 seconds. It does not
enumerate tables or write data to the server.

REQUIREMENTS
------------
- KDE Plasma 6.
- Harbour and the LetoDBf client library.
- Management access enabled for the client on the LetoDBf server.

BUILD AND INSTALL THE HELPER
----------------------------
Run these commands in a terminal:

    cd ~/dev/LetoDBf/utils/monitor
    hbmk2 query.hbp
    install -Dm755 ../../bin/leto_monitor_query ~/.local/bin/leto_monitor_query

INSTALL THE PLASMOID
--------------------
For a first-time installation:

    cd ~/dev/LetoDBf
    kpackagetool6 --type Plasma/Applet --install utils/monitor/plasmoid

To update an existing installation:

    kpackagetool6 --type Plasma/Applet --upgrade utils/monitor/plasmoid

ADD IT TO THE PANEL
-------------------
1. Right-click the panel and enter Edit Mode.
2. Choose “Add Widgets”.
3. Find “LetoDBf Monitor” and add it to the panel.

CONFIGURATION
-------------
In the widget settings, enter:
- Server: address and port, for example 127.0.0.1:2812.
- Polling interval: 10 seconds by default; minimum 5 seconds.
- Helper path: full path, for example
  /home/username/.local/bin/leto_monitor_query.

The compact widget shows a traffic graph while connected and an “OFF”
indicator when the server is unavailable. Click it to open the full graph. The
monitor start date and elapsed time are shown in the popup and tooltip.

GNOME SHELL MONITOR
===================

The GNOME Shell extension displays a compact graph in the top panel and opens a
popup with traffic history, current rates, connections, CPU usage, and uptime.
When the server is unavailable, the compact graph displays “OFF”. It uses the
same `leto_monitor_query` helper as the Plasmoid and reads the same counters.

Requirements: GNOME Shell 45 through 51, Harbour, and the compiled LetoDBf
client library. First build and install the helper as described above. Then,
from the repository root, install and enable the extension:

    cd ~/dev/LetoDBf
    sh utils/monitor/install-gnome-extension.sh

If the extension does not appear, log out of GNOME and log in again. This is
required to load a newly installed extension under Wayland. Under X11, Alt+F2,
then r and Enter reloads the Shell. To disable it:

    gnome-extensions disable letodb-monitor@letodb.org

Click the panel graph to open its popup. There you can set the server, polling
interval (minimum five seconds), and helper path; click “Apply”. If the helper
is not in `PATH`, enter its absolute path, for example
`/home/username/.local/bin/leto_monitor_query`.
