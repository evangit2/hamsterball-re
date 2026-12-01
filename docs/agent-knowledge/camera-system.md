# Hamsterball camera system (binary-verified on test_env Hamsterball.exe)

Base = 0x400000. All offsets below are board-relative unless noted.

## The short version

`Cam` is NOT a distance in meters. It is the **parameter t evaluated on the
level's camera path** (`CAMERALOCUS` object). The game evaluates the path at t,
measures ball-to-path-point distance, then derives the follow-camera zoom from
that. `-1.0` = automatic (game's own path parameter per level).

## Pipeline (RaceData -> screen)

1. `LoadRaceData 0x40A120` parses `CAM` from RaceData.xml as float.
   Stored raw to `board+0x299C`.
2. Board ctor sets `board+0x299C = 0xBF800000` (-1.0f) = auto default.
3. Scene setup (~0x40B300, after board build):
   - reads `board+0x299C`; if exactly `-1.0f` (`cmp 0xBF800000`, 0x40B31C),
     skips -- live camera slots keep the automatic values.
   - else copies the float to `board+0x3F24` AND `board+0x3F34`,
     plus a flag byte to `board+0x3F28` / `board+0x3F38`.
4. Auto path (~0x40B1C5): looks up the level's `CAMERALOCUS` object by name
   (string at 0x4CF700, via 0x460530/0x460220), stores the path object at
   `board+0x3F20`, path parameter at `board+0x3F24`.
5. `Scene_SetCamera 0x419FA0` (per frame, skipped when `board+0x3F1C == 0`):
   - `Path_GetPosition`-style eval `0x467BF0(out, t, pathObj)` with
     `t = board+0x3F24`, object = `board+0x3F20`. The evaluator `0x467B40`
     walks two curve segments (`obj+0x30`, `obj+0x40`), i.e. t selects a
     point along the camera path.
   - `dist = |ballVec - pathPoint|`, where ballVec = `board+0x758` plus the
     camera offset `board+0x434C/50/54` (stock `(0,-150,0)` on Warm-Up /
     Beginner / Wobbly).
   - Zoom math on dist (0x41A07C+): sentinel compares against `50.0`
     (`0x4CF3EC`) and `700.0` (`0x4CFF78`), default clamp `676.0`
     (`0x442F0000` = 26^2, the ball radius squared), scale `x0.5`
     (`0x4CF3F0`), factors `1/650` (`0x4D03A4`) and `90.0` (`0x4D03A0`).
     Result feeds vector normalize `0x401AA0` and the view build.

## What the number means

t = where-along-the-camera-path. Stock values are small floats:

| Race | CAM |
|---|---|
| Warm-Up (BEGINNERRACE) | 2.57 |
| Beginner (CASCADERACE) | 0.64 |
| Intermediate | 0.0 |
| Dizzy | 0.88 |
| Tower | 0.03 |

Range observed: 0.0-2.57. Units are the path's own parameter (NOT world
meters, NOT degrees). Practical rule: start from your slot's stock value and
nudge in 0.1 steps; screenshot-compare. Large values walk the camera to the
far end of the path; whether that reads as closer/farther depends on how the
level author laid the path out.

## The follow rig (why the camera glides but never rotates)

The rail point is only half the story. The per-frame camera is an
orbit rig around a smoothed ball anchor:

1. ANCHOR: `ball+0x76C` lerps toward live ball pos over `board+0x3F2C`
   frames (0x41A1F0, countdown at 0x41A1FB). This lag IS the "loose"
   feel -- the aim trails the ball, then catches up.
2. OFFSET: fixed `(0,-150,0)`-style lift (`board+0x434C/50/54`) added to
   the anchor. Stock Warm-Up/Beginner/Wobbly = (0,-150,0).
3. ORBIT: eye = anchor + dir(angle, 0.9 fixed elevation) x dist, with
   angle = `board+0x29BC` (level default 45.0, set 0x4133AC) and dist =
   `board+0x29C0` (level default 800.0, set 0x4133B6 / 900.0 at 0x41161F).
   Recomputed every frame from the live anchor, so the camera translates
   along the track at a fixed viewing angle -- isometric-esque, no
   rotation, exactly as observed. Angle only changes when steered.
4. ZOOM EASE: `board+0x29C0` moves +/-1.0/frame toward target
   `board+0x4384` (0x413620 loop, bound 0x4388). The CAM/path branch
   output feeds this target via the 0x457DA0/0x457DC0 timer calls, so
   Cam biases the auto-zoom rather than placing the camera directly.

Net: Cam picks the rail reference (setup-once), the anchor chases the
ball (every frame, with lag), the orbit holds the angle (fixed), the
ease walks the zoom (gradual). Four separate motions, one smooth shot.

## Board offsets

- `+0x299C` float: RaceData CAM (writable, -1.0 = auto).
- `+0x3F20` ptr: camera-path object (auto-resolved, do not overwrite).
- `+0x3F24` float: live path parameter t (CAM copy, or auto value).
- `+0x3F28` byte: flag A (set 1 at setup, auto value at 0x40B32B).
- `+0x3F34` float: second live copy of t. No `.text` reader found besides the
  setup write -- treat as write-only mirror, keep in sync, do not repurpose.
- `+0x3F38` byte: flag B (same pattern as A).
- `+0x3F1C` dword: 0 = Scene_SetCamera does nothing (setter-skip flag).
- `+0x434C/50/54` floats: camera target offset added to ball pos.
- `+0x758` vec3: ball position input the camera follows.

## Mod rule (GlobalMod)

`Cam` key in LevelFeatures.txt writes `board+0x299C` verbatim when present,
absent = untouched (stock RaceData value stands). Never write `+0x3F20`
(path object lives there); `+0x3F24/34` are managed by scene setup.
