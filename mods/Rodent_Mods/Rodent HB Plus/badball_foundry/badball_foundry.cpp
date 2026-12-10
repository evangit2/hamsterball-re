/*
 * badball_foundry.cpp — data-driven custom badballs as one HB+ mod (MinGW).
 *
 * Drop a .ball file in balls/ next to the DLL and any level with matching
 * S1 refs (NAME, NAME1..NAME9) spawns that ball type.
 *
 * The foundry OWNS spawning and looks and keeps its own roster
 * (ball pointer -> type) as the authority for which balls are ours.
 * Brains live in OTHER mods: they hand the foundry a tick function via
 * Foundry_RegisterBrain (see foundry_api.h) and the foundry calls it
 * once per live ball per tick. No brain registered for a type ->
 * built-in chase/sentry fallback (the ai= key), so balls work
 * standalone. One file per type: 8ball, cold, fire, glass...
 * The +0x2CD tag stamp is kept only as a compat marker (standalone
 * coldball skips 0x40, debug reads); nothing the foundry decides
 * consults it, so types are unlimited (12 per boot, pool bits only
 * feed the stamp).
 *
 * File format: key=value lines, '#' comments. Keys (all optional, defaults
 * give a plain native chaser):
 *   ai=chase              fallback brain if no external mod registers:
 *                            chase (full driver) or sentry (sits HOME)
 *   name=COLDBALL        S1 prefix (bare + trailing digits)
 *   radius=26            CreateBadBall radius
 *   chase_range=4000000  CreateBadBall chase distance (huge = always)
 *   home_range=4000000   CreateBadBall home distance
 *   spin=0               CreateBadBall spin distance
 *   maxspeed=0           per-frame speed cap, 0 = native (no cap)
 *   touch_note=          bus LEVEL note written on touch (empty = none)
 *   touch_value=1        value written to touch_note
 *   touch_pulse=         bus PULSE bell rung on touch (empty = none)
 *   retreat=0            1 = zero CHASE on touch (retreats HOME), restore on thaw
 *   freeze_secs=0        touch lockout window; also value for freeze_note
 *   freeze_note=         bus LEVEL note written with freeze_secs on touch
 *   cooldown=60          no-retouch ticks after thaw
 *   aura_radius=0        0 = off; else drives aura_note = 1-dist/radius
 *   aura_note=           bus LEVEL note for the aura (0 written once on exit)
 *   tint_r/tint_g/tint_b diffuse preset (default 1/1/1)
 *   emi_r/emi_g/emi_b    emission preset (default 0/0/0)
 *   emi_on=0             1 = arm emission (ball+0xC80)
 *   tag=                 hex stamp for the +0x2CD compat marker, empty =
 *                        auto from the pool 0x40,0x20,0x10,0x08,0x80.
 *                        Pool spent -> roster-only (no stamp, still fully
 *                        driven). 1-6 collide with the bus ball-type enum,
 *                        bits 0-2 get rewritten by the global mod's volume
 *                        walks: override knowingly or not at all.
 *
 * Requires: HB+ v3 loader, Mods/ folder. No .text patches: pure spawn +
 * per-frame polling. Pause (board+0x874) and quit (App+0x159) gated.
 * Do NOT run standalone coldball.dll next to a cold.ball: both spawn from
 * the same S1 refs and you get twins.
 *
 * Log: foundry.log next to the DLL. INIT first. Edges only, no per-frame
 * file writes.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"
#include "foundry_api.h"
#include "parse.h"

/* ---- exe addresses / board+ball offsets (LFL-verified) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE_PTR         0x220
#define APP_QUIT_FLAG           0x159

#define PROFILE_BOARD_PTR       0x0C

#define BOARD_PAUSED_FLAG       0x874
#define BOARD_MESHWORLD         0x8AC
#define UNI_BALL_LIST           0x29D4

#define BALL_POS_X              0x164
#define BALL_POS_Y              0x168
#define BALL_POS_Z              0x16C
#define BALL_VEL_X              0x17C
#define BALL_VEL_Y              0x180
#define BALL_VEL_Z              0x184
#define BALL_RADIUS             0x284
#define BALL_TAG                0x2CD
#define BALL_TINT               0x2AC
#define BALL_EMI                0xC88
#define BALL_EMI_ARM            0xC80

/* AI fields (dword indices into the ball, BadBall_Update 0x408390): */
#define BB_HOME_I               0x318  /* +0xC60/+0xC64/+0xC68 home xyz */
#define BB_CHASE_I              0x31B  /* +0xC6C chase range */
#define BB_GATE_I               0x31D  /* +0xC74 master switch (1=active) */
#define BB_GATE2_I              0x31C  /* +0xC70 second range gate */
#define BB_SPIN_I               0x31E  /* +0xC78 wander angle */
#define BB_SPINRAD_I            799    /* +0xC7C wander radius */
#define BB_SIZE_I               0xA1   /* +0x284 size (26.0 = normal) */
#define BB_PID_I                6      /* +0x18 (-1 = enemy) */

