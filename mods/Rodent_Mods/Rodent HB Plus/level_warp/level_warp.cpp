/*
 * level_warp.cpp — HamsterBus level warp as a standalone HB+ mod (MinGW).
 *
 * Port of the bass-proxy warp_mod v8 (RodentRacer, _DONE level_warp).
 * Level designers place WARP(name) Section-1 nodes; walking within ~25u
 * runs RUMBLE -> FLASH -> HOLD -> FADE -> LOAD -> REVEAL, then loads the
 * target race via App_StartPracticeRace with tournament score/time carry.
 *
 * HB+ differences from the bass original:
 *   - Ball fades to WHITE (multiplier target 1.0,1.0,1.0) instead of blue.
 *     Same mechanism (ball+0x2AC/0x2B0/0x2B4); the screen flash was already
 *     white (board+0x3624). Yes, it was possible — one constant each.
 *   - Shouts on the bus: sets sys.warp_dest (1-based race index float)
 *     then rings sys.warp, right after the new level loads.
 *   - No FrameUpdate .text hook: the state machine runs from onGameUpdate.
 *     Timer caves + pause patches are still raw .text patches but installed
 *     lazily from game_update (one-shot), never from DllMain.
 *   - BASS music push is dynamically resolved (no link dep on BASS);
 *     struct volume writes always apply, BASS push applies when found.
 *
 * Log: level_warp.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- exe addresses / offsets (from warp_mod v8, verified there) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_START_RACE_FN       0x00428C50
#define APP_PROFILE_PTR         0x220
#define APP_MUSIC_DEVICE_PTR    0x17C
#define APP_BTT_RECORDING       0x90C
#define APP_BTT_PLAYBACK        0x910
#define APP_TIMER_FINISHED      0x5D6

#define BOARD_MESHWORLD_PTR     0x8AC
#define BOARD_PAUSED_FLAG       0x874
#define BOARD_GOAL_REACHED      0xCD0
#define SCENE_FADE_ALPHA        0x3624
#define BALL_LIST_DATA_OFFSET   0x2DE0

#define MW_SECTION3_PTR         0x480
#define MW_NODELIST_COUNT       0x898
#define MW_NODELIST_DATA        0xCA0
#define NODE_X_OFFSET           0x04
#define NODE_Y_OFFSET           0x08
#define NODE_Z_OFFSET           0x0C

#define PROFILE_RACE_INDEX      0x08
#define PROFILE_BOARD_PTR       0x0C
#define PROFILE_IS_PRACTICE     0x11
#define PROFILE_SCORE_ARRAY     0x50
#define PROFILE_TIME_ARRAY      0x14

#define BALL_DEATH_PENDING      0x2E9
#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C
#define BALL_IMPACT_FREEZE      0x808
#define BALL_IN_TAR             0x2CC
#define BALL_ALPHA              0x2FC
#define BALL_RENDER_JITTER      0x2D4
#define BALL_COLOR_R            0x2AC
#define BALL_COLOR_G            0x2B0
#define BALL_COLOR_B            0x2B4

#define PAUSE_PATCH_RVA1        0x19D5B
#define PAUSE_PATCH_RVA2        0x130B5
#define PAUSE_PATCH_RVA3        0x0B405

#define MUSIC_CHAN_BASS_CHANNEL 0x08
#define MUSIC_CHAN_VOLUME       0x528
#define MUSIC_CHAN_FADE_RATE    0x52C
#define MUSIC_CHAN_FADE_OUT     0x530
#define MUSIC_CHAN_FADE_IN      0x531
#define MUSIC_DEV_CHANNEL_LIST  0x418
#define MAX_MUSIC_CHANNELS      8

#define TIMER_DEC_PATCH_RVA     0x1B3E5
#define TIMER_DEC_PATCH_SIZE    9
#define TIMER_DEC_RETURN_RVA    0x1B3EE
#define TIMER_DEC_SKIP_RVA      0x1B49D
#define TIMER_INC_PATCH_RVA     0x1B50C
#define TIMER_INC_PATCH_SIZE    5
#define TIMER_INC_RETURN_RVA    0x1B511

#define WARP_TRIGGER_DIST_SQ    625.0f
#define WARP_COOLDOWN_MS        2000
#define RUMBLE_DURATION_MS      2000
#define FLASH_DURATION_MS       250
#define HOLD_DURATION_MS        1000
#define FADE_DURATION_MS        2000
#define REVEAL_DURATION_MS      1000
#define MUSIC_FADE_MS           3000
#define FLASH_PEAK_MS           125

/* White target: pure 1.0,1.0,1.0 (was electric blue #03fff2 in v8). */
#define TARGET_WHITE_R  1.0f
#define TARGET_WHITE_G  1.0f
#define TARGET_WHITE_B  1.0f

typedef enum {
    PHASE_IDLE = 0,
    PHASE_RUMBLE,
    PHASE_FLASH,
    PHASE_HOLD,
    PHASE_FADE,
    PHASE_LOAD,
    PHASE_REVEAL
} WarpPhase;

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

static volatile WarpPhase g_phase = PHASE_IDLE;
static volatile int g_freezeTimer = 0;
static volatile int g_warpBall = 0;
static volatile int g_warpLevelIndex = -1;
static volatile int g_rumbleInit = 0;
static volatile int g_colorSaved = 0;
static volatile int g_pauseBlocked = 0;
static volatile float g_whiteAlpha = 0.0f;
static volatile DWORD g_phaseStartTime = 0;
static volatile DWORD g_warpStartTime = 0;
static volatile DWORD g_cooldownUntil = 0;
static volatile DWORD g_gameClock = 0;
static volatile DWORD g_lastRealTime = 0;
static volatile int g_musicFadeStarted = 0;
static float g_origBallR = 1.0f, g_origBallG = 1.0f, g_origBallB = 1.0f;
static float g_musicOrigVolumes[MAX_MUSIC_CHANNELS];
static int g_musicChannelCount = 0;
static unsigned char g_decCave[64];
static unsigned char g_incCave[64];
static unsigned char g_decOrigBytes[TIMER_DEC_PATCH_SIZE];
static unsigned char g_incOrigBytes[TIMER_INC_PATCH_SIZE];
static int g_decPatched = 0;
static int g_incPatched = 0;
static unsigned char g_pauseOrigBytes[3];

