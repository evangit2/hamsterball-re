/*
 * particle_fx.cpp — customizable native particle spawner (HB+ v3, MinGW).
 *
 * One mod, one primitive: verified-native TarBubble visuals on demand.
 * Any brain DLL resolves ParticleFX_Spawn and passes a particle_req_t
 * (center + count + spread + up + scale + life). The mod owns the native
 * call shape, the per-tick budget, and nothing else — choreography
 * (trails, bursts, auras) lives in the brains.
 *
 * Native path, verified against Hamsterball.exe disassembly:
 *   op_new(0x1C) + bubble_ctor(0x44FB50) + append board+0x3B00.
 *   Call shape replicas two native sites exactly: sub $12 (xyz triple),
 *   push app, ECX=mem, callee cleans 16. Board drives + renders after.
 * Bubble fields (verified: update 0x44FBE0, render 0x44F910):
 *   +0x14 size (init 25.0, shrinks; dead at 0), +0x18 life (init
 *   25+RNG(25), -1/tick). Scale/life writes are opt-in: <=0/NaN keeps
 *   the native value.
 *
 * Requires: HB+ v3 loader, Mods/ folder. Log: particle_fx.log next to
 * the DLL. INIT first, edges only (no per-frame file writes).
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "particle_fx_api.h"

/* ---- exe addresses / board offsets (LFL-verified) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define UNI_PARTICLE_LIST       0x3B00

#define OP_NEW_ADDR             0x004BA57B
#define BUBBLE_CTOR_ADDR        0x0044FB50
#define ATHENA_APPEND_ADDR      0x00453810

#define BUBBLE_ALLOC            0x1C
#define BUBBLE_SIZE_OFF         0x14
#define BUBBLE_LIFE_OFF         0x18

#define FX_MAX_PER_CALL         16
#define FX_TICK_BUDGET          24
#define FX_MAX_SCALE            120.0f
#define FX_MAX_LIFE             600.0f
#define FX_MAX_SPREAD           500.0f

typedef void* (__cdecl *operator_new_t)(size_t size);
typedef void (__thiscall *athena_append_t)(void* list, void* item);

static operator_new_t g_op_new = (operator_new_t)OP_NEW_ADDR;
static athena_append_t g_append = (athena_append_t)ATHENA_APPEND_ADDR;
static int g_bubbleCtor = BUBBLE_CTOR_ADDR;
static int g_ctorOk = 0;

static void* g_api = NULL;
static int g_installed = 0;
static int g_lastBoard = 0;
static int g_tick = 0;
static int g_used = 0;
static unsigned g_seed = 0x254B1943u;
static int g_spawned = 0;
static char g_logPath[260];

static void flog(const char* msg, int len) {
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

static void flogline(const char* tag) {
    char b[128];
    int n = wsprintfA(b, "[particle_fx] %s\r\n", tag);
    flog(b, n);
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

/* -1..1 from a tiny LCG (no CRT rand under -nostdlib). */
static float frand2(void) {
    int v;
    g_seed = g_seed * 1103515245u + 12345u;
    v = (int)(((g_seed >> 9) & 0xFFFFu)) - 32768;
    return (float)v / 32768.0f;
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
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x3C00)) return 0;
    return board;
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

/*
 * Native-shape bubble create: sub $12 for the xyz triple, push app,
 * ECX=mem, callee cleans 16 (RET 0x10). Replicas 0x41D772/0x420FF6.
 * noinline: the compiler must not inline push/call traffic.
 */
__attribute__((noinline)) static int bubble_create(int mem, int app, const float* xyz) {
    int p;
    int fn = g_bubbleCtor;
    __asm__ __volatile__(
        "movl %1, %%edx\n\t"
        "subl $12, %%esp\n\t"
        "movl 0(%%edx), %%eax\n\t"
        "movl %%eax, 0(%%esp)\n\t"
        "movl 4(%%edx), %%eax\n\t"
        "movl %%eax, 4(%%esp)\n\t"
        "movl 8(%%edx), %%eax\n\t"
        "movl %%eax, 8(%%esp)\n\t"
        "pushl %2\n\t"
        "movl %3, %%ecx\n\t"
        "call *%4\n\t"
        : "=a"(p)
        : "m"(xyz), "m"(app), "m"(mem), "r"(fn)
        : "ecx", "edx", "memory", "cc");
    return p;
}

