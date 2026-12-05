/*
 * bus_pilot.c — HamsterBus v1 pilot: the 8-ball touch/spawn mod split into
 * bus citizens inside one DLL (one bass.dll per game dir forces this for now;
 * the split is logical — no module names another, all talk goes through the
 * bus — so physical DLL-splitting later changes no logic).
 *
 * Citizens:
 *   BROKER   owns the shared block, forwards wiring.txt routes
 *            (touch.touched -> spawn.go, touch.ratio -> spawn.size,
 *             spawn.summoned -> fx.log, ...), rings "sys.race_reset" on
 *            every new board. Reloads wiring.txt on each race enter.
 *   DETECTOR touch hook (0x00406FD1): publishes touch.ratio (LEVEL) +
 *            touch.touched (PULSE). Clears its LEVEL on sys.race_reset.
 *   SPAWNER  8-key DOWN: reads spawn.size/spawn.go, gates, spawns, holds
 *            pinned at frozen angle; UP: native AI on + rings
 *            spawn.summoned. Drops its ball ptr on sys.race_reset.
 *   FX       demo effect proving fan-out: hears fx.log, writes one line.
 *
 * Broadcast needs no route: any mod may poll any "sys.*" bell directly.
 *
 * BUILD:
 *   i686-w64-mingw32-gcc -shared -o bass.dll bus_pilot.c -I. -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -lm
 *   (hambus.h must sit next to this file; copy it along for other mods)
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <math.h>
#include "hambus.h"

/* ═══════════════════════════════════════════════════════════════════════════
 * BASS Proxy Exports — forward all 10 game imports to bass_real.dll
 * ═══════════════════════════════════════════════════════════════════════════ */

static HMODULE g_hRealBass = NULL;

