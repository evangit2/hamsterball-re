/* trail_cam — camera follows the ball's ghost (locus feel, no locus).
 *
 * Without a CAMERALOCUS the camera is glued to the ball. This mod gives it
 * the locus flow: the camera chases a smoothed ghost instead of the live
 * ball. Constants copied from the native locus path (binary-verified):
 * follow 0.05/frame (float @0x4CF3D0), snap when within 1.0 (0x4CF310).
 * That is ~1/3s of lag — the locus delay, reproduced exactly.
 *
 * Mechanism: 5-byte JMP hook at Scene_SetCamera entry (0x419FA0,
 * verify-or-skip 0x83 EC 24 53 56, 5 stolen bytes replayed). The cave runs
 * before the camera's first read of ball+0x758 (0x419FAA): per calling
 * board it keeps a smoothed triple, advances it toward the live ball by
 * the rate (snap within the snap distance, reseed on jumps over 700 =
 * spawn/warp/load), then slams ball+0x758/5C/60 with the ghost. The
 * game's own chase keeps pulling underneath — harmless, never disabled.
 * Skipped while paused, while the native load snap owns the camera
 * (board+0x3F2C != 0), for dead balls (idx -1), and when cam.trail = 0.
 *
 * Bus: LEVEL notes cam.rate (default 0.05), cam.snap (default 1.0),
 * cam.trail (default 1 = on). Read live so save_keeper rebinds persist.
 * No keyboard, no balls, no levels touched.
 */

#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define APP_PTR        0x005341E0
#define PROFILE_BOARD  0x0C
#define BOARD_PAUSED   0x874
#define BOARD_SNAPCNT  0x3F2C
#define BALL_IDX       0x18
#define BALL_POS       0x164
#define BALL_CHASE     0x758
#define CAMERA_FN      0x00419FA0
#define CAM_BACK_ADDR  0x00419FA5

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_hooked = 0;
static int g_ticks = 0;
static DWORD g_lastBoardA = 0;

/* Cached bus knobs (game_update side; the cave only reads). */
static float g_rate = 0.05f;
static float g_snap = 1.0f;
static int g_trail = 1;

/* Per-board ghost state (cave side; board tag 0 = free slot). */
static DWORD g_cam_board[2] = {0, 0};
static float g_cam_sm[2][3] = {{0,0,0},{0,0,0}};
static DWORD g_cam_back = CAM_BACK_ADDR;

static void klog(const char* s, int n)
{
    HANDLE h;
    DWORD w;
    h = CreateFileA("trail_cam.log", FILE_APPEND_DATA, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, s, (DWORD)n, &w, NULL);
    CloseHandle(h);
}

static const float g_big = 700.0f;

