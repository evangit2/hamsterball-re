/*
 * stock.cpp — body pack: the three brainless classics (HB+ MinGW).
 *
 * Defines 8BALL / FIREBALL / GLASSBALL bodies in code (no brains, so they
 * run pure native). COLDBALL is NOT here — coldball.dll owns that name,
 * and two definers would collide (first wins, second logged+skipped).
 *
 * Requires: badball_foundry.dll. Log: stock.log next to this DLL.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "foundry_api.h"

static void* g_api = NULL;
static int g_installed = 0;
static int g_registered = 0;
static char g_logPath[260];

static void slog(const char* msg, int len) {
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

static void def_body(foundry_body_fn def, const char* name,
    float radius, float tr, float tg, float tb,
    float er, float eg, float eb, int emi_on) {
    foundry_body_t b;
    int i;
    nc_memset(&b, 0, sizeof(b));
    for (i = 0; i < 31 && name[i]; i++) b.name[i] = name[i];
    b.name[i] = 0;
    b.radius = radius;
    b.tint[0]=tr; b.tint[1]=tg; b.tint[2]=tb;
    b.emi[0]=er; b.emi[1]=eg; b.emi[2]=eb;
    b.emi_on = emi_on;
    b.mesh[0]='8'; b.mesh[1]='b'; b.mesh[2]='a';
    b.mesh[3]='l'; b.mesh[4]='l'; b.mesh[5]=0;
    def(&b);
}

static void try_register(void) {
    HMODULE h;
    foundry_version_fn ver;
    foundry_body_fn def;
    if (g_registered) return;
    h = GetModuleHandleA("badball_foundry.dll");
    if (!h) return;
    ver = (foundry_version_fn)GetProcAddress(h, "Foundry_Version");
    if (!ver || ver() != 3) return;
    def = (foundry_body_fn)GetProcAddress(h, "Foundry_DefineBody");
    if (!def) return;
    def_body(def, "8BALL", 35.0f,
        1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0);
    def_body(def, "FIREBALL", 26.0f,
        1.0f, 0.45f, 0.2f, 1.0f, 0.3f, 0.1f, 1);
    def_body(def, "GLASSBALL", 20.0f,
        0.9f, 0.95f, 1.0f, 0.0f, 0.0f, 0.0f, 0);
    g_registered = 1;
    slog("[stock] 3 bodies defined: 8BALL FIREBALL GLASSBALL\r\n", 52);
}

/* ---- mod vtable ---- */

static void* __thiscall st_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "StockBodies"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    dll_dir_plus(g_logPath, sizeof(g_logPath), "stock.log");
    slog("[stock] INIT log=stock.log 3 native bodies\r\n", 44);
    try_register();
}

static void __thiscall game_update_impl(void*) {
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        slog("[stock] installed (bodies only, no brain)\r\n", 43);
    }
    try_register();
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall scene_end_impl(void*) {}
static void __thiscall level_start_impl(void*) {}

static void* g_vtable[17] = {
    (void*)st_dtor,            // [0]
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
