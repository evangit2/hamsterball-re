#!/bin/bash
# Build spin_wheel (in-depth ref sample: real mesh + spin ticks).
# Output: spin_wheel.dll -- drop it in your level folder.
cd "$(dirname "$0")"
i686-w64-mingw32-gcc -c -o spin_wheel.o spin_wheel.c \
  -I. -O2 -msse2 -mfpmath=sse \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -fno-math-errno -ffunction-sections -fdata-sections \
  -Wall -Wno-unused -Wno-format
RC=$?
if [ $RC -ne 0 ]; then echo "compile failed"; exit $RC; fi
i686-w64-mingw32-g++ -c -o nocrt.o nocrt.cpp \
  -I. -O2 -msse2 -mfpmath=sse -mwindows \
  -fno-exceptions -fno-rtti -fno-threadsafe-statics \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -nostdlib -nostartfiles \
  -fpermissive -fno-builtin \
  -ffunction-sections -fdata-sections
RC=$?
if [ $RC -ne 0 ]; then echo "nocrt compile failed"; exit $RC; fi
i686-w64-mingw32-g++ -shared -o spin_wheel.dll \
  spin_wheel.o nocrt.o \
  -nostdlib -nostartfiles \
  -lkernel32 -luser32 \
  -Wl,-e,_DllMain@12 -Wl,--enable-stdcall-fixup \
  -Wl,--image-base,0x10000000 -Wl,--gc-sections
RC=$?
rm -f spin_wheel.o nocrt.o
exit $RC
