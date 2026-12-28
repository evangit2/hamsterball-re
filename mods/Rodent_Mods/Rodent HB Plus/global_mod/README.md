# global_mod (HB+ — full touch rewire, trial by fire)

The Global Mod — universal cross-level objects for Hamsterball.
The earlier bass.dll proxy version is frozen and out of use; this HB+
build is the live one. Source chapters live in `src/` (single TU,
included by `global_mod_shell.c`); HB+-only adaptations are marked
`GM_HBPLUS` / `HB+`.

## Builds: public (v1.0.0) vs experimental (v1.3.x) — THIS TREE IS EXPERIMENTAL

Two lines of this mod exist side by side. Do not mix them up.

| | Public — v1.0.0 | Experimental — v1.3.x (this tree) |
|---|---|---|
| Git | branch `release-1.0`, tag `v1.0.0`, worktree kept permanently (do not delete) | `master` (v1.3.0; tags up to v1.3.0) |
| Banner | `globalmod HB+ v1.0.0` | `globalmod HB+ v1.3.0` |
| Audience | players / shipped installs | development / testing |
| Features | stable set as of v1.0.0 + foldered resolution & no-stock-recognition (see below) | everything public **plus** tilted-object poses (v1.1.0), singleton-mirror fix (v1.1.1), exact wheel/swirl stickiness (v1.1.2–v1.1.3), trust-the-game rider carry (v1.1.4–v1.1.5), OPENSESAME touched-only (v1.1.6), MACE exact (v1.1.7), turret/catapult exact-only (v1.1.8), Change Races menu + `Race_Order.txt` (v1.2.0), per-level-folder DLL loading + HB+ relay (v1.3.0) |

Rules:

