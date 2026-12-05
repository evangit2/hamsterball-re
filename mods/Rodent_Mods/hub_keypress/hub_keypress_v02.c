/* hub_keypress v02 — summon model (BRIDGE/BADBALL precedent).
 *
 * Per board: scan S1 for refs named exactly KEYPRESS(X) (case-insensitive
 * prefix, single char between parens; letters via toupper A-Z=0x41-0x5A,
 * digits 0-9=0x30-0x39, other chars logged + skipped). N refs (16 max).
 *
 * For each ref, SUMMON one fixed object:
 *   1. Load the keypress meshworld file (MeshWorldCtor 0x461510 =
 *      operator_new(0x10D0) + Level_MeshWorldCtor(mem, gfx, path),
 *      gfx = *(App+0x174), App = *(board+0x878) — LFL S1EnsureMeshWorld
 *      pattern, lf_05_create.c). Relative extensionless path ("keypress"
 *      then "Levels\\keypress"): the native loader resolves those
 *      silently, while absolute/with-extension forms pop a modal dialog.
 *   2. Translate its S5 verts to the ref xyz (sphere authored at origin).
 *   3. Register the mesh Level on the render-object list
 *      (board+0x8B0)+0x18 via AthenaList_Append 0x453810 (native S1
 *      dispatcher-tail out2 precedent, objdump-verified).
 *   4. Track its MeshBuffer + material row (mesh MW+0x28 + MB+0x04*0x50,
 *      stride 0x50 D3DMATERIAL8 order, full native 0x50 saved per board).
 *
 * File resolution: game-dir/keypress.MESHWORLD first, then
 * Levels/keypress.MESHWORLD. Missing file = log MISS + skip, never crash.
 * One fixed meshworld file (placeholder sphere now, real object later);
 * variables in the S1 name are behavior params only (the activating key).
 * No <MESH> tags, no extract_tag.
 *
 * v01's nearest-centroid file matching is DELETED (scrapped architecture).
 * Reused from v01 (proven): BASS proxy, S1 scan offsets, keypress.txt
 * config + hot reload, write_powered/restore_native, POWER ON/OFF edge
 * logs, pause/quit gates, 16ms worker thread (the 0x46C1F1 tick host
 * doesn't fire in-race on this build; GetAsyncKeyState is thread-safe).
 *
 * Live S1 triple order (binary-verified): +0x04=X, +0x08=Z, +0x0C=Y.
 * S5 verts are engine (x,y,z), 32B stride.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress_v02.c -lwinmm \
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
#define BOARD_APP_PTR          0x878
#define BOARD_MESHWORLD_ALIAS  0x8AC
#define BOARD_RENDEROBJ        0x8B0
#define BOARD_LEVEL_PTR        0x8AC

#define LEVEL_MW_PTR         0x08
#define LEVEL_CHILDREN       0x18   /* embedded AthenaList of child Levels */
#define LEVEL_SCENEOBJ       0x480
#define LEVEL_S5LINK         0x47C  /* +0x47C -> +0x480 -> +0x440 = S5 verts */
#define LEVEL_SUBFLAG        0x430 /* 0 = leaf (draw MBs), !=0 = branch.
                                    * Scene_LoadMeshWorld sets =1 when the
                                    * file root has sub_level_count>0; our
                                    * leaf file must read 0 — operator_new
                                    * memory is uninitialized, so force it. */

#define SCENEOBJ_VERTARR     0x440

/* S1 ref-point table (section object +0x894 embedded AthenaList) */
#define MW_SECTION3_PTR      0x480
#define MW_NODELIST_COUNT    0x898
#define MW_NODELIST_DATA     0xCA0
#define REF_NAME             0x00
#define REF_X                0x04
#define REF_Y                0x08   /* live order is (X,Z,Y): +0x08 = Z */
#define REF_Z                0x0C   /* +0x0C = Y */

/* Render MeshWorld + MeshBuffer */
#define MW_MAT_COUNT         0x24
#define MW_MAT_ARRAY         0x28
#define MW_MB_LIST           0x2C   /* embedded AthenaList */
#define MW_MB_COUNT          0x30
#define MW_MB_DATA           0x438
#define MB_MATIDX            0x04
#define MB_NAME              0x864
#define LEVEL_NODE           0x434

/* RenderContext/D3DMATERIAL8+vtable material row (0x50 bytes) */
#define MAT_DIF              0x04
#define MAT_AMB              0x14
#define MAT_SPEC             0x24
#define MAT_EMI              0x34
#define MAT_POWER            0x44
#define MAT_ROW              0x50

/* Summon ctor RVAs (image base 0x400000; LFL lf_00_core.c / lf_01_bumpers.c) */
#define RVA_OPERATOR_NEW     0x000BA57B  /* __cdecl(size) */
#define RVA_MESHWORLD_CTOR   0x00061510  /* __thiscall(mem, gfx, path) */
#define RVA_RENDER_CTOR      0x00065080  /* __thiscall(mem, meshWorld) */
#define RVA_TIPPVIS_ATTACH   0x00065200  /* __thiscall(renderObj, meshWorld) */
#define RVA_ATHENA_APPEND    0x00053810  /* __thiscall(list, item) */
#define RVA_ARENASTANDS_CTOR 0x0003E450  /* __thiscall(mem,board,x,y,z,mesh) */
#define RVA_TIMER_INIT       0x00057AD0  /* __thiscall(timer) */
#define RVA_TIMER_CLEANUP    0x00057A40  /* __thiscall(timer) */
#define RVA_GFX_SCALEZ       0x00057CC0  /* __thiscall(timer, val) */
#define RVA_GFX_SETPOSITION  0x00057B50  /* __thiscall(timer, x, y, z) */

typedef void *(__cdecl *operator_new_t)(unsigned int size);
typedef void *(__thiscall *Level_MeshWorldCtor_t)(void *mem, void *gfx, const char *path);
typedef void *(__thiscall *Level_RenderCtor_t)(void *mem, void *meshWorld);
typedef void (__thiscall *TipperVisual_Attach_t)(void *renderObj, void *meshWorld);
typedef void (__thiscall *AthenaList_Append_t)(void *list, int item);
typedef void *(__thiscall *ArenaStands_Ctor_t)(void *mem, int board,
                                               float x, float y, float z,
                                               int meshPtr);
typedef void (__thiscall *Timer_Init_t)(void *timer);
typedef void (__thiscall *Timer_Cleanup_t)(void *timer);
typedef void (__thiscall *Gfx_ScaleZ_t)(void *timer, float val);
typedef void (__thiscall *Gfx_SetPosition_t)(void *timer,
                                             float x, float y, float z);

static operator_new_t pfnNew = NULL;
static Level_MeshWorldCtor_t pfnMeshCtor = NULL;
static Level_RenderCtor_t pfnRenderCtor = NULL;
static TipperVisual_Attach_t pfnVisAttach = NULL;
static AthenaList_Append_t pfnListAppend = NULL;
static ArenaStands_Ctor_t pfnStandsCtor = NULL;
static Timer_Init_t pfnTimerInit = NULL;
static Timer_Cleanup_t pfnTimerCleanup = NULL;
static Gfx_ScaleZ_t pfnGfxScaleZ = NULL;
static Gfx_SetPosition_t pfnGfxSetPosition = NULL;

