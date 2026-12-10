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
 * Trigger: S1 refs named ICEBALL (bare) + ICEBALL1..ICEBALL99 are SPAWN
 * POINTS: Feature_IceBalls spawns one native-AI badball at each ref XYZ
 * (ball-center, no offset) tagged icy at birth (+0x2CD bit 7; bits 0-2
 * belong to the lf_04 event edge flags, bit 7 is free and +0x2CD is
 * game-unused). Native BADBALL-spawned balls are never touched.
 */

#define ICE_APPEAR_TAG 0x80
#ifndef BADBALL_VTABLE
#define BADBALL_VTABLE 0x4CF3A0  /* BadBall vtable (slot 4 = chase AI) */
#endif
/* Icy = native 8-ball value (754=9) + tag bit. The slot-2 body path
 * (0x402DE0:63-70) draws App+0x268 for EVERY ball with no 754 read, so
 * Path A swaps the 8Ball mesh itself; the tag picks icy vs native.
 * (2026-12-10: the old 754=10 "borrow slot 0x278" idea was wrong —
 * 0x250[(int)ball+0x150] is the hamster-inside animation, not the body,
 * and 0x278 is past the shelf end. Path B retired.) */
#define BALLTYPE_ICE 9   /* native 8-ball value + tag (body always App+0x268) */
#define BALLTYPE_FIRE 11

/* Ice preset, IEEE 754 bits (memcpy, never int-cast):
 *   tint     (0.70, 0.85, 1.00) pale diffuse (FAULTS 2026-12-08 spec,
 *            matches coldball.cpp apply_ice)
 *   emission DISARMED 2026-12-09 bisect B: armed emission (+0xC80=1) runs
 *   the native Ball_Render emission path (SetViewportClip + PackColorRGB +
 *   gfx+0x7a8=0) on every on-screen ball draw, prime suspect for the
 *   level-lighting break. Tint + texture swap stay on. */
static void Ball_ApplyIceAppearance(DWORD bb) {
    float f;
    if (!bb || IsBadReadPtr((void *)bb, 0xD00)) return;
    if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) return;
    f = 0.70f; memcpy((void *)(bb + 0x2AC), &f, sizeof(float));
    f = 0.85f; memcpy((void *)(bb + 0x2B0), &f, sizeof(float));
    f = 1.00f; memcpy((void *)(bb + 0x2B4), &f, sizeof(float));
    f = 0.00f; memcpy((void *)(bb + 0xC88), &f, sizeof(float));
    f = 0.00f; memcpy((void *)(bb + 0xC8C), &f, sizeof(float));
    f = 0.00f; memcpy((void *)(bb + 0xC90), &f, sizeof(float));
    *(BYTE *)(bb + 0xC80) = 0;
    *(BYTE *)(bb + 0x2CD) |= (BYTE)ICE_APPEAR_TAG;
}

/* ---- Per-name icy badballs (coldball-style, 2026-12-09) ----
 * S1 refs named ICEBALL (bare) + ICEBALL1..ICEBALL99 are SPAWN POINTS:
 * each spawns one native-AI badball at the ref XYZ (ball-center, no offset)
 * tagged icy at birth. Native BADBALL-spawned balls are left alone.
 * Replaces the old bare-marker-styles-all behavior. */
#define ICEBALL_MAX 8
static DWORD g_iceBoard = 0;
static float g_icePos[ICEBALL_MAX][3];
static int g_iceN = 0;

/* Bare ICEBALL, or ICEBALL + all-digit suffix (case-insensitive). */
static int IceMatchName(const char *name) {
    int i = 0, j, nd;
    if (!name) return 0;
    while (i < 7) {
        char a = name[i];
        const char *want = "ICEBALL";
        if (a >= 'a' && a <= 'z') a -= ('a' - 'A');
        if (a != want[i]) return 0;
        i++;
    }
    if (name[7] == '\0') return 1;
    j = 7; nd = 0;
    while (name[j] >= '0' && name[j] <= '9') { j++; nd++; }
    if (nd > 0 && name[j] == '\0') return 1;
    return 0;
}

/* Single-pass S1 walk collecting all ICEBALL* positions.
 * Returns -1 when no AthenaList iterator is free (counter window after
 * big native S1 walks) — caller retries. Else the count (may be 0).
 * One GetIterator per call: never burns 100 iterator slots like a
 * per-name FindS1Position loop. */
