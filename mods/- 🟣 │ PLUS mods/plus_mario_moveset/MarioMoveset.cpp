/*
 * MarioMoveset.cpp — libsm64 Mario moveset for Hamsterball Plus (HB+ v2.1)
 *
 * v01: proof-of-life. Statically links libsm64, loads a user-supplied
 * SM64 US ROM (baserom.us.z64 next to this DLL) at init, creates one Mario
 * on first player-ball tick over a flat test floor, ticks him from arrow
 * keys + Space/X/Z, drives ball P1 position from Mario state, prints state
 * to the loader console (ShowConsole=1).
 *
 * No level collision feed yet (v02), no Mario rendering yet (v03).
 * Mario runs over an infinite-feeling 10000x10000 test floor at y=0 while
 * the real level geometry is ignored.
 *
 * Author: BookwormKevin / Hamsterbot
 */
#include "HamsterballAPI.h"
#include "libsm64/libsm64.h"
#include "mw_geo.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

static void con(const char* fmt, ...); /* defined below, used by render code */

/* DirectInput keycodes */
#define DIK_LSHIFT  0x2A
#define DIK_LCTRL   0x1D
#define DIK_X       0x2D
#define DIK_UP    0xC8
#define DIK_LEFT  0xCB
#define DIK_RIGHT 0xCD
#define DIK_DOWN  0xD0

/* ═══════════════ libsm64 state (static, never on the class) ═══════════════ */

static IModAPI*   g_api        = nullptr;
static bool       g_enabled    = true;
static bool       g_rom_ready  = false;
static int32_t    g_mario_id   = -1;
static uint8_t*   g_rom        = nullptr;
static bool       g_lazy_inited   = false;
static bool       g_surfaces_loaded = false;
static bool       g_drive_ball  = false;
static uint32_t   g_tick       = 0;

/* Mario texture atlas: SM64_TEXTURE_WIDTH x SM64_TEXTURE_HEIGHT RGBA */
static uint8_t g_mario_texture[SM64_TEXTURE_WIDTH * SM64_TEXTURE_HEIGHT * 4];

/* ═══════════════ v03 D3D8 render (manual device vtable, no d3d8.h) ═══════════════
 * Device slots are standard frozen D3D8 (SetRenderState=50/Get=51 verified
 * against the binary by other mods; RS numbers verified: LIGHTING=137,
 * ZENABLE=7, CULLMODE=22). State entry values are saved + restored. */

#define D3D_FVF_MARIO   0x152u   /* XYZ | NORMAL | DIFFUSE | TEX1 (uv unused) */
#define D3DPT_TRIANGLELIST 4u
#define D3DRS_LIGHTING  137u
#define D3DRS_ZENABLE   7u
#define D3DRS_CULLMODE  22u
#define D3DCULL_NONE    1u
#define D3DFMT_A8R8G8B8 21u
#define D3DPOOL_MANAGED 1u
#define D3DTSS_COLOROP  1u
#define D3DTSS_COLORARG1 2u
#define D3DTOP_SELECTARG1 2u
#define D3DTA_DIFFUSE   0u

typedef long (__stdcall *d3d_rs_fn)(void* dev, unsigned state, unsigned val);
typedef long (__stdcall *d3d_grs_fn)(void* dev, unsigned state, unsigned* val);
typedef long (__stdcall *d3d_tex_fn)(void* dev, unsigned stage, void* tex);
typedef long (__stdcall *d3d_tss_fn)(void* dev, unsigned stage, unsigned type, unsigned val);
typedef long (__stdcall *d3d_vs_fn)(void* dev, unsigned fvf);
typedef long (__stdcall *d3d_up_fn)(void* dev, unsigned prim, unsigned count, const void* data, unsigned stride);
typedef long (__stdcall *d3d_ct_fn)(void* dev, unsigned w, unsigned h, unsigned lv, unsigned use, unsigned fmt, unsigned pool, void** out);
typedef long (__stdcall *d3d_lock_fn)(void* tex, unsigned lv, void* locked, const void* rect, unsigned flags);
typedef long (__stdcall *d3d_unlock_fn)(void* tex, unsigned lv);
typedef long (__stdcall *d3d_gtex_fn)(void* dev, unsigned stage, void** tex);
typedef long (__stdcall *d3d_gtss_fn)(void* dev, unsigned stage, unsigned type, unsigned* val);
typedef long (__stdcall *d3d_tr_fn)(void* dev, unsigned state, const float* m);
typedef long (__stdcall *d3d_gtr_fn)(void* dev, unsigned state, float* m);

#define D3DTS_VIEW 2u
#define D3DTS_PROJECTION 3u
#define D3DTS_WORLD 256u
#define D3DTSS_COLORARG2 3u

