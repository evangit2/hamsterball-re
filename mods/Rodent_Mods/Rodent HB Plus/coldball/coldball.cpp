/*
 * coldball.cpp — COLDBALL custom badball as a standalone HB+ mod (MinGW).
 *
 * Add S1 ref points named COLDBALL (plus COLDBALL1..COLDBALL9 for more than
 * one) to any level: each spawns a native-AI badball that behaves cold.
 *
 * Behavior (per the agreed spec):
 * - Native chase AI (CHASE range set huge so it always comes at you), with
 *   a per-frame speed cap at COLDBALL_MAXSPEED (~0.75x a normal badball).
 * - Touch (dist < r1+r2+4, edge-triggered with a 60-tick no-retouch window
 *   so the freeze can't softlock you): writes temp.chill=1 (instant
 *   max-chill, pinned by temp_mod while frozen) + temp.freeze=2, and saves
 *   the CHASE range to 0 so it retreats to HOME. Restored on thaw.
 * - Aura: within 200u it drives temp.cool = 1-dist/200 (slow chill gain).
 *   Writes 0 once on exit so it never stomps other drivers.
 * - Look: the ice preset (pale diffuse + cold-blue emission) written onto
 *   the ball, same fields the LFL ice driver uses. No shared state touched.
 *
 * Requires temp_mod for the freeze/chill to do anything (bus notes only;
 * harmless without it). No .text patches — pure spawn + per-frame polling.
 * Pause (board+0x874) and quit (App+0x159) gated.
 *
 * Log: coldball.log (Mods dir next to the DLL... see README). INIT first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- exe addresses / board+ball offsets (LFL-verified) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define BOARD_MESHWORLD         0x8AC
#define UNI_BALL_LIST           0x29D4

#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C
#define BALL_VEL_X              0x17C
#define BALL_VEL_Y              0x180
#define BALL_VEL_Z              0x184
#define BALL_RADIUS             0x284
#define BALL_TAG                0x2CD
#define BALL_TINT               0x2AC
#define BALL_EMI                0xC88
#define BALL_EMI_ARM            0xC80

/* AI fields (dword indices into the ball, BadBall_Update 0x408390): */
#define BB_HOME_I               0x318  /* +0xC60/+0xC64/+0xC68 home xyz */
#define BB_CHASE_I              0x31B  /* +0xC6C chase range */
#define BB_GATE2_I              0x31C  /* +0xC70 second range gate */
#define BB_GATE_I               0x31D  /* +0xC74 master switch (1=active) */
#define BB_SPIN_I               0x31E  /* +0xC78 wander angle */
#define BB_SPINRAD_I            799    /* +0xC7C wander radius */
#define BB_SIZE_I               0xA1   /* +0x284 size (26.0 = normal) */
#define BB_PID_I                6      /* +0x18 (-1 = enemy) */

#define OP_NEW_ADDR             0x004BA57B
#define BADBALL_CTOR_ADDR       0x0040AFE0
#define BALL_SETTRAJ_ADDR       0x00003850
#define ATHENA_APPEND_ADDR      0x00453810
#define ATHENA_GETSIZE_ADDR     0x000536A0
#define ATHENA_GETITER_ADDR     0x004532B0
#define BADBALL_VTABLE          0x4CF3A0
#define BADBALL_ALLOC           0xC64

#define COLDBALL_TAG            0x40
#define COLDBALL_MAX            8

#define COLDBALL_MAXSPEED       45.0f
#define AURA_RADIUS             200.0f
#define TOUCH_PAD               4.0f
#define RETOUCH_COOLDOWN        60
#define FREEZE_SECS             2.0f
#define FREEZE_TICKS            120

typedef void* (__cdecl *operator_new_t)(size_t size);
typedef void* (__thiscall *badball_ctor_t)(void* mem, int board);
typedef void (__thiscall *settraj_t)(void* ball, int unk, float x, float y, float z, float f);
typedef void (__thiscall *athena_append_t)(void* list, void* item);
typedef int (__thiscall *athena_getsize_t)(void* list);
typedef int (__thiscall *athena_getiter_t)(void* list);