#define OP_NEW_ADDR             0x004BA57B
#define BADBALL_CTOR_ADDR       0x0040AFE0
#define BALL_SETTRAJ_ADDR       0x00003850
#define ATHENA_APPEND_ADDR      0x00453810
#define ATHENA_GETSIZE_ADDR     0x000536A0
#define ATHENA_GETITER_ADDR     0x004532B0
#define BADBALL_VTABLE          0x4CF3A0
#define BADBALL_ALLOC           0x0C64

#define FOUNDRY_MAXTYPES       12
#define FOUNDRY_MAXPERSLOT     8
#define FOUNDRY_MAXBALLS       (FOUNDRY_MAXTYPES * FOUNDRY_MAXPERSLOT)
#define FOUNDRY_TAGPOOL_COUNT  5

typedef void* (__cdecl *operator_new_t)(size_t size);
typedef void* (__thiscall *badball_ctor_t)(void* mem, int board);
typedef void (__thiscall *settraj_t)(void* ball, int unk, float x, float y, float z, float f);
typedef void (__thiscall *athena_append_t)(void* list, void* item);
typedef int (__thiscall *athena_getsize_t)(void* list);
typedef int (__thiscall *athena_getiter_t)(void* list);

static operator_new_t g_op_new = (operator_new_t)OP_NEW_ADDR;
static badball_ctor_t g_ctor = (badball_ctor_t)BADBALL_CTOR_ADDR;
static settraj_t g_settraj = (settraj_t)BALL_SETTRAJ_ADDR;
static athena_append_t g_append = (athena_append_t)ATHENA_APPEND_ADDR;
static athena_getsize_t g_getsize = (athena_getsize_t)ATHENA_GETSIZE_ADDR;
static athena_getiter_t g_getiter = (athena_getiter_t)ATHENA_GETITER_ADDR;

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;

/* ---- type table (one entry per .ball file) ---- */
typedef struct {
    int loaded;
    char name[32];
    char ai[16];         /* brain: "chase" or "sentry" (see AI BRAINS below) */
    float radius;
    float chase_range;
    float home_range;
    float spin;
    float maxspeed;      /* 0 = no cap */
    char touch_note[48];
    float touch_value;
    char touch_pulse[48];
    int retreat;
    float freeze_secs;
    int freeze_ticks;
    char freeze_note[48];
    int cooldown;
    float aura_radius;
    char aura_note[48];
    float tint[3];
    float emi[3];
    int emi_on;
    unsigned char tagmask;
    int auraActive;
    int brainLogged;
} ftype_t;
static ftype_t g_types[FOUNDRY_MAXTYPES];
static int g_ntypes = 0;
static unsigned int g_usedTags = 0;
static const unsigned char g_tagPool[FOUNDRY_TAGPOOL_COUNT] = { 0x40, 0x20, 0x10, 0x08, 0x80 };
/* Pool notes: single bits first. 0x07 is byte 7: clear of the bus 1-6 IDs
 * and of LFL's 0x80 ice bit, overlapping no auto bit. A brain mod pins its
 * type's tag in BOTH the .ball (tag=) and its own #define; the pool skips
 * pinned values automatically. */

/* ---- live balls ---- */
typedef struct {
    int live;
    int type;
    int ball;
    float hx, hy, hz;
    int savedChase;
    int hasSaved;
    int touching;
    int freezeLeft;
    int noTouchUntil;
} fslot_t;
static fslot_t g_slots[FOUNDRY_MAXBALLS];
static int g_nslots = 0;

/* ---- roster: the foundry's own ball->type memory. This (not the tag
 * byte) is the authority for "is this ball ours". The tag stamp stays
 * as a compat marker (standalone coldball skips 0x40, debug reads),
 * but nothing the foundry DECIDES consults it: adopt, calibration,
 * and brain routing all walk this table, so types are unlimited. */
static int roster_type(int ball) {
    int i;
    if (!ball) return -1;
    for (i = 0; i < g_nslots; i++)
        if (g_slots[i].live && g_slots[i].ball == ball) return g_slots[i].type;
    return -1;
}

/* ---- external brains (separate AI mods register here) ---- */
#define FOUNDRY_MAXBRAINS 8
typedef struct {
    unsigned char tag;
    foundry_tick_fn fn;
    void* ctx;
} brain_t;
static brain_t g_brains[FOUNDRY_MAXBRAINS];
static int g_nbrains = 0;

static foundry_tick_fn brain_for(unsigned char tag) {
    int i;
    for (i = 0; i < g_nbrains; i++)
        if (g_brains[i].tag == tag && g_brains[i].fn) return g_brains[i].fn;
    return NULL;
}
static void* brain_ctx(unsigned char tag) {
    int i;
    for (i = 0; i < g_nbrains; i++)
        if (g_brains[i].tag == tag && g_brains[i].fn) return g_brains[i].ctx;
    return NULL;
}

