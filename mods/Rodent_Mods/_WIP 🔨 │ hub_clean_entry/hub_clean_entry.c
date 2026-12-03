/*
 * hub_clean_entry v13 — hub-world clean level entry: hide READY/SET/GO, live board.
 *
 * v13: spawn-gated instant GO. Flip board+0x3A4C done 0->1 on the spawn
 * TELEPORT (not on 0x3620>25, which goes live during load and burned the
 * whole banner life pre-spawn) + reset banner counter 29B8=800, so the
 * race runs natively live with the full 160-tick banner sweep from spawn.
 * v11 mod-side drive retained dormant as fallback.
 *
 * Gated by an EXTERNAL binary flag (hub_clean_entry.txt next to the DLL):
 *   ENABLE=1 -> clean entry active (numbers hidden, ball drivable at once)
 *   ENABLE=0 -> native behavior (countdown shows, ball gated by countdown)
 * Any outside tool/mod can flip the file; the mod re-reads it ~1/sec.
 * Missing file -> auto-created with ENABLE=1, treated as ON.
 *
 * Effects (in-race only, paused/goal/quit gated):
 *   - Countdown phases run their NATURAL course (banner shows full time).
 *   - 3-2-1 numbers hidden: 0x41B829 JE->JMP (6B: 0F 85 08 02 00 00
 *     becomes E9 09 02 00 00 90), taking the native countdown-done render
 *     path for the number section only. That section draws the phase
 *     textures readytext/settext/gotext.png (App+0x394/398/39C), so
 *     READY/SET/GO never draws. Banner (race name on yellow strip,
 *     0x41B743-0x41B81E) draws before the gate, untouched. Restored to JE
 *     when disabled.
 *   - Ball drivable during countdown: the game sets ball+0x808
 *     (impact_freeze, the same flag time_warp/level_warp use to stop
 *     steering) at race start; steering is dead while nonzero. The mod
 *     zeroes it per tick ONLY while done==0 (native owns it after).
 *     (Event/goal handlers keep their own countdown gates — untouched.)
 *   - board+0x4340 = 0.0f (HUD-global alpha: timer digits + Target + blot
 *     invisible). Restored to 1.0f when disabled.
 * The .text patch is verify-or-skip (exact bytes, else no write) and
 * applied only on state change, never blindly every tick.
 *
 * Provenance (all patterns verbatim from shipping RodentRacer mods):
 *   - BASS proxy exports + load_real_bass + DllMain/CreateThread/Sleep(2000)
 *     from level_warp/warp_mod_v8.c (v8.5 DONE)
 *   - Tick host 0x46C1F1 5B JMP (sig 5E 83 C4 08 C3) from warp_mod_v8.c
 *   - Board resolve App(0x5341E0)+0x220 profile +0x0C board (interact_trigger)
 *   - Pause gate board+0x874, quit gate App+0x159 (interact_trigger/hub_return)
 *   - Game-folder logs only, no MessageBox, no %TEMP%
 * Sites binary-verified on test_env exe via objdump (2026-12-02):
 *   0x41B821 mov al,[esi+0x3A4C] / 0x41B829 je 0x41BA37 (numbers) /
 *   0x41B83F/56/67 phase->App+0x394/398/39C (3/2/1 textures), banner at
 *   0x41B76C/7C3/7E0 draws before the gate.
 *   0x4085CB block is pure math (0x4BA754/0x458130, no stores) — not input;
 *   left native (v02 briefly opened it, reverted v03).
 * HUD-global alpha board+0x4340 per mknp_levels_plus (timer digits/Target).
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_clean_entry.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

/* ============ Diagnostic logging (vsnprintf supports %f) ============ */

static char g_logPath[MAX_PATH] = "";
static char g_cfgPath[MAX_PATH] = "";

static void diag_log(const char *msg) {
    HANDLE hFile;
    DWORD written;
    if (g_logPath[0] == '\0') return;
    hFile = CreateFileA(g_logPath,
        FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        SetFilePointer(hFile, 0, NULL, FILE_END);
        WriteFile(hFile, msg, (DWORD)strlen(msg), &written, NULL);
        WriteFile(hFile, "\r\n", 2, &written, NULL);
        CloseHandle(hFile);
    }
}

static void diag_logf(const char *fmt, ...) {
    char buf[512];
    va_list args;
    if (g_logPath[0] == '\0') return;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    diag_log(buf);
}

/* ============ BASS Proxy Exports (verbatim from warp_mod_v8.c) ============ */

static HMODULE g_hRealBass = NULL;

