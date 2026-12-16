#!/bin/sh
# Build the LetoDBf Windows kit (LetoDbf/client + LetoDbf/server layout) on Linux x86_64.
# Toolchain: xPack MinGW-w64 GCC 15.2.0-1 (i686 + x86_64, UCRT, win32 threads)
#   https://github.com/xpack-dev-tools/mingw-w64-gcc-xpack/releases/tag/v15.2.0-1
# Harbour:   harbour/core, kits so far built from commit c3ab0b9 (built natively first,
#            then cross-built for win32 and win64 with the hbmemio, hbct and hbmzip contribs)
# Client:    Vouch is built with an MSVCRT i686 MinGW, so the client lib is built with an
#            MSVCRT toolchain (e.g. Ubuntu gcc-mingw-w64-i686) against a Harbour built with
#            that same toolchain: HBMSV=<that harbour/core build>
# Usage:     TC=<xpack toolchain dir> HB=<harbour/core checkout> LETO=<this repo> ./build-kit.sh
#            Output goes to $OUT (default ./kit-out).
set -e
TC=${TC:-$HOME/tc/xpack-mingw-w64-gcc-15.2.0-1}
HB=${HB:-$HOME/src/hbcore}
LETO=${LETO:-$HOME/src/LetoDBf}
OUT=${OUT:-$PWD/kit-out}
export PATH=$TC/bin:$PATH

# 1) Harbour: native host tools, then win32 and win64 cross builds
( cd "$HB" && HB_BUILD_CONTRIBS=no make -j4 )
( cd "$HB" && env HB_PLATFORM=win HB_COMPILER=mingw HB_CCPREFIX=i686-w64-mingw32- \
    HB_HOST_BIN="$HB/bin/linux/gcc" HB_BUILD_CONTRIBS="hbmemio hbct hbmzip" \
    HB_WITH_ZLIB=local HB_WITH_CURSES=no HB_WITH_X11=no HB_WITH_SLANG=no make -j4 )
( cd "$HB" && env HB_PLATFORM=win HB_COMPILER=mingw64 HB_CPU=x86_64 HB_CCPREFIX=x86_64-w64-mingw32- \
    HB_HOST_BIN="$HB/bin/linux/gcc" HB_BUILD_CONTRIBS="hbmemio hbct hbmzip" \
    HB_WITH_ZLIB=local HB_WITH_CURSES=no HB_WITH_X11=no HB_WITH_SLANG=no make -j4 )

# 2) LetoDBf
cd "$LETO"
HBMK="$HB/bin/linux/gcc/hbmk2"
REV=$(git rev-parse --short HEAD)
KITDEF="-cflag=-DLETO_KIT=$REV"   # kit id shown in letodbf.log (server start + each client connect)
rm -rf "$OUT" && mkdir -p "$OUT/LetoDbf/client" "$OUT/LetoDbf/server"
srv() {  # ccprefix comp cpu hbp outname
   HB_CCPREFIX=$1 $HBMK -plat=win -comp=$2 -cpu=$3 -rebuild "$KITDEF" $4 -o"$OUT/LetoDbf/server/$5"
}
srv i686-w64-mingw32-   mingw   x86    letodb.hbp    letodb_32.exe
srv i686-w64-mingw32-   mingw   x86    letodbsvc.hbp letodb_svc_32.exe
srv x86_64-w64-mingw32- mingw64 x86_64 letodb.hbp    letodb_64.exe
srv x86_64-w64-mingw32- mingw64 x86_64 letodbsvc.hbp letodb_svc_64.exe
HBMSV=${HBMSV:-$HB}
( PATH=/usr/bin:$PATH HB_CCPREFIX=i686-w64-mingw32- "$HBMSV/bin/linux/gcc/hbmk2" \
    -plat=win -comp=mingw -cpu=x86 -rebuild "$KITDEF" rddleto.hbp -o"$OUT/LetoDbf/client/rddleto_32" )
cp "$OUT/LetoDbf/client/librddleto_32.a" "$OUT/LetoDbf/client/letodb_32.a"
cp include/*.ch include/*.h "$OUT/LetoDbf/client/"
cp bin/letodb.ini "$OUT/LetoDbf/server/letodb.ini.sample"

# 3) Package
( cd "$OUT/LetoDbf" && sha256sum client/*.a server/*.exe > SHA256SUMS )
( cd "$OUT" && rm -f letodbf-win32-gcc15-$REV.zip && zip -qr letodbf-win32-gcc15-$REV.zip LetoDbf )
echo "Kit: $OUT/letodbf-win32-gcc15-$REV.zip"