/* Brains are per-process (DLLs stay loaded); types reload per boot.
 * Defined after flog (needs the log). */
static void log_brain_status(void);

/* ---- per-board state ---- */
static int g_lastBoard = 0;
static int g_started = 0;
static int g_tick = 0;
static int g_nativeLogged = 0;
static float g_nativeMax = 0.0f;
static int g_filesLogged = 0;

/* ---- logging (DLL dir, INIT first, edges only) ---- */
static char g_logPath[260];
static void flog(const char* msg, int len) {
    HANDLE h;
    DWORD w = 0;
    if (!g_logPath[0] || !msg || len <= 0) return;
    h = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}
static void flog1(const char* tag, int a) {
    char b[96];
    int n = wsprintfA(b, "[foundry] %s %d\r\n", tag, a);
    flog(b, n);
}
static void flogtype(const char* what, int ti) {
    char b[128];
    int n = wsprintfA(b, "[foundry] %s type=%d name=%s tag=0x%02X\r\n",
        what, ti, g_types[ti].name, (int)g_types[ti].tagmask);
    flog(b, n);
}

/* Brains are per-process (DLLs stay loaded); types reload per boot. */
static void log_brain_status(void) {
    int ti;
    for (ti = 0; ti < g_ntypes; ti++) {
        char b[128];
        int m;
        if (g_types[ti].brainLogged) continue;
        g_types[ti].brainLogged = 1;
        if (brain_for(g_types[ti].tagmask))
            m = wsprintfA(b, "[foundry] brain ACTIVE for %s (external mod drives it)\r\n",
                g_types[ti].name);
        else
            m = wsprintfA(b, "[foundry] brain fallback for %s (built-in %s)\r\n",
                g_types[ti].name, g_types[ti].ai);
        flog(b, m);
    }
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static float fsqrtf(float x) {
    float r;
    __asm__ ("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

static int get_app_raw(void) {
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    return app;
}

static int profile_board(int app) {
    int profile, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4)) return 0;
    board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x900)) return 0;
    return board;
}

/* DLL dir + "\\" + tail. tail is e.g. "foundry.log" or "balls". */
static void dll_dir_plus(char* out, int outsz, const char* tail) {
    char path[260];
    int i, last = -1, n;
    HMODULE h = nc_module();
    out[0] = 0;
    if (!h || outsz < 16 || !tail) return;
    if (!GetModuleFileNameA(h, path, sizeof(path) - 1)) return;
    path[sizeof(path) - 1] = 0;
    for (i = 0; path[i]; i++) if (path[i] == '\\' || path[i] == '/') last = i;
    n = 0;
    for (i = 0; i <= last && n < outsz - 1; i++) out[n++] = path[i];
    for (i = 0; tail[i] && n < outsz - 1; i++) out[n++] = tail[i];
    out[n] = 0;
}

/* ---- .ball file parsing ---- */
static void type_defaults(ftype_t* t) {
    nc_memset(t, 0, sizeof(*t));
    t->ai[0] = 'c'; t->ai[1] = 'h'; t->ai[2] = 'a'; t->ai[3] = 's';
    t->ai[4] = 'e'; t->ai[5] = 0;
    t->radius = 26.0f;
    t->chase_range = 4000000.0f;
    t->home_range = 4000000.0f;
    t->spin = 0.0f;
    t->maxspeed = 0.0f;
    t->touch_value = 1.0f;
    t->retreat = 0;
    t->freeze_secs = 0.0f;
    t->freeze_ticks = 0;
    t->cooldown = 60;
    t->aura_radius = 0.0f;
    t->tint[0] = 1.0f; t->tint[1] = 1.0f; t->tint[2] = 1.0f;
    t->emi[0] = 0.0f; t->emi[1] = 0.0f; t->emi[2] = 0.0f;
    t->emi_on = 0;
    t->tagmask = 0;
}

