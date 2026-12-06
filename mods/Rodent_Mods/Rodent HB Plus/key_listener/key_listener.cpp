/*
 * key_listener.cpp — HamsterBus key publisher as a standalone HB+ mod.
 *
 * Every tick it reads the keyboard and puts each watched key on the bus:
 *   - LEVEL note key.<name> = 1 while held, 0 when released.
 *   - PULSE bell key.<name>.hit rung once on the press edge.
 * One kind per name (levels stay readable, bells stay countable).
 * Other mods never touch the keyboard directly — they listen here.
 *
 * Log: key_listener.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* DirectInput key codes (game-proven: 0x09/0x48 already used by maker). */
#define DIK_E      0x12
#define DIK_W      0x11
#define DIK_A      0x1E
#define DIK_S      0x1F
#define DIK_D      0x20
#define DIK_8      0x09
#define DIK_SPACE  0x39
#define DIK_UP     0xC8
#define DIK_DOWN   0xD0
#define DIK_LEFT   0xCB
#define DIK_RIGHT  0xCD
#define DIK_NUM8   0x48

typedef struct { const char* note; const char* hit; int dik1; int dik2; } KeyDef;
static const KeyDef kKeys[] = {
    {"key.8",     "key.8.hit",     DIK_8,     DIK_NUM8},
    {"key.e",     "key.e.hit",     DIK_E,     -1},
    {"key.space", "key.space.hit", DIK_SPACE, -1},
    {"key.up",    "key.up.hit",    DIK_UP,    -1},
    {"key.down",  "key.down.hit",  DIK_DOWN,  -1},
    {"key.left",  "key.left.hit",  DIK_LEFT,  -1},
    {"key.right", "key.right.hit", DIK_RIGHT, -1},
    {"key.w",     "key.w.hit",     DIK_W,     -1},
    {"key.a",     "key.a.hit",     DIK_A,     -1},
    {"key.s",     "key.s.hit",     DIK_S,     -1},
    {"key.d",     "key.d.hit",     DIK_D,     -1},
    {NULL, NULL, -1, -1}
};
#define NKEYS 11

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_prev[NKEYS];

static void klog(const char *msg, int len)
{
    HANDLE h = CreateFileA("key_listener.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Key Listener"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    klog("[BUS] log=key_listener.log keys v1\r\n", 37);
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    int i;
    if (!g_api || !g_bus) return;
    hb.ptr = g_api;
    for (i = 0; i < NKEYS; i++) {
        int down = 0;
        if (hb.IsKeyDown(kKeys[i].dik1)) down = 1;
        else if (kKeys[i].dik2 >= 0 && hb.IsKeyDown(kKeys[i].dik2)) down = 1;
        hbus_set(g_bus, kKeys[i].note, down ? 1.0f : 0.0f);
        if (down && !g_prev[i]) {
            char lbuf[48];
            int n;
            hbus_ring(g_bus, kKeys[i].hit);
            n = wsprintfA(lbuf, "[KEY] %s down\r\n", kKeys[i].note);
            klog(lbuf, n);
        }
        g_prev[i] = down;
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) {}
static void __thiscall level_start_impl(void*) {
    int i;
    for (i = 0; i < NKEYS; i++) g_prev[i] = 0;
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
