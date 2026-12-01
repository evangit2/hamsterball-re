/* hub_return v01 — hub-world cornerstone: warp-back travel + size permanence.
 *
 * Forked from size_carry v07 (one-shot save-at-N:GOAL-touch, restore-at-spawn,
 * speed paired radius/5.2). Adds two hub legs:
 *
 *   RETURN (intercept A): the results-dismiss click runs board+0x14 =
 *   0x4130A0 (verified live: fires with the race board, a3=0). Firing
 *   with a win pending ARMS the return. The next menu-button +0x14 fire
 *   (0x449750 — DONE on highscores, PLAY! on NEXT UP, verified live) is
 *   swallowed and schedules LOAD of HUB_SLOT next tick via
 *   App_StartPracticeRace(0x428C50, level_warp's call). Results + high
 *   scores show first; the hub builds where NEXT UP would have.
 *   A 0x40A920 builder hook stands as backstop (never needed so far).
 *   Timeout (no save): nothing arms, native chain untouched.
 *
 *   MINI (transform B): spawn on a new board transforms the carried size —
 *   leaving the hub through WARPMINI doubles it, returning to the hub halves
 *   it. WARP (no MINI) is full-size, no transform. Mini legs: small-in
 *   starts normal-sized (mini illusion), normal-in shows up double-sized;
 *   the round trip closes (hub-small->level-normal->hub-small).
 *   Speed always radius/5.2 (13->2.5, 26->5.0, 52->10.0 — the game's line).
 *
 *   OUTBOUND: S1 warp points (time_warp's pattern, same offsets): WARP(name)
 *   fires a direct full-size LOAD, WARPMINI(name) a mini leg (double on
 *   spawn; the hub return halves). 25u proximity, one LOAD per board.
 *   No event planes.
 *   INBOUND DEFAULT: S1 RETURN(name[,spawn]) points - the level declares
 *   its exits (win -> native LOAD of the race nearest the win spot,
 *   natural start; spawn# parsed + logged, dynamic spots later).
 *   Precedence: N:GOAL(name) file > nearest RETURN > static hub.
 *   Size carries (warp-like).
 *
 *   DYNAMIC HUB (C): N:GOAL(name) routes through slot 1 (rig-proven).
 *   Memory census: the parser truncates MB names to bare "N:GOAL" (all
 *   goals look identical live; the full suffix survives only in the raw
 *   file image). A repair cave (0x40CEA2, NUL byte 6, verify-or-skip,
 *   idempotent) covers files that keep the tail. The mod self-parses root
 *   Level1 (S1 START-set verify), records N:GOAL* centers; SAVE snapshots
 *   the ball pos and the tick resolver latches the nearest center within
 *   100u. The ball rests inside the trigger it touched (d^2 ~ 0), so
 *   nearest-wins: no spacing rule, just don't overlap triggers.
 *   Return swaps the latched file over root, LOADs slot 1, restores
 *   at spawn (disk pristine). Secret goals: several per level welcome.
 *
 * Proven patterns only:
 *   - BASS proxy + DllMain/CreateThread/Sleep(2000) (portal/ice)
 *   - Tick host 0x46C1F1 5B JMP (sig 5E 83 C4 08 C3)
 *   - DCE hook 0x40C5D0 8B JMP (portal_mod pattern)
 *   - Results hook 0x4130A0 entry JMP (landing-free, full-exe scan verified)
 *   - Board resolve App(0x5341E0)+0x220 profile +0x0C board, ball [board+0x2DE0]
 *   - Pause gate board+0x874, quit gate App+0x159
 *   - Game-folder logs only, no MessageBox, no %TEMP%.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_PAUSED_FLAG    0x874
#define BOARD_BALLDATA       0x2DE0
#define BOARD_MESHWORLD_PTR  0x8AC
#define BOARD_GOAL_FLAG      0xCD0

#define MW_SECTION3_PTR      0x480
#define MW_NODELIST_COUNT    0x898
#define MW_NODELIST_DATA     0xCA0
#define NODE_X_OFFSET        0x04
#define NODE_Y_OFFSET        0x08
#define NODE_Z_OFFSET        0x0C

#define BALL_POS_X           0x164
#define BALL_POS_Y           0x168
#define BALL_POS_Z           0x16C

#define WARP_TRIGGER_DIST_SQ 625.0f   /* 25u, time_warp's line */

#define BALL_RADIUS          0x284
#define BALL_SPEEDMULT         0x188   /* 2.5 shrunken, 5.0 normal (game pairs it with radius) */
#define BALL_DEATH_PENDING   0x2E9   /* unused (kept: offset doc) */

#define DISPATCH_COLLISION_EVENTS 0x0040C5D0   /* DCE: ECX=board, stack [ball, collEntry], RET 8 */
#define HOOK_GOALNAME          0x0040CEA2   /* mov esi,[ecx+0x864] (6B site) */
#define HOOK_GOALNAME_RET      (HOOK_GOALNAME + 6)

#define HOOK_RESULTS         0x004130A0   /* board+0x14 dismiss action; entry: cmpl $1,0xC(esp) / jne; callee cleans 12 */
#define HOOK_MENU            0x00449750   /* menu-button +0x14 action (DONE path); entry: mov/push/push; ret $0xc */
#define HOOK_BUILDER         0x0040A920   /* screen builder (3 callers); entry: mov fs:0; call-through + LOAD */
#define HOOK_DISPATCH        0x0046CEB8   /* LBUTTONDOWN dispatch; entry 8B + JMP (probe_click pattern) */
#define APP_START_RACE       0x00428C50   /* App_StartPracticeRace(app, idx): ECX=app, push idx */

#define RADIUS_MIN           1.0f
#define RADIUS_MAX           100.0f

#define MINI_MULT            2.0f         /* locked: x2 out of hub, /2 back */

static HMODULE g_bassReal = NULL;
static char g_modDir[MAX_PATH] = { 0 };

static float g_savedRadius = 0.0f;   /* 0 = no save pending */
static float g_saveBX = 0, g_saveBY = 0, g_saveBZ = 0;  /* SAVE-tick pos */
static int g_saveBValid = 0;
#define MAX_FILE_GOALS 8
static float g_fgoalCX[MAX_FILE_GOALS], g_fgoalCY[MAX_FILE_GOALS],
             g_fgoalCZ[MAX_FILE_GOALS], g_fgoalR[MAX_FILE_GOALS];
static float *g_s5x = NULL, *g_s5y = NULL, *g_s5z = NULL;
static int g_s5n = 0;
static int g_destLogged = -2;
static char g_fgoalName[MAX_FILE_GOALS][128];
static int g_fgoalN = 0;
static void set_hub_file(const char *nm);
static DWORD g_lastBoard = 0;
static int g_restored = 0;
static char g_hubFile[256] = { 0 }; /* N:GOAL(name) target: Levels\<name>.MESHWORLD */
static int g_hubArmed = 0;        /* dynamic hub armed: LOAD slot 1 + redirect file */
static DWORD g_dceSeenBoard = 0;   /* DCE-side one-save-per-board edge */
static DWORD g_warpSeenBoard = 0;   /* one warp LOAD per board edge */
static DWORD g_retSeenBoard = 0;    /* RETURN scan runs once per board */
#define MAX_RETURNS 8
static int g_retSlot[MAX_RETURNS];  /* this level's RETURN races */
static int g_retSpawn[MAX_RETURNS]; /* their spawn#s (parsed, deferred) */
static float g_retX[MAX_RETURNS], g_retY[MAX_RETURNS], g_retZ[MAX_RETURNS];
static int g_retN = 0;              /* RETURN points on this board */

static int g_hubSlot = 1;          /* hub_return.txt HUB_SLOT, default Warm-Up slot */
static int g_pendingLevel = 0;     /* >0 = LOAD this race index on next tick */
static int g_returning = 0;        /* LOAD was a hub return: halve on spawn */
static int g_hubExit = 0;          /* LOAD was a hub exit: double on spawn */
static int g_legMini = 0;         /* the current leg is a mini one (WARPMINI) */
static int g_armed = 0;            /* results-dismiss seen with a win: DONE goes home */
static int g_quitSeen = 0;         /* pause-menu button fired; tick sorts quit vs restart */
static DWORD g_quitBoard = 0;      /* board paused at the pause-menu note */
static int g_learnArmed = 0;        /* dyn filename came from a file scan */
static DWORD g_ioTrack[16] = { 0 }; /* tracked MESHWORLD/.cached handles */
static void track_handle(HANDLE h);
/* forward decls (defined later in file) */
static void swap_root_in(void);
static void swap_root_back(void);
static void learn_level_file(DWORD board);
static HANDLE WINAPI createfilew_hook(LPCWSTR p, DWORD a, DWORD b, LPSECURITY_ATTRIBUTES s, DWORD d, DWORD f, HANDLE t);
#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        (HOOK_TICK + 5)