typedef int  (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD a, float b, int c, int d) {
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(a, b, c, d);
    return 1;
}

typedef int  (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
static BASS_MusicPlayEx_t real_BASS_MusicPlayEx = NULL;
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD a, DWORD b, BOOL c) {
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(a, b, c);
    return 1;
}

typedef int  (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
static BASS_SetConfig_t real_BASS_SetConfig = NULL;
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}

typedef int  (__stdcall *BASS_Init_t)(int, DWORD, DWORD, DWORD, void*);
static BASS_Init_t real_BASS_Init = NULL;
__declspec(dllexport) int __stdcall BASS_Init(int a, DWORD b, DWORD c, DWORD d, void* e) {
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

typedef int  (__stdcall *BASS_ChannelStop_t)(DWORD);
static BASS_ChannelStop_t real_BASS_ChannelStop = NULL;
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD a) {
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(a);
    return 1;
}

/* Extra BASS stubs */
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
        real_BASS_ChannelSetAttributes = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
        real_BASS_MusicPlayEx          = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
        real_BASS_SetConfig             = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig");
        real_BASS_Init                  = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init");
        real_BASS_Free                  = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free");
        real_BASS_Start                 = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start");
        real_BASS_Stop                  = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop");
        real_BASS_ErrorGetCode          = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
        real_BASS_MusicLoad             = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
        real_BASS_ChannelStop            = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    }
}

/* ============ Offsets ============ */

#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_GOAL_REACHED   0xCD0
#define BOARD_PAUSED_FLAG    0x874

#define BOARD_COUNTDOWN_DONE 0x3A4C  /* byte: 1 = countdown finished */
#define BOARD_BANNER_LIFE    0x29B8  /* int: 800->-800 at -10/tick (banner) */
#define BOARD_READY_COUNT    0x3620  /* int: >25 = engine ready signal */
#define BOARD_COUNTDOWN_PHASE 0x3A50 /* dword: 0..3, 3 = done */
#define BOARD_COUNTDOWN_TMR  0x3A54  /* float: per-phase timer */
#define BOARD_COUNTDOWN_SKIP 0x8B4   /* dword: nonzero = skip countdown */
#define BOARD_HUD_ALPHA      0x4340  /* float: HUD-global alpha (timer digits + Target + blot) */

/* Render gate (verify-or-skip, applied on state change only) */
#define HOOK_NUMBERS         0x0041B829  /* je 0x41BA37 (6B) over 3-2-1 number section */
static const BYTE NUMBERS_ON[6]  = { 0xE9, 0x09, 0x02, 0x00, 0x00, 0x90 }; /* jmp done-path */
static const BYTE NUMBERS_OFF[6] = { 0x0F, 0x85, 0x08, 0x02, 0x00, 0x00 }; /* native je */

/* Steering gate (v08, the native unblock): update-side input block reads
 * done=[edx+0x3A4C] at 0x4085C3 and skips all force computation while 0.
 * JE->JMP opens it; every other guard (ball+0x768/+0x2F9/+0x300/+0x324,
 * ghost +0x18, f808 decrement) stays native. */
#define HOOK_STEER           0x004085CB  /* je 0x408634 (2B) over force block */
static const BYTE STEER_ON[2]  = { 0xEB, 0x67 }; /* jmp: compute during countdown */
static const BYTE STEER_OFF[2] = { 0x74, 0x67 }; /* native je */

#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        0x0046C1F6

/* ============ External binary gate ============ */

static int g_enabled = 1;            /* cached flag: 1 = clean entry, 0 = native */
static DWORD g_lastCfgMs = 0;
static DWORD g_lastBoard = 0;
static int g_loggedBoard = 0;
static DWORD g_tickN = 0;
static int g_d768 = -1, g_d2F9 = -1, g_d300 = -1, g_d324 = -1; /* steer sub-gates */
static int g_bup = -1;  /* ball-buffer Up byte, for DIAG (v10 forward) */

static int is_valid_ptr(DWORD p) {
    return p && p >= 0x10000;
}

