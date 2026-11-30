/* size_carry v01 — ball-size permanence carrier for the hub world.
 *
 * If the ball finishes a level shrunken (or grown), the next race starts
 * at that same size instead of the default. Save-at-goal, restore-at-spawn.
 *
 * Mechanism:
 *   - One global float: the carried radius (0 = none yet).
 *   - Goal edge (board+0xCD0 0->1): snapshot ball+0x284 (sanity 1..100).
 *   - New board (board ptr change): on first live tick, write the saved
 *     radius back to ball+0x284. Render follows radius (half_size proof).
 *   - Respawn edge (death 1->0): re-arm restore (respawn resets size).
 *   - Per-board flags reset on board change; the carried float never does.
 *
 * Proven patterns only:
 *   - BASS proxy + DllMain/CreateThread/Sleep(2000) (portal/ice)
 *   - Tick host 0x46C1F1 5B JMP (sig 5E 83 C4 08 C3) from warp_mod_v8.c
 *   - Board resolve App(0x5341E0)+0x220 profile +0x0C board, ball [board+0x2DE0]
 *   - Pause gate board+0x874, quit gate App+0x159, goal gate board+0xCD0
 *   - Radius ball+0x284 (26.0 normal, 13.0 half — half_size_all)
 *   - Death gate ball+0x2E9
 *   - Game-folder logs only, no MessageBox, no %TEMP%.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_GOAL_REACHED   0xCD0
#define BOARD_PAUSED_FLAG    0x874
#define BOARD_BALLDATA       0x2DE0

#define BALL_RADIUS          0x284
#define BALL_DEATH_PENDING   0x2E9

#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        (HOOK_TICK + 5)

#define RADIUS_MIN           1.0f
#define RADIUS_MAX           100.0f

static HMODULE g_bassReal = NULL;
static char g_modDir[MAX_PATH] = { 0 };

static float g_savedRadius = 0.0f;   /* 0 = nothing carried yet */
static int g_armed = 0;              /* goal seen: carry into next board */
static DWORD g_lastBoard = 0;
static int g_restored = 0;
static int g_prevGoal = 0;
static int g_prevDeath = 0;
static int g_menuTicks = 0;          /* continuous board-absent/menu ticks */
#define MENU_DWELL_CLEAR   5400      /* 90s at 60fps: quit backstop */

static BYTE *g_tick_cave = NULL;
static BYTE *g_backStub = NULL;
static BYTE g_backOrig[5];

/* Forward: quitting from the pause menu zeroes the carry immediately.
 * Fires on BACK selection (shared menu slot16 body at HOOK_BACK);
 * gated on a paused race board so BACK anywhere else is harmless. */
#define HOOK_BACK            0x0042E621   /* push 0x8BC in BACK-match body */

static void diag_logf(const char *fmt, ...);
static void txt_record(const char *tag, float radius);

static void quit_reset(void) {
    if (g_savedRadius != 0.0f || g_armed) {
        g_savedRadius = 0.0f;
        g_armed = 0;
        diag_logf("REVERT quit/reset (size back to normal)");
        txt_record("REVERT", 26.0f);
    }
}

static void back_handler(void) {
    DWORD app, profile, board;
    app = *(DWORD*)APP_PTR;
    if (!app) return;
    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    if (!profile) return;
    board = *(DWORD*)(profile + PROFILE_BOARD_PTR);
    if (!board || board < 0x10000) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)) return;
    if (!*((BYTE*)board + BOARD_PAUSED_FLAG)) return;  /* only mid-pause */
    quit_reset();
}