__attribute__((naked)) static void cam_cave(void)
{
    __asm__ volatile (
        "push %%ebp\n\t"
        "push %%eax\n\t"
        "push %%ecx\n\t"
        "push %%edx\n\t"
        /* [esp+4]=board [esp+16]=ret [esp+20]=ball */
        "movl 4(%%esp), %%ebp\n\t"    /* ebp = board */
        "movl 20(%%esp), %%ebx\n\t"   /* ebx = ball */
        /* paused? native snap owns camera? */
        "cmpb $0, 0x874(%%ebp)\n\t"
        "jne 9f\n\t"
        "cmpl $0, 0x3F2C(%%ebp)\n\t"
        "jne 9f\n\t"
        /* dead ball? trail off? */
        "cmpl $-1, 0x18(%%ebx)\n\t"
        "je 9f\n\t"
        "cmpl $0, %[trail]\n\t"
        "je 9f\n\t"
        /* find this board's slot */
        "lea %[boards], %%eax\n\t"
        "cmpl %%ebp, (%%eax)\n\t"
        "je 1f\n\t"
        "cmpl %%ebp, 4(%%eax)\n\t"
        "je 2f\n\t"
        "cmpl $0, (%%eax)\n\t"
        "je 3f\n\t"
        /* take slot 1 (overwrite) + reseed */
        "movl %%ebp, 4(%%eax)\n\t"
        "lea %[sm1], %%esi\n\t"
        "jmp 4f\n\t"
        "3:\n\t"
        "movl %%ebp, (%%eax)\n\t"
        "lea %[sm0], %%esi\n\t"
        "jmp 4f\n\t"
        "1:\n\t"
        "lea %[sm0], %%esi\n\t"
        "jmp 5f\n\t"
        "2:\n\t"
        "lea %[sm1], %%esi\n\t"
        "5:\n\t"
        /* jump over 700 on any axis? -> reseed (spawn/warp/load) */
        "fld 0x164(%%ebx)\n\t"
        "fsub (%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[big]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "ja 4f\n\t"
        "fld 0x168(%%ebx)\n\t"
        "fsub 4(%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[big]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "ja 4f\n\t"
        "fld 0x16C(%%ebx)\n\t"
        "fsub 8(%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[big]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "ja 4f\n\t"
        "jmp 6f\n\t"
        "4:\n\t"
        /* reseed: ghost = live */
        "movl 0x164(%%ebx), %%eax\n\t"
        "movl %%eax, (%%esi)\n\t"
        "movl 0x168(%%ebx), %%eax\n\t"
        "movl %%eax, 4(%%esi)\n\t"
        "movl 0x16C(%%ebx), %%eax\n\t"
        "movl %%eax, 8(%%esi)\n\t"
        "jmp 8f\n\t"
        "6:\n\t"
        /* smooth axis 0 */
        "fld 0x164(%%ebx)\n\t"
        "fsub (%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[snap]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "jbe 10f\n\t"
        "fld 0x164(%%ebx)\n\t"
        "fsub (%%esi)\n\t"
        "fmul %[rate]\n\t"
        "fadd (%%esi)\n\t"
        "fstp (%%esi)\n\t"
        "jmp 11f\n\t"
        "10:\n\t"
        "fld 0x164(%%ebx)\n\t"
        "fstp (%%esi)\n\t"
        "11:\n\t"
        /* smooth axis 1 */
        "fld 0x168(%%ebx)\n\t"
        "fsub 4(%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[snap]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "jbe 12f\n\t"
        "fld 0x168(%%ebx)\n\t"
        "fsub 4(%%esi)\n\t"
        "fmul %[rate]\n\t"
        "fadd 4(%%esi)\n\t"
        "fstp 4(%%esi)\n\t"
        "jmp 13f\n\t"
        "12:\n\t"
        "fld 0x168(%%ebx)\n\t"
        "fstp 4(%%esi)\n\t"
        "13:\n\t"
        /* smooth axis 2 */
        "fld 0x16C(%%ebx)\n\t"
        "fsub 8(%%esi)\n\t"
        "fabs\n\t"
        "fcomp %[snap]\n\t"
        "fnstsw %%ax\n\t"
        "sahf\n\t"
        "jbe 14f\n\t"
        "fld 0x16C(%%ebx)\n\t"
        "fsub 8(%%esi)\n\t"
        "fmul %[rate]\n\t"
        "fadd 8(%%esi)\n\t"
        "fstp 8(%%esi)\n\t"
        "jmp 15f\n\t"
        "14:\n\t"
        "fld 0x16C(%%ebx)\n\t"
        "fstp 8(%%esi)\n\t"
        "15:\n\t"
        "8:\n\t"
        /* slam ghost into the chase triple */
        "movl (%%esi), %%eax\n\t"
        "movl %%eax, 0x758(%%ebx)\n\t"
        "movl 4(%%esi), %%eax\n\t"
        "movl %%eax, 0x75C(%%ebx)\n\t"
        "movl 8(%%esi), %%eax\n\t"
        "movl %%eax, 0x760(%%ebx)\n\t"
        "9:\n\t"
        "pop %%edx\n\t"
        "pop %%ecx\n\t"
        "pop %%ebp\n\t"
        "pop %%eax\n\t"
        "sub $0x24, %%esp\n\t"      /* stolen */
        "push %%ebx\n\t"            /* stolen */
        "push %%esi\n\t"            /* stolen */
        "jmp *%[back]\n\t"
        :
        : [trail] "m" (g_trail),
          [boards] "m" (g_cam_board),
          [sm0] "m" (g_cam_sm[0]),
          [sm1] "m" (g_cam_sm[1]),
          [big] "m" (g_big),
          [snap] "m" (g_snap),
          [rate] "m" (g_rate),
          [back] "m" (g_cam_back)
        : "memory", "eax", "ebx", "esi"
    );
}


static void ensure_hook(void)
{
    DWORD old;
    if (g_hooked) return;
    if (IsBadReadPtr((void*)CAMERA_FN, 8)) return;
    {
        BYTE* p = (BYTE*)CAMERA_FN;
        if (p[0] != 0x83 || p[1] != 0xEC || p[2] != 0x24 ||
            p[3] != 0x53 || p[4] != 0x56) {
            klog("[CAM] hook skipped: prologue mismatch\r\n", 41);
            return;
        }
    }
    if (!VirtualProtect((void*)CAMERA_FN, 8, PAGE_READWRITE, &old)) {
        klog("[CAM] hook skipped: protect failed\r\n", 37);
        return;
    }
    {
        BYTE* p = (BYTE*)CAMERA_FN;
        DWORD rel = (DWORD)cam_cave - (DWORD)CAMERA_FN - 5;
        p[0] = 0xE9;
        memcpy(p + 1, &rel, 4);
        p[5] = 0x90; p[6] = 0x90; p[7] = 0x90;
    }
    VirtualProtect((void*)CAMERA_FN, 8, old, &old);
    g_hooked = 1;
    klog("[CAM] hook installed (Scene_SetCamera entry)\r\n", 46);
}