static int fx_spawn_one(int board, int app, float x, float y, float z,
                        float scale, float life) {
    float xyz[3];
    int p;
    if (!valid_ptr(board) || IsBadReadPtr((void*)(board + UNI_PARTICLE_LIST), 4))
        return 0;
    xyz[0] = x; xyz[1] = y; xyz[2] = z;
    p = bubble_create((int)g_op_new(BUBBLE_ALLOC), app, xyz);
    if (!valid_ptr(p) || IsBadReadPtr((void*)p, 0x20)) return 0;
    if (scale == scale && scale > 0.0f) {
        float s = scale > FX_MAX_SCALE ? FX_MAX_SCALE : scale;
        nc_memcpy((void*)(p + BUBBLE_SIZE_OFF), &s, 4);
    }
    if (life == life && life > 0.0f) {
        float l = life > FX_MAX_LIFE ? FX_MAX_LIFE : life;
        nc_memcpy((void*)(p + BUBBLE_LIFE_OFF), &l, 4);
    }
    g_append((void*)(board + UNI_PARTICLE_LIST), (void*)p);
    return 1;
}

/* ---- mod vtable ---- */

static void* __thiscall fx_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "ParticleFX"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    static const unsigned char want7[7] = { 0x6A, 0xFF, 0x68, 0xD8, 0xC8, 0x4C, 0x00 };
    HMODULE exe;
    unsigned char* site;
    int i, ok = 1;
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    dll_dir_plus(g_logPath, sizeof(g_logPath), "particle_fx.log");
    flogline("INIT log=particle_fx.log bubble primitive (op_new+0x44FB50+0x3B00)");
    /* verify-or-skip: bubble ctor prologue must match the exe */
    exe = GetModuleHandleA(NULL);
    site = exe ? (unsigned char*)exe + (BUBBLE_CTOR_ADDR - 0x00400000) : NULL;
    if (!site || IsBadReadPtr(site, 8)) ok = 0;
    else for (i = 0; i < 7; i++) if (site[i] != want7[i]) { ok = 0; break; }
    g_ctorOk = ok;
    flogline(ok ? "bubble ctor verified" : "bubble ctor MISMATCH, spawns disabled");
}

static void __thiscall game_update_impl(void*) {
    int app, board;
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        flogline("installed (spawn primitive, brains choreograph)");
    }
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
        g_used = 0;
    }
    g_tick++;
    g_used = 0;  /* per-tick spawn budget */
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { g_lastBoard = 0; }
static void __thiscall level_start_impl(void*) { g_lastBoard = 0; }

static void* g_vtable[17] = {
    (void*)fx_dtor,            // [0]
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

/* ---- carrier API: brains call this, no registration needed ---- */
extern "C" __declspec(dllexport) int __cdecl ParticleFX_Version(void) {
    return 1;
}

/* Fire-and-forget puff. Returns bubbles spawned (0 = gated/failed).
 * Board comes from the mod's own per-tick tracking; brains call this
 * from their own tick (same thread, board current). */
extern "C" __declspec(dllexport) int __cdecl ParticleFX_Spawn(const particle_req_t* r) {
    int board, app, n, i, made = 0;
    float spread, up, scale, life;
    if (!r || IsBadReadPtr((void*)r, sizeof(*r))) return 0;
    if (!g_ctorOk) return 0;
    board = g_lastBoard;
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x3C00)) return 0;
    app = get_app_raw();
    if (!app) return 0;
    n = r->count;
    if (n < 1) n = 1;
    if (n > FX_MAX_PER_CALL) n = FX_MAX_PER_CALL;
    if (g_used >= FX_TICK_BUDGET) return 0;
    if (n > FX_TICK_BUDGET - g_used) n = FX_TICK_BUDGET - g_used;
    spread = r->spread;
    if (spread != spread || spread < 0.0f) spread = 0.0f;
    if (spread > FX_MAX_SPREAD) spread = FX_MAX_SPREAD;
    up = r->up;
    if (up != up) up = 0.0f;
    scale = r->scale;
    life = r->life;
    for (i = 0; i < n; i++) {
        float x = r->x + spread * frand2();
        float y = r->y + up;
        float z = r->z + spread * frand2();
        if (x != x || y != y || z != z) continue;
        made += fx_spawn_one(board, app, x, y, z, scale, life);
    }
    if (made) {
        g_used += made;
        g_spawned += made;
    }
    return made;
}
