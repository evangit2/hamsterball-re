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
 *   No event planes, no fade phases in v01.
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
static DWORD g_lastBoard = 0;
static int g_restored = 0;
static DWORD g_dceSeenBoard = 0;   /* DCE-side one-save-per-board edge */
static DWORD g_warpSeenBoard = 0;  /* one warp LOAD per board edge */

static int g_hubSlot = 1;          /* hub_return.txt HUB_SLOT, default Warm-Up slot */
static int g_pendingLevel = 0;     /* >0 = LOAD this race index on next tick */
static int g_returning = 0;        /* LOAD was a hub return: halve on spawn */
static int g_hubExit = 0;          /* LOAD was a hub exit: double on spawn */
static int g_legMini = 0;         /* the current leg is a mini one (WARPMINI) */
static int g_armed = 0;            /* results-dismiss seen with a win: DONE goes home */
static int g_quitSeen = 0;         /* pause-menu button fired; tick sorts quit vs restart */
static DWORD g_quitBoard = 0;      /* board paused at the pause-menu note */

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
    }

    scan_warp_nodes(board, ball);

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
        diag_logf("SAVE radius=%.2f (N:GOAL touch)", r);
        txt_record("SAVE", r);
        return;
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
            g_pendingLevel = g_hubSlot;
            g_returning = 1;
            g_hubExit = 0;
            diag_logf("RETURN TT: hub=%d next tick", g_hubSlot);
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
        g_pendingLevel = g_hubSlot;
        g_returning = 1;
        g_hubExit = 0;
        diag_logf("RETURN armed: DONE swallowed, hub=%d next tick (save=%.2f)",
                  g_hubSlot, g_savedRadius);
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
        g_pendingLevel = g_hubSlot;
        g_returning = 1;
        g_hubExit = 0;
        diag_logf("RETURN builder: hub=%d next tick", g_hubSlot);
    }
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
    build_results_hook();
    build_menu_hook();
    build_builder_hook();
    build_dispatch_hook();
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