/* Parse one loaded buffer into t. Unknown keys ignored (forward-compat). */
static void parse_ball_buf(ftype_t* t, char* buf) {
    char *line = buf, *k, *v;
    int ok;
    while (line && *line) {
        char *nl = line;
        while (*nl && *nl != '\n') nl++;
        if (*nl) { *nl = 0; nl++; } else nl = NULL;
        if (line[0] != '#' && p_split_kv(line, &k, &v)) {
            p_tolower(k);
            if (!nc_strcmp(k, "name")) {
                int i;
                for (i = 0; i < 31 && v[i]; i++) t->name[i] = v[i];
                t->name[i] = 0;
            } else if (!nc_strcmp(k, "ai")) {
                int i;
                for (i = 0; i < 15 && v[i]; i++) {
                    char c = v[i];
                    if (c >= 'A' && c <= 'Z') c += 32;
                    t->ai[i] = c;
                }
                t->ai[i] = 0;
            } else if (!nc_strcmp(k, "radius")) t->radius = p_atof(v, &ok);
            else if (!nc_strcmp(k, "chase_range")) t->chase_range = p_atof(v, &ok);
            else if (!nc_strcmp(k, "home_range")) t->home_range = p_atof(v, &ok);
            else if (!nc_strcmp(k, "spin")) t->spin = p_atof(v, &ok);
            else if (!nc_strcmp(k, "maxspeed")) t->maxspeed = p_atof(v, &ok);
            else if (!nc_strcmp(k, "touch_note")) {
                int i; for (i = 0; i < 47 && v[i]; i++) t->touch_note[i] = v[i];
                t->touch_note[i] = 0;
            } else if (!nc_strcmp(k, "touch_value")) t->touch_value = p_atof(v, &ok);
            else if (!nc_strcmp(k, "touch_pulse")) {
                int i; for (i = 0; i < 47 && v[i]; i++) t->touch_pulse[i] = v[i];
                t->touch_pulse[i] = 0;
            } else if (!nc_strcmp(k, "retreat")) t->retreat = p_atoi(v, &ok) ? 1 : 0;
            else if (!nc_strcmp(k, "freeze_secs")) {
                t->freeze_secs = p_atof(v, &ok);
                t->freeze_ticks = (int)(t->freeze_secs * 60.0f);
            } else if (!nc_strcmp(k, "freeze_note")) {
                int i; for (i = 0; i < 47 && v[i]; i++) t->freeze_note[i] = v[i];
                t->freeze_note[i] = 0;
            } else if (!nc_strcmp(k, "cooldown")) t->cooldown = p_atoi(v, &ok);
            else if (!nc_strcmp(k, "aura_radius")) t->aura_radius = p_atof(v, &ok);
            else if (!nc_strcmp(k, "aura_note")) {
                int i; for (i = 0; i < 47 && v[i]; i++) t->aura_note[i] = v[i];
                t->aura_note[i] = 0;
            } else if (!nc_strcmp(k, "tint_r")) t->tint[0] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "tint_g")) t->tint[1] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "tint_b")) t->tint[2] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_r")) t->emi[0] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_g")) t->emi[1] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_b")) t->emi[2] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_on")) t->emi_on = p_atoi(v, &ok) ? 1 : 0;
            else if (!nc_strcmp(k, "tag")) {
                int tv = p_atoh(v, &ok);
                if (ok && tv > 0 && tv < 256) t->tagmask = (unsigned char)tv;
            }
        }
        line = nl;
    }
}

