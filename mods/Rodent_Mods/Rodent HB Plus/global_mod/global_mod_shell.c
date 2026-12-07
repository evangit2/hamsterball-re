/*
 * global_mod_shell.c — HamsterBus Global Mod shell (HB+ port, MinGW, C).
 *
 * Port of the bass-proxy The Global Mod (RodentRacer). The original stays
 * as is. Chapters are included single-TU (same pattern as GlobalMod.c),
 * compiled as C (the chapters use `this` as an identifier — C++ rejects
 * it). Only this shell + compat are new; chapter diffs are #ifdef'd.
 *
 * Frame v1: hooks install lazily from game_update, census runs, features
 * dormant (g_gmFeaturesOn=0), slot 29 stays native. Vanilla-identical
 * play with the DLL loaded = the frame is proven.
 */
#include "nocrt.h"
#include <stdbool.h>
#include "hambus.h"
#include "gm_hbplus.h"

#define HAMSTERBALL_API_VERSION 3
typedef struct HamsterballAPI HamsterballAPI;

/* Chapters (GlobalMod.c order). Static linkage shared across the one TU. */
#include "src/gm_00_core.c"
#include "src/gm_01_bumpers.c"
#include "src/gm_02_ctor.c"
#include "src/gm_03_features.c"
#include "src/gm_04_render_update.c"
#include "src/gm_05_create.c"
#include "src/gm_06_collision.c"
#include "src/gm_07_postscan.c"
#include "src/gm_08_hooksmain.c"
#include "src/gm_09_pennants.c"
#include "src/gm_10_neon.c"
#include "src/gm_11_dynamic.c"
#include "src/gm_12_ui.c"

/* Master feature switch (trial-by-fire v2 = 1, all families awake). */
int g_gmFeaturesOn = 1;

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

static void wlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("global_mod.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* ---- mod vtable (plain C thiscall callbacks, one explicit arg) ---- */

static void* __attribute__((thiscall)) sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __attribute__((thiscall)) get_mod_name(void* t) { (void)t; return "Global Mod"; }
static const char* __attribute__((thiscall)) get_author(void* t) { (void)t; return "RodentRacer"; }
static int __attribute__((thiscall)) get_version(void* t) { (void)t; return HAMSTERBALL_API_VERSION; }
static const char* __attribute__((thiscall)) get_contributors(void* t) { (void)t; return "Hamsterbot"; }

static void __attribute__((thiscall)) init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    wlog("[BUS] log=global_mod.log globalmod HB+ trial v2\r\n", 48);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        wlog(lbuf, n);
    }
}

static int gm_valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static int gm_app_board(void)
{
    int app, profile, board;
    if (IsBadReadPtr((void*)0x005341E0, 4)) return 0;
    app = *(int*)0x005341E0;
    if (!gm_valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    if (*((unsigned char*)(app + 0x159))) return 0;
    if (IsBadReadPtr((void*)(app + 0x220), 4)) return 0;
    profile = *(int*)(app + 0x220);
    if (!gm_valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + 0x0C), 4)) return 0;
    board = *(int*)(profile + 0x0C);
    if (!gm_valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    if (*((unsigned char*)(board + 0x874))) return 0;
    return board;
}

static void __attribute__((thiscall)) game_update_impl(void* t) {
    (void)t;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        PatchThread(NULL);
        wlog("[gm] frame installed (trial v2, all families awake, slot29 native)\r\n", 68);
    }
    /* HB+ catapult diag (removable): armed state + ball distance, 2s. */
    {
        static DWORD lastStat = 0;
        DWORD now = GetTickCount();
        if (now - lastStat > 2000) {
            int board = gm_app_board();
            lastStat = now;
            if (board && !IsBadReadPtr((void*)(board + 0x43B8), 0x410)) {
                int cnt = *(int*)(board + 0x43B8 + 4);
                if (cnt >= 1 && cnt < 64) {
                    int items = *(int*)(board + 0x43B8 + 0x40C);
                    if (gm_valid_ptr(items) && !IsBadReadPtr((void*)items, 4)) {
                        int obj = *(int*)items;
                        if (gm_valid_ptr(obj) && !IsBadReadPtr((void*)obj, 0x1108)) {
                            char sb[128];
                            int armed = *(int*)(obj + 0x10F0);
                            int cd = *(int*)(obj + 0x10F4);
                            int n2 = wsprintfA(sb, "[cat] armed=%d cd=%d\r\n", armed, cd);
                            wlog(sb, n2);
                        }
                    }
                }
            }
        }
    }
}

