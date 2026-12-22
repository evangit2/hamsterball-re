/* Chapter 3 - InitBridge + Feature blocks (bridge/swirl/windmill/badball/bumper/neon/sky) (LevelFeatures.c lines 2009-2814) */
/* ═══════════════════════════════════════════════════════════════════════════
 * InitBridge — replicates LevelBoard_Intermediate_ctor bridge setup
 *
 * Steps (from Ghidra decompilation of 0x0041cb20):
 *   1. operator_new(0x10d0) → Level_MeshWorldCtor(mem, gfx, "Levels\\Level2-Bridge") → board+UNI_BONK_STORE
 *   2. operator_new(0x10d0) → Level_RenderCtor(mem, meshWorld) → board+UNI_SAW1_OBJ
 *   3. TipperVisual_Attach(renderObj, meshWorld)
 *   4. board+UNI_BRIDGE_ANGLE = 0x42340000 (float 45.0)
 *   5. board+UNI_BRIDGE_STATE = 0
 *   6. board+UNI_BRIDGE_COUNTER = 0x32 (50)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void InitBridge(void *board) {
    if (!g_operatorNew || !g_LevelMeshWorldCtor || !g_LevelRenderCtor ||
        !g_TipperVisualAttach) return;
    void *ext = EnsureBoardExt(board);
    if (!ext) return;

    /* Don't create a second bridge if one is already loaded. */
    if (*(void **)((char *)ext + UNI_BONK_STORE) != NULL) {
        DebugLog("InitBridge: bridge already exists, skipping");
        return;
    }

    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x200)) return;
    void *gfx = *(void **)((char *)app + 0x174);
    if (!gfx) return;

    /* Step 1: MeshWorld — store at ext+UNI_BONK_STORE */
    void *meshMem = g_operatorNew(0x10D0);
    if (!meshMem) return;
    void *meshWorld = g_LevelMeshWorldCtor(meshMem, gfx, "Levels\\Level2-Bridge");
    *(void **)((char *)ext + UNI_BONK_STORE) = meshWorld;

    /* Step 2: RenderObj — store at ext+UNI_SAW1_OBJ */
    void *renderMem = g_operatorNew(0x10D0);
    void *renderObj = NULL;
    if (renderMem) {
        renderObj = g_LevelRenderCtor(renderMem, meshWorld);
    }
    *(void **)((char *)ext + UNI_SAW1_OBJ) = renderObj;

    /* Step 3: TipperVisual_Attach */
    if (renderObj && meshWorld) {
        if (g_TipperVisualAttach) g_TipperVisualAttach(renderObj, meshWorld);
    }

    /* Steps 4-6: Bridge config values — unified in ext */
    *(DWORD *)((char *)ext + BRIDGE_PARAM1) = 0x42340000;  /* 45.0f */
    *(DWORD *)((char *)ext + BRIDGE_PARAM2) = 0;
    *(DWORD *)((char *)ext + BRIDGE_PARAM3) = 0x32;       /* 50 */
    // OFF_* mirrors removed: UNI_* at ext+0x8634/38/3C is canonical inside ext heap.
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Bridge Animation (Intermediate)
 * 4-state machine: wait → tilt down → wait → tilt back
 * Replicates FUN_0041CC90 (Intermediate Board_Update)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* v1.1.0 fwd (defined with the swirl helpers below): tilted hinge pose. */
static void RotAboutAxis(float v[3], const float ax[3], float deg);
static void AxisVecFromEulerDeg(float rx, float ry, float rz, float out[3]);
static int Gm_ComposeBaseMatrix(float *m16, float rx, float ry, float rz);