static int IceCollectRaw(void *mw, float pos[][3], int max) {
    MEMORY_BASIC_INFORMATION mbi;
    DWORD objDb, *array, savedIter;
    int iter, count, idx, n = 0;
    if (!mw || !pos || max <= 0) return -1;
    if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return -1;
    if (!VirtualQuery(mw, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return -1;
    objDb = *(DWORD *)((char *)mw + 0x480);
    if (!objDb) return -1;
    if (!VirtualQuery((void *)objDb, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return -1;
    if (!VirtualQuery((void *)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return -1;
    iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    if (iter < 0 || iter > 16) return -1;
    if (!VirtualQuery((void *)(objDb + 0x89C + iter * 4), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return -1;
    savedIter = *(DWORD *)(objDb + 0x89C + iter * 4);
    *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
    if (!VirtualQuery((void *)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return -1;
    }
    count = *(int *)(objDb + 0x898);
    if (count <= 0 || count > 8192) {
        *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return -1;
    }
    if (!VirtualQuery((void *)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return -1;
    }
    array = *(DWORD **)(objDb + 0xCA0);
    if (!array || !VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) {
        *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return -1;
    }
    *(DWORD *)(objDb + 0x89C + iter * 4) = 1;
    for (idx = 0; idx < count; idx++) {
        DWORD *obj = (DWORD *)array[idx];
        char *name;
        if (!obj) continue;
        if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
        name = *(char **)obj;
        if (!name) continue;
        if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
        if (n < max && IceMatchName(name)) {
            if (!VirtualQuery((void *)((char *)obj + 0x04), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) break;
            pos[n][0] = *(float *)((char *)obj + 0x04);
            pos[n][1] = *(float *)((char *)obj + 0x08);
            pos[n][2] = *(float *)((char *)obj + 0x0C);
            n++;
        }
    }
    *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter;
    return n;
}

static int IceCollect(void *mw, float pos[][3], int max) {
    int t, r;
    /* Up to 256 attempts: the AthenaList iterator counter wraps 255->1,
     * so any starting window is guaranteed to reach a valid (<=16) slot.
     * Attempts are cheap (one GetIterator) until one succeeds. */
    for (t = 0; t < 256; t++) {
        r = IceCollectRaw(mw, pos, max);
        if (r >= 0) return r;
    }
    return 0;
}

/* Collect ICEBALL* spawn positions for this board (called on board change). */
static void IceRescan(void *board) {
    DWORD mw;
    g_iceN = 0;
    g_iceBoard = (DWORD)board;
    if (!board) return;
    mw = *(DWORD *)((char *)board + BOARD_MESHWORLD);
    if (!mw || IsBadReadPtr((void *)mw, 0x430)) return;
    g_iceN = IceCollect((void *)mw, g_icePos, ICEBALL_MAX);
    { char ibg[64]; wsprintfA(ibg, "ICE rescan: board=0x%08X n=%d",
        (DWORD)board, g_iceN); ImpDiag(ibg); }
}

/* Spawn one icy badball at (x,y,z). Mirrors native CreateBadBall 0x40BCA0
 * (objdump-verified): op_new(0xC98) + BadBall_ctor + v[1] init + pos/HOME
 * from raw S1 floats + Odd-proven field block + zero velocity default +
 * UNI_BALL_LIST append. 0xC98 is REQUIRED (not 0xC64): the ice tint writes
 * ball+0xC88..0xC90 (3208..3220), past the end of a 0xC64 (3172) block —
 * that overflow corrupted the heap and crashed minutes later. */
static void IceSpawnOne(void *board, float x, float y, float z) {
    void *mem;
    void *badball;
    int *bb;
    if (!g_operatorNew || !g_BadBallCtor) return;
    mem = g_operatorNew(0xC98);
    if (!mem) return;
    badball = g_BadBallCtor(mem, (int)board);
    if (!badball) return;
    ImpDiag("ICE spawn: ctor ok");
    { DWORD *bbv = *(DWORD **)badball;
      if (bbv && !IsBadReadPtr(bbv, 8)) {
          void (__thiscall *bbInit)(DWORD) = (void (__thiscall *)(DWORD))bbv[1];
          if (bbInit) bbInit((DWORD)badball);
      } }
    if (g_BallSetTrajectory)
        g_BallSetTrajectory(badball, 0x41EF8A, x, y, z, 0.0f);
    ImpDiag("ICE spawn: traj ok");
    bb = (int *)badball;
    memcpy(&bb[0x59], &x, sizeof(int));
    memcpy(&bb[0x5A], &y, sizeof(int));
    memcpy(&bb[0x5B], &z, sizeof(int));
    bb[0x9E] = 0x3F000000;  /* 0.5f */
    bb[0x9F] = 0x3DCCCCCD;  /* 0.1f */
    bb[0xA1] = 0x420C0000;  /* 35.0f native 8-ball radius (was 24.0) */
    bb[0x62] = 0x40A00000;  /* 5.0f */
    bb[6] = -1;
    /* HOME = raw spawn XYZ (native 0x40BCA0 copies S1+4..C to +0xC60..68).
     * No explicit velocity: native create leaves ctor defaults; the Odd
     * spawner's physObj block is dormant-unproven and stays out. */
    memcpy(&bb[0x318], &x, sizeof(int));  /* +0xC60 home x */
    memcpy(&bb[0x319], &y, sizeof(int));  /* +0xC64 home y */
    memcpy(&bb[0x31A], &z, sizeof(int));  /* +0xC68 home z */
    /* Icy = 754=9 (native 8-ball) + tag: body draws App+0x268 for every
     * ball, Path A swaps the 8Ball mesh per icy draw. Render-only. */
    bb[0x1D5] = BALLTYPE_ICE;            /* +0x754 = 9, tag carries the type */
    ImpDiag("ICE spawn: fields ok");
    Ball_ApplyIceAppearance((DWORD)badball);
    if (g_AthenaListAppend)
        g_AthenaListAppend((void *)((char *)board + UNI_BALL_LIST), (int)badball);
    ImpDiag("ICE spawn: appended");
    /* Birth census: vtable + radius + pos as raw int bits (decode offline).
     * Answers "broken at creation?" — garbage vt/radius here = stillborn. */
    { char tbg[128]; int txx = 0, tyy = 0, tzz = 0, trd = 0;
      memcpy(&txx, (char *)badball + 0x164, 4);
      memcpy(&tyy, (char *)badball + 0x168, 4);
      memcpy(&tzz, (char *)badball + 0x16C, 4);
      memcpy(&trd, (char *)badball + 0x284, 4);
      wsprintfA(tbg, "ICE birth: vt=0x%08X rad=%d x=%d y=%d z=%d",
          *(DWORD *)badball, trd, txx, tyy, tzz);
      ImpDiag(tbg);
    }
}

static void Feature_IceBalls(void *board, int level) {
    int n, i, tagged = 0;
    DWORD *items;
    (void)level;
    if (*(BYTE *)((char *)board + 0x874)) return;  /* pause gate */
    if (!g_AthenaListGetSize || !g_BadBallCtor || !g_operatorNew ||
        !g_BallSetTrajectory || !g_AthenaListAppend) return;
    if ((DWORD)board != g_iceBoard) IceRescan(board);
    if (g_iceN <= 0) return;
    { char ebg[64]; wsprintfA(ebg, "ICE update: board=0x%08X n=%d",
        (DWORD)board, g_iceN); ImpDiag(ebg); }
    n = g_AthenaListGetSize((void *)((char *)board + UNI_BALL_LIST));
    if (n < 0 || n > 64) return;
    if (n > 0) {
        items = *(DWORD **)((char *)board + UNI_BALL_LIST + 0x40C);
        if (!items || IsBadReadPtr(items, (DWORD)(n * 4))) return;
        for (i = 0; i < n; i++) {
            DWORD bb = items[i];
            if (!bb || IsBadReadPtr((void *)bb, 0xD00)) continue;
            if (*(DWORD *)bb != BADBALL_VTABLE) continue;
            if ((*(BYTE *)(bb + 0x2CD)) & ICE_APPEAR_TAG) tagged++;
        }
    }
    /* Throttled position trace (~1/20 updates): icy vs native, raw bits.
     * Falling = y-bits dropping between traces; roaming = x/z moving;
     * GONE = ball left the list (death/cleanup). */
    { static int iceTraceTick = 0;
      if ((++iceTraceTick % 20) == 0) {
        int i2, foundIcy = 0, foundNat = 0;
        for (i2 = 0; i2 < n; i2++) {
            DWORD b2 = items[i2];
            if (!b2 || IsBadReadPtr((void *)b2, 0xD00)) continue;
            if (*(DWORD *)b2 != BADBALL_VTABLE) continue;
            if ((*(BYTE *)(b2 + 0x2CD)) & ICE_APPEAR_TAG) {
                if (!foundIcy) { char gbg[96]; int gx = 0, gy = 0, gz = 0;
                    memcpy(&gx, (void *)(b2 + 0x164), 4);
                    memcpy(&gy, (void *)(b2 + 0x168), 4);
                    memcpy(&gz, (void *)(b2 + 0x16C), 4);
                    wsprintfA(gbg, "ICE trace: icy x=%d y=%d z=%d", gx, gy, gz);
                    ImpDiag(gbg); foundIcy = 1; }
            } else if (!foundNat) { char nbg[96]; int nx = 0, ny = 0, nz = 0;
                memcpy(&nx, (void *)(b2 + 0x164), 4);
                memcpy(&ny, (void *)(b2 + 0x168), 4);
                memcpy(&nz, (void *)(b2 + 0x16C), 4);
                wsprintfA(nbg, "ICE trace: nat x=%d y=%d z=%d", nx, ny, nz);
                ImpDiag(nbg); foundNat = 1; }
            if (foundIcy && foundNat) break;
        }
        if (!foundIcy) ImpDiag("ICE trace: icy GONE");
        if (!foundNat) ImpDiag("ICE trace: nat none");
      }
    }
    if (tagged >= g_iceN) return;   /* all named iceballs present */
    if (n >= 10) return;            /* Odd's ball-list cap */
    /* Spawn the first missing one (one per update, gentle like Odd). */
    { char sbg[80]; wsprintfA(sbg, "ICE spawn enter %d/%d",
        tagged + 1, g_iceN); ImpDiag(sbg); }
    IceSpawnOne(board, g_icePos[tagged][0], g_icePos[tagged][1],
                g_icePos[tagged][2]);
    { char ibg[80]; wsprintfA(ibg, "ICE spawned icy badball %d/%d",
        tagged + 1, g_iceN); ImpDiag(ibg); }
}

/* ---- Ice texture swap: per-draw mat redirect, coldballs only ----
 * Tint alone can't beat a near-black texture (tint multiplies it), so the
 * ice look swaps the TEXTURE: per Ball_Render draw of a tagged coldball,
 * mat[0x12] (texture object, +0x48) is redirected to a preloaded
 * Textures\iceball.png object (diffuse alpha forced to ICE_DIFFUSE_ALPHA,
 * currently 0.75 per user tuning);
 * the very next Ball_Render entry restores both before that ball draws.
 * Restore-first ordering means every ball always draws with the right
 * material — nothing shared is ever left dirty, no post-draw hook needed.
 * Blend/TSS are NOT touched by the mod: native ApplyMat derives them from
 * the material+texture flags through its gfx+0x700 cache, so the swapped
 * texture behaves exactly like a stock texture (2026-12-09: mod-side
 * SetRenderState calls fought the native cache and broke alphas+lighting).
 *
 * The ice object comes from the game's own texture manager: the manager ptr
 * is read live from the 8Ball texture object's +0xC (no globals needed) and
 * LoadTextureCached (0x455C50, __thiscall) builds/caches the iceball object
 * exactly like any stock texture. Missing Textures\iceball.png = tint-only
 * fallback, no dialog (the loader MessageBoxes on failure, so check first).
 */

#define ICEBALL_TEX_NAME "iceball.png"
#define ICE_DIFFUSE_ALPHA 0.75f   /* user-tuned 2026-12-09 (was 1.0 solid,
                                  * 0.55 before that) */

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
static int g_iceMeshSwapped = 0;       /* App+0x268 points at bell (restore pending) */
static DWORD g_iceSavedMesh = 0;       /* native App+0x268 object (8Ball) */
static DWORD g_iceMeshSlot = 0;        /* address of the App+0x268 slot */
static DWORD g_iceSavedRS[3] = { 0, 2, 1 }; /* ABE/SRC/DST before forcing */
static unsigned char *g_iceRenderTramp = NULL;

typedef DWORD (__thiscall *IceLoadTex_t)(void *mgr, const char *name, int useCache);
typedef DWORD (__stdcall *IceSetRS_t)(void *dev, DWORD state, DWORD val);
typedef DWORD (__stdcall *IceGetRS_t)(void *dev, DWORD state, DWORD *val);

static DWORD g_iceArmedTex = 0;  /* texObj currently in swapped slots */
static int g_icePathB = 0;       /* 1 while servicing the 0x403DB8 hook */

/* Restore armed swap if (and only if) our ice texture is still in the
 * slot. Safe to call any time the race board is alive; after level
 * teardown the slot check fails and nothing is written. */
void IceForceRestore(void) {
    if (g_iceSwapCount) {
        int k;
        for (k = 0; k < g_iceSwapCount && k < 8; k++) {
            DWORD m = g_iceSwapMats[k];
            if (m && !IsBadReadPtr((void *)m, 0x50)) {
                if (*(DWORD *)(m + 0x48) == g_iceArmedTex && g_iceArmedTex)
                    memcpy((void *)(m + 0x48), &g_iceSwapTex[k], 4);
                /* Alpha is written on every armed mat (even textureless
                 * bell submats), so it restores unconditionally. */
                memcpy((void *)(m + 0x10), &g_iceSwapAlpha[k], 4);
            }
        }
        g_iceSwapCount = 0;
    }
    if (g_iceMeshSwapped) {
        g_iceMeshSwapped = 0;
        if (g_iceMeshSlot && !IsBadReadPtr((void *)g_iceMeshSlot, 4) && g_iceSavedMesh)
            *(DWORD *)g_iceMeshSlot = g_iceSavedMesh;
        g_iceMeshSlot = 0;
        g_iceSavedMesh = 0;
    }
}

/* No mod-side device writes in the render path: native ApplyMat derives
 * blend/TSS from the material+texture flags through its gfx+0x700 cache,
 * so a swapped-in stock-loaded texture behaves like any stock texture. */

/* ---- Ball-type registry: new 754 values (2026-12-09) ----
 * ball+0x754 is render-only (all 5 exe readers draw; gameplay never reads
 * it), so new values are behavior-safe. Values >= 3 render App+0x250[754]
 * via v[0x1C]; the shadow pass reads App+0x244[754] (valid object required,
 * no null check at 0x4019E0). Native slots are all occupied (0x268=8Ball,
 * 0x26C=FunBall, 0x270=Bell, 0x274=Dizzy, 0x278=MouseTrap...), so each type
 * BORROWS its resolved slot: the gate swaps that slot's mats to the type
 * texture per draw, restore-first (same discipline as the ice swap).
 * The gate ALSO requires the tag bit: a native ball that ever carries the
 * same value renders native, never custom. */
static struct { int type; const char *texName; DWORD texObj; int listed; } g_typeRows[] = {
    { BALLTYPE_ICE, "iceball.png", 0, 0 },
    { BALLTYPE_FIRE, "fireball.png", 0, 0 },
};
static int BallTypeRow(int type) {
    int i;
    for (i = 0; i < 2; i++) if (g_typeRows[i].type == type) return i;
    return -1;
}
/* "Textures\<name>" without a backslash literal (patch-safe): 92 = '\'. */
static void BallTypeCheckPath(int row, char *out) {
    wsprintfA(out, "%s%c%s", "Textures", 92, g_typeRows[row].texName);
}

/* Must be non-static: referenced from naked asm below. */
static int g_iceProbe0 = 0;
void BallRenderIceLogic(DWORD ball) {
    if (!g_iceProbe0) { g_iceProbe0 = 1; ImpDiag("ICE probe0: render logic entered"); }
    /* 1. Restore any redirect armed by the previous draw, FIRST —
     * never leak the shared ball mesh into the next draw. */
    if (g_iceSwapCount || g_iceMeshSwapped) {
        IceForceRestore();
    }
    if (!ball || IsBadReadPtr((void *)ball, 0xD00)) return;
    if (*(DWORD *)ball != BADBALL_VTABLE) return;
    if (!(*(BYTE *)(ball + 0x2CD) & ICE_APPEAR_TAG)) return;
    if (!g_iceProbe1) { g_iceProbe1 = 1; ImpDiag("ICE probe1: tagged ball reaches render logic"); }
    {
        DWORD app, mesh, mw, matarr, items;
        int look, count, k, row;
        void *dev;
        float a;
        app = *(DWORD *)(ball + 0x10);
        if (!app || IsBadReadPtr((void *)app, 0x400)) return;
        look = *(int *)(ball + 0x754);
        if (g_icePathB) {
            return;  /* Path B retired 2026-12-10 (hamster-anim, not body). */
        } else {
            row = BallTypeRow(look);
            if (row < 0) {
                /* Legacy tagged balls still carry native 0..2 values. */
                if (look >= 0 && look <= 2) row = 0; else return;
            }
            /* The slot-2 render draws the App+0x268 mesh (NOT App+0x244[look],
             * which is the Ball_Render path). Icy draws borrow the BELL
             * shape (App+0x270): park it in 0x268 for this draw, ice its
             * mats below, restore-first on the next entry. Bell missing ->
             * plain 8-ball draw (no swap, graceful). Mgr + ice texture
             * come from the NATIVE 8Ball mats (always textured): bell
             * mats may be untextured and can't supply the manager. */
            mesh = *(DWORD *)(app + 0x268);
            if (!mesh || IsBadReadPtr((void *)mesh, 0x10)) return;
            {
                DWORD nmw, nitems, nmatarr, nmat, ntex0, nmgr, gfx, nit;
                int ncount;
                nmw = *(DWORD *)(mesh + 8);
                if (!nmw || IsBadReadPtr((void *)nmw, 0x460)) return;
                ncount = *(int *)(nmw + 0x30);
                if (ncount < 1 || ncount > 8) return;
                nitems = *(DWORD *)(nmw + 0x438);
                if (!nitems || IsBadReadPtr((void *)nitems, 4)) return;
                nmatarr = *(DWORD *)(nmw + 0x28);
                if (!nmatarr || IsBadReadPtr((void *)nmatarr, 0x50)) return;
                nit = *(DWORD *)nitems;
                if (!nit || IsBadReadPtr((void *)nit, 8)) return;
                nmat = *(DWORD *)(nit + 4) * 0x50 + nmatarr;
                if (IsBadReadPtr((void *)nmat, 0x50)) return;
                ntex0 = *(DWORD *)(nmat + 0x48);
                if (!ntex0 || IsBadReadPtr((void *)ntex0, 0x24)) return;
                nmgr = *(DWORD *)(ntex0 + 0xC);
                if (!nmgr || IsBadReadPtr((void *)nmgr, 0x800)) return;
                gfx = *(DWORD *)(app + 0x174);
                if (!gfx || IsBadReadPtr((void *)gfx, 0x800)) return;
                dev = *(void **)((char *)gfx + 0x154);
                if (!dev || IsBadReadPtr(dev, 8)) return;
                g_iceMyDev = (DWORD)dev;  /* ground-truth compare for probe */
                if (!g_iceProbe2) { g_iceProbe2 = 1; ImpDiag("ICE probe2: mgr/dev resolve ok"); }
                if (g_typeRows[row].texObj && IsBadReadPtr((void *)g_typeRows[row].texObj, 0x24))
                    g_typeRows[row].texObj = 0;  /* manager flushed it: reload */
                if (!g_typeRows[row].texObj) {
                    DWORD fa = GetFileAttributesA("Textures\\iceball.png");
                    IceLoadTex_t lt;
                    if (!g_iceProbe3) { g_iceProbe3 = 1; ImpDiag("ICE probe3: file check runs"); }
                    if (fa == 0xFFFFFFFFu || (fa & 0x10))
                        return;  /* absent: tint-only */
                    { char tpath[64]; BallTypeCheckPath(row, tpath);
                      if (GetFileAttributesA(tpath) == 0xFFFFFFFFu) return; }
                    lt = (IceLoadTex_t)(g_moduleBase + 0x00055C50);
                    g_typeRows[row].texObj = lt((void *)nmgr, g_typeRows[row].texName, 1);
                    { char txb[64]; wsprintfA(txb, "ICE probe3b: loader returned 0x%08X", g_typeRows[row].texObj); ImpDiag(txb); }
                    if (!g_typeRows[row].texObj || IsBadReadPtr((void *)g_typeRows[row].texObj, 0x24)) {
                        g_typeRows[row].texObj = 0;
                        return;
                    }
                    g_typeRows[row].listed = 1;
                    g_iceMgr = nmgr;
                    g_iceTexObj = g_typeRows[row].texObj;
                    g_iceArmedTex = g_iceTexObj;
                }
                g_iceTexObj = g_typeRows[row].texObj;
                g_iceArmedTex = g_iceTexObj;
                g_iceMgr = nmgr;
                /* Blend/TSS come from native ApplyMat: it derives them from
                 * (texture+0x1C | matAlphaHighByte) through its gfx+0x700
                 * cache, so the ice texture + alpha blend natively with
                 * no mod-side device writes. */
                if (!g_iceProbe4) { ImpDiag("ICE probe3c: ready, native derives blend"); }
            }
            {
                DWORD bell = *(DWORD *)(app + 0x270);
                DWORD bmw;
                if (!bell || IsBadReadPtr((void *)bell, 0x10)) return;
                bmw = *(DWORD *)(bell + 8);
                if (!bmw || IsBadReadPtr((void *)bmw, 0x460)) return;
                if (*(BYTE *)(bmw + 0x459) != 1) return;
                g_iceSavedMesh = mesh;
                g_iceMeshSlot = app + 0x268;
                *(DWORD *)(app + 0x268) = bell;
                g_iceMeshSwapped = 1;
                mesh = bell;
            }
        }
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
        /* Bell mats may be untextured (tex0 == 0): shape still swaps,
         * tex writes only where a texture slot exists. Alpha always. */
        { int j = 0;
        for (k = 0; k < count; k++) {
            DWORD it = *(DWORD *)(items + (DWORD)k * 4);
            DWORD mat, tex0;
            if (!it || IsBadReadPtr((void *)it, 8)) return;
            mat = *(DWORD *)(it + 4) * 0x50 + matarr;
            if (IsBadReadPtr((void *)mat, 0x50)) return;
            tex0 = *(DWORD *)(mat + 0x48);
            if (tex0 && IsBadReadPtr((void *)tex0, 0x24)) return;
            g_iceSwapMats[j] = mat;
            g_iceSwapTex[j] = tex0;
            memcpy(&g_iceSwapAlpha[j], (void *)(mat + 0x10), 4);
            if (tex0 && g_iceTexObj)
                memcpy((void *)(mat + 0x48), &g_iceTexObj, 4);
            a = ICE_DIFFUSE_ALPHA;
            memcpy((void *)(mat + 0x10), &a, 4);
            /* Publish incrementally: any later early-return inside this
             * loop leaves restorable state for the next entry's
             * restore-first instead of a stranded unrecorded swap. */
            j++;
            g_iceSwapCount = j;
        }
        }
        if (!g_iceProbe4) { g_iceProbe4 = 1; ImpDiag("ICE probe4: swap armed"); }
        /* Keep the object listed: teardown frees it through the native
         * manager path. Unlisting while armed left a dangling mat pointer
         * and menu-wide glitches (2026-12-09). */
    }
}

/* Path-B gate RETIRED 2026-12-10: Ball_Render's 0x40466A 0x250[(int)+0x150]
 * draw is the hamster-inside animation (+0x150 is a float phase timer),
 * not the body — 0x278 was past the shelf end and nothing reads it.
 * Kept for reference; InstallBallRenderHookB is a no-op and lf_08 no
 * longer calls it. Body swaps go through Path A (App+0x268) only. */
void BallRenderIceLogicB(DWORD ball) {
    g_icePathB = 1;
    BallRenderIceLogic(ball);
    g_icePathB = 0;
}

__attribute__((naked)) static void Hook_BallRenderB(void) {
    __asm__ __volatile__(
        "pushal\n\t"
        "pushl %%ecx\n\t"
        "call  _BallRenderIceLogicB\n\t"
        "addl  $4, %%esp\n\t"
        "popal\n\t"
        "jmpl  *_g_iceRenderTrampB\n\t"
        ::: "memory"
    );
}

static unsigned char *g_iceRenderTrampB = NULL;

/* Must be non-static: called from lf_08 PatchThread. */
void InstallBallRenderHookB(void) {
    return;  /* RETIRED 2026-12-10 (see Path-B note above). */
    DWORD targetAddr = g_moduleBase + 0x00003DC0;
    unsigned char *orig = (unsigned char *)targetAddr;
    static const unsigned char want14[14] =
        { 0x6A,0xFF, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x68,0xAA,0x93,0x4C,0x00, 0x50 };
    int i;
    DWORD oldProtect;
    if (g_iceRenderTrampB) return;
    for (i = 0; i < 14; i++) if (orig[i] != want14[i]) {
        DebugLog("BallRenderHookB: prologue mismatch, skipping");
        return;
    }
    g_iceRenderTrampB = VirtualAlloc(NULL, 24,
                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_iceRenderTrampB) return;
    memcpy(g_iceRenderTrampB, orig, 14);
    g_iceRenderTrampB[14] = 0xE9;  /* JMP back to original+14 */
    *(DWORD *)(g_iceRenderTrampB + 15) =
        (targetAddr + 14) - ((DWORD)g_iceRenderTrampB + 19);
    if (!VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(g_iceRenderTrampB, 0, MEM_RELEASE);
        g_iceRenderTrampB = NULL;
        return;
    }
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)&Hook_BallRenderB - (targetAddr + 5);
    { int nz; for (nz = 5; nz < 14; nz++) orig[nz] = 0x90; }
    VirtualProtect(orig, 14, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 14);
    DebugLog("BallRenderHookB: installed at renderB");
}

/* Must be non-static: called from lf_08 RestoreAllHooks. */
void RestoreBallRenderHookB(void) {
    if (!g_moduleBase) goto freetrapB;
    {
        unsigned char *orig = (unsigned char *)(g_moduleBase + 0x00003DC0);
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            goto freetrapB;
        if (IsBadReadPtr(orig, 14)) goto freetrapB;
        if (orig[0] == 0xE9) {
            DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
            if (cur == (DWORD)&Hook_BallRenderB) {
                static const unsigned char orig14[14] =
                    { 0x6A,0xFF, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x68,0xAA,0x93,0x4C,0x00, 0x50 };
                DWORD oldProtect;
                if (VirtualProtect(orig, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    memcpy(orig, orig14, 14);
                    VirtualProtect(orig, 14, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), orig, 14);
                }
            }
        }
    }
freetrapB:
    IceForceRestore();
    if (g_iceRenderTrampB) {
        VirtualFree(g_iceRenderTrampB, 0, MEM_RELEASE);
        g_iceRenderTrampB = NULL;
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
    int r;
    for (r = 0; r < 2; r++) {
        if (g_typeRows[r].texObj && g_typeRows[r].listed && g_iceMgr && !IsBadReadPtr((void *)g_iceMgr, 0x800)) {
            DWORD count, itemsPtr, i;
            if (IsBadReadPtr((void *)(g_iceMgr + 0x2e8), 4)) continue;
            count = *(DWORD *)(g_iceMgr + 0x2e8);
            if (count == 0 || count > 100000) continue;
            if (IsBadReadPtr((void *)(g_iceMgr + 0x6f0), 4)) continue;
            itemsPtr = *(DWORD *)(g_iceMgr + 0x6f0);
            if (!itemsPtr || IsBadReadPtr((void *)itemsPtr, 4)) continue;
            for (i = 0; i < count; i++) {
                DWORD slot = itemsPtr + i * 4;
                DWORD val;
                if (IsBadReadPtr((void *)slot, 4)) break;
                val = *(DWORD *)slot;
                if (val == g_typeRows[r].texObj) {
                    DWORD j;
                    for (j = i; j + 1 < count; j++) {
                        DWORD s2 = itemsPtr + (j + 1) * 4;
                        if (IsBadReadPtr((void *)s2, 4)) break;
                        *(DWORD *)(itemsPtr + j * 4) = *(DWORD *)s2;
                    }
                    *(DWORD *)(g_iceMgr + 0x2e8) = count - 1;
                    { char qbg[64]; wsprintfA(qbg, "ICE quit: unlisted type %d object", g_typeRows[r].type); ImpDiag(qbg); }
                    break;
                }
            }
        }
        g_typeRows[r].listed = 0;
    }
    g_iceListed = 0;
}

/* Render-path probe, READ-ONLY (2026-12-09): logs native dev identity once
 * plus whether our ice mat passes through. No device calls — native
 * ApplyMat derives blend/TSS from the material through its gfx+0x700 cache,
 * so mod-side SetRenderState calls only fight it (alpha + lighting breaks). */
static int g_iceAMProbe = 0;
/* g_iceABE removed 2026-12-09 (no mod-side blend writes anymore). */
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
        if (isIce && g_iceAMProbe == 1) {
            g_iceAMProbe = 2;
            ImpDiag("ICE applymat: ice mat passes through native ApplyMat");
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