/* Load balls/*.ball next to the DLL. Returns type count. */
static int load_types(void) {
    char dir[260], pat[260];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int i;
    g_ntypes = 0;
    g_usedTags = 0;
    for (i = 0; i < FOUNDRY_MAXTYPES; i++) g_types[i].loaded = 0;
    dll_dir_plus(dir, sizeof(dir), "balls");
    dll_dir_plus(pat, sizeof(pat), "balls\\*.ball");
    if (!pat[0]) return 0;
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        char fp[260];
        HANDLE hf;
        DWORD rd = 0, sz;
        char *buf;
        int di, bi;
        if (g_ntypes >= FOUNDRY_MAXTYPES) break;
        if (fd.cFileName[0] == '.') continue;
        /* dir + "\\" + name */
        for (di = 0; dir[di] && di < 200; di++) fp[di] = dir[di];
        fp[di++] = '\\';
        for (bi = 0; fd.cFileName[bi] && di < 250; bi++, di++) fp[di] = fd.cFileName[bi];
        fp[di] = 0;
        hf = CreateFileA(fp, GENERIC_READ, FILE_SHARE_READ, NULL,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf == INVALID_HANDLE_VALUE) continue;
        sz = GetFileSize(hf, NULL);
        if (sz == 0 || sz > 4096) { CloseHandle(hf); continue; }
        buf = (char*)nc_malloc(sz + 1);
        if (!buf) { CloseHandle(hf); continue; }
        if (!ReadFile(hf, buf, sz, &rd, NULL) || rd != sz) {
            nc_free(buf); CloseHandle(hf); continue;
        }
        CloseHandle(hf);
        buf[sz] = 0;
        {
            ftype_t* t = &g_types[g_ntypes];
            type_defaults(t);
            parse_ball_buf(t, buf);
            nc_free(buf);
            if (!t->name[0]) continue;  /* name is mandatory */
            if (nc_strcmp(t->ai, "chase") && nc_strcmp(t->ai, "sentry")) {
                char b[96];
                int m = wsprintfA(b, "[foundry] SKIP %s: unknown ai=%s\r\n",
                    fp, t->ai);
                flog(b, m);
                continue;  /* unknown brain: fail loud, never weird */
            }
            if (!t->tagmask) {
                /* auto from pool, first free bit; pool exhausted means a
                 * roster-only type (identity lives in our table, stamp
                 * skipped, fallback/ai brain still drives it). */
                for (i = 0; i < FOUNDRY_TAGPOOL_COUNT; i++) {
                    if (!(g_usedTags & g_tagPool[i])) {
                        t->tagmask = g_tagPool[i];
                        break;
                    }
                }
                if (!t->tagmask) {
                    char b[96];
                    int m = wsprintfA(b, "[foundry] %s: roster-only (pool spent)\\r\\n",
                        t->name);
                    flog(b, m);
                }
            }
            if (g_usedTags & t->tagmask) continue;  /* collision: skip file */
            g_usedTags |= t->tagmask;
            t->loaded = 1;
            t->auraActive = 0;
            g_ntypes++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return g_ntypes;
}

/* Collect S1 positions for one name prefix (LFL FindS1Position walk shape). */
static int collect_refs(int board, const char* prefix, float out[FOUNDRY_MAXPERSLOT][3]) {
    MEMORY_BASIC_INFORMATION mbi;
    int meshWorld, objDb, iter, count, idx, n = 0;
    int* array;
    int savedIter;
    if (IsBadReadPtr((void*)(board + BOARD_MESHWORLD), 4)) return 0;
    meshWorld = *(int*)((char*)board + BOARD_MESHWORLD);
    if (!valid_ptr(meshWorld)) return 0;
    if (!VirtualQuery((void*)meshWorld, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    if (IsBadReadPtr((void*)(meshWorld + 0x480), 4)) return 0;
    objDb = *(int*)((char*)meshWorld + 0x480);
    if (!valid_ptr(objDb)) return 0;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    iter = g_getiter((void*)(objDb + 0x894));
    if (iter < 0 || iter > 16) return 0;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter * 4), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return 0;
    savedIter = *(int*)(objDb + 0x89C + iter * 4);
    *(int*)(objDb + 0x89C + iter * 4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    count = *(int*)(objDb + 0x898);
    if (count <= 0 || count > 8192) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    array = *(int**)(objDb + 0xCA0);
    if (!array || IsBadReadPtr(array, 4)) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(int*)(objDb + 0x89C + iter * 4) = savedIter;
        return 0;
    }
    *(int*)(objDb + 0x89C + iter * 4) = 1;
    for (idx = 0; idx < count && n < FOUNDRY_MAXPERSLOT; idx++) {
        int o = array[idx];
        char* name;
        if (!valid_ptr(o) || IsBadReadPtr((void*)o, 0x10)) continue;
        name = *(char**)o;
        if (!name || IsBadReadPtr(name, 9)) continue;
        if (!p_match_name(name, prefix)) continue;
        if (IsBadReadPtr((void*)(o + 0x04), 12)) continue;
        out[n][0] = *(float*)(o + 0x04);
        out[n][1] = *(float*)(o + 0x08);
        out[n][2] = *(float*)(o + 0x0C);
        n++;
    }
    *(int*)(objDb + 0x89C + iter * 4) = savedIter;
    return n;
}

static void apply_look(int bb, ftype_t* t) {
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return;
    nc_memcpy((void*)(bb + BALL_TINT), &t->tint[0], 4);
    nc_memcpy((void*)(bb + BALL_TINT + 4), &t->tint[1], 4);
    nc_memcpy((void*)(bb + BALL_TINT + 8), &t->tint[2], 4);
    nc_memcpy((void*)(bb + BALL_EMI), &t->emi[0], 4);
    nc_memcpy((void*)(bb + BALL_EMI + 4), &t->emi[1], 4);
    nc_memcpy((void*)(bb + BALL_EMI + 8), &t->emi[2], 4);
    if (t->emi_on) *(unsigned char*)(bb + BALL_EMI_ARM) = 1;
}

/* Spawn via the loader's own CreateBadBall (slot 42): native lifecycle.
 * Adopt the new ball by proximity scan (nearest untagged-by-us badball
 * near the spawn point), stamp tag + HOME + look. */
static int spawn_typed(HBPlusAPI* hb, ftype_t* t, float x, float y, float z) {
    size_t m = 0, k;
    Ball** list;
    int best = 0;
    float bestD = 150.0f;
    Vec3 spawn(x, y, z);
    hb->CreateBadBall(spawn, spawn, t->home_range, t->chase_range, t->radius, t->spin);
    list = hb->GetEnemies(&m);
    if (!list || m == 0 || m >= 500 || IsBadReadPtr(list, 4)) return 0;
    for (k = 0; k < m; k++) {
        int b = (int)list[k];
        float dx, dy, dz, d;
        if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00)) continue;
        if (*(int*)b != BADBALL_VTABLE) continue;
        if (IsBadReadPtr((void*)(b + BALL_TAG), 1)) continue;
        if (roster_type(b) >= 0) continue;  /* ours already */
        if (*((unsigned char*)(b + BALL_TAG)) & g_usedTags) continue;
        if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) continue;
        dx = *(float*)(b + BALL_POS_X) - x;
        dy = *(float*)(b + BALL_POS_Y) - y;
        dz = *(float*)(b + BALL_POS_Z) - z;
        if (dx != dx || dy != dy || dz != dz) continue;
        d = fsqrtf(dx * dx + dy * dy + dz * dz);
        if (d < bestD) { bestD = d; best = b; }
    }
    if (!best) return 0;
    {
        int* b = (int*)best;
        nc_memcpy(&b[BB_HOME_I], &x, 4);
        nc_memcpy(&b[BB_HOME_I + 1], &y, 4);
        nc_memcpy(&b[BB_HOME_I + 2], &z, 4);
        b[BB_GATE_I] = 1;
        apply_look(best, t);
        *(unsigned char*)(best + BALL_TAG) |= t->tagmask;
    }
    return best;
}

