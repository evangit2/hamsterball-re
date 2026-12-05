/* hub_keypress v05 — v04 verbatim summon + timing-heal + E-power recolor.
 *
 * Killer-experiment result (runs A/B/C, same killer Level1, S1=31 with
 * MEDALRING(0,0)+KEYPRESS(E) at identical xyz (173,40,-13)):
 *  - genuine medalring draws 6/6 incl. ring(0,0) at that xyz (baseline proof).
 *  - v04 logs key(E)=4 spawned at (173,40,-13) obj=... mats=1 yet draws 0/1.
 * => placement, axis mapping (identical floats), mesh (same MetalRing file)
 *    and tint-validity (white draws in baseline) all ruled out.
 * Remaining divergence: one-shot scan+spawn races level init. Runs A/B show
 * the early stage ("scan: no level" — board seen before level ready, never
 * retried). Run C shows the late stage (spawn logged but appends orphaned
 * by list rebuild / pre-snapshot, never re-registered).
 *
 * v05 = v04 summon sequence EXACTLY (operator_new 0x10D0, MeshWorldCtor
 * "Levels\\MetalRing" 0x461510, Fallout_ctor 0x43BBC0, 4x AthenaList_Append
 * 0x453810, native grey at summon) PLUS:
 *  (1) S1 scan RETRIED until level+S1 ready (no one-shot "no level" miss);
 *  (2) per-tick membership verify + guarded re-append of the same 4 regs
 *      until all present (heals orphans; converges whether spawn landed
 *      before list rebuild or after snapshot);
 *  (3) hold-E recolor: keypress.txt powered cyan (hot re-read ~1s) written
 *      to saved mesh+col rows, release restores natives, edge POWER ON/OFF.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress_v05.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

/* ---- BASS proxy: 15 exports, lazy v3 pattern (hub v01/v03 precedent) ---- */
typedef unsigned long long QWORD;
typedef DWORD HSTREAM;
typedef DWORD HMUSIC;
typedef DWORD HFX;

static void load_real_bass(void);

static HMODULE g_hRealBass = NULL;

static BOOL (__stdcall *real_BASS_Init)(int, int, DWORD, HWND, const void*);
static void (__stdcall *real_BASS_Free)(void);
static HSTREAM (__stdcall *real_BASS_StreamCreateFile)(BOOL, const void*, QWORD, QWORD, DWORD);
static BOOL (__stdcall *real_BASS_StreamFree)(HSTREAM);
static HMUSIC (__stdcall *real_BASS_MusicLoad)(BOOL, const void*, DWORD, DWORD, DWORD, DWORD);
static BOOL (__stdcall *real_BASS_MusicFree)(HMUSIC);
static BOOL (__stdcall *real_BASS_ChannelSetAttributes)(DWORD, float, int, int);
static BOOL (__stdcall *real_BASS_MusicPlayEx)(DWORD, DWORD, BOOL);
static DWORD (__stdcall *real_BASS_ChannelGetData)(DWORD, void*, DWORD);
static HFX (__stdcall *real_BASS_ChannelSetFX)(DWORD, DWORD, int);
static void (__stdcall *real_BASS_Start)(void);
static void (__stdcall *real_BASS_Stop)(void);
static int  (__stdcall *real_BASS_SetConfig)(DWORD, DWORD);
static int  (__stdcall *real_BASS_ErrorGetCode)(void);
static int  (__stdcall *real_BASS_ChannelStop)(DWORD);

