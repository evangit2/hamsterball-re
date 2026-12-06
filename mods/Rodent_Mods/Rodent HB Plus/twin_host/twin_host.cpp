/*
 * twin_host.cpp — HamsterBus twin-world host as a standalone HB+ mod (MinGW).
 *
 * Two balls start in the same level (A). When one warps (level_warp hears
 * a WARP node while mirror.live is up, publishes sys.warp_out + dest + tag
 * and skips its load), the host moves the traveler out of its level while
 * the other ball stays put:
 *   - No B live: SPLIT. Boot dest as B, move traveler A -> B (B's native
 *     vessel reused, else transplanted), camera A follows the stayer.
 *   - B live, dest == other's race: JOIN. Move traveler into the other's
 *     board (minted via API into A, vessel/transplant into B). Empty B
 *     is torn down (merged, single view).
 *   - B live, third level: boot new, move traveler, retire old B.
 * Per tick: Scene_Update(B) with BTT pair parked aside (ghost ignored for
 * B, A's protected); P1 input published as twin.p1x/y/z; the twin (tag 6,
 * wherever it lives) gets P1's exact input, unchanged.
 * Draw: B right-half (A keeps the left), or fullscreen when A holds no ball.
 * Teardown: exactly-once vtable[0x40]; scene/level/reset paths.
 * Ghost ignored for B by design (pair swap discards its snapshots).
 *
 * Ports: publishes twin.hosted (LEVEL 1/0), twin.p1x/y/z (P1 input for
 * the mirror mod). Listens to: sys.warp_out + sys.warp_dest + sys.warp_tag
 * (split/move/merge), sys.race_reset (merge/teardown).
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

#define PROFILE_BOARD   0x0C

static void* g_api = NULL;
static hbus_t* g_bus = NULL;

static void* g_boardB = NULL;
static int g_idxB = 0;          /* 1-based race index of B */
static int g_a_empty = 0;       /* A holds no idx-0 ball: draw B fullscreen */
static LONG c_warp = 0;
static LONG c_dismiss = 0;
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

/* Game board A (profile-linked, never torn down) + its 1-based race. */
static int get_app_raw(void);  /* defined below */

