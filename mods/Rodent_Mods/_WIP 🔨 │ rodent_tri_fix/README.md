# Rodent_tri_fix

Removes the combined vertex-buffer ceiling in Hamsterball level loading.
Successor to `Rodent_tri_limit` (same bypass, hardened proxy + file rules).

## What it fixes

`MeshWorld_BuildVertexBuffer @ 0x0046f8d0` concatenates every MeshBuffer's
submesh vertex data into ONE combined D3D8 vertex buffer, then **frees the
per-submesh CPU data before attempting VB creation**. Past 65,534 vertices
the data is gone and the level cannot render at all. This mod hooks that
function (5-byte JMP, prologue `83 EC 10 53 55` verified): under the limit
it calls the original via trampoline (stock path, stock speed); over the
limit it skips the original and clears `meshworld+0x459`, so the game's own
fallback path (`DrawPrimitiveUP` on preserved CPU data) renders the level.

## What it deliberately does NOT do

Patch `MeshBuffer_Allocate @ 0x00480c4d` to 32-bit indices (`Rodent_tri_v2`
approach: NOP the two `0xFFFE` checks + `INDEX16->INDEX32` code cave). That
was built and rig-tested: it crashes **stock content** at the loading
screen (`RUNTIME 00:00:02`, `LoadingScreen`). The mesh optimizer still
emits 16-bit WORD indices, so a DWORD buffer fills with garbage and the
first indexed draw faults. Per-geom allocations stay `INDEX16`.

## File-side rules for big custom levels (all rig-verified)

Native load crashes (`0001:000713C0`, ASE-parse fallback) unless ALL hold:

- total strip-vertex refs `SUM(tri+2)` per file <= ~60K (margin under 64K)
- every single strip <= 64 tris (stock max is 93, bowls shipped 512s)
- every S6 leaf <= 8 geoms (stock max per leaf is 10)

`tri_strip_fix.py` brings bowl-style files into range (subdivide + regroup):

```bash
python3 tri_strip_fix.py In.MESHWORLD Out.MESHWORLD 64 8 2000 800
# args: MAXSTRIP MAXGEOMS MAXTRI MAXSTRIPS (per strip / leaf / geom / geom)
```

## Rig test matrix (Wine, real level loads, screenshots checked)

| # | content | mod | result |
|---|---------|-----|--------|
| 1 | stock Warm-Up | fix | title boots clean |
| 2 | stock Toob in Warm-Up slot | fix | **in-race gameplay** (ball, timer 36.9) |
| 3 | stock Warm-Up | INDEX32 variant | crash 2s LoadingScreen (rejected) |
| 4 | 100K-tri bowl | fix | native crash, mod identical (exonerated) |
| 5 | 100K-tri bowl | none | same native crash (control) |
| 6 | half bowl (long strips kept) | none | crash (strip length implicated) |
| 7 | 25K-tri bowl, strips capped <=64 | none | **in-race gameplay** |
| 8 | 70K-vert padded bowl | none | **race entered** (S5 size innocent) |
| 9 | 52-geom single-leaf bowl | none | crash (leaf cap implicated) |
| 10 | 8-geom single-leaf bowl | none | **race entered** (leaf cap confirmed) |
| 11 | branched multi-leaf bowl | none | **in-race** (branch shape innocent) |
| 12 | full bowl, subdivided+regrouped | fix | crash (totals still over) |
| 13 | final DLL | fix | `test_dll_mod` OK 23.6s |

## Install

1. Rename the game's `bass.dll` to `bass_real.dll`
2. Copy this mod's `bass.dll` next to `Hamsterball.exe`

v3 lazy proxy: no `LoadLibraryA` in `DllMain`, no `.def` forwarders, no
stdio/file I/O (diagnostics via `OutputDebugStringA` only).

## Build

```bash
i686-w64-mingw32-gcc -shared -o bass.dll Rodent_tri_fix.c -O2 -static \
  -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--add-stdcall-alias \
  -Wall -Wextra
```
