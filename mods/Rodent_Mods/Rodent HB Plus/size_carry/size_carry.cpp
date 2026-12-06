/*
 * size_carry.cpp — HamsterBus size carry as a standalone HB+ mod (MinGW).
 *
 * Port of the bass-proxy size_carry v07 (RodentRacer, _WIP size_carry).
 * The original stays as is.
 *
 * Remembers across levels (v2):
 *   size.radius — ball size (save-at-win/warp, restore-at-spawn, single-use)
 *   lights.off  — 1 when the level's light was off, else 0
 *
 * Save triggers (either one memorizes):
 *   - the loader's N:GOAL touch report (exact touching ball, so with two
 *     balls live the finisher's size wins, not whoever is first in a list)
 *   - the board's own "you finished" flag edge (board+0xCD0 0->1, fallback)
 *   - sys.warp (a warp just loaded a new level: the previous board's last
 *     seen size is committed, so warp keeps your size too)
 * No doorbells rung by this mod: just sticky notes. save_keeper persists
 * both notes to savegame.txt for free, so a carry survives reboots.
 *
 * No .text patches at all — pure onGameUpdate polling. Pause
 * (board+0x874) and quit (App+0x159) gated. Truthful-moment rule: a touch
 * recorded after the results screen is already up is stale and stays silent.
 *
 * Log: size_carry.log (game dir). INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- exe addresses / offsets (v07 + goal_guard + Light_Platforms) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159
#define APP_RESULTS_FLAG        0x5F0

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define BOARD_BALLDATA          0x2DE0
#define BOARD_GOAL_REACHED      0xCD0
#define BOARD_LIGHT_P0          0x436C

#define LIGHT_VISIBLE           0x88

#define BALL_PID                0x18
#define BALL_RADIUS             0x284
#define BALL_SPEEDMULT          0x188
#define BALL_TAG                0x2CD

#define RADIUS_MIN              1.0f
#define RADIUS_MAX              100.0f

#define STASH_WARP_WINDOW_MS    60000

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

/* Per-board latches (reset on race_reset / level / scene / board change). */
static int g_lastBoard = 0;
static int g_restored = 0;
static int g_prevGoal = 0;
static int g_savedThisBoard = 0;
static int g_lightsApplied = 0;
static int g_lightsTries = 0;

/* N:GOAL toucher identity from the loader's touch report (exact ball). */
static int g_touchSeen = 0;
static int g_touchLogged = 0;
static int g_touchPid = 0;
static int g_touchTag = 0;

/* Board-exit stash (for the warp path: previous board's last seen state). */
static int g_exitValid = 0;
static float g_exitSize = 0.0f;
static int g_exitLight = 0;
static DWORD g_exitTick = 0;

/* Rolling shadow of the current board (committed to the stash on change). */
static float g_shadowSize = 0.0f;
static int g_shadowLight = 0;

static LONG c_reset = 0;
static LONG c_warp = 0;

static void wlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("size_carry.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static int get_app_raw(void)
{
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    return app;
}

static int profile_board(int app)
{
    int profile, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4)) return 0;
    board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    return board;
}

static int board_paused(int board)
{
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return 0;
    return *((unsigned char*)((char*)board + BOARD_PAUSED_FLAG)) != 0;
}

static int app_quitting(int app)
{
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return 0;
    return *((unsigned char*)((char*)app + APP_QUIT_FLAG)) != 0;
}

static int results_showing(int app)
{
    if (IsBadReadPtr((void*)(app + APP_RESULTS_FLAG), 1)) return 0;
    return *((unsigned char*)((char*)app + APP_RESULTS_FLAG)) != 0;
}

static int live_ball(int board)
{
    int ballData, ball;
    if (IsBadReadPtr((void*)(board + BOARD_BALLDATA), 4)) return 0;
    ballData = *(int*)((char*)board + BOARD_BALLDATA);
    if (!valid_ptr(ballData) || IsBadReadPtr((void*)ballData, 4)) return 0;
    ball = *(int*)ballData;
    if (!valid_ptr(ball) || IsBadReadPtr((void*)ball, BALL_RADIUS + 4)) return 0;
    return ball;
}

static int goal_flag(int board)
{
    if (IsBadReadPtr((void*)(board + BOARD_GOAL_REACHED), 1)) return 0;
    return *((unsigned char*)((char*)board + BOARD_GOAL_REACHED)) != 0;
}

/* Player-0 light object (first entry; party seats beyond P0 not carried). */
static int light_obj(int board)
{
    int light;
    if (IsBadReadPtr((void*)(board + BOARD_LIGHT_P0), 4)) return 0;
    light = *(int*)((char*)board + BOARD_LIGHT_P0);
    if (!valid_ptr(light) || IsBadReadPtr((void*)light, LIGHT_VISIBLE + 1)) return 0;
    return light;
}