typedef int (__stdcall *bass_setattr_t)(unsigned int, int, int, int);
static bass_setattr_t g_bassSetAttr = NULL;

static void wlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("level_warp.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

/* ---- tiny string helpers (nocrt has no strchr/stricmp/atoi) ---- */
static int wlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char wlower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int wicmp(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = wlower(*a), cb = wlower(*b);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        a++; b++;
    }
    return (int)(unsigned char)wlower(*a) - (int)(unsigned char)wlower(*b);
}
static int watoi(const char *s)
{
    int v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return v;
}

typedef struct { const char* meshName; int raceIndex; } LevelMapping;
static const LevelMapping levelMap[] = {
    {"level1", 1}, {"warmup", 1}, {"warm-up", 1},
    {"level2", 2}, {"beginner", 2}, {"cascade", 2},
    {"level3", 3}, {"intermediate", 3},
    {"level4", 4}, {"dizzy", 4},
    {"level5", 5}, {"tower", 5},
    {"level6", 6}, {"up", 6},
    {"level7", 7}, {"neon", 7},
    {"level8", 8}, {"expert", 8},
    {"level9", 9}, {"odd", 9},
    {"level10", 10}, {"toob", 10},
    {"level11", 11}, {"wobbly", 11},
    {"level12", 12}, {"glass", 12},
    {"level13", 13}, {"sky", 13},
    {"level14", 14}, {"master", 14},
    {"level15", 15}, {"impossible", 15},
    {NULL, 0}
};

static int findRaceIndex(const char *levelName)
{
    int j;
    if (levelName[0] >= '1' && levelName[0] <= '9') {
        int num = watoi(levelName);
        if (num >= 1 && num <= 15) return num;
    }
    for (j = 0; levelMap[j].meshName; j++) {
        if (wicmp(levelName, levelMap[j].meshName) == 0)
            return levelMap[j].raceIndex;
    }
    return -1;
}

static int isWarpNode(const char *name)
{
    if (!name || IsBadReadPtr((void*)name, 6)) return 0;
    return wlower(name[0]) == 'w' && wlower(name[1]) == 'a' &&
           wlower(name[2]) == 'r' && wlower(name[3]) == 'p' && name[4] == '(';
}

/* Parse WARP(name) -> out (no strchr/strncpy). */
static int parseWarpLevel(const char *nodeName, char *out, int outSize)
{
    int i = 0, j = 0;
    while (nodeName[i] && nodeName[i] != '(') i++;
    if (!nodeName[i]) return 0;
    i++;
    while (nodeName[i] && nodeName[i] != ')' && j < outSize - 1)
        out[j++] = nodeName[i++];
    if (!nodeName[i]) return 0;
    out[j] = 0;
    return j > 0;
}

static void* exe_base(void)
{
    HMODULE h = GetModuleHandleA("Hamsterball.exe");
    if (!h) h = GetModuleHandleA(NULL);
    return (void*)h;
}