static BYTE *g_tick_cave = NULL;
static BYTE *g_dce_stub = NULL;
static BYTE g_dce_original[8];
static void *g_dce_trampoline = NULL;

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
    log_path(path, "hub_return.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

static void txt_record(const char *tag, float radius) {
    char path[MAX_PATH];
    FILE *f;
    log_path(path, "hub_return.txt");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s radius=%.2f\n", tag, radius); fclose(f); }
}

/* ---- pending LOAD executor (level_warp pattern: App_StartPracticeRace) ---- */

static void run_pending_load(DWORD app) {
    int idx = g_pendingLevel;
    void *func;
    int appVal;
    if (idx < 1 || idx > 15) { g_pendingLevel = 0; return; }
    g_pendingLevel = 0;
    diag_logf("LOAD race=%d (returning=%d hubexit=%d)", idx, g_returning, g_hubExit);
    func = (void*)APP_START_RACE;
    appVal = (int)app;
    __asm__ volatile (
        "push %[idx]\n\t"
        "movl %[appVal], %%ecx\n\t"
        "call *%[func]\n\t"
        :
        : [func] "r" (func), [appVal] "r" (appVal), [idx] "r" (idx)
        : "eax", "edx", "ecx", "esp",
          "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)", "memory"
    );
}

/* ---- E:WARP(LevelName) -> race index (table copied from level_warp v4) ---- */

typedef struct { const char *meshName; int raceIndex; } LevelMapping;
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

static int findRaceIndex(const char *levelName) {
    int j;
    if (levelName[0] >= '1' && levelName[0] <= '9') {
        int num = atoi(levelName);
        if (num >= 1 && num <= 15) return num;
    }
    for (j = 0; levelMap[j].meshName; j++) {
        if (_stricmp(levelName, levelMap[j].meshName) == 0)
            return levelMap[j].raceIndex;
    }
    return -1;
}
/* ---- S1 RETURN(name[,spawn]) -> race slot (native LOAD, no swap) ----
 * The level declares its own exit: win here -> LOAD that race (natural
 * start; the spawn number is parsed, stored and logged, dynamic spots
 * come later). Name space = race display/short/tag/levelN/slot number,
 * case-insensitive, trailing " Race" stripped, unicode dashes folded:
 *   RETURN(Dizzy Race,3) / RETURN(dizzy) / RETURN(4) / RETURN(Warm-Up)
 * Precedence at a win: N:GOAL(name) file (touch-specific) > RETURN slot
 * (level default) > hub_return.txt slot (static hub). Size carries as-is
 * (warp-like); only hub returns halve. */
static int parse_return_args(const char *inner, char *raceOut, int raceCap, int *spawnOut) {
    const char *comma;
    int len;
    *spawnOut = 0;
    comma = strchr(inner, ',');
    if (comma) {
        *spawnOut = atoi(comma + 1);
        len = (int)(comma - inner);
    } else {
        len = (int)strlen(inner);
    }
    while (len > 0 && (inner[len - 1] == ' ' || inner[len - 1] == '\t')) len--;
    while (len > 0 && (*inner == ' ' || *inner == '\t')) { inner++; len--; }
    if (len <= 0 || len >= raceCap) return -1;
    memcpy(raceOut, inner, len);
    raceOut[len] = 0;
    return 0;
}
static int findRaceSlot(const char *race) {
    /* normalize: UTF-8 en/em/hyphen dashes -> '-', strip trailing " race" */
    char tmp[64];
    int i, n = 0;
    size_t L;
    for (i = 0; race[i] && n < (int)sizeof(tmp) - 1; ) {
        /* unsigned: plain (char)0x80 never == 0x80 (rig-harness caught) */
        unsigned char c0 = (unsigned char)race[i];
        unsigned char c1 = (unsigned char)race[i + 1];
        unsigned char c2 = (unsigned char)race[i + 2];
        if (c0 == 0xE2 && ((c1 == 0x80 && c2 >= 0x90 && c2 <= 0x94) ||
                           (c1 == 0x88 && c2 == 0x92))) {
            tmp[n++] = '-'; i += 3;
        } else {
            tmp[n++] = race[i++];
        }
    }
    tmp[n] = 0;
    while (n > 0 && (tmp[n - 1] == ' ' || tmp[n - 1] == '\t')) tmp[--n] = 0;
    L = strlen(tmp);
    if (L > 5 && _strnicmp(tmp + L - 5, " race", 5) == 0) {
        tmp[L - 5] = 0;
        n = (int)(L - 5);
        while (n > 0 && (tmp[n - 1] == ' ' || tmp[n - 1] == '\t')) tmp[--n] = 0;
    }
    if (!tmp[0]) return -1;
    return findRaceIndex(tmp);
}

/* S1 RETURN scan: same live-S1 walk as the warp scan (presence only -
 * the level declares its exits; the nearest one to the win spot is used).
 * Every valid RETURN point is recorded with its position; unknown race
 * names log and keep scanning. */
static void scan_return_node(DWORD board) {
    DWORD meshWorld, section3, nodeCount, nodeDataArray, entry;
    const char *name;
    int i;
    if (board == g_retSeenBoard) return;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD_PTR), 4)) return;
    meshWorld = *(DWORD*)((char*)board + BOARD_MESHWORLD_PTR);
    if (!meshWorld || IsBadReadPtr((void*)meshWorld, 0x1000)) return;
    section3 = *(DWORD*)((char*)meshWorld + MW_SECTION3_PTR);
    if (!section3 || IsBadReadPtr((void*)section3, 0x1000)) return;
    nodeCount = *(DWORD*)((char*)section3 + MW_NODELIST_COUNT);
    nodeDataArray = *(DWORD*)((char*)section3 + MW_NODELIST_DATA);
    if (nodeCount <= 0 || nodeCount > 1000) return;
    if (!nodeDataArray || IsBadReadPtr((void*)nodeDataArray, nodeCount * 4)) return;
    for (i = 0; i < (int)nodeCount; i++) {
        const char *start, *end;
        char inner[64], race[64];
        int len, slot, spawn;
        entry = *(DWORD*)((char*)nodeDataArray + i * 4);
        if (!entry || IsBadReadPtr((void*)entry, 16)) continue;
        name = *(const char**)((char*)entry);
        if (!name || IsBadReadPtr(name, 64)) continue;
        if (_strnicmp(name, "RETURN(", 7) != 0) continue;
        start = name + 7;
        end = strchr(start, ')');
        if (!end) continue;
        len = (int)(end - start);
        if (len <= 0 || len >= (int)sizeof(inner)) continue;
        strncpy(inner, start, len);
        inner[len] = 0;
        if (parse_return_args(inner, race, sizeof(race), &spawn) != 0) continue;
        slot = findRaceSlot(race);
        if (slot < 1 || slot > 15) {
            diag_logf("RETURN unknown race=%s (ignored)", race);
            continue;
        }
        if (g_retN >= MAX_RETURNS) {
            diag_logf("RETURN overflow (max %d, ignored)", MAX_RETURNS);
            continue;
        }
        g_retSlot[g_retN] = slot;
        g_retSpawn[g_retN] = spawn;
        g_retX[g_retN] = *(float*)((char*)entry + NODE_X_OFFSET);
        g_retY[g_retN] = *(float*)((char*)entry + NODE_Y_OFFSET);
        g_retZ[g_retN] = *(float*)((char*)entry + NODE_Z_OFFSET);
        diag_logf("RETURN #%d race=%s slot=%d spawn=%d at=(%.0f,%.0f,%.0f)",
                  g_retN, race, slot, spawn,
                  g_retX[g_retN], g_retY[g_retN], g_retZ[g_retN]);
        g_retN++;
    }
    g_retSeenBoard = board;   /* scanned: silent until next board */
}
/* Nearest RETURN to the win spot (the SAVE snapshot: ball pos at the
 * winning touch). Returns index or -1. */
static int nearest_return(void) {
    int bi = -1, k;
    float bd = 0.0f;
    if (g_retN <= 0 || !g_saveBValid) return -1;
    for (k = 0; k < g_retN; k++) {
        float dx = g_saveBX - g_retX[k];
        float dy = g_saveBY - g_retY[k];
        float dz = g_saveBZ - g_retZ[k];
        float d = dx * dx + dy * dy + dz * dz;
        if (bi < 0 || d < bd) { bi = k; bd = d; }
    }
    return bi;
}

/* Win-destination scheduler, shared by tournament DONE and TT dismiss:
 * N:GOAL(name) file (touch-specific) > nearest RETURN (level default) >
 * static hub slot. Dyn/static hub returns halve on spawn (g_returning);
 * RETURN carries size as-is (warp-like, g_returning=0). */
static void schedule_win_destination(const char *why) {
    if (g_hubFile[0]) {
        g_pendingLevel = 1;
        g_returning = 1;
        g_hubExit = 0;
        swap_root_in();   /* dyn target over root before slot-1 LOAD */
        diag_logf("RETURN %s: dyn file=%s swap over root, LOAD 1 next tick",
                  why, g_hubFile);
    } else {
        int ri = nearest_return();
        if (ri >= 0) {
            g_pendingLevel = g_retSlot[ri];
            g_returning = 0;
            g_hubExit = 0;
            diag_logf("RETURN %s: nearest #%d race slot=%d spawn=%d (native LOAD, natural start)",
                      why, ri, g_retSlot[ri], g_retSpawn[ri]);
        } else {
            g_pendingLevel = g_hubSlot;
            g_returning = 1;
            g_hubExit = 0;
            diag_logf("RETURN %s: static hub slot=%d", why, g_hubSlot);
        }
    }
}
/* S1 warp-point scan (time_warp's pattern, verbatim offsets).
 * WARP(LevelName) = full-size warp (no transform, same as time_warp).
 * WARPMINI(LevelName) = mini leg (double on spawn; the hub return halves).
 * 25u proximity, one LOAD per board (the LOAD destroys the board). */