/* 1 = lights off, 0 = on, -1 = no light object here (leave the note alone). */
static int read_lights_off(int board)
{
    int light = light_obj(board);
    if (!light) return -1;
    return *((unsigned char*)((char*)light + LIGHT_VISIBLE)) == 0 ? 1 : 0;
}

/* Ball identity: (player index, tag byte). Unique across player + twin. */
static int ball_identity(int ball, int *pid, int *tag)
{
    if (!valid_ptr(ball) || IsBadReadPtr((void*)ball, 0xD00)) return 0;
    if (IsBadReadPtr((void*)(ball + BALL_PID), 4)) return 0;
    if (IsBadReadPtr((void*)(ball + BALL_TAG), 1)) return 0;
    *pid = *(int*)((char*)ball + BALL_PID);
    *tag = *((unsigned char*)((char*)ball + BALL_TAG));
    return 1;
}

/* Find the live ball matching an identity. 0 = gone. */
static int find_ball(int board, void *api, int pid, int tag)
{
    (void)board;
    {
        HBPlusAPI hb;
        Ball *p;
        size_t m = 0, k;
        Ball **list;
        hb.ptr = api;
        p = hb.GetPlayer();
        if (p && !IsBadReadPtr(p, 0xD00)) {
            int ip = 0, it = 0;
            if (ball_identity((int)p, &ip, &it) && ip == pid && it == tag)
                return (int)p;
        }
        list = hb.GetEnemies(&m);
        if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
            for (k = 0; k < m; k++) {
                int b = (int)list[k];
                int ip = 0, it = 0;
                if (ball_identity(b, &ip, &it) && ip == pid && it == tag)
                    return b;
            }
        }
    }
    return 0;
}

/* int-only log helpers (wsprintfA has no float support). x100 = hundredths. */
static void log_save(int r100, int off, const char *how)
{
    char lbuf[96];
    int n = wsprintfA(lbuf, "[carry] SAVE radius100=%d lightsOff=%d (%s)\r\n",
        r100, off, how);
    wlog(lbuf, n);
}

static void log_restore(int r100, int s100)
{
    char lbuf[80];
    int n = wsprintfA(lbuf, "[carry] RESTORE radius100=%d speed100=%d\r\n", r100, s100);
    wlog(lbuf, n);
}

static void log_lights(int off)
{
    char lbuf[64];
    int n = wsprintfA(lbuf, "[carry] lights restored off=%d\r\n", off);
    wlog(lbuf, n);
}

static void log_skip(const char *why)
{
    char lbuf[64];
    int n = wsprintfA(lbuf, "[carry] skip (%s)\r\n", why);
    wlog(lbuf, n);
}

static void reset_race_latches(const char *why)
{
    char lbuf[64];
    int n;
    g_restored = 0;
    g_prevGoal = 0;
    g_savedThisBoard = 0;
    g_touchSeen = 0;
    g_touchLogged = 0;
    g_lightsApplied = 0;
    g_lightsTries = 0;
    n = wsprintfA(lbuf, "[carry] reset (%s)\r\n", why);
    wlog(lbuf, n);
}

static void one_shot_install(void)
{
    if (g_installed) return;
    g_installed = 1;
    wlog("[carry] installed (poll-only, no .text patches)\r\n", 47);
}

