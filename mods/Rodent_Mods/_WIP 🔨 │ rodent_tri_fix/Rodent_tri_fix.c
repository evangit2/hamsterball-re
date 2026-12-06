/*
 * Rodent_tri_fix — Remove the combined vertex-buffer ceiling in Hamsterball
 * level loading (successor to Rodent_tri_limit).
 *
 * What it does: hooks MeshWorld_BuildVertexBuffer @ 0x0046f8d0 with a
 * 5-byte JMP detour (prologue verified as 83 EC 10 53 55). Counts total
 * vertices across all optimized MeshBuffers' submeshes WITHOUT freeing
 * anything. If total <= 65534 (0xFFFE) it calls the original via
 * trampoline (stock behavior, stock speed). If total > 65534 it skips
 * the original and clears meshworld+0x459, so the game's own fallback
 * path (DrawPrimitiveUP on preserved per-submesh CPU data) renders the
 * level instead of losing all vertex data.
 *
 * What it deliberately does NOT do: patch MeshBuffer_Allocate @ 0x00480c4d
 * to 32-bit indices. That patch was built and rig-tested (Rodent_tri_v2
 * approach: NOP the two 0xFFFE checks + INDEX16->INDEX32 code cave) and
 * it crashes stock content at the loading screen (RUNTIME 00:00:02):
 * the mesh optimizer still emits 16-bit WORD indices, so a DWORD
 * buffer fills with garbage and the first indexed draw faults. Keep
 * every per-geom allocation at INDEX16.
 *
 * File-side rules for big custom levels (verified on the rig, see README):
 *   - total strip-vertex refs SUM(tri+2) per file <= ~60K (margin under 64K)
 *   - every single strip <= 64 tris (stock max is 93)
 *   - every S6 leaf <= 8 geoms (stock max per leaf is 10)
 * Use tri_strip_fix.py (subdivide + regroup) to bring files into range.
 *
 *  Proxy rules (v3 lazy):
 *    - LoadLibraryA("bass_real.dll") runs ONLY inside EnsureRealBass(),
 *      on the first BASS call — never in DllMain.
 *    - No .def forwarders; exports are plain __declspec(dllexport)
 *      __stdcall (link with --add-stdcall-alias for undecorated names).
 *    - BASS_Init returns FALSE (0) when bass_real.dll is missing.
 *    - No stdio / file I/O anywhere; diagnostics via OutputDebugStringA.
 *
 * Build:
 *   i686-w64-mingw32-gcc -shared -o bass.dll Rodent_tri_fix.c -O2 -static \
 *     -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--add-stdcall-alias \
 *     -Wall -Wextra
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

/* ── v3 lazy BASS proxy ───────────────────────────────────────────────── */

typedef void  (__stdcall *BASS_Stop_t)(void);
typedef int   (__stdcall *BASS_ChannelSetAttributes_t)(DWORD, float, int, int);
typedef int   (__stdcall *BASS_Free_t)(void);
typedef int   (__stdcall *BASS_Init_t)(int, DWORD, DWORD, HWND, void *);
typedef int   (__stdcall *BASS_Start_t)(void);
typedef int   (__stdcall *BASS_SetConfig_t)(DWORD, DWORD);
typedef int   (__stdcall *BASS_ChannelStop_t)(DWORD);
typedef int   (__stdcall *BASS_MusicPlayEx_t)(DWORD, DWORD, BOOL);
typedef int   (__stdcall *BASS_ErrorGetCode_t)(void);
typedef DWORD (__stdcall *BASS_MusicLoad_t)(int, void *, DWORD, DWORD, DWORD, DWORD);

static HMODULE g_hRealBass = NULL;
static int g_bassResolveTried = 0;
static BASS_Stop_t                 real_BASS_Stop = NULL;
static BASS_ChannelSetAttributes_t real_BASS_ChannelSetAttributes = NULL;
static BASS_Free_t                 real_BASS_Free = NULL;
static BASS_Init_t                 real_BASS_Init = NULL;
static BASS_Start_t                real_BASS_Start = NULL;
static BASS_SetConfig_t            real_BASS_SetConfig = NULL;
static BASS_ChannelStop_t          real_BASS_ChannelStop = NULL;
static BASS_MusicPlayEx_t          real_BASS_MusicPlayEx = NULL;
static BASS_ErrorGetCode_t         real_BASS_ErrorGetCode = NULL;
static BASS_MusicLoad_t            real_BASS_MusicLoad = NULL;

