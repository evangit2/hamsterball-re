/*
 * save_keeper.cpp — HamsterBus save keeper as a standalone HB+ mod (MinGW).
 *
 * Owns ONE plain-text file (savegame.txt, game dir): every shared LEVEL
 * note except sys.* is snapshotted there. Any mod reads/writes through the
 * bus itself (hbus_get/hbus_set) — no new API, no registration. A value a
 * mod writes is picked up automatically and persisted; on boot the file is
 * loaded back onto the board before anyone asks.
 *
 * Format (plain text, exact):
 *   # comment lines + blank lines ignored
 *   name=123            whole numbers in decimal (human-editable)
 *   name=0x3F800000     anything else as float bits (exact round-trip)
 * Names may not contain '='. sys.* names are never saved nor loaded.
 *
 * Flush: at most every 2s after a change, plus immediately on scene end /
 * level start. Writes go to savegame.tmp then rename (no half-files).
 *
 * Log: save_keeper.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

static void* g_api = NULL;
static hbus_t* g_bus = NULL;

/* Last-flushed image: valid[i] + value[i] per slot index. */
static int g_have[128];
static float g_last[128];
static DWORD g_last_flush = 0;
static int g_dirty = 0;

static void klog(const char *msg, int len)
{
    HANDLE h = CreateFileA("save_keeper.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* sys.* = runtime chatter, never persisted. */
static int is_sys(const char *name)
{
    return name[0] == 's' && name[1] == 'y' && name[2] == 's' && name[3] == '.';
}

/* Float -> text: decimal when exactly integral, else 0x-bit pattern. */
static int fmt_value(float v, char *out)
{
    int n = 0;
    int iv = (int)v;
    if ((float)iv == v && v > -1000000.0f && v < 1000000.0f) {
        char tmp[16];
        int i = 0, neg = 0, len;
        unsigned int u;
        if (iv == 0) { out[0] = '0'; out[1] = 0; return 1; }
        if (iv < 0) { neg = 1; u = (unsigned int)(-iv); }
        else u = (unsigned int)iv;
        while (u > 0 && i < 15) { tmp[i++] = (char)('0' + (u % 10)); u /= 10; }
        if (neg && i < 15) tmp[i++] = '-';
        len = i;
        while (i > 0) { out[n++] = tmp[--i]; }
        out[n] = 0;
        return n;
    }
    {
        unsigned int bits = *(unsigned int*)&v;
        const char *hex = "0123456789ABCDEF";
        int i;
        out[0] = '0'; out[1] = 'x'; n = 2;
        for (i = 7; i >= 0; i--)
            out[n++] = hex[(bits >> (i * 4)) & 0xF];
        out[n] = 0;
        return n;
    }
}

/* Text -> float. Returns 1 on success. */
static int parse_value(const char *s, float *out)
{
    int i = 0, neg = 0;
    unsigned int v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        i = 2;
        while (s[i]) {
            char c = s[i];
            unsigned int d;
            if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10);
            else break;
            v = (v << 4) | d;
            i++;
        }
        if (i == 2) return 0;
        *out = *(float*)&v;
        return 1;
    }
    if (s[0] == '-') { neg = 1; i = 1; }
    if (!(s[i] >= '0' && s[i] <= '9')) return 0;
    while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (unsigned int)(s[i] - '0'); i++; }
    if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') return 0; /* not ours */
    *out = neg ? -(float)(int)v : (float)(int)v;
    return 1;
}

static void save_path(char *out)
{
    int i = 0;
    GetModuleFileNameA(NULL, out, MAX_PATH);
    {
        char *slash = NULL;
        char *p = out;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else out[0] = 0;
        i = 0; while (out[i]) i++;
    }
    {
        const char *w = "savegame.tmp";
        int j = 0;
        while (w[j] && i < MAX_PATH - 1) out[i++] = w[j++];
        out[i] = 0;
    }
}

static void final_path(char *out)
{
    int i = 0;
    GetModuleFileNameA(NULL, out, MAX_PATH);
    {
        char *slash = NULL;
        char *p = out;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else out[0] = 0;
        i = 0; while (out[i]) i++;
    }
    {
        const char *w = "savegame.txt";
        int j = 0;
        while (w[j] && i < MAX_PATH - 1) out[i++] = w[j++];
        out[i] = 0;
    }
}