static void* board_A(void)
{
    int app = get_app_raw();
    int profile;
    void* b;
    if (!app || IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return NULL;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (profile < 0x10000 || IsBadReadPtr((void*)(profile + PROFILE_BOARD), 4))
        return NULL;
    b = *(void**)((char*)profile + PROFILE_BOARD);
    if (!b || (int)b < 0x10000 || IsBadReadPtr(b, 0x3000)) return NULL;
    return b;
}

static int race_A(void)
{
    int app = get_app_raw();
    int profile;
    if (!app || IsBadReadPtr((void*)(app + APP_PROFILE_PTR), 4)) return 0;
    profile = *(int*)((char*)app + APP_PROFILE_PTR);
    if (profile < 0x10000 || IsBadReadPtr((void*)(profile + PROFILE_RACE), 4))
        return 0;
    return *(int*)((char*)profile + PROFILE_RACE);
}

/* Raw board list ops (0x29D4 AthenaList: count +0x04, items +0x40C). */
static int list_count(void* board)
{
    int n;
    if (!board || IsBadReadPtr(board, 0x410)) return -1;
    n = *(int*)((char*)board + 0x29D4 + 0x04);
    if (n < 0 || n > 500) return -1;
    return n;
}

static void* list_item(void* board, int i)
{
    void** items;
    void* b;
    if (!board || IsBadReadPtr(board, 0x410)) return NULL;
    if (IsBadReadPtr((char*)board + 0x29D4 + 0x40C, 4)) return NULL;
    items = *(void***)((char*)board + 0x29D4 + 0x40C);
    if (!items || IsBadReadPtr(items + i, 4)) return NULL;
    b = items[i];
    if (!b || (int)b < 0x10000 || IsBadReadPtr(b, 0xD00)) return NULL;
    return b;
}

/* First idx-0 ball in board: want_tag -1 = any, else exact tag. */
static void* scan_idx0(void* board, int want_tag)
{
    int n = list_count(board), i;
    if (n < 0) return NULL;
    for (i = 0; i < n; i++) {
        char *b = (char*)list_item(board, i);
        if (!b) continue;
        if (*(int*)(b + 0x18) != 0) continue;
        if (want_tag >= 0 && *(b + BALLTAG_OFF) != want_tag) continue;
        {
            float r;
            LONG bits = *(LONG*)(b + 0x284);
            memcpy(&r, &bits, 4);
            if (r < 1.0f || r > 500.0f) continue;
        }
        return b;
    }
    return NULL;
}

static int list_remove_ball(void* board, void* ball)
{
    int n = list_count(board), i, at = -1;
    void** items;
    if (n <= 0 || !ball) return 0;
    if (IsBadReadPtr((char*)board + 0x29D4 + 0x40C, 4)) return 0;
    items = *(void***)((char*)board + 0x29D4 + 0x40C);
    if (!items || IsBadReadPtr(items, n * 4)) return 0;
    for (i = 0; i < n; i++) {
        if (items[i] == ball) { at = i; break; }
    }
    if (at < 0) return 0;
    for (i = at; i + 1 < n; i++) items[i] = items[i + 1];
    items[n - 1] = NULL;
    *(int*)((char*)board + 0x29D4 + 0x04) = n - 1;
    return 1;
}

static int list_append_ball(void* board, void* ball)
{
    int n = list_count(board);
    void** items;
    if (n < 0 || n >= 64 || !ball) return 0;  /* capacity guard */
    if (IsBadReadPtr((char*)board + 0x29D4 + 0x40C, 4)) return 0;
    items = *(void***)((char*)board + 0x29D4 + 0x40C);
    if (!items || IsBadReadPtr(items, (n + 1) * 4)) return 0;
    items[n] = ball;
    *(int*)((char*)board + 0x29D4 + 0x04) = n + 1;
    if (!IsBadReadPtr((char*)ball + 0x14, 4))
        *(void**)((char*)ball + 0x14) = board;
    return 1;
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

#define SETVIEWPORT_FN  0x00454F10   /* __thiscall ECX=gfx, stack (x,y), ret 8 */
#define SV_WORLD_SITE0  0x0041A304   /* count==0 world (0,0) call */
#define SV_WORLD_SITE1  0x0041A360   /* count==1 world (0,0) call */
#define SV_BACK_ADDR    0x00454F18   /* resume after 8 stolen bytes */

/* While split, squeeze A's world render into the left half so the engine
 * re-centers A's ball there. Only the two world (0,0) sites remap (by
 * return address); HUD sites stay fullscreen, our own (1,0) calls pass
 * through (their return address is ours, not the game's). */
static int g_hooked = 0;
static int g_split = 0;
static BYTE g_sv_orig[8];
static DWORD g_sv_back = SV_BACK_ADDR;

__attribute__((naked)) static void sv_cave(void)
{
    __asm__ volatile (
        "push %%eax\n\t"
        "push %%ecx\n\t"
        "push %%edx\n\t"
        "movl 16(%%esp), %%eax\n\t"   /* xSel */
        "orl 20(%%esp), %%eax\n\t"    /* x|y: nonzero = already a half */
        "jnz 1f\n\t"
        "movl 12(%%esp), %%eax\n\t"   /* return address */
        "cmpl $0x41A304, %%eax\n\t"
        "je 2f\n\t"
        "cmpl $0x41A360, %%eax\n\t"
        "jne 1f\n\t"
        "2:\n\t"
        "movl $0xFFFFFFFF, 16(%%esp)\n\t"  /* xSel = -1 (left) */
        "movl $0, 20(%%esp)\n\t"            /* ySel = 0 (full height) */
        "1:\n\t"
        "pop %%edx\n\t"
        "pop %%ecx\n\t"
        "pop %%eax\n\t"
        "push $0xFFFFFFFF\n\t"       /* stolen: 6a ff */
        "mov %%fs:0, %%eax\n\t"        /* stolen: 64 a1 00 00 00 00 */
        "jmp *%[back]\n\t"
        :
        : [back] "m" (g_sv_back)
        : "memory"
    );
}

static void ensure_sv_hook(void)
{
    DWORD old;
    if (g_hooked) return;
    if (IsBadReadPtr((void*)SETVIEWPORT_FN, 8)) return;
    if (*(BYTE*)SETVIEWPORT_FN != 0x6A) {
        tlog("[DRAW] SV hook skipped: prologue mismatch\r\n", 43);
        return;
    }
    memcpy(g_sv_orig, (void*)SETVIEWPORT_FN, 8);
    if (!VirtualProtect((void*)SETVIEWPORT_FN, 8, PAGE_READWRITE, &old)) {
        tlog("[DRAW] SV hook skipped: protect failed\r\n", 39);
        return;
    }
    {
        BYTE* p = (BYTE*)SETVIEWPORT_FN;
        DWORD rel = (DWORD)sv_cave - (DWORD)SETVIEWPORT_FN - 5;
        p[0] = 0xE9;
        memcpy(p + 1, &rel, 4);
        p[5] = 0x90; p[6] = 0x90; p[7] = 0x90;
    }
    VirtualProtect((void*)SETVIEWPORT_FN, 8, old, &old);
    g_hooked = 1;
    tlog("[DRAW] SV hook installed (A squeezes left while split)\r\n", 55);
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
    g_split = 0;
    if (g_bus) hbus_set(g_bus, "twin.hosted", 0.0f);
    n = wsprintfA(lbuf, "[HOST] teardown B (%s)\r\n", why);
    tlog(lbuf, n);
}

/* First idx-0 ball whose tag is NOT 6 (the P1, as opposed to the twin). */
static void* scan_p1(void* board)
{
    int n = list_count(board), i;
    if (n < 0) return NULL;
    for (i = 0; i < n; i++) {
        char *b = (char*)list_item(board, i);
        float r;
        LONG bits;
        if (!b) continue;
        if (*(int*)(b + 0x18) != 0) continue;
        if (*(b + BALLTAG_OFF) == BALLTYPE_MIRROR) continue;
        bits = *(LONG*)(b + 0x284);
        memcpy(&r, &bits, 4);
        if (r < 1.0f || r > 500.0f) continue;
        return b;
    }
    return NULL;
}

static int list_contains(void* board, void* ball)
{
    int n = list_count(board), i;
    if (n < 0 || !ball) return 0;
    for (i = 0; i < n; i++) {
        if (list_item(board, i) == ball) return 1;
    }
    return 0;
}

/* Dtor exactly once (shared by teardown paths). */
static void dtor_board(void* board)
{
    void** vtable;
    if (!board || IsBadReadPtr(board, 16)) return;
    vtable = *(void***)board;
    if (!vtable || IsBadReadPtr(vtable + 0x40, 4)) return;
    {
        typedef void (__thiscall *dtor_t)(void*);
        dtor_t dtor = (dtor_t)vtable[0x40];
        if (!IsBadReadPtr((void*)dtor, 8))
            dtor(board);
    }
}

/* Move traveler into B2 (explicit board): vessel reuse, else transplant. */
static void* move_into_B_raw(void* traveler, void* from, void* B2,
                             void* anchor, int was_twin)
{
    void* vessel;
    if (!traveler || !from || !B2) return NULL;
    vessel = scan_idx0(B2, -1);
    if (vessel && vessel != traveler) {
        char *v = (char*)vessel;
        float r;
        LONG bits = *(LONG*)((char*)traveler + 0x284);
        memcpy(&r, &bits, 4);
        if (!IsBadReadPtr(v + 0x284, 4))
            *(float*)(v + 0x284) = r;
        *(v + BALLTAG_OFF) = was_twin ? BALLTYPE_MIRROR : 0;
        *(int*)(v + 0x18) = 0;
        if (!IsBadReadPtr(v + 0x170, 12)) {
            *(float*)(v + 0x170) = 0.0f;
            *(float*)(v + 0x174) = 0.0f;
            *(float*)(v + 0x178) = 0.0f;
        }
        list_remove_ball(from, traveler);
        tlog("[HOST] B vessel reused\r\n", 24);
        return vessel;
    }
    if (!vessel) {
        /* Transplant the object itself, alongside the anchor if any. */
        if (list_remove_ball(from, traveler)) {
            if (list_append_ball(B2, traveler)) {
                if (anchor && !IsBadReadPtr(anchor, 0x300) &&
                    !IsBadReadPtr((char*)traveler + 0x164, 12)) {
                    *(float*)((char*)traveler + 0x164) =
                        *(float*)((char*)anchor + 0x164);
                    *(float*)((char*)traveler + 0x168) =
                        *(float*)((char*)anchor + 0x168) + 40.0f;
                    *(float*)((char*)traveler + 0x16C) =
                        *(float*)((char*)anchor + 0x16C);
                }
                *(char*)((char*)traveler + BALLTAG_OFF) =
                    was_twin ? BALLTYPE_MIRROR : 0;
                *(int*)((char*)traveler + 0x18) = 0;
                tlog("[HOST] transplanted into B\r\n", 28);
                return traveler;
            }
            list_append_ball(from, traveler);  /* rollback */
        }
        tlog("[HOST] transplant into B FAILED\r\n", 34);
    }
    return NULL;
}

/* Move traveler into A via the game API, alongside the other ball. */
static void* move_into_A_raw(void* traveler, void* from, void* other,
                             int was_twin, HBPlusAPI* hb)
{
    float ox, oy, oz;
    float r;
    LONG bits;
    int n0;
    void* A;
    if (!traveler || !from || !other || !hb) return NULL;
    A = board_A();
    if (!A) return NULL;
    bits = *(LONG*)((char*)traveler + 0x284);
    memcpy(&r, &bits, 4);
    if (IsBadReadPtr((char*)other + 0x164, 12)) return NULL;
    ox = *(float*)((char*)other + 0x164);
    oy = *(float*)((char*)other + 0x168);
    oz = *(float*)((char*)other + 0x16C);
    n0 = list_count(A);
    {
        Vec3 sp(ox, oy + 40.0f, oz);
        Vec3 home(ox, oy + 40.0f, oz);
        hb->CreateBadBall(sp, home, 100000.0f, 100000.0f, r, 0.0f);
    }
    /* The game appended the new ball: last list item (verify radius). */
    {
        int n1 = list_count(A);
        Ball* nb = NULL;
        if (n1 == n0 + 1) {
            void* cand = list_item(A, n1 - 1);
            if (cand && !IsBadReadPtr(cand, 0xD00)) {
                float cr;
                LONG cb = *(LONG*)((char*)cand + 0x284);
                memcpy(&cr, &cb, 4);
                if (cr == r) nb = (Ball*)cand;
            }
        }
        if (!nb) {
            tlog("[HOST] CreateBadBall ball not found\r\n", 36);
            return NULL;
        }
        nb->playerID = 0;
        *((char*)nb + BALLTAG_OFF) = was_twin ? BALLTYPE_MIRROR : 0;
        list_remove_ball(from, traveler);
        tlog("[HOST] minted into A\r\n", 22);
        return nb;
    }
}

static void fix_camera_A(void* A)
{
    void* follow;
    if (!A || IsBadReadPtr((char*)A + 0x29D0, 4)) return;
    follow = scan_p1(A);
    if (!follow) follow = scan_idx0(A, BALLTYPE_MIRROR);
    if (follow)
        *(void**)((char*)A + 0x29D0) = follow;
}

static void handle_warp(int dest, int tag, HBPlusAPI* hb)
{
    void* A = board_A();
    void* traveler = NULL;
    void* other = NULL;
    int tInB = 0, oInB = 0;
    int rA = race_A();
    int was_twin = (tag == BALLTYPE_MIRROR) ? 1 : 0;
    char lbuf[96];
    int n;
    if (A) traveler = scan_idx0(A, tag);
    if (!traveler && g_boardB) {
        traveler = scan_idx0(g_boardB, tag);
        if (traveler) tInB = 1;
    }
    if (!traveler) {
        tlog("[HOST] warp: traveler not found\r\n", 33);
        return;
    }
    if (A) {
        int nc = list_count(A), i;
        for (i = 0; i < nc; i++) {
            void* b = list_item(A, i);
            if (b && b != traveler && *(int*)((char*)b + 0x18) == 0) break;
        }
        if (i < nc) other = list_item(A, i);
    }
    if (!other && g_boardB) {
        int nc = list_count(g_boardB), i;
        for (i = 0; i < nc; i++) {
            void* b = list_item(g_boardB, i);
            if (b && b != traveler && *(int*)((char*)b + 0x18) == 0) break;
        }
        if (i < nc) { other = list_item(g_boardB, i); oInB = 1; }
    }
    n = wsprintfA(lbuf, "[HOST] warp dest=%d tag=%d tInB=%d oInB=%d\r\n",
        dest, tag, tInB, oInB);
    tlog(lbuf, n);

    if (!g_boardB) {
        /* SPLIT: boot dest, move traveler A -> B. */
        void* B;
        void* nb;
        if (!other) {
            tlog("[HOST] warp: single ball, ignoring\r\n", 36);
            return;
        }
        B = boot_board(dest);
        if (!B) return;
        g_boardB = B;
        g_idxB = dest;
        nb = move_into_B_raw(traveler, A, B, NULL, was_twin);
        if (!nb) { teardown_B("split move failed"); return; }
        hbus_set(g_bus, "twin.hosted", 1.0f);
        fix_camera_A(A);
        tlog("[HOST] SPLIT done\r\n", 19);
        return;
    }
    {
        int oRace = oInB ? g_idxB : rA;
        if (dest == oRace && other) {
            /* Traveler joins the other's board: no new level. */
            void* from = tInB ? g_boardB : A;
            void* nb;
            if (oInB)
                nb = move_into_B_raw(traveler, from, g_boardB, other, was_twin);
            else
                nb = move_into_A_raw(traveler, from, other, was_twin, hb);
            if (nb) {
                if (!scan_idx0(g_boardB, -1))
                    teardown_B("merged");
                else {
                    fix_camera_A(A);
                    tlog("[HOST] joined other board\r\n", 27);
                }
            }
            return;
        }
    }
    /* Third level: boot new first, move traveler, retire old. */
    {
        void* oldB = g_boardB;
        void* from = tInB ? oldB : A;
        void* B2 = boot_board(dest);
        void* nb;
        if (!B2) return;
        nb = move_into_B_raw(traveler, from, B2, NULL, was_twin);
        if (!nb) {
            dtor_board(B2);
            tlog("[HOST] switch aborted, split kept\r\n", 35);
            return;
        }
        dtor_board(oldB);
        g_boardB = B2;
        g_idxB = dest;
        hbus_set(g_bus, "twin.hosted", 1.0f);
        fix_camera_A(A);
        n = wsprintfA(lbuf, "[HOST] switched B to race %d\r\n", dest);
        tlog(lbuf, n);
    }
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
    int app;
    if (!g_api || !g_bus) return;
    hb.ptr = g_api;

    if (hbus_poll(g_bus, "sys.race_reset", &c_reset))
        teardown_B("sys.race_reset");

    /* Warp-out while the twin lives: split, move, or merge. */
    if (hbus_poll(g_bus, "sys.warp_out", &c_warp)) {
        float dest = 0.0f, tagf = 0.0f;
        char lbuf[64];
        int n;
        load_plane();
        hbus_get(g_bus, "sys.warp_dest", &dest);
        hbus_get(g_bus, "sys.warp_tag", &tagf);
        n = wsprintfA(lbuf, "[HOST] warp_out heard dest=%d tag=%d\r\n",
            (int)dest, (int)tagf);
        tlog(lbuf, n);
        if ((int)dest >= 1 && (int)dest <= 15)
            handle_warp((int)dest, (int)tagf, &hb);
    }

    /* Dismiss (8 pressed with the twin live): unlink it wherever it is.
     * Runs with or without B (single-level twin dies here too). */
    if (hbus_poll(g_bus, "twin.dismiss", &c_dismiss)) {
        void* A = board_A();
        int n = 0;
        char lbuf[48];
        int n2;
        if (A) {
            void* t = scan_idx0(A, BALLTYPE_MIRROR);
            if (t && list_remove_ball(A, t)) n++;
        }
        if (g_boardB) {
            void* t = scan_idx0(g_boardB, BALLTYPE_MIRROR);
            if (t && list_remove_ball(g_boardB, t)) n++;
        }
        n2 = wsprintfA(lbuf, "[HOST] dismiss removed %d\r\n", n);
        tlog(lbuf, n2);
    }

    if (!g_boardB) return;

    /* B emptied (both balls back in A): single view again. */
    if (!scan_idx0(g_boardB, -1)) {
        teardown_B("B emptied (merged)");
        return;
    }

    /* Split screen: hook squeezes A's world left; B takes the right. */
    ensure_sv_hook();
    g_split = 1;

    /* Simulate B: BTT pair aside, whole update, pair restored. */
    app = get_app_raw();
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

    /* Locate P1 (tag != 6) and twin (tag 6) across both boards. */
    {
        void* A = board_A();
        void* p1 = NULL;
        void* twin = NULL;
        if (A) {
            p1 = scan_p1(A);
            twin = scan_idx0(A, BALLTYPE_MIRROR);
        }
        if (!p1) p1 = scan_p1(g_boardB);
        if (!twin) twin = scan_idx0(g_boardB, BALLTYPE_MIRROR);
        /* Publish P1 input for the mirror mod (A-side twin). */
        if (p1 && !IsBadReadPtr((char*)p1 + 0x170, 12)) {
            hbus_set(g_bus, "twin.p1x", *(float*)((char*)p1 + 0x170));
            hbus_set(g_bus, "twin.p1y", *(float*)((char*)p1 + 0x174));
            hbus_set(g_bus, "twin.p1z", *(float*)((char*)p1 + 0x178));
        }
        /* Drive the twin directly when it lives in B. */
        if (twin && p1 && !IsBadReadPtr(twin, 0x300) &&
            list_contains(g_boardB, twin) &&
            !IsBadReadPtr((char*)p1 + 0x170, 12)) {
            float ix = *(float*)((char*)p1 + 0x170);
            float iy = *(float*)((char*)p1 + 0x174);
            float iz = *(float*)((char*)p1 + 0x178);
            char *dst = (char*)twin;
            if (!IsBadReadPtr(dst + 0x170, 12)) {
                *(DWORD*)(dst + 0xC74) = 0;
                *(float*)(dst + 0x170) = ix;
                *(float*)(dst + 0x174) = iy;
                *(float*)(dst + 0x178) = iz;
            }
        }
        /* Camera A follows its own ball; emptiness flag for the draw. */
        if (A) fix_camera_A(A);
        g_a_empty = (A && !scan_idx0(A, -1)) ? 1 : 0;
    }
}

static void __thiscall ball_update_impl(void*, void*) {}

#define SETCAMERA_FN    0x00419FA0   /* __thiscall ECX=board, stack (ball,use), ret 8 */
#define APP_GFX_PTR     0x174

static BYTE g_vpEntry[64];
static DWORD g_renders = 0;
static int g_logged_gfx = 0;
static DWORD g_fn_sv, g_fn_sc, g_fn_w60, g_fn_w64, g_fn_w68;
static DWORD g_asm_gfx, g_asm_board, g_asm_ball;
static DWORD g_asm_vx = 1;      /* viewport x selector: 1 = right half */
static DWORD g_asm_vy = 0;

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

    ballB = scan_p1(g_boardB);
    if (!ballB) ballB = scan_idx0(g_boardB, BALLTYPE_MIRROR);
    if (!ballB) {
        if (g_renders % 300 == 1)
            tlog("[DRAW] no idx-0 ball in B\r\n", 28);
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
        g_asm_vx = g_a_empty ? 0 : 1;
        g_asm_vy = 0;
        __asm__ volatile (
            /* SetViewport(gfx, xSel, 0) — right half, or full if A empty */
            "push %[vy]\n\t"
            "push %[vx]\n\t"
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
              [vx] "m" (g_asm_vx), [vy] "m" (g_asm_vy),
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