static float ball_speed(int bb) {
    float vx, vy, vz;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)(bb + BALL_VEL_X), 12)) return 0.0f;
    vx = *(float*)(bb + BALL_VEL_X);
    vy = *(float*)(bb + BALL_VEL_Y);
    vz = *(float*)(bb + BALL_VEL_Z);
    if (vx != vx || vy != vy || vz != vz) return 0.0f;
    if (vx > 10000.0f || vx < -10000.0f) return 0.0f;
    if (vy > 10000.0f || vy < -10000.0f) return 0.0f;
    if (vz > 10000.0f || vz < -10000.0f) return 0.0f;
    return fsqrtf(vx * vx + vy * vy + vz * vz);
}

static float ball_dist(int a, int b) {
    float dx, dy, dz;
    if (!valid_ptr(a) || !valid_ptr(b)) return 1e9f;
    if (IsBadReadPtr((void*)(a + BALL_POS_X), 12)) return 1e9f;
    if (IsBadReadPtr((void*)(b + BALL_POS_X), 12)) return 1e9f;
    dx = *(float*)(a + BALL_POS_X) - *(float*)(b + BALL_POS_X);
    dy = *(float*)(a + BALL_POS_Y) - *(float*)(b + BALL_POS_Y);
    dz = *(float*)(a + BALL_POS_Z) - *(float*)(b + BALL_POS_Z);
    if (dx != dx || dy != dy || dz != dz) return 1e9f;
    return fsqrtf(dx * dx + dy * dy + dz * dz);
}

static float ball_radius(int bb) {
    float r;
    if (!valid_ptr(bb) || IsBadReadPtr((void*)(bb + BALL_RADIUS), 4)) return 26.0f;
    r = *(float*)(bb + BALL_RADIUS);
    if (r != r || r < 1.0f || r > 200.0f) return 26.0f;
    return r;
}

static void reset_board_state(const char* why) {
    char b[64];
    int i, n;
    for (i = 0; i < FOUNDRY_MAXBALLS; i++) {
        g_slots[i].live = 0;
        g_slots[i].ball = 0;
        g_slots[i].hasSaved = 0;
        g_slots[i].touching = 0;
        g_slots[i].freezeLeft = 0;
    }
    for (i = 0; i < FOUNDRY_MAXTYPES; i++) g_types[i].auraActive = 0;
    for (i = 0; i < FOUNDRY_MAXTYPES; i++) g_types[i].brainLogged = 0;
    g_nslots = 0;
    g_started = 0;
    g_tick = 0;
    g_nativeLogged = 0;
    g_nativeMax = 0.0f;
    n = wsprintfA(b, "[foundry] reset (%s)\r\n", why);
    flog(b, n);
}

/* ---- mod vtable ---- */

