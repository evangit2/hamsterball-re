/* ice_ball.c - Ice Ball bass.dll proxy mod for Hamsterball (32-bit).
 *
 * Press SPACE or left mouse button while racing: the ball slides as if on
 * ice for up to 4 seconds (let go to end early). Only two CollisionMesh
 * fields are changed - friction and gravity - then the exact captured
 * originals are restored. Minimum 6 seconds between activations.
 * The speed-limit field and the ball max-speed field are never touched.
 *
 * No C stdio, no file I/O. Status is an internal volatile DWORD only;
 * OutputDebugStringA fires on activation only.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll ice_ball.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

/* Constants (live-proven board chain, fixer R3): App=*(0x5341E0),
 * profile=*(App+0x220), board=*(profile+0x0C); the board IS the scene
 * (ball+0x14 == board, *(board+0x878) == App when sane). */
#define ADDR_App            0x005341E0
#define PHYS_VTABLE         0x004D8E10u
#define BALL_VT_MIN         0x004CF300u
#define BALL_VT_MAX         0x004CF3B0u
#define OFF_App_Profile     0x220
#define OFF_Profile_Board   0x0C
#define OFF_App_Finished0   0x5D5
#define OFF_App_Finished1   0x5D6
#define OFF_Board_Racing    0x3A4C
#define OFF_Board_BallList  0x29D4
#define OFF_Board_DirectBall 0x29D0
#define OFF_List_Count      0x04
#define OFF_List_Data       0x40C
#define OFF_Ball_Scene      0x14
#define OFF_Ball_PlayerID   0x18
#define OFF_Ball_Phys       0x1A4
#define OFF_Ball_Radius     0x284
#define OFF_Board_App       0x878
#define SCAN_MIN_INTERVAL_MS 1000u

#define OFF_CM_Friction     0xC68
#define OFF_CM_Gravity      0xC78
#define ICE_FRICTION        0.05f
#define ICE_GRAVITY         12.0f

#define ACTIVE_MS           4000u
#define COOLDOWN_MS         6000u
#define POLL_MS             16u
#define REWRITE_MS          100u

#define ICE_STATUS_IDLE     0u
#define ICE_STATUS_ACTIVE   1u
#define ICE_STATUS_COOLDOWN 2u
#define ICE_STATUS_MISMATCH 0xDEADu

/* === BASS proxy exports (forwarding set copied from p01 exactly) === */
static HMODULE g_hRealBass = NULL;

static void load_real_bass(void)
{
    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (!g_hRealBass) {
        char path[MAX_PATH];
        HMODULE hSelf = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                          | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCSTR)&load_real_bass, &hSelf);
        if (GetModuleFileNameA(hSelf, path, MAX_PATH)) {
            char *p = strrchr(path, '\\');
            if (p) { strcpy(p + 1, "bass_real.dll"); g_hRealBass = LoadLibraryA(path); }
        }
    }
}

