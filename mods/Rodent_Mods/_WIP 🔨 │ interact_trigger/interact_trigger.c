/*
 * interact_trigger v02 — E-key interact probe for hub world
 *
 * Concept: touching a platform named N:TRIGGER (S6 MeshBuffer name, prefix
 * match so N:TRIGGER1, N:TRIGGER2... all work) arms the trigger. Pressing E
 * (VK 0x45, rising edge) while armed toggles that platform white <-> its
 * original colors, and appends one line to interact_trigger.txt.
 * First whiten snapshots the original material rows; toggle restores them.
 *
 * Provenance (all patterns copied from shipping RodentRacer mods):
 *   - BASS proxy exports + load_real_bass + DllMain/CreateThread/Sleep(2000)
 *     from level_warp/warp_mod_v8.c (v8.5 DONE)
 *   - DCE 0x40C5D0 8B JMP stub + trampoline from ice_mod/portal_mod
 *     (MeshBuffer* = coll pair[1], name = *(MB+0x864))
 *   - Tick host 0x46C1F1 5B JMP (sig 5E 83 C4 08 C3) from warp_mod_v8.c
 *   - Board resolve App(0x5341E0)+0x220 profile +0x0C board, ball [board+0x2DE0]
 *   - Pause gate board+0x874, quit gate App+0x159, goal gate board+0xCD0
 *   - Material walk MB+0x24 count / MB+0x28 array, stride 0x50,
 *     diffuse RGBA +0x04, ambient RGBA +0x14 (ice_mod set_render_opacity)
 *   - Game-folder logs only, no MessageBox, no %TEMP%
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll interact_trigger.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ============================================================
 * Diagnostic logging — vsnprintf (supports %f, unlike wvsprintfA)
 * ============================================================ */

static char g_logPath[MAX_PATH] = "";
static char g_txtPath[MAX_PATH] = "";

static void diag_log(const char *msg) {
    if (g_logPath[0] == '\0') return;
    {
        HANDLE hFile = CreateFileA(g_logPath,
            FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            DWORD written;
            SetFilePointer(hFile, 0, NULL, FILE_END);
            WriteFile(hFile, msg, (DWORD)strlen(msg), &written, NULL);
            WriteFile(hFile, "\r\n", 2, &written, NULL);
            CloseHandle(hFile);
        }
    }
}

static void diag_logf(const char *fmt, ...) {
    char buf[512];
    va_list args;
    if (g_logPath[0] == '\0') return;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    diag_log(buf);
}

/* Trigger record: one line per E-press, game folder, append-only */
static void txt_record(const char *action, const char *name, DWORD mb, float bx, float by, float bz) {
    HANDLE hFile;
    char buf[256];
    int len;
    if (g_txtPath[0] == '\0') return;
    len = _snprintf(buf, sizeof(buf) - 1,
        "%s name=%s mb=0x%08X ball=(%.1f,%.1f,%.1f) tick=%u\r\n",
        action ? action : "ACTIVATE", name ? name : "?",
        (unsigned)mb, bx, by, bz, (unsigned)GetTickCount());
    if (len <= 0) return;
    buf[sizeof(buf) - 1] = 0;
    hFile = CreateFileA(g_txtPath,
        FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written;
        SetFilePointer(hFile, 0, NULL, FILE_END);
        WriteFile(hFile, buf, (DWORD)strlen(buf), &written, NULL);
        CloseHandle(hFile);
    }
}

/* ============================================================
 * BASS Proxy Exports (verbatim from warp_mod_v8.c)
 * ============================================================ */

static HMODULE g_hRealBass = NULL;

typedef int  (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d);
    return 1;
}

typedef int  (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
static BASS_MusicPlayEx_t real_BASS_MusicPlayEx = NULL;
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c);
    return 1;
}

typedef int  (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
static BASS_SetConfig_t real_BASS_SetConfig = NULL;
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}

