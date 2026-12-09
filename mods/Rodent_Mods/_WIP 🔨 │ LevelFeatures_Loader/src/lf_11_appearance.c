/* Chapter 11 - Custom badball appearance (icy COLDBALL look)
 *
 * Method: per-ball field writes only, no vtable swaps, no render states.
 * The native ball render v[2] (0x402DE0, Ghidra-verified) already implements
 * everything needed per ball:
 *   - diffuse tint  from ball+0x2AC/+0x2B0/+0x2B4 (SetColorMultiplier)
 *   - emission pass from ball+0xC88/+0xC8C/+0xC90 when ball+0xC80 != 0,
 *     plus the border/outline sprites it always draws
 * So "made of ice" = pale diffuse + cold-blue emission + outline, all
 * stored ON the ball, plus an ice texture swap (see below) with strict
 * restore-first (mats + blend restored at every render entry + quit).
 *
 * Trigger: bare S1 ref named ICEBALL anywhere in the level (position
 * ignored) -> FEAT_ICEBALL -> this driver styles every BadBall-vtable ball
 * (native S1 BADBALLs and LFL-spawned ones alike) once each, tagged with
 * +0x2CD bit 7 (bits 0-2 belong to the lf_04 event edge flags; bit 7 is
 * free and +0x2CD is game-unused).
 */

#define ICE_APPEAR_TAG 0x80
#ifndef BADBALL_VTABLE
#define BADBALL_VTABLE 0x4CF3A0  /* BadBall vtable (slot 4 = chase AI) */
#endif

/* Ice preset, IEEE 754 bits (memcpy, never int-cast):
 *   tint     (0.70, 0.85, 1.00) pale diffuse (FAULTS 2026-12-08 spec,
 *            matches coldball.cpp apply_ice)
 *   emission (0.60, 0.85, 1.00) cold-blue glow, +0xC80 armed */
static void Ball_ApplyIceAppearance(DWORD bb) {
    float f;
    if (!bb || IsBadReadPtr((void *)bb, 0xD00)) return;
    if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) return;
    f = 0.70f; memcpy((void *)(bb + 0x2AC), &f, sizeof(float));
    f = 0.85f; memcpy((void *)(bb + 0x2B0), &f, sizeof(float));
    f = 1.00f; memcpy((void *)(bb + 0x2B4), &f, sizeof(float));
    f = 0.60f; memcpy((void *)(bb + 0xC88), &f, sizeof(float));
    f = 0.85f; memcpy((void *)(bb + 0xC8C), &f, sizeof(float));
    f = 1.00f; memcpy((void *)(bb + 0xC90), &f, sizeof(float));
    *(BYTE *)(bb + 0xC80) = 1;
    *(BYTE *)(bb + 0x2CD) |= (BYTE)ICE_APPEAR_TAG;
}

static void Feature_IceBalls(void *board, int level) {
    int n, i, styled = 0;
    DWORD *items;
    (void)level;
    if (*(BYTE *)((char *)board + 0x874)) return;  /* pause gate */
    if (!g_AthenaListGetSize) return;
    n = g_AthenaListGetSize((void *)((char *)board + UNI_BALL_LIST));
    if (n <= 0 || n > 64) return;
    items = *(DWORD **)((char *)board + UNI_BALL_LIST + 0x40C);
    if (!items || IsBadReadPtr(items, (DWORD)(n * 4))) return;
    for (i = 0; i < n; i++) {
        DWORD bb = items[i];
        DWORD vt;
        if (!bb || IsBadReadPtr((void *)bb, 0xD00)) continue;
        vt = *(DWORD *)bb;
        if (vt != BADBALL_VTABLE) continue;
        if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) continue;
        Ball_ApplyIceAppearance(bb);
        styled++;
    }
    if (styled > 0) {
        char ibg[64];
        wsprintfA(ibg, "IceBalls: styled %d badball(s)", styled);
        DebugLog(ibg);
    }
}

