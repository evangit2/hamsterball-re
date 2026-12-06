/*
 * twin_host.cpp — HamsterBus twin-world host as a standalone HB+ mod (MinGW).
 *
 * Boots a SECOND live level (board B) beside the native one (board A):
 *   - Trigger: mirror.set bell (the twin is marked in A).
 *   - Handoff: the marked NPC in A is unmarked (tag 6 cleared, index back
 *     to -1); B's own spawned player ball is stamped BALLTYPE_MIRROR.
 *   - Per tick: BTT pair swapped aside, Scene_Update(B), pair restored
 *     (B's ghost snapshots are discarded, A's are protected); B's twin
 *     gets A's P1 input with the mirror plane axis negated.
 *   - Merge: when A's race index equals B's (warp brought P1 into B's
 *     level), or on scene/level change: teardown B (exactly one
 *     vtable[0x40] call), single view again, twin.hosted=0.
 *   - Ghost: ignored for B by design (pair swap discards its snapshots).
 *
 * Render split (bottom-half B) plugs in when the render trace lands:
 * render_apply gathers the pieces and logs them; the actual Render(B)
 * call waits for verified signature/arity (see twinworlds render note).
 *
 * Ports: publishes twin.hosted (LEVEL 1/0 — mirror mod stands down while
 * 1). Listens to: mirror.set (boot B), sys.race_reset (merge/teardown).
 *
 * Log: twin_host.log. INIT line first.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"

#define OPNEW_FN        0x004BA57B   /* __cdecl operator_new(size) */
#define SCENE_UPDATE_FN 0x00419C00   /* __thiscall ECX=board */
#define APP_PTR_VAL     0x005341E0
#define APP_PROFILE_PTR 0x220
#define APP_BTT_REC     0x90C
#define APP_BTT_PLAY    0x910
#define PROFILE_RACE    0x08
#define PROFILE_BOARD   0x0C

typedef struct { DWORD ctor; DWORD size; } BoardSpec;
static const BoardSpec kBoards[15] = {
    {0x41CA40,0x436C},{0x4200E0,0x644C},{0x41CB20,0x438C},{0x41D060,0x4BE0},
    {0x41E340,0x5418},{0x420390,0x4790},{0x424440,0x4394},{0x41EA40,0x4FD8},
    {0x41ED80,0x43B0},{0x41F4B0,0x646C},{0x41F110,0x4388},{0x424A90,0x4390},
    {0x41F930,0x47F8},{0x4206D0,0x6498},{0x424C20,0x4380},
};

typedef struct { const char* meshName; int raceIndex; } LevelMapping;
static const LevelMapping levelMap[] = {
    {"level1",1},{"warmup",1},{"warm-up",1},
    {"level2",2},{"beginner",2},{"cascade",2},
    {"level3",3},{"intermediate",3},
    {"level4",4},{"dizzy",4},
    {"level5",5},{"tower",5},
    {"level6",6},{"up",6},
    {"level7",7},{"neon",7},
    {"level8",8},{"expert",8},
    {"level9",9},{"odd",9},
    {"level10",10},{"toob",10},
    {"level11",11},{"wobbly",11},
    {"level12",12},{"glass",12},
    {"level13",13},{"sky",13},
    {"level14",14},{"master",14},
    {"level15",15},{"impossible",15},
    {NULL,0}
};

static void* g_api = NULL;
static hbus_t* g_bus = NULL;

static void* g_boardB = NULL;
static int g_idxB = 0;          /* 1-based race index of B */
static LONG c_set = 0;
static LONG c_reset = 0;
static DWORD g_plane_x = 1;

static void tlog(const char *msg, int len)
{
    HANDLE h = CreateFileA("twin_host.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, msg, (DWORD)len, &w, NULL);
        CloseHandle(h);
    }
}

static char wlower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int wicmp(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = wlower(*a), cb = wlower(*b);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        a++; b++;
    }
    return (int)(unsigned char)wlower(*a) - (int)(unsigned char)wlower(*b);
}

static int findRaceIndex(const char *levelName)
{
    int j;
    if (levelName[0] >= '1' && levelName[0] <= '9') {
        int v = 0;
        const char *s = levelName;
        while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
        if (v >= 1 && v <= 15) return v;
    }
    for (j = 0; levelMap[j].meshName; j++) {
        if (wicmp(levelName, levelMap[j].meshName) == 0)
            return levelMap[j].raceIndex;
    }
    return -1;
}

