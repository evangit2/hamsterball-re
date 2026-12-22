/*
 * global_mod_shell.c — HamsterBus Global Mod shell (HB+ port, MinGW, C).
 *
 * The Global Mod (RodentRacer), HB+ build. Chapters are included
 * single-TU, compiled as C (the chapters use `this` as an identifier —
 * C++ rejects it). Only this shell + compat are HB+-specific; chapter
 * diffs are #ifdef'd.
 *
 * Frame v1: hooks install lazily from game_update, census runs, features
 * awake (g_gmFeaturesOn=1, all families), slot 29 stays native. Vanilla-identical
 * play with the DLL loaded = the frame is proven.
 */
#include "nocrt.h"
#include <stdbool.h>
#include "hambus.h"
#include "hambus_api.h" /* HamsterBus carrier STR exports (optional) */
#include "gm_hbplus.h"
#include <tlhelp32.h> /* module-walk resolve of host GetLastCollisionPair */

#define HAMSTERBALL_API_VERSION 3
typedef struct HamsterballAPI HamsterballAPI;

/* Chapters (GlobalMod.c order). Static linkage shared across the one TU.
 * wlog is defined after the chapters (it needs HANDLE/WriteFile from the
 * shell) but gm_06's probe logs with it — forward-declare so the included
 * chapter doesn't create a conflicting implicit declaration. */
static void wlog(const char *msg, int len);
/* Teardown window (v34): set in scene_end_impl, cleared in
 * level_start_impl. Between close and next start the board is
 * half-torn-down (balls freed, board mapped) — base render/update walk
 * dead lists (quit-Draw 0001:00039355). Non-menu boards skip in-window. */
static int g_inCloseWindow = 0;
#include "src/gm_00_core.c"
#include "src/gm_01_bumpers.c"
#include "src/gm_02_ctor.c"
#include "src/gm_03_features.c"
#include "src/gm_04_render_update.c"
#include "src/gm_05_create.c"
#include "src/gm_06_collision.c"
#include "src/gm_07_postscan.c"
#include "src/gm_08_hooksmain.c"
#include "src/gm_09_pennants.c"
#include "src/gm_10_neon.c"
#include "src/gm_11_dynamic.c"
#include "src/gm_12_ui.c"

/* Master feature switch (trial-by-fire v2 = 1, all families awake). */
int g_gmFeaturesOn = 1;

static void* g_api = NULL;
hbus_t* g_bus = NULL; /* non-static: chapters read it (race override) */
static int g_installed = 0;

/* One log for the whole mod: global_mod.log in the game dir.
 * init_impl truncates any log left over from a previous launch
 * (CREATE_ALWAYS) before the first line is written — so each launch
 * starts a fresh file and the log can't bloat across sessions. Both
 * writers (this wlog and the chapters' Gm_LogCreated in gm_11)
 * append from then on.
 *
 * Public-build policy (GM_LOG_VERBOSE=0, gm_hbplus.h): the log is for
 * bug reports you didn't witness, so it keeps only lines that answer
 * "which race/file/board, what failed to spawn, what was touched last"
 * plus a VEH crash block. Everything else is dropped here, at the one
 * choke point both writers share — no call site changes. Build with
 * ./build.sh --verbose to restore the full firehose. */
static int Gm_StrHas(const char *s, const char *needle)
{
    int i, j;
    if (!s || !needle || !needle[0]) return 0;
    for (i = 0; s[i]; i++) {
        for (j = 0; needle[j] && s[i + j] == needle[j]; j++) {}
        if (!needle[j]) return 1;
    }
    return 0;
}

int Gm_LogKeep(const char *line)
{
    if (GM_LOG_VERBOSE) return 1;
    if (!line || !line[0]) return 0;
    /* Always keep: crash block, banner/init, load headers, spawn
     * failures, resolve misses, first-seen touches (once per board). */
    if (Gm_StrHas(line, "**CRASH**")) return 1;
    if (line[0] == '[' && (Gm_StrHas(line, "] log=") || Gm_StrHas(line, "] init bus=") ||
        Gm_StrHas(line, "] frame installed") || Gm_StrHas(line, "hooks restored on dtor") ||
        Gm_StrHas(line, "[mods]")))
        return 1;
    if (Gm_StrHas(line, "LEVEL board=") || Gm_StrHas(line, "SUMMARY board=") ||
        Gm_StrHas(line, "DYN: stamp") || Gm_StrHas(line, "RACE content="))
        return 1;
    if (Gm_StrHas(line, "DYNCREATE:") &&
        (Gm_StrHas(line, "REJECTED") || Gm_StrHas(line, "DROPPED"))) return 1;
    if (Gm_StrHas(line, "SKIP ") || Gm_StrHas(line, "mesh missing") ||
        Gm_StrHas(line, "mesh pointer is NULL") || Gm_StrHas(line, "UNKNOWN S1") ||
        Gm_StrHas(line, "SPAWN-FAIL"))
        return 1;
    if (Gm_StrHas(line, "GROW-FAIL") || Gm_StrHas(line, "cabinet NONE") ||
        Gm_StrHas(line, "EnsureBoardExt failed") || Gm_StrHas(line, "invalid params") ||
        Gm_StrHas(line, "function pointers not resolved") || Gm_StrHas(line, "size patch missing") ||
        Gm_StrHas(line, "not found in IAT") || Gm_StrHas(line, "entry bytes mismatch") ||
        Gm_StrHas(line, "unexpected bytes") || Gm_StrHas(line, "site unexpected") ||
        Gm_StrHas(line, "bytes mismatch") || Gm_StrHas(line, "overflow, dropping"))
        return 1;
    if (Gm_StrHas(line, "P1 build failed") || Gm_StrHas(line, "staying inactive") ||
        Gm_StrHas(line, "bad app, build skipped") || Gm_StrHas(line, "no gfx, build skipped") ||
        Gm_StrHas(line, "vec parse failed") || Gm_StrHas(line, "FAILED to load") ||
        Gm_StrHas(line, "NOT applied") || Gm_StrHas(line, "NO RaceFiles entry") ||
        Gm_StrHas(line, "ALL probes missed") || Gm_StrHas(line, "MeshPathFallback MISS") ||
        Gm_StrHas(line, "flat miss") || Gm_StrHas(line, "not found -> vanilla") ||
        Gm_StrHas(line, "via=-1") || Gm_StrHas(line, "via=4") ||
        Gm_StrHas(line, "no matching note") || Gm_StrHas(line, "hash published") ||
        Gm_StrHas(line, "suppressed pre-popup") || Gm_StrHas(line, "SAW%d-BREAK missing"))
        return 1;
    if (Gm_StrHas(line, "[gm] scene_end") || Gm_StrHas(line, "[gm] level_start") ||
        Gm_StrHas(line, "[touch] BOARD") || Gm_StrHas(line, "[touch] first-seen") ||
        Gm_StrHas(line, "[odd] revived") || Gm_StrHas(line, "[odd] LIMIT") ||
        Gm_StrHas(line, "[tower] TRAPDOOR miss") || Gm_StrHas(line, "[wob] MISS") ||
        Gm_StrHas(line, "[up] EXTRATIME blocked") || Gm_StrHas(line, "SKYDTOR ") ||
        Gm_StrHas(line, "BONKSLOT restore") || Gm_StrHas(line, "SPINLIST REPAIRED") ||
        Gm_StrHas(line, "SPINLIST off=") || Gm_StrHas(line, "SKY-NULLSTOP") ||
        Gm_StrHas(line, "SKY-CLOUDPOS nooff"))
        return 1;
    /* Everything else is verbose chatter in the public build. */
    return 0;
}

/* Log path (v1.0): exe dir next to Hamsterball.exe/bass.dll — the same
 * dir RaceFiles.txt publishes to — never CWD-relative, so the log lands
 * in one predictable place no matter how the game was launched.
 * Resolved once in init_impl (before any writer); Gm_LogWrite falls
 * back to the bare name only if resolution failed. */
static char g_logPath[MAX_PATH] = "global_mod.log";
void Gm_ResolveLogPath(void)
{
    char exe[MAX_PATH];
    int last = -1, t, j;
    const char *fn = "global_mod.log";
    if (!GetModuleFileNameA(NULL, exe, MAX_PATH)) return;
    exe[MAX_PATH - 1] = 0;
    for (t = 0; exe[t]; t++) if (exe[t] == '\\' || exe[t] == '/') last = t;
    if (last < 0 || last + 1 + 14 >= MAX_PATH) return;
    for (j = 0; j <= last; j++) g_logPath[j] = exe[j];
    { int m = 0;
      while (fn[m]) { g_logPath[last + 1 + m] = fn[m]; m++; }
      g_logPath[last + 1 + m] = 0; }
}

/* Ungated append primitive (VEH crash block + kept lines). */
void Gm_LogWrite(const char *msg, int len)
{
    HANDLE h;
    if (!msg || len <= 0) return;
    h = CreateFileA(g_logPath, FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* Active-mods census for the public log (bug reports must say which
 * other mods were loaded). One shot from the first game_update, next to
 * "frame installed": walk loaded modules, keep the *.dll entries that
 * aren't the game's own (exe-adjacent kernel32/user32/system noise),
 * sorted-free, capped. wlog gates it through Gm_LogKeep's "[mods]"
 * allow. Names only (szModule) — paths don't vary per install. */
static int gm_mod_is_game(const char *name)
{
    /* Case-insensitive compare against the stock shipped set. */
    static const char *const gameMods[] = {
        "Hamsterball.exe", "kernel32.dll", "user32.dll", "gdi32.dll",
        "advapi32.dll", "shell32.dll", "ole32.dll", "oleaut32.dll",
        "d3d8.dll", "d3d9.dll", "ddraw.dll", "dsound.dll", "dinput.dll",
        "bass.dll", "bass_real.dll", "ntdll.dll", "kernelbase.dll",
        "msvcrt.dll", "secur32.dll", "winmm.dll", "ws2_32.dll",
        "rpcrt4.dll", "shlwapi.dll", "comdlg32.dll", "imm32.dll",
        NULL
    };
    int i, j;
    if (!name || !name[0]) return 1;
    for (i = 0; gameMods[i]; i++) {
        const char *a = name, *b = gameMods[i];
        for (j = 0; a[j] && b[j]; j++) {
            char ca = a[j], cb = b[j];
            if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
            if (ca != cb) break;
        }
        if (!a[j] && !b[j]) return 1;
    }
    return 0;
}

static int gm_mod_ends_dll(const char *name)
{
    int n = 0, i;
    static const char suf[4] = { '.', 'd', 'l', 'l' };
    if (!name) return 0;
    while (name[n]) n++;
    if (n < 4) return 0;
    name += n - 4;
    for (i = 0; i < 4; i++) {
        char c = name[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != suf[i]) return 0;
    }
    return 1;
}

static void gm_log_active_mods(void)
{
    HANDLE snap;
    MODULEENTRY32 me;
    char lb[512];
    int n = 0, shown = 0, skipped = 0;
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == (HANDLE)-1) {
        wlog("[mods] census FAILED (snapshot)\r\n", 0);
        return;
    }
    me.dwSize = sizeof(me);
    n = wsprintfA(lb, "[mods] active:");
    if (Module32First(snap, &me)) do {
        const char *nm = me.szModule;
        if (!nm[0] || !gm_mod_ends_dll(nm) || gm_mod_is_game(nm)) { skipped++; continue; }
        if (shown >= 24) { skipped++; continue; }
        { int j = 0;
          while (nm[j] && n < 500) lb[n++] = nm[j++];
          if (n < 500) lb[n++] = ','; }
        shown++;
    } while (Module32Next(snap, &me));
    CloseHandle(snap);
    if (shown == 0) {
        n = wsprintfA(lb, "[mods] active: (none besides global_mod)");
    } else {
        if (skipped > 0 && n < 500) {
            char tb[48]; int tn = wsprintfA(tb, " (+%d more)", skipped);
            int j; for (j = 0; tb[j] && n < 500; j++) lb[n++] = tb[j];
        }
    }
    if (n > 500) n = 500;
    lb[n++] = '\r'; lb[n++] = '\n'; lb[n] = 0;
    wlog(lb, n);
}

static void wlog(const char *msg, int len)
{
    /* Clamp to the NUL: three pre-existing literal callers pass a stale
     * length (+1/+2/+3) and were writing past the string (NUL + garbage
     * bytes in the log). wsprintfA buffers are NUL-terminated, so
     * min(len, strlen) is exact for every caller. */
    int sl;
    if (!msg) return;
    sl = (int)strlen(msg);
    if (len > sl) len = sl;
    if (!Gm_LogKeep(msg)) return;
    Gm_LogWrite(msg, len);
}

/* ---- crash breadcrumb (public build) ----
 * Appends a **CRASH** block on the first unhandled exception, then
 * returns EXCEPTION_CONTINUE_SEARCH so the game still shows its own
 * crash dialog (never swallowed). Modeled on medal_mod's diamond_veh:
 * primary fault only (cascade suppressed), EIP + module-relative
 * offset, fault address when present, registers, first in-exe stack
 * return addresses. Raw WriteFile only — no CRT, no heap, no logging
 * locks — safe inside an exception context. Registered in init_impl,
 * removed in sc_dtor before hook teardown. */
static volatile LONG g_gmCrashLogged = 0;
static PVOID g_gmVeh = NULL;
static LONG CALLBACK Gm_Veh(PEXCEPTION_POINTERS ep)
{
    DWORD code, eip, base = 0, len = 0, fault = 0;
    char buf[1024];
    int n = 0, i;
    CONTEXT *ctx;
    DWORD *sp;
    if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
    code = ep->ExceptionRecord->ExceptionCode;
    /* Benign first-chance noise (debugger / guard-page probes): not a crash.
     * 0xE06D7363 = MSVC C++ EH (RaiseException inside ntdll on routine
     * first-chance throws at boot/cleanup). Latching on it would suppress
     * the one real-crash block this breadcrumb exists for — proven by the
     * Neo-Expert log where line 6 was exactly this code, EIP in ntdll,
     * immediately before a clean load; the game's own 0001:00039355
     * Draw crash then had no breadcrumb. Ignore it like the others. */
    if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP ||
        code == 0x406D1388 /* MS VC++ thread-name */ ||
        code == 0xE06D7363 /* MSVC C++ first-chance EH */)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&g_gmCrashLogged, 1)) return EXCEPTION_CONTINUE_SEARCH;
    ctx = ep->ContextRecord;
    eip = ctx->Eip;
    if (ep->ExceptionRecord->NumberParameters > 1)
        fault = (DWORD)ep->ExceptionRecord->ExceptionInformation[1];
    { HMODULE hm = NULL;
      if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             (LPCSTR)eip, &hm) && hm) {
          MEMORY_BASIC_INFORMATION mbi;
          base = (DWORD)hm;
          if (VirtualQuery((LPCVOID)base, &mbi, sizeof(mbi)) && mbi.RegionSize)
              len = (DWORD)mbi.RegionSize;
      } }
    n += wsprintfA(buf + n, "\r\n**CRASH** code=0x%08X EIP=0x%08X", (unsigned)code, (unsigned)eip);
    if (base) n += wsprintfA(buf + n, " mod=0x%08X off=0x%X", (unsigned)base, (unsigned)(eip - base));
    if (len) n += wsprintfA(buf + n, " modlen=0x%X", (unsigned)len);
    if (fault) n += wsprintfA(buf + n, " fault=0x%08X", (unsigned)fault);
    n += wsprintfA(buf + n, "\r\n  eax=0x%08X ebx=0x%08X ecx=0x%08X edx=0x%08X esi=0x%08X edi=0x%08X ebp=0x%08X esp=0x%08X\r\n",
        (unsigned)ctx->Eax, (unsigned)ctx->Ebx, (unsigned)ctx->Ecx, (unsigned)ctx->Edx,
        (unsigned)ctx->Esi, (unsigned)ctx->Edi, (unsigned)ctx->Ebp, (unsigned)ctx->Esp);
    sp = (DWORD *)ctx->Esp;
    { int shown = 0;
      for (i = 0; i < 24 && shown < 8; i++) {
          DWORD ra;
          if (IsBadReadPtr((void *)(sp + i), 4)) break;
          ra = sp[i];
          if (ra >= 0x400000 && ra < 0x600000) {
              n += wsprintfA(buf + n, "  stack[%d]=0x%08X\r\n", i, (unsigned)ra);
              shown++;
          }
      }
      if (!shown) n += wsprintfA(buf + n, "  stack=(none in exe range)\r\n");
    }
    Gm_LogWrite(buf, n);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ---- mod vtable (plain C thiscall callbacks, one explicit arg) ---- */

static void* __attribute__((thiscall)) sc_dtor(void* thisptr, int flags) {
    /* v38: run full hook teardown before freeing the instance, so a
     * loader FreeLibrary/reload can't leave E9/vtable patches pointing
     * into unmapped DLL memory. RestoreAllHooks is verify-ours-before-
     * write and idempotent (nulls trampolines/originals as it goes);
     * guard on g_installed so a never-installed instance is a no-op.
     * g_installed is cleared so a re-created instance re-arms cleanly
     * (PatchThread re-resolves pointers + reinstalls from game_update). */
    if (g_gmVeh) { RemoveVectoredExceptionHandler(g_gmVeh); g_gmVeh = NULL; }
    g_gmCrashLogged = 0;
    if (g_installed) {
        RestoreAllHooks();
        g_installed = 0;
        wlog("[gm] hooks restored on dtor\r\n", 30);
    }
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __attribute__((thiscall)) get_mod_name(void* t) { (void)t; return "Global Mod"; }
static const char* __attribute__((thiscall)) get_author(void* t) { (void)t; return "RodentRacer"; }
static int __attribute__((thiscall)) get_version(void* t) { (void)t; return HAMSTERBALL_API_VERSION; }
static const char* __attribute__((thiscall)) get_contributors(void* t) { (void)t; return "Hamsterbot"; }

static void __attribute__((thiscall)) init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    /* Fresh log per launch: truncate whatever a previous launch left
     * behind, then append from here on. Done once, before any writer
     * runs this session; a reload re-inits and truncates again. */
    Gm_ResolveLogPath();
    { HANDLE lh = CreateFileA(g_logPath, GENERIC_WRITE,
          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
          FILE_ATTRIBUTE_NORMAL, NULL);
      if (lh != INVALID_HANDLE_VALUE) CloseHandle(lh); }
    /* Crash breadcrumb: first fault gets a **CRASH** block appended,
     * then the game's own dialog still runs. Registered before any
     * writer so a boot crash is still captured; removed in sc_dtor. */
    if (!g_gmVeh) { g_gmVeh = AddVectoredExceptionHandler(1, Gm_Veh); InterlockedExchange(&g_gmCrashLogged, 0); }
    g_bus = hbus_init();
    { static const char gm_banner[] = "[BUS] log=global_mod.log globalmod HB+ v1.1.0 verbose=0\r\n";
      wlog(gm_banner, (int)sizeof(gm_banner) - 1); }
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        wlog(lbuf, n);
    }
}

static int gm_valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static int gm_app_board(void)
{
    int app, profile, board;
    if (IsBadReadPtr((void*)0x005341E0, 4)) return 0;
    app = *(int*)0x005341E0;
    if (!gm_valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    if (*((unsigned char*)(app + 0x159))) return 0;
    if (IsBadReadPtr((void*)(app + 0x220), 4)) return 0;
    profile = *(int*)(app + 0x220);
    if (!gm_valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + 0x0C), 4)) return 0;
    board = *(int*)(profile + 0x0C);
    if (!gm_valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    if (*((unsigned char*)(board + 0x874))) return 0;
    return board;
}

/* Shared state for report-driven rewires (declared before use). */
static int g_reviveBoard = 0;
static int g_reviveBall = 0;
static int g_extimeBoard = 0;
static int g_extimeDone = 0;
/* Race epoch: bumped on scene end + level start. Address-keyed latches
 * (extime done, revive) stick forever when a retry reuses the same board
 * address; the epoch tells a new race from a stale latch. */
int g_epoch = 0; /* non-static: chapters epoch-key one-shots (v39.92) */

/* Object<->ball proximity using the object's live position triples (tries
 * both known dynamic-object layouts: +0x10D4 and +0x10E0). The touching
 * ball is on the plate, so a generous window is safe and absorbs pivot-vs-
 * head offsets on swinging objects. Returns the ball or 0. */
