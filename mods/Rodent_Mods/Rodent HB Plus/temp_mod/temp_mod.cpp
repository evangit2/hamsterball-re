/* temp_mod — temperature slowdown/speedup + colors.
 *
 * Reads LEVEL notes temp.gain / temp.cool (nonzero = actively heating /
 * cooling; magnitude scales the rate). Integrates temp.value in [-1,+1]
 * (+hot, -cold, drifts back to 0 when idle) and publishes it for the save
 * file and other mods. temp.heat / temp.chill mirror the same state as
 * sticky floats and are WRITABLE (an external write is adopted instantly,
 * so writing temp.chill=1 is an instant max-chill). temp.freeze holds
 * seconds remaining (ticks down while unpaused, writable); while positive
 * the ball is hard-locked: speed_mult 0, position clamped to the spot
 * captured at freeze start, velocity (ball+0x17C) + acceleration
 * (ball+0x170) zeroed. temp.frozen PULSE rings once per freeze start.
 * Applies per tick to every index-0 ball (P1 + twin):
 *   pace:  ball+0x1A0 speed_mult = 1 + 0.5*heat - 0.4*cold (min 0.2,
 *          forced 0 while frozen)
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
#define BALL_SPEEDMUL 0x1A0
#define BALL_TINT      0x2AC
#define BALL_POS       0x164
#define BALL_ACC       0x170
#define BALL_VEL       0x17C

/* bus notes: temp.gain/temp.cool drive the value; temp.heat/temp.chill are
 * the same state as sticky floats (writable: external writes are adopted);
 * temp.freeze holds seconds remaining (ticks down, writable);
 * temp.frozen is a PULSE rung on freeze start. */
#define NOTE_GAIN   "temp.gain"
#define NOTE_COOL   "temp.cool"
#define NOTE_VALUE  "temp.value"
#define NOTE_HEAT   "temp.heat"
#define NOTE_CHILL  "temp.chill"
#define NOTE_FREEZE "temp.freeze"
#define NOTE_FROZEN "temp.frozen"

#define RATE_FULL      0.25f    /* temp units per second at gain/cools 1 */
#define RATE_IDLE      0.05f    /* drift back to 0 per second */
#define BOOST_MAX      0.5f     /* +50% speed at full heat (lava number) */
#define SLOW_MAX       0.4f     /* -40% speed at full cold */

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static float g_temp = 0.0f;
static int g_logged_tint = 0;
/* freeze state: seconds remaining, last published values (adopt external
 * edits), and the clamped spot captured at freeze start. */
static float g_freeze = 0.0f;
static float g_pub_heat = 0.0f;
static float g_pub_chill = 0.0f;
static float g_pub_freeze = 0.0f;
static float g_fx = 0.0f, g_fy = 0.0f, g_fz = 0.0f;
static int g_have_spot = 0;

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
    float *pos, *vel, *acc;
    if (!ball || IsBadReadPtr((void*)ball, BALL_TINT + 4)) return;
    if (*(int*)(ball + BALL_IDX) != 0) return;
    if (g_freeze > 0.0f) {
        /* hard freeze: no input (mult 0), clamp to the captured spot,
         * velocity + acceleration locked to 0. */
        *(float*)(ball + BALL_SPEEDMUL) = 0.0f;
        pos = (float*)(ball + BALL_POS);
        if (!g_have_spot) {
            g_fx = pos[0]; g_fy = pos[1]; g_fz = pos[2];
            g_have_spot = 1;
        }
        pos[0] = g_fx; pos[1] = g_fy; pos[2] = g_fz;
        vel = (float*)(ball + BALL_VEL);
        vel[0] = 0.0f; vel[1] = 0.0f; vel[2] = 0.0f;
        acc = (float*)(ball + BALL_ACC);
        acc[0] = 0.0f; acc[1] = 0.0f; acc[2] = 0.0f;
        heat = 0.0f; cold = 1.0f;  /* full-cold blue while frozen */
    }
    mult = 1.0f + BOOST_MAX * heat - SLOW_MAX * cold;
    if (mult < 0.2f) mult = 0.2f;
    if (g_freeze <= 0.0f) *(float*)(ball + BALL_SPEEDMUL) = mult;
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
    g_freeze = 0.0f;
    g_have_spot = 0;
    g_pub_heat = 0.0f; g_pub_chill = 0.0f; g_pub_freeze = 0.0f;
    if (g_bus) {
        hbus_set(g_bus, NOTE_VALUE, 0.0f);
        hbus_set(g_bus, NOTE_HEAT, 0.0f);
        hbus_set(g_bus, NOTE_CHILL, 0.0f);
        hbus_set(g_bus, NOTE_FREEZE, 0.0f);
    }
    klog("[TEMP] level start: temp reset to 0\r\n", 39);
}

