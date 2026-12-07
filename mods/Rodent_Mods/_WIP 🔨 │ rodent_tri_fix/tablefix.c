/* tablefix — redirect the 3 collision-vertex LEAs (disp32 0x4FE1CC) to a
 * 32MB heap buffer. Fixes the fixed-table overflow that kills level loads
 * past ~21K strip-vertex refs (crash at 0x45F113 via wild ESI).
 * v3 lazy BASS proxy; no stdio; OutputDebugStringA only.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

/* -- v3 lazy BASS proxy (same 10 imports) -- */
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
static void EnsureRealBass(void) {
    HMODULE hSelf; char path[MAX_PATH]; char *sep;
    if (g_bassResolveTried) return;
    g_bassResolveTried = 1;
    g_hRealBass = LoadLibraryA("bass_real.dll");
    if (!g_hRealBass) {
        hSelf = GetModuleHandleA("bass.dll");
        if (hSelf && GetModuleFileNameA(hSelf, path, MAX_PATH)) {
            sep = strrchr(path, '\\');
            if (sep) { strcpy(sep + 1, "bass_real.dll"); g_hRealBass = LoadLibraryA(path); }
        }
    }
    if (!g_hRealBass) return;
    real_BASS_Stop = (BASS_Stop_t)GetProcAddress(g_hRealBass, "BASS_Stop");
    real_BASS_ChannelSetAttributes = (BASS_ChannelSetAttributes_t)GetProcAddress(g_hRealBass, "BASS_ChannelSetAttributes");
    real_BASS_Free = (BASS_Free_t)GetProcAddress(g_hRealBass, "BASS_Free");
    real_BASS_Init = (BASS_Init_t)GetProcAddress(g_hRealBass, "BASS_Init");
    real_BASS_Start = (BASS_Start_t)GetProcAddress(g_hRealBass, "BASS_Start");
    real_BASS_SetConfig = (BASS_SetConfig_t)GetProcAddress(g_hRealBass, "BASS_SetConfig");
    real_BASS_ChannelStop = (BASS_ChannelStop_t)GetProcAddress(g_hRealBass, "BASS_ChannelStop");
    real_BASS_MusicPlayEx = (BASS_MusicPlayEx_t)GetProcAddress(g_hRealBass, "BASS_MusicPlayEx");
    real_BASS_ErrorGetCode = (BASS_ErrorGetCode_t)GetProcAddress(g_hRealBass, "BASS_ErrorGetCode");
    real_BASS_MusicLoad = (BASS_MusicLoad_t)GetProcAddress(g_hRealBass, "BASS_MusicLoad");
}
__declspec(dllexport) void __stdcall BASS_Stop(void) { EnsureRealBass(); if (real_BASS_Stop) real_BASS_Stop(); }
__declspec(dllexport) int __stdcall BASS_ChannelSetAttributes(DWORD h, float f, int v, int p) { EnsureRealBass(); if (real_BASS_ChannelSetAttributes) return real_BASS_ChannelSetAttributes(h, f, v, p); return 0; }
__declspec(dllexport) int __stdcall BASS_Free(void) { EnsureRealBass(); if (real_BASS_Free) return real_BASS_Free(); return 0; }
__declspec(dllexport) int __stdcall BASS_Init(int d, DWORD f, DWORD fl, HWND w, void *c) { EnsureRealBass(); if (real_BASS_Init) return real_BASS_Init(d, f, fl, w, c); return 0; }
__declspec(dllexport) int __stdcall BASS_Start(void) { EnsureRealBass(); if (real_BASS_Start) return real_BASS_Start(); return 0; }
__declspec(dllexport) int __stdcall BASS_SetConfig(DWORD o, DWORD v) { EnsureRealBass(); if (real_BASS_SetConfig) return real_BASS_SetConfig(o, v); return 0; }
__declspec(dllexport) int __stdcall BASS_ChannelStop(DWORD h) { EnsureRealBass(); if (real_BASS_ChannelStop) return real_BASS_ChannelStop(h); return 0; }
__declspec(dllexport) int __stdcall BASS_MusicPlayEx(DWORD h, DWORD p, BOOL s) { EnsureRealBass(); if (real_BASS_MusicPlayEx) return real_BASS_MusicPlayEx(h, p, s); return 0; }
__declspec(dllexport) int __stdcall BASS_ErrorGetCode(void) { EnsureRealBass(); if (real_BASS_ErrorGetCode) return real_BASS_ErrorGetCode(); return 0; }
__declspec(dllexport) DWORD __stdcall BASS_MusicLoad(int m, void *f, DWORD o, DWORD l, DWORD fl, DWORD fr) { EnsureRealBass(); if (real_BASS_MusicLoad) return real_BASS_MusicLoad(m, f, o, l, fl, fr); return 0; }

/* -- BuildVB bypass (Rodent_tri_fix): skip combined VB over 65534 verts -- */
static const DWORD BV_ADDR = 0x0046f8d0u;
static const BYTE BV_PROLOGUE[5] = { 0x83, 0xEC, 0x10, 0x53, 0x55 };
typedef void (__fastcall *BuildVB_t)(DWORD *meshworld);
static BuildVB_t g_orig_BV = NULL;
static unsigned char *g_trampBV = NULL;