static void Feature_BridgeAnimation(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    if (!g_SceneUpdate) return;
    void* ext = GetBoardExt(board);
    int ballCount = g_AthenaListGetSize((void *)((char *)board + UNI_RACE_BALL_LIST));
    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (ballCount == 1 && app && !IsBadReadPtr((void *)app, 0x600)) {
        DWORD ball = *(DWORD *)(app + APP_BALL_PTR);
        if (ball && !IsBadReadPtr((void *)ball, 0x200) && *(char *)(ball + 0x14C))
            return;
    }
    DWORD renderObj;
    float *anglePtr; int *statePtr; int *counterPtr; float *pivotX; float *pivotY; float *pivotZ;
    if (!ext) return;
    // UNI_* is canonical — writers (InitBridge, LoadExtraMeshes) store at ext+UNI_*.
    renderObj = *(DWORD *)((char *)ext + UNI_SAW1_OBJ);
    anglePtr = (float*)((char*)ext + UNI_BRIDGE_ANGLE);
    statePtr = (int*)((char*)ext + UNI_BRIDGE_STATE);
    counterPtr = (int*)((char*)ext + UNI_BRIDGE_COUNTER);
    pivotX = (float*)((char*)ext + UNI_BRIDGE_PIVOT_X);
    pivotY = (float*)((char*)ext + UNI_BRIDGE_PIVOT_Y);
    pivotZ = (float*)((char*)ext + UNI_BRIDGE_PIVOT_Z);
    if (!renderObj) return;
    int state = *statePtr;
    switch (state) {
    case 0: { int c = *counterPtr - 1; *counterPtr = c; if (c < 1) { *statePtr = 1; } } break;
    case 1: {
            float angle = *anglePtr - 3.0f;
            *anglePtr = angle;
            if (angle < 0.0f) {
                *anglePtr = 0.0f; *counterPtr = 0x7D; *statePtr = 2;
                if (app && !IsBadReadPtr((void *)app, 0x800) && g_SoundPlay3D) {
                    DWORD snd = *(DWORD *)(app + APP_SOUNDFX_47C);
                    if (snd) g_SoundPlay3D((void *)snd, *pivotX, *pivotY, *pivotZ, 1.0f);
                }
                if (g_SceneForEachBallSetVelocity && g_Vec3CopyUpd) {
                    /* Native (0x41CDAE-0x41CDBF): Vec3_Copy(stackvec, &pivot)
                     * then call with (x, y, z) at stack top — full pivot, no
                     * radius. Passing (y, z, 0.5) marked the wrong balls. */
                    float pivot[3]; g_Vec3CopyUpd(pivot, pivotX);
                    if (g_SceneForEachBallSetVelocity) g_SceneForEachBallSetVelocity(board, pivot[0], pivot[1], pivot[2]);
                }
            }
        } break;
    case 2: { int c = *counterPtr - 1; *counterPtr = c; if (c < 1) { *statePtr = 3; } } break;
    case 3: {
            float angle = *anglePtr + 0.5f;
            *anglePtr = angle;
            /* Rise creak-tick — native Intermediate Board_Update state 3
             * (0x41CDEF, disasm-verified 2026-09-11): Y=(angle)/7, q=(int)Y;
             * Play3D (App+0x478 sound at pivot, scale 0.5) iff Y==(float)q,
             * i.e. each time the rising angle hits a multiple of 7. */
            {
                float creakY = angle / 7.0f;
                int creakQ = (int)creakY;
                if (creakY == (float)creakQ && app && !IsBadReadPtr((void *)app, 0x800) && g_SoundPlay3D) {
                    DWORD snd = *(DWORD *)(app + 0x478);
                    if (snd) g_SoundPlay3D((void *)snd, *pivotX, *pivotY, *pivotZ, 1.0f);
                }
            }
            if (angle >= 45.0f) { *anglePtr = 45.0f; *counterPtr = 0x4B; *statePtr = 0; }
            /* Rider carry — native Intermediate Board_Update state 3
             * (0x41CE9D, Ghidra-verified 2026-09-11: 0x402BF0=Vec3_Copy,
             * 0x40A0B0=(mat,vec-inplace) stdcall, ECX officially scratch):
             * per ball with +0x778 set, rotate (pos-pivot) by -0.5 about Z
             * (matches the +0.5/frame rise rate), add pivot back. Runs only
             * while rising (states 0-2 jmp straight to end). Kinematic
             * carry — native pos-writes here; forces cannot do rigid carry,
             * so the native write is mirrored exactly (not accumulators). */
            if (g_TimerInit && g_TimerCleanup && g_GfxScaleZ && g_MatrixTransformVec3) {
                int bn = *(int *)((char *)board + UNI_BALL_COUNT);
                DWORD barr = *(DWORD *)((char *)board + UNI_BALL_ARRAY);
                if (bn > 0 && bn < 64 && barr && !IsBadReadPtr((void *)barr, bn * 4)) {
                    int bi;
                    for (bi = 0; bi < bn; bi++) {
                        DWORD cb = ((DWORD *)barr)[bi];
                        float cd[3]; char ctimer[256];
                        if (!cb || IsBadReadPtr((void *)cb, 0x800)) continue;
                        if (!*(BYTE *)((char *)cb + 0x778)) continue;
                        cd[0] = *(float *)((char *)cb + 0x164) - *pivotX;
                        cd[1] = *(float *)((char *)cb + 0x168) - *pivotY;
                        cd[2] = *(float *)((char *)cb + 0x16C) - *pivotZ;
                        /* FIX v13.8: the native clear (Ball_Update 0x4061B5)
                         * runs inside the ball's own update; a mark can
                         * outlive its touch whenever that update is skipped
                         * (our rise runs as a feature, not inside the ball
                         * update) — a stale-marked ball 200+ units away gets
                         * swung in a huge arc (fling/teleport, then killplane
                         * respawn). Gate on the ForEachBall radius (500,
                         * 0x4CF3D8): too far to be on the deck means don't
                         * carry, and clear the stale mark so one touch
                         * doesn't doom every future rise. */
                        { float d2 = cd[0]*cd[0] + cd[1]*cd[1] + cd[2]*cd[2];
                          if (d2 > 250000.0f) {
                            *(BYTE *)((char *)cb + 0x778) = 0;
                            continue;
                          } }
                        /* (BRIDGECARRY per-frame log removed v13.13: file I/O on the
                         * game thread lagged the ride; carry verified working.) */
                        /* v13.9 MANUAL carry (pure C, exact): native ScaleZ output
                         * depends on its exact caller stack frame (uninitialized
                         * reads) and scrambles from our call site (SCALETEST).
                         * The deck pitches about X: x unchanged, YZ rotated by
                         * -0.5 deg/frame (ride log: rel rotates ~-38 deg in YZ
                         * over the 45 deg rise). */
                        /* v1.1.0: tilted hinge carries about Rbase*localX
                         * by -0.5deg (matches the +0.5 rise); identity
                         * keeps the exact v13.9 YZ constants. */
                        { float brx3 = *(float *)((char *)ext + UNI_BRIDGE_ROT_X);
                          float bry3 = *(float *)((char *)ext + UNI_BRIDGE_ROT_Y);
                          float brz3 = *(float *)((char *)ext + UNI_BRIDGE_ROT_Z);
                          if (brx3!=0.0f || bry3!=0.0f || brz3!=0.0f) {
                              float axB3[3] = {1,0,0};
                              static const float AXb3[3] = {1,0,0};
                              static const float AYb3[3] = {0,1,0};
                              static const float AZb3[3] = {0,0,1};
                              if (brx3!=0.0f) RotAboutAxis(axB3, AXb3, brx3);
                              if (bry3!=0.0f) RotAboutAxis(axB3, AYb3, bry3);
                              if (brz3!=0.0f) RotAboutAxis(axB3, AZb3, brz3);
                              RotAboutAxis(cd, axB3, -0.5f);
                          } else {
                              float mc = 0.9999619f, ms = -0.0087265f;
                              float oy = cd[1], oz = cd[2];
                              cd[1] = mc*oy - ms*oz; cd[2] = ms*oy + mc*oz;
                          } }
                        *(float *)((char *)cb + 0x164) = cd[0] + *pivotX;
                        *(float *)((char *)cb + 0x168) = cd[1] + *pivotY;
                        *(float *)((char *)cb + 0x16C) = cd[2] + *pivotZ;
                    }
                }
            }
        } break;
    }
    /* Pose EVERY frame (all states). Binary-verified against the last
     * working build (lfl_diag): DIRECT Scale call (compiler frame — the
     * hand-rolled wrapper frame crashed the render), EDX=vtable on the
     * first draw call. Deterministic seed (zero + TimerInit) so the Scale
     * output can't depend on our stack garbage (raw-stack seed rendered
     * the deck level-sized). */
    if (g_TimerInit && g_TimerCleanup && g_GfxScaleZ && g_GfxSetPosition && g_MatrixTransformVec3 && app) {
        void *gfx = *(void **)(app + 0x174);
        if (gfx) {
        char timerBuf[256];
        { int zi; for (zi = 0; zi < 256; zi++) timerBuf[zi] = 0; }
                if (g_TimerInit) g_TimerInit(timerBuf);
                /* Axis flag (binary-verified, Intermediate deck update): the dword
         * at timer+0xC0 selects the rotation axis for 0x457CC0. Native sets
         * 0 for the rider-carry call (0x41CF20, -0.5 deg) and 1 for the deck
         * pose (0x41CFCA, -angle). TimerInit zeroes it, so without this the
         * deck posed with the carry axis — spinning like a windmill
         * instead of pitching on its hinge. */
        *(int *)(timerBuf + 0xC0) = 1;
        /* v1.1.0: tilted hinge composes Rbase * Rswing (swing about
         * Rbase*localX, sign matches native ScaleZ(-angle) pose).
         * Identity hinge keeps the exact native ScaleZ path. */
        { float brx2 = *(float *)((char *)ext + UNI_BRIDGE_ROT_X);
          float bry2 = *(float *)((char *)ext + UNI_BRIDGE_ROT_Y);
          float brz2 = *(float *)((char *)ext + UNI_BRIDGE_ROT_Z);
          float *tmB = (float *)(timerBuf + 4);
          int tiltedB = (brx2!=0.0f || bry2!=0.0f || brz2!=0.0f);
          /* NOTE: Gm_ComposeBaseMatrix/RotAboutAxis are defined below
           * (swirl helpers); fwd decls at Feature_TipperVisual cover
           * this TU — see top-of-bridge fwd block. */
          if (tiltedB && Gm_ComposeBaseMatrix(tmB, brx2, bry2, brz2)) {
              float axB[3] = {1,0,0};
              static const float AXb2[3] = {1,0,0};
              static const float AYb2[3] = {0,1,0};
              static const float AZb2[3] = {0,0,1};
              float bc0[3] = { tmB[0], tmB[4], tmB[8] };
              float bc1[3] = { tmB[1], tmB[5], tmB[9] };
              float bc2[3] = { tmB[2], tmB[6], tmB[10] };
              if (brx2!=0.0f) RotAboutAxis(axB, AXb2, brx2);
              if (bry2!=0.0f) RotAboutAxis(axB, AYb2, bry2);
              if (brz2!=0.0f) RotAboutAxis(axB, AZb2, brz2);
              RotAboutAxis(bc0, axB, -*anglePtr);
              RotAboutAxis(bc1, axB, -*anglePtr);
              RotAboutAxis(bc2, axB, -*anglePtr);
              tmB[0]=bc0[0]; tmB[1]=bc1[0]; tmB[2]=bc2[0];
              tmB[4]=bc0[1]; tmB[5]=bc1[1]; tmB[6]=bc2[1];
              tmB[8]=bc0[2]; tmB[9]=bc1[2]; tmB[10]=bc2[2];
          } else if (g_GfxScaleZ) ScaleZ_Native(timerBuf, -*anglePtr, 0);
        }
        if (g_GfxSetPosition) SetPos_Native(timerBuf, *pivotX, *pivotY, *pivotZ);
        DWORD *renderVtbl = *(DWORD **)renderObj;
        if (renderVtbl) {
            void (__fastcall *fn58)(DWORD, DWORD) = (void (__fastcall *)(DWORD, DWORD))renderVtbl[0x16];
            void (__thiscall *fn54)(DWORD, void *) = (void (__thiscall *)(DWORD, void *))renderVtbl[0x15]; /* native: ECX=obj + push timer, ret $0x4 */
            if (fn58) fn58((DWORD)renderObj, (DWORD)renderVtbl);
            if (fn54) fn54((DWORD)renderObj, timerBuf);
        }
        if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
    }
    /* Board mirror: native keeps angle/state/counter at board+0x4380/84/88
     * (the TipperVisual + game lists read BOARD fields). Mirror every frame
     * so the posed mesh never reads stale values — except where native
     * objects own those fields (Master: never clobber live slots). */
    if (BoardHasOffset(board, 0x4380, 12) && !NativeOwnsBoardFields(board) && !(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
        *(float *)((char *)board + 0x4380) = *anglePtr;
        *(int *)((char *)board + 0x4384) = *statePtr;
        *(int *)((char *)board + 0x4388) = *counterPtr;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Tipper Visuals (Dizzy + any universal board with tippers)
 * Native render never draws OUR 0x2578 objects (same gap as the bridge
 * before its manual pose), so tipper planks are solid but invisible.
 * Draw each tipper's visual (obj+0x10D4) with its static yaw every frame:
 * TimerInit + ScaleY(yaw) + SetPosition(x,y,z) + obj v[0x54] + Cleanup —
 * the gluebie-tail draw pattern. Tip deflection animation later.
 * Skipped on native-ctor boards (native render draws those itself).
 * ═══════════════════════════════════════════════════════════════════════════ */
static void *Gm_DynSlotPtr(void *ext, int type, int idx);
static int Gm_DrawerCount(void *ext, int type);
void Gm_LogSkip(const char *line);
static int *Gm_DynCounts(void *ext);
/* TIPPER VISUALS (Ghidra-verified): native render never draws OUR 0x2578
 * objects, so tipper planks are solid but invisible. The tipper visual
 * (obj+0x10D4) carries cloned spatial trees (Stands_ctor/TipperVisual_ctor);
 * the shared update tail positions them via obj v[0x58]() (no args) then
 * obj v[0x54](obj, posed timer) -- trampolines through obj+0x434 (Stands
 * node, always valid). No render lists (board+0x8B0 is unbuilt garbage on
 * every board -- appending crashed/hung twice), no object walks (poses
 * stored at create). Per tipper: TimerInit + ScaleY(yaw) + SetPosition +
 * v[0x58] + v[0x54] + Cleanup. Static yaw for now; deflection later. */
/* v13.28: does the racestate that WILL run for this board already walk
 * board+0x2578 calling v[11] (native 0x41B130 shape: lea 0x2578 + call
 * *0x2c)? If yes, every 0x2578 member (tippers, bonk, pops, halves) is
 * natively driven and our pump must STAND DOWN (it double-drives: Master
 * slot tippers ran 2x). If no (Intermediate custom 0x41CC90 has no walk),
 * the pump is the sole driver. Mirrors UniversalRaceState's dispatch
 * exactly (same level/content chain) so the scanned fn is the one that
 * runs — behavior-gated, never slot-gated. Result cached per board. */
static int NativeWalkPresent(void *board) {
    void *ext = GetBoardExt(board);
    int *cache;
    void *fn = NULL;
    unsigned char *p;
    int i;
    if (!ext) return 0;
    cache = (int *)((char *)ext + UNI_PUMP_SKIP);
    if (*cache == 1) return 1;
    if (*cache == 2) return 0;
    /* Universal racestate (2026-11-25): every board runs base. The scan
     * below verifies base's shape (0x2578 walk present?) — no table. */
    fn = (void *)g_BoardUpdateRaceState;
    if (fn && !IsBadReadPtr((void *)fn, 0x1000)) {
        p = (unsigned char *)fn;
        for (i = 0; i < 0x1000 - 6; i++) {
            /* lea 0x2578(%reg): 8D /r 78 25 00 00 — direct walk */
            if (p[i] == 0x8D && p[i+2] == 0x78 && p[i+3] == 0x25 &&
                p[i+4] == 0x00 && p[i+5] == 0x00) {
                *cache = 1;
                return 1;
            }
            /* v13.29: call 0x41B130 (shared base): customs (Up 0x420660
             * etc.) walk via the base — same drive, must also stand down.
             * E8 rel32 at i targets fn+i+5+disp. */
            if (p[i] == 0xE8) {
                int disp;
                memcpy(&disp, p + i + 1, 4);
                if ((void *)(p + i + 5 + disp) == (void *)0x41B130) {
                    *cache = 1;
                    return 1;
                }
            }
        }
    }
    *cache = 2;
    return 0;
}

/* v1.1.0 fwd (defined with the swirl helpers below): tilted-door pose. */
static void RotAboutAxis(float v[3], const float ax[3], float deg);
static void AxisVecFromEulerDeg(float rx, float ry, float rz, float out[3]);
static int Gm_ComposeBaseMatrix(float *m16, float rx, float ry, float rz);

static void Feature_TipperVisual(void *board, int level) {
    /* v13.28: STAND DOWN when the native racestate already walks 0x2578
     * (base 0x41B130 shape). Native drives every member 1x/frame; our pump
     * on top made Master-slot tippers run 2x. No-walk slots (Intermediate
     * custom) still need the pump as sole driver. Behavior-gated, cached. */
    if (NativeWalkPresent(board)) return;
    /* Plan A (2026-11-03): drive native slot-11 update 0x437A40 per tipper.
     * Native owns the 0-3 fire/hold/blink machine, the Append/Remove of vis
     * on board+0x8B0+0x18, the Play3D fire sound, and the pose tail. Same
     * gates as bridge (pause + board+0x3A44 live flag + native-ctor skip).
     * If this crashes/misbehaves, Plan B = replicate the machine in C
     * (old manual static-yaw draw kept below under #if 0). */
    if (*(BYTE*)((char*)board+0x874)) return;
    if (!g_TipperUpdate) return;
    /* v13.27: the old board+0x3A44 live-flag gate is removed — Setup zeroes
     * 0x3A44 and nothing ever sets it, so the gate fired on every universal
     * board and the whole driver (tippers + native pump) never ran. Pause
     * byte above is the real liveness gate. */
    void* ext = GetBoardExt(board);
    if (!ext) return;
    /* Retired: native-handlers early-out (no native-built boards exist). */
    if (!g_AthenaListGetSize) return;
    int ni = g_AthenaListGetSize((void *)((char *)board + UNI_OBJ_LIST));
    if (ni <= 0) return;
    DWORD *items = *(DWORD **)((char *)board + UNI_OBJ_LIST + 0x40C);
    if (!items || IsBadReadPtr((void *)items, ni * 4)) return;
    int i;
    /* v13.27: same scan also pumps native slot-11 updates for our other
     * dynamics (bonk bob 0x43F930, pop reposition 0x43DED0, halves fall).
     * Native calls these every frame; on universal boards nothing does, so
     * they freeze. vtbl read live per object (no hardcoded update addrs);
     * all slot-11s are __thiscall ECX-only by native convention. Halves are
     * static until BreakBridge sets +0x10FC (their update no-ops before). */
    DWORD halfVtbl = 0;
    {
        void *h1 = *(void **)((char *)ext + UNI_BBRIDGE1_OBJ);
        if (h1 && !IsBadReadPtr((void *)h1, 0x10FC) && *(DWORD *)h1 && !IsBadReadPtr(*(void **)h1, 0x30))
            halfVtbl = *(DWORD *)h1;
    }
    for (i = 0; i < ni; i++) {
        DWORD obj = items[i];
        DWORD vt;
        void (__thiscall *upd)(void *);
        if (!obj || IsBadReadPtr((void *)obj, 0x1104)) continue;
        vt = *(DWORD *)obj;
        if (vt == 0x4D4ED8) {
            /* v1.1.0: tilted tippers (S1 euler in o[0x439..B] at create;
             * slot11 0x437A40 machine poses yaw-only). Tilted planks are
             * reposed manually (Rbase * native yaw from +0x10E8); the
             * fire/hold/blink machine still runs natively first so the
             * live yaw (+0x10E8 backing) tracks. Identity = untouched. */
            float tp0 = *(float *)((char *)obj + 0x10E4);
            float tp1 = *(float *)((char *)obj + 0x10E8);
            float tp2 = *(float *)((char *)obj + 0x10EC);
            /* NOTE: o[0x439]=x2 @+0x10E4, o[0x43A]=y2 @+0x10E8,
             * o[0x43B]=z2 @+0x10EC — but slot11 ALSO uses +0x10E8 as
             * last-drawn angle copy. Tilted check therefore uses the
             * drawer/ext mirrors (authoritative S1 euler), not obj. */
            {
                float er0 = 0.0f, er1 = 0.0f, er2 = 0.0f;
                int tei;
                for (tei = 1; tei < Gm_DrawerCount(ext, 0); tei++) {
                    void *tsl = Gm_DynSlotPtr(ext, 0, tei);
                    if (tsl && ((int *)tsl)[2] == (int)obj) {
                        float *tw = (float *)tsl;
                        er0 = tw[6]; er1 = tw[7]; er2 = tw[8];
                        break;
                    }
                }
                if (er0==0.0f && er1==0.0f && er2==0.0f) {
                    /* singleton: ext mirror */
                    if (*(DWORD *)((char *)ext + UNI_GLUEBIE_OBJ) != obj) {
                        /* gluebie obj slot shares 0xBBAC region differently;
                         * tipper singleton has no ext obj mirror — use
                         * drawer-0 table pos match against UNI_TIPPER_ROT. */
                        er0 = *(float *)((char *)ext + UNI_TIPPER_ROT_X);
                        er1 = *(float *)((char *)ext + UNI_TIPPER_ROT_Y);
                        er2 = *(float *)((char *)ext + UNI_TIPPER_ROT_Z);
                        (void)tp0; (void)tp1; (void)tp2;
                        if (er0==0.0f && er1==0.0f && er2==0.0f) { g_TipperUpdate((void *)obj); continue; }
                    } else {
                        g_TipperUpdate((void *)obj); continue;
                    }
                }
                g_TipperUpdate((void *)obj);
                {
                    char tbufT[256]; int tziT;
                    float tmxT, tmyT, tmzT;
                    float tyaw = *(float *)((char *)obj + 0x10E8);
                    for (tziT = 0; tziT < 256; tziT++) tbufT[tziT] = 0;
                    if (g_TimerInit) g_TimerInit(tbufT);
                    { float *tmT = (float *)(tbufT + 4);
                      if (Gm_ComposeBaseMatrix(tmT, er0, er1, er2)) {
                          float taxT[3] = {0,1,0};
                          static const float AXt[3] = {1,0,0};
                          static const float AYt[3] = {0,1,0};
                          static const float AZt[3] = {0,0,1};
                          float tc0[3] = { tmT[0], tmT[4], tmT[8] };
                          float tc1[3] = { tmT[1], tmT[5], tmT[9] };
                          float tc2[3] = { tmT[2], tmT[6], tmT[10] };
                          if (er0!=0.0f) RotAboutAxis(taxT, AXt, er0);
                          if (er1!=0.0f) RotAboutAxis(taxT, AYt, er1);
                          if (er2!=0.0f) RotAboutAxis(taxT, AZt, er2);
                          RotAboutAxis(tc0, taxT, tyaw);
                          RotAboutAxis(tc1, taxT, tyaw);
                          RotAboutAxis(tc2, taxT, tyaw);
                          tmT[0]=tc0[0]; tmT[1]=tc1[0]; tmT[2]=tc2[0];
                          tmT[4]=tc0[1]; tmT[5]=tc1[1]; tmT[6]=tc2[1];
                          tmT[8]=tc0[2]; tmT[9]=tc1[2]; tmT[10]=tc2[2];
                      } }
                    tmxT = *(float *)((char *)obj + 0x10D8);
                    tmyT = *(float *)((char *)obj + 0x10DC);
                    tmzT = *(float *)((char *)obj + 0x10E0);
                    if (g_GfxSetPosition) SetPos_Native(tbufT, tmxT, tmyT, tmzT);
                    { DWORD *tvtT = *(DWORD **)obj;
                      if (tvtT && !IsBadReadPtr(tvtT, 0x60)) {
                          void (__thiscall *t16t2)(DWORD) = (void (__thiscall*)(DWORD))tvtT[0x16];
                          void (__thiscall *t15t2)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtT[0x15];
                          if (t16t2) t16t2((DWORD)obj);
                          if (t15t2) t15t2((DWORD)obj, tbufT);
                      } }
                    if (g_TimerCleanup) g_TimerCleanup(tbufT);
                }
                continue;
            }
        }
        /* v1.1.0: tilted trapdoors/drawbridges (shared Glass class
         * 0x4D5060) are posed by the manual draw below (native slot11
         * 0x43F080/0x43F3C0 is world-Z beam geometry); identity keeps the
         * native pump. TRAPDOOR euler lives in o[0x43B..D] (create);
         * DRAWBRIDGE euler x at obj +0x10F8, y/z in drawer [7]/[8]. */
        if (vt == 0x4D5060) {
            float tr0 = *(float *)((char *)obj + 0x10EC);
            float tr1 = *(float *)((char *)obj + 0x10F0);
            float tr2 = *(float *)((char *)obj + 0x10F4);
            if (tr0==0.0f && tr1==0.0f && tr2==0.0f) {
                float bx2 = *(float *)((char *)obj + 0x10F8);
                int dbi2;
                for (dbi2 = 1; dbi2 < Gm_DrawerCount(ext, 6); dbi2++) {
                    void *dsl = Gm_DynSlotPtr(ext, 6, dbi2);
                    if (dsl && ((int *)dsl)[2] == (int)obj) {
                        float *dw = (float *)dsl;
                        if (bx2!=0.0f || dw[7]!=0.0f || dw[8]!=0.0f) { tr0 = bx2; tr1 = dw[7]; tr2 = dw[8]; }
                        break;
                    }
                }
            }
            if (tr0!=0.0f || tr1!=0.0f || tr2!=0.0f) {
                char tbuf[256]; int tzi;
                float tang = *(float *)((char *)obj + 0x10E4);
                float tmx, tmy, tmz;
                for (tzi = 0; tzi < 256; tzi++) tbuf[tzi] = 0;
                if (g_TimerInit) g_TimerInit(tbuf);
                { float *tm = (float *)(tbuf + 4);
                  if (Gm_ComposeBaseMatrix(tm, tr0, tr1, tr2)) {
                      float tax[3];
                      AxisVecFromEulerDeg(tr0, tr1, tr2, tax);
                      { float tc0[3] = { tm[0], tm[4], tm[8] };
                        float tc1[3] = { tm[1], tm[5], tm[9] };
                        float tc2[3] = { tm[2], tm[6], tm[10] };
                        RotAboutAxis(tc0, tax, tang); RotAboutAxis(tc1, tax, tang); RotAboutAxis(tc2, tax, tang);
                        tm[0]=tc0[0]; tm[1]=tc1[0]; tm[2]=tc2[0];
                        tm[4]=tc0[1]; tm[5]=tc1[1]; tm[6]=tc2[1];
                        tm[8]=tc0[2]; tm[9]=tc1[2]; tm[10]=tc2[2]; }
                  } }
                tmx = *(float *)((char *)obj + 0x10D8);
                tmy = *(float *)((char *)obj + 0x10DC);
                tmz = *(float *)((char *)obj + 0x10E0);
                if (g_GfxSetPosition) SetPos_Native(tbuf, tmx, tmy, tmz);
                { DWORD *tvt = *(DWORD **)obj;
                  if (tvt && !IsBadReadPtr(tvt, 0x60)) {
                      void (__thiscall *t16)(DWORD) = (void (__thiscall*)(DWORD))tvt[0x16];
                      void (__thiscall *t15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt[0x15];
                      if (t16) t16((DWORD)obj);
                      if (t15) t15((DWORD)obj, tbuf);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf);
                continue;
            }
        }
        /* v1.1.0: tilted catapults (S1 euler in obj tail +0x1108/C/10,
         * ctor-free) are posed manually below; identity keeps native
         * slot11 (its +0x10EC angle machine + 0x438179 fling are native). */
        if (vt == 0x4D4F98) {
            float cr0 = 0.0f, cr1 = 0.0f, cr2 = 0.0f;
            int cdi2;
            for (cdi2 = 1; cdi2 < Gm_DrawerCount(ext, 4); cdi2++) {
                void *csl = Gm_DynSlotPtr(ext, 4, cdi2);
                if (csl && ((int *)csl)[2] == (int)obj) {
                    float *cw = (float *)csl;
                    cr0 = cw[6]; cr1 = cw[7]; cr2 = cw[8];
                    break;
                }
            }
            if (cr0!=0.0f || cr1!=0.0f || cr2!=0.0f) {
                char tbuf2[256]; int tzi2;
                float tang2 = *(float *)((char *)obj + 0x10EC);
                float tmx2, tmy2, tmz2;
                for (tzi2 = 0; tzi2 < 256; tzi2++) tbuf2[tzi2] = 0;
                if (g_TimerInit) g_TimerInit(tbuf2);
                { float *tm2 = (float *)(tbuf2 + 4);
                  if (Gm_ComposeBaseMatrix(tm2, cr0, cr1, cr2)) {
                      float tax2[3] = {0,0,1};
                      static const float AXk[3] = {1,0,0};
                      static const float AYk[3] = {0,1,0};
                      static const float AZk[3] = {0,0,1};
                      float tc0[3] = { tm2[0], tm2[4], tm2[8] };
                      float tc1[3] = { tm2[1], tm2[5], tm2[9] };
                      float tc2[3] = { tm2[2], tm2[6], tm2[10] };
                      if (cr0!=0.0f) RotAboutAxis(tax2, AXk, cr0);
                      if (cr1!=0.0f) RotAboutAxis(tax2, AYk, cr1);
                      if (cr2!=0.0f) RotAboutAxis(tax2, AZk, cr2);
                      RotAboutAxis(tc0, tax2, tang2); RotAboutAxis(tc1, tax2, tang2); RotAboutAxis(tc2, tax2, tang2);
                      tm2[0]=tc0[0]; tm2[1]=tc1[0]; tm2[2]=tc2[0];
                      tm2[4]=tc0[1]; tm2[5]=tc1[1]; tm2[6]=tc2[1];
                      tm2[8]=tc0[2]; tm2[9]=tc1[2]; tm2[10]=tc2[2];
                  } }
                tmx2 = *(float *)((char *)obj + 0x10D8);
                tmy2 = *(float *)((char *)obj + 0x10DC);
                tmz2 = *(float *)((char *)obj + 0x10E0);
                if (g_GfxSetPosition) SetPos_Native(tbuf2, tmx2, tmy2, tmz2);
                { DWORD *tvt2 = *(DWORD **)obj;
                  if (tvt2 && !IsBadReadPtr(tvt2, 0x60)) {
                      void (__thiscall *t16k)(DWORD) = (void (__thiscall*)(DWORD))tvt2[0x16];
                      void (__thiscall *t15k)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt2[0x15];
                      if (t16k) t16k((DWORD)obj);
                      if (t15k) t15k((DWORD)obj, tbuf2);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf2);
                continue;
            }
        }
        /* v1.1.0: tilted maces (Tower class 0x4D50C0; euler x/y in obj
         * tail +0x1100/04, z from drawer/ext) are posed manually below.
         * Native slot11 (0x43F3C0) bake + swing (0x43F859: ScaleZ(90-ang)
         * + ScaleX(ang)) is world-axis; identity keeps the native pump. */
        if (vt == 0x4D50C0) {
            float mr0 = *(float *)((char *)obj + 0x1100);
            float mr1 = *(float *)((char *)obj + 0x1104);
            float mr2 = 0.0f;
            int mdi;
            if (mr0==0.0f && mr1==0.0f) {
                /* z-only tilt or singleton mirror fallback */
                mr2 = 0.0f; /* drawer scan below */
                for (mdi = 1; mdi < Gm_DrawerCount(ext, 5); mdi++) {
                    void *msl = Gm_DynSlotPtr(ext, 5, mdi);
                    if (msl && ((int *)msl)[2] == (int)obj) { float *mw2 = (float *)msl; mr0 = mw2[6]; mr1 = mw2[7]; mr2 = mw2[8]; break; }
                }
            } else {
                for (mdi = 1; mdi < Gm_DrawerCount(ext, 5); mdi++) {
                    void *msl = Gm_DynSlotPtr(ext, 5, mdi);
                    if (msl && ((int *)msl)[2] == (int)obj) { mr2 = ((float *)msl)[8]; break; }
                }
            }
            if (mr0!=0.0f || mr1!=0.0f || mr2!=0.0f) {
                char tbuf3[256]; int tzi3;
                float mang = *(float *)((char *)obj + 0x10E8);
                float tmx3, tmy3, tmz3;
                for (tzi3 = 0; tzi3 < 256; tzi3++) tbuf3[tzi3] = 0;
                if (g_TimerInit) g_TimerInit(tbuf3);
                { float *tm3 = (float *)(tbuf3 + 4);
                  if (Gm_ComposeBaseMatrix(tm3, mr0, mr1, mr2)) {
                      float tax3[3] = {0,0,1};
                      static const float AXm[3] = {1,0,0};
                      static const float AYm[3] = {0,1,0};
                      static const float AZm[3] = {0,0,1};
                      float tc0[3] = { tm3[0], tm3[4], tm3[8] };
                      float tc1[3] = { tm3[1], tm3[5], tm3[9] };
                      float tc2[3] = { tm3[2], tm3[6], tm3[10] };
                      if (mr0!=0.0f) RotAboutAxis(tax3, AXm, mr0);
                      if (mr1!=0.0f) RotAboutAxis(tax3, AYm, mr1);
                      if (mr2!=0.0f) RotAboutAxis(tax3, AZm, mr2);
                      RotAboutAxis(tc0, tax3, mang); RotAboutAxis(tc1, tax3, mang); RotAboutAxis(tc2, tax3, mang);
                      tm3[0]=tc0[0]; tm3[1]=tc1[0]; tm3[2]=tc2[0];
                      tm3[4]=tc0[1]; tm3[5]=tc1[1]; tm3[6]=tc2[1];
                      tm3[8]=tc0[2]; tm3[9]=tc1[2]; tm3[10]=tc2[2];
                  } }
                tmx3 = *(float *)((char *)obj + 0x10D8);
                tmy3 = *(float *)((char *)obj + 0x10DC);
                tmz3 = *(float *)((char *)obj + 0x10E0);
                { DWORD *tvt3 = *(DWORD **)obj;
                  if (tvt3 && !IsBadReadPtr(tvt3, 0x60)) {
                      void (__thiscall *t16m)(DWORD) = (void (__thiscall*)(DWORD))tvt3[0x16];
                      void (__thiscall *t15m)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt3[0x15];
                      if (t16m) t16m((DWORD)obj);
                      if (t15m) t15m((DWORD)obj, tbuf3);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf3);
                continue;
            }
        }
        /* v1.1.0: tilted bonks (Expert class 0x4D5120; euler in obj tail
         * +0x1140/44/48) are posed manually below; identity keeps native
         * slot11 (0x43F930 bob machine). NOTE: 0x4D5120 is also in the
         * generic pump set further down — tilted check runs FIRST. */
        if (vt == 0x4D5120) {
            float br0 = *(float *)((char *)obj + 0x1140);
            float br1 = *(float *)((char *)obj + 0x1144);
            float br2 = *(float *)((char *)obj + 0x1148);
            if (br0!=0.0f || br1!=0.0f || br2!=0.0f) {
                char tbuf5[256]; int tzi5;
                float bang = *(float *)((char *)obj + 0x1138);
                float tmx5, tmy5, tmz5;
                for (tzi5 = 0; tzi5 < 256; tzi5++) tbuf5[tzi5] = 0;
                if (g_TimerInit) g_TimerInit(tbuf5);
                { float *tm5 = (float *)(tbuf5 + 4);
                  if (Gm_ComposeBaseMatrix(tm5, br0, br1, br2)) {
                      float tax5[3] = {0,0,1};
                      static const float AXb[3] = {1,0,0};
                      static const float AYb[3] = {0,1,0};
                      static const float AZb[3] = {0,0,1};
                      float tc0[3] = { tm5[0], tm5[4], tm5[8] };
                      float tc1[3] = { tm5[1], tm5[5], tm5[9] };
                      float tc2[3] = { tm5[2], tm5[6], tm5[10] };
                      if (br0!=0.0f) RotAboutAxis(tax5, AXb, br0);
                      if (br1!=0.0f) RotAboutAxis(tax5, AYb, br1);
                      if (br2!=0.0f) RotAboutAxis(tax5, AZb, br2);
                      RotAboutAxis(tc0, tax5, bang); RotAboutAxis(tc1, tax5, bang); RotAboutAxis(tc2, tax5, bang);
                      tm5[0]=tc0[0]; tm5[1]=tc1[0]; tm5[2]=tc2[0];
                      tm5[4]=tc0[1]; tm5[5]=tc1[1]; tm5[6]=tc2[1];
                      tm5[8]=tc0[2]; tm5[9]=tc1[2]; tm5[10]=tc2[2];
                  } }
                tmx5 = *(float *)((char *)obj + 0x10D4);
                tmy5 = *(float *)((char *)obj + 0x10D8);
                tmz5 = *(float *)((char *)obj + 0x10DC);
                if (g_GfxSetPosition) SetPos_Native(tbuf5, tmx5, tmy5, tmz5);
                { DWORD *tvt5 = *(DWORD **)obj;
                  if (tvt5 && !IsBadReadPtr(tvt5, 0x60)) {
                      void (__thiscall *t16b)(DWORD) = (void (__thiscall*)(DWORD))tvt5[0x16];
                      void (__thiscall *t15b)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt5[0x15];
                      if (t16b) t16b((DWORD)obj);
                      if (t15b) t15b((DWORD)obj, tbuf5);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf5);
                continue;
            }
        }
        /* v1.1.0: tilted FAN (0x4D5180) / SAWBLADE (0x4D5240) manual pose.
         * Fan euler: x/z in obj tail +0x1118/1C, y from drawer [7]
         * (fparam yaw in ctor +0x10E0). Sawblade euler in tail
         * +0x1118/1C/20. Spin angles: fan +0x10E0 yaw, saw +0x10F0 spin. */
        /* v1.1.0 SAW/SAW2 (Toob path saws, 0x4D5578/0x4D5CA0): blade pose
         * only — SAWPATH travel stays axis-aligned (documented limit). */
        if (vt == 0x4D5578 || vt == 0x4D5CA0) {
            float sr0, sr1, sr2, sang;
            sr0 = 0.0f; sr1 = 0.0f; sr2 = 0.0f;
            { int sdi2;
              for (sdi2 = 1; sdi2 < Gm_DrawerCount(ext, 12); sdi2++) {
                  void *ssl = Gm_DynSlotPtr(ext, 12, sdi2);
                  if (ssl && ((int *)ssl)[2] == (int)obj) {
                      float *sw = (float *)ssl;
                      sr0 = sw[6]; sr1 = sw[7]; sr2 = sw[8];
                      break;
                  }
              } }
            sang = *(float *)((char *)obj + 0x10F0);
            if (sr0!=0.0f || sr1!=0.0f || sr2!=0.0f) {
                char tbuf7[256]; int tzi7;
                float tmx7, tmy7, tmz7;
                for (tzi7 = 0; tzi7 < 256; tzi7++) tbuf7[tzi7] = 0;
                if (g_TimerInit) g_TimerInit(tbuf7);
                { float *tm7 = (float *)(tbuf7 + 4);
                  if (Gm_ComposeBaseMatrix(tm7, sr0, sr1, sr2)) {
                      float tax7[3] = {0,0,1};
                      static const float AXs7[3] = {1,0,0};
                      static const float AYs7[3] = {0,1,0};
                      static const float AZs7[3] = {0,0,1};
                      float tc0[3] = { tm7[0], tm7[4], tm7[8] };
                      float tc1[3] = { tm7[1], tm7[5], tm7[9] };
                      float tc2[3] = { tm7[2], tm7[6], tm7[10] };
                      if (sr0!=0.0f) RotAboutAxis(tax7, AXs7, sr0);
                      if (sr1!=0.0f) RotAboutAxis(tax7, AYs7, sr1);
                      if (sr2!=0.0f) RotAboutAxis(tax7, AZs7, sr2);
                      RotAboutAxis(tc0, tax7, sang); RotAboutAxis(tc1, tax7, sang); RotAboutAxis(tc2, tax7, sang);
                      tm7[0]=tc0[0]; tm7[1]=tc1[0]; tm7[2]=tc2[0];
                      tm7[4]=tc0[1]; tm7[5]=tc1[1]; tm7[6]=tc2[1];
                      tm7[8]=tc0[2]; tm7[9]=tc1[2]; tm7[10]=tc2[2];
                  } }
                tmx7 = *(float *)((char *)obj + 0x10DC);
                tmy7 = *(float *)((char *)obj + 0x10E0);
                tmz7 = *(float *)((char *)obj + 0x10E4);
                if (g_GfxSetPosition) SetPos_Native(tbuf7, tmx7, tmy7, tmz7);
                { DWORD *tvt7 = *(DWORD **)obj;
                  if (tvt7 && !IsBadReadPtr(tvt7, 0x60)) {
                      void (__thiscall *t16s)(DWORD) = (void (__thiscall*)(DWORD))tvt7[0x16];
                      void (__thiscall *t15s)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt7[0x15];
                      if (t16s) t16s((DWORD)obj);
                      if (t15s) t15s((DWORD)obj, tbuf7);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf7);
                continue;
            }
        }
        /* v1.1.0 WOBBLY/WAVY (0x4D53F8/0x4D5458): euler in obj tail
         * (Wobbly +0x1510/14/18, Wavy +0x1AA70/74/78). Native slot11
         * (0x43A700/0x440390) drives rider tilt/phases in world axes;
         * tilted platforms are reposed manually (Rbase * native tilt
         * angles from +0x10F8/+0x10FC live values). Identity untouched. */
        if (vt == 0x4D53F8 || vt == 0x4D5458) {
            float wr0, wr1, wr2;
            float wtiltY, wtiltZ;
            char tbuf9[256]; int tzi9;
            float tmx9, tmy9, tmz9;
            if (vt == 0x4D53F8) {
                wr0 = *(float *)((char *)obj + 0x1510);
                wr1 = *(float *)((char *)obj + 0x1514);
                wr2 = *(float *)((char *)obj + 0x1518);
                tmx9 = *(float *)((char *)obj + 0x10D8);
                tmy9 = *(float *)((char *)obj + 0x10DC);
                tmz9 = *(float *)((char *)obj + 0x10E0);
            } else {
                wr0 = *(float *)((char *)obj + 0x1AA70);
                wr1 = *(float *)((char *)obj + 0x1AA74);
                wr2 = *(float *)((char *)obj + 0x1AA78);
                tmx9 = *(float *)((char *)obj + 0x10E0);
                tmy9 = *(float *)((char *)obj + 0x10E4);
                tmz9 = *(float *)((char *)obj + 0x10E8);
            }
            wtiltY = *(float *)((char *)obj + 0x10F8);
            wtiltZ = *(float *)((char *)obj + 0x10FC);
            if (wr0!=0.0f || wr1!=0.0f || wr2!=0.0f) {
                float *tm9;
                for (tzi9 = 0; tzi9 < 256; tzi9++) tbuf9[tzi9] = 0;
                if (g_TimerInit) g_TimerInit(tbuf9);
                tm9 = (float *)(tbuf9 + 4);
                if (Gm_ComposeBaseMatrix(tm9, wr0, wr1, wr2)) {
                    /* native tilt rides on top of the base orientation */
                    float tax9[3] = {1,0,0};
                    static const float AXw[3] = {1,0,0};
                    static const float AYw[3] = {0,1,0};
                    static const float AZw[3] = {0,0,1};
                    float v0[3] = { tm9[0], tm9[4], tm9[8] };
                    float v1[3] = { tm9[1], tm9[5], tm9[9] };
                    float v2[3] = { tm9[2], tm9[6], tm9[10] };
                    if (wr0!=0.0f) RotAboutAxis(tax9, AXw, wr0);
                    if (wr1!=0.0f) RotAboutAxis(tax9, AYw, wr1);
                    if (wr2!=0.0f) RotAboutAxis(tax9, AZw, wr2);
                    RotAboutAxis(v0, tax9, wtiltY);
                    RotAboutAxis(v1, tax9, wtiltY);
                    RotAboutAxis(v2, tax9, wtiltY);
                    tm9[0]=v0[0]; tm9[1]=v1[0]; tm9[2]=v2[0];
                    tm9[4]=v0[1]; tm9[5]=v1[1]; tm9[6]=v2[1];
                    tm9[8]=v0[2]; tm9[9]=v1[2]; tm9[10]=v2[2];
                    (void)wtiltZ;
                    if (g_GfxSetPosition) SetPos_Native(tbuf9, tmx9, tmy9, tmz9);
                    { DWORD *tvt9 = *(DWORD **)obj;
                      if (tvt9 && !IsBadReadPtr(tvt9, 0x60)) {
                          void (__thiscall *t16w)(DWORD) = (void (__thiscall*)(DWORD))tvt9[0x16];
                          void (__thiscall *t15w)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt9[0x15];
                          if (t16w) t16w((DWORD)obj);
                          if (t15w) t15w((DWORD)obj, tbuf9);
                      } }
                }
                if (g_TimerCleanup) g_TimerCleanup(tbuf9);
                continue;
            }
        }
        /* v1.1.0 NEON (Platform 0x4D5A10 / ArenaStands 0x4D5A70):
         * euler drawer-only [6..8] (both ctors fill their tails).
         * Static stands: pose = Rbase only (no spin). */
        if (vt == 0x4D5A10 || vt == 0x4D5A70) {
            float nr0 = 0.0f, nr1 = 0.0f, nr2 = 0.0f;
            int ndi2;
            for (ndi2 = 1; ndi2 < Gm_DrawerCount(ext, 15); ndi2++) {
                void *nsl = Gm_DynSlotPtr(ext, 15, ndi2);
                if (nsl && ((int *)nsl)[2] == (int)obj) {
                    float *nw = (float *)nsl;
                    nr0 = nw[6]; nr1 = nw[7]; nr2 = nw[8];
                    break;
                }
            }
            /* REVIEW FIX: the obj-tail fallback read past the NeonPlatform
             * (0x10EC) / ArenaStands (0x1104) allocs. Drawer-only now:
             * singleton idx0 euler has no drawer slot — read the idx0
             * table pos match against type-15 drawer-0 euler mirror
             * stored at create? No mirror exists; singleton tilted
             * neon/DFLOOR/trode therefore pose via drawers >=1 only.
             * (Singleton identity is the common case and unaffected.) */
            if (nr0!=0.0f || nr1!=0.0f || nr2!=0.0f) {
                char tbufA[256]; int tziA;
                float tmxA, tmyA, tmzA;
                for (tziA = 0; tziA < 256; tziA++) tbufA[tziA] = 0;
                if (g_TimerInit) g_TimerInit(tbufA);
                { float *tmA = (float *)(tbufA + 4);
                  if (Gm_ComposeBaseMatrix(tmA, nr0, nr1, nr2)) {
                      tmxA = *(float *)((char *)obj + 0x10D8);
                      tmyA = *(float *)((char *)obj + 0x10DC);
                      tmzA = *(float *)((char *)obj + 0x10E0);
                      if (g_GfxSetPosition) SetPos_Native(tbufA, tmxA, tmyA, tmzA);
                      { DWORD *tvtA = *(DWORD **)obj;
                        if (tvtA && !IsBadReadPtr(tvtA, 0x60)) {
                            void (__thiscall *t16n)(DWORD) = (void (__thiscall*)(DWORD))tvtA[0x16];
                            void (__thiscall *t15n)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtA[0x15];
                            if (t16n) t16n((DWORD)obj);
                            if (t15n) t15n((DWORD)obj, tbufA);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufA);
                continue;
            }
        }
        /* v1.1.0 Up/Impossible statics (TimeButton 0x4D5830, Looper/
         * Rotator/Pendulum family-15 slots): euler drawer-only.
         * Static pose = Rbase only. Spinny uses the Impossible rotator
         * ctor (type 11 slots) — same pump via type-11 scan below. */
        if (vt == 0x4D5830 || vt == 0x4D54B8 || vt == 0x4D5518 || vt == 0x4D5B30) {
            float ur0 = 0.0f, ur1 = 0.0f, ur2 = 0.0f;
            int udi3;
            for (udi3 = 1; udi3 < Gm_DrawerCount(ext, 15); udi3++) {
                void *usl = Gm_DynSlotPtr(ext, 15, udi3);
                if (usl && ((int *)usl)[2] == (int)obj) {
                    float *uw = (float *)usl;
                    ur0 = uw[6]; ur1 = uw[7]; ur2 = uw[8];
                    break;
                }
            }
            if (ur0==0.0f && ur1==0.0f && ur2==0.0f) {
                for (udi3 = 1; udi3 < Gm_DrawerCount(ext, 11); udi3++) {
                    void *usl = Gm_DynSlotPtr(ext, 11, udi3);
                    if (usl && ((int *)usl)[2] == (int)obj) {
                        float *uw = (float *)usl;
                        ur0 = uw[6]; ur1 = uw[7]; ur2 = uw[8];
                        break;
                    }
                }
            }
            if (ur0!=0.0f || ur1!=0.0f || ur2!=0.0f) {
                char tbufU[256]; int tziU;
                float tmxU, tmyU, tmzU;
                for (tziU = 0; tziU < 256; tziU++) tbufU[tziU] = 0;
                if (g_TimerInit) g_TimerInit(tbufU);
                { float *tmU = (float *)(tbufU + 4);
                  if (Gm_ComposeBaseMatrix(tmU, ur0, ur1, ur2)) {
                      tmxU = *(float *)((char *)obj + 0x10D4);
                      tmyU = *(float *)((char *)obj + 0x10D8);
                      tmzU = *(float *)((char *)obj + 0x10DC);
                      if (g_GfxSetPosition) SetPos_Native(tbufU, tmxU, tmyU, tmzU);
                      { DWORD *tvtU = *(DWORD **)obj;
                        if (tvtU && !IsBadReadPtr(tvtU, 0x60)) {
                            void (__thiscall *t16u)(DWORD) = (void (__thiscall*)(DWORD))tvtU[0x16];
                            void (__thiscall *t15u)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtU[0x15];
                            if (t16u) t16u((DWORD)obj);
                            if (t15u) t15u((DWORD)obj, tbufU);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufU);
                continue;
            }
        }
        /* v1.1.0 LIFTER (0x4D5770) / SPEEDCYLINDER (0x4D57D0) / DROPPER
         * (Odd lifter, type-12 slots): euler drawer-only. Lifter pose =
         * Rbase (static; travel stays world-Y in slot11). SpeedCyl =
         * Rbase*Rspin (spin from +0x10E4 ctor yaw + live spin). */
        if (vt == 0x4D5770 || vt == 0x4D57D0) {
            float lr0 = 0.0f, lr1 = 0.0f, lr2 = 0.0f, lang;
            int ldi4;
            static int ltypes4[2] = {15, 12};
            int lti4;
            for (lti4 = 0; lti4 < 2 && (lr0==0.0f && lr1==0.0f && lr2==0.0f); lti4++) {
                for (ldi4 = 1; ldi4 < Gm_DrawerCount(ext, ltypes4[lti4]); ldi4++) {
                    void *lsl = Gm_DynSlotPtr(ext, ltypes4[lti4], ldi4);
                    if (lsl && ((int *)lsl)[2] == (int)obj) {
                        float *lw = (float *)lsl;
                        lr0 = lw[6]; lr1 = lw[7]; lr2 = lw[8];
                        break;
                    }
                }
            }
            lang = (vt == 0x4D57D0) ? *(float *)((char *)obj + 0x10E4) : 0.0f;
            if (lr0!=0.0f || lr1!=0.0f || lr2!=0.0f) {
                char tbufL[256]; int tziL;
                float tmxL, tmyL, tmzL;
                for (tziL = 0; tziL < 256; tziL++) tbufL[tziL] = 0;
                if (g_TimerInit) g_TimerInit(tbufL);
                { float *tmL = (float *)(tbufL + 4);
                  if (Gm_ComposeBaseMatrix(tmL, lr0, lr1, lr2)) {
                      if (vt == 0x4D57D0) {
                          float taxL[3] = {0,1,0};
                          static const float AXl[3] = {1,0,0};
                          static const float AYl[3] = {0,1,0};
                          static const float AZl[3] = {0,0,1};
                          float tc0[3] = { tmL[0], tmL[4], tmL[8] };
                          float tc1[3] = { tmL[1], tmL[5], tmL[9] };
                          float tc2[3] = { tmL[2], tmL[6], tmL[10] };
                          if (lr0!=0.0f) RotAboutAxis(taxL, AXl, lr0);
                          if (lr1!=0.0f) RotAboutAxis(taxL, AYl, lr1);
                          if (lr2!=0.0f) RotAboutAxis(taxL, AZl, lr2);
                          RotAboutAxis(tc0, taxL, lang); RotAboutAxis(tc1, taxL, lang); RotAboutAxis(tc2, taxL, lang);
                          tmL[0]=tc0[0]; tmL[1]=tc1[0]; tmL[2]=tc2[0];
                          tmL[4]=tc0[1]; tmL[5]=tc1[1]; tmL[6]=tc2[1];
                          tmL[8]=tc0[2]; tmL[9]=tc1[2]; tmL[10]=tc2[2];
                      }
                      tmxL = *(float *)((char *)obj + 0x10D4);
                      tmyL = *(float *)((char *)obj + 0x10D8);
                      tmzL = *(float *)((char *)obj + 0x10DC);
                      if (g_GfxSetPosition) SetPos_Native(tbufL, tmxL, tmyL, tmzL);
                      { DWORD *tvtL = *(DWORD **)obj;
                        if (tvtL && !IsBadReadPtr(tvtL, 0x60)) {
                            void (__thiscall *t16l)(DWORD) = (void (__thiscall*)(DWORD))tvtL[0x16];
                            void (__thiscall *t15l)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtL[0x15];
                            if (t16l) t16l((DWORD)obj);
                            if (t15l) t15l((DWORD)obj, tbufL);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufL);
                continue;
            }
        }
        /* v1.1.0 BBRIDGE halves (0x4D5890/0x4D58F0): euler drawer-only
         * (type-11 slots). Static pose = Rbase (halves are still until
         * break; break fall stays native). */
        if (vt == 0x4D5890 || vt == 0x4D58F0) {
            float hr0 = 0.0f, hr1 = 0.0f, hr2 = 0.0f;
            int hdi;
            for (hdi = 1; hdi < Gm_DrawerCount(ext, 11); hdi++) {
                void *hsl = Gm_DynSlotPtr(ext, 11, hdi);
                if (hsl && ((int *)hsl)[2] == (int)obj) {
                    float *hw = (float *)hsl;
                    hr0 = hw[6]; hr1 = hw[7]; hr2 = hw[8];
                    break;
                }
            }
            if (hr0!=0.0f || hr1!=0.0f || hr2!=0.0f) {
                char tbufH[256]; int tziH;
                float tmxH, tmyH, tmzH;
                for (tziH = 0; tziH < 256; tziH++) tbufH[tziH] = 0;
                if (g_TimerInit) g_TimerInit(tbufH);
                { float *tmH = (float *)(tbufH + 4);
                  if (Gm_ComposeBaseMatrix(tmH, hr0, hr1, hr2)) {
                      tmxH = *(float *)((char *)obj + 0x10D4);
                      tmyH = *(float *)((char *)obj + 0x10D8);
                      tmzH = *(float *)((char *)obj + 0x10DC);
                      if (g_GfxSetPosition) SetPos_Native(tbufH, tmxH, tmyH, tmzH);
                      { DWORD *tvtH = *(DWORD **)obj;
                        if (tvtH && !IsBadReadPtr(tvtH, 0x60)) {
                            void (__thiscall *t16h)(DWORD) = (void (__thiscall*)(DWORD))tvtH[0x16];
                            void (__thiscall *t15h)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtH[0x15];
                            if (t16h) t16h((DWORD)obj);
                            if (t15h) t15h((DWORD)obj, tbufH);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufH);
                continue;
            }
        }
        /* v1.1.0 POPCYLINDER Sky (0x4D56A8) / Master (0x4D58F0) +
         * POPDOOR rotator (drawer type 14): euler drawer-only [6..8].
         * Static Rbase pose (popcyl rise rides slot11 +0x10E5 flag). */
        if (vt == 0x4D56A8 || vt == 0x4D58F0) {
            float qr0 = 0.0f, qr1 = 0.0f, qr2 = 0.0f;
            int qdi;
            for (qdi = 1; qdi < Gm_DrawerCount(ext, 14); qdi++) {
                void *qsl = Gm_DynSlotPtr(ext, 14, qdi);
                if (qsl && ((int *)qsl)[2] == (int)obj) {
                    float *qw = (float *)qsl;
                    qr0 = qw[6]; qr1 = qw[7]; qr2 = qw[8];
                    break;
                }
            }
            if (qr0!=0.0f || qr1!=0.0f || qr2!=0.0f) {
                char tbufQ[256]; int tziQ;
                float tmxQ, tmyQ, tmzQ;
                for (tziQ = 0; tziQ < 256; tziQ++) tbufQ[tziQ] = 0;
                if (g_TimerInit) g_TimerInit(tbufQ);
                { float *tmQ = (float *)(tbufQ + 4);
                  if (Gm_ComposeBaseMatrix(tmQ, qr0, qr1, qr2)) {
                      tmxQ = *(float *)((char *)obj + 0x10D8);
                      tmyQ = *(float *)((char *)obj + 0x10DC);
                      tmzQ = *(float *)((char *)obj + 0x10E0);
                      if (g_GfxSetPosition) SetPos_Native(tbufQ, tmxQ, tmyQ, tmzQ);
                      { DWORD *tvtQ = *(DWORD **)obj;
                        if (tvtQ && !IsBadReadPtr(tvtQ, 0x60)) {
                            void (__thiscall *t16q)(DWORD) = (void (__thiscall*)(DWORD))tvtQ[0x16];
                            void (__thiscall *t15q)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtQ[0x15];
                            if (t16q) t16q((DWORD)obj);
                            if (t15q) t15q((DWORD)obj, tbufQ);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufQ);
                continue;
            }
        }
        /* v1.1.0 POPDOOR rotator (0x4D5708, type-14 slots): euler
         * drawer-only; dat-fparam yaw already in ctor (+0x10E0).
         * Static Rbase pose (pop rotation rides slot11). */
        if (vt == 0x4D5708) {
            float dr0 = 0.0f, dr1 = 0.0f, dr2 = 0.0f;
            int ddi2;
            for (ddi2 = 1; ddi2 < Gm_DrawerCount(ext, 14); ddi2++) {
                void *dsl2 = Gm_DynSlotPtr(ext, 14, ddi2);
                if (dsl2 && ((int *)dsl2)[2] == (int)obj) {
                    float *dw2 = (float *)dsl2;
                    dr0 = dw2[6]; dr1 = dw2[7]; dr2 = dw2[8];
                    break;
                }
            }
            if (dr0!=0.0f || dr1!=0.0f || dr2!=0.0f) {
                char tbufD[256]; int tziD;
                float tmxD, tmyD, tmzD;
                for (tziD = 0; tziD < 256; tziD++) tbufD[tziD] = 0;
                if (g_TimerInit) g_TimerInit(tbufD);
                { float *tmD = (float *)(tbufD + 4);
                  if (Gm_ComposeBaseMatrix(tmD, dr0, dr1, dr2)) {
                      tmxD = *(float *)((char *)obj + 0x10D4);
                      tmyD = *(float *)((char *)obj + 0x10D8);
                      tmzD = *(float *)((char *)obj + 0x10DC);
                      if (g_GfxSetPosition) SetPos_Native(tbufD, tmxD, tmyD, tmzD);
                      { DWORD *tvtD = *(DWORD **)obj;
                        if (tvtD && !IsBadReadPtr(tvtD, 0x60)) {
                            void (__thiscall *t16d)(DWORD) = (void (__thiscall*)(DWORD))tvtD[0x16];
                            void (__thiscall *t15d)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtD[0x15];
                            if (t16d) t16d((DWORD)obj);
                            if (t15d) t15d((DWORD)obj, tbufD);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufD);
                continue;
            }
        }
        /* v1.1.0 SAWBRIDGE/BRIDGESPIN spinner (0x4D51E0): euler x/z in
         * obj tail +0x1100/04, y from drawer [7] (fparam yaw in ctor
         * +0x10E0 spin). Manual pose Rbase*Rspin; slot11 (0x439870)
         * stands down for tilted spinners only. */
        if (vt == 0x4D51E0) {
            float pr0 = 0.0f, pr1 = 0.0f, pr2 = 0.0f, pang3;
            int pdi;
            for (pdi = 1; pdi < Gm_DrawerCount(ext, 11); pdi++) {
                void *psl = Gm_DynSlotPtr(ext, 11, pdi);
                if (psl && ((int *)psl)[2] == (int)obj) {
                    float *pw = (float *)psl;
                    pr0 = pw[6]; pr1 = pw[7]; pr2 = pw[8];
                    break;
                }
            }
            pang3 = *(float *)((char *)obj + 0x10E0);
            if (pr0!=0.0f || pr1!=0.0f || pr2!=0.0f) {
                char tbufP[256]; int tziP;
                float tmxP, tmyP, tmzP;
                for (tziP = 0; tziP < 256; tziP++) tbufP[tziP] = 0;
                if (g_TimerInit) g_TimerInit(tbufP);
                { float *tmP = (float *)(tbufP + 4);
                  if (Gm_ComposeBaseMatrix(tmP, pr0, pr1, pr2)) {
                      float taxP[3] = {0,0,1};
                      static const float AXp[3] = {1,0,0};
                      static const float AYp[3] = {0,1,0};
                      static const float AZp[3] = {0,0,1};
                      float tc0[3] = { tmP[0], tmP[4], tmP[8] };
                      float tc1[3] = { tmP[1], tmP[5], tmP[9] };
                      float tc2[3] = { tmP[2], tmP[6], tmP[10] };
                      if (pr0!=0.0f) RotAboutAxis(taxP, AXp, pr0);
                      if (pr1!=0.0f) RotAboutAxis(taxP, AYp, pr1);
                      if (pr2!=0.0f) RotAboutAxis(taxP, AZp, pr2);
                      RotAboutAxis(tc0, taxP, pang3); RotAboutAxis(tc1, taxP, pang3); RotAboutAxis(tc2, taxP, pang3);
                      tmP[0]=tc0[0]; tmP[1]=tc1[0]; tmP[2]=tc2[0];
                      tmP[4]=tc0[1]; tmP[5]=tc1[1]; tmP[6]=tc2[1];
                      tmP[8]=tc0[2]; tmP[9]=tc1[2]; tmP[10]=tc2[2];
                  } }
                tmxP = *(float *)((char *)obj + 0x10D4);
                tmyP = *(float *)((char *)obj + 0x10D8);
                tmzP = *(float *)((char *)obj + 0x10DC);
                if (g_GfxSetPosition) SetPos_Native(tbufP, tmxP, tmyP, tmzP);
                { DWORD *tvtP = *(DWORD **)obj;
                  if (tvtP && !IsBadReadPtr(tvtP, 0x60)) {
                      void (__thiscall *t16p)(DWORD) = (void (__thiscall*)(DWORD))tvtP[0x16];
                      void (__thiscall *t15p)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtP[0x15];
                      if (t16p) t16p((DWORD)obj);
                      if (t15p) t15p((DWORD)obj, tbufP);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufP);
                continue;
            }
        }
        /* v1.1.0 JUDGE (0x4D52B8) / BELL (0x4D5330): euler drawer-only
         * (type-12 slots). Static pose = Rbase (bell wobble rides
         * +0x10E4 live swing; judge rise rides +0x10F4 flag state). */
        if (vt == 0x4D52B8 || vt == 0x4D5330) {
            float jr0 = 0.0f, jr1 = 0.0f, jr2 = 0.0f, jang2;
            int jdi;
            for (jdi = 1; jdi < Gm_DrawerCount(ext, 12); jdi++) {
                void *jsl = Gm_DynSlotPtr(ext, 12, jdi);
                if (jsl && ((int *)jsl)[2] == (int)obj) {
                    float *jw = (float *)jsl;
                    jr0 = jw[6]; jr1 = jw[7]; jr2 = jw[8];
                    break;
                }
            }
            jang2 = (vt == 0x4D5330) ? *(float *)((char *)obj + 0x10E4) : 0.0f;
            if (jr0!=0.0f || jr1!=0.0f || jr2!=0.0f) {
                char tbufJ[256]; int tziJ;
                float tmxJ, tmyJ, tmzJ;
                for (tziJ = 0; tziJ < 256; tziJ++) tbufJ[tziJ] = 0;
                if (g_TimerInit) g_TimerInit(tbufJ);
                { float *tmJ = (float *)(tbufJ + 4);
                  if (Gm_ComposeBaseMatrix(tmJ, jr0, jr1, jr2)) {
                      if (vt == 0x4D5330 && jang2!=0.0f) {
                          float taxJ[3] = {0,0,1};
                          static const float AXj[3] = {1,0,0};
                          static const float AYj[3] = {0,1,0};
                          static const float AZj[3] = {0,0,1};
                          float tc0[3] = { tmJ[0], tmJ[4], tmJ[8] };
                          float tc1[3] = { tmJ[1], tmJ[5], tmJ[9] };
                          float tc2[3] = { tmJ[2], tmJ[6], tmJ[10] };
                          if (jr0!=0.0f) RotAboutAxis(taxJ, AXj, jr0);
                          if (jr1!=0.0f) RotAboutAxis(taxJ, AYj, jr1);
                          if (jr2!=0.0f) RotAboutAxis(taxJ, AZj, jr2);
                          RotAboutAxis(tc0, taxJ, jang2); RotAboutAxis(tc1, taxJ, jang2); RotAboutAxis(tc2, taxJ, jang2);
                          tmJ[0]=tc0[0]; tmJ[1]=tc1[0]; tmJ[2]=tc2[0];
                          tmJ[4]=tc0[1]; tmJ[5]=tc1[1]; tmJ[6]=tc2[1];
                          tmJ[8]=tc0[2]; tmJ[9]=tc1[2]; tmJ[10]=tc2[2];
                      }
                      tmxJ = *(float *)((char *)obj + 0x10D4);
                      tmyJ = *(float *)((char *)obj + 0x10D8);
                      tmzJ = *(float *)((char *)obj + 0x10DC);
                      if (g_GfxSetPosition) SetPos_Native(tbufJ, tmxJ, tmyJ, tmzJ);
                      { DWORD *tvtJ = *(DWORD **)obj;
                        if (tvtJ && !IsBadReadPtr(tvtJ, 0x60)) {
                            void (__thiscall *t16j)(DWORD) = (void (__thiscall*)(DWORD))tvtJ[0x16];
                            void (__thiscall *t15j)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvtJ[0x15];
                            if (t16j) t16j((DWORD)obj);
                            if (t15j) t15j((DWORD)obj, tbufJ);
                        } }
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbufJ);
                continue;
            }
        }
        /* v1.1.0 FALLOUT (0x4D55D8) + BLOCKDAWG (0x4D5638): euler is
         * drawer-only [6..8] (fallout alloc ends at +0x10E4; blockdawg
         * ctor fills tail). Pose pump composes Rbase*Rspin; path
         * travel unrotated (fallout has no path; blockdawg DAWGPATH
         * stays axis-aligned). */
        if (vt == 0x4D55D8 || vt == 0x4D5638) {
            float kr0 = 0.0f, kr1 = 0.0f, kr2 = 0.0f, kang;
            int kdi;
            for (kdi = 1; kdi < Gm_DrawerCount(ext, 15); kdi++) {
                void *ksl = Gm_DynSlotPtr(ext, 15, kdi);
                if (ksl && ((int *)ksl)[2] == (int)obj) {
                    float *kw = (float *)ksl;
                    kr0 = kw[6]; kr1 = kw[7]; kr2 = kw[8];
                    break;
                }
            }
            kang = (vt == 0x4D55D8) ? *(float *)((char *)obj + 0x10E4)
                                    : *(float *)((char *)obj + 0x1138);
            if (kr0!=0.0f || kr1!=0.0f || kr2!=0.0f) {
                char tbuf8[256]; int tzi8;
                float tmx8, tmy8, tmz8;
                for (tzi8 = 0; tzi8 < 256; tzi8++) tbuf8[tzi8] = 0;
                if (g_TimerInit) g_TimerInit(tbuf8);
                { float *tm8 = (float *)(tbuf8 + 4);
                  if (Gm_ComposeBaseMatrix(tm8, kr0, kr1, kr2)) {
                      float tax8[3] = {0,0,1};
                      static const float AXk8[3] = {1,0,0};
                      static const float AYk8[3] = {0,1,0};
                      static const float AZk8[3] = {0,0,1};
                      float tc0[3] = { tm8[0], tm8[4], tm8[8] };
                      float tc1[3] = { tm8[1], tm8[5], tm8[9] };
                      float tc2[3] = { tm8[2], tm8[6], tm8[10] };
                      if (kr0!=0.0f) RotAboutAxis(tax8, AXk8, kr0);
                      if (kr1!=0.0f) RotAboutAxis(tax8, AYk8, kr1);
                      if (kr2!=0.0f) RotAboutAxis(tax8, AZk8, kr2);
                      RotAboutAxis(tc0, tax8, kang); RotAboutAxis(tc1, tax8, kang); RotAboutAxis(tc2, tax8, kang);
                      tm8[0]=tc0[0]; tm8[1]=tc1[0]; tm8[2]=tc2[0];
                      tm8[4]=tc0[1]; tm8[5]=tc1[1]; tm8[6]=tc2[1];
                      tm8[8]=tc0[2]; tm8[9]=tc1[2]; tm8[10]=tc2[2];
                  } }
                tmx8 = *(float *)((char *)obj + 0x10D4);
                tmy8 = *(float *)((char *)obj + 0x10D8);
                tmz8 = *(float *)((char *)obj + 0x10DC);
                if (g_GfxSetPosition) SetPos_Native(tbuf8, tmx8, tmy8, tmz8);
                { DWORD *tvt8 = *(DWORD **)obj;
                  if (tvt8 && !IsBadReadPtr(tvt8, 0x60)) {
                      void (__thiscall *t16k8)(DWORD) = (void (__thiscall*)(DWORD))tvt8[0x16];
                      void (__thiscall *t15k8)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt8[0x15];
                      if (t16k8) t16k8((DWORD)obj);
                      if (t15k8) t15k8((DWORD)obj, tbuf8);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf8);
                continue;
            }
        }
        if (vt == 0x4D5180 || vt == 0x4D5240) {
            float fr0, fr1, fr2, fang2;
            int fdi2;
            if (vt == 0x4D5180) {
                fr0 = *(float *)((char *)obj + 0x1118);
                fr2 = *(float *)((char *)obj + 0x111C);
                fr1 = 0.0f;
                for (fdi2 = 1; fdi2 < Gm_DrawerCount(ext, 12); fdi2++) {
                    void *fsl = Gm_DynSlotPtr(ext, 12, fdi2);
                    if (fsl && ((int *)fsl)[2] == (int)obj) { fr1 = ((float *)fsl)[7]; break; }
                }
                fang2 = *(float *)((char *)obj + 0x10E0);
            } else {
                fr0 = *(float *)((char *)obj + 0x1118); /* in-alloc (0x111C) */
                fr1 = 0.0f; fr2 = 0.0f;
                for (fdi2 = 1; fdi2 < Gm_DrawerCount(ext, 12); fdi2++) {
                    void *fsl = Gm_DynSlotPtr(ext, 12, fdi2);
                    if (fsl && ((int *)fsl)[2] == (int)obj) {
                        float *fw = (float *)fsl;
                        fr1 = fw[7]; fr2 = fw[8];
                        break;
                    }
                }
                fang2 = *(float *)((char *)obj + 0x10F0);
            }
            if (fr0!=0.0f || fr1!=0.0f || fr2!=0.0f) {
                char tbuf6[256]; int tzi6;
                float tmx6, tmy6, tmz6;
                for (tzi6 = 0; tzi6 < 256; tzi6++) tbuf6[tzi6] = 0;
                if (g_TimerInit) g_TimerInit(tbuf6);
                { float *tm6 = (float *)(tbuf6 + 4);
                  if (Gm_ComposeBaseMatrix(tm6, fr0, fr1, fr2)) {
                      float tax6[3] = {0,0,1};
                      static const float AXf[3] = {1,0,0};
                      static const float AYf[3] = {0,1,0};
                      static const float AZf[3] = {0,0,1};
                      float tc0[3] = { tm6[0], tm6[4], tm6[8] };
                      float tc1[3] = { tm6[1], tm6[5], tm6[9] };
                      float tc2[3] = { tm6[2], tm6[6], tm6[10] };
                      if (fr0!=0.0f) RotAboutAxis(tax6, AXf, fr0);
                      if (fr1!=0.0f) RotAboutAxis(tax6, AYf, fr1);
                      if (fr2!=0.0f) RotAboutAxis(tax6, AZf, fr2);
                      RotAboutAxis(tc0, tax6, fang2); RotAboutAxis(tc1, tax6, fang2); RotAboutAxis(tc2, tax6, fang2);
                      tm6[0]=tc0[0]; tm6[1]=tc1[0]; tm6[2]=tc2[0];
                      tm6[4]=tc0[1]; tm6[5]=tc1[1]; tm6[6]=tc2[1];
                      tm6[8]=tc0[2]; tm6[9]=tc1[2]; tm6[10]=tc2[2];
                  } }
                tmx6 = *(float *)((char *)obj + 0x10D4);
                tmy6 = *(float *)((char *)obj + 0x10D8);
                tmz6 = *(float *)((char *)obj + 0x10DC);
                if (g_GfxSetPosition) SetPos_Native(tbuf6, tmx6, tmy6, tmz6);
                { DWORD *tvt6 = *(DWORD **)obj;
                  if (tvt6 && !IsBadReadPtr(tvt6, 0x60)) {
                      void (__thiscall *t16f)(DWORD) = (void (__thiscall*)(DWORD))tvt6[0x16];
                      void (__thiscall *t15f)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt6[0x15];
                      if (t16f) t16f((DWORD)obj);
                      if (t15f) t15f((DWORD)obj, tbuf6);
                  } }
                if (g_TimerCleanup) g_TimerCleanup(tbuf6);
                continue;
            }
        }
        if (vt != 0x4D58F0 && vt != 0x4D5120 && vt != halfVtbl) continue;
        if (IsBadReadPtr((void *)vt, 0x30)) continue;
        upd = (void (__thiscall *)(void *))((DWORD *)vt)[11];
        if (upd) upd((void *)obj);
    }
    return;
#if 0
    /* Plan B fallback: old manual static-yaw draw (no state machine). */
    if (!g_SceneUpdate) return;
    if (*(int *)((char *)board + 0x3A44) == 0) return;
    void* ext2 = GetBoardExt(board);
    if (!ext2) return;
    if (*(int *)((char *)ext2 + UNI_NATIVE_CTOR)) return;
    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x600)) return;
    if (!g_TimerInit || !g_TimerCleanup || !g_GfxScaleZ || !g_GfxScaleX || !g_GfxSetPosition) return;
    void *gfx = *(void **)(app + 0x174);
    if (!gfx) return;
    int ni2 = g_AthenaListGetSize ? g_AthenaListGetSize((void *)((char *)board + UNI_OBJ_LIST)) : 0;
    if (ni2 <= 0) return;
    DWORD *items2 = *(DWORD **)((char *)board + UNI_OBJ_LIST + 0x40C);
    if (!items2 || IsBadReadPtr((void *)items2, ni2 * 4)) return;
    int j;
    for (j = 0; j < ni2; j++) {
        DWORD obj = items2[j];
        if (!obj || IsBadReadPtr((void *)obj, 0x1100)) continue;
        if (*(DWORD *)obj != 0x4D4ED8) continue;
        DWORD vis = *(DWORD *)(obj + 0x10D4);
        if (!vis || IsBadReadPtr((void *)vis, 0x60)) continue;
        DWORD *visVtbl = *(DWORD **)vis;
        if (!visVtbl || IsBadReadPtr((void *)visVtbl, 0x60)) continue;
        float px = *(float *)(obj + 0x10D8);
        float py = *(float *)(obj + 0x10DC);
        float pz = *(float *)(obj + 0x10E0);
        float yaw = *(float *)(obj + 0x10E8);
        char timerBuf[256];
        { int zi; for (zi = 0; zi < 256; zi++) timerBuf[zi] = 0; }
        if (g_TimerInit) g_TimerInit(timerBuf);
        if (g_GfxScaleZ) ScaleZ_Native(timerBuf, 0.0f, 0);
        if (g_GfxScaleX) ScaleX_Native(timerBuf, 360.0f - yaw);
        if (g_GfxSetPosition) SetPos_Native(timerBuf, px, py, pz);
        {
            DWORD *ovt = *(DWORD **)obj;
            if (ovt && !IsBadReadPtr((void *)ovt, 0x160)) {
                void (__thiscall *fn58)(DWORD) = (void (__thiscall *)(DWORD))ovt[0x58];
                void (__thiscall *fn54)(DWORD, void *) = (void (__thiscall *)(DWORD, void *))ovt[0x54];
                if (fn58) fn58(obj);
                if (fn54) fn54(obj, timerBuf);
            }
        }
        if (g_TimerCleanup) g_TimerCleanup(timerBuf);
    }
#endif
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Swirl Zones (Dizzy / Master)
 * Proximity check → velocity scale + tar bubbles + mesh rotation
 * Replicates DizzyBoard_Update (0x41D510) / Master Board_Update (0x420DA0)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Tiny sin/cos (degrees) — no libm in this DLL. Taylor to x^9/x^8 after
 * range reduction; plenty for per-frame game angles. */
static float my_sin_deg(float deg) {
    float a = deg;
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    float x = a * 0.01745329252f;
    float x2 = x * x;
    return x * (1.0f - x2 * (0.16666667f - x2 * (0.00833333f - x2 * 0.00019841f)));
}
static float my_cos_deg(float deg) {
    return my_sin_deg(deg + 90.0f);
}

/* v1.1.0 rotation plumbing: arbitrary-axis rotation (Rodrigues).
 * Native ScaleX/Y/Z is world-axis only and its output depends on the
 * caller's stack frame (bridge carry v13.9 replaced it with manual math
 * for exactly this reason), so orientation composition is done here in
 * plain C. RotAboutAxis(v, ax, deg): rotate v in place about unit ax.
 * AxisVecFromEulerDeg: S1 (rx,ry,rz) degrees -> wheel local axle (0,1,0)
 * in world space, Euler order Z*Y*X (matches native Scale composition
 * order X then Y then Z read as column-vector application). Identity
 * (0,0,0) -> (0,1,0): today's Y-spin default, bit-for-bit. */
static void RotAboutAxis(float v[3], const float ax[3], float deg)
{
    float th = deg * 0.01745329252f;
    float c = my_cos_deg(deg), s = my_sin_deg(deg);
    float dot = ax[0]*v[0] + ax[1]*v[1] + ax[2]*v[2];
    float cx = ax[1]*v[2] - ax[2]*v[1];
    float cy = ax[2]*v[0] - ax[0]*v[2];
    float cz = ax[0]*v[1] - ax[1]*v[0];
    float k = dot * (1.0f - c);
    v[0] = v[0]*c + cx*s + ax[0]*k;
    v[1] = v[1]*c + cy*s + ax[1]*k;
    v[2] = v[2]*c + cz*s + ax[2]*k;
    (void)th;
}
static void AxisVecFromEulerDeg(float rx, float ry, float rz, float out[3])
{
    float v[3] = { 0.0f, 1.0f, 0.0f };
    static const float AX[3] = { 1.0f, 0.0f, 0.0f };
    static const float AY[3] = { 0.0f, 1.0f, 0.0f };
    static const float AZ[3] = { 0.0f, 0.0f, 1.0f };
    if (rx != 0.0f) RotAboutAxis(v, AX, rx);
    if (ry != 0.0f) RotAboutAxis(v, AY, ry);
    if (rz != 0.0f) RotAboutAxis(v, AZ, rz);
    out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
}
/* v1.1.0: Rbase(rx,ry,rz) rows (timer+4 layout) by rotating basis vectors.
 * Returns 0 for identity (caller keeps the native Scale path, bit-for-bit).
 * For tilted objects the caller then applies its spin about the axle and
 * writes SetPos AFTER the matrix (native order in rider blocks). */
static int Gm_ComposeBaseMatrix(float *m16, float rx, float ry, float rz)
{
    float e0[3] = {1,0,0}, e1[3] = {0,1,0}, e2[3] = {0,0,1};
    static const float AXx[3] = {1,0,0};
    static const float AYy[3] = {0,1,0};
    static const float AZz[3] = {0,0,1};
    if (rx==0.0f && ry==0.0f && rz==0.0f) return 0;
    if (rx!=0) { RotAboutAxis(e0,AXx,rx); RotAboutAxis(e1,AXx,rx); RotAboutAxis(e2,AXx,rx); }
    if (ry!=0) { RotAboutAxis(e0,AYy,ry); RotAboutAxis(e1,AYy,ry); RotAboutAxis(e2,AYy,ry); }
    if (rz!=0) { RotAboutAxis(e0,AZz,rz); RotAboutAxis(e1,AZz,rz); RotAboutAxis(e2,AZz,rz); }
    m16[0]=e0[0]; m16[1]=e1[0]; m16[2]=e2[0]; m16[3]=0.0f;
    m16[4]=e0[1]; m16[5]=e1[1]; m16[6]=e2[1]; m16[7]=0.0f;
    m16[8]=e0[2]; m16[9]=e1[2]; m16[10]=e2[2]; m16[11]=0.0f;
    m16[12]=0.0f; m16[13]=0.0f; m16[14]=0.0f; m16[15]=1.0f;
    return 1;
}
/* v1.1.0 manual wheel draw (tilted wheels only): compose Rbase*Rspin into
 * timer+4, SetPos, then vtbl[0x16] prelude + vtbl[0x15] draw on the render
 * obj — the exact call pair the swirl step3a path uses. Returns 1 if drawn.
 * Shared by the per-frame pump below and the secret pose (render 0x10E0). */
static int Gm_DrawWheelManual(void *renderObj, float angle, float px, float py, float pz,
                              float rx, float ry, float rz)
{
    char timerBuf[256];
    float axv[3];
    float *m;
    int zi;
    if (!renderObj || IsBadReadPtr(renderObj, 4)) return 0;
    if (!g_TimerInit || !g_TimerCleanup || !g_GfxSetPosition) return 0;
    for (zi = 0; zi < 256; zi++) timerBuf[zi] = 0;
    if (g_TimerInit) g_TimerInit(timerBuf);
    m = (float *)(timerBuf + 4);
    if (!Gm_ComposeBaseMatrix(m, rx, ry, rz)) return 0;
    AxisVecFromEulerDeg(rx, ry, rz, axv);
    { /* R = Rspin(axle,angle) * Rbase: rotate each COLUMN (basis images). */
      float c0[3] = { m[0], m[4], m[8] };
      float c1[3] = { m[1], m[5], m[9] };
      float c2[3] = { m[2], m[6], m[10] };
      RotAboutAxis(c0, axv, angle); RotAboutAxis(c1, axv, angle); RotAboutAxis(c2, axv, angle);
      m[0]=c0[0]; m[1]=c1[0]; m[2]=c2[0];
      m[4]=c0[1]; m[5]=c1[1]; m[6]=c2[1];
      m[8]=c0[2]; m[9]=c1[2]; m[10]=c2[2];
    }
    if (g_GfxSetPosition) SetPos_Native(timerBuf, px, py, pz);
    { DWORD *vtbl = *(DWORD **)renderObj;
      if (vtbl && !IsBadReadPtr(vtbl, 0x60)) {
          void (__thiscall *fn16)(DWORD) = (void (__thiscall*)(DWORD))vtbl[0x16];
          void (__thiscall *fn15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))vtbl[0x15];
          if (fn16) fn16((DWORD)renderObj);
          if (fn15) fn15((DWORD)renderObj, timerBuf);
      } }
    if (g_TimerCleanup) g_TimerCleanup(timerBuf);
    return 1;
}

/* (glue-weak diag counters retired 2026-11-07; block + increments removed) */

/* v1.1.0: secret pose pump. Native secret update (slot11 0x4371B0) spins
 * the brackets (0x1120/0x2C) and rewrites bracket world pos (0x1108) from
 * the composed timer each frame ONLY until the +0x1138 baked flag sets
 * (bake transform 0x43F2F0 then freezes world pos into 0x1108/0x14).
 * Tilted secrets (S1 euler != 0) need the manual pose every frame: the
 * bracket bake is world-axis (0x457CC0 only), so we draw the render
 * manually with Rbase*Rspin and skip the native slot11 (its bracket
 * rewrite would fight the manual pose). Identity secrets: untouched
 * (native path drives them via the 0x2578 racestate walk). */
void Feature_SecretPose(void *board, int level)
{
    void *ext = GetBoardExt(board);
    DWORD secObj;
    float srx, sry, srz;
    int idx, nd;
    (void)level;
    if (!ext) return;
    secObj = *(DWORD *)((char *)ext + UNI_SECRET_OBJ);
    srx = *(float *)((char *)ext + UNI_SECRET_ROT_X);
    sry = *(float *)((char *)ext + UNI_SECRET_ROT_Y);
    srz = *(float *)((char *)ext + UNI_SECRET_ROT_Z);
    if (!secObj && Gm_DrawerCount(ext, 16) == 0) return;
    if (srx==0.0f && sry==0.0f && srz==0.0f) {
        /* Singleton identity — but a later tilted drawer secret may exist
         * without a singleton; drawer pass below still runs. */
        if (Gm_DrawerCount(ext, 16) == 0) return;
    }
    if (*(BYTE*)((char*)board+0x874)) return; /* pause freeze, matches native */
    {
        float *pang = (float *)((char *)ext + UNI_SECRET_ANGLE);
        *pang += 0.5f;
    }
    /* Singleton (drawer 0) */
    if (secObj && !IsBadReadPtr((void *)secObj, 0x10EC) &&
        (srx!=0.0f || sry!=0.0f || srz!=0.0f)) {
        DWORD rend = *(DWORD *)((char *)secObj + 0x10E0);
        float px = *(float *)((char *)secObj + 0x10D4);
        float py = *(float *)((char *)secObj + 0x10D8);
        float pz = *(float *)((char *)secObj + 0x10DC);
        if (rend && Gm_DrawWheelManual((void *)rend,
                *(float *)((char *)ext + UNI_SECRET_ANGLE), px, py, pz, srx, sry, srz))
            *(int *)((char *)ext + UNI_SECRET_FLAG) = 1;
        /* Bracket bake is world-axis; bracket world pos (0x1108 base /
        * 0x1114 tip) stays at the axis-aligned values the slot11 wrote —
        * collision follows the brackets, so a tilted secret's trigger
        * volume is approximate (documented v1.1.0 limit; ball contact
        * uses the N:SECRET volume, not bracket distance). */
    }
    /* Drawers >=1 */
    nd = Gm_DrawerCount(ext, 16);
    for (idx = 1; idx < nd; idx++) {
        void *slot = Gm_DynSlotPtr(ext, 16, idx);
        float *w;
        DWORD o2, r2;
        float e0, e1, e2;
        if (!slot) continue;
        w = (float *)slot;
        e0 = w[6]; e1 = w[7]; e2 = w[8];
        if (e0==0.0f && e1==0.0f && e2==0.0f) continue; /* identity: native path */
        o2 = *(DWORD *)((char *)slot + 8);
        if (!o2 || IsBadReadPtr((void *)o2, 0x10EC)) continue;
        r2 = *(DWORD *)((char *)slot + 4);
        if (!r2) r2 = *(DWORD *)((char *)o2 + 0x10E0);
        w[10] += 0.5f;
        if (r2) Gm_DrawWheelManual((void *)r2, w[10], w[3], w[4], w[5], e0, e1, e2);
    }
}

/* v1.1.0: gluebie pose pump. Native slot11 (0x43ECC0) recomposes the
 * timer every frame (ScaleX(-0x10F0) + wave + SetPos home + ovt[0x54]
 * draw) and bakes the prox center from the composed timer. Tilted
 * gluebies (S1 euler stored by create) need Rbase folded in, so the
 * pump stands them down and reposes manually: same timer sequence with
 * the base builders folded in (GEAR order), prox center = home pos
 * (sphere check is orientation-free — center is the anchor).
 * Identity gluebies keep the native pump untouched. */
static void Feature_GluebiePose(void *board)
{
    DWORD *items;
    int ni, i;
    void *ext = GetBoardExt(board);
    if (!ext) return;
    if (*(BYTE*)((char*)board+0x874)) return; /* pause freeze, matches native */
    if (!g_TimerInit || !g_TimerCleanup || !g_GfxSetPosition) return;
    if (!g_AthenaListGetSize) return;
    ni = g_AthenaListGetSize((void *)((char *)board + UNI_OBJ_LIST));
    if (ni <= 0) return;
    items = *(DWORD **)((char *)board + UNI_OBJ_LIST + 0x40C);
    if (!items || IsBadReadPtr((void *)items, ni * 4)) return;
    for (i = 0; i < ni; i++) {
        DWORD obj = items[i];
        DWORD vt;
        float tr0, tr1, tr2;
        if (!obj || IsBadReadPtr((void *)obj, 0x110C)) continue;
        vt = *(DWORD *)obj;
        if (vt != 0x4D4F38) continue; /* gluebie class only */
        /* Euler source: obj tail slots (create-written) else ext mirror
         * (singleton). Drawer euler is authoritative when present. */
        tr0 = *(float *)((char *)obj + 0x10EC);
        tr1 = *(float *)((char *)obj + 0x10F0);
        tr2 = *(float *)((char *)obj + 0x10F4);
        if (tr0==0.0f && tr1==0.0f && tr2==0.0f) {
            /* Singleton fallback: obj is the mirrored singleton? */
            DWORD sg = *(DWORD *)((char *)ext + UNI_GLUEBIE_OBJ);
            if (sg != obj) continue;
            tr0 = *(float *)((char *)ext + UNI_GLUEBIE_ROT_X);
            tr1 = *(float *)((char *)ext + UNI_GLUEBIE_ROT_Y);
            tr2 = *(float *)((char *)ext + UNI_GLUEBIE_ROT_Z);
            if (tr0==0.0f && tr1==0.0f && tr2==0.0f) continue; /* identity: native pump */
        }
        {
            char tbuf[256];
            int tzi;
            float tang = tr1; /* door-style Y seed (create parity) */
            float *tm;
            float tnx, tny, tnz;
            for (tzi = 0; tzi < 256; tzi++) tbuf[tzi] = 0;
            if (g_TimerInit) g_TimerInit(tbuf);
            tm = (float *)(tbuf + 4);
            if (!Gm_ComposeBaseMatrix(tm, tr0, tr1, tr2)) continue;
            { float tax2[3] = {0,0,1};
              static const float AXg[3] = {1,0,0};
              static const float AYg[3] = {0,1,0};
              static const float AZg[3] = {0,0,1};
              float c0[3] = { tm[0], tm[4], tm[8] };
              float c1[3] = { tm[1], tm[5], tm[9] };
              float c2[3] = { tm[2], tm[6], tm[10] };
              if (tr0!=0.0f) RotAboutAxis(tax2, AXg, tr0);
              if (tr1!=0.0f) RotAboutAxis(tax2, AYg, tr1);
              if (tr2!=0.0f) RotAboutAxis(tax2, AZg, tr2);
              RotAboutAxis(c0, tax2, tang); RotAboutAxis(c1, tax2, tang); RotAboutAxis(c2, tax2, tang);
              tm[0]=c0[0]; tm[1]=c1[0]; tm[2]=c2[0];
              tm[4]=c0[1]; tm[5]=c1[1]; tm[6]=c2[1];
              tm[8]=c0[2]; tm[9]=c1[2]; tm[10]=c2[2]; }
            tnx = *(float *)((char *)obj + 0x10D4);
            tny = *(float *)((char *)obj + 0x10D8);
            tnz = *(float *)((char *)obj + 0x10DC);
            if (g_GfxSetPosition) SetPos_Native(tbuf, tnx, tny, tnz);
            { DWORD *ovt2 = *(DWORD **)obj;
              if (ovt2 && !IsBadReadPtr(ovt2, 0x60)) {
                  void (__thiscall *fn58g)(DWORD) = (void (__thiscall*)(DWORD))ovt2[0x16];
                  void (__thiscall *fn54g)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))ovt2[0x15];
                  if (fn58g) fn58g((DWORD)obj);
                  if (fn54g) fn54g((DWORD)obj, tbuf);
              } }
            if (g_TimerCleanup) g_TimerCleanup(tbuf);
            /* Prox center = home anchor (sphere check, orientation-free). */
            memcpy((char *)obj + 0x10E0, &tnx, 4);
            memcpy((char *)obj + 0x10E4, &tny, 4);
            memcpy((char *)obj + 0x10E8, &tnz, 4);
        }
    }
}

/* v1.1.0: turret pose pump. Stands slot11 is a bare ret (verified
 * 0x44ACB0) — the turret stands pose is baked at create via the
 * SetPosition+draw call, then drawn by the base render through
 * obj+0x434. Tilted turrets need a per-frame manual draw of the render
 * obj with Rbase (no spin); identity turrets keep the baked pose. */
void Feature_TurretPose(void *board)
{
    void *ext = GetBoardExt(board);
    DWORD rend;
    float trx, try_, trz;
    if (!ext) return;
    rend = *(DWORD *)((char *)ext + REND_TOWER_TURRET);
    if (!rend || IsBadReadPtr((void *)rend, 4)) return;
    trx = *(float *)((char *)ext + UNI_TURRET_ROT_X);
    try_ = *(float *)((char *)ext + UNI_TURRET_ROT_Y);
    trz = *(float *)((char *)ext + UNI_TURRET_ROT_Z);
    if (trx==0.0f && try_==0.0f && trz==0.0f) return; /* identity: baked pose */
    if (*(BYTE*)((char*)board+0x874)) return;
    { /* Per-instance manual draws: singleton (idx0 table) + drawers.
       * Drawer slots carry pos/euler; singleton pos comes from its
       * drawer-0 table (obj,x,y,z). Render obj is shared (REND_TOWER_*
       * holds the first render; drawer renders reuse it like windmill). */
      int nd = Gm_DrawerCount(ext, 10);
      int idx;
      for (idx = 0; idx < nd; idx++) {
          float e0, e1, e2, px, py, pz;
          if (idx == 0) {
              DWORD *t0 = (DWORD *)((char *)ext + 0xBEE0); /* GM_DYN_IDX0_BASE (gm_11; mirror) */
              px = ((float *)t0)[10 * 4 + 1];
              py = ((float *)t0)[10 * 4 + 2];
              pz = ((float *)t0)[10 * 4 + 3];
              e0 = trx; e1 = try_; e2 = trz;
          } else {
              void *slot = Gm_DynSlotPtr(ext, 10, idx);
              float *w;
              if (!slot) continue;
              w = (float *)slot;
              px = w[3]; py = w[4]; pz = w[5];
              e0 = w[6]; e1 = w[7]; e2 = w[8];
          }
          if (e0==0.0f && e1==0.0f && e2==0.0f) continue; /* identity: baked */
          { char tbuf4[256]; int tzi4;
            float *tm4;
            for (tzi4 = 0; tzi4 < 256; tzi4++) tbuf4[tzi4] = 0;
            if (g_TimerInit) g_TimerInit(tbuf4);
            tm4 = (float *)(tbuf4 + 4);
            if (Gm_ComposeBaseMatrix(tm4, e0, e1, e2)) {
                if (g_GfxSetPosition) SetPos_Native(tbuf4, px, py, pz);
                { DWORD *tvt4 = *(DWORD **)rend;
                  if (tvt4 && !IsBadReadPtr(tvt4, 0x60)) {
                      void (__thiscall *t16t)(DWORD) = (void (__thiscall*)(DWORD))tvt4[0x16];
                      void (__thiscall *t15t)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))tvt4[0x15];
                      if (t16t) t16t((DWORD)rend);
                      if (t15t) t15t((DWORD)rend, tbuf4);
                  } }
            }
            if (g_TimerCleanup) g_TimerCleanup(tbuf4);
          }
      }
    }
}

static void Feature_SwirlZones(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    if (!g_AthenaListGetIterator || !g_operatorNew) return;
    void* ext = GetBoardExt(board);
    /* Get-only (no resurrect): teardown frames must not rebind zombie ext. */
    if (!ext) return;

    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x600)) return;

    /* Unified lists live in ext — one address for every race. The old
     * _M aliases are #defined to the same offsets (lf_00_core.c), so no
     * content fork is needed here. */
    int tarListOfs = BRD_TARBUBBLE_LIST;
    // tarListOfs is a UNI offset >=0x6500 — use ext

    /* Tar-content slow zones: the zone registry is drawer-driven (legacy
     * singleton UNI_GLUEBIE_OBJ + type-3 drawers); walking drawers reads
     * identical fields on every board with no content fork. */

    /* Ambient-tarbubble gate (native Dizzy update head): spawn only when
     * size(board+0x362C) != 1 or the player ball's +0x14C flag is clear.
     * Tar-content-gated, no level check: the gate reads only when the
     * tar list is non-empty (harvested from TARBUBBLE S1s at load —
     * stock: Dizzy + Master), so contentless boards never touch the
     * native slot. Empty list => block below can't fire regardless. */
    DWORD *tarListGate = (DWORD *)((char *)ext + tarListOfs);
    int tarCountGate = 0;
    if (!IsBadReadPtr(tarListGate, 0x410)) {
        tarCountGate = *(int *)(tarListGate + 1);  /* count at +0x04 */
    }
    int ambientGate = 1;
    if (tarCountGate > 0 && g_AthenaListGetSize) {
        int sz362C = g_AthenaListGetSize((void *)((char *)board + 0x362C));
        int p1ball = *(int *)(app + 0x5DC);
        char b14c = (p1ball && !IsBadReadPtr((void *)p1ball, 0x150)) ? *(char *)(p1ball + 0x14C) : 0;
        ambientGate = (sz362C != 1) || (b14c == 0);
    }


    /* TarBubble particle creation — replicates original DizzyBoard_Update.
     * RNG returns 10 (1 in 20 chance per frame) → create a tarbubble particle.
     * FUN_0044fa90 picks a random entry from the tarbubble list and reads
     * entry+0x04/0x08/0x0C as X/Y/Z floats. S1 ref points have this layout.
     * The particle is appended to UNI_PARTICLE_LIST for rendering. */
    static int swirlDbg = 0;
    if (swirlDbg < 3) DebugLog("  [swirl] step1: tarbubble check");
    if (ambientGate && g_CreateTarBubble && g_AthenaListAppend && g_operatorNew && g_RNG) {
        DWORD *tarList = (DWORD *)((char *)ext + tarListOfs);
        int tarCount = 0;
        if (!IsBadReadPtr(tarList, 0x410)) {
            tarCount = *(int *)(tarList + 1);  /* count at +0x04 */
        }
        if (swirlDbg < 3) {
            char dbg[128];
            wsprintfA(dbg, "  [swirl] step1: tarCount=%d tarListOfs=0x%X", tarCount, tarListOfs);
            DebugLog(dbg);
        }
        if (tarCount > 0) {
            int rngResult = -1;
            if (g_RNG) {
                rngResult = RNG_call((void *)0x4F7360, 0, 0x14, 0);
                if (swirlDbg < 3) {
                    char dbg2[128];
                    wsprintfA(dbg2, "  [swirl] step1: rngResult=%d (need 10)", rngResult);
                    DebugLog(dbg2);
                }
                if (rngResult == 10) {
                    void *tar = g_operatorNew(0x1C);
                    if (tar) {
                        if (swirlDbg < 3) DebugLog("  [swirl] step1: calling CreateTarBubble");
                        if (g_CreateTarBubble) g_CreateTarBubble(tar, app, (int)((char *)ext + tarListOfs));
                        if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_PARTICLE_LIST), (int)tar);
                        if (swirlDbg < 3) DebugLog("  [swirl] step1: CreateTarBubble done");
                    }
                }
            }
        }
    }
    if (swirlDbg < 3) DebugLog("  [swirl] step1 done");

    /* Swirl zone processing: iterate ball list, check proximity to swirl zones
     * Ball list at board+0x29D4 (AthenaList), array at board+0x2DE0 */
    if (swirlDbg < 3) DebugLog("  [swirl] step2: ball list iteration");
    if (swirlDbg < 3) DebugLog("  [swirl] step2a: get ball iterator");
    int ballIter = g_AthenaListGetIterator((void *)((char *)board + UNI_BALL_LIST));
    if (swirlDbg < 3) DebugLog("  [swirl] step2a done");
    *(int *)((char *)board + UNI_BALL_ITER + ballIter * 4) = 0;
    if (swirlDbg < 3) DebugLog("  [swirl] step2b: read ball count");
    int ballCount = *(int *)((char *)board + UNI_BALL_COUNT);
    if (swirlDbg < 3) DebugLog("  [swirl] step2b done");
    int ballIdx = 0;
    if (ballCount > 0) {
        if (swirlDbg < 3) DebugLog("  [swirl] step2c: read ball array");
        DWORD ballArrayPtr = *(DWORD *)((char *)board + UNI_BALL_ARRAY);
        if (ballArrayPtr && !IsBadReadPtr((void *)ballArrayPtr, 4)) {
            ballIdx = *(int *)ballArrayPtr;
            *(int *)((char *)board + UNI_BALL_ITER + ballIter * 4) = 1;
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step2c done");
    }

    /* Zone registry: legacy singleton (drawer 0, UNI_GLUEBIE_OBJ) +
     * type-3 gluebie drawers (dynamic loader registry). Every gluebie on
     * every board holds a drawer with its obj pointer (create-time,
     * unconditional) — the same objects the native board+0x4378 list
     * holds on Dizzy, so walking drawers reads identical fields with no
     * level check. (Old native/ext fork removed 2026-11-26.) */
    int zones[1025]; /* v39: was 65 (cabinet no longer caps at 64) */
    int zoneCount = 0;
    {
        int gz0 = *(int *)((char *)ext + UNI_GLUEBIE_OBJ);
        if (gz0 && !IsBadReadPtr((void *)gz0, 0x1108) && zoneCount < 1025)
            zones[zoneCount++] = gz0;
    }
    {
        int zd = Gm_DrawerCount(ext, 3);
        int zi;
        for (zi = 1; zi < zd && zoneCount < 1025; zi++) {
            void *slot = Gm_DynSlotPtr(ext, 3, zi);
            int zo = (slot && !IsBadReadPtr(slot, 16)) ? *(int *)((char *)slot + 8) : 0;
            if (zo && !IsBadReadPtr((void *)zo, 0x1108))
                zones[zoneCount++] = zo;
        }
    }

    /* NATIVE PARITY (Dizzy 0x41D510 lines 92-107): clear every zone's +0x1104
     * at frame start, before the ball loop sets the hit ones. LFL set 1 on
     * hit but never cleared — first touch froze that gluebie's anim forever
     * (native gluebie update reads the flag for its motion branch). */
    {
        int k;
        for (k = 0; k < zoneCount; k++) {
            int z = zones[k];
            if (z && !IsBadReadPtr((void *)z, 0x1108))
                *(BYTE *)((char *)z + 0x1104) = 0;
        }
    }

    while (ballIdx) {
        /* Skip balls in tar (ball+0x2CC != 0) — they get sinking logic */
        char inTar = *(char *)(ballIdx + BALL_IN_TAR_OFS);
        if (!inTar) {
            /* Per-ball hit flag (native ball+0x2BC: set when any zone hits
             * this frame, cleared otherwise — gates the contact sound). */
            int anyHit = 0;
            /* Check proximity to each swirl zone (drawer registry) */
            int zonePos = 0;
            int zoneIdx = (zoneCount > 0) ? zones[0] : 0;

            while (zoneIdx) {
                if (*(int *)(ballIdx + 0x18) >= 0) {
                    float ballX = *(float *)(ballIdx + BALL_POS_X_OFS);
                    float ballY = *(float *)(ballIdx + BALL_POS_Y_OFS);
                    float ballZ = *(float *)(ballIdx + BALL_POS_Z_OFS);
                    float zoneX, zoneY, zoneZ;
                    /* CENTER = LIVE POS (Dizzy 0x41D820-862: native reads
                     * obj+0x10E0/4/8 as the zone center). +0x10D4/8/C is the
                     * static S1 home. The gluebie update (0x43ECC0) zeroes
                     * +0x10E0 then recomputes it via Matrix_TransformVec3
                     * (0x401D60) from the anchor — so live == home value;
                     * reading either gives the same field. Keep the live read
                     * (native-exact) with a home fallback for the zero phase.
                     * NOTE 2026-11-04: verified live==home, so this branch is
                     * NOT the weak-slow cause — fields were already at the
                     * visuals (user log: 12 clean HITs). Cause hunt moved to
                     * scale-rate/persistence diag (g_scaledFrames). */
                    /* Live pos with S1-home fallback for the unposed first
                     * frame (native Dizzy form, valid on every board). */
                    {
                        float lx = *(float *)(zoneIdx + 0x10E0);
                        float ly = *(float *)(zoneIdx + 0x10E4);
                        float lz = *(float *)(zoneIdx + 0x10E8);
                        if (lx == 0.0f && ly == 0.0f && lz == 0.0f) {
                            zoneX = *(float *)(zoneIdx + 0x10D4);
                            zoneY = *(float *)(zoneIdx + 0x10D8);
                            zoneZ = *(float *)(zoneIdx + 0x10DC);
                        } else { zoneX = lx; zoneY = ly; zoneZ = lz; }
                    }
                    float radius = *(float *)(zoneIdx + 0x1100) * 60.0f;

                    float dx = zoneX - ballX;
                    float dy = zoneY - ballY;
                    float dz = zoneZ - ballZ;
                    float distSq = dx*dx + dy*dy + dz*dz;

                    if (distSq < radius * radius) {
                        /* Zone hit — mark ball +0x2BC and zone +0x1104
                         * (native: contact sound + particles fire once). */
                        anyHit = 1;
                        *(BYTE *)((char *)zoneIdx + 0x1104) = 1;
                        /* Scale ball velocity */
                        DWORD phys = *(DWORD *)(ballIdx + BALL_PHYS_PTR_OFS);
                        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                            float vx = *(float *)(phys + BALL_PHYS_VEL_X);
                            float vy = *(float *)(phys + BALL_PHYS_VEL_Y);
                            float vz = *(float *)(phys + BALL_PHYS_VEL_Z);
                            float speedSq = vx*vx + vy*vy + vz*vz;
                            float speed = 0.0f;
                            if (speedSq > 0.0f) speed = sqrtf(speedSq);
                            if (speed > 0.0f) {
                                float scale = (speed * 0.95f) / speed;
                                vx *= scale; vy *= scale; vz *= scale;
                                *(float *)(phys + BALL_PHYS_VEL_X) = vx;
                                *(float *)(phys + BALL_PHYS_VEL_Y) = vy;
                                *(float *)(phys + BALL_PHYS_VEL_Z) = vz;
                            }
                            /* Play sound + spawn particles on first contact */
                            if (!*(char *)(ballIdx + BALL_TAR_SOUND_FLAG)) {
                                if (g_SoundPlay3D) {
                                    DWORD snd = *(DWORD *)(app + APP_SOUNDFX_484);
                                    if (snd)
                                        g_SoundPlay3D((void *)snd, ballX, ballY, ballZ, 1.0f);
                                }
                                /* Spawn 3 particles */
                                int p;
                                for (p = 0; p < 3 && g_operatorNew && g_AthenaListAppend; p++) {
                                    float *part = (float *)g_operatorNew(0x14);
                                    if (part) {
                                        /* Native particle init: dword[3]=6 (bits of
                                         * 8.407791e-45, NOT 1), byte+16=0. */
                                        ((int *)part)[3] = 6;
                                        *(char *)((char *)part + 16) = 0;
                                        /* Random direction (normalized) */
                                        if (g_RNG) {
                                            part[0] = (float)RNG_call((void *)0x4F7360, 0, 100, 1);
                                            part[1] = (float)RNG_call((void *)0x4F7360, 0, 100, 1);
                                            part[2] = (float)RNG_call((void *)0x4F7360, 0, 100, 1);
                                            float lenSq = part[0]*part[0] + part[1]*part[1] + part[2]*part[2];
                                            if (lenSq > 0.0f) {
                                                float len = sqrtf(lenSq);
                                                float s = 1.0f / len;
                                                part[0] *= s; part[1] *= s; part[2] *= s;
                                            }
                                        }
                                        int particleListSize = g_AthenaListGetSize(
                                            (void *)(ballIdx + 0x810));
                                        if (particleListSize < 30) {
                                            g_AthenaListAppend(
                                                (void *)(ballIdx + 0x810), (int)part);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                zonePos++;
                if (zonePos >= zoneCount) break;
                zoneIdx = zones[zonePos];
            }
            /* Native ball+0x2BC write: 1 when any zone hit this frame, else 0. */
            *(BYTE *)((char *)ballIdx + BALL_TAR_SOUND_FLAG) = (BYTE)anyHit;
        } else {
            /* Ball is in tar — sink and potentially remove */
            *(float *)(ballIdx + BALL_POS_Y_OFS) -= 0.25f;
            /* Splash particle */
            if (g_CreateSplashParticle && g_AthenaListAppend && g_RNG) {
                int rng1 = RNG_call((void *)0x4F7360, 0, 0xF, 0);
                if (rng1 == 1) {
                    float rx = (float)RNG_call((void *)0x4F7360, 0, 100, 1);
                    float rz = (float)RNG_call((void *)0x4F7360, 0, 100, 1);
                    float lenSq = rx*rx + rz*rz;
                    float len = (lenSq > 0.0f) ? sqrtf(lenSq) : 0.0f;
                    float scale = (len > 0.0f) ?
                        (10.0f + *(float *)(ballIdx + 0x284)) / len : 0.0f;
                    rx *= scale; rz *= scale;
                    void *splash = g_operatorNew(0x1C);
                    if (splash) {
                        g_CreateSplashParticle(splash, app,
                            rz + *(float *)(ballIdx + BALL_POS_X_OFS),
                            *(DWORD *)(ballIdx + 0x2D0),
                            rx + *(float *)(ballIdx + BALL_POS_Z_OFS));
                        if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_PARTICLE_LIST), (int)splash);
                    }
                }
            }
            /* Remove ball if below threshold */
            float threshold = *(float *)(ballIdx + 0x2D0) -
                *(float *)(ballIdx + 0x284) * 2.5f;
            if (*(float *)(ballIdx + BALL_POS_Y_OFS) < threshold) {
                if (g_RemoveBall) g_RemoveBall(ballIdx);
            }
        }
        int nextBall = *(int *)((char *)board + UNI_BALL_ITER + ballIter * 4);
        if (*(int *)((char *)board + UNI_BALL_COUNT) <= nextBall) break;
        DWORD ballArr = *(DWORD *)((char *)board + UNI_BALL_ARRAY);
        if (!ballArr || IsBadReadPtr((void *)ballArr, (nextBall + 1) * 4)) break;
        ballIdx = *(int *)(ballArr + nextBall * 4);
        *(int *)((char *)board + UNI_BALL_ITER + ballIter * 4) = nextBall + 1;
    }
    if (swirlDbg < 3) DebugLog("  [swirl] step2 done");
    /* Swirl mesh rotation — shared path, runs wherever swirl data exists */
    if (swirlDbg < 3) DebugLog("  [swirl] step3: mesh rotation");
    if (g_TimerInit && g_TimerCleanup && g_GfxScaleY &&
        g_GfxSetPosition && g_Matrix44Zero && app) {
        void *gfx = *(void **)(app + 0x174);
        if (gfx) {
        char timerBuf[256];
        if (g_TimerInit) g_TimerInit(timerBuf);

        /* Primary swirl mesh rotation — compose into timerBuf (drawn below),
         * never the persistent gfx object (same class as bridge/windmill). */
        if (swirlDbg < 3) DebugLog("  [swirl] step3a: primary mesh rotation");
        /* Angle lives in ext on every board (drawer model, seeded from
         * S1 at create). Native slots retired Phase B (Dizzy-verified). */
        float *pAngW = (float *)((char *)ext + OFF_SWIRL_ANGLE1);
        float angle1 = *pAngW - 0.5f;
        *(float*)((char*)ext + OFF_SWIRL_SPEED)=0.5f; *pAngW=angle1;
        if (swirlDbg < 3) DebugLog("  [swirl] step3a: calling Matrix44Zero");
        if (g_Matrix44Zero) g_Matrix44Zero((int *)timerBuf);

        if (swirlDbg < 3) DebugLog("  [swirl] step3a: calling GfxScaleY");
        {
            float rx = *(float*)((char*)ext + OFF_WATER_ROT_X);
            float ry = *(float*)((char*)ext + OFF_WATER_ROT_Y);
            float rz = *(float*)((char*)ext + OFF_WATER_ROT_Z);
            /* v1.1.0: tilted wheels compose Rbase*Rspin via the shared
             * helper (single implementation, see Gm_ComposeBaseMatrix);
             * identity rot takes the exact pre-1.1 ScaleY path. */
            float *m = (float *)(timerBuf + 4);
            if (Gm_ComposeBaseMatrix(m, rx, ry, rz)) {
                float axv[3];
                AxisVecFromEulerDeg(rx, ry, rz, axv);
                { float c0[3] = { m[0], m[4], m[8] };
                  float c1[3] = { m[1], m[5], m[9] };
                  float c2[3] = { m[2], m[6], m[10] };
                  RotAboutAxis(c0, axv, angle1); RotAboutAxis(c1, axv, angle1); RotAboutAxis(c2, axv, angle1);
                  m[0]=c0[0]; m[1]=c1[0]; m[2]=c2[0];
                  m[4]=c0[1]; m[5]=c1[1]; m[6]=c2[1];
                  m[8]=c0[2]; m[9]=c1[2]; m[10]=c2[2]; }
            } else ScaleY_Native(timerBuf, angle1);
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step3a: calling GfxSetPosition");
        if (g_GfxSetPosition) SetPos_Native(timerBuf, *(float*)((char*)ext + OFF_WHEEL_EMBED_X), *(float*)((char*)ext + OFF_WHEEL_EMBED_Y), *(float*)((char*)ext + OFF_WHEEL_EMBED_Z));
        if (swirlDbg < 3) DebugLog("  [swirl] step3a: Gfx calls done, calling render");
        // Re-enabled after ext-heap fix — heap overflow was corrupting spatial tree at +0x18
        {
            /* Draw the ext-seeded mesh (create mirrors S1 mesh/pos into
             * ext on every board); native slots stay fresh via the mirrors
             * in create + the angle mirror above. */
            DWORD drawObj = *(DWORD*)((char*)ext + UNI_MESH_1);
            /* Native wheel center for sound below. */
            float wcx = *(float*)((char*)ext + OFF_WHEEL_EMBED_X);
            float wcy = *(float*)((char*)ext + OFF_WHEEL_EMBED_Y);
            float wcz = *(float*)((char*)ext + OFF_WHEEL_EMBED_Z);
            /* Wheel creak (native block 3 tail): distance attenuation at the
             * wheel center, played through the ctor-grabbed channel +0x4BDC.
             * Presence-gated on the channel itself (wherever a waterwheel
             * was built and grabbed one) — not on Dizzy content. */
            if (g_SoundCalcDistAtten && g_SoundPlay3DAtPos) {
                float atten = g_SoundCalcDistAtten(*(int *)(app + 0x178), wcx, wcy, wcz);
                int wch = BoardHasOffset(board, 0x4BDC, 4) ? *(int *)((char *)board + 0x4BDC) : 0;
                /* Channel-identity guard: native 458EE0 derefs chan+8
                 * (device, must be app+0x490) and chan+4 (sound obj whose
                 * vtbl+0x3C it calls) unguarded. Stale/reused board slots
                 * hold float-bit garbage here (Megamix crash: chan+4 was
                 * 0x42BC0C8E float bits). Require the exact device pointer
                 * and an exe-range sound vtable slot before calling. */
                if (wch && !IsBadReadPtr((void *)wch, 0xC) &&
                    *(int *)((char *)wch + 8) == *(int *)(app + 0x490) &&
                    *(int *)((char *)wch + 4) && !IsBadReadPtr((void *)*(int *)((char *)wch + 4), 4)) {
                    int svt = *(int *)*(int *)((char *)wch + 4);
                    if (svt >= 0x400000 && svt < 0x500000 && !IsBadReadPtr((void *)(svt + 0x3C), 4)) {
                        int fn = *(int *)(svt + 0x3C);
                        if (fn >= 0x401000 && fn < 0x4D0000)
                            g_SoundPlay3DAtPos(wch, atten);
                    }
                }
            }
            DWORD waterRender = drawObj;
            if (waterRender && !IsBadReadPtr((void*)waterRender, 4)) {
                DWORD *vtbl = *(DWORD**)waterRender;
                if (vtbl && !IsBadReadPtr(vtbl, 0x60)) {
                    void (__thiscall *fn16)(DWORD) = (void (__thiscall*)(DWORD))vtbl[0x16];
                    void (__thiscall *fn15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))vtbl[0x15];
                    if (fn16) fn16(waterRender);
                    if (fn15) fn15(waterRender, timerBuf);
                }
            }
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step3a done");

        if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
        DebugLog("  [swirl] step3a done (full)");
        /* Global Mod multi-wheel: drawers #1+ spin at their own S1 positions
         * (Dizzy-native path above owns drawer 0 via board slots; custom
         * levels with 2+ WATERWHEEL S1s get extra spinning wheels here). */
        {
            int *dc = Gm_DynCounts(ext);
            int nw = dc ? dc[1] : 0;
            if (nw > 1 && g_TimerInit && g_TimerCleanup && g_GfxScaleY &&
                g_GfxSetPosition && g_Matrix44Zero && app) {
                void *gfxM = *(void **)(app + 0x174);
                if (gfxM) {
                    int wi;
                    DWORD sharedMesh = *(DWORD*)((char*)ext + UNI_MESH_1);
                    for (wi = 1; wi < nw; wi++) /* v39: no 64 clamp */ {
                        void *slot = Gm_DynSlotPtr(ext, 1, wi);
                        char mtimer[256];
                        float ang;
                        float px, py, pz, brx, bry, brz;
                        if (!slot) continue;
                        if (((DWORD *)slot)[2]==0) {
                            /* First frame: adopt create-time obj if list has it.
                             * Wheel instances are native-driven; drawer obj may
                             * be 0 when create ran before native build. */
                        }
                        ang = ((float *)slot)[10] - 0.5f;
                        ((float *)slot)[10] = ang;
                        px = ((float *)slot)[3]; py = ((float *)slot)[4]; pz = ((float *)slot)[5];
                        brx = ((float *)slot)[6]; bry = ((float *)slot)[7]; brz = ((float *)slot)[8];
                        if (g_TimerInit) g_TimerInit(mtimer);
                        if (g_Matrix44Zero) g_Matrix44Zero((int *)mtimer);
                        /* v1.1.0: shared compose helper; identity ScaleY. */
                        { float *m2 = (float *)(mtimer + 4);
                          if (Gm_ComposeBaseMatrix(m2, brx, bry, brz)) {
                              float axv2[3];
                              AxisVecFromEulerDeg(brx, bry, brz, axv2);
                              { float c0[3] = { m2[0], m2[4], m2[8] };
                                float c1[3] = { m2[1], m2[5], m2[9] };
                                float c2[3] = { m2[2], m2[6], m2[10] };
                                RotAboutAxis(c0, axv2, ang); RotAboutAxis(c1, axv2, ang); RotAboutAxis(c2, axv2, ang);
                                m2[0]=c0[0]; m2[1]=c1[0]; m2[2]=c2[0];
                                m2[4]=c0[1]; m2[5]=c1[1]; m2[6]=c2[1];
                                m2[8]=c0[2]; m2[9]=c1[2]; m2[10]=c2[2]; }
                          } else ScaleY_Native(mtimer, ang);
                        }
                        if (g_GfxSetPosition) SetPos_Native(mtimer, px, py, pz);
                        if (sharedMesh && !IsBadReadPtr((void*)sharedMesh, 4)) {
                            DWORD *vt = *(DWORD**)sharedMesh;
                            if (vt && !IsBadReadPtr(vt, 0x60)) {
                                void (__thiscall *f16)(DWORD) = (void (__thiscall*)(DWORD))vt[0x16];
                                void (__thiscall *f15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))vt[0x15];
                                if (f16) f16(sharedMesh);
                                if (f15) f15(sharedMesh, mtimer);
                            }
                        }
                        if (g_TimerCleanup) g_TimerCleanup(mtimer);
                    }
                    { char mdbg[96]; wsprintfA(mdbg, "  [swirl] multi-wheel drawers=%d done", nw-1); DebugLog(mdbg); }
                }
            }
        }
    }

    /* Secondary swirl mesh rotation (Gfx_ScaleX) — shared path */
    if (g_TimerInit && g_TimerCleanup && g_GfxScaleX &&
        g_GfxSetPosition && g_Matrix44Zero && app) {
        void *gfx = *(void **)(app + 0x174);
        if (gfx) {
        if (swirlDbg < 3) DebugLog("  [swirl] step3b: secondary mesh rotation");
        char timerBuf[256];
        if (g_TimerInit) g_TimerInit(timerBuf);

        float swirlSpeed = (*(int *)(app + APP_DIFFICULTY) == 0) ? 0.25f : 0.5f;
        /* Angle lives in ext on every board (native slots retired). */
        float *pAngS = (float *)((char *)ext + OFF_SWIRL_ANGLE2);
        *pAngS = *pAngS + swirlSpeed;
        if (swirlDbg < 3) DebugLog("  [swirl] step3b: calling Matrix44Zero");
        if (g_Matrix44Zero) g_Matrix44Zero((int *)timerBuf);
        if (swirlDbg < 3) DebugLog("  [swirl] step3b: calling GfxScaleX");
        /* v1.1.0: tilted swirl composes Rbase*Rspin through the native
         * builders (GEAR-exact order BuildZ,BuildX,BuildY = Rz*Rx*Ry);
         * identity keeps ScaleX. Axle for the spin is Rbase*localX. */
        { float srx = *(float *)((char *)ext + UNI_SWIRL_ROT_X);
          float sry = *(float *)((char *)ext + UNI_SWIRL_ROT_Y);
          float srz = *(float *)((char *)ext + UNI_SWIRL_ROT_Z);
          if ((srx!=0.0f || sry!=0.0f || srz!=0.0f) && g_GfxScaleBuildX && g_GfxScaleBuildY && g_GfxScaleBuildZ) {
              if (srz!=0.0f) g_GfxScaleBuildZ(timerBuf, srz);
              if (srx!=0.0f) g_GfxScaleBuildX(timerBuf, srx);
              if (sry!=0.0f) g_GfxScaleBuildY(timerBuf, sry);
              { float axv[3] = {1,0,0};
                static const float AXs[3] = {1,0,0};
                static const float AYs[3] = {0,1,0};
                static const float AZs[3] = {0,0,1};
                if (srx!=0.0f) RotAboutAxis(axv, AXs, srx);
                if (sry!=0.0f) RotAboutAxis(axv, AYs, sry);
                if (srz!=0.0f) RotAboutAxis(axv, AZs, srz);
                { float *mS = (float *)(timerBuf + 4);
                  float c0[3] = { mS[0], mS[4], mS[8] };
                  float c1[3] = { mS[1], mS[5], mS[9] };
                  float c2[3] = { mS[2], mS[6], mS[10] };
                  RotAboutAxis(c0, axv, *pAngS); RotAboutAxis(c1, axv, *pAngS); RotAboutAxis(c2, axv, *pAngS);
                  mS[0]=c0[0]; mS[1]=c1[0]; mS[2]=c2[0];
                  mS[4]=c0[1]; mS[5]=c1[1]; mS[6]=c2[1];
                  mS[8]=c0[2]; mS[9]=c1[2]; mS[10]=c2[2]; }
              }
          } else if (g_GfxScaleX) ScaleX_Native(timerBuf, *pAngS);
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step3b: calling GfxSetPosition");
        SetPos_Native(timerBuf,
            *(float *)((char *)ext + OFF_SWIRL_POS_X),
            *(float *)((char *)ext + OFF_SWIRL_POS_Y),
            *(float *)((char *)ext + OFF_SWIRL_POS_Z));
        if (swirlDbg < 3) DebugLog("  [swirl] step3b: Gfx calls done, calling render");
        /* (glass-board fn15 skip removed: it also killed rider carry
         * below via early return — draw skip only, fall through.) */
        {
            /* Draw the ext-seeded swirl mesh (see step3a). */
            DWORD drawS = *(DWORD*)((char*)ext + UNI_MESH_7);
            DWORD swirlRender = drawS;
            if (swirlRender && !IsBadReadPtr((void*)swirlRender, 4)) {
                DWORD *vtbl = *(DWORD**)swirlRender;
                if (vtbl && !IsBadReadPtr(vtbl, 0x60)) {
                    void (__thiscall *fn16)(DWORD) = (void (__thiscall*)(DWORD))vtbl[0x16];
                    void (__thiscall *fn15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))vtbl[0x15];
                    if (fn16) fn16(swirlRender);
                    if (fn15) fn15(swirlRender, timerBuf);
                }
            }
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step3b done");

        if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
        if (swirlDbg < 3) DebugLog("  [swirl] step3b done");
        /* Global Mod: secondary-swirl drawers #1+ (own pos + angle each). */
        {
            int ns = Gm_DrawerCount(ext, 2);
            if (ns > 1 && g_GfxScaleX && app) {
                void *gfxS = *(void **)(app + 0x174);
                if (gfxS && !IsBadReadPtr(gfxS, 4)) {
                    int wi;
                    float sspd = (*(int *)(app + APP_DIFFICULTY) == 0) ? 0.25f : 0.5f;
                    DWORD sDraw = *(DWORD*)((char*)ext + UNI_MESH_7);
                    for (wi = 1; wi < ns; wi++) /* v39: no 64 clamp */ {
                        void *slot = Gm_DynSlotPtr(ext, 2, wi);
                        char st[256];
                        float *w;
                        if (!slot) continue;
                        w = (float *)slot;
                        w[10] += sspd;
                        if (g_TimerInit) g_TimerInit(st);
                        if (g_Matrix44Zero) g_Matrix44Zero((int *)st);
                        /* v1.1.0: tilted drawer swirls compose like the
                         * singleton; identity keeps ScaleX. */
                        { float srx2 = w[6], sry2 = w[7], srz2 = w[8];
                          if ((srx2!=0.0f || sry2!=0.0f || srz2!=0.0f) && g_GfxScaleBuildX && g_GfxScaleBuildY && g_GfxScaleBuildZ) {
                              if (srz2!=0.0f) g_GfxScaleBuildZ(st, srz2);
                              if (srx2!=0.0f) g_GfxScaleBuildX(st, srx2);
                              if (sry2!=0.0f) g_GfxScaleBuildY(st, sry2);
                              { float axv[3] = {1,0,0};
                                static const float AXs2[3] = {1,0,0};
                                static const float AYs2[3] = {0,1,0};
                                static const float AZs2[3] = {0,0,1};
                                if (srx2!=0.0f) RotAboutAxis(axv, AXs2, srx2);
                                if (sry2!=0.0f) RotAboutAxis(axv, AYs2, sry2);
                                if (srz2!=0.0f) RotAboutAxis(axv, AZs2, srz2);
                                { float *mS = (float *)(st + 4);
                                  float c0[3] = { mS[0], mS[4], mS[8] };
                                  float c1[3] = { mS[1], mS[5], mS[9] };
                                  float c2[3] = { mS[2], mS[6], mS[10] };
                                  RotAboutAxis(c0, axv, w[10]); RotAboutAxis(c1, axv, w[10]); RotAboutAxis(c2, axv, w[10]);
                                  mS[0]=c0[0]; mS[1]=c1[0]; mS[2]=c2[0];
                                  mS[4]=c0[1]; mS[5]=c1[1]; mS[6]=c2[1];
                                  mS[8]=c0[2]; mS[9]=c1[2]; mS[10]=c2[2]; }
                              }
                          } else if (g_GfxScaleX) ScaleX_Native(st, w[10]);
                        }
                        if (g_GfxSetPosition) SetPos_Native(st, w[3], w[4], w[5]);
                        if (sDraw && !IsBadReadPtr((void*)sDraw, 4)) {
                            DWORD *vt = *(DWORD**)sDraw;
                            if (vt && !IsBadReadPtr(vt, 0x60)) {
                                void (__thiscall *f16)(DWORD) = (void (__thiscall*)(DWORD))vt[0x16];
                                void (__thiscall *f15)(DWORD, void*) = (void (__thiscall*)(DWORD,void*))vt[0x15];
                                if (f16) f16(sDraw);
                                if (f15) f15(sDraw, st);
                            }
                        }
                        if (g_TimerCleanup) g_TimerCleanup(st);
                    }
                    if (swirlDbg < 3) DebugLog("  [swirl] step3b-multi done");
                }
            }
        }
    }
    /* Rider carry (drawer-driven, every board): the ball's center-relative
     * offset is rotated kinematically (native Dizzy blocks 4/5 constants).
     * Natively, Ball_Update (0x4061B5) zeroes the +0x778 flag block every
     * frame and the touch handlers re-set it only while touching, so the
     * carry lasts exactly as long as the touch lasts. Drive it from the
     * exact touched wheel/swirl when known (v1.1.2+ identity slot, below),
     * else nearest center — either way within the 500u gate; no candidate
     * in range clears the mark instead of leaving a stale carry armed. */
    if (Gm_DrawerCount(ext, 1) > 0 || Gm_DrawerCount(ext, 2) > 0) {
        int ci = g_AthenaListGetIterator((void *)((char *)board + UNI_BALL_LIST));
        *(int *)((char *)board + UNI_BALL_ITER + ci * 4) = 0;
        int cn = *(int *)((char *)board + UNI_BALL_COUNT);
        DWORD carr = 0;
        if (cn > 0) {
            DWORD ca = *(DWORD *)((char *)board + UNI_BALL_ARRAY);
            if (ca && !IsBadReadPtr((void *)ca, 4)) {
                carr = *(int *)ca;
                *(int *)((char *)board + UNI_BALL_ITER + ci * 4) = 1;
            }
        }
        while (carr) {
            int hasW = *(char *)(carr + 0x778);
            int hasS = *(char *)(carr + 0x779);
            char inTar = *(char *)(carr + BALL_IN_TAR_OFS);
            if ((hasW || (hasS && !inTar))) {
                float bx = *(float *)(carr + BALL_POS_X_OFS);
                float by = *(float *)(carr + BALL_POS_Y_OFS);
                float bz = *(float *)(carr + BALL_POS_Z_OFS);
                /* nearest wheel drawer (0 = singleton ext pos) */
                float nwx = 0, nwy = 0, nwz = 0; float nwd = 1e30f; int wfound = 0;
                float nwr0 = 0.0f, nwr1 = 0.0f, nwr2 = 0.0f; /* nearest wheel S1 euler (v1.1.0) */
                /* nearest swirl drawer (0 = singleton ext pos) */
                float nsx = 0, nsy = 0, nsz = 0; float nsd = 1e30f; int sfound = 0;
                float nsr0 = 0.0f, nsr1 = 0.0f, nsr2 = 0.0f; /* nearest swirl S1 euler (v1.1.0) */
                { int nwt = Gm_DrawerCount(ext, 1);
                  if (nwt > 0 && hasW) {
                      float cx = *(float*)((char*)ext + OFF_WHEEL_EMBED_X);
                      float cy = *(float*)((char*)ext + OFF_WHEEL_EMBED_Y);
                      float cz = *(float*)((char*)ext + OFF_WHEEL_EMBED_Z);
                      { float dx = bx - cx, dy = by - cy, dz = bz - cz;
                        float d2 = dx*dx + dy*dy + dz*dz;
                        if (d2 < nwd) { nwd = d2; nwx = cx; nwy = cy; nwz = cz; wfound = 1;
                            nwr0 = *(float*)((char*)ext + OFF_WATER_ROT_X);
                            nwr1 = *(float*)((char*)ext + OFF_WATER_ROT_Y);
                            nwr2 = *(float*)((char*)ext + OFF_WATER_ROT_Z); } }
                      { int wi2; for (wi2 = 1; wi2 < nwt; wi2++) /* v39: no 64 clamp */ {
                          void *sl2 = Gm_DynSlotPtr(ext, 1, wi2);
                          if (!sl2) continue;
                          { float cx2 = ((float*)sl2)[3], cy2 = ((float*)sl2)[4], cz2 = ((float*)sl2)[5];
                            float dx = bx - cx2, dy = by - cy2, dz = bz - cz2;
                            float d2 = dx*dx + dy*dy + dz*dz;
                            if (d2 < nwd) { nwd = d2; nwx = cx2; nwy = cy2; nwz = cz2; wfound = 1;
                                nwr0 = ((float*)sl2)[6]; nwr1 = ((float*)sl2)[7]; nwr2 = ((float*)sl2)[8]; } }
                      } }
                  } }
                { int nst = Gm_DrawerCount(ext, 2);
                  if (nst > 0 && hasS && !inTar) {
                      float cx = *(float*)((char*)ext + OFF_SWIRL_POS_X);
                      float cy = *(float*)((char*)ext + OFF_SWIRL_POS_Y);
                      float cz = *(float*)((char*)ext + OFF_SWIRL_POS_Z);
                      { float dx = bx - cx, dy = by - cy, dz = bz - cz;
                        float d2 = dx*dx + dy*dy + dz*dz;
                        if (d2 < nsd) { nsd = d2; nsx = cx; nsy = cy; nsz = cz; sfound = 1;
                            nsr0 = *(float*)((char*)ext + UNI_SWIRL_ROT_X);
                            nsr1 = *(float*)((char*)ext + UNI_SWIRL_ROT_Y);
                            nsr2 = *(float*)((char*)ext + UNI_SWIRL_ROT_Z); } }
                      { int si2; for (si2 = 1; si2 < nst && si2 < 64; si2++) {
                          void *sl2 = Gm_DynSlotPtr(ext, 2, si2);
                          if (!sl2) continue;
                          { float cx2 = ((float*)sl2)[3], cy2 = ((float*)sl2)[4], cz2 = ((float*)sl2)[5];
                            float dx = bx - cx2, dy = by - cy2, dz = bz - cz2;
                            float d2 = dx*dx + dy*dy + dz*dz;
                            if (d2 < nsd) { nsd = d2; nsx = cx2; nsy = cy2; nsz = cz2; sfound = 1;
                                nsr0 = ((float*)sl2)[6]; nsr1 = ((float*)sl2)[7]; nsr2 = ((float*)sl2)[8]; } }
                      } }
                  } }
                /* v1.1.3 per-ball exact-wheel identity: the touch
                 * handler (shell N:WATERWHEEL) stashes the exact drawer
                 * idx in ball+0x77A (BALL_WHEEL_IDX_OFS). Ball_Update's
                 * per-frame zero kills it with the mark, so nothing to
                 * clean up here. While that wheel is in the 500u gate,
                 * carry about IT (no nearest-center flip between
                 * overlapping wheels); unresolved (-1) falls back to
                 * nearest. (Replaces the v1.1.2 board-global ext
                 * singleton, which two balls fought over.) */
                if (hasW) {
                    int stickW = *(signed char *)((char *)carr + BALL_WHEEL_IDX_OFS);
                    if (stickW >= 0 && stickW < Gm_DrawerCount(ext, 1)) {
                        float scx, scy, scz, ser0, ser1, ser2, sd2;
                        if (stickW == 0) {
                            scx = *(float*)((char*)ext + OFF_WHEEL_EMBED_X);
                            scy = *(float*)((char*)ext + OFF_WHEEL_EMBED_Y);
                            scz = *(float*)((char*)ext + OFF_WHEEL_EMBED_Z);
                            ser0 = *(float*)((char*)ext + OFF_WATER_ROT_X);
                            ser1 = *(float*)((char*)ext + OFF_WATER_ROT_Y);
                            ser2 = *(float*)((char*)ext + OFF_WATER_ROT_Z);
                        } else {
                            void *ssl3 = Gm_DynSlotPtr(ext, 1, stickW);
                            if (ssl3 && !IsBadReadPtr(ssl3, 64)) {
                                float *sw3 = (float *)ssl3;
                                scx = sw3[3]; scy = sw3[4]; scz = sw3[5];
                                ser0 = sw3[6]; ser1 = sw3[7]; ser2 = sw3[8];
                            } else { scx = scy = scz = 0.0f; ser0 = ser1 = ser2 = 0.0f; sd2 = 1e30f; goto wheel_carry_apply; }
                        }
                        { float sdx = bx - scx, sdy = by - scy, sdz = bz - scz;
                          sd2 = sdx*sdx + sdy*sdy + sdz*sdz; }
                        if (sd2 <= 250000.0f) {
                            nwx = scx; nwy = scy; nwz = scz;
                            nwr0 = ser0; nwr1 = ser1; nwr2 = ser2;
                            nwd = sd2; wfound = 1;
                        }
                    }
                }
                wheel_carry_apply: ;
                /* wheel carry: -0.5 deg/frame. Identity-orientation wheels
                 * keep the exact native 0x41DC80 constants (YZ plane, about
                 * world X); tilted wheels (v1.1.0) rotate the offset about
                 * the wheel's own axle (R_base * local Y) via Rodrigues —
                 * reduces to the constants above at identity. */
                if (hasW) {
                    if (!wfound || nwd > 250000.0f) { *(char *)(carr + 0x778) = 0; }
                    else if (nwr0==0.0f && nwr1==0.0f && nwr2==0.0f) {
                        float ry = by - nwy, rz = bz - nwz;
                        *(float *)(carr + BALL_POS_Y_OFS) = nwy + 0.9999619f * ry + 0.0087265f * rz;
                        *(float *)(carr + BALL_POS_Z_OFS) = nwz - 0.0087265f * ry + 0.9999619f * rz;
                    } else {
                        float axw[3]; float rel[3];
                        AxisVecFromEulerDeg(nwr0, nwr1, nwr2, axw);
                        rel[0] = bx - nwx; rel[1] = by - nwy; rel[2] = bz - nwz;
                        RotAboutAxis(rel, axw, -0.5f);
                        *(float *)(carr + BALL_POS_X_OFS) = nwx + rel[0];
                        *(float *)(carr + BALL_POS_Y_OFS) = nwy + rel[1];
                        *(float *)(carr + BALL_POS_Z_OFS) = nwz + rel[2];
                        /* v1.1.0: velocity inherits the surface motion this
                         * frame (tangential omega x r, omega = -0.5deg/frame
                         * about the axle). Identity wheels keep native
                         * behavior (no velocity write in the carry). */
                        { DWORD phys2 = *(DWORD *)(carr + BALL_PHYS_PTR_OFS);
                          if (phys2 && !IsBadReadPtr((void *)phys2, 0xCB0)) {
                              float om = -0.5f * 0.01745329252f;
                              float r0 = bx - nwx, r1 = by - nwy, r2 = bz - nwz;
                              float tv0 = om * (axw[1]*r2 - axw[2]*r1);
                              float tv1 = om * (axw[2]*r0 - axw[0]*r2);
                              float tv2 = om * (axw[0]*r1 - axw[1]*r0);
                              *(float *)(phys2 + BALL_PHYS_VEL_X) += tv0;
                              *(float *)(phys2 + BALL_PHYS_VEL_Y) += tv1;
                              *(float *)(phys2 + BALL_PHYS_VEL_Z) += tv2;
                          } }
                    }
                }
                /* swirl capture/carry: Ry step EVERY frame while marked
                 * (native 0x41DE90 hasS path: keepalive 0x78C=5 + carry per
                 * tick; the old 1-in-6 throttle misread the release countdown
                 * (native 0x41E1C4), which only runs on UNMARKED balls).
                 * Angle follows App+0x23C like the visual: 0.5 normal,
                 * 0.25 practice (native 0x41DDD0/DA). */
                /* v1.1.3 per-ball exact-swirl identity (ball+0x77B;
                 * see wheel note above). */
                if (hasS && !inTar) {
                    int stickS = *(signed char *)((char *)carr + BALL_SWIRL_IDX_OFS);
                    if (stickS >= 0 && stickS < Gm_DrawerCount(ext, 2)) {
                        float scx2, scy2, scz2, ser02, ser12, ser22, sd22;
                        if (stickS == 0) {
                            scx2 = *(float*)((char*)ext + OFF_SWIRL_POS_X);
                            scy2 = *(float*)((char*)ext + OFF_SWIRL_POS_Y);
                            scz2 = *(float*)((char*)ext + OFF_SWIRL_POS_Z);
                            ser02 = *(float*)((char*)ext + UNI_SWIRL_ROT_X);
                            ser12 = *(float*)((char*)ext + UNI_SWIRL_ROT_Y);
                            ser22 = *(float*)((char*)ext + UNI_SWIRL_ROT_Z);
                        } else {
                            void *ssl4 = Gm_DynSlotPtr(ext, 2, stickS);
                            if (ssl4 && !IsBadReadPtr(ssl4, 64)) {
                                float *sw4 = (float *)ssl4;
                                scx2 = sw4[3]; scy2 = sw4[4]; scz2 = sw4[5];
                                ser02 = sw4[6]; ser12 = sw4[7]; ser22 = sw4[8];
                            } else { scx2 = scy2 = scz2 = 0.0f; ser02 = ser12 = ser22 = 0.0f; sd22 = 1e30f; goto swirl_carry_apply; }
                        }
                        { float sdx2 = bx - scx2, sdy2 = by - scy2, sdz2 = bz - scz2;
                          sd22 = sdx2*sdx2 + sdy2*sdy2 + sdz2*sdz2; }
                        if (sd22 <= 250000.0f) {
                            nsx = scx2; nsy = scy2; nsz = scz2;
                            nsr0 = ser02; nsr1 = ser12; nsr2 = ser22;
                            nsd = sd22; sfound = 1;
                        }
                    }
                }
                swirl_carry_apply: ;
                if (hasS && !inTar) {
                    if (!sfound || nsd > 250000.0f) { *(char *)(carr + 0x779) = 0; }
                    else {
                        float st, ct;
                        *(int *)(carr + 0x78C) = 5;
                        if (app && !IsBadReadPtr((void *)app, 0x300) && *(int *)(app + APP_DIFFICULTY) == 0) { ct = 0.99999048f; st = 0.00436331f; }
                        else { ct = 0.99996192f; st = 0.00872654f; }
                        { float rx = bx - nsx, ry2 = by - nsy, rz2 = bz - nsz;
                              float o0 = rx, o2 = rz2;
                              float srdeg;
                              if (app && !IsBadReadPtr((void *)app, 0x300) && *(int *)(app + APP_DIFFICULTY) == 0) srdeg = 0.25f;
                              else srdeg = 0.5f;
                              if (nsr0==0.0f && nsr1==0.0f && nsr2==0.0f) {
                                  float nx = ct * rx + st * rz2;
                                  float nz = -st * rx + ct * rz2;
                                  rx = nx; rz2 = nz;
                              } else {
                                  /* v1.1.0: tilted swirl carry rotates about
                                   * the swirl's own X axle (Rbase*localX) by
                                   * the native step (+0.5 / +0.25 practice),
                                   * same sign convention as the identity XZ
                                   * constants above. */
                                  float sv[3];
                                  static const float AXv[3] = {1,0,0};
                                  static const float AYv[3] = {0,1,0};
                                  static const float AZv[3] = {0,0,1};
                                  sv[0]=1.0f; sv[1]=0.0f; sv[2]=0.0f;
                                  if (nsr0!=0.0f) RotAboutAxis(sv, AXv, nsr0);
                                  if (nsr1!=0.0f) RotAboutAxis(sv, AYv, nsr1);
                                  if (nsr2!=0.0f) RotAboutAxis(sv, AZv, nsr2);
                                  { float rel[3];
                                    rel[0]=rx; rel[1]=ry2; rel[2]=rz2;
                                    RotAboutAxis(rel, sv, srdeg);
                                    rx = rel[0]; ry2 = rel[1]; rz2 = rel[2]; }
                              }
                              *(float *)(carr + BALL_POS_X_OFS) = nsx + rx;
                              *(float *)(carr + BALL_POS_Y_OFS) = nsy + ry2;
                              *(float *)(carr + BALL_POS_Z_OFS) = nsz + rz2;
                              { DWORD phys = *(DWORD *)(carr + BALL_PHYS_PTR_OFS);
                                if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                                    float vx = *(float *)(phys + BALL_PHYS_VEL_X);
                                    float vy = *(float *)(phys + BALL_PHYS_VEL_Y);
                                    float vz = *(float *)(phys + BALL_PHYS_VEL_Z);
                                    float osp = sqrtf(vx*vx + vy*vy + vz*vz);
                                    *(int *)(carr + 0x788) = (int)(osp * 10000.0f);
                                    { float nvx = vx + (rx - o0) * 0.1f;
                                      float nvy = vy;
                                      float nvz = vz + (rz2 - o2) * 0.1f;
                                      float nsp = sqrtf(nvx*nvx + nvy*nvy + nvz*nvz);
                                      if (nsp > osp && osp > 0.0f && nsp > 0.0f) { float k = osp / nsp;
                                        nvx *= k; nvy *= k; nvz *= k; }
                                      *(float *)(phys + BALL_PHYS_VEL_X) = nvx;
                                      *(float *)(phys + BALL_PHYS_VEL_Y) = nvy;
                                      *(float *)(phys + BALL_PHYS_VEL_Z) = nvz; }
                                } }
                        }
                    }
                } else {
                    /* Release countdown (native 0x41E1C4): the cap fires
                     * once, 6 ticks after the mark drops. */
                    int cd = *(int *)(carr + 0x78C);
                    if (cd != 0) {
                        cd--; *(int *)(carr + 0x78C) = cd;
                        if (cd == 0) {
                            float cap = (float)(*(int *)(carr + 0x788)) * 0.0001f;
                            DWORD phys = *(DWORD *)(carr + BALL_PHYS_PTR_OFS);
                            if (phys && !IsBadReadPtr((void *)phys, 0xCB0) && cap > 0.0f) {
                                float vx = *(float *)(phys + BALL_PHYS_VEL_X);
                                float vy = *(float *)(phys + BALL_PHYS_VEL_Y);
                                float vz = *(float *)(phys + BALL_PHYS_VEL_Z);
                                float sp = sqrtf(vx*vx + vy*vy + vz*vz);
                                if (sp > cap && sp > 0.0f) { float k = cap / sp;
                                    *(float *)(phys + BALL_PHYS_VEL_X) = vx * k;
                                    *(float *)(phys + BALL_PHYS_VEL_Y) = vy * k;
                                    *(float *)(phys + BALL_PHYS_VEL_Z) = vz * k; }
                            }
                        }
                    }
                }
            }
            { int rn = *(int *)((char *)board + UNI_BALL_ITER + ci * 4);
              if (*(int *)((char *)board + UNI_BALL_COUNT) <= rn) break;
              { DWORD ca2 = *(DWORD *)((char *)board + UNI_BALL_ARRAY);
                if (!ca2 || IsBadReadPtr((void *)ca2, (rn + 1) * 4)) break;
                carr = *(int *)(ca2 + rn * 4);
                *(int *)((char *)board + UNI_BALL_ITER + ci * 4) = rn + 1; } }
        }
    }
    if (swirlDbg < 3) DebugLog("  [swirl] Feature_SwirlZones complete");
    swirlDbg++;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Windmill (Tower)
 * Rotation + 4-state machine (spin up → creak → spin down → pause)
 * Replicates FUN_0041E760 (Tower Board_Update)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Chomper bite state machine (native Tower 0x41E861+, objdump 2026-11-10).
 * Drives board+0x43A0 (jaw open 0..25), 0x43A8 (state 0..3), 0x43AC
 * (counter), 0x43B0 (liftY). The content-5 early-return skipped this
 * entirely → jaw frozen shut (only lower jaw), never bites, no sound. */
/* Global Mod: windmill drawer #1+ driver (own angle/speed/state/counter/
 * decay + pos, shared render). Drawer 0 stays on the singleton path. */
static void Gm_WindmillDrawer(void *board, void *ext, DWORD app, void *slot, DWORD renderObj) {
    float *w = (float *)slot;
    float rotSpeed;
    if (!w || !app || IsBadReadPtr((void *)app, 0x500)) return;
    rotSpeed = (*(int *)(app + APP_DIFFICULTY) == 0) ? 0.5f : 1.0f;
    w[10] += rotSpeed;
    { int ai = (int)w[10];
      if (ai % 0x5A == 0x2D && g_SoundPlay3D) {
          DWORD snd = *(DWORD *)(app + 0x4A4);
          if (snd) g_SoundPlay3D((void *)snd, w[3], w[4], w[5], 1.0f);
      } }
    if (g_TimerInit && g_TimerCleanup && g_GfxScaleY && g_GfxSetPosition) {
        void *gfx = *(void **)(app + 0x174);
        if (gfx && !IsBadReadPtr(gfx, 4)) {
            char tb[256];
            if (g_TimerInit) g_TimerInit(tb);
            /* v1.1.0: tilted windmill drawers compose Rbase*Rspin via the
             * shared helper; identity keeps ScaleY. */
            { float *mW = (float *)(tb + 4);
              if (Gm_ComposeBaseMatrix(mW, w[6], w[7], w[8])) {
                  float axvW[3];
                  AxisVecFromEulerDeg(w[6], w[7], w[8], axvW);
                  { float c0[3] = { mW[0], mW[4], mW[8] };
                    float c1[3] = { mW[1], mW[5], mW[9] };
                    float c2[3] = { mW[2], mW[6], mW[10] };
                    RotAboutAxis(c0, axvW, w[10]); RotAboutAxis(c1, axvW, w[10]); RotAboutAxis(c2, axvW, w[10]);
                    mW[0]=c0[0]; mW[1]=c1[0]; mW[2]=c2[0];
                    mW[4]=c0[1]; mW[5]=c1[1]; mW[6]=c2[1];
                    mW[8]=c0[2]; mW[9]=c1[2]; mW[10]=c2[2]; }
              } else if (g_GfxScaleY) ScaleY_Native(tb, w[10]);
            }
            if (g_GfxSetPosition) SetPos_Native(tb, w[3], w[4], w[5]);
            if (renderObj && !IsBadReadPtr((void*)renderObj, 4)) {
                DWORD *vt = *(DWORD **)renderObj;
                if (vt && !IsBadReadPtr(vt, 0x60)) {
                    void (__fastcall *f58)(DWORD, DWORD) = (void (__fastcall *)(DWORD, DWORD))vt[0x16];
                    void (__thiscall *f54)(DWORD, void *) = (void (__thiscall *)(DWORD, void *))vt[0x15];
                    if (f58) f58(renderObj, (DWORD)vt);
                    if (f54) f54(renderObj, tb);
                }
            }
            if (g_TimerCleanup) g_TimerCleanup(tb);
        }
    }
    { int st = (int)w[12];
      switch (st) {
      case 0: { float sp = w[11]; if (sp == 0.0f) sp = 0.25f; sp *= 1.2f; w[11] = sp;
                if (sp > 25.0f) { w[11] = 25.0f; w[12] = 1.0f; w[13] = 25.0f; w[14] = 50.0f; } } break;
      case 1: { int c = (int)w[13] - 1; w[13] = (float)c;
                if (c < 1) { w[12] = 2.0f;
                    if (g_SoundPlay3D) { DWORD snd = *(DWORD *)(app + 0x4A8);
                        if (snd) g_SoundPlay3D((void *)snd, w[3], w[4], w[5], 1.0f); } } } break;
      case 2: { float sp = w[11] * 0.25f; w[11] = sp;
                if (sp < 1.0f) { w[11] = 0.0f;
                    if (g_RNG) { int r = RNG_call((void *)0x4F7360, 0, 2, 0);
                        if (r != 0) { w[12] = 3.0f; w[13] = (float)(RNG_call((void *)0x4F7360, 0, 100, 0) + 100); }
                        else w[12] = 0.0f; } } } break;
      case 3: { float d = w[14] - 2.0f; if (d < 0.0f) d = 0.0f; w[14] = d;
                int c = (int)w[13] - 1; w[13] = (float)c; if (c < 1) w[12] = 0.0f; } break;
      } }
}

/* Global Mod: drive windmill drawers #1+ with a shared render. */
static void Gm_WindmillDrawers(void *board, void *ext, DWORD app, DWORD renderObj) {
    int nw = Gm_DrawerCount(ext, 7);
    if (nw > 1) {
        int i;
        for (i = 1; i < nw; i++) /* v39: no 64 clamp */ {
            void *slot = Gm_DynSlotPtr(ext, 7, i);
            if (slot) Gm_WindmillDrawer(board, ext, app, slot, renderObj);
        }
        { char wd[80]; wsprintfA(wd, "windmill drawers=%d done", nw - 1); DebugLog(wd); }
    }
}

static void Feature_ChomperStates(void *board, DWORD app) {
    if (!board) return;
    *(float *)((char *)board + 0x43A4) += 3.0f; /* bob timer, native 0x41E861 */
    int state = *(int *)((char *)board + 0x43A8);
    if (state < 0 || state > 3) { *(int *)((char *)board + 0x43A8) = 0; state = 0; }
    switch (state) {
    case 0: {
        float cs = *(float *)((char *)board + 0x43A0);
        if (!(cs > 0.0f)) cs = 0.25f; /* native: <0 or NaN → 0.25; LFL
         * also re-arms from exact 0.0 (native re-arms via its reset path
         * 0x40EB57 which LFL doesn't run — without this the jaw bites
         * once per load then sticks shut forever). */
        cs *= 1.2f; /* native double 0x4D0A98 */
        *(float *)((char *)board + 0x43A0) = cs;
        /* Smooth lift: rise with the jaw (+2/frame to 50, mirroring
         * state 3's -2/frame fall) instead of native's 0→50 single-frame
         * snap (0x41E8E7) — the snap reads as a teleport-up jerk when
         * the jaw cycles continuously. */
        {
            float ly = *(float *)((char *)board + 0x43B0);
            if (ly < 50.0f) {
                ly += 2.0f;
                if (ly > 50.0f) ly = 50.0f;
                *(float *)((char *)board + 0x43B0) = ly;
            }
        }
        if (cs >= 25.0f) { /* native fcomps 0x4CFECC */
            *(float *)((char *)board + 0x43A0) = 25.0f;
            *(int *)((char *)board + 0x43A8) = 1;
            *(int *)((char *)board + 0x43AC) = 0x19;
        }
        break;
    }
    case 1: {
        int c = *(int *)((char *)board + 0x43AC) - 1;
        *(int *)((char *)board + 0x43AC) = c;
        if (c <= 0) {
            *(int *)((char *)board + 0x43A8) = 2;
            if (g_SoundPlay3D) { /* native bite sound, app+0x4A8 at 0x41E954 */
                DWORD snd = (app && !IsBadReadPtr((void *)app, 0x500)) ? *(DWORD *)(app + 0x4A8) : 0;
                if (snd) g_SoundPlay3D((void *)snd,
                    *(float *)((char *)board + 0x4394),
                    *(float *)((char *)board + 0x4398),
                    *(float *)((char *)board + 0x439C), 1.0f);
            }
        }
        break;
    }
    case 2: {
        float cs = *(float *)((char *)board + 0x43A0) * 0.5f; /* native fmuls 0x4CF3F0 */
        *(float *)((char *)board + 0x43A0) = cs;
        if (cs <= 1.0f) { /* native fcomps 0x4CF310 */
            *(float *)((char *)board + 0x43A0) = 0.0f;
            if (g_RNG) {
                int rng = RNG_call((void *)0x4F7360, 0, 2, 0);
                if (rng == 0) *(int *)((char *)board + 0x43A8) = 0;
                else {
                    *(int *)((char *)board + 0x43A8) = 3;
                    int rng2 = RNG_call((void *)0x4F7360, 0, 100, 0);
                    *(int *)((char *)board + 0x43AC) = rng2 + 100;
                }
            }
        }
        break;
    }
    case 3: {
        float ly = *(float *)((char *)board + 0x43B0) - 2.0f; /* native fsubs 0x4CF48C */
        if (!(ly >= 0.0f)) ly = 0.0f;
        *(float *)((char *)board + 0x43B0) = ly;
        int c = *(int *)((char *)board + 0x43AC) - 1;
        *(int *)((char *)board + 0x43AC) = c;
        if (c <= 0) *(int *)((char *)board + 0x43A8) = 0;
        break;
    }
    }
    /* Global Mod: chomper drawers #1+ (own jaw/lift/sound pos each). Mesh is
     * shared (Meshes\Chomper); drawer pos from S1. Rendered in gm_04. */
    {
        void *ext = GetBoardExt(board);
        int nc = Gm_DrawerCount(ext, 9);
        if (nc > 1) {
            int i;
            for (i = 1; i < nc; i++) /* v39: no 64 clamp */ {
                void *slot = Gm_DynSlotPtr(ext, 9, i);
                float *w;
                if (!slot) continue;
                w = (float *)slot;
                /* init-on-first-frame: NaN-arm like native 0x40EB57 */
                if (!(w[10] > 0.0f) && !(w[10] < 0.0f)) { w[10] = 0.0f; }
                { int st = (int)w[12];
                  switch (st) {
                  case 0: { float cs = w[10]; if (!(cs > 0.0f)) cs = 0.25f; cs *= 1.2f; w[10] = cs;
                            if (w[14] < 50.0f) { w[14] += 2.0f; if (w[14] > 50.0f) w[14] = 50.0f; }
                            if (cs >= 25.0f) { w[10] = 25.0f; w[12] = 1.0f; w[13] = 25.0f; } } break;
                  case 1: { int cc = (int)w[13] - 1; w[13] = (float)cc;
                            if (cc <= 0) { w[12] = 2.0f;
                                if (g_SoundPlay3D) { DWORD snd = (app && !IsBadReadPtr((void *)app, 0x500)) ? *(DWORD *)(app + 0x4A8) : 0;
                                    if (snd) g_SoundPlay3D((void *)snd, w[3], w[4], w[5], 1.0f); } } } break;
                  case 2: { float cs = w[10] * 0.5f; w[10] = cs;
                            if (cs <= 1.0f) { w[10] = 0.0f;
                                if (g_RNG) { int r = RNG_call((void *)0x4F7360, 0, 2, 0);
                                    if (r == 0) w[12] = 0.0f;
                                    else { w[12] = 3.0f; w[13] = (float)(RNG_call((void *)0x4F7360, 0, 100, 0) + 100); } } } } break;
                  case 3: { float ly = w[14] - 2.0f; if (!(ly >= 0.0f)) ly = 0.0f; w[14] = ly;
                            int cc = (int)w[13] - 1; w[13] = (float)cc; if (cc <= 0) w[12] = 0.0f; } break;
                  default: w[12] = 0.0f; break;
                  } }
            }
            { char cd[80]; wsprintfA(cd, "chomper drawers=%d done", nc - 1); DebugLog(cd); }
        }
    }
}

/* TEMP DIAG chomper v1: RETIRED 2026-11-25 (jaw confirmed working on user
 * box, logs dropped per request). No-op stub. */
static void DiagChomper(void *board, DWORD app) {
    (void)board; (void)app;
}
/* (old body deleted 2026-11-25) */

static void Feature_Windmill(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    /* Windmill (Tower-family S1s, any content, any slot): drive the native
     * board slots (native Tower update never runs under the mod). Replicates
     * the native windmill sequence 1:1 — angle advance, sound at 45 mod 90
     * via app+0x4A4, matrix compose + vtbl[0x58]/[0x54] on the board+0x437C
     * object. Angle source of truth is ext (create-seeded, mirrored to the
     * board slot); draw target prefers the board object, ext render fallback.
     * Native Tower render reads these slots, so the windmill visibly spins. */
    /* Single presence-gated driver (all contents, any slot): replicate the
     * native Tower update windmill sequence 1:1 (verified vs native
     * 0x41E7C4-0x41E85E): angle advance, swoosh at angle%90==45 via
     * app+0x4A4, matrix compose + vtbl[0x58]/[0x54] on the board+0x437C
     * object. Old content==5/ext-mirror fork removed — the same file now
     * behaves identically in any slot. */
    {
        /* NOTE: native Tower ctor leaves board+0x878 (app) as 0 — fall back
         * to the app captured at Logic time, else every app read fails. */
        extern int g_lastAppParam;
        DWORD app5 = *(DWORD *)((char *)board + BOARD_APP_PTR);
        if (!app5) app5 = (DWORD)g_lastAppParam;
        if (!app5 || IsBadReadPtr((void *)app5, 0x500)) return;
        void *ext5 = GetBoardExt(board);
        if (!ext5) return;
        /* Angle lives in ext (create-seeded); mirror to the native board
         * slot every frame for native readers. */
        float *extAng = (float *)((char *)ext5 + UNI_WINDMILL_ANGLE);
        float rate = (*(int *)(app5 + APP_DIFFICULTY) == 0) ? 0.5f : 1.0f;
        *extAng = *extAng + rate;
        if (BoardHasOffset(board, 0x438C, 4))
            *(float *)((char *)board + 0x438C) = *extAng;
        /* Draw target: native board+0x437C object when valid (today's Tower
         * visual), else the ext REND_TOWER_WINDMILL render. */
        DWORD wmr = *(DWORD *)((char *)ext5 + REND_TOWER_WINDMILL);
        if (!wmr || IsBadReadPtr((void *)wmr, 4)) {
            wmr = 0;
            if (BoardHasOffset(board, 0x437C, 4)) {
                DWORD bm = *(DWORD *)((char *)board + 0x437C);
                if (bm && !IsBadReadPtr((void *)bm, 4)) wmr = bm;
            }
        }
        {
            int ai = (int)*extAng;
            if (ai % 0x5A == 0x2D && g_SoundPlay3D) {
                DWORD snd = *(DWORD *)(app5 + 0x4A4);
                /* Position = the windmill itself (was: bridge angle/state/
                 * counter fields, which sit near the origin — the reported
                 * "swoosh from world zero" bug, Wobbly 2026-12-12). */
                if (snd) g_SoundPlay3D((void *)snd,
                    *(float *)((char *)ext5 + UNI_WINDMILL_X),
                    *(float *)((char *)ext5 + UNI_WINDMILL_Y),
                    *(float *)((char *)ext5 + UNI_WINDMILL_Z), 1.0f);
            }
        }
        if (wmr && !IsBadReadPtr((void *)wmr, 4) &&
            g_TimerInit && g_TimerCleanup && g_GfxScaleY && g_GfxSetPosition) {
            /* Native Tower (0x41E80B-0x41E85E): TimerInit(T) -> ScaleY(T,angle)
             * -> SetPosition(T,x,y,z) -> draw wmr with T. Single buffer.
             * Mirror board+0x43A4 advance (native 0x41E861 fadds _DAT_004CF418
             * = 3.0): chomper bob timer must advance here too, else the
             * content-5 early-return freezes it at sin(0)*10. */
            { void *ext5 = GetBoardExt(board);
              if (ext5) *(float *)((char *)ext5 + UNI_CHOMP_TIMER) += 3.0f; }
            char timerBuf[256];
            if (g_TimerInit) g_TimerInit(timerBuf);
            /* v1.1.0: tilted singleton windmill composes Rbase*Rspin;
             * identity keeps ScaleY (native exact). */
            { float *mW0 = (float *)(timerBuf + 4);
              float wrx = *(float *)((char *)ext5 + UNI_WINDMILL_ROT_X);
              float wry = *(float *)((char *)ext5 + UNI_WINDMILL_ROT_Y);
              float wrz = *(float *)((char *)ext5 + UNI_WINDMILL_ROT_Z);
              if (Gm_ComposeBaseMatrix(mW0, wrx, wry, wrz)) {
                  float axvW[3];
                  AxisVecFromEulerDeg(wrx, wry, wrz, axvW);
                  { float c0[3] = { mW0[0], mW0[4], mW0[8] };
                    float c1[3] = { mW0[1], mW0[5], mW0[9] };
                    float c2[3] = { mW0[2], mW0[6], mW0[10] };
                    RotAboutAxis(c0, axvW, *extAng); RotAboutAxis(c1, axvW, *extAng); RotAboutAxis(c2, axvW, *extAng);
                    mW0[0]=c0[0]; mW0[1]=c1[0]; mW0[2]=c2[0];
                    mW0[4]=c0[1]; mW0[5]=c1[1]; mW0[6]=c2[1];
                    mW0[8]=c0[2]; mW0[9]=c1[2]; mW0[10]=c2[2]; }
              } else if (g_GfxScaleY) ScaleY_Native(timerBuf, *extAng);
            }
            SetPos_Native(timerBuf,
                *(float *)((char *)ext5 + UNI_WINDMILL_X),
                *(float *)((char *)ext5 + UNI_WINDMILL_Y),
                *(float *)((char *)ext5 + UNI_WINDMILL_Z));
            DWORD *vt = *(DWORD **)wmr;
            if (vt) {
                void (__fastcall *fn58)(DWORD, DWORD) = (void (__fastcall *)(DWORD, DWORD))vt[0x16];
                void (__thiscall *fn54)(DWORD, void *) = (void (__thiscall *)(DWORD, void *))vt[0x15];
                if (fn58) fn58(wmr, (DWORD)vt);
                if (fn54) fn54(wmr, timerBuf);
            }
            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
        /* Native 0x41E760 falls through to the chomper states. Presence-
         * gated: only drive them when a chomper was actually built. */
        Gm_WindmillDrawers(board, ext5, app5, wmr);
        if (*(DWORD *)((char *)ext5 + REND_TOWER_CHOMPER)) {
            Feature_ChomperStates(board, app5);
            DiagChomper(board, app5);
        }
        return;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: BadBall Spawner (Odd)
 * Timer-based spawning of BadBall enemies
 * Replicates FUN_0041EE80 (Odd Board_Update)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void Feature_BadBallSpawner(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    if (!g_RNG || !g_BadBallSpawnCtor || !g_operatorNew || !g_AthenaListAppend) return;
    void* ext = GetBoardExt(board);
    /* Get-only (no resurrect): teardown frames must not rebind zombie ext. */
    if (!ext) return;

    char spawnFlag = *(char *)((char *)ext + BRD_BB_FLAG);
    /* 8-ball tripwire (Odd chrome-ball hunt 2026-11-25): ball+0x808 nonzero
     * = native 8-ball mode. Log transitions only (no per-frame I/O). */
    {
        static int last808[4] = { -1, -1, -1, -1 };
        DWORD bl = *(DWORD *)((char *)board + 0x29D4);
        if (bl && !IsBadReadPtr((void *)bl, 0x410)) {
            int n = *(int *)(bl + 4);
            DWORD items = *(DWORD *)(bl + 0x40C);
            int i;
            if (n > 4) n = 4;
            for (i = 0; i < n; i++) {
                DWORD b = 0;
                if (!IsBadReadPtr((void *)(items + i * 4), 4)) b = *(DWORD *)(items + i * 4);
                if (!b || IsBadReadPtr((void *)b, 0x80C)) continue;
                {
                    int cur = *(int *)((char *)b + 0x808);
                    if (last808[i] != -1 && cur != last808[i]) {
                        char wl[128];
                        wsprintfA(wl, "BALL808 ball%d %d -> %d pos=%d,%d,%d",
                            i, last808[i], cur, (int)*(float *)((char *)b + 0x164),
                            (int)*(float *)((char *)b + 0x168), (int)*(float *)((char *)b + 0x16C));
                        Gm_LogSkip(wl);
                    }
                    last808[i] = cur;
                }
            }
        }
    }
    if (!spawnFlag) return;

    int counter = *(int *)((char *)ext + BRD_BB_COUNTER) - 1;
    *(int *)((char *)ext + BRD_BB_COUNTER) = counter;
    if (counter >= 1) return;

    /* Check limits — ball list at board+0x29D4 (was 0xA75 in Ghidra DWORD index) */
    int ballCount = g_AthenaListGetSize((void *)((char *)board + UNI_BALL_LIST));
    int totalSpawned = *(int *)((char *)ext + BRD_BB_TOTAL);
    if (ballCount >= 10 || totalSpawned >= 100) return;

    /* Set next spawn timer */
    int nextDelay = RNG_call((void *)0x4F7360, 0, 0x19, 0);
    *(int *)((char *)ext + BRD_BB_COUNTER) = nextDelay + 0x19;

    /* Pick random spawn position (3-slot table) */
    int posIdx;
    do {
        posIdx = RNG_call((void *)0x4F7360, 0, 3, 0);
    } while (posIdx == *(int *)((char *)ext + BRD_BB_LAST_IDX));
    *(int *)((char *)ext + BRD_BB_LAST_IDX) = posIdx;

    float *posTable = (float *)((char *)ext + BRD_BB_POS_TABLE);
    float spawnX = posTable[posIdx * 3];
    float spawnY = posTable[posIdx * 3 + 1];
    float spawnZ = posTable[posIdx * 3 + 2];

    /* Play spawn sound */
    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (app && !IsBadReadPtr((void *)app, 0x600) && g_SoundPlay3D) {
        DWORD snd = *(DWORD *)(app + 0x4D0);
        if (snd) g_SoundPlay3D((void *)snd, spawnX, spawnY, spawnZ, 1.0f);
    }

    /* Create BadBall */
    void *mem = g_operatorNew(0xC64);
    if (!mem) return;
    void *badball = g_BadBallSpawnCtor(mem, (int)board);
    if (!badball) return;

    /* Native calls vtable[1] on the fresh badball (state init) before
     * aiming it. */
    { DWORD *bbv = *(DWORD **)badball;
      if (bbv && !IsBadReadPtr(bbv, 8)) {
          void (__thiscall *bbInit)(DWORD) = (void (__thiscall *)(DWORD))bbv[1];
          if (bbInit) bbInit((DWORD)badball);
      } }

    /* Set trajectory — native Scene_SpawnBadBall (0x41EE86): caller builds a
     * 20-byte Vec4 temp (sub $0x14; 0x401040 copies board+0x3AC0) and calls
     * 0x403850(ECX=ball) with the temp BY VALUE = 5 stack dwords, ret $0x14.
     * Callee reads x,y,z,w (args 2..5) -> ball+0x2AC/B0/B4/B8. Match that
     * frame exactly; w=1.0f neutral (native temp w = board+0x3AC0+0x10). */
    g_BallSetTrajectory(badball, g_moduleBase + 0xCF300, spawnX, spawnY + 24.0f, spawnZ, 1.0f);

    /* Set badball fields — store IEEE 754 bits, NOT int casts */
    int *bb = (int *)badball;
    float spawnYPlus24 = spawnY + 24.0f;
    memcpy(&bb[0x5A], &spawnYPlus24, sizeof(int));
    memcpy(&bb[0x59], &spawnX, sizeof(int));
    memcpy(&bb[0x5B], &spawnZ, sizeof(int));
    bb[0x9E] = 0x3F000000;  /* 0.5f */
    bb[0x9F] = 0x3DCCCCCD;  /* 0.1f */
    bb[0xA1] = 0x41C00000;  /* 24.0f */
    bb[0x62] = 0x40A00000;  /* 5.0f */
    bb[6] = -1;

    /* Random direction */
    float dirX, dirZ, lenSq;
    do {
        dirX = (float)RNG_call((void *)0x4F7360, 0, 0x19, 1);
        dirZ = (float)RNG_call((void *)0x4F7360, 0, 0x32, 1);
        lenSq = dirX * dirX + dirZ * dirZ;
    } while (lenSq <= 0.0f || sqrtf(lenSq) == 0.0f);

    /* Normalize and scale to 2.5 */
    float len = sqrtf(lenSq);
    dirX = (dirX / len) * 2.5f;
    dirZ = (dirZ / len) * 2.5f;

    /* Set velocity — native spawner tail (0x41F0A6..0x41F0E4): builds a
     * Vec3 temp {dirX, 12.0f(0x41400000), dirZ} via 0x401AA0, copies it into
     * phys+0xCA4 via 0x402A20 (thiscall ECX=phys, arg=vec ptr), then calls
     * phys vtbl[4] (0x456110, __thiscall ECX=phys). Match exactly. */
    {
        DWORD physObj = bb[0x69];
        if (physObj && g_BallSetVec3AtOffset) {
            float velVec[3] = { dirX, 12.0f, dirZ };
            g_BallSetVec3AtOffset((void *)physObj, velVec);
            if (!IsBadReadPtr((void *)physObj, 4)) {
                DWORD *vtbl = *(DWORD **)physObj;
                if (vtbl && !IsBadReadPtr(vtbl, 0x14)) {
                    void (__thiscall *fn10)(DWORD) = (void (__thiscall *)(DWORD))vtbl[4];
                    if (fn10) fn10((DWORD)physObj);
                }
            }
        }
    }

    /* Append to the ball list (native 0x41F0E7: ECX=board+0x29D4). Pre-call
     * diag: list vtbl/count/items so a stale-list fault is obvious in logs. */
    {
        void *bl = (char *)board + UNI_BALL_LIST;
        char bd[160];
        wsprintfA(bd, "ODDSPAWN pre board=0x%08X list=0x%08X vt=0x%08X cnt=%d items=0x%08X bad=0x%08X",
            (DWORD)board, (DWORD)bl,
            IsBadReadPtr(bl, 4) ? 0 : *(DWORD *)bl,
            IsBadReadPtr((char *)bl + 4, 4) ? -1 : *(int *)((char *)bl + 4),
            IsBadReadPtr((char *)bl + 0x40C, 4) ? 0 : *(DWORD *)((char *)bl + 0x40C),
            (DWORD)badball);
        Gm_LogSkip(bd);
    }
    g_AthenaListAppend((void *)((char *)board + UNI_BALL_LIST), (int)badball);
    *(int *)((char *)ext + BRD_BB_TOTAL) = totalSpawned + 1;
    /* Build tag 5D90 in the log line proves the new ctor shipped. */
    { char spw[96]; wsprintfA(spw, "ODDSPAWN total=%d bc=%d spawn=5D90", totalSpawned + 1, ballCount + 1); Gm_LogSkip(spw); }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Bumper Lit Decay (Beginner / Toob / Master)
 * Decays 4-8 float "lit" values by 0.05/frame, clamped to 0.0
 * Replicates Beginner slot[19] / Toob slot[19] / Master vtable[0x94]
 * ═══════════════════════════════════════════════════════════════════════════ */

static void Feature_BumperDecay(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    void* ext = GetBoardExt(board);
    if (!ext) return;
    int baseOfs;
    int count;

    /* Dynamic capacity: decay however many bumpers collect found
     * (UNI_BUMPER_COUNT). Native per-level counts (8/8/4) no longer apply —
     * the mod owns all slots now. */
    baseOfs = BRD_BUMPER_DECAY_BEG;
    count = *(int *)((char *)ext + UNI_BUMPER_COUNT);
    /* No fallback guess: COUNT comes from the same collect the render
     * reads, so a valid count is always present when this runs. (Old
     * level==2/10/14 fallback to 8 removed 2026-11-25.) */
    if (count <= 0 || count > BUMPER_LIT_MAX) {
        return;
    }

    int i;
    float rate = *(float *)((char *)ext + UNI_BUMPER_DECAYRATE);
    if (!(rate > 0.0f)) rate = 0.05f;
    for (i = 0; i < count; i++) {
        float val = *(float *)((char *)ext + baseOfs + i * 4);
        val -= rate;
        if (val <= 0.0f) val = 0.0f;
        *(float *)((char *)ext + baseOfs + i * 4) = val;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Neon Camera (Neon)
 * Positions render objects relative to ball
 * Replicates FUN_00424790 (Neon slot[19])
 * ═══════════════════════════════════════════════════════════════════════════ */

/* VAC tube driver (native Up RaceState 0x420660 walk, disasm-verified):
 * calls v[0] (vacuum update 0x43D160 — suction/transport) on each tube
 * face. Native walked board+0x436C; faces live in the ext VAC list now
 * (same objects, same call shape). Presence-gated by FEAT_VACUUM. */
static void Feature_Vacuum(void *board, int level) {
    void *ext;
    int n, i;
    (void)level;
    if (*(BYTE*)((char*)board+0x874)) return;
    ext = GetBoardExt(board);
    if (!ext) return;
    n = *(int *)((char *)ext + UNI_VAC_COUNT);
    if (n <= 0 || n > 8) return;
    for (i = 0; i < n; i++) {
        DWORD face = *(DWORD *)((char *)ext + UNI_VAC_FACES + i * 4);
        if (!face || IsBadReadPtr((void *)face, 4)) continue;
        /* TEMP DIAG: first 180 ticks + every state/capture transition +
         * periodic (600) thereafter (state + player ball vs IN, dy x10). */
        {
            static int vacTick[8] = {0};
            static int vacLastSt[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
            static DWORD vacLastCap[8] = {0,0,0,0,0,0,0,0};
            static DWORD vacBoard[8] = {0};
            static int vacPopTick[8] = {-10000,-10000,-10000,-10000,-10000,-10000,-10000,-10000};
            int curSt = *(int *)((char *)face + 0x30);
            DWORD curCap = *(DWORD *)((char *)face + 0x2C);
            int show = 0;
            if (i < 8) {
                if ((DWORD)board != vacBoard[i]) { vacBoard[i] = (DWORD)board; vacTick[i] = 0; vacLastSt[i] = -1; vacLastCap[i] = 0; vacPopTick[i] = -10000; }
                if (vacTick[i] < 180) show = 1;
                else if (curSt != vacLastSt[i] || curCap != vacLastCap[i]) show = 1;
                else if ((vacTick[i] % 600) == 0) show = 1;
                /* Post-pop velocity watch: 60 ticks after st->2 transition. */
                if (curSt == 2 && vacLastSt[i] != 2) vacPopTick[i] = vacTick[i];
                if (vacTick[i] - vacPopTick[i] >= 0 && vacTick[i] - vacPopTick[i] < 60) show = 1;
            }
            if (show) {
                DWORD app2 = *(DWORD *)((char *)board + BOARD_APP_PTR);
                DWORD ball2 = (app2 && !IsBadReadPtr((void *)app2, 0x600)) ? *(DWORD *)(app2 + APP_BALL_PTR) : 0;
                char vd[320];
                if (ball2 && !IsBadReadPtr((void *)ball2, 0x170)) {
                    float bx = *(float *)((char *)ball2 + 0x164), by = *(float *)((char *)ball2 + 0x168), bz = *(float *)((char *)ball2 + 0x16C);
                    float ix = *(float *)((char *)face + 8), iy = *(float *)((char *)face + 0xC), iz = *(float *)((char *)face + 0x10);
                    float dx = bx-ix, dz = bz-iz;
                    DWORD phys2 = *(DWORD *)((char *)ball2 + 0x1A4);
                    float vx = 0, vy = 0, vz = 0;
                    if (phys2 && !IsBadReadPtr((void *)phys2, 0xCB0)) {
                        vx = *(float *)((char *)phys2 + 0xCA4); vy = *(float *)((char *)phys2 + 0xCA8); vz = *(float *)((char *)phys2 + 0xCAC);
                    }
                    wsprintfA(vd, "VACTICK f=%d t=%d st=%d cap=0x%08X ball=(%d,%d,%d) IN=(%d,%d,%d) dxz=%d dy10=%d vel=(%d,%d,%d) b284=%d DIR=(%d,%d,%d)",
                        i, vacTick[i], curSt, curCap,
                        (int)bx,(int)by,(int)bz, (int)ix,(int)iy,(int)iz,
                        (int)sqrtf(dx*dx+dz*dz), (int)((by-iy)*10.0f),
                        (int)vx,(int)vy,(int)vz, (int)*(float *)((char *)ball2 + 0x284),
                        (int)*(float *)((char *)face + 0x20), (int)*(float *)((char *)face + 0x24), (int)*(float *)((char *)face + 0x28));
                } else {
                    wsprintfA(vd, "VACTICK f=%d t=%d st=%d cap=0x%08X ball=NONE",
                        i, vacTick[i], curSt, curCap);
                }
                Gm_LogSkip(vd);
            }
            if (i < 8) { vacLastSt[i] = curSt; vacLastCap[i] = curCap; vacTick[i]++; }
        }
        {
            DWORD vt = *(DWORD *)face;
            if (!vt || IsBadReadPtr((void *)vt, 4)) continue;
            {
                typedef void (__thiscall *VacTick_t)(void *);
                VacTick_t tick = (VacTick_t)*(DWORD *)vt;
                if (tick) tick((void *)face);
            }
        }
    }
}

static void Feature_NeonCamera(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    /* S3-gap gate (lf_10): only reposition followers we actually built.
     * Native objects live at board+0x436C/0x4370 (NOT ext mesh slots). */
    if (!Neon_IsActive(board)) return;
    void* ext = GetBoardExt(board);
    if (!ext) return;
    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x600)) return;

    DWORD ball = *(DWORD *)(app + APP_BALL_PTR);
    if (!ball || IsBadReadPtr((void *)ball, 0x200)) return;

    float ballX = *(float *)(ball + BALL_POS_X_OFS);
    float ballY = *(float *)(ball + BALL_POS_Y_OFS);
    float ballZ = *(float *)(ball + BALL_POS_Z_OFS);

    /* Position P1 follower light (board+0x436C, built by Neon_PostSetup) */
    DWORD render1 = *(DWORD *)((char *)ext + UNI_NEON_LIGHT_P1);
    /* v39.96 slot guard: if gfx slot 0 no longer holds our follower
     * (evicted by Scene_ResetObjectSlots re-applying the file S3 list
     * after build -- marker-light files), re-register + re-enable.
     * First-frame diag names the evictor state either way. */
    {
        void *gfx = *(void **)((char *)app + 0x174);
        DWORD slot0 = (gfx && render1 && !IsBadReadPtr((void *)gfx, 0x714))
            ? *(DWORD *)((char *)gfx + 0x710) : 0xDEAD;
        static int s_slotB = 0, s_slotLogged = 0;
        if (gfx && render1 && !IsBadReadPtr((void *)render1, 4) && slot0 != render1) {
            /* Resolve directly (gm06's g_SceneRegisterObject is static in TU;
             * gm03 precedes gm06, so mirror gm10's own resolve). */
            typedef void (__thiscall *RegObj_t)(void *, int, int *);
            RegObj_t regFn = (RegObj_t)(g_moduleBase + 0x53BD0);
            if (regFn) regFn(gfx, 0, (int *)render1);
            { DWORD *vt2 = *(DWORD **)render1;
              if (vt2 && !IsBadReadPtr(vt2, 0x14) && (DWORD)vt2 == g_moduleBase + 0xD934C) {
                  void (__thiscall *enFn)(DWORD, int) = (void (__thiscall *)(DWORD, int))vt2[4];
                  if (enFn) enFn(render1, 1);
              } }
        }
        if ((int)board != s_slotB) { s_slotB = (int)board; s_slotLogged = 0; }
        if (!s_slotLogged && gfx && render1) {
            char lg[256]; void Gm_LogSkip(const char *);
            wsprintfA(lg, "Neon: follow P1 slot0=%s gfx710=0x%08X want=0x%08X en88=%d typeD0=%d\r\n",
                slot0 == render1 ? "OK" : "EVICTED", (unsigned)slot0, (unsigned)render1,
                !IsBadReadPtr((void *)render1, 0xD4) ? *(int *)((char *)render1 + 0x88) : -1,
                !IsBadReadPtr((void *)render1, 0xD4) ? *(int *)((char *)render1 + 0xD0) : -1);
            Gm_LogSkip(lg);
            s_slotLogged = 1;
        }
    }
    if (render1 && !IsBadReadPtr((void *)render1, 4)) {
        DWORD *vtbl = *(DWORD **)render1;
        if (vtbl && !IsBadReadPtr(vtbl, 8) && (DWORD)vtbl == g_moduleBase + 0xD934C) {
            void (__thiscall *setPos)(DWORD, float, float, float) =
                (void (__thiscall *)(DWORD, float, float, float))vtbl[0x1]; /* vtable[+4] */
            if (setPos) setPos((DWORD)render1, ballX + 20.0f, ballY + 30.0f, ballZ - 20.0f);
        }
    }

    /* Position P2 follower light (board+0x4370) if App+0x677 is 0 */
    if (!*(char *)(app + 0x677)) {
        DWORD ball2 = *(DWORD *)(app + 0x67C);
        if (ball2 && !IsBadReadPtr((void *)ball2, 0x200)) {
            float b2X = *(float *)(ball2 + BALL_POS_X_OFS);
            float b2Y = *(float *)(ball2 + BALL_POS_Y_OFS);
            float b2Z = *(float *)(ball2 + BALL_POS_Z_OFS);
            DWORD render2 = *(DWORD *)((char *)ext + UNI_NEON_LIGHT_P2);
            if (render2 && !IsBadReadPtr((void *)render2, 4)) {
                DWORD *vtbl2 = *(DWORD **)render2;
                if (vtbl2 && !IsBadReadPtr(vtbl2, 8) && (DWORD)vtbl2 == g_moduleBase + 0xD934C) {
                    void (__thiscall *setPos)(DWORD, float, float, float) =
                        (void (__thiscall *)(DWORD, float, float, float))vtbl2[0x1];
                    if (setPos) setPos((DWORD)render2, b2X + 20.0f, b2Y + 30.0f, b2Z - 20.0f);
                }
            }
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Feature block: Sky Popcylinder Activator (Sky)
 * Randomly activates popcylinders via Scene_SetRaceActive
 * Replicates SkyBoard_Update (0x41FC90)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void Feature_SkyPopcylinder(void *board, int level) {
    // Pause gate: board+0x874 !=0 means paused (ESC) — freeze anim + sound
    if (*(BYTE*)((char*)board+0x874)) return;
    if (!g_RNG || !g_SceneSetRaceActive) return;
    void* ext = GetBoardExt(board);
    if (!ext) return;
    /* 2026-11-20: Sky runs the universal path (UniversalSkyInit + S1
     * mirrors), so this replica drives the ext popcylinder bank +
     * magnifier. Native 0x41FC90 no longer runs for Sky. */

    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x600)) return;

    /* Magnifier update tick — native Sky Board_Update 0x41FCA7 (disasm-verified
     * 2026-09-11): difficulty (App+0x23C) != 0 -> magnifier->vtable[1]().
     * (Previous gate was inverted; harmless while the ext slot was unwritten.) */
    if (*(int *)(app + APP_DIFFICULTY) != 0) {
        /* Call vtable[+4] on the scene object at board+UNI_MAGNIFYING_GLASS */
        DWORD sceneObj = *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS);
        if (sceneObj) {
            DWORD *vtbl = *(DWORD **)sceneObj;
            if (vtbl) {
                void (__fastcall *fn4)(DWORD) = (void (__fastcall *)(DWORD))vtbl[0x1];
                if (fn4) fn4((DWORD)sceneObj);
            }
        }
    }

    /* Check timer */
    if (!*(int *)((char *)ext + UNI_PEG_COUNT) || *(int *)(app + APP_DIFFICULTY) == 0) return;

    int counter = *(int *)((char *)ext + UNI_SKY_TIMER) - 1;
    *(int *)((char *)ext + UNI_SKY_TIMER) = counter;
    if (counter >= 1) return;

    /* Reset counter and activate random popcylinders */
    *(int *)((char *)ext + UNI_SKY_TIMER) = 0x4B; /* 75 */
    int rngCase = RNG_call((void *)0x4F7360, 0, 6, 0);

    /* Play sound at popcylinder idx8 position (native SkyBoard_Update plays
     * at 0x47D0==idx8 via App+0x480 in ALL 6 cases, Ghidra-verified) */
    DWORD pop8 = *(DWORD *)((char *)ext + UNI_SKY_POPCYL_BASE + 32);
    if (pop8 && g_SoundPlay3D) {
        DWORD snd = *(DWORD *)(app + 0x480);
        if (snd) {
            g_SoundPlay3D((void *)snd,
                *(float *)(pop8 + 0x10D4),
                *(float *)(pop8 + 0x10D8),
                *(float *)(pop8 + 0x10DC), 1.0f);
        }
    }

    /* Activate popcylinders per RNG case (native switch, Ghidra-verified
     * 2026-09-11; bank UNI_SKY_POPCYL_BASE+idx*4 == native 0x47B0+idx*4).
     * NULL-guarded: file-swapped levels may lack S1s (vanilla would crash;
     * LFL skips instead). */
#define SKY_POP(i) do { int o_ = *(int *)((char *)ext + UNI_SKY_POPCYL_BASE + (i) * 4); if (o_) g_SceneSetRaceActive(o_); } while (0)
    switch (rngCase) {
    case 0:
        SKY_POP(5);
        SKY_POP(6);
        SKY_POP(9);
        SKY_POP(10);
        break;
    case 1: {
        int i3 = 0;
        int rb = RNG_call((void *)0x4F7360, 0, 5, 0);
        if (rb != -3 && -1 < rb + 3) {
            do {
                int ri = RNG_call((void *)0x4F7360, 0, 0x10, 0);
                SKY_POP(ri);
                i3++;
                rb = RNG_call((void *)0x4F7360, 0, 5, 0);
            } while (i3 < rb + 3);
        }
        break;
    }
    case 2: {
        int i;
        for (i = 0; i < 0x10; i++)
            SKY_POP(i);
        break;
    }
    case 3:
        SKY_POP(0);
        SKY_POP(1);
        SKY_POP(2);
        SKY_POP(3);
        SKY_POP(4);
        SKY_POP(7);
        SKY_POP(8);
        SKY_POP(11);
        SKY_POP(12);
        SKY_POP(13);
        SKY_POP(14);
        SKY_POP(15);
        break;
    case 4: {
        int idx = RNG_call((void *)0x4F7360, 0, 4, 0);
        SKY_POP(idx * 4);
        SKY_POP(idx * 4 + 1);
        SKY_POP(idx * 4 + 2);
        SKY_POP(idx * 4 + 3);
        break;
    }
    case 5: {
        int idx = RNG_call((void *)0x4F7360, 0, 4, 0);
        SKY_POP(idx);
        SKY_POP(4 + idx);
        SKY_POP(8 + idx);
        SKY_POP(12 + idx);
        break;
    }
    }
#undef SKY_POP
}
