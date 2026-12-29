/*
 * spin_wheel.c — in-depth ref example: a real spinning mesh ref.
 *
 * Claims S1 refs named "SPINWHEEL". At create it loads the vanilla
 * waterwheel meshworld (Levels\Level3-WaterWheel) + its render
 * object, stores both in the board ext spin slot, and registers
 * per-frame ticks:
 *   - update tick: angle += 1.0 deg (positive direction about the
 *     positive X axis, mod 360)
 *   - render tick: compose a fresh timer matrix (Timer_Init,
 *     zeroed, ScaleX builder with the current angle, SetPosition
 *     to the S1 pos) and draw the render object through its
 *     vtable slots 0x16 (prelude) + 0x15 (draw) -- the exact pair
 *     the engine's own wheel path uses.
 *
 * The mesh/render ticks are harness-side: this DLL calls the
 * game's own constructors/builders by RVA (see EXTRA notes at the
 * bottom). Everything else follows the template pattern.
 *
 * Build: ./build.sh -> spin_wheel.dll. Drop it + a level carrying
 * a SPINWHEEL S1 ref (e.g. cloned SAFESPOT slot) in the level folder.
 * Logs append to spin_wheel.log next to this DLL.
 */
#include "gmlevel.h"
#include "nocrt.h"

/* ── game addresses (verified against Hamsterball.exe) ── */
#define RVA_operator_new        0x000BA57B
#define RVA_Level_MeshWorldCtor 0x00061510
#define RVA_Level_RenderCtor    0x00065080
#define RVA_Gfx_ScaleWrapX      0x00057C60
#define RVA_Gfx_SetPosition     0x00057B50
#define RVA_Timer_Init          0x00057AD0
#define RVA_Timer_Cleanup       0x00057A40
#define RVA_Matrix44_Zero       0x00057B10

typedef void *(__cdecl *OpNew_t)(unsigned int size);
typedef void *(__thiscall *MeshWorldCtor_t)(void *mem, void *gfx, const char *path);
typedef void *(__thiscall *RenderCtor_t)(void *mem, void *meshWorld);
/* ScaleX wrapper (0x457C60): __thiscall(timer, angleDeg), ret $4.
 * Converts deg->rad, builds the rotation image at timer+4 via the
 * 0x45AE.. builders (through the IAT), then multiplies it into
 * timer+4 via the matrix-multiply helper. The *_Build* entries
 * (0x45AE27 Y / 0x45AEC3 X) are the raw image writers -- calling
 * them directly with a plain __thiscall leaves the multiply undone
 * and reads caller-frame slots; use the wrappers instead. */
typedef void (__thiscall *ScaleWrap_t)(void *timer, float angleDeg);
/* SetPosition (0x457B50) is __thiscall(timer, x, y, z) ret $0xC --
 * declare it exactly; a __cdecl decl leaks 12 bytes/frame. */
typedef void (__thiscall *SetPos_t)(void *timer, float x, float y, float z);
typedef void (__fastcall *TimerInit_t)(void *out);
typedef void (__fastcall *TimerCleanup_t)(void *timer);
typedef void (__fastcall *Matrix44Zero_t)(int *out);

typedef void *(__thiscall *GetPlayer_t)(void *apiThis);
typedef void *(__thiscall *GetApp_t)(void *apiThis);

static OpNew_t g_opNew = NULL;
static MeshWorldCtor_t g_meshCtor = NULL;
static RenderCtor_t g_renderCtor = NULL;
static ScaleWrap_t g_scaleWrapX = NULL;
static SetPos_t g_setPos = NULL;
static TimerInit_t g_timerInit = NULL;
static TimerCleanup_t g_timerCleanup = NULL;
static Matrix44Zero_t g_matrixZero = NULL;

static void *g_api = NULL;
static char g_logPath[MAX_PATH] = "";
static int g_tickLogCount = 0;

/* ext spin slot (must match global_mod UNI_LVLSPIN_* layout) */
#define SPIN_VALID   0xBD20
#define SPIN_RENDER  0xBD28
#define SPIN_POS     0xBD2C /* 3 floats */
#define SPIN_ANGLE   0xBD44
#define SPIN_SPEED   0xBD48

static int my_nicmp(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return (unsigned char)ca - (unsigned char)cb;
        if (ca == 0) return 0;
    }
    return 0;
}

static void SLog(const char *line)
{
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "spin_wheel.log",
        FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w = 0;
        WriteFile(h, line, (DWORD)strlen(line), &w, NULL);
        CloseHandle(h);
    }
}

static DWORD GameBase(void)
{
    HMODULE h = GetModuleHandleA("Hamsterball.exe");
    return h ? (DWORD)h : 0x00400000;
}