static float g_ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
static float g_mf[3] = { 0, 0, 0 }; /* Mario feet (render scale pivot) */
/* world scale: collision feeds at 2x, Mario simulates full-size in a doubled
 * world (relatively half-size), outputs scale back to 1x. Exact for ints. */
#define MARIO_WORLD_SCALE 2.0f
#define MARIO_OUT_SCALE   0.5f
static float g_glued[3] = { 0, 0, 0 };
static int g_glued_init = 0;
static int g_plane_2x = 0;       /* safety-plane Y in sim (2x) units */
static float g_spawn_full[3] = { 0, 0, 0 }; /* level spawn (full-scale) */
static int g_plane_rest = 0;     /* ticks resting on the safety plane */
static unsigned g_tick_max = 0;
static unsigned g_tick_t0 = 0;
static int sim_n = 0; /* catch-up ticks owed this call */
static float g_pass_vm[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
static int g_pass_vm_ok = 0;

typedef struct { int pitch; void* bits; } d3d_locked_t;

static void* g_mario_devtex = NULL;
static int    g_mario_tex_ok = 0;
static unsigned g_draw_count = 0;
static unsigned g_last_tris = 0;
static const char* g_draw_phase = "none";
static long g_rc_ct = -999, g_rc_lock = -999, g_rc_up = -999, g_rc_vs = -999, g_rc_st = -999;
static int g_rc_logged = 0;
static bool g_tick_dead = false;

/* ride mode: ball becomes an invisible camera anchor glued to Mario */
#define BALL_OFF_RADIUS 0x284
#define BALL_OFF_GRAV   0x2A4
#define BALL_OFF_ACCX   0x170
#define BALL_OFF_ACCY   0x174
#define BALL_OFF_ACCZ   0x178
static bool g_ride_active = false;
static float g_saved_radius = 26.0f;
static float g_saved_grav = 5.0f;

static void mario_ride_apply(Ball* ball) {
    char* b = (char*)ball;
    if (g_ride_active) return;
    g_saved_radius = *(float*)(b + BALL_OFF_RADIUS);
    g_saved_grav = *(float*)(b + BALL_OFF_GRAV);
    *(float*)(b + BALL_OFF_RADIUS) = 0.01f; /* invisible anchor */
    *(float*)(b + BALL_OFF_GRAV) = 0.0f;    /* no self-motion */
    g_ride_active = true;
    con("[Mario] RIDE on (r=%.1f g=%.1f saved)", g_saved_radius, g_saved_grav);
}

static void mario_ride_remove(Ball* ball) {
    char* b;
    if (!g_ride_active || !ball) return;
    b = (char*)ball;
    *(float*)(b + BALL_OFF_RADIUS) = g_saved_radius;
    *(float*)(b + BALL_OFF_GRAV) = g_saved_grav;
    g_ride_active = false;
    con("[Mario] RIDE off (restored)");
}

/* interleaved XYZ|N|DIFFUSE|UV, max tris per tick (stride 36) */
#define MARIO_DRAW_TRIS SM64_GEO_MAX_TRIANGLES
static float g_draw[MARIO_DRAW_TRIS * 3 * 9];

static void* mario_rdev(void) {
    void* app;
    void* gfx;
    void* rdev;
    if (!g_api) return NULL;
    app = g_api->GetApp();
    if (!app) return NULL;
    gfx = *(void**)((char*)app + 0x174);
    if (!gfx) return NULL;
    rdev = *(void**)((char*)gfx + 0x154);
    return rdev;
}

static void mario_upload_tex(void* rdev) {
    void** v;
    d3d_ct_fn ct;
    d3d_lock_fn lk;
    d3d_unlock_fn ul;
    void* tex = NULL;
    d3d_locked_t lr;
    int y;
    if (g_mario_tex_ok) return;
    g_mario_tex_ok = 1; /* once: never retry a failed upload */
    if (!rdev || IsBadReadPtr(*(void**)rdev, 4)) return;
    v = *(void***)rdev;
    ct = (d3d_ct_fn)v[20];
    g_rc_ct = ct(rdev, SM64_TEXTURE_WIDTH, SM64_TEXTURE_HEIGHT, 1, 0,
           D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex);
    if (g_rc_ct != 0 || !tex) return;
    lk = (d3d_lock_fn)(*(void***)tex)[15];
    g_rc_lock = lk(tex, 0, &lr, NULL, 0);
    if (g_rc_lock != 0 || !lr.bits) return;
    /* RGBA (libsm64) -> A8R8G8B8, row by row (pitch may exceed width) */
    for (y = 0; y < SM64_TEXTURE_HEIGHT; y++) {
        unsigned char* src = &g_mario_texture[(size_t)y * SM64_TEXTURE_WIDTH * 4];
        unsigned char* dst = (unsigned char*)lr.bits + (size_t)y * (size_t)lr.pitch;
        int x;
        for (x = 0; x < SM64_TEXTURE_WIDTH; x++) {
            dst[x * 4 + 0] = src[x * 4 + 2]; /* B */
            dst[x * 4 + 1] = src[x * 4 + 1]; /* G */
            dst[x * 4 + 2] = src[x * 4 + 0]; /* R */
            dst[x * 4 + 3] = src[x * 4 + 3]; /* A */
        }
    }
    ul = (d3d_unlock_fn)(*(void***)tex)[16];
    ul(tex, 0);
    g_mario_devtex = tex;
    con("[Mario] TEX uploaded %dx%d", SM64_TEXTURE_WIDTH, SM64_TEXTURE_HEIGHT);
}

/* Geometry scratch buffers (tick requires them; contents used in v03) */
#define MARIO_MAX_TRIS SM64_GEO_MAX_TRIANGLES
static float g_geo_pos[MARIO_MAX_TRIS * 9];
static float g_geo_nrm[MARIO_MAX_TRIS * 9];
static float g_geo_col[MARIO_MAX_TRIS * 9];
static float g_geo_uv[MARIO_MAX_TRIS * 6];

/* Flat test floor: 10000x10000 at y=0, upward winding (+Y normal) */
#define FLOOR_HALF 5000
static struct SM64Surface g_test_floor[2] = {
    { 0, 0, 0, { {-FLOOR_HALF,0,-FLOOR_HALF}, {-FLOOR_HALF,0,FLOOR_HALF}, {FLOOR_HALF,0,FLOOR_HALF} } },
    { 0, 0, 0, { {-FLOOR_HALF,0,-FLOOR_HALF}, {FLOOR_HALF,0,FLOOR_HALF},  {FLOOR_HALF,0,-FLOOR_HALF} } },
};

static bool g_have_console = false;

static void con(const char* fmt, ...) {
    if (!g_have_console) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printf("%s\n", buf);
    fflush(stdout);
}

static void MarioMod_EnsureConsole(void) {
    /* With -mwindows, msvcrt stdout is not wired to the loader's console.
     * Re-wire once if a console exists. Guarded: no console => no-op. */
    static bool wired = false;
    if (wired) return;
    wired = true;
    if (GetConsoleWindow() != NULL) {
        g_have_console = true;
        freopen("CONOUT$", "w", stdout);
        setvbuf(stdout, NULL, _IONBF, 0);
    }
}

static void MarioMod_DllDir(char* out, size_t outLen) {
    HMODULE hm = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&MarioMod_DllDir, &hm);
    GetModuleFileNameA(hm, out, (DWORD)outLen);
    char* slash = strrchr(out, '\\');
    if (slash) slash[1] = '\0';
}

