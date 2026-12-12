/*
 * particle_fx_test.cpp — demo driver for particle_fx (HB+, MinGW).
 *
 * Four stations in a ring around the player ball:
 *   [1] 2D gold-spark bursts via ParticleFX_Spawn (kind=1 billboard)
 *   [2] 3D bell-shard bursts via ParticleFX_Spawn3D (Bell.MESH)
 *   [3] 2D Star.png emitter, fixed at the level start spot
 *   [4] 3D Bell.MESH emitter, following the player
 * The two emitters orbit the player (Move every tick); the bursts fire
 * at two other ring points every few seconds. Log edges only.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "particle_fx_api.h"

#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159
#define PROFILE_BOARD_PTR       0x0C
#define BOARD_PAUSED_FLAG       0x874
#define BOARD_BALL_LIST         0x29D4
#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C

#define RING_R                  150.0f
#define RING_UP                 60.0f
#define BURST_EVERY             150
#define TEST_LOG                "particle_fx_test.log"

static void* g_api = NULL;
static int g_lastBoard = 0;
static int g_tick = 0;
static char g_logPath[260];
static int g_setupDone = 0;
static int g_burstLog = 0;

/* resolved particle_fx exports */
static particle_spawn_fn pSpawn = 0;
static fx_emit_fn pEmit = 0;
static fx_move_fn pMove = 0;
static fx_kill_fn pKill = 0;
static fx_mesh_fn pMesh = 0;
static fx_spawn3d_fn pSpawn3D = 0;
static fx_emit3d_fn pEmit3D = 0;
static int g_gotFx = 0;

static int g_mid = 0;      /* Bell.MESH id */
static int g_emit2d = 0;   /* Star.png, fixed at start spot */
static int g_emit3d = 0;   /* Bell.MESH, follows player */
static int g_ringEm[12] = { 0 };  /* gold star ring around the ball */
static float g_orbit = 0.0f;
static float g_homeX, g_homeY, g_homeZ;

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static void tlog(const char* s) {
    HANDLE h;
    unsigned long w = 0;
    int n, i;
    char buf[256];
    for (n = 0; n < 255 && s[n]; n++) buf[n] = s[n];
    buf[n++] = '\r'; buf[n++] = '\n';
    h = CreateFileA(g_logPath, 0x40000000L, 0, 0, 4, 0, 0);
    if (h == (HANDLE)-1) return;
    SetFilePointer(h, 0, 0, 2);
    WriteFile(h, buf, (unsigned)n, &w, 0);
    CloseHandle(h);
    (void)i;
}

static int get_app_raw(void) {
    int app;
    HMODULE exe = GetModuleHandleA(NULL);
    if (!exe) return 0;
    if (IsBadReadPtr((void*)((char*)exe + (APP_PTR_VAL - 0x00400000)), 4))
        return 0;
    app = *(int*)((char*)exe + (APP_PTR_VAL - 0x00400000));
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x900)) return 0;
    return app;
}

static int profile_board(int app) {
    int prof, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    prof = *(int*)(app + APP_PROFILE_PTR);
    if (!valid_ptr(prof) || IsBadReadPtr((void*)prof, 0x200)) return 0;
    if (IsBadReadPtr((void*)(prof + PROFILE_BOARD_PTR), 4)) return 0;
    board = *(int*)(prof + PROFILE_BOARD_PTR);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    return board;
}

/* first ball in the board's 0x29D4 list, 0 = none */
static int player_ball(int board) {
    int cnt, items, b;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST), 0x410)) return 0;
    cnt = *(int*)(board + BOARD_BALL_LIST + 4);
    if (cnt < 1) return 0;
    items = *(int*)(board + BOARD_BALL_LIST + 0x40C);
    if (!valid_ptr(items) || IsBadReadPtr((void*)items, 4)) return 0;
    b = *(int*)items;
    if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0x200)) return 0;
    if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) return 0;
    return b;
}

static void resolve_fx(void) {
    HMODULE h;
    if (g_gotFx) return;
    h = GetModuleHandleA("particle_fx.dll");
    if (!h) return;
    pSpawn = (particle_spawn_fn)GetProcAddress(h, "ParticleFX_Spawn");
    pEmit = (fx_emit_fn)GetProcAddress(h, "ParticleFX_Emitter");
    pMove = (fx_move_fn)GetProcAddress(h, "ParticleFX_Move");
    pKill = (fx_kill_fn)GetProcAddress(h, "ParticleFX_Kill");
    pMesh = (fx_mesh_fn)GetProcAddress(h, "ParticleFX_Mesh");
    pSpawn3D = (fx_spawn3d_fn)GetProcAddress(h, "ParticleFX_Spawn3D");
    pEmit3D = (fx_emit3d_fn)GetProcAddress(h, "ParticleFX_Emitter3D");
    if (pSpawn && pEmit && pMove && pKill && pMesh && pSpawn3D && pEmit3D) {
        g_gotFx = 1;
        tlog("fx exports resolved");
    }
}