/* Read ENABLE=0/1 from hub_clean_entry.txt. Missing -> create default ON. */
static void read_config(void) {
    HANDLE h;
    char buf[256];
    DWORD read = 0, i;
    int val = -1;
    if (g_cfgPath[0] == '\0') return;
    h = CreateFileA(g_cfgPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        /* auto-create template default ON */
        HANDLE w = CreateFileA(g_cfgPath, GENERIC_WRITE, 0, NULL,
            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (w != INVALID_HANDLE_VALUE) {
            const char *tpl = "# hub_clean_entry gate (EXTERNAL binary flag)\r\n# Any tool/mod can flip this file live; re-read ~1/sec.\r\nENABLE=1\r\n";
            DWORD wr;
            WriteFile(w, tpl, (DWORD)strlen(tpl), &wr, NULL);
            CloseHandle(w);
        }
        g_enabled = 1;
        return;
    }
    if (!ReadFile(h, buf, sizeof(buf) - 1, &read, NULL)) {
        CloseHandle(h);
        return;
    }
    CloseHandle(h);
    if (read == 0) return;
    buf[read] = '\0';
    /* crude case-insensitive scan for ENABLE= */
    for (i = 0; i + 7 <= read; i++) {
        if ((buf[i]=='E'||buf[i]=='e') && (buf[i+1]=='N'||buf[i+1]=='n') &&
            (buf[i+2]=='A'||buf[i+2]=='a') && (buf[i+3]=='B'||buf[i+3]=='b') &&
            (buf[i+4]=='L'||buf[i+4]=='l') && (buf[i+5]=='E'||buf[i+5]=='e') &&
            buf[i+6]=='=') {
            char c = buf[i+7];
            if (c=='0') val = 0;
            else if (c=='1') val = 1;
            else if (c=='O'||c=='o') { /* ON/OFF */
                if ((buf[i+8]=='F'||buf[i+8]=='f')) val = 0;
                else val = 1;
            }
            break;
        }
    }
    if (val == 0 || val == 1) g_enabled = val;
}

static int GetApp(void) {
    if (IsBadReadPtr((void*)APP_PTR, 4)) return 0;
    return *(int*)APP_PTR;
}

/* verify-or-skip .text gate: returns 1 if written/verified, 0 if skipped */
static int g_gateState = -1;  /* -1 unknown, 0 native, 1 clean */

static int apply_gate(DWORD addr, const BYTE *want_on, const BYTE *want_off,
                      int len, int enable, const char *name) {
    const BYTE *want = enable ? want_on : want_off;
    if (IsBadReadPtr((void*)addr, len)) {
        diag_logf("gate %s unreadable - skipped", name);
        return 0;
    }
    if (memcmp((const void*)addr, want, len) == 0) return 1;  /* already set */
    if (memcmp((const void*)addr, enable ? want_off : want_on, len) != 0) {
        diag_logf("gate %s bytes mismatch - skipped (safe)", name);
        return 0;
    }
    {
        DWORD oldProt;
        VirtualProtect((void*)addr, len, PAGE_EXECUTE_READWRITE, &oldProt);
        memcpy((void*)addr, want, len);
        FlushInstructionCache(GetCurrentProcess(), (void*)addr, len);
        VirtualProtect((void*)addr, len, oldProt, &oldProt);
    }
    diag_logf("gate %s %s", name, enable ? "clean" : "native");
    return 1;
}

static int g_gateSteerState = -1;  /* -1 unknown, 0 native, 1 clean */

static void apply_gates(int enable) {
    if (enable == g_gateState) {
        /* numbers already in desired state; still ensure steer matches
         * (independent state so a half-applied boot self-heals) */
        if (enable == g_gateSteerState) return;
    }
    if (apply_gate(HOOK_NUMBERS, NUMBERS_ON, NUMBERS_OFF, 6,
                   enable, "numbers"))
        g_gateState = enable;
    if (apply_gate(HOOK_STEER, STEER_ON, STEER_OFF, 2,
                   enable, "steer"))
        g_gateSteerState = enable;
}

#define APP_INPUT_MGR          0x180
#define INMGR_KBD_BUF          0x44C  /* 256B DirectInput kbd state */
#define DIK_UP                 0xC8
#define DIK_DOWN               0xD0
#define DIK_LEFT               0xCB
#define DIK_RIGHT              0xCD
#define BALL_IMPACT_FREEZE       0x808
#define BOARD_BALL_LIST        0x29D4  /* AthenaList: +0x04 count, +0x40C items */

/* Countdown diag (v06): every 15 ticks while done==0, log what the game
 * sees: phase, impact_freeze, acc, pos, and the game's own Up key byte. */
static void diag_countdown_state(int app, int board) {
    int mgr, up, f808, ph;
    int b, items, cnt;
    float ax, az, px, pz;
    if ((g_tickN % 15) != 0) return;
    if (IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_DONE), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE)) != 0) return;
    ph = -1;
    if (!IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_PHASE), 4))
        ph = *(int*)((char*)board + BOARD_COUNTDOWN_PHASE);
    cnt = 0; b = 0;
    if (!IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 4), 4))
        cnt = *(int*)((char*)board + BOARD_BALL_LIST + 4);
    if (cnt >= 1 && cnt <= 16 &&
        !IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 0x40C), 4)) {
        items = *(int*)((char*)board + BOARD_BALL_LIST + 0x40C);
        if (is_valid_ptr((DWORD)items) &&
            !IsBadReadPtr((void*)items, 4)) {
            b = *(int*)items;
            if (!is_valid_ptr((DWORD)b)) b = 0;
        }
    }
    f808 = -1; ax = 0; az = 0; px = 0; pz = 0;
    if (b) {
        if (!IsBadReadPtr((void*)(b + BALL_IMPACT_FREEZE), 4))
            f808 = *(int*)((char*)b + BALL_IMPACT_FREEZE);
        if (!IsBadReadPtr((void*)(b + 0x170), 8)) {
            ax = *(float*)((char*)b + 0x170);
            az = *(float*)((char*)b + 0x178);
        }
        if (!IsBadReadPtr((void*)(b + 0x164), 8)) {
            px = *(float*)((char*)b + 0x164);
            pz = *(float*)((char*)b + 0x16C);
        }
        /* v08: steer-block sub-gates live here (0x408590+); log them */
        if (!IsBadReadPtr((void*)(b + 0x768), 1))
            g_d768 = *((unsigned char*)((char*)b + 0x768));
        if (!IsBadReadPtr((void*)(b + 0x2F9), 1))
            g_d2F9 = *((unsigned char*)((char*)b + 0x2F9));
        if (!IsBadReadPtr((void*)(b + 0x300), 4))
            g_d300 = *(int*)((char*)b + 0x300);
        if (!IsBadReadPtr((void*)(b + 0x324), 1))
            g_d324 = *((unsigned char*)((char*)b + 0x324));
        /* v09: no synthetic input. Real keys flow natively through the
         * game's own buffers now that the steer gate (0x4085CB) and
         * impact_freeze clearing are open; the mod only READS key state
         * for DIAG. (v07/v08 wrote 0x80 here as a rig demo aid.) */
    }
    up = -1;
    if (!IsBadReadPtr((void*)(app + APP_INPUT_MGR), 4)) {
        mgr = *(int*)((char*)app + APP_INPUT_MGR);
        if (is_valid_ptr((DWORD)mgr) &&
            !IsBadReadPtr((void*)(mgr + INMGR_KBD_BUF + DIK_UP), 1)) {
            up = *((unsigned char*)((char*)mgr + INMGR_KBD_BUF + DIK_UP));
            /* v09: read-only. Native steering path drives the ball from
             * real keys (steer gate + impact_freeze open); synthetic
             * writes removed. */
        }
    }
    diag_logf("DIAG done=0 ph=%d f808=%d up=%d bup=%d ax=%.2f az=%.2f x=%.0f z=%.0f g768=%d g2f9=%d g300=%d g324=%d",
        ph, f808, up, g_bup, ax, az, px, pz, g_d768, g_d2F9, g_d300, g_d324);
}