- Fixes that must reach players land on **both** lines (port the commit;
  keep each line's version number — public stays v1.0.0).
- New features land on **experimental first**; promote to public only by
  explicit port. Never merge experimental wholesale into public.
- Shared so far (both lines): no stock recognition
  (`ContentIdFromPath` always 0 — every level is custom/universal) and
  foldered resolution (bare names always mean `Levels\<Name>\<Name>`;
  flat paths only via vanilla fallback; bus overrides resolve exactly
  like `Race_Order.txt` entries).

## Policy (2026-12-07)
- `g_gmFeaturesOn = 1`: all feature flags set, update/create/render
  behaviors awake.
- Slot 29 (collision dispatcher) STAYS native (decision 2026-12-06).
  Every touch reaction the inlined dispatcher used to own is rewired to
  the loader's `event_collide` reports instead, in `global_mod_shell.c`.
  Names the native dispatcher owns itself (DCE-16: E:JUMP, E:LIMIT,
  E:ACTION, E:BREAK, E:TRAJECTORY, E:NODIZZY, E:SAFESWITCH, N:BRIDGE,
  N:SWIRL, N:TARPIT, N:WATER, N:WATERWHEEL, N:WHEELEMBED, N:SECRET,
  N:UNLOCKSECRET, N:NOCONTROL) are deliberately absent from touch-rewire
  — native runs those touches, the port stays out of the way. Creation /
  animation for BRIDGE / WATERWHEEL / WHEELEMBED / SWIRL still lives in
  the port (see Rewired below).
- E:LIMIT (Odd flavor): native runs the kill; a wrong-gravity touch
  sets a one-shot revive latch (consumed before the engine eats the
  death), so gravity levels keep their axis gating.
- No float logging anywhere (wsprintfA rule); math via x87 (no libm).
- Log: one file, `global_mod.log` next to Hamsterball.exe/bass.dll,
  truncated fresh on
  every launch so it never bloats across sessions. Public builds
  (`GM_LOG_VERBOSE=0`, default — `./build.sh`) keep only bug/crash
  lines: banner, per-load `LEVEL`/`SUMMARY` headers, `SPAWN-FAIL` /
  `SKIP` / `REJECTED` lines, resolve misses (`via=-1`/`via=4`), first-
  seen touches, lifecycle epochs, plus a `**CRASH**` block (fault EIP
  + module offset, fault address, registers, exe-range stack return
  addresses) appended by a vectored handler that then continues search
  so the game's own crash dialog still shows. `./build.sh --verbose`
  restores the full firehose (including `lfdebug.log`).

## Rewired (report-driven)
Tower: CATAPULTBOTTOM, OPENSESAME, TRAPDOOR, BITE, MACETRIGGER, MACE.
Bumpers, HELP/UNHELPINERTIA, VACPOPOUT, ZOOP. Neon LIGHTSOFF/ON.
CALLHAMMER, HAMMERCHASE, BONKPOPUP. Saws ALERT1-4/ACTIVATE1-2, judges,
SCORE, bell. Gravity, jump pipes, SHRINK/GROW, DROPLIFT, pipes
(RANDOM/GROW/CHROME/BRANCH), LIMITX/Z/PIPE1/2, SWALLOW, BRANCH(A)/(B),
ALERTSAW4, SAWTEETH, LAUNCH, GLASS, TENBONUS1/2, PEGS/TRAPPOP/NOPEGS,
HEATON/OFF, BOUNCE.
Dizzy rides: BRIDGE, WATERWHEEL, WHEELEMBED, SWIRL. Odd E:LIMIT (Odd
gate + Sky heat + wrong-gravity revive latch), N:EXTRATIME (per-board
latch, sound wired via linked-obj Rotator_TriggerSound + score popup
rewired).
Nearest-activate: SPINNY/SPINNER/SQUAREWOBBLY/WAVY/ONROTATOR/ONGEAR/
NEONPLATFORM/SPEEDCYLINDER (drawer slot first, S1-anchored live-list walk
second; `via=` in log says which). Trapdoor/mace match the object's live
triples (both layouts) instead of a fixed offset. Sky: pillar mesh fill
(one-shot), magnifier state log.

## Mesh-object handlers
N:SPEEDCYLINDER's push is native update-side; the port rewires its
sound (SpeedCylinder-kind gated). N:EXTRATIME's jingle rides the linked
obj when the pair resolves (S1-anchored DYNCREATE fallback otherwise);
its score popup is rewired.

## obj=0 in DYNCREATE is expected, not a failure
WINDMILL/CHOMPER/SMASHER log `obj=0x00000000` by design: the windmill
is a mesh (out1) + render (out2) with no live object, the chomper is a
loaded mesh mirrored to board+0x4390 (anim state via board slots), the
smashers are positions driving the pane renderer. All three visuals are
wired; judge them on screen, never on the obj column.

## Drivers (per-frame, no touch needed)
Toob branch (A)+(B) from S1 POS proximity (stock Toob has no E:BRANCH
quads, so touches never arrive). Hammer CALLHAMMER/CHASE + bridge break
(AABB proximity, pre-existing).

## Ports
- Listens to: `sys.race_reset` (drops per-race latches), every E:/N: name
  above via the loader's touch reports.
- Publishes: nothing yet.
- Persistence is free: save_keeper persists non-`sys.*` notes.

## Level mods (v1.3.0) — per-level-folder DLLs
Drop any `*.dll` in a level/race folder (e.g. `Levels\Volcano\volcano.dll`
next to `Volcano.MESHWORLD`) and global_mod loads it the first time that
folder is entered, for the rest of the process (no unload, no folder gate
on dispatch — isolation is by naming convention: a level DLL only handles
the names it owns). Bad DLLs (wrong arch, junk, no contract) log `[lvlmod]`
and are skipped; level load is never blocked. Max 32.

Two contracts are accepted (native checked first):

1. **Native level contract** (`gmlevel.h` in `level_mod_template/`):

```c
void GmLevel_Init(void *api, const char *levelDir);   /* required, once at load */
int  GmLevel_Create(void *board, void *ext, const char *name,
                    const float *s1, void *out1, void *out2);
    /* S1 create-refs the builtin router doesn't own; s1 = 10-float block,
       [1..3]=pos, [4..6]=rot/params. Return 1 (+set *out1/*out2) to claim. */
void GmLevel_Event(void *ball, const char *name, void *board);
    /* every hardened E:/N: touch, after builtin handling */
void GmLevel_GameUpdate(void);
void GmLevel_BallUpdate(void *ball);                  /* per-frame player ball */
void GmLevel_LevelStart(void);
void GmLevel_SceneEnd(void);
```

2. **Full HB+ contract**: a stock HB+ mod DLL (exports
`CreateModInstance`) dropped in the folder is instantiated, initialized
with global_mod's API pointer, and receives relayed HB+ callbacks
(slots 6–16: ball/game-update/event/render/text/bump/scene/level +
toggle/slider/cycle). This is how the existing water mod
(`plus_water_mod.dll`, `E:WATER` planes) runs as a level mod with no
changes. Caveat: HB+ mods that register menu widgets or patch IAT/code
at init do so globally — the folder only controls *when* they load.
S1 create-refs have no HB+ callback; use the native contract for those.

`api` is the same IModAPI pointer global_mod itself received. Copy-paste
starter: `level_mod_template/` next to this README.

## Install
Copy global_mod.dll into the loader's Mods folder.
Every log starts with a build fingerprint line:
`[BUS] image fnv1a=0x%08X (global_mod build fingerprint)` — the FNV-1a
hash of the loaded image's first region. Quote it in bug reports: it
ties a log to the exact DLL that produced it (the hbtest slots carry a
stale v1.0.0 build; logs from it are NOT this build).<br>
Both files publish next to Hamsterball.exe / bass.dll (the exe dir),
not in Mods\: `global_mod.log` (truncated per launch) and
`Race_Order.txt` (v1.2.0+; auto-generated with defaults on first run).
The file was `RaceFiles.txt` before v1.2.0: rename it by hand — this
build ships no rename/migration code, and a missing `Race_Order.txt`
is simply regenerated with vanilla defaults. Hand-editing works
exactly as before (`Race N: <Folder>` lines, re-read on every load);
the HB+ "Change Races" submenu (Options → MODDED OPTIONS) only
suggests picks and rewrites this file in place, preserving comments.
The level_randomizer handoff is bus-only (no txt): it publishes
`race.<slot>.content` + `race.<slot>.pathhash` LEVELs and global_mod
verifies the reconstructed canonical path by hash. Custom/secret picks
are declined (loud `[raceovr] DECLINED` log) — express them via
`Race_Order.txt`. Bus overrides beat both the menu and the txt.

## Build
./build.sh (chapters as C in one TU + C shell + nocrt; MinGW 17-entry
vtable, canonical v3 header). `./build.sh --verbose` for the debug
firehose log. See gm_hbplus.h for the compat policy.