BOOL __stdcall BASS_Init(int device, int freq, DWORD flags, HWND win, const void *dsguid) {
    if (!real_BASS_Init) load_real_bass();
    if (real_BASS_Init) return real_BASS_Init(device, freq, flags, win, dsguid);
    return FALSE;
}
void __stdcall BASS_Free(void) {
    if (!real_BASS_Free) load_real_bass();
    if (real_BASS_Free) real_BASS_Free();
}
HSTREAM __stdcall BASS_StreamCreateFile(BOOL mem, const void *file, QWORD offset, QWORD length, DWORD flags) {
    if (!real_BASS_StreamCreateFile) load_real_bass();
    if (real_BASS_StreamCreateFile) return real_BASS_StreamCreateFile(mem, file, offset, length, flags);
    return 0;
}
BOOL __stdcall BASS_StreamFree(HSTREAM handle) {
    if (!real_BASS_StreamFree) load_real_bass();
    if (real_BASS_StreamFree) return real_BASS_StreamFree(handle);
    return FALSE;
}
HMUSIC __stdcall BASS_MusicLoad(BOOL mem, const void *file, DWORD offset, DWORD length, DWORD flags, DWORD freq) {
    if (!real_BASS_MusicLoad) load_real_bass();
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(mem, file, offset, length, flags, freq);
    return (HMUSIC)1;
}
BOOL __stdcall BASS_MusicFree(HMUSIC handle) {
    if (!real_BASS_MusicFree) load_real_bass();
    if (real_BASS_MusicFree) return real_BASS_MusicFree(handle);
    return FALSE;
}
BOOL __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (!real_BASS_ChannelSetAttributes) load_real_bass();
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d);
    return FALSE;
}
BOOL __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (!real_BASS_MusicPlayEx) load_real_bass();
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c);
    return TRUE;
}
DWORD __stdcall BASS_ChannelGetData(DWORD handle, void *buffer, DWORD length) {
    if (!real_BASS_ChannelGetData) load_real_bass();
    if (real_BASS_ChannelGetData) return real_BASS_ChannelGetData(handle, buffer, length);
    return 0;
}
HFX __stdcall BASS_ChannelSetFX(DWORD handle, DWORD type, int priority) {
    if (!real_BASS_ChannelSetFX) load_real_bass();
    if (real_BASS_ChannelSetFX) return real_BASS_ChannelSetFX(handle, type, priority);
    return 0;
}
void __stdcall BASS_Start(void) {
    if (!real_BASS_Start) load_real_bass();
    if (real_BASS_Start) real_BASS_Start();
}
void __stdcall BASS_Stop(void) {
    if (!real_BASS_Stop) load_real_bass();
    if (real_BASS_Stop) real_BASS_Stop();
}
int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (!real_BASS_SetConfig) load_real_bass();
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}
int __stdcall BASS_ErrorGetCode(void) {
    if (!real_BASS_ErrorGetCode) load_real_bass();
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}
int __stdcall BASS_ChannelStop(DWORD handle) {
    if (!real_BASS_ChannelStop) load_real_bass();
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
}

/* ============ game bindings (v04-verbatim addresses) ============ */
#define APP_PTR       0x005341E0
#define APP_PROFILE   0x220
#define PROFILE_BOARD 0x0C
#define APP_GFX       0x174
#define APP_QUIT_FLAG 0x159
#define BOARD_PAUSED  0x874
#define BOARD_8AC     0x8AC
#define BOARD_8B0     0x8B0
#define BOARD_CD4     0xCD4
#define BOARD_2578    0x2578
#define MW_S1_COUNT   0x898
#define MW_S1_ARRAY   0xCA0

typedef void* (__cdecl *operator_new_t)(size_t);
typedef void* (__thiscall *meshworld_ctor_t)(void* mem, void* gfx, const char* path);
typedef void* (__thiscall *fallout_ctor_t)(void* mem, void* board, float x, float y, float z, void* mesh);
typedef void  (__thiscall *athena_append_t)(void* list, int item);
typedef void  (__thiscall *obj_dtor_t)(void* obj);

static operator_new_t   pfn_new     = (operator_new_t)0x004BA57B;
static meshworld_ctor_t pfn_mesh    = (meshworld_ctor_t)0x00461510;
static fallout_ctor_t   pfn_fallout = (fallout_ctor_t)0x0043BBC0;
static athena_append_t  pfn_append  = (athena_append_t)0x00453810;

/* ============ log (v04 path: medalring.log next to DLL) ============ */
static char g_log[MAX_PATH] = {0};
static char g_pcfg[MAX_PATH] = {0};

static void log_line(const char *fmt, ...) {
    char buf[512]; va_list ap; va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf)-1, fmt, ap); va_end(ap); buf[sizeof(buf)-1]=0;
    FILE *f = fopen(g_log, "a");
    if (f) { fputs(buf, f); fputc('\n', f); fclose(f); }
}

/* ============ powered material (keypress.txt, v01 format) ============ */
typedef struct {
    float difR,difG,difB,difA, ambR,ambG,ambB,
          specR,specG,specB, power, emiR,emiG,emiB;
} PowerMat;
static PowerMat g_powered;
static DWORD g_lastCfgRead = 0;

