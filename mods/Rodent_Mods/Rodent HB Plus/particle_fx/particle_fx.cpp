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
#define APP_LOADER_OFF          0x22C

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define UNI_PARTICLE_LIST       0x3B00

#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C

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

#define FX_BB_MAX               128
#define FX_BB_DEFAULT_LIFE      60.0f
#define FX_BUILD_TAG "v5s-ballmesh"

typedef void* (__cdecl *operator_new_t)(size_t size);
typedef void (__thiscall *athena_append_t)(void* list, void* item);

static float spread_cl(float s);
static void bb_clear(void);
static void bb_sim(void);
static void emit_tick(void);
static void bub_hook_install(void);
static void emit3_tick(void);
static void m3_sim(void);
static void m3_clear(void);
static void m3_draw_all(int app);
static void* fx_load_texture(int app, const char* path, void** out);

/* 3D mesh particles (v4): native mesh draw, custom .MESH files */
#define FX_M3_MAX 64
typedef struct {
    int live;
    float x, y, z;
    float vx, vy, vz;
    float grav;
    float life;
    float maxlife;
    float size;
    float up;
    int emit;      /* 0 = one-shot, else emitter id */
    int mesh;      /* mesh id */
} m3_t;
static m3_t g_m3[FX_M3_MAX];

typedef struct meshnode_s {
    void* mesh;
    char file[64];
    int id;
    struct meshnode_s* next;
} meshnode_t;
static meshnode_t* g_meshHead = 0;
static int g_meshNextId = 1;
static char g_meshFail[64] = { 0 };  /* sticky: one failed file per boot */
static char g_texFail[64] = { 0 };   /* sticky: one failed texture per boot */
static meshnode_t* mesh_find(int id);
static int m3_spawn(float x, float y, float z, float vx, float vy, float vz,
                    float grav, float life, float size, float up,
                    int emit, int mesh);
static int bb_spawn(float x, float y, float z, float vx, float vy, float vz,
                    float grav, float life, float size,
                    float cr, float cg, float cb, int emit, void* tex);
static void fx_draw_billboards(int app, const float* view);

static operator_new_t g_op_new = (operator_new_t)OP_NEW_ADDR;
static athena_append_t g_append = (athena_append_t)ATHENA_APPEND_ADDR;
static int g_bubbleCtor = BUBBLE_CTOR_ADDR;
static int g_ctorOk = 0;

static void* g_api = NULL;
static int g_installed = 0;
static int g_lastBoard = 0;
static int g_tick = 0;
static int g_used = 0;
static int g_natSpawnTick = -1000000; /* service tick of last kind=0 spawn */
static unsigned g_seed = 0x254B1943u;
static int g_spawned = 0;
static char g_logPath[260];

/* ---- billboard pool (mod-owned particles, drawn in render_apply) ---- */
typedef struct {
    int live;
    float x, y, z;
    float vx, vy, vz;
    float grav;
    float life;
    float maxlife;
    float size;
    float cr, cg, cb;
    int emit;      /* 0 = one-shot Spawn, else emitter idx+1 */
    void* tex;     /* NULL = untextured, else game texture object */
} bb_t;
static bb_t g_bb[FX_BB_MAX];
static int g_bbDrawn = 0;   /* per-board: logged first billboard draw */
static int g_textDrawn = 0; /* per-board: logged first text-phase draw */
static int g_bbFull = 0;    /* per-board: logged pool-full once */
static int g_projBad = 0;   /* per-board: logged proj-unavailable once */
static int g_diagTick = 0;  /* throttled bbdiag counter */
static int g_lastHr = 0;    /* last DrawPrimitiveUP HRESULT */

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

/* game loader keys are lowercase (boot passes dust.png, Meshes\tarbubble):
 * normalize A-Z before every load so any user spelling hits. */
static void fx_lower(char* s, int n) {
    int i;
    for (i = 0; i < n && s[i]; i++)
        if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] + 32);
}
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
 * Native-shape bubble create: stack [app][x][y][z], ECX=mem,
 * callee cleans 16 (RET 0x10). Replicas 0x41D772/0x420FF6.
 * noinline: the compiler must not inline push/call traffic.
 * Pure push sequence, no scratch register and no sub-$12: the v4o
 * crash was stale "m" operands after sub-$12, and v4p-tr1 lost app
 * by scratching the register the compiler had put it in.
 */
__attribute__((noinline)) static int bubble_create(int mem, int app, const float* xyz) {
    int p;
    int fn = g_bubbleCtor;
    __asm__ __volatile__(
        "movl %1, %%edx\n\t"
        "pushl 8(%%edx)\n\t"
        "pushl 4(%%edx)\n\t"
        "pushl (%%edx)\n\t"
        "pushl %2\n\t"
        "movl %3, %%ecx\n\t"
        "call *%4\n\t"
        : "=a"(p)
        : "r"(xyz), "r"(app), "r"(mem), "r"(fn)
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
    g_natSpawnTick = g_tick;  /* native bubble alive: keep lights up */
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
    flogline("INIT " FX_BUILD_TAG " bubble primitive (op_new+0x44FB50+0x3B00)");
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
        bub_hook_install();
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
        bb_clear();
        {
            static int brdLogged = 0;
            if (!brdLogged) {
                char lb[128];
                int nn, bv = 0;
                brdLogged = 1;
                if (!IsBadReadPtr((void*)(board + 0x878), 4))
                    bv = *(int*)(board + 0x878);
                nn = wsprintfA(lb, "[particle_fx] brd app=%d b878=%d eq=%d\r\n",
                               app, bv, (app == bv));
                flog(lb, nn);
            }
        }
    }
    g_tick++;
    g_used = 0;  /* per-tick spawn budget */
    bb_sim();
    emit_tick();
    m3_sim();
    emit3_tick();
}

static void __thiscall ball_update_impl(void*, void*) {}
typedef HRESULT (__stdcall *pfn_present_t)(void*, void*, void*, void*, void*);
typedef HRESULT (__stdcall *pfn_beginsc_t)(void*);
typedef HRESULT (__stdcall *pfn_endsc_t)(void*);
typedef HRESULT (__stdcall *pfn_setrs_t)(void*, int, unsigned);
typedef HRESULT (__stdcall *pfn_setmat_t)(void*, const void*);
typedef HRESULT (__stdcall *pfn_settex_t)(void*, unsigned, void*);
#define D3D_RS_LIGHTING 137
#define BUBBLE_VT 0x004D6E48
#define BUBBLE_VT_RENDER 0x08  /* slot 2 = Bubble_Render 0x44F910 */
#define D3D_DEV_PRESENT_EARLY   0x3C
#define D3D_DEV_BEGINSC_EARLY   0x8C
#define D3D_DEV_ENDSCENE_EARLY  0x90
#define D3D_DEV_SETRS_EARLY     0xC8
#define D3D_DEV_SETTEX_EARLY    0xF4
#define D3D_DEV_SETMAT_EARLY    0xEC
#define APP_GFX_OFF             0x174
#define GFX_DEV_OFF             0x154
#define APP_TAR_MESH            0x5A4   /* boot-loaded TarBubble mesh object */
#define APP_BALLMESH_ARR        0x244   /* array of loaded ball meshes */

typedef void (__thiscall *bub_render_t)(void* obj, void* mtx);
static bub_render_t g_origBubRender = 0;
static int g_bubHooked = 0;
static int g_bubLitLog = 0;
static float g_whiteMat[17] = {
    1.0f, 1.0f, 1.0f, 1.0f,
    0.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f
};

/* Bubble-render hook (probe v4s): force a known-good state around the
 * native Bubble_Render so a lightless Warm-Up can't leave it black:
 * LIGHTING off, stage-0 texture unbound, white diffuse material. */
static void __thiscall bub_render_hook(void* obj, void* mtx) {
    bub_render_t orig = g_origBubRender;
    int app = get_app_raw();
    pfn_setrs_t pRS = 0;
    int dev = 0;
    if (app && !IsBadReadPtr((void*)(app + APP_GFX_OFF), 4)) {
        int gfx = *(int*)(app + APP_GFX_OFF);
        if (valid_ptr(gfx) && !IsBadReadPtr((void*)(gfx + GFX_DEV_OFF), 4)) {
            dev = *(int*)(gfx + GFX_DEV_OFF);
            if (valid_ptr(dev) && !IsBadReadPtr((void*)dev, 4)) {
                int vt = *(int*)dev;
                if (valid_ptr(vt)
                    && !IsBadReadPtr((void*)(vt + D3D_DEV_SETMAT_EARLY), 4)) {
                    pfn_settex_t pTex =
                        (pfn_settex_t)(*(int*)(vt + D3D_DEV_SETTEX_EARLY));
                    pfn_setmat_t pMat =
                        (pfn_setmat_t)(*(int*)(vt + D3D_DEV_SETMAT_EARLY));
                    pRS = (pfn_setrs_t)(*(int*)(vt + D3D_DEV_SETRS_EARLY));
                    {
                        int okRS = valid_ptr((int)pRS)
                            && !IsBadReadPtr((void*)pRS, 16);
                        int okTex = valid_ptr((int)pTex)
                            && !IsBadReadPtr((void*)pTex, 16);
                        int okMat = valid_ptr((int)pMat)
                            && !IsBadReadPtr((void*)pMat, 16);
                        if (okRS || okTex || okMat) {
                            if (!g_bubLitLog) {
                                char lb[96];
                                int nn;
                                g_bubLitLog = 1;
                                nn = wsprintfA(lb, "[particle_fx] bubhook rs=%d tex=%d mat=%d\r\n",
                                               okRS, okTex, okMat);
                                flog(lb, nn);
                            }
                            if (okRS)
                                pRS((void*)dev, D3D_RS_LIGHTING, 0);
                            if (okTex)
                                pTex((void*)dev, 0, 0);
                            if (okMat)
                                pMat((void*)dev, g_whiteMat);
                        }
                    }
                }
            }
        }
    }
    if (orig) orig(obj, mtx);  /* slot2 IS the pixels (v4t nodraw proved it) */
}

