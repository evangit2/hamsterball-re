/* hub_keypress v01 — RodentRacer hub testing: hold-key mesh recolor.
 *
 * BASS proxy v3 (hub_banner v05 skeleton): lazy loader, board resolve
 * App 0x5341E0 +0x220 profile +0x0C board, pause gate board+0x874,
 * quit gate App+0x159, game-folder logs only. No code hooks: a 16ms
 * background worker polls (GetAsyncKeyState is thread-safe) — the
 * 0x46C1F1 tick host was verified patched+executable yet never fires
 * in-race on this build (see note below), so v01 does not use it.
 *
 * Behavior, per board:
 *  (1) Scan S1 (hub_spawn pattern: level=*(board+0x8AC), section=*(level+0x480),
 *      count=*(section+0x898), array=*(section+0xCA0), entry name=*(entry+0),
 *      pos xyz=entry+0x04/0x08/0x0C) for KEYPRESS(*) refs (case-insensitive
 *      prefix, single char between parens; letters via toupper A-Z=0x41-0x5A,
 *      digits 0-9=0x30-0x39, other chars logged + skipped). N refs (16 max).
 *  (2) For each ref, find the level file on disk that contains the same
 *      KEYPRESS name at the same position (Levels\*.MESHWORLD scan), parse
 *      its S6 (universal-parser format), compute per-geom centroids from the
 *      S5 vertex buffer, and take the nearest centroid to the ref xyz within
 *      RADIUS units (log geom ordinal + name + distance; MISS + skip if none
 *      within radius). Runtime mesh = the ordinal-th MeshBuffer in the
 *      board's MeshWorld walk (level+0x08 plus each child Level in the
 *      level+0x18 sub-level list, in list order — matches file load order);
 *      name cross-checked, ordinal mismatch falls back to name search.
 *      Material index = MB+0x04 (RenderFull 0x4701FB cursor:
 *      mat = *(*(renderobj+8)+0x28) + idx*0x50); material array at MW+0x28
 *      (count MW+0x24), MB list = MW+0x2C AthenaList (count MW+0x30,
 *      data MW+0x438). Full native 0x50 bytes saved once per board per row.
 *  (3) keypress.txt next to DLL (auto-created default if missing): full
 *      powered material DiffuseR/G/B/A, AmbientR/G/B, SpecularR/G/B,
 *      SpecularPower, EmissiveR/G/B (plain floats, one shared powered set).
 *      Hot re-read ~1/sec so RodentRacer can tune live.
 *  (4) Each poll (pause/quit gated): for each ref, if its key held
 *      (GetAsyncKeyState high bit) write powered material to that row, else
 *      restore saved native. Row desired-state = OR over refs sharing it.
 *      Writes clamped to the 0x50 material (dif+0x04 amb+0x14 spec+0x24
 *      emi+0x34 power+0x44; vtable+0x00/tex+0x48/flags+0x4C untouched).
 *      Log: INIT, per-board FOUND lines (ref/key/geom/dist/row), per-board
 *      MISS lines, per-transition POWER ON/OFF lines (edge only).
 *
 * MESH-MAPPING SOLUTION (verified against test_env/Hamsterball.exe):
 *  Scene_LoadMeshWorld 0x461890 decompilation shows the MeshWorld material
 *  array is built as operator_new(count*0x50+4) at MW+0x28 (count MW+0x24),
 *  filled per geom with the FILE order (ambient,diffuse,specular,emissive,
 *  power) SWIZZLED into D3DMATERIAL8+vtable order: diffuse+0x04,
 *  ambient+0x14, specular+0x24, emissive+0x34, power+0x44 (float),
 *  texptr+0x48. MeshBuffer+0x04 = loop counter = material index
 *  (puVar4[1] = local_14c), name ptr MB+0x864 (puVar4[0x219]).
 *  RenderFull 0x4701FB: mat = *(this+8)+0x28 base + MB+4*0x50. NOTE: power
 *  is at +0x44, NOT +0x40 (+0x40 = emissive alpha; writing power there
 *  would clobber it — verified in the 0x461890 decomp).
 *  BLOCKER DOCUMENTED (why not EntityTransform position matching): for
 *  static S6 geoms the +0x28 rows hold MATERIAL COLORS, not positions
 *  (file set 1 = ambient lands at +0x14). There is no runtime per-geom
 *  position — S6 geoms carry no transform in-file (name+material+strips
 *  only) and MeshBuffer verts live in D3D buffers. So centroid matching
 *  runs against a FILE parse (S5 verts + S6 strips), and file order ==
 *  runtime MB order (sequential AthenaList_Append at load) gives the row.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress.c -lwinmm \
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

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_PAUSED_FLAG    0x874
#define BOARD_LEVEL_PTR      0x8AC

#define LEVEL_MW_PTR         0x08
#define LEVEL_CHILDREN       0x18   /* embedded AthenaList of child Levels */
#define LEVEL_SCENEOBJ       0x480