/* Full snapshot write (tmp + rename). */
static void flush_file(void)
{
    char tmp[MAX_PATH], fin[MAX_PATH];
    HANDLE h;
    int i, count = 0;
    if (!g_bus) return;
    save_path(tmp);
    final_path(fin);
    h = CreateFileA(tmp, GENERIC_WRITE, 0, NULL,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        klog("[KEEPER] cannot write savegame.tmp\r\n", 37);
        return;
    }
    {
        const char *hdr = "# HamsterBus savegame (plain text). name=decimal or name=0xfloatbits.\r\n";
        DWORD w = 0;
        int hl = 0;
        while (hdr[hl]) hl++;
        WriteFile(h, hdr, (DWORD)hl, &w, NULL);
    }
    for (i = 0; i < HBUS_NLEVEL; i++) {
        hbus_level_t *L = &g_bus->levels[i];
        char line[128], val[16];
        int n = 0, k = 0, vl;
        DWORD w = 0;
        float lv;
        LONG bits;
        if (!L->name[0] || is_sys(L->name)) continue;
        bits = L->vbits;
        memcpy(&lv, &bits, 4);
        while (L->name[k] && n < 100) line[n++] = L->name[k++];
        line[n++] = '=';
        vl = fmt_value(lv, val);
        k = 0;
        while (val[k] && n < 120) line[n++] = val[k++];
        line[n++] = '\r'; line[n++] = '\n';
        WriteFile(h, line, (DWORD)n, &w, NULL);
        g_have[i] = 1;
        g_last[i] = lv;
        count++;
    }
    CloseHandle(h);
    MoveFileA(tmp, fin);
    g_last_flush = GetTickCount();
    g_dirty = 0;
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[KEEPER] flushed %d notes\r\n", count);
        klog(lbuf, n);
    }
}

static void load_file(void)
{
    char fin[MAX_PATH];
    HANDLE h;
    int loaded = 0;
    final_path(fin);
    h = CreateFileA(fin, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        klog("[KEEPER] no savegame.txt yet, starting fresh\r\n", 47);
        return;
    }
    {
        static char buf[8192];
        DWORD got = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char *line = buf;
            buf[got] = 0;
            while (line && line[0]) {
                char *nl = NULL, *eq = NULL, *p;
                for (p = line; *p; p++) {
                    if (*p == '\n') { nl = p; break; }
                    if (*p == '=' && !eq) eq = p;
                }
                if (nl) *nl = 0;
                /* trim trailing \r/spaces */
                {
                    int L = 0;
                    while (line[L]) L++;
                    while (L > 0 && (line[L-1] == '\r' || line[L-1] == ' ' || line[L-1] == '\t'))
                        line[--L] = 0;
                }
                if (line[0] && line[0] != '#' && eq) {
                    float v;
                    *eq = 0;
                    if (parse_value(eq + 1, &v) && !is_sys(line)) {
                        hbus_set(g_bus, line, v);
                        loaded++;
                    }
                }
                if (!nl) break;
                line = nl + 1;
            }
        }
    }
    CloseHandle(h);
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[KEEPER] loaded %d notes\r\n", loaded);
        klog(lbuf, n);
    }
    /* Snapshot the image so the first tick isn't spuriously dirty. */
    {
        int i;
        for (i = 0; i < HBUS_NLEVEL; i++) {
            LONG bb = g_bus->levels[i].vbits;
            g_have[i] = g_bus->levels[i].name[0] ? 1 : 0;
            memcpy(&g_last[i], &bb, 4);
        }
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Save Keeper"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    klog("[BUS] log=save_keeper.log keeper v1\r\n", 38);
    load_file();
}

static void __thiscall game_update_impl(void*) {
    int i, changed = 0;
    DWORD now;
    if (!g_api || !g_bus) return;
    for (i = 0; i < HBUS_NLEVEL; i++) {
        hbus_level_t *L = &g_bus->levels[i];
        float lv;
        LONG bb;
        int has = (L->name[0] && !is_sys(L->name)) ? 1 : 0;
        if (has != g_have[i]) { changed = 1; break; }
        if (has) {
            bb = L->vbits;
            memcpy(&lv, &bb, 4);
            if (lv != g_last[i]) { changed = 1; break; }
        }
    }
    if (changed) g_dirty = 1;
    if (!g_dirty) return;
    now = GetTickCount();
    if (now - g_last_flush > 2000)
        flush_file();
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { if (g_dirty) flush_file(); }
static void __thiscall level_start_impl(void*) { if (g_dirty) flush_file(); }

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
