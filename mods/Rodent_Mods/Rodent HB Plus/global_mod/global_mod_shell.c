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
static void __attribute__((thiscall)) event_collide_impl(void* t, void* a, char* b) {
    (void)t;
    /* HB+ catapult diag (removable): prove the plate touch arrives. */
    if (a && b && !IsBadReadPtr(b, 16) && !IsBadReadPtr(a, 0x200)) {
        const char *n = (const char *)b;
        if ((n[0]=='E'||n[0]=='e') && n[1]==':' &&
            (n[2]=='C'||n[2]=='c') && (n[3]=='A'||n[3]=='a')) {
            static DWORD lastTouch = 0;
            DWORD now = GetTickCount();
            int i;
            for (i = 0; n[i] && i < 15; i++) ;
            if (i >= 14 && (n[2]=='C'||n[2]=='c')) {
                if (now - lastTouch > 5000) {
                    char lb[128];
                    int px = 0, py = 0, pz = 0;
                    lastTouch = now;
                    if (!IsBadReadPtr((void*)((char*)a + 0x164), 12)) {
                        px = (int)(*(float*)((char*)a + 0x164));
                        py = (int)(*(float*)((char*)a + 0x168));
                        pz = (int)(*(float*)((char*)a + 0x16C));
                    }
                    {
                        int n2 = wsprintfA(lb, "[cat] touch ball=%d,%d,%d\r\n", px, py, pz);
                        wlog(lb, n2);
                    }
                }
            }
        }
    }
    (void)a; (void)b;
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