static void write_jmp(unsigned char *at, DWORD target)
{
    DWORD oldProt;
    at[0] = 0xE9;
    *(DWORD*)(at + 1) = target - ((DWORD)at + 5);
    (void)oldProt;
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

/* ---- pause block (3 single-byte patches, verbatim from v8) ---- */
static void block_pause(void)
{
    DWORD base = (DWORD)exe_base();
    DWORD addrs[3] = { base + PAUSE_PATCH_RVA1, base + PAUSE_PATCH_RVA2, base + PAUSE_PATCH_RVA3 };
    int i;
    if (g_pauseBlocked) return;
    for (i = 0; i < 3; i++) {
        DWORD oldProt;
        if (IsBadReadPtr((void*)addrs[i], 1)) continue;
        if (VirtualProtect((void*)addrs[i], 1, PAGE_READWRITE, &oldProt)) {
            g_pauseOrigBytes[i] = *((BYTE*)addrs[i]);
            *((BYTE*)addrs[i]) = 0xEB;
            VirtualProtect((void*)addrs[i], 1, oldProt, &oldProt);
        }
    }
    g_pauseBlocked = 1;
}

static void unblock_pause(void)
{
    DWORD base = (DWORD)exe_base();
    DWORD addrs[3] = { base + PAUSE_PATCH_RVA1, base + PAUSE_PATCH_RVA2, base + PAUSE_PATCH_RVA3 };
    int i;
    if (!g_pauseBlocked) return;
    for (i = 0; i < 3; i++) {
        DWORD oldProt;
        if (IsBadReadPtr((void*)addrs[i], 1)) continue;
        if (VirtualProtect((void*)addrs[i], 1, PAGE_READWRITE, &oldProt)) {
            *((BYTE*)addrs[i]) = g_pauseOrigBytes[i];
            VirtualProtect((void*)addrs[i], 1, oldProt, &oldProt);
        }
    }
    g_pauseBlocked = 0;
}

/* ---- timer freeze caves (verbatim machine code from v8) ---- */
static void install_timer_caves(void)
{
    DWORD base = (DWORD)exe_base();
    DWORD oldProt;
    if (!g_decPatched) {
        DWORD patchAddr = base + TIMER_DEC_PATCH_RVA;
        DWORD returnAddr = base + TIMER_DEC_RETURN_RVA;
        DWORD skipAddr = base + TIMER_DEC_SKIP_RVA;
        DWORD freezeAddr = (DWORD)&g_freezeTimer;
        unsigned char *p = g_decCave;
        if (!IsBadReadPtr((void*)patchAddr, TIMER_DEC_PATCH_SIZE)) {
            p[0] = 0x0F; p[1] = 0x85;
            *(DWORD*)(p + 2) = (DWORD)(p + 6 + 7 + 6 + 3 + 5) - (DWORD)(p + 2 + 4);
            p += 6;
            p[0] = 0x80; p[1] = 0x3D;
            *(DWORD*)(p + 2) = freezeAddr;
            p[6] = 0x00;
            p += 7;
            p[0] = 0x0F; p[1] = 0x85;
            *(DWORD*)(p + 2) = (DWORD)(p + 6 + 3 + 5) - (DWORD)(p + 2 + 4);
            p += 6;
            p[0] = 0xFF; p[1] = 0x4F; p[2] = 0x1C;
            p += 3;
            write_jmp(p, returnAddr);
            p += 5;
            write_jmp(p, skipAddr);
            if (VirtualProtect((void*)patchAddr, TIMER_DEC_PATCH_SIZE, PAGE_READWRITE, &oldProt)) {
                memcpy(g_decOrigBytes, (void*)patchAddr, TIMER_DEC_PATCH_SIZE);
                write_jmp((unsigned char*)patchAddr, (DWORD)g_decCave);
                memset((unsigned char*)patchAddr + 5, 0x90, 4);
                VirtualProtect((void*)patchAddr, TIMER_DEC_PATCH_SIZE, oldProt, &oldProt);
                g_decPatched = 1;
                wlog("[warp] DEC timer cave installed\r\n", 33);
            }
        }
    }
    if (!g_incPatched) {
        DWORD patchAddr = base + TIMER_INC_PATCH_RVA;
        DWORD returnAddr = base + TIMER_INC_RETURN_RVA;
        DWORD freezeAddr = (DWORD)&g_freezeTimer;
        unsigned char *p = g_incCave;
        if (!IsBadReadPtr((void*)patchAddr, TIMER_INC_PATCH_SIZE)) {
            p[0] = 0x75; p[1] = 0x0C; p += 2;
            p[0] = 0x80; p[1] = 0x3D;
            *(DWORD*)(p + 2) = freezeAddr;
            p[6] = 0x00;
            p += 7;
            p[0] = 0x75; p[1] = 0x03; p += 2;
            p[0] = 0xFF; p[1] = 0x42; p[2] = 0x1C; p += 3;
            write_jmp(p, returnAddr);
            if (VirtualProtect((void*)patchAddr, TIMER_INC_PATCH_SIZE, PAGE_READWRITE, &oldProt)) {
                memcpy(g_incOrigBytes, (void*)patchAddr, TIMER_INC_PATCH_SIZE);
                write_jmp((unsigned char*)patchAddr, (DWORD)g_incCave);
                VirtualProtect((void*)patchAddr, TIMER_INC_PATCH_SIZE, oldProt, &oldProt);
                g_incPatched = 1;
                wlog("[warp] INC timer cave installed\r\n", 33);
            }
        }
    }
}

/* ---- accessors ---- */
static int get_app_raw(void)
{
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    return app;
}

static int profile_board(int app)
{
    int profile, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4)) return 0;
    board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    return board;
}

static int board_paused(int board)
{
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return 0;
    return *((unsigned char*)((char*)board + BOARD_PAUSED_FLAG)) != 0;
}

static void updateGameClock(int board)
{
    DWORD now = GetTickCount();
    if (g_lastRealTime == 0) { g_lastRealTime = now; return; }
    if (!board_paused(board)) g_gameClock += (now - g_lastRealTime);
    g_lastRealTime = now;
}

/* ---- music fade (struct writes always; BASS push when resolved) ---- */
static void startMusicFade(void)
{
    int app = get_app_raw();
    int musicDev, chanListData, chanCount, i;
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_MUSIC_DEVICE_PTR), 4)) return;
    musicDev = *(int*)((char*)app + APP_MUSIC_DEVICE_PTR);
    if (!valid_ptr(musicDev) || IsBadReadPtr((void*)musicDev, 0x500)) return;
    if (IsBadReadPtr((void*)(musicDev + MUSIC_DEV_CHANNEL_LIST), 4)) return;
    if (IsBadReadPtr((void*)(musicDev + 0x10), 4)) return;
    chanListData = *(int*)(musicDev + MUSIC_DEV_CHANNEL_LIST);
    chanCount = *(int*)(musicDev + 0x10);
    if (chanCount > 0 && valid_ptr(chanListData)) {
        int count = (chanCount < MAX_MUSIC_CHANNELS) ? chanCount : MAX_MUSIC_CHANNELS;
        g_musicChannelCount = count;
        for (i = 0; i < count; i++) {
            int chan;
            if (IsBadReadPtr((void*)(chanListData + i * 4), 4)) { g_musicOrigVolumes[i] = 0.0f; continue; }
            chan = *(int*)(chanListData + i * 4);
            if (chan && !IsBadReadPtr((void*)(chan + MUSIC_CHAN_VOLUME), 4))
                g_musicOrigVolumes[i] = *(float*)(chan + MUSIC_CHAN_VOLUME);
            else
                g_musicOrigVolumes[i] = 0.0f;
        }
        for (i = 0; i < count; i++) {
            int chan = *(int*)(chanListData + i * 4);
            if (chan && !IsBadReadPtr((void*)(chan + MUSIC_CHAN_FADE_IN), 1)) {
                *(char*)((char*)chan + MUSIC_CHAN_FADE_OUT) = 0;
                *(char*)((char*)chan + MUSIC_CHAN_FADE_IN) = 0;
                *(float*)((char*)chan + MUSIC_CHAN_FADE_RATE) = 0.0f;
            }
        }
    }
    g_musicFadeStarted = 1;
}