static int feq(float a, float b)
{
    float d = a - b;
    if (d < 0.0f) d = -d;
    return d < 0.000001f;
}

static void __thiscall game_update_impl(void* thisptr)
{
    DWORD board, list;
    int count, i;
    float gain = 0.0f, cool = 0.0f, heat, cold;
    float ext_heat = 0.0f, ext_chill = 0.0f, ext_freeze = 0.0f;
    int have_heat = 0, have_chill = 0, have_freeze = 0;
    char lbuf[96];
    int n;
    (void)thisptr;
    board = board_A();
    if (!board || IsBadReadPtr((void*)board, BOARD_PAUSED + 1)) return;
    if (*(BYTE*)(board + BOARD_PAUSED)) return;  /* frozen while paused */
    if (g_bus) {
        hbus_get(g_bus, NOTE_GAIN, &gain);
        hbus_get(g_bus, NOTE_COOL, &cool);
        have_heat = hbus_get(g_bus, NOTE_HEAT, &ext_heat);
        have_chill = hbus_get(g_bus, NOTE_CHILL, &ext_chill);
        have_freeze = hbus_get(g_bus, NOTE_FREEZE, &ext_freeze);
    }
    /* adopt external heat/chill writes into the canonical value */
    if ((have_heat && !feq(ext_heat, g_pub_heat)) ||
        (have_chill && !feq(ext_chill, g_pub_chill))) {
        if (!have_heat) ext_heat = g_pub_heat;
        if (!have_chill) ext_chill = g_pub_chill;
        g_temp = ext_heat - ext_chill;
        if (g_temp > 1.0f) g_temp = 1.0f;
        if (g_temp < -1.0f) g_temp = -1.0f;
    } else {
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
    }
    /* freeze timer: adopt external edits, tick down, ring on start */
    if (have_freeze && !feq(ext_freeze, g_pub_freeze) && ext_freeze >= 0.0f)
        g_freeze = ext_freeze;
    if (g_freeze > 0.0f) {
        if (!g_have_spot && g_bus) hbus_ring(g_bus, NOTE_FROZEN);
        g_freeze -= 1.0f / 60.0f;
        if (g_freeze <= 0.0f) { g_freeze = 0.0f; g_have_spot = 0; }
    }
    heat = g_temp > 0.0f ? g_temp : 0.0f;
    cold = g_temp < 0.0f ? -g_temp : 0.0f;
    if (g_bus) {
        hbus_set(g_bus, NOTE_VALUE, g_temp);
        hbus_set(g_bus, NOTE_HEAT, heat);
        hbus_set(g_bus, NOTE_CHILL, cold);
        hbus_set(g_bus, NOTE_FREEZE, g_freeze);
    }
    g_pub_heat = heat; g_pub_chill = cold; g_pub_freeze = g_freeze;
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
        hbus_set(g_bus, NOTE_GAIN, 0.0f);
        hbus_set(g_bus, NOTE_COOL, 0.0f);
        hbus_set(g_bus, NOTE_VALUE, 0.0f);
        hbus_set(g_bus, NOTE_HEAT, 0.0f);
        hbus_set(g_bus, NOTE_CHILL, 0.0f);
        hbus_set(g_bus, NOTE_FREEZE, 0.0f);
    }
    klog("INIT log=temp_mod.log in=temp.gain/temp.cool/temp.heat/temp.chill/temp.freeze out=temp.value/temp.frozen\r\n", 103);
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
    (void)thisptr; return "v02";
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