/* S1 ref-point table (section object +0x894 embedded AthenaList) */
#define MW_SECTION3_PTR      0x480
#define MW_NODELIST_COUNT    0x898
#define MW_NODELIST_DATA     0xCA0
#define REF_NAME             0x00
#define REF_X                0x04
#define REF_Y                0x08
#define REF_Z                0x0C

/* Render MeshWorld + MeshBuffer */
#define MW_MAT_COUNT         0x24
#define MW_MAT_ARRAY         0x28
#define MW_MB_LIST           0x2C   /* embedded AthenaList */
#define MW_MB_COUNT          0x30
#define MW_MB_DATA           0x438
#define MB_MATIDX            0x04
#define MB_NAME              0x864

/* RenderContext/D3DMATERIAL8+vtable material row (0x50 bytes) */
#define MAT_DIF              0x04
#define MAT_AMB              0x14
#define MAT_SPEC             0x24
#define MAT_EMI              0x34
#define MAT_POWER            0x44
#define MAT_ROW              0x50

/* Tick host 0x46C1F1 (hub_banner v05 pattern) was verified patched and
 * executable in live memory (E9 JMP + intact cave + correct handler bytes),
 * yet the handler produced zero effects in-race (no BOARD/FOUND/MISS after
 * 30s+ of live race with a valid 31-entry S1 incl. KEYPRESS(E)): the host
 * does not execute on the in-race path of this build. v01 therefore polls
 * from a 16ms background worker (the skill-endorsed non-invasive pattern;
 * GetAsyncKeyState is thread-safe) instead of patching game code. All game
 * writes stay IsBadReadPtr/IsBadWritePtr-guarded; file I/O runs only in
 * the worker, never in DllMain. */
/* (No code hooks in v01.) */

/* Nearest-centroid sane radius (world units; Level1 spans ~3400) */
#define GEOM_RADIUS          400.0f
#define GEOM_RADIUS_SQ       (400.0f * 400.0f)
/* File<->live S1 position identity tolerance (same file => ~exact) */
#define FILEPOS_TOL_SQ       4.0f

#define MAXREFS              16
#define MAXGEOMS             2048
#define MAXMBS               2048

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

/* Integer-free float square root (Newton, no libm dependency). */
static float fsqrtf(float x) {
    float r;
    int i;
    if (x <= 0.0f) return 0.0f;
    r = x > 1.0f ? x * 0.5f : 1.0f;
    for (i = 0; i < 12; i++) r = 0.5f * (r + x / r);
    return r;
}

/* ================================================================ */
/* LEVEL FILE PARSE (S1 match + S5/S6 centroid, universal format)    */
/* Bounds-checked cursor parser over a heap buffer.                   */
/* ================================================================ */

typedef struct {
    char name[48];
    float cx, cy, cz;
} FileGeom;

static BYTE *g_fileBuf = NULL;
static DWORD g_fileLen = 0;
static DWORD g_fileCap = 0;

