# save_keeper (HB+)

Owns ONE plain-text file (savegame.txt, game dir): every shared LEVEL
note except sys.* is snapshotted there. No new API — any mod reads and
writes through the bus itself (hbus_get/hbus_set). What a mod writes is
picked up automatically; on boot the file loads back onto the board.

## Format
- `# comments` and blank lines ignored; `name=value` per line.
- Whole numbers in decimal (editable); anything else as float bits
  (`name=0x3F800000`) for exact round-trips.
- Names may not contain `=`. sys.* names are never saved nor loaded.

## Flush
At most every 2s after a change + immediately on scene end / level
start. Writes go to savegame.tmp then rename (no half-files).
Log: save_keeper.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