static void set_power_defaults(void) {
    g_powered.difR=0; g_powered.difG=1; g_powered.difB=1; g_powered.difA=1;
    g_powered.ambR=0; g_powered.ambG=0.4f; g_powered.ambB=0.4f;
    g_powered.specR=1; g_powered.specG=1; g_powered.specB=1;
    g_powered.power=60;
    g_powered.emiR=0; g_powered.emiG=0.5f; g_powered.emiB=0.5f;
}

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    { char *e = s + strlen(s); while (e > s && isspace((unsigned char)e[-1])) *--e = 0; }
    return s;
}

static void write_default_power_cfg(void) {
    FILE *f = fopen(g_pcfg, "w");
    if (!f) return;
    fputs("# hub_keypress powered material (while key held)\r\n", f);
    fprintf(f, "DiffuseR: %.1f\r\nDiffuseG: %.1f\r\nDiffuseB: %.1f\r\nDiffuseA: %.1f\r\n",
        g_powered.difR, g_powered.difG, g_powered.difB, g_powered.difA);
    fprintf(f, "AmbientR: %.1f\r\nAmbientG: %.1f\r\nAmbientB: %.1f\r\n",
        g_powered.ambR, g_powered.ambG, g_powered.ambB);
    fprintf(f, "SpecularR: %.1f\r\nSpecularG: %.1f\r\nSpecularB: %.1f\r\n",
        g_powered.specR, g_powered.specG, g_powered.specB);
    fprintf(f, "SpecularPower: %.1f\r\n", g_powered.power);
    fprintf(f, "EmissiveR: %.1f\r\nEmissiveG: %.1f\r\nEmissiveB: %.1f\r\n",
        g_powered.emiR, g_powered.emiG, g_powered.emiB);
    fclose(f);
}

/* hot re-read ~1s; force!=0 reads immediately (called from slow paths too) */
static void read_power_cfg(int force) {
    DWORD now = GetTickCount();
    if (!force && now - g_lastCfgRead < 1000) return;
    g_lastCfgRead = now;
    FILE *f = fopen(g_pcfg, "r");
    if (!f) { write_default_power_cfg(); return; }
    {
        float v;
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            char *s = trim(line);
            char *c;
            if (!*s || *s=='#' || *s==';') continue;
            c = strchr(s, ':'); if (!c) c = strchr(s, '=');
            if (!c) continue;
            *c = 0;
            { char *k = trim(s), *vv = trim(c+1); if (sscanf(vv, "%f", &v) != 1) continue;
            if (!_strnicmp(k,"DiffuseR",8)) g_powered.difR=v;
            else if (!_strnicmp(k,"DiffuseG",8)) g_powered.difG=v;
            else if (!_strnicmp(k,"DiffuseB",8)) g_powered.difB=v;
            else if (!_strnicmp(k,"DiffuseA",8)) g_powered.difA=v;
            else if (!_strnicmp(k,"AmbientR",8)) g_powered.ambR=v;
            else if (!_strnicmp(k,"AmbientG",8)) g_powered.ambG=v;
            else if (!_strnicmp(k,"AmbientB",8)) g_powered.ambB=v;
            else if (!_strnicmp(k,"SpecularR",9)) g_powered.specR=v;
            else if (!_strnicmp(k,"SpecularG",9)) g_powered.specG=v;
            else if (!_strnicmp(k,"SpecularB",9)) g_powered.specB=v;
            else if (!_strnicmp(k,"SpecularPower",13)) g_powered.power=v;
            else if (!_strnicmp(k,"EmissiveR",9)) g_powered.emiR=v;
            else if (!_strnicmp(k,"EmissiveG",9)) g_powered.emiG=v;
            else if (!_strnicmp(k,"EmissiveB",9)) g_powered.emiB=v;
            }
        }
    }
    fclose(f);
}

/* ============ ref slots ============ */
#define MAXKEYS 8
#define MAXROWS 4
#define MAT_ROW 0x50
#define OBJ_OWNER 0x10D0
#define OBJ_COL   0x10D4

