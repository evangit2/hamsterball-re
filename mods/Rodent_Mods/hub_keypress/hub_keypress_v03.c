/* hub_keypress v03 — medalring-method summon + v01 recolor core.
 *
 * Per board: scan S1 (v01 proven pattern: level=*(board+0x8AC),
 * section=*(level+0x480), count=*(section+0x898), array=*(section+0xCA0),
 * entry name=*(entry+0), pos xyz=entry+0x04/0x08/0x0C) for KEYPRESS(X) refs
 * (case-insensitive prefix, single char between parens; letters via toupper
 * A-Z=0x41-0x5A, digits 0-9=0x30-0x39, other chars logged + skipped).
 * N refs (16 max).
 *
 * For each ref, SUMMON one fixed object EXACTLY like medalring.c summons
 * MetalRing visuals (medalring.c proven live; _WIP medalring/):
 *   meshMem = operator_new(0x10D0)                      [0x4BA57B]
 *   mesh    = Level_MeshWorldCtor(meshMem, gfx, "keypress") [0x461510]
 *             (keypress.MESHWORLD sits next to the game exe, same as
 *             MetalRing.MESHWORLD sat next to it for "Levels\\MetalRing")
 *   objMem  = operator_new(0x10E8)
 *   obj     = Fallout_ctor(objMem, board, x, y, z, mesh) [0x43BBC0]
 *             (S1 xyz passed straight through, medalring-style; the sphere
 *             is authored at origin so it lands centered on the ref)
 *   register (AthenaList_Append [0x453810]):
 *     (board+0x2578, obj)  (board+0xCD4, obj)
 *     col = *(obj+0x10D4); (mainCol+0x18, col), mainCol = *(board+0x8B0)
 *     mdb = *(*(board+0x8AC)+0x480); (mdb+0x1C, obj)
 * Per board change, stale objects are destroyed via vtable dtor (+0x2C*4,
 * VirtualQuery exec-checked, owner obj+0x10D0 == old board) — medalring
 * cleanup_spawns mirror.
 *
 * Recolor = v01 proven core, retargeted at the summoned objects' materials:
 * keypress.txt next to DLL (auto-created default if missing): full powered
 * material (DiffuseR/G/B/A, AmbientR/G/B, SpecularR/G/B, SpecularPower,
 * EmissiveR/G/B; one shared powered set). Hot re-read ~1/sec so RodentRacer
 * can tune live. Each poll (pause/quit gated): if a ref's key is held
 * (GetAsyncKeyState high bit) write powered to ALL its tracked rows (mesh
 * MW store + spawned col MW store, medalring dual-tint precedent), else
 * restore saved natives. Log: INIT, per-ref FOUND/MISS lines, per-transition
 * POWER ON/OFF lines (edge only).
 *
 * NOTE on the diamond_weasel_mod precedent: it is NOT transferable here.
 * diamond_weasel_mod.c builds no 3D MeshBuffer at all — its "procedural
 * composite" is a 2D screen-space TL-vertex (D3DFVF_TLVERTEX) DrawPrimitiveUP
 * sprite composite for the results screen (texture/particle hooks at
 * 0x42C7C0/0x44ABF0/0x44AD50). No alloc size / ctor sequence / strip / vdata
 * / admin fill / list insertion / pose exists in it for 3D MeshBuffers.
 * The only transferable 3D precedent is medalring.c (file-load + Fallout +
 * 4 appends), mirrored exactly above.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress_v03.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
 *   verify: i686-w64-mingw32-objdump -p bass.dll | grep BASS_ (15 plain
 *   BASS_* exports, no @ suffix)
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
#define APP_GFX_PTR          0x174

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_PAUSED_FLAG    0x874
#define BOARD_LEVEL_PTR      0x8AC   /* main level (render tree root holder) */
#define BOARD_MAINCOL_PTR    0x8B0   /* main collision/render list holder */
#define BOARD_CD4            0xCD4
#define BOARD_OBJ_LIST       0x2578  /* board object list (DFLOOR precedent) */

