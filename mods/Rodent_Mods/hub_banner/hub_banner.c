/* hub_banner v05 — RodentRacer hub testing: custom banner text + strip color.
 *
 * BASS proxy v3 lazy loader, tick host 0x46C1F1 5B JMP sig 5E 83 C4 08 C3
 * (verify-or-skip), board resolve App 0x5341E0 +0x220 profile +0x0C board,
 * pause gate board+0x874, quit gate App+0x159, game-folder logs only.
 *
 * Behavior: X key (VK 0x58) edge-triggered poll in the tick hook (main
 *   thread, no background thread). On each fresh X press:
 *     - re-read banner_text.txt next to the DLL:
 *         Text: <whatever>     (line 1 convention; tolerant: `Text:`
 *                               prefix stripped case-insensitively,
 *                               newline trimmed; missing file -> auto-created
 *                               and used),
 *         Color: #RRGGBB        (any line; tolerant: optional `#`,
 *                               case-insensitive hex, exactly 6 hex digits;
 *                               missing/invalid -> native gold, logged),
 *     - copy text into a mod-owned static char buffer (256B, always
 *       NUL-terminated, truncated),
 *     - convert the hex color to RGB float bit-patterns in mod-owned
 *       DWORDs (alpha stays native 0.75),
 *     - save the native board+0x29B4 pointer once per board,
 *     - point board+0x29B4 at the mod buffer (VirtualProtect writes),
 *     - set board+0x29B8 = 800 to re-run the banner sweep natively
 *       (~160 ticks ~3s, fades natively).
 * Gates: only when paused == 0, quit == 0, board valid.
 * Throttle: edge only — holding X never retriggers.
 * v03 cooldown: board+0x29B8 read BEFORE firing; if > -800 (0xFFFFFCE0,
 *   banner still sweeping/fading) the press is ignored entirely (no txt
 *   re-read, no writes) with one COOLDOWN log line. If <= -800 fire
 *   normally. Cooldown == animation length, zero timers.
 * v05 center hold (tick-counted, native-style): after the sweep reaches
 *   center (29B8<=0, still >-800), arm hold_ticks=120 and clamp 29B8=0
 *   each tick while hold_ticks>0 (decrement per tick); when it reaches 0
 *   disarm and native decay resumes (slide-out+fade). Scales with game
 *   speed and stretches under lag exactly like the native banner — no
 *   wall clock. Fire clears hold; board change resets hold. Cooldown gate
 *   unchanged and covers the hold (0 > -800, so X during hold is ignored).
 * Log: hub_banner.log in the game dir (INIT line, per-press BANNER line
 *   with text + color source, per-board native pointer save line).
 *
 * Strip color mechanism (RE, test_env/Hamsterball.exe):
 *   Banner block 0x41B72D-0x41B81C inside board render 0x41B710. The strip
 *   is drawn by the 0x409AF0 quad call (site 0x41B7AE), fed by three
 *   0x453150 RGBA param-block builds:
 *     0x453150 = Color4f ctor (thiscall, vtable 0x4CF300, ret 0x10):
 *                [this+4]=R [this+8]=G [this+0xC]=B [this+0x10]=A floats.
 *     0x409AF0 = strip quad renderer (thiscall, ret 0x28): float rect args
 *                via 0x4BA754 float->int, vertex/color assembly in 0x455D60
 *                (ARGB packed by 0x40A050 from RGBA floats x255.0, D3D
 *                device DrawPrimitive at 0x455EE3/0x455EF7).
 *     0x4013a0 = centered text renderer (ret 0x3C): string ptr + y-coord
 *                (board life + 0x190), sizes 5,5,0x82, color -1 (white).
 *   Native gold comes from inline pushes at the FIRST 0x453150 site only:
 *     0x41B738 BD 0000803F      mov ebp,1.0
 *     0x41B763 68 0000403F      push 0x3F400000 (A=0.75)
 *     0x41B768 6A 00            push 0 (B=0.0)
 *     0x41B76A 55               push ebp (G=1.0)
 *     0x41B76B 55               push ebp (R=1.0)   -> ARGB 0xBFFFFF00
 *     0x41B76C E8 DF790300      call 0x453150
 *   0x453150 has 764 call sites and 0x409AF0 has 46: a global overwrite
 *   would tint all HUD (timer ovals etc.). So v02 hooks ONLY the banner
 *   site: 5-byte JMP at 0x41B75A over the 8 bytes
 *     83 EC 14 8B CC 89 64 24 30 (sub esp,0x14 / mov ecx,esp /
 *                                 mov [esp+0x30],esp),
 *   detouring to a cave that replays those 8 bytes, pushes live
 *   mod-owned RGBA (A fixed 0x3F400000), calls 0x453150, and jumps back to
 *   0x41B771. The other two banner 0x453150 sites (black 0x41B7C3, white
 *   0x41B7E0 for text) are untouched, as is every other caller.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll hub_banner.c -lwinmm \
 *     -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
 *     -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
 *
 * Install:
 *   Rename original bass.dll to bass_real.dll, put this bass.dll (plus
 *   banner_text.txt) in the game folder.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* ---- BASS types ---- */