/* ---- logging (game folder only) ---- */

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
    char path[MAX_PATH], line[512];
    va_list ap;
    FILE *f;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_path(path, "size_carry.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

static void txt_record(const char *tag, float radius) {
    char path[MAX_PATH];
    FILE *f;
    log_path(path, "size_carry.txt");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s radius=%.2f\n", tag, radius); fclose(f); }
}

/* ---- tick ---- */

static void tick_handler(void) {
    DWORD app, profile, board, ballData, ball;
    int goal, death;
    float r;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;
    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    if (!profile) return;
    board = *(DWORD*)(profile + PROFILE_BOARD_PTR);
    if (!board) {
        /* No race board (menus/desktop): dwell toward quit-clear. */
        if (++g_menuTicks >= MENU_DWELL_CLEAR) {
            g_menuTicks = 0;
            quit_reset();
        }
        return;
    }
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;

    ballData = *(DWORD*)(board + BOARD_BALLDATA);
    if (!ballData) { g_menuTicks++; goto dwell; }
    if (IsBadReadPtr((void*)ballData, 4)) { g_menuTicks++; goto dwell; }
    ball = *(DWORD*)ballData;
    if (!ball || ball < 0x10000) { g_menuTicks++; goto dwell; }
    if (IsBadReadPtr((void*)(ball + BALL_RADIUS + 4), 4)) { g_menuTicks++; goto dwell; }
    g_menuTicks = 0;   /* live race board: not dwelling */

    death = (*((BYTE*)ball + BALL_DEATH_PENDING) != 0);

    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_restored = 0;
        g_prevGoal = 0;
        g_prevDeath = death;
    }

    /* Respawn (death 1->0) re-arms restore: respawn resets size. */
    if (g_prevDeath && !death) g_restored = 0;
    g_prevDeath = death;
    if (death) return;

    /* Restore once per board: only when armed by a goal on the
     * previous board (progression). Unarmed + stale saved value =
     * quit/reset/replay: clear it, size stays normal. */
    if (!g_restored) {
        g_restored = 1;
        if (g_armed) {
            g_armed = 0;
            if (g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
                *(float*)(ball + BALL_RADIUS) = g_savedRadius;
                diag_logf("RESTORE radius=%.2f", g_savedRadius);
                txt_record("RESTORE", g_savedRadius);
            }
        } else if (g_savedRadius != 0.0f) {
            g_savedRadius = 0.0f;
            diag_logf("REVERT new board unarmed (quit/reset)");
            txt_record("REVERT", 26.0f);
        }
    }

    /* Live tick: keep the snapshot current (covers goal + warp alike). */
    r = *(float*)(ball + BALL_RADIUS);
    if (r >= RADIUS_MIN && r <= RADIUS_MAX) g_savedRadius = r;

    /* Goal edge: arm the carry into the next board. */
    goal = (*(DWORD*)(board + BOARD_GOAL_REACHED) != 0);
    if (goal && !g_prevGoal) {
        g_armed = 1;
        diag_logf("SAVE radius=%.2f armed", g_savedRadius);
        txt_record("SAVE", g_savedRadius);
    }
    g_prevGoal = goal;

dwell:
    /* Quit backstop: board absent/menu for a long continuous dwell
     * (loads are seconds; real menu visits are minutes). */
    if (g_menuTicks >= MENU_DWELL_CLEAR) {
        g_menuTicks = 0;
        quit_reset();
    }
}

/* ---- raw byte stub (warp v8.5 pattern) ---- */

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
    c[i++] = 0x60;
    c[i++] = 0x9C;
    c[i++] = 0xB8;
    *(DWORD*)(c + i) = (DWORD)&tick_handler; i += 4;
    c[i++] = 0xFF; c[i++] = 0xD0;
    c[i++] = 0x9D;
    c[i++] = 0x61;
    memcpy(c + i, expect, 5); i += 5;
    c[i++] = 0xE9;
    *(DWORD*)(c + i) = HOOK_TICK_RET - (DWORD)(c + i + 4);
    {
        BYTE patch[5];
        patch[0] = 0xE9;
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_TICK - 5;
        patch_bytes(HOOK_TICK, patch, 5);
        diag_logf("HOOK: tick epilogue installed");
    }
}

/* BACK-match body hook: 0x42E621 = push 0x8BC (5B, JMP-able).
 * Runs on BACK selection in the shared menu slot16; back_handler
 * gates on a paused race board, so all other BACKs are harmless. */