static int BV_CountTotal(DWORD meshworld) {
    int mbCount, total, i, j;
    DWORD *mbArray;
    DWORD mb, sm;
    DWORD *smArray;
    int smCount, smVerts;
    if (IsBadReadPtr((void *)meshworld, 0x460)) return 0;
    mbCount = *(int *)((BYTE *)meshworld + 0x30u);
    if (mbCount <= 0) return 0;
    mbArray = *(DWORD **)((BYTE *)meshworld + 0x438u);
    if (!mbArray || IsBadReadPtr(mbArray, (UINT_PTR)(mbCount * 4))) return 0;
    total = 0;
    for (i = 0; i < mbCount; i++) {
        mb = mbArray[i];
        if (mb < 0x10000u) continue;
        if (IsBadReadPtr((void *)mb, 0x860)) continue;
        if (*(BYTE *)((BYTE *)mb + 0x85Cu) == 0) continue;
        smCount = *(int *)((BYTE *)mb + 0x428u);
        if (smCount <= 0) continue;
        smArray = *(DWORD **)((BYTE *)mb + 0x830u);
        if (!smArray || IsBadReadPtr(smArray, (UINT_PTR)(smCount * 4))) continue;
        for (j = 0; j < smCount; j++) {
            sm = smArray[j];
            if (sm < 0x10000u) continue;
            if (IsBadReadPtr((void *)sm, 0x14)) continue;
            smVerts = *(int *)((BYTE *)sm + 0x04u);
            if (smVerts > 0) total += smVerts + 2;
        }
    }
    return total;
}

static void __fastcall Hooked_BV(DWORD *meshworld, void *edx) {
    (void)edx;
    if (!meshworld || IsBadReadPtr(meshworld, 0x460)) {
        if (g_orig_BV) g_orig_BV(meshworld);
        return;
    }
    if (BV_CountTotal((DWORD)meshworld) <= 0xFFFE) {
        if (g_orig_BV) g_orig_BV(meshworld);
        return;
    }
    *(BYTE *)((BYTE *)meshworld + 0x459u) = 0;
    *(void **)((BYTE *)meshworld + 0x448u) = NULL;
    *(void **)((BYTE *)meshworld + 0x44Cu) = NULL;
    OutputDebugStringA("[tablefix] combined VB skipped, fallback path\n");
}

static int BV_Install(void) {
    DWORD oldProt;
    unsigned char *tramp;
    void *target = (void *)BV_ADDR;
    if (IsBadReadPtr(target, 5)) return 0;
    if (memcmp(target, BV_PROLOGUE, 5) != 0) {
        OutputDebugStringA("[tablefix] BuildVB prologue mismatch\n");
        return 0;
    }
    tramp = (unsigned char *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return 0;
    memcpy(tramp, target, 5);
    tramp[5] = 0xE9;
    *(DWORD *)(tramp + 6) = (DWORD)((DWORD)BV_ADDR + 5 - ((DWORD)(DWORD_PTR)(tramp + 5) + 5u));
    if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &oldProt)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return 0;
    }
    *(BYTE *)BV_ADDR = 0xE9;
    *(DWORD *)(BV_ADDR + 1) = (DWORD)((DWORD)(DWORD_PTR)Hooked_BV - (BV_ADDR + 5u));
    VirtualProtect(target, 5, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), target, 5);
    g_trampBV = tramp;
    g_orig_BV = (BuildVB_t)tramp;
    return 1;
}

/* -- heap table redirect -- */
static const DWORD LEA_SITES[3] = { 0x0045F0E1u, 0x0045F5ECu, 0x0045FA0Cu };
static const BYTE LEA_HEAD[3] = { 0x8D, 0x34, 0xB5 };
static const DWORD OLD_DISP = 0x004FE1CCu;

static DWORD WINAPI patch_thread(LPVOID lp) {
    unsigned char *heap;
    DWORD oldProt;
    int i, ok = 0;
    char buf[96];
    (void)lp;
    Sleep(500);
    heap = (unsigned char *)VirtualAlloc(NULL, 32u * 1024u * 1024u,
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!heap) {
        OutputDebugStringA("[tablefix] heap alloc FAILED\n");
        return 0;
    }
    /* prefill with BSS content so readers see identical in-range data */
    if (!IsBadReadPtr((void *)OLD_DISP, 0x39000))
        memcpy(heap + 0x1000, (void *)OLD_DISP, 0x39000);
    for (i = 0; i < 3; i++) {
        BYTE *at = (BYTE *)LEA_SITES[i];
        if (IsBadReadPtr(at, 7)) continue;
        if (memcmp(at, LEA_HEAD, 3) != 0) continue;
        if (*(DWORD *)(at + 3) != OLD_DISP) continue;
        if (!VirtualProtect(at, 7, PAGE_EXECUTE_READWRITE, &oldProt)) continue;
        /* +0x1000 headroom: the copy loop writes a header at [ESI-4] */
        *(DWORD *)(at + 3) = (DWORD)(DWORD_PTR)(heap + 0x1000);
        VirtualProtect(at, 7, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), at, 7);
        ok++;
    }
    wsprintfA(buf, "[tablefix] heap=%08X sites=%d/3\n", (DWORD)(DWORD_PTR)(heap + 0x1000), ok);
    OutputDebugStringA(buf);
    if (BV_Install())
        OutputDebugStringA("[tablefix] BuildVB bypass OK\n");
    else
        OutputDebugStringA("[tablefix] BuildVB bypass FAILED\n");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID x) {
    HANDLE t;
    (void)x;
    if (r == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        t = CreateThread(NULL, 0, patch_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
