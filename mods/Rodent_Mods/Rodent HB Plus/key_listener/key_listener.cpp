/*
 * key_listener.cpp — HamsterBus key publisher as a standalone HB+ mod.
 *
 * Every tick it reads the keyboard and puts each watched key on the bus:
 *   - LEVEL note key.<name> = 1 while held, 0 when released.
 *   - PULSE bell key.<name>.hit rung once on the press edge.
 * One kind per name (levels stay readable, bells stay countable).
 * Other mods never touch the keyboard directly — they listen here.
 *
 * Button indices (key.index note): up 1, down 2, left 3, right 4,
 * space 5, 8 is 6. Press writes the index, release drops it back
 * (first button still held wins, else 0).
 *
 * Bindings come from the save file (savegame.txt, kept by save_keeper):
 * bind.<action>=decimal key code, re-read regularly so edits apply live.
 * bind.8 has a second code (bind.82, numpad). Missing = default
 * published back so it lands in the file. Defaults: arrows + space + 8.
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

typedef struct { const char* action; const char* note; const char* hit;
                 const char* bind; const char* bind2; int def1; int def2;
                 int index; } KeyDef;
static const KeyDef kKeys[] = {
    {"up",    "key.up",    "key.up.hit",    "bind.up",    "bind.up2",    200, -1, 1},
    {"down",  "key.down",  "key.down.hit",  "bind.down",  "bind.down2",  208, -1, 2},
    {"left",  "key.left",  "key.left.hit",  "bind.left",  "bind.left2",  203, -1, 3},
    {"right", "key.right", "key.right.hit", "bind.right", "bind.right2", 205, -1, 4},
    {"space", "key.space", "key.space.hit", "bind.space", "bind.space2", 57,  -1, 5},
    {"8",     "key.8",     "key.8.hit",     "bind.8",     "bind.82",     9,   72, 6},
    {NULL, NULL, NULL, NULL, NULL, -1, -1, 0}
};
#define NKEYS 6

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_code1[NKEYS];
static int g_code2[NKEYS];
static int g_prev[NKEYS];
static int g_cur[NKEYS];
static DWORD g_ticks = 0;

/* Bindings live in savegame.txt as bind.<action>=decimal DIK code
 * (kept by save_keeper; sys.* never persists so bind.* round-trips).
 * Missing or 0 -> publish the default so it lands in the file. */
static void refresh_binds(void)
{
    int i;
    for (i = 0; i < NKEYS; i++) {
        float v = 0.0f;
        if (hbus_get(g_bus, kKeys[i].bind, &v) && (int)v > 0) {
            g_code1[i] = (int)v;
        } else {
            g_code1[i] = kKeys[i].def1;
            hbus_set(g_bus, kKeys[i].bind, (float)kKeys[i].def1);
        }
        v = 0.0f;
        if (kKeys[i].def2 > 0) {
            if (hbus_get(g_bus, kKeys[i].bind2, &v) && (int)v > 0) {
                g_code2[i] = (int)v;
            } else {
                g_code2[i] = kKeys[i].def2;
                hbus_set(g_bus, kKeys[i].bind2, (float)kKeys[i].def2);
            }
        } else {
            g_code2[i] = -1;
        }
    }
}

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
    if ((g_ticks % 120) == 0) refresh_binds();  /* picks up edited saves */
    g_ticks++;
    for (i = 0; i < NKEYS; i++) {
        int down = 0;
        if (g_code1[i] > 0 && hb.IsKeyDown(g_code1[i])) down = 1;
        else if (g_code2[i] > 0 && hb.IsKeyDown(g_code2[i])) down = 1;
        g_cur[i] = down;
    }
    for (i = 0; i < NKEYS; i++) {
        int down = g_cur[i];
        hbus_set(g_bus, kKeys[i].note, down ? 1.0f : 0.0f);
        if (down && !g_prev[i]) {
            char lbuf[48];
            int n;
            hbus_ring(g_bus, kKeys[i].hit);
            hbus_set(g_bus, "key.index", (float)kKeys[i].index);
            n = wsprintfA(lbuf, "[KEY] %s down\r\n", kKeys[i].note);
            klog(lbuf, n);
        } else if (!down && g_prev[i]) {
            /* Release: index = first button still down, else 0. */
            int j, held = 0;
            for (j = 0; j < NKEYS; j++) {
                if (g_cur[j]) { held = kKeys[j].index; break; }
            }
            hbus_set(g_bus, "key.index", (float)held);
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
    if (g_bus) refresh_binds();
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
