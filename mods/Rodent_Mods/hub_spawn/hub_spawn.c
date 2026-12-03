/* hub_spawn v01 — RodentRacer hub testing: spawn the player ball at START(a,b).
 *
 * Forked from portal_mod (BASS proxy v3 lazy loader) + hub_return (tick host
 * 0x46C1F1 5B JMP sig 5E 83 C4 08 C3, board resolve App 0x5341E0 +0x220
 * profile +0x0C board, pause gate board+0x874, quit gate App+0x159,
 * game-folder logs only, no MessageBox).
 *
 * Approach (swap-primary): on each new board, find S1 START(a,b) matching
 *   Number 1/Number 2 (dash form STARTa-b tried if the paren form is
 *   absent — live levels use START1-1 etc.) and overwrite the native
 *   START1-1 node's xyz with the target xyz, so the game spawns the ball
 *   there natively. The S1 patch
 *   runs as early as possible — no ball needs to exist yet (works even when
 *   the ball list is still empty). Fallback: if the ball already spawned
 *   elsewhere (stale spawn), one single native teleport (ball+0xC3C = 1,
 *   dest +0xC40/+0xC44/+0xC48 = target xyz EXACT, no lift).
 *   Only acts when paused == 0 and quit == 0.
 *   Logs to hub_spawn.log in the game dir: one INIT line plus per-board
 *   SWAP (from/to coords) or MISS lines, plus at most one TELEPORT line.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_spawn.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -Wl,--kill-at -msse2 -mfpmath=sse
 *   (--kill-at: plain BASS_* exports only; verify with
 *   `i686-w64-mingw32-objdump -p bass.dll | grep BASS_` showing no @suffix.)
 *
 * Install:
 *   Rename original bass.dll to bass_real.dll, put this bass.dll (plus
 *   hub_spawn.txt) in the game folder.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>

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
#define BOARD_MESHWORLD_PTR  0x8AC
#define BOARD_ATHENALIST     0x29D4
#define BOARD_BALLDATA       0x2DE0   /* hub_return path (verified live) */

/* AthenaList (ball list) */
#define ATH_COUNT            0x04
#define ATH_ITEMS            0x40C

/* Ball position (hub_return offsets, verified live) */
#define BALL_POS_X           0x164
#define BALL_POS_Y           0x168
#define BALL_POS_Z           0x16C

/* S1 ref-point table (meshWorld +0x480 section) */
#define MW_SECTION3_PTR      0x480
#define MW_NODELIST_COUNT    0x898
#define MW_NODELIST_DATA     0xCA0
#define REF_NAME             0x00
#define REF_X                0x04
#define REF_Y                0x08
#define REF_Z                0x0C

/* Native teleport */
#define BALL_TELEPORT_FLAG   0xC3C
#define BALL_TELEPORT_X      0xC40
#define BALL_TELEPORT_Y      0xC44
#define BALL_TELEPORT_Z      0xC48

