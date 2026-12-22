# No Cache (HB+)

Stops Hamsterball from reading or writing `.cached` mesh files.

The game caches optimised strip data as `<name>.cached` next to each
`.MESHWORLD` / `.MESH` (magic `0xBEEF`). It only checks the magic and
version — **not** whether the source changed. Edit a level, forget to
delete the stale `.cached`, and the game renders the old geometry
(the classic "my edits are invisible" bug).

This mod fails every `.cached` open as "file not found", which is
exactly the game's tested no-cache path: the source file is parsed
fresh and optimised every load, and no cache is ever written.

## How

Patches `kernel32!CreateFileA` / `!CreateFileW` in the exe's import
table (same technique as the Global Mod's file fallback). All cache
opens funnel through MSVC `fopen` → `CreateFileA`, so this covers
both loaders (`Scene_LoadCached` 0x4629E0 for levels,
`MeshWorld_ctor` 0x471D60 for loose meshes) with no per-callsite
patches. Only paths ending in `.cached` (case-insensitive) are
blocked; everything else passes through untouched.

## Toggle

Options menu: **Prevent .cached Files** (default YES). Set to NO to
restore stock caching without restarting (the original IAT entries
are put back).

## Cost

Every mesh load parses and optimises the source instead of reading a
cache. Stock levels are small; custom hi-res meshes may take a
moment longer to load. In exchange, `.cached` files can be deleted
(once) and never come back, and stale-cache invisibility bugs are
gone for good.

## Install

HB+ v3 loader, `Mods/` folder: `no_cache.dll`. Log: `no_cache.log`
next to the DLL (truncated fresh per launch).

## Build

`./build.sh` (MinGW 17-entry vtable, nocrt).