static void bub_hook_install(void) {
    int* slot;
    DWORD old;
    if (g_bubHooked) return;
    if (!valid_ptr(BUBBLE_VT) || IsBadReadPtr((void*)BUBBLE_VT, 16)) return;
    slot = (int*)(BUBBLE_VT + BUBBLE_VT_RENDER);
    if ((bub_render_t)*slot == bub_render_hook) { g_bubHooked = 1; return; }
    if (!valid_ptr(*slot) || IsBadReadPtr((void*)*slot, 16)) return;
    if (!VirtualProtect(slot, 4, 0x40, &old)) return;
    g_origBubRender = (bub_render_t)*slot;
    *slot = (int)bub_render_hook;
    VirtualProtect(slot, 4, old, &old);
    g_bubHooked = 1;
    flogline("bubhook installed");
}
/* game-verified: engine calls [dev+0x3C] to present */
static pfn_present_t g_origPresent = 0;
static int g_presDrawn = 0; /* per-board: logged first present-phase draw */
static int g_presBusy = 0;  /* per-board: logged scene-open skip once */
static int g_lastDrew = 0;  /* draws submitted by the last billboard pass */
static int g_m3seen = 0;    /* per-board: logged first hook sight of live m3 */

/* Present hook: post-world draws that survive to the screen. render_apply
 * fires pre-render (its draws are wiped by the later clear+world passes),
 * so billboards + meshes draw here instead, inside our own Begin/End. */
static HRESULT __stdcall fx_present_hook(void* dev, void* src, void* dst,
                                         void* wnd, void* dirty) {
    pfn_present_t orig = g_origPresent;
    int app = get_app_raw();
    if (app && !IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)
        && !*((unsigned char*)((char*)app + APP_QUIT_FLAG))) {
        int board = profile_board(app);
        if (board && board == g_lastBoard
            && !IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)
            && !*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) {
            int i, any = 0;
            for (i = 0; i < FX_BB_MAX; i++) if (g_bb[i].live) { any |= 1; break; }
            for (i = 0; i < FX_M3_MAX; i++) if (g_m3[i].live) { any |= 2; break; }
            if (any && valid_ptr((int)dev) && !IsBadReadPtr(dev, 4)) {
                int vt = *(int*)dev;
                pfn_beginsc_t pBegin = 0;
                pfn_endsc_t pEnd = 0;
                if (valid_ptr(vt) && !IsBadReadPtr((void*)(vt + D3D_DEV_BEGINSC_EARLY), 8)) {
                    int pb = *(int*)(vt + D3D_DEV_BEGINSC_EARLY);
                    int pe = *(int*)(vt + D3D_DEV_ENDSCENE_EARLY);
                    if (valid_ptr(pb) && !IsBadReadPtr((void*)pb, 16))
                        pBegin = (pfn_beginsc_t)pb;
                    if (valid_ptr(pe) && !IsBadReadPtr((void*)pe, 16))
                        pEnd = (pfn_endsc_t)pe;
                }
                if (pBegin && pEnd) {
                    /* NOTE: BeginScene fails here (scene already open at
                     * Present time), so draw straight into the open scene.
                     * No End: the scene isn't ours to close. */
                    if (any & 2) {
                        if (!g_m3seen) { g_m3seen = 1; flogline("present m3live seen"); }
                        m3_draw_all(app);
                    }
                    if (any & 1) fx_draw_billboards(app, NULL);
                    if (!g_presDrawn) { g_presDrawn = 1; flogline("present-phase draws live"); }
                    /* NOTE v4r/v4s: TarBubble emissive-white + hook-forced
                     * unlit-white both proven no-effect: the native draw
                     * uses its black TarBlot texture regardless. The black
                     * blobs ARE stock-faithful tar rendering (v4t nodraw
                     * proved slot2 draws them; TarBlot.png is 98% black). */
                }
            }
        }
    }
    if (orig) return orig(dev, src, dst, wnd, dirty);
    return 0;
}

static void fx_hook_present(int app) {
    int gfx, dev, vt, cur;
    DWORD old;
    if (!valid_ptr(app) || IsBadReadPtr((void*)(app + APP_GFX_OFF), 4)) return;
    gfx = *(int*)(app + APP_GFX_OFF);
    if (!valid_ptr(gfx) || IsBadReadPtr((void*)(gfx + GFX_DEV_OFF), 4)) return;
    dev = *(int*)(gfx + GFX_DEV_OFF);
    if (!valid_ptr(dev) || IsBadReadPtr((void*)dev, 4)) return;
    vt = *(int*)dev;
    if (!valid_ptr(vt) || IsBadReadPtr((void*)(vt + D3D_DEV_PRESENT_EARLY), 4)) return;
    cur = *(int*)(vt + D3D_DEV_PRESENT_EARLY);
    if (cur == (int)fx_present_hook) return;  /* already hooked */
    if (!valid_ptr(cur) || IsBadReadPtr((void*)cur, 16)) return;
    if (!VirtualProtect((void*)(vt + D3D_DEV_PRESENT_EARLY), 4, 0x40, &old)) return;
    g_origPresent = (pfn_present_t)cur;
    *(int*)(vt + D3D_DEV_PRESENT_EARLY) = (int)fx_present_hook;
    VirtualProtect((void*)(vt + D3D_DEV_PRESENT_EARLY), 4, old, &old);
}

static void __thiscall render_apply_impl(void*, void* this_ptr, float* viewMatrix) {
    int app, board;
    int i, any = 0;
    (void)this_ptr;
    if (!g_api) return;
    for (i = 0; i < FX_BB_MAX; i++) if (g_bb[i].live) { any = 1; break; }
    for (i = 0; i < FX_M3_MAX; i++) if (g_m3[i].live) { any |= 2; break; }
    if (!any) return;  /* zero D3D touch when no particles live */
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board || board != g_lastBoard) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;
    /* draws happen in the Present hook (post-world, survives to screen);
     * render_apply only maintains the hook. */
    (void)viewMatrix;
    fx_hook_present(app);
}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {
    int app, board;
    int i, any = 0;
    if (!g_api) return;
    for (i = 0; i < FX_BB_MAX; i++) if (g_bb[i].live) { any = 1; break; }
    if (!any) return;  /* zero D3D touch when no billboards live */
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board || board != g_lastBoard) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;
    /* HUD-phase draw: fires later in the frame than render_apply, survives
     * to Present. NULL view = resolve live VIEW+PROJ from the device. */
    fx_draw_billboards(app, NULL);
    if (!g_textDrawn) {
        g_textDrawn = 1;
        flogline("text-phase billboards drew");
    }
}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { g_lastBoard = 0; bb_clear(); m3_clear(); }
static void __thiscall level_start_impl(void*) { g_lastBoard = 0; bb_clear(); m3_clear(); }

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

#define TIMER_INIT_ADDR   0x00457AD0  /* thiscall(timer), zeroes+1.0s, RET */
#define TIMER_CLEAN_ADDR  0x00457A40  /* thiscall(timer), vtable only, RET */
#define GFX_POS_ADDR      0x00457B50  /* (ECX=out, x,y,z), RET 0xC */
#define TIMER_VT          0x004CF338
#define TIMER_VT_POSE     0x18        /* slot6 = scale pose */
#define TIMER_VT_POSE_EXPECT 0x00457B80
#define MESH_VT_DRAW      0x1C        /* slot7 = BeginFrame+delegate wrapper */
#define MESH_VT_RENDER    0x18        /* slot6 = RenderFull 0x470150 (stable) */
typedef void (__thiscall *mesh_draw6_t)(void* mesh, void* matrix); /* ret4 */
#define REGMAT_ADDR       0x00453B50  /* thiscall(ctx,matrix) ret4: copies
                                       64B [matrix+4] to [ctx+0x224];
                                       ctx+0x154 = device. Wrapper calls it
                                       with (gfx-ish [obj+4], [srcObj+0x2C])
                                       before RenderFull(obj, 0).
                                       NOTE: 0x453B40 is the PREVIOUS fn's
                                       epilogue (pop/pop/ret4) — calling it
                                       smashes the stack (v5i crash). */
