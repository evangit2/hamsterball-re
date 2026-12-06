/*
 * mirror.cpp — HamsterBus mirror ball as a standalone HB+ mod (MinGW).
 *
 * The mod does not care about any N:REFLECT object. It mirrors across one
 * plane (X or Z, from mirror.txt in the game dir, default X) through the
 * origin.
 *
 *   - On YOUR ball bumping any NPC ball (onBallBump): that ball becomes a
 *     SECOND PLAYER 1 — its player index is set to 0 alongside the real
 *     P1, and it is stamped BALLTYPE_MIRROR (+0x2CD = 6) so the twin is
 *     still identifiable. A newer touch replaces the old twin (re-stamped
 *     NPC; touching the twin itself does nothing).
 *   - Every frame: the twin gets player 1's exact force input with the
 *     plane axis negated (accumulators only, never pos-written). Same
 *     physics, mirrored drive — it moves as P1 moves, flipped.
 *   - sys.race_reset / level / scene: forget the twin (index and tag stay
 *     on the dead ball, harmless).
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

static int ball_tag(Ball* b)
{
    char *c = (char*)b;
    if (!c || IsBadReadPtr(c, 0xD00)) return -1;
    return (int)(*(c + BALLTAG_OFF));
}

static Ball* player_ball(void); /* defined below */
static void* g_real = NULL;    /* real P1 at mark time (GetPlayer may find the twin) */

static int idx_of(Ball* b)
{
    if (!b || IsBadReadPtr(b, 0x20)) return -99;
    return b->playerID;
}

/* Input source: remembered real P1 if live, else whatever GetPlayer gives. */
static Ball* input_source(void)
{
    char *r = (char*)g_real;
    if (r && !IsBadReadPtr(r, 0xD00)) {
        int idx = *(int*)(r + 0x18);
        if (idx >= 0 && idx <= 3 && *(r + BALLTAG_OFF) != BALLTYPE_MIRROR) {
            float rad;
            LONG bits = *(LONG*)(r + 0x284);
            memcpy(&rad, &bits, 4);
            if (rad > 1.0f && rad < 500.0f) return (Ball*)r;
        }
    }
    return player_ball();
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

/* Twin by scan: whoever carries tag 6 in A's lists (survives body moves). */
static Ball* scan_twin(void)
{
    HBPlusAPI hb;
    Ball* p;
    size_t m = 0, k;
    Ball** list;
    if (!g_api) return NULL;
    hb.ptr = g_api;
    p = player_ball();
    if (p && ball_tag(p) == BALLTYPE_MIRROR) return p;
    list = hb.GetEnemies(&m);
    if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
        for (k = 0; k < m; k++) {
            Ball* b = list[k];
            if (ball_tag(b) == BALLTYPE_MIRROR) {
                char *c = (char*)b;
                float r;
                LONG bits = *(LONG*)(c + 0x284);
                memcpy(&r, &bits, 4);
                if (r > 1.0f && r < 500.0f) return b;
            }
        }
    }
    return NULL;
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
    g_real = NULL;
    n = wsprintfA(lbuf, "[MIRROR] forget (%s)\r\n", why);
    mlog(lbuf, n);
}

/* Twin drive core: force input in, plane axis negated (never pos-written). */
static void write_twin_acc(Ball* twin, float ix, float iy, float iz)
{
    char *b = (char*)twin;
    if (!b || IsBadReadPtr(b, 0x300)) return;
    *(DWORD*)(b + BALL_AI_FLAG) = 0;
    *(float*)(b + BALL_VEL_X) = g_plane_x ? -ix : ix;
    *(float*)(b + BALL_VEL_Y) = iy;
    *(float*)(b + BALL_VEL_Z) = g_plane_x ? iz : -iz;

    if (++g_drive_ticks % 240 == 0) {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[MIRROR] in=(%d,%d,%d)\r\n",
            (int)ix, (int)iy, (int)iz);
        mlog(lbuf, n);
    }
}

/* Direct drive: P1 ball's exact input. */
static void drive_mirror_src(Ball* twin, Ball* player)
{
    char *src = (char*)player;
    if (!src || IsBadReadPtr(src, 0x300)) return;
    write_twin_acc(twin,
        *(float*)(src + BALL_VEL_X),
        *(float*)(src + BALL_VEL_Y),
        *(float*)(src + BALL_VEL_Z));
}

/* Hosted drive: P1 lives in world B; the host publishes its input. */
static void drive_mirror_notes(Ball* twin)
{
    float ix = 0.0f, iy = 0.0f, iz = 0.0f;
    if (!hbus_get(g_bus, "twin.p1x", &ix)) return;
    if (!hbus_get(g_bus, "twin.p1y", &iy)) return;
    if (!hbus_get(g_bus, "twin.p1z", &iz)) return;
    write_twin_acc(twin, ix, iy, iz);
}

static void __thiscall ball_bump_impl(void*, void* p1, void* p2)
{
    Ball* b1 = (Ball*)p1;
    Ball* b2 = (Ball*)p2;
    Ball* side = NULL;
    Ball* other = NULL;
    float size;
    int i1, i2;
    if (!g_bus) return;
    /* The twin never marks: touches involving it are just bumps. */
    if (ball_tag(b1) == BALLTYPE_MIRROR || ball_tag(b2) == BALLTYPE_MIRROR)
        return;
    i1 = idx_of(b1); i2 = idx_of(b2);
    if (i1 >= 0 && i1 <= 3 && !(i2 >= 0 && i2 <= 3)) { side = b1; other = b2; }
    else if (i2 >= 0 && i2 <= 3 && !(i1 >= 0 && i1 <= 3)) { side = b2; other = b1; }
    else return; /* player-player or npc-npc */
    if (!other || IsBadReadPtr(other, 0xD00)) return;

    /* Second player 1: index 0 beside the real P1, tag 6 to tell them apart. */
    other->playerID = 0;
    *((BYTE*)other + BALLTAG_OFF) = BALLTYPE_MIRROR;
    g_mirror = other;
    g_real = side;
    {
        LONG bits = *(LONG*)((char*)other + 0x284);
        memcpy(&size, &bits, 4);
    }
    hbus_set(g_bus, "mirror.size", size);
    hbus_ring(g_bus, "mirror.set");
    g_touches++;
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[TOUCH %lu] twin set, size=%d\r\n",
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
    Ball* twin;
    if (!g_api || !g_bus) return;
    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        forget_mirror("sys.race_reset");
    /* Whoever carries tag 6 in A's lists is the twin (survives moves). */
    twin = scan_twin();
    if (!twin && g_mirror && mirror_valid()) twin = (Ball*)g_mirror;
    hbus_set(g_bus, "mirror.live", twin ? 1.0f : 0.0f);
    if (!twin) return;
    /* Hosted in world B: drive from the host's published P1 input. */
    {
        float v = 0.0f;
        if (hbus_get(g_bus, "twin.hosted", &v) && v != 0.0f) {
            drive_mirror_notes(twin);
            return;
        }
    }
    p = input_source();
    if (!p) return;
    drive_mirror_src(twin, p);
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