static void __attribute__((thiscall)) ball_update_impl(void* t, void* b) { (void)t; (void)b; }
static void __attribute__((thiscall)) render_apply_impl(void* t, void* a, float* b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) button_toggle_impl(void* t, const char* a, bool c) { (void)t; (void)a; (void)c; }
static void __attribute__((thiscall)) slider_change_impl(void* t, const char* a, float b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) cycle_change_impl(void* t, const char* a, const char* b) { (void)t; (void)a; (void)b; }
/* Tower touch rewire helpers (slot-29-less reactions, fed by loader reports).
 * Proximity replaces the inline path's sceneObj match (the report carries
 * no scene object): the touching ball is on the plate, so nearest-in-window
 * wins; single-item families skip matching entirely. */
static int gm_touch_ctx(int *boardOut, void **extOut)
{
    int board = gm_app_board();
    void *ext;
    if (!board) return 0;
    ext = GetBoardExt((void *)board);
    if (!ext) return 0;
    *boardOut = board; *extOut = ext;
    return 1;
}

static int gm_ball_near(int board, float x, float y, float z)
{
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        int bcnt = *(int *)(board + 0x29D4 + 4);
        int *bitems;
        if (bcnt >= 1 && bcnt < 64) {
            int bi, best = 0;
            float bestD2 = 3600.0f;
            bitems = *(int **)(board + 0x29D4 + 0x40C);
            if (!bitems || IsBadReadPtr(bitems, bcnt * 4)) return 0;
            for (bi = 0; bi < bcnt; bi++) {
                int bl = bitems[bi];
                if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
                {
                    float dx = *(float *)(bl + 0x164) - x;
                    float dy = *(float *)(bl + 0x168) - y;
                    float dz = *(float *)(bl + 0x16C) - z;
                    float d2 = dx * dx + dz * dz;
                    if (dy > -80.0f && dy < 20.0f && d2 < bestD2) {
                        bestD2 = d2; best = bl;
                    }
                }
            }
            return best;
        }
    }
    return 0;
}

static int gm_item_pos(int item, float *x, float *y, float *z)
{
    if (!gm_valid_ptr(item) || IsBadReadPtr((void *)item, 0x1108)) return 0;
    if (IsBadReadPtr((void *)(item + 0x10D8), 12)) return 0;
    *x = *(float *)(item + 0x10D8);
    *y = *(float *)(item + 0x10DC);
    *z = *(float *)(item + 0x10E0);
    if (*x > 20000.0f || *x < -20000.0f) return 0;
    if (*y > 20000.0f || *y < -20000.0f) return 0;
    if (*z > 20000.0f || *z < -20000.0f) return 0;
    return 1;
}