static void build_back_hook(void) {
    static const BYTE expect[5] = { 0x68, 0xBC, 0x08, 0x00, 0x00 };
    BYTE *c;
    int i;
    memcpy(g_backOrig, (void*)HOOK_BACK, 5);
    if (memcmp((const void*)HOOK_BACK, expect, 5) != 0) {
        diag_logf("HOOK: BACK bytes mismatch - skipped (safe)");
        return;
    }
    c = alloc_exec(64);
    g_backStub = c;
    if (!c) return;
    i = 0;
    c[i++] = 0x60;                                   /* pushad */
    c[i++] = 0x9C;                                   /* pushfd */
    c[i++] = 0xB8;                                   /* mov eax, back_handler */
    *(DWORD*)(c + i) = (DWORD)&back_handler; i += 4;
    c[i++] = 0xFF; c[i++] = 0xD0;                    /* call eax */
    c[i++] = 0x9D;                                   /* popfd */
    c[i++] = 0x61;                                   /* popad */
    memcpy(c + i, expect, 5); i += 5;                /* re-emit push */
    c[i++] = 0xE9;                                   /* jmp back */
    *(DWORD*)(c + i) = (DWORD)(HOOK_BACK + 5) - (DWORD)(c + i + 4);
    {
        BYTE patch[5];
        patch[0] = 0xE9;
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_BACK - 5;
        patch_bytes(HOOK_BACK, patch, 5);
        diag_logf("HOOK: BACK-match installed");
    }
}

/* ---- BASS proxy (forward everything, keep game audio alive) ---- */

typedef FARPROC (WINAPI *GP)(HMODULE, LPCSTR);

static HMODULE load_real_bass(void) {
    char path[MAX_PATH], real[MAX_PATH], *s;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    strcpy(real, path);
    s = strrchr(real, '\\');
    if (s) strcpy(s + 1, "bass_real.dll");
    else strcpy(real, "bass_real.dll");
    return LoadLibraryA(real);
}

