/*
 * runaway.cpp — a foundry brain: the ball that flees the player (HB+ MinGW).
 *
 * The foundry does the spawning (runaway.ball, S1: RUNAWAY+N); this mod
 * only hands over the motion, registered by type name. No S1 scanning,
 * no spawning, no looks here.
 *
 * Motion: XZ-plane flee. Each tick it nudges velocity away from the player
 * and clamps total speed, so the engine still owns integration and the
 * nudge can never compound past the cap. Plus a bus note runaway.near =
 * 1-dist/300 while close (single 0 on exit, per ball).
 *
 * Registration runs in init AND retries in game_update: mod init order
 * isn't guaranteed, so the first one to load just retries until the
 * foundry is there.
 *
 * Requires: badball_foundry.dll + runaway.ball in its balls/.
 * Log: runaway.log next to this DLL. INIT first, edges only.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"
#include "foundry_api.h"

/* ---- exe addresses / board+ball offsets (LFL-verified) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874

#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C
#define BALL_VEL_X              0x17C
#define BALL_VEL_Y              0x180
#define BALL_VEL_Z              0x184

#define BB_CHASE_I              0x31B

#define RUNAWAY_NUDGE           6.0f
#define RUNAWAY_MAXSPEED        70.0f
#define RUNAWAY_NEAR            300.0f
#define RUNAWAY_MAXTRACKED      8

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;
static int g_registered = 0;
static char g_logPath[260];

/* per-ball near-note state (exit-0 without stomping) */
static int g_trkBall[RUNAWAY_MAXTRACKED];
static int g_trkActive[RUNAWAY_MAXTRACKED];

static void rlog(const char* msg, int len) {
    HANDLE h;
    DWORD w = 0;
    if (!g_logPath[0] || !msg || len <= 0) return;
    h = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static float fsqrtf(float x) {
    float r;
    __asm__ ("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

static void dll_dir_plus(char* out, int outsz, const char* tail) {
    char path[260];
    int i, last = -1, n;
    HMODULE h = nc_module();
    out[0] = 0;
    if (!h || outsz < 16 || !tail) return;
    if (!GetModuleFileNameA(h, path, sizeof(path) - 1)) return;
    path[sizeof(path) - 1] = 0;
    for (i = 0; path[i]; i++) if (path[i] == '\\' || path[i] == '/') last = i;
    n = 0;
    for (i = 0; i <= last && n < outsz - 1; i++) out[n++] = path[i];
    for (i = 0; tail[i] && n < outsz - 1; i++) out[n++] = tail[i];
    out[n] = 0;
}

static int get_app_raw(void) {
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    return app;
}

static int profile_board(int app) {
    int profile, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4)) return 0;
    board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    return board;
}

/* Claim/release a tracking slot by ball pointer. */
static int trk_find(int ball) {
    int i, free_i = -1;
    for (i = 0; i < RUNAWAY_MAXTRACKED; i++) {
        if (g_trkBall[i] == ball) return i;
        if (!g_trkBall[i] && free_i < 0) free_i = i;
    }
    if (free_i >= 0) { g_trkBall[free_i] = ball; g_trkActive[free_i] = 0; }
    return free_i;
}

/* Drop all tracked balls; write exit-0 for any owed note first. */
static void trk_clear(void) {
    int i;
    for (i = 0; i < RUNAWAY_MAXTRACKED; i++) {
        if (g_trkBall[i] && g_trkActive[i] && g_bus)
            hbus_set(g_bus, "runaway.near", 0.0f);
        g_trkBall[i] = 0;
        g_trkActive[i] = 0;
    }
}

/* ---- the brain: flee on XZ, clamp speed, near-note with exit-0 ---- */
static void __cdecl runaway_tick(foundry_ctx_t* c) {
    int bb, player;
    float dx, dz, d, nx, nz, vx, vy, vz, s;
    int ti;
    if (!c) return;
    bb = c->ball;
    player = c->player;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return;
    if (!valid_ptr(player) || IsBadReadPtr((void*)player, 0xD00)) return;
    if (IsBadReadPtr((void*)(bb + BALL_POS_X), 12)) return;
    if (IsBadReadPtr((void*)(player + BALL_POS_X), 12)) return;
    if (IsBadReadPtr((void*)(bb + BALL_VEL_X), 12)) return;
    /* The brain owns chase: park it at HOME, never native-chase. */
    if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)) {
        if (*(int*)(bb + BB_CHASE_I * 4)) *(int*)(bb + BB_CHASE_I * 4) = 0;
    }
    dx = *(float*)(bb + BALL_POS_X) - *(float*)(player + BALL_POS_X);
    dz = *(float*)(bb + BALL_POS_Z) - *(float*)(player + BALL_POS_Z);
    if (dx != dx || dz != dz) return;
    d = fsqrtf(dx * dx + dz * dz);
    if (d < 1.0f || d > 1e9f) return;
    nx = dx / d;
    nz = dz / d;

    /* nudge away, then clamp: bounded no matter what the engine adds */
    vx = *(float*)(bb + BALL_VEL_X) + nx * RUNAWAY_NUDGE;
    vy = *(float*)(bb + BALL_VEL_Y);
    vz = *(float*)(bb + BALL_VEL_Z) + nz * RUNAWAY_NUDGE;
    if (vx != vx || vy != vy || vz != vz) return;
    s = fsqrtf(vx * vx + vy * vy + vz * vz);
    if (s != s) return;
    if (s > RUNAWAY_MAXSPEED && s < 10000.0f) {
        float k = RUNAWAY_MAXSPEED / s;
        vx *= k; vy *= k; vz *= k;
    }
    nc_memcpy((void*)(bb + BALL_VEL_X), &vx, 4);
    nc_memcpy((void*)(bb + BALL_VEL_Y), &vy, 4);
    nc_memcpy((void*)(bb + BALL_VEL_Z), &vz, 4);

    /* near-note with per-ball exit-0 */
    ti = trk_find(bb);
    if (ti >= 0 && g_bus) {
        if (d < RUNAWAY_NEAR) {
            hbus_set(g_bus, "runaway.near", 1.0f - d / RUNAWAY_NEAR);
            g_trkActive[ti] = 1;
        } else if (g_trkActive[ti]) {
            hbus_set(g_bus, "runaway.near", 0.0f);
            g_trkActive[ti] = 0;
        }
    }
}