/* v13: spawn-gated instant GO. v12 flipped done as soon as board+0x3620 > 25
 * with a ball present — but that signal goes live DURING LOAD, and the banner
 * counter 29B8 ticks 800->-800 (-10/tick) from board init regardless of done
 * (done==0 floors at 0, done==1 floors at -800; ticker 0x419E53-0x419E71,
 * render kill-all at 0x41B72D). So v12 burned the whole 160-tick banner life
 * during load: rig frames show no strip from the very first gameplay frame.
 * Fix: flip only on the spawn TELEPORT (single-tick discontinuity; load
 * physics is continuous) and reset 29B8=800 on the same tick, giving the full
 * native 160-tick banner sweep starting at spawn. A 30s wall-clock fallback
 * covers boards where no discontinuity is ever seen. Re-asserted every tick
 * after flip (idempotent); logged once per board. */
static DWORD g_flippedBoard = 0;
static DWORD g_prevBoard = 0;
static float g_prevX = 0, g_prevY = 0, g_prevZ = 0;
static int g_havePrev = 0;
static DWORD g_boardFirstMs = 0;

static void instant_go(int board) {
    int cnt, items, ready, b0, teleported;
    float x, y, z, dx, dy, dz;
    if ((DWORD)board != g_prevBoard) {
        g_prevBoard = (DWORD)board;
        g_havePrev = 0;
        g_boardFirstMs = GetTickCount();
    }
    if (IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_DONE), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE)) != 0) return;
    if (IsBadReadPtr((void*)(board + BOARD_READY_COUNT), 4)) return;
    ready = *(int*)((char*)board + BOARD_READY_COUNT) > 25;
    if (!ready) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 4), 4)) return;
    cnt = *(int*)((char*)board + BOARD_BALL_LIST + 4);
    if (cnt < 1 || cnt > 16) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 0x40C), 4)) return;
    items = *(int*)((char*)board + BOARD_BALL_LIST + 0x40C);
    if (!is_valid_ptr((DWORD)items)) return;
    if (IsBadReadPtr((void*)items, 4)) return;
    b0 = *(int*)items;
    if (!is_valid_ptr((DWORD)b0)) return;
    if (IsBadReadPtr((void*)(b0 + 0x164), 12)) return;
    x = *(float*)((char*)b0 + 0x164);
    y = *(float*)((char*)b0 + 0x168);
    z = *(float*)((char*)b0 + 0x16C);
    if (x != x || y != y || z != z) return;  /* NaN pre-spawn: no data yet */
    if (!g_havePrev) {
        /* First sighting. If the ball is born AT spawn (sane non-origin
         * pos on first read) there is no observable jump, so flip now.
         * Origin first read = ball existed pre-spawn: stash and watch. */
        g_prevX = x; g_prevY = y; g_prevZ = z;
        g_havePrev = 1;
        if (x == 0.0f && y == 0.0f && z == 0.0f) return;
        if (x < -50000.0f || x > 50000.0f ||
            y < -50000.0f || y > 50000.0f ||
            z < -50000.0f || z > 50000.0f) return;  /* insane: no data */
        teleported = 2;  /* born at spawn */
    } else {
        dx = x - g_prevX; dy = y - g_prevY; dz = z - g_prevZ;
        teleported = ((g_prevX == 0.0f && g_prevY == 0.0f && g_prevZ == 0.0f &&
                       (x != 0.0f || y != 0.0f || z != 0.0f)) ||
                      (dx * dx + dy * dy + dz * dz) > 400.0f);  /* >20u */
        g_prevX = x; g_prevY = y; g_prevZ = z;
        if (!teleported && (GetTickCount() - g_boardFirstMs) <= 30000) return;
        if (!teleported) teleported = 3;  /* 30s fallback */
    }
    {
        DWORD wp;
        if (VirtualProtect((void*)(board + BOARD_COUNTDOWN_DONE), 1,
                PAGE_EXECUTE_READWRITE, &wp)) {
            *((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE)) = 1;
            VirtualProtect((void*)(board + BOARD_COUNTDOWN_DONE), 1, wp, &wp);
        }
        if (VirtualProtect((void*)(board + BOARD_BANNER_LIFE), 4,
                PAGE_EXECUTE_READWRITE, &wp)) {
            *(int*)((char*)board + BOARD_BANNER_LIFE) = 800;
            VirtualProtect((void*)(board + BOARD_BANNER_LIFE), 4, wp, &wp);
        }
    }
    if ((DWORD)board != g_flippedBoard) {
        g_flippedBoard = (DWORD)board;
        diag_logf("instant GO applied board=0x%08X (%s x=%.0f z=%.0f)",
            (unsigned)board, teleported == 2 ? "born at spawn" :
            teleported == 3 ? "30s fallback" : "spawn teleport",
            x, z);
    }
}