#define FWD(name) \
    static void *p_##name = NULL; \
    __declspec(naked) void name(void) { \
        __asm__ volatile ("jmp *%0" :: "m" (p_##name)); \
    }

FWD(BASS_Init) FWD(BASS_Free) FWD(BASS_Start) FWD(BASS_Stop)
FWD(BASS_Pause) FWD(BASS_SetVolume) FWD(BASS_GetVolume)
FWD(BASS_MusicLoad) FWD(BASS_MusicPlay) FWD(BASS_MusicPlayEx)
FWD(BASS_MusicStop) FWD(BASS_MusicFree) FWD(BASS_ChannelPlay)
FWD(BASS_ChannelStop) FWD(BASS_ChannelPause) FWD(BASS_StreamCreateFile)
FWD(BASS_StreamCreateURL) FWD(BASS_StreamPlay) FWD(BASS_StreamFree)
FWD(BASS_SampleLoad) FWD(BASS_SamplePlay) FWD(BASS_SamplePlay3D)
FWD(BASS_SampleFree) FWD(BASS_SetConfig) FWD(BASS_GetConfig)
FWD(BASS_ErrorGetCode) FWD(BASS_GetVersion) FWD(BASS_Set3DFactors)
FWD(BASS_Set3DPosition) FWD(BASS_Apply3D) FWD(BASS_ChannelSet3DPosition)
FWD(BASS_ChannelSetAttributes) FWD(BASS_ChannelGetAttributes)
FWD(BASS_ChannelSetFlags) FWD(BASS_ChannelSlideAttributes)
FWD(BASS_ChannelIsActive) FWD(BASS_ChannelGetData) FWD(BASS_ChannelGetLength)
FWD(BASS_ChannelGetPosition) FWD(BASS_ChannelSetPosition)
FWD(BASS_ChannelGetVolume) FWD(BASS_ChannelSetVolume)
FWD(BASS_ChannelRemoveSync) FWD(BASS_ChannelSetSync)
FWD(BASS_MusicGetName) FWD(BASS_MusicGetLength)
FWD(BASS_StreamGetLength) FWD(BASS_SampleGetChannel)
FWD(BASS_SampleSetInfo) FWD(BASS_SampleGetInfo)
FWD(BASS_ChannelSetLink) FWD(BASS_ChannelRemoveLink)
FWD(BASS_SetDevice) FWD(BASS_GetDevice) FWD(BASS_GetDeviceDescription)
FWD(BASS_Init2) FWD(BASS_MusicSetSync) FWD(BASS_ChannelSetDSP)
FWD(BASS_ChannelRemoveDSP) FWD(BASS_SetVolumeEx) FWD(BASS_PluginLoad)
FWD(BASS_PluginFree) FWD(BASS_PluginGetInfo) FWD(BASS_SetLogCallback)

static DWORD WINAPI init_thread(LPVOID unused) {
    Sleep(2000);
    {
        char path[MAX_PATH];
        GetModuleFileNameA(NULL, path, MAX_PATH);
        *strrchr(path, '\\') = 0;
        strncpy(g_modDir, path, MAX_PATH - 1);
    }
    diag_logf("=== SIZE_CARRY v02 LOADED ===");
    build_tick_hook();
    build_back_hook();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        g_bassReal = load_real_bass();
        if (g_bassReal) {
            GP gp = (GP)GetProcAddress(g_bassReal, "BASS_Init");
            (void)gp;
#define RESOLVE(n) do { if (g_bassReal) p_##n = GetProcAddress(g_bassReal, #n); } while (0)
            RESOLVE(BASS_Init); RESOLVE(BASS_Free); RESOLVE(BASS_Start);
            RESOLVE(BASS_Stop); RESOLVE(BASS_Pause); RESOLVE(BASS_SetVolume);
            RESOLVE(BASS_GetVolume); RESOLVE(BASS_MusicLoad); RESOLVE(BASS_MusicPlay);
            RESOLVE(BASS_MusicPlayEx); RESOLVE(BASS_MusicStop); RESOLVE(BASS_MusicFree);
            RESOLVE(BASS_ChannelPlay); RESOLVE(BASS_ChannelStop); RESOLVE(BASS_ChannelPause);
            RESOLVE(BASS_StreamCreateFile); RESOLVE(BASS_StreamCreateURL); RESOLVE(BASS_StreamPlay);
            RESOLVE(BASS_StreamFree); RESOLVE(BASS_SampleLoad); RESOLVE(BASS_SamplePlay);
            RESOLVE(BASS_SamplePlay3D); RESOLVE(BASS_SampleFree); RESOLVE(BASS_SetConfig);
            RESOLVE(BASS_GetConfig); RESOLVE(BASS_ErrorGetCode); RESOLVE(BASS_GetVersion);
            RESOLVE(BASS_Set3DFactors); RESOLVE(BASS_Set3DPosition); RESOLVE(BASS_Apply3D);
            RESOLVE(BASS_ChannelSet3DPosition); RESOLVE(BASS_ChannelSetAttributes);
            RESOLVE(BASS_ChannelGetAttributes); RESOLVE(BASS_ChannelSetFlags);
            RESOLVE(BASS_ChannelSlideAttributes); RESOLVE(BASS_ChannelIsActive);
            RESOLVE(BASS_ChannelGetData); RESOLVE(BASS_ChannelGetLength);
            RESOLVE(BASS_ChannelGetPosition); RESOLVE(BASS_ChannelSetPosition);
            RESOLVE(BASS_ChannelGetVolume); RESOLVE(BASS_ChannelSetVolume);
            RESOLVE(BASS_ChannelRemoveSync); RESOLVE(BASS_ChannelSetSync);
            RESOLVE(BASS_MusicGetName); RESOLVE(BASS_MusicGetLength);
            RESOLVE(BASS_StreamGetLength); RESOLVE(BASS_SampleGetChannel);
            RESOLVE(BASS_SampleSetInfo); RESOLVE(BASS_SampleGetInfo);
            RESOLVE(BASS_ChannelSetLink); RESOLVE(BASS_ChannelRemoveLink);
            RESOLVE(BASS_SetDevice); RESOLVE(BASS_GetDevice); RESOLVE(BASS_GetDeviceDescription);
            RESOLVE(BASS_Init2); RESOLVE(BASS_MusicSetSync); RESOLVE(BASS_ChannelSetDSP);
            RESOLVE(BASS_ChannelRemoveDSP); RESOLVE(BASS_SetVolumeEx); RESOLVE(BASS_PluginLoad);
            RESOLVE(BASS_PluginFree); RESOLVE(BASS_PluginGetInfo); RESOLVE(BASS_SetLogCallback);
#undef RESOLVE
        }
        CreateThread(NULL, 0, init_thread, NULL, 0, NULL);
    }
    return TRUE;
}