/* board+0x2578: object list — native static scenery (DFLOOR/TRODE) registers
 * here and the scene renders/updates members via vtable (LFL mirrors). */
#define BOARD_OBJ_LIST       0x2578
/* Scene-drawn lists (SECRET/XRow precedent): board+0xCD4, and the scene
 * object (level+0x480)+0x1C. XRow mid-race spawns prove worker-time
 * registration here draws. */
#define BOARD_SCENE_LIST     0xCD4
#define SCENE_DRAW_LIST      0x1C
/* stands render slot: o[0x43A] = obj+0x10E8 */
#define STANDS_RENDER_OFF    0x10E8
#define STANDS_SIZE          0x1104

#define MAXREFS              16

/* ================================================================ */
/* BASS PROXY (v3 lazy loader, hub_banner v05 pattern)               */
/* ================================================================ */

static HMODULE g_hRealBass = NULL;

static BOOL (__stdcall *real_BASS_Init)(int, int, DWORD, HWND, const void*);
static void (__stdcall *real_BASS_Free)(void);
static HSTREAM (__stdcall *real_BASS_StreamCreateFile)(BOOL, const void*, QWORD, QWORD, DWORD);
static BOOL (__stdcall *real_BASS_StreamFree)(HSTREAM);
static HMUSIC (__stdcall *real_BASS_MusicLoad)(BOOL, const void*, DWORD, DWORD, DWORD, DWORD);
static BOOL (__stdcall *real_BASS_MusicFree)(HMUSIC);
static BOOL (__stdcall *real_BASS_ChannelSetAttributes)(DWORD, int, float, int);
static HMUSIC (__stdcall *real_BASS_MusicPlayEx)(DWORD, DWORD, DWORD, BOOL);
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
/* CONFIG: keypress.txt (full powered material)                      */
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
/* keypress.MESHWORLD: S5 vertex count (for S5 translate)            */
/* Bounds-checked cursor parser over a heap buffer.                  */
/* ================================================================ */

static BYTE *g_fileBuf = NULL;
static DWORD g_fileLen = 0;
static DWORD g_kpVCount = 0;

static int need(DWORD off, DWORD n) {
    return (off <= g_fileLen && n <= g_fileLen - off);
}

static DWORD rd_u32(DWORD off, DWORD *out, int *ok) {
    if (!need(off, 4)) { *ok = 0; return 0; }
    memcpy(out, g_fileBuf + off, 4);
    return off + 4;
}

/* Parse our keypress file through S1..S5; store S5 vert count. 0=bad. */
static int parse_kp_vcount(void) {
    DWORD off = 0, i, rpc, sc, lc, pc, lt;
    DWORD vcount = 0;
    int ok = 1;
    DWORD tmp = 0;
    if (!need(0, 4)) return 0;
    /* S1 */
    off = rd_u32(0, &rpc, &ok); if (!ok || rpc > 5000) return 0;
    for (i = 0; i < rpc && ok; i++) {
        DWORD ln = 0;
        BYTE hmb;
        off = rd_u32(off, &ln, &ok); if (!ok) return 0;
        if (ln == 0 || ln > 256 || !need(off, ln)) return 0;
        off += ln;
        if (!need(off, 24 + 4)) return 0;
        off += 24;
        hmb = g_fileBuf[off]; off += 4;
        if (hmb != 0) {
            DWORD ht2 = 0, tl2 = 0;
            if (!need(off, 64 + 4 + 4 + 4)) return 0;
            off += 64 + 4 + 4;
            memcpy(&ht2, g_fileBuf + off, 4); off += 4;
            if (ht2 == 1) {
                if (!need(off, 4)) return 0;
                memcpy(&tl2, g_fileBuf + off, 4); off += 4;
                if (tl2 == 0 || tl2 > 256 || !need(off, tl2)) return 0;
                off += tl2;
            }
        }
    }
    /* S2 splines */
    off = rd_u32(off, &sc, &ok); if (!ok || sc > 10000) return 0;
    for (i = 0; i < sc; i++) {
        DWORD dl = 0;
        off = rd_u32(off, &dl, &ok); if (!ok) return 0;
        if (!need(off, dl + 4)) return 0;
        off += dl;
        off = rd_u32(off, &pc, &ok); if (!ok || pc > 100000) return 0;
        if (!need(off, pc * 12)) return 0;
        off += pc * 12;
    }
    /* S3 lights */
    off = rd_u32(off, &lc, &ok); if (!ok || lc > 10000) return 0;
    for (i = 0; i < lc; i++) {
        off = rd_u32(off, &lt, &ok); if (!ok) return 0;
        if (lt == 0) {
            if (!need(off, 36)) return 0;
            off += 36;
        }
    }
    /* S4 */
    if (!need(off, 24)) return 0;
    off += 24;
    /* S5 */
    off = rd_u32(off, &vcount, &ok); if (!ok) return 0;
    if (vcount == 0 || vcount > 2000000) return 0;
    if (!need(off, vcount * 32)) return 0;
    (void)tmp;
    g_kpVCount = vcount;
    return 1;
}

static int load_kp_file(const char *path) {
    HANDLE h;
    DWORD rd = 0, sz = 0;
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(h, NULL);
    if (sz == 0 || sz == 0xFFFFFFFF || sz > 8 * 1024 * 1024) {
        CloseHandle(h);
        return 0;
    }
    g_fileBuf = (BYTE*)HeapAlloc(GetProcessHeap(), 0, sz);
    if (!g_fileBuf) { CloseHandle(h); return 0; }
    if (!ReadFile(h, g_fileBuf, sz, &rd, NULL) || rd != sz) {
        CloseHandle(h);
        HeapFree(GetProcessHeap(), 0, g_fileBuf);
        g_fileBuf = NULL;
        return 0;
    }
    CloseHandle(h);
    g_fileLen = sz;
    return 1;
}

/* ================================================================ */
/* REF SLOTS (summon model)                                          */
/* ================================================================ */

static void write_powered(DWORD mat);
static int mw_row_for(DWORD level, DWORD *outMb, DWORD *outMat, DWORD *outRow);

typedef struct {
    int used;                 /* S1 KEYPRESS ref parsed */
    char refName[32];         /* e.g. KEYPRESS(E) */
    char keyChar;             /* char between parens (upper for letters) */
    int vk;                   /* virtual-key code */
    float wx, wy, wz;         /* world position (live X/Y/Z mapped) */
    float px, py, pz;         /* raw S1 triple (+0x04/+0x08/+0x0C) for pose */
    float sy2;                /* raw S1 +0x14 (ScaleZ 360-y2 arg) */
    DWORD meshLevel;          /* MeshWorldCtor product (source template) */
    DWORD standsObj;          /* (stands-path experiment, retired) */
    int translated;           /* S5 baked exactly once */
    int posed;                /* (stands-path experiment, retired) */
    int renderReg;            /* out2 render registered (once!) */
    int tries;                /* resolve attempts (log first 3) */
    DWORD mb;                 /* tracked MeshBuffer in render MW */
    DWORD targetMW;           /* leaf MW our MB was appended to (rebuild check) */
    DWORD matPtr;             /* primary material row (render MW, else mesh) */
    DWORD matPtr2;            /* secondary row (mesh MW when both valid) */
    int matRow;               /* material index (MB+0x04) */
    int resolved;             /* summoned + native saved */
    int skipped;              /* terminal MISS, do not retry */
    int heldPrev;             /* last tick held state (edge detect) */
    BYTE native[MAT_ROW];     /* saved native 0x50 row */
    BYTE native2[MAT_ROW];    /* saved native for secondary row */
} RefSlot;