#define LEVEL_MW_PTR         0x08
#define LEVEL_CHILDREN       0x18   /* embedded AthenaList of child Levels */
#define LEVEL_SCENEOBJ       0x480  /* scene/MW holder (S1 lives under it) */

/* S1 ref-point table */
#define MW_SECTION3_PTR      0x480
#define MW_NODELIST_COUNT    0x898
#define MW_NODELIST_DATA     0xCA0
#define REF_NAME             0x00
#define REF_X                0x04
#define REF_Y                0x08
#define REF_Z                0x0C

/* MeshWorld material array + MeshBuffer material index */
#define MW_MAT_COUNT         0x24
#define MW_MAT_ARRAY         0x28
#define MB_MATIDX            0x04
#define MB_NAME              0x864

/* Fallout object links (medalring-observed) */
#define OBJ_OWNER_BOARD      0x10D0
#define OBJ_COL_LEVEL        0x10D4

/* RenderContext/D3DMATERIAL8+vtable material row (0x50 bytes) */
#define MAT_DIF              0x04
#define MAT_AMB              0x14
#define MAT_SPEC             0x24
#define MAT_EMI              0x34
#define MAT_POWER            0x44
#define MAT_ROW              0x50

/* Summon ctor RVAs (image base 0x400000; medalring.c / LFL lf_00_core.c) */
#define RVA_OPERATOR_NEW     0x000BA57B /* __cdecl(size) */
#define RVA_MESH_CTOR        0x00061510 /* __thiscall(mem, gfx, path) */
#define RVA_FALLOUT_CTOR     0x0003BBC0 /* __thiscall(mem, board, x,y,z, mesh) */
#define RVA_ATHENA_APPEND    0x00053810 /* __thiscall(list, item) */

typedef void *(__cdecl *operator_new_t)(unsigned int size);
typedef void *(__thiscall *Level_MeshWorldCtor_t)(void *mem, void *gfx,
                                                  const char *meshPath);
typedef void *(__thiscall *Fallout_Ctor_t)(void *mem, void *board,
                                           float x, float y, float z,
                                           void *mesh);
typedef void (__thiscall *AthenaList_Append_t)(void *list, int item);
typedef void (__thiscall *obj_dtor_t)(void *obj);

static operator_new_t pfnNew = (operator_new_t)RVA_OPERATOR_NEW;
static Level_MeshWorldCtor_t pfnMeshCtor = (Level_MeshWorldCtor_t)RVA_MESH_CTOR;
static Fallout_Ctor_t pfnFallout = (Fallout_Ctor_t)RVA_FALLOUT_CTOR;
static AthenaList_Append_t pfnListAppend =
    (AthenaList_Append_t)RVA_ATHENA_APPEND;

static void resolve_summon_fns(void) {
    DWORD base = 0;
    {
        HMODULE h = GetModuleHandleA(NULL);
        if (h) base = (DWORD)h;
    }
    if (!base) return;
    pfnNew = (operator_new_t)(base + RVA_OPERATOR_NEW);
    pfnMeshCtor = (Level_MeshWorldCtor_t)(base + RVA_MESH_CTOR);
    pfnFallout = (Fallout_Ctor_t)(base + RVA_FALLOUT_CTOR);
    pfnListAppend = (AthenaList_Append_t)(base + RVA_ATHENA_APPEND);
}

#define MAXREFS              16
#define MAXROWS              4    /* material rows tracked per store */

/* ================================================================ */
/* BASS PROXY (v3 lazy loader, hub_banner v05 pattern; v01-verbatim) */
/* ================================================================ */

static HMODULE g_hRealBass = NULL;

