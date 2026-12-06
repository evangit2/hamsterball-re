/*
 * mirror.cpp — HamsterBus mirror ball as a standalone HB+ mod (MinGW).
 *
 * The mod does not care about any N:REFLECT object. It mirrors across one
 * plane (X or Z, from mirror.txt in the game dir, default X) through the
 * origin: target = player pos with that axis negated.
 *
 *   - On YOUR ball bumping any NPC ball (onBallBump, either side player
 *     0-3): the other ball becomes THE mirror ball. Stamp BALLTYPE_MIRROR
 *     (+0x2CD = 6) so identity survives any mesh, and publish mirror.set.
 *     A newer touch replaces the old mirror (one mirror at a time).
 *   - Every frame: fly the mirror toward the mirrored spot with steering
 *     forces only (never pos-written — same rule as the maker), AI flag
 *     held at 0 so the native chase never fights the flight.
 *   - sys.race_reset / level / scene: forget the mirror (tag stays on the
 *     dead ball, harmless).
 *
 * Ports: publishes mirror.set (PULSE) + mirror.size (LEVEL note).
 * Listens to: sys.race_reset (forgets the mirror).
 *
 * Log: mirror.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define BALL_VEL_X 0x170
#define BALL_VEL_Y 0x174
#define BALL_VEL_Z 0x178
#define BALL_AI_FLAG 0xC74

static void* g_api = NULL;
static hbus_t* g_bus = NULL;

static void* g_mirror = NULL;
static int g_plane_x = 1;   /* 1 = negate X, 0 = negate Z */
static LONG c_reset = 0;
static DWORD g_touches = 0;
static DWORD g_drive_ticks = 0;

static void mlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("mirror.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* First char X/Z (any case) selects the plane; anything else keeps prior. */
static void load_plane(void)
{
    char path[MAX_PATH];
    HANDLE h;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *p = path, *slash = NULL;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else path[0] = 0;
        {
            const char *w = "mirror.txt";
            int i = 0, j = 0;
            while (path[i]) i++;
            while (w[j] && i < MAX_PATH - 1) path[i++] = w[j++];
            path[i] = 0;
        }
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[16];
        DWORD got = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char c = buf[0];
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c == 'X') g_plane_x = 1;
            else if (c == 'Z') g_plane_x = 0;
        }
        CloseHandle(h);
    }
    {
        char lbuf[48];
        int n = wsprintfA(lbuf, "[MIRROR] plane=%s\r\n", g_plane_x ? "X" : "Z");
        mlog(lbuf, n);
    }
}

static int is_player_ball(Ball* b)
{
    int idx;
    if (!b || IsBadReadPtr(b, 0x20)) return 0;
    idx = b->playerID;
    return idx >= 0 && idx <= 3;
}

static Ball* player_ball(void)
{
    HBPlusAPI hb;
    Ball* p;
    if (!g_api) return NULL;
    hb.ptr = g_api;
    p = hb.GetPlayer();
    if (!p || IsBadReadPtr(p, 0x300)) return NULL;
    {
        float r = p->radius;
        if (r < 1.0f || r > 500.0f) return NULL;
    }
    return p;
}

static int mirror_valid(void)
{
    char *b = (char*)g_mirror;
    if (!b || IsBadReadPtr(b, 0xD00)) return 0;
    if (*(b + BALLTAG_OFF) != BALLTYPE_MIRROR) return 0; /* re-stamped? */
    {
        float r;
        LONG bits = *(LONG*)(b + 0x284);
        memcpy(&r, &bits, 4);
        if (r < 1.0f || r > 500.0f) return 0;
    }
    return 1;
}

static void forget_mirror(const char *why)
{
    char lbuf[48];
    int n;
    g_mirror = NULL;
    n = wsprintfA(lbuf, "[MIRROR] forget (%s)\r\n", why);
    mlog(lbuf, n);
}