static int gm_obj_near_ball(int board, int obj, float maxR)
{
    float ox = 0, oy = 0, oz = 0;
    int off, bi, bcnt = 0, *bitems = NULL;
    if (!board || !gm_valid_ptr(obj) || IsBadReadPtr((void *)obj, 0x1108))
        return 0;
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        bcnt = *(int *)(board + 0x29D4 + 4);
        if (bcnt >= 1 && bcnt < 64) {
            bitems = *(int **)(board + 0x29D4 + 0x40C);
            if (!bitems || IsBadReadPtr(bitems, bcnt * 4)) { bcnt = 0; bitems = NULL; }
        } else { bcnt = 0; }
    }
    if (!bitems) return 0;
    for (off = 0; off < 2; off++) {
        int base = (off == 0) ? 0x10D4 : 0x10E0;
        float bestD2;
        int best = 0;
        if (IsBadReadPtr((void *)(obj + base), 12)) continue;
        ox = *(float *)(obj + base);
        oy = *(float *)(obj + base + 4);
        oz = *(float *)(obj + base + 8);
        if (ox > 20000.0f || ox < -20000.0f) continue;
        if (oy > 20000.0f || oy < -20000.0f) continue;
        if (oz > 20000.0f || oz < -20000.0f) continue;
        bestD2 = maxR * maxR;
        for (bi = 0; bi < bcnt; bi++) {
            int bl = bitems[bi];
            if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
            {
                float dx = *(float *)(bl + 0x164) - ox;
                float dy = *(float *)(bl + 0x168) - oy;
                float dz = *(float *)(bl + 0x16C) - oz;
                float d2 = dx * dx + dz * dz;
                /* dy window covers stand-on-top (+26 ball radius) with
                 * margin: plate S1 y is the surface, ball center above. */
                if (dy > -80.0f && dy < 60.0f && d2 < bestD2) {
                    bestD2 = d2; best = bl;
                }
            }
        }
        if (best) return best;
    }
    return 0;
}

/* Log throttle: first call per board per bit. */
static int g_thrBoard = 0;
static int g_thrMask = 0;
static int gm_throttle(int bit)
{
    /* board resolved by caller context; use g_thrBoard set via gm_throttle_board */
    if (g_thrMask & bit) return 0;
    g_thrMask |= bit;
    return 1;
}
static void gm_throttle_board(int board)
{
    if (board != g_thrBoard) { g_thrBoard = board; g_thrMask = 0; }
}

/* Set by gm_nearest_obj: 0=none, 1=drawer slot, 2=S1-anchored walk. */
static int g_nearest_via = 0;

/* Nearest S1 position among numbered variants of the given bases.
 * Tries base, base1..9, base01..base20. Returns 1 + position if found. */
static int gm_s1_anchor(void *meshWorld, const char **bases, int nbase,
    float bx, float by, float bz, float maxR,
    float *ax, float *ay, float *az)
{
    int bi, k;
    float bestD2;
    int found = 0;
    if (!meshWorld || !bases) return 0;
    bestD2 = maxR * maxR;
    for (bi = 0; bi < nbase; bi++) {
        const char *bs = bases[bi];
        int bl = 0;
        while (bs[bl]) bl++;
        for (k = -1; k < 21; k++) {
            char nm[48];
            int p, t;
            float pos[3];
            if (bl + 3 >= 48) continue;
            for (p = 0; p < bl; p++) nm[p] = bs[p];
            if (k < 0) { nm[bl] = 0; }
            else if (k < 10) { nm[bl] = (char)('0' + k); nm[bl + 1] = 0; }
            else { nm[bl] = (char)('0' + k / 10); nm[bl + 1] = (char)('0' + k % 10); nm[bl + 2] = 0; }
            if (k == 0) continue; /* "" already tried as k=-1; "0" never used */
            if (!FindS1Position(meshWorld, nm, pos)) continue;
            {
                float dx = pos[0] - bx, dy = pos[1] - by, dz = pos[2] - bz;
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < bestD2) {
                    bestD2 = d2; found = 1;
                    *ax = pos[0]; *ay = pos[1]; *az = pos[2];
                }
            }
            t = k; (void)t;
        }
    }
    return found;
}

/* S1-driven branch teleport: the touch arrives but the native hash lookup
 * (FireBranchTeleport) finds nothing on boards whose S1 hash wasn't built
 * for custom names. Walk the S1 list directly (census-proven) for
 * <base>-POS01..05 + -VECTOR01..05, pick one at random, same c3c/dest
 * writes the native path makes. */
static void gm_branch_s1(int board, int lb, const char *base)
{
    void *mw = NULL;
    float px[5][3], vx[5][3];
    int n = 0, i, pick;
    if (!board || !lb || !base) return;
    if (IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) return;
    mw = *(void **)(board + BOARD_MESHWORLD);
    if (!mw || IsBadReadPtr(mw, 0x500)) return;
    for (i = 1; i <= 5; i++) {
        char pk[48], vk[48];
        float pp[3], vv[3];
        int bl = 0;
        while (base[bl]) bl++;
        if (bl + 8 >= 48) break;
        {
            int p;
            for (p = 0; p < bl; p++) { pk[p] = base[p]; vk[p] = base[p]; }
            pk[bl]='-'; pk[bl+1]='P'; pk[bl+2]='O'; pk[bl+3]='S';
            pk[bl+4]=(char)('0'+i/10); pk[bl+5]=(char)('0'+i%10); pk[bl+6]=0;
            vk[bl]='-'; vk[bl+1]='V'; vk[bl+2]='E'; vk[bl+3]='C';
            vk[bl+4]='T'; vk[bl+5]='O'; vk[bl+6]='R';
            vk[bl+7]=(char)('0'+i/10); vk[bl+8]=(char)('0'+i%10); vk[bl+9]=0;
        }
        if (!FindS1Position(mw, pk, pp)) break;
        if (!FindS1Position(mw, vk, vv)) break;
        px[n][0]=pp[0]; px[n][1]=pp[1]; px[n][2]=pp[2];
        vx[n][0]=vv[0]; vx[n][1]=vv[1]; vx[n][2]=vv[2];
        n++;
    }
    if (!n) return;
    pick = RNG_call((void *)0x4F7360, 0, n, 0);
    if (pick < 0 || pick >= n) pick = 0;
    *(unsigned char *)(lb + 0xC3C) = 1;
    *(float *)(lb + 0xC40) = px[pick][0];
    *(float *)(lb + 0xC44) = px[pick][1] + *(float *)(lb + 0x284) + 1.0f;
    *(float *)(lb + 0xC48) = px[pick][2];
    {
        float dx = vx[pick][0] - px[pick][0];
        float dy = vx[pick][1] - px[pick][1];
        float dz = vx[pick][2] - px[pick][2];
        float len = gm_sqrtf(dx * dx + dy * dy + dz * dz);
        int isB = (base[7] == 'B');
        int phys;
        if (len > 0.0001f) { dx /= len; dy /= len; dz /= len; }
        dx += dx; dy += dy; dz += dz;
        if (isB) { dx += dx; dy += dy; dz += dz; }
        phys = *(int *)(lb + 0x69 * 4);
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            *(float *)(phys + 0xCA4) = dx;
            *(float *)(phys + 0xCA8) = dy;
            *(float *)(phys + 0xCAC) = dz;
        }
    }
}
/* Named-base nearest (ROTATOR/GEAR): drawers can't filter by S1 name, so
 * this skips drawers and anchors purely on the given S1 bases (bare +
 * numbered + -TOUCH), then walks the live list near the anchor with the
 * full radius (platforms/gears are big; the 40u drawer-window misses rims).
 * Object cache is keyed (board,tag) while the ball stays near it. */
static int nbTagBoard = 0, nbTagTag = 0, nbTagObj = 0, nbTagVia = 0;
static int nbTagEpoch = 0;
static int naTagBoard = 0, naTagTag = 0, naTagN = 0;
static int naTagEpoch = 0;
static float naTagPos[64 * 3];
static int gm_nearest_obj_bases(int board, void *ext, const char **bases,
    int nbase, float bx, float by, float bz, float maxR, int tag)
{
    int best = 0, k, q, nball = 0;
    float bestD = maxR * maxR;
    int bi[8];
    void *mw = NULL;
    float ax = 0, ay = 0, az = 0;
    int haveAnchor = 0;
    if (!board || !ext || !bases || nbase <= 0) return 0;
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        int bcnt = *(int *)(board + 0x29D4 + 4);
        int *bitems = NULL;
        if (!IsBadReadPtr((void *)(board + 0x29D4 + 0x40C), 4))
            bitems = *(int **)(board + 0x29D4 + 0x40C);
        if (bitems && bcnt > 0 && bcnt <= 8 && !IsBadReadPtr(bitems, bcnt * 4)) {
            for (k = 0; k < bcnt && nball < 8; k++)
                if (gm_valid_ptr(bitems[k])) bi[nball++] = bitems[k];
        }
    }
    if (board == nbTagBoard && tag == nbTagTag && g_epoch == nbTagEpoch && gm_valid_ptr(nbTagObj) &&
        !IsBadReadPtr((void *)nbTagObj, 0x1100)) {
        if (gm_obj_near_ball(board, nbTagObj, maxR)) {
            int qq;
            for (qq = 0; qq < nball; qq++) if (bi[qq] == nbTagObj) break;
            if (qq >= nball) { g_nearest_via = nbTagVia; return nbTagObj; }
        }
        nbTagObj = 0;
    }
    if (!IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
        mw = *(void **)(board + BOARD_MESHWORLD);
        if (!mw || IsBadReadPtr(mw, 0x500)) mw = NULL;
    }
    if (mw) {
        if (board != naTagBoard || tag != naTagTag || g_epoch != naTagEpoch) {
            int bi2, kk;
            naTagBoard = board; naTagTag = tag; naTagEpoch = g_epoch; naTagN = 0;
            for (bi2 = 0; bi2 < nbase && naTagN < 64; bi2++) {
                const char *bs = bases[bi2];
                int bl = 0;
                while (bs[bl]) bl++;
                for (kk = -2; kk < 21 && naTagN < 64; kk++) {
                    char nm2[48];
                    float pp[3];
                    int p;
                    if (bl + 9 >= 48) continue;
                    for (p = 0; p < bl; p++) nm2[p] = bs[p];
                    if (kk < 0) {
                        if (kk == -2) { nm2[bl]='-'; nm2[bl+1]='T'; nm2[bl+2]='O'; nm2[bl+3]='U'; nm2[bl+4]='C'; nm2[bl+5]='H'; nm2[bl+6]=0; }
                        else nm2[bl] = 0;
                    }
                    else if (kk < 10) { nm2[bl] = (char)('0' + kk); nm2[bl + 1] = 0; }
                    else { nm2[bl] = (char)('0' + kk / 10); nm2[bl + 1] = (char)('0' + kk % 10); nm2[bl + 2] = 0; }
                    if (kk == 0) continue;
                    if (!FindS1Position(mw, nm2, pp)) continue;
                    naTagPos[naTagN * 3] = pp[0];
                    naTagPos[naTagN * 3 + 1] = pp[1];
                    naTagPos[naTagN * 3 + 2] = pp[2];
                    naTagN++;
                }
            }
        }
        {
            float bestA2 = maxR * maxR;
            int ai;
            for (ai = 0; ai < naTagN; ai++) {
                float dx = naTagPos[ai * 3] - bx;
                float dy = naTagPos[ai * 3 + 1] - by;
                float dz = naTagPos[ai * 3 + 2] - bz;
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < bestA2) {
                    bestA2 = d2;
                    ax = naTagPos[ai * 3]; ay = naTagPos[ai * 3 + 1]; az = naTagPos[ai * 3 + 2];
                    haveAnchor = 1;
                }
            }
        }
    }
    if (haveAnchor && !IsBadReadPtr((void *)(board + UNI_OBJ_LIST), 0x410)) {
        int n = (g_AthenaListGetSize && !IsBadReadPtr((void *)(board + UNI_OBJ_LIST), 16)) ?
            g_AthenaListGetSize((void *)(board + UNI_OBJ_LIST)) : 0;
        int *items = NULL;
        if (!IsBadReadPtr((void *)(board + UNI_OBJ_LIST + 0x40C), 4))
            items = *(int **)(board + UNI_OBJ_LIST + 0x40C);
        if (items && n > 0 && !IsBadReadPtr(items, 4)) {
            int lim = n > 256 ? 256 : n;
            for (k = 0; k < lim; k++) {
                int o;
                float dx, dy, dz, d2;
                int got = 0;
                if (IsBadReadPtr(items + k, 4)) break;
                o = items[k];
                if (!o || !gm_valid_ptr(o)) continue;
                if (IsBadReadPtr((void *)o, 0x1100)) continue;
                for (q = 0; q < nball; q++) if (bi[q] == o) break;
                if (q < nball) continue;
                if (!IsBadReadPtr((void *)(o + 0x10D4), 12)) {
                    dx = *(float *)(o + 0x10D4) - ax;
                    dy = *(float *)(o + 0x10D8) - ay;
                    dz = *(float *)(o + 0x10DC) - az;
                    d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < bestD) got = 1;
                }
                if (!got && !IsBadReadPtr((void *)(o + 0x10E0), 12)) {
                    dx = *(float *)(o + 0x10E0) - ax;
                    dy = *(float *)(o + 0x10E4) - ay;
                    dz = *(float *)(o + 0x10E8) - az;
                    d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < bestD) got = 1;
                }
                if (got) { bestD = d2; best = o; }
            }
        }
    }
    if (best) {
        nbTagBoard = board; nbTagTag = tag; nbTagEpoch = g_epoch; nbTagObj = best; nbTagVia = 2;
        g_nearest_via = 2;
    } else {
        nbTagBoard = board; nbTagTag = tag; nbTagEpoch = g_epoch; nbTagObj = 0; nbTagVia = 0;
        g_nearest_via = 0;
    }
    return best;
}
static const char *g_famS1_11[] = { "SPINNY", "SPINNER", "BONK", "BRIDGE" };
static const char *g_famS1_13[] = { "WOBBLY", "WAVY" };
static const char *g_base_ROTATOR[] = { "ROTATOR" };
static const char *g_base_GEAR[] = { "GEAR", "BIGGEAR" };
static const char *g_famS1_15[] = { "NEONPLATFORM", "ROTATOR", "GEAR", "BIGGEAR", "SPEEDCYLINDER", "TIMEBUTTON", "LIFTER", "DFLOOR", "TRODE", "BLOCKDAWG", "FALLOUT" };

/* Nearest dynamic object to a point: drawer slots first (exact object,
 * zero risk), then an S1-anchored 0x2578 walk (recovers idx-0 singletons;
 * the S1 anchor disambiguates, tight radius, balls excluded).
 * g_nearest_via: 0=none, 1=drawer, 2=S1 walk. */
static int gm_nearest_obj(int board, void *ext, int family,
    float bx, float by, float bz, float maxR)
{
    int best = 0, i, k, q, nball = 0;
    float bestD = maxR * maxR;
    int bi[8];
    if (!board || !ext) return 0;
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        int bcnt = *(int *)(board + 0x29D4 + 4);
        int *bitems = NULL;
        if (!IsBadReadPtr((void *)(board + 0x29D4 + 0x40C), 4))
            bitems = *(int **)(board + 0x29D4 + 0x40C);
        if (bitems && bcnt > 0 && bcnt <= 8 && !IsBadReadPtr(bitems, bcnt * 4)) {
            for (k = 0; k < bcnt && nball < 8; k++)
                if (gm_valid_ptr(bitems[k])) bi[nball++] = bitems[k];
        }
    }
    {
        int nd = Gm_DrawerCount(ext, family);
        /* v39: cabinet grows — no 64 clamp */
        for (i = 1; i < nd; i++) {
            void *sl = Gm_DynSlotPtr(ext, family, i);
            int o;
            float dx, dy, dz, d2;
            if (!sl || IsBadReadPtr(sl, 64)) continue;
            o = ((int *)sl)[2];
            if (!o || !gm_valid_ptr(o)) continue;
            dx = ((float *)sl)[3] - bx;
            dy = ((float *)sl)[4] - by;
            dz = ((float *)sl)[5] - bz;
            d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD) { bestD = d2; best = o; g_nearest_via = 1; }
        }
    }
    g_nearest_via = best ? 1 : 0;
    /* idx-0 legacy singleton (first-created per family, e.g. WOBBLY1): no
     * drawer slot, so the loop above never sees it — touching the beginning
     * square platform resolved to the next drawer instead (Wobbly 2026-12-11).
     * via=5. Kind-blind like the drawer pass; kind gates live at callers. */
    { int f0b = (family < 16) ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE;
      int f0i = (family < 16) ? family : (family - 16);
      if (family >= 0 && family < GM_DYN_MAXTYPES &&
        !IsBadReadPtr((void *)((char *)ext + f0b + f0i * 16), 16)) {
        DWORD *t0 = (DWORD *)((char *)ext + f0b);
        int o0 = (int)t0[f0i * 4];
        if (o0 && gm_valid_ptr(o0) && !IsBadReadPtr((void *)o0, 4)) {
            float dx = ((float *)t0)[f0i * 4 + 1] - bx;
            float dy = ((float *)t0)[f0i * 4 + 2] - by;
            float dz = ((float *)t0)[f0i * 4 + 3] - bz;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD) { bestD = d2; best = o0; g_nearest_via = 5; }
        }
      } }
    /* S1-anchored fallback (recovers unregistered late S1s).
     * Per-touch cost is the lag source, so: anchors cached per board+family,
     * resolved object cached while the ball stays near it. */
    if (!best) {
        static int wcBoard = 0, wcFamily = -1, wcObj = 0, wcVia = 0;
        static int wcEpoch = 0;
        static int anBoard = 0, anFam = -1, anN = 0;
        static int anEpoch = 0;
        static float anPos[512 * 3]; /* v39: was 64 anchors */
        int useCache = 0;
        if (board == wcBoard && family == wcFamily && g_epoch == wcEpoch && gm_valid_ptr(wcObj) &&
            !IsBadReadPtr((void *)wcObj, 0x1100)) {
            float cdx, cdy, cdz, cd2;
            int cgot = 0;
            if (!IsBadReadPtr((void *)(wcObj + 0x10D4), 12)) {
                cdx = *(float *)(wcObj + 0x10D4) - bx;
                cdy = *(float *)(wcObj + 0x10D8) - by;
                cdz = *(float *)(wcObj + 0x10DC) - bz;
                cd2 = cdx * cdx + cdy * cdy + cdz * cdz;
                if (cd2 < maxR * maxR) cgot = 1;
            }
            if (!cgot && !IsBadReadPtr((void *)(wcObj + 0x10E0), 12)) {
                cdx = *(float *)(wcObj + 0x10E0) - bx;
                cdy = *(float *)(wcObj + 0x10E4) - by;
                cdz = *(float *)(wcObj + 0x10E8) - bz;
                cd2 = cdx * cdx + cdy * cdy + cdz * cdz;
                if (cd2 < maxR * maxR) cgot = 1;
            }
            if (cgot) {
                int q;
                for (q = 0; q < nball; q++) if (bi[q] == wcObj) break;
                if (q >= nball) { best = wcObj; g_nearest_via = wcVia; useCache = 1; }
            }
            if (!useCache && wcObj) { wcObj = 0; }
        }
        if (!useCache && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
            void *mw = *(void **)(board + BOARD_MESHWORLD);
            const char **bases = NULL;
            int nbase = 0;
            float ax = 0, ay = 0, az = 0;
            int haveAnchor = 0;
            if (family == 11) { bases = g_famS1_11; nbase = 4; }
            else if (family == 13) { bases = g_famS1_13; nbase = 2; }
            else if (family == 15) { bases = g_famS1_15; nbase = 11; }
            if (mw && !IsBadReadPtr(mw, 0x500) && bases) {
                int bi2, kk;
                if (board != anBoard || family != anFam || g_epoch != anEpoch) {
                    anBoard = board; anFam = family; anEpoch = g_epoch; anN = 0;
                    for (bi2 = 0; bi2 < nbase && anN < 512; bi2++) {
                        const char *bs = bases[bi2];
                        int bl = 0;
                        while (bs[bl]) bl++;
                        for (kk = -1; kk < 21 && anN < 512; kk++) {
                            char nm2[48];
                            float pp[3];
                            int p;
                            if (bl + 3 >= 48) continue;
                            for (p = 0; p < bl; p++) nm2[p] = bs[p];
                            if (kk < 0) { nm2[bl] = 0; }
                            else if (kk < 10) { nm2[bl] = (char)('0' + kk); nm2[bl + 1] = 0; }
                            else { nm2[bl] = (char)('0' + kk / 10); nm2[bl + 1] = (char)('0' + kk % 10); nm2[bl + 2] = 0; }
                            if (kk == 0) continue;
                            if (!FindS1Position(mw, nm2, pp)) {
                                /* zero-padded twins: S1s named BASE01..BASE09
                                 * never match BASE1..BASE9 (exact compare). */
                                if (kk < 1 || kk > 9) continue;
                                nm2[bl] = '0'; nm2[bl + 1] = (char)('0' + kk);
                                nm2[bl + 2] = 0;
                                if (!FindS1Position(mw, nm2, pp)) continue;
                            }
                            if (anN >= 512) continue;
                            anPos[anN * 3] = pp[0];
                            anPos[anN * 3 + 1] = pp[1];
                            anPos[anN * 3 + 2] = pp[2];
                            anN++;
                        }
                    }
                }
                {
                    float bestA2 = maxR * maxR;
                    int ai;
                    for (ai = 0; ai < anN; ai++) {
                        float dx = anPos[ai * 3] - bx;
                        float dy = anPos[ai * 3 + 1] - by;
                        float dz = anPos[ai * 3 + 2] - bz;
                        float d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 < bestA2) {
                            bestA2 = d2;
                            ax = anPos[ai * 3]; ay = anPos[ai * 3 + 1]; az = anPos[ai * 3 + 2];
                            haveAnchor = 1;
                        }
                    }
                }
            }
            if (haveAnchor &&
                !IsBadReadPtr((void *)(board + UNI_OBJ_LIST), 0x410)) {
                int n = (g_AthenaListGetSize && !IsBadReadPtr((void *)(board + UNI_OBJ_LIST), 16)) ?
                    g_AthenaListGetSize((void *)(board + UNI_OBJ_LIST)) : 0;
                int *items = NULL;
                if (!IsBadReadPtr((void *)(board + UNI_OBJ_LIST + 0x40C), 4))
                    items = *(int **)(board + UNI_OBJ_LIST + 0x40C);
                if (items && n > 0 && !IsBadReadPtr(items, 4)) {
                    int lim = n > 256 ? 256 : n;
                    float wD2 = maxR * maxR; /* walk window = caller radius (big platforms need it) */
                    for (k = 0; k < lim; k++) {
                        int o;
                        float dx, dy, dz, d2;
                        if (IsBadReadPtr(items + k, 4)) break;
                        o = items[k];
                        if (!o || !gm_valid_ptr(o)) continue;
                        if (IsBadReadPtr((void *)o, 0x1100)) continue;
                        for (q = 0; q < nball; q++) if (bi[q] == o) break;
                        if (q < nball) continue;
                        if (!IsBadReadPtr((void *)(o + 0x10D4), 12)) {
                            dx = *(float *)(o + 0x10D4) - ax;
                            dy = *(float *)(o + 0x10D8) - ay;
                            dz = *(float *)(o + 0x10DC) - az;
                            d2 = dx * dx + dy * dy + dz * dz;
                            if (d2 < wD2) { wD2 = d2; best = o; g_nearest_via = 2; continue; }
                        }
                        /* GameLevel layout (WOBBLY): live pos at +0x10D8/DC/E0,
                         * +0x10D4 is the render ptr (garbage as position). */
                        if (!IsBadReadPtr((void *)(o + 0x10D8), 12)) {
                            dx = *(float *)(o + 0x10D8) - ax;
                            dy = *(float *)(o + 0x10DC) - ay;
                            dz = *(float *)(o + 0x10E0) - az;
                            d2 = dx * dx + dy * dy + dz * dz;
                            if (d2 < wD2) { wD2 = d2; best = o; g_nearest_via = 2; continue; }
                        }
                        if (!IsBadReadPtr((void *)(o + 0x10E0), 12)) {
                            dx = *(float *)(o + 0x10E0) - ax;
                            dy = *(float *)(o + 0x10E4) - ay;
                            dz = *(float *)(o + 0x10E8) - az;
                            d2 = dx * dx + dy * dy + dz * dz;
                            if (d2 < wD2) { wD2 = d2; best = o; g_nearest_via = 2; }
                        }
                    }
                }
            }
            if (best) { wcBoard = board; wcFamily = family; wcEpoch = g_epoch; wcObj = best; wcVia = g_nearest_via; }
            else { wcBoard = board; wcFamily = family; wcEpoch = g_epoch; wcObj = 0; wcVia = 0; }
        }
    }
    return best;
}


