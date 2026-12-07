/*
 * medal_ring.cpp — HB+ port of the bass-proxy medalring mod (RodentRacer).
 *
 * The original (mods/Rodent_Mods/_WIP medalring) stays as is.
 *
 * MEDALRING(X,Y) S1 objects spawn one solid, collidable MetalRing sphere
 * each, tinted from medalring.txt:
 * - S1 ref points named MEDALRING(X,Y) are scanned on every board load.
 * - (X,Y) is a direct lookup key into the config (X,Y=value 0-5, missing=0).
 * - value selects one of 6 color slots [Color0]..[Color5], each with full
 *   material spectrum: Diffuse/Ambient/Specular/Emissive RGBA + Power.
 * - Each ring spawns MetalRing.MESHWORLD via Fallout_ctor 0x43BBC0 + 4
 *   AthenaList registrations, tinted per-instance.
 * - Config is read once per board load (no mid-level reload).
 *
 * HB+ changes vs the bass version:
 * - No BASS proxy, no threads, no DllMain work: board-change detection
 *   runs from onGameUpdate polling (App+0x220 -> +0x0C board compare).
 * - No CRT: config file I/O is Win32 (CreateFileA/ReadFile/WriteFile)
 *   with hand-rolled int/float parsers; logging is wsprintfA int-only
 *   (%d/%s/%x — no floats anywhere near the logger).
 * - No bus notes: standalone, no Publishes/Listens-to (see README).
 *
 * Files (game dir, next to the(loader-visible DLL):
 *   medalring.txt       variables + 6 color definitions (auto-created)
 *   medalring.log       diagnostics (INIT line + per-board scan/spawns)
 *   Levels\MetalRing.MESHWORLD source sphere (copy the shipped file
 *   into the game's Levels/ folder).
 */
#include "nocrt.h"
#include "HamsterballAPI.h"

/* ---- exe addresses / offsets (medalring.c) ---- */
#define APP_PTR_VAL             0x005341E0
#define APP_PROFILE             0x220
#define PROFILE_BOARD           0x0C
#define APP_GFX                 0x174
#define APP_QUIT_FLAG           0x159
#define BOARD_8AC               0x8AC
#define BOARD_8B0               0x8B0
#define BOARD_CD4               0xCD4
#define BOARD_2578              0x2578
#define MW_S1_COUNT             0x898
#define MW_S1_ARRAY             0xCA0

typedef void* (__cdecl *operator_new_t)(unsigned int);
typedef void* (__attribute__((thiscall)) *meshworld_ctor_t)(void* mem, void* gfx, const char* path);
typedef void* (__attribute__((thiscall)) *fallout_ctor_t)(void* mem, void* board, float x, float y, float z, void* mesh);
typedef void (__attribute__((thiscall)) *athena_append_t)(void* list, int item);
typedef void (__attribute__((thiscall)) *obj_dtor_t)(void* obj);

static operator_new_t   pfn_new     = (operator_new_t)0x004BA57B;
static meshworld_ctor_t pfn_mesh    = (meshworld_ctor_t)0x00461510;
static fallout_ctor_t   pfn_fallout = (fallout_ctor_t)0x0043BBC0;
static athena_append_t  pfn_append  = (athena_append_t)0x00453810;

/* ---- config ---- */
#define MAX_VARS   128
#define MAX_SPAWNS 64
typedef struct { int x, y, val; } VarEntry;
typedef struct { float dr,dg,db,da, ar,ag,ab,aa, sr,sg,sb,sa, er,eg,eb,ea, power; } RingColor;

static char g_cfgPath[260] = {0};
static char g_logPath[260] = {0};
static int g_pathsReady = 0;
static int g_installed = 0;
static void* g_api = NULL;

static VarEntry g_vars[MAX_VARS];
static int g_nvars = 0;
static RingColor g_colors[6];
static int g_lastBoard = 0;
static void* g_spawned[MAX_SPAWNS];
static int g_nspawned = 0;