typedef struct {
    int used; char refName[32]; char kc; int vk;
    float x,y,z;
    DWORD obj; DWORD col; DWORD meshLevel;
    DWORD meshMW; DWORD meshRow[MAXROWS]; BYTE meshNat[MAXROWS][MAT_ROW]; int meshN;
    DWORD colMW;  DWORD colRow[MAXROWS];  BYTE colNat[MAXROWS][MAT_ROW];  int colN;
    int summoned; int healed; int tries; DWORD lastTry; int reappends;
    int heldPrev; int powered;
} KeySlot;

static KeySlot g_keys[MAXKEYS];
static int g_nkeys = 0;
static DWORD g_lastBoard = 0;
static int g_scanDone = 0;
static DWORD g_waitLogged = 0;
static volatile LONG g_shutdown = 0;

static DWORD get_board(void) {
    DWORD app = *(DWORD*)APP_PTR;
    if (!app || IsBadReadPtr((void*)app, 0x300)) return 0;
    {
        DWORD prof = *(DWORD*)(app + APP_PROFILE);
        if (!prof || IsBadReadPtr((void*)prof, 0x20)) return 0;
        {
            DWORD board = *(DWORD*)(prof + PROFILE_BOARD);
            if (!board || IsBadReadPtr((void*)board, 0x4000)) return 0;
            return board;
        }
    }
}

static void reset_slots(void) {
    memset(g_keys, 0, sizeof(g_keys));
    g_nkeys = 0; g_scanDone = 0; g_waitLogged = 0;
}

static void cleanup_spawns(DWORD oldBoard) {
    int i;
    for (i = 0; i < MAXKEYS; i++) {
        KeySlot *k = &g_keys[i];
        void *o;
        DWORD vt;
        obj_dtor_t d;
        MEMORY_BASIC_INFORMATION mbi;
        if (!k->used || !k->obj) continue;
        o = (void*)k->obj;
        if (IsBadReadPtr(o, OBJ_OWNER + 4)) { k->obj = 0; continue; }
        if (*(DWORD*)((char*)o + OBJ_OWNER) != oldBoard) continue;
        vt = *(DWORD*)o;
        if (!vt || IsBadReadPtr((void*)vt, 0xC0)) continue;
        d = *(obj_dtor_t*)(vt + 0x2C*4);
        if (!d) continue;
        if (!VirtualQuery((void*)d, &mbi, sizeof(mbi))) continue;
        if (!(mbi.Protect & (PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))
            continue;
        d(o);
    }
    reset_slots();
}

/* AthenaList membership: 1 present, 0 absent, -1 unknown (guards failed). */
static int list_contains(DWORD list, DWORD item) {
    int cnt;
    DWORD arr;
    int i;
    if (!list || IsBadReadPtr((void*)list, 0x410)) return -1;
    cnt = *(int*)(list + 4);
    if (cnt < 0 || cnt > 20000) return -1;
    arr = *(DWORD*)(list + 0x40C);
    if (cnt == 0) return 0;
    if (!arr || IsBadReadPtr((void*)arr, 4)) return -1;
    if (IsBadReadPtr((void*)arr, (UINT)cnt * 4)) return -1;
    for (i = 0; i < cnt; i++)
        if (((DWORD*)arr)[i] == item) return 1;
    return 0;
}

/* Save up to MAXROWS material rows of a MeshWorld (MW+0x24 count,
 * MW+0x28 array, 0x50 stride). Returns rows saved. */
static int save_mw_rows(DWORD mw, DWORD *rows, BYTE (*nats)[MAT_ROW]) {
    int cnt, i, n = 0;
    DWORD arr;
    if (!mw || IsBadReadPtr((void*)mw, 0x30)) return 0;
    cnt = *(int*)(mw + 0x24);
    arr = *(DWORD*)(mw + 0x28);
    if (cnt <= 0 || cnt > 256 || !arr) return 0;
    if (IsBadReadPtr((void*)arr, MAT_ROW)) return 0;
    for (i = 0; i < cnt && n < MAXROWS; i++) {
        DWORD m = arr + (DWORD)i * MAT_ROW;
        if (IsBadReadPtr((void*)m, MAT_ROW)) break;
        rows[n] = m;
        memcpy(nats[n], (void*)m, MAT_ROW);
        n++;
    }
    return n;
}

static void write_powered(DWORD mat) {
    if (IsBadWritePtr((void*)mat, MAT_ROW)) return;
    *(float*)(mat+0x04)=g_powered.difR; *(float*)(mat+0x08)=g_powered.difG;
    *(float*)(mat+0x0C)=g_powered.difB; *(float*)(mat+0x10)=g_powered.difA;
    *(float*)(mat+0x14)=g_powered.ambR; *(float*)(mat+0x18)=g_powered.ambG;
    *(float*)(mat+0x1C)=g_powered.ambB;
    *(float*)(mat+0x24)=g_powered.specR; *(float*)(mat+0x28)=g_powered.specG;
    *(float*)(mat+0x2C)=g_powered.specB;
    *(float*)(mat+0x34)=g_powered.emiR; *(float*)(mat+0x38)=g_powered.emiG;
    *(float*)(mat+0x3C)=g_powered.emiB;
    *(float*)(mat+0x44)=g_powered.power;
}

static void power_slot(KeySlot *k) {
    int i;
    for (i = 0; i < k->meshN; i++) write_powered(k->meshRow[i]);
    for (i = 0; i < k->colN; i++) write_powered(k->colRow[i]);
}

static void restore_slot(KeySlot *k) {
    int i;
    for (i = 0; i < k->meshN; i++)
        if (!IsBadWritePtr((void*)k->meshRow[i], MAT_ROW))
            memcpy((void*)k->meshRow[i], k->meshNat[i], MAT_ROW);
    for (i = 0; i < k->colN; i++)
        if (!IsBadWritePtr((void*)k->colRow[i], MAT_ROW))
            memcpy((void*)k->colRow[i], k->colNat[i], MAT_ROW);
}

/* Register obj in the 4 v04-verbatim lists. Missing-only when heal!=0. */
static void register_obj(DWORD board, KeySlot *k, int heal) {
    DWORD col, mainCol, lvl, mdb;
    if (!heal || list_contains(board + BOARD_2578, k->obj) == 0)
        pfn_append((void*)(board + BOARD_2578), (int)k->obj);
    if (!heal || list_contains(board + BOARD_CD4, k->obj) == 0)
        pfn_append((void*)(board + BOARD_CD4), (int)k->obj);
    col = *(DWORD*)((char*)(void*)k->obj + OBJ_COL);
    k->col = col;
    if (!IsBadReadPtr((void*)(board + BOARD_8B0), 4)) {
        mainCol = *(DWORD*)(board + BOARD_8B0);
        if (mainCol && !IsBadReadPtr((void*)mainCol, 0x30))
            if (!heal || list_contains(mainCol + 0x18, col) == 0)
                pfn_append((void*)(mainCol + 0x18), (int)col);
    }
    if (!IsBadReadPtr((void*)(board + BOARD_8AC), 4)) {
        lvl = *(DWORD*)(board + BOARD_8AC);
        if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
            mdb = *(DWORD*)((char*)lvl + 0x480);
            if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                if (!heal || list_contains(mdb + 0x1C, k->obj) == 0)
                    pfn_append((void*)(mdb + 0x1C), (int)k->obj);
        }
    }
}