typedef int  (__stdcall *BASS_Init_t)(int, DWORD, DWORD, HWND, void*);
static BASS_Init_t real_BASS_Init = NULL;
__declspec(dllexport) int __stdcall BASS_Init(int a, DWORD b, DWORD c, HWND d, void* e) {
    if (g_hRealBass) { if (!real_BASS_Init) real_BASS_Init = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init"); if (real_BASS_Init) return real_BASS_Init(a, b, c, d, e); } return 1;
}
typedef int  (__stdcall *BASS_Free_t)(void);
static BASS_Free_t real_BASS_Free = NULL;
__declspec(dllexport) int __stdcall BASS_Free(void) {
    if (g_hRealBass) { if (!real_BASS_Free) real_BASS_Free = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free"); if (real_BASS_Free) return real_BASS_Free(); } return 1;
}
typedef int  (__stdcall *BASS_Start_t)(void);
static BASS_Start_t real_BASS_Start = NULL;
__declspec(dllexport) int __stdcall BASS_Start(void) {
    if (g_hRealBass) { if (!real_BASS_Start) real_BASS_Start = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start"); if (real_BASS_Start) return real_BASS_Start(); } return 1;
}
typedef int  (__stdcall *BASS_Stop_t)(void);
static BASS_Stop_t real_BASS_Stop = NULL;
__declspec(dllexport) int __stdcall BASS_Stop(void) {
    if (g_hRealBass) { if (!real_BASS_Stop) real_BASS_Stop = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop"); if (real_BASS_Stop) return real_BASS_Stop(); } return 1;
}
typedef int  (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
static BASS_SetConfig_t real_BASS_SetConfig = NULL;
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (g_hRealBass) { if (!real_BASS_SetConfig) real_BASS_SetConfig = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig"); if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b); } return 1;
}
typedef int  (__stdcall *BASS_ErrorGetCode_t)(void);
static BASS_ErrorGetCode_t real_BASS_ErrorGetCode = NULL;
__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) {
    if (g_hRealBass) { if (!real_BASS_ErrorGetCode) real_BASS_ErrorGetCode = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode"); if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode(); } return 0;
}
typedef int  (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
static BASS_MusicPlayEx_t real_BASS_MusicPlayEx = NULL;
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (g_hRealBass) { if (!real_BASS_MusicPlayEx) real_BASS_MusicPlayEx = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx"); if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c); } return 1;
}
typedef int  (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (g_hRealBass) { if (!real_BASS_ChannelSetAttributes) real_BASS_ChannelSetAttributes = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes"); if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d); } return 1;
}
typedef int  (__stdcall *BASS_ChannelStop_t)(DWORD);
static BASS_ChannelStop_t real_BASS_ChannelStop = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD a) {
    if (g_hRealBass) { if (!real_BASS_ChannelStop) real_BASS_ChannelStop = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop"); if (real_BASS_ChannelStop) return real_BASS_ChannelStop(a); } return 1;
}
typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void*, DWORD, DWORD, DWORD, DWORD);
static BASS_MusicLoad_t real_BASS_MusicLoad = NULL;
__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int a, void* b, DWORD c, DWORD d, DWORD e, DWORD f) {
    if (g_hRealBass) { if (!real_BASS_MusicLoad) real_BASS_MusicLoad = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad"); if (real_BASS_MusicLoad) return real_BASS_MusicLoad(a, b, c, d, e, f); } return 0;
}

/* Extra stubs (p01 set) */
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
__declspec(dllexport) int __stdcall BASS_ChannelSetAttribute(DWORD a, DWORD b, float c) { return 1; }
__declspec(dllexport) int __stdcall BASS_ChannelGetAttribute(DWORD a, DWORD b, float *c) { return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetData(DWORD a, void *b, DWORD c) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetLevel(DWORD a) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelSetPosition(DWORD a, void *b, DWORD c) { return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelGetPosition(DWORD a, DWORD b) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelIsActive(DWORD a) { return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelRemoveSync(DWORD a, DWORD b) { return 1; }
__declspec(dllexport) DWORD __stdcall BASS_ChannelSetSync(DWORD a, DWORD b, DWORD c, void *d, void *e) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleCreate(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) { return 0; }
__declspec(dllexport) DWORD __stdcall BASS_SampleGetChannel(DWORD a, BOOL b) { return 0; }

/* === Internal status (no external mirror write; see integrator steps) === */
volatile DWORD g_ice_status = ICE_STATUS_IDLE;
static volatile LONG g_shutdown = 0;

/* Exported diagnostics for tester/vmread (additive, no file I/O).
 * [0] direct *(board+0x29D0) hits [1] embedded-list hits
 * [2] scan hits [3] racing-gate rejects (ball+phys valid) [4] activations
 * [5] last ball [6] last phys [7] g_ice_status mirror */
__declspec(dllexport) volatile DWORD g_ice_diag[8];

static void ice_status_init(void)
{
    g_ice_status = ICE_STATUS_IDLE;
}

/* Captured originals for the one active phys instance (bit-exact). */
static DWORD g_orig_friction_bits = 0;
static DWORD g_orig_gravity_bits = 0;
static void *g_saved_phys = NULL;
static DWORD g_saved_ball = 0;
static int   g_captured = 0;

static int past_deadline(DWORD now, DWORD deadline)
{
    return (LONG)(now - deadline) >= 0;
}

static int phys_is_valid(void *phys);

/* Strong ball signature (fixer R3, live-proven): readable, vtable in the
 * Ball range 0x4CF300..0x4CF3B0 (player ball 0x4CF314, other balls 0x4CF3A0),
 * playerID -1..3, radius float@+0x284 in 10..80, phys@+0x1A4 with the
 * CollisionMesh vtable. Preference for pid==0 (player) is applied by the
 * callers (direct/list/scan), not here. */
static int ball_signature_ok(DWORD ball)
{
    DWORD vtable, phys;
    float radius;
    int pid;

    if (!ball || ball < 0x10000) return 0;
    if (IsBadReadPtr((void*)ball, 0x300)) return 0;
    vtable = *(DWORD*)ball;
    if (vtable < BALL_VT_MIN || vtable > BALL_VT_MAX) return 0;
    if (IsBadReadPtr((void*)(ball + OFF_Ball_Radius), 4)) return 0;
    radius = *(float*)(ball + OFF_Ball_Radius);
    if (radius != radius) return 0; /* NaN */
    if (!(radius >= 10.0f && radius <= 80.0f)) return 0;
    pid = *(int*)(ball + OFF_Ball_PlayerID);
    if (pid < -1 || pid > 3) return 0;
    if (IsBadReadPtr((void*)(ball + OFF_Ball_Phys), 4)) return 0;
    phys = *(DWORD*)(ball + OFF_Ball_Phys);
    if (!phys_is_valid((void*)phys)) return 0;
    return 1;
}

static int ball_player_id(DWORD ball)
{
    if (!ball || ball < 0x10000) return -99;
    if (IsBadReadPtr((void*)(ball + OFF_Ball_PlayerID), 4)) return -99;
    return *(int*)(ball + OFF_Ball_PlayerID);
}

/* Board chain (fixer R3 - board IS the scene): App=*(0x5341E0),
 * profile=*(App+0x220), board=*(profile+0x0C). Sanity: *(board+0x878)==App
 * when live; if it fails we still try the board but require the signature. */
static DWORD get_board(DWORD app)
{
    DWORD profile, board;

    if (!app || app < 0x10000) return 0;
    if (IsBadReadPtr((void*)(app + OFF_App_Profile), 4)) return 0;
    profile = *(DWORD*)(app + OFF_App_Profile);
    if (!profile || profile < 0x10000) return 0;
    if (IsBadReadPtr((void*)(profile + OFF_Profile_Board), 4)) return 0;
    board = *(DWORD*)(profile + OFF_Profile_Board);
    if (!board || board < 0x10000) return 0;
    if (IsBadReadPtr((void*)board, 4)) return 0;
    return board;
}

static int board_sanity_ok(DWORD board, DWORD app)
{
    if (!board || board < 0x10000) return 0;
    if (IsBadReadPtr((void*)(board + OFF_Board_App), 4)) return 0;
    return *(DWORD*)(board + OFF_Board_App) == app;
}

/* Direct ball: *(board+0x29D0) (live-proven player ball, pid 0). */
static DWORD ball_from_direct(DWORD board)
{
    DWORD ball;

    if (!board || board < 0x10000) return 0;
    if (IsBadReadPtr((void*)(board + OFF_Board_DirectBall), 4)) return 0;
    ball = *(DWORD*)(board + OFF_Board_DirectBall);
    if (!ball_signature_ok(ball)) return 0;
    return ball;
}

/* Embedded list at board+0x29D4. Live-proven layout (probe_board):
 * count@list+0x04 (=board+0x29D8), arr@list+0x40C (=board+0x2DE0).
 * Prefer pid>=0 balls (pid 0 = player), in order; only if none found,
 * accept a pid<0 ball with a valid signature (e.g. the 8ball is pid -1). */
static DWORD ball_from_board_list(DWORD board)
{
    DWORD list, count, arr, i, fallback = 0;

    if (!board || board < 0x10000) return 0;
    list = board + OFF_Board_BallList;
    if (IsBadReadPtr((void*)(list + OFF_List_Count), 4)) return 0;
    count = *(DWORD*)(list + OFF_List_Count);
    if (count == 0 || count > 64) return 0;
    if (IsBadReadPtr((void*)(list + OFF_List_Data), 4)) return 0;
    arr = *(DWORD*)(list + OFF_List_Data);
    if (!arr || arr < 0x10000) return 0;
    if (IsBadReadPtr((void*)arr, count * 4)) return 0;
    for (i = 0; i < count; i++) {
        DWORD ball = *(DWORD*)(arr + i * 4);
        if (!ball_signature_ok(ball)) continue;
        if (ball_player_id(ball) >= 0) return ball;
        if (!fallback) fallback = ball;
    }
    return fallback;
}

/* Last-resort scan (tester-proved shape): walk committed RW heap regions
 * for a ball whose vtable is in 0x4CF300..0x4CF3B0, radius/phys sane,
 * playerID>=0 REQUIRED (player ball; reject pid<0 such as the 8ball),
 * friction/gravity sane. Throttled (>=1 s between sweeps); never on the
 * hot path once a cached ball verifies. */
static DWORD g_cached_ball = 0;
static DWORD g_last_scan_ms = 0;

static int scan_candidate_ok(DWORD cand)
{
    void *phys;
    float f, g;

    if (!ball_signature_ok(cand)) return 0;
    phys = *(void**)(cand + OFF_Ball_Phys);
    if (!phys_is_valid(phys)) return 0;
    f = *(float*)((char*)phys + OFF_CM_Friction);
    g = *(float*)((char*)phys + OFF_CM_Gravity);
    if (ball_player_id(cand) < 0) return 0; /* scan: pid>=0 required */
    if (f != f || g != g) return 0;
    if (!(f > 0.0f && f < 5.0f)) return 0;
    if (!(g > 0.0f && g < 200.0f)) return 0;
    return 1;
}

static DWORD scan_heap_for_ball(DWORD now)
{
    MEMORY_BASIC_INFORMATION mbi;
    BYTE *addr = NULL;
    DWORD best = 0;
    (void)0;

    if (g_last_scan_ms && (DWORD)(now - g_last_scan_ms) < SCAN_MIN_INTERVAL_MS)
        return 0;
    g_last_scan_ms = now;

    while (addr < (BYTE*)0x01000000u) {
        SIZE_T r = VirtualQuery(addr, &mbi, sizeof(mbi));
        BYTE *base, *endp, *p;
        if (!r) break;
        base = (BYTE*)mbi.BaseAddress;
        endp = base + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT &&
            !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
            (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
            mbi.RegionSize >= 0x300 && base >= (BYTE*)0x01000000u) {
            for (p = base; p + 0x300 <= endp; p += 4) {
                DWORD v = *(DWORD*)p;
                if (v < BALL_VT_MIN || v > BALL_VT_MAX) continue;
                if (scan_candidate_ok((DWORD)p)) { best = (DWORD)p; break; }
            }
            if (best) return best;
        }
        addr = endp;
        if (!mbi.RegionSize) break;
    }
    return 0;
}

/* Primary (fixer R3, live-proven): App=*(0x5341E0) -> profile@+0x220 ->
 * board@+0x0C. Sanity *(board+0x878)==App; if it fails, still try the board
 * but only with the signature. Then (1) direct *(board+0x29D0), preferred
 * pid==0 (2) embedded list board+0x29D4 (count@+0x04, arr@+0x40C) preferring
 * pid>=0, then a pid<0 ball only if no pid>=0 ball was found. Heap scan
 * (pid>=0 required) is the last resort. g_Scene 0x5341E4 is NOT a scene
 * source (live-proven tick garbage). Every hop guarded. */
static DWORD get_player_ball(void)
{
    DWORD app, board, ball;
    int sanity;

    if (IsBadReadPtr((void*)(DWORD)ADDR_App, 4)) return 0;
    app = *(DWORD*)ADDR_App;
    if (!app || app < 0x10000) return 0;
    if (IsBadReadPtr((void*)app, 0x600)) return 0;

    board = get_board(app);
    if (board) {
        sanity = board_sanity_ok(board, app);
        ball = ball_from_direct(board);
        if (ball && (sanity || ball_player_id(ball) == 0)) {
            g_ice_diag[0]++;
            g_cached_ball = ball;
            return ball;
        }
        ball = ball_from_board_list(board);
        if (ball) {
            g_ice_diag[1]++;
            g_cached_ball = ball;
            return ball;
        }
    }

    if (g_cached_ball && ball_signature_ok(g_cached_ball) &&
        ball_player_id(g_cached_ball) >= 0)
        return g_cached_ball;

    ball = scan_heap_for_ball(GetTickCount());
    if (ball) {
        g_ice_diag[2]++;
        g_cached_ball = ball;
        return ball;
    }
    return 0;
}

static int scene_racing(DWORD scene)
{
    if (!scene || scene < 0x10000) return 0;
    if (IsBadReadPtr((void*)(scene + OFF_Board_Racing), 1)) return 0;
    return (*(BYTE*)(scene + OFF_Board_Racing) == 1);
}

/* Gates (fixer R3): board = *(ball+0x14) is the live scene (ball+0x14 ==
 * board, live-proven); racing iff *(BYTE)(board+0x3A4C)==1. Finished gates
 * fail closed. No App+0x178 SoundDevice / g_Scene retries. */
static int racing_ok(DWORD ball)
{
    DWORD scene, app;

    if (!ball || ball < 0x10000) return 0;
    if (IsBadReadPtr((void*)ball, 0xD00)) return 0;

    scene = *(DWORD*)(ball + OFF_Ball_Scene);
    if (!scene_racing(scene)) return 0;

    if (IsBadReadPtr((void*)(DWORD)ADDR_App, 4)) return 0;
    app = *(DWORD*)ADDR_App;
    if (!app || app < 0x10000) return 0;
    if (IsBadReadPtr((void*)app, 0x600)) return 0;
    if (*(BYTE*)(app + OFF_App_Finished0) != 0) return 0;
    if (*(BYTE*)(app + OFF_App_Finished1) != 0) return 0;

    return 1;
}

/* CollisionMesh validity: readable object + exact vtable. Silent (no status). */
static int phys_is_valid(void *phys)
{
    if (!phys || (DWORD)phys < 0x10000) return 0;
    if (IsBadReadPtr(phys, 0xCB0)) return 0;
    if (*(DWORD*)phys != PHYS_VTABLE) return 0;
    return 1;
}

/* phys = *(ball+0x1A4). On any mismatch: no writes, status 0xDEAD, NULL. */
static void *resolve_phys(DWORD ball)
{
    void *phys;

    if (!ball || ball < 0x10000) return NULL;
    if (IsBadReadPtr((void*)ball, 0x1A8)) return NULL;
    phys = *(void**)(ball + OFF_Ball_Phys);
    if (!phys_is_valid(phys)) {
        g_ice_status = ICE_STATUS_MISMATCH;
        return NULL;
    }
    return phys;
}

static int write_ice_values(void *phys)
{
    if (!phys_is_valid(phys)) return 0;
    if (IsBadWritePtr((char*)phys + OFF_CM_Friction, 4)) return 0;
    if (IsBadWritePtr((char*)phys + OFF_CM_Gravity, 4)) return 0;
    *(float*)((char*)phys + OFF_CM_Friction) = ICE_FRICTION;
    *(float*)((char*)phys + OFF_CM_Gravity) = ICE_GRAVITY;
    return 1;
}

/* Capture bit-exact originals; refuse absurd values (never invent defaults). */
static int capture_originals(void *phys)
{
    float f, g;

    if (!phys_is_valid(phys)) return 0;
    f = *(float*)((char*)phys + OFF_CM_Friction);
    g = *(float*)((char*)phys + OFF_CM_Gravity);
    if (f != f || g != g) return 0;
    if (!(f > 0.0f && f < 5.0f)) return 0;
    if (!(g > 0.0f && g < 200.0f)) return 0;
    g_orig_friction_bits = *(DWORD*)((char*)phys + OFF_CM_Friction);
    g_orig_gravity_bits = *(DWORD*)((char*)phys + OFF_CM_Gravity);
    return 1;
}

/* Restore exact captures onto the OLD saved phys (guarded), then clear.
 * If the old object is gone/invalid there is nothing safe to write. */
static void restore_on_saved(void)
{
    void *phys = g_saved_phys;

    if (g_captured && phys_is_valid(phys) &&
        !IsBadWritePtr((char*)phys + OFF_CM_Friction, 4) &&
        !IsBadWritePtr((char*)phys + OFF_CM_Gravity, 4)) {
        *(DWORD*)((char*)phys + OFF_CM_Friction) = g_orig_friction_bits;
        *(DWORD*)((char*)phys + OFF_CM_Gravity) = g_orig_gravity_bits;
    }
    g_captured = 0;
    g_saved_phys = NULL;
    g_saved_ball = 0;
}

/* Poll loop: 16ms, edge-triggered SPACE/LBUTTON, 4s active, 6s minimum
 * between activations (measured from activation start), ice rewrite every
 * 100ms while active. Any ball/phys change, gate loss, release, or expiry
 * while active restores on the OLD phys and deactivates. */
static DWORD WINAPI ice_input_thread(LPVOID param)
{
    int   prev_down = 0;
    int   active = 0;
    int   have_last = 0;
    DWORD active_until = 0, last_start = 0, last_apply = 0;

    (void)param;
    for (;;) {
        DWORD now = GetTickCount();
        int down = ((GetAsyncKeyState(VK_SPACE) & 0x8000) != 0) ||
                   ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
        int edge = down && !prev_down;
        (void)edge; /* kept for clarity; activation now also level-triggered */
        DWORD ball;
        void *phys;

        prev_down = down;

        if (g_shutdown) {
            if (active) { restore_on_saved(); active = 0; }
            g_ice_status = ICE_STATUS_IDLE;
            break;
        }

        ball = get_player_ball();
        phys = resolve_phys(ball);
        g_ice_diag[5] = ball;
        g_ice_diag[6] = (DWORD)phys;
        g_ice_diag[7] = g_ice_status;

        if (active) {
            if (!down || past_deadline(now, active_until) ||
                ball != g_saved_ball || !phys || phys != g_saved_phys ||
                !racing_ok(ball)) {
                restore_on_saved();
                active = 0;
                g_ice_status = ICE_STATUS_COOLDOWN;
            } else if ((DWORD)(now - last_apply) >= REWRITE_MS) {
                if (write_ice_values(g_saved_phys)) {
                    last_apply = now;
                } else {
                    restore_on_saved();
                    active = 0;
                    g_ice_status = ICE_STATUS_COOLDOWN;
                }
            }
        } else {
            if (phys && g_ice_status == ICE_STATUS_MISMATCH)
                g_ice_status = ICE_STATUS_IDLE;

            if ((edge || down) && racing_ok(ball) &&
                (!have_last || (DWORD)(now - last_start) >= COOLDOWN_MS)) {
                /* Level-trigger fallback (R2): a held key whose edge was
                 * missed (countdown-end, focus change) still activates once
                 * racing + cooldown pass; still requires !active + release
                 * to end early, so holding never re-activates mid-cooldown. */
                if (phys && capture_originals(phys) && write_ice_values(phys)) {
                    g_saved_phys = phys;
                    g_saved_ball = ball;
                    g_captured = 1;
                    g_ice_status = ICE_STATUS_ACTIVE;
                    g_ice_diag[4]++;
                    g_ice_diag[5] = ball;
                    g_ice_diag[6] = (DWORD)phys;
                    g_ice_diag[7] = g_ice_status;
                    OutputDebugStringA("ice_ball: ICE MODE active\n");
                    active = 1;
                    have_last = 1;
                    last_start = now;
                    last_apply = now;
                    active_until = now + ACTIVE_MS;
                } else {
                    g_ice_status = ICE_STATUS_MISMATCH;
                }
            } else if (g_ice_status != ICE_STATUS_MISMATCH) {
                /* Count a racing-gate reject only when ball+phys are valid
                 * and a key is held past cooldown (diag[3]). */
                if (down && phys && (!have_last || (DWORD)(now - last_start) >= COOLDOWN_MS))
                    g_ice_diag[3]++;
                g_ice_status = (have_last && (DWORD)(now - last_start) < COOLDOWN_MS)
                               ? ICE_STATUS_COOLDOWN : ICE_STATUS_IDLE;
            }
        }

        Sleep(POLL_MS);
    }
    return 0;
}

static DWORD WINAPI ice_thread(LPVOID param)
{
    Sleep(3000);
    ice_status_init();
    return ice_input_thread(param);
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID lpReserved)
{
    (void)lpReserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hInst);
        load_real_bass();
        CreateThread(NULL, 0, ice_thread, NULL, 0, NULL);
        break;
    case DLL_PROCESS_DETACH:
        g_shutdown = 1;
        break;
    }
    return TRUE;
}