static void scan_warp_nodes(DWORD board, DWORD ball) {
    DWORD meshWorld, section3, nodeCount, nodeDataArray, entry;
    const char *name;
    float ballX, ballY, ballZ;
    int i;
    if (board == g_warpSeenBoard) return;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD_PTR), 4)) return;
    meshWorld = *(DWORD*)((char*)board + BOARD_MESHWORLD_PTR);
    if (!meshWorld || IsBadReadPtr((void*)meshWorld, 0x1000)) return;
    section3 = *(DWORD*)((char*)meshWorld + MW_SECTION3_PTR);
    if (!section3 || IsBadReadPtr((void*)section3, 0x1000)) return;
    nodeCount = *(DWORD*)((char*)section3 + MW_NODELIST_COUNT);
    nodeDataArray = *(DWORD*)((char*)section3 + MW_NODELIST_DATA);
    if (nodeCount <= 0 || nodeCount > 1000) return;
    if (!nodeDataArray || IsBadReadPtr((void*)nodeDataArray, nodeCount * 4)) return;
    ballX = *(float*)(ball + BALL_POS_X);
    ballY = *(float*)(ball + BALL_POS_Y);
    ballZ = *(float*)(ball + BALL_POS_Z);
    for (i = 0; i < (int)nodeCount; i++) {
        float nodeX, nodeY, nodeZ, dx, dy, dz, distSq;
        const char *start, *end;
        char levelName[64];
        int len, idx, mini;
        entry = *(DWORD*)((char*)nodeDataArray + i * 4);
        if (!entry || IsBadReadPtr((void*)entry, 16)) continue;
        name = *(const char**)((char*)entry);
        if (!name || IsBadReadPtr(name, 8)) continue;
        mini = (_strnicmp(name, "WARPMINI(", 9) == 0);
        if (!mini && _strnicmp(name, "WARP(", 5) != 0) continue;
        nodeX = *(float*)((char*)entry + NODE_X_OFFSET);
        nodeY = *(float*)((char*)entry + NODE_Y_OFFSET);
        nodeZ = *(float*)((char*)entry + NODE_Z_OFFSET);
        dx = ballX - nodeX; dy = ballY - nodeY; dz = ballZ - nodeZ;
        distSq = dx * dx + dy * dy + dz * dz;
        if (distSq >= WARP_TRIGGER_DIST_SQ) continue;
        start = strchr(name, '(');
        if (!start) continue;
        start++;
        end = strchr(start, ')');
        if (!end) continue;
        len = (int)(end - start);
        if (len <= 0 || len >= (int)sizeof(levelName)) continue;
        strncpy(levelName, start, len);
        levelName[len] = 0;
        idx = findRaceIndex(levelName);
        if (idx < 1 || idx > 15) continue;
        g_warpSeenBoard = board;
        g_pendingLevel = idx;
        g_hubExit = mini ? 1 : 0;
        g_legMini = mini;
        g_returning = 0;
        diag_logf("WARP point level=%s race=%d mini=%d", levelName, idx, mini);
        return;
    }
}

static void tick_handler(void) {
    DWORD app, profile, board, ballData, ball;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;

    /* A scheduled level LOAD runs here, before any board gates: at menus
     * there is no board, and the whole point is building one. */
    if (g_pendingLevel > 0) {
        run_pending_load(app);
        return;
    }

    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;

    /* Pause-menu note outstanding: quit (board gone) loads the hub at 13;
     * a new board is a restart (natural size); same board unpaused is
     * a resume. Still paused = user still in the menus, keep waiting. */
    if (g_quitSeen) {
        if (!board) {
            g_savedRadius = 13.0f;          /* half of normal, per spec */
            g_pendingLevel = g_hubSlot;
            g_returning = 1;
            g_hubExit = 0;
            g_hubArmed = 0; g_hubFile[0] = 0;   /* quit goes to the plain hub */
            g_learnArmed = 0;
            g_legMini = 0;
            g_armed = 0;
            g_quitSeen = 0; g_quitBoard = 0;
            diag_logf("QUIT: hub=%d at 13.0 next tick", g_hubSlot);
            return;   /* pending LOAD runs next tick, pre-board */
        }
        if (board != g_quitBoard) {
            g_quitSeen = 0; g_quitBoard = 0;
            diag_logf("RESTART: natural size (board=%08X)", board);
        } else if (!IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)
                   && !*((BYTE*)board + BOARD_PAUSED_FLAG)) {
            g_quitSeen = 0; g_quitBoard = 0;
            diag_logf("RESUMED (board=%08X)", board);
        }
    }
    if (!board) return;
    if (!profile) return;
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
        g_armed = 0;
        learn_level_file(board);   /* builder 0x40A920 never fires; learn here */
    }

    scan_warp_nodes(board, ball);
    scan_return_node(board);

    /* Destination resolution (every frame while a SAVE is pending without
     * a hub file): the game repaired the name to bare N:GOAL, so match
     * the ball against the file-parsed goal spheres. Single goal =
     * direct; multi = nearest center within 500u. Latches on first
     * match; logs only on change. */
    if (g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX &&
        !g_hubFile[0] && g_fgoalN > 0 && g_saveBValid) {
        float bx = g_saveBX;
        float by = g_saveBY;
        float bz = g_saveBZ;
        int bi = -1, k;
        float bd = 1e30f;
        for (k = 0; k < g_fgoalN; k++) {
            float dx, dy, dz, d;
            if (g_fgoalR[k] < 0) continue;
            dx = bx - g_fgoalCX[k]; dy = by - g_fgoalCY[k];
            dz = bz - g_fgoalCZ[k]; d = dx*dx + dy*dy + dz*dz;
            if (d < bd) { bd = d; bi = k; }
        }
        if (bi != g_destLogged) {
            g_destLogged = bi;
            diag_logf("DESTCHK ball=(%.0f,%.0f,%.0f) bi=%d bd=%.0f goals=%d",
                      bx, by, bz, bi, bd, g_fgoalN);
            /* 100u gate: the ball rests inside the trigger it touched.
             * Anything farther is a pass-through/eject artifact (rig-proven:
             * teleports tunnel through and respawn ~600u away). */
            if (bi >= 0 && bd <= 10000.0f) {
                diag_logf("DEST %s near=%.0f", g_fgoalName[bi], bd);
                set_hub_file(g_fgoalName[bi]);
            } else {
                diag_logf("DEST none near=%.0f", bd);
            }
        }
    }

    /* Level start: transform the carried size for hub legs, then consume
     * the pending save exactly once and hand off. No save pending after
     * transform = do nothing (game runs size normally). Leaving a mini
     * leg: win at any size returns at half that size; full-size legs
     * carry the win size unchanged. Quit (pause menu) loads the hub
     * at half of normal (13); restart naturally starts at normal. */
    if (!g_restored) {
        g_restored = 1;
        if (g_returning && g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
            if (g_legMini) {
                g_savedRadius /= MINI_MULT;
                diag_logf("MINI return: halved to %.2f", g_savedRadius);
            } else {
                diag_logf("MINI return: full-size win %.2f carried", g_savedRadius);
            }
            g_legMini = 0;   /* leg closed at the hub door */
        }
        if (g_hubExit && g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
            g_savedRadius *= MINI_MULT;
            diag_logf("MINI exit: doubled to %.2f", g_savedRadius);
        }
        g_returning = 0;
        g_hubExit = 0;
        /* hubFile is sticky (survives spawns; quit/learn-parens manage it) */
        swap_root_back();   /* parse complete: hub board exists, restore disk */
        if (g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
            float spd = g_savedRadius / 5.2f;   /* the game's line: 13->2.5, 26->5.0, 52->10.0 */
            *(float*)(ball + BALL_RADIUS) = g_savedRadius;
            *(float*)(ball + BALL_SPEEDMULT) = spd;
            diag_logf("RESTORE radius=%.2f speed=%.1f consumed", g_savedRadius, spd);
            txt_record("RESTORE", g_savedRadius);
        }
        g_savedRadius = 0.0f;
    }
}

/* N:GOAL(name): dynamic hub file. (name) -> Levels\<name>.MESHWORLD,
 * loaded through slot 1 (Warm-Up's constructor). Bare N:GOAL (no parens)
 * = static hub slot from hub_return.txt. Path chars rejected outright. */
static void set_hub_file(const char *nm) {
    const char *open, *close, *name;
    int len;
    char base[128];
    /* paren form N:GOAL(name); bare suffix N:GOALname also names a file */
    open = strchr(nm, '(');
    if (open) {
        open++;
        close = strchr(open, ')');
        if (!close) { g_hubArmed = 0; g_hubFile[0] = 0; return; }
        len = (int)(close - open);
        name = open;
    } else if (nm[6] && nm[6] != '(') {
        name = nm + 6;
        len = (int)strlen(name);
    } else {
        g_hubArmed = 0; g_hubFile[0] = 0; return;
    }
    if (len <= 0 || len > 100) { g_hubArmed = 0; g_hubFile[0] = 0; return; }
    {
        strncpy(base, name, len);
        base[len] = 0;
        if (strchr(base, '\\') || strchr(base, '/') || strchr(base, ':') || strstr(base, "..")) {
            diag_logf("DYNHUB rejected (path chars): %s", base);
            g_hubArmed = 0; g_hubFile[0] = 0; return;
        }
        if (strchr(base, '.'))
            snprintf(g_hubFile, sizeof(g_hubFile), "Levels\\%s", base);
        else
            snprintf(g_hubFile, sizeof(g_hubFile), "Levels\\%s.MESHWORLD", base);
        g_hubArmed = 1;
        diag_logf("DYNHUB file=%s", g_hubFile);
    }
}

/* ---- builder-time self-parse + mod-side goal detection ----
 * The game exact-matches event names (rig-proven) AND race level reads
 * bypass every file hook (rig-proven: no level1 open/read via game-IAT
 * hooks, strace, or lookup probe while gameplay runs). So neither byte
 * patching nor name learning can ride the game's own IO. Instead the mod
 * reads the level file itself at level build (builder 0x40A920, a1==slot):
 * slot 1 lives at root Level1.MESHWORLD (rig-proven: Levels\ copy ignored).
 * Paren goals found there are tested mod-side every tick (sphere around the
 * goal quad); on entry the mod SAVEs + forces the native win (board+0xCD0).
 * The RETURN leg then temp-swaps the dyn target over root Level1, LOADs
 * slot 1, and restores root at spawn. Disk ends pristine. */
static DWORD g_goalSeenBoard = 0;
static char g_fileStarts[8][64];
static int g_fileNStarts = 0;
static int g_inModIO = 0;          /* mod's own file ops: hooks bypass */
static BYTE *g_swapBackup = NULL;
static DWORD g_swapBackupLen = 0;
static int g_swapped = 0;