typedef void (__thiscall *regmat_t)(void* ctx, void* matrix);
#define LOADER_VT_MESH    0x4C        /* mesh loader slot */
#define APP_TAR_TEX       0x3A0       /* boot-loaded star.png texture object */
#define FX_NATIVE_MESH    -1          /* Mesh(NULL): use App+0x5A4, zero loader risk */
#define FX_NATIVE_SCALE   0.35f
#define FX_M3_MAX         64

typedef void (__thiscall *timer_init_t)(void* timer);
typedef void (__thiscall *timer_clean_t)(void* timer);
typedef void (__thiscall *pose3_t)(void* out, float x, float y, float z);
typedef void (__thiscall *mesh_draw_t)(void* mesh, void* matrix, int zero);

typedef struct {
    int live;
    int lastBoard;
    int mesh;
    int max, life, every, count;
    float x, y, z;
    int follow;
    float spread, up, size;
    float vx, vy, vz, grav;
    int tick;
} fxemit3_t;
typedef struct emit3node_s {
    fxemit3_t d;
    int id;
    struct emit3node_s* next;
} emit3node_t;
static emit3node_t* g_emit3Head = 0;

/* ---- emitters: named, parameterized, mod-driven sources ----
 * Heap-linked, unlimited: each brain holds its own id, no slot budget. */
typedef struct {
    int live;
    int lastBoard;
    void* tex;
    char file[64];
    int max, life, every, count;
    float x, y, z;
    int follow;
    float spread, up, size;
    float cr, cg, cb;
    float vx, vy, vz, grav;
    int tick;
} fxemit_t;
typedef struct emitnode_s {
    fxemit_t d;
    int id;
    struct emitnode_s* next;
} emitnode_t;
static emitnode_t* g_emitHead = 0;
static int g_emitNextId = 1;

extern "C" __declspec(dllexport) int __cdecl ParticleFX_Spawn3D(const fx_req3d_t* r) {
    int k, made = 0, n, board;
    float x, y, z;
    if (!r || IsBadReadPtr((void*)r, sizeof(*r))) return 0;
    if (r->mesh != FX_NATIVE_MESH && !mesh_find(r->mesh)) return 0;
    board = g_lastBoard;
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    if (*(char*)(board + BOARD_PAUSED_FLAG)) return 0;
    if (g_used >= FX_TICK_BUDGET) return 0;
    n = r->count;
    if (n < 1 || n > FX_MAX_PER_CALL) return 0;
    for (k = 0; k < n; k++) {
        if (g_used >= FX_TICK_BUDGET) break;
        x = r->x + spread_cl(r->spread) * frand2();
        y = r->y;
        z = r->z + spread_cl(r->spread) * frand2();
        if (x != x || y != y || z != z) continue;
        made += m3_spawn(x, y, z, r->vx, r->vy, r->vz, r->grav,
                         r->life, r->size, r->up, 0, r->mesh);
    }
    if (made) {
        g_used += made;
        g_spawned += made;
    }
    return made;
}

static emit3node_t* emit3_find(int id) {
    emit3node_t* n;
    if (id < 1) return 0;
    for (n = g_emit3Head; n; n = n->next)
        if (n->id == id && n->d.live) return n;
    return 0;
}

static int emit3_live_count(emit3node_t* n) {
    int i, c = 0;
    for (i = 0; i < FX_M3_MAX; i++)
        if (g_m3[i].live && g_m3[i].emit == n->id)
            c++;
    return c;
}

static int m3eDiagB = 0, m3eTick = 0, m3eLogged = 0;
static void emit3_tick(void) {
    emit3node_t* n;
    int nemis = 0, nok = 0, nfol = 0, nsp = 0;
    for (n = g_emit3Head; n; n = n->next) {
        fxemit3_t* e = &n->d;
        float sx, sy, sz;
        int k, room, live;
        nemis++;
        if (!e->live || e->lastBoard != g_lastBoard) continue;
        nok++;
        if (e->follow) {
            int b = e->follow;
            if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0x200)) { nfol++; continue; }
            if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) { nfol++; continue; }
            sx = *(float*)(b + BALL_POS_X);
            sy = *(float*)(b + BALL_POS_Y);
            sz = *(float*)(b + BALL_POS_Z);
        } else {
            sx = e->x; sy = e->y; sz = e->z;
        }
        if (sx != sx || sy != sy || sz != sz) continue;
        if (--e->tick > 0) continue;
        e->tick = e->every;
        live = emit3_live_count(n);
        room = e->count;
        if (room > e->max - live) room = e->max - live;
        if (g_used >= FX_TICK_BUDGET) continue;
        if (room > FX_TICK_BUDGET - g_used) room = FX_TICK_BUDGET - g_used;
        for (k = 0; k < room; k++) {
            float x = sx + spread_cl(e->spread) * frand2();
            float y = sy;
            float z = sz + spread_cl(e->spread) * frand2();
            if (x != x || y != y || z != z) continue;
            if (m3_spawn(x, y, z, e->vx, e->vy, e->vz, e->grav,
                         (float)e->life, e->size, e->up, n->id, e->mesh)) {
                g_used++;
                g_spawned++;
                nsp++;
            }
        }
    }
    if (m3eDiagB != g_lastBoard) { m3eDiagB = g_lastBoard; m3eTick = 0; m3eLogged = 0; }
    m3eTick++;
    if (!m3eLogged && (nsp > 0 || m3eTick >= 30)) {
        char lb[128];
        int nn;
        m3eLogged = 1;
        nn = wsprintfA(lb, "[particle_fx] m3emit emis=%d ok=%d folbad=%d sp=%d t=%d\r\n",
                       nemis, nok, nfol, nsp, m3eTick);
        flog(lb, nn);
    }
}

extern "C" __declspec(dllexport) int __cdecl ParticleFX_Emitter3D(const fx_emitter3d_t* e) {
    emit3node_t* n;
    if (!e || IsBadReadPtr((void*)e, sizeof(*e))) return 0;
    if (e->mesh != FX_NATIVE_MESH && !mesh_find(e->mesh)) return 0;
    if (e->max < 1 || e->max > 64) return 0;
    if (e->life < 1 || e->life > 600) return 0;
    if (e->every < 1 || e->every > 600) return 0;
    if (e->count < 1 || e->count > 16) return 0;
    for (n = g_emit3Head; n; n = n->next) {
        if (!n->d.live) break;
    }
    if (!n) {
        n = (emit3node_t*)g_op_new(sizeof(emit3node_t));
        if (!n || IsBadReadPtr((void*)n, sizeof(emit3node_t))) return 0;
        n->next = g_emit3Head;
        g_emit3Head = n;
    }
    {
        fxemit3_t* e2 = &n->d;
        e2->live = 1;
        e2->lastBoard = g_lastBoard;
        e2->mesh = e->mesh;
        e2->max = e->max; e2->life = e->life;
        e2->every = e->every; e2->count = e->count;
        e2->x = e->x; e2->y = e->y; e2->z = e->z;
        e2->follow = e->follow;
        e2->spread = spread_cl(e->spread);
        e2->up = (e->up != e->up) ? 0.0f : e->up;
        e2->size = e->size;
        if (e2->size != e2->size || e2->size <= 0.0f) e2->size = FX_NATIVE_SCALE;
        e2->vx = e->vx; e2->vy = e->vy; e2->vz = e->vz;
        e2->grav = (e->grav != e->grav) ? 0.0f : e->grav;
        e2->tick = 0;
    }
    n->id = g_emitNextId++;
    return n->id;
}
static emitnode_t* emit_find(int id) {
    emitnode_t* n;
    if (id < 1) return 0;
    for (n = g_emitHead; n; n = n->next)
        if (n->id == id && n->d.live) return n;
    return 0;
}

static int emit_live_count(emitnode_t* n) {
    int i, c = 0;
    for (i = 0; i < FX_BB_MAX; i++)
        if (g_bb[i].live && g_bb[i].emit == n->id)
            c++;
    return c;
}

static void emit_tick(void) {
    emitnode_t* n;
    for (n = g_emitHead; n; n = n->next) {
        fxemit_t* e = &n->d;
        float sx, sy, sz;
        int k, room, live;
        if (!e->live || e->lastBoard != g_lastBoard) continue;
        if (e->follow) {
            int b = e->follow;
            if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0x200)) continue;
            if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) continue;
            sx = *(float*)(b + BALL_POS_X);
            sy = *(float*)(b + BALL_POS_Y);
            sz = *(float*)(b + BALL_POS_Z);
        } else {
            sx = e->x; sy = e->y; sz = e->z;
        }
        if (sx != sx || sy != sy || sz != sz) continue;
        if (--e->tick > 0) continue;
        e->tick = e->every;
        live = emit_live_count(n);
        room = e->count;
        if (room > e->max - live) room = e->max - live;
        if (g_used >= FX_TICK_BUDGET) continue;
        if (room > FX_TICK_BUDGET - g_used) room = FX_TICK_BUDGET - g_used;
        for (k = 0; k < room; k++) {
            float x = sx + spread_cl(e->spread) * frand2();
            float y = sy + e->up;
            float z = sz + spread_cl(e->spread) * frand2();
            if (x != x || y != y || z != z) continue;
            if (bb_spawn(x, y, z, e->vx, e->vy, e->vz, e->grav,
                         (float)e->life, e->size,
                         e->cr, e->cg, e->cb, n->id, e->tex)) {
                g_used++;
                g_spawned++;
            }
        }
    }
}

