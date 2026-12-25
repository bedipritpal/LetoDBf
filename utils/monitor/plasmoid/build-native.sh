#!/bin/sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
MODULE_DIR="$SCRIPT_DIR/contents/native/org/letodb/monitor"
SOURCE="$MODULE_DIR/ProcessReader.cpp"
BUILD_DIR=$(mktemp -d)
trap 'rm -rf "$BUILD_DIR"' EXIT HUP INT TERM

command -v pkg-config >/dev/null 2>&1 || {
   echo "pkg-config is required to build the Plasma process reader." >&2
   exit 1
}

MOC=$(command -v moc6 || true)
if [ -z "$MOC" ] && command -v qtpaths6 >/dev/null 2>&1; then
   MOC="$(qtpaths6 --query QT_HOST_LIBEXECS)/moc"
fi
if [ -z "$MOC" ] || [ ! -x "$MOC" ]; then
   echo "Qt 6 moc is required to build the Plasma process reader." >&2
   exit 1
fi

"$MOC" "$SOURCE" -o "$BUILD_DIR/ProcessReader.moc"
g++ -std=c++17 -fPIC -shared -I"$BUILD_DIR" "$SOURCE" \
   $(pkg-config --cflags --libs Qt6Core Qt6Qml) \
   -o "$MODULE_DIR/libLetoMonitorPlugin.so"
