/*
 * bump_detector.cpp — HamsterBus bumper as a standalone HB+ mod (MinGW).
 *
 * Listens for YOUR ball bumping any other ball (onBallBump, either side a
 * player ball idx 0-3) and publishes the OTHER ball's card:
 *   bump.index (LEVEL note: the other ball's player index as a float)
 *   bump.size  (LEVEL note: the other ball's radius)
 *   bump.ai    (LEVEL note: 1 if its AI flag +0xC74 is set, else 0)
 *   bump.type  (LEVEL note: shared type index 0-6, stamp wins over looks)
 * plus one ring of the bump.hit doorbell. Notes are written BEFORE the
 * ring, so a listener that wakes on the ring always sees a matching set.
 *
 * AI flag = ball+0xC74 nonzero (the same byte the native chase gate reads):
 * a normal 8-ball has it set, a chrome ball does not.
 *
 * Log: bump_detector.log (throttled: first bump + one line per 2s while busy).
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static volatile DWORD g_bumps = 0;
static DWORD g_last_log_tick = 0;

static void blog(const char *msg, int len)
{
    HANDLE h = CreateFileA("bump_detector.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static int is_player_ball(Ball* b)
{
    int idx;
    if (!b || IsBadReadPtr(b, 0x20)) return 0;
    idx = b->playerID;
    return idx >= 0 && idx <= 3;
}

static void __thiscall ball_bump_impl(void*, void* p1, void* p2)
{
    Ball* b1 = (Ball*)p1;
    Ball* b2 = (Ball*)p2;
    Ball* other = NULL;
    int idx;
    float size, ai;

    if (!g_bus) return;
    int s1 = is_player_ball(b1), s2 = is_player_ball(b2);
    if (s1 && !s2) other = b2;
    else if (s2 && !s1) other = b1;
    else return;  /* npc-npc, or player-player (incl. the mirror twin) */
    if (!other || IsBadReadPtr(other, 0x300)) return;

    idx = other->playerID;
    size = other->radius;
    ai = (*(BYTE*)((char*)other + 0xC74)) ? 1.0f : 0.0f;

    /* Notes first, ring last — one matching set per ring. */
    hbus_set(g_bus, "bump.index", (float)idx);
    hbus_set(g_bus, "bump.type", (float)hbus_classify_ball(other));
    hbus_set(g_bus, "bump.size", size);
    hbus_set(g_bus, "bump.ai", ai);
    hbus_ring(g_bus, "bump.hit");
    g_bumps++;

    {
        DWORD now = GetTickCount();
        if (now - g_last_log_tick > 2000) {
            char lbuf[128];
            int n;
            g_last_log_tick = now;
            n = wsprintfA(lbuf, "[BUMP %lu] idx=%d size=%d ai=%d\r\n",
                (unsigned long)g_bumps, idx, (int)size, (int)ai);
            blog(lbuf, n);
        }
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Bump Detector"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    blog("[BUS] log=bump_detector.log bumper v1\r\n", 39);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        blog(lbuf, n);
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall game_update_impl(void*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall scene_end_impl(void*) {}
static void __thiscall level_start_impl(void*) {}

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