/* S1 scan (retried until level+S1 ready). Fills slots; sets g_scanDone. */
static void scan_pass(DWORD board) {
    DWORD level, mwData, s1Array, gfx, app;
    int s1Count, i;
    DWORD now = GetTickCount();
    level = *(DWORD*)(board + BOARD_8AC);
    if (!level || IsBadReadPtr((void*)level, 0x1000)) goto wait;
    mwData = *(DWORD*)(level + 0x480);
    if (!mwData || IsBadReadPtr((void*)mwData, 0x1000)) goto wait;
    s1Count = *(int*)(mwData + MW_S1_COUNT);
    s1Array = *(DWORD*)(mwData + MW_S1_ARRAY);
    if (s1Count <= 0 || s1Count > 2000 || !s1Array) goto wait;
    if (IsBadReadPtr((void*)s1Array, (UINT)s1Count * 4)) goto wait;
    app = *(DWORD*)APP_PTR;
    if (!app || IsBadReadPtr((void*)app, 0x200)) goto wait;
    gfx = *(DWORD*)(app + APP_GFX);
    if (!gfx || IsBadReadPtr((void*)gfx, 4)) goto wait;
    for (i = 0; i < s1Count && g_nkeys < MAXKEYS; i++) {
        DWORD entry = *(DWORD*)(s1Array + (DWORD)i * 4);
        char *name;
        float x, y, z;
        char kc;
        int vk, s;
        KeySlot *k;
        if (!entry || IsBadReadPtr((void*)entry, 28)) continue;
        name = *(char**)entry;
        if (!name || IsBadReadPtr(name, 10)) continue;
        if (_strnicmp(name, "KEYPRESS(", 9) != 0) continue;
        if (name[9] == 0 || name[10] != ')') {
            log_line("SKIP board=0x%X ref=\"%.24s\" reason=bad-parens", board, name);
            continue;
        }
        x = *(float*)(entry+4); y = *(float*)(entry+8); z = *(float*)(entry+12);
        kc = name[9];
        if (kc >= 'a' && kc <= 'z') kc -= 32;
        if (kc >= 'A' && kc <= 'Z') vk = 0x41 + (kc - 'A');
        else if (kc >= '0' && kc <= '9') vk = 0x30 + (kc - '0');
        else { log_line("SKIP board=0x%X ref=\"%.24s\" reason=char", board, name); continue; }
        for (s = 0; s < g_nkeys; s++)
            if (g_keys[s].used && !strcmp(g_keys[s].refName, name)) break;
        if (s < g_nkeys) { g_keys[s].x=x; g_keys[s].y=y; g_keys[s].z=z; continue; }
        k = &g_keys[g_nkeys++];
        memset(k, 0, sizeof(*k));
        k->used = 1;
        strncpy(k->refName, name, sizeof(k->refName)-1);
        k->kc = kc; k->vk = vk; k->x = x; k->y = y; k->z = z;
        log_line("FOUND board=0x%X ref=%s key=%c pos=(%.1f,%.1f,%.1f)",
                 board, k->refName, k->kc, x, y, z);
    }
    if (g_nkeys == 0)
        log_line("BOARD board=0x%X no-KEYPRESS-refs s1=%d", board, s1Count);
    g_scanDone = 1;
    return;
wait:
    if (now - g_waitLogged > 5000) {
        g_waitLogged = now;
        log_line("wait-s1 board=0x%X (level not ready, retry)", board);
    }
}

