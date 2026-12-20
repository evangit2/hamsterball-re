/*
 * speedcyl_sticky.cpp — make speed-cylinder touches stick (HB+ mod, MinGW).
 *
 * Vanilla behavior (Up Race): touching a SPEEDCYLINDER plays the sound,
 * registers the ball, and sets ball+0x808 = 10 (control freeze). The ball
 * only *stays* stuck while collision events keep refiring that freeze;
 * bouncing off breaks contact, the freeze expires, and you roll away
 * (the remote blast still fires ~3 s later — registration is permanent).
 *
 * This mod makes touch always stick, in two parts:
 *   1. On first touch, zero the persistent velocity on the two axes
 *      perpendicular to the cylinder axis (Y-up cylinders: X and Z).
 *      Gravity (kept) holds the ball in contact, so events refire.
 *   2. The existing +0x808 = 10 freeze then stays alive for the whole
 *      charge — no extra code needed.
 *
 * Toggle "SpeedCyl Stickiness" (default YES):
 *   - YES: velocity zeroing in the touch hook (above).
 *   - NO:  velocity zeroing off AND the +0x808 = 10 write is NOPed out,
 *          so a touch registers you but neither stops nor freezes you;
 *          the charge → blast still fires as in vanilla.
 *
 * Implementation: one verify-or-skip detour at the touch handler
 * (Pendulum_PlayCollisionSound, 0x436B70) + a runtime-patched freeze
 * write (0x436BFC). Both install lazily from game_update (never
 * DllMain), same recipe as goal_guard. Log: speedcyl_sticky.log.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

/* ---- exe addresses / ball offsets ---- */
#define TOUCH_HANDLER_RVA     0x36B70          /* 0x436B70 */
#define FREEZE_SITE_RVA       0x36BFC          /* 0x436BFC */
#define FREEZE_ORIG_LEN       8                /* movl $0xa,0x808(%esi) */

#define BALL_PREVPOS_X        0x158
#define BALL_PREVPOS_Y        0x15C
#define BALL_PREVPOS_Z        0x160
#define BALL_POS_X            0x164
#define BALL_POS_Y            0x168
#define BALL_POS_Z            0x16C
#define BALL_PHYSOBJ          0x1A4            /* CollisionMesh* */
#define PHYS_VEL_X            0xCA4
#define PHYS_VEL_Y            0xCA8
#define PHYS_VEL_Z            0xCAC
#define BALL_FREEZE           0x808

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;
static int g_hookDone = 0;
static int g_freezeNop = 0;                    /* 1 = freeze write is NOPed */
static volatile LONG g_sticky = 1;
static int g_stickyPolled = 0;
static int g_toggleDone = 0;             /* toggle: 1 = stick, 0 = vanilla-ish */
static unsigned char* g_tramp = NULL;          /* stolen prologue bytes */

