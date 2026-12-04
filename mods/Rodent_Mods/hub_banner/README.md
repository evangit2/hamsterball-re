# hub_banner v05 — RodentRacer hub-testing banner mod (bass.dll proxy)

Shows custom banner text **and strip color** on demand: press **X** and the
level-name banner sweeps again with your text and color. For hub testing:
edit the text/color, press X in a race, and the banner replays natively
(~3s, fades on its own).

## Config — `banner_text.txt` (next to the DLL, in the game folder)

```
Text: HUB TEST
Color: #FFFF00
```

- Re-read fresh on **every X press** (edit mid-session: the next press
  picks it up).
- Tolerant parse: `Text:` / `Color:` prefixes matched case-insensitively,
  any line order; `Text:` value newline/whitespace trimmed, truncated to
  255 chars; `Color:` value tolerant (`#` optional, case-insensitive,
  exactly 6 hex digits).
- Missing/invalid `Color:` line → native gold strip, logged
  (e.g. `color=native gold (no Color line)`); the `BANNER` log line always
  records which color was applied.
- Missing file: auto-created with the defaults above and used.

## Behavior

- Tick hook at `0x46C1F1` (5-byte `5E 83 C4 08 C3` epilogue sig, verified
  before patching; safe skip on mismatch).
- Banner-only strip-color detour at `0x41B75A` (8-byte
  `83 EC 14 8B CC 89 64 24 30` sig + shape guards, verified before
  patching; safe skip on mismatch): replays the stack setup, pushes live
  mod-owned RGBA (alpha fixed at native 0.75), calls the shared `0x453150`
  Color4f ctor, returns to `0x41B771`. `0x453150` has 764 call sites and
  the `0x409AF0` strip renderer 46 — the per-site detour leaves all other
  HUD (timer ovals, menus) untouched.
- Strip color source (RE): banner block `0x41B72D-0x41B81C` in board render
  `0x41B710`; strip quad via `0x409AF0` (site `0x41B7AE`), RGBA param
  blocks via `0x453150` (vtable `0x4CF300`, `[this+4/8/C/10]` = R/G/B/A),
  text via `0x4013a0` (string + y = life + `0x190`, color `-1` = white).
  Native gold = inline pushes at `0x41B763-0x41B76B`
  (`A=0.75, B=0, G=1, R=1` → `0xBFFFFF00`).
- Board resolve: `App(0x5341E0)+0x220` profile `+0x0C` board.
- Gates: fires only when pause flag (`board+0x874`) is 0 and quit flag
  (`App+0x159`) is 0, with a valid board.
- X key (`VK 0x58`) edge-triggered poll in the tick hook (main thread, no
  background thread): one fresh press = one banner; holding X never
  retriggers. Cooldown: a press while the banner is still sweeping
  (`board+0x29B8 > -800`) is ignored and logged (`COOLDOWN ... ignored
  (banner active)`), so X can't stack or break anything — the cooldown
  ends exactly when the animation ends.
- On each press: native `board+0x29B4` pointer saved once per board, then
  pointed at the mod-owned 256B buffer (VirtualProtect writes), and
  `board+0x29B8 = 800` re-runs the full banner sweep natively.
- v05 center hold: once the sweep reaches center (`29B8<=0`), the banner pins at `29B8=0` for 120 game ticks (~2s at 60fps, stretches under lag exactly like the native banner), so hub text stays readable mid-race.

## Log — `hub_banner.log` (game folder)

- `=== HUB_BANNER v05 LOADED ===` on init, plus `HOOK:` lines.
- `SAVE board=... native_ptr=...` once per board (first X press).
- `BANNER board=... text="..." color=...` on every X press.
- `COOLDOWN board=... life=... ignored (banner active)` on presses
  during an active sweep.

## Build

```
i686-w64-mingw32-gcc -shared -o bass.dll hub_banner.c -lwinmm \
  -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
  -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
```

(`--kill-at`: plain `BASS_*` exports only; verify with
`i686-w64-mingw32-objdump -p bass.dll | grep BASS_` showing no `@` suffix.)

## Install

Rename original `bass.dll` to `bass_real.dll`, put this `bass.dll` (plus
`banner_text.txt`) in the game folder.