/* Tick host: epilogue sig 5E 83 C4 08 C3 (pop esi / add esp,8 / ret) */
#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        (HOOK_TICK + 5)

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
    log_path(path, "hub_spawn.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

/* ================================================================ */
/* CONFIG: hub_spawn.txt  ("Number 1: X" / "Number 2: Y")            */
/* ================================================================ */

static int g_num1 = 1, g_num2 = 1;

static void read_config(void) {
    char path[MAX_PATH], line[128];
    FILE *f;
    log_path(path, "hub_spawn.txt");
    f = fopen(path, "r");
    if (!f) {
        /* Missing -> auto-create with 1,1 and treat as 1,1. */
        g_num1 = 1; g_num2 = 1;
        f = fopen(path, "w");
        if (f) { fprintf(f, "Number 1: 1\nNumber 2: 1\n"); fclose(f); }
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        /* Tolerant: strip spaces/tabs/CR/LF, parse ints after the colon. */
        char clean[128];
        int j = 0;
        for (int i = 0; line[i] && j < (int)sizeof(clean) - 1; i++) {
            if (line[i] != ' ' && line[i] != '\t' &&
                line[i] != '\r' && line[i] != '\n')
                clean[j++] = line[i];
        }
        clean[j] = 0;
        if (_strnicmp(clean, "Number1:", 8) == 0)
            g_num1 = atoi(clean + 8);
        else if (_strnicmp(clean, "Number2:", 8) == 0)
            g_num2 = atoi(clean + 8);
    }
    fclose(f);
}

/* ================================================================ */
/* BALL RESOLVE                                                      */
/* Path 1: first item of the board+0x29D4 AthenaList (task spec).    */
/* Path 2 (fallback): board+0x2DE0 double-deref (hub_return pattern, */
/* verified live in V1.6c: ballData -> ball with Ball vtable).       */
/* ================================================================ */

static DWORD get_player_ball(DWORD board) {
    DWORD ath, items, ball;
    int count;
    if (!IsBadReadPtr((void*)(board + BOARD_ATHENALIST), 4)) {
        ath = *(DWORD*)(board + BOARD_ATHENALIST);
        if (ath >= 0x10000 && !IsBadReadPtr((void*)(ath + ATH_ITEMS + 4), 4)) {
            count = *(int*)(ath + ATH_COUNT);
            if (count > 0) {
                items = *(DWORD*)(ath + ATH_ITEMS);
                if (items >= 0x10000 && !IsBadReadPtr((void*)items, 4)) {
                    ball = *(DWORD*)items;
                    if (ball >= 0x10000 &&
                        !IsBadReadPtr((void*)(ball + BALL_TELEPORT_Z + 4), 4))
                        return ball;
                }
            }
        }
    }
    if (!IsBadReadPtr((void*)(board + BOARD_BALLDATA), 4)) {
        DWORD ballData = *(DWORD*)(board + BOARD_BALLDATA);
        if (ballData >= 0x10000 && !IsBadReadPtr((void*)ballData, 4)) {
            ball = *(DWORD*)ballData;
            if (ball >= 0x10000 &&
                !IsBadReadPtr((void*)(ball + BALL_TELEPORT_Z + 4), 4))
                return ball;
        }
    }
    return 0;
}

/* S1 SCAN: find the target START(a,b) AND the native START1-1 spawn node
 * in a single pass. board+0x8AC -> +0x480 -> +0x898 count / +0xCA0 array.
 * Entry: name *(entry+0), pos entry+0x04/0x08/0x0C. Exact case-sensitive
 * matches. Collects available START* names for MISS lines. */

#define NATIVE_SPAWN_NAME "START1-1"

static int scan_starts(DWORD board, const char *target, const char *alt,
                       float *tX, float *tY, float *tZ, int *foundT,
                       DWORD *s11, float *fX, float *fY, float *fZ, int *foundS,
                       char *availBuf, int availSize) {
    DWORD meshWorld, section, count, arrayBase, entry;
    DWORD *entries;
    int i;
    float ax, ay, az;
    int foundA = 0;
    *foundT = 0; *foundS = 0; *s11 = 0;
    if (availBuf && availSize > 0) availBuf[0] = 0;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD_PTR), 4)) return 0;
    meshWorld = *(DWORD*)(board + BOARD_MESHWORLD_PTR);
    if (meshWorld < 0x10000) return 0;
    if (IsBadReadPtr((void*)(meshWorld + MW_SECTION3_PTR), 4)) return 0;
    section = *(DWORD*)(meshWorld + MW_SECTION3_PTR);
    if (section < 0x10000) return 0;
    if (IsBadReadPtr((void*)(section + MW_NODELIST_COUNT), 4)) return 0;
    count = *(DWORD*)(section + MW_NODELIST_COUNT);
    if (count == 0 || count > 5000) return 0;
    if (IsBadReadPtr((void*)(section + MW_NODELIST_DATA), 4)) return 0;
    arrayBase = *(DWORD*)(section + MW_NODELIST_DATA);
    if (arrayBase < 0x10000) return 0;
    entries = (DWORD*)arrayBase;
    if (IsBadReadPtr(entries, count * 4)) return 0;
    for (i = 0; i < (int)count; i++) {
        char *entryName;
        entry = entries[i];
        if (entry < 0x10000) continue;
        if (IsBadReadPtr((void*)entry, 16)) continue;
        entryName = *(char**)(entry + REF_NAME);
        if (!entryName || IsBadReadPtr(entryName, 8)) continue;
        if (!*foundT && strcmp(entryName, target) == 0) {
            *tX = *(float*)(entry + REF_X);
            *tY = *(float*)(entry + REF_Y);
            *tZ = *(float*)(entry + REF_Z);
            *foundT = 1;
        } else if (!foundA && alt && strcmp(entryName, alt) == 0) {
            /* Dash-format fallback: START1-1 etc. (spec name first). */
            ax = *(float*)(entry + REF_X);
            ay = *(float*)(entry + REF_Y);
            az = *(float*)(entry + REF_Z);
            foundA = 1;
        } else if (!*foundS && strcmp(entryName, NATIVE_SPAWN_NAME) == 0) {
            *s11 = entry;
            *fX = *(float*)(entry + REF_X);
            *fY = *(float*)(entry + REF_Y);
            *fZ = *(float*)(entry + REF_Z);
            *foundS = 1;
        }
        if (availBuf && strncmp(entryName, "START", 5) == 0) {
            char tmp[40];
            int k = 0;
            while (k < 34 && entryName[k]) { tmp[k] = entryName[k]; k++; }
            tmp[k] = 0;
            if (availBuf[0]) strncat(availBuf, ",", availSize - strlen(availBuf) - 1);
            strncat(availBuf, tmp, availSize - strlen(availBuf) - 1);
        }
        if (*foundT && *foundS) break;
    }
    if (!*foundT && foundA) {
        *tX = ax; *tY = ay; *tZ = az;
        *foundT = 1;
    }
    return *foundT || *foundS;
}

/* ================================================================ */
/* TICK HANDLER: SWAP START1-1 <- START(a,b), teleport fallback       */
/* ================================================================ */