/* Summon pass: v04-verbatim ctor sequence, native at summon + save rows. */
static void summon_pass(DWORD board) {
    int s;
    DWORD now = GetTickCount();
    DWORD gfx;
    gfx = *(DWORD*)((*(DWORD*)APP_PTR) + APP_GFX);
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        void *meshMem, *mesh, *objMem, *obj;
        DWORD meshMW, colLvl, colMW;
        if (!k->used || k->summoned) continue;
        if (now - k->lastTry < 500) continue;
        k->lastTry = now;
        k->tries++;
        meshMem = pfn_new(0x10D0);
        if (!meshMem) continue;
        mesh = pfn_mesh(meshMem, (void*)gfx, "Levels\\keypress");
        if (!mesh) {
            if (k->tries <= 3)
                log_line("RETRY board=0x%X ref=%s mesh-load-FAIL try=%d",
                         board, k->refName, k->tries);
            continue;
        }
        k->meshLevel = (DWORD)mesh;
        if (IsBadReadPtr((void*)((DWORD)mesh + 0x08), 4)) continue;
        meshMW = *(DWORD*)((DWORD)mesh + 0x08);
        k->meshMW = meshMW;
        k->meshN = save_mw_rows(meshMW, k->meshRow, k->meshNat);
        objMem = pfn_new(0x10E8);
        if (!objMem) continue;
        obj = pfn_fallout(objMem, (void*)board, k->x, k->y, k->z, mesh);
        if (!obj) {
            if (k->tries <= 3)
                log_line("RETRY board=0x%X ref=%s fallout-FAIL try=%d",
                         board, k->refName, k->tries);
            continue;
        }
        k->obj = (DWORD)obj;
        register_obj(board, k, 0);
        colLvl = *(DWORD*)((char*)obj + OBJ_COL);
        k->col = colLvl;
        if (!IsBadReadPtr((void*)(colLvl + 0x08), 4)) {
            colMW = *(DWORD*)(colLvl + 0x08);
            k->colMW = colMW;
            k->colN = save_mw_rows(colMW, k->colRow, k->colNat);
        }
        k->summoned = 1;
        log_line("SUMMONED board=0x%X ref=%s key=%c pos=(%.1f,%.1f,%.1f) obj=0x%X meshRows=%d colRows=%d",
                 board, k->refName, k->kc, k->x, k->y, k->z, k->obj, k->meshN, k->colN);
    }
}