static void wlog(const char *msg, int len)
{
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "medalring.log",
        FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

static void init_paths(void)
{
    HMODULE hSelf = NULL;
    char dir[260] = {0};
    char *p;
    if (g_pathsReady) return;
    g_pathsReady = 1;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
        | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&init_paths, &hSelf);
    GetModuleFileNameA(hSelf, dir, 260);
    p = dir;
    {
        char *last = NULL, *q = dir;
        while (*q) { if (*q == '\\') last = q; q++; }
        p = last;
    }
    if (p) *(p + 1) = 0;
    else { dir[0] = 0; }
    {
        int i = 0;
        while (dir[i] && i < 240) { g_cfgPath[i] = dir[i]; g_logPath[i] = dir[i]; i++; }
        g_cfgPath[i] = 0; g_logPath[i] = 0;
        {
            const char *cn = "medalring.txt";
            const char *ln = "medalring.log";
            int j = 0;
            while (cn[j] && i + j < 259) g_cfgPath[i + j] = cn[j], j++;
            g_cfgPath[i + j] = 0;
            j = 0;
            while (ln[j] && i + j < 259) g_logPath[i + j] = ln[j], j++;
            g_logPath[i + j] = 0;
        }
    }
}

static void one_shot_install(void)
{
    char lbuf[560];
    int n;
    if (g_installed) return;
    g_installed = 1;
    init_paths();
    n = wsprintfA(lbuf, "INIT log=%s cfg=%s\r\n", g_logPath, g_cfgPath);
    if (n > 0) wlog(lbuf, n);
}

/* ---- tiny parsers (no CRT) ---- */
static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int is_digit(char c) { return c >= '0' && c <= '9'; }
static char to_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static int ci_eq_n(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (to_lower(a[i]) != to_lower(b[i]) || a[i] == 0) return 0;
    return 1;
}

static void skip_ws(const char **p)
{
    while (is_space(**p)) (*p)++;
}

/* *pp advanced past the int. Returns 1 if >= 1 digit seen. */
static int parse_int(const char **pp, int *out)
{
    const char *p = *pp;
    int neg = 0, v = 0, nd = 0;
    skip_ws(&p);
    if (*p == '-' || *p == '+') { neg = (*p == '-'); p++; }
    while (is_digit(*p)) { v = v * 10 + (*p - '0'); p++; nd++; }
    if (!nd) return 0;
    *pp = p;
    *out = neg ? -v : v;
    return 1;
}

/* *pp advanced past the float. Returns 1 if any digit seen. */
static int parse_float(const char **pp, float *out)
{
    const char *p = *pp;
    int neg = 0, nd = 0;
    float v = 0.0f, div = 1.0f;
    skip_ws(&p);
    if (*p == '-' || *p == '+') { neg = (*p == '-'); p++; }
    while (is_digit(*p)) { v = v * 10.0f + (float)(*p - '0'); p++; nd++; }
    if (*p == '.') {
        p++;
        while (is_digit(*p)) { v = v * 10.0f + (float)(*p - '0'); div *= 10.0f; p++; nd++; }
    }
    if (!nd) return 0;
    *pp = p;
    *out = neg ? -(v / div) : (v / div);
    return 1;
}

static int parse_rgba(const char *v, float *r, float *g, float *b, float *a)
{
    const char *p = v;
    if (!parse_float(&p, r)) return 0;
    skip_ws(&p); if (*p != ',') return 0; p++;
    if (!parse_float(&p, g)) return 0;
    skip_ws(&p); if (*p != ',') return 0; p++;
    if (!parse_float(&p, b)) return 0;
    skip_ws(&p); if (*p != ',') return 0; p++;
    if (!parse_float(&p, a)) return 0;
    return 1;
}

static char *trim(char *s)
{
    char *e;
    while (is_space(*s)) s++;
    e = s;
    while (*e) e++;
    while (e > s && is_space(e[-1])) *--e = 0;
    return s;
}

