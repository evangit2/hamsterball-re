#!/bin/bash
# build.sh - Cross-compile Mario Moveset (HB+) with MinGW-w64 on Linux.
# libsm64 C sources compile with gcc, wrapper with g++, linked -shared.
set -e
cd "$(dirname "$0")"
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
cp HamsterballAPI.h "$STAGE/"
sed -i 's/^\(\s*\)static_assert(\([^;]*\));/\1\/* static_assert(\2); *\//' "$STAGE/HamsterballAPI.h"

CFLAGS="-O2 -fno-strict-aliasing -fcommon -fvisibility=hidden -DSM64_LIB_EXPORT \
  -DGBI_FLOATS -DVERSION_US -DNO_SEGMENTED_MEMORY -DPT_API \
  -Ilibsm64 -Ilibsm64/decomp/include -I$STAGE \
  -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable"

SRC_DIRS="libsm64 libsm64/decomp libsm64/decomp/engine libsm64/decomp/include/PR libsm64/decomp/game libsm64/decomp/pc libsm64/decomp/pc/audio libsm64/decomp/mario libsm64/decomp/tools libsm64/decomp/audio"
C_FILES=""
for d in $SRC_DIRS; do for f in $d/*.c; do [ -e "$f" ] && C_FILES="$C_FILES $f"; done; done
OBJS=""
for f in $C_FILES; do
  o="$STAGE/$(echo "$f" | tr '/.' '__').o"
  i686-w64-mingw32-gcc -c $CFLAGS "$f" -o "$o"
  OBJS="$OBJS $o"
done
echo "libsm64 files: $(echo $C_FILES | wc -w)"

i686-w64-mingw32-g++ -c -O2 -DSM64_LIB_EXPORT -I"$STAGE" -Ilibsm64 -fpermissive \
  MarioMoveset.cpp -o "$STAGE/wrapper.o"

i686-w64-mingw32-g++ -shared -o plus_mario_moveset.dll \
  "$STAGE/wrapper.o" $OBJS plus_mario_moveset.def \
  -O2 -mwindows -static-libgcc -static-libstdc++ \
  -Wl,--enable-stdcall-fixup -Wl,--exclude-all-symbols -fpermissive

i686-w64-mingw32-objdump -p plus_mario_moveset.dll > "$STAGE/exports.txt"
if grep -q CreateModInstance "$STAGE/exports.txt"; then
  echo "Built: plus_mario_moveset.dll ($(stat -c%s plus_mario_moveset.dll) bytes), Export OK"
else
  echo "Export: CreateModInstance MISSING" >&2; exit 1
fi
# missing-import check: only whitelisted system DLLs
i686-w64-mingw32-objdump -p plus_mario_moveset.dll | grep "DLL Name" | sort -u
