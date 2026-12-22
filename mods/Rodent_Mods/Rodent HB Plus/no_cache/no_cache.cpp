/*
 * no_cache.cpp — Stop Hamsterball from writing .cached mesh caches (HB+ v3, MinGW, nocrt).
 *
 * The game treats "<path>.cached" as a pre-optimised strip cache
 * (magic 0xBEEF, version 3.6). Two loaders look for it:
 *   0x4629E0  Scene_LoadCached — reads the cache; if the fopen misses
 *             it falls through and (on the miss path) tries to WRITE
 *             a fresh cache. That's the "invisible mesh" trap: edit a
 *             .MESHWORLD, leave the old .cached beside it, and the
 *             stale cache wins — the game renders the old strips.
 *   0x471D60  MeshWorld_ctor   — same trick for loose .MESH files
 *             (Meshes\Sphere.cached etc.).
 * Both build "<source>.cached", fopen(path,"rb") it, read the magic,
 * and on a bad/missing cache fall back to parsing the source .MESHWORLD
 * / .MESH and then write a new .cached. There is NO size/mtime check
 * (verified: header is magic+version+vertcount, nothing else).
 *
 * This mod makes every ".cached" open fail as "file not found", so:
 *   - no .cached is ever WRITTEN (saves the write),
 *   - a stale .cached beside an edited source is never READ either —
 *     the game always parses the current .MESHWORLD/.MESH.
 * Cost: a full source parse + optimise on every load (the game does
 * this anyway on first load; stock levels are small).
 *
 * Hook: IAT patch on kernel32!CreateFileA / !CreateFileW in
 * Hamsterball.exe (same technique as the Global Mod's file fallback,
 * gm_08 InstallFileFallbackHook). All cache opens funnel through
 * MSVC fopen -> _open -> CreateFileA (0x4C6EA0), plus one CreateFileW
 * site (0x487F03, wide-path fopen). Blocking at CreateFile covers
 * every writer/reader with no per-callsite patches, and a miss is
 * exactly the game's tested "no cache yet" path.
 *
 * Exclusions (left alone):
 *   - our own log file (no_cache.log) and any open that is not a
 *     ".cached" suffix — matching is case-insensitive on the last
 *     7 chars before the NUL.
 *   - CreateFile calls from THIS DLL (reentrancy guard): the logger
 *     and the hook's own probes must not recurse.
 *
 * Toggle: option-menu "Prevent .cached Files" (default YES). While
 * YES the hook blocks; flipping to NO restores the stock IAT entries
 * (original pointers) so caches work again without a restart.
 *
 * Install lazily from onGameUpdate (never DllMain / init): the exe IAT
 * is stable by then, and this matches every other Rodent HB+ mod here.
 * Log: no_cache.log next to the DLL (init line + first block + count).
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"

typedef HANDLE (WINAPI *CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

static void *g_api = NULL;
static char g_logPath[MAX_PATH] = "";
static CreateFileA_t g_origCreateFileA = NULL;
static CreateFileW_t g_origCreateFileW = NULL;
static DWORD *g_iatCreateFileA = NULL;   /* exe IAT slot */
static DWORD *g_iatCreateFileW = NULL;
static volatile LONG g_inHook = 0;       /* reentry guard */
static volatile LONG g_blockedCount = 0;
static volatile LONG g_loggedOnce = 0;
static int g_toggleDone = 0;
static int g_togglePolled = 0;           /* saw YES at least once */
static int g_blocking = 1;               /* default ON (toggle YES) */
static int g_installed = 0;

static int SLen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void SCpy(char *dst, const char *src, int max)
{
    int i = 0;
    if (!dst) return;
    if (src) while (src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    if (max > 0) dst[i] = 0;
}
static void SLog(const char *s, int n)
{
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "no_cache.log",
        FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, s, (DWORD)n, &w, NULL);
        CloseHandle(h);
    }
}
static void dll_dir_plus(char *out, int n, const char *leaf)
{
    HMODULE hSelf = NULL;
    char full[MAX_PATH];
    char *last = NULL, *q;
    int i = 0;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&dll_dir_plus, &hSelf);
    if (!hSelf || !GetModuleFileNameA(hSelf, full, MAX_PATH)) { SCpy(out, leaf, n); return; }
    for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (!last) { SCpy(out, leaf, n); return; }
    while (full[i] && &full[i] <= last && i < n - 1) { out[i] = full[i]; i++; }
    { int j = 0; while (leaf[j] && i < n - 1) out[i++] = leaf[j++]; out[i] = 0; }
}