/* mirror.txt: first char X/Z selects the plane (shared with mirror mod). */
static void load_plane(void)
{
    char path[MAX_PATH];
    HANDLE h;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *p = path, *slash = NULL;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else path[0] = 0;
        {
            const char *w = "mirror.txt";
            int i = 0, j = 0;
            while (path[i]) i++;
            while (w[j] && i < MAX_PATH - 1) path[i++] = w[j++];
            path[i] = 0;
        }
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[16];
        DWORD got = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char c = buf[0];
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c == 'X') g_plane_x = 1;
            else if (c == 'Z') g_plane_x = 0;
        }
        CloseHandle(h);
    }
}

/* twinworlds.txt: level=<name>. Returns 1-based index or -1. */
static int read_config(void)
{
    char path[MAX_PATH];
    HANDLE h;
    int idx = -1;
    GetModuleFileNameA(NULL, path, MAX_PATH);
    {
        char *p = path, *slash = NULL;
        while (*p) { if (*p == '\\') slash = p; p++; }
        if (slash) *(slash + 1) = 0; else path[0] = 0;
        {
            const char *w = "twinworlds.txt";
            int i = 0, j = 0;
            while (path[i]) i++;
            while (w[j] && i < MAX_PATH - 1) path[i++] = w[j++];
            path[i] = 0;
        }
    }
    h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        char buf[128];
        DWORD got = 0;
        if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
            char *eq = NULL, *p;
            buf[got] = 0;
            for (p = buf; *p; p++) {
                if (*p == '=') { eq = p; break; }
            }
            if (eq) {
                char name[64];
                int j = 0;
                eq++;
                while (*eq == ' ' || *eq == '\t') eq++;
                while (*eq && *eq != '\r' && *eq != '\n' && j < 63)
                    name[j++] = *eq++;
                name[j] = 0;
                while (j > 0 && (name[j-1] == ' ' || name[j-1] == '\t'))
                    name[--j] = 0;
                idx = findRaceIndex(name);
            }
        }
        CloseHandle(h);
    }
    return idx;
}

static int get_app_raw(void)
{
    int app;
    if (IsBadReadPtr((void*)APP_PTR_VAL, 4)) return 0;
    app = *(int*)APP_PTR_VAL;
    if (app < 0x10000 || IsBadReadPtr((void*)app, 0x1000)) return 0;
    return app;
}

/* Construct board B directly (never via race-start code). Returns 0 on fail. */
static void* boot_board(int idx1)
{
    DWORD size = kBoards[idx1 - 1].size;
    DWORD ctor = kBoards[idx1 - 1].ctor;
    void* mem;
    void* board;
    int app = get_app_raw();
    typedef void* (__cdecl *opnew_t)(size_t);
    typedef void* (__thiscall *ctor_t)(void*, void*);
    typedef void (__thiscall *init_t)(void*);
    opnew_t opnew_fn;
    ctor_t ctor_fn;
    void** vtable;
    if (!app) {
        tlog("[HOST] no app, cannot boot B\r\n", 31);
        return NULL;
    }
    if (IsBadReadPtr((void*)OPNEW_FN, 8) || IsBadReadPtr((void*)ctor, 8)) {
        tlog("[HOST] ctor/opnew addrs unreadable, aborting boot\r\n", 48);
        return NULL;
    }
    opnew_fn = (opnew_t)OPNEW_FN;
    ctor_fn = (ctor_t)ctor;
    mem = opnew_fn((size_t)size);
    if (!mem || IsBadReadPtr(mem, 16)) {
        tlog("[HOST] opnew failed\r\n", 19);
        return NULL;
    }
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[HOST] mem=0x%08X size=%d\r\n",
            (unsigned int)mem, (int)size);
        tlog(lbuf, n);
    }
    board = ctor_fn(mem, (void*)app);
    if (!board || IsBadReadPtr(board, 16)) {
        tlog("[HOST] ctor failed\r\n", 19);
        return NULL;
    }
    vtable = *(void***)board;
    if (!vtable || IsBadReadPtr(vtable + 0x48, 4)) {
        tlog("[HOST] no vtable[0x48], aborting boot\r\n", 38);
        return NULL;
    }
    {
        init_t init_fn = (init_t)vtable[0x48];
        if (IsBadReadPtr((void*)init_fn, 8)) {
            tlog("[HOST] init fn unreadable, aborting boot\r\n", 40);
            return NULL;
        }
        init_fn(board);
    }
    /* Keep B's own ESC handler quiet (byte only gates the ESC branch). */
    if (!IsBadReadPtr((char*)board + 0x220, 1))
        *((char*)board + 0x220) = 1;
    {
        char lbuf[64];
        int n = wsprintfA(lbuf, "[HOST] board B live=0x%08X race=%d\r\n",
            (unsigned int)board, idx1);
        tlog(lbuf, n);
    }
    return board;
}