typedef int  (__stdcall *BASS_Init_t)(int, DWORD, DWORD, DWORD, void*);
static BASS_Init_t real_BASS_Init = NULL;
__declspec(dllexport) int __stdcall BASS_Init(int a, DWORD b, DWORD c, DWORD d, void* e) {
    if (real_BASS_Init) return real_BASS_Init(a, b, c, d, e);
    return 1;
}

typedef int  (__stdcall *BASS_Free_t)(void);
static BASS_Free_t real_BASS_Free = NULL;
__declspec(dllexport) int __stdcall BASS_Free(void) {
    if (real_BASS_Free) return real_BASS_Free();
    return 1;
}

typedef int  (__stdcall *BASS_Start_t)(void);
static BASS_Start_t real_BASS_Start = NULL;
__declspec(dllexport) int __stdcall BASS_Start(void) {
    if (real_BASS_Start) return real_BASS_Start();
    return 1;
}

typedef int  (__stdcall *BASS_Stop_t)(void);
static BASS_Stop_t real_BASS_Stop = NULL;
__declspec(dllexport) int __stdcall BASS_Stop(void) {
    if (real_BASS_Stop) return real_BASS_Stop();
    return 1;
}

typedef int  (__stdcall *BASS_ErrorGetCode_t)(void);
static BASS_ErrorGetCode_t real_BASS_ErrorGetCode = NULL;
__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) {
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}

typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
static BASS_MusicLoad_t real_BASS_MusicLoad = NULL;
__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int a, void* b, DWORD c, DWORD d, DWORD e, DWORD f) {
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(a, b, c, d, e, f);
    return 0;
}

typedef int  (__stdcall *BASS_ChannelStop_t)(DWORD);
static BASS_ChannelStop_t real_BASS_ChannelStop = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD a) {
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(a);
    return 1;
}