/* Case-insensitive ".cached" suffix (7 chars before NUL). */
static int ends_with_cached_a(const char *p)
{
    static const char suf[7] = { '.', 'c', 'a', 'c', 'h', 'e', 'd' };
    int n, i;
    if (!p) return 0;
    n = SLen(p);
    if (n < 7) return 0;
    p += n - 7;
    for (i = 0; i < 7; i++) {
        char c = p[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != suf[i]) return 0;
    }
    return 1;
}
static int ends_with_cached_w(const WCHAR *p)
{
    static const char suf[7] = { '.', 'c', 'a', 'c', 'h', 'e', 'd' };
    int n = 0, i;
    if (!p) return 0;
    while (p[n]) n++;
    if (n < 7) return 0;
    p += n - 7;
    for (i = 0; i < 7; i++) {
        WCHAR c = p[i];
        if (c >= L'A' && c <= L'Z') c = (WCHAR)(c + 32);
        if (c != (WCHAR)suf[i]) return 0;
    }
    return 1;
}
static void note_block(const char *path)
{
    LONG n = InterlockedIncrement(&g_blockedCount);
    if (InterlockedExchange(&g_loggedOnce, 1) == 0 && path) {
        char lb[512];
        int m = wsprintfA(lb, "[nocache] first .cached open blocked: '%s'\r\n", path);
        SLog(lb, m);
    }
    (void)n;
}