typedef unsigned long long QWORD;
typedef DWORD HSTREAM;
typedef DWORD HMUSIC;
typedef DWORD HFX;

/* ---- Game addresses ---- */
#define APP_PTR              0x005341E0
#define APP_PROFILE_PTR      0x220
#define APP_QUIT_FLAG        0x159

#define PROFILE_BOARD_PTR    0x0C

#define BOARD_PAUSED_FLAG    0x874
#define BOARD_BANNER_TEXT    0x29B4   /* DWORD pointer to level-name string */
#define BOARD_BANNER_LIFE    0x29B8   /* int banner life 800 -> -800 */

#define BANNER_LIFE_RESTART  800
#define BANNER_LIFE_DONE     (-800)  /* v03 cooldown: life > DONE = still sweeping */
#define BANNER_BUF_SIZE      256

/* Tick host: epilogue sig 5E 83 C4 08 C3 (pop esi / add esp,8 / ret) */
#define HOOK_TICK            0x0046C1F1
#define HOOK_TICK_RET        (HOOK_TICK + 5)

/* Banner strip-color site: `sub esp,0x14 / mov ecx,esp /
 * mov [esp+0x30],esp` (8 bytes) feeding the first 0x453150 Color4f build.
 * Cave replays these, pushes mod RGBA, calls 0x453150, jmps to RESUME. */
#define HOOK_COLOR           0x0041B75A
#define HOOK_COLOR_RESUME    0x0041B771
#define COLOR_CTOR           0x00453150

/* X key */
#define VK_BANNER            0x58

/* ================================================================ */
/* BASS PROXY (v3 lazy loader, portal_mod pattern)                   */
/* ================================================================ */

static HMODULE g_hRealBass = NULL;

static BOOL (__stdcall *real_BASS_Init)(int, int, DWORD, HWND, const void*);
static void (__stdcall *real_BASS_Free)(void);
static HSTREAM (__stdcall *real_BASS_StreamCreateFile)(BOOL, const void*, QWORD, QWORD, DWORD);
static BOOL (__stdcall *real_BASS_StreamFree)(HSTREAM);
static HMUSIC (__stdcall *real_BASS_MusicLoad)(BOOL, const void*, DWORD, DWORD, DWORD, DWORD);
static BOOL (__stdcall *real_BASS_MusicFree)(HMUSIC);
static BOOL (__stdcall *real_BASS_ChannelSetAttributes)(DWORD, int, float, int);
static HMUSIC (__stdcall *real_BASS_MusicPlayEx)(DWORD, DWORD, int, DWORD);
static DWORD (__stdcall *real_BASS_ChannelGetData)(DWORD, void*, DWORD);
static HFX (__stdcall *real_BASS_ChannelSetFX)(DWORD, DWORD, int);
static void (__stdcall *real_BASS_Start)(void);
static void (__stdcall *real_BASS_Stop)(void);
static int  (__stdcall *real_BASS_SetConfig)(DWORD, DWORD);
static int  (__stdcall *real_BASS_ErrorGetCode)(void);
static int  (__stdcall *real_BASS_ChannelStop)(DWORD);

