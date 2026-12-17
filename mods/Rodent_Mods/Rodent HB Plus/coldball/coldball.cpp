/*
 * coldball.cpp — a foundry brain: the coldball (HB+ MinGW, single file).
 *
 * Same S1 name (COLDBALL, COLDBALL1..), same body (size 35, chase/home
 * huge, ice tint + cold-blue emission), same behavior — but the foundry
 * owns spawning and looks while this DLL only hands over the body
 * definition plus the tick function.
 *
 * Behavior (8-ball states: patrol / chase / return):
 * - Patrol: circles HOME at SPIN_CIRCLE (45); chase trigger 300.
 * - Chase: hamster within 300 and separation passed -> CHASE huge,
 *   relentless until contact (retriggerable mid-return, away from home).
 * - Return: on touch (dist < r1+r2+4): bus temp.chill=1 + temp.freeze=2,
 *   CHASE back to 0 (circles again). Trigger stays live mid-return
 *   (follows the ball, not home) after a 1s separation gap so the same
 *   touch can't instant-retrigger; native gets TRIGGER back after 3s.
 * - Aura: within 200u, bus temp.cool = 1-dist/200 per ball (single 0 on
 *   exit so it never stomps other drivers).
 * - Speed cap 45 (~0.75x a normal badball): order-safe trim, never
 *   compounds. (SUSPECT: trims +0x17C accel/steering scratch, not
 *   velocity — likely no-ops; needs a diag run to confirm.)
 *
 * Registration runs in init AND retries in game_update: mod init order
 * isn't guaranteed, so the first one to load just retries until the
 * foundry is there.
 *
 * Requires: badball_foundry.dll. No .ball file (body defined in code).
 * Log: coldball.log next to this DLL. INIT first, edges only.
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
#define BALL_RADIUS             0x284

#define BB_HOME_I               0x318
#define BB_CHASE_I              0x31B
#define BB_SPIN_I               0x31F
#define BB_GATE_I               0x31D

#define BADBALL_VTABLE          0x4CF3A0

#define COLD_MAX                8
#define COLD_MAXSPEED           45.0f
#define AURA_RADIUS             200.0f
#define TOUCH_PAD               4.0f
#define FREEZE_SECS             2.0f
#define CHASE_TRIGGER           300.0f
#define SPIN_CIRCLE             45.0f
#define CHASE_HUGE              4000000.0f
#define COOLDOWN_TICKS          180
#define SEPARATION_TICKS        60

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;
static int g_registered = 0;
static char g_logPath[260];

/* per-ball cold state, keyed by ball pointer */
#define COLD_PATROL 0
#define COLD_CHASE  1
typedef struct {
    int ball;
    int state;          /* PATROL=circle home, CHASE=relentless */
    int cooldownUntil;  /* return window: tick when native gets TRIGGER back */
    int noTouchUntil;   /* separation gap: same touch can't instant-retrigger */
    int tuned;          /* SPIN + TRIGGER written once at birth */
    int coolActive;   /* we currently hold temp.cool for this ball */
} cold_t;
static cold_t g_colds[COLD_MAX];
static int g_lastTick = -1;

static void clog(const char* msg, int len) {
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

static void log1(const char* tag, int a) {
    char b[80];
    int n = wsprintfA(b, "[coldball] %s %d\r\n", tag, a);
    clog(b, n);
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

/* Claim a state slot by ball pointer (0 = none free). */
static cold_t* cold_slot(int ball) {
    int i, free_i = -1;
    for (i = 0; i < COLD_MAX; i++) {
        if (g_colds[i].ball == ball) return &g_colds[i];
        if (!g_colds[i].ball && free_i < 0) free_i = i;
    }
    if (free_i >= 0) {
        g_colds[free_i].ball = ball;
        g_colds[free_i].state = COLD_PATROL;
        g_colds[free_i].cooldownUntil = 0;
        g_colds[free_i].noTouchUntil = 0;
        g_colds[free_i].tuned = 0;
        g_colds[free_i].coolActive = 0;
        return &g_colds[free_i];
    }
    return NULL;
}

/* New board (foundry tick restarts at 0): exit-0 owed notes, drop all. */
static void cold_clear(void) {
    int i;
    for (i = 0; i < COLD_MAX; i++) {
        if (g_colds[i].ball && g_colds[i].coolActive && g_bus)
            hbus_set(g_bus, "temp.cool", 0.0f);
        g_colds[i].ball = 0;
        g_colds[i].state = COLD_PATROL;
        g_colds[i].cooldownUntil = 0;
        g_colds[i].noTouchUntil = 0;
        g_colds[i].tuned = 0;
        g_colds[i].coolActive = 0;
    }
    g_lastTick = -1;
}

static float ball_speed(int bb) {
    float vx, vy, vz;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)(bb + BALL_VEL_X), 12)) return 0.0f;
    vx = *(float*)(bb + BALL_VEL_X);
    vy = *(float*)(bb + BALL_VEL_Y);
    vz = *(float*)(bb + BALL_VEL_Z);
    if (vx != vx || vy != vy || vz != vz) return 0.0f;
    if (vx > 10000.0f || vx < -10000.0f) return 0.0f;
    if (vy > 10000.0f || vy < -10000.0f) return 0.0f;
    if (vz > 10000.0f || vz < -10000.0f) return 0.0f;
    return fsqrtf(vx * vx + vy * vy + vz * vz);
}