static BOOL (__stdcall *real_BASS_Init)(int, int, DWORD, HWND, const void*);
static void (__stdcall *real_BASS_Free)(void);
static HSTREAM (__stdcall *real_BASS_StreamCreateFile)(BOOL, const void*, QWORD, QWORD, DWORD);
static BOOL (__stdcall *real_BASS_StreamFree)(HSTREAM);
static HMUSIC (__stdcall *real_BASS_MusicLoad)(BOOL, const void*, DWORD, DWORD, DWORD, DWORD);
static BOOL (__stdcall *real_BASS_MusicFree)(HMUSIC);
static BOOL (__stdcall *real_BASS_ChannelSetAttributes)(DWORD, int, float, int);
static HMUSIC (__stdcall *real_BASS_MusicPlayEx)(DWORD, DWORD, int, DWORD);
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
    {
        char *p = strrchr(path, '\\');
        if (p) strcpy(p + 1, "bass_real.dll");
        else strcpy(path, "bass_real.dll");
    }
    g_hRealBass = LoadLibraryA(path);
    if (!g_hRealBass) return;
    real_BASS_Init            = (void*)GetProcAddress(g_hRealBass, "BASS_Init");
    real_BASS_Free            = (void*)GetProcAddress(g_hRealBass, "BASS_Free");
    real_BASS_StreamCreateFile = (void*)GetProcAddress(g_hRealBass, "BASS_StreamCreateFile");
    real_BASS_StreamFree      = (void*)GetProcAddress(g_hRealBass, "BASS_StreamFree");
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
    log_path(path, "hub_keypress.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

/* ================================================================ */
/* CONFIG: keypress.txt (full powered material; v01-verbatim)        */
/* ================================================================ */

typedef struct {
    float difR, difG, difB, difA;
    float ambR, ambG, ambB;
    float specR, specG, specB;
    float power;
    float emiR, emiG, emiB;
} PoweredMat;

static PoweredMat g_powered = {
    0.0f, 1.0f, 1.0f, 1.0f,   /* diffuse cyan, opaque */
    0.0f, 0.4f, 0.4f,         /* ambient */
    1.0f, 1.0f, 1.0f,         /* specular */
    60.0f,                    /* power */
    0.0f, 0.5f, 0.5f          /* emissive */
};
static DWORD g_cfgLastRead = 0;

static void write_default_config(const char *path) {
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "# hub_keypress powered material (while key held)\n");
        fprintf(f, "DiffuseR: 0.0\nDiffuseG: 1.0\nDiffuseB: 1.0\nDiffuseA: 1.0\n");
        fprintf(f, "AmbientR: 0.0\nAmbientG: 0.4\nAmbientB: 0.4\n");
        fprintf(f, "SpecularR: 1.0\nSpecularG: 1.0\nSpecularB: 1.0\n");
        fprintf(f, "SpecularPower: 60.0\n");
        fprintf(f, "EmissiveR: 0.0\nEmissiveG: 0.5\nEmissiveB: 0.5\n");
        fclose(f);
    }
}

static void read_power_config(int force) {
    char path[MAX_PATH], line[256];
    FILE *f;
    DWORD now = GetTickCount();
    if (!force && (now - g_cfgLastRead) < 1000) return;  /* ~1/sec hot re-read */
    g_cfgLastRead = now;
    log_path(path, "keypress.txt");
    f = fopen(path, "r");
    if (!f) { write_default_config(path); return; }
    while (fgets(line, sizeof(line), f)) {
        char *t = line, *v;
        float fv;
        while (*t == ' ' || *t == '\t') t++;
        if (*t == '#' || *t == ';' || *t == '\r' || *t == '\n' || *t == 0) continue;
        v = strchr(t, ':');
        if (!v) continue;
        *v = 0; v++;
        while (*v == ' ' || *v == '\t') v++;
        fv = (float)atof(v);
#define SETKEY(n, field) if (_stricmp(t, n) == 0) { g_powered.field = fv; continue; }
        SETKEY("DiffuseR", difR) SETKEY("DiffuseG", difG)
        SETKEY("DiffuseB", difB) SETKEY("DiffuseA", difA)
        SETKEY("AmbientR", ambR) SETKEY("AmbientG", ambG)
        SETKEY("AmbientB", ambB)
        SETKEY("SpecularR", specR) SETKEY("SpecularG", specG)
        SETKEY("SpecularB", specB)
        SETKEY("SpecularPower", power)
        SETKEY("EmissiveR", emiR) SETKEY("EmissiveG", emiG)
        SETKEY("EmissiveB", emiB)
    }
    fclose(f);
}

/* ================================================================ */
/* REF SLOTS (medalring-method summon model)                         */
/* ================================================================ */

