/* hub_banner v01 — RodentRacer hub testing: custom banner text on X keypress.
 *
 * BASS proxy v3 lazy loader + tick host 0x46C1F1 5B JMP sig 5E 83 C4 08 C3
 * (verify-or-skip), board resolve App 0x5341E0 +0x220 profile +0x0C board,
 * pause gate board+0x874, quit gate App+0x159, game-folder logs only.
 *
 * Behavior: X key (VK 0x58) edge-triggered poll in the tick hook (main
 *   thread, no background thread). On each fresh X press:
 *     - re-read banner_text.txt next to the DLL (single line
 *       `Text: <whatever>`; tolerant: `Text:` prefix stripped
 *       case-insensitively, newline trimmed; missing file -> auto-created
 *       with `Text: HUB TEST` and used),
 *     - copy into a mod-owned static char buffer (256B, always
 *       NUL-terminated, truncated),
 *     - save the native board+0x29B4 pointer once per board,
 *     - point board+0x29B4 at the mod buffer (VirtualProtect writes),
 *     - set board+0x29B8 = 800 to re-run the banner sweep natively
 *       (~160 ticks ~3s, fades natively).
 * Gates: only when paused == 0, quit == 0, board valid.
 * Throttle: edge only — holding X never retriggers.
 * Log: hub_banner.log in the game dir (INIT line, per-press BANNER line
 *   with text + board, per-board native pointer save line).
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_banner.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
 *
 * Install:
 *   Rename original bass.dll to bass_real.dll, put this bass.dll (plus
 *   banner_text.txt) in the game folder.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* ---- BASS types ---- */
typedef unsigned long long QWORD;
typedef DWORD HSTREAM;
typedef DWORD HMUSIC;
typedef DWORD HFX;

/* ---- Game addresses ---- */
#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_PAUSED_FLAG    0x874
#define BOARD_BANNER_TEXT    0x29B4   /* DWORD pointer to level-name string */
#define BOARD_BANNER_LIFE    0x29B8   /* int banner life 800 -> -800 */

#define BANNER_LIFE_RESTART  800
#define BANNER_BUF_SIZE      256

/* Tick host: epilogue sig 5E 83 C4 08 C3 (pop esi / add esp,8 / ret) */
#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        (HOOK_TICK + 5)

/* X key */
#define VK_BANNER            0x58

/* ================================================================ */
/* BASS PROXY (v3 lazy loader, portal_mod pattern)                   */
/* ================================================================ */

static HMODULE g_hRealBass = NULL;

static BOOL (__stdcall *real_BASS_Init)(int, int, DWORD, HWND, const void*);
static void (__stdcall *real_BASS_Free)(void);
static HSTREAM (__stdcall *real_BASS_StreamCreateFile)(BOOL, const void*, QWORD, QWORD, DWORD);
static BOOL (__stdcall *real_BASS_StreamFree)(HSTREAM);
static HMUSIC (__stdcall *real_BASS_MusicLoad)(BOOL, const void*, DWORD, DWORD, DWORD, DWORD);
static BOOL (__stdcall *real_BASS_MusicFree)(HMUSIC);
static BOOL (__stdcall *real_BASS_ChannelSetAttributes)(DWORD, int, float, int);
static BOOL (__stdcall *real_BASS_MusicPlayEx)(DWORD, DWORD, int, DWORD);
static DWORD (__stdcall *real_BASS_ChannelGetData)(DWORD, void*, DWORD);
static HFX (__stdcall *real_BASS_ChannelSetFX)(DWORD, DWORD, int);
static void (__stdcall *real_BASS_Start)(void);
static void (__stdcall *real_BASS_Stop)(void);
static int  (__stdcall *real_BASS_SetConfig)(DWORD, DWORD);
static int  (__stdcall *real_BASS_ErrorGetCode)(void);
static int  (__stdcall *real_BASS_ChannelStop)(DWORD);