static RefSlot g_refs[MAXREFS];
static int g_nrefs = 0;
static DWORD g_lastBoard = 0;
static int g_boardLogged = 0;   /* NO-REFS terminal line emitted */
static int g_s1Done = 0;        /* per-board S1 scan done */
static int g_summonDone = 0;    /* per-board summon pass done */
static int g_pathAlt = 0;       /* alternate ctor path already tried */
static int g_kpReady = 0;       /* keypress file found + vcount parsed */
static int g_kpHasGameDir = 0;  /* game-dir/keypress.MESHWORLD exists */
static int g_kpHasLevels = 0;   /* Levels/keypress.MESHWORLD exists */
static char g_ctorPath[MAX_PATH] = { 0 };  /* relative path passed to ctor */

/* One-time tree census: source (0x8AC) vs render (0x8B0) MW stats.
 * Tells whether the render tree is flat (MBs copied into render MW) or
 * a live mirror (children walked at render). */
static int g_censusDone = 0;

static void tree_census(DWORD board) {
    DWORD src, rlv, mw, mc, ma, mbc;
    if (g_censusDone) return;
    src = 0;
    if (!IsBadReadPtr((void*)(board + BOARD_LEVEL_PTR), 4))
        src = *(DWORD*)(board + BOARD_LEVEL_PTR);
    rlv = 0;
    if (!IsBadReadPtr((void*)(board + BOARD_RENDEROBJ), 4))
        rlv = *(DWORD*)(board + BOARD_RENDEROBJ);
    if (src < 0x10000) return;  /* menu board: retry when race board exists */
    g_censusDone = 1;
    diag_logf("CENSUS board=%08X src=%08X ren=%08X", board, src, rlv);
    if (src >= 0x10000 && !IsBadReadPtr((void*)(src + LEVEL_MW_PTR), 4)) {
        mw = *(DWORD*)(src + LEVEL_MW_PTR);
        if (mw >= 0x10000 && !IsBadReadPtr((void*)(mw + MW_MB_DATA), 4)) {
            mc = *(DWORD*)(mw + MW_MAT_COUNT);
            ma = *(DWORD*)(mw + MW_MAT_ARRAY);
            mbc = *(DWORD*)(mw + MW_MB_COUNT);
            diag_logf("CENSUS src mw=%08X matc=%u matarr=%08X mbc=%u",
                      mw, (unsigned)mc, ma, (unsigned)mbc);
        }
        /* Scene object +0x08 = render MeshWorld? Log its MW stats. */
        if (!IsBadReadPtr((void*)(src + LEVEL_SCENEOBJ), 4)) {
            DWORD scene = *(DWORD*)(src + LEVEL_SCENEOBJ);
            DWORD rmw = 0;
            if (scene >= 0x10000 &&
                !IsBadReadPtr((void*)(scene + 8 + 4), 4)) {
                rmw = *(DWORD*)(scene + 8);
                if (rmw >= 0x10000 &&
                    !IsBadReadPtr((void*)(rmw + MW_MB_DATA), 4)) {
                    diag_logf("CENSUS scenemw=%08X matc=%u matarr=%08X mbc=%u",
                              rmw,
                              (unsigned)*(DWORD*)(rmw + MW_MAT_COUNT),
                              *(DWORD*)(rmw + MW_MAT_ARRAY),
                              (unsigned)*(DWORD*)(rmw + MW_MB_COUNT));
                } else {
                    diag_logf("CENSUS scenemw BAD rmw=%08X", rmw);
                }
            }
        }
        if (!IsBadReadPtr((void*)(src + LEVEL_CHILDREN + 4), 4))
            diag_logf("CENSUS src children=%u",
                      (unsigned)*(DWORD*)(src + LEVEL_CHILDREN + 4));
        /* First-level source children: leaf MW stats (array sharing?). */
        {
            DWORD cc = *(DWORD*)(src + LEVEL_CHILDREN + 4);
            DWORD cd = *(DWORD*)(src + LEVEL_CHILDREN + 0x40C);
            DWORD i, n = 0;
            if (cc > 0 && cc <= 1000 && cd >= 0x10000 &&
                !IsBadReadPtr((void*)cd, 4)) {
                for (i = 0; i < cc && n < 10; i++) {
                    DWORD ch = 0, cmw = 0;
                    if (IsBadReadPtr((void*)((DWORD*)cd + i), 4)) break;
                    ch = ((DWORD*)cd)[i];
                    if (ch < 0x10000) continue;
                    if (IsBadReadPtr((void*)(ch + LEVEL_MW_PTR), 4))
                        continue;
                    cmw = *(DWORD*)(ch + LEVEL_MW_PTR);
                    if (cmw < 0x10000 ||
                        IsBadReadPtr((void*)(cmw + MW_MB_DATA), 4))
                        continue;
                    diag_logf("CENSUS srcleaf[%u] mw=%08X matc=%u matarr=%08X mbc=%u",
                              (unsigned)i, cmw,
                              (unsigned)*(DWORD*)(cmw + MW_MAT_COUNT),
                              *(DWORD*)(cmw + MW_MAT_ARRAY),
                              (unsigned)*(DWORD*)(cmw + MW_MB_COUNT));
                    n++;
                }
            }
        }
    }
    if (rlv >= 0x10000 && !IsBadReadPtr((void*)(rlv + LEVEL_MW_PTR), 4)) {
        mw = *(DWORD*)(rlv + LEVEL_MW_PTR);
        if (mw >= 0x10000 && !IsBadReadPtr((void*)(mw + MW_MB_DATA), 4)) {
            mc = *(DWORD*)(mw + MW_MAT_COUNT);
            ma = *(DWORD*)(mw + MW_MAT_ARRAY);
            mbc = *(DWORD*)(mw + MW_MB_COUNT);
            diag_logf("CENSUS ren mw=%08X matc=%u matarr=%08X mbc=%u",
                      mw, (unsigned)mc, ma, (unsigned)mbc);
        }
        if (!IsBadReadPtr((void*)(rlv + LEVEL_CHILDREN + 4), 4))
            diag_logf("CENSUS ren children=%u",
                      (unsigned)*(DWORD*)(rlv + LEVEL_CHILDREN + 4));
        /* First-level render children: leaf MW stats (clone or shared?). */
        {
            DWORD cc = *(DWORD*)(rlv + LEVEL_CHILDREN + 4);
            DWORD cd = *(DWORD*)(rlv + LEVEL_CHILDREN + 0x40C);
            DWORD i, n = 0;
            if (cc > 0 && cc <= 1000 && cd >= 0x10000 &&
                !IsBadReadPtr((void*)cd, 4)) {
                for (i = 0; i < cc && n < 10; i++) {
                    DWORD ch = 0, cmw = 0;
                    if (IsBadReadPtr((void*)((DWORD*)cd + i), 4)) break;
                    ch = ((DWORD*)cd)[i];
                    if (ch < 0x10000) continue;
                    if (IsBadReadPtr((void*)(ch + LEVEL_MW_PTR), 4))
                        continue;
                    cmw = *(DWORD*)(ch + LEVEL_MW_PTR);
                    if (cmw < 0x10000 ||
                        IsBadReadPtr((void*)(cmw + MW_MB_DATA), 4))
                        continue;
                    diag_logf("CENSUS renleaf[%u] mw=%08X matc=%u matarr=%08X mbc=%u",
                              (unsigned)i, cmw,
                              (unsigned)*(DWORD*)(cmw + MW_MAT_COUNT),
                              *(DWORD*)(cmw + MW_MAT_ARRAY),
                              (unsigned)*(DWORD*)(cmw + MW_MB_COUNT));
                    n++;
                }
            }
        }
    }
}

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
            float lx, lz, ly;
            if (kc >= 'a' && kc <= 'z') kc -= 32;
            if (kc >= 'A' && kc <= 'Z') vk = 0x41 + (kc - 'A');
            else if (kc >= '0' && kc <= '9') vk = 0x30 + (kc - '0');
            else {
                diag_logf("SKIP board=%08X ref=\"%.24s\" reason=unsupported-char",
                          board, entryName);
                continue;
            }
            if (IsBadReadPtr((void*)(entry + REF_Z + 8), 4)) continue;
            lx = *(float*)(entry + REF_X);
            lz = *(float*)(entry + REF_Y);  /* live +0x08 = Z */
            ly = *(float*)(entry + REF_Z);  /* live +0x0C = Y */
            memset(r, 0, sizeof(*r));
            r->used = 1;
            strncpy(r->refName, entryName, sizeof(r->refName) - 1);
            r->keyChar = kc;
            r->vk = vk;
            r->wx = lx; r->wy = ly; r->wz = lz;
            r->px = lx; r->py = lz; r->pz = ly;  /* raw (A,B,C) = (X,Z,Y) */
            r->sy2 = *(float*)(entry + 0x14);
            g_nrefs++;
        }
    }
    return g_nrefs;
}