/* Walk an AthenaList board+0x29D4: count +0x04, items +0x40C. */
static void* find_ball_tag(void* board, int want_idx, int want_tag, int set_tag)
{
    char *list;
    int n, i;
    if (!board || IsBadReadPtr(board, 0x3000)) return NULL;
    list = (char*)board + 0x29D4;
    if (IsBadReadPtr(list, 0x410)) return NULL;
    n = *(int*)(list + 0x04);
    if (n <= 0 || n > 500) return NULL;
    {
        void** items;
        if (IsBadReadPtr(list + 0x40C, 4)) return NULL;
        items = *(void***)(list + 0x40C);
        if (!items || IsBadReadPtr(items, n * 4)) return NULL;
        for (i = 0; i < n; i++) {
            char *b = (char*)items[i];
            int idx;
            if (!b || IsBadReadPtr(b, 0xD00)) continue;
            idx = *(int*)(b + 0x18);
            if (idx != want_idx) continue;
            if (want_tag >= 0 && *(b + BALLTAG_OFF) != want_tag) continue;
            if (set_tag >= 0) *(b + BALLTAG_OFF) = (char)set_tag;
            return b;
        }
    }
    return NULL;
}

static void teardown_B(const char *why)
{
    char lbuf[48];
    int n;
    if (!g_boardB) return;
    {
        void** vtable = *(void***)g_boardB;
        if (vtable && !IsBadReadPtr(vtable + 0x40, 4)) {
            typedef void (__thiscall *dtor_t)(void*);
            dtor_t dtor = (dtor_t)vtable[0x40];
            if (!IsBadReadPtr((void*)dtor, 8))
                dtor(g_boardB);   /* exactly once */
        }
    }
    g_boardB = NULL;
    g_idxB = 0;
    if (g_bus) hbus_set(g_bus, "twin.hosted", 0.0f);
    n = wsprintfA(lbuf, "[HOST] teardown B (%s)\r\n", why);
    tlog(lbuf, n);
}

/* ---- mod vtable ---- */

static void* __thiscall sc_dtor(void* thisptr, int flags) {
    if (flags & 1) nc_free(thisptr);
    return thisptr;
}
static const char* __thiscall get_mod_name(void*) { return "Twin Host"; }
static const char* __thiscall get_author(void*) { return "RodentRacer"; }
static int __thiscall get_version(void*) { return HAMSTERBALL_API_VERSION; }
static const char* __thiscall get_contributors(void*) { return "Hamsterbot"; }

static void __thiscall init_impl(void* thisptr, void* modApi) {
    *(void**)((char*)thisptr + 4) = modApi;
    g_api = modApi;
    g_bus = hbus_init();
    tlog("[BUS] log=twin_host.log host v1\r\n", 34);
    {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[BUS] init bus=0x%08X\r\n", (unsigned int)g_bus);
        tlog(lbuf, n);
    }
}

