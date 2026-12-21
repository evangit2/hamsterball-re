#!/bin/bash
# Build global_mod frame v1 (HB+ v3, MinGW 17-entry vtable, nocrt)
# Chapters are C (compiled as C); shell is C; nocrt stays C++.
# ./build.sh            public build: GM_LOG_VERBOSE=0 (default)
# ./build.sh --verbose  debug build: full firehose log (lfdebug.log too)
cd "$(dirname "$0")"
LOGDEF=""
if [ "$1" = "--verbose" ]; then LOGDEF="-DGM_LOG_VERBOSE=1"; echo "building VERBOSE"; fi
i686-w64-mingw32-gcc -c -o global_mod_shell.o global_mod_shell.c \
  -I. $LOGDEF -O2 -msse2 -mfpmath=sse \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -fno-math-errno -ffunction-sections -fdata-sections \
  -Wall -Wno-unused -Wno-format
RC=$?
if [ $RC -ne 0 ]; then echo "shell compile failed"; exit $RC; fi
i686-w64-mingw32-gcc -c -o gm_hbplus_compat.o gm_hbplus_compat.c \
  -I. -O2 -msse2 -mfpmath=sse \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -fno-math-errno -ffunction-sections -fdata-sections \
  -Wall -Wno-unused -Wno-format
RC=$?
if [ $RC -ne 0 ]; then echo "compat compile failed"; exit $RC; fi
i686-w64-mingw32-g++ -c -o nocrt.o nocrt.cpp \
  -I. -O2 -msse2 -mfpmath=sse -mwindows \
  -fno-exceptions -fno-rtti -fno-threadsafe-statics \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -nostdlib -nostartfiles \
  -fpermissive -fno-builtin \
  -ffunction-sections -fdata-sections
RC=$?
if [ $RC -ne 0 ]; then echo "nocrt compile failed"; exit $RC; fi
i686-w64-mingw32-g++ -shared -o global_mod.dll \
  global_mod_shell.o gm_hbplus_compat.o nocrt.o \
  -nostdlib -nostartfiles \
  -lkernel32 -luser32 \
  -Wl,-e,_DllMain@12 -Wl,--enable-stdcall-fixup \
  -Wl,--image-base,0x10000000 -Wl,--gc-sections
RC=$?
rm -f global_mod_shell.o gm_hbplus_compat.o nocrt.o
exit $RC