/* v10: arrow forwarding. The steer block (0x4085D3+, path C at
 * 0x408E06) reads keys from the BALL's input buffer ([ball+0x10]+0x44C),
 * not the App+0x180 buffer. Real keys demonstrably reach the App buffer
 * (DIAG up=128) while the ball sits frozen, so during done==0 copy the
 * four arrow bytes App->ball verbatim each tick. No synthesis: unheld
 * keys copy 0x00 the same as held keys copy 0x80. */

static void forward_arrows(int board, int app) {
    int done, cnt, items, i, mgr, b;
    static const unsigned char codes[4] = { DIK_UP, DIK_DOWN, DIK_LEFT, DIK_RIGHT };
    if (IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_DONE), 1)) return;
    done = *((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE));
    if (done != 0) return;
    if (IsBadReadPtr((void*)(app + APP_INPUT_MGR), 4)) return;
    mgr = *(int*)((char*)app + APP_INPUT_MGR);
    if (!is_valid_ptr((DWORD)mgr)) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 4), 4)) return;
    cnt = *(int*)((char*)board + BOARD_BALL_LIST + 4);
    if (cnt < 1 || cnt > 16) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 0x40C), 4)) return;
    items = *(int*)((char*)board + BOARD_BALL_LIST + 0x40C);
    if (!is_valid_ptr((DWORD)items)) return;
    for (i = 0; i < cnt; i++) {
        int b10, k;
        if (IsBadReadPtr((void*)(items + i * 4), 4)) break;
        b = *(int*)(items + i * 4);
        if (!is_valid_ptr((DWORD)b)) continue;
        if (IsBadReadPtr((void*)(b + 0x10), 4)) continue;
        b10 = *(int*)((char*)b + 0x10);
        if (!is_valid_ptr((DWORD)b10)) continue;
        for (k = 0; k < 4; k++) {
            unsigned char v = 0;
            if (!IsBadReadPtr((void*)(mgr + INMGR_KBD_BUF + codes[k]), 1))
                v = *((unsigned char*)((char*)mgr + INMGR_KBD_BUF + codes[k]));
            if (IsBadReadPtr((void*)(b10 + INMGR_KBD_BUF + codes[k]), 1))
                continue;
            {
                DWORD wp;
                if (VirtualProtect((void*)(b10 + INMGR_KBD_BUF + codes[k]), 1,
                        PAGE_EXECUTE_READWRITE, &wp)) {
                    *((unsigned char*)((char*)b10 + INMGR_KBD_BUF + codes[k])) = v;
                    VirtualProtect((void*)(b10 + INMGR_KBD_BUF + codes[k]), 1, wp, &wp);
                }
            }
            if (codes[k] == DIK_UP && i == 0) g_bup = v;
        }
    }
}