extern "C" __declspec(dllexport) int __cdecl ParticleFX_Version(void) {
    return 4;
}

/* Fire-and-forget puff. Returns bubbles spawned (0 = gated/failed).
 * Board comes from the mod's own per-tick tracking; brains call this
 * from their own tick (same thread, board current). */
extern "C" __declspec(dllexport) int __cdecl ParticleFX_Spawn(const particle_req_t* r) {
    int board, app, n, i, made = 0;
    float spread, up, scale, life;
    int kind;
    if (!r || IsBadReadPtr((void*)r, sizeof(*r))) return 0;
    board = g_lastBoard;
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x3C00)) return 0;
    app = get_app_raw();
    if (!app) return 0;
    n = r->count;
    if (n < 1) n = 1;
    if (n > FX_MAX_PER_CALL) n = FX_MAX_PER_CALL;
    if (g_used >= FX_TICK_BUDGET) return 0;
    if (n > FX_TICK_BUDGET - g_used) n = FX_TICK_BUDGET - g_used;
    kind = r->kind;
    if (kind != 0 && kind != 1) kind = 0;
    if (kind == 1) {
        /* billboard: mod-owned pool, drawn in render_apply */
        for (i = 0; i < n; i++) {
            float upb = r->up;
            float x = r->x + spread_cl(r->spread) * frand2();
            float y = r->y + ((upb != upb) ? 0.0f : upb);
            float z = r->z + spread_cl(r->spread) * frand2();
            float vx = r->vx, vy = r->vy, vz = r->vz;
            float grav = r->grav;
            if (vx != vx) vx = 0.0f; if (vy != vy) vy = 0.0f;
            if (vz != vz) vz = 0.0f; if (grav != grav) grav = 0.0f;
            if (x != x || y != y || z != z) continue;
            made += bb_spawn(x, y, z, vx, vy, vz, grav,
                             r->life, r->scale, r->cr, r->cg, r->cb, 0, 0);
        }
        if (made) {
            g_used += made;
            g_spawned += made;
        }
        return made;
    }
    if (!g_ctorOk) return 0;  /* native-bubble path only; billboards skip this */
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

/* Create a named emitter. Heap node, unlimited ids. Loads file once via
 * the game's texture loader. Returns id (>=1), or 0 on failure.
 * Dead nodes are recycled; ids never repeat within a boot. Emitters pause
 * across board changes until the owner Moves them (no stale sources). */
extern "C" __declspec(dllexport) int __cdecl ParticleFX_Emitter(const fx_emitter_t* e) {
    int i, app;
    void* tex = 0;
    char path[64];
    emitnode_t* n;
    if (!e || IsBadReadPtr((void*)e, sizeof(*e))) return 0;
    for (i = 0; i < 64; i++) {
        path[i] = e->file[i];
        if (!e->file[i]) break;
    }
    if (i >= 64) return 0;
    if (e->max < 1 || e->max > 64) return 0;
    if (e->life < 1 || e->life > 600) return 0;
    if (e->every < 1 || e->every > 600) return 0;
    if (e->count < 1 || e->count > 16) return 0;
    app = get_app_raw();
    if (!app) return 0;
    if (i == 0) {
        /* empty file: boot-loaded star, zero loader calls */
        if (IsBadReadPtr((void*)(app + APP_TAR_TEX), 4)) {
            flogline("native star missing");
            return 0;
        }
        tex = *(void**)(app + APP_TAR_TEX);
        if (!tex || IsBadReadPtr(tex, 16)) {
            flogline("native star missing");
            return 0;
        }
    } else {
        int same;
        fx_lower(path, 64);
        same = 1;
        for (i = 0; i < 64; i++) {
            if (path[i] != g_texFail[i]) { same = 0; break; }
            if (!path[i]) break;
        }
        if (same && g_texFail[0]) return 0;
        if (!fx_load_texture(app, path, &tex) || !tex) {
            for (i = 0; i < 64; i++) {
                g_texFail[i] = path[i];
                if (!path[i]) break;
            }
            flogline("emitter texture load failed");
            return 0;
        }
    }
    for (n = g_emitHead; n; n = n->next) {
        if (!n->d.live) break;  /* recycle dead node */
    }
    if (!n) {
        n = (emitnode_t*)g_op_new(sizeof(emitnode_t));
        if (!n || IsBadReadPtr((void*)n, sizeof(emitnode_t))) return 0;
        n->next = g_emitHead;
        g_emitHead = n;
    }
    {
        fxemit_t* e2 = &n->d;
        e2->live = 1;
        e2->lastBoard = g_lastBoard;
        e2->tex = tex;
        for (i = 0; i < 64; i++) {
            e2->file[i] = path[i];
            if (!path[i]) break;
        }
        e2->max = e->max; e2->life = e->life;
        e2->every = e->every; e2->count = e->count;
        e2->x = e->x; e2->y = e->y; e2->z = e->z;
        e2->follow = e->follow;
        e2->spread = spread_cl(e->spread);
        e2->up = (e->up != e->up) ? 0.0f : e->up;
        e2->size = e->size;
        if (e2->size != e2->size || e2->size <= 0.0f) e2->size = 25.0f;
        if (e2->size > FX_MAX_SCALE) e2->size = FX_MAX_SCALE;
        e2->cr = e->cr; e2->cg = e->cg; e2->cb = e->cb;
        e2->vx = e->vx; e2->vy = e->vy; e2->vz = e->vz;
        e2->grav = (e->grav != e->grav) ? 0.0f : e->grav;
        e2->tick = 0;
    }
    n->id = g_emitNextId++;
    return n->id;
}