/* Resolve summon function pointers once (module base + RVA). */
static void resolve_summon_fns(void) {
    static int done = 0;
    DWORD base;
    if (done) return;
    done = 1;
    base = (DWORD)GetModuleHandleA(NULL);
    if (base < 0x10000) return;
    pfnNew         = (operator_new_t)(base + RVA_OPERATOR_NEW);
    pfnMeshCtor    = (Level_MeshWorldCtor_t)(base + RVA_MESHWORLD_CTOR);
    pfnRenderCtor  = (Level_RenderCtor_t)(base + RVA_RENDER_CTOR);
    pfnVisAttach   = (TipperVisual_Attach_t)(base + RVA_TIPPVIS_ATTACH);
    pfnListAppend  = (AthenaList_Append_t)(base + RVA_ATHENA_APPEND);
    pfnStandsCtor  = (ArenaStands_Ctor_t)(base + RVA_ARENASTANDS_CTOR);
    pfnTimerInit   = (Timer_Init_t)(base + RVA_TIMER_INIT);
    pfnTimerCleanup = (Timer_Cleanup_t)(base + RVA_TIMER_CLEANUP);
    pfnGfxScaleZ   = (Gfx_ScaleZ_t)(base + RVA_GFX_SCALEZ);
    pfnGfxSetPosition = (Gfx_SetPosition_t)(base + RVA_GFX_SETPOSITION);
}

/* Locate keypress.MESHWORLD: existence via absolute game-dir path, but the
 * ctor gets a RELATIVE extensionless path ("keypress" then
 * "Levels\\keypress") — the native loader resolves those silently, while
 * absolute/with-extension forms pop a modal file dialog. Parse vcount. */
static void resolve_kp_file(void) {
    char p1[MAX_PATH], p2[MAX_PATH];
    DWORD attr;
    if (g_kpReady) return;
    snprintf(p1, sizeof(p1), "%s\\keypress.MESHWORLD", g_modDir);
    snprintf(p2, sizeof(p2), "%s\\Levels\\keypress.MESHWORLD", g_modDir);
    attr = GetFileAttributesA(p1);
    if (attr != 0xFFFFFFFFu && !(attr & 0x10)) g_kpHasGameDir = 1;
    attr = GetFileAttributesA(p2);
    if (attr != 0xFFFFFFFFu && !(attr & 0x10)) g_kpHasLevels = 1;
    if (!g_kpHasGameDir && !g_kpHasLevels) return;  /* missing: MISS + skip */
    /* Parse S5 vcount from whichever copy exists (absolute path, silent). */
    if (!load_kp_file(g_kpHasGameDir ? p1 : p2)) return;
    if (!parse_kp_vcount() || g_kpVCount == 0) {
        HeapFree(GetProcessHeap(), 0, g_fileBuf);
        g_fileBuf = NULL; g_fileLen = 0;
        return;
    }
    HeapFree(GetProcessHeap(), 0, g_fileBuf);
    g_fileBuf = NULL; g_fileLen = 0;
    g_kpReady = 1;
}

/* Translate a loaded level's S5 verts by (tx,ty,tz). Returns verts moved. */
static DWORD g_s5arr = 0;  /* our file's S5 vert array (ROUTE C source) */
static DWORD translate_s5(DWORD level, float tx, float ty, float tz) {
    DWORD link, scene, varr, k;
    if (!g_kpVCount) return 0;
    if (IsBadReadPtr((void*)(level + LEVEL_S5LINK + 4), 4)) return 0;
    link = *(DWORD*)(level + LEVEL_S5LINK);
    if (link < 0x10000 || IsBadReadPtr((void*)(link + LEVEL_SCENEOBJ), 4)) return 0;
    scene = *(DWORD*)(link + LEVEL_SCENEOBJ);
    if (scene < 0x10000 || IsBadReadPtr((void*)(scene + SCENEOBJ_VERTARR + 4), 4)) return 0;
    varr = *(DWORD*)(scene + SCENEOBJ_VERTARR);
    if (varr < 0x10000) return 0;
    if (IsBadReadPtr((void*)varr, g_kpVCount * 32)) return 0;
    if (IsBadWritePtr((void*)varr, g_kpVCount * 32)) return 0;
    g_s5arr = varr;
    for (k = 0; k < g_kpVCount; k++) {
        float *v = (float*)(varr + k * 32);
        v[0] += tx; v[1] += ty; v[2] += tz;
    }
    return g_kpVCount;
}

/* Live leaf MW picker: first source-tree leaf MW with a usable row array.
 * Reset per board (g_targetMW). */
static DWORD g_targetMW = 0;