static void __attribute__((thiscall)) game_update_impl(void* t) {
    (void)t;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        PatchThread(NULL);
        wlog("[gm] frame installed\r\n", 24);
        /* Active-mods census (public log): which other mods were
         * loaded this launch — first thing a bug report needs. Runs
         * once, after installs, so loader-order is settled. */
        gm_log_active_mods();
    }
    gm_throttle_board(gm_app_board());
    /* Menu-transition latch clear: retries can reuse the same board address,
     * so address-change detection alone sticks per-race latches (EXTRATIME
     * done, revive) forever. Any frame with no live board = menu/teardown
     * = the next race is a new epoch. Running paused keeps its board, so
     * ESC never triggers a clear. The scene_end/level_start epoch bump
     * covers hosts that call them (forces a clear even if a board
     * pointer survives teardown). */
    { int ab = 0;
      if (!IsBadReadPtr((void*)0x005341E0, 4)) { int a2 = *(int*)0x005341E0;
        if (gm_valid_ptr(a2) && !IsBadReadPtr((void*)a2, 0x600) && !IsBadReadPtr((void*)(a2+0x220), 4)) {
          int p2 = *(int*)(a2+0x220);
          if (gm_valid_ptr(p2) && !IsBadReadPtr((void*)p2, 0x60) && !IsBadReadPtr((void*)(p2+0x0C), 4)) {
            int b2 = *(int*)(p2+0x0C);
            if (gm_valid_ptr(b2) && !IsBadReadPtr((void*)b2, 0x900)) ab = b2;
          }
        }
      }
      /* Two-frame debounce: a single transient no-board frame (teardown
       * flicker) must not wipe live-race latches. */
      { static int s_saw = 0; static int s_ep = -1;
        if (s_ep != g_epoch) { s_ep = g_epoch; ab = 0; }
        if (!ab) { if (s_saw == 1) s_saw = 2;
            else if (s_saw == 2) { s_saw = 0; g_extimeBoard = 0; g_extimeDone = 0; g_reviveBall = 0; g_reviveBoard = 0; } }
        else s_saw = 1; } }
    /* Odd E:LIMIT revive latch: native kills ungated; wrong-gravity touches
     * get life back before the engine consumes the death. */
    if (g_reviveBall) {
        int board = gm_app_board();
        if (board && board == g_reviveBoard && gm_valid_ptr(g_reviveBall) &&
            !IsBadReadPtr((void *)g_reviveBall, 0x800)) {
            /* One-shot consume: without this, one wrong-gravity touch
             * permanently revives this ball's later LEGIT axis==0 LIMIT
             * kills on the same board and race (god-mode). */
            if (*(unsigned char *)(g_reviveBall + 0x2E9) == 1) {
                *(unsigned char *)(g_reviveBall + 0x768) = 1;
                *(unsigned char *)(g_reviveBall + 0x2E9) = 0;
                { char lb[64]; int n2 = wsprintfA(lb, "[odd] revived\r\n"); wlog(lb, n2); }
                g_reviveBall = 0;
                g_reviveBoard = 0;
            }
        } else {
            g_reviveBall = 0;
            g_reviveBoard = 0;
        }
    }
    /* Toob branch S1-proximity driver (both forks): the E:BRANCH(B) S6
     * quad lives in a sub-mesh, so touches do arrive and the gm_06 touch
     * path handles them by hash. This driver covers stock-geometry gaps
     * (and customs without quads): drive (A)/(B) from S1 POS positions.
     * Edge-trigger per ball (0x2CD bits 8/16 — hammer owns 1/2/4,
 * never share an edge byte with another driver). Re-arm on exit. */
    {
    int board = gm_app_board();
    if (board && !*(unsigned char *)(board + 0x874)) {
        int bc = 0, *bi = NULL;
        if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
            bc = *(int *)(board + 0x29D4 + 4);
            if (bc >= 1 && bc <= 4) {
                bi = *(int **)(board + 0x29D4 + 0x40C);
                if (!bi || IsBadReadPtr(bi, (unsigned)bc * 4)) { bc = 0; bi = NULL; }
            } else { bc = 0; }
        }
        if (bi) {
            void *mw = NULL;
            static int brdChecked = 0;
            static int s_brdEpoch = 0;
            static int brdHas = 0;
            /* S1 anchor cache: POS tables are level-static, so resolve all
             * 10 BRANCH(A/B)-POS0i once per board instead of 10 full
             * AthenaList walks per ball per frame. */
            static int s_posBoard = 0;
            static float s_posA[5][3], s_posB[5][3];
            static unsigned s_posVA = 0, s_posVB = 0;
            if (!IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                mw = *(void **)(board + BOARD_MESHWORLD);
                if (!mw || IsBadReadPtr(mw, 0x500)) mw = NULL;
            }
            if (mw) {
                int k;
                if (board != brdChecked || g_epoch != s_brdEpoch) {
                    float pp0[3];
                    int f2, i2;
                    brdChecked = board; s_brdEpoch = g_epoch;
                    brdHas = (FindS1Position(mw, "BRANCH(A)-POS01", pp0) ||
                              FindS1Position(mw, "BRANCH(B)-POS01", pp0));
                    s_posBoard = board; s_posVA = 0; s_posVB = 0;
                    for (f2 = 0; f2 < 2; f2++) for (i2 = 1; i2 <= 5; i2++) {
                        char pk2[48]; float pp2[3]; int p2;
                        const char *br2 = f2 ? "BRANCH(B)" : "BRANCH(A)";
                        for (p2 = 0; br2[p2]; p2++) pk2[p2] = br2[p2];
                        pk2[p2] = 0;
                        { char *s2 = pk2 + p2;
                          *s2++ = '-'; *s2++ = 'P'; *s2++ = 'O'; *s2++ = 'S';
                          *s2++ = (char)('0' + i2 / 10); *s2++ = (char)('0' + i2 % 10);
                          *s2 = 0; }
                        if (FindS1Position(mw, pk2, pp2)) {
                            float (*dst)[3] = f2 ? s_posB : s_posA;
                            dst[i2-1][0] = pp2[0]; dst[i2-1][1] = pp2[1]; dst[i2-1][2] = pp2[2];
                            if (f2) s_posVB |= (1u << (i2 - 1)); else s_posVA |= (1u << (i2 - 1));
                        }
                    }
                }
                if (brdHas) {
                for (k = 0; k < bc; k++) {
                    int b = bi[k];
                    float bx, by, bz;
                    int f;
                    if (!b || IsBadReadPtr((void *)b, 0xD00)) continue;
                    bx = *(float *)(b + 0x164);
                    by = *(float *)(b + 0x168);
                    bz = *(float *)(b + 0x16C);
                    for (f = 0; f < 2; f++) {
                        const char *br = f ? "BRANCH(B)" : "BRANCH(A)";
                        int bit = f ? 16 : 8;
                        int i, hit = 0;
                        for (i = 1; i <= 5 && !hit; i++) {
                            float *pp;
                            if (f ? !(s_posVB & (1u << (i - 1))) : !(s_posVA & (1u << (i - 1)))) continue;
                            pp = f ? s_posB[i - 1] : s_posA[i - 1];
                            {
                                float dx = pp[0] - bx, dy = pp[1] - by, dz = pp[2] - bz;
                                float d2 = dx * dx + dy * dy + dz * dz;
                                if (d2 < 10000.0f) hit = 1;
                            }
                        }
                        {
                            int was = (*(unsigned char *)(b + 0x2CD)) & bit;
                            if (hit && !was && *(unsigned char *)(b + 0xC3C) == 0) {
                                FireBranchTeleport((void *)board, (int *)b, br, f);
                                *(unsigned char *)(b + 0x2CD) |= (unsigned char)bit;
                                { char lb3[96]; int n3 = wsprintfA(lb3,
                                    "[toob] PROX %s c3c=%d dest=%d,%d,%d\r\n", f ? "(B)" : "(A)",
                                    (int)(*(unsigned char *)(b + 0xC3C)),
                                    (int)*(float *)(b + 0xC40),
                                    (int)*(float *)(b + 0xC44),
                                    (int)*(float *)(b + 0xC48));
                                  wlog(lb3, n3); }
                            } else if (!hit && was) {
                                *(unsigned char *)(b + 0x2CD) &= (unsigned char)~bit;
                            }
                        }
                    }
                }
            }
            }
            }
            }
            }
            /* (Dizzy swirl ride intentionally native: verified working 2026-12-07.) */
    /* Sky one-shots: pillar mesh fill + magnifier state (per board). */
            {
            int board = gm_app_board();
        if (board) {
            static int skyDoneBoard = 0;
            static int skyEpoch = 0;
            void *ext = GetBoardExt((void *)board);
            if ((board != skyDoneBoard || skyEpoch != g_epoch) && ext) {
                skyDoneBoard = board; skyEpoch = g_epoch;
                if (GetBoardFeat((void *)board) & FEAT_SKY_PILLARS) {
                    int m1 = *(int *)((char *)ext + UNI_POPCYL_MESH_BASE);
                    int m84 = 0, m88 = 0;
                    if (BoardHasOffset((void *)board, 0x4384, 8)) {
                        m84 = *(int *)((char *)board + 0x4384);
                        m88 = *(int *)((char *)board + 0x4388);
                    }
                    if (gm_valid_ptr(m1) && !IsBadReadPtr((void *)m1, 8)) {
                        /* 0x436C intentionally untouched: native Sky ctor keeps
                         * the skypillar mesh there (pillar fill owns it) — a
                         * popcyl mirror here would pose pillars as popcylinders. */
                        if (BoardHasOffset((void *)board, 0x4384, 4) &&
                            *(int *)((char *)board + 0x4384) == 0)
                            *(int *)((char *)board + 0x4384) = m1;
                    }
                    {
                        int mg = *(int *)((char *)ext + UNI_MAGNIFYING_GLASS);
                        int s47 = BoardHasOffset((void *)board, 0x47AC, 4) ?
                            *(int *)((char *)board + 0x47AC) : -1;
                        char lb[96]; int n2 = wsprintfA(lb,
                            "[sky] pillarfill m1=0x%X m84=0x%X m88=0x%X mag=0x%X s47=0x%X\r\n",
                            (unsigned)m1, (unsigned)m84, (unsigned)m88,
                            (unsigned)mg, (unsigned)s47);
                        wlog(lb, n2);
                    }
                }
            }
        }
    }
}

static void __attribute__((thiscall)) ball_update_impl(void* t, void* b) { (void)t; (void)b; }
static void __attribute__((thiscall)) render_apply_impl(void* t, void* a, float* b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) button_toggle_impl(void* t, const char* a, bool c) { (void)t; (void)a; (void)c; }
static void __attribute__((thiscall)) slider_change_impl(void* t, const char* a, float b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) cycle_change_impl(void* t, const char* a, const char* b) { (void)t; (void)a; (void)b; }
/* Tower touch rewire helpers (slot-29-less reactions, fed by loader reports).
 * Proximity replaces the inline path's sceneObj match (the report carries
 * no scene object): the touching ball is on the plate, so nearest-in-window
 * wins; single-item families skip matching entirely. */
static int gm_touch_ctx(int *boardOut, void **extOut)
{
    int board = gm_app_board();
    void *ext;
    if (!board) return 0;
    ext = GetBoardExt((void *)board);
    if (!ext) return 0;
    *boardOut = board; *extOut = ext;
    return 1;
}

static int gm_ball_near(int board, float x, float y, float z)
{
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        int bcnt = *(int *)(board + 0x29D4 + 4);
        int *bitems;
        if (bcnt >= 1 && bcnt < 64) {
            int bi, best = 0;
            float bestD2 = 3600.0f;
            bitems = *(int **)(board + 0x29D4 + 0x40C);
            if (!bitems || IsBadReadPtr(bitems, bcnt * 4)) return 0;
            for (bi = 0; bi < bcnt; bi++) {
                int bl = bitems[bi];
                if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
                {
                    float dx = *(float *)(bl + 0x164) - x;
                    float dy = *(float *)(bl + 0x168) - y;
                    float dz = *(float *)(bl + 0x16C) - z;
                    float d2 = dx * dx + dz * dz;
                    if (dy > -80.0f && dy < 20.0f && d2 < bestD2) {
                        bestD2 = d2; best = bl;
                    }
                }
            }
            return best;
        }
    }
    return 0;
}

static int gm_item_pos(int item, float *x, float *y, float *z)
{
    if (!gm_valid_ptr(item) || IsBadReadPtr((void *)item, 0x1108)) return 0;
    if (IsBadReadPtr((void *)(item + 0x10D8), 12)) return 0;
    *x = *(float *)(item + 0x10D8);
    *y = *(float *)(item + 0x10DC);
    *z = *(float *)(item + 0x10E0);
    if (*x > 20000.0f || *x < -20000.0f) return 0;
    if (*y > 20000.0f || *y < -20000.0f) return 0;
    if (*z > 20000.0f || *z < -20000.0f) return 0;
    return 1;
}

/* Live-ball resolution for loader reports: the reported pointer can be a
 * shadow (stale pos, garbage phys). Prefer it only if it is a member of
 * the board's live list; else first player-indexed ball, else first live. */
static int gm_report_ball(int board, int reported)
{
    int bcnt = 0, *bitems = NULL, bi;
    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
        bcnt = *(int *)(board + 0x29D4 + 4);
        if (bcnt >= 1 && bcnt < 64) {
            bitems = *(int **)(board + 0x29D4 + 0x40C);
            if (!bitems || IsBadReadPtr(bitems, bcnt * 4)) { bcnt = 0; bitems = NULL; }
        } else { bcnt = 0; }
    }
    if (reported && gm_valid_ptr(reported) && !IsBadReadPtr((void *)reported, 0x810)) {
        for (bi = 0; bi < bcnt; bi++)
            if (bitems[bi] == reported) return reported;
    }
    if (bitems) {
        for (bi = 0; bi < bcnt; bi++) {
            int bl = bitems[bi];
            if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
            if (IsBadReadPtr((void *)(bl + 0xC3C), 1)) continue;
            if (*(char *)(bl + 0xC3C)) return bl;
        }
        for (bi = 0; bi < bcnt; bi++) {
            int bl = bitems[bi];
            int pid;
            if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
            if (IsBadReadPtr((void *)(bl + 0x18), 4)) continue;
            pid = *(int *)(bl + 0x18);
            if (pid >= 0 && pid <= 3) return bl;
        }
        if (reported && gm_valid_ptr(reported) && !IsBadReadPtr((void *)reported, 0x810) &&
            !IsBadReadPtr((void *)(reported + 0x164), 12)) {
            float rx = *(float *)(reported + 0x164);
            float ry = *(float *)(reported + 0x168);
            float rz = *(float *)(reported + 0x16C);
            int bb = 0;
            float bd = -1.0f;
            for (bi = 0; bi < bcnt; bi++) {
                int bl = bitems[bi];
                if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
                if (IsBadReadPtr((void *)(bl + 0x164), 12)) continue;
                { float dx = *(float *)(bl + 0x164) - rx;
                  float dy = *(float *)(bl + 0x168) - ry;
                  float dz = *(float *)(bl + 0x16C) - rz;
                  float d2 = dx * dx + dy * dy + dz * dz;
                  if (bd < 0.0f || d2 < bd) { bd = d2; bb = bl; } }
            }
            if (bb) return bb;
        }
        for (bi = 0; bi < bcnt; bi++) {
            int bl = bitems[bi];
            if (gm_valid_ptr(bl) && !IsBadReadPtr((void *)bl, 0x810)) return bl;
        }
    }
    return 0;
}
int gm_app_raw(void)
{
    int app = 0;
    if (!IsBadReadPtr((void *)0x005341E0, 4)) {
        app = *(int *)0x005341E0;
        if (!gm_valid_ptr(app) || IsBadReadPtr((void *)app, 0x800)) app = 0;
    }
    return app;
}

/* Tournament-mode score award shared by EXTRATIME/BELL/TENBONUS. */
static void gm_award(int app, int board, int lb, int amount)
{
    int gameMode = 0, pidx = -1;
    void *mem;
    int so;
    if (!app || !lb) return;
    if (!IsBadReadPtr((void *)(app + 0x220), 4)) gameMode = *(int *)(app + 0x220);
    if (!IsBadReadPtr((void *)(lb + 0x18), 4)) pidx = *(int *)(lb + 0x18);
    if (!gameMode || pidx < 0 || pidx > 3) return;
    if (*(char *)(gameMode + 0x10) != 0 || *(char *)(gameMode + 0x11) != 0) return;
    *(unsigned *)(pidx * 0xA0 + 0x5EC + app) = (unsigned)amount;
    if (!g_operatorNew || !g_ScoreObjectCtor || !g_TimerDecrement || !g_AthenaListAppend) return;
    mem = g_operatorNew(0x30);
    if (!mem) return;
    so = g_ScoreObjectCtor(mem, board, pidx * 0xA0 + 0x5CC + app, "EXTRA TIME:");
    if (g_TimerDecrement) g_TimerDecrement(so);
    if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
}

static void gm_snd3d(int app, int devOff, int lb)
{
    unsigned snd = 0;
    char db[128]; int dn;
    if (!g_SoundPlay3D || !app || !lb) {
        dn = wsprintfA(db, "[snd3d] SKIP dev=0x%X app=%d lib=%d sndfn=%d\r\n", devOff, app ? 1 : 0, lb ? 1 : 0, g_SoundPlay3D ? 1 : 0);
        wlog(db, dn); return;
    }
    if (!IsBadReadPtr((void *)(app + devOff), 4)) snd = *(unsigned *)(app + devOff);
    dn = wsprintfA(db, "[snd3d] dev=0x%X snd=0x%X app=0x%X lb=0x%X\r\n", devOff, snd, (unsigned)app, (unsigned)lb);
    wlog(db, dn);
    if (!snd) return;
    if (IsBadReadPtr((void *)(lb + 0x164), 12)) return;
    g_SoundPlay3D((void *)snd, *(float *)(lb + 0x164), *(float *)(lb + 0x168), *(float *)(lb + 0x16C), 1.0f);
    dn = wsprintfA(db, "[snd3d] dev=0x%X DONE\r\n", devOff);
    wlog(db, dn);
}

