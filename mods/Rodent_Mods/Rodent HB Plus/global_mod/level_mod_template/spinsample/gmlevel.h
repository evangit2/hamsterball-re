/*
 * gmlevel.h — Level-mod contract for global_mod v1.3.0+.
 *
 * Drop your DLL in the level/race folder next to its .MESHWORLD
 * (e.g. Levels\Volcano\volcano.dll). global_mod loads it the first
 * time that folder is entered and relays:
 *   - GmLevel_Create    : S1 create-refs it doesn't own (bare object
 *                         names, e.g. "VOLCANO"), via the create
 *                         fallthrough in gm_05. s1 = 10-float block:
 *                         [1..3]=pos, [4..6]=rot/params.
 *   - GmLevel_Event     : every E:/N: touch (after builtin handling).
 *   - GmLevel_BallUpdate: per-frame player ball.
 *   - GmLevel_LevelStart / GmLevel_SceneEnd.
 * Only GmLevel_Init is required; implement just what you need and
 * ignore every name you don't own -- that is the isolation story
 * (no folder gate, no unload in v1).
 *
 * api = the IModAPI pointer global_mod itself received (same object
 * the HB+ loader gave global_mod). Use it for GetPlayer/GetScene/
 * CreateBadBall/etc. via hbplus_api.h-style vtable dispatch.
 */
#ifndef GMLEVEL_H
#define GMLEVEL_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

__declspec(dllexport) void GmLevel_Init(void *api, const char *levelDir);
__declspec(dllexport) int  GmLevel_Create(void *board, void *ext, const char *name,
                                          const float *s1, void *out1, void *out2);
/* v1.3.x extended create: like GmLevel_Create, plus per-frame
 * ticks. On claim, write your tick fns to *updateTick/*renderTick
 * (either may stay NULL) and return 1. updateTick(board,ext) runs
 * once per game-update frame; renderTick(board,ext) once per
 * render frame. Self-gate on your own ext state. */
typedef void (*GmLevelTick_t)(void *board, void *ext);
__declspec(dllexport) int  GmLevel_CreateEx(void *board, void *ext, const char *name,
                                           const float *s1, void *out1, void *out2,
                                           GmLevelTick_t *updateTick,
                                           GmLevelTick_t *renderTick);
__declspec(dllexport) void GmLevel_Event(void *ball, const char *name, void *board);
__declspec(dllexport) void GmLevel_BallUpdate(void *ball);
__declspec(dllexport) void GmLevel_GameUpdate(void);
__declspec(dllexport) void GmLevel_LevelStart(void);
__declspec(dllexport) void GmLevel_SceneEnd(void);

#ifdef __cplusplus
}
#endif

#endif /* GMLEVEL_H */