BOOL __stdcall BASS_Init(int device, int freq, DWORD flags, HWND win, const void *dsguid) {
    if (real_BASS_Init) return real_BASS_Init(device, freq, flags, win, dsguid);
    return FALSE;
}
void __stdcall BASS_Free(void) {
    if (real_BASS_Free) real_BASS_Free();
}
HSTREAM __stdcall BASS_StreamCreateFile(BOOL mem, const void *file, QWORD offset, QWORD length, DWORD flags) {
    if (real_BASS_StreamCreateFile) return real_BASS_StreamCreateFile(mem, file, offset, length, flags);
    return 0;
}
BOOL __stdcall BASS_StreamFree(HSTREAM handle) {
    if (real_BASS_StreamFree) return real_BASS_StreamFree(handle);
    return FALSE;
}
HMUSIC __stdcall BASS_MusicLoad(BOOL mem, const void *file, DWORD offset, DWORD length, DWORD flags, DWORD freq) {
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(mem, file, offset, length, flags, freq);
    return (HMUSIC)1;
}
BOOL __stdcall BASS_MusicFree(HMUSIC handle) {
    if (real_BASS_MusicFree) return real_BASS_MusicFree(handle);
    return FALSE;
}
BOOL __stdcall BASS_ChannelSetAttributes(DWORD handle, int freq, float volume, int pan) {
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(handle, freq, volume, pan);
    return FALSE;
}
BOOL __stdcall BASS_MusicPlayEx(DWORD handle, DWORD flags, DWORD freq, BOOL ramp) {
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(handle, flags, (int)freq, ramp);
    return TRUE;
}
DWORD __stdcall BASS_ChannelGetData(DWORD handle, void *buffer, DWORD length) {
    if (real_BASS_ChannelGetData) return real_BASS_ChannelGetData(handle, buffer, length);
    return 0;
}
HFX __stdcall BASS_ChannelSetFX(DWORD handle, DWORD type, int priority) {
    if (real_BASS_ChannelSetFX) return real_BASS_ChannelSetFX(handle, type, priority);
    return 0;
}
void __stdcall BASS_Start(void) {
    if (real_BASS_Start) real_BASS_Start();
}
void __stdcall BASS_Stop(void) {
    if (real_BASS_Stop) real_BASS_Stop();
}
int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}
int __stdcall BASS_ErrorGetCode(void) {
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}
int __stdcall BASS_ChannelStop(DWORD handle) {
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(handle);
    return 1;
}

static void load_real_bass(void) {
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    char *p = strrchr(path, '\\');
    if (p) strcpy(p + 1, "bass_real.dll");
    else strcpy(path, "bass_real.dll");
    g_hRealBass = LoadLibraryA(path);
    if (!g_hRealBass) return;
    real_BASS_Init            = (void*)GetProcAddress(g_hRealBass, "BASS_Init");
    real_BASS_Free           = (void*)GetProcAddress(g_hRealBass, "BASS_Free");
    real_BASS_StreamCreateFile = (void*)GetProcAddress(g_hRealBass, "BASS_StreamCreateFile");
    real_BASS_StreamFree     = (void*)GetProcAddress(g_hRealBass, "BASS_StreamFree");
    real_BASS_MusicLoad       = (void*)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
    real_BASS_MusicFree       = (void*)GetProcAddress(g_hRealBass, "BASS_MusicFree");
    real_BASS_ChannelSetAttributes = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
    real_BASS_MusicPlayEx      = (void*)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
    real_BASS_ChannelGetData  = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelGetData");
    real_BASS_ChannelSetFX    = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetFX");
    real_BASS_Start           = (void*)GetProcAddress(g_hRealBass, "BASS_Start");
    real_BASS_Stop            = (void*)GetProcAddress(g_hRealBass, "BASS_Stop");
    real_BASS_SetConfig       = (void*)GetProcAddress(g_hRealBass, "BASS_SetConfig");
    real_BASS_ErrorGetCode    = (void*)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
    real_BASS_ChannelStop     = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    if (!real_BASS_ChannelSetAttributes) {
        real_BASS_ChannelSetAttributes = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttribute");
    }
}

/* ================================================================ */
/* LOGGING (game folder only)                                        */
/* ================================================================ */

static char g_modDir[MAX_PATH] = { 0 };

static void log_path(char *out, const char *leaf) {
    if (g_modDir[0]) {
        strncpy(out, g_modDir, MAX_PATH - 1);
        strncat(out, "\\", MAX_PATH - strlen(out) - 1);
        strncat(out, leaf, MAX_PATH - strlen(out) - 1);
    } else {
        strncpy(out, leaf, MAX_PATH - 1);
    }
}