typedef struct { const BYTE *p; const BYTE *end; } Cursor;
static DWORD cur_u32(Cursor *c) {
    DWORD v = 0;
    if (c->p + 4 <= c->end) { memcpy(&v, c->p, 4); c->p += 4; }
    return v;
}
static float cur_f(Cursor *c) {
    float v = 0;
    if (c->p + 4 <= c->end) { memcpy(&v, c->p, 4); c->p += 4; }
    return v;
}
static const char *cur_str(Cursor *c, int *outLen) {
    int len = (int)cur_u32(c);
    const char *s = (const char*)c->p;
    if (len < 0) len = 0;
    if (c->p + len > c->end) len = (int)(c->end - c->p);
    c->p += len;
    if (outLen) *outLen = len;
    return s;
}
/* N:GOAL is unique even as a prefix: any N:GOAL* entry (paren or bare
 * suffix) is a goal. The game repairs to bare N:GOAL; the mod recovers
 * the destination from its own file parse. */
static int is_goal_paren(const char *s, int len) {
    return len > 6 && s[0] == 'N' && s[1] == ':' && s[2] == 'G' &&
           s[3] == 'O' && s[4] == 'A' && s[5] == 'L';
}
static void skip_material(Cursor *c) {
    const BYTE *mat = c->p;
    int has_tex = 0;
    if (c->p + 76 > c->end) { c->p = c->end; return; }
    memcpy(&has_tex, mat + 72, 4);
    c->p += 76;
    if (has_tex) { int tl; cur_str(c, &tl); }
}
/* S6 walk: record N:GOAL(name) entries (name + hub file only; the game
 * detects natively after the TRUNC reload, so no geometry is needed).
 * Unknown sections are advanced past, never interpreted. */
static void walk_octree(Cursor *c, int depth) {
    int i, sub, geoms;
    float f;
    for (i = 0; i < 6; i++) f = cur_f(c);
    (void)f;
    sub = (int)cur_u32(c);
    if (sub > 0) {
        if (depth > 24) return;
        for (i = 0; i < sub; i++) walk_octree(c, depth + 1);
        return;
    }
    geoms = (int)cur_u32(c);
    for (i = 0; i < geoms; i++) {
        int nlen, paren, strips, s, gi = -1;
        int scount = 0;
        int st_tris[64], st_voff[64];
        const char *nm = cur_str(c, &nlen);
        paren = is_goal_paren(nm, nlen);
        if (paren && g_fgoalN < MAX_FILE_GOALS) {
            /* record only; the tick resolver picks the touched one at SAVE */
            int L = nlen < 127 ? nlen : 127;
            gi = g_fgoalN;
            memcpy(g_fgoalName[gi], nm, L);
            g_fgoalName[gi][L] = 0;
            g_fgoalN++;
        }
        skip_material(c);
        strips = (int)cur_u32(c);
        for (s = 0; s < strips; s++) {
            int tris = (int)cur_u32(c);
            int voff = (int)cur_u32(c);
            if (gi >= 0 && scount < 64) {
                st_tris[scount] = tris;
                st_voff[scount] = voff;
                scount++;
            }
        }
        if (gi >= 0 && g_s5x && scount > 0) {
            /* bbox over referenced S5 verts -> center + radius */
            float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f,
                  mnz = 1e30f, mxz = -1e30f;
            int got = 0, a, k;
            for (a = 0; a < scount; a++) {
                for (k = 0; k < st_tris[a] + 2; k++) {
                    int vi = st_voff[a] + k;
                    float vx, vy, vz;
                    if (vi < 0 || vi >= g_s5n) continue;
                    vx = g_s5x[vi]; vy = g_s5y[vi]; vz = g_s5z[vi];
                    if (vx < mnx) mnx = vx; if (vx > mxx) mxx = vx;
                    if (vy < mny) mny = vy; if (vy > mxy) mxy = vy;
                    if (vz < mnz) mnz = vz; if (vz > mxz) mxz = vz;
                    got++;
                }
            }
            if (got > 0) {
                float dx = (mxx - mnx) / 2, dy = (mxy - mny) / 2,
                      dz = (mxz - mnz) / 2;
                g_fgoalCX[gi] = (mnx + mxx) / 2;
                g_fgoalCY[gi] = (mny + mxy) / 2;
                g_fgoalCZ[gi] = (mnz + mxz) / 2;
                g_fgoalR[gi] = dx*dx + dy*dy + dz*dz;   /* R^2, no libm */
                diag_logf("FILEGOAL %s c=(%.0f,%.0f,%.0f)",
                          g_fgoalName[gi], g_fgoalCX[gi], g_fgoalCY[gi],
                          g_fgoalCZ[gi]);
            }
        }
        if (c->p >= c->end) return;
    }
}
static void self_parse_level(const char *path) {
    FILE *f;
    BYTE *buf = NULL;
    long len = 0;
    Cursor c;
    int n, i, vcount;
    g_fgoalN = 0;
    g_destLogged = -2;
    for (i = 0; i < MAX_FILE_GOALS; i++) g_fgoalR[i] = -1.0f;
    g_learnArmed = 0;
    g_inModIO = 1;
    f = fopen(path, "rb");
    if (!f) { diag_logf("PARSE no file %s", path); g_inModIO = 0; return; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len > 0 && len < 8 * 1024 * 1024) {
        buf = (BYTE*)malloc(len);
        if (buf && fread(buf, 1, len, f) != (size_t)len) { free(buf); buf = NULL; }
    }
    fclose(f);
    g_inModIO = 0;
    if (!buf) { diag_logf("PARSE read fail %s", path); return; }
    c.p = buf; c.end = buf + len;
    n = (int)cur_u32(&c);                       /* S1 ref points */
    g_fileNStarts = 0;
    for (i = 0; i < n; i++) {
        int tl; DWORD hm;
        const char *rn = cur_str(&c, &tl);
        cur_f(&c); cur_f(&c); cur_f(&c); cur_f(&c); cur_f(&c); cur_f(&c);
        if (tl > 5 && rn[0] == 'S' && rn[1] == 'T' && rn[2] == 'A' &&
            rn[3] == 'R' && rn[4] == 'T' && g_fileNStarts < 8) {
            int L = tl < 63 ? tl : 63, k, dup = 0;
            char tmp[64];
            memcpy(tmp, rn, L); tmp[L] = 0;
            for (k = 0; k < g_fileNStarts; k++)
                if (!strcmp(g_fileStarts[k], tmp)) { dup = 1; break; }
            if (!dup) { strcpy(g_fileStarts[g_fileNStarts], tmp); g_fileNStarts++; }
        }
        hm = cur_u32(&c);
        if (hm & 0xFF) skip_material(&c);
        if (c.p >= c.end) break;
    }
    n = (int)cur_u32(&c);                       /* S2 splines */
    for (i = 0; i < n; i++) {
        int tl, pc, k;
        cur_str(&c, &tl);
        pc = (int)cur_u32(&c);
        for (k = 0; k < pc * 3; k++) cur_f(&c);
        if (c.p >= c.end) break;
    }
    n = (int)cur_u32(&c);                       /* S3 lights */
    for (i = 0; i < n; i++) {
        int t = (int)cur_u32(&c), k;
        if (t == 0) for (k = 0; k < 9; k++) cur_f(&c);
        if (c.p >= c.end) break;
    }
    for (i = 0; i < 6; i++) cur_f(&c);          /* S4 colors */
    vcount = (int)cur_u32(&c);                  /* S5 verts: store pool */
    if (g_s5x) { free(g_s5x); free(g_s5y); free(g_s5z); g_s5x = NULL; }
    g_s5n = 0;
    if (vcount > 0 && vcount < 1000000 &&
        c.p + (long)vcount * 32 <= c.end) {
        int vi;
        g_s5x = (float*)malloc(vcount * 4);
        g_s5y = (float*)malloc(vcount * 4);
        g_s5z = (float*)malloc(vcount * 4);
        if (g_s5x && g_s5y && g_s5z) {
            for (vi = 0; vi < vcount; vi++) {
                /* S5 file order is straight x,y,z */
                g_s5x[vi] = cur_f(&c);
                g_s5y[vi] = cur_f(&c);
                g_s5z[vi] = cur_f(&c);
                cur_f(&c); cur_f(&c); cur_f(&c); cur_f(&c); cur_f(&c);
                if (c.p >= c.end) break;
            }
            g_s5n = vcount;
        }
    }
    if (c.p < c.end) walk_octree(&c, 0);
    diag_logf("PARSE done %s goals=%d", path, g_fgoalN);
    free(buf);
}
/* Learn the current board's hub goals from root Level1 (the slot-1 file;
 * builder 0x40A920 never fires in race flows, so the tick's new-board
 * edge is the trigger). S1 START-set equality gates arming (file S1
 * order/positions are NOT preserved live, rig-proven). */
