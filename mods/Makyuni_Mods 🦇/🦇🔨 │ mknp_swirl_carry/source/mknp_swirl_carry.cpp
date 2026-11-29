/*
 * mknp_swirl_carry.cpp — Swirl ball-drag carry driver (HB+ v2.1, MinGW build)
 *
 * The native Swirl object (Rotator ctor 0x435940, vtable 0x4D5518, slot-11
 * update 0x43B330) spins itself on ANY slot, but its ball-carry loop walks
 * a per-level rider record that only Dizzy-style level init creates. A
 * mod-spawned Swirl (mknp_entities_plus behaviour=Swirl) therefore spins
 * without dragging the ball.
 *
 * This mod replicates the carry mod-side (Woodbridge pattern): every frame
 * it reads the platform's OWN total angle (+0x10E4, the same value the
 * native visual matrix is built from), diffs it against last frame, and
 * rotates balls standing on the platform by exactly that delta. Same
 * source value, same frame => carry matches the visual by construction.
 * No drift, no double-carry (the native loop outputs zero for mod swirls).
 *
 * Target: any object with vtable 0x4D5518 found in the board update list
 * (0x2578) => all Swirl/Rotator natives, any level, zero setup.
 * Balls: board ball list (0x29D4), XZ within radius R of the platform
 * center, |dy| within height H. Y untouched (yaw-only platform).
 *
 * Tuning (loader UI, live): SWIRL_CARRY on/off, R/H sliders, REV toggle
 * flips orbit direction if it ever reads backwards.
 *
 * Author: MAKYUNI / Hamsterbot
 */

#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"

#include <windows.h>

#define malloc nc_malloc
#define free nc_free
#define memcpy nc_memcpy
#define memset nc_memset
#define strlen nc_strlen
#define strcmp nc_strcmp
#define strncmp nc_strncmp
#define memcmp nc_memcmp
#define strncpy nc_strncpy
#define snprintf nc_snprintf

/* Board (Scene) offsets — same game, same layout as entities_plus */
#define BOARD_UPDATE_LIST   0x2578   /* AthenaList of updated objects */
#define BOARD_BALLS         0x29D4   /* AthenaList of balls */
#define BOARD_PAUSED        0x874    /* nonzero while game paused */

/* AthenaList embedded layout */
#define ALIST_COUNT         0x04
#define ALIST_ITEMS         0x40C

/* Swirl/Rotator native layout (objdump-verified on Hamsterball.exe) */
#define SWIRL_VTABLE        0x4D5518 /* set by ctor 0x435940 */
#define SWIRL_POS_X         0x10D8   /* home/pos, written by ctor */
#define SWIRL_POS_Y         0x10DC
#define SWIRL_POS_Z         0x10E0
#define SWIRL_ANGLE         0x10E4   /* total angle, feeds visual matrix */
#define SWIRL_PHASE         0x10E8   /* oscillation phase, not used here */

/* Ball offsets */
#define BALL_X              0x164
#define BALL_Y              0x168
#define BALL_Z              0x16C

#define MAX_SWIRLS          16
#define MAX_BALLS           8

/* ═══════════════ state ═══════════════ */
static IModAPI* g_api     = NULL;
static bool     g_enabled = true;
static float    g_radius  = 150.0f;
static float    g_height  = 60.0f;
static int      g_reverse = 0;

static HMODULE g_module = NULL;
static char g_log_path[MAX_PATH];

/* per-swirl last angle, matched by object pointer, reset per level */
static DWORD g_swirl_obj[MAX_SWIRLS];
static float g_swirl_last[MAX_SWIRLS];
static int   g_swirl_seen[MAX_SWIRLS];
static int   g_swirl_n = 0;
static DWORD g_board_id = 0;   /* board the table was built for */

/* ═══════════════ log (same convention: INIT line, DLL-dir file) ═══════════════ */
static void resolve_log_path(char* out) {
    out[0] = '\0';
    if (g_module) GetModuleFileNameA(g_module, out, MAX_PATH);
    if (!out[0]) GetModuleFileNameA(NULL, out, MAX_PATH);
    char* slash = NULL;
    for (char* p = out; *p; p++) if (*p == '\\') slash = p;
    if (slash) {
        strncpy(slash + 1, "mknp_swirl_carry.log",
                MAX_PATH - (slash + 1 - out) - 1);
    } else {
        strncpy(out, "mknp_swirl_carry.log", MAX_PATH - 1);
        out[MAX_PATH - 1] = '\0';
    }
}