static void driveMusicFade(void)
{
    int app, musicDev, chanListData, chanCount, i;
    DWORD elapsed;
    float t;
    if (!g_musicFadeStarted) return;
    elapsed = g_gameClock - g_warpStartTime;
    t = (float)elapsed / (float)MUSIC_FADE_MS;
    if (t > 1.0f) t = 1.0f;
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_MUSIC_DEVICE_PTR), 4)) return;
    musicDev = *(int*)((char*)app + APP_MUSIC_DEVICE_PTR);
    if (!valid_ptr(musicDev)) return;
    if (IsBadReadPtr((void*)(musicDev + MUSIC_DEV_CHANNEL_LIST), 4)) return;
    chanListData = *(int*)(musicDev + MUSIC_DEV_CHANNEL_LIST);
    chanCount = *(int*)(musicDev + 0x10);
    if (chanCount <= 0 || !valid_ptr(chanListData)) return;
    {
        int count = (chanCount < MAX_MUSIC_CHANNELS) ? chanCount : MAX_MUSIC_CHANNELS;
        for (i = 0; i < count; i++) {
            int chan;
            float chanVol;
            if (IsBadReadPtr((void*)(chanListData + i * 4), 4)) continue;
            chan = *(int*)(chanListData + i * 4);
            if (!chan || IsBadReadPtr((void*)(chan + MUSIC_CHAN_VOLUME), 4)) continue;
            chanVol = g_musicOrigVolumes[i] * (1.0f - t);
            *(float*)((char*)chan + MUSIC_CHAN_VOLUME) = chanVol;
            if (g_bassSetAttr && !IsBadReadPtr((void*)(chan + MUSIC_CHAN_BASS_CHANNEL), 4)) {
                int bassChan = *(int*)(chan + MUSIC_CHAN_BASS_CHANNEL);
                if (bassChan)
                    g_bassSetAttr((unsigned int)bassChan, -1, (int)(chanVol * 100.0f), -1);
            }
        }
    }
}

static void restoreMusicFade(void)
{
    int app, musicDev, chanListData, chanCount, i;
    if (!g_musicFadeStarted) return;
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_MUSIC_DEVICE_PTR), 4)) return;
    musicDev = *(int*)((char*)app + APP_MUSIC_DEVICE_PTR);
    if (!valid_ptr(musicDev)) return;
    if (IsBadReadPtr((void*)(musicDev + MUSIC_DEV_CHANNEL_LIST), 4)) return;
    chanListData = *(int*)(musicDev + MUSIC_DEV_CHANNEL_LIST);
    chanCount = *(int*)(musicDev + 0x10);
    if (chanCount > 0 && valid_ptr(chanListData)) {
        int count = (chanCount < MAX_MUSIC_CHANNELS) ? chanCount : MAX_MUSIC_CHANNELS;
        for (i = 0; i < count; i++) {
            int chan;
            if (IsBadReadPtr((void*)(chanListData + i * 4), 4)) continue;
            chan = *(int*)(chanListData + i * 4);
            if (!chan || IsBadReadPtr((void*)(chan + MUSIC_CHAN_FADE_IN), 1)) continue;
            *(float*)((char*)chan + MUSIC_CHAN_VOLUME) = g_musicOrigVolumes[i];
            *(char*)((char*)chan + MUSIC_CHAN_FADE_OUT) = 0;
            *(char*)((char*)chan + MUSIC_CHAN_FADE_IN) = 1;
            if (g_bassSetAttr && !IsBadReadPtr((void*)(chan + MUSIC_CHAN_BASS_CHANNEL), 4)) {
                int bassChan = *(int*)(chan + MUSIC_CHAN_BASS_CHANNEL);
                if (bassChan)
                    g_bassSetAttr((unsigned int)bassChan, -1,
                        (int)(g_musicOrigVolumes[i] * 100.0f), -1);
            }
        }
    }
    g_musicFadeStarted = 0;
}