static void learn_level_file(DWORD board) {
    DWORD mw;
    char path[MAX_PATH];
    g_fgoalN = 0;
    g_retN = 0;
    g_learnArmed = 0;
    g_goalSeenBoard = 0;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD_PTR), 4)) return;
    mw = *(DWORD*)(board + BOARD_MESHWORLD_PTR);
    if (!mw || IsBadReadPtr((void*)mw, 0x1000)) { diag_logf("LEARN no MW"); return; }
    {
        char liveStarts[16][64];
        char savedHub[256];
        int savedArmed, nLive = 0, ok = 1, k2;
        snprintf(path, sizeof(path), "%s\\Level1.MESHWORLD", g_modDir);
        strncpy(savedHub, g_hubFile, sizeof(savedHub) - 1);
        savedHub[sizeof(savedHub) - 1] = 0;
        savedArmed = g_hubArmed;
        self_parse_level(path);   /* fills g_fgoal* + g_fileStarts */
        do {
            DWORD s3, arr;
            int i, n;
            if (IsBadReadPtr((void*)(mw + MW_SECTION3_PTR), 4)) break;
            s3 = *(DWORD*)((char*)mw + MW_SECTION3_PTR);
            if (!s3 || IsBadReadPtr((void*)s3, 0x1000)) break;
            if (IsBadReadPtr((void*)(s3 + MW_NODELIST_COUNT + 4), 4)) break;
            n = *(int*)((char*)s3 + MW_NODELIST_COUNT);
            if (n < 0 || n > 1000) break;
            arr = *(DWORD*)((char*)s3 + MW_NODELIST_DATA);
            if (n > 0 && (!arr || IsBadReadPtr((void*)arr, 4))) break;
            for (i = 0; i < n && nLive < 16; i++) {
                DWORD e0, nm;
                char nb[64];
                int j;
                e0 = *(DWORD*)((char*)arr + i * 4);
                if (!e0 || IsBadReadPtr((void*)e0, 16)) continue;
                nm = *(DWORD*)(char*)e0;
                if (!nm || nm < 0x10000 || IsBadReadPtr((void*)nm, 8)) continue;
                for (j = 0; j < 63; j++) {
                    char ch;
                    if (IsBadReadPtr((void*)(nm + j), 1)) break;
                    ch = *(const char*)(nm + j);
                    if (ch == 0) break;
                    nb[j] = ch;
                }
                nb[j] = 0;
                if (j > 5 && nb[0] == 'S' && nb[1] == 'T' && nb[2] == 'A' &&
                    nb[3] == 'R' && nb[4] == 'T') {
                    int dup = 0;
                    for (k2 = 0; k2 < nLive; k2++)
                        if (!strcmp(liveStarts[k2], nb)) { dup = 1; break; }
                    if (!dup) { strcpy(liveStarts[nLive], nb); nLive++; }
                }
            }
        } while (0);
        if (nLive != g_fileNStarts) ok = 0;
        else {
            for (k2 = 0; k2 < g_fileNStarts && ok; k2++) {
                int f2, has = 0;
                for (f2 = 0; f2 < nLive; f2++)
                    if (!strcmp(g_fileStarts[k2], liveStarts[f2])) { has = 1; break; }
                if (!has) ok = 0;
            }
        }
        if (ok && g_fileNStarts > 0) {
            diag_logf("LEARN verified slot1 (starts=%d)", g_fileNStarts);
            /* fresh board, fresh destination: the tick resolver re-latches
             * it from the next SAVE. (Mismatch boards keep the chain.) */
            g_hubFile[0] = 0;
            g_hubArmed = 0;
        } else {
            diag_logf("LEARN MISMATCH filestarts=%d livestarts=%d: goals OFF", g_fileNStarts, nLive);
            g_fgoalN = 0;
            g_learnArmed = 0;
            strncpy(g_hubFile, savedHub, sizeof(g_hubFile) - 1);
            g_hubFile[sizeof(g_hubFile) - 1] = 0;
            g_hubArmed = savedArmed;
        }
    }
}
/* Temp-swap the dyn target over root Level1 for the slot-1 LOAD, restore
 * at spawn (parse complete then). Disk ends pristine. */