/* Retarget + re-arm. Clears follow (fixed source from here on). */
extern "C" __declspec(dllexport) int __cdecl ParticleFX_Move(int id, float x, float y, float z) {
    emitnode_t* n = emit_find(id);
    if (!n) {
        emit3node_t* n3;
        for (n3 = g_emit3Head; n3; n3 = n3->next)
            if (n3->id == id && n3->d.live) break;
        if (!n3) return 0;
        if (x != x || y != y || z != z) return 0;
        n3->d.x = x; n3->d.y = y; n3->d.z = z;
        n3->d.follow = 0;
        n3->d.lastBoard = g_lastBoard;
        return 1;
    }
    if (x != x || y != y || z != z) return 0;
    n->d.x = x; n->d.y = y; n->d.z = z;
    n->d.follow = 0;
    n->d.lastBoard = g_lastBoard;
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl ParticleFX_Kill(int id) {
    emitnode_t* n = emit_find(id);
    if (!n) {
        emit3node_t* n3;
        for (n3 = g_emit3Head; n3; n3 = n3->next)
            if (n3->id == id && n3->d.live) break;
        if (!n3) return 0;
        n3->d.live = 0;
        flogline("emitter killed");
        return 1;
    }
    n->d.live = 0;
    flogline("emitter killed");
    return 1;
}

/* ---- 3D mesh particles: mesh registry + pool + native draw ---- */
static meshnode_t* mesh_find(int id) {
    meshnode_t* n;
    if (id < 1) return 0;
    for (n = g_meshHead; n; n = n->next)
        if (n->id == id && n->mesh) return n;
    return 0;
}

/* v5r: persistent load-dest — the loader may fill it frames after the
 * call (native passes a struct field it reads later). Re-checked per
 * frame in draw_all; mesh registers the moment dword 0 goes live. */
static void* g_loadBuf[16];
static int g_loadPending = 0;

static void* mesh_load_game(int app, const char* path) {
    int obj, vt;
    /* v5o: WIDE dest — native passes a struct field (lea 0x244), not a
     * 4B slot; the loader may write past dword 0 (v5l/v5m/v5n load
     * crashes fit a stack smash here). Mesh pointer is dword 0.
     * v5r: dest is the persistent g_loadBuf (async fill possible). */
    void* out;
    void* r;
    typedef void* (__thiscall *meshload_t)(void* obj, const char* path, void** out);
    meshload_t fn;
    /* v5n: one-shot step trace — v5l/v5m die in Time Trial Menu load. */
    static int mltr = 0;
    int mtr = !mltr;
    int i;
    if (mtr) { mltr = 1; flogline("meshload enter"); }
    for (i = 0; i < 16; i++) g_loadBuf[i] = 0;
    if (!valid_ptr(app) || IsBadReadPtr((void*)(app + APP_LOADER_OFF), 4))
        return 0;
    obj = *(int*)(app + APP_LOADER_OFF);
    if (!valid_ptr(obj) || IsBadReadPtr((void*)obj, 4)) return 0;
    if (mtr) flogline("meshload obj ok");
    vt = *(int*)obj;
    if (!valid_ptr(vt) || IsBadReadPtr((void*)(vt + LOADER_VT_MESH), 4)) return 0;
    fn = (meshload_t)(*(int*)(vt + LOADER_VT_MESH));
    if (!fn || IsBadReadPtr((void*)fn, 16)) return 0;
    if (mtr) flogline("meshload fn ok");
    r = fn((void*)obj, path, (void**)g_loadBuf);
    if (mtr) flogline("meshload fn returned");
    out = g_loadBuf[0];
    if (mtr) {
        /* v5q: dump dest[0..3] — mesh may sit past dword 0; EAX harvest
         * REMOVED (returned a code address as "mesh", crashed draws). */
        char lb[128];
        int nn = wsprintfA(lb, "[particle_fx] meshload d0=%d d1=%d d2=%d d3=%d\r\n",
                           (int)g_loadBuf[0], (int)g_loadBuf[1],
                           (int)g_loadBuf[2], (int)g_loadBuf[3]);
        flog(lb, nn);
    }
    /* validate the LOADED mesh as drawable now: vtable + draw slots must
     * read, else refuse (driver falls back to native, no load crash). */
    if (out && valid_ptr((int)out) && !IsBadReadPtr(out, 4)) {
        int mvt = *(int*)out;
        if (valid_ptr(mvt) && !IsBadReadPtr((void*)(mvt + 0x18), 4)
            && !IsBadReadPtr((void*)(mvt + 0x1C), 4)) {
            if (mtr) {
                char lb[96];
                int nn = wsprintfA(lb, "[particle_fx] meshload mvt=%d s6=%d s7=%d\r\n",
                                   mvt, *(int*)(mvt + 0x18),
                                   *(int*)(mvt + 0x1C));
                flog(lb, nn);
            }
            return out;
        }
    }
    /* v5q: EAX channel DISABLED — the loader's EAX is a status/cookie
     * (observed 0x4010914, a code address) not a mesh; harvesting it
     * returned garbage that crashed draws. Dest-only now. */
    (void)r;
    return 0;
}

extern "C" __declspec(dllexport) int __cdecl ParticleFX_Mesh(const char* file) {
    int i, app, same;
    char path[64];
    void* mesh;
    meshnode_t* n;
    if (!file) return FX_NATIVE_MESH;  /* native TarBubble, no loader call */
    if (IsBadReadPtr((void*)file, 1)) return 0;
    for (i = 0; i < 64; i++) {
        if (IsBadReadPtr((void*)(file + i), 1)) return 0;
        path[i] = file[i];
        if (!file[i]) break;
    }
    if (i == 0 || i >= 64) return 0;
    /* v5m: NO case folding — exe's own mesh keys are mixed-case
     * ("Meshes\\Sphere", "Meshes\\Bell"); lowercasing breaks Wine/Linux
     * file lookup and the loader does not fail gracefully (v5l crash). */
    /* sticky refuse: one failed file per boot, never retry */
    same = 1;
    for (i = 0; i < 64; i++) {
        if (path[i] != g_meshFail[i]) { same = 0; break; }
        if (!path[i]) break;
    }
    if (same && g_meshFail[0]) return 0;
    app = get_app_raw();
    if (!app) return 0;
    g_loadPending = 1;
    mesh = mesh_load_game(app, path);
    if (!mesh) {
        for (i = 0; i < 64; i++) {
            g_meshFail[i] = path[i];
            if (!path[i]) break;
        }
        flogline("mesh load failed");
        return 0;
    }
    n = (meshnode_t*)g_op_new(sizeof(meshnode_t));
    if (!n || IsBadReadPtr((void*)n, sizeof(meshnode_t))) return 0;
    n->mesh = mesh;
    for (i = 0; i < 64; i++) {
        n->file[i] = path[i];
        if (!path[i]) break;
    }
    n->id = g_meshNextId++;
    n->next = g_meshHead;
    g_meshHead = n;
    g_loadPending = 0;
    return n->id;
}

static int m3_spawn(float x, float y, float z, float vx, float vy, float vz,
                    float grav, float life, float size, float up,
                    int emit, int mesh) {
    int i;
    if (mesh != FX_NATIVE_MESH && !mesh_find(mesh)) return 0;
    for (i = 0; i < FX_M3_MAX; i++) {
        if (!g_m3[i].live) {
            m3_t* b = &g_m3[i];
            b->live = 1;
            b->x = x; b->y = y; b->z = z;
            b->vx = vx; b->vy = vy; b->vz = vz;
            b->grav = grav;
            if (life != life || life <= 0.0f) life = 60.0f;
            if (life > 600.0f) life = 600.0f;
            b->life = life; b->maxlife = life;
            if (size != size || size <= 0.0f) size = FX_NATIVE_SCALE;
            b->size = size;
            b->up = (up != up) ? 0.0f : up;
            b->emit = emit;
            b->mesh = mesh;
            return 1;
        }
    }
    return 0;
}

static void m3_sim(void) {
    int i;
    for (i = 0; i < FX_M3_MAX; i++) {
        m3_t* b = &g_m3[i];
        if (!b->live) continue;
        b->vy -= b->grav;
        b->x += b->vx; b->y += b->vy; b->z += b->vz;
        b->life -= 1.0f;
        if (b->life <= 0.0f) b->live = 0;
    }
}

static void m3_clear(void) {
    int i;
    for (i = 0; i < FX_M3_MAX; i++) g_m3[i].live = 0;
}

/* one native-drawn mesh puff, slot6 RenderFull direct:
 * buf mirrors the render's stack frame: timer at +0 (68B init),
 * scale-pose out +4, world-pose out +8, draw matrix +4. */
/* -O2 miscompiles the dispatch below (call folded away, verified in .s);
 * pin this unit to -O1 where the slot read + fallback + call all emit. */
__attribute__((optimize("O1")))
static void m3_draw_one6(m3_t* b, void* mesh, void* ctx,
                         timer_init_t pInit, pose3_t pPoseA, pose3_t pPoseB,
                         regmat_t pReg, mesh_draw6_t pDraw6,
                         timer_clean_t pClean) {
    /* v5k: compose the D3D matrix by hand (identity*size + translation).
     * Native poses write scale@timer+4 but world@timer+12 while regmat
     * copies [mstruct+4] — a 4B skew we sidestep with an explicit struct:
     * {pad, m[16]} so [struct+4] IS the matrix. Timer/poses dropped. */
    struct { int pad; float m[16]; } mm;
    int i;
    static int one6trace = 0;
    int tr = !one6trace;
    (void)pInit; (void)pPoseA; (void)pPoseB; (void)pClean;
    if (tr) { one6trace = 1; flogline("one6 enter"); }
    for (i = 0; i < 16; i++) mm.m[i] = 0.0f;
    mm.pad = 0;
    mm.m[0] = b->size; mm.m[5] = b->size; mm.m[10] = b->size;
    mm.m[15] = 1.0f;
    mm.m[12] = b->x; mm.m[13] = b->y + b->up; mm.m[14] = b->z;
    if (tr) flogline("one6 compose ok");
    if (ctx && pReg) {
        pReg(ctx, (void*)&mm);
        if (tr) flogline("one6 reg ok");
    } else if (tr) flogline("one6 reg skip");
    pDraw6(mesh, 0);
    if (tr) flogline("one6 draw0 ok");
}

static int m3_drawnLog = 0;

static void* ball_mesh(int app) {
    int i;
    /* v5s: prefer an already-loaded LIT ball mesh over the unlit tar
     * prototype. Ball_Render draws these lit every frame, so our
     * RenderFull draws come out lit too. First valid wins. */
    static int bmLog = 0;
    if (IsBadReadPtr((void*)(app + APP_BALLMESH_ARR), 16)) return 0;
    for (i = 0; i < 4; i++) {
        void* m;
        int mvt;
        if (IsBadReadPtr((void*)(app + APP_BALLMESH_ARR + i * 4), 4))
            continue;
        m = *(void**)(app + APP_BALLMESH_ARR + i * 4);
        if (!valid_ptr((int)m) || IsBadReadPtr(m, 4)) continue;
        mvt = *(int*)m;
        if (!valid_ptr(mvt)) continue;
        if (IsBadReadPtr((void*)(mvt + MESH_VT_RENDER), 4)) continue;
        if (IsBadReadPtr((void*)(mvt + MESH_VT_DRAW), 4)) continue;
        if (!bmLog) {
            char lb[96];
            int nn;
            bmLog = 1;
            nn = wsprintfA(lb, "[particle_fx] ballmesh idx=%d mvt=%d\r\n",
                           i, mvt);
            flog(lb, nn);
        }
        return m;
    }
    return 0;
}

__attribute__((optimize("O1")))
static void m3_draw_all(int app) {
    int i, drew = 0;
    int tvt;
    timer_init_t pInit;
    timer_clean_t pClean;
    pose3_t pPoseA, pPoseB;
    regmat_t pReg;
    mesh_draw6_t pDraw6;
    void* mesh;
    int mvt;
    int nBadMesh = 0, nBadVt = 0, nBadDraw = 0, mvtSeen = 0, drawSlotSeen = 0;
    meshnode_t* mn;
    if (!valid_ptr(TIMER_INIT_ADDR)
        || IsBadReadPtr((void*)TIMER_INIT_ADDR, 16)) return;
    /* v5r: late-arrival check — if a mesh load was requested and the
     * persistent dest went live since, register it now. */
    if (g_loadPending && g_loadBuf[0]) {
        void* lm = g_loadBuf[0];
        if (valid_ptr((int)lm) && !IsBadReadPtr(lm, 4)) {
            int mvt = *(int*)lm;
            if (valid_ptr(mvt) && !IsBadReadPtr((void*)(mvt + 0x18), 4)
                && !IsBadReadPtr((void*)(mvt + 0x1C), 4)) {
                meshnode_t* n = (meshnode_t*)g_op_new(sizeof(meshnode_t));
                if (n && !IsBadReadPtr((void*)n, sizeof(meshnode_t))) {
                    int i;
                    char lb[96];
                    int nn;
                    n->mesh = lm;
                    for (i = 0; i < 64; i++) { n->file[i] = 0; }
                    n->id = g_meshNextId++;
                    n->next = g_meshHead;
                    g_meshHead = n;
                    g_loadPending = 0;
                    nn = wsprintfA(lb, "[particle_fx] late mesh registered id=%d\r\n",
                                   n->id);
                    flog(lb, nn);
                }
            }
        }
    }
    if (!valid_ptr(TIMER_CLEAN_ADDR)
        || IsBadReadPtr((void*)TIMER_CLEAN_ADDR, 16)) return;
    if (!valid_ptr(GFX_POS_ADDR)
        || IsBadReadPtr((void*)GFX_POS_ADDR, 16)) return;
    pInit = (timer_init_t)TIMER_INIT_ADDR;
    pClean = (timer_clean_t)TIMER_CLEAN_ADDR;
    pPoseB = (pose3_t)GFX_POS_ADDR;
    pReg = (regmat_t)REGMAT_ADDR;
    if (!valid_ptr((int)pReg) || IsBadReadPtr((void*)pReg, 16)) pReg = 0;
    /* resolve scale-pose + draw from live vtables every frame */
    {
        int probe[32];
        int k;
        for (k = 0; k < 32; k++) probe[k] = 0;
        pInit((void*)probe);
        tvt = probe[0];
        pClean((void*)probe);
    }
    if (tvt != TIMER_VT || IsBadReadPtr((void*)(tvt + TIMER_VT_POSE), 4)) {
        static int m3g2 = 0;
        if (!m3g2) { m3g2 = 1; flogline("m3draw gate2 tvt-mismatch"); }
        return;
    }
    pPoseA = (pose3_t)(*(int*)(tvt + TIMER_VT_POSE));
    if (!pPoseA || IsBadReadPtr((void*)pPoseA, 16)) return;
    for (i = 0; i < FX_M3_MAX; i++) {
        m3_t* b = &g_m3[i];
        if (!b->live) continue;
        if (b->mesh == FX_NATIVE_MESH) {
            /* v5s: prefer lit ball mesh; fall back to boot TarBubble */
            void* bm = 0;
            if (!IsBadReadPtr((void*)(app + APP_TAR_MESH), 4)) {
                bm = ball_mesh(app);
                if (bm) { mesh = bm; }
                else mesh = *(void**)(app + APP_TAR_MESH);
            } else {
                mesh = 0;
            }
        } else {
            mn = mesh_find(b->mesh);
            if (!mn) { b->live = 0; continue; }
            mesh = mn->mesh;
        }
        if (!valid_ptr((int)mesh) || IsBadReadPtr(mesh, 4)) { nBadMesh++; b->live = 0; continue; }
        mvt = *(int*)mesh;
        mvtSeen = mvt;
        if (!valid_ptr(mvt)
            || IsBadReadPtr((void*)(mvt + MESH_VT_RENDER), 4)) { nBadVt++; continue; }
        pDraw6 = (mesh_draw6_t)(*(int*)(mvt + MESH_VT_RENDER));
        drawSlotSeen = (int)pDraw6;
        /* v5d: slot reads go stale-zero mid-run (logged render6=0x470150
         * early, 0 by frame 60 — same .rdata addr, file-verified 0x470150).
         * Dispatch the file-verified constant for the known class. */
        if (mvt == 0x4D9C48 && !pDraw6)
            pDraw6 = (mesh_draw6_t)0x00470150;
        if (!pDraw6) { nBadDraw++; continue; }
        {
            /* v5j: ctx = gfx object (regmat reads device at ctx+0x154 and
             * stores matrix at ctx+0x224 — matches GFX_DEV_OFF layout). */
            void* ctx = 0;
            if (!IsBadReadPtr((void*)(app + APP_GFX_OFF), 4)) {
                void* gfx = *(void**)(app + APP_GFX_OFF);
                if (valid_ptr((int)gfx)
                    && !IsBadReadPtr((void*)((char*)gfx + GFX_DEV_OFF), 4))
                    ctx = gfx;
            }
            m3_draw_one6(b, mesh, ctx, pInit, pPoseA, pPoseB, pReg,
                         pDraw6, pClean);
        }
        drew++;
    }
    if (drew && !m3_drawnLog) {
        m3_drawnLog = 1;
        flogline("3D mesh draws live");
    }
    {
        static int m3dB = 0, m3dN = 0, m3dSp = 0;
        if (m3dB != g_lastBoard) { m3dB = g_lastBoard; m3dN = 0; m3dSp = 0; }
        m3dN++;
        if ((drew > 0 && !m3dSp) || (m3dN == 60 && !m3dSp)) {
            char lb[160];
            int nn, lv = 0, tvtok, poseok, meshok = 0;
            int k2;
            m3dSp = 1;
            for (k2 = 0; k2 < FX_M3_MAX; k2++) if (g_m3[k2].live) lv++;
            tvtok = (tvt == TIMER_VT);
            poseok = (pPoseA != 0);
            if (!IsBadReadPtr((void*)(app + APP_TAR_MESH), 4)) {
                void* am = *(void**)(app + APP_TAR_MESH);
                if (valid_ptr((int)am) && !IsBadReadPtr(am, 4)) meshok = 1;
            }
            nn = wsprintfA(lb, "[particle_fx] m3draw tvtok=%d pose=%d appmesh=%d live=%d drew=%d\r\n",
                           tvtok, poseok, meshok, lv, drew);
            flog(lb, nn);
            nn = wsprintfA(lb, "[particle_fx] m3draw2 mvt=%d slot=%d badM=%d badV=%d badD=%d\r\n",
                           mvtSeen, drawSlotSeen, nBadMesh, nBadVt, nBadDraw);
            flog(lb, nn);
        }
    }
}

/* ---- billboard renderer (screen-space TLVERTEX quads) ----
 * World->screen replicates Gfx_TransformX/Y (0x453E90/0x453EB0,
 * byte-verified): screen = world * *(gfx+0x5C)->0x1F8/0x1FC + *(gfx+0x798/0x79C).
 * DrawPrimitiveUP shape replicas 12 native sites (dev, 5=STRIP, count,
 * data, stride; __stdcall, this on stack). Only TLVERTEX (0x044 =
 * XYZRHW|DIFFUSE, header-verified) + blend states are touched; everything
 * restores to game defaults after (no GetRenderState — slot 0xCC faults).
 * Z states untouched: v1 quads draw on top (known tradeoff vs walls). */
#define GFX_SCALE_OFF   0x5C
#define GFX_SX_OFF      0x1F8
#define GFX_SY_OFF      0x1FC
#define GFX_OX_OFF      0x798
#define GFX_OY_OFF      0x79C
#define GFX_VW_OFF      0x15C
#define GFX_VH_OFF      0x160

#define D3D_FVF_TLVERTEX  0x044
#define D3D_FVF_TLVERTEX_TEX1 0x144
#define D3D_FVF_RESTORE   0x112
#define D3D_RS_ZWRITE     14
#define D3D_RS_ZENABLE    7
#define D3D_RS_ABLEND     27
#define D3D_RS_SRCBLEND   19
#define D3D_RS_DSTBLEND   20
#define D3D_RS_CULLMODE   22
#define D3D_CULL_NONE     1
#define D3D_CULL_CCW      3
#define D3D_BLEND_SRCALPHA  5
#define D3D_BLEND_INVSRC    6
#define D3D_TSS_COLOROP   1
#define D3D_TSS_CARG1     2
#define D3D_TSS_CARG2     3
#define D3D_TSS_ALPHAOP   4
#define D3D_TSS_AARG1     5
#define D3D_TSS_AARG2     6
#define D3D_TOP_DISABLE   1
#define D3D_TOP_SELECTARG1 2
#define D3D_TOP_SELECTARG2 3
#define D3D_TOP_MODULATE  4
#define D3D_TA_DIFFUSE    0
#define D3D_TA_TEXTURE    2
#define D3D_PT_STRIP      5
#define D3D_DEV_SETRS     0xC8
#define D3D_DEV_SETTSS    0xFC
#define D3D_DEV_SETUP     0x120
#define D3D_DEV_SETFVF    0x130
#define D3D_DEV_SETTEX    0xF4
#define D3D_DEV_PRESENT   0x3C  /* game-verified: engine calls [dev+0x3C] to present */
#define D3D_DEV_BEGINSC   0x8C
#define D3D_DEV_ENDSCENE  0x90
#define D3D_DEV_GETTRANS  0x98
#define D3DTS_PROJECTION  3
#define D3DTS_VIEW        2
#define TEX_OBJ_D3D       0x04

typedef struct { float x, y, z, rhw; unsigned color; float u, v; } tlvert_t;  /* 28B */

typedef HRESULT (__stdcall *pfn_settss_t)(void*, unsigned, unsigned, unsigned);
typedef HRESULT (__stdcall *pfn_setup_t)(void*, unsigned, unsigned, const void*, unsigned);
typedef HRESULT (__stdcall *pfn_setfvf_t)(void*, unsigned);
typedef HRESULT (__stdcall *pfn_gettrans_t)(void*, unsigned, float*);

/* ---- texture loader: game's own (obj = [App+0x22C], vtable slot 0x58) ---- */
#define APP_LOADER_OFF  0x22C
#define LOADER_VT_LOAD  0x58
#define LOADER_VT_MESH  0x4C
typedef void* (__thiscall *texload_t)(void* obj, const char* path, void** out);

static void* fx_load_texture(int app, const char* path, void** out) {
    int obj, vt;
    texload_t fn;
    if (!valid_ptr(app) || IsBadReadPtr((void*)(app + APP_LOADER_OFF), 4))
        return 0;
    obj = *(int*)(app + APP_LOADER_OFF);
    if (!valid_ptr(obj) || IsBadReadPtr((void*)obj, 4)) return 0;
    vt = *(int*)obj;
    if (!valid_ptr(vt) || IsBadReadPtr((void*)(vt + LOADER_VT_LOAD), 4)) return 0;
    fn = (texload_t)(*(int*)(vt + LOADER_VT_LOAD));
    if (!fn || IsBadReadPtr((void*)fn, 16)) return 0;
    *out = 0;
    fn((void*)obj, path, out);
    if (!*out || IsBadReadPtr(*out, 16)) { *out = 0; return 0; }
    return *out;
}

static float spread_cl(float s) {
    if (s != s || s < 0.0f) s = 0.0f;
    if (s > FX_MAX_SPREAD) s = FX_MAX_SPREAD;
    return s;
}

static void bb_clear(void) {
    int i;
    for (i = 0; i < FX_BB_MAX; i++) g_bb[i].live = 0;
    g_bbDrawn = 0;
    g_textDrawn = 0;
    g_presDrawn = 0;
    g_presBusy = 0;
    g_m3seen = 0;
    g_lastDrew = 0;
    g_natSpawnTick = -1000000;
    g_bbFull = 0;
    g_projBad = 0;
}

static void bb_sim(void) {
    int i;
    for (i = 0; i < FX_BB_MAX; i++) {
        bb_t* b = &g_bb[i];
        if (!b->live) continue;
        b->life -= 1.0f;
        if (b->life <= 0.0f) { b->live = 0; continue; }
        b->vy -= b->grav;
        b->x += b->vx; b->y += b->vy; b->z += b->vz;
    }
}

static int bb_spawn(float x, float y, float z, float vx, float vy, float vz,
                    float grav, float life, float size,
                    float cr, float cg, float cb, int emit, void* tex) {
    int i;
    for (i = 0; i < FX_BB_MAX; i++) {
        if (!g_bb[i].live) {
            bb_t* b = &g_bb[i];
            b->live = 1;
            b->x = x; b->y = y; b->z = z;
            b->vx = vx; b->vy = vy; b->vz = vz;
            b->grav = grav;
            if (life != life || life <= 0.0f) life = FX_BB_DEFAULT_LIFE;
            if (life > FX_MAX_LIFE) life = FX_MAX_LIFE;
            b->life = life; b->maxlife = life;
            if (size != size || size <= 0.0f) size = 25.0f;
            if (size > FX_MAX_SCALE) size = FX_MAX_SCALE;
            b->size = size;
            b->cr = (cr == cr && cr >= 0.0f && cr <= 1.0f) ? cr : 1.0f;
            b->cg = (cg == cg && cg >= 0.0f && cg <= 1.0f) ? cg : 1.0f;
            b->cb = (cb == cb && cb >= 0.0f && cb <= 1.0f) ? cb : 1.0f;
            b->emit = emit;
            b->tex = tex;
            return 1;
        }
    }
    if (!g_bbFull) {
        g_bbFull = 1;
        flogline("billboard pool full (128), drops until slots free");
    }
    return 0;
}

/* game texture objects wrap the raw D3D texture at +0x04: SetTexture must get
 * the raw pointer, never the wrapper (first textured draw would AV). */
static void* fx_raw_tex(void* wrap) {
    int raw;
    if (!wrap) return 0;
    if (!valid_ptr((int)wrap) || IsBadReadPtr((char*)wrap + TEX_OBJ_D3D, 4))
        return 0;
    raw = *(int*)((char*)wrap + TEX_OBJ_D3D);
    if (!valid_ptr(raw) || IsBadReadPtr((void*)raw, 4)) return 0;
    return (void*)raw;
}

/* row-vector convention: clip = world * (view * proj) */
static void fx_mul_vp(const float* V, const float* P, float* C) {
    int i, j, k;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) s += V[i * 4 + k] * P[k * 4 + j];
            C[i * 4 + j] = s;
        }
}