/* Lazy loader: first BASS call resolves bass_real.dll. Never called from
 * DllMain, so no loader-lock risk. Benign if raced: idempotent. */
static void EnsureRealBass(void) {
    HMODULE hSelf;
    char path[MAX_PATH];
    char *sep;

    if (g_bassResolveTried)
        return;
    g_bassResolveTried = 1;

    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (!g_hRealBass) {
        /* Retry next to our own module (this proxy is bass.dll). */
        hSelf = GetModuleHandleA("bass.dll");
        if (hSelf && GetModuleFileNameA(hSelf, path, MAX_PATH)) {
            sep = strrchr(path, '\\');
            if (sep) {
                strcpy(sep + 1, "bass_real.dll");
                g_hRealBass = LoadLibraryA(path);
            }
        }
    }
    if (!g_hRealBass)
        return;

    real_BASS_Stop                 = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop");
    real_BASS_ChannelSetAttributes = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
    real_BASS_Free                 = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free");
    real_BASS_Init                 = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init");
    real_BASS_Start                = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start");
    real_BASS_SetConfig            = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig");
    real_BASS_ChannelStop          = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    real_BASS_MusicPlayEx          = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
    real_BASS_ErrorGetCode         = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
    real_BASS_MusicLoad            = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
}

__declspec(dllexport) void __stdcall BASS_Stop(void) {
    EnsureRealBass();
    if (real_BASS_Stop)
        real_BASS_Stop();
}

__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD h, float freq, int vol, int pan) {
    EnsureRealBass();
    if (real_BASS_ChannelSetAttributes)
        return real_BASS_ChannelSetAttributes(h, freq, vol, pan);
    return 0;
}

__declspec(dllexport) int __stdcall BASS_Free(void) {
    EnsureRealBass();
    if (real_BASS_Free)
        return real_BASS_Free();
    return 0;
}

__declspec(dllexport) int __stdcall BASS_Init(int device, DWORD freq, DWORD flags, HWND win, void *clsid) {
    EnsureRealBass();
    if (real_BASS_Init)
        return real_BASS_Init(device, freq, flags, win, clsid);
    return 0; /* FALSE: no audio without bass_real.dll */
}

__declspec(dllexport) int __stdcall BASS_Start(void) {
    EnsureRealBass();
    if (real_BASS_Start)
        return real_BASS_Start();
    return 0;
}

__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD opt, DWORD val) {
    EnsureRealBass();
    if (real_BASS_SetConfig)
        return real_BASS_SetConfig(opt, val);
    return 0;
}

__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD h) {
    EnsureRealBass();
    if (real_BASS_ChannelStop)
        return real_BASS_ChannelStop(h);
    return 0;
}

__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD h, DWORD pos, BOOL seek) {
    EnsureRealBass();
    if (real_BASS_MusicPlayEx)
        return real_BASS_MusicPlayEx(h, pos, seek);
    return 0;
}

__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) {
    EnsureRealBass();
    if (real_BASS_ErrorGetCode)
        return real_BASS_ErrorGetCode();
    return 0;
}

__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int mem, void *file, DWORD off, DWORD len, DWORD flags, DWORD freq) {
    EnsureRealBass();
    if (real_BASS_MusicLoad)
        return real_BASS_MusicLoad(mem, file, off, len, flags, freq);
    return 0;
}

/* ── Game constants ───────────────────────────────────────────────────── */

static const DWORD ADDR_BuildVertexBuffer = 0x0046f8d0u; /* MeshWorld_BuildVertexBuffer */

static const DWORD MW_MB_ARRAY_PTR  = 0x438u; /* MeshBuffer** array */
static const DWORD MW_MB_LIST_COUNT = 0x30u;  /* MeshBuffer count */
static const DWORD MW_CPU_BUFFER    = 0x448u; /* void* CPU combined buffer */
static const DWORD MW_COMBINED_VB   = 0x44cu; /* IDirect3DVertexBuffer8* */
static const DWORD MW_OPTIMIZED_FLAG = 0x459u; /* BYTE: 1 = use combined VB */