static void set_defaults(void)
{
    g_nvars = 0;
    /* 0 black */       g_colors[0].dr=0; g_colors[0].dg=0; g_colors[0].db=0; g_colors[0].da=1;
                        g_colors[0].ar=0; g_colors[0].ag=0; g_colors[0].ab=0; g_colors[0].aa=1;
                        g_colors[0].sr=0.2f; g_colors[0].sg=0.2f; g_colors[0].sb=0.2f; g_colors[0].sa=1;
                        g_colors[0].er=0; g_colors[0].eg=0; g_colors[0].eb=0; g_colors[0].ea=1;
                        g_colors[0].power=10;
    /* 1 bronze */      g_colors[1].dr=0.804f; g_colors[1].dg=0.498f; g_colors[1].db=0.196f; g_colors[1].da=1;
                        g_colors[1].ar=0.804f; g_colors[1].ag=0.498f; g_colors[1].ab=0.196f; g_colors[1].aa=1;
                        g_colors[1].sr=0.6f; g_colors[1].sg=0.6f; g_colors[1].sb=0.6f; g_colors[1].sa=1;
                        g_colors[1].er=0; g_colors[1].eg=0; g_colors[1].eb=0; g_colors[1].ea=1;
                        g_colors[1].power=20;
    /* 2 silver */      g_colors[2].dr=0.75f; g_colors[2].dg=0.75f; g_colors[2].db=0.75f; g_colors[2].da=1;
                        g_colors[2].ar=0.75f; g_colors[2].ag=0.75f; g_colors[2].ab=0.75f; g_colors[2].aa=1;
                        g_colors[2].sr=0.9f; g_colors[2].sg=0.9f; g_colors[2].sb=0.9f; g_colors[2].sa=1;
                        g_colors[2].er=0; g_colors[2].eg=0; g_colors[2].eb=0; g_colors[2].ea=1;
                        g_colors[2].power=30;
    /* 3 gold */        g_colors[3].dr=1; g_colors[3].dg=0.843f; g_colors[3].db=0; g_colors[3].da=1;
                        g_colors[3].ar=1; g_colors[3].ag=0.843f; g_colors[3].ab=0; g_colors[3].aa=1;
                        g_colors[3].sr=1; g_colors[3].sg=1; g_colors[3].sb=1; g_colors[3].sa=1;
                        g_colors[3].er=0; g_colors[3].eg=0; g_colors[3].eb=0; g_colors[3].ea=1;
                        g_colors[3].power=30;
    /* 4 white */       g_colors[4].dr=1; g_colors[4].dg=1; g_colors[4].db=1; g_colors[4].da=1;
                        g_colors[4].ar=1; g_colors[4].ag=1; g_colors[4].ab=1; g_colors[4].aa=1;
                        g_colors[4].sr=0.5f; g_colors[4].sg=0.5f; g_colors[4].sb=0.5f; g_colors[4].sa=1;
                        g_colors[4].er=0; g_colors[4].eg=0; g_colors[4].eb=0; g_colors[4].ea=1;
                        g_colors[4].power=10;
    /* 5 cyan */        g_colors[5].dr=0; g_colors[5].dg=0.9f; g_colors[5].db=1; g_colors[5].da=1;
                        g_colors[5].ar=0; g_colors[5].ag=0.9f; g_colors[5].ab=1; g_colors[5].aa=1;
                        g_colors[5].sr=0.7f; g_colors[5].sg=0.7f; g_colors[5].sb=0.7f; g_colors[5].sa=1;
                        g_colors[5].er=0; g_colors[5].eg=0; g_colors[5].eb=0; g_colors[5].ea=1;
                        g_colors[5].power=20;
}

/* Default file text (floats as literals — no float formatting needed). */
static const char kDefaultCfg[] =
    "# medalring.txt \xe2\x80\x94 MEDALRING(X,Y) variables + full material spectrum\n"
    "# Variables: X,Y = value 0-5 (missing key defaults to 0)\n"
    "# Colors: Diffuse/Ambient/Specular/Emissive are R,G,B,A floats 0-1; Power is float\n"
    "# This file is read ONCE per board load. Edit + re-enter level to apply.\n"
    "\n"
    "0,0=0\n1,0=1\n2,0=2\n3,0=3\n4,0=4\n5,0=5\n\n"
    "[Color0]  # black\n"
    "Diffuse=0.000,0.000,0.000,1.000\nAmbient=0.000,0.000,0.000,1.000\n"
    "Specular=0.200,0.200,0.200,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=10.0\n\n"
    "[Color1]  # bronze\n"
    "Diffuse=0.804,0.498,0.196,1.000\nAmbient=0.804,0.498,0.196,1.000\n"
    "Specular=0.600,0.600,0.600,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=20.0\n\n"
    "[Color2]  # silver\n"
    "Diffuse=0.750,0.750,0.750,1.000\nAmbient=0.750,0.750,0.750,1.000\n"
    "Specular=0.900,0.900,0.900,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=30.0\n\n"
    "[Color3]  # gold\n"
    "Diffuse=1.000,0.843,0.000,1.000\nAmbient=1.000,0.843,0.000,1.000\n"
    "Specular=1.000,1.000,1.000,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=30.0\n\n"
    "[Color4]  # white\n"
    "Diffuse=1.000,1.000,1.000,1.000\nAmbient=1.000,1.000,1.000,1.000\n"
    "Specular=0.500,0.500,0.500,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=10.0\n\n"
    "[Color5]  # cyan\n"
    "Diffuse=0.000,0.900,1.000,1.000\nAmbient=0.000,0.900,1.000,1.000\n"
    "Specular=0.700,0.700,0.700,1.000\nEmissive=0.000,0.000,0.000,1.000\nPower=20.0\n";