/* ---- Ice texture swap: per-draw mat redirect, coldballs only ----
 *
 * Tint alone can't beat a near-black texture (tint multiplies it), so the
 * ice look swaps the TEXTURE: per Ball_Render draw of a tagged coldball,
 * mat[0x12] (texture object, +0x48) is redirected to a preloaded
 * Textures\iceball.png object and diffuse alpha (+0x10) drops to 0.55 with
 * alpha blending on; the very next Ball_Render entry restores everything
 * (texture ptr, alpha, 3 render states) before that ball draws. Restore-first
 * ordering means every ball always draws with the right material — nothing
 * shared is ever left dirty, no post-draw hook needed.
 *
 * The ice object comes from the game's own texture manager: the manager ptr
 * is read live from the 8Ball texture object's +0xC (no globals needed) and
 * LoadTextureCached (0x455C50, __thiscall) builds/caches the iceball object
 * exactly like any stock texture. Missing Textures\iceball.png = tint-only
 * fallback, no dialog (the loader MessageBoxes on failure, so check first).
 */

#define ICEBALL_TEX_NAME "iceball.png"
#define ICE_DIFFUSE_ALPHA 0.55f

void ImpDiag(const char *msg);
void IceUnlistObject(void);
static int g_iceProbe1 = 0, g_iceProbe2 = 0, g_iceProbe3 = 0, g_iceProbe4 = 0;

static DWORD g_iceTexObj = 0;          /* ice texture object (manager-owned) */
static int g_iceListed = 0;             /* 1 while obj is in mgr list */
static DWORD g_iceMyDev = 0;   /* dev resolved in slot-2 hook, for compare */
static DWORD g_iceMgr = 0;             /* manager it came from (device at +0x154) */
static int g_iceSwapCount = 0;         /* submats redirected (restore pending) */
static DWORD g_iceSwapMats[8];        /* mat ptrs currently redirected */
static DWORD g_iceSwapTex[8];         /* mat[0x12] values before redirect */
static float g_iceSwapAlpha[8];        /* mat+0x10 values before dimming */
static DWORD g_iceSavedRS[3] = { 0, 2, 1 }; /* ABE/SRC/DST before forcing */
static unsigned char *g_iceRenderTramp = NULL;

typedef DWORD (__thiscall *IceLoadTex_t)(void *mgr, const char *name, int useCache);
typedef DWORD (__stdcall *IceSetRS_t)(void *dev, DWORD state, DWORD val);
typedef DWORD (__stdcall *IceGetRS_t)(void *dev, DWORD state, DWORD *val);

/* Restore armed swap if (and only if) our ice texture is still in the
 * slot. Safe to call any time the race board is alive; after level
 * teardown the slot check fails and nothing is written. */
void IceForceRestore(void) {
    if (g_iceSwapCount) {
        int k;
        for (k = 0; k < g_iceSwapCount && k < 8; k++) {
            DWORD m = g_iceSwapMats[k];
            if (m && !IsBadReadPtr((void *)m, 0x50)) {
                if (*(DWORD *)(m + 0x48) == g_iceTexObj && g_iceTexObj) {
                    memcpy((void *)(m + 0x48), &g_iceSwapTex[k], 4);
                    memcpy((void *)(m + 0x10), &g_iceSwapAlpha[k], 4);
                }
            }
        }
        g_iceSwapCount = 0;
    }
}

/* Blend restore (render-thread only): back to native opaque
 * (ABE 0 / SRC 2 / DST 1). Called from render entry points + quit path —
 * never from the background patch thread. */
static int g_iceABE = 0;   /* 1 while blend left enabled for ice draw */
void IceRestoreBlend(void) {
    if (!g_iceABE) return;
    if (g_iceMyDev && !IsBadReadPtr((void *)g_iceMyDev, 8)) {
        DWORD vt = *(DWORD *)g_iceMyDev;
        if (vt && !IsBadReadPtr((void *)vt, 0xD0)) {
            IceSetRS_t srs = (IceSetRS_t)(*(DWORD *)(vt + 0xC8));
            if (srs) {
                srs((void *)g_iceMyDev, 27, 0);
                srs((void *)g_iceMyDev, 19, 2);
                srs((void *)g_iceMyDev, 20, 1);
            }
        }
    }
    g_iceABE = 0;
}