/* exact sin/cos via x87 (Taylor drifts light-years past ~1 rad) */
static void t_sincos(float a, float* s, float* c) {
    float fs = 0.0f, fc = 1.0f;
    __asm__ __volatile__(
        "flds %2\n\t"
        "fsincos\n\t"
        "fstps %0\n\t"
        "fstps %1\n\t"
        : "=m"(fc), "=m"(fs)
        : "m"(a));
    *s = fs; *c = fc;
}

/* wsprintfA is int-only: no floats in log lines, ever */
static void setup_board(int ball) {
    fx_emitter_t e;
    fx_emitter3d_t e3;
    int i;
    g_homeX = *(float*)(ball + BALL_POS_X);
    g_homeY = *(float*)(ball + BALL_POS_Y);
    g_homeZ = *(float*)(ball + BALL_POS_Z);
    g_mid = pMesh(0);  /* native TarBubble object: zero loader risk */
    if (!g_mid) { tlog("test native mesh failed"); return; }
    /* [3] 2D Star.png emitter, fixed at start spot */
    for (i = 0; i < (int)sizeof(e); i++) ((char*)&e)[i] = 0;
    e.max = 20; e.life = 45; e.every = 4; e.count = 1;
    e.x = g_homeX; e.y = g_homeY; e.z = g_homeZ;
    e.follow = 0;
    e.spread = 30.0f; e.up = 40.0f; e.size = 22.0f;
    e.cr = 1.0f; e.cg = 0.9f; e.cb = 0.4f;
    e.vx = 0.0f; e.vy = 1.5f; e.vz = 0.0f; e.grav = 0.05f;
    e.file[0] = 0;  /* empty = boot-loaded star, zero loader calls */
    g_emit2d = pEmit(&e);
    /* [4] 3D bell emitter, follows the player */
    for (i = 0; i < (int)sizeof(e3); i++) ((char*)&e3)[i] = 0;
    e3.max = 12; e3.life = 90; e3.every = 6; e3.count = 1;
    e3.x = g_homeX; e3.y = g_homeY; e3.z = g_homeZ;
    e3.follow = ball;
    e3.spread = 60.0f; e3.up = 30.0f; e3.size = 0.3f;
    e3.vx = 0.0f; e3.vy = 0.5f; e3.vz = 0.0f; e3.grav = 0.02f;
    e3.mesh = g_mid;
    g_emit3d = pEmit3D(&e3);
    /* ring: 12 fixed gold-star emitters on the XZ circle, r=60, y+20 */
    for (i = 0; i < 12; i++) {
        float rs, rc;
        fx_emitter_t er;
        int k;
        t_sincos((float)i * 0.5236f, &rs, &rc);
        for (k = 0; k < (int)sizeof(er); k++) ((char*)&er)[k] = 0;
        er.max = 4; er.life = 40; er.every = 8; er.count = 1;
        er.x = g_homeX + rc * 60.0f; er.y = g_homeY + 20.0f; er.z = g_homeZ + rs * 60.0f;
        er.follow = 0;
        er.spread = 3.0f; er.up = 0.0f; er.size = 200.0f;
        er.cr = 1.0f; er.cg = 1.0f; er.cb = 1.0f;
        er.vx = 0.0f; er.vy = 1.0f; er.vz = 0.0f; er.grav = 0.05f;
        er.file[0] = 0;  /* boot-loaded star: proven-visible textured path */
        g_ringEm[i] = pEmit(&er);
    }
    g_setupDone = (g_emit2d && g_emit3d);
    tlog(g_setupDone ? "test setup ok + star ring" : "test setup partial");
}

static void __thiscall test_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
}
static const char* __thiscall test_name(void*) { return "ParticleFXTest"; }
static const char* __thiscall test_author(void*) { return "RodentRacer"; }
static int __thiscall test_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall test_contrib(void*) { return "Hamsterbot"; }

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

static void __thiscall test_init(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    dll_dir_plus(g_logPath, sizeof(g_logPath), TEST_LOG);
    tlog("INIT test driver v2 (gold XZ ring + 2 emitters)");
}