static void* __thiscall fd_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "BadballFoundry"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    dll_dir_plus(g_logPath, sizeof(g_logPath), "foundry.log");
    flog("[foundry] INIT log=foundry.log balls/*.ball next to DLL\r\n", 57);
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    int app, board, i, ti;
    int havePlayer = 0;
    int player = 0;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        flog("[foundry] installed (poll-only, no .text patches)\r\n", 50);
    }
    hb.ptr = g_api;
    app = get_app_raw();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (!board) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG))) return;

    if (board != g_lastBoard) {
        g_lastBoard = board;
        reset_board_state("new board");
    }
    g_tick++;

    if (!g_started) {
        g_started = 1;  /* every branch sets it: no rescan spam */
        if (!g_filesLogged) {
            int n = load_types();
            char b[64];
            int m = wsprintfA(b, "[foundry] loaded %d ball type(s)\r\n", n);
            int t;
            flog(b, m);
            for (t = 0; t < n; t++) flogtype("type", t);
            g_filesLogged = 1;
        }
        for (ti = 0; ti < g_ntypes; ti++) {
            float pos[FOUNDRY_MAXPERSLOT][3];
            int n, k;
            ftype_t* t = &g_types[ti];
            n = collect_refs(board, t->name, pos);
            if (n <= 0) continue;
            for (k = 0; k < n; k++) {
                int bb;
                if (g_nslots >= FOUNDRY_MAXBALLS) break;
                bb = spawn_typed(&hb, t, pos[k][0], pos[k][1], pos[k][2]);
                if (bb) {
                    char b[96];
                    int m;
                    g_slots[g_nslots].live = 1;
                    g_slots[g_nslots].type = ti;
                    g_slots[g_nslots].ball = bb;
                    g_slots[g_nslots].hx = pos[k][0];
                    g_slots[g_nslots].hy = pos[k][1];
                    g_slots[g_nslots].hz = pos[k][2];
                    g_slots[g_nslots].hasSaved = 0;
                    g_slots[g_nslots].touching = 0;
                    g_slots[g_nslots].freezeLeft = 0;
                    g_slots[g_nslots].noTouchUntil = 0;
                    g_nslots++;
                    m = wsprintfA(b, "[foundry] SPAWN %s ball=0x%08X xyz=%d/%d/%d\r\n",
                        t->name, (unsigned)bb, (int)pos[k][0], (int)pos[k][1], (int)pos[k][2]);
                    flog(b, m);
                } else {
                    flog1("SPAWN FAILED", ti);
                }
            }
        }
    }
    log_brain_status();

    {
        Ball* p = hb.GetPlayer();
        if (p && !IsBadReadPtr(p, 0xD00)) {
            player = (int)p;
            havePlayer = 1;
        }
    }

    /* Native-speed calibration: watch unmarked badballs, log once. */
    if (!g_nativeLogged && g_tick < 1200) {
        size_t m = 0, k;
        Ball** list = hb.GetEnemies(&m);
        if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
            for (k = 0; k < m; k++) {
                int b = (int)list[k];
                if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00)) continue;
                if (*(int*)b != BADBALL_VTABLE) continue;
                if (IsBadReadPtr((void*)(b + BALL_TAG), 1)) continue;
                if (roster_type(b) >= 0) continue;  /* ours: not native */
                if (*((unsigned char*)(b + BALL_TAG)) & g_usedTags) continue;
                {
                    float s = ball_speed(b);
                    if (s > g_nativeMax) g_nativeMax = s;
                }
            }
        }
        if (g_tick == 600 || g_nativeMax > 0.0f) {
            if (g_nativeMax > 0.0f || g_tick >= 600) {
                char b[64];
                int n = wsprintfA(b, "[foundry] native maxspeed100=%d\r\n",
                    (int)(g_nativeMax * 100.0f));
                flog(b, n);
                g_nativeLogged = 1;
            }
        }
    }

    for (i = 0; i < g_nslots; i++) {
        int bb = g_slots[i].ball;
        ftype_t* t;
        float d = 1e9f;
        int isSentry;
        if (!g_slots[i].live) continue;
        t = &g_types[g_slots[i].type];
        /* AI BRAINS live in OTHER mods (Foundry_RegisterBrain). Below is
         * only the fallback when nobody registers for this type's tag:
         * "chase" runs the full coldball-style driver, "sentry" skips all
         * chase meddling (sits HOME, keeps touch/aura/look). */
        isSentry = !nc_strcmp(t->ai, "sentry");
        if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) {
            g_slots[i].live = 0;
            flogtype("ball gone", g_slots[i].type);
            continue;
        }
        if (*(int*)bb != BADBALL_VTABLE) {
            g_slots[i].live = 0;
            flogtype("ball vtable changed", g_slots[i].type);
            continue;
        }
        if (!havePlayer) continue;

        /* External brain takes full ownership of this ball's behavior
         * (touch/aura/cap/retreat are the brain's job now). No brain ->
         * the built-in chase/sentry driver below. */
        {
            foundry_tick_fn fn = brain_for(t->tagmask);
            if (fn) {
                foundry_ctx_t c;
                c.ball = bb;
                c.player = player;
                c.tick = g_tick;
                c.bus = g_bus;
                fn(&c);
                continue;
            }
        }

        d = ball_dist(bb, player);
        if (t->aura_radius > 0.0f && t->aura_note[0] && d < t->aura_radius && d < 1e9f) {
            float c = 1.0f - d / t->aura_radius;
            hbus_set(g_bus, t->aura_note, c);
            t->auraActive = 1;
        }

        /* Freeze countdown we own (consumers mirror it on the bus). */
        if (g_slots[i].freezeLeft > 0) {
            g_slots[i].freezeLeft--;
            if (g_slots[i].freezeLeft == 0 && g_slots[i].hasSaved) {
                int* b = (int*)bb;
                if (!IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)) {
                    b[BB_CHASE_I] = g_slots[i].savedChase;
                    flogtype("THAW chase restored", g_slots[i].type);
                }
                g_slots[i].hasSaved = 0;
                g_slots[i].noTouchUntil = g_tick + t->cooldown;
            }
        }

        /* Touch edge: notes + optional retreat. freezeLeft doubles as the
         * no-retrigger window (30-tick minimum even when freeze_secs=0,
         * so contact never spams the bus or the log). */
        if (g_slots[i].freezeLeft == 0 && g_tick >= g_slots[i].noTouchUntil) {
            float rr = ball_radius(bb) + ball_radius(player) + 4.0f;
            if (d < rr) {
                if (!g_slots[i].touching) {
                    int* b = (int*)bb;
                    if (t->touch_note[0])
                        hbus_set(g_bus, t->touch_note, t->touch_value);
                    if (t->touch_pulse[0])
                        hbus_ring(g_bus, t->touch_pulse);
                    if (t->freeze_note[0])
                        hbus_set(g_bus, t->freeze_note, t->freeze_secs);
                    if (t->retreat && !isSentry && !g_slots[i].hasSaved &&
                        !IsBadReadPtr((void*)(bb + BB_CHASE_I * 4), 4)) {
                        g_slots[i].savedChase = b[BB_CHASE_I];
                        b[BB_CHASE_I] = 0;
                        g_slots[i].hasSaved = 1;
                    }
                    flogtype("TOUCH", g_slots[i].type);
                }
                g_slots[i].touching = 1;
                g_slots[i].freezeLeft = t->freeze_ticks ? t->freeze_ticks : 30;
            } else {
                g_slots[i].touching = 0;
            }
        }

        /* Order-safe speed cap (only trims, never compounds). Chase only:
         * a sentry never runs, so there is nothing to cap. */
        if (!isSentry && t->maxspeed > 0.0f) {
            float s = ball_speed(bb);
            if (s > t->maxspeed && s < 10000.0f) {
                float k = t->maxspeed / s;
                float vx, vy, vz;
                vx = *(float*)(bb + BALL_VEL_X) * k;
                vy = *(float*)(bb + BALL_VEL_Y) * k;
                vz = *(float*)(bb + BALL_VEL_Z) * k;
                nc_memcpy((void*)(bb + BALL_VEL_X), &vx, 4);
                nc_memcpy((void*)(bb + BALL_VEL_Y), &vy, 4);
                nc_memcpy((void*)(bb + BALL_VEL_Z), &vz, 4);
            }
        }
    }

    /* Aura exit: a type that wrote aura but got no refresh this tick owes
     * one 0 (so it never stomps other drivers). */
    for (ti = 0; ti < g_ntypes; ti++) {
        ftype_t* t = &g_types[ti];
        int refreshed = 0, k;
        if (!t->aura_note[0] || t->aura_radius <= 0.0f) continue;
        if (!t->auraActive) continue;
        for (k = 0; k < g_nslots; k++) {
            int bb;
            float d;
            if (!g_slots[k].live || g_slots[k].type != ti) continue;
            bb = g_slots[k].ball;
            if (!havePlayer) continue;
            d = ball_dist(bb, player);
            if (d < t->aura_radius && d < 1e9f) { refreshed = 1; break; }
        }
        if (!refreshed) {
            hbus_set(g_bus, t->aura_note, 0.0f);
            t->auraActive = 0;
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, const char*) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { reset_board_state("scene end"); }
static void __thiscall level_start_impl(void*) { reset_board_state("level start"); }

static void* g_vtable[17] = {
    (void*)fd_dtor,            // [0]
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

/* ---- carrier API: brains live in other DLLs, register here ---- */
extern "C" __declspec(dllexport) int __cdecl Foundry_Version(void) {
    return 1;
}

extern "C" __declspec(dllexport) int __cdecl Foundry_RegisterBrain(
    unsigned char tagmask, foundry_tick_fn fn, void* ctx) {
    int i;
    if (!tagmask || !fn) return 0;
    for (i = 0; i < g_nbrains; i++) {
        if (g_brains[i].tag == tagmask) {
            g_brains[i].fn = fn;
            g_brains[i].ctx = ctx;
            if (g_logPath[0])
                flog("[foundry] brain re-registered (last wins)\r\n", 46);
            return 1;
        }
    }
    if (g_nbrains >= FOUNDRY_MAXBRAINS) return 0;
    g_brains[g_nbrains].tag = tagmask;
    g_brains[g_nbrains].fn = fn;
    g_brains[g_nbrains].ctx = ctx;
    g_nbrains++;
    if (g_logPath[0]) {
        char b[64];
        int n = wsprintfA(b, "[foundry] brain registered tag=0x%02X\r\n",
            (int)tagmask);
        flog(b, n);
    }
    return 1;
}