static void ResolveGameFns(void)
{
    DWORD base = GameBase();
    if (base == 0) return;
    g_opNew = (OpNew_t)(base + RVA_operator_new);
    g_meshCtor = (MeshWorldCtor_t)(base + RVA_Level_MeshWorldCtor);
    g_renderCtor = (RenderCtor_t)(base + RVA_Level_RenderCtor);
    g_scaleWrapX = (ScaleWrap_t)(base + RVA_Gfx_ScaleWrapX);
    g_setPos = (SetPos_t)(base + RVA_Gfx_SetPosition);
    g_timerInit = (TimerInit_t)(base + RVA_Timer_Init);
    g_timerCleanup = (TimerCleanup_t)(base + RVA_Timer_Cleanup);
    g_matrixZero = (Matrix44Zero_t)(base + RVA_Matrix44_Zero);
}

/* gfx device = app+0x174 (same slot S1EnsureMeshWorld uses). */
static void *BoardGfx(void *board)
{
    DWORD app = 0;
    if (!board || IsBadReadPtr(board, 0x880)) return NULL;
    app = *(DWORD *)((char *)board + 0x878);
    if (!app) {
        /* global_mod captures the ctor app in g_lastAppParam; the
         * App singleton also lives at exe+0x1341E0. Prefer the
         * singleton (always current), fall back to board+0x878. */
        DWORD slot = GameBase() + 0x1341E0;
        if (!IsBadReadPtr((void *)slot, 4)) app = *(DWORD *)slot;
    }
    if (!app || IsBadReadPtr((void *)app, 0x200)) return NULL;
    return *(void **)((char *)app + 0x174);
}

__declspec(dllexport) void GmLevel_Init(void *api, const char *levelDir)
{
    char full[MAX_PATH];
    int i, L = 0;
    char *last = NULL, *q;
    (void)levelDir;
    g_api = api;
    ResolveGameFns();
    GetModuleFileNameA((HMODULE)&GmLevel_Init, full, MAX_PATH);
    for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (last) {
        for (i = 0; &full[i] <= last && i < MAX_PATH - 32; i++) g_logPath[i] = full[i];
        L = i;
    }
    {
        const char *leaf = "spin_wheel.log";
        int j;
        for (j = 0; leaf[j] && L < MAX_PATH - 1; j++, L++) g_logPath[L] = leaf[j];
        g_logPath[L] = '\0';
    }
    SLog("[spinwheel] Init\r\n");
}

/* Per-frame state advance: +1.0 deg about +X, wrapped to [0,360). */
static void Spin_UpdateTick(void *board, void *ext)
{
    float ang;
    (void)board;
    if (!ext || IsBadReadPtr(ext, 0xBD60)) return;
    if (!*(int *)((char *)ext + SPIN_VALID)) return;
    ang = *(float *)((char *)ext + SPIN_ANGLE) + 1.0f;
    while (ang >= 360.0f) ang -= 360.0f;
    while (ang < 0.0f) ang += 360.0f;
    *(float *)((char *)ext + SPIN_ANGLE) = ang;
    if (g_tickLogCount < 3) {
        char lb[160];
        int n = wsprintfA(lb, "[spinwheel] update tick angle=%d\r\n", (int)ang);
        (void)n;
        SLog(lb);
        g_tickLogCount++;
    }
}

/* Scratch-frame wrappers (global_mod Scale*_Native pattern): the
 * 0x457Cxx wrappers reach ~0x118 BELOW the timer pointer on the
 * caller stack (mode slot via stack-relative addressing in the
 * multiply helper). A plain call from a small frame corrupts the
 * caller frame. sub 0x120 zeroed scratch + push args keeps that
 * slot inside our own scratch, esp balanced (callee ret $4/$0xC). */
static void Spin_ScaleX(void *timer, float angle)
{
    union { float f; int i; } u; u.f = angle;
    __asm__ volatile (
        "subl $0x120, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%2\n\t"
        "addl $0x120, %%esp\n\t"
        : : "r"(timer), "r"(u.i), "r"(g_scaleWrapX)
        : "ecx", "memory", "cc");
}
static void Spin_SetPos(void *timer, float x, float y, float z)
{
    union { float f; int i; } ux; ux.f = x;
    union { float f; int i; } uy; uy.f = y;
    union { float f; int i; } uz; uz.f = z;
    __asm__ volatile (
        "subl $0x120, %%esp\n\t"
        "movl $0, (%%esp)\n\t"
        "pushl %3\n\t"
        "pushl %2\n\t"
        "pushl %1\n\t"
        "movl %0, %%ecx\n\t"
        "call *%4\n\t"
        "addl $0x120, %%esp\n\t"
        : : "r"(timer), "r"(ux.i), "r"(uy.i), "r"(uz.i), "r"(g_setPos)
        : "ecx", "memory", "cc");
}

