/*
 * size_carry.cpp — HamsterBus size carry as a standalone HB+ mod (MinGW).
 *
 * Port of the bass-proxy size_carry v07 (RodentRacer, _WIP size_carry).
 * The original stays as is.
 *
 * If the ball finishes a level shrunken (or grown), the next race starts
 * at that same size instead of the default. Save-at-win, restore-at-spawn.
 *
 * HB+ differences from the bass original:
 *   - No BASS proxy, no thread, no .text frame hook (0x46C1F1) and no
 *     dispatcher detour (0x40C5D0). The state machine runs from
 *     onGameUpdate: goal-flag edge (board+0xCD0 0->1) + board-ptr change.
 *   - The saved size lives as a sticky note on the shared board
 *     (size.radius) with a size.ready doorbell rung after the note is
 *     written. save_keeper persists it to savegame.txt for free, so there
 *     is no private .txt file and no carry code in this mod's disk path.
 *   - Single-use: the next level start writes the note back, then sets
 *     the note to 0. With nothing saved the mod does nothing.
 *
 * Log: size_carry.log (game dir). INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- exe addresses / offsets (from size_carry v07, verified there) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define BOARD_BALLDATA          0x2DE0
#define BOARD_GOAL_REACHED      0xCD0

#define BALL_RADIUS             0x284
#define BALL_SPEEDMULT          0x188

#define RADIUS_MIN              1.0f
#define RADIUS_MAX              100.0f

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

/* Per-board latches (report-once state; reset on race_reset/level change). */
static int g_lastBoard = 0;
static int g_restored = 0;
static int g_prevGoal = 0;
static int g_savedThisBoard = 0;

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

/* Raw ball pointer from the board's ball list (same chain as v07). */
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

/* int-only log helpers (wsprintfA has no float support). radius*100. */
static void log_save(int r100)
{
    char lbuf[64];
    int n = wsprintfA(lbuf, "[carry] SAVE radius100=%d\r\n", r100);
    wlog(lbuf, n);
}

static void log_restore(int r100, int s100)
{
    char lbuf[80];
    int n = wsprintfA(lbuf, "[carry] RESTORE radius100=%d speed100=%d\r\n", r100, s100);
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
    n = wsprintfA(lbuf, "[carry] reset (%s)\r\n", why);
    wlog(lbuf, n);
}

static void one_shot_install(void)
{
    if (g_installed) return;
    g_installed = 1;
    wlog("[carry] installed (poll-only, no .text patches)\r\n", 47);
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
    wlog("[BUS] log=size_carry.log carry HB+ v1\r\n", 38);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        wlog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    int app, board, ball;
    float note = 0.0f;
    if (!g_api || !g_bus) return;
    one_shot_install();

    /* New-level shout: drop per-race latches (backstop: level_start/scene_end). */
    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        reset_race_latches("race_reset");
    if (hbus_poll(g_bus, "sys.warp", &c_warp)) {
        /* Warp loads a fresh level; re-arm restore for the incoming board. */
        g_restored = 0;
        g_prevGoal = 0;
        wlog("[carry] warp seen, restore re-armed\r\n", 38);
    }

    app = get_app_raw();
    if (!app) return;
    if (app_quitting(app)) return;
    board = profile_board(app);
    if (!board) return;
    if (board_paused(board)) return;

    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_restored = 0;
        g_prevGoal = 0;
        g_savedThisBoard = 0;
    }

    ball = live_ball(board);
    {
        int g = goal_flag(board);

        /* Save: goal-flag 0->1 edge, once per board, ball must be live. */
        if (g && !g_prevGoal && !g_savedThisBoard) {
            if (!ball) {
                log_skip("goal, no ball");
            } else {
                float r = *(float*)((char*)ball + BALL_RADIUS);
                if (r >= RADIUS_MIN && r <= RADIUS_MAX) {
                    int r100 = (int)(r * 100.0f);
                    hbus_set(g_bus, "size.radius", r);
                    hbus_ring(g_bus, "size.ready");
                    g_savedThisBoard = 1;
                    log_save(r100);
                } else {
                    log_skip("radius range");
                }
            }
        }
        g_prevGoal = g;
    }

    /* Restore: first live tick of a new board consumes a pending save once. */
    if (!g_restored && ball) {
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
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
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
