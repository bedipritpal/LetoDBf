#!/bin/sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_dir=$(CDPATH= cd -- "$script_dir/../.." && pwd)
ca_file=${1:-}

if [ -z "$ca_file" ] || [ ! -r "$ca_file" ]; then
   echo "Uso: $0 /caminho/para/ca.pem" >&2
   exit 2
fi
if ! command -v hbmk2 >/dev/null 2>&1 || ! command -v kpackagetool6 >/dev/null 2>&1 || ! command -v kwriteconfig6 >/dev/null 2>&1 || ! command -v openssl >/dev/null 2>&1; then
   echo "Requisitos: hbmk2, kpackagetool6, kwriteconfig6 e openssl." >&2
   exit 2
fi
if ! openssl x509 -in "$ca_file" -noout -text 2>/dev/null | grep -q "CA:TRUE"; then
   echo "O arquivo informado não contém um certificado CA PEM válido." >&2
   exit 2
fi

cd "$repo_dir"
hbmk2 rddleto.hbp
hbmk2 "$script_dir/query.hbp"
"$script_dir/plasmoid/build-native.sh"

install -d "$HOME/.local/bin"
install -m 755 "$repo_dir/bin/leto_monitor_query" "$HOME/.local/bin/leto_monitor_query"

if kpackagetool6 --type Plasma/Applet --show org.letodb.monitor >/dev/null 2>&1; then
   kpackagetool6 --type Plasma/Applet --upgrade "$script_dir/plasmoid"
else
   kpackagetool6 --type Plasma/Applet --install "$script_dir/plasmoid"
fi

config_file=${XDG_CONFIG_HOME:-$HOME/.config}/plasma-org.kde.plasma.desktop-appletsrc
if [ -r "$config_file" ]; then
   awk '
      /^\[Containments\]\[[0-9]+\]\[Applets\]\[[0-9]+\]$/ { section = $0 }
      /^plugin=org\.letodb\.monitor$/ { print section }
   ' "$config_file" | while IFS= read -r section; do
      containment=$(printf "%s\n" "$section" | sed -n 's/^\[Containments\]\[\([0-9][0-9]*\)\].*/\1/p')
      applet=$(printf "%s\n" "$section" | sed -n 's/^.*\[Applets\]\[\([0-9][0-9]*\)\]$/\1/p')
      if [ -n "$containment" ] && [ -n "$applet" ]; then
         kwriteconfig6 --file "$config_file" \
            --group Containments --group "$containment" \
            --group Applets --group "$applet" \
            --group Configuration --group General \
            --key tlsCa "$ca_file"
      fi
   done
fi

echo "Helper TLS instalado em $HOME/.local/bin/leto_monitor_query"
echo "CA TLS configurada para os plasmoids LetoDBf encontrados."
echo "Recarregue o plasmoid ou reinicie a sessão Plasma para carregar o QML atualizado."