static void swap_root_in(void) {
    char root[MAX_PATH], src[MAX_PATH], *base;
    FILE *f;
    BYTE *buf;
    long len;
    size_t got;
    if (!g_hubArmed || !g_hubFile[0] || g_swapped) return;
    snprintf(root, sizeof(root), "%s\\Level1.MESHWORLD", g_modDir);
    base = strrchr(g_hubFile, '\\');
    base = base ? base + 1 : g_hubFile;
    snprintf(src, sizeof(src), "%s\\%s", g_modDir, g_hubFile);
    g_inModIO = 1;
    f = fopen(src, "rb");
    if (!f) {   /* fall back: root dir copy of the bare name */
        snprintf(src, sizeof(src), "%s\\%s", g_modDir, base);
        f = fopen(src, "rb");
    }
    if (!f) { diag_logf("SWAP missing target, fallback stock"); g_inModIO = 0; return; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (len > 0 && len < 8 * 1024 * 1024) ? (BYTE*)malloc(len) : NULL;
    got = buf ? fread(buf, 1, len, f) : 0;
    fclose(f);
    if (!buf || (long)got != len) { free(buf); g_inModIO = 0; return; }
    f = fopen(root, "rb");
    if (f) {
        long rlen;
        fseek(f, 0, SEEK_END); rlen = ftell(f); fseek(f, 0, SEEK_SET);
        g_swapBackup = (rlen > 0 && rlen < 8 * 1024 * 1024) ? (BYTE*)malloc(rlen) : NULL;
        if (g_swapBackup && fread(g_swapBackup, 1, rlen, f) == (size_t)rlen)
            g_swapBackupLen = rlen;
        else { free(g_swapBackup); g_swapBackup = NULL; g_swapBackupLen = 0; }
        fclose(f);
    }
    if (g_swapBackup) {
        f = fopen(root, "wb");
        if (f) { fwrite(buf, 1, len, f); fclose(f); g_swapped = 1; }
        else { free(g_swapBackup); g_swapBackup = NULL; }
    }
    free(buf);
    g_inModIO = 0;
    diag_logf("SWAP %s over root (%ldB, backup %uB)", src, len, (unsigned)g_swapBackupLen);
}
static void swap_root_back(void) {
    if (!g_swapped || !g_swapBackup) return;
    {
        char root[MAX_PATH];
        FILE *f;
        snprintf(root, sizeof(root), "%s\\Level1.MESHWORLD", g_modDir);
        g_inModIO = 1;
        f = fopen(root, "wb");
        if (f) { fwrite(g_swapBackup, 1, g_swapBackupLen, f); fclose(f); }
        g_inModIO = 0;
    }
    free(g_swapBackup); g_swapBackup = NULL; g_swapBackupLen = 0; g_swapped = 0;
    diag_logf("SWAP restored root");
}
/* N:GOAL touch save (DCE handler).
 * DCE is __thiscall: ECX=board, stack: [ball, collEntry], RET 0x8.
 * pair[0]=type/board, pair[1]=MeshBuffer, name at MB+0x864 (portal proof).
 * One save per board (DCE fires every frame while touching). Outbound
 * warps are S1 points now (scan_warp_nodes, time_warp's pattern). */
static void __cdecl dce_handler(DWORD board, DWORD ball, DWORD collEntry) {
    DWORD *pair, mb, namePtr;
    const char *nm;
    float r;
    if (!collEntry) return;
    pair = (DWORD*)collEntry;
    if (IsBadReadPtr(pair, 8)) return;
    if (!pair[1]) return;
    mb = pair[1];
    if (IsBadReadPtr((void*)mb, 0x868)) return;
    namePtr = *(DWORD*)(mb + 0x864);
    if (!namePtr || namePtr < 0x10000) return;
    if (IsBadReadPtr((void*)namePtr, 16)) return;
    nm = (const char*)namePtr;
    if (!nm[0]) return;
    if (strncmp(nm, "N:GOAL", 6) == 0) {
        if (board == g_dceSeenBoard) return;
        if (!ball || ball < 0x10000) return;
        if (IsBadReadPtr((void*)(ball + BALL_RADIUS), 4)) return;
        r = *(float*)(ball + BALL_RADIUS);
        if (r < RADIUS_MIN || r > RADIUS_MAX) return;
        g_dceSeenBoard = board;
        g_savedRadius = r;
        g_saveBX = *(float*)(ball + BALL_POS_X);
        g_saveBY = *(float*)(ball + BALL_POS_Y);
        g_saveBZ = *(float*)(ball + BALL_POS_Z);
        g_saveBValid = 1;
        g_destLogged = -2;
        diag_logf("SAVE radius=%.2f (N:GOAL touch nm=%s) at=(%.0f,%.0f,%.0f)",
                  r, nm, g_saveBX, g_saveBY, g_saveBZ);
        diag_logf("SAVE mb=%08X nmptr=%08X pair0=%08X coll=%08X board=%08X",
                  mb, namePtr, pair[0], collEntry, board);
        /* exact destination when the live name still carries its suffix
         * (memory scan: the parser usually truncates to bare "N:GOAL",
         * so this is a backstop; the tick's nearest-match is the workhorse).
         * Falls back to the tick's 100u nearest-match when bare. */
        if (nm[6] != 0) {
            /* live suffix: chunked-copy (page-safe, flat probes can fail
             * near page ends), then resolve. L==0 falls to capture. */
            char full[140];
            int L = 0;
            memcpy(full, "N:GOAL", 6);
            while (L < 120) {
                if (IsBadReadPtr((void*)(namePtr + 6 + (L & ~15)), 16)) break;
                if (!nm[6 + L]) break;
                full[6 + L] = nm[6 + L];
                L++;
            }
            if (L > 0) {
                full[6 + L] = 0;
                set_hub_file(full);
                diag_logf("DESTEXACT live suffix (hubFile=%s)", g_hubFile);
            }
        }
        txt_record("SAVE", r);
        return;
    }
}

/* ---- dynamic hub file redirect (CreateFileA IAT swap) ----
 * N:GOAL(name) returns through slot 1 (Warm-Up's constructor) while the
 * game asks for levels\level1.*. The hook swaps that one path for the
 * named file (existence-checked, fallback = real Level1). level1.cached
 * is failed outright so a stale cache can never shadow the target. */
#define HOOK_CREATEFILEA 0x004CF0F4   /* IAT slot: call *0x4CF0F4 x2 proven */
#define HOOK_CREATEFILEW 0x004CF10C   /* IAT slot (level loads may use W) */
#define HOOK_READFILE    0x004CF0F0   /* IAT slot */
#define HOOK_CLOSEHANDLE 0x004CF0EC   /* IAT slot (import-walk verified) */
#define HOOK_MAPVIEW     0x004CF104   /* IAT slot */

typedef HANDLE (WINAPI *CFA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *CFW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static CFA_t g_realCFA = NULL;
static CFW_t g_realCFW = NULL;

static int __cdecl has_level1_core(const char *p) {
    /* case-insensitive "level1" not followed by another digit
     * (so level10..15 never match). */
    const char *q = p;
    while (*q) {
        if ((*q == 'l' || *q == 'L') &&
            (q[1] == 'E' || q[1] == 'e') &&
            (q[2] == 'V' || q[2] == 'v') &&
            (q[3] == 'E' || q[3] == 'e') &&
            (q[4] == 'L' || q[4] == 'l') &&
            q[5] == '1') {
            if (q[6] < '0' || q[6] > '9') return 1;
        }
        q++;
    }
    return 0;
}

static HANDLE WINAPI createfile_hook(LPCSTR lpFileName, DWORD acc, DWORD share,
                                     LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                     DWORD flags, HANDLE tmpl) {
    HANDLE h;
    if (g_inModIO) return g_realCFA(lpFileName, acc, share, sa, disp, flags, tmpl);
    if (lpFileName && g_hubArmed && g_hubFile[0] &&
        !IsBadReadPtr(lpFileName, 8) && !IsBadStringPtrA(lpFileName, 260)) {
        char tmp[260];
        int i;
        for (i = 0; i < 259 && lpFileName[i]; i++)
            tmp[i] = (lpFileName[i] >= 'A' && lpFileName[i] <= 'Z') ?
                     (char)(lpFileName[i] + 32) : lpFileName[i];
        tmp[i] = 0;
        if (has_level1_core(tmp)) {
            if (strstr(tmp, ".cached")) {
                SetLastError(ERROR_FILE_NOT_FOUND);
                diag_logf("DYNHUB cache killed (%s)", lpFileName);
                return INVALID_HANDLE_VALUE;
            }
            if (strstr(tmp, ".meshworld")) {
                if (GetFileAttributesA(g_hubFile) != 0xFFFFFFFF) {
                    HANDLE dh;
                    diag_logf("DYNHUB redirect -> %s", g_hubFile);
                    dh = g_realCFA(g_hubFile, acc, share, sa, disp, flags, tmpl);
                    if (dh != INVALID_HANDLE_VALUE) track_handle(dh);
                    return dh;
                }
                diag_logf("DYNHUB missing, fallback Level1");
            }
        }
    }
    h = g_realCFA(lpFileName, acc, share, sa, disp, flags, tmpl);
    /* Track level-geometry files for the in-flight name scan. */
    if (h != INVALID_HANDLE_VALUE && lpFileName &&
        !IsBadReadPtr(lpFileName, 8) && !IsBadStringPtrA(lpFileName, 64)) {
        char tmp[64];
        int i;
        for (i = 0; i < 63 && lpFileName[i]; i++)
            tmp[i] = (lpFileName[i] >= 'A' && lpFileName[i] <= 'Z') ?
                     (char)(lpFileName[i] + 32) : lpFileName[i];
        tmp[i] = 0;
        if (strstr(tmp, ".meshworld") || strstr(tmp, ".cached"))
            track_handle(h);
        if (strstr(tmp, "level")) {
            char op[300];
            int oi;
            for (oi = 0; oi < 299 && lpFileName[oi]; oi++) op[oi] = lpFileName[oi];
            op[oi] = 0;
            diag_logf("OPEN-A %s h=%08X", op, (unsigned)h);
        }
    }
    return h;
}

static void build_cfa_hook(void) {
    DWORD oldProt;
    g_realCFA = (CFA_t)*(DWORD*)HOOK_CREATEFILEA;
    if (!g_realCFA) { diag_logf("HOOK: CreateFileA IAT empty - skipped"); return; }
    VirtualProtect((void*)HOOK_CREATEFILEA, 4, PAGE_EXECUTE_READWRITE, &oldProt);
    *(DWORD*)HOOK_CREATEFILEA = (DWORD)&createfile_hook;
    FlushInstructionCache(GetCurrentProcess(), (void*)HOOK_CREATEFILEA, 4);
    diag_logf("HOOK: CreateFileA IAT installed (was=%08X)", (unsigned)g_realCFA);
    g_realCFW = (CFW_t)*(DWORD*)HOOK_CREATEFILEW;
    if (g_realCFW) {
        VirtualProtect((void*)HOOK_CREATEFILEW, 4, PAGE_EXECUTE_READWRITE, &oldProt);
        *(DWORD*)HOOK_CREATEFILEW = (DWORD)&createfilew_hook;
        FlushInstructionCache(GetCurrentProcess(), (void*)HOOK_CREATEFILEW, 4);
        diag_logf("HOOK: CreateFileW IAT installed (was=%08X)", (unsigned)g_realCFW);
    }
}


/* (ReadFile/CloseHandle/MapView in-flight scan removed 2026-12-01:
 * race level reads bypass game-IAT file hooks entirely (rig-proven:
 * no level1 open/read observed via hooks or strace while gameplay runs),
 * so the scan could never fire. Learning now happens via builder-time
 * self-parse of the level file; goal detection is mod-side.) */

static void track_handle(HANDLE h) {
    int t;
    for (t = 0; t < 16; t++) if (!g_ioTrack[t]) { g_ioTrack[t] = (DWORD)h; return; }
    g_ioTrack[0] = (DWORD)h;
}

/* Wide-string ext check: trailing ".meshworld"/".cached", ASCII-only. */
static int w_has_level_ext(LPCWSTR p) {
    int len = 0, i;
    if (!p || IsBadReadPtr(p, 4)) return 0;
    while (len < 260 && p[len]) len++;
    if (len < 8 || len >= 260) return 0;
    {
        /* last 10 chars vs ".meshworld" (10), last 7 vs ".cached" (7) */
        WCHAR tail[12];
        for (i = 0; i < 10; i++) {
            WCHAR c = p[len - 10 + i];
            if (c >= 'A' && c <= 'Z') c += 32;
            tail[i] = c;
        }
        tail[10] = 0;
        {
            int ok = 1;
            for (i = 0; i < 10; i++) if (tail[i] != L".meshworld"[i]) { ok = 0; break; }
            if (ok) return 1;
            ok = 1;
            for (i = 0; i < 7; i++) if (tail[3 + i] != L".cached"[i]) { ok = 0; break; }
            if (ok) return 1;
        }
    }
    return 0;
}

/* Narrow a wide path (ASCII fold) for the level1-core match. */
static void w_to_narrow(LPCWSTR p, char *out, int outsz) {
    int i;
    for (i = 0; i < outsz - 1 && p[i]; i++) {
        WCHAR c = p[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)(c & 0x7F);
    }
    out[i] = 0;
}

static HANDLE WINAPI createfilew_hook(LPCWSTR lpFileName, DWORD acc, DWORD share,
                                      LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                      DWORD flags, HANDLE tmpl) {
    HANDLE h;
    if (g_inModIO) return g_realCFW(lpFileName, acc, share, sa, disp, flags, tmpl);
    if (lpFileName && !IsBadReadPtr(lpFileName, 4)) {
        if (g_hubArmed && g_hubFile[0] && !IsBadStringPtrW(lpFileName, 260)) {
            char tmp[260];
            w_to_narrow(lpFileName, tmp, sizeof(tmp));
            if (has_level1_core(tmp)) {
                if (strstr(tmp, ".cached")) {
                    SetLastError(ERROR_FILE_NOT_FOUND);
                    diag_logf("DYNHUB cache killed (W)");
                    return INVALID_HANDLE_VALUE;
                }
                if (strstr(tmp, ".meshworld")) {
                    if (GetFileAttributesA(g_hubFile) != 0xFFFFFFFF) {
                        WCHAR wdyn[MAX_PATH];
                        HANDLE dh;
                        MultiByteToWideChar(CP_ACP, 0, g_hubFile, -1, wdyn, MAX_PATH);
                        diag_logf("DYNHUB redirect (W) -> %s", g_hubFile);
                        dh = g_realCFW(wdyn, acc, share, sa, disp, flags, tmpl);
                        if (dh != INVALID_HANDLE_VALUE) track_handle(dh);
                        return dh;
                    }
                    diag_logf("DYNHUB missing, fallback Level1");
                }
            }
        }
        if (w_has_level_ext(lpFileName)) {
            h = g_realCFW(lpFileName, acc, share, sa, disp, flags, tmpl);
            if (h != INVALID_HANDLE_VALUE) track_handle(h);
            {
                char op[300];
                int oi, wi;
                for (oi = 0, wi = 0; oi < 299 && lpFileName[wi]; oi++, wi++)
                    op[oi] = (char)(lpFileName[wi] & 0x7F);
                op[oi] = 0;
                diag_logf("OPEN-W %s h=%08X", op, (unsigned)h);
            }
            return h;
        }
        /* wider net: any W path with "level" in it (extensionless?) */
        {
            char tmp[260];
            w_to_narrow(lpFileName, tmp, sizeof(tmp));
            if (strstr(tmp, "level")) {
                h = g_realCFW(lpFileName, acc, share, sa, disp, flags, tmpl);
                diag_logf("OPEN-WLEVEL %s h=%08X", tmp, (unsigned)h);
                return h;
            }
        }
    }
    return g_realCFW(lpFileName, acc, share, sa, disp, flags, tmpl);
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

/* ---- DCE hook (portal_mod pattern: 8B JMP + trampoline + stub) ---- */

static void build_dce_trampoline(void) {
    BYTE *code = (BYTE*)alloc_exec(16);
    memcpy(code, g_dce_original, 8);
    code[8] = 0xE9;
    *(DWORD*)(code + 9) = (DWORD)(DISPATCH_COLLISION_EVENTS + 8) - (DWORD)(code + 13);
    g_dce_trampoline = code;
}

static void build_dce_stub(void) {
    /* At entry: ECX=board, [ESP+4]=ball, [ESP+8]=collEntry.
     * pushad (32) + pushfd (4): [ESP+36]=ret, [ESP+40]=ball, [ESP+44]=collEntry.
     * Push collEntry, ball, board(ECX); call dce_handler; add esp,12. */
    BYTE *code = (BYTE*)alloc_exec(64);
    int i = 0;
    code[i++] = 0x60;  /* pushad */
    code[i++] = 0x9C;  /* pushfd */
    code[i++] = 0xFF; code[i++] = 0x74; code[i++] = 0x24; code[i++] = 0x2C;
    code[i++] = 0xFF; code[i++] = 0x74; code[i++] = 0x24; code[i++] = 0x2C;
    code[i++] = 0x51;  /* push ecx */
    code[i++] = 0xE8;
    *(DWORD*)(code + i) = (DWORD)&dce_handler - (DWORD)(code + i + 4);
    i += 4;
    code[i++] = 0x83; code[i++] = 0xC4; code[i++] = 0x0C;
    code[i++] = 0x9D;  /* popfd */
    code[i++] = 0x61;  /* popad */
    code[i++] = 0xB8;
    *(DWORD*)(code + i) = (DWORD)g_dce_trampoline;
    i += 4;
    code[i++] = 0xFF; code[i++] = 0xE0;
    g_dce_stub = code;
}

static void install_dce_hook(void) {
    BYTE patch[8];
    memcpy(g_dce_original, (void*)DISPATCH_COLLISION_EVENTS, 8);
    build_dce_trampoline();
    build_dce_stub();
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)g_dce_stub - DISPATCH_COLLISION_EVENTS - 5;
    patch[5] = 0x90; patch[6] = 0x90; patch[7] = 0x90;
    patch_bytes(DISPATCH_COLLISION_EVENTS, patch, 8);
    diag_logf("HOOK: DCE installed");
}

/* ---- goal-name repair cave (0x40CEA2, 6B site) ----
 * The goal handler matches MB names with repz cmpsb against "N:GOAL\0"
 * (length 7, NUL included). Suffixed entries arrive with a junk tail at
 * byte 6 (parse never NULs it), so they always miss and stay silent.
 * This cave NULs byte 6 for any N:GOAL* name before the compare, so the
 * whole native path sees a clean bare N:GOAL: native win + results.
 * Idempotent (bare goals already have [6]==0). No regs clobbered
 * (mem-vs-imm compares only, flags via pushfd/popfd). */
static void install_goalname_hook(void) {
    static const BYTE expect[6] = { 0x8B, 0xB1, 0x64, 0x08, 0x00, 0x00 };
    BYTE *c;
    int i;
    if (memcmp((const void*)HOOK_GOALNAME, expect, 6) != 0) {
        diag_logf("HOOK: goalname bytes mismatch - skipped (safe)");
        return;
    }
    c = alloc_exec(64);
    if (!c) return;
    i = 0;
    c[i++] = 0x8B; c[i++] = 0xB1; c[i++] = 0x64; c[i++] = 0x08;
    c[i++] = 0x00; c[i++] = 0x00;              /* stolen mov esi,[ecx+864] */
    c[i++] = 0x9C;                             /* pushfd */
    c[i++] = 0x81; c[i++] = 0xFE;              /* cmp esi,0x10000 */
    *(DWORD*)(c + i) = 0x10000; i += 4;
    c[i++] = 0x72; c[i++] = 26;                /* jb done */
    c[i++] = 0x81; c[i++] = 0x3E;              /* cmp dword [esi],"N:GO" */
    *(DWORD*)(c + i) = 0x4F473A4E; i += 4;
    c[i++] = 0x75; c[i++] = 18;                /* jne done */
    c[i++] = 0x66; c[i++] = 0x81; c[i++] = 0x7E; c[i++] = 0x04;
    c[i++] = 0x41; c[i++] = 0x4C;              /* cmp word [esi+4],"AL" */
    c[i++] = 0x75; c[i++] = 10;                /* jne done */
    c[i++] = 0x80; c[i++] = 0x7E; c[i++] = 0x06; c[i++] = 0x00;
                                               /* cmp byte [esi+6],0 */
    c[i++] = 0x74; c[i++] = 4;                 /* je done */
    c[i++] = 0xC6; c[i++] = 0x46; c[i++] = 0x06; c[i++] = 0x00;
                                               /* mov byte [esi+6],0 */
    c[i++] = 0x9D;                             /* done: popfd */
    c[i++] = 0xE9;
    *(DWORD*)(c + i) = (DWORD)HOOK_GOALNAME_RET - ((DWORD)c + i + 4);
    {
        BYTE patch[6];
        patch[0] = 0xE9;
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_GOALNAME - 5;
        patch[5] = 0x90;
        patch_bytes(HOOK_GOALNAME, patch, 6);
        diag_logf("HOOK: goalname repair installed");
    }
}

/* ---- results-dismiss hook (0x4130A0, board+0x14 action) ----
 * __thiscall: ECX=obj, stack [a1, a2, a3], callee cleans 12 (ret $0xc).
 * Entry bytes: 83 7C 24 0C 01 (cmpl $1) + 75 27 (jne) = 7B, JMP+2NOP.
 * Full-exe landing scan: no jumps into [entry, entry+7). Swallow (return 1)
 * when the dismiss carries a win (save>0): schedule hub LOAD on next tick.
 * Otherwise return 0 (call through, native chain untouched). */
static int __cdecl results_handler(DWORD obj, DWORD a1, DWORD a2, DWORD a3) {
    DWORD app, mode;
    diag_logf("RESULTS fire obj=%08X a1=%u a3=%u save=%.2f", obj, (unsigned)a1, (unsigned)a3, g_savedRadius);
    /* a1/a2 = click coords; a3 is the fire code (game's own gate: cmpl $1).
     * The dismiss click (results shown, user moving on) arms the return.
     * Tournament: the next menu-button fire (DONE / PLAY!) goes home.
     * Time trial (App+0x23C==1): the dismiss goes straight to the race
     * list, so schedule the hub LOAD right here. */
    if (g_savedRadius >= RADIUS_MIN && g_savedRadius <= RADIUS_MAX) {
        if (!g_armed) { g_armed = 1; diag_logf("ARMED (save=%.2f)", g_savedRadius); }
        app = *(DWORD*)APP_PTR;
        mode = app ? *(DWORD*)(app + 0x23C) : 0;
        if (mode == 1 && !g_pendingLevel) {
            schedule_win_destination("TT");
        }
    }
    return 0;
}

static BYTE *g_res_stub = NULL;
static BYTE g_res_original[7];
static void *g_res_trampoline = NULL;

static void build_results_hook(void) {
    static const BYTE expect[7] = { 0x83, 0x7C, 0x24, 0x0C, 0x01, 0x75, 0x27 };
    BYTE *code, *cave;
    BYTE patch[7];
    int i;
    if (memcmp((const void*)HOOK_RESULTS, expect, 7) != 0) {
        diag_logf("HOOK: results bytes mismatch - skipped (safe)");
        return;
    }
    code = alloc_exec(24);
    if (!code) return;
    memcpy(g_res_original, (void*)HOOK_RESULTS, 7);
    /* Trampoline: replay cmpl, but the stolen jne is rel8 (dies on move).
     * Emit jne-FAR (0F 85) to the real target 0x4130CE, then E9 back. */
    code[0] = 0x83; code[1] = 0x7C; code[2] = 0x24; code[3] = 0x0C; code[4] = 0x01;
    code[5] = 0x0F; code[6] = 0x85;
    *(DWORD*)(code + 7) = (DWORD)(HOOK_RESULTS + 0x2E) - (DWORD)(code + 11);
    code[11] = 0xE9;
    *(DWORD*)(code + 12) = (DWORD)(HOOK_RESULTS + 7) - (DWORD)(code + 16);
    g_res_trampoline = code;
    /* stub: pushad+pushfd; [ESP+36]=ret,[ESP+40]=a1,[ESP+44]=a2,[ESP+48]=a3.
     * push a3,a2,a1,ecx; call results_handler; add esp,16.
     * eax!=0: popfd,popad, ret $0xC (swallow). else: popfd,popad, jmp trampoline. */
    cave = alloc_exec(96);
    if (!cave) return;
    g_res_stub = cave;
    i = 0;
    cave[i++] = 0x60; cave[i++] = 0x9C;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0x51;
    cave[i++] = 0xE8;
    *(DWORD*)(cave + i) = (DWORD)&results_handler - (DWORD)(cave + i + 4);
    i += 4;
    cave[i++] = 0x83; cave[i++] = 0xC4; cave[i++] = 0x10;
    cave[i++] = 0x85; cave[i++] = 0xC0;
    cave[i++] = 0x9D; cave[i++] = 0x61;
    cave[i++] = 0x75; cave[i++] = 0x06;   /* jnz swallow */
    cave[i++] = 0xB8;
    *(DWORD*)(cave + i) = (DWORD)g_res_trampoline; i += 4;
    cave[i++] = 0xFF; cave[i++] = 0xE0;   /* jmp trampoline */
    cave[i++] = 0xC2; cave[i++] = 0x0C; cave[i++] = 0x00;  /* swallow: ret $0xC */
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)cave - HOOK_RESULTS - 5;
    patch[5] = 0x90; patch[6] = 0x90;
    patch_bytes(HOOK_RESULTS, patch, 7);
    diag_logf("HOOK: results installed");
}

/* DONE is a menu-class button: its +0x14 fires here. Swallow when armed. */
static int __cdecl menu_handler(DWORD obj, DWORD a1, DWORD a2, DWORD a3) {
    DWORD app, profile, board;
    diag_logf("MENU fire obj=%08X armed=%d save=%.2f", obj, g_armed, g_savedRadius);
    (void)a1; (void)a2; (void)a3;
    if (g_armed) {
        schedule_win_destination("armed: DONE swallowed");
        diag_logf("RETURN armed: DONE swallowed, hub=%d swap=%d file=%s next tick (save=%.2f)",
                  g_pendingLevel, g_swapped, g_hubFile, g_savedRadius);
        return 1;
    }
    /* A menu button fired while a race board sits paused: pause-menu
     * territory (QUIT / RESTART / OPTIONS). Note it; the tick sorts out
     * quit (board gone -> hub at 13) vs restart/resume (board alive). */
    app = *(DWORD*)APP_PTR;
    profile = app ? *(DWORD*)(app + APP_PROFILE_PTR) : 0;
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;
    if (board && board >= 0x10000 && !IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)
        && *((BYTE*)board + BOARD_PAUSED_FLAG)) {
        g_quitSeen = 1;
        g_quitBoard = board;
        diag_logf("PAUSEMENU note (board=%08X)", board);
    }
    return 0;
}