/* ---- WARP node scan (Section-1 list, verbatim layout from v8) ---- */
static void scanWarpNodes(int playerBall)
{
    int app, board, meshWorld, section3;
    int nodeCount, nodeDataArray;
    float ballX, ballY, ballZ;
    int i;
    char *ball;
    if (g_phase != PHASE_IDLE) return;
    if (g_gameClock < g_cooldownUntil) return;
    if (!playerBall || IsBadReadPtr((void*)playerBall, 0x300)) return;
    ball = (char*)playerBall;
    if (*(ball + BALL_DEATH_PENDING) != 0) return;

    app = get_app_raw();
    if (!app) return;
    board = profile_board(app);
    if (!board) return;
    if (IsBadReadPtr((void*)(board + BOARD_GOAL_REACHED), 1)) return;
    if (*((char*)board + BOARD_GOAL_REACHED) != 0) return;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD_PTR), 4)) return;
    meshWorld = *(int*)((char*)board + BOARD_MESHWORLD_PTR);
    if (!valid_ptr(meshWorld) || IsBadReadPtr((void*)meshWorld, 0x500)) return;
    if (IsBadReadPtr((void*)(meshWorld + MW_SECTION3_PTR), 4)) return;
    section3 = *(int*)((char*)meshWorld + MW_SECTION3_PTR);
    if (!valid_ptr(section3)) return;
    if (IsBadReadPtr((void*)(section3 + MW_NODELIST_COUNT), 8)) return;
    nodeCount = *(int*)((char*)section3 + MW_NODELIST_COUNT);
    nodeDataArray = *(int*)((char*)section3 + MW_NODELIST_DATA);
    if (nodeCount <= 0 || !valid_ptr(nodeDataArray)) return;
    if (nodeCount > 256) nodeCount = 256;

    if (IsBadReadPtr((void*)(ball + BALL_POS_X), 12)) return;
    ballX = *(float*)(ball + BALL_POS_X);
    ballY = *(float*)(ball + BALL_POS_Y);
    ballZ = *(float*)(ball + BALL_POS_Z);

    for (i = 0; i < nodeCount; i++) {
        int entry;
        const char *name;
        float nx, ny, nz, dx, dy, dz, distSq;
        char levelName[64];
        int raceIndex;
        if (IsBadReadPtr((void*)(nodeDataArray + i * 4), 4)) continue;
        entry = *(int*)((char*)nodeDataArray + i * 4);
        if (!valid_ptr(entry)) continue;
        if (IsBadReadPtr((void*)entry, 16)) continue;
        name = *(const char**)entry;
        if (!name || IsBadReadPtr((void*)name, 6)) continue;
        if (!isWarpNode(name)) continue;
        if (IsBadReadPtr((void*)(entry + NODE_X_OFFSET), 12)) continue;
        nx = *(float*)((char*)entry + NODE_X_OFFSET);
        ny = *(float*)((char*)entry + NODE_Y_OFFSET);
        nz = *(float*)((char*)entry + NODE_Z_OFFSET);
        dx = ballX - nx; dy = ballY - ny; dz = ballZ - nz;
        distSq = dx * dx + dy * dy + dz * dz;
        if (distSq >= WARP_TRIGGER_DIST_SQ) continue;
        if (!parseWarpLevel(name, levelName, sizeof(levelName))) continue;
        raceIndex = findRaceIndex(levelName);
        if (raceIndex > 0) {
            /* Twin lives? Defer to the host: publish + skip the load. */
            float live = 0.0f;
            if (hbus_get(g_bus, "mirror.live", &live) && live != 0.0f) {
                char tbuf[96];
                int tn = 0;
                int tag = 0;
                if (!IsBadReadPtr((void*)(playerBall + BALLTAG_OFF), 1))
                    tag = *((char*)playerBall + BALLTAG_OFF);
                hbus_set(g_bus, "sys.warp_dest", (float)raceIndex);
                hbus_set(g_bus, "sys.warp_tag", (float)tag);
                hbus_ring(g_bus, "sys.warp_out");
                tn = wsprintfA(tbuf, "[WARP] twin lives, deferring -> %d tag=%d\r\n",
                    raceIndex, tag);
                wlog(tbuf, tn);
                return;
            }
            g_warpLevelIndex = raceIndex - 1;
            g_phase = PHASE_RUMBLE;
            g_rumbleInit = 0;
            g_colorSaved = 0;
            g_warpBall = (int)playerBall;
            g_phaseStartTime = g_gameClock;
            g_warpStartTime = g_gameClock;
            g_whiteAlpha = 0.0f;
            {
                char lbuf[128];
                int n = wsprintfA(lbuf, "[WARP] triggered -> %d\r\n", raceIndex);
                wlog(lbuf, n);
            }
        } else {
            char lbuf[96];
            int n = wsprintfA(lbuf, "[WARP] unknown level, skipping\r\n");
            wlog(lbuf, n);
        }
        return;
    }
}