static void __thiscall game_update_impl(void*) {
    HBPlusAPI hb;
    Ball* p;
    int app;
    if (!g_api || !g_bus) return;
    hb.ptr = g_api;

    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        teardown_B("sys.race_reset");

    /* Trigger: twin marked in A -> boot B (once). */
    if (!g_boardB && hbus_poll(g_bus, "mirror.set", &c_set)) {
        int idx;
        load_plane();
        idx = read_config();
        char lbuf[64];
        int n = wsprintfA(lbuf, "[HOST] mirror.set heard, world=%d\r\n", idx);
        tlog(lbuf, n);
        if (idx >= 1 && idx <= 15) {
            void* B = boot_board(idx);
            if (B) {
                g_boardB = B;
                g_idxB = idx;
                hbus_set(g_bus, "twin.hosted", 1.0f);
                /* Handoff: unmark A's NPC (back to ordinary), stamp B's P1. */
                {
                    Ball** list;
                    size_t m = 0, k;
                    list = hb.GetEnemies(&m);
                    if (list && m > 0 && m < 500 && !IsBadReadPtr(list, 4)) {
                        for (k = 0; k < m; k++) {
                            char *b = (char*)list[k];
                            if (!b || IsBadReadPtr(b, 0xD00)) continue;
                            if (*(b + BALLTAG_OFF) == BALLTYPE_MIRROR) {
                                *(b + BALLTAG_OFF) = 0;
                                *(int*)(b + 0x18) = -1;
                                tlog("[HOST] A-side handoff unmarked\r\n", 34);
                                break;
                            }
                        }
                    }
                }
                {
                    void* twinB = find_ball_tag(B, 0, -1, BALLTYPE_MIRROR);
                    char lbuf2[64];
                    int n2 = wsprintfA(lbuf2, "[HOST] B twin %s\r\n",
                        twinB ? "stamped" : "NOT FOUND");
                    tlog(lbuf2, n2);
                }
            }
        } else {
            tlog("[HOST] bad world in twinworlds.txt, B not booted\r\n", 50);
        }
    }

    if (!g_boardB) return;

    /* Merge: A warped into B's level -> single world again. */
    app = get_app_raw();
    if (app) {
        int profile = 0, race = 0;
        if (!IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4))
            profile = *(int*)((char*)app + APP_PROFILE_PTR);
        if (profile > 0x10000 && !IsBadReadPtr((void*)(profile + PROFILE_RACE), 4))
            race = *(int*)((char*)profile + PROFILE_RACE);
        if (race == g_idxB) {
            teardown_B("merged (same level)");
            return;
        }
    }

    /* Simulate B: BTT pair aside, whole update, pair restored. */
    if (!IsBadReadPtr((void*)SCENE_UPDATE_FN, 8)) {
        typedef void (__thiscall *upd_t)(void*);
        upd_t upd = (upd_t)SCENE_UPDATE_FN;
        int save_rec = 0, save_play = 0;
        int have_btt = 0;
        if (app && !IsBadReadPtr((void*)(app + APP_BTT_REC), 8)) {
            save_rec = *(int*)((char*)app + APP_BTT_REC);
            save_play = *(int*)((char*)app + APP_BTT_PLAY);
            have_btt = 1;
        }
        upd(g_boardB);
        if (have_btt) {
            *(int*)((char*)app + APP_BTT_REC) = save_rec;
            *(int*)((char*)app + APP_BTT_PLAY) = save_play;
        }
    }

    /* Drive B's twin from A's P1 input, plane axis negated. */
    p = hb.GetPlayer();
    if (p && !IsBadReadPtr(p, 0x300)) {
        void* twinB = find_ball_tag(g_boardB, 0, BALLTYPE_MIRROR, -1);
        if (twinB && !IsBadReadPtr(twinB, 0x300)) {
            char *src = (char*)p;
            char *dst = (char*)twinB;
            float ix, iy, iz;
            if (!IsBadReadPtr(src + 0x170, 12)) {
                ix = *(float*)(src + 0x170);
                iy = *(float*)(src + 0x174);
                iz = *(float*)(src + 0x178);
                if (!IsBadReadPtr(dst + 0x170, 12)) {
                    *(DWORD*)(dst + 0xC74) = 0;
                    *(float*)(dst + 0x170) = g_plane_x ? -ix : ix;
                    *(float*)(dst + 0x174) = iy;
                    *(float*)(dst + 0x178) = g_plane_x ? iz : -iz;
                }
            }
        }
    }
}

static void __thiscall ball_update_impl(void*, void*) {}
#define SETVIEWPORT_FN  0x00454F10   /* __thiscall ECX=gfx, stack (x,y), ret 8 */
#define SETCAMERA_FN    0x00419FA0   /* __thiscall ECX=board, stack (ball,use), ret 8 */
#define APP_GFX_PTR     0x174

static BYTE g_vpEntry[64];
static DWORD g_renders = 0;
static int g_logged_gfx = 0;
static DWORD g_fn_sv, g_fn_sc, g_fn_w60, g_fn_w64, g_fn_w68;
static DWORD g_asm_gfx, g_asm_board, g_asm_ball;

static int get_gfx(int app)
{
    int gfx;
    if (IsBadReadPtr((void*)(app + APP_GFX_PTR), 4)) return 0;
    gfx = *(int*)((char*)app + APP_GFX_PTR);
    if (gfx < 0x10000 || IsBadReadPtr((void*)gfx, 0x800)) return 0;
    return gfx;
}

