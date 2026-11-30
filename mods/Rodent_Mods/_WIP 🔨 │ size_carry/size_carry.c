/* size_carry v05 — one-shot ball-size permanence carrier.
 *
 * The save is single-use: a goal snapshots the finishing size; the next
 * level start writes it back and clears the save. With no save pending the
 * mod does nothing and the game runs size normally (respawns included).
 * Warp-side save (future): the warp mod writes the current size into the
 * same slot at warp time; the next start consumes it the same way.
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

static float g_savedRadius = 0.0f;   /* 0 = no save pending */
static DWORD g_lastBoard = 0;
static int g_restored = 0;
static int g_prevGoal = 0;
static float g_spawnX = 0.0f, g_spawnY = 0.0f, g_spawnZ = 0.0f;

/* A SAVE counts only if the ball actually raced: quit-a-second-after-load
 * sits at spawn, so a stale goal flag there must not snapshot. */
#define BALL_POS_X 0x164
#define BALL_POS_Y 0x168
#define BALL_POS_Z 0x16C
#define SPAWN_MOVE2 25.0f   /* 5 units squared */

static BYTE *g_tick_cave = NULL;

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
    int goal;
    float r;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;
    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    if (!profile) return;
    board = *(DWORD*)(profile + PROFILE_BOARD_PTR);
    if (!board) return;
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;

    ballData = *(DWORD*)(board + BOARD_BALLDATA);
    if (!ballData) return;
    if (IsBadReadPtr((void*)ballData, 4)) return;
    ball = *(DWORD*)ballData;
    if (!ball || ball < 0x10000) return;
    if (IsBadReadPtr((void*)(ball + BALL_RADIUS + 4), 4)) return;

    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_restored = 0;
        g_prevGoal = 0;
    }

    /* Level start: capture spawn pos + consume a pending save once. */
    if (!g_restored) {
        g_restored = 1;
        g_spawnX = *(float*)(ball + BALL_POS_X);
        g_spawnY = *(float*)(ball + BALL_POS_Y);
        g_spawnZ = *(float*)(ball + BALL_POS_Z);
        if (g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
            *(float*)(ball + BALL_RADIUS) = g_savedRadius;
            diag_logf("RESTORE radius=%.2f consumed", g_savedRadius);
            txt_record("RESTORE", g_savedRadius);
        }
        g_savedRadius = 0.0f;
    }

    /* Goal edge: snapshot the finishing size (single-use save) — but only
     * if the ball actually left spawn (stale goal flags on fresh boards
     * after instant quits must not snapshot). */
    goal = (*(DWORD*)(board + BOARD_GOAL_REACHED) != 0);
    if (goal && !g_prevGoal) {
        float dx, dy, dz, d2;
        r = *(float*)(ball + BALL_RADIUS);
        dx = *(float*)(ball + BALL_POS_X) - g_spawnX;
        dy = *(float*)(ball + BALL_POS_Y) - g_spawnY;
        dz = *(float*)(ball + BALL_POS_Z) - g_spawnZ;
        d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < SPAWN_MOVE2) {
            diag_logf("SAVE suppressed (ball at spawn, d2=%.1f)", d2);
        } else if (r >= RADIUS_MIN && r <= RADIUS_MAX) {
            g_savedRadius = r;
            diag_logf("SAVE radius=%.2f", r);
            txt_record("SAVE", r);
        } else {
            g_savedRadius = 0.0f;
            diag_logf("SAVE skipped insane radius=%.2f (cleared)", r);
        }
    }
    g_prevGoal = goal;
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
    diag_logf("=== SIZE_CARRY v05 LOADED ===");
    build_tick_hook();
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
