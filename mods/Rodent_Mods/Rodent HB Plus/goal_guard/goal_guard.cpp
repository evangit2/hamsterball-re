/*
 * goal_guard.cpp — HamsterBus goal guard as a standalone HB+ mod (MinGW).
 *
 * Port of the bass-proxy 8ball_goal_fix (RodentRacer, mods/_WIP 8ball_goal_fix).
 * Original stays as is; this port lives in Rodent HB Plus.
 *
 * The game's N:GOAL handler multiplies the touching ball's player index by
 * 0xA0 to find its score slot — but an 8-ball's index is -1, so it writes
 * to garbage and the finish dies. (The sibling E:LIMIT handler has a guard;
 * the goal one just forgot it.) This port installs the same three guards:
 *   Patch 1 (0x40CF64): "finished" flag writes -> skip to camera code.
 *   Patch 2 (0x40D03A): "show results" flag -> skip to status epilogue.
 *   Patch 3 (0x40CA33): E:ACTION(SCORE) float write -> pop FPU, skip block.
 * .text installs are lazy one-shot from game_update (never DllMain),
 * verify-or-skip (log, no popups).
 *
 * Bus behaviour: the skip paths of patches 1+2 record the touching ball
 * ([EBP+0x18] is player_index, so EBP is the ball: size [EBP+0x284],
 * AI flag [EBP+0xC74], pointer itself). On the next game_update the mod
 * publishes:
 *   goal.npc_size   (LEVEL note: the recorded radius)
 *   goal.npc_chrome (LEVEL note: 1 = chrome (AI flag clear), 0 = standard)
 *   goal.npc_type   (LEVEL note: shared type index 0-6, stamp wins)
 *   goal.npc_first  (PULSE bell, rung after the notes)
 * once per race (latch resets on sys.race_reset / level / scene). Sizes
 * outside 1..500 are logged, not published.
 *
 * Log: goal_guard.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define BALL_RADIUS_OFF 0x284
#define BALL_AI_OFF 0xC74

/* Recorded by the cave skip paths (EBP = touching ball). */
static volatile LONG g_npc_pending = 0;
static volatile LONG g_npc_size_bits = 0;
static volatile LONG g_npc_chrome = 0;
static volatile LONG g_npc_ball = 0;

static void* g_api = NULL;
static hbus_t* g_bus = NULL;
static int g_installed = 0;
static int g_reported = 0;
static LONG c_reset = 0;