/* Must be non-static: referenced from naked asm below. */
static int g_iceProbe0 = 0;
void BallRenderIceLogic(DWORD ball) {
    if (!g_iceProbe0) { g_iceProbe0 = 1; ImpDiag("ICE probe0: render logic entered"); }
    /* 1. Restore any redirect armed by the previous draw, FIRST
     * (mats + blend — never leak shared state into the next draw). */
    if (g_iceSwapCount || g_iceABE) {
        IceForceRestore();
        IceRestoreBlend();
    }
    if (!ball || IsBadReadPtr((void *)ball, 0xD00)) return;
    if (*(DWORD *)ball != BADBALL_VTABLE) return;
    if (!(*(BYTE *)(ball + 0x2CD) & ICE_APPEAR_TAG)) return;
    if (!g_iceProbe1) { g_iceProbe1 = 1; ImpDiag("ICE probe1: tagged ball reaches render logic"); }
    {
        DWORD app, mesh, mw, matarr, items;
        int look, count, k;
        void *dev;
        IceGetRS_t grs;
        IceSetRS_t srs;
        float a;
        app = *(DWORD *)(ball + 0x10);
        if (!app || IsBadReadPtr((void *)app, 0x400)) return;
        look = *(int *)(ball + 0x754);
        if (look < 0 || look > 2) return;
        /* The slot-2 render draws the App+0x268 mesh (NOT App+0x244[look],
         * which is the Ball_Render path). Swap what THIS draw uses. */
        mesh = *(DWORD *)(app + 0x268);
        if (!mesh || IsBadReadPtr((void *)mesh, 0x10)) return;
        mw = *(DWORD *)(mesh + 8);
        if (!mw || IsBadReadPtr((void *)mw, 0x460)) return;
        if (*(BYTE *)(mw + 0x459) != 1) return;
        /* Material index comes from the RenderFull submesh cursor
         * (*(item+4)), NOT from mw+4: walk every submesh. */
        count = *(int *)(mw + 0x30);
        if (count < 1 || count > 8) return;
        items = *(DWORD *)(mw + 0x438);
        if (!items || IsBadReadPtr((void *)items, (DWORD)count * 4)) return;
        matarr = *(DWORD *)(mw + 0x28);
        if (!matarr || IsBadReadPtr((void *)matarr, 0x50)) return;
        for (k = 0; k < count; k++) {
            DWORD it = *(DWORD *)(items + (DWORD)k * 4);
            DWORD mat, tex0, mgr;
            if (!it || IsBadReadPtr((void *)it, 8)) return;
            mat = *(DWORD *)(it + 4) * 0x50 + matarr;
            if (IsBadReadPtr((void *)mat, 0x50)) return;
            tex0 = *(DWORD *)(mat + 0x48);
            if (!tex0 || IsBadReadPtr((void *)tex0, 0x24)) return;
            if (k == 0) {
                DWORD gfx;
                mgr = *(DWORD *)(tex0 + 0xC);
                if (!mgr || IsBadReadPtr((void *)mgr, 0x800)) return;
                gfx = *(DWORD *)(app + 0x174);
                if (!gfx || IsBadReadPtr((void *)gfx, 0x800)) return;
                dev = *(void **)((char *)gfx + 0x154);
                if (!dev || IsBadReadPtr(dev, 8)) return;
                g_iceMyDev = (DWORD)dev;  /* ground-truth compare for probe */
                if (!g_iceProbe2) { g_iceProbe2 = 1; ImpDiag("ICE probe2: mgr/dev resolve ok"); }
                if (g_iceTexObj && IsBadReadPtr((void *)g_iceTexObj, 0x24))
                    g_iceTexObj = 0;  /* manager flushed it: reload */
                if (!g_iceTexObj) {
                    DWORD fa = GetFileAttributesA("Textures\\iceball.png");
                    IceLoadTex_t lt;
                    if (!g_iceProbe3) { g_iceProbe3 = 1; ImpDiag("ICE probe3: file check runs"); }
                    if (fa == 0xFFFFFFFFu || (fa & 0x10))
                        return;  /* absent: tint-only */
                    lt = (IceLoadTex_t)(g_moduleBase + 0x00055C50);
                    g_iceTexObj = lt((void *)mgr, ICEBALL_TEX_NAME, 1);
                    { char txb[64]; wsprintfA(txb, "ICE probe3b: loader returned 0x%08X", g_iceTexObj); ImpDiag(txb); }
                    if (!g_iceTexObj || IsBadReadPtr((void *)g_iceTexObj, 0x24)) {
                        g_iceTexObj = 0;
                        return;
                    }
                    g_iceListed = 1;
                    g_iceMgr = mgr;
                }
                g_iceMgr = mgr;
                grs = (IceGetRS_t)(*(DWORD *)(*(DWORD *)dev + 0xCC));
                srs = (IceSetRS_t)(*(DWORD *)(*(DWORD *)dev + 0xC8));
                /* BISECT-2: the srs(27,1) call crashes at slot-2 entry even
                 * though byte-identical to native. Context (pre-draw vs
                 * mid-draw) is the remaining variable: set it from the
                 * ApplyMat probe instead, in native call context. */
                if (!g_iceProbe4) { ImpDiag("ICE probe3c: render states set"); }
            }
            g_iceSwapMats[k] = mat;
            g_iceSwapTex[k] = tex0;
            memcpy(&g_iceSwapAlpha[k], (void *)(mat + 0x10), 4);
            memcpy((void *)(mat + 0x48), &g_iceTexObj, 4);
            a = ICE_DIFFUSE_ALPHA;
            memcpy((void *)(mat + 0x10), &a, 4);
        }
        g_iceSwapCount = count;
        if (!g_iceProbe4) { g_iceProbe4 = 1; ImpDiag("ICE probe4: swap armed"); }
        /* Keep the object listed: teardown frees it through the native
         * manager path. Unlisting while armed left a dangling mat pointer
         * and menu-wide glitches (2026-12-09). */
    }
}