/* Per-render draw: fresh timer matrix with ScaleX(angle), positioned
 * at the S1 pos, drawn via slots 0x16 (prelude) + 0x15 (draw). */
static void Spin_RenderTick(void *board, void *ext)
{
    char timerBuf[256];
    void *renderObj;
    float ang, px, py, pz;
    int zi;
    (void)board;
    if (!ext || IsBadReadPtr(ext, 0xBD60)) return;
    if (!*(int *)((char *)ext + SPIN_VALID)) return;
    renderObj = *(void **)((char *)ext + SPIN_RENDER);
    if (!renderObj || IsBadReadPtr(renderObj, 4)) return;
    if (!g_timerInit || !g_timerCleanup || !g_scaleWrapX || !g_setPos) return;
    px = *(float *)((char *)ext + SPIN_POS + 0);
    py = *(float *)((char *)ext + SPIN_POS + 4);
    pz = *(float *)((char *)ext + SPIN_POS + 8);
    ang = *(float *)((char *)ext + SPIN_ANGLE);
    for (zi = 0; zi < (int)sizeof(timerBuf); zi++) timerBuf[zi] = 0;
    g_timerInit(timerBuf);
    if (g_matrixZero) g_matrixZero((int *)timerBuf);
    Spin_ScaleX(timerBuf, ang);
    Spin_SetPos(timerBuf, px, py, pz);
    {
        DWORD *vtbl = *(DWORD **)renderObj;
        if (vtbl && !IsBadReadPtr(vtbl, 0x60)) {
            void (__thiscall *fn16)(void *) = (void (__thiscall *)(void *))vtbl[0x16];
            void (__thiscall *fn15)(void *, void *) = (void (__thiscall *)(void *, void *))vtbl[0x15];
            if (fn16) fn16(renderObj);
            if (fn15) fn15(renderObj, timerBuf);
        }
    }
    g_timerCleanup(timerBuf);
}

__declspec(dllexport) int GmLevel_CreateEx(void *board, void *ext, const char *name,
                                           const float *s1, void *out1, void *out2,
                                           GmLevelTick_t *updateTick,
                                           GmLevelTick_t *renderTick)
{
    void *gfx, *mem, *mesh, *rmem, *render;
    char lb[320];
    int n;
    if (!name || my_nicmp(name, "SPINWHEEL", 9) != 0) return 0;
    if (!board || !ext || IsBadReadPtr(ext, 0xBD60)) return 0;
    gfx = BoardGfx(board);
    if (!gfx || !g_opNew || !g_meshCtor || !g_renderCtor) {
        SLog("[spinwheel] Create SPINWHEEL SKIP (no gfx/ctors)\r\n");
        return 0;
    }
    mem = g_opNew(0x10D0);
    if (!mem) return 0;
    mesh = g_meshCtor(mem, gfx, "Levels\\Level3-WaterWheel");
    if (!mesh) {
        SLog("[spinwheel] Create SPINWHEEL SKIP (mesh ctor NULL)\r\n");
        return 0;
    }
    rmem = g_opNew(0x10D0);
    if (!rmem) return 0;
    render = g_renderCtor(rmem, mesh);
    /* Store into the ext spin slot (singleton: one spinning ref per board). */
    *(void **)((char *)ext + SPIN_RENDER) = render;
    *(float *)((char *)ext + SPIN_POS + 0) = s1[1];
    *(float *)((char *)ext + SPIN_POS + 4) = s1[2];
    *(float *)((char *)ext + SPIN_POS + 8) = s1[3];
    *(float *)((char *)ext + SPIN_ANGLE) = 0.0f;
    *(float *)((char *)ext + SPIN_SPEED) = 1.0f;
    *(int *)((char *)ext + SPIN_VALID) = 1;
    n = wsprintfA(lb, "[spinwheel] Create SPINWHEEL mesh=0x%08X render=0x%08X pos=%d,%d,%d\r\n",
                  (unsigned)mesh, (unsigned)render, (int)s1[1], (int)s1[2], (int)s1[3]);
    SLog(lb);
    *(int *)out1 = (int)mesh;
    *(int *)out2 = (int)render;
    if (updateTick) *updateTick = Spin_UpdateTick;
    if (renderTick) *renderTick = Spin_RenderTick;
    return 1;
}

__declspec(dllexport) void GmLevel_Event(void *ball, const char *name, void *board)
{
    (void)ball; (void)board; (void)name;
}

__declspec(dllexport) void GmLevel_BallUpdate(void *ball)
{
    (void)ball;
}

__declspec(dllexport) void GmLevel_GameUpdate(void)
{
}

__declspec(dllexport) void GmLevel_LevelStart(void)
{
    SLog("[spinwheel] LevelStart\r\n");
}

__declspec(dllexport) void GmLevel_SceneEnd(void)
{
    SLog("[spinwheel] SceneEnd\r\n");
}