static void find_target_mw(DWORD level, int depth) {
    DWORD mw, mc, ma;
    if (g_targetMW || depth > 8) return;
    if (!level || level < 0x10000) return;
    if (IsBadReadPtr((void*)(level + LEVEL_MW_PTR), 4)) return;
    mw = *(DWORD*)(level + LEVEL_MW_PTR);
    if (mw >= 0x10000 && !IsBadReadPtr((void*)(mw + MW_MB_DATA), 4)) {
        mc = *(DWORD*)(mw + MW_MAT_COUNT);
        ma = *(DWORD*)(mw + MW_MAT_ARRAY);
        if (mc > 0 && mc < 100000 && ma >= 0x10000 &&
            !IsBadReadPtr((void*)(ma), 16)) {
            DWORD sub = 0xFFFFFFFFu;
            if (!IsBadReadPtr((void*)(level + LEVEL_SUBFLAG), 4))
                sub = *(DWORD*)(level + LEVEL_SUBFLAG);
            /* The renderer draws a leaf MW's MB list only when the owning
             * Level's +0x430 subflag reads 0 (else branch-children path). */
            diag_logf("TARGETCAND lvl=0x%08X mw=0x%08X matc=%u sub430=%u depth=%d",
                      level, mw, (unsigned)mc, (unsigned)sub, depth);
            if (sub == 0)
                g_targetMW = mw;
        }
    }
    if (g_targetMW) return;
    if (IsBadReadPtr((void*)(level + LEVEL_CHILDREN + 0x40C), 4)) return;
    {
        DWORD ccnt = *(DWORD*)(level + LEVEL_CHILDREN + 4);
        DWORD cdata = *(DWORD*)(level + LEVEL_CHILDREN + 0x40C);
        DWORD i;
        if (ccnt == 0 || ccnt > 1000 || cdata < 0x10000) return;
        if (IsBadReadPtr((void*)cdata, 4)) return;
        for (i = 0; i < ccnt && !g_targetMW; i++) {
            DWORD child = 0;
            if (IsBadReadPtr((void*)((DWORD*)cdata + i), 4)) break;
            child = ((DWORD*)cdata)[i];
            find_target_mw(child, depth + 1);
        }
    }
}

/* Summon one ref: load file, translate to ref xyz, register the mesh
 * Level on the render-object list, track MB + material row.
 * Returns 1 resolved, 0 transient (retry), -1 terminal MISS. */