static void glog(const char *msg, int len)
{
    HANDLE h = CreateFileA("goal_guard.log", FILE_APPEND_DATA,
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

static int verify_bytes(BYTE *addr, const BYTE *exp, int len)
{
    int i;
    if (IsBadReadPtr(addr, len)) return 0;
    for (i = 0; i < len; i++) {
        if (addr[i] != exp[i]) return 0;
    }
    return 1;
}

/* Emitter for the shared record block (skip paths of patches 1+2):
 *   MOV [pending],1 | MOV ECX,[EBP+0x284] | MOV [size],ECX |
 *   XOR ECX,ECX | CMP DWORD [EBP+0xC74],0 | SETZ CL | MOV [chrome],ECX |
 *   MOV [ball],EBP
 * (chrome = 1 when the AI flag is clear). Returns bytes emitted (43). */
static int emit_record(BYTE *p)
{
    int c = 0;
    p[c++]=0xC7; p[c++]=0x05;
    *(DWORD*)(p+c) = (DWORD)&g_npc_pending; c+=4;
    p[c++]=0x01; p[c++]=0x00; p[c++]=0x00; p[c++]=0x00;
    p[c++]=0x8B; p[c++]=0x8D;
    *(DWORD*)(p+c) = BALL_RADIUS_OFF; c+=4;
    p[c++]=0x89; p[c++]=0x0D;
    *(DWORD*)(p+c) = (DWORD)&g_npc_size_bits; c+=4;
    p[c++]=0x31; p[c++]=0xC9;
    p[c++]=0x83; p[c++]=0xBD;
    *(DWORD*)(p+c) = BALL_AI_OFF; c+=4;
    p[c++]=0x00;
    p[c++]=0x0F; p[c++]=0x94; p[c++]=0xC1;
    p[c++]=0x89; p[c++]=0x0D;
    *(DWORD*)(p+c) = (DWORD)&g_npc_chrome; c+=4;
    p[c++]=0x89; p[c++]=0x2D;
    *(DWORD*)(p+c) = (DWORD)&g_npc_ball; c+=4;
    return c; /* 43 */
}

static void write_jmp(BYTE *at, DWORD target)
{
    DWORD old;
    at[0] = 0xE9;
    *(DWORD*)(at + 1) = target - ((DWORD)at + 5);
    (void)old;
}

/* ---- one-shot installs (from game_update, never DllMain) ---- */
static void install_guards(void)
{
    DWORD base = (DWORD)exe_base();
    DWORD old;
    if (g_installed) return;
    g_installed = 1;

    /* Patch 1: 0x40CF64, 14 orig bytes, back 0x40CF73, skip 0x40CFA0. */
    {
        static const BYTE orig[] = {
            0x8B,0x45,0x18, 0x8B,0x8B,0x78,0x08,0x00,0x00,
            0x8D,0x04,0x80, 0xC1,0xE0,0x05, 0x03,0xC1 };
        BYTE *hook = (BYTE*)(base + 0xCF64);
        BYTE *cave;
        int c = 0;
        BYTE body[128];
        if (!verify_bytes(hook, orig, 14)) {
            glog("[guard] patch1 bytes mismatch, skipped\r\n", 41);
        } else {
            body[c++]=0x8B; body[c++]=0x45; body[c++]=0x18;
            body[c++]=0x83; body[c++]=0xF8; body[c++]=0x00;
            body[c++]=0x7C; body[c++]=16;
            body[c++]=0x8B; body[c++]=0x8B; body[c++]=0x78;
            body[c++]=0x08; body[c++]=0x00; body[c++]=0x00;
            body[c++]=0x8D; body[c++]=0x04; body[c++]=0x80;
            body[c++]=0xC1; body[c++]=0xE0; body[c++]=0x05;
            body[c++]=0x03; body[c++]=0xC1;
            {
                int back_at = c;
                body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                body[c++]=0x00; body[c++]=0x00;
                c += emit_record(body + c);
                {
                    int skip_at = c;
                    body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                    body[c++]=0x00; body[c++]=0x00;
                    cave = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE,
                                               PAGE_EXECUTE_READWRITE);
                    if (cave) {
                        memcpy(cave, body, c);
                        *(DWORD*)(cave + back_at + 1) =
                            (base + 0xCF73) - ((DWORD)cave + back_at) - 5;
                        *(DWORD*)(cave + skip_at + 1) =
                            (base + 0xCFA0) - ((DWORD)cave + skip_at) - 5;
                        if (VirtualProtect(hook, 14, PAGE_EXECUTE_READWRITE, &old)) {
                            hook[0] = 0xE9;
                            *(DWORD*)(hook + 1) = (DWORD)cave - (DWORD)hook - 5;
                            {
                                int i;
                                for (i = 5; i < 14; i++) hook[i] = 0x90;
                            }
                            VirtualProtect(hook, 14, old, &old);
                            FlushInstructionCache(GetCurrentProcess(), hook, 14);
                            glog("[guard] patch1 installed\r\n", 26);
                        }
                    }
                }
            }
        }
    }

    /* Patch 2: 0x40D03A, 15 orig bytes, back 0x40D04B, skip 0x40D05E. */
    {
        static const BYTE orig[] = {
            0x8B,0x45,0x18, 0x8B,0x8B,0x78,0x08,0x00,0x00,
            0x8D,0x04,0x80, 0xC1,0xE0,0x05, 0x8B,0xD1 };
        BYTE *hook = (BYTE*)(base + 0xD03A);
        BYTE *cave;
        int c = 0;
        BYTE body[128];
        if (!verify_bytes(hook, orig, 15)) {
            glog("[guard] patch2 bytes mismatch, skipped\r\n", 41);
        } else {
            body[c++]=0x8B; body[c++]=0x45; body[c++]=0x18;
            body[c++]=0x83; body[c++]=0xF8; body[c++]=0x00;
            body[c++]=0x7C; body[c++]=16;
            body[c++]=0x8B; body[c++]=0x8B; body[c++]=0x78;
            body[c++]=0x08; body[c++]=0x00; body[c++]=0x00;
            body[c++]=0x8D; body[c++]=0x04; body[c++]=0x80;
            body[c++]=0xC1; body[c++]=0xE0; body[c++]=0x05;
            body[c++]=0x8B; body[c++]=0xD1;
            {
                int back_at = c;
                body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                body[c++]=0x00; body[c++]=0x00;
                c += emit_record(body + c);
                {
                    int skip_at = c;
                    body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                    body[c++]=0x00; body[c++]=0x00;
                    cave = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE,
                                               PAGE_EXECUTE_READWRITE);
                    if (cave) {
                        memcpy(cave, body, c);
                        *(DWORD*)(cave + back_at + 1) =
                            (base + 0xD04B) - ((DWORD)cave + back_at) - 5;
                        *(DWORD*)(cave + skip_at + 1) =
                            (base + 0xD05E) - ((DWORD)cave + skip_at) - 5;
                        if (VirtualProtect(hook, 15, PAGE_EXECUTE_READWRITE, &old)) {
                            hook[0] = 0xE9;
                            *(DWORD*)(hook + 1) = (DWORD)cave - (DWORD)hook - 5;
                            {
                                int i;
                                for (i = 5; i < 15; i++) hook[i] = 0x90;
                            }
                            VirtualProtect(hook, 15, old, &old);
                            FlushInstructionCache(GetCurrentProcess(), hook, 15);
                            glog("[guard] patch2 installed\r\n", 26);
                        }
                    }
                }
            }
        }
    }

    /* Patch 3 (verbatim guard, no recording): 0x40CA33, 5 bytes. */
    {
        static const BYTE orig[] = { 0x8B,0x45,0x18, 0xD9,0xE0 };
        BYTE *hook = (BYTE*)(base + 0xCA33);
        BYTE *cave;
        int c = 0;
        BYTE body[128];
        if (!verify_bytes(hook, orig, 5)) {
            glog("[guard] patch3 bytes mismatch, skipped\r\n", 41);
        } else {
            body[c++]=0x8B; body[c++]=0x45; body[c++]=0x18;
            body[c++]=0x83; body[c++]=0xF8; body[c++]=0x00;
            body[c++]=0x7C; body[c++]=34;
            body[c++]=0xD9; body[c++]=0xE0;
            body[c++]=0x8D; body[c++]=0x14; body[c++]=0x80;
            body[c++]=0x8B; body[c++]=0x83; body[c++]=0x78;
            body[c++]=0x08; body[c++]=0x00; body[c++]=0x00;
            body[c++]=0xD1; body[c++]=0xE2;
            body[c++]=0xD8; body[c++]=0x64; body[c++]=0x10;
            body[c++]=0xE4; body[c++]=0x05; body[c++]=0x00; body[c++]=0x00;
            body[c++]=0x8D; body[c++]=0x84; body[c++]=0x10;
            body[c++]=0xE4; body[c++]=0x05; body[c++]=0x00; body[c++]=0x00;
            body[c++]=0xD9; body[c++]=0x18;
            {
                int back_at = c;
                body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                body[c++]=0x00; body[c++]=0x00;
                body[c++]=0xDD; body[c++]=0xD8;
                {
                    int skip_at = c;
                    body[c++]=0xE9; body[c++]=0x00; body[c++]=0x00;
                    body[c++]=0x00; body[c++]=0x00;
                    cave = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE,
                                               PAGE_EXECUTE_READWRITE);
                    if (cave) {
                        memcpy(cave, body, c);
                        *(DWORD*)(cave + back_at + 1) =
                            (base + 0xCA54) - ((DWORD)cave + back_at) - 5;
                        *(DWORD*)(cave + skip_at + 1) =
                            (base + 0xCA74) - ((DWORD)cave + skip_at) - 5;
                        if (VirtualProtect(hook, 5, PAGE_EXECUTE_READWRITE, &old)) {
                            hook[0] = 0xE9;
                            *(DWORD*)(hook + 1) = (DWORD)cave - (DWORD)hook - 5;
                            VirtualProtect(hook, 5, old, &old);
                            FlushInstructionCache(GetCurrentProcess(), hook, 5);
                            glog("[guard] patch3 installed\r\n", 26);
                        }
                    }
                }
            }
        }
    }
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Goal Guard"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    glog("[BUS] log=goal_guard.log guard v1\r\n", 37);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        glog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    if (!g_api || !g_bus) return;
    install_guards();

    if (hbus_poll(g_bus, "sys.race_reset", &c_reset)) {
        g_npc_pending = 0;
        g_reported = 0;
    }

    /* Consume one recording per race: notes first, then the bell.
     * Only "first" counts: if results are already showing (App+0x5F0),
     * the player finished properly and this touch came after. */
    if (g_npc_pending && !g_reported) {
        float size;
        LONG bits = g_npc_size_bits;
        LONG chrome = g_npc_chrome;
        int results_up = 0;
        LONG app = 0;
        memcpy(&size, &bits, 4);
        g_npc_pending = 0;
        g_reported = 1;
        if (!IsBadReadPtr((void*)0x5341E0, 4)) {
            app = *(LONG*)0x5341E0;
            if (app > 0x10000 && !IsBadReadPtr((void*)(app + 0x5F0), 1))
                results_up = (*(BYTE*)(app + 0x5F0)) ? 1 : 0;
        }
        if (results_up) {
            glog("[GOAL] npc touch after results, not first\r\n", 44);
        } else if (size >= 1.0f && size <= 500.0f) {
            int btype = BALLTYPE_UNKNOWN;
            if (g_npc_ball > 0x10000 && !IsBadReadPtr((void*)g_npc_ball, 0xD00))
                btype = hbus_classify_ball((void*)g_npc_ball);
            hbus_set(g_bus, "goal.npc_size", size);
            hbus_set(g_bus, "goal.npc_chrome", chrome ? 1.0f : 0.0f);
            hbus_set(g_bus, "goal.npc_type", (float)btype);
            hbus_ring(g_bus, "goal.npc_first");
            {
                char lbuf[96];
                int n = wsprintfA(lbuf, "[GOAL] npc first: size=%d chrome=%d type=%d\r\n",
                    (int)size, chrome ? 1 : 0, btype);
                glog(lbuf, n);
            }
        } else {
            char lbuf[96];
            int n = wsprintfA(lbuf, "[GOAL] unreadable ball, skipped\r\n");
            glog(lbuf, n);
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
static void __thiscall render_apply_impl(void*, void*, float*) {}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { g_npc_pending = 0; g_reported = 0; }
static void __thiscall level_start_impl(void*) { g_npc_pending = 0; g_reported = 0; }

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