/* Commit a finished/warped size + lights to the notes (single write). */
static void commit_notes(float radius, int lightsOff, const char *how)
{
    int r100;
    if (radius < RADIUS_MIN || radius > RADIUS_MAX) {
        log_skip("radius range");
        return;
    }
    r100 = (int)(radius * 100.0f);
    hbus_set(g_bus, "size.radius", radius);
    if (lightsOff >= 0)
        hbus_set(g_bus, "lights.off", lightsOff ? 1.0f : 0.0f);
    g_savedThisBoard = 1;
    log_save(r100, lightsOff < 0 ? -1 : lightsOff, how);
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Size Carry"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    wlog("[BUS] log=size_carry.log carry HB+ v2\r\n", 38);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        wlog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    int app, board, ball;
    if (!g_api || !g_bus) return;
    one_shot_install();
    hb.ptr = g_api;

    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        reset_race_latches("race_reset");

    app = get_app_raw();
    if (!app) return;
    if (app_quitting(app)) return;
    board = profile_board(app);
    if (!board) return;
    if (board_paused(board)) return;

    /* New board: stash the previous board's last seen state for the
     * warp path, then re-arm per-board flags. Stale stashes die by age. */
    if (board != g_lastBoard) {
        if (g_lastBoard != 0) {
            g_exitSize = g_shadowSize;
            g_exitLight = g_shadowLight;
            g_exitTick = GetTickCount();
            g_exitValid = 1;
        }
        g_lastBoard = board;
        g_restored = 0;
        g_prevGoal = 0;
        g_savedThisBoard = 0;
        g_touchSeen = 0;
        g_touchLogged = 0;
        g_lightsApplied = 0;
        g_lightsTries = 0;
    }

    /* Warp path: sys.warp rings after the new level loads. Commit the
     * previous board's stashed size (old stashes past the window die). */
    if (hbus_poll(g_bus, "sys.warp", &c_warp)) {
        if (g_exitValid && (GetTickCount() - g_exitTick) < STASH_WARP_WINDOW_MS) {
            g_exitValid = 0;
            if (!g_savedThisBoard)
                commit_notes(g_exitSize, g_exitLight, "warp");
        } else {
            g_exitValid = 0;
            log_skip("warp, stale stash");
        }
    }

    ball = live_ball(board);
    {
        int g = goal_flag(board);

        /* Finish path: goal-flag 0->1 edge, once per board. */
        if (g && !g_prevGoal && !g_savedThisBoard) {
            if (results_showing(app)) {
                log_skip("after results");
            } else if (!ball) {
                log_skip("goal, no ball");
            } else {
                /* Prefer the exact toucher when two balls are live;
                 * otherwise whoever is live (same as v07 with one ball). */
                int use = 0;
                const char *how = "goal";
                if (g_touchSeen) {
                    use = find_ball(board, g_api, g_touchPid, g_touchTag);
                    if (use) how = "goal-touch";
                }
                if (!use) use = ball;
                {
                    float r = *(float*)((char*)use + BALL_RADIUS);
                    int off = read_lights_off(board);
                    commit_notes(r, off, how);
                }
            }
        }
        g_prevGoal = g;
    }

    /* Level-build path: first live tick writes the carried size + lights. */
    if (ball) {
        float note = 0.0f;
        if (!g_restored) {
            g_restored = 1;
            if (hbus_get(g_bus, "size.radius", &note) && note >= RADIUS_MIN && note <= RADIUS_MAX) {
                float spd = (note < 26.0f) ? 2.5f : 5.0f;
                int r100 = (int)(note * 100.0f);
                int s100 = (int)(spd * 100.0f);
                *(float*)((char*)ball + BALL_RADIUS) = note;
                *(float*)((char*)ball + BALL_SPEEDMULT) = spd;
                hbus_set(g_bus, "size.radius", 0.0f);
                log_restore(r100, s100);
            }
        }
        if (!g_lightsApplied && g_lightsTries < 300) {
            float off = 0.0f;
            g_lightsTries++;
            if (hbus_get(g_bus, "lights.off", &off) && off != 0.0f) {
                int light = light_obj(board);
                if (light) {
                    *((unsigned char*)((char*)light + LIGHT_VISIBLE)) = 0;
                    g_lightsApplied = 1;
                    log_lights(1);
                }
            } else {
                g_lightsApplied = 1;
            }
        }
    }

    /* Rolling shadow (after save/restore so it never feeds itself). */
    if (ball) {
        float r = *(float*)((char*)ball + BALL_RADIUS);
        if (r >= RADIUS_MIN && r <= RADIUS_MAX)
            g_shadowSize = r;
        {
            int off = read_lights_off(board);
            if (off >= 0) g_shadowLight = off;
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void* t, void* b, char* name) {
    int pid, tag;
    (void)t;
    if (!g_bus) return;
    if (!name || IsBadReadPtr(name, 6)) return;
    if (name[0] != 'N' || name[1] != ':' || name[2] != 'G' ||
        name[3] != 'O' || name[4] != 'A' || name[5] != 'L') return;
    if (!ball_identity((int)b, &pid, &tag)) return;
    g_touchPid = pid;
    g_touchTag = tag;
    g_touchSeen = 1;
    if (!g_touchLogged) {
        char lbuf[64];
        int n;
        g_touchLogged = 1;
        n = wsprintfA(lbuf, "[carry] touch pid=%d tag=%d\r\n", pid, tag);
        wlog(lbuf, n);
    }
}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { reset_race_latches("scene end"); }
static void __thiscall level_start_impl(void*) { reset_race_latches("level start"); }

static void* g_vtable[17] = {
    (void*)sc_dtor,            // [0]
    (void*)get_mod_name,       // [1]
    (void*)get_author,         // [2]
    (void*)get_version,        // [3]
    (void*)get_contributors,   // [4]
    (void*)init_impl,          // [5]
    (void*)ball_update_impl,   // [6]
    (void*)render_apply_impl,  // [7]
    (void*)button_toggle_impl, // [8]
    (void*)slider_change_impl, // [9]
    (void*)cycle_change_impl,  // [10]
    (void*)game_update_impl,   // [11]
    (void*)event_collide_impl, // [12]
    (void*)text_render_impl,   // [13]
    (void*)ball_bump_impl,     // [14]
    (void*)scene_end_impl,     // [15]
    (void*)level_start_impl,   // [16]
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