static const DWORD MB_OPTIMIZED_FLAG = 0x85cu; /* BYTE: 1 = optimized */
static const DWORD MB_SUBMESH_COUNT  = 0x428u; /* int submesh count */
static const DWORD MB_SUBMESH_ARRAY  = 0x830u; /* Submesh** array */

static const DWORD SM_VERTEX_COUNT = 0x04u; /* int vertex count (+2 degenerate) */
static const DWORD SM_VERTEX_DATA  = 0x10u; /* float* CPU vertex data */

static const int VERTEX_LIMIT = 0xFFFE; /* max vertices addressable by 16-bit index */

/* ── Detour state ─────────────────────────────────────────────────────── */

static const BYTE EXPECTED_PROLOGUE[5] = { 0x83, 0xEC, 0x10, 0x53, 0x55 };
static const int PROLOGUE_COPY_BYTES = 5;

static unsigned char *g_trampoline = NULL;
static int g_hookInstalled = 0;

typedef void (__fastcall *BuildVB_t)(DWORD *meshworld);
static BuildVB_t g_orig_BuildVB = NULL;


/* ── Count total vertices (no freeing, no I/O) ────────────────────────── */

static int CountTotalVertices(DWORD meshworld) {
    int mbCount, total, i, j;
    DWORD *mbArray;
    DWORD mb, sm;
    DWORD *smArray;
    int smCount, smVerts;

    if (IsBadReadPtr((void *)meshworld, 0x460))
        return 0;

    mbCount = *(int *)((BYTE *)meshworld + MW_MB_LIST_COUNT);
    if (mbCount <= 0)
        return 0;

    mbArray = *(DWORD **)((BYTE *)meshworld + MW_MB_ARRAY_PTR);
    if (!mbArray || IsBadReadPtr(mbArray, (UINT_PTR)(mbCount * 4)))
        return 0;

    (void)SM_VERTEX_DATA; /* +0x10: CPU vertex data (freed by original BuildVB; kept for layout doc) */

    total = 0;
    for (i = 0; i < mbCount; i++) {
        mb = mbArray[i];
        if (mb < 0x10000u)
            continue;
        if (IsBadReadPtr((void *)mb, 0x860))
            continue;
        if (*(BYTE *)((BYTE *)mb + MB_OPTIMIZED_FLAG) == 0)
            continue;

        smCount = *(int *)((BYTE *)mb + MB_SUBMESH_COUNT);
        if (smCount <= 0)
            continue;

        smArray = *(DWORD **)((BYTE *)mb + MB_SUBMESH_ARRAY);
        if (!smArray || IsBadReadPtr(smArray, (UINT_PTR)(smCount * 4)))
            continue;

        for (j = 0; j < smCount; j++) {
            sm = smArray[j];
            if (sm < 0x10000u)
                continue;
            if (IsBadReadPtr((void *)sm, 0x14))
                continue;
            smVerts = *(int *)((BYTE *)sm + SM_VERTEX_COUNT);
            if (smVerts > 0)
                total += smVerts + 2;
        }
    }

    return total;
}

/* ── Hook: MeshWorld_BuildVertexBuffer (zero file logging) ───────────── */

static void __fastcall Hooked_BuildVB(DWORD *meshworld, void *edx) {
    int totalVerts;

    (void)edx;

    if (!meshworld || IsBadReadPtr(meshworld, 0x460)) {
        if (g_orig_BuildVB)
            g_orig_BuildVB(meshworld);
        return;
    }

    totalVerts = CountTotalVertices((DWORD)meshworld);

    if (totalVerts <= VERTEX_LIMIT) {
        if (g_orig_BuildVB)
            g_orig_BuildVB(meshworld);
        return;
    }

    /* Over the combined-VB limit: force the game's fallback render path.
     * Never call the original — it would free per-submesh CPU data before
     * failing to build the combined VB. Debugger-only notice, no file I/O. */
    *(BYTE *)((BYTE *)meshworld + MW_OPTIMIZED_FLAG) = 0;
    *(void **)((BYTE *)meshworld + MW_CPU_BUFFER) = NULL;
    *(void **)((BYTE *)meshworld + MW_COMBINED_VB) = NULL;
    OutputDebugStringA("[rodent_tri_fix] total verts over 65534: combined VB skipped, fallback path\n");
}