static void diag_logf(const char *fmt, ...) {
    char path[MAX_PATH], line[768];
    va_list ap;
    FILE *f;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_path(path, "hub_banner.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

/* ================================================================ */
/* BANNER TEXT: banner_text.txt  ("Text: <whatever>")                */
/* ================================================================ */

static char g_banner[BANNER_BUF_SIZE] = { 0 };
static DWORD g_savedBoard = 0;   /* board whose native pointer we saved */
static DWORD g_nativePtr = 0;    /* native board+0x29B4 value */

/* Read banner_text.txt into g_banner (always NUL-terminated, truncated).
 * Returns 1 on success. Missing file -> auto-create with default, use it. */
static int read_banner_text(void) {
    char path[MAX_PATH], line[1024];
    FILE *f;
    char *text;
    size_t n;
    log_path(path, "banner_text.txt");
    f = fopen(path, "r");
    if (!f) {
        /* Missing -> auto-create with default and use it. */
        strncpy(g_banner, "HUB TEST", sizeof(g_banner) - 1);
        g_banner[sizeof(g_banner) - 1] = 0;
        f = fopen(path, "w");
        if (f) { fprintf(f, "Text: HUB TEST\n"); fclose(f); }
        return 1;
    }
    if (!fgets(line, sizeof(line), f)) {
        fclose(f);
        g_banner[0] = 0;
        return 1;
    }
    fclose(f);
    /* Strip trailing CR/LF. */
    n = strlen(line);
    while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n'))
        line[--n] = 0;
    text = line;
    /* Tolerant: strip `Text:` prefix case-insensitively. */
    if (_strnicmp(text, "Text:", 5) == 0)
        text += 5;
    /* Trim surrounding spaces/tabs. */
    while (*text == ' ' || *text == '\t') text++;
    n = strlen(text);
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t'))
        text[--n] = 0;
    strncpy(g_banner, text, sizeof(g_banner) - 1);
    g_banner[sizeof(g_banner) - 1] = 0;
    return 1;
}

/* ================================================================ */
/* TICK HANDLER: X edge -> banner                                    */
/* ================================================================ */

static int g_prevXDown = 0;   /* X key state last tick (edge detect) */

static void fire_banner(DWORD board) {
    DWORD oldProt;
    if (IsBadReadPtr((void*)(board + BOARD_BANNER_TEXT), 8))
        return;
    /* Save the native pointer once per board. */
    if (board != g_savedBoard) {
        g_nativePtr = *(DWORD*)(board + BOARD_BANNER_TEXT);
        g_savedBoard = board;
        diag_logf("SAVE board=%08X native_ptr=%08X", board, g_nativePtr);
    }
    read_banner_text();
    if (IsBadWritePtr((void*)(board + BOARD_BANNER_TEXT), 8))
        return;
    VirtualProtect((void*)(board + BOARD_BANNER_TEXT), 8,
                   PAGE_READWRITE, &oldProt);
    *(DWORD*)(board + BOARD_BANNER_TEXT) = (DWORD)g_banner;
    *(int*)(board + BOARD_BANNER_LIFE) = BANNER_LIFE_RESTART;
    VirtualProtect((void*)(board + BOARD_BANNER_TEXT), 8,
                   oldProt, &oldProt);
    diag_logf("BANNER board=%08X text=\"%s\"", board, g_banner);
}

static void tick_handler(void) {
    DWORD app, profile, board;
    int xDown;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;          /* quit gate */

    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;
    if (board < 0x10000) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)) return;
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;    /* pause gate */

    /* X key edge-triggered poll (main thread): fresh press only. */
    xDown = (GetAsyncKeyState(VK_BANNER) & 0x8000) != 0;
    if (xDown && !g_prevXDown)
        fire_banner(board);
    g_prevXDown = xDown;
}

/* ================================================================ */
/* TICK HOOK (hub_return pattern: 5B JMP + cave + sig replay)        */
/* ================================================================ */

static BYTE *g_tick_cave = NULL;

static BYTE *alloc_exec(int size) {
    return (BYTE*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE,
                               PAGE_EXECUTE_READWRITE);
}

static void patch_bytes(DWORD addr, BYTE *buf, int len) {
    DWORD oldProt;
    VirtualProtect((void*)addr, len, PAGE_EXECUTE_READWRITE, &oldProt);
    memcpy((void*)addr, buf, len);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, len);
    VirtualProtect((void*)addr, len, oldProt, &oldProt);
}

static void build_tick_hook(void) {
    static const BYTE expect[5] = { 0x5E, 0x83, 0xC4, 0x08, 0xC3 };
    BYTE *c;
    int i;
    if (memcmp((const void*)HOOK_TICK, expect, 5) != 0) {
        diag_logf("HOOK: tick bytes mismatch - skipped (safe)");
        return;
    }
    c = alloc_exec(64);
    g_tick_cave = c;
    if (!c) return;
    i = 0;
    c[i++] = 0x60;   /* pushad */
    c[i++] = 0x9C;   /* pushfd */
    c[i++] = 0xB8;   /* mov eax, tick_handler */
    *(DWORD*)(c + i) = (DWORD)&tick_handler; i += 4;
    c[i++] = 0xFF; c[i++] = 0xD0;   /* call eax */
    c[i++] = 0x9D;   /* popfd */
    c[i++] = 0x61;   /* popad */
    memcpy(c + i, expect, 5); i += 5;   /* replay stolen bytes */
    c[i++] = 0xE9;   /* jmp back */
    *(DWORD*)(c + i) = HOOK_TICK_RET - (DWORD)(c + i + 4);
    {
        BYTE patch[5];
        patch[0] = 0xE9;   /* jmp cave */
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_TICK - 5;
        patch_bytes(HOOK_TICK, patch, 5);
        diag_logf("HOOK: tick epilogue installed");
    }
}

/* ================================================================ */
/* INIT THREAD + DLLMAIN                                             */
/* ================================================================ */

static DWORD WINAPI init_thread(LPVOID unused) {
    (void)unused;
    Sleep(2000);
    {
        char path[MAX_PATH], *s;
        GetModuleFileNameA(NULL, path, MAX_PATH);
        s = strrchr(path, '\\');
        if (s) *s = 0;
        strncpy(g_modDir, path, MAX_PATH - 1);
    }
    diag_logf("=== HUB_BANNER v01 LOADED ===");
    build_tick_hook();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res) {
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        load_real_bass();
        CreateThread(NULL, 0, init_thread, NULL, 0, NULL);
    }
    return TRUE;
}