static int summon_ref(DWORD board, RefSlot *r) {
    DWORD app, gfx, meshMem, mesh;
    DWORD mb = 0;
    char *mbname = "?";
    r->tries++;
    if (!pfnNew || !pfnMeshCtor || !pfnStandsCtor || !pfnListAppend)
        return -1;
    if (IsBadReadPtr((void*)(board + BOARD_APP_PTR + 4), 4)) return 0;
    app = *(DWORD*)(board + BOARD_APP_PTR);
    if (app < 0x10000 || IsBadReadPtr((void*)(app + APP_GFX_PTR + 4), 4)) return 0;
    gfx = *(DWORD*)(app + APP_GFX_PTR);
    if (gfx < 0x10000) return 0;

    /* 1. Load the keypress meshworld file (BRIDGE-precedent summon).
     * Relative extensionless ctor path (native loader resolves silently).
     * Once per ref: never reload on resolve retries. */
    if (!r->meshLevel) {
        meshMem = (DWORD)pfnNew(0x10D0);
        if (!meshMem) return 0;
        mesh = (DWORD)pfnMeshCtor((void*)meshMem, (void*)gfx, g_ctorPath);
        if (!mesh || mesh < 0x10000 ||
            IsBadReadPtr((void*)(mesh + LEVEL_MW_PTR), 4)) {
            diag_logf("LOADFAIL board=%08X ref=%s path=\"%s\" mesh=0x%08X",
                      board, r->refName, g_ctorPath, mesh);
            return -2;  /* path-level failure: caller tries alternate once */
        }
        {
            DWORD mw0 = *(DWORD*)(mesh + LEVEL_MW_PTR);
            DWORD c0 = 0;
            if (mw0 < 0x10000 || IsBadReadPtr((void*)(mw0 + MW_MB_COUNT), 4) ||
                (c0 = *(DWORD*)(mw0 + MW_MB_COUNT)) == 0) {
                diag_logf("LOADFAIL board=%08X ref=%s path=\"%s\" reason=empty-mw",
                          board, r->refName, g_ctorPath);
                return -2;
            }
        }
        r->meshLevel = mesh;
        diag_logf("SUMMON board=%08X ref=%s key=%c mesh=0x%08X pos=(%.1f,%.1f,%.1f)",
                  board, r->refName, r->keyChar, mesh, r->wx, r->wy, r->wz);
    }
    mesh = r->meshLevel;

    /* Force leaf: our file root has sub_level_count=0, so the render
     * recursion must take the draw-MBs path, not the branch-children path.
     * operator_new does not zero memory — a garbage nonzero flag makes
     * the renderer look for children that do not exist and draw nothing. */
    if (!IsBadWritePtr((void*)(mesh + LEVEL_SUBFLAG), 4)) {
        *(DWORD*)(mesh + LEVEL_SUBFLAG) = 0;
        if (r->tries <= 1)
            diag_logf("LEAFFLAG board=%08X ref=%s mesh=0x%08X",
                      board, r->refName, mesh);
    }

    /* Bake ref xyz into S5 (sphere authored at origin). The MB D3D
     * buffers were built from file verts; whether the renderer follows
     * S5 or D3D decides origin-vs-ref — the screenshot decides. Once. */
    if (!r->translated) {
        DWORD moved = translate_s5(mesh, r->wx, r->wy, r->wz);
        diag_logf("TRANSLATE board=%08X ref=%s verts=%u%s", board, r->refName,
                  (unsigned)moved, moved ? "" : " FAIL-s5-chain");
        r->translated = 1;
    }

/* EXPERIMENT M2e: MB into a RENDER-tree leaf MW (drawn-tree theory).
 * RE 0x45E0E0: the per-frame renderer walks MW+0x2C AthenaLists LIVE, so
 * a late MB append draws IFF the MB lands in a leaf MW of the tree the
 * renderer actually walks. M2d (source tree, board+0x8AC) summons
 * cleanly (FOUND + MBFLAGS skip=0) but never draws => the drawn tree is
 * the RENDER tree (board+0x8B0). Same append/grow/init as M2d, rooted
 * at the render tree instead. S5 translate kept (harmless either way). */
    if (!r->renderReg) {
        DWORD mainLevel = 0, oldArr = 0, oldCnt = 0, newArr = 0;
        DWORD myMb = 0, myIdx = 0;
        if (!g_targetMW) {
            /* Source tree root (board+0x8AC): M2e proved the RENDER tree
             * (board+0x8B0) never grows usable row arrays
             * (MISS no-target-mw after 600 tries), while the source tree
             * has a row-bearing deep leaf. VERIFY below checks whether a
             * source-tree append survives (rebuild?) and draws. */
            if (IsBadReadPtr((void*)(board + BOARD_LEVEL_PTR), 4)) return 0;
            mainLevel = *(DWORD*)(board + BOARD_LEVEL_PTR);
            if (mainLevel < 0x10000) return 0;
            find_target_mw(mainLevel, 0);  /* source tree, same DFS order */
            if (!g_targetMW) {
                /* transient: tree not ready; log sparsely, cap at ~10s */
                if (r->tries <= 3 || r->tries % 120 == 0)
                    diag_logf("MWTGTWAIT board=%08X ref=%s try=%d ren=0x%08X",
                              board, r->refName, r->tries, mainLevel);
                if (r->tries > 600) {
                    diag_logf("MISS board=%08X ref=%s reason=no-target-mw",
                              board, r->refName);
                    return -1;
                }
                return 0;
            }
            diag_logf("TARGETMW board=%08X mw=0x%08X (source tree)",
                      board, g_targetMW);
        }
        if (!mw_row_for(mesh, &myMb, &myIdx, &myIdx)) {
            /* transient: our file MW not populated yet (ctor raced the
             * tick); log live counts sparsely, cap at ~10s. */
            if (r->tries <= 4 || r->tries % 120 == 0) {
                DWORD mw0 = 0, mc = 0, mbc = 0;
                if (mesh >= 0x10000 &&
                    !IsBadReadPtr((void*)(mesh + LEVEL_MW_PTR), 4)) {
                    mw0 = *(DWORD*)(mesh + LEVEL_MW_PTR);
                    if (mw0 >= 0x10000 &&
                        !IsBadReadPtr((void*)(mw0 + MW_MB_DATA), 4)) {
                        mc = *(DWORD*)(mw0 + MW_MAT_COUNT);
                        mbc = *(DWORD*)(mw0 + MW_MB_COUNT);
                    }
                }
                diag_logf("MWWAIT board=%08X ref=%s try=%d mw=0x%08X matc=%u mbc=%u",
                          board, r->refName, r->tries, mw0,
                          (unsigned)mc, (unsigned)mbc);
            }
            if (r->tries > 600) {
                diag_logf("MISS board=%08X ref=%s reason=file-mw-empty",
                          board, r->refName);
                return -1;
            }
            return 0;
        }
        /* myMb = first MB of our file (its mesh MW is never rendered). */
        oldCnt = *(DWORD*)(g_targetMW + MW_MAT_COUNT);
        oldArr = *(DWORD*)(g_targetMW + MW_MAT_ARRAY);
        if (oldCnt == 0 || oldCnt > 100000 || oldArr < 0x10000) {
            /* transient: target rows not populated yet; log + cap */
            if (r->tries <= 4 || r->tries % 120 == 0)
                diag_logf("MWTGTROWS board=%08X ref=%s try=%d mw=0x%08X matc=%u arr=0x%08X",
                          board, r->refName, r->tries, g_targetMW,
                          (unsigned)oldCnt, oldArr);
            if (r->tries > 600) {
                diag_logf("MISS board=%08X ref=%s reason=target-mw-norows",
                          board, r->refName);
                return -1;
            }
            g_targetMW = 0;  /* re-pick next tick (tree may still grow) */
            return 0;
        }
/* M3-minimal: shared native row 0, NO array growth, NO strip/admin
 * writes. Pure AthenaList_Append stability test: does a foreign MB
 * survive in a live leaf MW list, and does the game stay up?
 * (Row growth + COUNTFIX correlated with a row-array/list rebuild
 * and a render-walk crash; this variant isolates the append.) */
        if (IsBadReadPtr((void*)(g_targetMW + MW_MB_LIST + 0x40C), 4))
            return 0;
        {
            /* APPENDDIAG: which flavor is the MW+0x2C list? F1 dispatches
             * on list+0x414 (MW+0x440): 0 = plain single append, nonzero
             * = 0x4532E0 strided path. Log before/after to prove what the
             * append actually stored. */
            DWORD l414 = 0, l410 = 0, c0 = 0, d0 = 0, d0a = 0;
            if (!IsBadReadPtr((void*)(g_targetMW + MW_MAT_ARRAY + 8), 4)) {
                l414 = *(DWORD*)(g_targetMW + MW_MB_LIST + 0x414);
                l410 = *(DWORD*)(g_targetMW + MW_MB_LIST + 0x410);
            }
            c0 = *(DWORD*)(g_targetMW + MW_MB_COUNT);
            if (!IsBadReadPtr((void*)(g_targetMW + MW_MB_LIST + 0x40C), 4)) {
                DWORD dd = *(DWORD*)(g_targetMW + MW_MB_LIST + 0x40C);
                if (dd >= 0x10000 && !IsBadReadPtr((void*)dd, 4))
                    d0 = *(DWORD*)dd;
            }
            pfnListAppend((void*)(g_targetMW + MW_MB_LIST), (int)myMb);
                DWORD dd = 0;
                d0a = 0xEEEEEEEEu;
                if (!IsBadReadPtr((void*)(g_targetMW + MW_MB_LIST + 0x40C), 4)) {
                    dd = *(DWORD*)(g_targetMW + MW_MB_LIST + 0x40C);
                    if (dd >= 0x10000 && !IsBadReadPtr((void*)dd, 8)) {
                        d0a = *(DWORD*)dd;
                        if (!IsBadReadPtr((void*)(dd + 4), 4)
                            && cc >= 2)
                            d0a = *(DWORD*)(dd + 4);  /* data[1] */
                    }
                }
                diag_logf("APPENDDIAG board=%08X mw=0x%08X l410=0x%08X l414=0x%08X cnt %u->%u d0=0x%08X d1=0x%08X mb=0x%08X",
                          board, g_targetMW, l410, l414, (unsigned)c0,
                          (unsigned)cc, d0, d0a, myMb);
            }
        }
        {
            DWORD row0 = *(DWORD*)(g_targetMW + MW_MAT_ARRAY);
            if (row0 < 0x10000 || IsBadReadPtr((void*)(row0 + MAT_ROW), MAT_ROW))
                return 0;
            if (!IsBadWritePtr((void*)(myMb + MB_MATIDX + 4), 4))
                *(DWORD*)(myMb + MB_MATIDX) = 0;  /* share native row 0 */
            /* (append already done once in APPENDDIAG above) */
            r->mb = myMb;
            r->targetMW = g_targetMW;
            r->matPtr = row0;
            r->matRow = 0;
            r->matPtr2 = 0;
            memcpy(r->native, (void*)row0, MAT_ROW);
        }
        diag_logf("REGISTER-M3 board=%08X ref=%s mb=0x%08X mw=0x%08X row=0 mat=%08X (shared)",
                  board, r->refName, myMb, g_targetMW, r->matPtr);
        {
            /* Draw-path flags the renderer tests per MB (RE 0x45E0E0):
             * +0x85F shadow, +0x860 alpha, +0x862 deferred, +0x863 skip. */
            BYTE f85f = 0, f860 = 0, f862 = 0, f863 = 0;
            if (!IsBadReadPtr((void*)(myMb + 0x864), 1)) {
                f85f = *(BYTE*)(myMb + 0x85F);
                f860 = *(BYTE*)(myMb + 0x860);
                f862 = *(BYTE*)(myMb + 0x862);
                f863 = *(BYTE*)(myMb + 0x863);
            }
            diag_logf("MBFLAGS board=%08X ref=%s mb=0x%08X sh=%u al=%u def=%u skip=%u",
                      board, r->refName, myMb, f85f, f860, f862, f863);
        }
        r->renderReg = 1;
        /* COUNTFIX-only (stable base = M3 shared-row append): our file
         * wrote tri-count (1) where the engine reads vert-count (3 per
         * tri); native strips carry 3/3 (+0x04/+0x24). Patch both so the
         * 168 strips draw our S5 verts (already ref-translated; bases
         * +0x2C untouched, all < 504 by file construction). No row
         * growth, no vert/admin writes (those destabilized the heap). */
        {
            DWORD sdata = 0;
            int scnt = 0, fixed = 0, i;
            if (!IsBadReadPtr((void*)(myMb + 0x42C), 4)) {
                scnt = *(int*)(myMb + 0x428);
                sdata = *(DWORD*)(myMb + 0x830);
                if (sdata >= 0x10000 && scnt > 0 && scnt <= 10000) {
                    for (i = 0; i < scnt; i++) {
                        DWORD st = 0;
                        int vc = 0;
                        if (IsBadReadPtr((void*)(sdata + i * 4 + 4), 4))
                            break;
                        st = *(DWORD*)(sdata + i * 4);
                        if (st < 0x10000
                            || IsBadReadPtr((void*)(st + 0x28), 4))
                            break;
                        vc = *(int*)(st + 0x4);
                        if (vc != 3) {
                            if (!IsBadWritePtr((void*)(st + 0x28), 4)) {
                                *(int*)(st + 0x4) = 3;
                                *(int*)(st + 0x24) = 3;
                                fixed++;
                            }
                        }
                    }
                }
            }
            diag_logf("COUNTFIX board=%08X ref=%s scnt=%d fixed=%d",
                      board, r->refName, scnt, fixed);
        }
    }

    /* Tracked at register time (row init above); nothing left to resolve. */
    if (r->tries <= 3) {
        diag_logf("RESOLVE board=%08X ref=%s try=%d mb=0x%08X mat=0x%08X",
                  board, r->refName, r->tries, r->mb, r->matPtr);
    }
    mb = r->mb;
    {
        char *nm = NULL;
        if (mb >= 0x10000 && !IsBadReadPtr((void*)(mb + MB_NAME), 4)) {
            nm = *(char**)(mb + MB_NAME);
            if (!nm || IsBadReadPtr(nm, 8)) nm = NULL;
        }
        if (nm) mbname = nm;
    }
    r->resolved = 1;
    diag_logf("FOUND board=%08X ref=%s key=%c mb=0x%08X geom=\"%.24s\" row=%d mat=%08X mat2=%08X",
              board, r->refName, r->keyChar, mb, mbname,
              r->matRow, r->matPtr, r->matPtr2);
    return 1;
}

