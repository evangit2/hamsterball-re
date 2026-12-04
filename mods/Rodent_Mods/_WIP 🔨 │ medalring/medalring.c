/* medalring.c — BASS.dll proxy mod
 *
 * MEDALRING(X,Y) S1 objects change color based on variables in medalring.txt.
 * - S1 ref points named MEDALRING(X,Y) are scanned on every board load.
 * - (X,Y) is a direct lookup key into [Variables] (X,Y=value 0-5, missing=0).
 * - value selects one of 6 color slots [Color0]..[Color5], each with full
 *   material spectrum: Diffuse/Ambient/Specular/Emissive RGBA + Power.
 * - Each ring spawns a MetalRing.MESHWORLD sphere (solid + collidable) via
 *   Fallout_ctor 0x43BBC0 + 4 AthenaList registrations, tinted per-instance.
 * - Config is read once per board load (no mid-level reload).
 *
 * Files (next to bass.dll in game dir):
 *   medalring.txt       variables + 6 color definitions (auto-created)
 *   medalring.log       diagnostics (INIT line + per-board scan/spawns)
 *   MetalRing.MESHWORLD source sphere must be at Levels\MetalRing.MESHWORLD
 *   (copy the shipped file into the game's Levels/ folder).
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll medalring.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static void load_real_bass(void);

/* ══════════ BASS proxy ══════════ */
static HMODULE g_hRealBass = NULL;
typedef int  (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (!real_BASS_ChannelSetAttributes) load_real_bass();
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d);
    return 1;
}
typedef int  (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
static BASS_MusicPlayEx_t real_BASS_MusicPlayEx = NULL;
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (!real_BASS_MusicPlayEx) load_real_bass();
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c);
    return 1;
}
typedef int  (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
static BASS_SetConfig_t real_BASS_SetConfig = NULL;
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (!real_BASS_SetConfig) load_real_bass();
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}
typedef int  (__stdcall *BASS_Init_t)(int, DWORD, DWORD, HWND, void*);
static BASS_Init_t real_BASS_Init = NULL;
__declspec(dllexport) int __stdcall BASS_Init(int a, DWORD b, DWORD c, HWND d, void* e) {
    if (!real_BASS_Init) load_real_bass();
    if (real_BASS_Init) return real_BASS_Init(a, b, c, d, e);
    return 1;
}
typedef int  (__stdcall *BASS_Free_t)(void);
static BASS_Free_t real_BASS_Free = NULL;
__declspec(dllexport) int __stdcall BASS_Free(void) {
    if (!real_BASS_Free) load_real_bass();
    if (real_BASS_Free) return real_BASS_Free();
    return 1;
}
typedef int  (__stdcall *BASS_Start_t)(void);
static BASS_Start_t real_BASS_Start = NULL;
__declspec(dllexport) int __stdcall BASS_Start(void) {
    if (!real_BASS_Start) load_real_bass();
    if (real_BASS_Start) return real_BASS_Start();
    return 1;
}
typedef int  (__stdcall *BASS_Stop_t)(void);
static BASS_Stop_t real_BASS_Stop = NULL;
__declspec(dllexport) int __stdcall BASS_Stop(void) {
    if (!real_BASS_Stop) load_real_bass();
    if (real_BASS_Stop) return real_BASS_Stop();
    return 1;
}
typedef int  (__stdcall *BASS_ErrorGetCode_t)(void);
static BASS_ErrorGetCode_t real_BASS_ErrorGetCode = NULL;
__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) {
    if (!real_BASS_ErrorGetCode) load_real_bass();
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}
typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
static BASS_MusicLoad_t real_BASS_MusicLoad = NULL;
__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int a, void* b, DWORD c, DWORD d, DWORD e, DWORD f) {
    if (!real_BASS_MusicLoad) load_real_bass();
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(a, b, c, d, e, f);
    return 0;
}
typedef int  (__stdcall *BASS_ChannelStop_t)(DWORD);
static BASS_ChannelStop_t real_BASS_ChannelStop = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD a) {
    if (!real_BASS_ChannelStop) load_real_bass();
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(a);
    return 1;
}
typedef int  (__stdcall *BASS_ChannelSetAttribute_t)(DWORD, DWORD, float);
static BASS_ChannelSetAttribute_t real_BASS_ChannelSetAttribute = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttribute(DWORD a, DWORD b, float c) {
    if (!real_BASS_ChannelSetAttribute) load_real_bass();
    if (real_BASS_ChannelSetAttribute) return real_BASS_ChannelSetAttribute(a, b, c);
    return 1;
}
__declspec(dllexport) void __stdcall BASS_Pause(void) {}
__declspec(dllexport) void __stdcall BASS_SetVolume(DWORD a) {}
__declspec(dllexport) DWORD __stdcall BASS_GetVolume(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_GetDevice(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_SetDevice(DWORD a) { return 1; }
__declspec(dllexport) void __stdcall BASS_GetInfo(void *a) {}
__declspec(dllexport) int __stdcall BASS_Update(DWORD a) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_StreamCreateFile(void *a, void *b, DWORD c, DWORD d, DWORD e) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleLoad(int a, void *b, DWORD c, DWORD d, DWORD e) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelPlay(DWORD a, BOOL b) { return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelGetAttribute(DWORD a, DWORD b, float *c) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetData(DWORD a, void *b, DWORD c) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetLevel(DWORD a) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelSetPosition(DWORD a, void *b, DWORD c) { return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetPosition(DWORD a, DWORD b) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelIsActive(DWORD a) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelRemoveSync(DWORD a, DWORD b) { return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelSetSync(DWORD a, DWORD b, DWORD c, void *d, void *e) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleCreate(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleGetChannel(DWORD a, BOOL b) { return 0; }

static void load_real_bass(void) {
    if (g_hRealBass) return;
    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (!g_hRealBass) {
        char path[MAX_PATH]; HMODULE hSelf = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
            | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)&load_real_bass, &hSelf);
        GetModuleFileNameA(hSelf, path, MAX_PATH);
        char *p = strrchr(path, '\\');
        if (p) { strcpy(p + 1, "bass_real.dll"); g_hRealBass = LoadLibraryA(path); }
    }
    if (g_hRealBass) {
        #define LOAD(n) real_##n = (n##_t)GetProcAddress(g_hRealBass, #n)
        LOAD(BASS_ChannelSetAttributes); LOAD(BASS_MusicPlayEx);
        LOAD(BASS_SetConfig); LOAD(BASS_Init); LOAD(BASS_Free);
        LOAD(BASS_Start); LOAD(BASS_Stop); LOAD(BASS_ErrorGetCode);
        LOAD(BASS_MusicLoad); LOAD(BASS_ChannelStop); LOAD(BASS_ChannelSetAttribute);
        #undef LOAD
    }
}

/* ══════════ game bindings ══════════ */
#define APP_PTR       0x005341E0
#define APP_PROFILE   0x220
#define PROFILE_BOARD 0x0C
#define APP_GFX       0x174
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

/* ══════════ config ══════════ */
#define MAX_VARS   128
#define MAX_SPAWNS 64
typedef struct { int x, y, val; } VarEntry;
typedef struct { float dr,dg,db,da, ar,ag,ab,aa, sr,sg,sb,sa, er,eg,eb,ea, power; } RingColor;

static char g_cfg[MAX_PATH] = {0};
static char g_log[MAX_PATH] = {0};
static VarEntry g_vars[MAX_VARS];
static int g_nvars = 0;
static RingColor g_colors[6];
static volatile LONG g_shutdown = 0;
static DWORD g_lastBoard = 0;
static void* g_spawned[MAX_SPAWNS];
static int g_nspawned = 0;

static void log_line(const char *fmt, ...) {
    char buf[512]; va_list ap; va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf)-1, fmt, ap); va_end(ap); buf[sizeof(buf)-1]=0;
    FILE *f = fopen(g_log, "a");
    if (f) { fputs(buf, f); fputc('\n', f); fclose(f); }
}

static void set_defaults(void) {
    g_nvars = 0;
    /* 0 black */       g_colors[0]=(RingColor){0,0,0,1, 0,0,0,1, 0.2f,0.2f,0.2f,1, 0,0,0,1, 10};
    /* 1 bronze CD7F32 */ g_colors[1]=(RingColor){0.804f,0.498f,0.196f,1, 0.804f,0.498f,0.196f,1, 0.6f,0.6f,0.6f,1, 0,0,0,1, 20};
    /* 2 silver */      g_colors[2]=(RingColor){0.75f,0.75f,0.75f,1, 0.75f,0.75f,0.75f,1, 0.9f,0.9f,0.9f,1, 0,0,0,1, 30};
    /* 3 gold FFD700 */ g_colors[3]=(RingColor){1,0.843f,0,1, 1,0.843f,0,1, 1,1,1,1, 0,0,0,1, 30};
    /* 4 white */       g_colors[4]=(RingColor){1,1,1,1, 1,1,1,1, 0.5f,0.5f,0.5f,1, 0,0,0,1, 10};
    /* 5 cyan */        g_colors[5]=(RingColor){0,0.9f,1,1, 0,0.9f,1,1, 0.7f,0.7f,0.7f,1, 0,0,0,1, 20};
}

static void write_default_cfg(void) {
    FILE *f = fopen(g_cfg, "w");
    if (!f) return;
    fputs("# medalring.txt — MEDALRING(X,Y) variables + full material spectrum\n", f);
    fputs("# Variables: X,Y = value 0-5 (missing key defaults to 0)\n", f);
    fputs("# Colors: Diffuse/Ambient/Specular/Emissive are R,G,B,A floats 0-1; Power is float\n", f);
    fputs("# This file is read ONCE per board load. Edit + re-enter level to apply.\n\n", f);
    fputs("0,0=0\n1,0=1\n2,0=2\n3,0=3\n4,0=4\n5,0=5\n\n", f);
    const char *names[6] = {"black","bronze","silver","gold","white","cyan"};
    for (int i = 0; i < 6; i++) {
        RingColor *c = &g_colors[i];
        fprintf(f, "[Color%d]  # %s\n", i, names[i]);
        fprintf(f, "Diffuse=%.3f,%.3f,%.3f,%.3f\n", c->dr,c->dg,c->db,c->da);
        fprintf(f, "Ambient=%.3f,%.3f,%.3f,%.3f\n", c->ar,c->ag,c->ab,c->aa);
        fprintf(f, "Specular=%.3f,%.3f,%.3f,%.3f\n", c->sr,c->sg,c->sb,c->sa);
        fprintf(f, "Emissive=%.3f,%.3f,%.3f,%.3f\n", c->er,c->eg,c->eb,c->ea);
        fprintf(f, "Power=%.1f\n\n", c->power);
    }
    fclose(f);
}

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static int parse_rgba(const char *v, float *r,float *g,float *b,float *a) {
    return sscanf(v, "%f , %f , %f , %f", r, g, b, a) == 4;
}

static void read_config(void) {
    set_defaults();
    FILE *f = fopen(g_cfg, "r");
    if (!f) { write_default_cfg(); log_line("cfg: no file, wrote defaults at %s", g_cfg); return; }
    char line[256]; int cur = -1;
    while (fgets(line, sizeof(line), f)) {
        char *s = trim(line);
        if (!*s || *s=='#' || *s==';') continue;
        if (*s=='[') {
            int n = -1;
            if (sscanf(s, "[ Color %d", &n)==1 || sscanf(s, "[Color%d", &n)==1) {
                cur = (n>=0 && n<6) ? n : -1;
            } else cur = -1;
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq+1);
        if (cur >= 0) {
            RingColor *c = &g_colors[cur];
            float r,g2,b,a;
            if (_strnicmp(k,"Diffuse",7)==0 && parse_rgba(v,&r,&g2,&b,&a)) { c->dr=r;c->dg=g2;c->db=b;c->da=a; }
            else if (_strnicmp(k,"Ambient",7)==0 && parse_rgba(v,&r,&g2,&b,&a)) { c->ar=r;c->ag=g2;c->ab=b;c->aa=a; }
            else if (_strnicmp(k,"Specular",8)==0 && parse_rgba(v,&r,&g2,&b,&a)) { c->sr=r;c->sg=g2;c->sb=b;c->sa=a; }
            else if (_strnicmp(k,"Emissive",8)==0 && parse_rgba(v,&r,&g2,&b,&a)) { c->er=r;c->eg=g2;c->eb=b;c->ea=a; }
            else if (_strnicmp(k,"Power",5)==0) { float p; if (sscanf(v,"%f",&p)==1) c->power=p; }
        } else {
            int x,y,val;
            if (sscanf(k,"%d , %d",&x,&y)==2 && sscanf(v,"%d",&val)==1) {
                if (val<0) val=0; if (val>5) val=5;
                if (g_nvars < MAX_VARS) { g_vars[g_nvars].x=x; g_vars[g_nvars].y=y; g_vars[g_nvars].val=val; g_nvars++; }
            }
        }
    }
    fclose(f);
    log_line("cfg: read %d vars from %s", g_nvars, g_cfg);
}

static int lookup_var(int x, int y) {
    for (int i = 0; i < g_nvars; i++)
        if (g_vars[i].x==x && g_vars[i].y==y) return g_vars[i].val;
    return 0;
}

/* Tint a MeshWorld's material array (MeshWorld+0x24 count, +0x28 array, 0x50 stride).
 * Layout: +0x04 diffuse RGBA, +0x14 ambient RGBA, +0x24 specular RGBA,
 * +0x34 emissive RGBA, +0x44 power. Guarded — returns tinted count. */
static int tint_materials(DWORD meshLevel, RingColor *c) {
    int n = 0;
    {
        if (!meshLevel || IsBadReadPtr((void*)meshLevel, 0x10)) return 0;
        DWORD mw = *(DWORD*)(meshLevel + 0x08);
        if (!mw || IsBadReadPtr((void*)mw, 0x30)) return 0;
        int cnt = *(int*)(mw + 0x24);
        DWORD arr = *(DWORD*)(mw + 0x28);
        if (cnt<=0 || cnt>256 || !arr || IsBadReadPtr((void*)arr, 0x50)) return 0;
        for (int i = 0; i < cnt; i++) {
            DWORD m = arr + (DWORD)i*0x50;
            if (IsBadWritePtr((void*)m, 0x50)) break;
            *(float*)(m+0x04)=c->dr; *(float*)(m+0x08)=c->dg; *(float*)(m+0x0C)=c->db; *(float*)(m+0x10)=c->da;
            *(float*)(m+0x14)=c->ar; *(float*)(m+0x18)=c->ag; *(float*)(m+0x1C)=c->ab; *(float*)(m+0x20)=c->aa;
            *(float*)(m+0x24)=c->sr; *(float*)(m+0x28)=c->sg; *(float*)(m+0x2C)=c->sb; *(float*)(m+0x30)=c->sa;
            *(float*)(m+0x34)=c->er; *(float*)(m+0x38)=c->eg; *(float*)(m+0x3C)=c->eb; *(float*)(m+0x40)=c->ea;
            *(float*)(m+0x44)=c->power;
            n++;
        }
    } 
    return n;
}

static DWORD get_board(void) {
    {
        DWORD app = *(DWORD*)APP_PTR;
        if (!app || IsBadReadPtr((void*)app, 0x300)) return 0;
        DWORD prof = *(DWORD*)(app + APP_PROFILE);
        if (!prof || IsBadReadPtr((void*)prof, 0x20)) return 0;
        DWORD board = *(DWORD*)(prof + PROFILE_BOARD);
        if (!board || IsBadReadPtr((void*)board, 0x4000)) return 0;
        return board;
    } 
}

static void cleanup_spawns(DWORD newBoard) {
    for (int i = 0; i < g_nspawned; i++) {
        void *o = g_spawned[i];
        if (!o) continue;
        {
            /* only destroy objects owned by the OLD board */
            DWORD owner = *(DWORD*)((char*)o + 0x10D0);
            if (owner != g_lastBoard) continue;
            DWORD vt = *(DWORD*)o;
            if (!vt || IsBadReadPtr((void*)vt, 0xC0)) continue;
            obj_dtor_t d = *(obj_dtor_t*)(vt + 0x2C*4);
            if (!d) continue;
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery((void*)d, &mbi, sizeof(mbi))) continue;
            if (!(mbi.Protect & (PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))) continue;
            d(o);
        } 
        g_spawned[i] = NULL;
    }
    g_nspawned = 0;
    (void)newBoard;
}

static void process_board(DWORD board) {
    read_config();
    DWORD level = 0, mwData = 0;
    {
        level = *(DWORD*)(board + BOARD_8AC);
        if (!level || IsBadReadPtr((void*)level, 0x1000)) { log_line("scan: no level (board=0x%X)", board); return; }
        mwData = *(DWORD*)(level + 0x480);
        if (!mwData || IsBadReadPtr((void*)mwData, 0x1000)) { log_line("scan: no mw (board=0x%X lvl=0x%X)", board, level); return; }
    } 

    int s1Count = 0; DWORD s1Array = 0;
    {
        s1Count = *(int*)(mwData + MW_S1_COUNT);
        s1Array = *(DWORD*)(mwData + MW_S1_ARRAY);
    } 
    log_line("scan: board=0x%X lvl=0x%X mw=0x%X s1=%d", board, level, mwData, s1Count);
    if (s1Count <= 0 || s1Count > 2000 || !s1Array) { log_line("scan: no s1 refs"); return; }
    { if (IsBadReadPtr((void*)s1Array, (UINT)s1Count*4)) { log_line("scan: bad s1 array"); return; } }
    

    DWORD gfx = 0;
    {
        DWORD app = *(DWORD*)APP_PTR;
        if (app && !IsBadReadPtr((void*)app, 0x200)) {
            gfx = *(DWORD*)(app + APP_GFX);
            if (IsBadReadPtr((void*)gfx, 4)) gfx = 0;
        }
    } 
    if (!gfx) { log_line("scan: no gfx, abort"); return; }

    int found = 0;
    for (int i = 0; i < s1Count && g_nspawned < MAX_SPAWNS; i++) {
        DWORD entry = 0;
        { entry = *(DWORD*)(s1Array + (DWORD)i*4); }
        
        if (!entry) continue;
        { if (IsBadReadPtr((void*)entry, 28)) continue; }
        
        char *name = NULL;
        float x=0,y=0,z=0;
        {
            name = *(char**)entry;
            x = *(float*)(entry+4); y = *(float*)(entry+8); z = *(float*)(entry+12);
        } 
        if (!name) continue;
        { if (IsBadReadPtr(name, 10)) continue; }
        
        if (_strnicmp(name, "MEDALRING(", 10) != 0) continue;
        int rx=0, ry=0;
        /* name format MEDALRING(X,Y) — allow spaces */
        const char *p = name + 10;
        while (*p && isspace((unsigned char)*p)) p++;
        if (sscanf(p, "%d , %d", &rx, &ry) != 2) {
            log_line("ring: bad name '%s', skip", name);
            continue;
        }
        int val = lookup_var(rx, ry);
        RingColor *c = &g_colors[val];
        found++;

        void *meshMem = NULL, *mesh = NULL, *objMem = NULL, *obj = NULL;
        { meshMem = pfn_new(0x10D0); } 
        if (!meshMem) { log_line("ring(%d,%d): out of mem (mesh)", rx, ry); continue; }
        { mesh = pfn_mesh(meshMem, (void*)gfx, "Levels\\MetalRing"); }
        
        if (!mesh) { log_line("ring(%d,%d): mesh load FAIL (is Levels\\MetalRing.MESHWORLD installed?)", rx, ry); continue; }
        int tinted = tint_materials((DWORD)mesh, c);
        { objMem = pfn_new(0x10E8); } 
        if (!objMem) { log_line("ring(%d,%d): out of mem (obj)", rx, ry); continue; }
        { obj = pfn_fallout(objMem, (void*)board, x, y, z, mesh); }
        
        if (!obj) { log_line("ring(%d,%d): spawn FAIL at (%.0f,%.0f,%.0f)", rx, ry, x, y, z); continue; }
        {
            pfn_append((void*)(board + BOARD_2578), (int)obj);
            pfn_append((void*)(board + BOARD_CD4), (int)obj);
            DWORD col = *(DWORD*)((char*)obj + 0x10D4);
            DWORD mainCol = *(DWORD*)(board + BOARD_8B0);
            if (col && mainCol && !IsBadReadPtr((void*)mainCol, 0x30))
                pfn_append((void*)(mainCol + 0x18), (int)col);
            DWORD lvl = *(DWORD*)(board + BOARD_8AC);
            if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
                DWORD mdb = *(DWORD*)((char*)lvl + 0x480);
                if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                    pfn_append((void*)(mdb + 0x1C), (int)obj);
            }
        } 
        /* best-effort: tint the spawned copy too (clone may own its materials) */
        {
            DWORD colLvl = *(DWORD*)((char*)obj + 0x10D4);
            if (colLvl && !IsBadReadPtr((void*)colLvl, 0x500)) {
                DWORD cmw = *(DWORD*)(colLvl + 0x08);
                if (cmw && !IsBadReadPtr((void*)cmw, 0x30)) {
                    int ccnt = *(int*)(cmw + 0x24);
                    DWORD carr = *(DWORD*)(cmw + 0x28);
                    if (ccnt>0 && ccnt<=256 && carr && !IsBadWritePtr((void*)carr, 0x50)) {
                        for (int k = 0; k < ccnt; k++) {
                            DWORD m = carr + (DWORD)k*0x50;
                            if (IsBadWritePtr((void*)m, 0x50)) break;
                            *(float*)(m+0x04)=c->dr; *(float*)(m+0x08)=c->dg; *(float*)(m+0x0C)=c->db; *(float*)(m+0x10)=c->da;
                            *(float*)(m+0x14)=c->ar; *(float*)(m+0x18)=c->ag; *(float*)(m+0x1C)=c->ab; *(float*)(m+0x20)=c->aa;
                            *(float*)(m+0x24)=c->sr; *(float*)(m+0x28)=c->sg; *(float*)(m+0x2C)=c->sb; *(float*)(m+0x30)=c->sa;
                            *(float*)(m+0x34)=c->er; *(float*)(m+0x38)=c->eg; *(float*)(m+0x3C)=c->eb; *(float*)(m+0x40)=c->ea;
                            *(float*)(m+0x44)=c->power;
                        }
                    }
                }
            }
        } 
        g_spawned[g_nspawned++] = obj;
        log_line("ring(%d,%d)=%d spawned at (%.0f,%.0f,%.0f) obj=0x%X mats=%d", rx, ry, val, x, y, z, (DWORD)obj, tinted);
    }
    log_line("scan done: %d MEDALRING refs, %d spawned", found, g_nspawned);
}

static DWORD WINAPI mod_thread(LPVOID p) {
    (void)p;
    Sleep(2500);
    load_real_bass();
    log_line("INIT log=%s cfg=%s", g_log, g_cfg);
    while (!g_shutdown) {
        DWORD b = get_board();
        if (b != g_lastBoard) {
            cleanup_spawns(b);
            g_lastBoard = b;
            if (b) {
                { process_board(b); }
                
            } else {
                log_line("menu/no-board");
            }
        }
        Sleep(150);
    }
    return 0;
}

static void init_paths(void) {
    HMODULE hSelf = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
        | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&init_paths, &hSelf);
    char dir[MAX_PATH] = {0};
    GetModuleFileNameA(hSelf, dir, MAX_PATH);
    char *p = strrchr(dir, '\\');
    if (p) *(p+1) = 0;
    strcpy(g_cfg, dir); strcat(g_cfg, "medalring.txt");
    strcpy(g_log, dir); strcat(g_log, "medalring.log");
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID r) {
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        init_paths();
        set_defaults();
        CreateThread(NULL, 0, mod_thread, NULL, 0, NULL);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_shutdown = 1;
    }
    return TRUE;
}