/* v11: mod-side countdown drive — SUPERSEDED by v12 instant GO (native
 * producer runs, so this is dormant fallback; left in source intentionally).
 * Original note: native input->force dead while done==0; mod applied
 * camera-relative arrow force itself (yaw = ball+0x198, 30 u/s * dt). */
static DWORD g_lastDriveMs = 0;

static void countdown_drive(int board) {
    int done, cnt, items, i;
    DWORD now;
    float dt, yaw, rad, fx, fz;
    float dx_up, dz_up, dx_rt, dz_rt;
    static const unsigned char codes[4] = { DIK_UP, DIK_DOWN, DIK_LEFT, DIK_RIGHT };
    if (IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_DONE), 1)) return;
    done = *((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE));
    now = GetTickCount();
    if (done != 0) { g_lastDriveMs = now; return; }
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 4), 4)) return;
    cnt = *(int*)((char*)board + BOARD_BALL_LIST + 4);
    if (cnt < 1 || cnt > 16) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 0x40C), 4)) return;
    items = *(int*)((char*)board + BOARD_BALL_LIST + 0x40C);
    if (!is_valid_ptr((DWORD)items)) return;
    dt = (float)(now - g_lastDriveMs) / 1000.0f;
    g_lastDriveMs = now;
    if (dt <= 0.0f || dt > 0.25f) return;
    for (i = 0; i < cnt; i++) {
        int b, b10, k;
        float held[4] = { 0, 0, 0, 0 };
        if (IsBadReadPtr((void*)(items + i * 4), 4)) break;
        b = *(int*)(items + i * 4);
        if (!is_valid_ptr((DWORD)b)) continue;
        if (IsBadReadPtr((void*)(b + 0x10), 4)) continue;
        b10 = *(int*)((char*)b + 0x10);
        if (!is_valid_ptr((DWORD)b10)) continue;
        if (IsBadReadPtr((void*)(b + 0x198), 4)) continue;
        yaw = *(float*)((char*)b + 0x198);
        for (k = 0; k < 4; k++) {
            if (IsBadReadPtr((void*)(b10 + INMGR_KBD_BUF + codes[k]), 1))
                continue;
            if (*((unsigned char*)((char*)b10 + INMGR_KBD_BUF + codes[k])) == 0x80)
                held[k] = 1.0f;
        }
        if (!held[0] && !held[1] && !held[2] && !held[3]) continue;
        rad = yaw * 3.14159265f / 180.0f;
        dx_up = -(float)sin(rad); dz_up = -(float)cos(rad);
        rad = (yaw - 90.0f) * 3.14159265f / 180.0f;
        dx_rt = -(float)sin(rad); dz_rt = -(float)cos(rad);
        fx = (held[0] * dx_up - held[1] * dx_up
            + held[3] * dx_rt - held[2] * dx_rt) * 30.0f * dt;
        fz = (held[0] * dz_up - held[1] * dz_up
            + held[3] * dz_rt - held[2] * dz_rt) * 30.0f * dt;
        if (fx == 0.0f && fz == 0.0f) continue;
        if (IsBadReadPtr((void*)(b + 0x170), 8)) continue;
        {
            DWORD wp;
            if (VirtualProtect((void*)(b + 0x170), 8,
                    PAGE_EXECUTE_READWRITE, &wp)) {
                *(float*)((char*)b + 0x170) += fx;
                *(float*)((char*)b + 0x178) += fz;
                VirtualProtect((void*)(b + 0x170), 8, wp, &wp);
            }
        }
    }
}

