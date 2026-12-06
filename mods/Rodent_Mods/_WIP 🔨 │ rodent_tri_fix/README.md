# Rodent_tri_fix

Removes the combined vertex-buffer ceiling in Hamsterball level loading.
Successor to `Rodent_tri_limit` (same bypass, hardened proxy).

## What it fixes

`MeshWorld_BuildVertexBuffer @ 0x0046f8d0` concatenates every MeshBuffer's
submesh vertex data into ONE combined D3D8 vertex buffer, then **frees the
per-submesh CPU data before attempting VB creation**. Past 65,534 vertices
the data is gone and the level cannot render at all. This mod hooks that
function (5-byte JMP, prologue `83 EC 10 53 55` verified): under the limit
it calls the original via trampoline (stock path, stock speed); over the
limit it skips the original and clears `meshworld+0x459`, so the game's own
fallback path (`DrawPrimitiveUP` on preserved CPU data) renders the level.
Insurance for real period GPUs; on Wine the native path already copes.

## What it deliberately does NOT do

Patch `MeshBuffer_Allocate @ 0x00480c4d` to 32-bit indices (`Rodent_tri_v2`
approach: NOP the two `0xFFFE` checks + `INDEX16->INDEX32` code cave). That
was built and rig-tested: it crashes **stock content** at the loading
screen (`RUNTIME 00:00:02`, `LoadingScreen`). The mesh optimizer still
emits 16-bit WORD indices, so a DWORD buffer fills with garbage and the
first indexed draw faults. Per-geom allocations stay `INDEX16`.

## 200K tris: proven working (2026-12-06, Wine rig, vanilla, no mod)

Every earlier "load cliff" (strip length, per-geom/per-leaf/file totals)
turned out to be a test-harness artifact: dead crash dialogs linger on the
shared X display and get screenshotted instead of the live game, and
keyboard nav misses the race-select. Re-testing every crashed file with a
PID-scoped window pick + ghost unmapping + click nav: **all of them load
and play**. No load cliff found from 12 up to 201,728 tris: single/multi
geom, single/multi leaf, S5 to 208K verts, 512-long or subdivided strips.

- `Bowl-200k-double.MESHWORLD` — **201,728 tris**, 2 geoms, plays in-race
  (timer live, ball on pad, full bowl rendered). Also verified as 1 geom.
- `dup_bowl.py` — builds either 200K shape from the Ultra bowl:
  `python3 dup_bowl.py Ultra.MESHWORLD Out.MESHWORLD --single|--double`
- `tri_strip_fix.py` — subdivide/regroup helper (kept for perf hygiene,
  not required for loading).

## Rig test matrix (Wine, real level loads, screenshots checked)

| # | content | mod | result |
|---|---------|-----|--------|
| 1 | stock Warm-Up | fix | title boots clean |
| 2 | stock Toob in Warm-Up slot | fix | **in-race gameplay** (ball, timer 36.9) |
| 3 | stock Warm-Up | INDEX32 variant | crash 2s LoadingScreen (rejected) |
| 4 | 100K-tri Ultra bowl, single geom | none | **in-race gameplay** (timer 34.3) |
| 5 | 100K-tri bowl, subdivided, 52 geoms | none | **in-race gameplay** (timer 102.7) |
| 6 | 26K-tri bowls (1/2/68/102 geoms) | none | **all in-race gameplay** |
| 7 | **201,728-tri bowl (single AND double)** | none | **in-race gameplay** (timer 29.7/29.8) |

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