/* ---- level load + tournament carry (verbatim logic from v8) ---- */
static void doLoadLevel(int app, int ball)
{
    int levelIdx = g_warpLevelIndex;
    int oldProfile, newProfile, newBoard;
    g_warpLevelIndex = -1;

    if (ball && !IsBadReadPtr((void*)ball, 0x900)) {
        if (!IsBadReadPtr((void*)(ball + BALL_IMPACT_FREEZE), 4))
            *(int*)((char*)ball + BALL_IMPACT_FREEZE) = 0;
        if (!IsBadReadPtr((void*)(ball + BALL_RENDER_JITTER), 1))
            *(char*)((char*)ball + BALL_RENDER_JITTER) = 0;
        if (!IsBadReadPtr((void*)(ball + BALL_ALPHA), 4))
            *(float*)((char*)ball + BALL_ALPHA) = 1.0f;
        if (!IsBadReadPtr((void*)(ball + BALL_IN_TAR), 1))
            *((char*)ball + BALL_IN_TAR) = 0;
        if (g_colorSaved && !IsBadReadPtr((void*)(ball + BALL_COLOR_R), 12)) {
            *(float*)((char*)ball + BALL_COLOR_R) = g_origBallR;
            *(float*)((char*)ball + BALL_COLOR_G) = g_origBallG;
            *(float*)((char*)ball + BALL_COLOR_B) = g_origBallB;
            g_colorSaved = 0;
        }
    }
    g_freezeTimer = 0;

    if (levelIdx < 0 || levelIdx > 14) {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[warp] bad level idx, aborting\r\n");
        wlog(lbuf, n);
        g_phase = PHASE_IDLE;
        return;
    }

    {
        void *func = (void*)APP_START_RACE_FN;
        int appVal = app;
        int idx = levelIdx;
        int oldProf = 0;
        char savedDifficulty = 0;
        char wasInTournament = 0;
        int savedScores[16];
        int savedTimes[16];
        int hasTournamentData = 0;
        int savedTimeRemaining = 0;
        float savedPlayerScore = 0.0f;
        int isSameLevel = 0;
        int k;

        for (k = 0; k < 16; k++) { savedScores[k] = 0; savedTimes[k] = 0; }

        if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) {
            oldProf = *(int*)((char*)app + APP_PROFILE_PTR);
            if (!IsBadReadPtr((void*)(app + 0x23C), 1))
                savedDifficulty = *((char*)app + 0x23C);
        }
        oldProfile = oldProf;
        if (valid_ptr(oldProfile) && !IsBadReadPtr((void*)oldProfile, 0x60)) {
            char isPractice = 1;
            if (!IsBadReadPtr((void*)(oldProfile + PROFILE_IS_PRACTICE), 1))
                isPractice = *((char*)oldProfile + PROFILE_IS_PRACTICE);
            wasInTournament = (isPractice == 0) ? 1 : 0;
            {
                int curRace = 0;
                if (!IsBadReadPtr((void*)(oldProfile + PROFILE_RACE_INDEX), 4))
                    curRace = *(int*)((char*)oldProfile + PROFILE_RACE_INDEX);
                if (levelIdx == curRace - 1) isSameLevel = 1;
                if (wasInTournament) {
                    hasTournamentData = 1;
                    if (!IsBadReadPtr((void*)(oldProfile + PROFILE_SCORE_ARRAY), 64))
                        memcpy(savedScores, (void*)((char*)oldProfile + PROFILE_SCORE_ARRAY), 64);
                    if (!IsBadReadPtr((void*)(oldProfile + PROFILE_TIME_ARRAY), 64))
                        memcpy(savedTimes, (void*)((char*)oldProfile + PROFILE_TIME_ARRAY), 64);
                    if (curRace >= 0 && curRace < 16 && !IsBadReadPtr((void*)(app + 0x5E4), 4))
                        savedScores[curRace] = (int)*(float*)((char*)app + 0x5E4);
                    if (isSameLevel) {
                        if (curRace >= 0 && curRace < 16 &&
                            !IsBadReadPtr((void*)(oldProfile + PROFILE_TIME_ARRAY + curRace * 4), 4))
                            savedTimeRemaining = *(int*)((char*)oldProfile + PROFILE_TIME_ARRAY + curRace * 4);
                    } else {
                        if (!IsBadReadPtr((void*)(app + 0x5E8), 4))
                            savedTimeRemaining = *(int*)((char*)app + 0x5E8);
                    }
                    if (!IsBadReadPtr((void*)(app + 0x5E4), 4))
                        savedPlayerScore = *(float*)((char*)app + 0x5E4);
                } else if (isSameLevel) {
                    if (!IsBadReadPtr((void*)(app + 0x5E8), 4))
                        savedTimeRemaining = *(int*)((char*)app + 0x5E8);
                }
            }
        }

        __asm__ volatile (
            "push %[idx]\n\t"
            "movl %[appVal], %%ecx\n\t"
            "call *%[func]\n\t"
            : /* no outputs */
            : [func] "r" (func),
              [appVal] "r" (appVal),
              [idx] "r" (idx)
            : "eax", "edx", "ecx",
              "st", "st(1)", "st(2)", "st(3)",
              "st(4)", "st(5)", "st(6)", "st(7)", "memory"
        );

        if (!IsBadReadPtr((void*)(app + 0x23C), 1))
            *((char*)app + 0x23C) = savedDifficulty;

        if (wasInTournament) {
            int bttRec = 0, bttPlay = 0;
            if (!IsBadReadPtr((void*)(app + APP_BTT_RECORDING), 8)) {
                bttRec = *(int*)((char*)app + APP_BTT_RECORDING);
                bttPlay = *(int*)((char*)app + APP_BTT_PLAYBACK);
                if (bttRec) *(int*)((char*)app + APP_BTT_RECORDING) = 0;
                if (bttPlay) *(int*)((char*)app + APP_BTT_PLAYBACK) = 0;
            }
            newProfile = 0;
            if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4))
                newProfile = *(int*)((char*)app + APP_PROFILE_PTR);
            if (valid_ptr(newProfile) && !IsBadReadPtr((void*)newProfile, 0x60)) {
                if (!IsBadReadPtr((void*)(newProfile + PROFILE_IS_PRACTICE), 1))
                    *((char*)newProfile + PROFILE_IS_PRACTICE) = 0;
                if (hasTournamentData) {
                    if (!IsBadReadPtr((void*)(newProfile + PROFILE_SCORE_ARRAY), 64))
                        memcpy((void*)((char*)newProfile + PROFILE_SCORE_ARRAY), savedScores, 64);
                    if (!IsBadReadPtr((void*)(newProfile + PROFILE_TIME_ARRAY), 64))
                        memcpy((void*)((char*)newProfile + PROFILE_TIME_ARRAY), savedTimes, 64);
                }
                {
                    int newBoard2 = 0;
                    int levelBaseTime = 0;
                    int difficultyBonus = 0;
                    if (!IsBadReadPtr((void*)(newProfile + PROFILE_BOARD_PTR), 4))
                        newBoard2 = *(int*)((char*)newProfile + PROFILE_BOARD_PTR);
                    if (valid_ptr(newBoard2) && !IsBadReadPtr((void*)(newBoard2 + 0x2998), 4))
                        levelBaseTime = *(int*)((char*)newBoard2 + 0x2998);
                    {
                        int diff = (int)savedDifficulty;
                        if (diff == 0) difficultyBonus = 1000;
                        else if (diff == 1) difficultyBonus = 500;
                    }
                    if (!IsBadReadPtr((void*)(app + 0x5E8), 4))
                        *(int*)((char*)app + 0x5E8) = savedTimeRemaining + levelBaseTime + difficultyBonus;
                }
                if (!IsBadReadPtr((void*)(app + 0x5E4), 4))
                    *(float*)((char*)app + 0x5E4) = savedPlayerScore;
            }
        } else if (isSameLevel && savedTimeRemaining > 0) {
            if (!IsBadReadPtr((void*)(app + 0x5E8), 4))
                *(int*)((char*)app + 0x5E8) = savedTimeRemaining;
        }
        wlog("[warp] level loaded OK\r\n", 24);
    }

    /* SHOUT: destination note first, then the bell. */
    if (g_bus) {
        hbus_set(g_bus, "sys.warp_dest", (float)(levelIdx + 1));
        hbus_ring(g_bus, "sys.warp");
    }

    newProfile = 0;
    if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4))
        newProfile = *(int*)((char*)app + APP_PROFILE_PTR);
    newBoard = 0;
    if (valid_ptr(newProfile) && !IsBadReadPtr((void*)(newProfile + PROFILE_BOARD_PTR), 4))
        newBoard = *(int*)((char*)newProfile + PROFILE_BOARD_PTR);
    if (valid_ptr(newBoard) && !IsBadReadPtr((void*)(newBoard + SCENE_FADE_ALPHA), 4))
        *(float*)((char*)newBoard + SCENE_FADE_ALPHA) = 1.0f;

    restoreMusicFade();
    g_warpBall = 0;
    g_whiteAlpha = 1.0f;
    g_phase = PHASE_REVEAL;
    g_phaseStartTime = g_gameClock;
}