static void log_mod(const char* msg) {
    char path[MAX_PATH];
    if (g_log_path[0]) {
        strncpy(path, g_log_path, MAX_PATH);
        path[MAX_PATH - 1] = '\0';
    } else {
        resolve_log_path(path);
    }
    HANDLE f = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    SetFilePointer(f, 0, NULL, FILE_END);
    DWORD wrote = 0;
    WriteFile(f, msg, (DWORD)strlen(msg), &wrote, NULL);
    WriteFile(f, "\r\n", 2, &wrote, NULL);
    CloseHandle(f);
}

/* ═══════════════ trig (radians Taylor, |x| small — same pattern as entities) ═══════════════ */
static float sc_sin(float x) {
    while (x > 3.14159265f) x -= 6.28318531f;
    while (x < -3.14159265f) x += 6.28318531f;
    float x2 = x * x;
    return x * (1.0f - x2 / 6.0f + x2 * x2 / 120.0f -
                x2 * x2 * x2 / 5040.0f);
}
static float sc_cos(float x) { return sc_sin(x + 1.57079633f); }

/* ═══════════════ per-frame carry ═══════════════ */
static void carry_reset(void) {
    int i;
    for (i = 0; i < MAX_SWIRLS; i++) {
        g_swirl_obj[i] = 0;
        g_swirl_last[i] = 0.0f;
        g_swirl_seen[i] = 0;
    }
    g_swirl_n = 0;
    g_board_id = 0;
}

/* find slot for obj (by pointer), -1 when table full and unknown */
static int carry_slot(DWORD obj, float ang) {
    int i, free0 = -1;
    for (i = 0; i < MAX_SWIRLS; i++) {
        if (g_swirl_obj[i] == obj) return i;
        if (!g_swirl_obj[i] && free0 < 0) free0 = i;
    }
    if (free0 < 0) return -1;
    g_swirl_obj[free0] = obj;
    g_swirl_last[free0] = ang;   /* first sight: no jump */
    g_swirl_seen[free0] = 0;
    if (free0 >= g_swirl_n) g_swirl_n = free0 + 1;
    return free0;
}