static void __attribute__((thiscall)) event_collide_impl(void* t, void* a, char* b) {
    (void)t;
    if (!g_bus) return;
    if (!a || !b || IsBadReadPtr(b, 16)) return;
    /* E:CATAPULTBOTTOM rewire (frame: the native slot-29 arming doesn't fire
     * on replica boards, so the loader's touch report drives Launch here —
     * same block as gm_06, fed by the report instead of the inline path). */
    if (my_stricmp((const char *)b, "E:CATAPULTBOTTOM") == 0) {
        int board = gm_app_board();
        if (board) {
            void *ext = GetBoardExt((void *)board);
            if (ext && (*(unsigned char *)((char *)ext + COLL_FLAG_CATAPULTBOTTOM))) {
                int count = *(int *)((char *)ext + UNI_CATAPULT_COUNT);
                int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_CATAPULT_DATA) : NULL;
                if (data && !IsBadReadPtr(data, count * 4)) {
                    /* Live balls (loader ball may be a shadow — resolve). */
                    int bcnt = 0, *bitems = NULL;
                    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
                        bcnt = *(int *)(board + 0x29D4 + 4);
                        if (bcnt >= 1 && bcnt < 64)
                            bitems = *(int **)(board + 0x29D4 + 0x40C);
                    }
                    if (bitems && !IsBadReadPtr(bitems, bcnt * 4)) {
                        int ci;
                        for (ci = 0; ci < count; ci++) {
                            int item = data[ci];
                            float cx, cy, cz;
                            int bi, best = 0;
                            float bestD2 = 3600.0f;
                            if (!item || IsBadReadPtr((void *)item, 0x1108)) continue;
                            if (IsBadReadPtr((void *)(item + 0x10D8), 12)) continue;
                            cx = *(float *)(item + 0x10D8);
                            cy = *(float *)(item + 0x10DC);
                            cz = *(float *)(item + 0x10E0);
                            for (bi = 0; bi < bcnt; bi++) {
                                int bl = bitems[bi];
                                if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
                                {
                                    float dx = *(float *)(bl + 0x164) - cx;
                                    float dy = *(float *)(bl + 0x168) - cy;
                                    float dz = *(float *)(bl + 0x16C) - cz;
                                    float d2 = dx * dx + dz * dz;
                                    if (dy > -80.0f && dy < 20.0f && d2 < bestD2) {
                                        bestD2 = d2; best = bl;
                                    }
                                }
                            }
                            if (!best && count == 1) {
                                /* Single catapult: whoever is live is the rider. */
                                int bl = bitems[0];
                                if (gm_valid_ptr(bl) && !IsBadReadPtr((void *)bl, 0x810)) best = bl;
                            }
                            if (best && *(int *)(best + 0x808) < 1) {
                                *(int *)(best + 0x808) = 1000;
                                *(int **)(item + 0x10EC) = best;
                                if (g_CatapultLaunch) g_CatapultLaunch((void *)item);
                                {
                                    int pw = CatapultGetPower((void *)item);
                                    if (pw > 0) *(int *)(item + 0x10F4) = 50 * pw / 100;
                                }
                                {
                                    int app = 0;
                                    if (!IsBadReadPtr((void *)0x005341E0, 4)) {
                                        app = *(int *)0x005341E0;
                                        if (!gm_valid_ptr(app)) app = 0;
                                    }
                                    if (g_SoundPlayChannel && app) {
                                        int ch = 0;
                                        if (!IsBadReadPtr((void *)(app + 0x464), 4))
                                            ch = *(int *)(app + 0x464);
                                        if (ch) g_SoundPlayChannel(ch, 1.0f);
                                    }
                                }
                                {
                                    char lb[64];
                                    int n2 = wsprintfA(lb, "[cat] ARMED by report\r\n");
                                    wlog(lb, n2);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    /* ── Tower touch set (same blocks as gm_06, fed by reports) ── */
    if (my_stricmp((const char *)b, "E:OPENSESAME") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_OPENSESAME))) {
            if (g_TrapdoorOpen) {
                int count = *(int *)((char *)ext + UNI_DRAWBRIDGE_COUNT);
                int item = 0;
                if (count >= 1) {
                    int *data = *(int **)((char *)ext + UNI_DRAWBRIDGE_DATA);
                    if (data && !IsBadReadPtr(data, 4)) item = data[0];
                }
                g_TrapdoorOpen(item);
                { char lb[64]; int n2 = wsprintfA(lb, "[tower] OPENSESAME\r\n"); wlog(lb, n2); }
            }
        }
    }
    if (my_stricmp((const char *)b, "N:TRAPDOOR") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_TRAPDOOR))) {
            int count = *(int *)((char *)ext + UNI_TRAPDOOR_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_TRAPDOOR_DATA) : NULL;
            if (data && !IsBadReadPtr(data, count * 4)) {
                int ti;
                for (ti = 0; ti < count; ti++) {
                    int item = data[ti];
                    float x, y, z;
                    if (gm_item_pos(item, &x, &y, &z) && gm_ball_near(board, x, y, z)) {
                        if (g_TrapdoorActivate) g_TrapdoorActivate(item);
                        { char lb[64]; int n2 = wsprintfA(lb, "[tower] TRAPDOOR #%d\r\n", ti); wlog(lb, n2); }
                        break;
                    }
                }
            }
        }
    }
    if (my_stricmp((const char *)b, "E:BITE") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_BITE))) {
            if (BoardHasOffset((void *)board, 0x43A8, 4)) *(int *)((char *)board + 0x43A8) = 0;
            if (BoardHasOffset((void *)board, 0x43A0, 4)) *(float *)((char *)board + 0x43A0) = 25.0f;
            { char lb[64]; int n2 = wsprintfA(lb, "[tower] BITE\r\n"); wlog(lb, n2); }
        }
    }
    if (my_stricmp((const char *)b, "E:MACETRIGGER") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_MACETRIGGER))) {
            int count = *(int *)((char *)ext + UNI_MACE_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
            if (data && !IsBadReadPtr(data, count * 4)) {
                int mi;
                for (mi = 0; mi < count; mi++) {
                    int mitem = data[mi];
                    if (mitem && !IsBadReadPtr((void *)mitem, 0x10F4))
                        *(unsigned char *)(mitem + 0x10F0) = 1;
                }
                { char lb[64]; int n2 = wsprintfA(lb, "[tower] MACES armed\r\n"); wlog(lb, n2); }
            }
        }
    }
    if (my_stricmp((const char *)b, "N:MACE") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_MACE))) {
            int count = *(int *)((char *)ext + UNI_MACE_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
            if (data && !IsBadReadPtr(data, count * 4)) {
                int mi;
                for (mi = 0; mi < count; mi++) {
                    int item = data[mi];
                    float x, y, z;
                    int ball;
                    if (!gm_item_pos(item, &x, &y, &z)) continue;
                    if (IsBadReadPtr((void *)item, 0x10F8)) continue;
                    if (*(int *)(item + 0x10E8) == 0x42A00000) continue;
                    if (*(int *)(item + 0x10F4) != 0) continue;
                    ball = gm_ball_near(board, x, y, z);
                    if (ball) {
                        unsigned *vtbl = *(unsigned **)ball;
                        if (vtbl && !IsBadReadPtr(vtbl, 0x40)) {
                            void (__attribute__((thiscall)) *fn)(int *) =
                                (void (__attribute__((thiscall)) *)(int *))vtbl[8];
                            if (fn && (int)fn >= 0x401000 && (int)fn < 0x4D0000) {
                                fn((int *)ball);
                                { char lb[64]; int n2 = wsprintfA(lb, "[tower] MACE break\r\n"); wlog(lb, n2); }
                            }
                        }
                        break;
                    }
                }
            }
        }
    }
}
static void __attribute__((thiscall)) text_render_impl(void* t) { (void)t; }
static void __attribute__((thiscall)) ball_bump_impl(void* t, void* a, void* b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) scene_end_impl(void* t) { (void)t; }
static void __attribute__((thiscall)) level_start_impl(void* t) { (void)t; }

static void* g_vtable[17] = {
    (void*)sc_dtor,            /* [0] */
    (void*)get_mod_name,       /* [1] */
    (void*)get_author,         /* [2] */
    (void*)get_version,        /* [3] */
    (void*)get_contributors,   /* [4] */
    (void*)init_impl,          /* [5] */
    (void*)ball_update_impl,   /* [6] */
    (void*)render_apply_impl,  /* [7] */
    (void*)button_toggle_impl, /* [8] */
    (void*)slider_change_impl, /* [9] */
    (void*)cycle_change_impl,  /* [10] */
    (void*)game_update_impl,   /* [11] */
    (void*)event_collide_impl, /* [12] */
    (void*)text_render_impl,   /* [13] */
    (void*)ball_bump_impl,     /* [14] */
    (void*)scene_end_impl,     /* [15] */
    (void*)level_start_impl,   /* [16] */
};

__declspec(dllexport) HamsterballAPI* CreateModInstance(void) {
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