/* ---- state machine (driven from onGameUpdate) ---- */
static void updateWarp(int app, int board, int ball)
{
    DWORD now = g_gameClock;
    DWORD elapsed;
    if (g_phase == PHASE_IDLE) return;

    if (board && !IsBadReadPtr((void*)(board + SCENE_FADE_ALPHA), 4)) {
        if (g_phase == PHASE_FLASH || g_phase == PHASE_FADE || g_phase == PHASE_REVEAL)
            *(float*)((char*)board + SCENE_FADE_ALPHA) = g_whiteAlpha;
    }

    /* Timeout abort before the timer freeze (same rule as v8). */
    if (g_phase == PHASE_RUMBLE || (g_phase == PHASE_FLASH && g_whiteAlpha < 0.99f)) {
        if (!IsBadReadPtr((void*)(app + APP_TIMER_FINISHED), 1)) {
            if (*((char*)app + APP_TIMER_FINISHED)) {
                if (ball && !IsBadReadPtr((void*)(ball + BALL_IMPACT_FREEZE), 4)) {
                    *(int*)((char*)ball + BALL_IMPACT_FREEZE) = 0;
                    if (!IsBadReadPtr((void*)(ball + BALL_RENDER_JITTER), 1))
                        *(char*)((char*)ball + BALL_RENDER_JITTER) = 0;
                    if (!IsBadReadPtr((void*)(ball + BALL_IN_TAR), 1))
                        *((char*)ball + BALL_IN_TAR) = 0;
                    /* White + alpha intentionally kept through the timeout. */
                }
                g_freezeTimer = 0;
                unblock_pause();
                g_phase = PHASE_IDLE;
                wlog("[warp] ABORT: timer expired mid-warp\r\n", 38);
                return;
            }
        }
    }

    switch (g_phase) {
    case PHASE_RUMBLE: {
        elapsed = now - g_phaseStartTime;
        if (!g_rumbleInit && ball) {
            g_rumbleInit = 1;
            block_pause();
            if (!IsBadReadPtr((void*)(ball + BALL_IMPACT_FREEZE), 4))
                *(int*)((char*)ball + BALL_IMPACT_FREEZE) = 1000;
            if (!IsBadReadPtr((void*)(ball + BALL_RENDER_JITTER), 1))
                *(char*)((char*)ball + BALL_RENDER_JITTER) = 1;
            startMusicFade();
            if (!IsBadReadPtr((void*)(ball + BALL_COLOR_R), 12)) {
                g_origBallR = *(float*)((char*)ball + BALL_COLOR_R);
                g_origBallG = *(float*)((char*)ball + BALL_COLOR_G);
                g_origBallB = *(float*)((char*)ball + BALL_COLOR_B);
                g_colorSaved = 1;
            }
        }
        /* Fade multiplier to WHITE (was blue in v8). */
        if (g_colorSaved && ball && !IsBadReadPtr((void*)(ball + BALL_COLOR_R), 12)) {
            float t = (float)elapsed / (float)RUMBLE_DURATION_MS;
            float r, g, b;
            if (t > 1.0f) t = 1.0f;
            r = g_origBallR + (TARGET_WHITE_R - g_origBallR) * t;
            g = g_origBallG + (TARGET_WHITE_G - g_origBallG) * t;
            b = g_origBallB + (TARGET_WHITE_B - g_origBallB) * t;
            *(float*)((char*)ball + BALL_COLOR_R) = r;
            *(float*)((char*)ball + BALL_COLOR_G) = g;
            *(float*)((char*)ball + BALL_COLOR_B) = b;
        }
        if (ball && !IsBadReadPtr((void*)(ball + BALL_ALPHA), 4)) {
            if (!IsBadReadPtr((void*)(ball + BALL_DEATH_PENDING), 1)) {
                if (*((char*)ball + BALL_DEATH_PENDING) == 0) {
                    float t = (float)elapsed / (float)RUMBLE_DURATION_MS;
                    if (t > 1.0f) t = 1.0f;
                    *(float*)((char*)ball + BALL_ALPHA) = 1.0f - (0.5f * t);
                }
            }
        }
        driveMusicFade();
        if (elapsed >= RUMBLE_DURATION_MS) {
            g_phase = PHASE_FLASH;
            g_phaseStartTime = now;
        }
        break;
    }
    case PHASE_FLASH: {
        DWORD remain;
        elapsed = now - g_phaseStartTime;
        if (elapsed < FLASH_PEAK_MS) {
            g_whiteAlpha = (float)elapsed / (float)FLASH_PEAK_MS;
        } else {
            remain = FLASH_DURATION_MS - elapsed;
            g_whiteAlpha = (float)remain / (float)(FLASH_DURATION_MS - FLASH_PEAK_MS);
            if (g_whiteAlpha < 0.0f) g_whiteAlpha = 0.0f;
        }
        if (g_whiteAlpha >= 0.99f && ball && !IsBadReadPtr((void*)(ball + BALL_ALPHA), 4)) {
            if (!IsBadReadPtr((void*)(ball + BALL_DEATH_PENDING), 1)) {
                if (*((char*)ball + BALL_DEATH_PENDING) == 0) {
                    *(float*)((char*)ball + BALL_ALPHA) = 0.0f;
                    if (!IsBadReadPtr((void*)(ball + BALL_IN_TAR), 1))
                        *((char*)ball + BALL_IN_TAR) = 1;
                    if (!g_freezeTimer) g_freezeTimer = 1;
                }
            }
        }
        driveMusicFade();
        if (elapsed >= FLASH_DURATION_MS) {
            g_whiteAlpha = 0.0f;
            g_phase = PHASE_HOLD;
            g_phaseStartTime = now;
        }
        break;
    }
    case PHASE_HOLD: {
        elapsed = now - g_phaseStartTime;
        g_whiteAlpha = 0.0f;
        if (ball && !IsBadReadPtr((void*)(ball + BALL_ALPHA), 4)) {
            if (!IsBadReadPtr((void*)(ball + BALL_DEATH_PENDING), 1)) {
                if (*((char*)ball + BALL_DEATH_PENDING) == 0)
                    *(float*)((char*)ball + BALL_ALPHA) = 0.0f;
            }
        }
        driveMusicFade();
        if (elapsed >= HOLD_DURATION_MS) {
            g_phase = PHASE_FADE;
            g_phaseStartTime = now;
        }
        break;
    }
    case PHASE_FADE: {
        elapsed = now - g_phaseStartTime;
        g_whiteAlpha = (float)elapsed / (float)FADE_DURATION_MS;
        if (g_whiteAlpha > 1.0f) g_whiteAlpha = 1.0f;
        if (ball && !IsBadReadPtr((void*)(ball + BALL_ALPHA), 4)) {
            if (!IsBadReadPtr((void*)(ball + BALL_DEATH_PENDING), 1)) {
                if (*((char*)ball + BALL_DEATH_PENDING) == 0)
                    *(float*)((char*)ball + BALL_ALPHA) = 0.0f;
            }
        }
        driveMusicFade();
        if (elapsed >= FADE_DURATION_MS) {
            g_whiteAlpha = 1.0f;
            g_phase = PHASE_LOAD;
            g_phaseStartTime = now;
        }
        break;
    }
    case PHASE_LOAD: {
        doLoadLevel(app, ball);
        break;
    }
    case PHASE_REVEAL: {
        elapsed = now - g_phaseStartTime;
        g_whiteAlpha = 1.0f - (float)elapsed / (float)REVEAL_DURATION_MS;
        if (g_whiteAlpha < 0.0f) g_whiteAlpha = 0.0f;
        if (elapsed >= REVEAL_DURATION_MS) {
            g_whiteAlpha = 0.0f;
            g_phase = PHASE_IDLE;
            g_cooldownUntil = g_gameClock + WARP_COOLDOWN_MS;
            unblock_pause();
            wlog("[warp] complete, cooldown on\r\n", 30);
        }
        break;
    }
    default: {
        g_freezeTimer = 0;
        unblock_pause();
        g_phase = PHASE_IDLE;
        break;
    }
    }
}

