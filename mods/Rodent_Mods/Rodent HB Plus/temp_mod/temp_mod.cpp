/* temp_mod — temperature slowdown/speedup + colors.
 *
 * Reads LEVEL notes temp.gain / temp.cool (nonzero = actively heating /
 * cooling; magnitude scales the rate). Integrates temp.value in [-1,+1]
 * (+hot, -cold, drifts back to 0 when idle) and publishes it for the save
 * file and other mods. Applies per tick to every index-0 ball (P1 + twin):
 *   pace:  ball+0x1A0 speed_mult = 1 + 0.5*heat - 0.4*cold (min 0.2)
 *   color: ball+0x2AC/0x2B0/0x2B4 multiplier — hot red (1,1-h,1-h),
 *          cold blue (1-c,1-c,1), neutral (1,1,1)
 * Paused (board+0x874) = frozen. Level start reseeds temp.value to 0.
 * No keyboard, no balls created, no levels touched.
 */

#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define APP_PTR        0x005341E0
#define PROFILE_BOARD  0x0C
#define BOARD_PAUSED   0x874
#define LIST_COUNT     0x04
#define LIST_ITEMS     0x40C
#define BALL_LIST      0x29D4
#define BALL_IDX       0x18
#define BALL_SPEEDMUL  0x1A0
#define BALL_TINT      0x2AC

#define RATE_FULL      0.25f    /* temp units per second at gain/cools 1 */
#define RATE_IDLE      0.05f    /* drift back to 0 per second */
#define BOOST_MAX      0.5f     /* +50% speed at full heat (lava number) */
#define SLOW_MAX       0.4f     /* -40% speed at full cold */

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static float g_temp = 0.0f;
static int g_logged_tint = 0;

static void klog(const char* s, int n)
{
    HANDLE h;
    DWORD w;
    h = CreateFileA("temp_mod.log", FILE_APPEND_DATA, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, s, (DWORD)n, &w, NULL);
    CloseHandle(h);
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

static void apply_ball(DWORD ball, float heat, float cold)
{
    float mult, r, g, b;
    if (!ball || IsBadReadPtr((void*)ball, BALL_TINT + 4)) return;
    if (*(int*)(ball + BALL_IDX) != 0) return;
    mult = 1.0f + BOOST_MAX * heat - SLOW_MAX * cold;
    if (mult < 0.2f) mult = 0.2f;
    *(float*)(ball + BALL_SPEEDMUL) = mult;
    r = 1.0f - 0.7f * cold;
    g = 1.0f - 0.7f * (heat > cold ? heat : cold);
    b = 1.0f - 0.7f * heat;
    *(float*)(ball + BALL_TINT) = r;
    *(float*)(ball + BALL_TINT + 4) = g;
    *(float*)(ball + BALL_TINT + 8) = b;
}

static void __thiscall level_start_impl(void* thisptr)
{
    (void)thisptr;
    g_temp = 0.0f;
    g_logged_tint = 0;
    if (g_bus) hbus_set(g_bus, "temp.value", 0.0f);
    klog("[TEMP] level start: temp reset to 0\r\n", 39);
}

static void __thiscall game_update_impl(void* thisptr)
{
    DWORD board, list;
    int count, i;
    float gain = 0.0f, cool = 0.0f, heat, cold;
    char lbuf[96];
    int n;
    (void)thisptr;
    board = board_A();
    if (!board || IsBadReadPtr((void*)board, BOARD_PAUSED + 1)) return;
    if (*(BYTE*)(board + BOARD_PAUSED)) return;  /* frozen while paused */
    if (g_bus) {
        hbus_get(g_bus, "temp.gain", &gain);
        hbus_get(g_bus, "temp.cool", &cool);
    }
    g_temp += (gain - cool) * RATE_FULL / 60.0f;
    if (gain == 0.0f && cool == 0.0f) {
        if (g_temp > 0.0f) {
            g_temp -= RATE_IDLE / 60.0f;
            if (g_temp < 0.0f) g_temp = 0.0f;
        } else if (g_temp < 0.0f) {
            g_temp += RATE_IDLE / 60.0f;
            if (g_temp > 0.0f) g_temp = 0.0f;
        }
    }
    if (g_temp > 1.0f) g_temp = 1.0f;
    if (g_temp < -1.0f) g_temp = -1.0f;
    heat = g_temp > 0.0f ? g_temp : 0.0f;
    cold = g_temp < 0.0f ? -g_temp : 0.0f;
    if (g_bus) hbus_set(g_bus, "temp.value", g_temp);
    list = board + BALL_LIST;
    if (IsBadReadPtr((void*)list, LIST_ITEMS + 4)) return;
    count = *(int*)(list + LIST_COUNT);
    if (count < 0 || count > 64) return;
    for (i = 0; i < count; i++) {
        DWORD ball = *(DWORD*)(*(DWORD*)(list + LIST_ITEMS) + i * 4);
        if (!g_logged_tint && ball &&
            !IsBadReadPtr((void*)ball, BALL_TINT + 12)) {
            int* ip = (int*)(ball + BALL_TINT);
            n = wsprintfA(lbuf, "[TEMP] tint pre-write bits=%d %d %d\r\n",
                          ip[0], ip[1], ip[2]);
            klog(lbuf, n);
            g_logged_tint = 1;
        }
        apply_ball(ball, heat, cold);
    }
}

static void __thiscall init_impl(void* thisptr, void* modApi)
{
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    if (g_bus) {
        hbus_set(g_bus, "temp.gain", 0.0f);
        hbus_set(g_bus, "temp.cool", 0.0f);
        hbus_set(g_bus, "temp.value", 0.0f);
    }
    klog("INIT log=temp_mod.log in=temp.gain/temp.cool out=temp.value\r\n", 58);
}

/* vtable stubs + canonical layout */
static void __thiscall sc_dtor_impl(void* thisptr) { (void)thisptr; }
static const char* __thiscall get_mod_name_impl(void* thisptr) {
    (void)thisptr; return "temp_mod";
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