typedef int  (__stdcall *BASS_Init_t)(int, DWORD, DWORD, HWND, void*);
static BASS_Init_t real_BASS_Init = NULL;
__declspec(dllexport) int __stdcall BASS_Init(int a, DWORD b, DWORD c, HWND d, void* e) {
    if (real_BASS_Init) return real_BASS_Init(a, b, c, d, e);
    return 1;
}
typedef int  (__stdcall *BASS_Free_t)(void);
static BASS_Free_t real_BASS_Free = NULL;
__declspec(dllexport) int __stdcall BASS_Free(void) {
    if (real_BASS_Free) return real_BASS_Free();
    return 1;
}
typedef int  (__stdcall *BASS_Start_t)(void);
static BASS_Start_t real_BASS_Start = NULL;
__declspec(dllexport) int __stdcall BASS_Start(void) {
    if (real_BASS_Start) return real_BASS_Start();
    return 1;
}
typedef int  (__stdcall *BASS_Stop_t)(void);
static BASS_Stop_t real_BASS_Stop = NULL;
__declspec(dllexport) int __stdcall BASS_Stop(void) {
    if (real_BASS_Stop) return real_BASS_Stop();
    return 1;
}
typedef int  (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
static BASS_SetConfig_t real_BASS_SetConfig = NULL;
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}
typedef int  (__stdcall *BASS_ErrorGetCode_t)(void);
static BASS_ErrorGetCode_t real_BASS_ErrorGetCode = NULL;
__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) {
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}
typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
static BASS_MusicLoad_t real_BASS_MusicLoad = NULL;
__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int a, void* b, DWORD c, DWORD d, DWORD e, DWORD f) {
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(a, b, c, d, e, f);
    return 0;
}
typedef int  (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
static BASS_MusicPlayEx_t real_BASS_MusicPlayEx = NULL;
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c);
    return 1;
}
typedef int  (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d);
    return 1;
}
typedef int  (__stdcall *BASS_ChannelStop_t)(DWORD);
static BASS_ChannelStop_t real_BASS_ChannelStop = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD a) {
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(a);
    return 1;
}
__declspec(dllexport) void __stdcall BASS_Pause(void) {}
__declspec(dllexport) void __stdcall BASS_SetVolume(DWORD a) { (void)a; }
__declspec(dllexport) DWORD __stdcall BASS_GetVolume(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_GetDevice(void) { return 0; }
__declspec(dllexport) int __stdcall BASS_SetDevice(DWORD a) { (void)a; return 1; }
__declspec(dllexport) void __stdcall BASS_GetInfo(void *a) { (void)a; }
__declspec(dllexport) int __stdcall BASS_Update(DWORD a) { (void)a; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_StreamCreateFile(void *a, void *b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleLoad(int a, void *b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelPlay(DWORD a, BOOL b) { (void)a;(void)b; return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelSetAttribute(DWORD a, DWORD b, float c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelGetAttribute(DWORD a, DWORD b, float *c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetData(DWORD a, void *b, DWORD c) { (void)a;(void)b;(void)c; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetLevel(DWORD a) { (void)a; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelSetPosition(DWORD a, void *b, DWORD c) { (void)a;(void)b;(void)c; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetPosition(DWORD a, DWORD b) { (void)a;(void)b; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelIsActive(DWORD a) { (void)a; return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelRemoveSync(DWORD a, DWORD b) { (void)a;(void)b; return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelSetSync(DWORD a, DWORD b, DWORD c, void *d, void *e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleCreate(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleGetChannel(DWORD a, BOOL b) { (void)a;(void)b; return 0; }

static void load_real_bass(void)
{
    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (g_hRealBass == NULL) {
        char path[MAX_PATH];
        HMODULE hSelf = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                          | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCSTR)&load_real_bass, &hSelf);
        if (hSelf && GetModuleFileNameA(hSelf, path, MAX_PATH)) {
            char *p = strrchr(path, '\\');
            if (p) { strcpy(p + 1, "bass_real.dll"); g_hRealBass = LoadLibraryA(path); }
        }
    }
    if (g_hRealBass) {
        real_BASS_Init                  = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init");
        real_BASS_Free                  = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free");
        real_BASS_Start                 = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start");
        real_BASS_Stop                  = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop");
        real_BASS_SetConfig             = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig");
        real_BASS_ErrorGetCode          = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
        real_BASS_MusicLoad             = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
        real_BASS_MusicPlayEx           = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
        real_BASS_ChannelSetAttributes  = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
        real_BASS_ChannelStop           = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Game Constants
 * ═══════════════════════════════════════════════════════════════════════════ */

#define IMAGE_BASE          0x00400000
#define OPERATOR_NEW        0x004BA57B
#define BALL_CTOR           0x0040AFE0
#define ATHENA_LIST_APPEND  0x004B9A40
#define APP_PTR_ADDR        0x005341E0

#define BALL_PLAYER_IDX     0x18
#define BALL_DISPLAY_X      0x164
#define BALL_DISPLAY_Y      0x168
#define BALL_DISPLAY_Z      0x16C
#define BALL_VEL_X          0x170
#define BALL_VEL_Y          0x174
#define BALL_VEL_Z          0x178
#define BALL_FACING_COS     0x194
#define BALL_FACING_SIN     0x198
#define BALL_RADIUS         0x284
#define BALL_MESH_INDEX     0x754
#define BALL_DEAD           0x2F9
#define BALL_ALPHA          0x2FC
#define BALL_IS_ACTIVE      0x768
#define BALL_FALL_TIMER     0xC60
#define BALL_HOME           0xC70
#define BALL_CHASE          0xC6C
#define BALL_AI_FLAG        0xC74
#define BALL_SPINDISTANCE   0xC7C
#define BALL_ALLOC_SIZE     0xC98

#define SCENE_BAD_BALLS     0x29D4
#define SCENE_ALL_BALLS     0x2DEC
#define ATHENA_LIST_COUNT   0x04
#define ATHENA_LIST_ITEMS   0x40C

#define SCENE_VTABLE        0x004D0260
#define MESH_8BALL          9
#define BALL_VTABLE_ADDR    0x004CF3A0

#define HOOK_ADDR           0x00406FD1
static const BYTE HOOK_ORIG[] = { 0xD9, 0x87, 0x84, 0x02, 0x00, 0x00 };

#define SPAWN_DISTANCE      60.0f

/* ═══════════════════════════════════════════════════════════════════════════
 * Shared state
 * ═══════════════════════════════════════════════════════════════════════════ */

static hbus_t* g_bus = NULL;

/* DETECTOR: raw radii bits written by the cave, ratio computed in C. */
static volatile DWORD g_touch_8r_bits = 0;
static volatile DWORD g_touch_pr_bits = 0;
static volatile DWORD g_touch_count = 0;
static volatile DWORD g_log_pending = 0;
static LONG g_cur_reset_det = 0;

/* SPAWNER */
static void* g_spawned_ball = NULL;
static volatile int g_ball_alive = 0;
static volatile int g_held = 0;
static float g_hold_dirx = 0.0f;
static float g_hold_dirz = 1.0f;
static volatile DWORD g_spawn_count = 0;
static volatile DWORD g_despawn_count = 0;
static volatile DWORD g_hold_log_tick = 0;
static LONG g_cur_spawn_go = 0;
static LONG g_cur_reset_spn = 0;

/* FX demo */
static LONG g_cur_fx = 0;
static volatile DWORD g_fx_count = 0;

/* BROKER routes */
#define MAX_ROUTES 32
#define MAX_DST 4
typedef struct { char src[48]; char dst[MAX_DST][48]; int ndst; LONG last; } route_t;
static route_t g_routes[MAX_ROUTES];
static int g_nroutes = 0;

static void* g_last_board = NULL;

static void write_log_line(const char *msg, int len)
{
    HANDLE hFile = CreateFileA("bus_pilot.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(hFile, msg, (DWORD)len, &written, NULL);
        CloseHandle(hFile);
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Game function wrappers
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef void* (__cdecl *operator_new_t)(size_t);
static operator_new_t pfn_operator_new = NULL;

typedef void* (__thiscall *ball_ctor_t)(void* mem, void* scene);
static ball_ctor_t pfn_ball_ctor = NULL;

typedef void (__thiscall *athena_list_append_t)(void* list, int item);
static athena_list_append_t pfn_athena_list_append = NULL;

static void resolve_functions(void)
{
    HMODULE hExe = GetModuleHandleA(NULL);
    if (!hExe) return;
    BYTE *base = (BYTE*)hExe;
    pfn_operator_new = (operator_new_t)(base + (OPERATOR_NEW - IMAGE_BASE));
    pfn_ball_ctor = (ball_ctor_t)(base + (BALL_CTOR - IMAGE_BASE));
    pfn_athena_list_append = (athena_list_append_t)(base + (ATHENA_LIST_APPEND - IMAGE_BASE));
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Scene / ball discovery
 * ═══════════════════════════════════════════════════════════════════════════ */

static void* find_scene(void)
{
    DWORD *pAppPtr = (DWORD*)APP_PTR_ADDR;
    if (IsBadReadPtr(pAppPtr, 4)) return NULL;
    DWORD app = *pAppPtr;
    if (!app || IsBadReadPtr((void*)app, 0x300)) return NULL;

    for (int offset = 0x100; offset < 0xA00; offset += 4) {
        DWORD candidate = *(DWORD*)((BYTE*)app + offset);
        if (candidate == 0 || candidate < 0x10000) continue;
        if (IsBadReadPtr((void*)candidate, 0x3000)) continue;
        DWORD vt = *(DWORD*)candidate;
        if (vt == SCENE_VTABLE) {
            DWORD list_count = *(DWORD*)((BYTE*)candidate + SCENE_BAD_BALLS + ATHENA_LIST_COUNT);
            if (list_count < 100) return (void*)candidate;
        }
    }
    return NULL;
}

static void* find_player_ball(void* scene)
{
    BYTE *s = (BYTE*)scene;
    if (IsBadReadPtr(s + SCENE_ALL_BALLS, 0x410)) return NULL;
    int count = *(int*)(s + SCENE_ALL_BALLS + ATHENA_LIST_COUNT);
    if (count <= 0 || count > 100) return NULL;
    DWORD items_ptr = *(DWORD*)(s + SCENE_ALL_BALLS + ATHENA_LIST_ITEMS);
    if (!items_ptr || IsBadReadPtr((void*)items_ptr, count * 4)) return NULL;
    void **items = (void**)items_ptr;
    for (int i = 0; i < count; i++) {
        void *ball = items[i];
        if (!ball || IsBadReadPtr(ball, 0x20)) continue;
        int idx = *(int*)((BYTE*)ball + BALL_PLAYER_IDX);
        if (idx == 0) return ball;
    }
    return NULL;
}

static int is_spawned_valid(void)
{
    void *b = g_spawned_ball;
    if (!b || IsBadReadPtr(b, 0x20)) return 0;
    return *(DWORD*)b == BALL_VTABLE_ADDR;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * DETECTOR hook — stores both radii; C thread publishes ratio+pulse
 * ═══════════════════════════════════════════════════════════════════════════ */

static void install_hook(void)
{
    BYTE *hook_addr = (BYTE*)HOOK_ADDR;
    if (memcmp(hook_addr, HOOK_ORIG, 6) != 0) return;  /* already patched? skip */

    BYTE *cave = (BYTE*)VirtualAlloc(NULL, 512, MEM_COMMIT | MEM_RESERVE,
                                     PAGE_EXECUTE_READWRITE);
    if (!cave) return;

    int p = 0;
    cave[p++] = 0x60;  /* PUSHAD */

    /* MOV EAX,[ESI+0x18] */
    cave[p++] = 0x8B; cave[p++] = 0x86;
    *(DWORD*)(cave + p) = BALL_PLAYER_IDX; p += 4;
    /* MOV EBX,[EDI+0x18] */
    cave[p++] = 0x8B; cave[p++] = 0x9F;
    *(DWORD*)(cave + p) = BALL_PLAYER_IDX; p += 4;

    /* CMP EAX,-1 ; JE check_case2 */
    cave[p++] = 0x3D; *(DWORD*)(cave + p) = 0xFFFFFFFF; p += 4;
    cave[p++] = 0x74; cave[p++] = 0x00; int je_c2 = p - 1;
    /* CMP EBX,-1 ; JNE done */
    cave[p++] = 0x81; cave[p++] = 0xFB; *(DWORD*)(cave + p) = 0xFFFFFFFF; p += 4;
    cave[p++] = 0x75; cave[p++] = 0x00; int jne_done1 = p - 1;
    /* JMP hit */
    cave[p++] = 0xEB; cave[p++] = 0x00; int jmp_hit1 = p - 1;

    int check_case2 = p;
    /* CMP EBX,-1 ; JE done */
    cave[p++] = 0x81; cave[p++] = 0xFB; *(DWORD*)(cave + p) = 0xFFFFFFFF; p += 4;
    cave[p++] = 0x74; cave[p++] = 0x00; int je_done2 = p - 1;

    int hit = p;
    /* ECX = 8-ball ptr, EDX = player ptr */
    cave[p++] = 0x3D; *(DWORD*)(cave + p) = 0xFFFFFFFF; p += 4;
    cave[p++] = 0x75; cave[p++] = 0x06;  /* JNE +6 */
    cave[p++] = 0x8B; cave[p++] = 0xCE;  /* MOV ECX,ESI */
    cave[p++] = 0x8B; cave[p++] = 0xD7;  /* MOV EDX,EDI */
    cave[p++] = 0xEB; cave[p++] = 0x04;  /* JMP +4 */
    cave[p++] = 0x8B; cave[p++] = 0xCF;  /* MOV ECX,EDI */
    cave[p++] = 0x8B; cave[p++] = 0xD6;  /* MOV EDX,ESI */
    /* MOV ECX,[ECX+0x284] */
    cave[p++] = 0x8B; cave[p++] = 0x89;
    *(DWORD*)(cave + p) = BALL_RADIUS; p += 4;
    /* MOV [g_touch_8r_bits],ECX */
    cave[p++] = 0x89; cave[p++] = 0x0D;
    *(DWORD*)(cave + p) = (DWORD)&g_touch_8r_bits; p += 4;
    /* MOV EDX,[EDX+0x284] */
    cave[p++] = 0x8B; cave[p++] = 0x92;
    *(DWORD*)(cave + p) = BALL_RADIUS; p += 4;
    /* MOV [g_touch_pr_bits],EDX */
    cave[p++] = 0x89; cave[p++] = 0x15;
    *(DWORD*)(cave + p) = (DWORD)&g_touch_pr_bits; p += 4;
    /* INC [g_touch_count] */
    cave[p++] = 0xFF; cave[p++] = 0x05;
    *(DWORD*)(cave + p) = (DWORD)&g_touch_count; p += 4;
    /* MOV DWORD [g_log_pending],1 */
    cave[p++] = 0xC7; cave[p++] = 0x05;
    *(DWORD*)(cave + p) = (DWORD)&g_log_pending; p += 4;
    *(DWORD*)(cave + p + 4) = 1; p += 4;

    int done = p;
    cave[p++] = 0x61;  /* POPAD */
    /* original: fld dword [edi+0x284] */
    cave[p++] = 0xD9; cave[p++] = 0x87;
    *(DWORD*)(cave + p) = BALL_RADIUS; p += 4;
    /* JMP back to HOOK_ADDR+6 */
    {
        DWORD back = (DWORD)(hook_addr + 6);
        DWORD rel = back - ((DWORD)cave + p + 5);
        cave[p++] = 0xE9; *(DWORD*)(cave + p) = rel; p += 4;
    }

    /* fix short jumps */
    cave[je_c2] = (BYTE)(check_case2 - (je_c2 + 1));
    cave[jne_done1] = (BYTE)(done - (jne_done1 + 1));
    cave[jmp_hit1] = (BYTE)(hit - (jmp_hit1 + 1));
    cave[je_done2] = (BYTE)(done - (je_done2 + 1));

    DWORD old;
    VirtualProtect(hook_addr, 6, PAGE_EXECUTE_READWRITE, &old);
    {
        DWORD rel = (DWORD)cave - ((DWORD)hook_addr + 5);
        hook_addr[0] = 0xE9;
        *(DWORD*)(hook_addr + 1) = rel;
        hook_addr[5] = 0x90;
    }
    VirtualProtect(hook_addr, 6, old, &old);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * BROKER: wiring routes (src -> dst list), reloaded every race enter
 * ═══════════════════════════════════════════════════════════════════════════ */

static void route_add(const char *src, const char *dst)
{
    int i;
    if (!src || !src[0] || !dst || !dst[0]) return;
    for (i = 0; i < g_nroutes; i++) {
        if (strncmp(g_routes[i].src, src, 48) == 0) {
            if (g_routes[i].ndst < MAX_DST) {
                strncpy(g_routes[i].dst[g_routes[i].ndst], dst, 47);
                g_routes[i].dst[g_routes[i].ndst][47] = 0;
                g_routes[i].ndst++;
            }
            return;
        }
    }
    if (g_nroutes >= MAX_ROUTES) return;
    strncpy(g_routes[g_nroutes].src, src, 47);
    g_routes[g_nroutes].src[47] = 0;
    strncpy(g_routes[g_nroutes].dst[0], dst, 47);
    g_routes[g_nroutes].dst[0][47] = 0;
    g_routes[g_nroutes].ndst = 1;
    g_routes[g_nroutes].last = 0;
    g_nroutes++;
}

static void trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    /* NOTE: leading trim via local shift handled by caller copy; tail: */
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    *e = 0;
}

static void parse_wiring_line(char *line)
{
    char *arrow, *dsts, *tok;
    char src[64];
    if (line[0] == '#' || line[0] == '\n' || line[0] == '\r' || line[0] == 0) return;
    arrow = strstr(line, "->");
    if (!arrow) return;
    *arrow = 0;
    dsts = arrow + 2;
    {
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        strncpy(src, s, 63); src[63] = 0;
        trim(src);
    }
    if (!src[0]) return;
    tok = strtok(dsts, ",");
    while (tok) {
        char dst[64];
        while (*tok == ' ' || *tok == '\t') tok++;
        strncpy(dst, tok, 63); dst[63] = 0;
        trim(dst);
        if (dst[0]) route_add(src, dst);
        tok = strtok(NULL, ",");
    }
}

static void load_wiring(void)
{
    char path[MAX_PATH];
    HANDLE hFile;
    g_nroutes = 0;

    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *p = strrchr(path, '\\');
        if (p) *(p + 1) = 0; else path[0] = 0;
        strcat(path, "wiring.txt");
    }
    /* Pure Win32 read (no stdio in this DLL): board-change frequency only. */
    hFile = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        static char buf[4096];
        DWORD got = 0;
        if (ReadFile(hFile, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char *line, *next;
            buf[got] = 0;
            line = buf;
            while (line && *line) {
                next = strchr(line, '\n');
                if (next) *next = 0;
                parse_wiring_line(line);
                if (!next) break;
                line = next + 1;
            }
        }
        CloseHandle(hFile);
        {
            char lbuf[96];
            int n = wsprintfA(lbuf, "[BUS] wiring.txt: %d routes\r\n", g_nroutes);
            write_log_line(lbuf, n);
        }
        for (int i = 0; i < g_nroutes; i++) {
            for (int j = 0; j < g_routes[i].ndst; j++) {
                char lbuf[128];
                int n = wsprintfA(lbuf, "[BUS]   route %d: %s -> %s\r\n",
                    i, g_routes[i].src, g_routes[i].dst[j]);
                write_log_line(lbuf, n);
            }
        }
    }
    if (g_nroutes == 0) {
        /* compiled-in fallback = the pilot's wiring */
        route_add("touch.touched", "spawn.go");
        route_add("touch.ratio", "spawn.size");
        route_add("spawn.summoned", "fx.log");
        write_log_line("[BUS] no wiring.txt, fallback defaults (3 routes)\r\n", 53);
    }
}

/* Copy LEVELs along routes, forward PULSE edges. Runs every poll tick. */
static void forward_routes(void)
{
    int i, j;
    if (!g_bus) return;
    for (i = 0; i < g_nroutes; i++) {
        float v;
        LONG c;
        if (hbus_get(g_bus, g_routes[i].src, &v)) {
            for (j = 0; j < g_routes[i].ndst; j++)
                hbus_set(g_bus, g_routes[i].dst[j], v);
        }
        if (hbus_count(g_bus, g_routes[i].src, &c)) {
            if (c != g_routes[i].last) {
                g_routes[i].last = c;
                for (j = 0; j < g_routes[i].ndst; j++)
                    hbus_ring(g_bus, g_routes[i].dst[j]);
            }
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * SPAWNER / hold / release
 * ═══════════════════════════════════════════════════════════════════════════ */

static void despawn_stored_8ball(void)
{
    BYTE *b = (BYTE*)g_spawned_ball;
    *(BYTE*)(b + BALL_DEAD) = 1;
    *(BYTE*)(b + BALL_IS_ACTIVE) = 0;
    *(float*)(b + BALL_ALPHA) = 0.0f;
    *(float*)(b + BALL_VEL_X) = 0.0f;
    *(float*)(b + BALL_VEL_Y) = 0.0f;
    *(float*)(b + BALL_VEL_Z) = 0.0f;
    *(float*)(b + BALL_DISPLAY_Y) = -5000.0f;
    g_ball_alive = 0;
    g_held = 0;
    g_despawn_count++;

    {
        char buf[64];
        int n = wsprintfA(buf, "[DESPAWN %lu] ball hidden\r\n",
            (unsigned long)g_despawn_count);
        write_log_line(buf, n);
    }
}

static void release_stored_8ball(void)
{
    BYTE *b = (BYTE*)g_spawned_ball;
    *(DWORD*)(b + BALL_AI_FLAG) = 1;
    g_ball_alive = 1;
    g_held = 0;
    if (g_bus) hbus_ring(g_bus, "spawn.summoned");

    {
        char buf[64];
        int n = wsprintfA(buf, "[RELEASE] AI on\r\n");
        write_log_line(buf, n);
    }
}

/* Per-frame while 8 is held: drive ball toward player+dir0*60 via force
 * accumulators (never pos-write a live ball). Wall fusion: if the game's
 * own collision holds the ball off its spot, push the player back too. */
static void hold_follow_drive(void* player_ball)
{
    if (!is_spawned_valid() || !g_ball_alive) { g_held = 0; return; }
    BYTE *src = (BYTE*)player_ball;
    BYTE *b = (BYTE*)g_spawned_ball;
    if (IsBadReadPtr(src, 0x300) || IsBadReadPtr(b, 0x300)) return;

    float px = *(float*)(src + BALL_DISPLAY_X);
    float py = *(float*)(src + BALL_DISPLAY_Y);
    float pz = *(float*)(src + BALL_DISPLAY_Z);
    float pvx = *(float*)(src + BALL_VEL_X);
    float pvy = *(float*)(src + BALL_VEL_Y);
    float pvz = *(float*)(src + BALL_VEL_Z);

    float des_x = px + g_hold_dirx * SPAWN_DISTANCE;
    float des_y = py + 20.0f;
    float des_z = pz + g_hold_dirz * SPAWN_DISTANCE;

    float bx = *(float*)(b + BALL_DISPLAY_X);
    float by = *(float*)(b + BALL_DISPLAY_Y);
    float bz = *(float*)(b + BALL_DISPLAY_Z);
    float bvx = *(float*)(b + BALL_VEL_X);
    float bvy = *(float*)(b + BALL_VEL_Y);
    float bvz = *(float*)(b + BALL_VEL_Z);

    *(DWORD*)(b + BALL_AI_FLAG) = 0;

    float ex = des_x - bx, ey = des_y - by, ez = des_z - bz;

    float fx = ex * 1.5f + (pvx - bvx) * 0.5f;
    float fy = ey * 1.5f + (pvy - bvy) * 0.5f;
    float fz = ez * 1.5f + (pvz - bvz) * 0.5f;
    if (fx > 20.0f) fx = 20.0f; if (fx < -20.0f) fx = -20.0f;
    if (fy > 20.0f) fy = 20.0f; if (fy < -20.0f) fy = -20.0f;
    if (fz > 20.0f) fz = 20.0f; if (fz < -20.0f) fz = -20.0f;
    *(float*)(b + BALL_VEL_X) = fx;
    *(float*)(b + BALL_VEL_Y) = fy;
    *(float*)(b + BALL_VEL_Z) = fz;

    float exz2 = ex * ex + ez * ez;
    if (exz2 > 36.0f) {
        float pfx = *(float*)(src + BALL_VEL_X);
        float pfz = *(float*)(src + BALL_VEL_Z);
        pfx += -ex * 0.25f;
        pfz += -ez * 0.25f;
        if (pfx > 20.0f) pfx = 20.0f; if (pfx < -20.0f) pfx = -20.0f;
        if (pfz > 20.0f) pfz = 20.0f; if (pfz < -20.0f) pfz = -20.0f;
        *(float*)(src + BALL_VEL_X) = pfx;
        *(float*)(src + BALL_VEL_Z) = pfz;
    }

    if (++g_hold_log_tick % 120 == 0) {
        char buf[128];
        int n = wsprintfA(buf, "[HOLD] err=(%d,%d,%d)\r\n", (int)ex, (int)ey, (int)ez);
        write_log_line(buf, n);
    }
}

static void spawn_from_ratio(void* scene, void* player_ball, float ratio)
{
    BYTE *src = (BYTE*)player_ball;
    BYTE *s = (BYTE*)scene;

    float px = *(float*)(src + BALL_DISPLAY_X);
    float py = *(float*)(src + BALL_DISPLAY_Y);
    float pz = *(float*)(src + BALL_DISPLAY_Z);

    float fcos = *(float*)(src + BALL_FACING_COS);
    float fsin = *(float*)(src + BALL_FACING_SIN);
    float dirx = 0.0f, dirz = 1.0f;
    int have_dir = 0;

    if (!IsBadReadPtr((void*)(src + BALL_FACING_COS), 8)) {
        float m = fcos * fcos + fsin * fsin;
        if (m > 0.81f && m < 1.21f && (fcos != 0.0f || fsin != 0.0f)) {
            float inv = 1.0f / sqrtf(m);
            dirx = fcos * inv;
            dirz = fsin * inv;
            have_dir = 1;
        } else if (fsin > -3.2f && fsin < 3.2f && (fcos != 0.0f || fsin != 0.0f)) {
            float a = fsin;
            if (fcos > -3.2f && fcos < 3.2f) {
                dirx = sinf(a);
                dirz = cosf(a);
                have_dir = 1;
            }
        }
    }
    if (!have_dir) {
        float vx = *(float*)(src + BALL_VEL_X);
        float vz = *(float*)(src + BALL_VEL_Z);
        float vl = vx * vx + vz * vz;
        if (vl > 0.0001f) {
            float inv = 1.0f / sqrtf(vl);
            dirx = vx * inv;
            dirz = vz * inv;
            have_dir = 1;
        }
    }

    float spawn_x = px + dirx * SPAWN_DISTANCE;
    float spawn_y = py + 20.0f;
    float spawn_z = pz + dirz * SPAWN_DISTANCE;

    /* ratio -> actual: round(var * current player size) */
    float prad = *(float*)(src + BALL_RADIUS);
    float actual = floorf(ratio * prad + 0.5f);

    /* Size gates: >300 = harmless crash, <4 = log would-be spot only. */
    if (actual > 300.0f) {
        char buf[192];
        int n = wsprintfA(buf,
            "[HUGE] ratiox1000=%d psize=%d actual=%d would-be=(%d,%d,%d) crashing\r\n",
            (int)(ratio * 1000.0f), (int)prad, (int)actual,
            (int)spawn_x, (int)spawn_y, (int)spawn_z);
        write_log_line(buf, n);
        *(volatile int*)0 = 1;  /* harmless AV: game crash dialog, no side effects */
        return;
    }
    if (actual < 4.0f) {
        char buf[192];
        int n = wsprintfA(buf,
            "[SMALL] ratiox1000=%d psize=%d actual=%d would-be=(%d,%d,%d) no spawn\r\n",
            (int)(ratio * 1000.0f), (int)prad, (int)actual,
            (int)spawn_x, (int)spawn_y, (int)spawn_z);
        write_log_line(buf, n);
        return;
    }

    /* ── Reuse path: toggled ball still valid but hidden → reposition it ── */
    if (is_spawned_valid() && !g_ball_alive) {
        BYTE *b = (BYTE*)g_spawned_ball;
        *(float*)(b + BALL_DISPLAY_X) = spawn_x;
        *(float*)(b + BALL_DISPLAY_Y) = spawn_y;
        *(float*)(b + BALL_DISPLAY_Z) = spawn_z;
        *(float*)(b + BALL_VEL_X) = 0.0f;
        *(float*)(b + BALL_VEL_Y) = 0.0f;
        *(float*)(b + BALL_VEL_Z) = 0.0f;
        *(BYTE*)(b + BALL_DEAD) = 0;
        *(BYTE*)(b + BALL_IS_ACTIVE) = 1;
        *(float*)(b + BALL_ALPHA) = 1.0f;
        *(float*)(b + BALL_FALL_TIMER) = 1.0f;
        *(float*)(b + BALL_RADIUS) = actual;
        *(DWORD*)(b + BALL_AI_FLAG) = 0;
        g_ball_alive = 1;
        g_held = 1;
        g_hold_dirx = dirx;
        g_hold_dirz = dirz;
        g_hold_log_tick = 0;
        g_spawn_count++;

        {
            char buf[192];
            int n = wsprintfA(buf,
                "[SPAWN %lu] re-show ratiox1000=%d psize=%d actual=%d at (%d,%d,%d)\r\n",
                (unsigned long)g_spawn_count, (int)(ratio * 1000.0f), (int)prad, (int)actual,
                (int)spawn_x, (int)spawn_y, (int)spawn_z);
            write_log_line(buf, n);
        }
        return;
    }

    void *mem = pfn_operator_new(BALL_ALLOC_SIZE);
    if (!mem) return;
    void *ball = pfn_ball_ctor(mem, scene);
    if (!ball) return;
    BYTE *b = (BYTE*)ball;

    void **vtable = *(void***)b;
    void (__thiscall *init_fn)(void*) = (void (__thiscall *)(void*))vtable[1];
    init_fn(ball);

    *(float*)(b + BALL_DISPLAY_X) = spawn_x;
    *(float*)(b + BALL_DISPLAY_Y) = spawn_y;
    *(float*)(b + BALL_DISPLAY_Z) = spawn_z;

    *(float*)(b + BALL_VEL_X) = 0.0f;
    *(float*)(b + BALL_VEL_Y) = 0.0f;
    *(float*)(b + BALL_VEL_Z) = 0.0f;

    *(int*)(b + BALL_MESH_INDEX) = MESH_8BALL;
    *(int*)(b + BALL_PLAYER_IDX) = -1;

    *(BYTE*)(b + BALL_DEAD) = 0;
    *(BYTE*)(b + BALL_IS_ACTIVE) = 1;
    *(float*)(b + BALL_ALPHA) = 1.0f;
    *(float*)(b + BALL_FALL_TIMER) = 1.0f;

    /* radius = round(ratio * current player size) */
    *(float*)(b + BALL_RADIUS) = actual;

    /* AI stays OFF until key release */
    *(DWORD*)(b + BALL_AI_FLAG) = 0;

    *(float*)(b + BALL_CHASE) = 100000.0f;
    *(float*)(b + BALL_HOME) = 100000.0f;
    *(float*)(b + BALL_SPINDISTANCE) = 1.0f;

    pfn_athena_list_append(s + SCENE_BAD_BALLS, (int)ball);
    pfn_athena_list_append(s + SCENE_ALL_BALLS, (int)ball);

    g_spawned_ball = ball;
    g_ball_alive = 1;
    g_held = 1;                 /* spawned under a held key: pinned */
    g_hold_dirx = dirx;         /* frozen angle: never re-read while held */
    g_hold_dirz = dirz;
    g_hold_log_tick = 0;
    g_spawn_count++;

    {
        char buf[192];
        int n = wsprintfA(buf,
            "[SPAWN %lu] ratiox1000=%d psize=%d actual=%d at (%d,%d,%d) dirx1000=%d dirz1000=%d\r\n",
            (unsigned long)g_spawn_count, (int)(ratio * 1000.0f), (int)prad, (int)actual,
            (int)spawn_x, (int)spawn_y, (int)spawn_z,
            (int)(dirx * 1000.0f), (int)(dirz * 1000.0f));
        write_log_line(buf, n);
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Main thread: BROKER + DETECTOR + SPAWNER + FX
 * ═══════════════════════════════════════════════════════════════════════════ */

static DWORD WINAPI mod_thread(LPVOID param)
{
    (void)param;
    Sleep(3000);
    load_real_bass();
    resolve_functions();
    g_bus = hbus_init();
    install_hook();
    load_wiring();

    write_log_line("[BUS] log=bus_pilot.log pilot v1 (broker+touch+spawn+fx)\r\n", 60);
    {
        char buf[96];
        int n = wsprintfA(buf, "[BUS] init bus=0x%08X routes=%d hook=%d\r\n",
            (unsigned int)g_bus, g_nroutes,
            memcmp((void*)HOOK_ADDR, HOOK_ORIG, 6) != 0 ? 1 : 0);
        write_log_line(buf, n);
    }

    int prev_down = 0;

    while (1) {
        Sleep(16);

        /* BROKER: new board = new race -> broadcast reset + reload wiring */
        void *scene = find_scene();
        if (scene != g_last_board) {
            g_last_board = scene;
            if (g_bus) hbus_ring(g_bus, "sys.race_reset");
            load_wiring();
            if (scene) write_log_line("[BUS] new race: sys.race_reset rang\r\n", 43);
            prev_down = 0;
        }
        if (!scene) { prev_down = 0; continue; }
        if (!g_bus) continue;

        forward_routes();

        /* DETECTOR: touch pending -> publish ratio + pulse */
        if (g_log_pending) {
            InterlockedExchange(&g_log_pending, 0);
            {
                float r8, rp, ratio;
                memcpy(&r8, (const void*)&g_touch_8r_bits, 4);
                memcpy(&rp, (const void*)&g_touch_pr_bits, 4);
                ratio = (rp != 0.0f) ? (r8 / rp) : 0.0f;
                hbus_set(g_bus, "touch.ratio", ratio);
                hbus_ring(g_bus, "touch.touched");
                char buf[128];
                int n = wsprintfA(buf, "[TOUCH %lu] 8ball=%d player=%d ratiox1000=%d\r\n",
                    (unsigned long)g_touch_count, (int)r8, (int)rp, (int)(ratio * 1000.0f));
                write_log_line(buf, n);
            }
        }

        /* DETECTOR: sys reset -> clear my LEVEL (broadcast, no route) */
        if (hbus_poll(g_bus, "sys.race_reset", &g_cur_reset_det)) {
            hbus_set(g_bus, "touch.ratio", 0.0f);
            write_log_line("[DET] sys.race_reset: ratio cleared\r\n", 41);
        }

        /* SPAWNER: sys reset -> drop ball ptr (board freed) */
        if (hbus_poll(g_bus, "sys.race_reset", &g_cur_reset_spn)) {
            g_spawned_ball = NULL;
            g_ball_alive = 0;
            g_held = 0;
            write_log_line("[SPN] sys.race_reset: ball dropped\r\n", 40);
        }

        /* FX demo: fan-out proved when this fires on every release */
        if (hbus_poll(g_bus, "fx.log", &g_cur_fx)) {
            g_fx_count++;
            char buf[64];
            int n = wsprintfA(buf, "[FX %lu] summoned pulse heard\r\n",
                (unsigned long)g_fx_count);
            write_log_line(buf, n);
        }

        /* SPAWNER: 8-key state machine (key detector folded into pilot) */
        SHORT k8 = GetAsyncKeyState(0x38);   /* '8' */
        SHORT kNum8 = GetAsyncKeyState(0x68); /* VK_NUMPAD8 */
        int down = ((k8 & 0x8000) != 0) || ((kNum8 & 0x8000) != 0);

        if (down && !prev_down) {
            /* DOWN edge: live ball -> instant despawn (hold does nothing).
               No ball -> spawn+pinned only if wired size != 0. */
            if (is_spawned_valid() && g_ball_alive) {
                despawn_stored_8ball();
            } else {
                float ratio = 0.0f;
                if (hbus_get(g_bus, "spawn.size", &ratio) && ratio != 0.0f) {
                    void *pb = find_player_ball(scene);
                    if (pb && !IsBadReadPtr(pb, 0x20) && pfn_operator_new && pfn_ball_ctor) {
                        spawn_from_ratio(scene, pb, ratio);
                    }
                }
            }
        } else if (down && prev_down) {
            /* HELD: keep ball pinned at frozen spawn angle. */
            if (g_held && is_spawned_valid() && g_ball_alive) {
                void *pb = find_player_ball(scene);
                if (pb && !IsBadReadPtr(pb, 0x20)) {
                    hold_follow_drive(pb);
                }
            }
        } else if (!down && prev_down) {
            /* UP edge: release -> native chase AI on + summoned pulse. */
            if (g_held && is_spawned_valid() && g_ball_alive) {
                release_stored_8ball();
            }
            g_held = 0;
        }
        prev_down = down;
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD dwReason, LPVOID lpReserved)
{
    (void)hModule;
    (void)lpReserved;
    if (dwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        CreateThread(NULL, 0, mod_thread, NULL, 0, NULL);
    }
    return TRUE;
}