__attribute__((naked)) static void Hook_BallRenderIce(void) {
    __asm__ __volatile__(
        "pushal\n\t"
        "pushl %%ecx\n\t"
        "call  _BallRenderIceLogic\n\t"
        "addl  $4, %%esp\n\t"
        "popal\n\t"
        "jmpl  *_g_iceRenderTramp\n\t"
        ::: "memory"
    );
}

/* Must be non-static: called from lf_08 PatchThread. */
void InstallBallRenderIceHook(void) {
    DWORD targetAddr = g_moduleBase + 0x00002DE0;
    unsigned char *orig = (unsigned char *)targetAddr;
    static const unsigned char want14[14] =
        { 0x6A,0xFF, 0x68,0x73,0x92,0x4C,0x00, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x50 };
    int i;
    DWORD oldProtect;
    if (g_iceRenderTramp) return;
    for (i = 0; i < 14; i++) if (orig[i] != want14[i]) {
        DebugLog("BallRenderIceHook: prologue mismatch, skipping");
        return;
    }
    g_iceRenderTramp = VirtualAlloc(NULL, 24,
                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_iceRenderTramp) return;
    memcpy(g_iceRenderTramp, orig, 14);
    g_iceRenderTramp[14] = 0xE9;  /* JMP back to original+14 */
    *(DWORD *)(g_iceRenderTramp + 15) =
        (targetAddr + 14) - ((DWORD)g_iceRenderTramp + 19);
    if (!VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(g_iceRenderTramp, 0, MEM_RELEASE);
        g_iceRenderTramp = NULL;
        return;
    }
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)&Hook_BallRenderIce - (targetAddr + 5);
    { int nz; for (nz = 5; nz < 14; nz++) orig[nz] = 0x90; }
    VirtualProtect(orig, 14, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 14);
    DebugLog("BallRenderIceHook: installed at renderv2");
}

/* Must be non-static: called from lf_08 RestoreAllHooks. */
void RestoreBallRenderIceHook(void) {
    if (!g_moduleBase) goto freetrap;
    {
        unsigned char *orig = (unsigned char *)(g_moduleBase + 0x00002DE0);
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            goto freetrap;
        if (IsBadReadPtr(orig, 14)) goto freetrap;
        if (orig[0] == 0xE9) {
            DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
            if (cur == (DWORD)&Hook_BallRenderIce) {
                static const unsigned char orig14[14] =
                    { 0x6A,0xFF, 0x68,0x73,0x92,0x4C,0x00, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x50 };
                DWORD oldProtect;
                if (VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    memcpy(orig, orig14, 14);
                    VirtualProtect(orig, 14, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), orig, 14);
                }
            }
        }
    }