static void game_update_carry(DWORD board) {
    DWORD ulist;
    int ucount, ui;
    DWORD* udata;
    char lbuf[128];
    float R, H;
    int rev;

    if (!board || IsBadReadPtr((void*)board, 0x4400)) return;
    if (!IsBadReadPtr((void*)(board + BOARD_PAUSED), 4) &&
        *(int*)(board + BOARD_PAUSED))
        return;   /* pause freezes the driver, lasts stay frozen too */
    if (board != g_board_id) {
        carry_reset();
        g_board_id = board;
    }

    R = g_radius > 0.0f ? g_radius : 150.0f;
    H = g_height > 0.0f ? g_height : 60.0f;
    rev = g_reverse ? -1 : 1;

    ulist = board + BOARD_UPDATE_LIST;
    if (IsBadReadPtr((void*)(ulist + ALIST_COUNT), 4)) return;
    ucount = *(int*)(ulist + ALIST_COUNT);
    if (ucount <= 0 || ucount > 2000) return;
    if (IsBadReadPtr((void*)(ulist + ALIST_ITEMS), 4)) return;
    udata = *(DWORD**)(ulist + ALIST_ITEMS);
    if (!udata || IsBadReadPtr(udata, (unsigned)ucount * 4)) return;

    for (ui = 0; ui < ucount; ui++) {
        DWORD obj = udata[ui];
        float hx, hy, hz, ang, dA, c, s;
        int slot, bi, bcount;
        DWORD* bdata;
        DWORD blist;
        if (!obj || obj < 0x10000) continue;
        if (IsBadReadPtr((void*)obj, 0x10EC)) continue;
        if (*(DWORD*)obj != SWIRL_VTABLE) continue;  /* swirl/rotator only */
        hx = *(float*)(obj + SWIRL_POS_X);
        hy = *(float*)(obj + SWIRL_POS_Y);
        hz = *(float*)(obj + SWIRL_POS_Z);
        ang = *(float*)(obj + SWIRL_ANGLE);
        if (ang != ang) continue;   /* NaN guard */
        slot = carry_slot(obj, ang);
        if (slot < 0) continue;
        dA = (ang - g_swirl_last[slot]) * (float)rev;
        g_swirl_last[slot] = ang;
        if (dA > 0.2f) dA = 0.2f;
        if (dA < -0.2f) dA = -0.2f;
        if (dA == 0.0f) continue;
        c = sc_cos(dA);
        s = sc_sin(dA);

        blist = board + BOARD_BALLS;
        if (IsBadReadPtr((void*)(blist + ALIST_COUNT), 4)) continue;
        bcount = *(int*)(blist + ALIST_COUNT);
        if (bcount <= 0 || bcount > MAX_BALLS + 12) continue;
        if (IsBadReadPtr((void*)(blist + ALIST_ITEMS), 4)) continue;
        bdata = *(DWORD**)(blist + ALIST_ITEMS);
        if (!bdata || IsBadReadPtr(bdata, (unsigned)bcount * 4)) continue;
        for (bi = 0; bi < bcount; bi++) {
            DWORD bb = bdata[bi];
            float qx, qy, qz, dx, dz, dy, nx, nz;
            if (!bb || bb < 0x10000) continue;
            if (IsBadReadPtr((void*)bb, 0x800)) continue;
            qx = *(float*)(bb + BALL_X);
            qy = *(float*)(bb + BALL_Y);
            qz = *(float*)(bb + BALL_Z);
            dx = qx - hx;
            dz = qz - hz;
            if (dx * dx + dz * dz > R * R) continue;
            dy = qy - hy;
            if (dy < 0.0f) dy = -dy;
            if (dy > H) continue;
            /* D3D-convention yaw carry (matches D3DXMatrixRotationY
             * the native visual is built from): x'=x*c+z*s,
             * z'=-x*s+z*c. REV toggle flips both signs. */
            nx = hx + dx * c + dz * s;
            nz = hz - dx * s + dz * c;
            *(float*)(bb + BALL_X) = nx;
            *(float*)(bb + BALL_Z) = nz;
            if (!g_swirl_seen[slot]) {
                g_swirl_seen[slot] = 1;
                snprintf(lbuf, sizeof(lbuf),
                         "  CARRY: obj=0x%X R=%d H=%d rev=%d dA=%d",
                         obj, (int)R, (int)H, rev, (int)(dA * 1000.0f));
                log_mod(lbuf);
            }
        }
    }
}

/* ═══════════════ HB+ glue (17-entry vtable, same shape as entities_plus) ═══════════════ */
static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) {
        void* (*op_delete)(void*) = (void* (*)(void*))0x004BA74D;
        op_delete(thisptr);
    }
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Swirl Carry"; }
static const char* __thiscall get_author(void*) { return "MAKYUNI"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, IModAPI* api) {
    char ibuf[160];
    g_api = api;
    *(void**)((char*)thisptr + 4) = api;
    {
        MEMORY_BASIC_INFORMATION mbi;
        VirtualQuery((void*)&init_impl, &mbi, sizeof(mbi));
        g_module = (HMODULE)mbi.AllocationBase;
    }
    resolve_log_path(g_log_path);
    snprintf(ibuf, sizeof(ibuf),
             "INIT Swirl Carry v01a log=%s", g_log_path);
    log_mod(ibuf);

    {
        CustomButton btn("SWIRL_CARRY", "Swirl Carry");
        btn.defaultState = true;
        HBAPI(api).CreateToggleButton(btn, (HamsterballAPI*)thisptr);
    }
    {
        CustomButton rv("SWIRL_CARRY_REV", "Swirl Carry reverse");
        rv.defaultState = false;
        HBAPI(api).CreateToggleButton(rv, (HamsterballAPI*)thisptr);
    }
    {
        CustomSlider sr("SWIRL_CARRY_R", "Swirl Carry radius", 150.0f);
        HBAPI(api).CreateSlider(sr, (HamsterballAPI*)thisptr);
    }
    {
        CustomSlider sh("SWIRL_CARRY_H", "Swirl Carry height", 60.0f);
        HBAPI(api).CreateSlider(sh, (HamsterballAPI*)thisptr);
    }
    carry_reset();
}