static void MarioMod_LoadRom(void) {
    char dir[MAX_PATH] = {0};
    char path[MAX_PATH * 2] = {0};
    MarioMod_DllDir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%sbaserom.us.z64", dir);

    FILE* f = fopen(path, "rb");
    if (!f) {
        con("[Mario] ROM NOT FOUND: %s -- drop your SM64 US ROM there as baserom.us.z64", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size != 8388608) {
        con("[Mario] ROM wrong size: %ld bytes (want 8388608). Not a clean US ROM?", size);
        fclose(f);
        return;
    }
    g_rom = (uint8_t*)malloc((size_t)size);
    if (!g_rom) { fclose(f); con("[Mario] ROM malloc failed"); return; }
    size_t got = fread(g_rom, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { free(g_rom); g_rom = nullptr; con("[Mario] ROM short read"); return; }

    sm64_global_init(g_rom, g_mario_texture);
    con("[Mario] GLOBAL_INIT_OK");
    float fh = sm64_surface_find_floor_height(0.0f, 100.0f, 0.0f);
    con("[Mario] INIT rom=8388608 floor_pre=%d (expect miss, surfaces load at spawn)", (int)fh);
    /* NOTE: floor surfaces load at first spawn (see below); the real
     * floor check prints after static_surfaces_load. */
    g_rom_ready = true;
}

static void mario_draw(unsigned ntris) {
    void* rdev;
    void** v;
    d3d_rs_fn rs;
    d3d_grs_fn grs;
    d3d_tex_fn st;
    d3d_gtex_fn gt;
    d3d_tss_fn tss;
    d3d_gtss_fn gtss;
    d3d_tr_fn str;
    d3d_gtr_fn gtr;
    d3d_vs_fn vs;
    d3d_up_fn up;
    unsigned save_light = 1, save_z = 0, save_cull = 0;
    unsigned save_top = 4, save_a1 = 2, save_a2 = 0;
    void* save_tex = NULL;
    float save_world[16], save_view[16], save_proj[16];
    unsigned i, t;
    if (ntris == 0 || ntris > MARIO_DRAW_TRIS) return;
    g_draw_phase = "rdev";
    rdev = mario_rdev();
    if (!rdev || IsBadReadPtr(*(void**)rdev, 4)) return;
    g_draw_phase = "upload";
#ifdef _MSC_VER
    __try {
#endif
    mario_upload_tex(rdev);
#ifdef _MSC_VER
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (!g_rc_logged) {
            g_rc_logged = 2;
            con("[Mario] UPLOAD FAULT code=0x%X: continuing untextured (vertex colors)",
                (unsigned)GetExceptionCode());
        }
    }
#endif
    v = *(void***)rdev;
    rs = (d3d_rs_fn)v[50];
    grs = (d3d_grs_fn)v[51];
    st = (d3d_tex_fn)v[61];
    gt = (d3d_gtex_fn)v[60];
    tss = (d3d_tss_fn)v[63];
    gtss = (d3d_gtss_fn)v[62];
    str = (d3d_tr_fn)v[37];
    gtr = (d3d_gtr_fn)v[38];
    vs = (d3d_vs_fn)v[76];
    up = (d3d_up_fn)v[72];
    /* interleave XYZ (sim runs 2x, scale out to 1x) | normal | diffuse | UV */
    for (t = 0; t < ntris; t++) {
        for (i = 0; i < 3; i++) {
            float* d = &g_draw[(size_t)(t * 3 + i) * 9];
            unsigned rr, gg, bb;
            d[0] = g_geo_pos[(size_t)(t * 9) + i * 3 + 0] * MARIO_OUT_SCALE;
            d[1] = g_geo_pos[(size_t)(t * 9) + i * 3 + 1] * MARIO_OUT_SCALE;
            d[2] = g_geo_pos[(size_t)(t * 9) + i * 3 + 2] * MARIO_OUT_SCALE;
            d[3] = g_geo_nrm[(size_t)(t * 9) + i * 3 + 0];
            d[4] = g_geo_nrm[(size_t)(t * 9) + i * 3 + 1];
            d[5] = g_geo_nrm[(size_t)(t * 9) + i * 3 + 2];
            rr = (unsigned)(g_geo_col[(size_t)(t * 9) + i * 3 + 0] * 255.0f);
            gg = (unsigned)(g_geo_col[(size_t)(t * 9) + i * 3 + 1] * 255.0f);
            bb = (unsigned)(g_geo_col[(size_t)(t * 9) + i * 3 + 2] * 255.0f);
            if (rr > 255) rr = 255; if (gg > 255) gg = 255; if (bb > 255) bb = 255;
            *(unsigned*)&d[6] = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
            d[7] = g_geo_uv[(size_t)(t * 6) + i * 2 + 0];
            d[8] = g_geo_uv[(size_t)(t * 6) + i * 2 + 1];
        }
    }
    /* save entry state, draw fullbright textured, restore */
    g_draw_phase = "save";
    grs(rdev, D3DRS_LIGHTING, &save_light);
    grs(rdev, D3DRS_ZENABLE, &save_z);
    grs(rdev, D3DRS_CULLMODE, &save_cull);
    gtss(rdev, 0, D3DTSS_COLOROP, &save_top);
    gtss(rdev, 0, D3DTSS_COLORARG1, &save_a1);
    gtss(rdev, 0, D3DTSS_COLORARG2, &save_a2);
    gt(rdev, 0, &save_tex);
    gtr(rdev, D3DTS_WORLD, save_world);
    gtr(rdev, D3DTS_VIEW, save_view);
    gtr(rdev, D3DTS_PROJECTION, save_proj);
    {
        static int vm_cmp = 0;
        if (!vm_cmp && g_pass_vm_ok) {
            vm_cmp = 1;
            con("[Mario] VM dev=%.2f,%.2f,%.2f,%.2f pass=%.2f,%.2f,%.2f,%.2f",
                save_view[0], save_view[1], save_view[2], save_view[3],
                g_pass_vm[0], g_pass_vm[1], g_pass_vm[2], g_pass_vm[3]);
        }
    }
    g_draw_phase = "state";
    rs(rdev, D3DRS_LIGHTING, 0);
    rs(rdev, D3DRS_ZENABLE, 1);
    rs(rdev, D3DRS_CULLMODE, D3DCULL_NONE);
    tss(rdev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    tss(rdev, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    str(rdev, D3DTS_WORLD, g_ident); /* entity phase leaves a stale world matrix */
    if (g_pass_vm_ok) str(rdev, D3DTS_VIEW, g_pass_vm); /* loader view beats stale device view */
    vs(rdev, D3D_FVF_MARIO);
    g_rc_vs = 0;
    st(rdev, 0, NULL);
    g_draw_phase = "draw";
    g_rc_up = up(rdev, D3DPT_TRIANGLELIST, ntris, g_draw, 36);
    if (!g_rc_logged) {
        unsigned char* px = g_mario_texture;
        g_rc_logged = 1;
        con("[Mario] RC ct=%d lock=%d vs=%d up=%d tex=%s px0=%02X%02X%02X%02X dif0=0x%08X uv0=%.3f,%.3f",
            (int)g_rc_ct, (int)g_rc_lock, (int)g_rc_vs, (int)g_rc_up,
            g_mario_devtex ? "set" : "NULL", px[0], px[1], px[2], px[3],
            *(unsigned*)&g_draw[6], g_draw[7], g_draw[8]);
    }
    g_draw_phase = "restore";
    str(rdev, D3DTS_WORLD, save_world);
    str(rdev, D3DTS_VIEW, save_view);
    str(rdev, D3DTS_PROJECTION, save_proj);
    st(rdev, 0, (void*)save_tex);
    tss(rdev, 0, D3DTSS_COLOROP, save_top);
    tss(rdev, 0, D3DTSS_COLORARG1, save_a1);
    tss(rdev, 0, D3DTSS_COLORARG2, save_a2);
    rs(rdev, D3DRS_CULLMODE, save_cull);
    rs(rdev, D3DRS_ZENABLE, save_z);
    rs(rdev, D3DRS_LIGHTING, save_light);
    if ((++g_draw_count % 600) == 0)
        con("[Mario] draws=%u tris=%u", g_draw_count, ntris);
}

/* ═══════════════ mod class (no new virtuals: vtable stays at 17) ═══════════════ */

class MarioMoveset : public HamsterballAPI {
public:
    const char* GetModName() override    { return "Mario Moveset"; }
    const char* GetAuthorName() override { return "BookwormKevin"; }
    const char* GetContributors() override { return "Hamsterbot"; }
    int GetApiVersion() override        { return HAMSTERBALL_API_VERSION; }

    void Initialize(IModAPI* modApi) override {
        g_api = modApi;
        MarioMod_EnsureConsole();

        CustomButton btn("MARIO_MOVES", "Mario Moveset");
        btn.defaultState = true;
        modApi->CreateToggleButton(btn, this);

        CustomButton drive("MARIO_DRIVE", "Mario Drives Ball");
        drive.defaultState = true;
        modApi->CreateToggleButton(drive, this);

        /* Remappable controls (Space is the pause key: never bind it). */
        modApi->RegisterCustomControl("MARIO_A", CustomControl(DIK_LSHIFT));
        modApi->RegisterCustomControl("MARIO_B", CustomControl(DIK_LCTRL));
        modApi->RegisterCustomControl("MARIO_Z", CustomControl(DIK_X));

        con("[Mario] INIT mod=v05e lshift=A lctrl=B X=Z, all remappable (ROM loads lazily at first tick)");
        /* ROM + global_init deferred to first ball tick: if the game dies
         * before any level loads, our engine code never ran. */
    }

    void onButtonToggle(const char* buttonId, bool newState) override {
        if (strcmp(buttonId, "MARIO_MOVES") == 0) {
            g_enabled = newState;
            con("[Mario] %s", g_enabled ? "ENABLED" : "DISABLED");
        }
        if (strcmp(buttonId, "MARIO_DRIVE") == 0) {
            g_drive_ball = newState;
            con("[Mario] DRIVE %s", g_drive_ball ? "ON" : "OFF");
        }
    }

    void onSceneEnd() override {
        if (g_mario_id >= 0) {
            Ball* pb = g_api ? g_api->GetPlayer() : NULL;
            mario_ride_remove(pb);
            sm64_mario_delete(g_mario_id);
            g_mario_id = -1;
            g_last_tris = 0;
            g_glued_init = 0;
            g_plane_rest = 0;
            g_tick_dead = false;
            g_surfaces_loaded = false;
            con("[Mario] level end, mario deleted");
        }
    }

    void onRenderApply(void* this_ptr, float* viewMatrix) override {
        Scene* sc;
        (void)this_ptr;
        if (!g_enabled || g_mario_id < 0 || g_last_tris == 0) return;
        if (!g_api) return;
        if (viewMatrix) {
            int k;
            for (k = 0; k < 16; k++) g_pass_vm[k] = viewMatrix[k];
            if (!g_pass_vm_ok) {
                g_pass_vm_ok = 1;
                con("[Mario] VM pass=%.2f,%.2f,%.2f,%.2f",
                    viewMatrix[0], viewMatrix[1], viewMatrix[2], viewMatrix[3]);
            }
        }
        sc = g_api->GetScene();
        if (!sc) return;
        if (*(unsigned char*)((char*)sc + 0x874)) return; /* paused: stages dead */
#ifdef _MSC_VER
        __try {
#endif
        mario_draw(g_last_tris);
#ifdef _MSC_VER
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            static bool logged = false;
            void* rd2;
            void** vv;
            d3d_rs_fn rs2;
            d3d_tex_fn st2;
            if (!logged) {
                logged = true;
                con("[Mario] DRAW FAULT code=0x%X phase=%s: render disabled",
                    (unsigned)GetExceptionCode(), g_draw_phase);
            }
            /* best-effort state restore: our SetVertexShader/Texture may have
             * stuck and would corrupt all later game draws (ntdll crash). */
#ifdef _MSC_VER
            __try {
#endif
            rd2 = mario_rdev();
            if (rd2 && !IsBadReadPtr(*(void**)rd2, 4)) {
                vv = *(void***)rd2;
                rs2 = (d3d_rs_fn)vv[50];
                st2 = (d3d_tex_fn)vv[61];
                st2(rd2, 0, NULL);
                ((d3d_tss_fn)vv[63])(rd2, 0, D3DTSS_COLOROP, 4u);
                ((d3d_tss_fn)vv[63])(rd2, 0, D3DTSS_COLORARG1, 2u);
                ((d3d_tr_fn)vv[37])(rd2, D3DTS_WORLD, g_ident);
                rs2(rd2, D3DRS_LIGHTING, 1);
                rs2(rd2, D3DRS_ZENABLE, 0);
            }
#ifdef _MSC_VER
            } __except (EXCEPTION_EXECUTE_HANDLER) { }
#endif
            g_last_tris = 0; /* stop drawing, keep ticking */
        }
#endif
    }

    void onBallUpdate(Ball* ball) override {
        if (!g_enabled || !g_api || !ball) return;
        if (ball->playerID != 0) return;

        if (!g_lazy_inited) {
            g_lazy_inited = true;
            con("[Mario] FIRST_TICK: loading ROM now");
            MarioMod_LoadRom();
            if (!g_rom_ready) { con("[Mario] ROM load failed, mod inert"); return; }
        }
        if (!g_rom_ready) return;

        /* 30Hz sim on any framerate: catch-up ticks (max 3/call) */
        {
            static unsigned mw_last = 0;
            static unsigned rate_n = 0, rate_t0 = 0;
            unsigned now = GetTickCount();
            if (!rate_t0) rate_t0 = now;
            if (!mw_last) mw_last = now;
            sim_n = 0;
            while (now - mw_last >= 33 && sim_n < 3) {
                mw_last += 33;
                sim_n++;
            }
            if (sim_n == 0) return;
            if (++rate_n >= 300) {
                con("[Mario] RATE 300 ticks in %ums (%uHz x1000) tickmax=%ums", now - rate_t0,
                    300000u / (now - rate_t0 ? now - rate_t0 : 1), g_tick_max);
                rate_n = 0; rate_t0 = now; g_tick_max = 0;
            }
        }
        if (g_tick_dead) return; /* fault already logged: stay out of the way */

        /* watchdog: did the GAME move the anchor since we glued it?
         * A separation means checkpoint respawn: bring Mario to the ball. */
        if (g_drive_ball && g_glued_init && g_mario_id >= 0) {
            float wx = ball->pos_x - g_glued[0];
            float wy = ball->pos_y - g_glued[1];
            float wz = ball->pos_z - g_glued[2];
            if (wx * wx + wy * wy + wz * wz > 2500.0f) {
                con("[Mario] BALLMOVED d=(%d,%d,%d): checkpoint follow",
                    (int)wx, (int)wy, (int)wz);
                sm64_mario_delete(g_mario_id);
                g_mario_id = sm64_mario_create(ball->pos_x * MARIO_WORLD_SCALE,
                                              ball->pos_y * MARIO_WORLD_SCALE + 100.0f,
                                              ball->pos_z * MARIO_WORLD_SCALE);
                con("[Mario] RESPAWN id=%d at ball", (int)g_mario_id);
                return;
            }
        }

        if (g_mario_id < 0) {
            if (!g_surfaces_loaded) {
                const char* lvl = NULL;
                Scene* sc = g_api->GetScene();
                if (sc && sc->name) lvl = mw_file_for_scene(sc->name);
                if (lvl) {
                    char dir[MAX_PATH] = {0};
                    struct SM64Surface* tris = NULL;
                    int ng = 0, ns = 0, nd = 0, pl = 0;
                    int nt;
                    MarioMod_DllDir(dir, sizeof(dir));
                    con("[Mario] LEVEL scene=%s file=%s", sc->name, lvl);
                    nt = mw_load_level(dir, lvl, &tris, &ng, &ns, &nd, &pl);
                    if (nt > 0 && tris) {
                        sm64_static_surfaces_load(tris, (uint32_t)nt);
                        free(tris);
                        g_plane_2x = pl;
                        con("[Mario] SURF level=%d geoms=%d skipped=%d degen=%d plane2x=%d",
                            nt, ng, ns, nd, pl);
                    } else {
                        if (tris) free(tris);
                        g_plane_2x = 0;
                        sm64_static_surfaces_load(g_test_floor, 2);
                        con("[Mario] SURF fallback test floor (parse failed)");
                    }
                } else {
                    g_plane_2x = 0;
                    sm64_static_surfaces_load(g_test_floor, 2);
                    con("[Mario] SURF fallback test floor (scene=%s)",
                        (sc && sc->name) ? sc->name : "(null)");
                }
                g_surfaces_loaded = true;
            }
            float fh = sm64_surface_find_floor_height(0.0f, 100.0f, 0.0f);
            con("[Mario] SURF_OK floor=%d (want 0)", (int)fh);
            g_mario_id = sm64_mario_create(ball->pos_x * MARIO_WORLD_SCALE,
                                           ball->pos_y * MARIO_WORLD_SCALE + 100.0f,
                                           ball->pos_z * MARIO_WORLD_SCALE);
            g_spawn_full[0] = ball->pos_x; g_spawn_full[1] = ball->pos_y; g_spawn_full[2] = ball->pos_z;
            g_plane_rest = 0;
            con("[Mario] SPAWN id=%d floor_check=%d (want 0)", (int)g_mario_id, (int)fh);
            if (g_mario_id < 0) return;
        }

        struct SM64MarioInputs in;
        float sx = (g_api->IsKeyDown(DIK_RIGHT) ? 1.0f : 0.0f) -
                   (g_api->IsKeyDown(DIK_LEFT)  ? 1.0f : 0.0f);
        float sy = (g_api->IsKeyDown(DIK_UP)   ? 1.0f : 0.0f) -
                   (g_api->IsKeyDown(DIK_DOWN) ? 1.0f : 0.0f);
        /* camera-relative: negative row2 = camera forward (verified inverted) */
        if (g_pass_vm_ok) {
            float fx = -g_pass_vm[2], fz = -g_pass_vm[10];
            float len = fx * fx + fz * fz;
            if (len > 0.0001f) {
                len = sqrtf(len);
                in.camLookX = fx / len;
                in.camLookZ = fz / len;
            } else { in.camLookX = 0.0f; in.camLookZ = 1.0f; }
            {
                static int cam_logged = 0;
                if (!cam_logged) {
                    cam_logged = 1;
                    con("[Mario] CAM fwd=%.2f,%.2f", in.camLookX, in.camLookZ);
                }
            }
        } else { in.camLookX = 0.0f; in.camLookZ = 1.0f; }
        in.stickX = sx;
        in.stickY = sy;
        in.buttonA = g_api->IsKeyDown(g_api->GetCustomControlKey("MARIO_A").dikCode) ? 1 : 0;
        in.buttonB = g_api->IsKeyDown(g_api->GetCustomControlKey("MARIO_B").dikCode) ? 1 : 0;
        in.buttonZ = g_api->IsKeyDown(g_api->GetCustomControlKey("MARIO_Z").dikCode) ? 1 : 0;

        struct SM64MarioState st;
        struct SM64MarioGeometryBuffers geo;
        g_tick_t0 = GetTickCount();
        geo.position = g_geo_pos;
        geo.normal = g_geo_nrm;
        geo.color = g_geo_col;
        geo.uv = g_geo_uv;
        geo.numTrianglesUsed = 0;

        for (int sim_i = 0; sim_i < sim_n && !g_tick_dead; sim_i++) {
        if (g_tick == 0 && sim_i == 0)
            con("[Mario] TICK1 mario=(%d,%d,%d)", (int)st.position[0], (int)st.position[1], (int)st.position[2]);
#ifdef _MSC_VER
        __try {
#endif
        sm64_mario_tick_phys(g_mario_id, &in, &st);
#ifdef _MSC_VER
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            con("[Mario] PHYS FAULT code=0x%X: ticking disabled",
                (unsigned)GetExceptionCode());
            g_tick_dead = true;
        }
        /* world-scale out: internal sim runs 2x, everything else is 1x */
        if (!g_tick_dead) {
            st.position[0] *= MARIO_OUT_SCALE;
            st.position[1] *= MARIO_OUT_SCALE;
            st.position[2] *= MARIO_OUT_SCALE;
            st.velocity[0] *= MARIO_OUT_SCALE;
            st.velocity[1] *= MARIO_OUT_SCALE;
            st.velocity[2] *= MARIO_OUT_SCALE;
        }
        if (!g_tick_dead) __try {
#else
        if (!g_tick_dead) {
#endif
        sm64_mario_tick_geo(g_mario_id, &geo, &st);
#ifdef _MSC_VER
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            con("[Mario] GEO FAULT code=0x%X: ticking disabled",
                (unsigned)GetExceptionCode());
            g_tick_dead = true;
        }
#else
        }
#endif
        } /* end catch-up sim loop */
        if (g_tick == 0 && !g_tick_dead)
            con("[Mario] TICK1_OK pos=(%d,%d,%d) act=0x%X",
                (int)st.position[0], (int)st.position[1], (int)st.position[2],
                (unsigned)st.action);
        /* never sleep: sleep/wake actions freeze on this toolchain, idle instead */
        if (!g_tick_dead &&
            (st.action == 0x0C4002DA || st.action == 0x0C4002DB ||
             st.action == 0x0C4002DC || st.action == 0x0C4002DD)) {
            sm64_set_mario_action(g_mario_id, 0x0C400201);
            con("[Mario] NOSLEEP act was 0x%X", (unsigned)st.action);
        }
        g_last_tris = geo.numTrianglesUsed;
        /* safety-plane rescue: resting on the net ~3s -> back to spawn */
        if (g_plane_2x && st.position[1] < (float)g_plane_2x * MARIO_OUT_SCALE + 80.0f)
            g_plane_rest++;
        else
            g_plane_rest = 0;
        if (g_plane_rest > 90) {
            g_plane_rest = 0;
            con("[Mario] PLANERESCUE from y=%d", (int)st.position[1]);
            sm64_mario_delete(g_mario_id);
            g_mario_id = sm64_mario_create(g_spawn_full[0] * MARIO_WORLD_SCALE,
                                          g_spawn_full[1] * MARIO_WORLD_SCALE + 100.0f,
                                          g_spawn_full[2] * MARIO_WORLD_SCALE);
            con("[Mario] RESPAWN id=%d at spawn", (int)g_mario_id);
            return;
        }
        {
            unsigned dt = GetTickCount() - g_tick_t0;
            if (dt > g_tick_max) g_tick_max = dt;
        }
        g_mf[0] = st.position[0]; g_mf[1] = st.position[1]; g_mf[2] = st.position[2];

        if (g_drive_ball) {
            char* b = (char*)ball;
            mario_ride_apply(ball);
            /* glue anchor ABOVE Mario (clears ground trigger volumes that
             * keep killing it); kill self-motion */
            ball->pos_x = st.position[0];
            ball->pos_y = st.position[1] + 120.0f;
            ball->pos_z = st.position[2];
            ball->prev_pos_x = ball->pos_x;
            ball->prev_pos_y = ball->pos_y;
            ball->prev_pos_z = ball->pos_z;
            *(float*)(b + BALL_OFF_ACCX) = 0.0f;
            *(float*)(b + BALL_OFF_ACCY) = 0.0f;
            *(float*)(b + BALL_OFF_ACCZ) = 0.0f;
            *(float*)(b + 0x17C) = 0.0f;
            *(float*)(b + 0x180) = 0.0f;
            *(float*)(b + 0x184) = 0.0f;
            g_glued[0] = ball->pos_x; g_glued[1] = ball->pos_y; g_glued[2] = ball->pos_z;
            g_glued_init = 1;
        } else {
            mario_ride_remove(ball);
        }

        if ((++g_tick % 10) == 0 || g_tick < 5) {
            con("[Mario] t=%u mario=%d,%d,%d ball=%d,%d,%d act=0x%X anim=%d vy=%d tris=%u drive=%d",
                g_tick, (int)st.position[0], (int)st.position[1], (int)st.position[2],
                (int)ball->pos_x, (int)ball->pos_y, (int)ball->pos_z,
                (unsigned)st.action, (int)st.animID, (int)st.velocity[1],
                (unsigned)geo.numTrianglesUsed, g_drive_ball ? 1 : 0);
        }
    }
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    return new MarioMoveset();
}