static void __thiscall test_update(void*) {
    int app, board, ball;
    float px, py, pz;
    float a, c, s;
    if (!g_api) return;
    resolve_fx();
    if (!g_gotFx) return;
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;
    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_tick = 0;
        g_setupDone = 0;
        g_burstLog = 0;
        if (g_emit2d) pKill(g_emit2d);  /* paused-forever otherwise: heap leak */
        if (g_emit3d) pKill(g_emit3d);
        {
            int k2;
            for (k2 = 0; k2 < 12; k2++) {
                if (g_ringEm[k2]) pKill(g_ringEm[k2]);
                g_ringEm[k2] = 0;
            }
        }
        g_emit2d = 0;
        g_emit3d = 0;
    }
    ball = player_ball(board);
    if (!ball) return;
    if (!g_setupDone) { setup_board(ball); if (!g_setupDone) return; }
    px = *(float*)(ball + BALL_POS_X);
    py = *(float*)(ball + BALL_POS_Y);
    pz = *(float*)(ball + BALL_POS_Z);
    if (px != px || py != py || pz != pz) return;
    g_tick++;
    /* orbit angle: advances steadily, wraps every ~1201 ticks */
    g_orbit += 0.005236f;
    if (g_orbit >= 6.2832f) g_orbit -= 6.2832f;
    a = g_orbit;
    t_sincos(a, &s, &c);
    /* orbit the two emitters (stations 3 and 4) */
    pMove(g_emit2d, px + c * RING_R, py + RING_UP, pz + s * RING_R);
    pMove(g_emit3d, px - c * RING_R, py + RING_UP, pz - s * RING_R);
    /* ring: 12 gold sparks on the XZ circle around the ball, refreshed often */
    if (g_tick % 8 == 0) {
        int k2;
        for (k2 = 0; k2 < 12; k2++) {
            particle_req_t r;
            int i;
            float rs, rc;
            t_sincos(g_orbit + (float)k2 * 0.5236f, &rs, &rc);
            for (i = 0; i < (int)sizeof(r); i++) ((char*)&r)[i] = 0;
            r.count = 1;
            r.x = px + rc * 60.0f; r.y = py + 20.0f; r.z = pz + rs * 60.0f;
            r.spread = 3.0f; r.up = 0.0f;
            r.scale = 0.0f; r.life = 0.0f;  /* native defaults: size 25, life 25..49 */
            r.kind = 0;  /* native TarBubble: game renders it in its own pass */
            r.vx = 0.0f; r.vy = 1.0f; r.vz = 0.0f; r.grav = 0.05f;
            r.cr = 1.0f; r.cg = 0.8f; r.cb = 0.2f;
            pSpawn(&r);
        }
        if (!g_burstLog) { g_burstLog = 1; tlog("ring firing"); }
    }
}

static void __thiscall test_nop1(void*, void*) {}
static void __thiscall test_nop2(void*, void*, float*) {}
static void __thiscall test_nop3(void*, const char*, bool) {}
static void __thiscall test_nop4(void*, const char*, const char*) {}
static void __thiscall test_nop5(void*, const char*, const char*) {}
static void __thiscall test_nop6(void*, void*, char*) {}
static void __thiscall test_nop7(void*) {}
static void __thiscall test_nop8(void*, void*, void*) {}
static void __thiscall test_reset(void*) {
    int k2;
    if (g_emit2d && pKill) pKill(g_emit2d);
    if (g_emit3d && pKill) pKill(g_emit3d);
    for (k2 = 0; k2 < 12; k2++) {
        if (g_ringEm[k2] && pKill) pKill(g_ringEm[k2]);
        g_ringEm[k2] = 0;
    }
    g_setupDone = 0;
    g_emit2d = 0;
    g_emit3d = 0;
}

static void* g_vtable[17] = {
    (void*)test_dtor,     // [0]
    (void*)test_name,     // [1]
    (void*)test_author,   // [2]
    (void*)test_version,  // [3]
    (void*)test_contrib,  // [4]
    (void*)test_init,     // [5]
    (void*)test_nop1,     // [6] ball_update
    (void*)test_nop2,     // [7] render_apply
    (void*)test_nop3,     // [8] button
    (void*)test_nop4,     // [9] slider
    (void*)test_nop5,     // [10] cycle
    (void*)test_update,   // [11] game_update
    (void*)test_nop6,     // [12] event_collide
    (void*)test_nop7,     // [13] text_render
    (void*)test_nop8,     // [14] ball_bump
    (void*)test_reset,    // [15] scene_end
    (void*)test_reset,    // [16] level_start
};

struct ModInstance {
    void* vtable;
    void* api;
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