/* Native input unblock (time_warp/level_warp mechanism): the game sets
 * ball+0x808 (impact_freeze) at race start and decrements it per tick;
 * steering is disabled while nonzero. Zero it per tick during the
 * countdown window only (done==0); native owns it after. */
static void clear_impact_freeze(int board) {
    int done, cnt, items, i;
    if (IsBadReadPtr((void*)(board + BOARD_COUNTDOWN_DONE), 1)) return;
    done = *((unsigned char*)((char*)board + BOARD_COUNTDOWN_DONE));
    if (done != 0) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 4), 4)) return;
    cnt = *(int*)((char*)board + BOARD_BALL_LIST + 4);
    if (cnt < 1 || cnt > 16) return;
    if (IsBadReadPtr((void*)(board + BOARD_BALL_LIST + 0x40C), 4)) return;
    items = *(int*)((char*)board + BOARD_BALL_LIST + 0x40C);
    if (!is_valid_ptr((DWORD)items)) return;
    for (i = 0; i < cnt; i++) {
        int b;
        if (IsBadReadPtr((void*)(items + i * 4), 4)) break;
        b = *(int*)(items + i * 4);
        if (!is_valid_ptr((DWORD)b)) continue;
        if (IsBadReadPtr((void*)(b + BALL_IMPACT_FREEZE), 4)) continue;
        if (*(int*)((char*)b + BALL_IMPACT_FREEZE) != 0)
            *(int*)((char*)b + BALL_IMPACT_FREEZE) = 0;
    }
}

/* ============ Tick handler ============ */

static void tick_handler(void) {
    int app, profile, board;
    DWORD now;
    DWORD oldProt;
    g_tickN++;

    app = GetApp();
    if (!app) return;
    if (IsBadReadPtr((void*)(app + APP_QUIT_FLAG), 1)) return;
    if (*((unsigned char*)app + APP_QUIT_FLAG) != 0) return;  /* exiting */

    profile = 0;
    if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4))
        profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (!is_valid_ptr((DWORD)profile)) return;

    board = 0;
    if (!IsBadReadPtr((void*)(profile + PROFILE_BOARD_PTR), 4))
        board = *(int*)((char*)profile + PROFILE_BOARD_PTR);
    if (!is_valid_ptr((DWORD)board)) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG), 1)) return;
    if (*((unsigned char*)((char*)board + BOARD_PAUSED_FLAG)) != 0) return;  /* paused */
    if (IsBadReadPtr((void*)(board + BOARD_GOAL_REACHED), 1)) return;
    if (*((char*)board + BOARD_GOAL_REACHED) != 0) return;

    /* throttle config re-read: every ~1s */
    now = GetTickCount();
    if (now - g_lastCfgMs > 1000) {
        int prev = g_enabled;
        g_lastCfgMs = now;
        read_config();
        if (g_enabled != prev)
            diag_logf("gate ENABLE=%d", g_enabled);
    }

    if ((DWORD)board != g_lastBoard) {
        g_lastBoard = (DWORD)board;
        g_loggedBoard = 0;
    }

    /* .text gates follow ENABLE live (idempotent, change-only) */
    apply_gates(g_enabled);

    if (!g_enabled) {
        /* restore HUD alpha once when returning to native mid-board */
        if (!IsBadReadPtr((void*)(board + BOARD_HUD_ALPHA), 4)) {
            float a = *(float*)((char*)board + BOARD_HUD_ALPHA);
            if (a == 0.0f) {
                if (VirtualProtect((void*)(board + BOARD_HUD_ALPHA), 4,
                        PAGE_EXECUTE_READWRITE, &oldProt)) {
                    *(float*)((char*)board + BOARD_HUD_ALPHA) = 1.0f;
                    VirtualProtect((void*)(board + BOARD_HUD_ALPHA), 4, oldProt, &oldProt);
                }
            }
        }
        return;
    }

    /* hide timer/target: HUD-global alpha 0 (phases/banner run native) */
    if (IsBadReadPtr((void*)(board + BOARD_HUD_ALPHA), 4)) return;
    if (VirtualProtect((void*)(board + BOARD_HUD_ALPHA), 4,
            PAGE_EXECUTE_READWRITE, &oldProt)) {
        *(float*)((char*)board + BOARD_HUD_ALPHA) = 0.0f;
        VirtualProtect((void*)(board + BOARD_HUD_ALPHA), 4, oldProt, &oldProt);
    }

    /* native unblock: clear impact_freeze during countdown (time_warp flag) */
    clear_impact_freeze(board);
    /* v10: forward real arrow state App->ball buffer during countdown */
    forward_arrows(board, app);
    /* v12: instant GO supersedes mod-side drive (native producer live) */
    instant_go(board);
    diag_countdown_state(app, board);

    if (!g_loggedBoard) {
        g_loggedBoard = 1;
        diag_logf("clean entry active board=0x%08X (numbers hidden, input live, alpha 0)", (unsigned)board);
    } else if ((g_tickN % 600) == 1) {
        diag_logf("still clean board=0x%08X ENABLE=1", (unsigned)board);
    }
}