/* Registration: init order isn't guaranteed, so retry until it sticks. */
static void try_register(void) {
    HMODULE h;
    foundry_version_fn ver;
    foundry_register_fn reg;
    foundry_body_fn def;
    if (g_registered) return;
    h = GetModuleHandleA("badball_foundry.dll");
    if (!h) return;
    ver = (foundry_version_fn)GetProcAddress(h, "Foundry_Version");
    if (!ver || ver() < 3 || ver() > 4) return;
    /* Body first (self-describing: no .ball file), then the brain. */
    def = (foundry_body_fn)GetProcAddress(h, "Foundry_DefineBody");
    if (def) {
        foundry_body_t b;
        nc_memset(&b, 0, sizeof(b));
        b.name[0]='R'; b.name[1]='U'; b.name[2]='N'; b.name[3]='A';
        b.name[4]='W'; b.name[5]='A'; b.name[6]='Y'; b.name[7]=0;
        b.radius = 26.0f;
        b.tint[0]=0.7f; b.tint[1]=1.0f; b.tint[2]=0.7f;
        b.emi[0]=0.2f; b.emi[1]=0.6f; b.emi[2]=0.2f;
        b.emi_on = 1;
        b.mesh[0]='8'; b.mesh[1]='b'; b.mesh[2]='a';
        b.mesh[3]='l'; b.mesh[4]='l'; b.mesh[5]=0;
        def(&b);
    }
    reg = (foundry_register_fn)GetProcAddress(h, "Foundry_RegisterBrain");
    if (!reg) return;
    if (reg("RUNAWAY", runaway_tick, NULL)) {
        g_registered = 1;
        rlog("[runaway] brain registered for RUNAWAY\r\n", 40);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall rw_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Runaway"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    dll_dir_plus(g_logPath, sizeof(g_logPath), "runaway.log");
    rlog("[runaway] INIT log=runaway.log brain for foundry RUNAWAY\r\n", 58);
    try_register();
}

static void __thiscall game_update_impl(void*) {
    int app, board, i;
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        rlog("[runaway] installed (brain only, no spawn/scan)\r\n", 47);
    }
    try_register();
    if (!g_registered) return;
    /* keep tracking table fresh: drop dead balls so slots recycle */
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;
    for (i = 0; i < RUNAWAY_MAXTRACKED; i++) {
        int b = g_trkBall[i];
        if (b && (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00))) {
            if (g_trkActive[i] && g_bus)
                hbus_set(g_bus, "runaway.near", 0.0f);
            g_trkBall[i] = 0;
            g_trkActive[i] = 0;
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { trk_clear(); }
static void __thiscall level_start_impl(void*) { trk_clear(); }

static void* g_vtable[17] = {
    (void*)rw_dtor,            // [0]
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