/* ── Detour install/remove ────────────────────────────────────────────── */

static int InstallDetour(DWORD targetAddr, void *hookFunc, int copyBytes,
                         unsigned char **outTramp) {
    DWORD oldProt;
    unsigned char *tramp;
    void *target = (void *)targetAddr;

    if (IsBadReadPtr(target, (UINT_PTR)copyBytes))
        return 0;
    if (memcmp(target, EXPECTED_PROLOGUE, (size_t)copyBytes) != 0) {
        OutputDebugStringA("[rodent_tri_fix] ERROR: BuildVB prologue mismatch, hook NOT installed\n");
        return 0;
    }

    tramp = (unsigned char *)VirtualAlloc(NULL, 16,
        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp)
        return 0;

    memcpy(tramp, target, (size_t)copyBytes);
    tramp[copyBytes] = 0xE9; /* JMP rel32 back to target + copyBytes */
    *(DWORD *)(tramp + copyBytes + 1) =
        (DWORD)((DWORD)targetAddr + (DWORD)copyBytes
                - ((DWORD)(DWORD_PTR)(tramp + copyBytes) + 5u));

    if (!VirtualProtect(target, (SIZE_T)copyBytes, PAGE_EXECUTE_READWRITE, &oldProt)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return 0;
    }
    *(BYTE *)targetAddr = 0xE9; /* JMP rel32 to hook */
    *(DWORD *)(targetAddr + 1) = (DWORD)((DWORD)(DWORD_PTR)hookFunc - (targetAddr + 5u));
    VirtualProtect(target, (SIZE_T)copyBytes, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), target, (SIZE_T)copyBytes);

    *outTramp = tramp;
    return 1;
}

static void RemoveDetour(DWORD targetAddr, int copyBytes, unsigned char **tramp) {
    DWORD oldProt;
    void *target;

    if (!tramp || !*tramp)
        return;
    target = (void *)targetAddr;
    if (!IsBadReadPtr(target, (UINT_PTR)copyBytes)) {
        if (VirtualProtect(target, (SIZE_T)copyBytes, PAGE_EXECUTE_READWRITE, &oldProt)) {
            memcpy(target, *tramp, (size_t)copyBytes);
            VirtualProtect(target, (SIZE_T)copyBytes, oldProt, &oldProt);
            FlushInstructionCache(GetCurrentProcess(), target, (SIZE_T)copyBytes);
        }
    }
    VirtualFree(*tramp, 0, MEM_RELEASE);
    *tramp = NULL;
}


/* ── Background thread: install everything after a short sleep ────────── */

static DWORD WINAPI patch_thread(LPVOID lpParam) {
    (void)lpParam;
    Sleep(500); /* let the game finish loading before touching .text */

    /* Per-geom INDEX16 patches intentionally absent: rig tests showed the
     * INDEX32 conversion crashes stock content at the loading screen
     * (optimizer still emits WORD indices). See header. */

    if (InstallDetour(ADDR_BuildVertexBuffer, (void *)Hooked_BuildVB,
                      PROLOGUE_COPY_BYTES, &g_trampoline)) {
        g_orig_BuildVB = (BuildVB_t)g_trampoline;
        g_hookInstalled = 1;
        OutputDebugStringA("[rodent_tri_fix] BuildVertexBuffer bypass hook OK\n");
    } else {
        OutputDebugStringA("[rodent_tri_fix] BuildVertexBuffer hook FAILED\n");
    }

    return 0;
}

/* ── DllMain: spawn worker only — no LoadLibrary, no file I/O ─────────── */

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    HANDLE h;

    (void)lpvReserved;

    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        h = CreateThread(NULL, 0, patch_thread, NULL, 0, NULL);
        if (h)
            CloseHandle(h);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        if (g_hookInstalled) {
            RemoveDetour(ADDR_BuildVertexBuffer, PROLOGUE_COPY_BYTES, &g_trampoline);
            g_hookInstalled = 0;
        }
    }
    return TRUE;
}