static BYTE *g_menu_stub = NULL;
static BYTE g_menu_original[6];
static void *g_menu_trampoline = NULL;

static void build_menu_hook(void) {
    static const BYTE expect[6] = { 0x8B, 0x44, 0x24, 0x08, 0x56, 0x57 };
    BYTE *code, *cave;
    BYTE patch[6];
    int i;
    if (memcmp((void*)HOOK_MENU, expect, 6) != 0) {
        diag_logf("HOOK: menu bytes mismatch - skipped (safe)");
        return;
    }
    code = alloc_exec(16);
    if (!code) return;
    memcpy(g_menu_original, (void*)HOOK_MENU, 6);
    memcpy(code, g_menu_original, 6);
    code[6] = 0xE9;
    *(DWORD*)(code + 7) = (DWORD)(HOOK_MENU + 6) - (DWORD)(code + 11);
    g_menu_trampoline = code;
    cave = alloc_exec(96);
    if (!cave) return;
    g_menu_stub = cave;
    i = 0;
    cave[i++] = 0x60; cave[i++] = 0x9C;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x30;
    cave[i++] = 0x51;
    cave[i++] = 0xE8;
    *(DWORD*)(cave + i) = (DWORD)&menu_handler - (DWORD)(cave + i + 4);
    i += 4;
    cave[i++] = 0x83; cave[i++] = 0xC4; cave[i++] = 0x10;
    cave[i++] = 0x85; cave[i++] = 0xC0;
    cave[i++] = 0x9D; cave[i++] = 0x61;
    cave[i++] = 0x75; cave[i++] = 0x06;
    cave[i++] = 0xB8;
    *(DWORD*)(cave + i) = (DWORD)g_menu_trampoline; i += 4;
    cave[i++] = 0xFF; cave[i++] = 0xE0;
    cave[i++] = 0xC2; cave[i++] = 0x0C; cave[i++] = 0x00;
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)cave - HOOK_MENU - 5;
    patch[5] = 0x90;
    patch_bytes(HOOK_MENU, patch, 6);
    diag_logf("HOOK: menu installed");
}

