#!/bin/sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
EXTENSION_ID=letodb-monitor@letodb.org
DESTINATION=${XDG_DATA_HOME:-"$HOME/.local/share"}/gnome-shell/extensions/$EXTENSION_ID

mkdir -p "$DESTINATION"
cp -R "$SCRIPT_DIR/gnome-extension/." "$DESTINATION/"
glib-compile-schemas "$DESTINATION/schemas"
gnome-extensions enable "$EXTENSION_ID"

printf '%s\n' "GNOME extension installed and enabled: $EXTENSION_ID"
printf '%s\n' "If it does not appear, log out of GNOME and log in again (required on Wayland)."