/* Extract first-MB material row from a level's MW. Returns 1 ok. */
static int mw_row_for(DWORD level, DWORD *outMb, DWORD *outMat, DWORD *outRow) {
    DWORD mw, mcnt, marr, mbc, mbd, mb, idx;
    if (level < 0x10000) return 0;
    if (IsBadReadPtr((void*)(level + LEVEL_MW_PTR), 4)) return 0;
    mw = *(DWORD*)(level + LEVEL_MW_PTR);
    if (mw < 0x10000) return 0;
    if (IsBadReadPtr((void*)(mw + MW_MB_DATA), 4)) return 0;
    mcnt = *(DWORD*)(mw + MW_MAT_COUNT);
    marr = *(DWORD*)(mw + MW_MAT_ARRAY);
    mbc = *(DWORD*)(mw + MW_MB_COUNT);
    mbd = *(DWORD*)(mw + MW_MB_DATA);
    if (mcnt == 0 || mcnt > 100000 || marr < 0x10000) return 0;
    if (mbc == 0 || mbc > 100000 || mbd < 0x10000) return 0;
    if (IsBadReadPtr((void*)mbd, 4)) return 0;
    mb = *(DWORD*)mbd;  /* first MB: single-geom file */
    if (mb < 0x10000 || IsBadReadPtr((void*)(mb + MB_MATIDX + 4), 4)) return 0;
    idx = *(DWORD*)(mb + MB_MATIDX);
    if (idx >= mcnt) return 0;
    if (IsBadReadPtr((void*)(marr + idx * MAT_ROW), MAT_ROW)) return 0;
    *outMb = mb; *outMat = marr + idx * MAT_ROW; *outRow = idx;
    return 1;
}

static void write_powered(DWORD mat) {
    /* v02 rows carry the summon position in the AMB slots (doc offsets),
     * so the powered write skips AMB to keep the sphere placed. */
    if (IsBadWritePtr((void*)mat, MAT_ROW)) return;
    *(float*)(mat + MAT_DIF + 0) = g_powered.difR;
    *(float*)(mat + MAT_DIF + 4) = g_powered.difG;
    *(float*)(mat + MAT_DIF + 8) = g_powered.difB;
    *(float*)(mat + MAT_DIF + 12) = g_powered.difA;
    *(float*)(mat + MAT_SPEC + 0) = g_powered.specR;
    *(float*)(mat + MAT_SPEC + 4) = g_powered.specG;
    *(float*)(mat + MAT_SPEC + 8) = g_powered.specB;
    *(float*)(mat + MAT_EMI + 0) = g_powered.emiR;
    *(float*)(mat + MAT_EMI + 4) = g_powered.emiG;
    *(float*)(mat + MAT_EMI + 8) = g_powered.emiB;
    *(float*)(mat + MAT_POWER) = g_powered.power;
}

static void restore_native(RefSlot *r) {
    if (IsBadWritePtr((void*)r->matPtr, MAT_ROW)) return;
    memcpy((void*)r->matPtr, r->native, MAT_ROW);
    if (r->matPtr2 && r->matPtr2 != r->matPtr &&
        !IsBadWritePtr((void*)r->matPtr2, MAT_ROW))
        memcpy((void*)r->matPtr2, r->native2, MAT_ROW);
}

