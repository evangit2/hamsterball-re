# HamsterBus (HB+ carrier, v2)

The bus itself as one editable DLL. Every HamsterBus citizen talks to
the shared block through this carrier's exports, so the protocol can
grow here — new channel kinds, bigger tables, string channels — and
every citizen picks it up by resolving the new exports, no rebuilds of
the other 19 mods needed.

## Layout

- `hamsterbus.dll` — the carrier mod (HB+ v3). Ensures the
  `HamsterBus_v1` mapping exists (v1 size, citizens untouched) and owns
  the string registry in its own `HamsterBus_Str_v2` mapping (a file
  mapping can't grow, so the registry can't live inside the v1 block).
- `hambus.h` — the citizen header (vendored per-mod, as before):
  LEVEL/PULSE/classify over the mapping. Unchanged.
- `hambus_api.h` — client header for the carrier exports below.

## Channels

- LEVEL (v1): sticky float-bit note per name (`hambus.h`).
- PULSE (v1): doorbell counter per name (`hambus.h`).
- STR (v2): named strings, 63 chars + NUL, seqlock-guarded, via the
  carrier exports. One writer per name by convention; last write wins.

## Exports

```c
int HamsterBus_Version(void);                                  // -> 2
int HamsterBus_SetStr(const char* name, const char* value);    // 1 ok / 0 fail
int HamsterBus_GetStr(const char* name, char* out, int outSize); // copied len / -1
int HamsterBus_ClearStr(const char* name);                     // 1 ok / 0 fail
```

Resolve lazily + retry (init order isn't guaranteed), same pattern as
`foundry_api.h` brains. No carrier loaded: fall back to your old path
so the mod still works standalone.

## Install

HB+ v3 loader, `Mods/` folder: `hamsterbus.dll` alongside the citizen
DLLs. Log: `hamsterbus.log` next to the DLL (edges only).

## Build

`./build.sh` (MinGW 17-entry vtable, nocrt).
