# 8ball_touch_spawn

Touch an 8-ball to store its size, press 8 to toggle that size.

## Rules
- Touch a player<->8-ball collision sets the variable to that 8-ball's radius (ball+0x284).
- Variable resets to 0 on every new race (board change); toggled ball pointer cleared too.
- Press 8 (normal 0x38) or Numpad-8 (0x68):
  - no ball live + size != 0 -> spawn one 8-ball 60u in front (facing ball+0x194/0x198, vel/+Z fallback), radius = stored size.
  - ball live -> despawn it (dead=1, active=0, alpha=0, parked -5000Y). Despawn works even if size is 0.
  - no ball + size == 0 -> nothing.
- Next press after despawn re-shows the SAME ball (reposition + radius updated to current size), no new alloc.

## Hook
- 0x00406FD1 (fld [edi+0x284]) JMP cave, PUSHAD, int MOV copy of radius to g_stored_size.
- Log: 8ball_touch_spawn.log (RESET / TOUCH size / SPAWN size+pos+dir+fcos+fsin / DESPAWN).

## Build
```
i686-w64-mingw32-gcc -shared -o bass.dll 8ball_touch_spawn.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias -lm
```

## Test
- hbtestd test_dll_mod 35s v1: OK (38.6s). v2 toggle: OK (38.6s).
