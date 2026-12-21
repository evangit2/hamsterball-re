/*
 * hamsterbus.cpp — HamsterBus carrier mod (HB+ v3, MinGW, nocrt).
 *
 * The bus itself as ONE editable DLL: every HamsterBus citizen talks to
 * the shared block through the exports below instead of compiling its
 * own copy of the logic from hambus.h. Grow the protocol HERE (a new
 * channel kind, bigger tables, a string channel) and every citizen
 * picks it up by resolving the new exports — no citizen rebuilds.
 *
 *   Citizens still open the "HamsterBus_v1" file mapping directly with
 *   their vendored hambus.h (LEVEL/PULSE/classify — unchanged, bitwise
 *   compatible). This DLL owns the block and adds the string channel:
 *
 *   STR channel (v2): a fixed registry of named strings in its OWN
 *   mapping ("HamsterBus_Str_v2") — a file mapping cannot grow after
 *   creation, and citizens create the v1 block at v1 size. Writer
 *   claims/fills a slot; readers copy out under a seqlock (even
 *   sequence = stable). One writer per name by convention; last write
 *   wins. Strings are capped at HBUS_STR_MAX (63 chars + NUL) —
 *   canonical race paths ("levels\Tower\CustomTower") fit comfortably.
 *
 * Exports (all __cdecl, extern "C"):
 *   int  HamsterBus_Version(void)                    -> 2
 *   int  HamsterBus_SetStr(const char* name, const char* value)
 *   int  HamsterBus_GetStr(const char* name, char* out, int outSize)
 *                                                    copied len, or -1
 *   int  HamsterBus_ClearStr(const char* name)
 *
 * Load order doesn't matter: the carrier also ensures the v1 mapping
 * exists at v1 size, and creates/stamps the STR mapping on first use.
 * Citizens with only a vendored hambus.h keep working with no carrier
 * present (LEVEL/PULSE only; STR exports resolve to NULL).
 *
 * Requires: HB+ v3 loader, Mods/ folder. No game hooks, no .text
 * patches — init opens/creates the block and logs. Log: hamsterbus.log
 * next to the DLL.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- string registry: its OWN mapping ("HamsterBus_Str_v2") ----
 * A file mapping cannot grow after creation, and every v1 citizen
 * creates "HamsterBus_v1" at v1 size — so the registry must not live
 * inside that block. It gets a sibling mapping instead: citizens keep
 * using their vendored hambus.h for LEVEL/PULSE exactly as before;
 * only the STR channel goes through here. */
#define HBUS_STR_MAX      64   /* incl. NUL; canonical paths fit */
#define HBUS_NSTR         64
#define HBUS_STRNAMELEN   48
#define HBUS_STR_MAP_NAME "HamsterBus_Str_v2"

typedef struct {
    char name[HBUS_STRNAMELEN];
    volatile LONG seq;                    /* odd = write in progress */
    char value[HBUS_STR_MAX];
} hbus_str_t;

typedef struct {
    volatile LONG magic;                  /* HBUS2_MAGIC */
    volatile LONG version;                /* 2 */
    hbus_str_t strs[HBUS_NSTR];
} hbus2_t;

#define HBUS2_MAGIC 0x42555332 /* 'HSU2' */

static hbus2_t* g_bus2 = NULL;
static void* g_api = NULL;
static char g_logPath[MAX_PATH] = "";

static int b_len(const char* s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void b_copy(char* dst, const char* src, int max)
{
    int i = 0;
    if (!dst) return;
    if (src) while (src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    if (max > 0) dst[i] = 0;
}
static int b_eq(const char* a, const char* b)
{
    int i = 0;
    if (!a || !b) return 0;
    while (a[i] && b[i]) { if (a[i] != b[i]) return 0; i++; }
    return a[i] == b[i];
}
static void blog(const char* msg, int len)
{
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "hamsterbus.log",
        FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}
static void dll_dir_plus(char* out, int n, const char* leaf)
{
    HMODULE hSelf = NULL;
    char full[MAX_PATH];
    char* last = NULL, *q;
    int i = 0;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&dll_dir_plus, &hSelf);
    if (!hSelf || !GetModuleFileNameA(hSelf, full, MAX_PATH)) { b_copy(out, leaf, n); return; }
    for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (!last) { b_copy(out, leaf, n); return; }
    while (full[i] && &full[i] <= last && i < n - 1) { out[i] = full[i]; i++; }
    { int j = 0; while (leaf[j] && i < n - 1) out[i++] = leaf[j++]; out[i] = 0; }
}

/* Open-or-create the string registry mapping. The v1 block is left
 * entirely alone (citizens own it); this also creates it (v1 layout)
 * when the carrier happens to load first, so later citizens find the
 * usual block either way. */
static hbus2_t* bus2_open(void)
{
    HANDLE h;
    hbus2_t* b;
    int fresh = 0;
    /* Ensure the v1 mapping exists at v1 size (harmless if present). */
    hbus_t* v1 = hbus_init();
    (void)v1;
    h = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, HBUS_STR_MAP_NAME);
    if (!h) {
        h = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                               0, sizeof(hbus2_t), HBUS_STR_MAP_NAME);
        if (!h) return NULL;
        fresh = (GetLastError() != ERROR_ALREADY_EXISTS);
    }
    b = (hbus2_t*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(hbus2_t));
    if (!b) { CloseHandle(h); return NULL; }
    if (fresh) {
        memset(b, 0, sizeof(hbus2_t));
        b->magic = HBUS2_MAGIC;
        b->version = 2;
        return b;
    }
    if (b->magic != HBUS2_MAGIC) {
        memset(b, 0, sizeof(hbus2_t));
        b->magic = HBUS2_MAGIC;
        b->version = 2;
    }
    return b;
}

