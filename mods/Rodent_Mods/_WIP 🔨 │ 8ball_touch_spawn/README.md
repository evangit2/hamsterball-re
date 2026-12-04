# 8ball_touch_spawn

Touch an 8-ball to store its size, hold 8 to carry it, release for AI.

## Rules
- Touch a player<->8-ball collision sets the variable to that 8-ball's radius (ball+0x284).
- Variable resets to 0 on every new race (board change); spawned ball + hold state cleared too.
- DOWN edge on 8 (0x38) / Numpad-8 (0x68):
  - no ball live + size != 0 -> spawn 60u in front, angle FROZEN at press. Ball pinned while held.
  - ball live -> instant despawn (dead=1, active=0, alpha=0, parked -5000Y). Holding after does nothing.
  - no ball + size == 0 -> nothing.
- HELD: ball re-driven every frame to player+dir0*60 (force accumulators, never pos-written).
  Does not pivot when the hamster turns. Fused walls: ball stuck off-spot pushes the player back too.
- UP edge: release -> native chase AI on (ball+0xC74 = 1). So a quick tap = spawn live chaser.
- Re-show reuses the same ball (reposition + current size, AI off until release).

## Hook
- 0x00406FD1 (fld [edi+0x284]) JMP cave, PUSHAD, int MOV copy of radius to g_stored_size.
- Log: 8ball_touch_spawn.log (RESET / TOUCH size / SPAWN / HOLD err~2s / RELEASE / DESPAWN).

## Build
```
i686-w64-mingw32-gcc -shared -o bass.dll 8ball_touch_spawn.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias -lm
```

## Test
- v1 toggle: OK (38.6s). v2 toggle: OK (38.6s). v3 hold+AI: OK (38.6s).
- Rig can't hold keys / verify follow feel: needs your in-race check (pin tightness, wall fusion, AI chase after release).