/* The screen builder: every dismiss-chain screen passes through here.
 * Never swallow (caller conventions vary) — just schedule the hub LOAD
 * when armed. The next tick replaces the building screen with the hub. */
static int __cdecl builder_handler(DWORD obj, DWORD a1) {
    diag_logf("BUILDER fire obj=%08X a1=%u armed=%d save=%.2f", obj, (unsigned)a1, g_armed, g_savedRadius);
    if (g_armed && !g_pendingLevel) {
        g_pendingLevel = g_hubFile[0] ? 1 : g_hubSlot;
        g_returning = 1;
        g_hubExit = 0;
        diag_logf("RETURN builder: hub=%d file=%s next tick", g_pendingLevel, g_hubFile);
    }
    /* Fresh level: reset file-goal state (learn happens on the tick's
     * new-board edge; builder 0x40A920 never fires in race flows). */
    g_fgoalN = 0;
    g_learnArmed = 0;
    g_goalSeenBoard = 0;
    return 0;
}

static BYTE *g_builder_stub = NULL;
static BYTE g_builder_original[6];
static void *g_builder_trampoline = NULL;

static void build_builder_hook(void) {
    static const BYTE expect[6] = { 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00 };
    BYTE *code, *cave;
    BYTE patch[6];
    int i;
    if (memcmp((void*)HOOK_BUILDER, expect, 6) != 0) {
        diag_logf("HOOK: builder bytes mismatch - skipped (safe)");
        return;
    }
    code = alloc_exec(16);
    if (!code) return;
    memcpy(g_builder_original, (void*)HOOK_BUILDER, 6);
    memcpy(code, g_builder_original, 6);
    code[6] = 0xE9;
    *(DWORD*)(code + 7) = (DWORD)(HOOK_BUILDER + 6) - (DWORD)(code + 11);
    g_builder_trampoline = code;
    cave = alloc_exec(96);
    if (!cave) return;
    g_builder_stub = cave;
    i = 0;
    cave[i++] = 0x60; cave[i++] = 0x9C;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x28;
    cave[i++] = 0x51;
    cave[i++] = 0xE8;
    *(DWORD*)(cave + i) = (DWORD)&builder_handler - (DWORD)(cave + i + 4);
    i += 4;
    cave[i++] = 0x83; cave[i++] = 0xC4; cave[i++] = 0x08;
    cave[i++] = 0x9D; cave[i++] = 0x61;
    cave[i++] = 0xB8;
    *(DWORD*)(cave + i) = (DWORD)g_builder_trampoline; i += 4;
    cave[i++] = 0xFF; cave[i++] = 0xE0;
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)cave - HOOK_BUILDER - 5;
    patch[5] = 0x90;
    patch_bytes(HOOK_BUILDER, patch, 6);
    diag_logf("HOOK: builder installed");
}

/* LBUTTONDOWN dispatch logger: names the screen + slot per click. */
static void __cdecl dispatch_handler(DWORD scr, DWORD x, DWORD y) {
    DWORD vtbl = 0, slot = 0;
    if (!IsBadReadPtr((void*)scr, 4)) {
        vtbl = *(DWORD*)scr;
        /* slot lives in the VTABLE (*0x5C(edx)), not the object */
        if (vtbl && !IsBadReadPtr((void*)(vtbl + 0x5C), 4)) slot = *(DWORD*)(vtbl + 0x5C);
    }
    diag_logf("CLICK scr=%08X vtbl=%08X slot5C=%08X x=%u y=%u armed=%d",
              scr, vtbl, slot, (unsigned)x, (unsigned)y, g_armed);
}

static BYTE *g_disp_stub = NULL;
static BYTE g_disp_original[8];
static void *g_disp_trampoline = NULL;

static void build_dispatch_hook(void) {
    /* Stolen 8: ff 52 5c (call *0x5C(edx)) + e9 xx xx xx xx (jmp rel32, dies
     * on move). Trampoline: replay call + jmp-FAR to 0x46CF70. Probe1 ran
     * this exact shape through a full results chain. */
    BYTE *code, *cave;
    BYTE patch[8];
    int i;
    code = alloc_exec(16);
    if (!code) return;
    memcpy(g_disp_original, (void*)HOOK_DISPATCH, 8);
    if (memcmp(g_disp_original, "\xFF\x52\x5C\xE9", 4) != 0) {
        diag_logf("HOOK: dispatch bytes mismatch - skipped (safe)");
        return;
    }
    code[0] = 0xFF; code[1] = 0x52; code[2] = 0x5C;
    code[3] = 0xE9;
    *(DWORD*)(code + 4) = (DWORD)0x0046CF70 - (DWORD)(code + 8);
    cave = alloc_exec(96);
    if (!cave) return;
    g_disp_stub = cave;
    i = 0;
    cave[i++] = 0x60; cave[i++] = 0x9C;
    /* At entry: ECX=ESI=screen, stack [x][y][0][ret] (the call hasn't
     * executed — no ret on top). After pushad+pushfd (ESP=E-36): x=[E+0],
     * y=[E+4]. Push y then x via constant disp 0x28, then ECX. */
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x28;
    cave[i++] = 0xFF; cave[i++] = 0x74; cave[i++] = 0x24; cave[i++] = 0x28;
    cave[i++] = 0x51;
    cave[i++] = 0xE8;
    *(DWORD*)(cave + i) = (DWORD)&dispatch_handler - (DWORD)(cave + i + 4);
    i += 4;
    cave[i++] = 0x83; cave[i++] = 0xC4; cave[i++] = 0x0C;
    cave[i++] = 0x9D; cave[i++] = 0x61;
    cave[i++] = 0xB8;
    *(DWORD*)(cave + i) = (DWORD)code; i += 4;
    cave[i++] = 0xFF; cave[i++] = 0xE0;
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)cave - HOOK_DISPATCH - 5;
    patch[5] = 0x90; patch[6] = 0x90; patch[7] = 0x90;
    patch_bytes(HOOK_DISPATCH, patch, 8);
    diag_logf("HOOK: dispatch installed");
}

static void read_config(void) {
    char path[MAX_PATH], line[128];
    FILE *f;
    log_path(path, "hub_return.txt");
    f = fopen(path, "r");
    if (!f) {
        f = fopen(path, "w");
        if (f) { fprintf(f, "HUB_SLOT=1\n"); fclose(f); }
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "HUB_SLOT=%d", &g_hubSlot) == 1) {
            if (g_hubSlot < 1) g_hubSlot = 1;
            if (g_hubSlot > 15) g_hubSlot = 15;
        }
    }
    fclose(f);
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
    read_config();
    diag_logf("=== HUB_RETURN v01 LOADED (hub=%d) ===", g_hubSlot);
    build_tick_hook();
    install_dce_hook();
    install_goalname_hook();
    build_results_hook();
    build_menu_hook();
    build_builder_hook();
    build_dispatch_hook();
    /* IAT hooks already live (DllMain); caves need settled code. */
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        {
            /* IAT swaps run HERE (not the delayed thread): the game opens
             * and parses level files in the first 2s, before init_thread
             * wakes. IAT slots are load-fixed so no settling wait is needed.
             * Caves stay on the thread (byte patterns need settled code). */
            char path[MAX_PATH];
            GetModuleFileNameA(NULL, path, MAX_PATH);
            *strrchr(path, '\\') = 0;
            strncpy(g_modDir, path, MAX_PATH - 1);
            build_cfa_hook();
            diag_logf("=== HUB_RETURN DllMain: IAT hooks live ===\r\n");
        }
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