typedef struct {
    int used;                 /* S1 KEYPRESS ref parsed */
    char refName[32];         /* e.g. KEYPRESS(E) */
    char keyChar;             /* char between parens (upper for letters) */
    int vk;                   /* virtual-key code */
    float rx, ry, rz;         /* live S1 position (passed to Fallout_ctor) */
    /* Summon products */
    DWORD obj;                /* Fallout object (drawn + collidable) */
    DWORD colLvl;             /* *(obj+0x10D4) collision level */
    DWORD meshLevel;          /* MeshWorldCtor product (material template) */
    /* Tracked material rows: mesh store + spawned col store */
    DWORD meshMW;
    DWORD meshRow[MAXROWS];
    BYTE meshNative[MAXROWS][MAT_ROW];
    int meshN;
    DWORD colMW;
    DWORD colRow[MAXROWS];
    BYTE colNative[MAXROWS][MAT_ROW];
    int colN;
    int summoned;             /* all steps done + natives saved */
    int tries;                /* summon attempts (first 3 logged) */
    int heldPrev;             /* last tick held state (edge detect) */
    int powered;              /* powered set currently written */
} RefSlot;

static RefSlot g_refs[MAXREFS];
static int g_nrefs = 0;
static DWORD g_lastBoard = 0;
static int g_boardLogged = 0;   /* NO-REFS terminal line emitted */
static int g_scanDone = 0;      /* per-board S1 scan done */

/* S1 scan for KEYPRESS(c) refs. Returns -1 when S1 not ready (transient,
 * retry next tick), else count stored in g_refs (0 = valid scan, no refs). */
static int scan_keypress_refs(DWORD board) {
    DWORD level, section, count, arrayBase, entry;
    DWORD *entries;
    int i;
    g_nrefs = 0;
    if (IsBadReadPtr((void*)(board + BOARD_LEVEL_PTR), 4)) return -1;
    level = *(DWORD*)(board + BOARD_LEVEL_PTR);
    if (level < 0x10000) return -1;
    if (IsBadReadPtr((void*)(level + MW_SECTION3_PTR), 4)) return -1;
    section = *(DWORD*)(level + MW_SECTION3_PTR);
    if (section < 0x10000) return -1;
    if (IsBadReadPtr((void*)(section + MW_NODELIST_COUNT), 4)) return -1;
    count = *(DWORD*)(section + MW_NODELIST_COUNT);
    if (count == 0 || count > 5000) return -1;
    if (IsBadReadPtr((void*)(section + MW_NODELIST_DATA), 4)) return -1;
    arrayBase = *(DWORD*)(section + MW_NODELIST_DATA);
    if (arrayBase < 0x10000) return -1;
    entries = (DWORD*)arrayBase;
    if (IsBadReadPtr(entries, count * 4)) return -1;
    for (i = 0; i < (int)count && g_nrefs < MAXREFS; i++) {
        char *entryName;
        entry = entries[i];
        if (entry < 0x10000) continue;
        if (IsBadReadPtr((void*)entry, 16)) continue;
        entryName = *(char**)(entry + REF_NAME);
        if (!entryName || IsBadReadPtr(entryName, 12)) continue;
        if (_strnicmp(entryName, "KEYPRESS(", 9) != 0) continue;
        /* Single char between parens: KEYPRESS(X) => [9]=X [10]=')' */
        if (entryName[9] == 0 || entryName[10] != ')') {
            diag_logf("SKIP board=%08X ref=\"%.24s\" reason=bad-parens",
                      board, entryName);
            continue;
        }
        {
            RefSlot *r = &g_refs[g_nrefs];
            char kc = entryName[9];
            int vk = 0;
            if (kc >= 'a' && kc <= 'z') kc -= 32;
            if (kc >= 'A' && kc <= 'Z') vk = 0x41 + (kc - 'A');
            else if (kc >= '0' && kc <= '9') vk = 0x30 + (kc - '0');
            else {
                diag_logf("SKIP board=%08X ref=\"%.24s\" reason=unsupported-char",
                          board, entryName);
                continue;
            }
            memset(r, 0, sizeof(*r));
            r->used = 1;
            strncpy(r->refName, entryName, sizeof(r->refName) - 1);
            r->keyChar = kc;
            r->vk = vk;
            r->rx = *(float*)(entry + REF_X);
            r->ry = *(float*)(entry + REF_Y);
            r->rz = *(float*)(entry + REF_Z);
            g_nrefs++;
        }
    }
    return g_nrefs;
}