/* returns 0 when behind camera / unprojectable / far off-screen */
static int fx_project(const float* C, float x, float y, float z,
                      float vw, float vh, int ox, int oy,
                      float* sx, float* sy, float* wout) {
    float cx = x * C[0] + y * C[4] + z * C[8] + C[12];
    float cy = x * C[1] + y * C[5] + z * C[9] + C[13];
    float cw = x * C[3] + y * C[7] + z * C[11] + C[15];
    float nx, ny;
    if (!(cw > 0.001f)) return 0;
    nx = cx / cw; ny = cy / cw;
    if (nx != nx || ny != ny) return 0;
    if (nx < -2.0f || nx > 2.0f || ny < -2.0f || ny > 2.0f) return 0;
    *sx = (nx * 0.5f + 0.5f) * vw + (float)ox;
    *sy = (0.5f - ny * 0.5f) * vh + (float)oy;
    *wout = cw;
    return 1;
}

static void fx_draw_billboards(int app, const float* view) {
    int gfx, dev, vt, i, drew = 0, k;
    float vw, vh;
    int ox, oy;
    float proj[16], comb[16];
    void* lastWrap = (void*)1;
    int lastMode = -1;  /* 0 = untextured, 1 = textured */
    pfn_setrs_t pSetRS;
    pfn_settss_t pSetTSS;
    pfn_setup_t pDrawUP;
    pfn_setfvf_t pSetFVF;
    pfn_settex_t pSetTex;
    pfn_gettrans_t pGetTrans;
    const float* V = view;
    float viewBuf[16];
    if (V) {
        if (IsBadReadPtr((void*)V, 64)) return;
        for (k = 0; k < 16; k++)
            if (V[k] != V[k]) return;
    }
    if (IsBadReadPtr((void*)(app + APP_GFX_OFF), 4)) return;
    gfx = *(int*)(app + APP_GFX_OFF);
    if (!valid_ptr(gfx) || IsBadReadPtr((void*)gfx, 0x800)) return;
    if (IsBadReadPtr((void*)(gfx + GFX_DEV_OFF), 4)) return;
    dev = *(int*)(gfx + GFX_DEV_OFF);
    if (!valid_ptr(dev) || IsBadReadPtr((void*)dev, 4)) return;
    vt = *(int*)dev;
    if (!valid_ptr(vt)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_SETRS), 4)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_SETTSS), 4)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_SETUP), 4)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_SETFVF), 4)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_SETTEX), 4)) return;
    if (IsBadReadPtr((void*)(vt + D3D_DEV_GETTRANS), 4)) return;
    pSetRS = (pfn_setrs_t)(*(int*)(vt + D3D_DEV_SETRS));
    pSetTSS = (pfn_settss_t)(*(int*)(vt + D3D_DEV_SETTSS));
    pDrawUP = (pfn_setup_t)(*(int*)(vt + D3D_DEV_SETUP));
    pSetFVF = (pfn_setfvf_t)(*(int*)(vt + D3D_DEV_SETFVF));
    pSetTex = (pfn_settex_t)(*(int*)(vt + D3D_DEV_SETTEX));
    pGetTrans = (pfn_gettrans_t)(*(int*)(vt + D3D_DEV_GETTRANS));
    if (!pSetRS || !pSetTSS || !pDrawUP || !pSetFVF || !pSetTex || !pGetTrans)
        return;
    /* projection matrix from the device; view from caller, or live if NULL */
    for (k = 0; k < 16; k++) proj[k] = 0.0f;
    pGetTrans((void*)dev, D3DTS_PROJECTION, proj);
    if (!V) {
        for (k = 0; k < 16; k++) viewBuf[k] = 0.0f;
        pGetTrans((void*)dev, D3DTS_VIEW, viewBuf);
        for (k = 0; k < 16; k++)
            if (viewBuf[k] != viewBuf[k]) return;
        V = viewBuf;
    }
    if (proj[0] != proj[0] || proj[5] != proj[5] || proj[10] != proj[10]
        || proj[5] < 0.001f || proj[5] > 1000.0f) {
        if (!g_projBad) {
            g_projBad = 1;
            flogline("proj matrix unreadable, billboards skipped");
        }
        return;
    }
    fx_mul_vp(V, proj, comb);
    if (IsBadReadPtr((void*)(gfx + GFX_OX_OFF), 8)) return;
    if (IsBadReadPtr((void*)(gfx + GFX_VW_OFF), 8)) return;
    ox = *(int*)(gfx + GFX_OX_OFF);
    oy = *(int*)(gfx + GFX_OY_OFF);
    vw = *(float*)(gfx + GFX_VW_OFF);
    vh = *(float*)(gfx + GFX_VH_OFF);
    if (vw != vw || vh != vh || vw < 100.0f || vw > 4096.0f
        || vh < 100.0f || vh > 4096.0f) { vw = 800.0f; vh = 600.0f; }
    pSetFVF((void*)dev, D3D_FVF_TLVERTEX_TEX1);
    /* depth-test ON while we draw: the frame has Z disabled (later world+sky
     * passes would otherwise paint straight over us in order). z=0 (nearest)
     * wins every test; entry value is 0, restored below. */
    pSetRS((void*)dev, D3D_RS_ZENABLE, 1);
    pSetRS((void*)dev, D3D_RS_ABLEND, 1);
    pSetRS((void*)dev, D3D_RS_SRCBLEND, D3D_BLEND_SRCALPHA);
    pSetRS((void*)dev, D3D_RS_DSTBLEND, D3D_BLEND_INVSRC);
    pSetRS((void*)dev, D3D_RS_CULLMODE, D3D_CULL_NONE);
    pSetRS((void*)dev, D3D_RS_ZWRITE, 0);
    pSetTSS((void*)dev, 0, D3D_TSS_COLOROP, D3D_TOP_DISABLE);
    for (i = 0; i < FX_BB_MAX; i++) {
        bb_t* b = &g_bb[i];
        float sx, sy, w, h, f;
        int a, rr, gg, bb2, mode;
        void* raw;
        tlvert_t v[4];
        if (!b->live) continue;
        if (!fx_project(comb, b->x, b->y, b->z, vw, vh, ox, oy, &sx, &sy, &w))
            continue;
        /* perspective-correct half-size from the projection y-scale */
        h = b->size * 0.25f * vh * proj[5] / w;
        if (h < 1.0f) h = 1.0f;
        if (h > 512.0f) h = 512.0f;
        if (sx + h < 0.0f || sx - h > vw || sy + h < 0.0f || sy - h > vh)
            continue;
        raw = fx_raw_tex(b->tex);
        mode = (b->tex && raw) ? 1 : 0;
        if (b->tex != lastWrap || mode != lastMode) {
            lastWrap = b->tex;
            lastMode = mode;
            pSetTex((void*)dev, 0, mode ? raw : 0);
            if (!mode) {
                /* untextured: output diffuse color+alpha straight through.
                 * DISABLE renders black (its stage output is void); SELECTARG
                 * routes the vertex color we actually set per quad. */
                pSetTSS((void*)dev, 0, D3D_TSS_COLOROP, D3D_TOP_SELECTARG2);
                pSetTSS((void*)dev, 0, D3D_TSS_CARG2, D3D_TA_DIFFUSE);
                pSetTSS((void*)dev, 0, D3D_TSS_ALPHAOP, D3D_TOP_SELECTARG2);
                pSetTSS((void*)dev, 0, D3D_TSS_AARG2, D3D_TA_DIFFUSE);
            } else {
                pSetTSS((void*)dev, 0, D3D_TSS_COLOROP, D3D_TOP_MODULATE);
                pSetTSS((void*)dev, 0, D3D_TSS_CARG1, D3D_TA_TEXTURE);
                pSetTSS((void*)dev, 0, D3D_TSS_CARG2, D3D_TA_DIFFUSE);
                pSetTSS((void*)dev, 0, D3D_TSS_ALPHAOP, D3D_TOP_MODULATE);
                pSetTSS((void*)dev, 0, D3D_TSS_AARG1, D3D_TA_TEXTURE);
                pSetTSS((void*)dev, 0, D3D_TSS_AARG2, D3D_TA_DIFFUSE);
            }
        }
        f = b->life / b->maxlife;
        if (f < 0.0f) f = 0.0f;
        if (f > 1.0f) f = 1.0f;
        a = (int)(255.0f * f);
        rr = (int)(255.0f * b->cr);
        gg = (int)(255.0f * b->cg);
        bb2 = (int)(255.0f * b->cb);
        if (a < 0) a = 0; if (a > 255) a = 255;
        v[0].x = sx - h; v[0].y = sy - h; v[0].z = 0.0f; v[0].rhw = 1.0f;
        v[1].x = sx + h; v[1].y = sy - h; v[1].z = 0.0f; v[1].rhw = 1.0f;
        v[2].x = sx - h; v[2].y = sy + h; v[2].z = 0.0f; v[2].rhw = 1.0f;
        v[3].x = sx + h; v[3].y = sy + h; v[3].z = 0.0f; v[3].rhw = 1.0f;
        v[0].u = 0.0f; v[0].v = 0.0f;
        v[1].u = 1.0f; v[1].v = 0.0f;
        v[2].u = 0.0f; v[2].v = 1.0f;
        v[3].u = 1.0f; v[3].v = 1.0f;
        v[0].color = v[1].color = v[2].color = v[3].color =
            ((unsigned)a << 24) | ((unsigned)rr << 16)
            | ((unsigned)gg << 8) | (unsigned)bb2;
        g_lastHr = (int)pDrawUP((void*)dev, D3D_PT_STRIP, 2, v, 28);
        drew++;
    }
    g_lastDrew = drew;
    pSetTex((void*)dev, 0, 0);
    pSetRS((void*)dev, D3D_RS_ZENABLE, 0);
    pSetTSS((void*)dev, 0, D3D_TSS_COLOROP, D3D_TOP_MODULATE);
    pSetTSS((void*)dev, 0, D3D_TSS_CARG1, D3D_TA_TEXTURE);
    pSetTSS((void*)dev, 0, D3D_TSS_CARG2, D3D_TA_DIFFUSE);
    pSetTSS((void*)dev, 0, D3D_TSS_ALPHAOP, D3D_TOP_MODULATE);
    pSetTSS((void*)dev, 0, D3D_TSS_AARG1, D3D_TA_TEXTURE);
    pSetTSS((void*)dev, 0, D3D_TSS_AARG2, D3D_TA_DIFFUSE);
    pSetRS((void*)dev, D3D_RS_CULLMODE, D3D_CULL_CCW);
    pSetRS((void*)dev, D3D_RS_ZWRITE, 1);
    pSetRS((void*)dev, D3D_RS_SRCBLEND, D3D_BLEND_SRCALPHA);
    pSetRS((void*)dev, D3D_RS_DSTBLEND, D3D_BLEND_INVSRC);
    pSetRS((void*)dev, D3D_RS_ABLEND, 0);
    pSetFVF((void*)dev, D3D_FVF_RESTORE);
    if (drew && !g_bbDrawn) {
        char lb[64];
        int n;
        g_bbDrawn = 1;
        n = wsprintfA(lb, "[particle_fx] billboards drew %d\r\n", drew);
        flog(lb, n);
    }
    /* throttled live diag: first live particle's world->screen path */
    {
        int di;
        for (di = 0; di < FX_BB_MAX; di++) if (g_bb[di].live) break;
        if (di < FX_BB_MAX && (g_diagTick++ % 600) == 0) {
            float dsx, dsy, dw;
            int dok;
            char lb[192];
            int n;
            dok = fx_project(comb, g_bb[di].x, g_bb[di].y, g_bb[di].z,
                             vw, vh, ox, oy, &dsx, &dsy, &dw);
            n = wsprintfA(lb, "[particle_fx] bbdiag drew=%d hr=%d ok=%d xyz=%d/%d/%d sxsy=%d/%d w=%d vw=%d vh=%d p5=%d v121314=%d/%d/%d\r\n",
                drew, g_lastHr, dok, (int)g_bb[di].x, (int)g_bb[di].y, (int)g_bb[di].z,
                (int)dsx, (int)dsy, (int)dw, (int)vw, (int)vh,
                (int)(proj[5] * 1000.0f),
                (int)V[12], (int)V[13], (int)V[14]);
            flog(lb, n);
        }
    }
}