static operator_new_t g_op_new = (operator_new_t)OP_NEW_ADDR;
static badball_ctor_t g_ctor = (badball_ctor_t)BADBALL_CTOR_ADDR;
static settraj_t g_settraj = (settraj_t)BALL_SETTRAJ_ADDR;
static athena_append_t g_append = (athena_append_t)ATHENA_APPEND_ADDR;
static athena_getsize_t g_getsize = (athena_getsize_t)ATHENA_GETSIZE_ADDR;
static athena_getiter_t g_getiter = (athena_getiter_t)ATHENA_GETITER_ADDR;

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

/* Per-board state (reset on board change). */
static int g_lastBoard = 0;
static int g_started = 0;
static int g_tick = 0;
static int g_coolActive = 0;
static int g_nativeLogged = 0;
static float g_nativeMax = 0.0f;

typedef struct {
    int live;
    int ball;
    float hx, hy, hz;
    int savedChase;   /* exact saved bits of [BB_CHASE_I] */
    int hasSaved;
    int touching;
    int freezeLeft;
    int noTouchUntil;
} cold_t;
static cold_t g_colds[COLDBALL_MAX];
static int g_ncold = 0;

static void wlog(const char* msg, int len)
{
    HANDLE h = CreateFileA("coldball.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static void log1(const char* tag, int a)
{
    char b[80];
    int n = wsprintfA(b, "[cold] %s %d\r\n", tag, a);
    wlog(b, n);
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static float fsqrtf(float x)
{
    float r;
    __asm__ ("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

static int my_stricmp(const char* a, const char* b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return *a - *b;
}

/* COLDBALL, COLDBALL1..COLDBALL9 (bare COLDBALL counts too). */
static int name_is_coldball(const char* s)
{
    int i;
    if (!s) return 0;
    if (s[0]!='C'&&s[0]!='c') return 0;
    {
        const char* want = "COLDBALL";
        int k = 0;
        while (want[k]) {
            char c = s[k];
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c != want[k]) return 0;
            k++;
        }
        s += 8;
    }
    if (*s == 0) return 1;
    for (i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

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

/* Collect COLDBALL S1 positions (LFL FindS1Position walk shape). */
static int collect_coldballs(int board, float out[COLDBALL_MAX][3])
{
    MEMORY_BASIC_INFORMATION mbi;
    int meshWorld, objDb, iter, count, idx, n = 0;
    int* array;
    int savedIter;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD), 4)) return 0;
    meshWorld = *(int*)((char*)board + BOARD_MESHWORLD);
    if (!valid_ptr(meshWorld)) return 0;
    if (!VirtualQuery((void*)meshWorld, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    if (IsBadReadPtr((void*)(meshWorld + 0x480), 4)) return 0;
    objDb = *(int*)((char*)meshWorld + 0x480);
    if (!valid_ptr(objDb)) return 0;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    iter = g_getiter((void*)(objDb + 0x894));
    if (iter < 0 || iter > 16) return 0;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter * 4), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    savedIter = *(int*)(objDb + 0x89C + iter * 4);
    *(int*)(objDb + 0x89C + iter * 4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    count = *(int*)(objDb + 0x898);
    if (count <= 0 || count > 8192) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    array = *(int**)(objDb + 0xCA0);
    if (!array || IsBadReadPtr(array, 4)) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    *(int*)(objDb + 0x89C + iter * 4) = 1;
    for (idx = 0; idx < count && n < COLDBALL_MAX; idx++) {
        int o = array[idx];
        char* name;
        if (!valid_ptr(o) || IsBadReadPtr((void*)o, 0x10)) continue;
        name = *(char**)o;
        if (!name || IsBadReadPtr(name, 9)) continue;
        if (!name_is_coldball(name)) continue;
        if (IsBadReadPtr((void*)(o + 0x04), 12)) continue;
        out[n][0] = *(float*)(o + 0x04);
        out[n][1] = *(float*)(o + 0x08);
        out[n][2] = *(float*)(o + 0x0C);
        n++;
    }
    *(int*)(objDb + 0x89C + iter * 4) = savedIter;
    return n;
}

static void apply_ice(int bb)
{
    float f;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return;
    f = 0.70f; nc_memcpy((void*)(bb + BALL_TINT), &f, 4);
    f = 0.85f; nc_memcpy((void*)(bb + BALL_TINT + 4), &f, 4);
    f = 1.00f; nc_memcpy((void*)(bb + BALL_TINT + 8), &f, 4);
    f = 0.60f; nc_memcpy((void*)(bb + BALL_EMI), &f, 4);
    f = 0.85f; nc_memcpy((void*)(bb + BALL_EMI + 4), &f, 4);
    f = 1.00f; nc_memcpy((void*)(bb + BALL_EMI + 8), &f, 4);
    *(unsigned char*)(bb + BALL_EMI_ARM) = 1;
}

/* 1 = tint+emission still ours. Raw-bit compare, no float math. */
static int look_intact(int bb)
{
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return 1;
    if (IsBadReadPtr((void*)(bb + BALL_TINT), 12)) return 1;
    if (IsBadReadPtr((void*)(bb + BALL_EMI), 12)) return 1;
    if (*(int*)(bb + BALL_TINT) != 0x3F333333) return 0;      /* 0.70 */
    if (*(int*)(bb + BALL_TINT + 4) != 0x3F59999A) return 0;  /* 0.85 */
    if (*(int*)(bb + BALL_TINT + 8) != 0x3F800000) return 0;  /* 1.00 */
    if (*(int*)(bb + BALL_EMI) != 0x3F19999A) return 0;       /* 0.60 */
    if (*(int*)(bb + BALL_EMI + 4) != 0x3F59999A) return 0;   /* 0.85 */
    if (*(int*)(bb + BALL_EMI + 8) != 0x3F800000) return 0;   /* 1.00 */
    if (IsBadReadPtr((void*)(bb + BALL_EMI_ARM), 1)) return 1;
    if (*((unsigned char*)(bb + BALL_EMI_ARM)) == 0) return 0;
    return 1;
}

/* Spawn via the loader's own CreateBadBall (slot 42) — it owns the native
 * lifecycle (op_new + BadBall_ctor + lists). Signature, verified against
 * BadBall_Update 0x408390: home_distance feeds [0x31C], chase_distance
 * feeds [0x31B], radius feeds size, spin_distance feeds [799]. We then
 * adopt the new ball by proximity scan (nearest untagged badball near the
 * spawn point) and stamp our tag + ice look + HOME on it. */
static int spawn_coldball(HBPlusAPI* hb, float x, float y, float z)
{
    size_t m = 0, k;
    Ball** list;
    int best = 0;
    float bestD = 150.0f;
    Vec3 spawn(x, y, z);
    hb->CreateBadBall(spawn, spawn, 4000000.0f, 4000000.0f, 26.0f, 0.0f);
    list = hb->GetEnemies(&m);
    if (!list || m == 0 || m >= 500 || IsBadReadPtr(list, 4)) return 0;
    for (k = 0; k < m; k++) {
        int b = (int)list[k];
        float dx, dy, dz, d;
        if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00)) continue;
        if (*(int*)b != BADBALL_VTABLE) continue;
        if (IsBadReadPtr((void*)(b + BALL_TAG), 1)) continue;
        if (*((unsigned char*)(b + BALL_TAG)) & COLDBALL_TAG) continue;
        if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) continue;
        dx = *(float*)(b + BALL_POS_X) - x;
        dy = *(float*)(b + BALL_POS_Y) - y;
        dz = *(float*)(b + BALL_POS_Z) - z;
        if (dx != dx || dy != dy || dz != dz) continue;
        d = fsqrtf(dx * dx + dy * dy + dz * dz);
        if (d < bestD) { bestD = d; best = b; }
    }
    if (!best) return 0;
    {
        int* b = (int*)best;
        nc_memcpy(&b[BB_HOME_I], &x, 4);
        nc_memcpy(&b[BB_HOME_I + 1], &y, 4);
        nc_memcpy(&b[BB_HOME_I + 2], &z, 4);
        b[BB_GATE_I] = 1;
        apply_ice(best);
        *(unsigned char*)(best + BALL_TAG) |= COLDBALL_TAG;
    }
    return best;
}

static float ball_speed(int bb)
{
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

static float ball_dist(int a, int b)
{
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

static float ball_radius(int bb)
{
    float r;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)(bb + BALL_RADIUS), 4)) return 26.0f;
    r = *(float*)(bb + BALL_RADIUS);
    if (r != r || r < 1.0f || r > 200.0f) return 26.0f;
    return r;
}

static void reset_board_state(const char* why)
{
    char b[64];
    int i, n;
    for (i = 0; i < COLDBALL_MAX; i++) {
        g_colds[i].live = 0;
        g_colds[i].ball = 0;
        g_colds[i].hasSaved = 0;
        g_colds[i].touching = 0;
        g_colds[i].freezeLeft = 0;
    }
    g_ncold = 0;
    g_started = 0;
    g_tick = 0;
    g_coolActive = 0;
    g_nativeLogged = 0;
    g_nativeMax = 0.0f;
    n = wsprintfA(b, "[cold] reset (%s)\r\n", why);
    wlog(b, n);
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
    wlog("[cold] INIT log=coldball.log temp.chill/temp.freeze/temp.cool out\r\n", 67);
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    int app, board, i;
    float maxCool = 0.0f;
    int havePlayer = 0;
    int player = 0;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        wlog("[cold] installed (poll-only, no .text patches)\r\n", 46);
    }
    hb.ptr = g_api;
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
        reset_board_state("new board");
    }
    g_tick++;

    if (!g_started) {
        float pos[COLDBALL_MAX][3];
        int n, k;
        g_started = 1;  /* every branch sets it: no rescan spam */
        n = collect_coldballs(board, pos);
        if (n <= 0) {
            log1("no COLDBALL S1 on this board", 0);
        } else {
            char b[80];
            int m;
            for (k = 0; k < n; k++) {
                int bb = spawn_coldball(&hb, pos[k][0], pos[k][1], pos[k][2]);
                if (bb) {
                    g_colds[g_ncold].live = 1;
                    g_colds[g_ncold].ball = bb;
                    g_colds[g_ncold].hx = pos[k][0];
                    g_colds[g_ncold].hy = pos[k][1];
                    g_colds[g_ncold].hz = pos[k][2];
                    g_colds[g_ncold].hasSaved = 0;
                    g_colds[g_ncold].touching = 0;
                    g_colds[g_ncold].freezeLeft = 0;
                    g_colds[g_ncold].noTouchUntil = 0;
                    g_ncold++;
                    m = wsprintfA(b, "[cold] SPAWN #%d ball=0x%08X xyz=%d/%d/%d\r\n",
                        g_ncold, (unsigned)bb, (int)pos[k][0], (int)pos[k][1], (int)pos[k][2]);
                    wlog(b, m);
                } else {
                    log1("SPAWN FAILED slot", k);
                }
            }
        }
    }

    {
        Ball* p = hb.GetPlayer();
        if (p && !IsBadReadPtr(p, 0xD00)) {
            player = (int)p;
            havePlayer = 1;
        }
    }

    /* Native-speed calibration: watch unmarked badballs, log once. */
    if (!g_nativeLogged && g_tick < 1200) {
        size_t m = 0, k;
        Ball** list = hb.GetEnemies(&m);
        if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
            for (k = 0; k < m; k++) {
                int b = (int)list[k];
                if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00)) continue;
                if (*(int*)b != BADBALL_VTABLE) continue;
                if (IsBadReadPtr((void*)(b + BALL_TAG), 1)) continue;
                if (*((unsigned char*)(b + BALL_TAG)) & COLDBALL_TAG) continue;
                {
                    float s = ball_speed(b);
                    if (s > g_nativeMax) g_nativeMax = s;
                }
            }
        }
        if (g_tick == 600 || g_nativeMax > 0.0f) {
            /* log once: report if we saw any native, or at tick 600 */
            if (g_nativeMax > 0.0f || g_tick >= 600) {
                char b[64];
                int n = wsprintfA(b, "[cold] native maxspeed100=%d\r\n",
                    (int)(g_nativeMax * 100.0f));
                wlog(b, n);
                g_nativeLogged = 1;
            }
        }
    }

    for (i = 0; i < g_ncold; i++) {
        int bb = g_colds[i].ball;
        float d;
        if (!g_colds[i].live) continue;
        if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) {
            g_colds[i].live = 0;
            log1("coldball gone slot", i);
            continue;
        }
        if (*(int*)bb != BADBALL_VTABLE) {
            g_colds[i].live = 0;
            log1("coldball vtable changed slot", i);
            continue;
        }
        /* Look re-assert: staggered 1 ball per 60 ticks. Tagged coldballs
         * only — untagged natives never touched, player never touched. */
        if ((g_tick + i) % 60 == 0 && !look_intact(bb)) {
            apply_ice(bb);
            log1("look re-applied slot", i);
        }
        if (!havePlayer) continue;

        d = ball_dist(bb, player);
        if (d < AURA_RADIUS && d < 1e9f) {
            float c = 1.0f - d / AURA_RADIUS;
            if (c > maxCool) maxCool = c;
        }

        /* Freeze countdown we own (temp_mod mirrors it on the bus). */
        if (g_colds[i].freezeLeft > 0) {
            g_colds[i].freezeLeft--;
            if (g_colds[i].freezeLeft == 0 && g_colds[i].hasSaved) {
                int* b = (int*)bb;
                if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)) {
                    b[BB_CHASE_I] = g_colds[i].savedChase;
                    log1("THAW chase restored slot", i);
                }
                g_colds[i].hasSaved = 0;
                g_colds[i].noTouchUntil = g_tick + RETOUCH_COOLDOWN;
            }
        }

        /* Touch edge: freeze + max chill + stop chasing. */
        if (g_colds[i].freezeLeft == 0 && g_tick >= g_colds[i].noTouchUntil) {
            float rr = ball_radius(bb) + ball_radius(player) + TOUCH_PAD;
            if (d < rr) {
                int* b = (int*)bb;
                hbus_set(g_bus, "temp.chill", 1.0f);
                hbus_set(g_bus, "temp.freeze", FREEZE_SECS);
                if (!g_colds[i].hasSaved && !IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)) {
                    g_colds[i].savedChase = b[BB_CHASE_I];
                    b[BB_CHASE_I] = 0;
                    g_colds[i].hasSaved = 1;
                }
                g_colds[i].freezeLeft = FREEZE_TICKS;
                g_colds[i].touching = 1;
                log1("TOUCH freeze+retreat slot", i);
            } else {
                g_colds[i].touching = 0;
            }
        }

        /* 0.75x: order-safe speed cap (never compounds, only trims). */
        {
            float s = ball_speed(bb);
            if (s > COLDBALL_MAXSPEED && s < 10000.0f) {
                float k = COLDBALL_MAXSPEED / s;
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

    /* Aura drive: nonzero while any coldball is near, single 0 on exit. */
    if (maxCool > 0.0f) {
        hbus_set(g_bus, "temp.cool", maxCool);
        g_coolActive = 1;
    } else if (g_coolActive) {
        hbus_set(g_bus, "temp.cool", 0.0f);
        g_coolActive = 0;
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
static void __thiscall scene_end_impl(void*) { reset_board_state("scene end"); }
static void __thiscall level_start_impl(void*) { reset_board_state("level start"); }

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
