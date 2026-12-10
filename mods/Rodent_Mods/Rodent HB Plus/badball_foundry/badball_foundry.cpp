/*
 * badball_foundry.cpp — data-driven custom badballs as one HB+ mod (MinGW).
 *
 * Drop a .ball file in balls/ next to the DLL and any level with matching
 * S1 refs (NAME, NAME1..NAME9) spawns that ball type.
 *
 * The foundry OWNS spawning and looks and keeps its own roster
 * (ball pointer -> type) as the authority for which balls are ours.
 * The file only describes the BODY: spawn numbers (constructor args),
 * look, and mesh. Everything the ball DOES is brain code in OTHER mods:
 * they hand the foundry a tick function via Foundry_RegisterBrain
 * (see foundry_api.h, registered by type NAME) and the foundry calls
 * it once per live ball per tick. No brain registered -> the ball runs
 * pure native (constructor params only).
 *
 * File format: key=value lines, '#' comments. Keys (all optional,
 * defaults give a plain native ball):
 *   name=COLDBALL        S1 prefix (bare + trailing digits)
 *   radius=26            CreateBadBall radius (AI fields are fixed:
 *                        chase/home huge, spin 0 — brains own them)
 *   tint_r/tint_g/tint_b diffuse preset (absent = mesh keeps its own)
 *   emi_r/emi_g/emi_b    emission preset (absent = no emission touch)
 *   emi_on=0             1 = arm emission (ball+0xC80)
 *   mesh=8ball           body mesh: shelf names (8ball default, funball,
 *                        bell, dizzy, mousetrap) borrow native shapes
 *                        through the per-draw gate. Anything else names a
 *                        file: Meshes\<value>.MESH on disk, loaded once
 *                        through the game's own mesh loader. The foundry
 *                        installs the per-draw gate itself (HB+ gives mods
 *                        no per-ball-draw callback).
 *   (unknown keys, incl. the old tag=, are ignored.)
 *
 * Requires: HB+ v3 loader, Mods/ folder. One verify-or-skip .text detour
 * (the per-draw mesh gate at Ball_Render+0); everything else is spawn +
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
#define BALL_TINT               0x2AC
#define BALL_EMI                0xC88
#define BALL_EMI_ARM            0xC80

/* AI fields (dword indices into the ball) written once at spawn: */
#define BB_HOME_I               0x318  /* +0xC60/+0xC64/+0xC68 home xyz */
#define BB_GATE_I               0x31D  /* +0xC74 master switch (1=active) */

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
static int g_installed = 0;

/* ---- type table (one entry per .ball file) ---- */
typedef struct {
    int loaded;
    char name[32];
    float radius;   /* body: size only — chase/home/spin are the brain's */
    float tint[3];
    float emi[3];
    int emi_on;
    int meshSlot;            /* App slot offset of the borrowed body mesh
                              * (0x268 8-ball default, 0x26C funball,
                              * 0x270 bell, 0x274 dizzy, 0x278 mousetrap) */
    int meshObj;             /* custom .MESH object (mesh=<file>), 0 = none */
    int meshTried;           /* custom load attempted (once per boot) */
    char meshName[64];       /* "Meshes\<file>" for the loader call */
    int fromCode;            /* body came from Foundry_DefineBody, not a file */
    int brainLogged;
} ftype_t;
static ftype_t g_types[FOUNDRY_MAXTYPES];
static int g_ntypes = 0;

/* ---- live balls ---- */
typedef struct {
    int live;
    int type;
    int ball;
    float hx, hy, hz;
} fslot_t;
static fslot_t g_slots[FOUNDRY_MAXBALLS];
static int g_nslots = 0;

/* ---- roster: the foundry's own ball->type memory. This is the authority
 * for "is this ball ours". Nothing is stamped on the balls; brains
 * register by type name, so types are unlimited. */
static int roster_type(int ball) {
    int i;
    if (!ball) return -1;
    for (i = 0; i < g_nslots; i++)
        if (g_slots[i].live && g_slots[i].ball == ball) return g_slots[i].type;
    return -1;
}