static float ball_dist(int a, int b) {
    float dx, dy, dz;
    if (!valid_ptr(a) || !valid_ptr(b)) return 1e9f;
    if (IsBadReadPtr((void*)(a + BALL_POS_X), 12)) return 1e9f;
    if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) return 1e9f;
    dx = *(float*)(a + BALL_POS_X) - *(float*)(b + BALL_POS_X);
    dy = *(float*)(a + BALL_POS_Y) - *(float*)(b + BALL_POS_Y);
    dz = *(float*)(a + BALL_POS_Z) - *(float*)(b + BALL_POS_Z);
    if (dx != dx || dy != dy || dz != dz) return 1e9f;
    return fsqrtf(dx * dx + dy * dy + dz * dz);
}

static float ball_radius(int bb) {
    float r;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)(bb + BALL_RADIUS), 4)) return 35.0f;
    r = *(float*)(bb + BALL_RADIUS);
    if (r != r || r < 1.0f || r > 200.0f) return 35.0f;
    return r;
}

/* ---- the brain: patrol / chase / return, cool aura, 45 speed cap ---- */
static void __cdecl cold_tick(foundry_ctx_t* c) {
    int bb, player, tick;
    float d;
    cold_t* st;
    int* b;
    if (!c) return;
    bb = c->ball;
    player = c->player;
    tick = c->tick;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return;
    if (*(int*)bb != BADBALL_VTABLE) return;
    if (!valid_ptr(player) || IsBadReadPtr((void*)player, 0xD00)) return;
    if (tick < g_lastTick) cold_clear();  /* new board: tick restarted */
    g_lastTick = tick;
    st = cold_slot(bb);
    if (!st) return;
    b = (int*)bb;

    /* One-time tune: circle distance + chase trigger (foundry spawns huge/0). */
    if (!st->tuned) {
        float sp = SPIN_CIRCLE, tg = CHASE_TRIGGER;
        if (!IsBadReadPtr((void*)(bb + BB_SPIN_I * 4), 4))
            nc_memcpy(&b[BB_SPIN_I], &sp, 4);
        if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4))
            nc_memcpy(&b[BB_CHASE_I], &tg, 4);
        st->tuned = 1;
        st->state = COLD_PATROL;
        st->cooldownUntil = 0;
    }

    d = ball_dist(bb, player);

    /* Aura: cool while near, single 0 on exit. */
    if (g_bus) {
        if (d < AURA_RADIUS && d < 1e9f) {
            hbus_set(g_bus, "temp.cool", 1.0f - d / AURA_RADIUS);
            st->coolActive = 1;
        } else if (st->coolActive) {
            hbus_set(g_bus, "temp.cool", 0.0f);
            st->coolActive = 0;
        }
    }

    /* 8-ball states: patrol circles, chase is relentless, touch returns. */
    if (st->state == COLD_PATROL) {
        if (tick >= st->cooldownUntil) {
            /* return window over: hand native the trigger (touch parked it at 0) */
            if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)
                && b[BB_CHASE_I] == 0) {
                float tg = CHASE_TRIGGER;
                nc_memcpy(&b[BB_CHASE_I], &tg, 4);
            }
        }
        /* trigger follows the ball, not home: live even mid-return,
         * once the separation gap has passed */
        if (tick >= st->noTouchUntil && d < CHASE_TRIGGER) {
            float huge = CHASE_HUGE;
            if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4))
                nc_memcpy(&b[BB_CHASE_I], &huge, 4);
            st->state = COLD_CHASE;
            log1("CHASE relentless", bb & 0xFFFF);
        }
    } else {
        /* CHASE: closing until contact, then back to circling. */
        float rr = ball_radius(bb) + ball_radius(player) + TOUCH_PAD;
        if (d < rr) {
            float z = 0.0f;
            if (g_bus) {
                hbus_set(g_bus, "temp.chill", 1.0f);
                hbus_set(g_bus, "temp.freeze", FREEZE_SECS);
            }
            if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4))
                nc_memcpy(&b[BB_CHASE_I], &z, 4);
            st->state = COLD_PATROL;
            st->cooldownUntil = tick + COOLDOWN_TICKS;
            st->noTouchUntil = tick + SEPARATION_TICKS;
            log1("TOUCH return 3s", bb & 0xFFFF);
        }
    }

    /* 0.75x: order-safe speed cap (never compounds, only trims). */
    {
        float s = ball_speed(bb);
        if (s > COLD_MAXSPEED && s < 10000.0f) {
            float k = COLD_MAXSPEED / s;
            float vx, vy, vz;
            vx = *(float*)(bb + BALL_VEL_X) * k;
            vy = *(float*)(bb + BALL_VEL_Y) * k;
            vz = *(float*)(bb + BALL_VEL_Z) * k;
            nc_memcpy((void*)(bb + BALL_VEL_X), &vx, 4);
            nc_memcpy((void*)(bb + BALL_VEL_Y), &vy, 4);
            nc_memcpy((void*)(bb + BALL_VEL_Z), &vz, 4);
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
        foundry_body_t bd;
        nc_memset(&bd, 0, sizeof(bd));
        bd.name[0]='C'; bd.name[1]='O'; bd.name[2]='L'; bd.name[3]='D';
        bd.name[4]='B'; bd.name[5]='A'; bd.name[6]='L'; bd.name[7]='L';
        bd.name[8]=0;
        bd.radius = 35.0f;
        bd.tint[0]=0.70f; bd.tint[1]=0.85f; bd.tint[2]=1.00f;
        bd.emi[0]=0.60f; bd.emi[1]=0.85f; bd.emi[2]=1.00f;
        bd.emi_on = 1;
        bd.mesh[0]='8'; bd.mesh[1]='b'; bd.mesh[2]='a';
        bd.mesh[3]='l'; bd.mesh[4]='l'; bd.mesh[5]=0;
        def(&bd);
    }
    reg = (foundry_register_fn)GetProcAddress(h, "Foundry_RegisterBrain");
    if (!reg) return;
    if (reg("COLDBALL", cold_tick, NULL)) {
        g_registered = 1;
        clog("[coldball] brain registered for COLDBALL\r\n", 42);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall cd_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Coldball"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    dll_dir_plus(g_logPath, sizeof(g_logPath), "coldball.log");
    clog("[coldball] INIT log=coldball.log brain for foundry COLDBALL\r\n", 61);
    try_register();
}

static void __thiscall game_update_impl(void*) {
    int app, board, i;
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        clog("[coldball] installed (brain only, no spawn/scan)\r\n", 50);
    }
    try_register();
    if (!g_registered) return;
    /* keep state table fresh: drop dead balls so slots recycle */
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;
    for (i = 0; i < COLD_MAX; i++) {
        int b = g_colds[i].ball;
        if (b && (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00))) {
            if (g_colds[i].coolActive && g_bus)
                hbus_set(g_bus, "temp.cool", 0.0f);
            g_colds[i].ball = 0;
            g_colds[i].state = COLD_PATROL;
            g_colds[i].cooldownUntil = 0;
            g_colds[i].noTouchUntil = 0;
            g_colds[i].tuned = 0;
            g_colds[i].coolActive = 0;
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
static void __thiscall scene_end_impl(void*) { cold_clear(); }
static void __thiscall level_start_impl(void*) { cold_clear(); }

static void* g_vtable[17] = {
    (void*)cd_dtor,            // [0]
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