/* ============ Raw byte stubs ============ */

static BYTE *g_tick_cave = NULL;

static BYTE *alloc_exec(int size) {
    return (BYTE*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
}

static void patch_bytes(DWORD addr, BYTE *buf, int len) {
    DWORD oldProt;
    VirtualProtect((void*)addr, len, PAGE_EXECUTE_READWRITE, &oldProt);
    memcpy((void*)addr, buf, len);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, len);
    VirtualProtect((void*)addr, len, oldProt, &oldProt);
}

static void build_tick_hook(void) {
    static const BYTE expect[5] = { 0x5E, 0x83, 0xC4, 0x08, 0xC3 };
    int i;
    BYTE *c;
    BYTE patch[5];
    if (memcmp((const void*)HOOK_TICK, expect, 5) != 0) {
        diag_log("HOOK: tick epilogue bytes mismatch - skipped (safe)");
        return;
    }
    g_tick_cave = alloc_exec(64);
    if (!g_tick_cave) return;
    c = g_tick_cave;
    i = 0;
    c[i++] = 0x60;                                   /* pushad */
    c[i++] = 0x9C;                                   /* pushfd */
    c[i++] = 0xB8;                                   /* mov eax, tick_handler */
    *(DWORD*)(c + i) = (DWORD)&tick_handler; i += 4;
    c[i++] = 0xFF; c[i++] = 0xD0;                    /* call eax */
    c[i++] = 0x9D;                                   /* popfd */
    c[i++] = 0x61;                                   /* popad */
    memcpy(c + i, expect, 5); i += 5;                /* re-emit epilogue */
    c[i++] = 0xE9;                                   /* jmp back */
    *(DWORD*)(c + i) = HOOK_TICK_RET - (DWORD)(c + i + 4);
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)g_tick_cave - HOOK_TICK - 5;
    patch_bytes(HOOK_TICK, patch, 5);
    diag_log("HOOK: tick epilogue installed");
}

static void restore_hooks(void) {
    static const BYTE expect[5] = { 0x5E, 0x83, 0xC4, 0x08, 0xC3 };
    patch_bytes(HOOK_TICK, (BYTE*)expect, 5);
}

/* ============ Init thread + DllMain ============ */

static DWORD WINAPI InitThread(LPVOID param) {
    (void)param;
    Sleep(2000);
    read_config();
    diag_logf("config ENABLE=%d", g_enabled);
    build_tick_hook();
    diag_log("[hub_clean_entry v13] hooks installed (tick only).");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID lpReserved) {
    (void)lpReserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hInst);
        {
            char mod_path[MAX_PATH];
            if (GetModuleFileNameA(hInst, mod_path, MAX_PATH)) {
                char *p = strrchr(mod_path, '\\');
                if (p) {
                    strcpy(p + 1, "hub_clean_entry.log");
                    strncpy(g_logPath, mod_path, MAX_PATH - 1);
                    strcpy(p + 1, "hub_clean_entry.txt");
                    strncpy(g_cfgPath, mod_path, MAX_PATH - 1);
                }
            }
        }
        diag_log("=== HUB_CLEAN_ENTRY v13 LOADED ===");
        diag_log("INIT log=hub_clean_entry.log cfg=hub_clean_entry.txt");
        load_real_bass();
        {
            HANDLE h = CreateThread(NULL, 0, InitThread, NULL, 0, NULL);
            if (h) CloseHandle(h);
        }
        break;
    case DLL_PROCESS_DETACH:
        restore_hooks();
        break;
    }
    return TRUE;
}
