# hub_banner v01 — RodentRacer hub-testing banner mod (bass.dll proxy)

Shows custom banner text on demand: press **X** and the level-name banner
sweeps again with your text. For hub testing: edit the text, press X in a
race, and the banner replays natively (~3s, fades on its own).

## Config — `banner_text.txt` (next to the DLL, in the game folder)

```
Text: HUB TEST
```

- Re-read fresh on **every X press** (edit mid-session: the next press
  picks it up).
- Tolerant parse: single line, `Text:` prefix stripped case-insensitively,
  newline trimmed, surrounding whitespace trimmed, truncated to 255 chars.
- Missing file: auto-created with `Text: HUB TEST` and used.

## Behavior

- Tick hook at `0x46C1F1` (5-byte `5E 83 C4 08 C3` epilogue sig, verified
  before patching; safe skip on mismatch).
- Board resolve: `App(0x5341E0)+0x220` profile `+0x0C` board.
- Gates: fires only when pause flag (`board+0x874`) is 0 and quit flag
  (`App+0x159`) is 0, with a valid board.
- X key (`VK 0x58`) edge-triggered poll in the tick hook (main thread, no
  background thread): one fresh press = one banner; holding X never
  retriggers.
- On each press: native `board+0x29B4` pointer saved once per board, then
  pointed at the mod-owned 256B buffer (VirtualProtect writes), and
  `board+0x29B8 = 800` re-runs the full banner sweep natively.

## Log — `hub_banner.log` (game folder)

- `=== HUB_BANNER v01 LOADED ===` on init, plus `HOOK:` line.
- `SAVE board=... native_ptr=...` once per board (first X press).
- `BANNER board=... text="..."` on every X press.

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