freetrap:
    IceForceRestore();
    if (g_iceRenderTramp) {
        VirtualFree(g_iceRenderTramp, 0, MEM_RELEASE);
        g_iceRenderTramp = NULL;
    }
    g_iceSwapCount = 0;
    g_iceTexObj = 0;
}

/* Remove our ice texture from the manager's registry list so level
 * teardown never walks it. Header at mgr+0x2e4 (LoadTextureCached
 * 0x455C50: count at +0x2e8, items pointer at +0x6f0). The object
 * itself leaks (0x74 + D3D texture) — negligible. */
void IceUnlistObject(void) {
    if (g_iceTexObj && g_iceListed && g_iceMgr && !IsBadReadPtr((void *)g_iceMgr, 0x800)) {
        DWORD count, itemsPtr, i;
        if (IsBadReadPtr((void *)(g_iceMgr + 0x2e8), 4)) return;
        count = *(DWORD *)(g_iceMgr + 0x2e8);
        if (count == 0 || count > 100000) return;
        if (IsBadReadPtr((void *)(g_iceMgr + 0x6f0), 4)) return;
        itemsPtr = *(DWORD *)(g_iceMgr + 0x6f0);
        if (!itemsPtr || IsBadReadPtr((void *)itemsPtr, 4)) return;
        for (i = 0; i < count; i++) {
            DWORD slot = itemsPtr + i * 4;
            DWORD val;
            if (IsBadReadPtr((void *)slot, 4)) break;
            val = *(DWORD *)slot;
            if (val == g_iceTexObj) {
                DWORD j;
                for (j = i; j + 1 < count; j++) {
                    DWORD s2 = itemsPtr + (j + 1) * 4;
                    if (IsBadReadPtr((void *)s2, 4)) break;
                    *(DWORD *)(itemsPtr + j * 4) = *(DWORD *)s2;
                }
                *(DWORD *)(g_iceMgr + 0x2e8) = count - 1;
                ImpDiag("ICE quit: unlisted ice object");
                break;
            }
        }
    }
    g_iceListed = 0;
}

/* Ground-truth device probe: what device does the NATIVE ApplyMat path
 * actually use? Read-only: logs native dev + its slot-50 target once,
 * plus whether our ice mat passes through here. No device calls. */