BOOL __stdcall BASS_Init(int device, int freq, DWORD flags, HWND win, const void *dsguid) {
    if (real_BASS_Init) return real_BASS_Init(device, freq, flags, win, dsguid);
    return FALSE;
}
void __stdcall BASS_Free(void) {
    if (real_BASS_Free) real_BASS_Free();
}
HSTREAM __stdcall BASS_StreamCreateFile(BOOL mem, const void *file, QWORD offset, QWORD length, DWORD flags) {
    if (real_BASS_StreamCreateFile) return real_BASS_StreamCreateFile(mem, file, offset, length, flags);
    return 0;
}
BOOL __stdcall BASS_StreamFree(HSTREAM handle) {
    if (real_BASS_StreamFree) return real_BASS_StreamFree(handle);
    return FALSE;
}
HMUSIC __stdcall BASS_MusicLoad(BOOL mem, const void *file, DWORD offset, DWORD length, DWORD flags, DWORD freq) {
    if (real_BASS_MusicLoad) return real_BASS_MusicLoad(mem, file, offset, length, flags, freq);
    return (HMUSIC)1;
}
BOOL __stdcall BASS_MusicFree(HMUSIC handle) {
    if (real_BASS_MusicFree) return real_BASS_MusicFree(handle);
    return FALSE;
}
BOOL __stdcall BASS_ChannelSetAttributes(DWORD handle, int freq, float volume, int pan) {
    if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(handle, freq, volume, pan);
    return FALSE;
}
BOOL __stdcall BASS_MusicPlayEx(DWORD handle, DWORD flags, DWORD freq, BOOL ramp) {
    if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(handle, flags, (int)freq, ramp);
    return TRUE;
}
DWORD __stdcall BASS_ChannelGetData(DWORD handle, void *buffer, DWORD length) {
    if (real_BASS_ChannelGetData) return real_BASS_ChannelGetData(handle, buffer, length);
    return 0;
}
HFX __stdcall BASS_ChannelSetFX(DWORD handle, DWORD type, int priority) {
    if (real_BASS_ChannelSetFX) return real_BASS_ChannelSetFX(handle, type, priority);
    return 0;
}
void __stdcall BASS_Start(void) {
    if (real_BASS_Start) real_BASS_Start();
}
void __stdcall BASS_Stop(void) {
    if (real_BASS_Stop) real_BASS_Stop();
}
int __stdcall BASS_SetConfig(DWORD a, DWORD b) {
    if (real_BASS_SetConfig) return real_BASS_SetConfig(a, b);
    return 1;
}
int __stdcall BASS_ErrorGetCode(void) {
    if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode();
    return 0;
}
int __stdcall BASS_ChannelStop(DWORD handle) {
    if (real_BASS_ChannelStop) return real_BASS_ChannelStop(handle);
    return 1;
}

static void load_real_bass(void) {
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    char *p = strrchr(path, '\\');
    if (p) strcpy(p + 1, "bass_real.dll");
    else strcpy(path, "bass_real.dll");
    g_hRealBass = LoadLibraryA(path);
    if (!g_hRealBass) return;
    real_BASS_Init            = (void*)GetProcAddress(g_hRealBass, "BASS_Init");
    real_BASS_Free            = (void*)GetProcAddress(g_hRealBass, "BASS_Free");
    real_BASS_StreamCreateFile = (void*)GetProcAddress(g_hRealBass, "BASS_StreamCreateFile");
    real_BASS_StreamFree      = (void*)GetProcAddress(g_hRealBass, "BASS_StreamFree");
    real_BASS_MusicLoad       = (void*)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
    real_BASS_MusicFree       = (void*)GetProcAddress(g_hRealBass, "BASS_MusicFree");
    real_BASS_ChannelSetAttributes = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
    real_BASS_MusicPlayEx      = (void*)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
    real_BASS_ChannelGetData  = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelGetData");
    real_BASS_ChannelSetFX    = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetFX");
    real_BASS_Start           = (void*)GetProcAddress(g_hRealBass, "BASS_Start");
    real_BASS_Stop            = (void*)GetProcAddress(g_hRealBass, "BASS_Stop");
    real_BASS_SetConfig       = (void*)GetProcAddress(g_hRealBass, "BASS_SetConfig");
    real_BASS_ErrorGetCode    = (void*)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
    real_BASS_ChannelStop     = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    if (!real_BASS_ChannelSetAttributes) {
        real_BASS_ChannelSetAttributes = (void*)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttribute");
    }
}

/* ================================================================ */
/* LOGGING (game folder only)                                        */
/* ================================================================ */

static char g_modDir[MAX_PATH] = { 0 };

static void log_path(char *out, const char *leaf) {
    if (g_modDir[0]) {
        strncpy(out, g_modDir, MAX_PATH - 1);
        strncat(out, "\\", MAX_PATH - strlen(out) - 1);
        strncat(out, leaf, MAX_PATH - strlen(out) - 1);
    } else {
        strncpy(out, leaf, MAX_PATH - 1);
    }
}