/* Heal pass: verify the 4 regs; re-append missing until all present. */
static void heal_pass(DWORD board) {
    int s;
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        int m1, m2, m3, m4;
        DWORD mainCol, lvl, mdb;
        if (!k->used || !k->summoned || k->healed) continue;
        if (IsBadReadPtr((void*)k->obj, OBJ_COL + 4)) continue;
        m1 = list_contains(board + BOARD_2578, k->obj);
        m2 = list_contains(board + BOARD_CD4, k->obj);
        mainCol = 0; mdb = 0;
        if (!IsBadReadPtr((void*)(board + BOARD_8B0), 4)) {
            mainCol = *(DWORD*)(board + BOARD_8B0);
            if (mainCol && IsBadReadPtr((void*)mainCol, 0x30)) mainCol = 0;
        }
        if (!IsBadReadPtr((void*)(board + BOARD_8AC), 4)) {
            lvl = *(DWORD*)(board + BOARD_8AC);
            if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
                mdb = *(DWORD*)(lvl + 0x480);
                if (mdb && IsBadReadPtr((void*)mdb, 0x30)) mdb = 0;
            }
        }
        m3 = mainCol ? list_contains(mainCol + 0x18, k->col) : -1;
        m4 = mdb ? list_contains(mdb + 0x1C, k->obj) : -1;
        if (m1 == 1 && m2 == 1 && (m3 != 0) && (m4 != 0)) {
            k->healed = 1;
            log_line("HEALED board=0x%X ref=%s obj=0x%X (all regs present)",
                     board, k->refName, k->obj);
            continue;
        }
        if (m1 == -1 && m2 == -1 && m3 == -1 && m4 == -1) continue;
        register_obj(board, k, 1);
        k->reappends++;
        if (k->reappends <= 3)
            log_line("REAPPEND board=0x%X ref=%s n=%d m1=%d m2=%d m3=%d m4=%d",
                     board, k->refName, k->reappends, m1, m2, m3, m4);
    }
}

/* Power pass: pause/quit-gated hold=E recolor + edge logs. */
static void power_pass(DWORD board) {
    int s;
    DWORD app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;
    if (*((BYTE*)board + BOARD_PAUSED)) return;
    for (s = 0; s < g_nkeys; s++) {
        KeySlot *k = &g_keys[s];
        int held;
        if (!k->used || !k->summoned) continue;
        held = (GetAsyncKeyState(k->vk) & 0x8000) != 0;
        if (held != k->heldPrev) {
            k->heldPrev = held;
            log_line("POWER %s board=0x%X ref=%s key=%c",
                     held ? "ON" : "OFF", board, k->refName, k->kc);
        }
        if (held && !k->powered) { power_slot(k); k->powered = 1; }
        else if (!held && k->powered) { restore_slot(k); k->powered = 0; }
    }
}

static void poll_once(void) {
    DWORD b = get_board();
    if (b != g_lastBoard) {
        if (g_lastBoard) cleanup_spawns(g_lastBoard);
        else reset_slots();
        g_lastBoard = b;
        if (!b) { log_line("menu/no-board"); return; }
    }
    if (!b) return;
    read_power_cfg(0);
    if (!g_scanDone) scan_pass(b);
    else { summon_pass(b); heal_pass(b); }
    power_pass(b);
}

static DWORD WINAPI mod_thread(LPVOID p) {
    (void)p;
    Sleep(2500);
    load_real_bass();
    log_line("INIT hub_keypress v05 (v04 summon + heal + E-power)");
    for (;;) { poll_once(); Sleep(50); }
    return 0;
}

static void init_paths(void) {
    HMODULE hSelf = NULL;
    char dir[MAX_PATH] = {0};
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
        | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&init_paths, &hSelf);
    GetModuleFileNameA(hSelf, dir, MAX_PATH);
    {
        char *p = strrchr(dir, '\\');
        if (p) *(p+1) = 0;
    }
    strcpy(g_log, dir); strcat(g_log, "medalring.log");
    strcpy(g_pcfg, dir); strcat(g_pcfg, "keypress.txt");
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID r) {
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        init_paths();
        set_power_defaults();
        CreateThread(NULL, 0, mod_thread, NULL, 0, NULL);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_shutdown = 1;
    }
    return TRUE;
}