static int need(DWORD off, DWORD n) {
    return (off <= g_fileLen && n <= g_fileLen - off);
}
/* Read length-prefixed NUL-terminated string; returns new offset (0=bad). */
static DWORD rd_string(DWORD off, char *out, int outSz, int *ok) {
    DWORD ln;
    if (!need(off, 4)) { *ok = 0; return 0; }
    memcpy(&ln, g_fileBuf + off, 4);
    off += 4;
    if (ln == 0 || ln > 256 || !need(off, ln)) { *ok = 0; return 0; }
    {
        DWORD cp = (ln - 1 < (DWORD)(outSz - 1)) ? (ln - 1) : (DWORD)(outSz - 1);
        memcpy(out, g_fileBuf + off, cp);
        out[cp] = 0;
    }
    return off + ln;
}
static DWORD skip_material_block(DWORD off, int *ok) {
    /* 64B colors + power + has_reflection + has_texture [+ tex string] */
    DWORD ht, tl;
    if (!need(off, 64 + 4 + 4 + 4)) { *ok = 0; return 0; }
    off += 64 + 4 + 4;
    memcpy(&ht, g_fileBuf + off, 4); off += 4;
    if (ht == 1) {
        if (!need(off, 4)) { *ok = 0; return 0; }
        memcpy(&tl, g_fileBuf + off, 4); off += 4;
        if (tl == 0 || tl > 256 || !need(off, tl)) { *ok = 0; return 0; }
        off += tl;
    }
    return off;
}

/* S1 entry match: full "KEYPRESS(X)" name (case-insens) + pos within tol.
 * outSwap=1 if the (x,z,y) orientation matched instead of (x,y,z). */
static int s1_find_keypress(float lx, float ly, float lz, const char *want,
                            float *fx, float *fy, float *fz, int *outSwap) {
    DWORD off = 0, i, rpc;
    int ok = 1;
    if (!need(0, 4)) return 0;
    memcpy(&rpc, g_fileBuf, 4); off = 4;
    if (rpc > 5000) return 0;
    for (i = 0; i < rpc && ok; i++) {
        char nm[64];
        float p[6];
        int k;
        BYTE hmb;
        off = rd_string(off, nm, sizeof(nm), &ok);
        if (!ok) break;
        if (!need(off, 24)) { ok = 0; break; }
        for (k = 0; k < 6; k++) { memcpy(&p[k], g_fileBuf + off, 4); off += 4; }
        if (!need(off, 4)) { ok = 0; break; }
        hmb = g_fileBuf[off]; off += 4;
        if (hmb != 0) {
            /* S1 inline material: 64B + power + has_refl + has_tex [+ tex] */
            if (!need(off, 4)) { ok = 0; break; }
            {
                DWORD ht2, tl2;
                if (!need(off, 64 + 4 + 4 + 4)) { ok = 0; break; }
                off += 64 + 4 + 4;
                memcpy(&ht2, g_fileBuf + off, 4); off += 4;
                if (ht2 == 1) {
                    if (!need(off, 4)) { ok = 0; break; }
                    memcpy(&tl2, g_fileBuf + off, 4); off += 4;
                    if (tl2 == 0 || tl2 > 256 || !need(off, tl2)) { ok = 0; break; }
                    off += tl2;
                }
            }
        }
        if (_stricmp(nm, want) == 0) {
            float dx = p[0] - lx, dy = p[1] - ly, dz = p[2] - lz;
            float d2 = dx*dx + dy*dy + dz*dz;
            float ex = p[0] - lx, ey = p[2] - ly, ez = p[1] - lz;
            float e2 = ex*ex + ey*ey + ez*ez;
            if (d2 <= FILEPOS_TOL_SQ || e2 <= FILEPOS_TOL_SQ) {
                *fx = p[0]; *fy = p[1]; *fz = p[2];
                *outSwap = (e2 < d2 && e2 <= FILEPOS_TOL_SQ) ? 1 : 0;
                return 1;
            }
        }
    }
    return 0;
}