static void diag_logf(const char *fmt, ...) {
    char path[MAX_PATH], line[768];
    va_list ap;
    FILE *f;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_path(path, "hub_banner.log");
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

/* ================================================================ */
/* BANNER CONFIG: banner_text.txt  ("Text:" + "Color:" lines)        */
/* ================================================================ */

static char g_banner[BANNER_BUF_SIZE] = { 0 };
static DWORD g_savedBoard = 0;   /* board whose native pointer we saved */
static DWORD g_nativePtr = 0;    /* native board+0x29B4 value */

/* Strip color as float bit-patterns (alpha fixed at native 0.75).
 * Defaults = native gold R=1.0 G=1.0 B=0.0. Cave pushes these via
 * `push dword ptr [addr]`, so X-press updates apply at draw time. */
static DWORD g_colR = 0x3F800000;   /* 1.0 */
static DWORD g_colG = 0x3F800000;   /* 1.0 */
static DWORD g_colB = 0x00000000;   /* 0.0 */
static DWORD g_colA = 0x3F400000;   /* 0.75 native alpha */
static char g_colorSrc[64] = { "native gold (default)" };

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Parse one `Color:` value -> g_colR/G/B. Returns 1 ok, 0 missing/blank,
 * -1 invalid (leaves native gold in place). Tolerant: optional leading
 * `#`, case-insensitive, exactly 6 hex digits after trimming. */
static int parse_color_value(const char *v, char *why, size_t whySz) {
    int i, h[6];
    float rf, gf, bf;
    union { float f; DWORD u; } c;
    while (*v == ' ' || *v == '\t') v++;
    if (*v == '#') v++;
    {
        size_t n = strlen(v);
        while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t'))
            n--;
        if (n == 0) {
            snprintf(why, whySz, "blank");
            return 0;
        }
        if (n != 6) {
            snprintf(why, whySz, "want 6 hex digits, got %u chars", (unsigned)n);
            return -1;
        }
        for (i = 0; i < 6; i++) {
            h[i] = hexval(v[i]);
            if (h[i] < 0) {
                snprintf(why, whySz, "bad hex char '%c'", v[i]);
                return -1;
            }
        }
    }
    rf = (float)((h[0] << 4) | h[1]) / 255.0f;
    gf = (float)((h[2] << 4) | h[3]) / 255.0f;
    bf = (float)((h[4] << 4) | h[5]) / 255.0f;
    c.f = rf; g_colR = c.u;
    c.f = gf; g_colG = c.u;
    c.f = bf; g_colB = c.u;
    g_colA = 0x3F400000;
    snprintf(g_colorSrc, sizeof(g_colorSrc), "#%c%c%c%c%c%c",
             v[0], v[1], v[2], v[3], v[4], v[5]);
    return 1;
}

/* Read banner_text.txt (all lines): first `Text:` line (or legacy bare
 * first line) -> g_banner; first `Color:` line -> strip color.
 * Missing file -> auto-created with defaults and used. */
static void read_banner_config(void) {
    char path[MAX_PATH], line[1024];
    FILE *f;
    int haveText = 0, haveColor = 0, firstLine = 1;
    char why[96];
    log_path(path, "banner_text.txt");
    f = fopen(path, "r");
    if (!f) {
        /* Missing -> auto-create with defaults and use them. */
        strncpy(g_banner, "HUB TEST", sizeof(g_banner) - 1);
        g_banner[sizeof(g_banner) - 1] = 0;
        g_colR = 0x3F800000; g_colG = 0x3F800000; g_colB = 0x00000000;
        snprintf(g_colorSrc, sizeof(g_colorSrc), "native gold (new file)");
        f = fopen(path, "w");
        if (f) {
            fprintf(f, "Text: HUB TEST\nColor: #FFFF00\n");
            fclose(f);
        }
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        char *t;
        while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n'))
            line[--n] = 0;
        t = line;
        while (*t == ' ' || *t == '\t') t++;
        if (_strnicmp(t, "Text:", 5) == 0) {
            if (!haveText) {
                char *v = t + 5;
                size_t m;
                while (*v == ' ' || *v == '\t') v++;
                m = strlen(v);
                while (m > 0 && (v[m - 1] == ' ' || v[m - 1] == '\t'))
                    v[--m] = 0;
                strncpy(g_banner, v, sizeof(g_banner) - 1);
                g_banner[sizeof(g_banner) - 1] = 0;
                haveText = 1;
            }
        } else if (_strnicmp(t, "Color:", 6) == 0) {
            if (!haveColor) {
                int rc = parse_color_value(t + 6, why, sizeof(why));
                haveColor = 1;
                if (rc < 0) {
                    g_colR = 0x3F800000; g_colG = 0x3F800000;
                    g_colB = 0x00000000;
                    snprintf(g_colorSrc, sizeof(g_colorSrc),
                             "native gold (invalid: %s)", why);
                } else if (rc == 0) {
                    g_colR = 0x3F800000; g_colG = 0x3F800000;
                    g_colB = 0x00000000;
                    snprintf(g_colorSrc, sizeof(g_colorSrc),
                             "native gold (%s)", why);
                }
            }
        } else if (firstLine && !haveText) {
            /* Legacy: bare first line with no prefix = the text. */
            size_t m = strlen(t);
            while (m > 0 && (t[m - 1] == ' ' || t[m - 1] == '\t'))
                t[--m] = 0;
            strncpy(g_banner, t, sizeof(g_banner) - 1);
            g_banner[sizeof(g_banner) - 1] = 0;
            haveText = 1;
        }
        firstLine = 0;
    }
    fclose(f);
    if (!haveText)
        g_banner[0] = 0;
    if (!haveColor)
        snprintf(g_colorSrc, sizeof(g_colorSrc), "native gold (no Color line)");
}

/* ================================================================ */
/* TICK HANDLER: X edge -> banner                                    */
/* ================================================================ */

static int g_prevXDown = 0;   /* X key state last tick (edge detect) */

/* v05 center hold: mod-side tick counter, native-style. One hold per
 * sweep: g_holdSeenHigh latches once life has been > 0 since the last
 * fire/board-change; the hold arms only on the falling edge (life<=0
 * while still active). Each tick while armed clamps 29B8=0 and decrements
 * g_holdTicks; at 0 the hold disarms and native decay resumes. On expiry
 * g_holdDone latches so the 0 -> DONE tail can't re-arm; a fresh sweep
 * (life back > 0) clears it. */
static DWORD g_holdBoard = 0;   /* board the hold state belongs to */
static int g_holdArmed = 0;     /* 1 while pinning 29B8=0 at center */
static int g_holdDone = 0;      /* 1 after expiry until the next sweep */
static int g_holdSeenHigh = 0;  /* 1 once life > 0 seen (sweep in flight) */
static int g_holdTicks = 0;     /* remaining center-hold game ticks */
#define HOLD_TICKS 120

static void fire_banner(DWORD board) {
    DWORD oldProt;
    int life;
    if (IsBadReadPtr((void*)(board + BOARD_BANNER_TEXT), 8))
        return;
    /* v03 cooldown: banner life > -800 (0xFFFFFCE0) means the sweep/fade
     * is still running. Ignore the press entirely: no txt re-read, no
     * writes — just one COOLDOWN line. Edge-triggered, so one log per
     * ignored press is fine. Cooldown length == animation length, zero
     * timers. */
    life = *(int*)(board + BOARD_BANNER_LIFE);
    if (life > BANNER_LIFE_DONE) {
        diag_logf("COOLDOWN board=%08X life=%d ignored (banner active)",
                  board, life);
        return;
    }
    /* Save the native pointer once per board. */
    if (board != g_savedBoard) {
        g_nativePtr = *(DWORD*)(board + BOARD_BANNER_TEXT);
        g_savedBoard = board;
        diag_logf("SAVE board=%08X native_ptr=%08X", board, g_nativePtr);
    }
    read_banner_config();
    if (IsBadWritePtr((void*)(board + BOARD_BANNER_TEXT), 8))
        return;
    VirtualProtect((void*)(board + BOARD_BANNER_TEXT), 8,
                   PAGE_READWRITE, &oldProt);
    *(DWORD*)(board + BOARD_BANNER_TEXT) = (DWORD)g_banner;
    *(int*)(board + BOARD_BANNER_LIFE) = BANNER_LIFE_RESTART;
    VirtualProtect((void*)(board + BOARD_BANNER_TEXT), 8,
                   oldProt, &oldProt);
    /* v05: fresh fire clears hold state (re-arm happens at center). */
    g_holdBoard = board;
    g_holdArmed = 0;
    g_holdDone = 0;
    g_holdSeenHigh = 0;
    g_holdTicks = 0;
    diag_logf("BANNER board=%08X text=\"%s\" color=%s", board, g_banner, g_colorSrc);
}

static void tick_handler(void) {
    DWORD app, profile, board;
    int xDown;

    app = *(DWORD*)APP_PTR;
    if (!app) return;
    if (*((BYTE*)app + APP_QUIT_FLAG)) return;          /* quit gate */

    profile = *(DWORD*)(app + APP_PROFILE_PTR);
    board = profile ? *(DWORD*)(profile + PROFILE_BOARD_PTR) : 0;
    if (board < 0x10000) return;
    if (IsBadReadPtr((void*)(board + BOARD_PAUSED_FLAG + 1), 1)) return;
    if (*((BYTE*)board + BOARD_PAUSED_FLAG)) return;    /* pause gate */

    /* X key edge-triggered poll (main thread): fresh press only. */
    xDown = (GetAsyncKeyState(VK_BANNER) & 0x8000) != 0;
    if (xDown && !g_prevXDown)
        fire_banner(board);
    g_prevXDown = xDown;

    /* v05 center hold: same board only; board change resets. Cooldown
     * gate above is unchanged and covers the hold (0 > -800). */
    if (board != g_holdBoard) {
        g_holdBoard = board;
        g_holdArmed = 0;
        g_holdDone = 0;
        g_holdSeenHigh = 0;
        g_holdTicks = 0;
    } else if (!IsBadReadPtr((void*)(board + BOARD_BANNER_LIFE), 4)) {
        int life = *(int*)(board + BOARD_BANNER_LIFE);
        if (life > BANNER_LIFE_DONE && life > 0) {
            /* Sweep in flight (or freshly fired): a later sweep may hold
             * again once this one is done. Not armed yet by definition
             * (life > 0), so just latch and clear the done flag. */
            g_holdSeenHigh = 1;
            g_holdDone = 0;
        } else if (!g_holdArmed) {
            if (!g_holdDone && g_holdSeenHigh &&
                life <= 0 && life > BANNER_LIFE_DONE) {
                g_holdTicks = HOLD_TICKS;
                g_holdArmed = 1;
                g_holdSeenHigh = 0;
                diag_logf("HOLD board=%08X armed ticks=%d life=%d",
                          board, g_holdTicks, life);
            }
        } else {
            if (g_holdTicks > 0) {
                if (life != 0 &&
                    !IsBadWritePtr((void*)(board + BOARD_BANNER_LIFE), 4)) {
                    DWORD oldProt;
                    VirtualProtect((void*)(board + BOARD_BANNER_LIFE), 4,
                                   PAGE_READWRITE, &oldProt);
                    *(int*)(board + BOARD_BANNER_LIFE) = 0;
                    VirtualProtect((void*)(board + BOARD_BANNER_LIFE), 4,
                                   oldProt, &oldProt);
                }
                g_holdTicks--;
                if (g_holdTicks == 0) {
                    g_holdArmed = 0;
                    g_holdDone = 1;
                    diag_logf("HOLD board=%08X expired after %d ticks, decay resumes",
                              board, HOLD_TICKS);
                }
            } else {
                g_holdArmed = 0;
                g_holdDone = 1;
                diag_logf("HOLD board=%08X expired after %d ticks, decay resumes",
                          board, HOLD_TICKS);
            }
        }
    }
}

/* ================================================================ */
/* HOOKS (hub_return pattern: 5B JMP + cave + sig replay)            */
/* ================================================================ */

static BYTE *g_tick_cave = NULL;
static BYTE *g_color_cave = NULL;

static BYTE *alloc_exec(int size) {
    return (BYTE*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE,
                               PAGE_EXECUTE_READWRITE);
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
    BYTE *c;
    int i;
    if (memcmp((const void*)HOOK_TICK, expect, 5) != 0) {
        diag_logf("HOOK: tick bytes mismatch - skipped (safe)");
        return;
    }
    c = alloc_exec(64);
    g_tick_cave = c;
    if (!c) return;
    i = 0;
    c[i++] = 0x60;   /* pushad */
    c[i++] = 0x9C;   /* pushfd */
    c[i++] = 0xB8;   /* mov eax, tick_handler */
    *(DWORD*)(c + i) = (DWORD)&tick_handler; i += 4;
    c[i++] = 0xFF; c[i++] = 0xD0;   /* call eax */
    c[i++] = 0x9D;   /* popfd */
    c[i++] = 0x61;   /* popad */
    memcpy(c + i, expect, 5); i += 5;   /* replay stolen bytes */
    c[i++] = 0xE9;   /* jmp back */
    *(DWORD*)(c + i) = HOOK_TICK_RET - (DWORD)(c + i + 4);
    {
        BYTE patch[5];
        patch[0] = 0xE9;   /* jmp cave */
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_TICK - 5;
        patch_bytes(HOOK_TICK, patch, 5);
        diag_logf("HOOK: tick epilogue installed");
    }
}

/* Banner-only strip-color detour. Replaces the 8-byte stack setup at
 * HOOK_COLOR with a JMP to a cave that replays it, pushes live mod RGBA,
 * calls the shared 0x453150 Color4f ctor, and returns to HOOK_COLOR_RESUME
 * (right after the original call). Every other 0x453150 caller
 * (764 sites: timer ovals, HUD, menus) keeps its own inline pushes. */
static void build_color_hook(void) {
    static const BYTE expect[8] =
        { 0x83, 0xEC, 0x14, 0x8B, 0xCC, 0x89, 0x64, 0x24 };
    BYTE *c;
    int i;
    if (memcmp((const void*)HOOK_COLOR, expect, 8) != 0) {
        diag_logf("HOOK: color bytes mismatch - skipped (safe)");
        return;
    }
    /* Extra guard: 9th byte is 0x30 ([esp+0x30]) and the Color4f call
     * follows at the expected spot. */
    if (*(BYTE*)0x0041B762 != 0x30 ||
        *(BYTE*)0x0041B76C != 0xE8) {
        diag_logf("HOOK: color site shape mismatch - skipped (safe)");
        return;
    }
    c = alloc_exec(64);
    g_color_cave = c;
    if (!c) return;
    i = 0;
    c[i++] = 0x83; c[i++] = 0xEC; c[i++] = 0x14; /* sub esp,0x14 */
    c[i++] = 0x8B; c[i++] = 0xCC;                /* mov ecx,esp */
    c[i++] = 0x89; c[i++] = 0x64; c[i++] = 0x24; c[i++] = 0x30;
                                                 /* mov [esp+0x30],esp */
    c[i++] = 0xFF; c[i++] = 0x35;                /* push [g_colA] */
    *(DWORD*)(c + i) = (DWORD)&g_colA; i += 4;
    c[i++] = 0xFF; c[i++] = 0x35;                /* push [g_colB] */
    *(DWORD*)(c + i) = (DWORD)&g_colB; i += 4;
    c[i++] = 0xFF; c[i++] = 0x35;                /* push [g_colG] */
    *(DWORD*)(c + i) = (DWORD)&g_colG; i += 4;
    c[i++] = 0xFF; c[i++] = 0x35;                /* push [g_colR] */
    *(DWORD*)(c + i) = (DWORD)&g_colR; i += 4;
    c[i++] = 0xE8;                               /* call 0x453150 */
    *(DWORD*)(c + i) = COLOR_CTOR - (DWORD)(c + i + 4); i += 4;
    c[i++] = 0xE9;                               /* jmp HOOK_COLOR_RESUME */
    *(DWORD*)(c + i) = HOOK_COLOR_RESUME - (DWORD)(c + i + 4); i += 4;
    {
        BYTE patch[8];
        patch[0] = 0xE9;   /* jmp cave */
        *(DWORD*)(patch + 1) = (DWORD)c - HOOK_COLOR - 5;
        patch[5] = 0x90; patch[6] = 0x90; patch[7] = 0x90;
        patch_bytes(HOOK_COLOR, patch, 8);
        diag_logf("HOOK: banner color detour installed");
    }
}

/* ================================================================ */
/* INIT THREAD + DLLMAIN                                             */
/* ================================================================ */

static DWORD WINAPI init_thread(LPVOID unused) {
    (void)unused;
    Sleep(2000);
    {
        char path[MAX_PATH], *s;
        GetModuleFileNameA(NULL, path, MAX_PATH);
        s = strrchr(path, '\\');
        if (s) *s = 0;
        strncpy(g_modDir, path, MAX_PATH - 1);
    }
    diag_logf("=== HUB_BANNER v05 LOADED ===");
    build_tick_hook();
    build_color_hook();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res) {
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        load_real_bass();
        CreateThread(NULL, 0, init_thread, NULL, 0, NULL);
    }
    return TRUE;
}