/* Neon LIGHTSOFF/LIGHTSON (shell path): ext-first light resolve + vtable
 * validation. board+0x436C is cross-family shared; ext UNI_NEON_LIGHT_P1/P2
 * is authoritative (gm_06 order). toggleFn expected at RVA 0x6B4D0. */
static unsigned gm_neon_light(int board, void *ext, int pidx, const char *ev)
{
    unsigned cand = 0, src = 0, vtbl = 0, fn = 0;
    unsigned expFn = g_moduleBase + 0x6B4D0;
    DWORD extOff = (pidx == 1) ? UNI_NEON_LIGHT_P2 : UNI_NEON_LIGHT_P1;
    char db[224]; int dn;
    if (ext && ExtHasOffset(ext, extOff, 4)) { cand = *(unsigned *)((char *)ext + extOff); if (cand) src = 1; }
    if (!cand && BoardHasOffset((void *)board, 0x436C + (unsigned)pidx * 4, 4)) {
        cand = *(unsigned *)((char *)board + 0x436C + (unsigned)pidx * 4);
        if (cand) src = 2;
    }
    dn = wsprintfA(db, "[neon] %s pidx=%d light=0x%X src=%d(board436C=%d)\r\n", ev, pidx, cand, (int)src,
        BoardHasOffset((void *)board, 0x436C + (unsigned)pidx * 4, 4) ? *(int *)((char *)board + 0x436C + (unsigned)pidx * 4) : 0);
    wlog(db, dn);
    if (!cand || IsBadReadPtr((void *)cand, 4)) return 0;
    vtbl = *(unsigned *)cand;
    if (!vtbl || IsBadReadPtr((void *)vtbl, 0x14)) return 0;
    fn = *(unsigned *)(vtbl + 0x10);
    dn = wsprintfA(db, "[neon] %s vt=0x%X slot4=0x%X exp=0x%X ok=%d\r\n", ev, vtbl, fn, expFn, (fn == expFn) ? 1 : 0);
    wlog(db, dn);
    if (fn != expFn) return 0;
    return cand;
}
static void gm_neon_log(const char *s) { char db[64]; int dn = wsprintfA(db, "%s\r\n", s); wlog(db, dn); }

/* ---- pair2: exact touch identity via mid-function tap ----
 * The loader reports (ball, plane name); the game sees (collObj pair).
 * Tap sits INSIDE 0x40C5D0 (after its prologue, at +0x1C) where EDI already
 * holds collObj: p0=[EDI+0], p1=[EDI+4], name=[[EDI+4]+0x864] — all values
 * the game itself dereferences next, so the reads are as safe as the game.
 * No calls in the cave (register-only); ring keyed by loader name on lookup.
 * Record-only phase: resolvers stay nearest until the diag proves p0/p1. */
/* Host-pair identity (loader GetLastCollisionPair export).
 * The mid-dispatch tap this replaces (record-then-tailjump inside 0x40C5D0,
 * hardcoding the [esp+0x54] frame) crashed at race finish (AV 0x40BEE9,
 * bisect-proven): a client-side second hook on the dispatch path is not
 * safe. The pair now comes from the host itself, which stores it before the
 * mod event loop, so it is exact and synchronous with the event handled.
 * Old loaders lack the export: resolve fails, pair stays 0, every consumer
 * falls back to proximity (same as tap-off).
 * Resolve tries the plain C name AND the stdcall-decorated form (a C++
 * __declspec(dllexport) __stdcall without extern "C" leaves only the
 * decorated export, which the plain lookup misses). Retried on every new
 * board until it succeeds, so loader load-order can never wedge it. */
typedef void (__stdcall *HostPairFn)(int *, int *);
int gm_hostP0 = 0, gm_hostP1 = 0;
static HostPairFn s_hostPairFn = 0;
static int s_hostPairTried = 0;
static int s_hostPairBoard = 0;
static int s_hostPairEpoch = -1;
static int s_hostPairLogged = 0;
static void gm_hostpair_resolve(void) {
    HANDLE snap;
    MODULEENTRY32 me;
    int nmod = 0;
    if (s_hostPairTried) return;
    s_hostPairTried = 1;
    /* Self-configuring: walk our own loaded modules, first export wins.
     * No hardcoded loader DLL name. */
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == (HANDLE)-1) return;
    me.dwSize = sizeof(me);
    if (Module32First(snap, &me)) do {
        HMODULE h = GetModuleHandleA(me.szModule);
        nmod++;
        if (!s_hostPairLogged) {
            char ml[96]; int mn;
            mn = wsprintfA(ml, "[pair2] mod %.60s\r\n", me.szModule);
            wlog(ml, mn);
        }
        if (h && !s_hostPairFn) {
            HostPairFn f = (HostPairFn)GetProcAddress(h, "GetLastCollisionPair");
            const char *hit = "GetLastCollisionPair";
            if (!f) { f = (HostPairFn)GetProcAddress(h, "_GetLastCollisionPair@8"); hit = "_GetLastCollisionPair@8"; }
            if (f) {
                char hl[128]; int hn;
                s_hostPairFn = f;
                hn = wsprintfA(hl, "[pair2] host %s resolved from %.60s\r\n", hit, me.szModule);
                wlog(hl, hn);
            }
        }
    } while (Module32Next(snap, &me));
    CloseHandle(snap);
    s_hostPairLogged = 1;
    { char lb[96]; int n2 = wsprintfA(lb, "[pair2] host %s (%d mods)\r\n", s_hostPairFn ? "exact ACTIVE" : "export missing, proximity fallback", nmod); wlog(lb, n2); }
}
/* Per-touch fetch: the host stored this touch's pair just before our event. */
static void gm_hostpair_poll(int board) {
    int a = 0, b = 0;
    gm_hostP0 = 0; gm_hostP1 = 0;
    if (!s_hostPairFn && board && (board != s_hostPairBoard || g_epoch != s_hostPairEpoch)) {
        s_hostPairBoard = board; s_hostPairEpoch = g_epoch; s_hostPairTried = 0;
    }
    gm_hostpair_resolve();
    if (!s_hostPairFn) return;
    s_hostPairFn(&a, &b);
    if (gm_valid_ptr(a)) gm_hostP0 = a;
    if (gm_valid_ptr(b)) gm_hostP1 = b;
}

/* Exact touch identity from the host pair (GetLastCollisionPair).
 * The loader stores this touch's instance pair before our event. Pair values
 * name the instance directly (object pointer) or indirectly (collision block
 * carrying the entity at +0x47C — the old CEA tap shape; user log 2026-12-12
 * proved it: p0/p1 matched no drawer, all touches fell to proximity).
 * Match order: drawer identity vs any candidate, idx-0 identity, then vtable
 * membership vs the live drawer vtable SET (drawers mix vtables, e.g. 13 =
 * wobbly+wavy, so one refvt is wrong). Else 0 = caller falls back to nearest.
 * via=3. No distance search on a hit. */
static int gm_exact_obj(int board, void *ext, int family,
    float bx, float by, float bz, float maxR, int nogate)
{
    int ent = 0, nd, si, famok = 0;
    int cand[4]; int nc = 0;
    int vts[8]; int nv = 0;
    float gate2;
    if (!board || !ext) return 0;
    /* Host pair names the exact touched instance (old loader = 0,0 and
     * every caller falls back to nearest, same as tap-off). */
    if (!gm_hostP0 && !gm_hostP1) return 0;
    /* Candidate set: raw pair + entity behind +0x47C (guarded). */
    if (gm_valid_ptr(gm_hostP0)) cand[nc++] = gm_hostP0;
    if (gm_valid_ptr(gm_hostP1)) cand[nc++] = gm_hostP1;
    if (gm_valid_ptr(gm_hostP0) && !IsBadReadPtr((void *)gm_hostP0, 0x480)) {
        int e0 = *(int *)((char *)gm_hostP0 + 0x47C);
        if (gm_valid_ptr(e0)) cand[nc++] = e0;
    }
    if (gm_valid_ptr(gm_hostP1) && !IsBadReadPtr((void *)gm_hostP1, 0x480)) {
        int e1 = *(int *)((char *)gm_hostP1 + 0x47C);
        if (gm_valid_ptr(e1)) cand[nc++] = e1;
    }
    nd = Gm_DrawerCount(ext, family);
    /* v39: cabinet grows — no 64 clamp */
    for (si = 1; si < nd; si++) {
        void *sl = Gm_DynSlotPtr(ext, family, si);
        int so, ci, vi, seen;
        if (!sl || IsBadReadPtr(sl, 64)) continue;
        so = ((int *)sl)[2];
        if (!so || !gm_valid_ptr(so)) continue;
        if (IsBadReadPtr((void *)so, 16)) continue;
        for (ci = 0; ci < nc; ci++)
            if (so == cand[ci]) { ent = so; famok = 1; break; }
        if (famok) break;
        /* Collect the live vtable set (mixed families need them all). */
        if (!IsBadReadPtr((void *)so, 4)) {
            int vt = *(int *)so;
            seen = 0;
            for (vi = 0; vi < nv; vi++) if (vts[vi] == vt) { seen = 1; break; }
            if (!seen && nv < 8) vts[nv++] = vt;
        }
    }
    /* idx-0 legacy singleton has no drawer — check it for identity too. */
    { int f0b2 = (family < 16) ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE;
      int f0i2 = (family < 16) ? family : (family - 16);
    if (!famok && family >= 0 && family < GM_DYN_MAXTYPES &&
        !IsBadReadPtr((void *)((char *)ext + f0b2 + f0i2 * 16), 16)) {
        DWORD *t0 = (DWORD *)((char *)ext + f0b2);
        int so0 = (int)t0[f0i2 * 4];
        if (so0 && gm_valid_ptr(so0) && !IsBadReadPtr((void *)so0, 16)) {
            int ci;
            for (ci = 0; ci < nc; ci++)
                if (so0 == cand[ci]) { ent = so0; famok = 1; break; }
            if (!famok && !IsBadReadPtr((void *)so0, 4)) {
                int vt = *(int *)so0, vi, seen = 0;
                for (vi = 0; vi < nv; vi++) if (vts[vi] == vt) { seen = 1; break; }
                if (!seen && nv < 8) vts[nv++] = vt;
            }
        }
    } }
    if (!famok) {
        /* No identity hit: accept a candidate whose vtable is live in this
         * family (covers objects the drawers don't slot but the pair names
         * through +0x47C). */
        int ci;
        for (ci = 0; ci < nc && !famok; ci++) {
            int px = cand[ci];
            int vi;
            if (!px || !gm_valid_ptr(px)) continue;
            if (IsBadReadPtr((void *)px, 4)) continue;
            for (vi = 0; vi < nv; vi++)
                if (*(int *)px == vts[vi]) { ent = px; famok = 1; break; }
        }
        if (!famok) return 0;
    }
    /* Deck-jump motion gate (not a search): first touch on a new deck still
     * names the old one (event runs ahead of the tap) and that stale drive
     * tilted decks the ball had left. If the ball jumped between touches,
     * skip this one touch (native covers it); resume when the tap catches
     * up. 500^2 = 250000. Host pairs are stored synchronously per collision,
     * so this staleness cannot occur on that path — exact callers with a live
     * host pass nogate=1 (rotator/gear precedent); nogate=0 stays for the
     * tap-era fallback. */
    if (nogate) return ent;
    {
        static int mgBoard = 0;
        static float mgPx = 0, mgPy = 0, mgPz = 0;
        static int mgHave = 0;
        if (board != mgBoard) { mgBoard = board; mgHave = 0; }
        if (mgHave) {
            float mdx = bx - mgPx, mdy = by - mgPy, mdz = bz - mgPz;
            float md2 = mdx * mdx + mdy * mdy + mdz * mdz;
            mgPx = bx; mgPy = by; mgPz = bz;
            if (md2 > 250000.0f) return 0;
        } else { mgPx = bx; mgPy = by; mgPz = bz; mgHave = 1; }
    }
    (void)maxR; (void)gate2;
    return ent;
}

/* Kind-filtered drawer scan (Wobbly 2026-12-11 fix): family-13 drawers mix
 * Wobbly (vtable 0x4D53F8) and Wavy (0x4D5458) objects, and the mixed
 * gm_nearest_obj fallback can hand a WAVY touch a WOBBLY object (log-proven:
 * WAVY obj=0xC640870 = WOBBLY2). WavyActivate on a Wobbly writes +0x1AA64,
 * 100KB past its heap block -> crash 0001:00039EFF. This scans drawers for
 * the nearest slot whose live obj carries the wanted vtable (slot S1 pos
 * for distance, same as the drawer pass). Returns 0 when no same-kind obj
 * is in radius: callers then skip instead of driving the wrong kind.
 * via=4. */
static int gm_kind_obj(int board, void *ext, int family,
    float bx, float by, float bz, float maxR, int wantVtbl)
{
    int nd, si, best = 0;
    float bestD;
    (void)board;
    if (!ext || !wantVtbl) return 0;
    if (family < 0 || family >= GM_DYN_MAXTYPES) return 0;
    bestD = maxR * maxR;
    nd = Gm_DrawerCount(ext, family);
    /* v39: cabinet grows — no 64 clamp */
    for (si = 1; si < nd; si++) {
        void *sl = Gm_DynSlotPtr(ext, family, si);
        int o;
        float dx, dy, dz, d2;
        if (!sl || IsBadReadPtr(sl, 64)) continue;
        o = ((int *)sl)[2];
        if (!o || !gm_valid_ptr(o)) continue;
        if (IsBadReadPtr((void *)o, 4)) continue;
        if (*(int *)o != wantVtbl) continue;
        dx = ((float *)sl)[3] - bx;
        dy = ((float *)sl)[4] - by;
        dz = ((float *)sl)[5] - bz;
        d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD) { bestD = d2; best = o; g_nearest_via = 4; }
    }
    /* idx-0 legacy singleton with matching vtable (Wobbly 2026-12-11). */
    { int f0b3 = (family < 16) ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE;
      int f0i3 = (family < 16) ? family : (family - 16);
    if (!IsBadReadPtr((void *)((char *)ext + f0b3 + f0i3 * 16), 16)) {
        DWORD *t0 = (DWORD *)((char *)ext + f0b3);
        int o0 = (int)t0[f0i3 * 4];
        if (o0 && gm_valid_ptr(o0) && !IsBadReadPtr((void *)o0, 4) &&
            *(int *)o0 == wantVtbl) {
            float dx = ((float *)t0)[f0i3 * 4 + 1] - bx;
            float dy = ((float *)t0)[f0i3 * 4 + 2] - by;
            float dz = ((float *)t0)[f0i3 * 4 + 3] - bz;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD) { bestD = d2; best = o0; g_nearest_via = 5; }
        }
    } }
    return best;
}

static int gm_obj_vtable(int o) {
    if (!o || !gm_valid_ptr(o)) return 0;
    if (IsBadReadPtr((void *)o, 4)) return 0;
    return *(int *)o;
}

/* S1 anchor position of a live drawer/idx-0 object (Wobbly hysteresis).
 * Searches family slots for obj; returns 1 with xyz when found. */
static int gm_anchor_of(void *ext, int family, int obj, float *px, float *py, float *pz)
{
    int nd, si;
    if (!ext || !obj || !px || !py || !pz) return 0;
    if (family < 0 || family >= GM_DYN_MAXTYPES) return 0;
    nd = Gm_DrawerCount(ext, family);
    /* v39: cabinet grows — no 64 clamp */
    for (si = 1; si < nd; si++) {
        void *sl = Gm_DynSlotPtr(ext, family, si);
        if (!sl || IsBadReadPtr(sl, 64)) continue;
        if (((int *)sl)[2] == obj) {
            *px = ((float *)sl)[3]; *py = ((float *)sl)[4]; *pz = ((float *)sl)[5];
            return 1;
        }
    }
    { int f0b5 = (family < 16) ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE;
      int f0i5 = (family < 16) ? family : (family - 16);
    if (!IsBadReadPtr((void *)((char *)ext + f0b5 + f0i5 * 16), 16)) {
        DWORD *t0 = (DWORD *)((char *)ext + f0b5);
        if ((int)t0[f0i5 * 4] == obj) {
            *px = ((float *)t0)[f0i5 * 4 + 1];
            *py = ((float *)t0)[f0i5 * 4 + 2];
            *pz = ((float *)t0)[f0i5 * 4 + 3];
            return 1;
        }
    } }
    return 0;
}