/* ================================================================ */
/* POLL HANDLER (16ms background worker, no code hooks)              */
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
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;    /* pause gate */

    if (board != g_lastBoard) {
        g_lastBoard = board;
        g_boardLogged = 0;
        g_s1Done = 0;
        g_summonDone = 0;
        g_pathAlt = 0;
        g_censusDone = 0;
        g_targetMW = 0;
        g_ctorPath[0] = 0;
        g_nrefs = 0;
        memset(g_refs, 0, sizeof(g_refs));
    }

    /* One-time tree census (needs board only). */
    tree_census(board);

    /* Hot re-read config ~1/sec (values only; mapping untouched). */
    read_power_config(0);

    /* Per-board S1 scan (once S1 list is non-empty). */
    if (!g_s1Done) {
        int sc = scan_keypress_refs(board);
        if (sc < 0) return;   /* S1 not ready: silent retry next tick */
        g_s1Done = 1;
        if (sc == 0) {
            if (!g_boardLogged) {
                g_boardLogged = 1;
                diag_logf("BOARD board=%08X no-KEYPRESS-refs", board);
            }
            g_summonDone = 1;
            return;
        }
        for (i = 0; i < g_nrefs; i++)
            diag_logf("REF board=%08X ref=%s key=%c pos=(%.1f,%.1f,%.1f)",
                      board, g_refs[i].refName, g_refs[i].keyChar,
                      g_refs[i].wx, g_refs[i].wy, g_refs[i].wz);
    }

    /* Per-board summon pass (retried each tick until terminal). */
    if (!g_summonDone) {
        int pending = 0;
        /* Late census: re-log tree MW stats every ~5s while summon is
         * still pending — early-tick census may race level load. */
        {
            static DWORD s_censusTick = 0;
            if ((++s_censusTick % 300) == 0) g_censusDone = 0;
        }
        tree_census(board);
        if (!g_kpReady) {
            resolve_kp_file();
            if (!g_kpReady) {
                if (!g_boardLogged) {
                    g_boardLogged = 1;
                    diag_logf("MISS board=%08X reason=no-keypress-file", board);
                }
                for (i = 0; i < g_nrefs; i++) g_refs[i].skipped = 1;
                g_summonDone = 1;
                return;
            }
            diag_logf("KPFILE board=%08X gamedir=%d levels=%d verts=%u",
                      board, g_kpHasGameDir, g_kpHasLevels,
                      (unsigned)g_kpVCount);
        }
        if (!g_ctorPath[0]) {
            /* Game dir first, then Levels/ (task resolution order). */
            if (g_kpHasGameDir) strcpy(g_ctorPath, "keypress");
            else if (g_kpHasLevels) strcpy(g_ctorPath, "Levels\\keypress");
            /* Debug override: HUBKP_MESH env (e.g. Levels\Level2-Bridge)
             * swaps the summoned file to bisect file-vs-pipeline faults. */
            {
                char envm[MAX_PATH];
                if (GetEnvironmentVariableA("HUBKP_MESH", envm, sizeof(envm)) > 0
                    && envm[0]) {
                    strncpy(g_ctorPath, envm, sizeof(g_ctorPath) - 1);
                    diag_logf("KPPATH-OVERRIDE board=%08X try=\"%s\"",
                              board, g_ctorPath);
                }
            }
            diag_logf("KPPATH board=%08X try=\"%s\"", board, g_ctorPath);
        }
        for (i = 0; i < g_nrefs; i++) {
            RefSlot *r = &g_refs[i];
            int rc;
            if (!r->used || r->resolved || r->skipped) continue;
            rc = summon_ref(board, r);
            if (rc == 0) {
                pending = 1;
            } else if (rc == -2) {
                /* Path-level failure: try the alternate candidate once. */
                if (!g_pathAlt && g_kpHasGameDir && g_kpHasLevels) {
                    g_pathAlt = 1;
                    strcpy(g_ctorPath, "Levels\\keypress");
                    diag_logf("KPPATH board=%08X alternate=\"%s\"",
                              board, g_ctorPath);
                    for (i = 0; i < g_nrefs; i++) g_refs[i].skipped = 0;
                    pending = 1;
                    break;
                } else {
                    diag_logf("MISS board=%08X reason=load-fail path=\"%s\"",
                              board, g_ctorPath);
                    for (i = 0; i < g_nrefs; i++) g_refs[i].skipped = 1;
                }
            } else if (rc < 0) {
                r->skipped = 1;
            }
        }
        if (!pending) g_summonDone = 1;
    }

    /* Per-tick hold/restore with row OR-claim + per-ref edge logs. */
    {
        /* Rebuild check: does the target MW still list our MB and still
         * point at our grown row array? Log every ~5s per resolved ref. */
        static DWORD s_verifyTick = 0;
        int doVerify = ((++s_verifyTick % 300) == 0);
        int i2;
        for (i2 = 0; doVerify && i2 < g_nrefs; i2++) {
            RefSlot *q = &g_refs[i2];
            if (!q->used || !q->resolved || !q->mb || !q->targetMW) continue;
            {
                DWORD tmw = q->targetMW, cnt = 0, arr = 0, data = 0, k;
                int inlist = 0;
                float dif0 = 0.0f, dif1 = 0.0f, dif2 = 0.0f;
                if (!IsBadReadPtr((void*)(tmw + MW_MB_DATA), 4)
                    && !IsBadReadPtr((void*)(q->matPtr + MAT_ROW), MAT_ROW)) {
                    cnt = *(DWORD*)(tmw + MW_MB_COUNT);
                    arr = *(DWORD*)(tmw + MW_MAT_ARRAY);
                    if (!IsBadReadPtr((void*)(tmw + MW_MB_LIST + 0x40C), 4)
                        && cnt < 100000) {
                        data = *(DWORD*)(tmw + MW_MB_LIST + 0x40C);
                        if (data >= 0x10000 &&
                            !IsBadReadPtr((void*)data, 4)) {
                            for (k = 0; k < cnt; k++) {
                                DWORD it = 0;
                                if (IsBadReadPtr((void*)(data + k * 4), 4))
                                    break;
                                it = *(DWORD*)(data + k * 4);
                                if (it == q->mb) { inlist = 1; break; }
                            }
                        }
                    }
                    dif0 = *(float*)(q->matPtr + MAT_DIF + 0);
                    dif1 = *(float*)(q->matPtr + MAT_DIF + 4);
                    dif2 = *(float*)(q->matPtr + MAT_DIF + 8);
                }
                diag_logf("VERIFY board=%08X ref=%s mb=0x%08X tmw=0x%08X cnt=%u arr=0x%08X inlist=%d mat=0x%08X dif=(%.2f,%.2f,%.2f)",
                          board, q->refName, q->mb, tmw, (unsigned)cnt, arr,
                          inlist, q->matPtr, dif0, dif1, dif2);
            }
        }
    }
    for (i = 0; i < g_nrefs; i++) {
        RefSlot *r = &g_refs[i];
        int held, want, k, active = 0;
        if (!r->used || !r->resolved) continue;
        held = (GetAsyncKeyState(r->vk) & 0x8000) != 0;
        if (held != r->heldPrev) {
            r->heldPrev = held;
            diag_logf("POWER %s board=%08X ref=%s key=%c",
                      held ? "ON" : "OFF", board, r->refName, r->keyChar);
        }
        /* Row desired = OR over refs sharing this exact material row. */
        want = held;
        if (!want) {
            for (k = 0; k < g_nrefs; k++) {
                if (k != i && g_refs[k].used && g_refs[k].resolved &&
                    g_refs[k].matPtr == r->matPtr && g_refs[k].heldPrev) {
                    want = 1;
                    break;
                }
            }
        }
        active = (memcmp((void*)r->matPtr, r->native, MAT_ROW) != 0);
        if (want && !active) {
            write_powered(r->matPtr);
            if (r->matPtr2 && r->matPtr2 != r->matPtr)
                write_powered(r->matPtr2);
        }
        else if (!want && active) {
            /* Only restore if no OTHER ref on this row still wants power
             * but had its row overwritten (shared-row race): re-check by
             * comparing against powered values is overkill — restore
             * native; the other ref's tick will re-power it. */
            restore_native(r);
        }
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
    diag_logf("=== HUB_KEYPRESS v02 LOADED (summon) new=%08X mesh=%08X render=%08X append=%08X attach=%08X stands=%08X ===",
              (unsigned)pfnNew, (unsigned)pfnMeshCtor, (unsigned)pfnRenderCtor,
              (unsigned)pfnListAppend, (unsigned)pfnVisAttach,
              (unsigned)pfnStandsCtor);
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