static int g_iceAMProbe = 0;
/* g_iceABE lives above (needed by IceRestoreBlend). */
void ApplyMatProbe(DWORD gfx, DWORD mat) {
    if (!gfx || IsBadReadPtr((void *)gfx, 0x800)) return;
    if (g_iceMyDev && !g_iceAMProbe) {
        DWORD dev;
        g_iceAMProbe = 1;
        if (IsBadReadPtr((void *)(gfx + 0x154), 4)) {
            ImpDiag("ICE applymat: gfx+0x154 unreadable");
            return;
        }
        dev = *(DWORD *)(gfx + 0x154);
        if (!dev || IsBadReadPtr((void *)dev, 8)) {
            ImpDiag("ICE applymat: native dev unreadable");
            return;
        }
        {
            char txb[128];
            DWORD myvt = 0, natvt = 0;
            if (!IsBadReadPtr((void *)g_iceMyDev, 8))
                myvt = *(DWORD *)g_iceMyDev;
            natvt = *(DWORD *)dev;
            wsprintfA(txb, "ICE applymat: mydev=0x%08X natdev=0x%08X myvt=0x%08X natvt=0x%08X",
                g_iceMyDev, dev, myvt, natvt);
            ImpDiag(txb);
            if (!IsBadReadPtr((void *)dev, 0xCC)) {
                DWORD mysrs = myvt ? *(DWORD *)(myvt + 0xC8) : 0;
                DWORD natsrs = *(DWORD *)(natvt + 0xC8);
                wsprintfA(txb, "ICE applymat: mysrs=0x%08X natsrs=0x%08X",
                    mysrs, natsrs);
                ImpDiag(txb);
            }
        }
    }
    {
        int isIce = (mat && !IsBadReadPtr((void *)mat, 0x50) &&
                     g_iceTexObj && *(DWORD *)(mat + 0x48) == g_iceTexObj);
        if (isIce) {
            /* Pointer bug fixed (single-deref): set full blend for the
             * ice draw. Native else-branch never touches 0x1b, survives. */
            if (!IsBadReadPtr((void *)(gfx + 0x154), 4)) {
                DWORD dev2 = *(DWORD *)(gfx + 0x154);
                if (dev2 && !IsBadReadPtr((void *)dev2, 8)) {
                    IceSetRS_t srs2 =
                        (IceSetRS_t)(*(DWORD *)(*(DWORD *)dev2 + 0xC8));
                    srs2((void *)dev2, 27, 1);
                    srs2((void *)dev2, 19, 5);
                    srs2((void *)dev2, 20, 6);
                    g_iceABE = 1;
                    if (g_iceAMProbe == 1) {
                        g_iceAMProbe = 2;
                        ImpDiag("ICE applymat: blend set at ApplyMat");
                    }
                }
            }
        } else if (g_iceABE) {
            /* Next non-ice draw: restore opaque so only the ball blends. */
            if (!IsBadReadPtr((void *)(gfx + 0x154), 4)) {
                DWORD dev2 = *(DWORD *)(gfx + 0x154);
                if (dev2 && !IsBadReadPtr((void *)dev2, 8)) {
                    IceSetRS_t srs2 =
                        (IceSetRS_t)(*(DWORD *)(*(DWORD *)dev2 + 0xC8));
                    srs2((void *)dev2, 27, 0);
                    srs2((void *)dev2, 19, 2);
                    srs2((void *)dev2, 20, 1);
                    g_iceABE = 0;
                }
            }
        }
    }
}

static unsigned char *g_iceAMTramp = NULL;

__attribute__((naked)) static void Hook_ApplyMatProbe(void) {
    __asm__ __volatile__(
        "pushal\n\t"
        "pushl 36(%%esp)\n\t"      /* mat arg: [ESP0+4] -> [ESP+36] */
        "pushl %%ecx\n\t"          /* gfx (ApplyMat ECX) */
        "call  _ApplyMatProbe\n\t"
        "addl  $8, %%esp\n\t"
        "popal\n\t"
        "jmpl  *_g_iceAMTramp\n\t"
        ::: "memory"
    );
}

/* Must be non-static: called from lf_08 PatchThread. */
void InstallApplyMatProbe(void) {
    DWORD targetAddr = g_moduleBase + 0x00055110;
    unsigned char *orig = (unsigned char *)targetAddr;
    /* want5: PUSH EBX, PUSH ESI, MOV ESI,ECX, PUSH EDI */
    static const unsigned char want5[5] = { 0x53,0x56,0x8B,0xF1,0x57 };
    int i;
    DWORD oldProtect;
    if (g_iceAMTramp) return;
    for (i = 0; i < 5; i++) if (orig[i] != want5[i]) {
        DebugLog("ApplyMatProbe: prologue mismatch, skipping");
        return;
    }
    g_iceAMTramp = VirtualAlloc(NULL, 24,
                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_iceAMTramp) return;
    memcpy(g_iceAMTramp, orig, 5);
    g_iceAMTramp[5] = 0xE9;  /* JMP back to original+5 */
    *(DWORD *)(g_iceAMTramp + 6) =
        (targetAddr + 5) - ((DWORD)g_iceAMTramp + 10);
    if (!VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(g_iceAMTramp, 0, MEM_RELEASE);
        g_iceAMTramp = NULL;
        return;
    }
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)&Hook_ApplyMatProbe - (targetAddr + 5);
    VirtualProtect(orig, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 5);
    DebugLog("ApplyMatProbe: installed at ApplyMat");
}