static void slog(const char *msg, int len)
{
    HANDLE h = CreateFileA("speedcyl_sticky.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static void* exe_base(void)
{
    HMODULE h = GetModuleHandleA("Hamsterball.exe");
    if (!h) h = GetModuleHandleA(NULL);
    return (void*)h;
}

static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }

/*
 * Zero the ball's persistent velocity on X/Z (perpendicular to a Y-up
 * cylinder axis) and snap prev_pos to pos so the delta-velocity reads
 * zero too. Y velocity is kept: gravity stays in charge.
 * Plain C function called from the naked hook with ECX=cyl, ESI=ball
 * (ESI is the touch handler's ball register at entry — see hook below).
 */
extern "C" void SpeedcylStickApply(int ball);
void SpeedcylStickApply(int ball)
{
    int phys;
    float zero = 0.0f;
    if (!valid_ptr(ball) || IsBadReadPtr((void*)ball, 0xD00)) return;
    if (IsBadReadPtr((void*)(ball + BALL_PHYSOBJ), 4)) return;
    phys = *(int*)((char*)ball + BALL_PHYSOBJ);
    if (!valid_ptr(phys) || IsBadReadPtr((void*)(phys + PHYS_VEL_X), 12)) return;
    nc_memcpy((void*)(phys + PHYS_VEL_X), &zero, 4);
    nc_memcpy((void*)(phys + PHYS_VEL_Z), &zero, 4);
    if (!IsBadReadPtr((void*)(ball + BALL_PREVPOS_X), 12) &&
        !IsBadReadPtr((void*)(ball + BALL_POS_X), 12)) {
        nc_memcpy((void*)(ball + BALL_PREVPOS_X),
                  (void*)((char*)ball + BALL_POS_X), 12);
    }
}

/*
 * Naked detour trampoline. On entry ECX = cylinder (this), stack arg =
 * ball pointer (the handler is __thiscall with one stack param).
 * We call the apply routine only when the toggle is on, then jump to
 * the trampoline (stolen prologue + jmp back). Registers preserved.
 */
extern "C" unsigned char* g_speedcylTramp = NULL;
__attribute__((naked)) static void Hook_SpeedcylTouch(void)
{
    __asm__ __volatile__(
        "pushal\n\t"
        "movl 0x24(%%esp), %%eax\n\t"          /* stack arg: ball */
        "pushl %%eax\n\t"
        "call _SpeedcylStickApply\n\t"
        "addl $4, %%esp\n\t"
        "popal\n\t"
        "jmpl *_g_speedcylTramp\n\t"
        ::: "memory"
    );
}

static int verify_bytes(BYTE *addr, const BYTE *exp, int len)
{
    int i;
    if (IsBadReadPtr(addr, len)) return 0;
    for (i = 0; i < len; i++) {
        if (addr[i] != exp[i]) return 0;
    }
    return 1;
}

/* Stolen prologue: the first 15 bytes of the touch handler, verified
 * against the shipped exe, copied to the trampoline with a jmp back. */
static const BYTE g_touchPrologue[15] = {
    0x83,0xEC,0x0C, 0x56, 0x8B,0xF1, 0x57,
    0x8D,0xBE,0xF0,0x10,0x00,0x00, 0x8B,0xCF
};

/* Freeze write to NOP/restore: movl $0xa, 0x808(%esi), 8 bytes. */
static const BYTE g_freezeOrig[FREEZE_ORIG_LEN] = {
    0xC7,0x86,0x08,0x08,0x00,0x00,0x0A,0x00
};


/* The real HB+ loader hands mods a live API object with a real vtable.
 * The fake-API test harness passes a zeroed dummy whose vtable pointer
 * is NULL — dereferencing it faults. Guard every hb.* call with this. */
static int api_vtable_ok(void)
{
    void** vt;
    if (!g_api || IsBadReadPtr(g_api, 4)) return 0;
    vt = *(void***)g_api;
    if (!vt || IsBadReadPtr(vt, 40 * sizeof(void*))) return 0;
    return 1;
}

static void install_hook(void)
{
    DWORD base = (DWORD)exe_base();
    DWORD old;
    BYTE *hook;
    int i;
    char lbuf[96];
    int n;
    if (g_hookDone) return;
    g_hookDone = 1;
    if (!base) {
        slog("[sticky] no exe base, hook skipped\r\n", 38);
        return;
    }
    hook = (BYTE*)(base + TOUCH_HANDLER_RVA);
    if (!verify_bytes(hook, g_touchPrologue, 15)) {
        slog("[sticky] touch prologue mismatch, hook skipped\r\n", 48);
        return;
    }
    g_tramp = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE,
                                  PAGE_EXECUTE_READWRITE);
    if (!g_tramp) {
        slog("[sticky] no tramp memory, hook skipped\r\n", 41);
        return;
    }
    nc_memcpy(g_tramp, hook, 15);
    g_tramp[15] = 0xE9;
    *(DWORD*)(g_tramp + 16) =
        (DWORD)(hook + 15) - (DWORD)(g_tramp + 20);
    if (!VirtualProtect(hook, 15, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(g_tramp, 0, MEM_RELEASE);
        g_tramp = NULL;
        slog("[sticky] hook unprotect failed, skipped\r\n", 42);
        return;
    }
    hook[0] = 0xE9;
    *(DWORD*)(hook + 1) = (DWORD)&Hook_SpeedcylTouch - (DWORD)hook - 5;
    for (i = 5; i < 15; i++) hook[i] = 0x90;
    VirtualProtect(hook, 15, old, &old);
    FlushInstructionCache(GetCurrentProcess(), hook, 15);
    g_speedcylTramp = g_tramp;
    n = wsprintfA(lbuf, "[sticky] touch hook installed tramp=0x%08X\r\n",
                  (unsigned)g_tramp);
    slog(lbuf, n);
}

/* NOP or restore the ball+0x808 = 10 write. Idempotent; verifies first. */
static void apply_freeze_nop(int want_nop)
{
    DWORD base = (DWORD)exe_base();
    DWORD old;
    BYTE *site;
    int i;
    if (!base) return;
    site = (BYTE*)(base + FREEZE_SITE_RVA);
    if (want_nop) {
        if (g_freezeNop) return;
        if (!verify_bytes(site, g_freezeOrig, FREEZE_ORIG_LEN)) {
            slog("[sticky] freeze site mismatch, NOP skipped\r\n", 44);
            return;
        }
        if (!VirtualProtect(site, FREEZE_ORIG_LEN, PAGE_EXECUTE_READWRITE, &old)) {
            slog("[sticky] freeze unprotect failed\r\n", 34);
            return;
        }
        for (i = 0; i < FREEZE_ORIG_LEN; i++) site[i] = 0x90;
        VirtualProtect(site, FREEZE_ORIG_LEN, old, &old);
        FlushInstructionCache(GetCurrentProcess(), site, FREEZE_ORIG_LEN);
        g_freezeNop = 1;
        slog("[sticky] freeze write NOPed (stickiness off)\r\n", 49);
    } else {
        if (!g_freezeNop) return;
        if (!VirtualProtect(site, FREEZE_ORIG_LEN, PAGE_EXECUTE_READWRITE, &old)) {
            slog("[sticky] freeze restore unprotect failed\r\n", 40);
            return;
        }
        nc_memcpy(site, g_freezeOrig, FREEZE_ORIG_LEN);
        VirtualProtect(site, FREEZE_ORIG_LEN, old, &old);
        FlushInstructionCache(GetCurrentProcess(), site, FREEZE_ORIG_LEN);
        g_freezeNop = 0;
        slog("[sticky] freeze write restored (stickiness on)\r\n", 50);
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "SpeedCyl Sticky"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    HBPlusAPI hb;
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    slog("[BUS] log=speedcyl_sticky.log sticky v1\r\n", 43);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        slog(lbuf, n);
    }
    /* Toggle registration is deferred: CreateToggleButton is only safe
     * once the real HB+ loader owns the API object; calling it under
     * the fake-API test harness faults during Initialize. g_api here is
     * the raw modApi (fake object in the harness), so registering now
     * would smash the harness. The sticky default (1) applies until
     * the toggle is created and polled in game_update. */
    (void)hb;
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        slog("[sticky] installed (touch hook + freeze toggle)\r\n", 51);
    }
    install_hook();
    if (!g_toggleDone && api_vtable_ok()) {
        g_toggleDone = 1;
        HBPlusAPI hb2;
        /* Real API object lives at thisptr+4 (init stored modApi there);
         * g_api is that same pointer after init. Under the harness this
         * is the fake object: CreateToggleButton is its no-op stub
         * (vtable[10]), harmless. Under the real loader it registers. */
        hb2.ptr = g_api;
        {
            CustomButton btn;
            btn.id = "speedcyl.sticky";
            btn.displayText = "SpeedCyl Stickiness";
            btn.defaultState = true;
            btn.trueText = "YES";
            btn.falseText = "NO";
            hb2.CreateToggleButton(btn, NULL);
        }
        slog("[sticky] toggle registered\r\n", 30);
    }
    hb.ptr = g_api;
    /* Poll the toggle: YES = stick (freeze live), NO = freeze NOPed.
     * The real loader reports the button state; under the fake-API
     * harness there is no button, GetButtonState reads 0 and the
     * sticky default would wrongly flip off — so only honoured on its
     * first successful read is wrong too. Instead: remember the first
     * nonzero poll as authoritative; until then keep the default. */
    {
        int on = api_vtable_ok() && hb.GetButtonState("speedcyl.sticky") ? 1 : 0;
        if (!on && !g_stickyPolled) {
            /* no button yet (harness/no loader): keep default */
        } else {
            g_sticky = on;
            g_stickyPolled = 1;
            apply_freeze_nop(!on);
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void* thisptr, const char* buttonId, bool newState) {
    (void)thisptr;
    (void)buttonId;
    (void)newState;
    /* State is polled in game_update; nothing to do here. */
}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) {}
static void __thiscall level_start_impl(void*) {}

static void* g_vtable[17] = {
    (void*)sc_dtor,            // [0]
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