static DWORD board_A(void)
{
    DWORD app = *(DWORD*)APP_PTR;
    DWORD prof;
    if (!app || IsBadReadPtr((void*)app, 0x230)) return 0;
    prof = *(DWORD*)(app + 0x220);
    if (!prof || IsBadReadPtr((void*)prof, 0x10)) return 0;
    return *(DWORD*)(prof + PROFILE_BOARD);
}

static void __thiscall level_start_impl(void* thisptr)
{
    (void)thisptr;
    g_lastBoardA = 0;
    g_cam_board[0] = 0; g_cam_board[1] = 0;
    if (g_bus) {
        float v = 0.0f;
        if (!hbus_get(g_bus, "cam.rate", &v) || v <= 0.0f || v >= 1.0f) {
            hbus_set(g_bus, "cam.rate", 0.05f);
            g_rate = 0.05f;
        } else g_rate = v;
        if (!hbus_get(g_bus, "cam.snap", &v) || v <= 0.0f) {
            hbus_set(g_bus, "cam.snap", 1.0f);
            g_snap = 1.0f;
        } else g_snap = v;
        if (!hbus_get(g_bus, "cam.trail", &v)) {
            hbus_set(g_bus, "cam.trail", 1.0f);
            g_trail = 1;
        } else g_trail = (v != 0.0f) ? 1 : 0;
    }
    klog("[CAM] level start: ghosts cleared\r\n", 36);
}

static void __thiscall game_update_impl(void* thisptr)
{
    DWORD b;
    (void)thisptr;
    ensure_hook();
    b = board_A();
    if (b && b != g_lastBoardA) {
        g_lastBoardA = b;
        g_cam_board[0] = 0; g_cam_board[1] = 0;
    }
    if (++g_ticks >= 120) {
        float v = 0.0f;
        g_ticks = 0;
        if (g_bus) {
            if (hbus_get(g_bus, "cam.rate", &v) && v > 0.0f && v < 1.0f)
                g_rate = v;
            if (hbus_get(g_bus, "cam.snap", &v) && v > 0.0f)
                g_snap = v;
            if (hbus_get(g_bus, "cam.trail", &v))
                g_trail = (v != 0.0f) ? 1 : 0;
        }
    }
}

static void __thiscall init_impl(void* thisptr, void* modApi)
{
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    klog("INIT log=trail_cam.log rate=0.05 snap=1.0 (locus copy)\r\n", 55);
}


static void __thiscall sc_dtor_impl(void* thisptr) { (void)thisptr; }
static const char* __thiscall get_mod_name_impl(void* thisptr) {
    (void)thisptr; return "trail_cam";
}
static const char* __thiscall get_author_impl(void* thisptr) {
    (void)thisptr; return "RodentRacer";
}
static const char* __thiscall get_version_impl(void* thisptr) {
    (void)thisptr; return "v01";
}
static const char* __thiscall get_contrib_impl(void* thisptr) {
    (void)thisptr; return "";
}
static void __thiscall ball_update_impl(void* thisptr) { (void)thisptr; }
static void __thiscall render_apply_impl(void* thisptr) { (void)thisptr; }
static void __thiscall button_toggle_impl(void* thisptr, int a) {
    (void)thisptr; (void)a;
}
static void __thiscall slider_change_impl(void* thisptr, int a, float b) {
    (void)thisptr; (void)a; (void)b;
}
static void __thiscall cycle_change_impl(void* thisptr, int a, int b) {
    (void)thisptr; (void)a; (void)b;
}
static void __thiscall event_collide_impl(void* thisptr) { (void)thisptr; }
static void __thiscall text_render_impl(void* thisptr) { (void)thisptr; }
static void __thiscall ball_bump_impl(void* thisptr) { (void)thisptr; }
static void __thiscall scene_end_impl(void* thisptr) { (void)thisptr; }

/* vtable: 17 entries, canonical order. */
static void* g_vtable[17] = {
    (void*)sc_dtor_impl,        // [0]
    (void*)get_mod_name_impl,   // [1]
    (void*)get_author_impl,     // [2]
    (void*)get_version_impl,    // [3]
    (void*)get_contrib_impl,    // [4]
    (void*)init_impl,           // [5]
    (void*)ball_update_impl,    // [6]
    (void*)render_apply_impl,   // [7]
    (void*)button_toggle_impl,  // [8]
    (void*)slider_change_impl,  // [9]
    (void*)cycle_change_impl,   // [10]
    (void*)game_update_impl,    // [11]
    (void*)event_collide_impl,  // [12]
    (void*)text_render_impl,    // [13]
    (void*)ball_bump_impl,      // [14]
    (void*)scene_end_impl,      // [15]
    (void*)level_start_impl,    // [16]
};

extern "C" __declspec(dllexport) void* CreateModInstance()
{
    static char inst[16];
    *(void**)inst = g_vtable;
    *(void**)(inst + 4) = NULL;
    return inst;
}