/* ---- external brains (separate AI mods register here, by type name) ---- */
#define FOUNDRY_MAXBRAINS 12
typedef struct {
    char name[32];
    foundry_tick_fn fn;
    void* ctx;
} brain_t;
static brain_t g_brains[FOUNDRY_MAXBRAINS];
static int g_nbrains = 0;

static int brain_name_eq(const char* a, const char* b) {
    int i;
    if (!a || !b) return 0;
    for (i = 0; i < 32; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;  /* both run past 31: our slots are 32-capped anyway */
}

static foundry_tick_fn brain_for(const char* name) {
    int i;
    if (!name || !name[0]) return NULL;
    for (i = 0; i < g_nbrains; i++)
        if (brain_name_eq(g_brains[i].name, name) && g_brains[i].fn)
            return g_brains[i].fn;
    return NULL;
}
static void* brain_ctx(const char* name) {
    int i;
    if (!name || !name[0]) return NULL;
    for (i = 0; i < g_nbrains; i++)
        if (brain_name_eq(g_brains[i].name, name) && g_brains[i].fn)
            return g_brains[i].ctx;
    return NULL;
}

/* Brains are per-process (DLLs stay loaded); types reload per boot.
 * Defined after flog (needs the log). */
static void log_brain_status(void);

/* ---- per-board state ---- */
static int g_lastBoard = 0;
static int g_started = 0;
static int g_tick = 0;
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
    int n = wsprintfA(b, "[foundry] %s type=%d name=%s\r\n",
        what, ti, g_types[ti].name);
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
        if (brain_for(g_types[ti].name))
            m = wsprintfA(b, "[foundry] brain ACTIVE for %s (external mod drives it)\r\n",
                g_types[ti].name);
        else
            m = wsprintfA(b, "[foundry] no brain for %s (runs native)\r\n",
                g_types[ti].name);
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
/* Quiet NaN (no fp lib, noinput dependency): presence marker. */
static float f_nan_val(void) {
    unsigned u = 0x7FC00000u;
    float f;
    nc_memcpy(&f, &u, 4);
    return f;
}
#define F_NAN (f_nan_val())

static void type_defaults(ftype_t* t) {
    nc_memset(t, 0, sizeof(*t));
    t->radius = 26.0f;
    /* Unpainted until keys/body say otherwise: NaN = leave the mesh alone. */
    t->tint[0] = F_NAN; t->tint[1] = F_NAN; t->tint[2] = F_NAN;
    t->emi[0] = F_NAN; t->emi[1] = F_NAN; t->emi[2] = F_NAN;
    t->emi_on = 0;
    t->meshSlot = 0x268;  /* native 8-ball body */
    t->meshObj = 0;
    t->meshTried = 0;
    t->meshName[0] = 0;
}

/* mesh= value shared by .ball files and code-defined bodies. Shelf
 * names borrow native shapes; anything else names a Meshes\ file. */
static void set_mesh_value(ftype_t* t, const char* v) {
    char ml[16];
    int mi;
    for (mi = 0; mi < 15 && v[mi]; mi++) {
        char c = v[mi];
        if (c >= 'A' && c <= 'Z') c += 32;
        ml[mi] = c;
    }
    ml[mi] = 0;
    if (!nc_strcmp(ml, "funball")) t->meshSlot = 0x26C;
    else if (!nc_strcmp(ml, "bell")) t->meshSlot = 0x270;
    else if (!nc_strcmp(ml, "dizzy")) t->meshSlot = 0x274;
    else if (!nc_strcmp(ml, "mousetrap")) t->meshSlot = 0x278;
    else if (!nc_strcmp(ml, "8ball") || !ml[0]) t->meshSlot = 0x268;
    else {
        int ni = 0, vi = 0;
        const char* pre = "Meshes\\";
        t->meshSlot = 0;
        while (pre[ni] && ni < 63) t->meshName[ni++] = pre[ni];
        while (v[vi] && ni < 63) t->meshName[ni++] = v[vi++];
        t->meshName[ni] = 0;
    }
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
            } else if (!nc_strcmp(k, "radius")) t->radius = p_atof(v, &ok);
            else if (!nc_strcmp(k, "tint_r")) t->tint[0] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "tint_g")) t->tint[1] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "tint_b")) t->tint[2] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_r")) t->emi[0] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_g")) t->emi[1] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_b")) t->emi[2] = p_atof(v, &ok);
            else if (!nc_strcmp(k, "emi_on")) t->emi_on = p_atoi(v, &ok) ? 1 : 0;
            else if (!nc_strcmp(k, "mesh")) {
                set_mesh_value(t, v);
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
    /* Code-defined bodies (Foundry_DefineBody at mod init) are already
     * in the table; files append after them. A file naming an existing
     * type is skipped below. */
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
            {
                int d;
                for (d = 0; d < g_ntypes; d++) {
                    if (brain_name_eq(g_types[d].name, t->name)) break;
                }
                if (d < g_ntypes) {
                    char b[96];
                    int m = wsprintfA(b, "[foundry] SKIP %s: name taken\r\n",
                        t->name);
                    flog(b, m);
                    continue;  /* code body owns this name */
                }
            }
            t->loaded = 1;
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

/* Paint is opt-in per group: a full triple present = stamp it, anything
 * less = the mesh keeps its own materials (custom meshes arrive painted). */
static void apply_look(int bb, ftype_t* t) {
    if (!valid_ptr(bb) || IsBadReadPtr((void*)bb, 0xD00)) return;
    if (t->tint[0] == t->tint[0] && t->tint[1] == t->tint[1]
        && t->tint[2] == t->tint[2]) {
        nc_memcpy((void*)(bb + BALL_TINT), &t->tint[0], 4);
        nc_memcpy((void*)(bb + BALL_TINT + 4), &t->tint[1], 4);
        nc_memcpy((void*)(bb + BALL_TINT + 8), &t->tint[2], 4);
    }
    if (t->emi[0] == t->emi[0] && t->emi[1] == t->emi[1]
        && t->emi[2] == t->emi[2]) {
        nc_memcpy((void*)(bb + BALL_EMI), &t->emi[0], 4);
        nc_memcpy((void*)(bb + BALL_EMI + 4), &t->emi[1], 4);
        nc_memcpy((void*)(bb + BALL_EMI + 8), &t->emi[2], 4);
        if (t->emi_on) *(unsigned char*)(bb + BALL_EMI_ARM) = 1;
    }
}

/* ---- per-draw mesh gate (the path). Ball_Render v[2] at 0x402DE0 draws
 * the App+0x268 mesh for EVERY ball with no per-ball read, and HB+ hands
 * mods no per-ball-draw callback — so the foundry installs its own 14-byte
 * detour at the render prologue (verify-or-skip, same recipe the LFL ice
 * driver uses). Per draw: restore-first, roster lookup by ball pointer
 * (compare only, safe for any ball), park the type's borrowed shelf mesh
 * in 0x268 for that one draw. No restore needed at quit: the exe image
 * is fresh every launch. If the site is already hooked, skip. */
static DWORD g_meshSavedMesh = 0;
static int g_meshSlotAddr = 0;   /* App+0x268 while a borrow is parked */
static int g_meshSwapped = 0;
static unsigned char* g_meshTramp = NULL;
extern "C" unsigned char* g_meshTrampPtr = NULL;  /* plain symbol for asm */

extern "C" void FoundryMeshLogic(DWORD ball);
void FoundryMeshLogic(DWORD ball) {
    int app, ti;
    ftype_t* t;
    int want, saved;
    /* restore-first: unpark whatever the previous draw borrowed */
    if (g_meshSwapped && g_meshSlotAddr) {
        if (!IsBadReadPtr((void*)g_meshSlotAddr, 4)) {
            if (*(DWORD*)g_meshSlotAddr != g_meshSavedMesh)
                *(DWORD*)g_meshSlotAddr = g_meshSavedMesh;
        }
        g_meshSwapped = 0;
        g_meshSavedMesh = 0;
        g_meshSlotAddr = 0;
    }
    ti = roster_type((int)ball);  /* pointer compares only: no deref */
    if (ti < 0 || ti >= FOUNDRY_MAXTYPES) return;
    t = &g_types[ti];
    if (!t->loaded) return;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return;
    if (IsBadReadPtr((void*)(app + 0x268), 4)) return;
    if (t->meshObj) {
        /* custom file mesh, loaded once at level start */
        want = t->meshObj;
        if (!valid_ptr(want) || IsBadReadPtr((void*)want, 0x10)) return;
    } else {
        /* native shelf borrow; stock slot needs no swap */
        if (t->meshSlot == 0x268) return;
        if (IsBadReadPtr((void*)(app + t->meshSlot), 4)) return;
        want = *(int*)(app + t->meshSlot);
        if (!valid_ptr(want) || IsBadReadPtr((void*)want, 0x10)) return;
    }
    saved = *(int*)(app + 0x268);
    if (!valid_ptr(saved) || IsBadReadPtr((void*)saved, 0x10)) return;
    g_meshSavedMesh = (DWORD)saved;
    *(DWORD*)(app + 0x268) = (DWORD)want;
    g_meshSlotAddr = app + 0x268;
    g_meshSwapped = 1;
}

__attribute__((naked)) static void Hook_FoundryMesh(void) {
    __asm__ __volatile__(
        "pushal\n\t"
        "pushl %%ecx\n\t"
        "call _FoundryMeshLogic\n\t"
        "addl $4, %%esp\n\t"
        "popal\n\t"
        "jmpl *_g_meshTrampPtr\n\t"
        ::: "memory"
    );
}

static void InstallFoundryMeshHook(void) {
    static const unsigned char want14[14] =
        { 0x6A,0xFF, 0x68,0x73,0x92,0x4C,0x00,
          0x64,0xA1,0x00,0x00,0x00,0x00, 0x50 };
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char* orig;
    int i;
    DWORD oldProtect;
    char b[80];
    int n;
    if (g_meshTramp) return;
    if (!exe) {
        n = wsprintfA(b, "[foundry] mesh hook: no exe handle, skipped\r\n");
        flog(b, n);
        return;
    }
    orig = (unsigned char*)exe + 0x2DE0;
    if (IsBadReadPtr(orig, 14)) {
        n = wsprintfA(b, "[foundry] mesh hook: site unreadable, skipped\r\n");
        flog(b, n);
        return;
    }
    if (orig[0] == 0xE9) {
        n = wsprintfA(b, "[foundry] mesh hook: already hooked, skipped\r\n");
        flog(b, n);
        return;
    }
    for (i = 0; i < 14; i++) {
        if (orig[i] != want14[i]) {
            n = wsprintfA(b, "[foundry] mesh hook: prologue mismatch, skipped\r\n");
            flog(b, n);
            return;
        }
    }
    g_meshTramp = (unsigned char*)VirtualAlloc(NULL, 24, MEM_COMMIT | MEM_RESERVE,
        PAGE_EXECUTE_READWRITE);
    if (!g_meshTramp) {
        n = wsprintfA(b, "[foundry] mesh hook: no tramp memory, skipped\r\n");
        flog(b, n);
        return;
    }
    nc_memcpy(g_meshTramp, orig, 14);
    g_meshTramp[14] = 0xE9;
    *(DWORD*)(g_meshTramp + 15) =
        (DWORD)((unsigned char*)exe + 0x2DE0 + 14) - (DWORD)(g_meshTramp + 19);
    if (!VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(g_meshTramp, 0, MEM_RELEASE);
        g_meshTramp = NULL;
        n = wsprintfA(b, "[foundry] mesh hook: unprotect failed, skipped\r\n");
        flog(b, n);
        return;
    }
    orig[0] = 0xE9;
    *(DWORD*)(orig + 1) = (DWORD)&Hook_FoundryMesh - ((DWORD)orig + 5);
    for (i = 5; i < 14; i++) orig[i] = 0x90;
    VirtualProtect(orig, 14, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 14);
    g_meshTrampPtr = g_meshTramp;
    n = wsprintfA(b, "[foundry] mesh hook installed at Ball_Render+0\r\n");
    flog(b, n);
}

/* Load "Meshes\<file>" through the game's own mesh loader (vtable slot
 * 0x4C on the object at App+0x22C — the same call that fills the App
 * shelf at boot: ecx=obj, edx=out, stack=[out, name], callee cleans 8).
 * Called once per type per boot, at level-start scan when the board and
 * device are live. Returns the mesh object or 0. Never crashes: every
 * pointer is probed, and the exe prologue shape is assumed, not the
 * loader's internals. */
__attribute__((noinline)) static int FoundryLoadCustomMesh(int app, ftype_t* t) {
    int obj, vtbl, fn, out = 0;
    const char* name;
    char b[96];
    int n;
    if (!valid_ptr(app) || IsBadReadPtr((void*)(app + 0x22C), 4)) return 0;
    obj = *(int*)(app + 0x22C);
    if (!valid_ptr(obj) || IsBadReadPtr((void*)obj, 4)) return 0;
    vtbl = *(int*)obj;
    if (!valid_ptr(vtbl) || IsBadReadPtr((void*)(vtbl + 0x4C), 4)) return 0;
    fn = *(int*)(vtbl + 0x4C);
    if (!valid_ptr(fn) || IsBadReadPtr((void*)fn, 16)) return 0;
    if (!t->meshName[0]) return 0;
    name = t->meshName;
    out = 0;
    __asm__ __volatile__(
        "pushl %2\n\t"
        "movl %1, %%edx\n\t"
        "pushl %%edx\n\t"
        "movl %0, %%ecx\n\t"
        "call *%3\n\t"
        : "+r"(obj)
        : "r"(&out), "r"(name), "r"(fn)
        : "eax", "ecx", "edx", "memory"
    );
    (void)obj;
    if (!valid_ptr(out) || IsBadReadPtr((void*)out, 0x10)) {
        n = wsprintfA(b, "[foundry] mesh %s: load failed, native body\r\n",
            t->meshName);
        flog(b, n);
        return 0;
    }
    n = wsprintfA(b, "[foundry] mesh %s: custom obj=0x%08X\r\n",
        t->meshName, (unsigned)out);
    flog(b, n);
    return out;
}

/* Spawn via the loader's own CreateBadBall (slot 42): native lifecycle.
 * Adopt the new ball by proximity scan (nearest roster-free badball
 * near the spawn point), write HOME + look. */
static int spawn_typed(HBPlusAPI* hb, ftype_t* t, float x, float y, float z) {
    size_t m = 0, k;
    Ball** list;
    int best = 0;
    float bestD = 150.0f;
    Vec3 spawn(x, y, z);
    /* AI fields fixed: chase/home huge, spin 0. Brains own them after. */
    hb->CreateBadBall(spawn, spawn, 4000000.0f, 4000000.0f, t->radius, 0.0f);
    list = hb->GetEnemies(&m);
    if (!list || m == 0 || m >= 500 || IsBadReadPtr(list, 4)) return 0;
    for (k = 0; k < m; k++) {
        int b = (int)list[k];
        float dx, dy, dz, d;
        if (!valid_ptr(b) || IsBadReadPtr((void*)b, 0xD00)) continue;
        if (*(int*)b != BADBALL_VTABLE) continue;
        if (roster_type(b) >= 0) continue;  /* ours already */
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
    }
    return best;
}

static void reset_board_state(const char* why) {
    char b[64];
    int i, n;
    for (i = 0; i < FOUNDRY_MAXBALLS; i++) {
        g_slots[i].live = 0;
        g_slots[i].ball = 0;
    }
    for (i = 0; i < FOUNDRY_MAXTYPES; i++) g_types[i].brainLogged = 0;
    g_nslots = 0;
    g_started = 0;
    g_tick = 0;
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
    dll_dir_plus(g_logPath, sizeof(g_logPath), "foundry.log");
    flog("[foundry] INIT log=foundry.log balls/*.ball next to DLL\r\n", 57);
    InstallFoundryMeshHook();  /* verify-or-skip; the per-draw mesh gate */
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    int app, board, i, ti;
    int player = 0;
    if (!g_api) return;
    if (!g_installed) {
        g_installed = 1;
        flog("[foundry] installed (carrier: spawn+look+roster, brains drive)\r\n", 64);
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
            if (t->meshSlot == 0 && !t->meshTried && t->meshName[0]) {
                t->meshTried = 1;  /* once per boot, whatever happens */
                t->meshObj = FoundryLoadCustomMesh(app, t);
            }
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
        if (p && !IsBadReadPtr(p, 0xD00)) player = (int)p;
    }

    /* Per live ball: brain code drives, or pure native. The foundry
     * never touches motion, touch, or bus notes itself. */
    for (i = 0; i < g_nslots; i++) {
        int bb = g_slots[i].ball;
        ftype_t* t;
        if (!g_slots[i].live) continue;
        t = &g_types[g_slots[i].type];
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
        {
            foundry_tick_fn fn = brain_for(t->name);
            if (fn) {
                foundry_ctx_t c;
                c.ball = bb;
                c.player = player;
                c.tick = g_tick;
                c.bus = NULL;  /* brains bring their own bus */
                fn(&c);
            }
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
    return 3;
}

/* A brain mod that carries its own body: no .ball file needed. First
 * definition wins (a .ball of the same name is skipped at load). */
extern "C" __declspec(dllexport) int __cdecl Foundry_DefineBody(
    const foundry_body_t* b) {
    ftype_t* t;
    int i;
    char b2[80];
    int n;
    if (!b || IsBadReadPtr((void*)b, sizeof(*b))) return 0;
    if (IsBadReadPtr((void*)b->name, 1) || !b->name[0]) return 0;
    for (i = 0; i < g_ntypes; i++) {
        if (brain_name_eq(g_types[i].name, b->name)) {
            n = wsprintfA(b2, "[foundry] body %s already defined, skipped\r\n",
                b->name);
            flog(b2, n);
            return 0;
        }
    }
    if (g_ntypes >= FOUNDRY_MAXTYPES) return 0;
    t = &g_types[g_ntypes];
    type_defaults(t);
    for (i = 0; i < 31 && b->name[i]; i++) t->name[i] = b->name[i];
    t->name[i] = 0;
    t->radius = (b->radius != b->radius) ? 26.0f : b->radius;
    for (i = 0; i < 3; i++) {
        t->tint[i] = b->tint[i];
        t->emi[i] = b->emi[i];
    }
    /* A zeroed body means "no opinion": all-zero triple = unpainted. */
    if (t->tint[0] == 0.0f && t->tint[1] == 0.0f && t->tint[2] == 0.0f) {
        t->tint[0] = F_NAN; t->tint[1] = F_NAN; t->tint[2] = F_NAN;
    }
    if (t->emi[0] == 0.0f && t->emi[1] == 0.0f && t->emi[2] == 0.0f) {
        t->emi[0] = F_NAN; t->emi[1] = F_NAN; t->emi[2] = F_NAN;
    }
    t->emi_on = b->emi_on ? 1 : 0;
    if (!IsBadReadPtr((void*)b->mesh, 1) && b->mesh[0]) {
        char mv[48];
        for (i = 0; i < 47 && b->mesh[i]; i++) mv[i] = b->mesh[i];
        mv[i] = 0;
        set_mesh_value(t, mv);
    }
    t->loaded = 1;
    t->fromCode = 1;
    t->brainLogged = 0;
    g_ntypes++;
    n = wsprintfA(b2, "[foundry] body defined in code: %s\r\n", t->name);
    flog(b2, n);
    return 1;
}

/* name = the .ball type name, exact case (e.g. "RUNAWAY"). */
extern "C" __declspec(dllexport) int __cdecl Foundry_RegisterBrain(
    const char* name, foundry_tick_fn fn, void* ctx) {
    int i;
    if (!name || !fn) return 0;
    if (IsBadReadPtr((void*)name, 1) || !name[0]) return 0;
    for (i = 0; i < g_nbrains; i++) {
        if (brain_name_eq(g_brains[i].name, name)) {
            g_brains[i].fn = fn;
            g_brains[i].ctx = ctx;
            if (g_logPath[0])
                flog("[foundry] brain re-registered (last wins)\r\n", 46);
            return 1;
        }
    }
    if (g_nbrains >= FOUNDRY_MAXBRAINS) return 0;
    for (i = 0; i < 31 && name[i]; i++) g_brains[g_nbrains].name[i] = name[i];
    g_brains[g_nbrains].name[i] = 0;
    g_brains[g_nbrains].fn = fn;
    g_brains[g_nbrains].ctx = ctx;
    g_nbrains++;
    if (g_logPath[0]) {
        char b[96];
        int n = wsprintfA(b, "[foundry] brain registered for %s\r\n", name);
        flog(b, n);
    }
    return 1;
}