/* PD flight toward the mirrored player spot (forces only). */
static void drive_mirror(Ball* player)
{
    char *src = (char*)player;
    char *b = (char*)g_mirror;
    float px, py, pz, pvx, pvy, pvz;
    float des_x, des_y, des_z;
    float bx, by, bz, bvx, bvy, bvz;
    float ex, ey, ez, fx, fy, fz;
    if (!mirror_valid()) { g_mirror = NULL; return; }
    if (IsBadReadPtr(src, 0x300) || IsBadReadPtr(b, 0x300)) return;

    px = *(float*)(src + 0x164);
    py = *(float*)(src + 0x168);
    pz = *(float*)(src + 0x16C);
    pvx = *(float*)(src + BALL_VEL_X);
    pvy = *(float*)(src + BALL_VEL_Y);
    pvz = *(float*)(src + BALL_VEL_Z);

    des_x = g_plane_x ? -px : px;
    des_y = py;
    des_z = g_plane_x ? pz : -pz;

    bx = *(float*)(b + 0x164);
    by = *(float*)(b + 0x168);
    bz = *(float*)(b + 0x16C);
    bvx = *(float*)(b + BALL_VEL_X);
    bvy = *(float*)(b + BALL_VEL_Y);
    bvz = *(float*)(b + BALL_VEL_Z);

    *(DWORD*)(b + BALL_AI_FLAG) = 0;

    ex = des_x - bx; ey = des_y - by; ez = des_z - bz;
    fx = ex * 1.5f + (pvx - bvx) * 0.5f;
    fy = ey * 1.5f + (pvy - bvy) * 0.5f;
    fz = ez * 1.5f + (pvz - bvz) * 0.5f;
    if (fx > 20.0f) fx = 20.0f; if (fx < -20.0f) fx = -20.0f;
    if (fy > 20.0f) fy = 20.0f; if (fy < -20.0f) fy = -20.0f;
    if (fz > 20.0f) fz = 20.0f; if (fz < -20.0f) fz = -20.0f;
    *(float*)(b + BALL_VEL_X) = fx;
    *(float*)(b + BALL_VEL_Y) = fy;
    *(float*)(b + BALL_VEL_Z) = fz;

    if (++g_drive_ticks % 240 == 0) {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[MIRROR] err=(%d,%d,%d)\r\n",
            (int)ex, (int)ey, (int)ez);
        mlog(lbuf, n);
    }
}

static void __thiscall ball_bump_impl(void*, void* p1, void* p2)
{
    Ball* b1 = (Ball*)p1;
    Ball* b2 = (Ball*)p2;
    Ball* other = NULL;
    float size;
    if (!g_bus) return;
    if (is_player_ball(b1)) other = b2;
    else if (is_player_ball(b2)) other = b1;
    else return;
    if (!other || IsBadReadPtr(other, 0xD00)) return;
    if (other->playerID >= 0 && other->playerID <= 3) return; /* player-player */

    g_mirror = other;
    *((BYTE*)other + BALLTAG_OFF) = BALLTYPE_MIRROR;
    {
        LONG bits = *(LONG*)((char*)other + 0x284);
        memcpy(&size, &bits, 4);
    }
    hbus_set(g_bus, "mirror.size", size);
    hbus_ring(g_bus, "mirror.set");
    g_touches++;
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[TOUCH %lu] mirror set, size=%d\r\n",
            (unsigned long)g_touches, (int)size);
        mlog(lbuf, n);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Mirror"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    mlog("[BUS] log=mirror.log mirror v1\r\n", 34);
    load_plane();
}

static void __thiscall game_update_impl(void*) {
    Ball* p;
    if (!g_api || !g_bus) return;
    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        forget_mirror("sys.race_reset");
    p = player_ball();
    if (!p) return;
    if (g_mirror) drive_mirror(p);
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall scene_end_impl(void*) { forget_mirror("scene end"); }
static void __thiscall level_start_impl(void*) {
    load_plane();
    forget_mirror("level start");
}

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