/* Parse S2..S5, return S5 vert base + count and S6 offset (0=bad). */
static DWORD parse_to_s6(DWORD *vbase, DWORD *vcount) {
    DWORD off = 0, i, rpc, sc, lc, dl, pc, lt;
    int ok = 1;
    if (!need(0, 4)) return 0;
    memcpy(&rpc, g_fileBuf, 4); off = 4;
    if (rpc > 5000) return 0;
    for (i = 0; i < rpc && ok; i++) {
        char nm[64];
        int k;
        BYTE hmb;
        off = rd_string(off, nm, sizeof(nm), &ok);
        if (!ok) return 0;
        if (!need(off, 28)) return 0;
        off += 24;
        hmb = g_fileBuf[off]; off += 4;
        if (hmb != 0) {
            DWORD ht2, tl2;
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
        (void)k;
    }
    if (!ok) return 0;
    /* S2 splines */
    if (!need(off, 4)) return 0;
    memcpy(&sc, g_fileBuf + off, 4); off += 4;
    if (sc > 10000) return 0;
    for (i = 0; i < sc; i++) {
        if (!need(off, 4)) return 0;
        memcpy(&dl, g_fileBuf + off, 4); off += 4;
        if (!need(off, dl + 4)) return 0;
        off += dl;
        memcpy(&pc, g_fileBuf + off, 4); off += 4;
        if (pc > 100000) return 0;
        if (!need(off, pc * 12)) return 0;
        off += pc * 12;
    }
    /* S3 lights */
    if (!need(off, 4)) return 0;
    memcpy(&lc, g_fileBuf + off, 4); off += 4;
    if (lc > 10000) return 0;
    for (i = 0; i < lc; i++) {
        if (!need(off, 4)) return 0;
        memcpy(&lt, g_fileBuf + off, 4); off += 4;
        if (lt == 0) {
            if (!need(off, 36)) return 0;
            off += 36;
        }
    }
    /* S4 */
    if (!need(off, 24)) return 0;
    off += 24;
    /* S5 */
    if (!need(off, 4)) return 0;
    memcpy(vcount, g_fileBuf + off, 4); off += 4;
    if (*vcount > 2000000) return 0;
    if (!need(off, (*vcount) * 32)) return 0;
    *vbase = off;
    return off + (*vcount) * 32;
}

static DWORD g_s6vbase = 0, g_s6vcount = 0;
static FileGeom g_fgeoms[MAXGEOMS];
static int g_fgeomCount = 0;

/* Recursive S6 walk; fills g_fgeoms. Returns new offset (0=bad). */
static DWORD parse_octree(DWORD off) {
    DWORD sub, i;
    int ok = 1;
    if (!need(off, 28)) return 0;
    off += 24;
    memcpy(&sub, g_fileBuf + off, 4); off += 4;
    if ((int)sub < 1) {
        DWORD mbc;
        if (!need(off, 4)) return 0;
        memcpy(&mbc, g_fileBuf + off, 4); off += 4;
        if (mbc > 10000) return 0;
        for (i = 0; i < mbc; i++) {
            char nm[48];
            DWORD scnt, s;
            double sx = 0, sy = 0, sz = 0;
            DWORD nv = 0;
            off = rd_string(off, nm, sizeof(nm), &ok);
            if (!ok) return 0;
            off = skip_material_block(off, &ok);
            if (!ok) return 0;
            if (!need(off, 4)) return 0;
            memcpy(&scnt, g_fileBuf + off, 4); off += 4;
            if (scnt > 100000) return 0;
            for (s = 0; s < scnt; s++) {
                DWORD tri, vref, k;
                if (!need(off, 8)) return 0;
                memcpy(&tri, g_fileBuf + off, 4);
                memcpy(&vref, g_fileBuf + off + 4, 4);
                off += 8;
                if ((int)tri < 0 || tri > 100000) return 0;
                if ((int)vref < 0) continue;
                for (k = 0; k < (DWORD)(tri + 2); k++) {
                    DWORD vi = vref + k;
                    float vx, vy, vz;
                    if (vi >= g_s6vcount) continue;
                    if (!need(g_s6vbase + vi * 32, 12)) continue;
                    memcpy(&vx, g_fileBuf + g_s6vbase + vi * 32, 4);
                    memcpy(&vy, g_fileBuf + g_s6vbase + vi * 32 + 4, 4);
                    memcpy(&vz, g_fileBuf + g_s6vbase + vi * 32 + 8, 4);
                    sx += vx; sy += vy; sz += vz; nv++;
                }
            }
            if (g_fgeomCount < MAXGEOMS && nv > 0) {
                FileGeom *g = &g_fgeoms[g_fgeomCount++];
                strncpy(g->name, nm, sizeof(g->name) - 1);
                g->name[sizeof(g->name) - 1] = 0;
                g->cx = (float)(sx / nv);
                g->cy = (float)(sy / nv);
                g->cz = (float)(sz / nv);
            }
        }
    } else {
        if (sub > 1000) return 0;
        for (i = 0; i < sub; i++) {
            off = parse_octree(off);
            if (!off) return 0;
        }
    }
    return off;
}

/* Load a level file into g_fileBuf. Returns 1 ok. */
static int load_level_file(const char *dir, const char *fname) {
    char path[MAX_PATH];
    HANDLE h;
    DWORD rd = 0, sz = 0;
    snprintf(path, sizeof(path), "%s\\Levels\\%s", dir, fname);
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(h, NULL);
    if (sz == 0 || sz == 0xFFFFFFFF || sz > 8 * 1024 * 1024) {
        CloseHandle(h);
        return 0;
    }
    if (sz > g_fileCap) {
        if (g_fileBuf) HeapFree(GetProcessHeap(), 0, g_fileBuf);
        g_fileBuf = (BYTE*)HeapAlloc(GetProcessHeap(), 0, sz);
        if (!g_fileBuf) { CloseHandle(h); g_fileCap = 0; return 0; }
        g_fileCap = sz;
    }
    if (!ReadFile(h, g_fileBuf, sz, &rd, NULL) || rd != sz) {
        CloseHandle(h);
        return 0;
    }
    CloseHandle(h);
    g_fileLen = sz;
    return 1;
}

/* ================================================================ */
/* REF SLOTS                                                        */
/* ================================================================ */

typedef struct {
    int used;                 /* S1 KEYPRESS ref parsed */
    char refName[32];         /* e.g. KEYPRESS(E) */
    char keyChar;             /* char between parens (upper for letters) */
    int vk;                   /* virtual-key code */
    float rx, ry, rz;         /* live S1 position */
    int fileSwap;             /* file matched with (x,z,y) orientation */
    int fgeomOrd;             /* winning file geom ordinal */
    char geomName[48];        /* winning file geom name */
    float dist;               /* centroid distance */
    DWORD matPtr;             /* runtime material row pointer */
    int matRow;               /* material index (MB+0x04) */
    int resolved;             /* runtime row + native saved */
    int heldPrev;             /* last tick held state (edge detect) */
    BYTE native[MAT_ROW];     /* saved native 0x50 row */
} RefSlot;

static RefSlot g_refs[MAXREFS];
static int g_nrefs = 0;
static DWORD g_lastBoard = 0;
static int g_boardLogged = 0;   /* NO-REFS terminal line emitted */
static int g_fileDone = 0;      /* file-side resolve done for this board */
static int g_mbLogged = 0;      /* MB table census logged for this board */

typedef struct {
    DWORD mb;
    DWORD mw;
    DWORD idx;
    DWORD mat;
} MbEntry;
static MbEntry g_mbs[MAXMBS];
static int g_nmbs = 0;

/* Build runtime MB table: depth-first walk of the Level tree.
 * Branch levels (root = 8 children, 117 leaves on Level1) hold no geoms
 * themselves — populated MeshWorlds live in LEAF levels at arbitrary depth
 * (level+0x08 MW with matCount>0, matArr set, mbCount>0). Parent MWs are
 * visited first (empty, contribute nothing), children in list order, which
 * matches file load order (recursive Scene_LoadMeshWorld appends), so the
 * collected ordinal == file S6 geom ordinal. Verified live: 179 MBs. */
static void walk_level_mbs(DWORD level, int depth) {
    DWORD mw, cnt, data, i;
    if (depth > 8 || g_nmbs >= MAXMBS) return;
    if (IsBadReadPtr((void*)level, 16)) return;
    mw = *(DWORD*)(level + LEVEL_MW_PTR);
    if (mw >= 0x10000 && !IsBadReadPtr((void*)(mw + MW_MB_DATA), 4)) {
        cnt = *(DWORD*)(mw + MW_MB_COUNT);
        data = *(DWORD*)(mw + MW_MB_DATA);
        if (cnt > 0 && cnt < 100000 && data >= 0x10000 &&
            !IsBadReadPtr((void*)data, 4)) {
            DWORD *arr = (DWORD*)data;
            DWORD n = (cnt > 100000) ? 100000 : cnt;
            for (i = 0; i < n && g_nmbs < MAXMBS; i++) {
                DWORD mb = 0;
                if (IsBadReadPtr((void*)(arr + i), 4)) break;
                mb = arr[i];
                if (mb < 0x10000 || IsBadReadPtr((void*)(mb + MB_NAME), 4))
                    continue;
                g_mbs[g_nmbs].mb = mb;
                g_mbs[g_nmbs].mw = mw;
                g_mbs[g_nmbs].idx = *(DWORD*)(mb + MB_MATIDX);
                g_mbs[g_nmbs].mat = 0;
                g_nmbs++;
            }
        }
    }
    /* Recurse into child Levels in list order. */
    if (!IsBadReadPtr((void*)(level + LEVEL_CHILDREN + 0x40C), 4)) {
        DWORD ccnt, cdata;
        ccnt = *(DWORD*)(level + LEVEL_CHILDREN + 0x04);
        cdata = *(DWORD*)(level + LEVEL_CHILDREN + 0x40C);
        if (ccnt > 0 && ccnt < 1000 && cdata >= 0x10000 &&
            !IsBadReadPtr((void*)cdata, 4)) {
            DWORD *arr = (DWORD*)cdata;
            DWORD c;
            for (c = 0; c < ccnt && g_nmbs < MAXMBS; c++) {
                DWORD child = 0;
                if (IsBadReadPtr((void*)(arr + c), 4)) break;
                child = arr[c];
                if (child < 0x10000) continue;
                walk_level_mbs(child, depth + 1);
            }
        }
    }
}

/* Build runtime MB table for the board's level tree. */
static void build_mb_table(DWORD level) {
    g_nmbs = 0;
    walk_level_mbs(level, 0);
    /* Fill material pointers: mat = *(mw+0x28) + idx*0x50 (idx < count). */
    {
        int k;
        for (k = 0; k < g_nmbs; k++) {
            DWORD mw2 = g_mbs[k].mw, arr2, mcnt;
            if (IsBadReadPtr((void*)(mw2 + MW_MAT_ARRAY), 4)) continue;
            mcnt = *(DWORD*)(mw2 + MW_MAT_COUNT);
            arr2 = *(DWORD*)(mw2 + MW_MAT_ARRAY);
            if (arr2 < 0x10000 || mcnt == 0 || mcnt > 100000) continue;
            if (g_mbs[k].idx >= mcnt) continue;
            if (IsBadReadPtr((void*)(arr2 + g_mbs[k].idx * MAT_ROW), MAT_ROW))
                continue;
            g_mbs[k].mat = arr2 + g_mbs[k].idx * MAT_ROW;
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
            r->fgeomOrd = -1;
            g_nrefs++;
        }
    }
    return g_nrefs;
}

/* File-side resolve for one ref: find level file by S1 name+pos, nearest
 * geom centroid. Returns 1 with r->fgeomOrd/geomName/dist set, else 0. */
static int resolve_file_side(DWORD board, RefSlot *r) {
    WIN32_FIND_DATAA fd;
    HANDLE fh;
    char pat[MAX_PATH];
    float fx, fy, fz;
    int fswap = 0, found = 0;
    log_path(pat, "Levels\\*.MESHWORLD");
    fh = FindFirstFileA(pat, &fd);
    if (fh == INVALID_HANDLE_VALUE) {
        diag_logf("MISS board=%08X ref=%s reason=no-levels-dir", board, r->refName);
        return 0;
    }
    do {
        int swap = 0;
        if (!load_level_file(g_modDir, fd.cFileName)) continue;
        if (!s1_find_keypress(r->rx, r->ry, r->rz, r->refName,
                              &fx, &fy, &fz, &swap))
            continue;
        found = 1;
        fswap = swap;
        break;
    } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    if (!found) {
        diag_logf("MISS board=%08X ref=%s reason=no-file", board, r->refName);
        return 0;
    }
    /* Parse S5/S6 of the matched file (still in g_fileBuf). */
    {
        DWORD vbase = 0, vcount = 0, s6off, i;
        float best = GEOM_RADIUS_SQ;
        int bestOrd = -1;
        float ux = r->rx, uy = r->ry, uz = r->rz;
        /* Live S1 triple may be (x,z,y): use the orientation that matched. */
        if (fswap) { float t = uy; uy = uz; uz = t; }
        s6off = parse_to_s6(&vbase, &vcount);
        if (!s6off) {
            diag_logf("MISS board=%08X ref=%s reason=parse-fail", board, r->refName);
            return 0;
        }
        g_s6vbase = vbase; g_s6vcount = vcount;
        g_fgeomCount = 0;
        if (!parse_octree(s6off)) {
            diag_logf("MISS board=%08X ref=%s reason=parse-fail", board, r->refName);
            return 0;
        }
        for (i = 0; i < (DWORD)g_fgeomCount; i++) {
            float dx = g_fgeoms[i].cx - ux;
            float dy = g_fgeoms[i].cy - uy;
            float dz = g_fgeoms[i].cz - uz;
            float d2 = dx*dx + dy*dy + dz*dz;
            if (d2 < best) { best = d2; bestOrd = (int)i; }
        }
        if (bestOrd < 0) {
            diag_logf("MISS board=%08X ref=%s reason=no-geom-in-radius",
                      board, r->refName);
            return 0;
        }
        r->fileSwap = fswap;
        r->fgeomOrd = bestOrd;
        strncpy(r->geomName, g_fgeoms[bestOrd].name, sizeof(r->geomName) - 1);
        r->dist = fsqrtf(best);
    }
    return 1;
}

/* Runtime-side resolve: ordinal-th MB (+name check/fallback), save native. */
static int resolve_runtime_side(DWORD board, RefSlot *r) {
    int k, namematch = -1;
    if (g_nmbs <= 0) return 0;
    if (r->fgeomOrd >= 0 && r->fgeomOrd < g_nmbs && g_mbs[r->fgeomOrd].mat) {
        char *mbname = *(char**)(g_mbs[r->fgeomOrd].mb + MB_NAME);
        if (mbname && !IsBadReadPtr(mbname, 4) &&
            strcmp(mbname, r->geomName) == 0) {
            r->matPtr = g_mbs[r->fgeomOrd].mat;
            r->matRow = (int)g_mbs[r->fgeomOrd].idx;
            goto save;
        }
        diag_logf("WARN board=%08X ref=%s ord=%d name-mismatch file=\"%s\"",
                  board, r->refName, r->fgeomOrd, r->geomName);
    }
    /* Fallback: first MB with equal name. */
    for (k = 0; k < g_nmbs; k++) {
        char *mbname;
        if (!g_mbs[k].mat) continue;
        if (IsBadReadPtr((void*)(g_mbs[k].mb + MB_NAME), 4)) continue;
        mbname = *(char**)(g_mbs[k].mb + MB_NAME);
        if (!mbname || IsBadReadPtr(mbname, 4)) continue;
        if (strcmp(mbname, r->geomName) == 0) { namematch = k; break; }
    }
    if (namematch < 0) {
        diag_logf("MISS board=%08X ref=%s reason=no-meshbuf geom=\"%s\"",
                  board, r->refName, r->geomName);
        return -1;
    }
    r->matPtr = g_mbs[namematch].mat;
    r->matRow = (int)g_mbs[namematch].idx;
save:
    if (IsBadReadPtr((void*)r->matPtr, MAT_ROW)) return 0;
    memcpy(r->native, (void*)r->matPtr, MAT_ROW);
    r->resolved = 1;
    diag_logf("FOUND board=%08X ref=%s key=%c geom=\"%s\" dist=%.1f row=%d mat=%08X",
              board, r->refName, r->keyChar, r->geomName, r->dist,
              r->matRow, r->matPtr);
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

static void restore_native(RefSlot *r) {
    if (IsBadWritePtr((void*)r->matPtr, MAT_ROW)) return;
    memcpy((void*)r->matPtr, r->native, MAT_ROW);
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
        g_fileDone = 0;
        g_nrefs = 0;
        g_mbLogged = 0;
        memset(g_refs, 0, sizeof(g_refs));
    }

    /* Hot re-read config ~1/sec (values only; mapping untouched). */
    read_power_config(0);

    /* Per-board S1 scan (once S1 list is non-empty). */
    if (!g_fileDone) {
        int sc = scan_keypress_refs(board);
        if (sc < 0) return;   /* S1 not ready: silent retry next tick */
        if (sc == 0) {
            if (!g_boardLogged) {
                g_boardLogged = 1;
                diag_logf("BOARD board=%08X no-KEYPRESS-refs", board);
            }
            g_fileDone = 1;
            return;
        }
        for (i = 0; i < g_nrefs; i++)
            resolve_file_side(board, &g_refs[i]);
        g_fileDone = 1;
    }

    /* Runtime side: needs live MeshWorld + materials (arrive after ctor).
     * Retry each tick until every file-resolved ref lands a row. */
    {
        int needMb = 0;
        for (i = 0; i < g_nrefs; i++)
            if (g_refs[i].used && g_refs[i].fgeomOrd >= 0 && !g_refs[i].resolved)
                needMb = 1;
        if (needMb) {
            DWORD level = *(DWORD*)(board + BOARD_LEVEL_PTR);
            if (level < 0x10000 ||
                IsBadReadPtr((void*)(level + LEVEL_MW_PTR), 4))
                return;
            build_mb_table(level);
            if (g_nmbs > 0 && !g_mbLogged) {
                g_mbLogged = 1;
                diag_logf("MBTABLE board=%08X mbs=%d", board, g_nmbs);
            }
            for (i = 0; i < g_nrefs; i++) {
                if (g_refs[i].used && g_refs[i].fgeomOrd >= 0 &&
                    !g_refs[i].resolved) {
                    int rc = resolve_runtime_side(board, &g_refs[i]);
                    if (rc == -1) g_refs[i].fgeomOrd = -2; /* terminal MISS */
                }
            }
        }
    }

    /* Per-tick hold/restore with row OR-claim + per-ref edge logs. */
    for (i = 0; i < g_nrefs; i++) {
        RefSlot *r = &g_refs[i];
        int held, want, k, active = 0;
        if (!r->used || !r->resolved) continue;
        held = (GetAsyncKeyState(r->vk) & 0x8000) != 0;
        if (held != r->heldPrev) {
            r->heldPrev = held;
            diag_logf("POWER %s board=%08X ref=%s key=%c geom=\"%s\"",
                      held ? "ON" : "OFF", board, r->refName,
                      r->keyChar, r->geomName);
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
        if (want && !active) write_powered(r->matPtr);
        else if (!want && active) {
            /* Only restore if no OTHER ref on this row still wants power
             * but had its row overwritten (shared-row race): re-check by
             * comparing against powered values is overkill for v01 —
             * restore native; the other ref's tick will re-power it. */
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
    diag_logf("=== HUB_KEYPRESS v01 LOADED ===");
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