/* Destroy stale summoned objects owned by the old board (medalring
 * cleanup_spawns mirror: vtable dtor +0x2C*4, VirtualQuery exec-checked). */
static void cleanup_spawns(DWORD oldBoard) {
    int i;
    for (i = 0; i < g_nrefs; i++) {
        RefSlot *r = &g_refs[i];
        void *o;
        DWORD vt;
        obj_dtor_t d;
        MEMORY_BASIC_INFORMATION mbi;
        if (!r->used || !r->obj) continue;
        o = (void*)r->obj;
        if (IsBadReadPtr(o, OBJ_OWNER_BOARD + 4)) { r->obj = 0; continue; }
        if (*(DWORD*)((char*)o + OBJ_OWNER_BOARD) != oldBoard) continue;
        vt = *(DWORD*)o;
        if (!vt || IsBadReadPtr((void*)vt, 0xC0)) continue;
        d = *(obj_dtor_t*)(vt + 0x2C * 4);
        if (!d) continue;
        if (!VirtualQuery((void*)d, &mbi, sizeof(mbi))) continue;
        if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
                             PAGE_EXECUTE_READWRITE |
                             PAGE_EXECUTE_WRITECOPY)))
            continue;
        d(o);
        r->obj = 0;
    }
}

/* Save up to MAXROWS material rows of a MeshWorld (medalring tint_materials
 * addressing: MW+0x24 count, MW+0x28 array, 0x50 stride). Returns rows. */
static int save_mw_rows(DWORD mw, DWORD *rows, BYTE (*natives)[MAT_ROW]) {
    int cnt, i, n = 0;
    DWORD arr;
    if (!mw || IsBadReadPtr((void*)mw, 0x30)) return 0;
    cnt = *(int*)(mw + MW_MAT_COUNT);
    arr = *(DWORD*)(mw + MW_MAT_ARRAY);
    if (cnt <= 0 || cnt > 256 || !arr) return 0;
    if (IsBadReadPtr((void*)arr, MAT_ROW)) return 0;
    for (i = 0; i < cnt && n < MAXROWS; i++) {
        DWORD m = arr + (DWORD)i * MAT_ROW;
        if (IsBadReadPtr((void*)m, MAT_ROW)) break;
        rows[n] = m;
        memcpy(natives[n], (void*)m, MAT_ROW);
        n++;
    }
    return n;
}

/* Summon one ref, medalring-sequence mirror.
 * Returns 1 resolved, 0 transient (retry next tick), -1 terminal MISS. */