static void __attribute__((thiscall)) event_collide_impl(void* t, void* a, char* b) {
    (void)t;
    gm_throttle_board(gm_app_board());
    /* Touch-name sniffer (removable): first-seen names per board. */
    if (a && b && !IsBadReadPtr(b, 16)) {
        static int snfBoard = 0;
        static unsigned snfSeen[64];
        int board = gm_app_board();
        if (board) {
            unsigned h = 0;
            const char *s = (const char *)b;
            int i, known = 0;
            if (board != snfBoard) {
                char bb[64]; int nbb;
                snfBoard = board;
                for (i = 0; i < 64; i++) snfSeen[i] = 0;
                nbb = wsprintfA(bb, "[touch] BOARD board=0x%X\r\n", (unsigned)board);
                wlog(bb, nbb);
            }
            for (i = 0; i < 12 && s[i]; i++) h = h * 31 + (unsigned char)s[i];
            h &= 63;
            for (i = 0; i < 64; i++) if (snfSeen[i] == h) { known = 1; break; }
            if (!known) {
                char lb[64];
                int n2;
                snfSeen[h] = h;
                n2 = wsprintfA(lb, "[touch] first-seen %s\r\n", (const char *)b);
                wlog(lb, n2);
            }
        }
    }
    { gm_hostpair_poll(gm_app_board());
      /* Throttled: per-touch open/write/close here recreated the file
       * I/O lag DebugLog was disabled for (bit 128 free, board reset
       * via gm_throttle_board at event entry). */
      if ((gm_hostP0 || gm_hostP1) && gm_throttle(128) && a && b && !IsBadReadPtr(b, 16)) { char pd[160]; int pn; int d0 = 0, d1 = 0;
        if (gm_valid_ptr(gm_hostP0) && !IsBadReadPtr((void *)gm_hostP0, 0x480)) d0 = *(int *)((char *)gm_hostP0 + 0x47C);
        if (gm_valid_ptr(gm_hostP1) && !IsBadReadPtr((void *)gm_hostP1, 0x480)) d1 = *(int *)((char *)gm_hostP1 + 0x47C);
        pn = wsprintfA(pd, "[pair2] host b=%s p0=0x%X p1=0x%X d0=0x%X d1=0x%X\r\n", (const char *)b, (unsigned)gm_hostP0, (unsigned)gm_hostP1, (unsigned)d0, (unsigned)d1); wlog(pd, pn); } }
    if (!g_bus) return;
    if (!a || !b) return;
    /* Name hardening (Tower 0xA8EA/0xAA4A crash, ORIG parity): require
     * the full 64-byte probe + NUL termination before any unbounded
     * compare. E:CATAPULTBOTTOM needs 17B and gm_atol(name+8) reads
     * to NUL. Anything less runs native collision only. */
    { int nn = 0;
      if (IsBadReadPtr(b, 64)) nn = -1;
      else { while (nn < 63 && b[nn]) nn++; if (nn >= 63) nn = -1; }
      if (nn < 0) return; }
    /* E:CATAPULTBOTTOM rewire (frame: the native slot-29 arming doesn't fire
     * on replica boards, so the loader's touch report drives Launch here —
     * same block as gm_06, fed by the report instead of the inline path). */
    if (my_stricmp((const char *)b, "E:CATAPULTBOTTOM") == 0) {
        int board = gm_app_board();
        if (board) {
            void *ext = GetBoardExt((void *)board);
            if (ext && (*(unsigned char *)((char *)ext + COLL_FLAG_CATAPULTBOTTOM))) {
                int count = *(int *)((char *)ext + UNI_CATAPULT_COUNT);
                int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_CATAPULT_DATA) : NULL;
                if (data && !IsBadReadPtr(data, count * 4)) {
                    /* Live balls (loader ball may be a shadow — resolve). */
                    int bcnt = 0, *bitems = NULL;
                    if (!IsBadReadPtr((void *)(board + 0x29D4), 0x410)) {
                        bcnt = *(int *)(board + 0x29D4 + 4);
                        if (bcnt >= 1 && bcnt < 64)
                            bitems = *(int **)(board + 0x29D4 + 0x40C);
                    }
                    if (bitems && !IsBadReadPtr(bitems, bcnt * 4)) {
                        int ci, fired = 0;
                        for (ci = 0; ci < count; ci++) {
                            int item = data[ci];
                            float cx, cy, cz;
                            int bi, best = 0;
                            float bestD2 = 3600.0f;
                            if (!item || IsBadReadPtr((void *)item, 0x1108)) continue;
                            if (IsBadReadPtr((void *)(item + 0x10D8), 12)) continue;
                            cx = *(float *)(item + 0x10D8);
                            cy = *(float *)(item + 0x10DC);
                            cz = *(float *)(item + 0x10E0);
                            for (bi = 0; bi < bcnt; bi++) {
                                int bl = bitems[bi];
                                if (!gm_valid_ptr(bl) || IsBadReadPtr((void *)bl, 0x810)) continue;
                                {
                                    float dx = *(float *)(bl + 0x164) - cx;
                                    float dy = *(float *)(bl + 0x168) - cy;
                                    float dz = *(float *)(bl + 0x16C) - cz;
                                    float d2 = dx * dx + dz * dz;
                                    if (dy > -80.0f && dy < 20.0f && d2 < bestD2) {
                                        bestD2 = d2; best = bl;
                                    }
                                }
                            }
                            if (!best && count == 1) {
                                /* Single catapult: whoever is live is the rider. */
                                int bl = bitems[0];
                                if (gm_valid_ptr(bl) && !IsBadReadPtr((void *)bl, 0x810)) best = bl;
                            }
                            /* First fire wins (ORIG fired only the
                             * scene-matched catapult). */
                            if (best && !fired && *(int *)(best + 0x808) < 1) {
                                *(int *)(best + 0x808) = 1000;
                                *(int **)(item + 0x10EC) = best;
                                if (g_CatapultLaunch) g_CatapultLaunch((void *)item);
                                fired = 1;
                                {
                                    int pw = CatapultGetPower((void *)item);
                                    if (pw > 0) *(int *)(item + 0x10F4) = 50 * pw / 100;
                                }
                                {
                                    int app = 0;
                                    if (!IsBadReadPtr((void *)0x005341E0, 4)) {
                                        app = *(int *)0x005341E0;
                                        if (!gm_valid_ptr(app)) app = 0;
                                    }
                                    if (g_SoundPlayChannel && app) {
                                        int ch = 0;
                                        if (!IsBadReadPtr((void *)(app + 0x464), 4))
                                            ch = *(int *)(app + 0x464);
                                        if (ch) g_SoundPlayChannel(ch, 1.0f);
                                    }
                                }
                                {
                                    char lb[64];
                                    int n2 = wsprintfA(lb, "[cat] ARMED by report\r\n");
                                    wlog(lb, n2);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    /* ── Tower touch set (same blocks as gm_06, fed by reports) ── */
    if (my_stricmp((const char *)b, "E:OPENSESAME") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_OPENSESAME))) {
            if (g_TrapdoorOpen) {
                int count = *(int *)((char *)ext + UNI_DRAWBRIDGE_COUNT);
                int item = 0;
                if (count >= 1) {
                    int *data = *(int **)((char *)ext + UNI_DRAWBRIDGE_DATA);
                    if (data && !IsBadReadPtr(data, 4)) item = data[0];
                }
                if (g_TrapdoorOpen) g_TrapdoorOpen(item);
                { char lb[64]; int n2 = wsprintfA(lb, "[tower] OPENSESAME\r\n"); wlog(lb, n2); }
            }
        }
    }
    if (my_stricmp((const char *)b, "N:TRAPDOOR") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_TRAPDOOR))) {
            int count = *(int *)((char *)ext + UNI_TRAPDOOR_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_TRAPDOOR_DATA) : NULL;
            int fired = 0;
            /* Exact first: the tap names the entity owning the touched
             * mesh (gateless — single-shot trigger, no deck to jump). */
            {
                int exo = gm_exact_obj(board, ext, 8, 0, 0, 0, 0, 1);
                if (exo) {
                    if (g_TrapdoorActivate) g_TrapdoorActivate(exo);
                    { char lbx[80]; int nx = wsprintfA(lbx, "[tower] TRAPDOOR exact obj=0x%X\r\n", (unsigned)exo); wlog(lbx, nx); }
                    fired = 1;
                }
            }
            /* Nearest live item to the touching ball (fallback). */
            if (!fired && data && !IsBadReadPtr(data, count * 4)) {
                int ti;
                for (ti = 0; ti < count; ti++) {
                    int item = data[ti];
                    if (!gm_valid_ptr(item) || IsBadReadPtr((void *)item, 0x1100)) continue;
                    if (gm_obj_near_ball(board, item, 150.0f)) {
                        if (g_TrapdoorActivate) g_TrapdoorActivate(item);
                        { char lb[64]; int n2 = wsprintfA(lb, "[tower] TRAPDOOR #%d\r\n", ti); wlog(lb, n2); }
                        fired = 1;
                        break;
                    }
                }
            }
            if (!fired && gm_throttle(32)) {
                char lb0[192]; int n0;
                int bxp = 0, byp = 0, bzp = 0;
                float ix1 = 0, iy1 = 0, iz1 = 0, ix2 = 0, iy2 = 0, iz2 = 0;
                if (a && gm_valid_ptr((int)a) && !IsBadReadPtr((void *)((int)a + 0x164), 12)) {
                    bxp = (int)*(float *)((int)a + 0x164);
                    byp = (int)*(float *)((int)a + 0x168);
                    bzp = (int)*(float *)((int)a + 0x16C);
                }
                if (count >= 1 && data && !IsBadReadPtr(data, 4)) {
                    int it0 = data[0];
                    if (gm_valid_ptr(it0) && !IsBadReadPtr((void *)it0, 0x1110)) {
                        if (!IsBadReadPtr((void *)(it0 + 0x10D4), 12)) {
                            ix1 = *(float *)(it0 + 0x10D4);
                            iy1 = *(float *)(it0 + 0x10D8);
                            iz1 = *(float *)(it0 + 0x10DC);
                        }
                        if (!IsBadReadPtr((void *)(it0 + 0x10E0), 12)) {
                            ix2 = *(float *)(it0 + 0x10E0);
                            iy2 = *(float *)(it0 + 0x10E4);
                            iz2 = *(float *)(it0 + 0x10E8);
                        }
                    }
                }
                n0 = wsprintfA(lb0, "[tower] TRAPDOOR miss ball=%d,%d,%d t1=%d,%d,%d t2=%d,%d,%d\r\n",
                    bxp, byp, bzp,
                    (int)ix1, (int)iy1, (int)iz1,
                    (int)ix2, (int)iy2, (int)iz2);
                wlog(lb0, n0);
            }
        }
    }
    if (my_stricmp((const char *)b, "E:BITE") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_BITE))) {
            if (BoardHasOffset((void *)board, 0x43A8, 4)) *(int *)((char *)board + 0x43A8) = 0;
            if (BoardHasOffset((void *)board, 0x43A0, 4)) *(float *)((char *)board + 0x43A0) = 25.0f;
            { char lb[64]; int n2 = wsprintfA(lb, "[tower] BITE\r\n"); wlog(lb, n2); }
        }
    }
    if (my_stricmp((const char *)b, "E:MACETRIGGER") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_MACETRIGGER))) {
            int count = *(int *)((char *)ext + UNI_MACE_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
            if (data && !IsBadReadPtr(data, count * 4)) {
                int mi;
                for (mi = 0; mi < count; mi++) {
                    int mitem = data[mi];
                    if (mitem && !IsBadReadPtr((void *)mitem, 0x10F4))
                        *(unsigned char *)(mitem + 0x10F0) = 1;
                }
                { char lb[64]; int n2 = wsprintfA(lb, "[tower] MACES armed\r\n"); wlog(lb, n2); }
            }
        }
    }
    if (my_stricmp((const char *)b, "N:MACE") == 0) {
        int board = 0; void *ext = NULL;
        if (gm_touch_ctx(&board, &ext) &&
            (*(unsigned char *)((char *)ext + COLL_FLAG_MACE))) {
            int count = *(int *)((char *)ext + UNI_MACE_COUNT);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
            int maceDone = 0;
            /* Exact first: the tap names the mace (gateless trigger).
             * Ball-search around it is unchanged. */
            {
                int exo = gm_exact_obj(board, ext, 5, 0, 0, 0, 0, 1);
                if (exo && gm_valid_ptr(exo) && !IsBadReadPtr((void *)exo, 0x10F8) &&
                    *(int *)(exo + 0x10E8) != 0x42A00000 && *(int *)(exo + 0x10F4) == 0) {
                    int eball = gm_obj_near_ball(board, exo, 150.0f);
                    if (eball) {
                        unsigned *evtbl = *(unsigned **)eball;
                        if (evtbl && !IsBadReadPtr(evtbl, 0x40)) {
                            void (__attribute__((thiscall)) *efn)(int *) =
                                (void (__attribute__((thiscall)) *)(int *))evtbl[8];
                            if (efn && (int)efn >= 0x401000 && (int)efn < 0x4D0000) {
                                efn((int *)eball);
                                { char lbx[80]; int nx = wsprintfA(lbx, "[tower] MACE exact obj=0x%X\r\n", (unsigned)exo); wlog(lbx, nx); maceDone = 1; }
                            }
                        }
                    }
                }
            }
            if (!maceDone && data && !IsBadReadPtr(data, count * 4)) {
                int mi;
                for (mi = 0; mi < count; mi++) {
                    int item = data[mi];
                    int ball;
                    if (!gm_valid_ptr(item) || IsBadReadPtr((void *)item, 0x10F8)) continue;
                    if (*(int *)(item + 0x10E8) == 0x42A00000) continue;
                    if (*(int *)(item + 0x10F4) != 0) continue;
                    ball = gm_obj_near_ball(board, item, 150.0f);
                    if (ball) {
                        unsigned *vtbl = *(unsigned **)ball;
                        if (vtbl && !IsBadReadPtr(vtbl, 0x40)) {
                            void (__attribute__((thiscall)) *fn)(int *) =
                                (void (__attribute__((thiscall)) *)(int *))vtbl[8];
                            if (fn && (int)fn >= 0x401000 && (int)fn < 0x4D0000) {
                                fn((int *)ball);
                                { char lb[64]; int n2 = wsprintfA(lb, "[tower] MACE break\r\n"); wlog(lb, n2); }
                            }
                        }
                        break;
                    }
                }
            }
        }
    }
    /* ── Rewired touch set, batch 2 (same blocks as gm_06, fed by reports).
     * Names the native dispatcher owns (DCE-16) are deliberately absent. */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *name = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                /* N:BUMPER: bounce velocity + lit + sound (native-silent here). */
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_BUMPER)) && my_strnicmp(name, "N:BUMPER", 8) == 0) {
                    long bumperNum = gm_atol(name + 8);
                    if (bumperNum >= 1 && bumperNum <= BUMPER_LIT_MAX) {
                        float velScale = *(float *)((char *)ext + UNI_BUMPER_VELSCALE);
                        float maxSpeed = *(float *)((char *)ext + UNI_BUMPER_MAXSPEED);
                        int phys = *(int *)(lb + 0x69 * 4);
                        gm_snd3d(app, 0x448, lb);
                        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                            float vx = *(float *)(phys + 0xCA4) * velScale;
                            float vz = *(float *)(phys + 0xCAC) * velScale;
                            float vy = 0.0f, speedSq = vx * vx + vz * vz, s;
                            if (speedSq < 25.0f && speedSq > 0.0001f) { s = 5.0f / gm_sqrtf(speedSq); vx *= s; vz *= s; }
                            speedSq = vx * vx + vz * vz;
                            if (speedSq > maxSpeed * maxSpeed) { s = maxSpeed / gm_sqrtf(speedSq); vx *= s; vz *= s; }
                            *(float *)(phys + 0xCA4) = vx;
                            *(float *)(phys + 0xCA8) = vy;
                            *(float *)(phys + 0xCAC) = vz;
                        }
                        if (bumperNum <= BUMPER_NATIVE_COUNT && BoardHasOffset((void *)board, 0x6448 + bumperNum * 4, 4))
                            *(float *)((char *)board + 0x6448 + bumperNum * 4) = 1.0f;
                        *(unsigned *)((char *)ext + (bumperNum - 1) * 4 + UNI_BUMPER_LIT) = 0x3F800000;
                        { static int btN = 0;
                          if (btN < 20) { btN++; char bt[128];
                            wsprintfA(bt, "BUMPERTOUCH num=%d count=%d name=%s", (int)bumperNum, *(int *)((char *)ext + UNI_BUMPER_COUNT), name);
                            Gm_LogSkip(bt); } }
                    }
                }
                /* Up: inertia helpers. */
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_HELPINERTIA)) && my_stricmp(name, "E:HELPINERTIA") == 0) {
                    if (*(char *)((char *)lb + 0x768)) *(int *)((char *)lb + 0xA9 * 4) = 0x40200000;
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_UNHELPINERTIA)) && my_stricmp(name, "E:UNHELPINERTIA") == 0) {
                    if (*(char *)((char *)lb + 0x768)) *(int *)((char *)lb + 0xA9 * 4) = 0x40A00000;
                }
                /* Up: vacuum pop-out. */
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_VACPOPOUT)) && my_stricmp(name, "E:VACPOPOUT") == 0) {
                    *(int *)((char *)lb + 0xA1 * 4) = 0x41D00000;
                    gm_snd3d(app, 0x468, lb);
                }
                /* Neon: zoop (reload path: a reused board keeps the stale
                 * ball+0x7F0=100 arm, so re-touching ZOOP would be a no-op
                 * and the ball would never zoom. LIGHTSOFF path is
                 * unaffected — same reload rule applies there. */
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ZOOP)) && my_strnicmp(name, "E:ZOOP", 6) == 0) {
                    gm_neon_log("[neon] ZOOP enter");
                    if (Neon_IsActive((void *)board)) {
                        gm_snd3d(app, 0x524, lb);
                        *(int *)((char *)lb + 0x7F0) = 100;
                        gm_neon_log("[neon] ZOOP armed");
                    } else {
                        { char zb[96]; int zn = wsprintfA(zb, "[neon] ZOOP not-active defer act=0 lb7F0=%d\r\n", *(int *)((char *)lb + 0x7F0)); wlog(zb, zn); }
                    }
                }
            }
        }
    }
    /* --- batch 3: Neon + Expert/Master (same blocks as gm_06) --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                if (my_strnicmp(nm, "E:LIGHTSOFF", 10) == 0 || my_strnicmp(nm, "E:LIGHTSON", 10) == 0) {
                    { char pdb[224]; int pdn = wsprintfA(pdb, "[neonprobe] %s act=%d off=%d on=%d board=0x%X ext=%p lb=0x%X ANTI=%d extLight1=0x%X extLight2=0x%X b436C=0x%X b4370=0x%X dark=0x%X b438C=0x%X\r\n",
                        (my_strnicmp(nm, "E:LIGHTSOFF", 10) == 0) ? "LIGHTSOFF" : "LIGHTSON",
                        Neon_IsActive((void *)board) ? 1 : 0,
                        *(unsigned char *)((char *)ext + COLL_FLAG_LIGHTSOFF) ? 1 : 0,
                        *(unsigned char *)((char *)ext + COLL_FLAG_LIGHTSON) ? 1 : 0,
                        (unsigned)board, ext, (unsigned)lb,
                        *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT),
                        *(unsigned *)((char *)ext + UNI_NEON_LIGHT_P1),
                        *(unsigned *)((char *)ext + UNI_NEON_LIGHT_P2),
                        BoardHasOffset((void *)board, 0x436C, 4) ? *(unsigned *)((char *)board + 0x436C) : 0,
                        BoardHasOffset((void *)board, 0x4370, 4) ? *(unsigned *)((char *)board + 0x4370) : 0,
                        *(unsigned *)((char *)ext + UNI_NEON_DARK_COUNT),
                        BoardHasOffset((void *)board, 0x438C, 4) ? *(unsigned *)((char *)board + 0x438C) : 0);
                      wlog(pdb, pdn); }
                }
                if (Neon_IsActive((void *)board) && (*(unsigned char *)((char *)ext + COLL_FLAG_LIGHTSOFF)) && my_strnicmp(nm, "E:LIGHTSOFF", 10) == 0) {
                    if (*(int *)((char *)lb + 0x7B4) == 0) {
                        unsigned renderObj;
                        int neon_pidx = *(int *)(lb + 0x18);
                        char db2[192]; int dn2;
                        if (neon_pidx < 0) neon_pidx = 0;
                        if (neon_pidx > 1) neon_pidx = 1;
                        dn2 = wsprintfA(db2, "[neon] LIGHTSOFF enter pidx=%d ball7B4=%d ANTI=%d DFLOOR4=ext0x%X board438C=%d\r\n", neon_pidx, *(int *)((char *)lb + 0x7B4), *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT), (unsigned)*(int *)((char *)ext + UNI_NEON_DARK_COUNT), BoardHasOffset((void *)board, 0x438C, 4) ? *(int *)((char *)board + 0x438C) : 0);
                        wlog(db2, dn2);
                        gm_snd3d(app, 0x528, lb);
                        gm_neon_log("[neon] LIGHTSOFF snd done");
                        renderObj = gm_neon_light(board, ext, neon_pidx, "LIGHTSOFF");
                        if (renderObj) {
                            unsigned *vtbl = *(unsigned **)renderObj;
                            void (__attribute__((thiscall)) *fn)(unsigned, int) =
                                (void (__attribute__((thiscall)) *)(unsigned, int))vtbl[4];
                            fn(renderObj, 0);
                            gm_neon_log("[neon] LIGHTSOFF toggle done");
                            if (g_SceneRegisterObject && app) {
                                void *gfx = NULL;
                                if (!IsBadReadPtr((void *)(app + 0x174), 4)) gfx = *(void **)(app + 0x174);
                                dn2 = wsprintfA(db2, "[neon] LIGHTSOFF gfx=%d regFn=%d\r\n", gfx ? 1 : 0, g_SceneRegisterObject ? 1 : 0); wlog(db2, dn2);
                                if (gfx) g_SceneRegisterObject(gfx, neon_pidx, (int *)renderObj);
                            }
                            gm_neon_log("[neon] LIGHTSOFF register done");
                        }
                        if (*(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) == 0 && g_AthenaListAppend && *(int *)((char *)ext + UNI_NEON_DARK_COUNT)) {
                            dn2 = wsprintfA(db2, "[neon] LIGHTSOFF append DFLOOR4=0x%X list2578\r\n", (unsigned)*(int *)((char *)ext + UNI_NEON_DARK_COUNT)); wlog(db2, dn2);
                            g_AthenaListAppend((void *)((char *)board + UNI_OBJ_LIST), *(int *)((char *)ext + UNI_NEON_DARK_COUNT));
                        }
                        *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) += 1;
                        *(int *)((char *)lb + 0x7B4) = 100;
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[neon] LIGHTSOFF\r\n"); wlog(lb2, n2); }
                    }
                }
                if (Neon_IsActive((void *)board) && (*(unsigned char *)((char *)ext + COLL_FLAG_LIGHTSON)) && my_strnicmp(nm, "E:LIGHTSON", 10) == 0) {
                    if (*(int *)((char *)lb + 0x7B8) == 0) {
                        unsigned renderObj;
                        int neon_pidx = *(int *)(lb + 0x18);
                        int n;
                        char db2[192]; int dn2;
                        if (neon_pidx < 0) neon_pidx = 0;
                        if (neon_pidx > 1) neon_pidx = 1;
                        dn2 = wsprintfA(db2, "[neon] LIGHTSON enter pidx=%d ANTI=%d DFLOOR4=ext0x%X board438C=%d\r\n", neon_pidx, *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT), (unsigned)*(int *)((char *)ext + UNI_NEON_DARK_COUNT), BoardHasOffset((void *)board, 0x438C, 4) ? *(int *)((char *)board + 0x438C) : 0);
                        wlog(db2, dn2);
                        gm_snd3d(app, 0x528, lb);
                        gm_neon_log("[neon] LIGHTSON snd done");
                        renderObj = gm_neon_light(board, ext, neon_pidx, "LIGHTSON");
                        if (renderObj) {
                            unsigned *vtbl = *(unsigned **)renderObj;
                            void (__attribute__((thiscall)) *fn)(unsigned, int) =
                                (void (__attribute__((thiscall)) *)(unsigned, int))vtbl[4];
                            fn(renderObj, 1);
                            gm_neon_log("[neon] LIGHTSON toggle done");
                            if (g_SceneRegisterObject && app) {
                                void *gfx = NULL;
                                if (!IsBadReadPtr((void *)(app + 0x174), 4)) gfx = *(void **)(app + 0x174);
                                dn2 = wsprintfA(db2, "[neon] LIGHTSON gfx=%d regFn=%d\r\n", gfx ? 1 : 0, g_SceneRegisterObject ? 1 : 0); wlog(db2, dn2);
                                if (gfx) g_SceneRegisterObject(gfx, neon_pidx, (int *)renderObj);
                            }
                            gm_neon_log("[neon] LIGHTSON register done");
                        }
                        *(int *)((char *)lb + 0x7B8) = 100;
                        n = *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) - 1;
                        *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) = n;
                        dn2 = wsprintfA(db2, "[neon] LIGHTSON ANTI %d->%d removeFn=%d list2578 DFLOOR4=0x%X\r\n", n + 1, n, g_AthenaListRemoveByValue ? 1 : 0, (unsigned)*(int *)((char *)ext + UNI_NEON_DARK_COUNT)); wlog(db2, dn2);
                        if (n < 1 && g_AthenaListRemoveByValue) {
                            *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) = 0;
                            g_AthenaListRemoveByValue((void *)((char *)board + UNI_OBJ_LIST), *(int *)((char *)ext + UNI_NEON_DARK_COUNT));
                            gm_neon_log("[neon] LIGHTSON remove done");
                            {
                                unsigned trapObj = (unsigned)*(int *)((char *)ext + UNI_NEON_DARK_COUNT);
                                dn2 = wsprintfA(db2, "[neon] LIGHTSON DFLOOR writes trap=0x%X\r\n", trapObj); wlog(db2, dn2);
                                /* Native writes unguarded via board+0x438C; ours
                                 * via ext copy — only when the object is readable. */
                                if (trapObj && !IsBadReadPtr((void *)trapObj, 0x10E4)) { *(unsigned *)(trapObj + 0x10DC) = 2; *(unsigned *)(trapObj + 0x10E0) = 0; }
                            }
                        }
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[neon] LIGHTSON\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_CALLHAMMER)) && my_stricmp(nm, "E:CALLHAMMER") == 0) {
                    if (diff != 0 && g_CreateBonkPopup && BoardHasOffset((void *)board, 0x540C, 4)) {
                        int bonkObj = *(int *)((char *)board + 0x540C);
                        if (bonkObj) { g_CreateBonkPopup((void *)bonkObj); { char lb2[64]; int n2 = wsprintfA(lb2, "[tower] CALLHAMMER\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_HAMMERCHASE)) && my_stricmp(nm, "E:HAMMERCHASE") == 0) {
                    if (diff != 0 && g_HammerChaseStart && BoardHasOffset((void *)board, 0x540C, 4)) {
                        int bonkObj2 = *(int *)((char *)board + 0x540C);
                        if (bonkObj2) { g_HammerChaseStart((void *)bonkObj2); { char lb2[64]; int n2 = wsprintfA(lb2, "[tower] HAMMERCHASE\r\n"); wlog(lb2, n2); } }
                    }
                }
                if (my_stricmp(nm, "BONKPOPUP") == 0 || my_stricmp(nm, "E:BONKPOPUP") == 0) {
                    if (diff != 0 && g_BreakBridgeBreak) {
                        int h1 = *(int *)((char *)ext + UNI_BBRIDGE1_OBJ);
                        int h2 = *(int *)((char *)ext + UNI_BBRIDGE2_OBJ);
                        if (h1 && !IsBadReadPtr((void *)h1, 0x1100) &&
                            (*(DWORD *)h1 == g_moduleBase + 0xD5890 || *(DWORD *)h1 == g_moduleBase + 0xD58F0)) g_BreakBridgeBreak((void *)h1, 0);
                        if (h2 && !IsBadReadPtr((void *)h2, 0x1100) &&
                            (*(DWORD *)h2 == g_moduleBase + 0xD5890 || *(DWORD *)h2 == g_moduleBase + 0xD58F0)) g_BreakBridgeBreak((void *)h2, 1);
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[tower] BONKPOPUP\r\n"); wlog(lb2, n2); }
                    }
                }
            }
        }
    }
    /* --- batch 3 end --- */
    /* --- batch 4: Odd + Toob branch/saw (same blocks as gm_06) --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_GRAVITY)) && my_strnicmp(nm, "E:GRAVITY", 9) == 0) {
                    const char *tp = nm;
                    int gtype = -1, scanned = 0;
                    while (scanned < 64 && *tp) {
                        if (tp[0]=='<' && tp[1]=='T' && tp[2]=='Y' && tp[3]=='P' && tp[4]=='E' && tp[5]=='>') {
                            char c0 = tp[6], c1 = tp[7];
                            if (c0=='N') gtype = 0;
                            else if (c0=='X' && c1=='<') gtype = 1;
                            else if (c0=='Z' && c1=='<') gtype = 2;
                            break;
                        }
                        tp++; scanned++;
                    }
                    if (gtype == 0 && g_NormalGravityReset) { g_NormalGravityReset(lb); { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] GRAVITY normal\r\n"); wlog(lb2, n2); } }
                    else if (gtype == 1 && g_BallSetTiltedGravity) { g_BallSetTiltedGravity(lb); { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] GRAVITY X\r\n"); wlog(lb2, n2); } }
                    else if (gtype == 2 && g_BallSetFlatGravity) { g_BallSetFlatGravity(lb); { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] GRAVITY Z\r\n"); wlog(lb2, n2); } }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_JUMPFIRST)) && my_stricmp(nm, "N:JUMPFIRST") == 0) {
                    float pos[3] = {0,0,0};
                    void *ht = NULL;
                    int phys;
                    if (g_AthenaHashTableLookup && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                        ht = *(void **)((char *)board + BOARD_MESHWORLD);
                        if (ht) g_AthenaHashTableLookup(ht, pos, "JUMPPIPE1", NULL);
                    }
                    *(unsigned char *)((char *)lb + 0xC3C) = 1;
                    *(float *)((char *)lb + 0xC40) = pos[0];
                    *(float *)((char *)lb + 0xC44) = pos[1];
                    *(float *)((char *)lb + 0xC48) = pos[2];
                    phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                        *(float *)(phys + 0xCA4) = 0.0f;
                        *(unsigned *)(phys + 0xCA8) = 0x41800000;
                        *(unsigned *)(phys + 0xCAC) = 0;
                    }
                    { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] JUMPFIRST\r\n"); wlog(lb2, n2); }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_JUMPSECOND)) && my_stricmp(nm, "N:JUMPSECOND") == 0) {
                    float pos[3] = {0,0,0};
                    void *ht = NULL;
                    int phys;
                    if (g_AthenaHashTableLookup && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                        ht = *(void **)((char *)board + BOARD_MESHWORLD);
                        if (ht) g_AthenaHashTableLookup(ht, pos, "JUMPPIPE2", NULL);
                    }
                    *(unsigned char *)((char *)lb + 0xC3C) = 1;
                    *(float *)((char *)lb + 0xC40) = pos[0];
                    *(float *)((char *)lb + 0xC44) = pos[1];
                    *(float *)((char *)lb + 0xC48) = pos[2];
                    phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                        *(float *)(phys + 0xCA4) = 0.0f;
                        *(unsigned *)(phys + 0xCA8) = 0x41800000;
                        *(unsigned *)(phys + 0xCAC) = 0;
                    }
                    { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] JUMPSECOND\r\n"); wlog(lb2, n2); }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SHRINK)) && my_stricmp(nm, "E:SHRINK") == 0) {
                    float pos[3] = {0,0,0};
                    void *ht = NULL;
                    int phys;
                    if (g_BallShrink) g_BallShrink((void *)lb);
                    if (g_AthenaHashTableLookup && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                        ht = *(void **)((char *)board + BOARD_MESHWORLD);
                        if (ht) g_AthenaHashTableLookup(ht, pos, "SHRINKCENTER", NULL);
                    }
                    *(unsigned char *)((char *)lb + 0xC3C) = 1;
                    *(float *)((char *)lb + 0xC40) = pos[0];
                    *(float *)((char *)lb + 0xC44) = pos[1];
                    *(float *)((char *)lb + 0xC48) = pos[2];
                    phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                        *(float *)(phys + 0xCA4) = 0.0f;
                        *(unsigned *)(phys + 0xCA8) = 0xBF800000;
                        *(unsigned *)(phys + 0xCAC) = 0;
                    }
                    { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] SHRINK\r\n"); wlog(lb2, n2); }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_GROWSOUND)) && my_stricmp(nm, "E:GROWSOUND") == 0) {
                    if (*(int *)((char *)lb + 0x7F8) == 0) {
                        if (g_SoundPlayChannel && app) {
                            int ch = 0;
                            if (!IsBadReadPtr((void *)(app + 0x4D8), 4)) ch = *(int *)(app + 0x4D8);
                            if (ch) g_SoundPlayChannel(ch, 1.0f);
                        }
                    }
                    *(int *)((char *)lb + 0x7F8) = 100;
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_GROW)) && my_stricmp(nm, "E:GROW") == 0) {
                    if (g_BallGrow) { g_BallGrow((void *)lb); { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] GROW\r\n"); wlog(lb2, n2); } }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_DROPLIFT)) && my_stricmp(nm, "E:DROPLIFT") == 0) {
                    int droper = *(int *)((char *)ext + UNI_BONK_STORE);
                    if (droper && !IsBadReadPtr((void *)droper, 4) && g_DropLiftActivate) {
                        if (g_DropLiftActivate) g_DropLiftActivate((void *)droper);
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] DROPLIFT\r\n"); wlog(lb2, n2); }
                    }
                }
                {
                    int isPipeRandom = (*(unsigned char *)((char *)ext + COLL_FLAG_PIPERANDOM)) && my_stricmp(nm, "E:PIPERANDOM") == 0;
                    int isPipeGrow = (*(unsigned char *)((char *)ext + COLL_FLAG_PIPEGROW)) && my_stricmp(nm, "E:PIPEGROW") == 0;
                    int isPipeChrome = (*(unsigned char *)((char *)ext + COLL_FLAG_PIPECHROME)) && my_stricmp(nm, "E:PIPECHROME") == 0;
                    int isPipeBranch = (*(unsigned char *)((char *)ext + COLL_FLAG_PIPEBRANCH)) && my_stricmp(nm, "E:PIPEBRANCH") == 0;
                    if (isPipeRandom || isPipeGrow || isPipeChrome || isPipeBranch) {
                        if (isPipeRandom || isPipeGrow) {
                            if (g_BallGrow) g_BallGrow((void *)lb);
                            if (diff != 0) *(unsigned char *)((char *)ext + UNI_SAW1_OBJ) = 1;
                            gm_snd3d(app, 0x468, lb);
                        }
                        if (isPipeRandom || isPipeChrome) {
                            if (diff != 0 && (GetBoardFeat((void *)board) & FEAT_BADBALL)) {
                                *(char *)((char *)ext + BRD_BB_FLAG) = 1;
                                { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] ODDARM diff=%d\r\n", diff); wlog(lb2, n2); }
                                /* Native OddBoard_CollisionHandler arms board+0x4370;
                                 * native slot1 (0x41EE80) reads it. Mirror byte-exact. */
                                if (BoardHasOffset((void *)board, 0x4370, 1)) *(unsigned char *)((char *)board + 0x4370) = 1;
                            }
                        }
                        if (isPipeRandom || isPipeBranch) {
                            if (g_CPUIDRNG && g_AthenaHashTableLookup) {
                                char listBuf[0x410];
                                void *ht = NULL;
                                int rng;
                                float pos[3] = {0,0,0};
                                if (g_AthenaListInit) g_AthenaListInit(listBuf, 0);
                                if (!IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4))
                                    ht = *(void **)((char *)board + BOARD_MESHWORLD);
                                rng = RNG_call((void *)0x4F7360, 0, 2, 0);
                                if (rng == 0) {
                                    if (ht) g_AthenaHashTableLookup(ht, pos, "PIPERANDOM1", NULL);
                                    *(unsigned char *)((char *)lb + 4) = 1;
                                } else {
                                    if (ht) g_AthenaHashTableLookup(ht, pos, "PIPERANDOM2", NULL);
                                    *(unsigned char *)((char *)lb + 5) = 1;
                                }
                                *(unsigned char *)((char *)lb + 0xC3C) = 1;
                                *(float *)((char *)lb + 0xC40) = pos[0];
                                *(float *)((char *)lb + 0xC44) = pos[1];
                                *(float *)((char *)lb + 0xC48) = pos[2];
                                {
                                    int phys = *(int *)(lb + 0x69 * 4);
                                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                                        *(unsigned *)(phys + 0xCA4) = 0;
                                        *(unsigned *)(phys + 0xCA8) = 0;
                                        *(unsigned *)(phys + 0xCAC) = 0;
                                    }
                                }
                                if (g_Vec3ListFree) ((void (__attribute__((thiscall)) *)(void *))g_Vec3ListFree)((void *)listBuf);
                            }
                        }
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[odd] PIPE\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LIMITX)) && my_stricmp(nm, "E:LIMITX") == 0) {
                    if (*(int *)((char *)lb + 0x748) == 1) {
                        *(unsigned char *)((char *)lb + 0x768) = 0;
                        *(unsigned char *)((char *)lb + 0x2E9) = 1;
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LIMITZ)) && my_stricmp(nm, "E:LIMITZ") == 0) {
                    if (*(int *)((char *)lb + 0x748) == 2) {
                        *(unsigned char *)((char *)lb + 0x768) = 0;
                        *(unsigned char *)((char *)lb + 0x2E9) = 1;
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LIMITPIPE1)) && my_stricmp(nm, "E:LIMITPIPE1") == 0) {
                    if (*(char *)((char *)lb + 4) != 0) {
                        *(unsigned char *)((char *)lb + 0x768) = 0;
                        *(unsigned char *)((char *)lb + 0x2E9) = 1;
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LIMITPIPE2)) && my_stricmp(nm, "E:LIMITPIPE2") == 0) {
                    if (*(char *)((char *)lb + 5) != 0) {
                        *(unsigned char *)((char *)lb + 0x768) = 0;
                        *(unsigned char *)((char *)lb + 0x2E9) = 1;
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SWALLOW)) && my_stricmp(nm, "E:SWALLOW") == 0) {
                    *(unsigned char *)((char *)lb + 0x2E8) = 1;
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_BRANCH)) && (my_stricmp(nm, "E:BRANCH(A)") == 0 || my_stricmp(nm, "E:BRANCH(B)") == 0)) {
                    if (*(unsigned char *)((char *)lb + 0xC3C) == 0) {
                        const char *branchName = nm + 2;
                        int isBranchB = (my_stricmp(nm + 8, "(B)") == 0);
                        FireBranchTeleport((void *)board, (int *)lb, branchName, isBranchB);
                        if (*(unsigned char *)((char *)lb + 0xC3C) == 0)
                            gm_branch_s1(board, (int)lb, branchName);
                        { char lb2[96]; int n2 = wsprintfA(lb2,
                            "[toob] BRANCH result c3c=%d dest=%d,%d,%d\r\n",
                            (int)(*(unsigned char *)((char *)lb + 0xC3C)),
                            (int)*(float *)((char *)lb + 0xC40),
                            (int)*(float *)((char *)lb + 0xC44),
                            (int)*(float *)((char *)lb + 0xC48));
                          wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ALERTSAW4)) && my_stricmp(nm, "E:ALERTSAW4") == 0) {
                    if (diff != 0) {
                        int sawObj = *(int *)((char *)ext + UNI_SAW_TOOB_OBJ);
                        if (!sawObj && !(GetBoardFeat((void *)board) & FEAT_EXPERT_LISTS) && BoardHasOffset((void *)board, 0x4380, 4)) sawObj = *(int *)((char *)board + 0x4380);
                        if (sawObj) *(unsigned char *)(sawObj + 0x110C) = 1;
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[toob] ALERTSAW4\r\n"); wlog(lb2, n2); }
                    }
                }
            }
        }
    }
    /* --- batch 4 end --- */
    /* --- batch 5: Expert set (same blocks as gm_06) --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ALERTSAW1)) && my_stricmp(nm, "E:ALERTSAW1") == 0) {
                    if (diff != 0 && g_SawAlertActivate) {
                        int saw1 = *(int *)((char *)ext + UNI_SAWBLADE1_OBJ);
                        if (!saw1) saw1 = *(int *)((char *)ext + UNI_SAW1_OBJ);
                        if (saw1) { g_SawAlertActivate((void *)saw1); { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] ALERTSAW1\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ALERTSAW2)) && my_stricmp(nm, "E:ALERTSAW2") == 0) {
                    int toobSaw = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
                    int expertSaw = *(int *)((char *)ext + UNI_SAWBLADE2_OBJ);
                    if (!expertSaw) expertSaw = *(int *)((char *)ext + UNI_SAW2_OBJ);
                    if (diff != 0 && g_SawAlertActivate && (!toobSaw || expertSaw)) {
                        if (expertSaw) { g_SawAlertActivate((void *)expertSaw); { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] ALERTSAW2\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ALERTSAW3)) && my_stricmp(nm, "E:ALERTSAW3") == 0) {
                    if (diff != 0) {
                        int saw2Obj = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
                        if (saw2Obj && !IsBadReadPtr((void *)saw2Obj, 0x1110)) *(unsigned char *)(saw2Obj + 0x110C) = 1;
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] ALERTSAW3\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ACTIVATESAW1)) && my_stricmp(nm, "E:ACTIVATESAW1") == 0) {
                    if (diff != 0 && g_SawActivate) {
                        int saw1 = *(int *)((char *)ext + UNI_SAWBLADE1_OBJ);
                        if (!saw1) saw1 = *(int *)((char *)ext + UNI_SAW1_OBJ);
                        if (saw1) { g_SawActivate((void *)saw1); { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] ACTIVATESAW1\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ACTIVATESAW2)) && my_stricmp(nm, "E:ACTIVATESAW2") == 0) {
                    int toobSawA = *(int *)((char *)ext + UNI_SAW_TOOB_OBJ);
                    int expertSawA = *(int *)((char *)ext + UNI_SAWBLADE2_OBJ);
                    if (!expertSawA) expertSawA = *(int *)((char *)ext + UNI_SAW2_OBJ);
                    if (diff != 0 && g_SawActivate && (!toobSawA || expertSawA)) {
                        if (expertSawA) { g_SawActivate((void *)expertSawA); { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] ACTIVATESAW2\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ALERTJUDGES)) && my_stricmp(nm, "E:ALERTJUDGES") == 0) {
                    int count = *(int *)((char *)ext + UNI_JUDGE_COUNT);
                    int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_JUDGE_DATA) : NULL;
                    if (data && !IsBadReadPtr(data, count * 4) && g_JudgeReset) {
                        int ji;
                        for (ji = 0; ji < count; ji++) {
                            int item = data[ji];
                            if (!item || IsBadReadPtr((void *)item, 4)) continue;
                            if (g_JudgeReset) g_JudgeReset((void *)item);
                        }
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[judge] ALERT\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SCORE)) && my_strnicmp(nm, "E:SCORE", 7) == 0) {
                    int count = *(int *)((char *)ext + UNI_JUDGE_COUNT);
                    int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_JUDGE_DATA) : NULL;
                    if (data && !IsBadReadPtr(data, count * 4) && g_ScoreDisplaySetTime) {
                        int ji;
                        for (ji = 0; ji < count; ji++) {
                            void *item = (void *)data[ji];
                            long score;
                            if (!item || IsBadReadPtr(item, 4)) continue;
                            score = gm_atol(nm + 7);
                            if (g_ScoreDisplaySetTime) g_ScoreDisplaySetTime(item, score);
                        }
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[judge] SCORE\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_BELL)) && my_strnicmp(nm, "E:BELL", 6) == 0) {
                    /* Singleton press first (gated, as native). */
                    if (g_BellActivate && *(int *)((char *)ext + UNI_BELL_OBJ))
                        g_BellActivate((void *)*(int *)((char *)ext + UNI_BELL_OBJ));
                    /* Extra bells (drawers #1+, own objs). */
                    { int nbl = Gm_DrawerCount(ext, 12);
                      if (nbl > 1 && g_BellActivate) {
                          int bi6;
                          for (bi6 = 1; bi6 < nbl && bi6 < 64; bi6++) {
                              void *sl = Gm_DynSlotPtr(ext, 12, bi6);
                              if (!sl) continue;
                              { int bo = (int)((unsigned *)sl)[2];
                                if (bo && !IsBadReadPtr((void *)bo, 4)) g_BellActivate((void *)bo); }
                          }
                      }
                    }
                    /* Award is NOT gated on the singleton (ORIG parity:
                     * bell-less boards still pay +500 + popup). */
                    gm_award(app, board, lb, 500);
                    { char lb2[64]; int n2 = wsprintfA(lb2, "[bell] BELL\r\n"); wlog(lb2, n2); }
                }
            }
        }
    }
    /* --- batch 5 end --- */
    /* --- batch 6: Master/Wobbly/Glass/Sky/Impossible/Toob-teeth (gm_06) --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SAWTEETH)) && my_strnicmp(nm, "N:SAWTEETH", 10) == 0) {
                    int cands[4];
                    int ncd = 0, ci2;
                    int phys;
                    {
                        int e1 = *(int *)((char *)ext + UNI_SAW_TOOB_OBJ);
                        int e2 = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
                        if (e1 && !IsBadReadPtr((void *)e1, 4) && ncd < 4) cands[ncd++] = e1;
                        if (e2 && !IsBadReadPtr((void *)e2, 4) && ncd < 4) cands[ncd++] = e2;
                    }
                    if (!IsBadReadPtr((void *)(board + 0x4380), 8)) {
                        int s0 = *(int *)((char *)board + 0x4380);
                        int s1 = *(int *)((char *)board + 0x4384);
                        if (s0 && !IsBadReadPtr((void *)s0, 4) && ncd < 4) cands[ncd++] = s0;
                        if (s1 && !IsBadReadPtr((void *)s1, 4) && ncd < 4) cands[ncd++] = s1;
                    }
                    phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0) && *(int *)((char *)lb + 0x7DC) < 1) {
                        for (ci2 = 0; ci2 < ncd; ci2++) {
                            int meshObj = cands[ci2];
                            if (!gm_valid_ptr(meshObj) || IsBadReadPtr((void *)meshObj, 0x1110)) continue;
                            if (*(int *)(meshObj + 0x10F4) != 0) continue;
                            {
                                float bx = *(float *)(lb + 0x164), by = *(float *)(lb + 0x168), bz = *(float *)(lb + 0x16C);
                                float sx = 0, sy = 0, sz = 0, dx, dy, dz, d2;
                                int ok = 0;
                                if (!IsBadReadPtr((void *)(meshObj + 0x10DC), 12)) {
                                    sx = *(float *)(meshObj + 0x10DC);
                                    sy = *(float *)(meshObj + 0x10E0);
                                    sz = *(float *)(meshObj + 0x10E4);
                                    ok = 1;
                                }
                                if (!ok) continue;
                                dx = bx - sx; dy = by - sy; dz = bz - sz;
                                d2 = dx * dx + dz * dz;
                                if (d2 > 3600.0f || dy < -80.0f || dy > 20.0f) continue;
                                *(int *)((char *)lb + 0x7DC) = 0x32;
                                {
                                    float vx = *(float *)(meshObj + 0x1100);
                                    float vy = *(float *)(meshObj + 0x1104);
                                    float vz = *(float *)(meshObj + 0x1108);
                                    float dir[3] = {vx, vy, vz};
                                    if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 3.0f);
                                    *(float *)(phys + 0xCA4) = dir[0];
                                    *(float *)(phys + 0xCA8) = dir[1];
                                    *(float *)(phys + 0xCAC) = dir[2];
                                }
                                if (g_BallApplyTrajectory) g_BallApplyTrajectory((void *)lb);
                                { char lb2[64]; int n2 = wsprintfA(lb2, "[saw] SAWTEETH\r\n"); wlog(lb2, n2); }
                                break;
                            }
                        }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LAUNCH)) && my_stricmp(nm, "E:LAUNCH") == 0) {
                    float launchPos[3] = {0,0,0};
                    void *ht = NULL;
                    int phys;
                    if (g_AthenaHashTableLookup && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                        ht = *(void **)((char *)board + BOARD_MESHWORLD);
                        if (ht) g_AthenaHashTableLookup(ht, launchPos, "LAUNCHPOINT", NULL);
                    }
                    *(float *)((char *)lb + 0x164) = launchPos[0];
                    *(float *)((char *)lb + 0x168) = launchPos[1];
                    *(float *)((char *)lb + 0x16C) = launchPos[2];
                    phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                        *(float *)(phys + 0xCA4) = 0.0f;
                        *(unsigned *)(phys + 0xCA8) = 0x42200000;
                        *(unsigned *)(phys + 0xCAC) = 0;
                    }
                    *(int *)((char *)lb + 0x320) = 0x19;
                    *(int *)((char *)lb + 0x29C) = 0x3B03126F;
                    *(int *)((char *)lb + 0x2A0) = 5;
                    *(int *)((char *)lb + 0x808) = 0x32;
                    if (g_BallDizzyImmunity) g_BallDizzyImmunity((void *)lb, 200);
                    gm_snd3d(app, 0x500, lb);
                    if (g_operatorNew && g_ArenaScoreParticleCtor && g_AthenaListAppend && g_WaveCos && g_WaveSin && g_CPUIDRNG) {
                        float explodePos[3] = {0,0,0};
                        void *ht2 = NULL;
                        if (g_AthenaHashTableLookup && !IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) {
                            ht2 = *(void **)((char *)board + BOARD_MESHWORLD);
                            if (ht2) g_AthenaHashTableLookup(ht2, explodePos, "EXPLODEHELPER", NULL);
                        }
                        {
                            int p;
                            for (p = 0; p < 0x168; p += 5) {
                                void *mem = g_operatorNew(0x28);
                                unsigned *particle;
                                float angle, cosV, sinV;
                                int speedDiv;
                                float scale;
                                if (!mem) break;
                                particle = (unsigned *)g_ArenaScoreParticleCtor(mem, app);
                                if (!particle) continue;
                                angle = (float)p;
                                cosV = g_WaveCos((void *)0x4F7188, angle);
                                sinV = g_WaveSin((void *)0x4F7188, angle);
                                *(float *)(particle + 2) = sinV * 0.375f + explodePos[0];
                                *(float *)(particle + 3) = explodePos[1] + 0.4f;
                                *(float *)(particle + 4) = cosV * 0.375f + explodePos[2];
                                cosV = g_WaveCos((void *)0x4F7188, angle);
                                sinV = g_WaveSin((void *)0x4F7188, angle);
                                *(float *)(particle + 5) = sinV * 0.1f;
                                *(unsigned *)(particle + 6) = 0;
                                *(float *)(particle + 7) = cosV * 0.1f;
                                speedDiv = RNG_call((void *)0x4F7360, 0, 0x14, 0) + 0x14;
                                scale = 0.00390625f / (float)speedDiv;
                                *(float *)(particle + 5) *= scale;
                                *(float *)(particle + 6) *= scale;
                                *(float *)(particle + 7) *= scale;
                                if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_PARTICLE_LIST), (int)particle);
                            }
                        }
                    }
                    { char lb2[64]; int n2 = wsprintfA(lb2, "[master] LAUNCH\r\n"); wlog(lb2, n2); }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_GLASS)) && my_strnicmp(nm, "N:GLASS", 7) == 0) {
                    *(int *)((char *)lb + 0xC5C) = 0xF;
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_TENBONUS1)) && my_strnicmp(nm, "N:TENBONUS1", 11) == 0) {
                    int phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0) && BoardHasOffset((void *)board, 0x436C, 16)) {
                        float vx1 = *(float *)(phys + 0xCA4), vy1 = *(float *)(phys + 0xCA8), vz1 = *(float *)(phys + 0xCAC);
                        float mag1 = gm_sqrtf(vx1*vx1 + vy1*vy1 + vz1*vz1);
                        if (mag1 >= 3.75f) {
                        if (*(char *)((char *)board + 0x438C) == 0) {
                            *(unsigned char *)((char *)board + 0x438C) = 1;
                            *(unsigned char *)((char *)ext + REND_GLASS_FLAG1) = 1;
                            gm_snd3d(app, 0x52C, lb);
                            gm_award(app, board, lb, 1000);
                            { char lb2[64]; int n2 = wsprintfA(lb2, "[glass] TENBONUS1\r\n"); wlog(lb2, n2); }
                        }
                        }
                        else if (mag1 >= 2.0f) {
                            /* Clink: ting only, no flag, no score (native 0x41791D path). */
                            if (*(char *)((char *)board + 0x438C) == 0) {
                                gm_snd3d(app, 0x4D0, lb);
                                { char lb2[64]; int n2 = wsprintfA(lb2, "[glass] TENBONUS1 clink\r\n"); wlog(lb2, n2); }
                            }
                        }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_TENBONUS2)) && my_strnicmp(nm, "N:TENBONUS2", 11) == 0) {
                    int phys = *(int *)(lb + 0x69 * 4);
                    if (phys && !IsBadReadPtr((void *)phys, 0xCB0) && BoardHasOffset((void *)board, 0x4378, 16)) {
                        float vx2 = *(float *)(phys + 0xCA4), vy2 = *(float *)(phys + 0xCA8), vz2 = *(float *)(phys + 0xCAC);
                        float mag2 = gm_sqrtf(vx2*vx2 + vy2*vy2 + vz2*vz2);
                        if (mag2 >= 3.75f) {
                        if (*(char *)((char *)board + 0x438D) == 0) {
                            *(unsigned char *)((char *)board + 0x438D) = 1;
                            *(unsigned char *)((char *)ext + REND_GLASS_FLAG2) = 1;
                            gm_snd3d(app, 0x52C, lb);
                            gm_award(app, board, lb, 1000);
                            { char lb2[64]; int n2 = wsprintfA(lb2, "[glass] TENBONUS2\r\n"); wlog(lb2, n2); }
                        }
                        }
                        else if (mag2 >= 2.0f) {
                            /* Clink: ting only, no flag, no score (native 0x417B37 path). */
                            if (*(char *)((char *)board + 0x438D) == 0) {
                                gm_snd3d(app, 0x4D0, lb);
                                { char lb2[64]; int n2 = wsprintfA(lb2, "[glass] TENBONUS2 clink\r\n"); wlog(lb2, n2); }
                            }
                        }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_PEGS)) && my_stricmp(nm, "E:PEGS") == 0) {
                    if (*(int *)((char *)lb + 0x788) == 0) {
                        *(int *)((char *)ext + UNI_PEG_COUNT) += 1;
                        *(int *)((char *)lb + 0x788) = 1;
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[sky] PEGS\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_TRAPPOP)) && my_stricmp(nm, "E:TRAPPOP") == 0) {
                    if (diff != 0 && g_RotatorStartSound) {
                        int trapObj = *(int *)((char *)ext + UNI_NEON_TRAPDOOR);
                        if (trapObj) { g_RotatorStartSound((void *)trapObj); { char lb2[64]; int n2 = wsprintfA(lb2, "[sky] TRAPPOP\r\n"); wlog(lb2, n2); } }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_NOPEGS)) && my_stricmp(nm, "E:NOPEGS") == 0) {
                    if (*(int *)((char *)lb + 0x78C) == 0) {
                        *(int *)((char *)ext + UNI_PEG_COUNT) -= 1;
                        *(int *)((char *)lb + 0x78C) = 1;
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[sky] NOPEGS\r\n"); wlog(lb2, n2); }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_HEATON)) && my_stricmp(nm, "E:HEATON") == 0) {
                    if (diff != 0 && g_AthenaListContainsValue && g_PendulumAddIndex) {
                        unsigned mgObj = (unsigned)*(int *)((char *)ext + UNI_MAGNIFYING_GLASS);
                        if (mgObj) {
                            if (!g_AthenaListContainsValue((void *)(mgObj + 0x2C), (void *)lb))
                                g_PendulumAddIndex((void *)mgObj, (void *)lb);
                            { char lb2[64]; int n2 = wsprintfA(lb2, "[sky] HEATON\r\n"); wlog(lb2, n2); }
                        }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_HEATOFF)) && my_stricmp(nm, "E:HEATOFF") == 0) {
                    if (diff != 0 && g_AthenaListRemoveByValue) {
                        unsigned mgObj = (unsigned)*(int *)((char *)ext + UNI_MAGNIFYING_GLASS);
                        if (mgObj) {
                            if (g_AthenaListRemoveByValue) g_AthenaListRemoveByValue((void *)(mgObj + 0x2C), (void *)lb);
                            { char lb2[64]; int n2 = wsprintfA(lb2, "[sky] HEATOFF\r\n"); wlog(lb2, n2); }
                        }
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_BOUNCE)) && my_strnicmp(nm, "N:BOUNCE", 8) == 0) {
                    if (*(char *)((char *)lb + 0x768)) {
                        int phys = *(int *)(lb + 0x69 * 4);
                        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                            float vx = *(float *)(phys + 0xCA4) * 2.0f;
                            float vz = *(float *)(phys + 0xCAC) * 2.0f;
                            float vy = 0.0f, speed, s;
                            float dir[3];
                            speed = gm_sqrtf(vx * vx + vz * vz);
                            if (speed < 1.25f) {
                                dir[0] = vx; dir[1] = vy; dir[2] = vz;
                                if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 1.25f);
                                vx = dir[0]; vy = dir[1]; vz = dir[2];
                            }
                            speed = gm_sqrtf(vx * vx + vy * vy + vz * vz);
                            if (speed > 3.0f) {
                                dir[0] = vx; dir[1] = vy; dir[2] = vz;
                                if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 3.0f);
                                vx = dir[0]; vy = dir[1]; vz = dir[2];
                            }
                            *(float *)(phys + 0xCA4) = vx;
                            *(float *)(phys + 0xCA8) = vy;
                            *(float *)(phys + 0xCAC) = vz;
                        }
                    }
                }
            }
        }
    }
    /* --- batch 6 end --- */
    /* --- batch 7: Dizzy rides + Odd E:LIMIT/EXTRATIME (gm_06 exact) --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb) {
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_BRIDGE)) && my_stricmp(nm, "N:BRIDGE") == 0) {
                    int deckGo = (*(int *)((char *)ext + UNI_BRIDGE_STATE) == 3); /* v39.7: W15 gate removed (see gm_11 header) */
                    if (deckGo) *(unsigned char *)((char *)lb + 0x778) = 1;
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_WATERWHEEL)) && my_strnicmp(nm, "N:WATERWHEEL", 12) == 0) {
                    *(unsigned char *)((char *)lb + 0x778) = 1;
                    /* v1.1.3 exact-wheel identity (wobbly pattern, per-ball):
                     * the host pair names the touched wheel exactly;
                     * stash its drawer idx in the ball (+0x77A) so the
                     * per-frame carry in gm_03 rides THAT wheel.
                     * Ball_Update zeroes the block every frame; an
                     * unresolved touch leaves -1 and the carry skips
                     * (v1.1.4 trust-the-game: no nearest fallback). */
                    { int wex2 = gm_exact_obj(board, ext, 1, 0.0f, 0.0f, 0.0f, 0.0f, 1);
                      int widx = -1;
                      if (wex2) {
                          int ndW = Gm_DrawerCount(ext, 1);
                          int wiW;
                          for (wiW = 1; wiW < ndW; wiW++) {
                              void *swl = Gm_DynSlotPtr(ext, 1, wiW);
                              if (swl && ((int *)swl)[2] == wex2) { widx = wiW; break; }
                          }
                          if (widx < 0) {
                              DWORD *t0w = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                              if ((int)t0w[1 * 4] == wex2) widx = 0;
                          }
                      }
                      *(signed char *)((char *)lb + BALL_WHEEL_IDX_OFS) = (signed char)widx;
                    }
                    if (gm_throttle(1)) { char lb2[64]; int n2 = wsprintfA(lb2, "[diz] WATERWHEEL\r\n"); wlog(lb2, n2); }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_WHEELEMBED)) && my_stricmp(nm, "N:WHEELEMBED") == 0) {
                    /* v39.9 EXACT-ONLY (wobbly pattern, verified on-box
                     * via=3 on v39.8): the host pair names the touched
                     * wheel; resolve its drawer center. No exact = no
                     * reposition (vanilla parity, no proximity fallback).
                     * via: 3=exact, -1=no exact (skip, probed). */
                    float cx = *(float *)((char *)ext + UNI_WHEELEMBED_X);
                    float cy = *(float *)((char *)ext + UNI_WHEELEMBED_Y);
                    float cz = *(float *)((char *)ext + UNI_WHEELEMBED_Z);
                    float wer0 = *(float *)((char *)ext + UNI_WATER_ROT_X);
                    float wer1 = *(float *)((char *)ext + UNI_WATER_ROT_Y);
                    float wer2 = *(float *)((char *)ext + UNI_WATER_ROT_Z);
                    int wvia = 0;
                    {
                        int wbx = (int)*(float *)((char *)lb + 0x164);
                        int wby = (int)*(float *)((char *)lb + 0x168);
                        int wbz = (int)*(float *)((char *)lb + 0x16C);
                        int wex = gm_exact_obj(board, ext, 1, (float)wbx, (float)wby, (float)wbz, 0.0f, 1);
                        if (wex) {
                            int nd1 = Gm_DrawerCount(ext, 1);
                            int wi1;
                            for (wi1 = 1; wi1 < nd1; wi1++) {
                                void *sl1 = Gm_DynSlotPtr(ext, 1, wi1);
                                if (!sl1 || IsBadReadPtr(sl1, 64)) continue;
                                if (((int *)sl1)[2] == wex) {
                                    cx = ((float *)sl1)[3];
                                    cy = ((float *)sl1)[4];
                                    cz = ((float *)sl1)[5];
                                    wer0 = ((float *)sl1)[6];
                                    wer1 = ((float *)sl1)[7];
                                    wer2 = ((float *)sl1)[8];
                                    wvia = 3;
                                    break;
                                }
                            }
                            if (!wvia) {
                                /* exact named drawer 0 (no drawer slot) */
                                DWORD *t0 = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                                if ((int)t0[1 * 4] == wex) {
                                    cx = ((float *)t0)[1 * 4 + 1];
                                    cy = ((float *)t0)[1 * 4 + 2];
                                    cz = ((float *)t0)[1 * 4 + 3];
                                    wvia = 3;
                                }
                            }
                        }
                        if (!wvia) {
                            /* v39.9: no exact wheel named — skip reposition
                             * entirely (vanilla parity). */
                            wvia = -1;
                        }
                    }
                    if (wvia > 0) {
                        float dx = *(float *)((char *)lb + 0x164) - cx;
                        float dy = *(float *)((char *)lb + 0x168) - cy;
                        float dz = *(float *)((char *)lb + 0x16C) - cz;
                        /* v1.1.0: tilted wheels reposition about their own
                         * axle (Rodrigues, gm_03 helpers — same TU, included
                         * above); identity wheels keep the native path. */
                        if ((wer0!=0.0f || wer1!=0.0f || wer2!=0.0f)) {
                            float axw2[3]; float rel2[3];
                            AxisVecFromEulerDeg(wer0, wer1, wer2, axw2);
                            rel2[0] = dx; rel2[1] = dy; rel2[2] = dz;
                            RotAboutAxis(rel2, axw2, -5.0f);
                            dx = rel2[0] + cx; dy = rel2[1] + cy; dz = rel2[2] + cz;
                        } else if (g_TimerInit && g_TimerCleanup && g_GfxScaleY && g_MatrixTransformVec3) {
                            char timerBuf[68];
                            if (g_TimerInit) g_TimerInit(timerBuf);
                            if (g_GfxScaleY) g_GfxScaleY(timerBuf, -5.0f);
                            {
                                float rel[3] = { dx, dy, dz };
                                /* Matrix rows live at timer+4, behind the vtable
                                 * word: native passes timer+4 (0x40D5DB-40D5E5:
                                 * 2nd push = S+0x18, timer at S+0x14).
                                 * timerBuf+0 reads the vtable pointer as m00 =
                                 * garbage transform = fling/center-poof. */
                                g_MatrixTransformVec3((float *)(timerBuf + 4), rel);
                                dx = rel[0]; dy = rel[1]; dz = rel[2];
                            }
                            dx += cx; dy += cy; dz += cz;
                            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
                        }
                        *(unsigned char *)((char *)lb + 0xC3C) = 1;
                        *(float *)((char *)lb + 0xC40) = dx;
                        *(float *)((char *)lb + 0xC44) = dy;
                        *(float *)((char *)lb + 0xC48) = dz;
                        *(int *)((char *)lb + 0x808) = 0x32;
                        /* PROBE v14 (paddle-underside center-poof): log
                         * ball/center/dest. Rotation preserves |rel|, so
                         * dest~=center with a big rel = matrix still off;
                         * rel~=0 = trigger fired with ball at the hub.
                         * First 8 touches + every 120th + rel > 300. */
                        { static int embc = 0;
                          float rlx = *(float *)((char *)lb + 0x164) - cx;
                          float rly = *(float *)((char *)lb + 0x168) - cy;
                          float rlz = *(float *)((char *)lb + 0x16C) - cz;
                          float rl2 = rlx*rlx + rly*rly + rlz*rlz;
                          embc++;
                          if (embc <= 8 || (embc % 120) == 0 || rl2 > 90000.0f) {
                              char elb[160]; int eln;
                              eln = wsprintfA(elb, "[diz] EMBED via=%d b=%d,%d,%d c=%d,%d,%d d=%d,%d,%d rl2=%d\r\n", wvia,
                                  (int)*(float *)((char *)lb + 0x164), (int)*(float *)((char *)lb + 0x168), (int)*(float *)((char *)lb + 0x16C),
                                  (int)cx, (int)cy, (int)cz, (int)dx, (int)dy, (int)dz, (int)rl2);
                              wlog(elb, eln);
                          } }
                    } else {
                        /* v39.9 via=-1: no exact wheel — probe only. */
                        static int embSkip = 0;
                        embSkip++;
                        if (embSkip <= 8 || (embSkip % 120) == 0) { char lb2[96]; int n2 = wsprintfA(lb2, "[diz] EMBED via=-1 skip (no exact wheel)\r\n"); wlog(lb2, n2); }
                    }
                    { if (gm_throttle(2)) { char lb2[80]; int n2 = wsprintfA(lb2, "[diz] WHEELEMBED via=%d\r\n", wvia); wlog(lb2, n2); } }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SWIRL)) && my_stricmp(nm, "N:SWIRL") == 0) {
                    *(unsigned char *)((char *)lb + 0x779) = 1;
                    /* v1.1.3: exact-swirl identity into the ball (+0x77B;
                     * see WATERWHEEL). Unresolved = -1 => no carry. */
                    { int sex2 = gm_exact_obj(board, ext, 2, 0.0f, 0.0f, 0.0f, 0.0f, 1);
                      int sidx = -1;
                      if (sex2) {
                          int ndS = Gm_DrawerCount(ext, 2);
                          int wiS;
                          for (wiS = 1; wiS < ndS; wiS++) {
                              void *ssl2 = Gm_DynSlotPtr(ext, 2, wiS);
                              if (ssl2 && ((int *)ssl2)[2] == sex2) { sidx = wiS; break; }
                          }
                          if (sidx < 0) {
                              DWORD *t0s = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                              if ((int)t0s[2 * 4] == sex2) sidx = 0;
                          }
                      }
                      *(signed char *)((char *)lb + BALL_SWIRL_IDX_OFS) = (signed char)sidx;
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_LIMIT)) && my_stricmp(nm, "E:LIMIT") == 0) {
                    int axis = *(int *)((char *)lb + 0x748);
                    int grav = (*(unsigned char *)((char *)ext + COLL_FLAG_GRAVITY)) ? 1 : 0;
                    if (gm_throttle(256)) { char lb2[96]; int n2 = wsprintfA(lb2, "[odd] LIMIT ax=%d grav=%d ext=0x%X\r\n", axis, grav, (unsigned)ext); wlog(lb2, n2); }
                    /* Compensation writes run ONLY under custom gravity.
                     * On stock-gravity boards native LIMIT is authoritative;
                     * touching ball state there poisoned teardown. Diag stays. */
                    if (grav) {
                    if (axis == 0) {
                        *(unsigned char *)((char *)lb + 0x768) = 0;
                        *(unsigned char *)((char *)lb + 0x2E9) = 1;
                    }
                    /* Wrong-gravity false kill: native kills ungated and we
                     * can't veto it — clear immediately (pre-engine case)
                     * and arm the latch (post-engine case). */
                    if (axis != 0) {
                        *(unsigned char *)((char *)lb + 0x768) = 1;
                        *(unsigned char *)((char *)lb + 0x2E9) = 0;
                        g_reviveBoard = board;
                        g_reviveBall = lb;
                    }
                    }
                    /* Sky heat-list removal is gravity-independent (native
                     * removes whenever difficulty != 0). */
                    if (diff != 0 && g_AthenaListRemoveByValue) {
                        int mgObj = *(int *)((char *)ext + UNI_MAGNIFYING_GLASS);
                        if (mgObj) g_AthenaListRemoveByValue((void *)(mgObj + 0x2C), (void *)lb);
                    }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_EXTRATIME)) && my_stricmp(nm, "N:EXTRATIME") == 0) {
                    if (board != g_extimeBoard) { g_extimeBoard = board; g_extimeDone = 0; }
                    if (g_extimeDone) { char db[64]; int dn = wsprintfA(db, "[up] EXTRATIME blocked(done)\r\n"); wlog(db, dn); }
                    /* Vanilla = UpRaceCollisionEvents 0x411AF2: touch resolves
                     * the button via the pair (*(sceneObj+0x47C)); when the
                     * pair arrives empty gm_06 skips silently, so resolve here
                     * via the TIMEBUTTON S1 anchor (proven = DYNCREATE obj)
                     * and run the real press + award. The +0x10E4 gate keeps
                     * this from double-firing when gm_06 already ran. */
                    int extPressed = 0;
                    if (!g_extimeDone && board && ext && g_RotatorTriggerSound) {
                        float bp[3];
                        void *bmw = (!IsBadReadPtr((void *)(board + BOARD_MESHWORLD), 4)) ? *(void **)(board + BOARD_MESHWORLD) : NULL;
                        if (bmw && !IsBadReadPtr(bmw, 0x500) && FindS1Position(bmw, "TIMEBUTTON", bp)) {
                            int bo = gm_exact_obj(board, ext, 15, bp[0], bp[1], bp[2], 200.0f, 1);
                            if (!bo) bo = gm_nearest_obj(board, ext, 15, bp[0], bp[1], bp[2], 200.0f);
                            /* S1-walk (via==2) has no object-type check: confirm
                             * rotator-family vtable vs a live drawer obj before
                             * pressing, so a stray prop near the anchor can't
                             * fire the button. */
                            if (bo && g_nearest_via == 2 && !IsBadReadPtr((void *)bo, 4)) {
                                int ok = 0, nd2 = Gm_DrawerCount(ext, 15), si2;
                                /* v39: no 64 clamp */
                                for (si2 = 0; si2 < nd2 && !ok; si2++) {
                                    void *sl2 = Gm_DynSlotPtr(ext, 15, si2);
                                    int so2;
                                    if (!sl2 || IsBadReadPtr(sl2, 64)) continue;
                                    so2 = ((int *)sl2)[2];
                                    if (!so2 || !gm_valid_ptr(so2) || IsBadReadPtr((void *)so2, 4)) continue;
                                    if (so2 == bo || *(int *)so2 == *(int *)bo) ok = 1;
                                }
                                if (!ok) bo = 0;
                            }
                            if (bo && !IsBadReadPtr((void *)bo, 0x1100) && *(char *)(bo + 0x10E4) == 0) {
                                char fb[96]; int fn2;
                                if (g_RotatorTriggerSound) g_RotatorTriggerSound((void *)bo);
                                fn2 = wsprintfA(fb, "[up] EXTRATIME press obj=0x%X\r\n", (unsigned)bo);
                                wlog(fb, fn2);
                                extPressed = 1;
                            }
                        }
                    }
                    /* Award only on a resolved press (ORIG parity: the
                     * award lived inside the button-resolution branch). */
                    if (!g_extimeDone && app && extPressed) {
                        int gameMode = IsBadReadPtr((void *)(app + 0x220), 4) ? 0 : *(int *)(app + 0x220);
                        int pidxA = *(int *)(lb + 0x18);
                        g_extimeDone = 1;
                        if (gameMode && pidxA >= 0 && pidxA <= 3 &&
                            *(char *)(gameMode + 0x10) == 0 && *(char *)(gameMode + 0x11) == 0) {
                            *(unsigned *)(pidxA * 0xA0 + 0x5EC + app) = 500;
                            if (g_operatorNew && g_ScoreObjectCtor && g_TimerDecrement && g_AthenaListAppend) {
                                void *mem = g_operatorNew(0x30);
                                if (mem) {
                                    int so = g_ScoreObjectCtor(mem, board, pidxA * 0xA0 + 0x5CC + app, "EXTRA TIME:");
                                    if (g_TimerDecrement) g_TimerDecrement((void *)so);
                                    if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
                                }
                            }
                        }
                        { char lb2[64]; int n2 = wsprintfA(lb2, "[up] EXTRATIME\r\n"); wlog(lb2, n2); }
                    }
                }
            }
        }
    }
    /* --- batch 7 end --- */
    /* --- batch 8: nearest-activate set + Tower/Branch result diag --- */
    {
        int board = 0, app = 0, diff = 0, lb = 0;
        const char *nm = (const char *)b;
        void *ext = NULL;
        if (gm_touch_ctx(&board, &ext)) {
            float bx = 0, by = 0, bz = 0;
            int haveBall = 0;
            app = gm_app_raw();
            if (app && !IsBadReadPtr((void *)(app + APP_DIFFICULTY), 4))
                diff = *(int *)(app + APP_DIFFICULTY);
            lb = gm_report_ball(board, (int)a);
            if (lb && !IsBadReadPtr((void *)(lb + 0x164), 12)) {
                bx = *(float *)(lb + 0x164);
                by = *(float *)(lb + 0x168);
                bz = *(float *)(lb + 0x16C);
                haveBall = 1;
            }
            if (haveBall) {
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SPINNY)) && my_strnicmp(nm, "N:SPINNY", 8) == 0) {
                    int o = gm_exact_obj(board, ext, 11, bx, by, bz, 100.0f, 0);
                    int via = 3;
                    if (!o) { o = gm_nearest_obj(board, ext, 11, bx, by, bz, 100.0f); via = g_nearest_via; }
                    if (o || gm_throttle(4)) { char lb2[80]; int n2 = wsprintfA(lb2, "[toob] SPINNY obj=0x%X via=%d\r\n", (unsigned)o, via); wlog(lb2, n2); }
                    if (o && g_RotatorAddBall) g_RotatorAddBall((void *)o, lb);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SPINNER)) && my_strnicmp(nm, "N:SPINNER", 9) == 0) {
                    int o = gm_exact_obj(board, ext, 11, bx, by, bz, 120.0f, 0);
                    int via = 3;
                    if (!o) { o = gm_nearest_obj(board, ext, 11, bx, by, bz, 120.0f); via = g_nearest_via; }
                    { char lb2[80]; int n2 = wsprintfA(lb2, "[master] SPINNER obj=0x%X via=%d\r\n", (unsigned)o, via); wlog(lb2, n2); }
                    if (o && g_SpinnerActivate) g_SpinnerActivate((void *)o, lb);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SQUAREWOBBLY)) && my_strnicmp(nm, "N:SQUAREWOBBLY", 14) == 0) {
                    int o = 0;
                    int via = 0;
                    char lb2[96]; int n2;
                    int da = 0, m8 = 0;
                    /* Live gate: vanilla reads ball+0x1DA, but universal boards
                     * leave it 0 (diag: da=0 m8=1 on every touch) while the
                     * mod-managed 0x768 reads live. Pass on either. */
                    if (!IsBadReadPtr((void *)lb, 0x800)) { da = *(char *)((char *)lb + 0x1DA); m8 = *(char *)((char *)lb + 0x768); }
                    /* Exact-only (vanilla parity 2026-12-12): the host pair names
                     * the touched instance; no exact = no drive, same as the
                     * original game. No proximity fallback. */
                    if (da || m8) { o = gm_exact_obj(board, ext, 13, bx, by, bz, 1500.0f, 1); via = 3; }
                    /* Kind guard: exact names the touched instance itself, so
                     * a wrong kind cannot happen; if it ever does, skip (no
                     * same-kind proximity re-resolve). via=4. */
                    if (o && gm_obj_vtable(o) != VTBL_GameLevel) { o = 0; via = 4; }
                    /* Hysteresis removed: exact touch (via=3) names the
                     * platform under the ball, so no stickiness override —
                     * the old 80u hold kept driving the previous deck
                     * (user log: via=6 run on WOBBLY5 while standing on #6). */
                    /* Switch telemetry (probe, no behavior change): log every
                     * driven-object change with ball pos so switch points can
                     * be mapped against deck geometry. */
                    { static int swLast = 0;
                      if (o && o != swLast) {
                          if (swLast) {
                              char sb[128]; int sn;
                              sn = wsprintfA(sb, "[wob] SWITCH 0x%X->0x%X b=%d,%d,%d via=%d\r\n", (unsigned)swLast, (unsigned)o, (int)bx, (int)by, (int)bz, via);
                              wlog(sb, sn);
                          }
                          swLast = o;
                      } else if (!o) swLast = 0; }
                    n2 = wsprintfA(lb2, "[wob] SQUARE obj=0x%X via=%d nd=%d da=%d m8=%d\r\n", (unsigned)o, via, Gm_DrawerCount(ext, 13), da, m8);
                    /* gm_throttle is one-shot-per-board (bitmask), useless for
                     * sampling: use a rolling counter for repeated reads. */
                    { static int stc = 0;
                    if (o && !IsBadReadPtr((void *)o, 0x1524) && (++stc % 120) == 0) {
                        char tb2[128]; int tn2;
                        tn2 = wsprintfA(tb2, "[wob] ST obj=0x%X tilt=%d,%d riders=%d\r\n", (unsigned)o, *(int *)(o + 0x10F0), *(int *)(o + 0x10F4), *(int *)(o + 0x110C));
                        wlog(tb2, tn2);
                    } }
                    if (!o && gm_throttle(64)) {
                        char db2[192]; int dn2, si;
                        dn2 = wsprintfA(db2, "[wob] MISS ball=%d,%d,%d\r\n", (int)bx, (int)by, (int)bz);
                        wlog(db2, dn2);
                        for (si = 1; si < 9; si++) {
                            void *ssl = Gm_DynSlotPtr(ext, 13, si);
                            if (ssl && !IsBadReadPtr(ssl, 64)) {
                                int so = ((int *)ssl)[2];
                                float sx = ((float *)ssl)[3], sy = ((float *)ssl)[4], sz = ((float *)ssl)[5];
                                float sdx = sx - bx, sdy = sy - by, sdz = sz - bz;
                                dn2 = wsprintfA(db2, "[wob] slot%d obj=0x%X p=%d,%d,%d d2=%d\r\n", si, (unsigned)so, (int)sx, (int)sy, (int)sz, (int)(sdx*sdx+sdy*sdy+sdz*sdz));
                                wlog(db2, dn2);
                            }
                        }
                    }
                    wlog(lb2, n2);
                    if (o && gm_obj_vtable(o) == VTBL_GameLevel && g_SquareWobblyActivate) g_SquareWobblyActivate((void *)o, (void *)lb);
                        { static int arc = 0;
                        if (!IsBadReadPtr((void *)o, 0x1524) && (++arc % 60) == 0) {
                            char tb3[96]; int tn3;
                            tn3 = wsprintfA(tb3, "[wob] POST obj=0x%X riders=%d\r\n", (unsigned)o, *(int *)(o + 0x110C));
                            wlog(tb3, tn3);
                        } }
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_WAVY)) && my_strnicmp(nm, "N:WAVY", 6) == 0) {
                    int o = 0;
                    int via = 0;
                    char lb2[96]; int n2;
                    int da = 0, m8 = 0;
                    if (!IsBadReadPtr((void *)lb, 0x800)) { da = *(char *)((char *)lb + 0x1DA); m8 = *(char *)((char *)lb + 0x768); }
                    /* Exact-only (vanilla parity 2026-12-12): no exact = no
                     * drive. No proximity fallback. */
                    if (da || m8) { o = gm_exact_obj(board, ext, 13, bx, by, bz, 800.0f, 1); via = 3; }
                    /* Kind guard: skip on wrong kind, no re-resolve. via=4. */
                    if (o && gm_obj_vtable(o) != VTBL_Wavy) { o = 0; via = 4; }
                    n2 = wsprintfA(lb2, "[wob] WAVY obj=0x%X via=%d nd=%d da=%d m8=%d\r\n", (unsigned)o, via, Gm_DrawerCount(ext, 13), da, m8);
                    { static int stWob = 0;
                    if (o && !IsBadReadPtr((void *)o, 0x1524) && (++stWob % 120) == 0) {
                        char tb2[128]; int tn2;
                        tn2 = wsprintfA(tb2, "[wob] ST obj=0x%X tilt=%d,%d riders=%d\r\n", (unsigned)o, *(int *)(o + 0x10F0), *(int *)(o + 0x10F4), *(int *)(o + 0x110C));
                        wlog(tb2, tn2);
                    } }
                    wlog(lb2, n2);
                    if (o && gm_obj_vtable(o) == VTBL_Wavy && g_WavyActivate) g_WavyActivate((void *)o, (void *)lb);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ONROTATOR)) && my_strnicmp(nm, "N:ONROTATOR", 11) == 0) {
                    int o = 0;
                    int via = 0;
                    char lb2[80]; int n2;
                    if (*(char *)((char *)lb + 0x768)) { o = gm_exact_obj(board, ext, 15, bx, by, bz, 200.0f, 0); via = 3; if (!o) { o = gm_nearest_obj_bases(board, ext, g_base_ROTATOR, 1, bx, by, bz, 200.0f, 1); via = g_nearest_via; } }
                    n2 = wsprintfA(lb2, "[imp] ONROTATOR obj=0x%X via=%d\r\n", (unsigned)o, via);
                    wlog(lb2, n2);
                    if (o && g_RotatorAddBall) g_RotatorAddBall((void *)o, lb);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_ONGEAR)) && my_strnicmp(nm, "N:ONGEAR", 8) == 0) {
                    int o = 0;
                    int via = 0;
                    char lb2[80]; int n2;
                    if (*(char *)((char *)lb + 0x768)) { o = gm_exact_obj(board, ext, 15, bx, by, bz, 200.0f, 0); via = 3; if (!o) { o = gm_nearest_obj_bases(board, ext, g_base_GEAR, 2, bx, by, bz, 200.0f, 2); via = g_nearest_via; } }
                    n2 = wsprintfA(lb2, "[imp] ONGEAR obj=0x%X via=%d\r\n", (unsigned)o, via);
                    wlog(lb2, n2);
                    if (o && g_GearAddBall) g_GearAddBall((void *)o, lb);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_NEONPLATFORM)) && my_strnicmp(nm, "N:NEONPLATFORM", 14) == 0) {
                    int o = gm_exact_obj(board, ext, 15, bx, by, bz, 150.0f, 0);
                    int via = 3;
                    if (!o) { o = gm_nearest_obj(board, ext, 15, bx, by, bz, 150.0f); via = g_nearest_via; }
                    if (o || gm_throttle(8)) { char lb2[80]; int n2 = wsprintfA(lb2, "[neon] PLATFORM obj=0x%X via=%d\r\n", (unsigned)o, via); wlog(lb2, n2); }
                    if (o && g_NeonPlatformActivate) g_NeonPlatformActivate((void *)o);
                }
                if ((*(unsigned char *)((char *)ext + COLL_FLAG_SPEEDCYLINDER)) && my_stricmp(nm, "N:SPEEDCYLINDER") == 0) {
                    int o = gm_exact_obj(board, ext, 15, bx, by, bz, 150.0f, 0);
                    int via = 3;
                    if (!o) { o = gm_nearest_obj(board, ext, 15, bx, by, bz, 150.0f); via = g_nearest_via; }
                    /* Kind gate (Up 2026-12-12, same class as the Wobbly crash):
                     * family-15 mixes 11 kinds; only SpeedCylinder-kind owns the
                     * +0x10D4 sound position and the +0x1508/+0x808 writes. */
                    if (o && gm_obj_vtable(o) != VTBL_SpeedCylinder) { o = gm_kind_obj(board, ext, 15, bx, by, bz, 150.0f, VTBL_SpeedCylinder); via = o ? g_nearest_via : 4; }
                    if (o || gm_throttle(16)) { char lb2[80]; int n2 = wsprintfA(lb2, "[up] SPEEDCYL obj=0x%X via=%d\r\n", (unsigned)o, via); wlog(lb2, n2); }
                    if (o && gm_obj_vtable(o) == VTBL_SpeedCylinder && g_PendulumPlayCollisionSound) g_PendulumPlayCollisionSound((void *)o, lb);
                }
            }
        }
    }
    /* --- batch 8 end --- */
}
static void __attribute__((thiscall)) text_render_impl(void* t) { (void)t; }
static void __attribute__((thiscall)) ball_bump_impl(void* t, void* a, void* b) { (void)t; (void)a; (void)b; }
static void __attribute__((thiscall)) scene_end_impl(void* t)
{
    (void)t;
    { char lb[96]; int n = wsprintfA(lb, "[gm] scene_end epoch=%d board=0x%X\r\n",
        g_epoch + 1, (unsigned)gm_app_board()); wlog(lb, n); }
    g_epoch++; g_inCloseWindow = 1;
}
static void __attribute__((thiscall)) level_start_impl(void* t)
{
    (void)t;
    { char lb[96]; int n = wsprintfA(lb, "[gm] level_start epoch=%d board=0x%X\r\n",
        g_epoch + 1, (unsigned)gm_app_board()); wlog(lb, n); }
    g_epoch++; g_inCloseWindow = 0;
}

static void* g_vtable[17] = {
    (void*)sc_dtor,            /* [0] */
    (void*)get_mod_name,       /* [1] */
    (void*)get_author,         /* [2] */
    (void*)get_version,        /* [3] */
    (void*)get_contributors,   /* [4] */
    (void*)init_impl,          /* [5] */
    (void*)ball_update_impl,   /* [6] */
    (void*)render_apply_impl,  /* [7] */
    (void*)button_toggle_impl, /* [8] */
    (void*)slider_change_impl, /* [9] */
    (void*)cycle_change_impl,  /* [10] */
    (void*)game_update_impl,   /* [11] */
    (void*)event_collide_impl, /* [12] */
    (void*)text_render_impl,   /* [13] */
    (void*)ball_bump_impl,     /* [14] */
    (void*)scene_end_impl,     /* [15] */
    (void*)level_start_impl,   /* [16] */
};

__declspec(dllexport) HamsterballAPI* CreateModInstance(void) {
    void* obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void**)obj = g_vtable;
    *(void**)((char*)obj + 4) = NULL;
    return (HamsterballAPI*)obj;
}
