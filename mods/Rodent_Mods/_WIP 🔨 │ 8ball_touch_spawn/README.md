# 8ball_touch_spawn

Touch an 8-ball to store its size, press 8 to spawn that size.

## Rules
- Touch a player<->8-ball collision sets the variable to that 8-ball's radius (ball+0x284).
- Variable resets to 0 on every new race (board change).
- Press 8 (normal 0x38) or Numpad-8 (0x68) spawns one 8-ball 60 units in front of the hamster, facing from ball+0x194/0x198 (velocity fallback, +Z last resort).
- Spawned radius = stored variable. If variable is 0, nothing spawns.
- Each press creates a new 8-ball (mesh 9, idx -1, zero velocity, HOME/CHASE 100000).

## Hook
- 0x00406FD1 (fld [edi+0x284]) JMP cave, PUSHAD, int MOV copy of radius to g_stored_size.
- Log: 8ball_touch_spawn.log in game dir (RESET / TOUCH size / SPAWN size+pos+dir+fcos+fsin).

## Build
```
i686-w64-mingw32-gcc -shared -o bass.dll 8ball_touch_spawn.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias -lm
```

## Test
- hbtestd test_dll_mod 35s: OK (38.6s, restored).