static int summon_ref(DWORD board, RefSlot *r) {
    DWORD app, gfx, meshMem, mesh, objMem, obj;
    DWORD meshMW, colLvl, colMW, mainCol, lvl, mdb;
    r->tries++;
    app = *(DWORD*)APP_PTR;
    if (!app || IsBadReadPtr((void*)(app + APP_GFX_PTR), 4)) return 0;
    gfx = *(DWORD*)(app + APP_GFX_PTR);
    if (gfx < 0x10000 || IsBadReadPtr((void*)gfx, 4)) return 0;

    /* 1. MeshWorldCtor product (template; carries valid MW/materials). */
    meshMem = (DWORD)pfnNew(0x10D0);
    if (!meshMem) return 0;
    mesh = (DWORD)pfnMeshCtor((void*)meshMem, (void*)gfx, "keypress");
    if (!mesh) {
        if (r->tries <= 3)
            diag_logf("RETRY board=%08X ref=%s key=%c mesh-load-FAIL try=%d",
                      board, r->refName, r->keyChar, r->tries);
        return 0;
    }
    r->meshLevel = mesh;
    if (IsBadReadPtr((void*)(mesh + LEVEL_MW_PTR), 4)) return 0;
    meshMW = *(DWORD*)(mesh + LEVEL_MW_PTR);
    r->meshMW = meshMW;
    r->meshN = save_mw_rows(meshMW, r->meshRow, r->meshNative);
    /* medalring precedent: proceed even if tinted==0 (no abort gate) */

    /* 2. Fallout object at the S1 xyz (pose passed to ctor, medalring-style;
     * no S5 translation: the sphere is authored at origin). */
    objMem = (DWORD)pfnNew(0x10E8);
    if (!objMem) return 0;
    obj = (DWORD)pfnFallout((void*)objMem, (void*)board,
                            r->rx, r->ry, r->rz, (void*)mesh);
    if (!obj) {
        if (r->tries <= 3)
            diag_logf("RETRY board=%08X ref=%s key=%c fallout-FAIL try=%d",
                      board, r->refName, r->keyChar, r->tries);
        return 0;
    }
    r->obj = obj;

    /* 3. Four AthenaList registrations (medalring-EXACT: unconditional
     * board appends; null + small-struct guards only, no +0x40C gates). */
    pfnListAppend((void*)(board + BOARD_OBJ_LIST), (int)obj);
    pfnListAppend((void*)(board + BOARD_CD4), (int)obj);
    colLvl = *(DWORD*)(obj + OBJ_COL_LEVEL);
    r->colLvl = colLvl;
    if (!IsBadReadPtr((void*)(board + BOARD_MAINCOL_PTR), 4)) {
        mainCol = *(DWORD*)(board + BOARD_MAINCOL_PTR);
        if (mainCol && !IsBadReadPtr((void*)mainCol, 0x30))
            pfnListAppend((void*)(mainCol + 0x18), (int)colLvl);
    }
    if (!IsBadReadPtr((void*)(board + BOARD_LEVEL_PTR), 4)) {
        lvl = *(DWORD*)(board + BOARD_LEVEL_PTR);
        if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
            mdb = *(DWORD*)(lvl + LEVEL_SCENEOBJ);
            if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                pfnListAppend((void*)(mdb + 0x1C), (int)obj);
        }
    }

    /* 4. Best-effort: track the spawned copy's materials too (medalring
     * dual-tint precedent — the clone may own its material rows). */
    if (!IsBadReadPtr((void*)(colLvl + LEVEL_MW_PTR), 4)) {
        colMW = *(DWORD*)(colLvl + LEVEL_MW_PTR);
        r->colMW = colMW;
        r->colN = save_mw_rows(colMW, r->colRow, r->colNative);
    }

    r->summoned = 1;
    diag_logf("FOUND board=%08X ref=%s key=%c pos=(%.1f,%.1f,%.1f) obj=%08X meshRows=%d colRows=%d",
              board, r->refName, r->keyChar, r->rx, r->ry, r->rz,
              obj, r->meshN, r->colN);
    return 1;
}

static void write_powered(DWORD mat) {
    if (IsBadWritePtr((void*)mat, MAT_ROW)) return;
    *(float*)(mat + MAT_DIF + 0) = g_powered.difR;
    *(float*)(mat + MAT_DIF + 4) = g_powered.difG;
    *(float*)(mat + MAT_DIF + 8) = g_powered.difB;
    *(float*)(mat + MAT_DIF + 12) = g_powered.difA;
    *(float*)(mat + MAT_AMB + 0) = g_powered.ambR;
    *(float*)(mat + MAT_AMB + 4) = g_powered.ambG;
    *(float*)(mat + MAT_AMB + 8) = g_powered.ambB;
    *(float*)(mat + MAT_SPEC + 0) = g_powered.specR;
    *(float*)(mat + MAT_SPEC + 4) = g_powered.specG;
    *(float*)(mat + MAT_SPEC + 8) = g_powered.specB;
    *(float*)(mat + MAT_EMI + 0) = g_powered.emiR;
    *(float*)(mat + MAT_EMI + 4) = g_powered.emiG;
    *(float*)(mat + MAT_EMI + 8) = g_powered.emiB;
    *(float*)(mat + MAT_POWER) = g_powered.power;
}

