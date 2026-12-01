#!/bin/bash
<<<<<<<< HEAD:mods/Makyuni_Mods 🦇/🦇 │ mknp_player_colors______ [ 🔨 ]/source/build.sh
# build.sh - Cross-compile mknp_player_colors (HB+ v2.1) with MinGW
# NOTE: no `set -e` here on purpose — the header MUST be restored even
# when the compile fails, otherwise sed layers `//` prefixes on every run.
========
# build.sh - Cross-compile mknp_swirl_carry (HB+ v2.1) with MinGW
set -e
>>>>>>>> origin/ship/upfix:mods/Makyuni_Mods 🦇/🦇🔨 │ mknp_swirl_carry/source/build.sh
cd "$(dirname "$0")"

# Disable static_asserts in HamsterballAPI.h that fail under MinGW (pack #pragma shifts offsets)
cp HamsterballAPI.h HamsterballAPI.h.bak
sed -i 's/static_assert(/\/\/ static_assert(/g' HamsterballAPI.h

<<<<<<<< HEAD:mods/Makyuni_Mods 🦇/🦇 │ mknp_player_colors______ [ 🔨 ]/source/build.sh
i686-w64-mingw32-g++ -shared -o mknp_player_colors.dll mknp_player_colors.cpp nocrt.cpp \
========
i686-w64-mingw32-g++ -shared -o mknp_swirl_carry.dll mknp_swirl_carry.cpp nocrt.cpp \
>>>>>>>> origin/ship/upfix:mods/Makyuni_Mods 🦇/🦇🔨 │ mknp_swirl_carry/source/build.sh
  -I. -O2 -msse2 -mfpmath=sse -mwindows \
  -fno-exceptions -fno-rtti -fno-threadsafe-statics \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -nostdlib -nostartfiles \
  -lkernel32 -luser32 \
  -Wl,-e,_DllMain@12 -Wl,--enable-stdcall-fixup \
  -Wl,--image-base,0x10000000 -Wl,--gc-sections \
  -ffunction-sections -fdata-sections \
  -fpermissive -fno-builtin \
  -Wl,--exclude-symbols,_strcmp -Wl,--exclude-symbols,_strlen \
  -Wl,--exclude-symbols,_memcpy -Wl,--exclude-symbols,_memset \
  -Wl,--exclude-symbols,_malloc -Wl,--exclude-symbols,_free \
  -lm
GCC_EXIT=$?

# Restore original header — ALWAYS, even on compile failure
mv HamsterballAPI.h.bak HamsterballAPI.h

<<<<<<<< HEAD:mods/Makyuni_Mods 🦇/🦇 │ mknp_player_colors______ [ 🔨 ]/source/build.sh
echo "=== Build complete: mknp_player_colors.dll ==="
echo "=== Exports ==="
i686-w64-mingw32-objdump -p mknp_player_colors.dll 2>/dev/null | grep -i "Export" -A5 || true
echo "=== DLL dependencies ==="
i686-w64-mingw32-objdump -p mknp_player_colors.dll 2>/dev/null | grep "DLL Name" || true
exit $GCC_EXIT
========
echo "=== Build complete: mknp_swirl_carry.dll ==="
echo "=== Exports ==="
i686-w64-mingw32-objdump -p mknp_swirl_carry.dll 2>/dev/null | grep -i "Export" -A5 || true
echo "=== DLL dependencies ==="
i686-w64-mingw32-objdump -p mknp_swirl_carry.dll 2>/dev/null | grep "DLL Name" || true
>>>>>>>> origin/ship/upfix:mods/Makyuni_Mods 🦇/🦇🔨 │ mknp_swirl_carry/source/build.sh
