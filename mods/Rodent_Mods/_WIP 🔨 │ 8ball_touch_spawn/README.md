# 8ball_touch_spawn

Touch an 8-ball to store a size ratio, hold 8 to carry it, release for AI.

## Rules
- Touch a player<->8-ball collision sets the variable to 8-ball size / current player size (ratio).
- Variable resets to 0 on every new race (board change); spawned ball + hold state cleared too.
- DOWN edge on 8 (0x38) / Numpad-8 (0x68), no ball live, ratio != 0:
  - actual = round(ratio * current player size).
  - actual > 300 -> no spawn, [HUGE] log + harmless crash (null write, game dialog only).
  - actual < 4 -> no spawn, [SMALL] log with would-be spawn position (hook for later).
  - else spawn 60u in front, angle FROZEN at press. Ball pinned while held.
- DOWN edge, ball live -> instant despawn (dead=1, active=0, alpha=0, parked -5000Y). Holding after does nothing.
- No ball + ratio == 0 -> nothing.
- HELD: ball re-driven every frame to player+dir0*60 (force accumulators, never pos-written).
  Does not pivot when the hamster turns. Fused walls: ball stuck off-spot pushes the player back too.
- UP edge: release -> native chase AI on (ball+0xC74 = 1). So a quick tap = spawn live chaser.
- Re-show reuses the same ball (reposition + fresh ratio*psize, AI off until release).

## Hook
- 0x00406FD1 (fld [edi+0x284]) JMP cave, PUSHAD, int MOV copies of both radii (8-ball + player) to globals; C thread computes ratio.
- No %f in wsprintfA (USER32 has no float support): all log numbers are ints (x1000 for ratios).
- Log: 8ball_touch_spawn.log (RESET / TOUCH / SPAWN / [HUGE] / [SMALL] with would-be pos / HOLD err~2s / RELEASE / DESPAWN).

## Build
```
i686-w64-mingw32-gcc -shared -o bass.dll 8ball_touch_spawn.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias -lm
```

## Test
- v1/v2 toggle: OK (38.6s). v3 hold+AI: OK (38.6s). v4 ratio: OK (38.7s). v5 gates: boot OK (38.6s, gates idle).
- Rig can't touch/press/hold: needs your in-race check (sizes, pin feel, wall fusion, chase, HUGE crash, SMALL log).