static HANDLE WINAPI Hook_CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess,
    DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile)
{
    if (InterlockedExchange(&g_inHook, 1) != 0)
        return g_origCreateFileA(lpFileName, dwDesiredAccess, dwShareMode,
            lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (g_blocking && lpFileName && ends_with_cached_a(lpFileName)) {
        note_block(lpFileName);
        SetLastError(ERROR_FILE_NOT_FOUND);
        InterlockedExchange(&g_inHook, 0);
        return INVALID_HANDLE_VALUE;
    }
    {
        HANDLE h = g_origCreateFileA(lpFileName, dwDesiredAccess, dwShareMode,
            lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
        InterlockedExchange(&g_inHook, 0);
        return h;
    }
}

static HANDLE WINAPI Hook_CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess,
    DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile)
{
    if (InterlockedExchange(&g_inHook, 1) != 0)
        return g_origCreateFileW(lpFileName, dwDesiredAccess, dwShareMode,
            lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (g_blocking && lpFileName && ends_with_cached_w(lpFileName)) {
        /* Log the ANSI rendering (best effort). */
        char ansi[512];
        ansi[0] = 0;
        WideCharToMultiByte(CP_ACP, 0, lpFileName, -1, ansi, sizeof(ansi) - 1, NULL, NULL);
        ansi[sizeof(ansi) - 1] = 0;
        note_block(ansi[0] ? ansi : "(wide .cached)");
        SetLastError(ERROR_FILE_NOT_FOUND);
        InterlockedExchange(&g_inHook, 0);
        return INVALID_HANDLE_VALUE;
    }
    {
        HANDLE h = g_origCreateFileW(lpFileName, dwDesiredAccess, dwShareMode,
            lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
        InterlockedExchange(&g_inHook, 0);
        return h;
    }
}

static int ci_eq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == *b;
}

/* Patch the exe's kernel32 CreateFileA/W IAT slots (Global Mod
 * InstallFileFallbackHook technique). Returns 1 if at least the A
 * slot was hooked. Safe to call repeatedly (second call sees our own
 * pointer already there and keeps the original). */
static int install_hook(void)
{
    HMODULE exe = GetModuleHandleA(NULL);
    PIMAGE_DOS_HEADER dos;
    PIMAGE_NT_HEADERS nt;
    PIMAGE_IMPORT_DESCRIPTOR imp;
    DWORD importRVA;
    int hookedA = 0, hookedW = 0;
    if (!exe || IsBadReadPtr(exe, 0x100)) return 0;
    dos = (PIMAGE_DOS_HEADER)exe;
    if (dos->e_magic != 0x5A4D) return 0;
    nt = (PIMAGE_NT_HEADERS)((char *)exe + dos->e_lfanew);
    if (IsBadReadPtr(nt, sizeof(IMAGE_NT_HEADERS))) return 0;
    if (nt->Signature != 0x00004550) return 0;
    importRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRVA) return 0;
    imp = (PIMAGE_IMPORT_DESCRIPTOR)((char *)exe + importRVA);
    for (; imp->Name; imp++) {
        char *dllName = (char *)exe + imp->Name;
        PIMAGE_THUNK_DATA thunk, origThunk;
        int useOrig;
        if (!dllName || IsBadReadPtr(dllName, 8)) continue;
        if (!ci_eq(dllName, "KERNEL32.dll")) continue;
        thunk = (PIMAGE_THUNK_DATA)((char *)exe + imp->FirstThunk);
        origThunk = (PIMAGE_THUNK_DATA)((char *)exe + imp->OriginalFirstThunk);
        useOrig = (imp->OriginalFirstThunk != 0);
        for (; thunk->u1.Function; thunk++, origThunk++) {
            PIMAGE_THUNK_DATA nameThunk = useOrig ? origThunk : thunk;
            PIMAGE_IMPORT_BY_NAME byName;
            char *funcName;
            DWORD oldProtect;
            if (IMAGE_SNAP_BY_ORDINAL(nameThunk->u1.Ordinal)) continue;
            byName = (PIMAGE_IMPORT_BY_NAME)((char *)exe + nameThunk->u1.AddressOfData);
            if (IsBadReadPtr(byName, 4)) continue;
            funcName = (char *)byName->Name;
            if (!funcName || IsBadReadPtr(funcName, 4)) continue;
            if (ci_eq(funcName, "CreateFileA")) {
                if ((DWORD)thunk->u1.Function == (DWORD)Hook_CreateFileA) { hookedA = 1; continue; }
                if (!g_origCreateFileA) g_origCreateFileA = (CreateFileA_t)thunk->u1.Function;
                g_iatCreateFileA = &thunk->u1.Function;
                if (VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    thunk->u1.Function = (DWORD)Hook_CreateFileA;
                    VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
                    hookedA = 1;
                }
            } else if (ci_eq(funcName, "CreateFileW")) {
                if ((DWORD)thunk->u1.Function == (DWORD)Hook_CreateFileW) { hookedW = 1; continue; }
                if (!g_origCreateFileW) g_origCreateFileW = (CreateFileW_t)thunk->u1.Function;
                g_iatCreateFileW = &thunk->u1.Function;
                if (VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    thunk->u1.Function = (DWORD)Hook_CreateFileW;
                    VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
                    hookedW = 1;
                }
            }
        }
    }
    return hookedA ? 1 : 0;
}

/* Restore stock IAT entries (toggle OFF). Blocking flag is dropped
 * first so any in-flight call still lands on a valid pointer. */
static void uninstall_hook(void)
{
    DWORD oldProtect;
    g_blocking = 0;
    if (g_iatCreateFileA && g_origCreateFileA &&
        *g_iatCreateFileA == (DWORD)Hook_CreateFileA &&
        VirtualProtect(g_iatCreateFileA, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        *g_iatCreateFileA = (DWORD)g_origCreateFileA;
        VirtualProtect(g_iatCreateFileA, 4, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), g_iatCreateFileA, 4);
    }
    if (g_iatCreateFileW && g_origCreateFileW &&
        *g_iatCreateFileW == (DWORD)Hook_CreateFileW &&
        VirtualProtect(g_iatCreateFileW, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        *g_iatCreateFileW = (DWORD)g_origCreateFileW;
        VirtualProtect(g_iatCreateFileW, 4, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), g_iatCreateFileW, 4);
    }
    g_iatCreateFileA = NULL;
    g_iatCreateFileW = NULL;
}
static void reapply_hook(void)
{
    /* g_orig* already captured: just re-point the slots. */
    if (!g_origCreateFileA) { install_hook(); return; }
    if (g_iatCreateFileA) {
        DWORD oldProtect;
        if (VirtualProtect(g_iatCreateFileA, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *g_iatCreateFileA = (DWORD)Hook_CreateFileA;
            VirtualProtect(g_iatCreateFileA, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), g_iatCreateFileA, 4);
        }
    } else {
        install_hook();
    }
    if (g_iatCreateFileW && g_origCreateFileW) {
        DWORD oldProtect;
        if (VirtualProtect(g_iatCreateFileW, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *g_iatCreateFileW = (DWORD)Hook_CreateFileW;
            VirtualProtect(g_iatCreateFileW, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), g_iatCreateFileW, 4);
        }
    }
}

static int api_vtable_ok(void)
{
    void **vt;
    if (!g_api || IsBadReadPtr(g_api, 4)) return 0;
    vt = *(void ***)g_api;
    if (!vt || IsBadReadPtr(vt, 40 * sizeof(void *))) return 0;
    return 1;
}

static void __thiscall sc_dtor(void *t, int flags)
{
    if (flags & 1) nc_free(t);
}
static const char *__thiscall get_name(void *) { return "No Cache"; }
static const char *__thiscall get_author(void *) { return "RodentRacer"; }
static int __thiscall get_ver(void *) { return HAMSTERBALL_API_VERSION; }
static const char *__thiscall get_contrib(void *) { return "Hamsterbot"; }
static void __thiscall init_impl(void *t, void *api)
{
    *(void **)((char *)t + 4) = api;
    g_api = api;
    dll_dir_plus(g_logPath, sizeof(g_logPath), "no_cache.log");
    /* Fresh log per launch (matches the Global Mod's one-log policy). */
    {
        HANDLE h = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    {
        char b[200];
        int n = wsprintfA(b, "[nocache] No Cache init (hook installs from game_update)\r\n");
        SLog(b, n);
    }
}
static void __thiscall noop_ball(void *, void *) {}
static void __thiscall noop_render(void *, void *, float *) {}
static void __thiscall button_toggle_impl(void *t, const char *id, bool state)
{
    (void)t; (void)id; (void)state;
    /* State is polled in game_update; nothing to do here. */
}
static void __thiscall noop_slider(void *, const char *, float) {}
static void __thiscall noop_cycle(void *, const char *, const char *) {}
static void __thiscall noop_event(void *, void *, char *) {}
static void __thiscall noop_text(void *) {}
static void __thiscall noop_bump(void *, void *, void *) {}
static void __thiscall noop_scene_end(void *) {}
static void __thiscall noop_level_start(void *) {}

static void __thiscall game_update_impl(void *t)
{
    (void)t;
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        if (install_hook()) {
            if (g_origCreateFileA && g_origCreateFileW)
                SLog("[nocache] CreateFileA/W IAT hooked\r\n", 36);
            else if (g_origCreateFileA)
                SLog("[nocache] CreateFileA IAT hooked (no W import)\r\n", 49);
            else
                SLog("[nocache] hook FAILED (no CreateFileA in exe IAT)\r\n", 52);
        } else {
            SLog("[nocache] hook FAILED (no CreateFileA in exe IAT)\r\n", 52);
        }
    }
    /* Toggle registration deferred (speedcyl_sticky pattern): only
     * safe once the real loader owns the API object. */
    if (!g_toggleDone && api_vtable_ok()) {
        HBPlusAPI hb;
        CustomButton btn;
        hb.ptr = g_api;
        btn.id = "nocache.prevent";
        btn.displayText = "Prevent .cached Files";
        btn.defaultState = true;
        btn.trueText = "YES";
        btn.falseText = "NO";
        hb.CreateToggleButton(btn, NULL);
        g_toggleDone = 1;
        SLog("[nocache] toggle registered (default YES)\r\n", 45);
    }
    /* Poll: YES = block .cached, NO = stock behaviour. Under a fake-API
     * harness GetButtonState reads 0 with no button — keep the default
     * until a YES is seen (speedcyl_sticky pattern). */
    if (g_toggleDone && api_vtable_ok()) {
        HBPlusAPI hb;
        int on;
        hb.ptr = g_api;
        on = hb.GetButtonState("nocache.prevent") ? 1 : 0;
        if (on && !g_togglePolled) g_togglePolled = 1;
        if (on != g_blocking && (on || g_togglePolled)) {
            if (on) {
                reapply_hook();
                g_blocking = 1;
                {
                    char lb[160];
                    int m = wsprintfA(lb, "[nocache] blocking ON (blocked=%d so far)\r\n",
                        (int)g_blockedCount);
                    SLog(lb, m);
                }
            } else {
                uninstall_hook();
                {
                    char lb[160];
                    int m = wsprintfA(lb, "[nocache] blocking OFF (blocked=%d total, stock caching restored)\r\n",
                        (int)g_blockedCount);
                    SLog(lb, m);
                }
            }
        }
    }
}

static void *g_vtable[17] = {
    (void *)sc_dtor,             /* [0]  dtor */
    (void *)get_name,            /* [1]  name */
    (void *)get_author,          /* [2]  author */
    (void *)get_ver,             /* [3]  version */
    (void *)get_contrib,         /* [4]  contributors */
    (void *)init_impl,           /* [5]  init */
    (void *)noop_ball,           /* [6]  onBallUpdate */
    (void *)noop_render,         /* [7]  onRenderApply */
    (void *)button_toggle_impl,  /* [8]  onButtonToggle */
    (void *)noop_slider,         /* [9]  onSliderChange */
    (void *)noop_cycle,          /* [10] onCycleOptionChange */
    (void *)game_update_impl,    /* [11] onGameUpdate */
    (void *)noop_event,          /* [12] onEventPlaneCollide */
    (void *)noop_text,           /* [13] onTextRenderLoop */
    (void *)noop_bump,           /* [14] onBallBump */
    (void *)noop_scene_end,      /* [15] onSceneEnd */
    (void *)noop_level_start,    /* [16] onLevelStart */
};

extern "C" __declspec(dllexport) HamsterballAPI *CreateModInstance(void)
{
    void *obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void **)obj = g_vtable;
    *(void **)((char *)obj + 4) = NULL;
    return (HamsterballAPI *)obj;
}