/* ---- string channel ---- */
static int str_slot(const char* name, int claim)
{
    int i, free_i = -1;
    if (!g_bus2 || !name || !name[0]) return -1;
    for (i = 0; i < HBUS_NSTR; i++) {
        if (g_bus2->strs[i].name[0] == 0) { if (free_i < 0) free_i = i; continue; }
        if (b_eq(g_bus2->strs[i].name, name)) return i;
    }
    if (!claim || free_i < 0) return -1;
    b_copy(g_bus2->strs[free_i].name, name, HBUS_STRNAMELEN);
    g_bus2->strs[free_i].seq = 0;
    g_bus2->strs[free_i].value[0] = 0;
    return free_i;
}

extern "C" __declspec(dllexport) int __cdecl HamsterBus_Version(void)
{
    return 2;
}

extern "C" __declspec(dllexport) int __cdecl HamsterBus_SetStr(
    const char* name, const char* value)
{
    int i, s, n;
    LONG done;
    if (!g_bus2 || !name || !name[0] || !value) return 0;
    s = str_slot(name, 1);
    if (s < 0) return 0;
    /* seqlock: odd = writing. Spin (bounded) for a peer mid-write. */
    for (i = 0; i < 100000; i++) {
        LONG sq = g_bus2->strs[s].seq;
        if ((sq & 1) == 0) {
            if (InterlockedCompareExchange(&g_bus2->strs[s].seq, sq + 1, sq) == sq) break;
        }
    }
    if (i >= 100000) return 0;
    n = b_len(value);
    if (n > HBUS_STR_MAX - 1) n = HBUS_STR_MAX - 1;
    { int k; for (k = 0; k < n; k++) g_bus2->strs[s].value[k] = value[k];
      g_bus2->strs[s].value[n] = 0; }
    done = g_bus2->strs[s].seq + 1;
    InterlockedExchange(&g_bus2->strs[s].seq, done);
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl HamsterBus_GetStr(
    const char* name, char* out, int outSize)
{
    int s, i, n = 0;
    if (!g_bus2 || !name || !name[0] || !out || outSize < 1) return -1;
    s = str_slot(name, 0);
    if (s < 0) return -1;
    for (i = 0; i < 100000; i++) {
        LONG sq1 = g_bus2->strs[s].seq;
        LONG sq2;
        int k = 0;
        if (sq1 & 1) continue;
        while (g_bus2->strs[s].value[k] && k < HBUS_STR_MAX - 1 && k < outSize - 1) {
            out[k] = g_bus2->strs[s].value[k];
            k++;
        }
        n = k;
        out[n] = 0;
        sq2 = g_bus2->strs[s].seq;
        if (sq1 == sq2) return n;
    }
    return -1;
}

extern "C" __declspec(dllexport) int __cdecl HamsterBus_ClearStr(const char* name)
{
    return HamsterBus_SetStr(name, "") ? 1 : 0;
}

/* ---- mod vtable (carrier only; no game hooks) ---- */
static void __thiscall sc_dtor(void* thisptr, int flags)
{
    if (flags & 1) nc_free(thisptr);
}
static const char* __thiscall get_mod_name(void*) { return "HamsterBus"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }
static void __thiscall init_impl(void* thisptr, void* modApi)
{
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    dll_dir_plus(g_logPath, sizeof(g_logPath), "hamsterbus.log");
    g_bus2 = bus2_open();
    { char lb[160]; int n = wsprintfA(lb, "[bus] HamsterBus carrier v2 init bus=0x%08X (str channel %s)\r\n",
        (unsigned)g_bus2, g_bus2 ? "OPEN" : "FAILED"); blog(lb, n); }
}
static void __thiscall noop(void*) {}
static void* g_vtable[17] = {
    (void*)sc_dtor,            // [0]
    (void*)get_mod_name,       // [1]
    (void*)get_author,         // [2]
    (void*)get_version,        // [3]
    (void*)get_contributors,   // [4]
    (void*)init_impl,          // [5]
    (void*)noop,               // [6] onBallUpdate
    (void*)noop,               // [7] onRenderApply (2 args: this+fn args ride stack, ret clean)
    (void*)noop,               // [8] onButtonToggle
    (void*)noop,               // [9] onSliderChange
    (void*)noop,               // [10] onCycleOptionChange
    (void*)noop,               // [11] onGameUpdate
    (void*)noop,               // [12] onEventPlaneCollide
    (void*)noop,               // [13] onTextRenderLoop
    (void*)noop,               // [14] onBallBump
    (void*)noop,               // [15] onSceneEnd
    (void*)noop,               // [16] onLevelStart
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance(void)
{
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
