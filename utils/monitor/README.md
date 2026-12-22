# Monitor LetoDBf

## Português (Brasil)

Aplicativo HwGUI para acompanhar um servidor LetoDBf. O gráfico mostra as taxas
de entrada e saída calculadas dos contadores acumulados que o servidor já
oferece pelo protocolo de gerenciamento.

O monitor consulta apenas essas estatísticas, por padrão a cada 10 segundos.
Não enumera conexões, tabelas ou arquivos, e não grava amostras no servidor.
As taxas representam os bytes contabilizados pelo LetoDBf, não os bytes de
todas as interfaces de rede da máquina.

### Compilação

Defina `HWGUI_DIR` para a instalação/checkout da HwGUI e compile:

```sh
hbmk2 monitor.hbp
```

No Linux, use uma HwGUI compilada com o backend GTK4. No Windows, o projeto
usa a HwGUI WinAPI.

### Execução

```sh
../../bin/leto_monitor [servidor:porta] [intervalo-em-segundos] [usuário] [senha]
../../bin/leto_monitor 192.168.1.20:2812 10 monitor senha
```

O intervalo mínimo aceito é 5 segundos. Ao clicar no ícone da bandeja, a
janela aparece junto ao ícone na bandeja ou é ocultada. No Windows, ela abre
em um painel compacto acima do ícone, preso ao canto da barra de tarefas.
Enquanto a janela fica oculta, o ícone do Windows mostra o gráfico compacto de
entrada e saída; um X vermelho indica que o servidor está indisponível. Fechar
a janela a mantém em execução na bandeja.

### Plasmoid KDE Plasma 6

`plasmoid/` contém o widget para o painel do KDE. Um gráfico pequeno de
download e upload permanece visível no painel e é atualizado em cada consulta;
clicar nele abre o gráfico ampliado. Ele consulta apenas os contadores
acumulados de gerenciamento e mantém até 60 amostras em memória. O intervalo
padrão é 10 segundos (mínimo de 5 segundos).

Compile o auxiliar Harbour e instale-o em um diretório do `PATH`:

```sh
hbmk2 query.hbp
install -Dm755 ../../bin/leto_monitor_query ~/.local/bin/leto_monitor_query
```

Instale o Plasmoid para o usuário:

```sh
kpackagetool6 --type Plasma/Applet --install plasmoid
```

Adicione “Monitor LetoDBf” ao painel. Nas configurações do widget, informe o
servidor, o intervalo e, se necessário, o caminho completo de
`leto_monitor_query`. O auxiliar lê `[LETO]`, `USUARIO` e `SENHA` de
`~/.config/sciweb/sciweb.ini` (ou do caminho definido em `SCIWEB_INI`).
Se o arquivo ou as credenciais estiverem ausentes, conecta sem senha.
Proteja o arquivo com `chmod 600`. O widget não envia a senha pela linha de comando.
O auxiliar aceita endereço e porta; a conexão segue a
mesma permissão de gerenciamento configurada no servidor. Para validar durante
o desenvolvimento, use `plasmoidviewer -a plasmoid`.

### Extensão GNOME Shell 45–51

`gnome-extension/` contém a extensão para o painel do GNOME. O mini gráfico de
tráfego fica visível no painel e o popup mostra o histórico, as taxas atuais,
conexões e CPU. Quando o servidor fica indisponível, o painel exibe “OFF”. A
extensão reutiliza `leto_monitor_query`, sem mudar o protocolo ou o servidor.
Depois de compilar e instalar o auxiliar acima, instale a extensão com:

```sh
sh install-gnome-extension.sh
```

O teste de compatibilidade foi feito no GNOME Shell 51 em modo headless, com
duas consultas simuladas e sem erros da extensão. Consulte
[README.txt](README.txt) para os detalhes de instalação e configuração.

## English

HwGUI application for monitoring a LetoDBf server. The graph displays incoming
and outgoing rates calculated from the cumulative counters already provided
by the server through its management protocol.

By default, the monitor queries only these statistics every 10 seconds. It
does not enumerate connections, tables, or files, and it does not write
samples to the server. The rates represent bytes counted by LetoDBf, not all
traffic on the machine's network interfaces.

### Build

Set `HWGUI_DIR` to the HwGUI installation or checkout, then build:

```sh
hbmk2 monitor.hbp
```

On Linux, use an HwGUI build with the GTK4 backend. On Windows, this project
uses the HwGUI WinAPI backend.

### Run

```sh
../../bin/leto_monitor [server:port] [interval-in-seconds] [username] [password]
../../bin/leto_monitor 192.168.1.20:2812 10 monitor password
```

The minimum interval is 5 seconds. Clicking the tray icon shows or hides the
window. On Windows, the window opens in a compact panel above the tray icon,
anchored to the corner of the taskbar. While the window is hidden, the Windows
tray icon displays a compact incoming/outgoing graph; a red X indicates that
the server is unavailable. Closing the window keeps the monitor running in
the tray.

### KDE Plasma 6 Plasmoid

`plasmoid/` contains the widget for the KDE panel. A small download and upload
graph remains visible in the panel and updates with each query; clicking it
opens the enlarged graph. It queries only the cumulative management counters
and keeps up to 60 samples in memory. The default interval is 10 seconds
(minimum 5 seconds).

Build the Harbour helper and install it in a directory on `PATH`:

```sh
hbmk2 query.hbp
install -Dm755 ../../bin/leto_monitor_query ~/.local/bin/leto_monitor_query
```

Install the Plasmoid for the current user:

```sh
kpackagetool6 --type Plasma/Applet --install plasmoid
```

Add “LetoDBf Monitor” to the panel. In the widget settings, enter the server,
the interval, and, if needed, the full path to `leto_monitor_query`. The helper
accepts the address and port; the connection uses the same management
permission configured on the server. To validate the widget during
development, run `plasmoidviewer -a plasmoid`.

### GNOME Shell 45–51 Extension

`gnome-extension/` contains the extension for the GNOME panel. The mini traffic
graph remains visible in the panel, and the popup shows history, current
rates, connections, and CPU usage. When the server is unavailable, the panel
shows “OFF”. The extension reuses `leto_monitor_query` without changing the
protocol or the server. After building and installing the helper above,
install the extension with:

```sh
sh install-gnome-extension.sh
```

Compatibility was checked with GNOME Shell 51 in headless mode, using two
simulated queries and confirming that the extension produced no errors. See
[README.txt](README.txt) for installation and configuration details.