/* Extra BASS stubs */
__declspec(dllexport) void __stdcall BASS_Pause(void) {}
__declspec(dllexport) void __stdcall BASS_SetVolume(DWORD a) { (void)a; }
__declspec(dllexport) DWORD __stdcall BASS_GetVolume(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_GetDevice(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_SetDevice(DWORD a) { (void)a; return 1; }
__declspec(dllexport) void __stdcall BASS_GetInfo(void *a) { (void)a; }
__declspec(dllexport) int __stdcall BASS_Update(DWORD a) { (void)a; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_StreamCreateFile(void *a, void *b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleLoad(int a, void *b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelPlay(DWORD a, BOOL b) { (void)a;(void)b; return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelSetAttribute(DWORD a, DWORD b, float c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelGetAttribute(DWORD a, DWORD b, float *c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetData(DWORD a, void *b, DWORD c) { (void)a;(void)b;(void)c; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetLevel(DWORD a) { (void)a; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelSetPosition(DWORD a, void *b, DWORD c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetPosition(DWORD a, DWORD b) { (void)a;(void)b; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelIsActive(DWORD a) { (void)a; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelRemoveSync(DWORD a, DWORD b) { (void)a;(void)b; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelSetSync(DWORD a, DWORD b, DWORD c, void *d, void *e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleCreate(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleGetChannel(DWORD a, BOOL b) { (void)a;(void)b; return 0; }

static void load_real_bass(void)
{
    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (g_hRealBass == NULL) {
        char path[MAX_PATH];
        HMODULE hSelf = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                          | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCSTR)&load_real_bass, &hSelf);
        if (hSelf && GetModuleFileNameA(hSelf, path, MAX_PATH)) {
            char *p = strrchr(path, '\\');
            if (p) { strcpy(p + 1, "bass_real.dll"); g_hRealBass = LoadLibraryA(path); }
        }
    }
    if (g_hRealBass) {
        real_BASS_ChannelSetAttributes = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
        real_BASS_MusicPlayEx          = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
        real_BASS_SetConfig             = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig");
        real_BASS_Init                  = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init");
        real_BASS_Free                  = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free");
        real_BASS_Start                 = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start");
        real_BASS_Stop                  = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop");
        real_BASS_ErrorGetCode          = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
        real_BASS_MusicLoad             = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
        real_BASS_ChannelStop            = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    }
}

/* ============================================================
 * Offsets (Ghidra-verified, same as warp_mod_v8 / ice_mod)
 * ============================================================ */

#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_GOAL_REACHED   0xCD0
#define BOARD_PAUSED_FLAG    0x874
#define BOARD_BALLDATA       0x2DE0

#define BALL_POS_X           0x164
#define BALL_POS_Y           0x168
#define BALL_POS_Z           0x16C
#define BALL_DEATH_PENDING   0x2E9

#define HOOK_DCE             0x0040C5D0
#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        0x0046C1F6

#define VK_E                 0x45
#define TOUCH_WINDOW_MS      1500
#define COOLDOWN_MS          2000
#define MAX_TRIGS            16

/* ============================================================
 * State — per-platform color memory
 * ============================================================ */

typedef struct {
    DWORD mb;          /* MeshBuffer* (valid for current board only) */
    DWORD matCount;
    float *saved;      /* malloc'd copy of original rows (matCount * 0x50) */
    int white;         /* 1 = currently showing white */
} TrigEntry;

static TrigEntry g_trigs[MAX_TRIGS];
static DWORD g_lastBoard = 0;

static DWORD g_triggerMb = 0;        /* MeshBuffer* of last N:TRIGGER touch */
static DWORD g_touchMs = 0;          /* GetTickCount() at last touch */
static DWORD g_cooldownUntil = 0;
static int   g_ePrev = 0;

/* ============================================================
 * Helpers
 * ============================================================ */

static int is_valid_ptr(DWORD p) {
    return p && p >= 0x10000;
}

static int GetApp(void) {
    if (IsBadReadPtr((void*)APP_PTR, 4)) return 0;
    return *(int*)APP_PTR;
}

/* Validate one MeshBuffer's material table. Layout from ice_mod:
 * MB+0x24 count, MB+0x28 float array, stride 0x50,
 * diffuse RGBA at +0x04, ambient RGBA at +0x14. */
static int trig_mats(DWORD mb, DWORD *countOut, float **matsOut) {
    DWORD matCount;
    float *mats;
    if (!is_valid_ptr(mb)) return 0;
    if (IsBadReadPtr((void*)(mb + 0x28), 4)) return 0;
    matCount = *(DWORD*)((char*)mb + 0x24);
    mats = *(float**)((char*)mb + 0x28);
    if (!mats || matCount == 0 || matCount > 1024) return 0;
    if (IsBadReadPtr((void*)mats, matCount * 0x50)) return 0;
    *countOut = matCount;
    *matsOut = mats;
    return 1;
}

static TrigEntry *trig_find(DWORD mb) {
    int i;
    for (i = 0; i < MAX_TRIGS; i++)
        if (g_trigs[i].mb == mb) return &g_trigs[i];
    return NULL;
}

/* First touch of a platform: snapshot original rows (own heap). */
static TrigEntry *trig_get(DWORD mb) {
    TrigEntry *e = trig_find(mb);
    DWORD matCount;
    float *mats;
    int i;
    if (e) return e;
    if (!trig_mats(mb, &matCount, &mats)) return NULL;
    for (i = 0; i < MAX_TRIGS; i++) {
        if (g_trigs[i].mb == 0) {
            e = &g_trigs[i];
            e->saved = (float*)malloc(matCount * 0x50);
            if (!e->saved) return NULL;
            memcpy(e->saved, mats, matCount * 0x50);
            e->mb = mb;
            e->matCount = matCount;
            e->white = 0;
            diag_logf("snapshot: mb=0x%08X mats=%u dif0=(%.2f,%.2f,%.2f)",
                (unsigned)mb, (unsigned)matCount, mats[1], mats[2], mats[3]);
            return e;
        }
    }
    return NULL;  /* table full: refuse rather than whiten blind */
}

static void trig_whiten(TrigEntry *e) {
    DWORD matCount;
    float *mats;
    DWORD j;
    if (!e || !trig_mats(e->mb, &matCount, &mats)) return;
    if (matCount != e->matCount) return;  /* layout changed: don't touch */
    for (j = 0; j < matCount; j++) {
        float *m = mats + j * (0x50 / 4);
        if (IsBadReadPtr((void*)m, 0x50)) continue;
        m[1] = 1.0f; m[2] = 1.0f; m[3] = 1.0f;   /* diffuse RGB */
        m[5] = 1.0f; m[6] = 1.0f; m[7] = 1.0f;   /* ambient RGB */
    }
    e->white = 1;
}

static void trig_restore(TrigEntry *e) {
    DWORD matCount;
    float *mats;
    if (!e || !e->saved) return;
    if (!trig_mats(e->mb, &matCount, &mats)) return;
    if (matCount != e->matCount) return;
    memcpy(mats, e->saved, matCount * 0x50);
    e->white = 0;
}

/* Board changed (warp / level load) = new MeshBuffers: drop snapshots. */
static void trig_reset_board(DWORD board) {
    int i;
    if (board == g_lastBoard) return;
    for (i = 0; i < MAX_TRIGS; i++) {
        if (g_trigs[i].saved) { free(g_trigs[i].saved); g_trigs[i].saved = NULL; }
        g_trigs[i].mb = 0;
        g_trigs[i].matCount = 0;
        g_trigs[i].white = 0;
    }
    g_triggerMb = 0;
    g_lastBoard = board;
}

/* ============================================================
 * DCE handler — arms on N:TRIGGER touch
 * DCE is __thiscall: ECX=board, stack [ball, collEntry], RET 0x8
 * ============================================================ */

void __cdecl dce_handler(DWORD board, DWORD ball, DWORD collEntry) {
    DWORD *pair;
    DWORD mb;
    DWORD namePtr;
    const char *name;
    (void)board;
    if (!is_valid_ptr(ball)) return;
    if (IsBadReadPtr((void*)ball, 0x300)) return;
    if (!collEntry) return;
    pair = (DWORD*)collEntry;
    if (IsBadReadPtr((void*)pair, 8)) return;
    mb = pair[1];
    if (!is_valid_ptr(mb)) return;
    if (IsBadReadPtr((void*)(mb + 0x864), 4)) return;
    namePtr = *(DWORD*)((BYTE*)mb + 0x864);
    if (!namePtr || IsBadReadPtr((void*)namePtr, 1)) return;
    name = (const char*)namePtr;
    if (!name[0]) return;
    if (_strnicmp(name, "N:TRIGGER", 9) != 0) return;
    g_triggerMb = mb;
    g_touchMs = GetTickCount();
}

/* ============================================================
 * Tick handler — E edge + toggle + record
 * ============================================================ */

static void tick_handler(void) {
    int app, profile, board, ballData, ball;
    int eDown, eEdge;
    DWORD now;
    float bx, by, bz;
    DWORD namePtr;
    const char *tname;
    TrigEntry *entry;

    app = GetApp();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)app + APP_QUIT_FLAG) != 0) return;  /* exiting */

    profile = 0;
    if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4))
        profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!is_valid_ptr((DWORD)profile)) return;

    board = 0;
    if (!IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4))
        board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!is_valid_ptr((DWORD)board)) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG)) != 0) return;  /* paused */
    if (IsBadReadPtr((void*)(board + BOARD_GOAL_REACHED), 1)) return;
    if (*((char*)board + BOARD_GOAL_REACHED) != 0) return;

    trig_reset_board((DWORD)board);

    if (IsBadReadPtr((void*)(board + BOARD_BALLDATA), 4)) return;
    ballData = *(int*)((char*)board + BOARD_BALLDATA);
    if (!is_valid_ptr((DWORD)ballData)) return;
    if (IsBadReadPtr((void*)ballData, 4)) return;
    ball = *(int*)ballData;
    if (!is_valid_ptr((DWORD)ball)) return;
    if (IsBadReadPtr((void*)ball, 0x300)) return;
    if (*((char*)ball + BALL_DEATH_PENDING) != 0) return;

    eDown = (GetAsyncKeyState(VK_E) & 0x8000) != 0;
    eEdge = eDown && !g_ePrev;
    g_ePrev = eDown;
    if (!eEdge) return;

    now = GetTickCount();
    bx = *(float*)((char*)ball + BALL_POS_X);
    by = *(float*)((char*)ball + BALL_POS_Y);
    bz = *(float*)((char*)ball + BALL_POS_Z);

    if (!is_valid_ptr(g_triggerMb) || (now - g_touchMs) > TOUCH_WINDOW_MS) {
        diag_logf("E pressed but not touching (ms since touch=%u)",
            (unsigned)(g_triggerMb ? (now - g_touchMs) : 0xFFFFFFFF));
        return;
    }
    if (now < g_cooldownUntil) return;
    g_cooldownUntil = now + COOLDOWN_MS;

    namePtr = 0;
    if (!IsBadReadPtr((void*)(g_triggerMb + 0x864), 4))
        namePtr = *(DWORD*)((BYTE*)g_triggerMb + 0x864);
    tname = "N:TRIGGER";
    if (namePtr && !IsBadReadPtr((void*)namePtr, 10))
        tname = (const char*)namePtr;

    entry = trig_get(g_triggerMb);
    if (!entry) {
        diag_logf("E: no slot for mb=0x%08X (table full or bad mats)", (unsigned)g_triggerMb);
        return;
    }
    if (entry->white) {
        trig_restore(entry);
        txt_record("DEACTIVATE", tname, g_triggerMb, bx, by, bz);
        diag_logf("RESTORE mb=0x%08X ball=(%.1f,%.1f,%.1f)", (unsigned)g_triggerMb, bx, by, bz);
    } else {
        trig_whiten(entry);
        txt_record("ACTIVATE", tname, g_triggerMb, bx, by, bz);
        diag_logf("INTERACT mb=0x%08X ball=(%.1f,%.1f,%.1f)", (unsigned)g_triggerMb, bx, by, bz);
    }
}

/* ============================================================
 * Raw byte stubs (portal/ice + warp patterns)
 * ============================================================ */

static BYTE *g_dce_stub = NULL;
static BYTE g_dce_original[8];
static void *g_dce_trampoline = NULL;
static BYTE *g_tick_cave = NULL;

static BYTE *alloc_exec(int size) {
    return (BYTE*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
}

static void patch_bytes(DWORD addr, BYTE *buf, int len) {
    DWORD oldProt;
    VirtualProtect((void*)addr, len, PAGE_EXECUTE_READWRITE, &oldProt);
    memcpy((void*)addr, buf, len);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, len);
    VirtualProtect((void*)addr, len, oldProt, &oldProt);
}

static void build_dce_hook(void) {
    memcpy(g_dce_original, (void*)HOOK_DCE, 8);
    g_dce_trampoline = alloc_exec(16);
    if (!g_dce_trampoline) return;
    memcpy(g_dce_trampoline, g_dce_original, 8);
    ((BYTE*)g_dce_trampoline)[8] = 0xE9;
    *(DWORD*)((BYTE*)g_dce_trampoline + 9) =
        (DWORD)(HOOK_DCE + 8) - (DWORD)((BYTE*)g_dce_trampoline + 13);

    /* At DCE entry: ECX=board, [ESP+4]=ball, [ESP+8]=coll, RET 0x8.
     * After pushad+pushfd (36B): ball@ESP+0x28, coll@ESP+0x2C. */
    g_dce_stub = alloc_exec(64);
    if (!g_dce_stub) return;
    {
        int i = 0;
        BYTE *c = g_dce_stub;
        c[i++] = 0x60;                                   /* pushad */
        c[i++] = 0x9C;                                   /* pushfd */
        c[i++] = 0xFF; c[i++] = 0x74; c[i++] = 0x24; c[i++] = 0x2C;
        c[i++] = 0xFF; c[i++] = 0x74; c[i++] = 0x24; c[i++] = 0x2C;
        c[i++] = 0x51;                                   /* push ecx (board) */
        c[i++] = 0xE8;                                   /* call dce_handler */
        *(DWORD*)(c + i) = (DWORD)&dce_handler - (DWORD)(c + i + 4);
        i += 4;
        c[i++] = 0x83; c[i++] = 0xC4; c[i++] = 0x0C;     /* add esp,12 */
        c[i++] = 0x9D;                                   /* popfd */
        c[i++] = 0x61;                                   /* popad */
        c[i++] = 0xB8;                                   /* mov eax, trampoline */
        *(DWORD*)(c + i) = (DWORD)g_dce_trampoline;
        i += 4;
        c[i++] = 0xFF; c[i++] = 0xE0;                    /* jmp eax */

        {
            BYTE patch[8];
            patch[0] = 0xE9;
            *(DWORD*)(patch + 1) = (DWORD)g_dce_stub - HOOK_DCE - 5;
            patch[5] = 0x90; patch[6] = 0x90; patch[7] = 0x90;
            patch_bytes(HOOK_DCE, patch, 8);
            diag_log("HOOK: DCE N:TRIGGER installed");
        }
    }
}

static void build_tick_hook(void) {
    static const BYTE expect[5] = { 0x5E, 0x83, 0xC4, 0x08, 0xC3 };
    if (memcmp((const void*)HOOK_TICK, expect, 5) != 0) {
        diag_log("HOOK: tick epilogue bytes mismatch - skipped (safe)");
        return;
    }
    g_tick_cave = alloc_exec(64);
    if (!g_tick_cave) return;
    {
        int i = 0;
        BYTE *c = g_tick_cave;
        c[i++] = 0x60;                                   /* pushad */
        c[i++] = 0x9C;                                   /* pushfd */
        c[i++] = 0xB8;                                   /* mov eax, tick_handler */
        *(DWORD*)(c + i) = (DWORD)&tick_handler; i += 4;
        c[i++] = 0xFF; c[i++] = 0xD0;                    /* call eax */
        c[i++] = 0x9D;                                   /* popfd */
        c[i++] = 0x61;                                   /* popad */
        memcpy(c + i, expect, 5); i += 5;                /* re-emit epilogue */
        c[i++] = 0xE9;                                   /* jmp back */
        *(DWORD*)(c + i) = HOOK_TICK_RET - (DWORD)(c + i + 4);

        {
            BYTE patch[5];
            patch[0] = 0xE9;
            *(DWORD*)(patch + 1) = (DWORD)g_tick_cave - HOOK_TICK - 5;
            patch_bytes(HOOK_TICK, patch, 5);
            diag_log("HOOK: tick epilogue installed");
        }
    }
}

static void restore_hooks(void) {
    if (g_dce_stub) patch_bytes(HOOK_DCE, g_dce_original, 8);
    {
        static const BYTE expect[5] = { 0x5E, 0x83, 0xC4, 0x08, 0xC3 };
        patch_bytes(HOOK_TICK, (BYTE*)expect, 5);
    }
}

/* ============================================================
 * Init thread + DllMain
 * ============================================================ */

static DWORD WINAPI InitThread(LPVOID param) {
    (void)param;
    Sleep(2000);
    build_dce_hook();
    build_tick_hook();
    diag_log("[interact_trigger v02] hooks installed. Touch N:TRIGGER + E toggles.");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID lpReserved) {
    (void)lpReserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hInst);
        {
            char mod_path[MAX_PATH];
            if (GetModuleFileNameA(hInst, mod_path, MAX_PATH)) {
                char *p = strrchr(mod_path, '\\');
                if (p) {
                    strcpy(p + 1, "interact_trigger.log");
                    strncpy(g_logPath, mod_path, MAX_PATH - 1);
                    strcpy(p + 1, "interact_trigger.txt");
                    strncpy(g_txtPath, mod_path, MAX_PATH - 1);
                }
            }
        }
        diag_log("=== INTERACT_TRIGGER v02 LOADED ===");
        diag_log("INIT log=interact_trigger.log txt=interact_trigger.txt");
        load_real_bass();
        diag_logf("bass_real.dll handle: 0x%08X", (unsigned)g_hRealBass);
        CreateThread(NULL, 0, InitThread, NULL, 0, NULL);
        break;
    case DLL_PROCESS_DETACH:
        restore_hooks();
        break;
    }
    return TRUE;
}