static void __thiscall ball_update(void*, void*) {}
static void __thiscall render_apply(void*, void*, float*) {}
static void __thiscall cycle_option_change(void*, const char*, const char*) {}
static void __thiscall event_collide(void*, void*, char*) {}
static void __thiscall text_render(void*) {}
static void __thiscall ball_bump(void*, void*, void*) {}

static void __thiscall button_toggle(void*, const char* id, bool state) {
    char lbuf[64];
    if (strcmp(id, "SWIRL_CARRY") == 0) {
        g_enabled = state;
        snprintf(lbuf, sizeof(lbuf), "  CARRY: %s",
                 state ? "ON" : "OFF");
        log_mod(lbuf);
    } else if (strcmp(id, "SWIRL_CARRY_REV") == 0) {
        g_reverse = state ? 1 : 0;
        snprintf(lbuf, sizeof(lbuf), "  CARRY: reverse %d", g_reverse);
        log_mod(lbuf);
    }
}

static void __thiscall slider_change(void*, const char* id, float value) {
    char lbuf[64];
    if (strcmp(id, "SWIRL_CARRY_R") == 0) {
        if (value > 0.0f) g_radius = value;
        snprintf(lbuf, sizeof(lbuf), "  CARRY: R=%d", (int)g_radius);
        log_mod(lbuf);
    } else if (strcmp(id, "SWIRL_CARRY_H") == 0) {
        if (value > 0.0f) g_height = value;
        snprintf(lbuf, sizeof(lbuf), "  CARRY: H=%d", (int)g_height);
        log_mod(lbuf);
    }
}

static void __thiscall scene_end(void*) { carry_reset(); }
static void __thiscall level_start(void*) { carry_reset(); }

static void __thiscall game_update(void*) {
    char lbuf[96];
    DWORD board;
    if (!g_api) return;
    if (!g_enabled) return;
    /* adopt live slider values (persist in loader .ini across runs) */
    {
        float r = HBAPI(g_api).GetSliderState("SWIRL_CARRY_R");
        float h = HBAPI(g_api).GetSliderState("SWIRL_CARRY_H");
        if (r > 0.0f) g_radius = r;
        if (h > 0.0f) g_height = h;
        g_enabled = HBAPI(g_api).GetButtonState("SWIRL_CARRY") != 0;
        g_reverse = HBAPI(g_api).GetButtonState("SWIRL_CARRY_REV") != 0;
        if (!g_enabled) return;
    }
    board = (DWORD)HBAPI(g_api).GetScene();
    if (!board) return;
    if (board != g_board_id) {
        snprintf(lbuf, sizeof(lbuf), "  CARRY: board=0x%X R=%d H=%d rev=%d",
                 board, (int)g_radius, (int)g_height, g_reverse);
        log_mod(lbuf);
    }
    game_update_carry(board);
}

static void* g_vtable[17] = {
    (void*)sc_dtor,              // [0]  ~HamsterballAPI
    (void*)get_mod_name,         // [1]  GetModName
    (void*)get_author,           // [2]  GetAuthorName
    (void*)get_version,          // [3]  GetApiVersion
    (void*)get_contributors,     // [4]  GetContributors
    (void*)init_impl,            // [5]  Initialize
    (void*)ball_update,          // [6]  onBallUpdate
    (void*)render_apply,         // [7]  onRenderApply
    (void*)button_toggle,        // [8]  onButtonToggle
    (void*)slider_change,        // [9]  onSliderChange
    (void*)cycle_option_change,  // [10] onCycleOptionChange (v2.0+)
    (void*)game_update,          // [11] onGameUpdate
    (void*)event_collide,        // [12] onEventPlaneCollide
    (void*)text_render,          // [13] onTextRenderLoop
    (void*)ball_bump,            // [14] onBallBump
    (void*)scene_end,            // [15] onSceneEnd
    (void*)level_start,          // [16] onLevelStart
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    void* obj = operator new(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