/* Must be non-static: called from lf_08 RestoreAllHooks. */
void RestoreApplyMatProbe(void) {
    if (!g_moduleBase) goto amfree;
    {
        unsigned char *orig = (unsigned char *)(g_moduleBase + 0x00055110);
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            goto amfree;
        if (IsBadReadPtr(orig, 5)) goto amfree;
        if (orig[0] == 0xE9) {
            DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
            if (cur == (DWORD)&Hook_ApplyMatProbe) {
                static const unsigned char orig5[5] =
                    { 0x53,0x56,0x8B,0xF1,0x57 };
                DWORD oldProtect;
                if (VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    memcpy(orig, orig5, 5);
                    VirtualProtect(orig, 5, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), orig, 5);
                }
            }
        }
    }
amfree:
    if (g_iceAMTramp) {
        VirtualFree(g_iceAMTramp, 0, MEM_RELEASE);
        g_iceAMTramp = NULL;
    }
}

/* Quit-dialog entry: restore mats while the board is alive, then unlist
 * the ice object so teardown never sees it. */
void QuitIceEntry(void) {
    ImpDiag("ICE quit: quit hook entered");
    IceForceRestore();
    IceRestoreBlend();
}

/* Quit-to-menu path (0x444790): force-restore the ice redirect while the
 * race board is still alive, so level teardown never sees our texture
 * pointer inside a material. Same 14-byte SEH prologue shape as the
 * render hook target. */
static unsigned char *g_iceQuitTramp = NULL;

__attribute__((naked)) static void Hook_QuitIce(void) {
    __asm__ __volatile__(
        "pushal\n\t"
        "call  _QuitIceEntry\n\t"
        "popal\n\t"
        "jmpl  *_g_iceQuitTramp\n\t"
        ::: "memory"
    );
}

/* Must be non-static: called from lf_08 PatchThread. */
void InstallQuitIceHook(void) {
    DWORD targetAddr = g_moduleBase + 0x00044790;
    unsigned char *orig = (unsigned char *)targetAddr;
    static const unsigned char want14[14] =
        { 0x6A,0xFF, 0x68,0xB8,0xC0,0x4C,0x00, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x50 };
    int i;
    DWORD oldProtect;
    if (g_iceQuitTramp) return;
    for (i = 0; i < 14; i++) if (orig[i] != want14[i]) {
        DebugLog("QuitIceHook: prologue mismatch, skipping");
        return;
    }
    g_iceQuitTramp = VirtualAlloc(NULL, 24,
                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_iceQuitTramp) return;
    memcpy(g_iceQuitTramp, orig, 14);
    g_iceQuitTramp[14] = 0xE9;
    *(DWORD *)(g_iceQuitTramp + 15) =
        (targetAddr + 14) - ((DWORD)g_iceQuitTramp + 19);
    if (!VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(g_iceQuitTramp, 0, MEM_RELEASE);
        g_iceQuitTramp = NULL;
        return;
    }
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)&Hook_QuitIce - (targetAddr + 5);
    { int nz; for (nz = 5; nz < 14; nz++) orig[nz] = 0x90; }
    VirtualProtect(orig, 14, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 14);
    DebugLog("QuitIceHook: installed at quit-to-menu");
}

/* Must be non-static: called from lf_08 RestoreAllHooks. */
void RestoreQuitIceHook(void) {
    if (!g_moduleBase) goto qfreetrap;
    {
        unsigned char *orig = (unsigned char *)(g_moduleBase + 0x00044790);
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            goto qfreetrap;
        if (IsBadReadPtr(orig, 14)) goto qfreetrap;
        if (orig[0] == 0xE9) {
            DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
            if (cur == (DWORD)&Hook_QuitIce) {
                static const unsigned char orig14[14] =
                    { 0x6A,0xFF, 0x68,0xB8,0xC0,0x4C,0x00, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x50 };
                DWORD oldProtect;
                if (VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    memcpy(orig, orig14, 14);
                    VirtualProtect(orig, 14, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), orig, 14);
                }
            }
        }
    }
qfreetrap:
    if (g_iceQuitTramp) {
        VirtualFree(g_iceQuitTramp, 0, MEM_RELEASE);
        g_iceQuitTramp = NULL;
    }
}