static void power_ref(RefSlot *r) {
    int i;
    for (i = 0; i < r->meshN; i++) write_powered(r->meshRow[i]);
    for (i = 0; i < r->colN; i++) write_powered(r->colRow[i]);
}

static void restore_ref(RefSlot *r) {
    int i;
    for (i = 0; i < r->meshN; i++) {
        if (!IsBadWritePtr((void*)r->meshRow[i], MAT_ROW))
            memcpy((void*)r->meshRow[i], r->meshNative[i], MAT_ROW);
    }
    for (i = 0; i < r->colN; i++) {
        if (!IsBadWritePtr((void*)r->colRow[i], MAT_ROW))
            memcpy((void*)r->colRow[i], r->colNative[i], MAT_ROW);
    }
}

/* ================================================================ */
/* POLL HANDLER (16ms background worker, no code hooks; v01 pattern) */
/* ================================================================ */

static void poll_once(void) {
    DWORD app, profile, board;
    int i;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;          /* quit gate */

    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;
    if (board < 0x10000) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)) return;

    /* Board-change + scan + summon run with NO pause gate (medalring
     * precedent: it has no pause/quit gates and spawns during board load,
     * before the renderer snapshots the drawn list; gating spawn until
     * after unpause appends too late and never draws). */
    if (board != g_lastBoard) {
        if (g_lastBoard) cleanup_spawns(g_lastBoard);
        g_lastBoard = board;
        g_boardLogged = 0;
        g_scanDone = 0;
        g_nrefs = 0;
        memset(g_refs, 0, sizeof(g_refs));
    }

    /* Hot re-read config ~1/sec (values only; mapping untouched). */
    read_power_config(0);

    /* Per-board S1 scan (once S1 list is non-empty). */
    if (!g_scanDone) {
        int sc = scan_keypress_refs(board);
        if (sc < 0) return;   /* S1 not ready: silent retry next tick */
        if (sc == 0) {
            if (!g_boardLogged) {
                g_boardLogged = 1;
                diag_logf("BOARD board=%08X no-KEYPRESS-refs", board);
            }
            g_scanDone = 1;
            return;
        }
        g_scanDone = 1;
    }

    /* Per-board summon pass (retried each tick until terminal). */
    {
        int pending = 0;
        for (i = 0; i < g_nrefs; i++) {
            RefSlot *r = &g_refs[i];
            int rc;
            if (!r->used || r->summoned) continue;
            rc = summon_ref(board, r);
            if (rc == 0) pending = 1;
            else if (rc < 0) { r->used = 0; }  /* terminal MISS */
            (void)pending;
        }
    }

    /* Per-tick hold/restore with per-ref edge logs (rows are per-ref
     * private — each summon owns its MeshWorld — so no OR-claim needed).
     * Pause-gated: no material writes while paused (v01 pattern); spawn
     * above is intentionally NOT gated (medalring precedent). */
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;
    for (i = 0; i < g_nrefs; i++) {
        RefSlot *r = &g_refs[i];
        int held;
        if (!r->used || !r->summoned) continue;
        held = (GetAsyncKeyState(r->vk) & 0x8000) != 0;
        if (held != r->heldPrev) {
            r->heldPrev = held;
            diag_logf("POWER %s board=%08X ref=%s key=%c",
                      held ? "ON" : "OFF", board, r->refName, r->keyChar);
        }
        if (held && !r->powered) { power_ref(r); r->powered = 1; }
        else if (!held && r->powered) { restore_ref(r); r->powered = 0; }
    }
}

/* ================================================================ */
/* WORKER THREAD + DLLMAIN                                           */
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
    resolve_summon_fns();
    diag_logf("=== HUB_KEYPRESS v03 LOADED (medalring-method) new=%08X mesh=%08X fallout=%08X append=%08X ===",
              (unsigned)RVA_OPERATOR_NEW + 0x400000,
              (unsigned)RVA_MESH_CTOR + 0x400000,
              (unsigned)RVA_FALLOUT_CTOR + 0x400000,
              (unsigned)RVA_ATHENA_APPEND + 0x400000);
    read_power_config(1);
    for (;;) {
        poll_once();
        Sleep(16);
    }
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
