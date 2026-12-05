/*
 * signal_mapper.cpp — HamsterBus v1 broker as a standalone HB+ mod (MinGW).
 *
 * Depends on NOTHING but the game + loader: creates (or opens) the shared
 * block, forwards wiring.txt routes (LEVEL copy + PULSE edge-forward),
 * rings "sys.race_reset" whenever the scene pointer changes, and reloads
 * wiring.txt on every change. Any mod — bass proxy or HB+ — can use the
 * bus with hambus.h whether or not this helper is present (first caller
 * creates the block); without the helper there is simply no route
 * forwarding and no sys.race_reset announcements.
 *
 * Log: signal_mapper.log in the game dir. INIT line first, then routes.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define MAX_ROUTES 32
#define MAX_DST 4

struct route_t {
    char src[48];
    char dst[MAX_DST][48];
    int ndst;
    LONG last;
};

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static route_t g_routes[MAX_ROUTES];
static int g_nroutes = 0;
static void* g_last_scene = NULL;

static void hlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("signal_mapper.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* Local string helpers (nocrt has no strchr/strstr/strtok/strncmp). */
static int hlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int heq(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}
static void hcpy(char *d, const char *s, int n)
{
    int i = 0;
    for (; i < n - 1 && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
}

static void route_add(const char *src, const char *dst)
{
    int i;
    if (!src || !src[0] || !dst || !dst[0]) return;
    for (i = 0; i < g_nroutes; i++) {
        if (heq(g_routes[i].src, src, 48)) {
            if (g_routes[i].ndst < MAX_DST) {
                hcpy(g_routes[i].dst[g_routes[i].ndst], dst, 48);
                g_routes[i].ndst++;
            }
            return;
        }
    }
    if (g_nroutes >= MAX_ROUTES) return;
    hcpy(g_routes[g_nroutes].src, src, 48);
    hcpy(g_routes[g_nroutes].dst[0], dst, 48);
    g_routes[g_nroutes].ndst = 1;
    g_routes[g_nroutes].last = 0;
    g_nroutes++;
}

/* Trim trailing spaces in place; returns pointer to first non-space. */
static char *trimline(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    e = s + hlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

static void parse_line(char *line)
{
    char *a, *dsts, *tok;
    char src[64];
    char *s;
    if (!line[0] || line[0] == '#') return;
    /* find "->" by hand */
    a = NULL;
    for (s = line; s[0] && s[1]; s++) {
        if (s[0] == '-' && s[1] == '>') { a = s; break; }
    }
    if (!a) return;
    *a = 0;
    dsts = a + 2;
    s = trimline(line);
    hcpy(src, s, 64);
    if (!src[0]) return;
    /* split dsts on commas by hand */
    tok = dsts;
    while (tok && tok[0]) {
        char *comma, dst[64];
        for (comma = tok; comma[0] && comma[0] != ','; comma++) {}
        if (comma[0]) { *comma = 0; }
        else { comma = NULL; }
        tok = trimline(tok);
        hcpy(dst, tok, 64);
        if (dst[0]) route_add(src, dst);
        tok = comma ? comma + 1 : NULL;
    }
}

static void load_wiring(void)
{
    char path[MAX_PATH];
    HANDLE h;
    g_nroutes = 0;

    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *p = path;
        char *slash = NULL;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else path[0] = 0;
        /* append "wiring.txt" by hand */
        {
            const char *w = "wiring.txt";
            int i = hlen(path), j = 0;
            while (w[j] && i < MAX_PATH - 1) path[i++] = w[j++];
            path[i] = 0;
        }
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        static char buf[4096];
        DWORD got = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char *line = buf;
            buf[got] = 0;
            while (line && line[0]) {
                char *nl = NULL;
                char *p;
                for (p = line; *p; p++) {
                    if (*p == '\n') { nl = p; break; }
                }
                if (nl) *nl = 0;
                parse_line(line);
                if (!nl) break;
                line = nl + 1;
            }
        }
        CloseHandle(h);
        {
            char lbuf[96];
            int n = wsprintfA(lbuf, "[BUS] wiring.txt: %d routes\r\n", g_nroutes);
            hlog(lbuf, n);
        }
        for (int i = 0; i < g_nroutes; i++) {
            for (int j = 0; j < g_routes[i].ndst; j++) {
                char lbuf[160];
                int n = wsprintfA(lbuf, "[BUS]   route %d: %s -> %s\r\n",
                    i, g_routes[i].src, g_routes[i].dst[j]);
                hlog(lbuf, n);
            }
        }
    }
    if (g_nroutes == 0) {
        hlog("[BUS] no wiring.txt, idle (broadcast sys.* still works)\r\n", 57);
    }
}

static void forward_routes(void)
{
    int i, j;
    if (!g_bus) return;
    for (i = 0; i < g_nroutes; i++) {
        float v;
        LONG c;
        if (hbus_get(g_bus, g_routes[i].src, &v)) {
            for (j = 0; j < g_routes[i].ndst; j++)
                hbus_set(g_bus, g_routes[i].dst[j], v);
        }
        if (hbus_count(g_bus, g_routes[i].src, &c)) {
            if (c != g_routes[i].last) {
                g_routes[i].last = c;
                for (j = 0; j < g_routes[i].ndst; j++)
                    hbus_ring(g_bus, g_routes[i].dst[j]);
            }
        }
    }
}

static DWORD WINAPI broker_thread(LPVOID)
{
    /* Wait for the game to settle, then run forever. */
    Sleep(3000);
    if (!g_api) return 0;
    {
        typedef void* (__attribute__((thiscall)) *getscene_t)(void*);
        void** vtable = *(void***)g_api;
        getscene_t fn = (getscene_t)vtable[38];
        while (1) {
            void* scene = NULL;
            Sleep(50);
            if (!g_bus) continue;
            /* Guard the host call like any heap read. */
            if (IsBadReadPtr(g_api, 8)) continue;
            scene = fn(g_api);
            if (scene != g_last_scene) {
                g_last_scene = scene;
                hbus_ring(g_bus, "sys.race_reset");
                load_wiring();
                if (scene) hlog("[BUS] scene change: sys.race_reset rang\r\n", 45);
            }
            if (!scene) continue;
            forward_routes();
        }
    }
    return 0;
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Signal Mapper"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    hlog("[BUS] log=signal_mapper.log helper v1\r\n", 37);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        hlog(lbuf, n);
    }
    load_wiring();
    CreateThread(NULL, 0, broker_thread, NULL, 0, NULL);
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall game_update_impl(void*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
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