static DWORD g_lastBoard = 0;
static int g_boardLogged = 0;  /* SWAP/MISS line emitted for this board */
static int g_tpDone = 0;       /* fallback teleport consumed */
static int g_swapped = 0;       /* S1 swap applied */
static int g_armedTp = 0;       /* target known, no START1-1: teleport on sight */
static int g_sawBall = 0;       /* first-sighting latch for the no-swap case */
static float g_oldX, g_oldY, g_oldZ;   /* START1-1 coords before swap */
static float g_tX, g_tY, g_tZ;         /* target coords */

static void tick_handler(void) {
    DWORD app, profile, board, ball;
    char target[64], altname[64], avail[512];
    float tx, ty, tz, fx, fy, fz;
    DWORD s11;
    int foundT, foundS;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;          /* quit gate */

    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;
    if (board < 0x10000) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)) return;
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;    /* pause gate */

    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_boardLogged = 0;
        g_tpDone = 0;
        g_swapped = 0;
        g_armedTp = 0;
        g_sawBall = 0;
    }

    /* Primary: S1 swap as early as possible — no ball needed. */
    if (!g_boardLogged) {
        g_boardLogged = 1;
        read_config();   /* re-read on each new board */
        snprintf(target, sizeof(target), "START(%d,%d)", g_num1, g_num2);
        snprintf(altname, sizeof(altname), "START%d-%d", g_num1, g_num2);
        if (scan_starts(board, target, altname,
                        &tx, &ty, &tz, &foundT,
                        &s11, &fx, &fy, &fz, &foundS,
                        avail, sizeof(avail)) && foundT && foundS) {
            /* Overwrite the native spawn with the target xyz. */
            *(float*)(s11 + REF_X) = tx;
            *(float*)(s11 + REF_Y) = ty;
            *(float*)(s11 + REF_Z) = tz;
            g_swapped = 1;
            g_oldX = fx; g_oldY = fy; g_oldZ = fz;
            g_tX = tx; g_tY = ty; g_tZ = tz;
            diag_logf("SWAP board=%08X target=%s from=%.1f,%.1f,%.1f to=%.1f,%.1f,%.1f",
                      board, target, fx, fy, fz, tx, ty, tz);
        } else if (foundT) {
            g_armedTp = 1;
            g_tX = tx; g_tY = ty; g_tZ = tz;
            diag_logf("MISS board=%08X target=%s reason=no-START1-1 avail=[%s]",
                      board, target, avail);
        } else {
            diag_logf("MISS board=%08X target=%s reason=no-target avail=[%s]",
                      board, target, avail);
        }
    }

    /* Fallback: single teleport if the ball spawned stale. */
    if (!g_tpDone && (g_swapped || g_armedTp)) {
        float bx, by, bz, dx, dy, dz, dT2, dO2;
        ball = get_player_ball(board);
        if (!ball) return;
        if (IsBadReadPtr((void*)(ball + BALL_POS_Z + 4), 4)) return;
        bx = *(float*)(ball + BALL_POS_X);
        by = *(float*)(ball + BALL_POS_Y);
        bz = *(float*)(ball + BALL_POS_Z);
        dx = bx - g_tX; dy = by - g_tY; dz = bz - g_tZ;
        dT2 = dx*dx + dy*dy + dz*dz;
        if (g_swapped) {
            dx = bx - g_oldX; dy = by - g_oldY; dz = bz - g_oldZ;
            dO2 = dx*dx + dy*dy + dz*dz;
            if (dT2 <= 25.0f) {
                g_tpDone = 1;   /* spawned at the swapped location: correct */
            } else if (dO2 <= 625.0f) {
                /* Spawned at the stale pre-swap location: move it. */
                *(BYTE*)(ball + BALL_TELEPORT_FLAG) = 1;
                *(float*)(ball + BALL_TELEPORT_X) = g_tX;
                *(float*)(ball + BALL_TELEPORT_Y) = g_tY;
                *(float*)(ball + BALL_TELEPORT_Z) = g_tZ;
                g_tpDone = 1;
                diag_logf("TELEPORT board=%08X target=START(%d,%d) bpos=%.1f,%.1f,%.1f to=%.1f,%.1f,%.1f",
                          board, g_num1, g_num2, bx, by, bz, g_tX, g_tY, g_tZ);
            } else {
                g_tpDone = 1;   /* ball in play elsewhere: hands off */
            }
        } else if (!g_sawBall) {
            g_sawBall = 1;   /* first sighting = spawn moment */
            if (dT2 > 25.0f) {
                *(BYTE*)(ball + BALL_TELEPORT_FLAG) = 1;
                *(float*)(ball + BALL_TELEPORT_X) = g_tX;
                *(float*)(ball + BALL_TELEPORT_Y) = g_tY;
                *(float*)(ball + BALL_TELEPORT_Z) = g_tZ;
                diag_logf("TELEPORT board=%08X target=START(%d,%d) bpos=%.1f,%.1f,%.1f to=%.1f,%.1f,%.1f",
                          board, g_num1, g_num2, bx, by, bz, g_tX, g_tY, g_tZ);
            }
            g_tpDone = 1;
        }
    }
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
    read_config();
    diag_logf("=== HUB_SPAWN v01 LOADED (Number 1: %d / Number 2: %d) ===",
              g_num1, g_num2);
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