/* ---- one-shot install (from game_update, never DllMain) ---- */
static void one_shot_install(void)
{
    HMODULE hbass;
    if (g_installed) return;
    g_installed = 1;
    install_timer_caves();
    hbass = GetModuleHandleA("bass.dll");
    if (hbass)
        g_bassSetAttr = (bass_setattr_t)GetProcAddress(hbass, "BASS_ChannelSetAttributes");
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[warp] installed (bass push %s)\r\n",
            g_bassSetAttr ? "on" : "off");
        wlog(lbuf, n);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Level Warp"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    wlog("[BUS] log=level_warp.log warp HB+ v1\r\n", 38);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        wlog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    Ball* p;
    int app, board, ball;
    if (!g_api || !g_bus) return;
    one_shot_install();
    hb.ptr = g_api;

    app = get_app_raw();
    board = app ? profile_board(app) : 0;
    updateGameClock(board);

    p = hb.GetPlayer();
    ball = 0;
    if (p && !IsBadReadPtr(p, 0x300)) {
        float r = p->radius;
        if (r > 1.0f && r < 500.0f) ball = (int)p;
    }

    /* Keep tracking the warp ball if the player pointer moved. */
    if (g_phase != PHASE_IDLE) {
        if (g_warpBall && !valid_ptr(g_warpBall))
            g_warpBall = 0;
        if (!g_warpBall) g_warpBall = ball;
    }

    if (g_phase == PHASE_IDLE) {
        scanWarpNodes(ball);
        /* Twin may walk a WARP node too: scan tag-6 balls as travelers. */
        if (g_phase == PHASE_IDLE) {
            size_t m = 0, k;
            Ball** list = hb.GetEnemies(&m);
            if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
                for (k = 0; k < m; k++) {
                    char *b = (char*)list[k];
                    if (!b || IsBadReadPtr(b, 0xD00)) continue;
                    if (*(int*)(b + 0x18) != 0) continue;
                    if (IsBadReadPtr(b + BALLTAG_OFF, 1)) continue;
                    if (*(b + BALLTAG_OFF) != BALLTYPE_MIRROR) continue;
                    {
                        float r = *(float*)(b + 0x284);
                        if (r > 1.0f && r < 500.0f) { scanWarpNodes((int)b); break; }
                    }
                }
            }
        }
    }
    updateWarp(app, board, g_warpBall ? g_warpBall : ball);
}

static void reset_warp(const char *why)
{
    char lbuf[64];
    int n;
    g_phase = PHASE_IDLE;
    g_freezeTimer = 0;
    unblock_pause();
    restoreMusicFade();
    g_warpBall = 0;
    g_warpLevelIndex = -1;
    g_whiteAlpha = 0.0f;
    n = wsprintfA(lbuf, "[warp] reset (%s)\r\n", why);
    wlog(lbuf, n);
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { reset_warp("scene end"); }
static void __thiscall level_start_impl(void*) { reset_warp("level start"); }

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