static void write_default_cfg(void)
{
    HANDLE h = CreateFileA(g_cfgPath, GENERIC_WRITE, FILE_SHARE_READ, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    {
        DWORD w = 0, len = 0;
        while (kDefaultCfg[len]) len++;
        WriteFile(h, kDefaultCfg, len, &w, NULL);
    }
    CloseHandle(h);
}

static void read_config(void)
{
    HANDLE h;
    DWORD size, rd = 0;
    static char buf[8192];
    char *line, *next;
    int cur = -1;
    set_defaults();
    h = CreateFileA(g_cfgPath, GENERIC_READ, FILE_SHARE_READ, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        write_default_cfg();
        wlog("cfg: no file, wrote defaults\r\n", 29);
        return;
    }
    size = GetFileSize(h, NULL);
    if (size == 0xFFFFFFFFu) size = 0;
    if (size > 8000) size = 8000;
    if (size > 0) ReadFile(h, buf, size, &rd, NULL);
    CloseHandle(h);
    if (rd > 8000) rd = 8000;
    buf[rd] = 0;
    line = buf;
    while (*line) {
        next = line;
        while (*next && *next != '\r' && *next != '\n') next++;
        if (*next) { *next = 0; next++; while (*next == '\r' || *next == '\n') next++; }
        {
            char *s = trim(line);
            if (*s && *s != '#' && *s != ';') {
                if (*s == '[') {
                    const char *p = s + 1;
                    int n = -1;
                    skip_ws(&p);
                    if (ci_eq_n(p, "Color", 5)) {
                        p += 5;
                        if (parse_int(&p, &n)) {
                            skip_ws(&p);
                            if (*p != ']') n = -1;
                        } else n = -1;
                    }
                    cur = (n >= 0 && n < 6) ? n : -1;
                } else {
                    char *eq = s;
                    while (*eq && *eq != '=') eq++;
                    if (*eq == '=') {
                        *eq = 0;
                        {
                            char *k = trim(s), *v = trim(eq + 1);
                            if (cur >= 0) {
                                RingColor *c = &g_colors[cur];
                                float r, g2, b, a, fp;
                                if (ci_eq_n(k, "Diffuse", 7) && parse_rgba(v, &r, &g2, &b, &a)) {
                                    c->dr=r; c->dg=g2; c->db=b; c->da=a;
                                } else if (ci_eq_n(k, "Ambient", 7) && parse_rgba(v, &r, &g2, &b, &a)) {
                                    c->ar=r; c->ag=g2; c->ab=b; c->aa=a;
                                } else if (ci_eq_n(k, "Specular", 8) && parse_rgba(v, &r, &g2, &b, &a)) {
                                    c->sr=r; c->sg=g2; c->sb=b; c->sa=a;
                                } else if (ci_eq_n(k, "Emissive", 8) && parse_rgba(v, &r, &g2, &b, &a)) {
                                    c->er=r; c->eg=g2; c->eb=b; c->ea=a;
                                } else if (ci_eq_n(k, "Power", 5)) {
                                    const char *pv = v;
                                    if (parse_float(&pv, &fp)) c->power = fp;
                                }
                            } else {
                                const char *kp = k;
                                int x = 0, y = 0, val = 0;
                                if (parse_int(&kp, &x)) {
                                    skip_ws(&kp);
                                    if (*kp == ',') {
                                        kp++;
                                        if (parse_int(&kp, &y)) {
                                            skip_ws(&kp);
                                            if (*kp == 0) {
                                                const char *vp = v;
                                                if (parse_int(&vp, &val)) {
                                                    skip_ws(&vp);
                                                    if (*vp == 0) {
                                                        if (val < 0) val = 0;
                                                        if (val > 5) val = 5;
                                                        if (g_nvars < MAX_VARS) {
                                                            g_vars[g_nvars].x = x;
                                                            g_vars[g_nvars].y = y;
                                                            g_vars[g_nvars].val = val;
                                                            g_nvars++;
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        line = next;
    }
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "cfg: read %d vars\r\n", g_nvars);
        wlog(lbuf, n);
    }
}

static int lookup_var(int x, int y)
{
    int i;
    for (i = 0; i < g_nvars; i++)
        if (g_vars[i].x == x && g_vars[i].y == y) return g_vars[i].val;
    return 0;
}

/* Tint a MeshWorld's material array (MeshWorld+0x24 count, +0x28 array,
 * 0x50 stride). Layout: +0x04 diffuse RGBA, +0x14 ambient RGBA,
 * +0x24 specular RGBA, +0x34 emissive RGBA, +0x44 power. */
static int tint_materials(int meshLevel, RingColor *c)
{
    int n = 0;
    if (!meshLevel || IsBadReadPtr((void*)meshLevel, 0x10)) return 0;
    {
        int mw = *(int*)(meshLevel + 0x08);
        int cnt;
        int arr, i;
        if (!mw || IsBadReadPtr((void*)mw, 0x30)) return 0;
        cnt = *(int*)(mw + 0x24);
        arr = *(int*)(mw + 0x28);
        if (cnt <= 0 || cnt > 256 || !arr || IsBadReadPtr((void*)arr, 0x50)) return 0;
        for (i = 0; i < cnt; i++) {
            int m = (int)((unsigned int)arr + (unsigned int)i * 0x50);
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

static int get_app_raw(void)
{
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void*)app, 0x600)) return 0;
    return app;
}

static int profile_board(int app)
{
    int profile, board;
    if (IsBadReadPtr((void*)(app + APP_PROFILE), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE);
    if (!valid_ptr(profile) || IsBadReadPtr((void*)profile, 0x60)) return 0;
    if (IsBadReadPtr((void*)(profile + PROFILE_BOARD), 4)) return 0;
    board = *(int*)((char*)profile + PROFILE_BOARD);
    if (!valid_ptr(board) || IsBadReadPtr((void*)board, 0x4000)) return 0;
    return board;
}

static void cleanup_spawns(int newBoard)
{
    int i;
    (void)newBoard;
    for (i = 0; i < g_nspawned; i++) {
        void *o = g_spawned[i];
        if (!o) continue;
        {
            /* only destroy objects owned by the OLD board */
            int owner = *(int*)((char*)o + 0x10D0);
            if (owner != g_lastBoard) { g_spawned[i] = NULL; continue; }
            {
                int vt = *(int*)o;
                if (vt && !IsBadReadPtr((void*)vt, 0xC0)) {
                    obj_dtor_t d = *(obj_dtor_t*)(vt + 0x2C * 4);
                    if (d) {
                        MEMORY_BASIC_INFORMATION mbi;
                        if (VirtualQuery((void*)d, &mbi, sizeof(mbi)) &&
                            (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
                             PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
                            d(o);
                        }
                    }
                }
            }
        }
        g_spawned[i] = NULL;
    }
    g_nspawned = 0;
}

/* Scene/level reset: the board is going away, so forget pointers
 * WITHOUT calling dtors (board teardown owns them now). */
static void forget_spawns(void)
{
    int i;
    for (i = 0; i < MAX_SPAWNS; i++) g_spawned[i] = NULL;
    g_nspawned = 0;
    g_lastBoard = 0;
}

static void process_board(int board)
{
    int level = 0, mwData = 0;
    int s1Count = 0, s1Array = 0;
    int gfx = 0;
    int found = 0, i;
    char lbuf[128];
    int n;
    read_config();
    if (IsBadReadPtr((void*)(board + BOARD_8AC), 4)) {
        n = wsprintfA(lbuf, "scan: no level (board=0x%08X)\r\n", (unsigned)board);
        wlog(lbuf, n);
        return;
    }
    level = *(int*)((char*)board + BOARD_8AC);
    if (!level || IsBadReadPtr((void*)level, 0x1000)) {
        n = wsprintfA(lbuf, "scan: no level (board=0x%08X)\r\n", (unsigned)board);
        wlog(lbuf, n);
        return;
    }
    if (IsBadReadPtr((void*)(level + 0x480), 4)) {
        n = wsprintfA(lbuf, "scan: no mw (board=0x%08X lvl=0x%08X)\r\n",
            (unsigned)board, (unsigned)level);
        wlog(lbuf, n);
        return;
    }
    mwData = *(int*)((char*)level + 0x480);
    if (!mwData || IsBadReadPtr((void*)mwData, 0x1000)) {
        n = wsprintfA(lbuf, "scan: no mw (board=0x%08X lvl=0x%08X)\r\n",
            (unsigned)board, (unsigned)level);
        wlog(lbuf, n);
        return;
    }
    if (!IsBadReadPtr((void*)(mwData + MW_S1_COUNT), 4))
        s1Count = *(int*)((char*)mwData + MW_S1_COUNT);
    if (!IsBadReadPtr((void*)(mwData + MW_S1_ARRAY), 4))
        s1Array = *(int*)((char*)mwData + MW_S1_ARRAY);
    n = wsprintfA(lbuf, "scan: board=0x%08X lvl=0x%08X mw=0x%08X s1=%d\r\n",
        (unsigned)board, (unsigned)level, (unsigned)mwData, s1Count);
    wlog(lbuf, n);
    if (s1Count <= 0 || s1Count > 2000 || !s1Array) {
        wlog("scan: no s1 refs\r\n", 18);
        return;
    }
    if (IsBadReadPtr((void*)s1Array, (unsigned)s1Count * 4)) {
        wlog("scan: bad s1 array\r\n", 20);
        return;
    }
    {
        int app = get_app_raw();
        if (app && !IsBadReadPtr((void*)app, 0x200)) {
            gfx = *(int*)((char*)app + APP_GFX);
            if (!gfx || IsBadReadPtr((void*)gfx, 4)) gfx = 0;
        }
    }
    if (!gfx) {
        wlog("scan: no gfx, abort\r\n", 21);
        return;
    }
    for (i = 0; i < s1Count && g_nspawned < MAX_SPAWNS; i++) {
        int entry = *(int*)((char*)s1Array + i * 4);
        char *name;
        float x = 0, y = 0, z = 0;
        const char *p;
        int rx = 0, ry = 0;
        RingColor *c;
        void *meshMem = NULL, *mesh = NULL, *objMem = NULL, *obj = NULL;
        int tinted = 0;
        if (!entry) continue;
        if (IsBadReadPtr((void*)entry, 28)) continue;
        name = *(char**)entry;
        if (!name) continue;
        if (IsBadReadPtr(name, 64)) continue;
        x = *(float*)(entry + 4); y = *(float*)(entry + 8); z = *(float*)(entry + 12);
        if (!ci_eq_n(name, "MEDALRING(", 10)) continue;
        p = name + 10;
        {
            int ok = 0;
            skip_ws(&p);
            if (parse_int(&p, &rx)) {
                skip_ws(&p);
                if (*p == ',') {
                    p++;
                    if (parse_int(&p, &ry)) {
                        skip_ws(&p);
                        if (*p == ')') ok = 1;
                    }
                }
            }
            if (!ok) {
                char nb[48];
                int k = 0;
                while (k < 47 && name[k]) { nb[k] = name[k]; k++; }
                nb[k] = 0;
                n = wsprintfA(lbuf, "ring: bad name '%s', skip\r\n", nb);
                wlog(lbuf, n);
                continue;
            }
        }
        {
            int val = lookup_var(rx, ry);
            c = &g_colors[val];
            found++;
            meshMem = pfn_new(0x10D0);
            if (!meshMem) {
                n = wsprintfA(lbuf, "ring(%d,%d): out of mem (mesh)\r\n", rx, ry);
                wlog(lbuf, n);
                continue;
            }
            mesh = pfn_mesh(meshMem, (void*)gfx, "Levels\\MetalRing");
            if (!mesh) {
                n = wsprintfA(lbuf, "ring(%d,%d): mesh load FAIL\r\n", rx, ry);
                wlog(lbuf, n);
                continue;
            }
            tinted = tint_materials((int)mesh, c);
            objMem = pfn_new(0x10E8);
            if (!objMem) {
                n = wsprintfA(lbuf, "ring(%d,%d): out of mem (obj)\r\n", rx, ry);
                wlog(lbuf, n);
                continue;
            }
            obj = pfn_fallout(objMem, (void*)board, x, y, z, mesh);
            if (!obj) {
                n = wsprintfA(lbuf, "ring(%d,%d): spawn FAIL at (%d,%d,%d)\r\n",
                    rx, ry, (int)x, (int)y, (int)z);
                wlog(lbuf, n);
                continue;
            }
            pfn_append((void*)(board + BOARD_2578), (int)obj);
            pfn_append((void*)(board + BOARD_CD4), (int)obj);
            {
                int col = *(int*)((char*)obj + 0x10D4);
                int mainCol = 0;
                if (!IsBadReadPtr((void*)(board + BOARD_8B0), 4))
                    mainCol = *(int*)((char*)board + BOARD_8B0);
                if (col && mainCol && !IsBadReadPtr((void*)mainCol, 0x30))
                    pfn_append((void*)(mainCol + 0x18), col);
            }
            {
                int lvl = 0;
                if (!IsBadReadPtr((void*)(board + BOARD_8AC), 4))
                    lvl = *(int*)((char*)board + BOARD_8AC);
                if (lvl && !IsBadReadPtr((void*)lvl, 0x500)) {
                    int mdb = *(int*)((char*)lvl + 0x480);
                    if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                        pfn_append((void*)(mdb + 0x1C), (int)obj);
                }
            }
            /* best-effort: tint the spawned copy too (clone may own its materials) */
            {
                int colLvl = 0;
                if (!IsBadReadPtr((void*)((char*)obj + 0x10D4), 4))
                    colLvl = *(int*)((char*)obj + 0x10D4);
                if (colLvl && !IsBadReadPtr((void*)colLvl, 0x500)) {
                    int cmw = *(int*)(colLvl + 0x08);
                    if (cmw && !IsBadReadPtr((void*)cmw, 0x30)) {
                        int ccnt = *(int*)(cmw + 0x24);
                        int carr = *(int*)(cmw + 0x28);
                        if (ccnt > 0 && ccnt <= 256 && carr && !IsBadReadPtr((void*)carr, 0x50)) {
                            int k;
                            for (k = 0; k < ccnt; k++) {
                                int m = (int)((unsigned int)carr + (unsigned int)k * 0x50);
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
            n = wsprintfA(lbuf, "ring(%d,%d)=%d at (%d,%d,%d) obj=0x%08X mats=%d\r\n",
                rx, ry, val, (int)x, (int)y, (int)z, (unsigned)obj, tinted);
            wlog(lbuf, n);
        }
    }
    n = wsprintfA(lbuf, "scan done: %d MEDALRING refs, %d spawned\r\n", found, g_nspawned);
    wlog(lbuf, n);
}

/* ---- mod vtable ---- */

static void* __thiscall mr_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Medal Ring"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
}

static void __thiscall game_update_impl(void*) {
    int app, board;
    if (!g_api) return;
    one_shot_install();
    app = get_app_raw();
    if (!app) return;
    if (!IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1) &&
        *((unsigned char*)((char*)app + APP_QUIT_FLAG))) return;
    board = profile_board(app);
    if (board != g_lastBoard) {
        cleanup_spawns(board);
        g_lastBoard = board;
        if (board) process_board(board);
        else wlog("menu/no-board\r\n", 16);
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
static void __thiscall scene_end_impl(void*) { forget_spawns(); }
static void __thiscall level_start_impl(void*) { forget_spawns(); }

static void* g_vtable[17] = {
    (void*)mr_dtor,            // [0]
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
