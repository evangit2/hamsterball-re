# Rodent_tri_fix (tablefix)

Raises the custom-level tri ceiling by redirecting the game's fixed
collision-vertex table to a 32 MB heap buffer (plus BSS prefill so readers
see identical in-range data), with the BuildVB combined-VB bypass from
`Rodent_tri_limit` merged in. v3 lazy BASS proxy, no stdio, no file I/O.

## What it fixes

1. **Refs-table overflow** (`0x4FE1CC`, 36-byte entries, cursor `[0x5341C8]`
   += 3 per item). The table sits in 228 KB of BSS slack after `.data`.
   Past ~21K strip-vertex refs the writes run off the mapping and fault
   at `0x45F113` (wild ESI) — vanilla crash `0001:000713C0`. The mod
   redirects its 3 writer LEAs (`8D 34 B5 disp32` at `0x45F0E1`,
   `0x45F5EC`, `0x45FA0C`, all verify-or-skip) to the heap. Proven:
   17,408-tri file crashes vanilla (`0x45F113`, SEH-traced), loads and
   renders a correct bowl with the mod (pixel-identical view to the
   known-good smaller file).
2. **Combined-VB loss** (`MeshWorld_BuildVertexBuffer @ 0x0046f8d0` frees
   per-submesh CPU data before creating one big VB). Over 65,534 verts
   the mod skips the original and clears `meshworld+0x459`, so the game's
   own `DrawPrimitiveUP` fallback renders instead. Pass-through below
   the limit (trampoline, stock speed). Stock Warm-Up plays identically
   with the mod installed (in-race verified).

## File rules (all row-1 verified: PID-scoped window, click nav, screenshot)

- Per-geom refs `SUM(tri+2)` <= ~21K (Allocate/OPT INDEX16 wall, unpatched).
- File-total tris <= ~21K (second wall at `0x46FF0A`, unpatched; bracketed
  17,408 loads / 26,112 crashes — use <= 20K).
- Strips any length/count, S5 any size, any leaf/geom layout (all exonerated
  by isolation tests). Absolute vrefs <= 65K for correct rendering
  (higher loads but renders wrong — WORD wrap in render path).

## What does NOT work (honest status 2026-12-07)

Single-file 200K tris is structurally blocked: file-total tris hit the
`0x46FF0A` wall (~21K), per-geom refs hit the INDEX16 wall, and S5-wide
absolute vrefs hit the render WORD wall. Each needs its own patch; this
mod fixes the loader table + combined VB. Verified ceilings with the mod:
17,408 tris in-race bowl render; vanilla ceiling ~13K tris.

## Contents

- `tablefix.c` — the mod source (heap redirect + prefill + BuildVB bypass).
- `bass.dll` — built from `tablefix.c` (install as `bass.dll`,
  rename the game's to `bass_real.dll`).
- `Bowl-17k-x4.MESHWORLD` — demo: 17,408 tris, 4 geoms, renders in-race
  with the mod (vanilla crashes). `proof_17k_bowl.png` is its screenshot.
- `tri_strip_fix.py` — subdivide strips to <= N tris.
- `split_each.py` — split every geom over MAXTRI tris (keeps per-geom refs
  under the 21K wall).
- `dup_short.py` — duplicate one geom N times (shared S5; scales tris with
  S5 pinned under 65K).
- `multmod.py` — `--capN` (re-strip to <=N tris) / `--half` (drop strips).

## Rig test matrix (Wine, real row-1 loads, screenshots checked)

| # | content | mod | result |
|---|---------|-----|--------|
| 1 | stock Warm-Up | tablefix | **in-race gameplay** (ball, goal, timer 49.0) |
| 2 | 13,056-tri bowl (3 geoms) | none | **in-race bowl** |
| 3 | 17,408-tri bowl (4 geoms) | none | crash `0001:000713C0` (SEH: `0x45F113`) |
| 4 | 17,408-tri bowl (4 geoms) | tablefix | **in-race bowl**, pixel-identical view to #2 |
| 5 | 34,816-tri bowl (8 geoms) | tablefix | crash (file-tris wall) |
| 6 | 201,728-tri bowl (2/6/46 geoms) | tablefix | crash (`0x46FF0A` / `0x4713C0`) |
| 7 | stock Warm-Up | INDEX32 variant | crash 2s LoadingScreen (rejected) |

## Harness postmortem (read before trusting screenshots)

Dead crash dialogs linger on the shared X display and get screenshotted
instead of the live game; keyboard nav misses the race-select (clicks at
y=200 load BEGINNER/Level3, not the file in slot 1). Valid protocol:
PID-scoped window pick + unmap ghosts + click row 1 (y=70) +
window-scoped capture + verify live timer across two shots.

## Build

```bash
i686-w64-mingw32-gcc -shared -o bass.dll tablefix.c -O2 -static \
  -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--add-stdcall-alias \
  -luser32 -Wall -Wextra
```