static void __thiscall render_apply_impl(void* a, void* b, float* vm)
{
    int app, gfx;
    void* ballB;
    void** vtable;
    (void)a; (void)vm;
    if (!g_api || !g_bus || !g_boardB) return;
    g_renders++;

    app = get_app_raw();
    if (!app) return;
    gfx = get_gfx(app);
    if (!gfx) {
        if (g_renders % 300 == 1)
            tlog("[DRAW] no gfx yet\r\n", 20);
        return;
    }
    if (!g_logged_gfx) {
        char lbuf[96];
        int n = wsprintfA(lbuf, "[DRAW] gfx=0x%08X arg2=0x%08X\r\n",
            (unsigned int)gfx, (unsigned int)b);
        tlog(lbuf, n);
        g_logged_gfx = 1;
    }

    ballB = find_ball_tag(g_boardB, 0, BALLTYPE_MIRROR, -1);
    if (!ballB) {
        if (g_renders % 300 == 1)
            tlog("[DRAW] no twin ball in B\r\n", 26);
        return;
    }
    if (IsBadReadPtr(g_boardB, 0x3A40)) return;

    /* B viewport: count=1, items -> private entry, entry+0x10 = twin. */
    memset(g_vpEntry, 0, sizeof(g_vpEntry));
    *(void**)(g_vpEntry + 0x10) = ballB;
    *(int*)((char*)g_boardB + 0x3630) = 1;
    *(void**)((char*)g_boardB + 0x3A38) = (void*)g_vpEntry;
    *(void**)((char*)g_boardB + 0x29D0) = ballB;

    vtable = *(void***)g_boardB;
    if (!vtable || IsBadReadPtr(vtable, 0x80)) return;
    {
        DWORD sv = SETVIEWPORT_FN, sc = SETCAMERA_FN;
        DWORD w60, w64, w68;
        if (IsBadReadPtr(vtable + 0x60, 16)) return;
        w60 = (DWORD)vtable[0x60];
        w64 = (DWORD)vtable[0x64];
        w68 = (DWORD)vtable[0x68];
        if (IsBadReadPtr((void*)w60, 8) || IsBadReadPtr((void*)w64, 8) ||
            IsBadReadPtr((void*)w68, 8) || IsBadReadPtr((void*)sv, 8) ||
            IsBadReadPtr((void*)sc, 8))
            return;
        g_fn_sv = sv; g_fn_sc = sc;
        g_fn_w60 = w60; g_fn_w64 = w64; g_fn_w68 = w68;
        g_asm_gfx = (DWORD)gfx;
        g_asm_board = (DWORD)g_boardB;
        g_asm_ball = (DWORD)ballB;
        __asm__ volatile (
            /* SetViewport(gfx, 0, 1) — bottom half */
            "push $1\n\t"
            "push $0\n\t"
            "movl %[gfx], %%ecx\n\t"
            "call *%[sv]\n\t"
            /* Scene_SetCamera(B, ballB, 1) */
            "push $1\n\t"
            "push %[ball]\n\t"
            "movl %[board], %%ecx\n\t"
            "call *%[sc]\n\t"
            /* world draws [0x60][0x64][0x68] */
            "push %[gfx]\n\t"
            "movl %[board], %%ecx\n\t"
            "call *%[w60]\n\t"
            "push %[gfx]\n\t"
            "movl %[board], %%ecx\n\t"
            "call *%[w64]\n\t"
            "push %[gfx]\n\t"
            "movl %[board], %%ecx\n\t"
            "call *%[w68]\n\t"
            /* SetViewport(gfx, 0, 0) — restore fullscreen */
            "push $0\n\t"
            "push $0\n\t"
            "movl %[gfx], %%ecx\n\t"
            "call *%[sv]\n\t"
            :
            : [gfx] "m" (g_asm_gfx), [sv] "m" (g_fn_sv), [sc] "m" (g_fn_sc),
              [board] "m" (g_asm_board), [ball] "m" (g_asm_ball),
              [w60] "m" (g_fn_w60), [w64] "m" (g_fn_w64), [w68] "m" (g_fn_w68)
            : "eax", "edx", "ecx", "memory",
              "st", "st(1)", "st(2)", "st(3)",
              "st(4)", "st(5)", "st(6)", "st(7)"
        );
    }
    if (g_renders == 2)
        tlog("[DRAW] B draw sequence fired (Z-clear pending if smear)\r\n", 55);
}
static void __thiscall button_toggle_impl(void*, const char*, bool) {}
static void __thiscall slider_change_impl(void*, const char*, float) {}
static void __thiscall cycle_change_impl(void*, const char*, const char*) {}
static void __thiscall event_collide_impl(void*, void*, char*) {}
static void __thiscall text_render_impl(void*) {}
static void __thiscall ball_bump_impl(void*, void*, void*) {}
static void __thiscall scene_end_impl(void*) { teardown_B("scene end"); }
static void __thiscall level_start_impl(void*) { teardown_B("level start"); }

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
