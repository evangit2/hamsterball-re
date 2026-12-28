static void FireBranchTeleport(void *board, int *ball, const char *branchName, int isBranchB);
/* Chapter 4 - UniversalRenderImpl + BoardUpdate + RaceState (LevelFeatures.c lines 2815-3417) */
/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Render (Slot 24) — replaces all 15 per-level render functions
 *
 * Calls Level_RenderDynamicObjects first (the shared base render), then
 * dispatches to per-level render feature blocks based on g_renderFeatures[].
 *
 * Render blocks:
 *   REND_BUMPER:   Bumper reflective material (any file with bumper S1s)
 *   REND_WINDMILL: Tower windmill + chomper render with projection adjust
 *   REND_GLASS:    Glass transparent smasher render with render-state toggles
 *   REND_SKY_CAM:  Sky camera setup + cloud sprite + transparent objects
 * ═══════════════════════════════════════════════════════════════════════════ */

/* UniversalRender implementation — does the actual rendering work.
 * Called by the naked thunk below which handles RET 4.
 * Must be non-static for asm reference from the naked thunk. */
void ToobDiag(const char *line);
void ImpDiag(const char *msg);
void Gm_LogSkip(const char *line); /* game-dir global_mod.log "[created] ..." lines (gm_11) */
void Pennant_LazyInit(void *board); /* gm_09: first-frame flag registration */
void Pennant_TickWave(void *board); /* gm_09: per-tick pennant wave advance */
static void *Gm_DynSlotPtr(void *ext, int type, int idx);
static int Gm_DrawerCount(void *ext, int type);
static void Feature_LifterLoop(void *board); /* gm_11: lifter motion-loop replica */
void Feature_SecretPose(void *board, int level); /* gm_03: tilted-secret pose (v1.1.0) */
void Feature_TurretPose(void *board); /* gm_03: tilted-turret pose (v1.1.0) */
void Feature_GluebiePose(void *board); /* gm_03: tilted-gluebie pose (v1.1.0) */
static void RotAboutAxis(float v[3], const float ax[3], float deg);
static void AxisVecFromEulerDeg(float rx, float ry, float rz, float out[3]);
static int Gm_ComposeBaseMatrix(float *m16, float rx, float ry, float rz);
/* Sky pre-base box (native order 0x410E80: BOX then Level_RenderDynamicObjects).
 * Native draws the far-projection + cloud sprite FIRST (Z off), then the level
 * overdraws it. Running it after the base paints the Z-less sprite OVER the
 * track (reads as near fog/haze). Sky runs this before the base call. */
static void SkyBoxDraw(void *board, void *ext)
{
        DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
        if (!app || IsBadReadPtr((void *)app, 0x200)) return;
        void *gfx = *(void **)((char *)app + 0x174);
        char e70;
        if (!gfx) return;
        /* Entry RS(0x0E)/0x70C state: the tail must restore this, never
         * force 1 (entry 0 = Z-write off: head skips, tail skips). */
        e70 = *(char *)((char *)gfx + 0x70C);

        /* Set far-clip projection: near=20.0, far=50000.0 */
        if (g_GraphicsSetProjection)
            g_GraphicsSetProjection(gfx, 20.0f, 50000.0f);

        /* Toggle Z-write off around skybox/clouds (native SkyBoard_RenderDynamic
         * 0x410EC5: same 0x70C gate, fn on the gfx+0x154 sub-object's vtable
         * slot 0x32 with (0xe, 0)). Call it on the SUB-OBJECT, not gfx —
         * binary-verified: native loads [gfx+0x154] then its vtable. */
        if (e70 != 0) {
            DWORD subObj = *(DWORD *)((char *)gfx + 0x154);
            if (subObj && !IsBadReadPtr((void *)subObj, 4)) {
                DWORD *svtbl = *(DWORD **)subObj;
                if (svtbl && !IsBadReadPtr(svtbl, 0xD0)) {
                    /* NATIVE SHAPE (0x410EDB-0x410EDC): pushes (subObj, 0xE,
                     * 0), ECX=app (NOT this) + callee cleans 12 = __stdcall.
                     * __thiscall passes this in ECX (ignored) so the callee
                     * reads 0xE as the device -> d3d8 AV (the Sky Draw
                     * crash). Match native exactly: stdcall, this on stack. */
                    void (__stdcall *fnC8)(DWORD, int, int) =
                        (void (__stdcall *)(DWORD, int, int))svtbl[0x32];
                    if (fnC8) fnC8(subObj, 0xe, 0);
                }
            }
            *(char *)((char *)gfx + 0x70C) = 0;
            (*(int *)((char *)gfx + 0x7C8))++;
        }

        /* Disable culling for cloud sprite */
        if (g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(gfx, 0, 1);

        /* Render cloud sprite quad from dedicated REND_SKY_SPRITE.
         * Native parity (0x410F0F-0x410F31): sprite object is the board
         * slot, position comes from BOARD+0x4378/0x437C/0x4380 (filled by
         * the CLOUDSCAPE create branch), NOT ext (which nothing fills —
         * heap garbage -> NaN into D3D -> d3d8 crash, the Sky Draw fault). */
        if (g_SpriteRenderQuad) {
            DWORD sprite = *(DWORD *)((char *)ext + REND_SKY_SPRITE);
            float sp1 = *(float *)((char *)ext + UNI_SKY_CLOUD_X);
            float sp2 = *(float *)((char *)ext + UNI_SKY_CLOUD_Y);
            float sp3 = *(float *)((char *)ext + UNI_SKY_CLOUD_Z);
            if (sp1 == 0.0f && sp2 == 0.0f && sp3 == 0.0f) {
                sp1 = *(float *)((char *)board + 0x4378);
                sp2 = *(float *)((char *)board + 0x437C);
                sp3 = *(float *)((char *)board + 0x4380);
            }
            if (sprite) g_SpriteRenderQuad((void *)sprite, sp1, sp2, sp3, 23.0f, 0);
        }

        /* Re-enable culling */
        if (g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(gfx, 1, 1);

        /* Toggle render state back (native 0x410F55: same gate, sub-object
         * vtable slot 0x32 with (0xe, 1)). */
        if (*(char *)((char *)gfx + 0x70C) != e70) {
            DWORD subObj2 = *(DWORD *)((char *)gfx + 0x154);
            if (subObj2 && !IsBadReadPtr((void *)subObj2, 4)) {
                DWORD *svtbl2 = *(DWORD **)subObj2;
                if (svtbl2 && !IsBadReadPtr(svtbl2, 0xD0)) {
                    /* Same stdcall shape as the disable call above. */
                    void (__stdcall *fnC8b)(DWORD, int, int) =
                        (void (__stdcall *)(DWORD, int, int))svtbl2[0x32];
                    if (fnC8b) fnC8b(subObj2, 0xe, e70 ? 1 : 0);
                }
            }
            *(char *)((char *)gfx + 0x70C) = e70;
            (*(int *)((char *)gfx + 0x7C8))++;
        }

        /* Adjust projection from gfx field — native SkyBoard_RenderDynamic tail
         * (0x410F8E-0x410FAD, binary-verified): f=((f+f)*1100.0+1900.0);
         * SetProjection(gfx, 20.0, f+f). Constants are native ROM floats. */
        float fovAdjust = *(float *)((char *)gfx + 0x188);
        /* Native 0x410F8E-0x410FAD: f=((f+f)*[0x4CF6FC]+[0x4CF6F8]) doubled.
         * ROM floats: [0x4CF6FC]=1100.0, [0x4CF6F8]=1900.0 ( NOT 3284.08 —
         * 0x454D4143 was a misread address). */
        fovAdjust = (fovAdjust + fovAdjust) * 1100.0f + 1900.0f;
        if (g_GraphicsSetProjection)
            g_GraphicsSetProjection(gfx, 20.0f, fovAdjust + fovAdjust);
}

/* Bumper reflective glow (native 411380 loop): runs after base render on
 * BOTH the normal path and the glass-delegate path. The glass delegate
 * (417C00 replica below) returns before the normal bumper block, so a
 * smashup file carrying N:GLASS + N:BUMPER (Megamix) lost the glow
 * entirely. Presence-gated on COLL_FLAG_BUMPER only. */
static void BumperGlowRender(void *board, void *ext, DWORD meshWorld, int unk) {
    int bumperCount, i;
    float *litPtr;
    if (!board || !ext) return;
    if (!*(BYTE *)((char *)ext + COLL_FLAG_BUMPER)) return;
    bumperCount = *(int *)((char *)ext + UNI_BUMPER_COUNT);
    if (bumperCount <= 0 || bumperCount > BUMPER_LIT_MAX) return;
    litPtr = (float *)((char *)ext + UNI_BUMPER_LIT);
    for (i = 0; i < bumperCount; i++) {
        if (litPtr[i] != 0.0f) {
            char *slotPtr = BumperSlotPtr(ext, i);
            if (!slotPtr) continue;
            if (IsBadReadPtr(slotPtr, 0x410)) continue;
            if (*(int *)(slotPtr + 0x04) <= 0) continue;
            { DWORD itArr = *(DWORD *)(slotPtr + 0x40C);
              if (!itArr || IsBadReadPtr((void *)itArr, 4)) continue; }
            { char renderCtx[0x60];
              if (g_RenderContextInit) g_RenderContextInit(renderCtx);
              *(float *)(renderCtx + 0x10) = litPtr[i];
              *(float *)(renderCtx + 0x20) = litPtr[i];
              *(DWORD *)(renderCtx + 0x04) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x08) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x0C) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x14) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x18) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x1C) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x34) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x38) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x3C) = 0x3F800000;
              *(DWORD *)(renderCtx + 0x40) = 0x3F800000;
              *(char *)(renderCtx + 0x4C) = (litPtr[i] != 1.0f) ? 1 : 0;
              { static void *bdBoard = NULL; static unsigned bdMask = 0;
                if (bdBoard != board) { bdBoard = board; bdMask = 0; }
                if (!(bdMask & (1u << (i & 31)))) { bdMask |= (1u << (i & 31));
                  DWORD ia2 = *(DWORD *)(slotPtr + 0x40C);
                  DWORD it0 = (ia2 && !IsBadReadPtr((void *)ia2, 4)) ? *(DWORD *)ia2 : 0;
                  DWORD itv = (it0 && !IsBadReadPtr((void *)it0, 4)) ? *(DWORD *)it0 : 0;
                  char bd[384];
                  DWORD mw4 = (meshWorld && !IsBadReadPtr((void *)meshWorld, 8)) ? *(DWORD *)((char *)meshWorld + 4) : 0;
                  DWORD it83c = (it0 && !IsBadReadPtr((void *)(it0 + 0x83C), 4)) ? *(DWORD *)(it0 + 0x83C) : 0xDEAD;
                  DWORD mw7c4 = (mw4 && !IsBadReadPtr((void *)(mw4 + 0x7C4), 4)) ? *(DWORD *)(mw4 + 0x7C4) : 0xDEAD;
                  DWORD un7c4 = (!IsBadReadPtr((void *)unk, 0x7C8)) ? *(DWORD *)((char *)unk + 0x7C4) : 0xDEAD;
                  DWORD it858 = (it0 && !IsBadReadPtr((void *)(it0 + 0x858), 4)) ? *(DWORD *)(it0 + 0x858) : 0;
                  DWORD it4v = (it0 && !IsBadReadPtr((void *)(it0 + 4), 4)) ? *(DWORD *)(it0 + 4) : 0xDEAD;
                  wsprintfA(bd, "BUMPERDRAW i=%d lit100=%d slotCnt=%d item0=0x%08X itemVt=0x%08X mw=0x%08X unk=%p mw4=0x%08X it83C=0x%08X mw7C4=0x%08X unk7C4=0x%08X it858=0x%08X it4=%d", i, (int)(100.0f*litPtr[i]), *(int *)(slotPtr + 4), it0, itv, meshWorld, (void *)unk, mw4, it83c, mw7c4, un7c4, it858, (int)it4v);
                  Gm_LogSkip(bd); } }
              if (!IsBadReadPtr((void *)unk, 0x800))
                  *(void **)((char *)unk + 0x7C0) = renderCtx;
              if (meshWorld && !IsBadReadPtr((void *)meshWorld, 0x54)) {
                  DWORD *vtbl = *(DWORD **)meshWorld;
                  if (vtbl) {
                      void (__thiscall *fn)(DWORD, DWORD) = (void (__thiscall *)(DWORD, DWORD))vtbl[0x14];
                      if (fn) fn((DWORD)meshWorld, (DWORD)slotPtr);
                  }
              }
              if (g_Matrix4Identity) g_Matrix4Identity(renderCtx);
            }
        }
    }
    if (!IsBadReadPtr((void *)unk, 0x800))
        *(void **)((char *)unk + 0x7C0) = NULL;
}

void UniversalRenderImpl(void *board, int unk) {
    if (!board || !g_RenderDynamicObjects) return;
    if (IsBadReadPtr(board, 4)) return;
    /* BISECT reverted */
    /* Teardown gate (v34): close-window + non-menu board = dying board.
     * Skip entirely (no base call) — base walks dead ball lists.
     * v39.11 FIX (user box: every level after the first white-screens):
     * the gate was the whiteout. On the real loader the host never calls
     * scene_end/level_start (vtable[15]/[16] are HB+ events the loader
     * may not fire per race), so g_inCloseWindow stayed 1 forever after
     * level 1's teardown, and EVERY subsequent race board rendered
     * nothing (early return, no base call) while building fine. Rig
     * harness never showed it (its pump never sets close-window).
     * The gate's purpose was protecting the DYING board's last frames;
     * a board with a live ext + fresh meshWorld is not dying. Open the
     * window whenever a render arrives for a board that has an ext
     * (GetBoardExt non-NULL): creates have run, balls are valid. */
    { int lvl0 = GetCurrentLevel(board);
      if (g_inCloseWindow && lvl0 != 0) {
          void *ex0 = GetBoardExt(board);
          if (ex0) g_inCloseWindow = 0;
          else return;
      } }

    int level = GetCurrentLevel(board);
    void *ext = GetBoardExt(board);
    /* Retired: native scene-render fast path (no native-built boards exist;
     * every content renders below). Glass keeps its presence-gated native
     * pane delegate (N:GLASS flag), which is data-driven, not a build path. */
    if (!ext || level == 0) {
        /* Degrade to base render, never blank: ext can miss on teardown
         * races / map pressure while the board is still drawn, and level 0
         * (menu shell) still needs the base draw. */
        if (board) g_RenderDynamicObjects(board, unk);
        return;
    }

    /* Tower content (any slot): clean-room render below (faithful to native
     * 0x40DFA0 as re-derived 2026-10-23: method-this is the timer object,
     * chomper via board+0x4390 vtbl[7]). Native delegation removed. */
    /* Glass slot-24: delegate to native 0x417C00 via orig[12]. It does base +
     * the full multi-buffer pane-timer sequence (3+ bufs, dual dev-v7 per
     * pane). The single-buffer replica was structurally wrong and each
     * partial fix risked wrong draws. Gate is presence-only (N:GLASS flag):
     * disasm 2026-11-26 proves 0x417C00 reads ZERO globals/slot state —
     * every input is SMASHER-written board slots (0x436C/70/74 + 0x4384 +
     * 0x438C flag / 0x4378/7C/80 + 0x4388 + 0x438D flag, create-mirrored
     * from SMASHER1/2 S1s on any board, any slot) + app devices + the
     * hook-filled DAT + render ctx. No level==12, no content gate. Boards
     * with the flag but no SMASHERs feed zeros (degenerate scale-0 panes,
     * nothing drawn, no crash) — same inputs the replica consumed. */
    if (ext && *(BYTE *)((char *)ext + COLL_FLAG_GLASS)) {
        /* v39.30b: native pane slots (+0x436C..) get zeroed somewhere
         * between our post-Setup refill and the first render (rig:
         * fill p1 correct, REND p1=0,0,z). Re-fill from ext mirrors here,
         * right before the delegate reads them. Idempotent. */
        /* MASHUP GUARD (Megamix): on pillar boards board+0x436C is the
         * Sky pillar MeshNode (ext REND_SKY_MESH). Writing pane floats
         * here stomps the pointer every frame; pillar render's ext-first
         * fallback never reads it (ext wins), but native Glass delegate
         * reads +0x436C as PANES — correct — while pillar render reads
         * ext — also correct. The stomp only hurts if something reads
         * board+0x436C as mesh. SkySceneTails/gm_04 pillar block avoid
         * that (ext-first). Keep refill unconditional: glass correctness
         * (native delegate input) outranks the unused board mirror. */
        /* Mashup guard: board+0x436C..0x4380 overlap pointer slots on
         * non-glass families (pillar mesh, beam mesh ptr, ...). Only
         * refill when no drawbridge exists (ext count 0 = stock glass). */
        /* Mashup key: a REAL drawbridge object exists (drawer type 6
         * present), NOT the shared LIST_2 count -- catapult/mace/saw2
         * append to LIST_2 too (OFF_CATAPULT_LIST == UNI_LIST_2), so
         * stock Glass... no: stock Glass has none of those, but Tower-
         * family S1s on a glass board (Megamix) must not be mistaken
         * for a drawbridge. Drawer count is presence-true. */
        int dbCount = Gm_DrawerCount(ext, 6);
        /* Spinner-list guard: +4380..+4388 are live AthenaList header fields
         * (vt/cnt/items) whenever Expert spinners exist — pane floats there
         * re-stomp the repair (crash 0001:00038A4B). Pane tails read ext. */
        if (GetBoardFeat(board) & FEAT_EXPERT_LISTS) dbCount = 1;
        /* Per-slot guard: never overwrite a live plain-MeshWorld pointer
         * (vt 4D8FB0) with pane floats -- tower-family slots reuse
         * +0x436C..+0x4380 as mesh pointers. Pane tails read from ext. */
        { DWORD mwVt = g_moduleBase + 0xD8FB0;
          #define GM_LIVE_MW(off_) (BoardHasOffset(board, off_, 4) && *(DWORD *)((char *)board + off_) && !IsBadReadPtr(*(void **)((char *)board + off_), 4) && *(DWORD *)(*(void **)((char *)board + off_)) == mwVt)
        if (dbCount == 0 && BoardHasOffset(board, 0x436C, 16)) {
            /* v39.92: unconditional on glass boards. The LIVE_MW skip trusted
             * stale pointers left on the reused board block by prior races
             * (Tournament reuses one board address; +0x436C/70 held earlier
             * races' mesh-ptrs with MeshWorld vt) -> native pane 1 read
             * pointer bits as position = invisible leftmost smasher.
             * dbCount==0 + COLL_FLAG_GLASS means these slots ARE pane
             * floats by native definition (mashup protection stays above). */
            *(float *)((char *)board + 0x436C) = *(float *)((char *)ext + REND_GLASS_S1_X);
            *(float *)((char *)board + 0x4370) = *(float *)((char *)ext + REND_GLASS_S1_Y);
            *(float *)((char *)board + 0x4374) = *(float *)((char *)ext + REND_GLASS_S1_Z); /* glass-flag path: slot is pane1 Z here (native 417C81 reads it); the live-MW test kept stale width bits = invisible pane */
            /* board+0x4374 NOT refilled: on tower-family boards the native
             * drawbridge slot18 (0x43F2F0) reads it as a POINTER (beam mesh
             * object arg to 075AA0). Writing SMASHER1 Z float bits there
             * (Megamix) made it a wild pointer -> crash 74C2B. Pane tail
             * reads Z from ext instead. */
            *(DWORD *)((char *)board + 0x4384) = *(DWORD *)((char *)ext + REND_GLASS_TRANSP1);
        }
        if (dbCount == 0 && BoardHasOffset(board, 0x438C, 1)) *(BYTE *)((char *)board + 0x438C) = *(BYTE *)((char *)ext + REND_GLASS_FLAG1);
        if (dbCount == 0 && BoardHasOffset(board, 0x4378, 16)) {
            *(float *)((char *)board + 0x4378) = *(float *)((char *)ext + REND_GLASS_S2_X);
            *(float *)((char *)board + 0x437C) = *(float *)((char *)ext + REND_GLASS_S2_Y);
            if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) *(float *)((char *)board + 0x4380) = *(float *)((char *)ext + REND_GLASS_S2_Z);
            *(float *)((char *)board + 0x4388) = *(float *)((char *)ext + REND_GLASS_TRANSP2);
        }
        if (dbCount == 0 && BoardHasOffset(board, 0x438D, 1)) *(BYTE *)((char *)board + 0x438D) = *(BYTE *)((char *)ext + REND_GLASS_FLAG2);
          #undef GM_LIVE_MW
        }
        /* Native Glass slot18 tail (0x417721) arms every ball's
         * +0x280 reflect flag; universal balls never get it. Arm here
         * (cheap, idempotent) so late spawns/respawns are covered. */
        GlassBallReflectArm(board, ext);
        /* Pane replica (native 417C00 tail, ext-sourced inputs): delegate
         * bisect proved the swirl tint persists under the fully-native
         * path too, so the replica is not the tint source — and native
         * reads board slots that hold live pointers on mashup boards
         * (panes at origin). Replica it is, with native head/tail. */
        /* (Bounds precompute removed: GlassBonus device bounds are
         * file-static (centre/radius identical on both levels) and
         * the gate passes from frame 1 on vanilla — not the cause.
         * Flicker in that build came from forcing them here.) */
        /* Native tail only on non-mashup boards: it reads pane pos/timer
         * from board slots (0x436C..0x438D) which mashup families own.
         * On mashups the ext-sourced replica below draws both panes. */
        if (dbCount == 0 && (*(BYTE *)((char *)ext + REND_GLASS_HAVE1) || *(BYTE *)((char *)ext + REND_GLASS_HAVE2))) {
            /* Any-pane-present gate: native 0x417C00 draws BOTH panes
             * from board slots (zeros when no SMASHERs -> origin pane).
             * With neither S1 present, stay on the base render. */
            Render_t fnNative = (Render_t)(g_moduleBase + 0x17C00);
            if (fnNative) fnNative(board, unk);
            else g_RenderDynamicObjects(board, unk);
        } else {
            g_RenderDynamicObjects(board, unk);
        }
        /* (slot24-order probe done 2026-12-19: unk==mw+4 gfx, entry6FC=1
         * steady both levels; see GLASS_BALL_REFLECTION_SYSTEM.md) */

        /* Native head consume (417C2C): gfx+0x70C set -> RS(0x0E)=0, tick, clear. */
        if (unk && !IsBadReadPtr((void *)unk, 0x800) && *(BYTE *)((char *)unk + 0x70C)) {
            DWORD devH = *(DWORD *)((char *)unk + 0x154);
            if (devH && !IsBadReadPtr((void *)devH, 4)) { DWORD *dvH = *(DWORD **)devH; if (dvH && !IsBadReadPtr(dvH, 0xD0)) { void (__thiscall *rsH)(DWORD, DWORD, DWORD, DWORD) = (void (__thiscall *)(DWORD, DWORD, DWORD, DWORD))dvH[50]; if (rsH) rsH(dvH, devH, 0x0E, 0); } }
            *(DWORD *)((char *)unk + 0x7C8) += 1;
            *(BYTE *)((char *)unk + 0x70C) = 0;
        }
        /* PANEON probe (leave caches alone): log gfx state at pane
         * entry + force the scene's shader mode (45DFE0: Clear flags
         * 0x152 = stencil+depth, texture stages) so pane binds run
         * natively. Then log post-panes state. */
        /* (No mode forcing here: rig A/B proved mode2 forcing makes the
         * SWIRL shiny instead — 470150's +459==1 branch shares the
         * DrawPrimitiveUP present path. Native order preserved.) */
        {
            DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
            if (app && !IsBadReadPtr((void *)app, 0x600)) {
            typedef void (__thiscall *T57AD0)(void *);
            typedef DWORD (__thiscall *T57C60)(void *, float);
            T57AD0 fAD0 = (T57AD0)(g_moduleBase + 0x57AD0);
            T57C60 fC60 = (T57C60)(g_moduleBase + 0x57C60);
            typedef void (__thiscall *T57A40)(void *);
            T57A40 fInit = (T57A40)(g_moduleBase + 0x57A40);
            int i;
            for (i = 0; i < 2; i++) {
                /* Presence gate (see glass_render): no SMASHER S1 for
                 * this pane => skip; ext pos is 0 and would draw at the
                 * world origin. */
                if (!*(BYTE *)((char *)ext + (i ? REND_GLASS_HAVE2 : REND_GLASS_HAVE1))) continue;
                /* Ext-sourced inputs (mashup-safe; HEAD replica read
                 * board slots, valid only where refill ran). */
                float px = *(float *)((char *)ext + (i ? REND_GLASS_S2_X : REND_GLASS_S1_X));
                float py = *(float *)((char *)ext + (i ? REND_GLASS_S2_Y : REND_GLASS_S1_Y));
                float pz = *(float *)((char *)ext + (i ? REND_GLASS_S2_Z : REND_GLASS_S1_Z));
                /* Mashup (Megamix: drawbridge + glass): ALWAYS ext-sourced.
                 * Native reads board slots; on mashup boards 0x4384/88
                 * hold bridge state, so native draws a pane at origin
                 * with a junk timer (user-reported ghost smasher). */
                float pr = *(float *)((char *)ext + (i ? REND_GLASS_TRANSP2 : REND_GLASS_TRANSP1));
                BYTE fg = *(BYTE *)((char *)ext + (i ? REND_GLASS_FLAG2 : REND_GLASS_FLAG1));
                char bufA[256];
                DWORD prod = 0;
                /* Native sequence (417C5D): AD0(buf) -> C60(buf+4, pr)
                 * -> pos(buf+12 vt[2]) -> dev-v7(buf+4). No prime draw
                 * (native has none; the old prime drew the raw buffer
                 * and left device state that swallows the real draw).
                 * 457AD0 never writes [0] (timer vtable): native buffers
                 * carry 0x457A40-init'd vtables from the EH frame (0x417C10
                 * area). Init first or stack garbage kills vt[2]. */
                if (fInit) fInit(bufA);
                if (fAD0 && fC60) {
                    fAD0(bufA);
                    prod = fC60(bufA + 4, pr);
                }
                if (!IsBadReadPtr((void *)(bufA + 12), 0x10)) {
                    DWORD sv = *(DWORD *)(bufA + 12);
                    if (sv && !IsBadReadPtr((void *)sv, 0x10)) {
                        void (__thiscall *p2)(DWORD, float, float, float) =
                            (void (__thiscall *)(DWORD, float, float, float))(*(DWORD *)sv + 8);
                        if (p2) p2((DWORD)(bufA + 12), px, py, pz);
                    }
                }
                {
                    DWORD dev = *(DWORD *)(app + (fg ? 0x588 : 0x584));
                    if (dev && !IsBadReadPtr((void *)dev, 0x20)) {
                        DWORD *dv = *(DWORD **)dev;
                        if (dv && !IsBadReadPtr((void *)dv, 0x20)) {
                            void (__thiscall *d7)(DWORD, DWORD, DWORD) =
                                (void (__thiscall *)(DWORD, DWORD, DWORD))dv[7];
                            if (d7) d7(dev, (DWORD)(bufA + 4), 0);
                        }
                    }
                }
                (void)prod;
            }
            }
        }
        /* RS restore tail (417D74+): ECX=*(gfx+0x154) vt, vt[50](dev,0x0E,1). */
        if (unk && !IsBadReadPtr((void *)unk, 0x7CC) && *(unsigned char *)(unk + 0x70C) != 1) {
            DWORD dev4 = *(DWORD *)(unk + 0x154);
            if (dev4 && !IsBadReadPtr((void *)dev4, 4)) { DWORD *dv4 = *(DWORD **)dev4; if (dv4 && !IsBadReadPtr(dv4, 0xD0)) { void (__thiscall *rs4)(DWORD, DWORD, DWORD, DWORD) = (void (__thiscall *)(DWORD, DWORD, DWORD, DWORD))dv4[50]; if (rs4) rs4(dv4, dev4, 0x0E, 1); } }
            *(unsigned char *)(unk + 0x70C) = 1;
            *(DWORD *)(unk + 0x7C8) += 1;
        }
        /* (RS37 window removed: no effect — see PANEDIAG2.) */
        { DWORD mwG = *(DWORD *)((char *)board + BOARD_MESHWORLD);
          BumperGlowRender(board, ext, mwG, unk); }
        return;
    }

    /* Sky native order: box BEFORE the level (sprite overdrawn correctly).
     * The shared flow runs base first; Sky pre-runs its box here, then the
     * post-base block skips via skyPreRan. Only Sky sets REND_SKY_SPRITE. */
    int skyPreRan = 0;
        if (ext && *(DWORD *)((char *)ext + REND_SKY_SPRITE) != 0) {
        SkyBoxDraw(board, ext);
        skyPreRan = 1;
    }

    /* Glass reflect diag (2026-12-15): log slot18 gate state once per
     * board so the live run shows exactly which native gate fails.
     * (434-stomp / 6FC / RS57 theories all tested dead; see log.) */
    if (ext && *(BYTE *)((char *)ext + COLL_FLAG_GLASS)) {
        static int gdiagB2 = 0;
        if ((int)board != gdiagB2 && BoardHasOffset(board, BOARD_MESHWORLD, 4)) {
            DWORD mw0 = *(DWORD *)((char *)board + BOARD_MESHWORLD);
            if (mw0 && !IsBadReadPtr((void *)mw0, 0x480)) {
                void *gfx0 = *(void **)((char *)mw0 + 4);
                DWORD par0 = *(DWORD *)((char *)mw0 + 0x47C);
                char gd2[256];
                gdiagB2 = (int)board;
                wsprintfA(gd2, "[glassdiag] mw=%08X par=%08X mw434=%d par434=%d mw430=%d child434=%d gfx6FC=%08X\r\n",
                    mw0, par0,
                    !IsBadReadPtr((void *)mw0, 0x438) ? *(BYTE *)((char *)mw0 + 0x434) : -1,
                    (par0 && !IsBadReadPtr((void *)par0, 0x438)) ? *(BYTE *)((char *)par0 + 0x434) : -1,
                    *(BYTE *)((char *)mw0 + 0x430),
                    0, 0);
                Gm_LogSkip(gd2);
                (void)gfx0;
            }
        }
    }

    /* Call shared base render (Level_RenderDynamicObjects) — forward gfx ctx (native ret $0x4) */
    g_RenderDynamicObjects(board, unk);

    /* Sky magnifier (native Sky render 0x4110A0, binary-verified:
     * shared base (0x40B600) THEN magnifier->vtable[2] (0x4362D0, timer/
     * matrix-compose draw prelude) when difficulty (App+0x23C) != 0.
     * Object presence-gated (MAGNIFYER S1 build) — no content gate,
     * same as native. This call was missing: update tick + collision
     * ran, but nothing ever drew the glass. */
    { DWORD mapp = *(DWORD *)((char *)board + BOARD_APP_PTR);
      if (mapp && !IsBadReadPtr((void *)mapp, 0x240) && *(int *)(mapp + APP_DIFFICULTY) != 0) {
          DWORD mgObj = 0;
          /* v39.92: EXT FIRST. board+0x47AC is a mirror that goes stale on
           * the reused Tournament board block (previous race's object);
           * ext is authoritative (fresh-zeroed per ctor, built per load). */
          mgObj = *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS);
          if (!mgObj && BoardHasOffset(board, 0x47AC, 4) &&
              !IsBadReadPtr((void *)((char *)board + 0x47AC), 4))
              mgObj = *(DWORD *)((char *)board + 0x47AC);
          { static int magB = 0;
            if (magB != (int)board) { magB = (int)board;
              char mg[96];
              wsprintfA(mg, "[mag] obj=0x%X\r\n", mgObj);
              Gm_LogSkip(mg); } }
          if (mgObj && !IsBadReadPtr((void *)mgObj, 4)) {
              DWORD *mvt = *(DWORD **)mgObj;
              if (mvt && !IsBadReadPtr((void *)mvt, 12)) {
                  void (__fastcall *mfn)(DWORD) = (void (__fastcall *)(DWORD))mvt[2];
                  /* v39.21 SKY FIX (native-exact): native Sky render
                   * (0x4110BD-0x4110C5) calls vtbl[2] as __thiscall with
                   * NO stack args and ret 0: ECX = *board+0x47AC, call
                   * *vtbl[2]. Callee 0x4362D0 reads ONLY ECX fields
                   * (+0x24 scale, +0x20/+0x10 pos, +0x8 mesh, +0xC/+0x4)
                   * and RETs plain. Our __fastcall AND __thiscall-with-
                   * dummy-arg each pushed/popped a stack arg the callee
                   * never cleans (ret 0): ESP drifted +4 per frame,
                   * corrupting the stack until AV (on-box 0001:0003535A).
                   * Hand-rolled asm matches native byte-for-byte:
                   * ECX=obj, call *fn, no stack args. */
                  { /* v1.0.0: dropped stale uninitialized-sm2 diag (read garbage
                     * via strlen every frame); b4370 refill logic below stands alone. */ }
                  if (mfn) {
                      /* v39.26 SKY FIX (on-box verified fault): 0x4362D0's
                       * tail derefs *(board+0x4370) UNCONDITIONALLY
                       * (0x436354-0x43635A: mesh=(board+0x4370), call
                       * *mesh->vtbl[7]). On universal boards +0x4370 is
                       * the SMASHER float Y (0.0) — NULL deref. Native Sky
                       * ctor stores the skypillar MeshNode there
                       * (0x41FA85). Fill it from the pillar mesh node
                       * (ext REND_SKY_MESH, built by SkySceneTails) when
                       * the slot is empty/invalid — guarded, once. */
                      if (BoardHasOffset(board, 0x4370, 4)) {
                          DWORD cur4370 = *(DWORD *)((char *)board + 0x4370);
                          /* v39.92: also refill when slot holds a STALE pointer
                           * (valid heap ptr from a previous race on this reused
                           * board block): if ext already has the magglass mesh
                           * and board disagrees, board loses. */
                          { DWORD havePm = *(DWORD *)((char *)ext + UNI_MAGGLASS_MESH);
                            if (havePm && !IsBadReadPtr((void *)havePm, 8) && cur4370 != havePm)
                                *(DWORD *)((char *)board + 0x4370) = havePm; }
                          cur4370 = *(DWORD *)((char *)board + 0x4370);
                          if (!cur4370 || IsBadReadPtr((void *)cur4370, 8)) {
                              /* v39.28: native Sky ctor stores the
                               * MAGNIFYINGGLASS MeshNode at +0x4370
                               * (0x41FA85, path 0x4D0F78) — the mesh
                               * 0x4362D0 draws. v39.27 wrongly used the
                               * skypillar node (pole mesh on screen).
                               * Build/fetch the magnifyingglass node via
                               * S1EnsureMeshNode into ext REND_SKY_MESH?
                               * NO — REND_SKY_MESH is the pillar node
                               * (gm_07). Use a scratch ext slot:
                               * UNI_MAGNIFYING_GLASS holds the magnifier
                               * OBJECT, not its mesh. Defined locally. */
                              extern void *S1EnsureMeshNodeShim(void *, void *, DWORD, const char *);
                              DWORD pm = *(DWORD *)((char *)ext + UNI_MAGGLASS_MESH);
                              if (!pm || IsBadReadPtr((void *)pm, 8)) {
                                  pm = (DWORD)S1EnsureMeshNodeShim(board, ext, UNI_MAGGLASS_MESH, "meshes\\magnifyingglass");
                              }
                              if (pm && !IsBadReadPtr((void *)pm, 8)) {
                                  *(DWORD *)((char *)board + 0x4370) = pm;
                              }
                          }
                      }
                      /* v39.23: re-enable with native-exact asm; v39.22's
                       * skip proved Sky renders without the magnifier.
                       * Fault hunt continues in 0x4362D0's tail (mesh draw
                       * at board+0x4370). Keep the skip line in history. */
                      __asm__ volatile (
                          "movl %[obj], %%ecx\n\t"
                          "call *%[fn]\n\t"
                          : : [obj] "m" (mgObj), [fn] "r" (mfn)
                          : "eax", "ecx", "edx", "memory");
                      /* v39.22 BISECT: skip the magnifier draw entirely.
                       * Three calling shapes (__fastcall, __thiscall+arg,
                       * native asm) all fault INSIDE 0x4362D0 at the same
                       * spot — the callee's own field reads are fine
                       * (magwords verified). Remaining suspects: its
                       * Timer-class helpers (0x457AD0 identity-init is
                       * benign) or the final mesh draw at board+0x4370.
                       * If Sky then renders, magnifier-draw is the fault
                       * and we fix its inputs; if it still faults, the
                       * fault is later (pillars) and magcall was innocent. */
                  }
              } } } }

    DWORD meshWorld = *(DWORD *)((char *)board + BOARD_MESHWORLD);

    /* Compute render features dynamically based on what's actually enabled.
     * No hardcoded per-level defaults — any render feature can be used on any
     * level as long as the required objects/events are present. */
    DWORD features = 0;

    /* REND_BUMPER: active when N:BUMPER names are in the file bytes.
     * (Dead native-Toob second half removed 2026-11-25: it required
     * UNI_NATIVE_CTOR=1, always 0. Toob's N:BUMPER1-8 flow through the
     * same file-scan as everyone else.) */
    if (*(BYTE*)((char*)ext + COLL_FLAG_BUMPER))
        features |= REND_BUMPER;

    /* REND_WINDMILL/CHOMPER/TURRET: each tower segment gated on its own S1 / render pointer.
     * WINDMILL S1 -> REND_TOWER_WINDMILL, CHOMPER S1 -> REND_TOWER_CHOMPER, TURRET* S1 -> REND_TOWER_TURRET */
    if (*(DWORD *)((char *)ext + REND_TOWER_WINDMILL) != 0)
        features |= REND_WINDMILL;
    if (*(DWORD *)((char *)ext + REND_TOWER_CHOMPER) != 0)
        features |= REND_CHOMPER;
    if (*(DWORD *)((char *)ext + REND_TOWER_TURRET) != 0)
        features |= REND_TURRET;


    /* REND_GLASS: active when N:GLASS collision event is enabled for this level */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_GLASS))) {
        features |= REND_GLASS;
    }

    /* REND_SKY_BOX: skybox + cloud sprite (CLOUDSCAPE S1). Points 1-3: projection, cull, sprite quad */
    if (*(DWORD *)((char *)ext + REND_SKY_SPRITE) != 0)
        features |= REND_SKY_BOX;
    /* REND_SKY_LIST: transparent object list (point 4) — only if list has objects or mesh exists */
    {
        int skyCount = *(int *)((char *)ext + REND_SKY_LIST + 4);
        DWORD skyMesh = *(DWORD *)((char *)ext + REND_SKY_MESH);
        if (skyCount > 0 || skyMesh != 0)
            features |= REND_SKY_LIST;
    }

    /* (Dead SKYRENDER diag removed 2026-11-25: it called the retired
     * SkyDiag stub. Render presence comes from REND_SKY_* above.) */

    if (!features) return;

    /* ── Bumper Reflective Render (presence-gated, no level numbers) ──
     * Faithful to native Scene_RenderReflectiveObjects7 (0x411380): one
     * slot per bumper, lit drives the flash, ctx layout matches native,
     * ctx pointer on GFX+0x7C0. Runs whenever REND_BUMPER is set, which
     * requires N:BUMPER names in the file bytes (harvested by the
     * file-scan into the collision table, meshes pulled by the collect)
     * — files without bumpers can never set it, so no level
     * list is needed. Same meshes, same stride, same vtbl[0x14]
     * call. Old replica used a fixed ext slot + undersized ctx + board+0x7C0
     * (Draw crash + no flash). Capacity is dynamic: UNI_BUMPER_COUNT. */
    if (features & REND_BUMPER) {
        { static void *bpBoard = NULL;
          if (bpBoard != board) { bpBoard = board;
            int bcnt0 = *(int *)((char *)ext + UNI_BUMPER_COUNT);
            char bp[224]; float *lp0 = (float *)((char *)ext + UNI_BUMPER_LIT);
            wsprintfA(bp, "BUMPERREND board=%p count=%d lit8=(%d,%d,%d,%d,%d,%d,%d,%d)", board, bcnt0,
              (int)(100.0f*lp0[0]),(int)(100.0f*lp0[1]),(int)(100.0f*lp0[2]),(int)(100.0f*lp0[3]),(int)(100.0f*lp0[4]),(int)(100.0f*lp0[5]),(int)(100.0f*lp0[6]),(int)(100.0f*lp0[7]));
            Gm_LogSkip(bp); } }
        BumperGlowRender(board, ext, meshWorld, unk);
    }

    /* ── Tower Render — split per reference (WINDMILL / CHOMPER / TURRET tower) ──
     * Each segment only runs if its S1 was present (WINDMILL, CHOMPER, TURRET*).
     * Original combined them under one flag; now gated individually.
     * Inner per-pointer checks stay, outer is OR of all three so a level with
     * only CHOMPER still renders it. */
    if (features & (REND_WINDMILL | REND_CHOMPER | REND_TURRET)) {
        /* Faithful Tower render (native 0x40DFA0). The 68B timer T is a
         * composite: Gfx fns take SUB-OBJECT this-pointers, not T+0 —
         * rotations + draw matrix use T+4, wave uses T+8, scale/position
         * use T+12 (objdump: lea 0x18/0x1c/0x20(%esp) off the T at +0x14).
         * Passing T+0 everywhere misplaces every compose = upper jaw lost.
         * State floats come from ext mirrors (animated by update features);
         * object pointers/positions from native board slots. */

        char timerBuf[256];
        if (g_TimerInit && g_TimerCleanup && g_GfxScaleZ && g_GfxScaleX &&
            g_GfxSetPosition && g_WaveSin && g_Matrix44Zero) {
            if (g_TimerInit) g_TimerInit(timerBuf);
            void *rotM = (void *)(timerBuf + 4);   /* rotation/draw matrix */
            void *wavC = (void *)(timerBuf + 8);   /* wave component */
            void *posC = (void *)(timerBuf + 12);  /* scale/pos component */
            DWORD *timerVtbl = *(DWORD **)timerBuf;
            void (__thiscall *scaleFn)(void *, float, float, float) = NULL;
            void (__thiscall *posFn)(void *, float, float, float) = NULL;
            if (timerVtbl) {
                scaleFn = (void (__thiscall *)(void *, float, float, float))timerVtbl[6];
                posFn = (void (__thiscall *)(void *, float, float, float))timerVtbl[2];
            }
            float chompState = *(float *)((char *)board + 0x43A0);
            float chompTimer = *(float *)((char *)ext + UNI_CHOMP_TIMER);
            float px = *(float *)((char *)board + 0x4394);
            float py = *(float *)((char *)board + 0x4398);
            float pz = *(float *)((char *)board + 0x439C);
            float liftY = *(float *)((char *)board + 0x43B0);
            DWORD chomperObj = *(DWORD *)((char *)board + 0x4390);

            /* (REND chomper_diag.txt writer retired 2026-11-25 — logs dropped
             * per user request. Draws proven live on their box.) */

            /* Pass 1 */
            if (scaleFn) scaleFn(timerBuf, 1.15f, 1.15f, 1.15f);
            /* v1.1.0: tilted singleton chomper composes Rbase*Rjaw; the
             * jaw spin axis is local Z (native ScaleZ). Identity = native. */
            { float crx = *(float *)((char *)ext + UNI_CHOMPER_ROT_X);
              float cry = *(float *)((char *)ext + UNI_CHOMPER_ROT_Y);
              float crz = *(float *)((char *)ext + UNI_CHOMPER_ROT_Z);
              if (crx!=0.0f || cry!=0.0f || crz!=0.0f) {
                  float *mC = (float *)(timerBuf + 4);
                  if (Gm_ComposeBaseMatrix(mC, crx, cry, crz)) {
                      float axC[3] = {0,0,1};
                      static const float AXc[3] = {1,0,0};
                      static const float AYc[3] = {0,1,0};
                      static const float AZc[3] = {0,0,1};
                      float c0[3] = { mC[0], mC[4], mC[8] };
                      float c1[3] = { mC[1], mC[5], mC[9] };
                      float c2[3] = { mC[2], mC[6], mC[10] };
                      if (crx!=0.0f) RotAboutAxis(axC, AXc, crx);
                      if (cry!=0.0f) RotAboutAxis(axC, AYc, cry);
                      if (crz!=0.0f) RotAboutAxis(axC, AZc, crz);
                      RotAboutAxis(c0, axC, -chompState); RotAboutAxis(c1, axC, -chompState); RotAboutAxis(c2, axC, -chompState);
                      mC[0]=c0[0]; mC[1]=c1[0]; mC[2]=c2[0];
                      mC[4]=c0[1]; mC[5]=c1[1]; mC[6]=c2[1];
                      mC[8]=c0[2]; mC[9]=c1[2]; mC[10]=c2[2];
                  } else if (g_GfxScaleZ) ScaleZ_Native(timerBuf, -chompState, 0);
              } else if (g_GfxScaleZ) ScaleZ_Native(timerBuf, -chompState, 0);
            }
            if (posFn) posFn(timerBuf, px, py, pz);
            if (g_GfxSetPosition) SetPos_Native(timerBuf, 0.0f, liftY, 0.0f);
            if (g_GfxSetPosition && g_WaveSin)
                SetPos_Native(timerBuf, 0.0f, g_WaveSin((void *)0x4F7188, chompTimer) * 10.0f, 0.0f);
            if (chomperObj && !IsBadReadPtr((void *)chomperObj, 4)) {
                DWORD *cvtbl = *(DWORD **)chomperObj;
                if (cvtbl && !IsBadReadPtr(cvtbl, 32) && cvtbl[7]) {
                    void (__thiscall *chompRender)(void *, void *, int) =
                        (void (__thiscall *)(void *, void *, int))cvtbl[7];
                    chompRender((void *)chomperObj, timerBuf, 0);
                }
            }
            /* Pass 2: reset the matrix (native 0x40E094), then rebuild:
             * ScaleX(180), offset jaw, same draws. */
            g_Matrix44Zero((int *)timerBuf);
            if (scaleFn) scaleFn(timerBuf, 1.15f, 1.15f, 1.15f);
            /* v1.1.0 pass 2: same Tilted compose, then the 180 mirror. */
            { float crx = *(float *)((char *)ext + UNI_CHOMPER_ROT_X);
              float cry = *(float *)((char *)ext + UNI_CHOMPER_ROT_Y);
              float crz = *(float *)((char *)ext + UNI_CHOMPER_ROT_Z);
              if (crx!=0.0f || cry!=0.0f || crz!=0.0f) {
                  float *mC = (float *)(timerBuf + 4);
                  if (Gm_ComposeBaseMatrix(mC, crx, cry, crz)) {
                      float axC[3] = {0,0,1};
                      static const float AXc2[3] = {1,0,0};
                      static const float AYc2[3] = {0,1,0};
                      static const float AZc2[3] = {0,0,1};
                      float c0[3] = { mC[0], mC[4], mC[8] };
                      float c1[3] = { mC[1], mC[5], mC[9] };
                      float c2[3] = { mC[2], mC[6], mC[10] };
                      if (crx!=0.0f) RotAboutAxis(axC, AXc2, crx);
                      if (cry!=0.0f) RotAboutAxis(axC, AYc2, cry);
                      if (crz!=0.0f) RotAboutAxis(axC, AZc2, crz);
                      RotAboutAxis(c0, axC, -chompState); RotAboutAxis(c1, axC, -chompState); RotAboutAxis(c2, axC, -chompState);
                      mC[0]=c0[0]; mC[1]=c1[0]; mC[2]=c2[0];
                      mC[4]=c0[1]; mC[5]=c1[1]; mC[6]=c2[1];
                      mC[8]=c0[2]; mC[9]=c1[2]; mC[10]=c2[2];
                  } else if (g_GfxScaleZ) ScaleZ_Native(timerBuf, -chompState, 0);
              } else if (g_GfxScaleZ) ScaleZ_Native(timerBuf, -chompState, 0);
            }
            if (g_GfxScaleX) ScaleX_Native(timerBuf, 180.0f);
            if (g_GfxSetPosition) SetPos_Native(timerBuf, -35.0f, 0.0f, 0.0f);
            if (posFn) posFn(timerBuf, px, py, pz);
            if (g_GfxSetPosition) SetPos_Native(timerBuf, 0.0f, liftY, 0.0f);
            if (g_GfxSetPosition && g_WaveSin)
                SetPos_Native(timerBuf, 0.0f, g_WaveSin((void *)0x4F7188, chompTimer) * 10.0f, 0.0f);
            /* Pass-2 draw with culling OFF for the 180-mirrored copy:
             * mirrored winding is backface-culled under LFL's phase
             * states (native draws with culling effectively off here). */
            {
                void *pgfx = NULL;
                DWORD papp = *(DWORD *)((char *)board + BOARD_APP_PTR);
                if (papp && !IsBadReadPtr((void *)papp, 0x600))
                    pgfx = *(void **)((char *)papp + 0x174);
                if (pgfx && g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(pgfx, 0, 1);
                if (chomperObj && !IsBadReadPtr((void *)chomperObj, 4)) {
                    DWORD *cvtbl = *(DWORD **)chomperObj;
                    if (cvtbl && !IsBadReadPtr(cvtbl, 32) && cvtbl[7]) {
                        void (__thiscall *chompRender)(void *, void *, int) =
                            (void (__thiscall *)(void *, void *, int))cvtbl[7];
                        chompRender((void *)chomperObj, timerBuf, 0);
                    }
                }
                if (pgfx && g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(pgfx, 1, 1);
            }
            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
    }

    /* Global Mod: chomper drawers #1+ (shared mesh, own jaw/lift/pos).
     * Update runs in Feature_ChomperStates; draw here in render phase. */
    {
        void *extc = GetBoardExt(board);
        int ncc = Gm_DrawerCount(extc, 9);
        if (ncc > 1 && g_TimerInit && g_TimerCleanup && g_GfxScaleZ && g_GfxScaleX &&
            g_GfxSetPosition && g_WaveSin && g_Matrix44Zero) {
            DWORD cmesh = extc ? *(DWORD *)((char *)extc + UNI_CHOMPER_MESH) : 0;
            if (!cmesh && board) cmesh = *(DWORD *)((char *)board + 0x4390);
            if (cmesh && !IsBadReadPtr((void *)cmesh, 4)) {
                float cTimer = extc ? *(float *)((char *)extc + UNI_CHOMP_TIMER) : 0.0f;
                float adj = 0.0f;
                int ci2;
                if (g_moduleBase) adj = *(float *)(g_moduleBase + 0xCF370);
                for (ci2 = 1; ci2 < ncc; ci2++) /* v39.3: last 64 clamp */ {
                    void *slot = Gm_DynSlotPtr(extc, 9, ci2);
                    if (!slot) continue;
                    { float *w = (float *)slot;
                      float jaw = w[10], liftY = w[14];
                      float px = w[3], py = w[4] - adj, pz = w[5];
                      char tbd[256];
                      if (g_TimerInit) g_TimerInit(tbd);
                      { void *rotM = (void *)(tbd + 4);
                        void *wavC = (void *)(tbd + 8);
                        void *posC = (void *)(tbd + 12);
                        DWORD *tvt = *(DWORD **)tbd;
                        void (__thiscall *scFn)(void *, float, float, float) = NULL;
                        void (__thiscall *psFn)(void *, float, float, float) = NULL;
                        (void)rotM; (void)wavC; (void)posC;
                        if (tvt) {
                            scFn = (void (__thiscall *)(void *, float, float, float))tvt[6];
                            psFn = (void (__thiscall *)(void *, float, float, float))tvt[2];
                        }
                        if (scFn) scFn(tbd, 1.15f, 1.15f, 1.15f);
                        /* v1.1.0: drawer chomper tilt compose (w[6..8]). */
                        { float crx = w[6], cry = w[7], crz = w[8];
                          if (crx!=0.0f || cry!=0.0f || crz!=0.0f) {
                              float *mC = (float *)(tbd + 4);
                              if (Gm_ComposeBaseMatrix(mC, crx, cry, crz)) {
                                  float axC[3] = {0,0,1};
                                  static const float AXc3[3] = {1,0,0};
                                  static const float AYc3[3] = {0,1,0};
                                  static const float AZc3[3] = {0,0,1};
                                  float c0[3] = { mC[0], mC[4], mC[8] };
                                  float c1[3] = { mC[1], mC[5], mC[9] };
                                  float c2[3] = { mC[2], mC[6], mC[10] };
                                  if (crx!=0.0f) RotAboutAxis(axC, AXc3, crx);
                                  if (cry!=0.0f) RotAboutAxis(axC, AYc3, cry);
                                  if (crz!=0.0f) RotAboutAxis(axC, AZc3, crz);
                                  RotAboutAxis(c0, axC, -jaw); RotAboutAxis(c1, axC, -jaw); RotAboutAxis(c2, axC, -jaw);
                                  mC[0]=c0[0]; mC[1]=c1[0]; mC[2]=c2[0];
                                  mC[4]=c0[1]; mC[5]=c1[1]; mC[6]=c2[1];
                                  mC[8]=c0[2]; mC[9]=c1[2]; mC[10]=c2[2];
                              } else if (g_GfxScaleZ) ScaleZ_Native(tbd, -jaw, 0);
                          } else if (g_GfxScaleZ) ScaleZ_Native(tbd, -jaw, 0);
                        }
                        if (psFn) psFn(tbd, px, py, pz);
                        if (g_GfxSetPosition) SetPos_Native(tbd, 0.0f, liftY, 0.0f);
                        if (g_GfxSetPosition && g_WaveSin)
                            SetPos_Native(tbd, 0.0f, g_WaveSin((void *)0x4F7188, cTimer) * 10.0f, 0.0f);
                        if (cmesh && !IsBadReadPtr((void *)cmesh, 4)) {
                            DWORD *cvt = *(DWORD **)cmesh;
                            if (cvt && !IsBadReadPtr(cvt, 32) && cvt[7]) {
                                void (__thiscall *cr)(void *, void *, int) =
                                    (void (__thiscall *)(void *, void *, int))cvt[7];
                                cr((void *)cmesh, tbd, 0);
                            }
                        }
                        if (g_Matrix44Zero) g_Matrix44Zero((int *)tbd);
                        if (scFn) scFn(tbd, 1.15f, 1.15f, 1.15f);
                        /* v1.1.0 pass 2 mirror: same tilt compose. */
                        { float crx = w[6], cry = w[7], crz = w[8];
                          if (crx!=0.0f || cry!=0.0f || crz!=0.0f) {
                              float *mC = (float *)(tbd + 4);
                              if (Gm_ComposeBaseMatrix(mC, crx, cry, crz)) {
                                  float axC[3] = {0,0,1};
                                  static const float AXc4[3] = {1,0,0};
                                  static const float AYc4[3] = {0,1,0};
                                  static const float AZc4[3] = {0,0,1};
                                  float c0[3] = { mC[0], mC[4], mC[8] };
                                  float c1[3] = { mC[1], mC[5], mC[9] };
                                  float c2[3] = { mC[2], mC[6], mC[10] };
                                  if (crx!=0.0f) RotAboutAxis(axC, AXc4, crx);
                                  if (cry!=0.0f) RotAboutAxis(axC, AYc4, cry);
                                  if (crz!=0.0f) RotAboutAxis(axC, AZc4, crz);
                                  RotAboutAxis(c0, axC, -jaw); RotAboutAxis(c1, axC, -jaw); RotAboutAxis(c2, axC, -jaw);
                                  mC[0]=c0[0]; mC[1]=c1[0]; mC[2]=c2[0];
                                  mC[4]=c0[1]; mC[5]=c1[1]; mC[6]=c2[1];
                                  mC[8]=c0[2]; mC[9]=c1[2]; mC[10]=c2[2];
                              } else if (g_GfxScaleZ) ScaleZ_Native(tbd, -jaw, 0);
                          } else if (g_GfxScaleZ) ScaleZ_Native(tbd, -jaw, 0);
                        }
                        if (g_GfxScaleX) ScaleX_Native(tbd, 180.0f);
                        if (g_GfxSetPosition) SetPos_Native(tbd, -35.0f, 0.0f, 0.0f);
                        if (psFn) psFn(tbd, px, py, pz);
                        if (g_GfxSetPosition) SetPos_Native(tbd, 0.0f, liftY, 0.0f);
                        if (g_GfxSetPosition && g_WaveSin)
                            SetPos_Native(tbd, 0.0f, g_WaveSin((void *)0x4F7188, cTimer) * 10.0f, 0.0f);
                        { void *pgfx = NULL;
                          DWORD papp = *(DWORD *)((char *)board + BOARD_APP_PTR);
                          if (papp && !IsBadReadPtr((void *)papp, 0x600))
                              pgfx = *(void **)((char *)papp + 0x174);
                          if (pgfx && g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(pgfx, 0, 1);
                          if (cmesh && !IsBadReadPtr((void *)cmesh, 4)) {
                              DWORD *cvt2 = *(DWORD **)cmesh;
                              if (cvt2 && !IsBadReadPtr(cvt2, 32) && cvt2[7]) {
                                  void (__thiscall *cr2)(void *, void *, int) =
                                      (void (__thiscall *)(void *, void *, int))cvt2[7];
                                  cr2((void *)cmesh, tbd, 0);
                              }
                          }
                          if (pgfx && g_GraphicsSetCullMode2) g_GraphicsSetCullMode2(pgfx, 1, 1);
                        }
                        g_TimerCleanup(tbd); }
                    }
                }
                { char cdd[80]; wsprintfA(cdd, "chomper draw drawers=%d", ncc - 1); DebugLog(cdd); }
            }
        }
    }

    glass_render:

    /* ── Glass Transparent Render ──
     * Renders two transparent glass smasher meshes with render-state toggles.
     * Reads from dedicated REND_GLASS_* offsets so it can coexist with any
     * other render features on the same level. */
    if (features & REND_GLASS) {
        DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
        BYTE glassE70 = 0;
        int glassHave = 0;
        if (!app || IsBadReadPtr((void *)app, 0x600)) goto sky_render;
        void *gfx = *(void **)((char *)app + 0x174);
        if (!gfx) goto sky_render;
        glassHave = 1;

        /* Native step 3 (0x417C2C): consume the +0x70C flag on the render
         * ctx — device state sync the material loop expects. Skipping it
         * crashed Draw (NULL+0x154 at 0x46F160). */
        {
            DWORD runk = (DWORD)unk;
            if (runk && !IsBadReadPtr((void *)runk, 0x800))
                glassE70 = *(BYTE *)(runk + 0x70C);
            else glassHave = 0;
            if (glassHave && glassE70) {
                DWORD dev = *(DWORD *)(runk + 0x154);
                if (dev && !IsBadReadPtr((void *)dev, 0xCC)) {
                    DWORD *dv = *(DWORD **)dev;
                    if (dv && !IsBadReadPtr((void *)dv, 0xD0)) {
                        void (__thiscall *rs)(DWORD, DWORD, DWORD, DWORD) =
                            (void (__thiscall *)(DWORD, DWORD, DWORD, DWORD))dv[50];
                        if (rs) rs(dv, dev, 0x0E, 0);
                    }
                }
                *(DWORD *)(runk + 0x7C8) = *(DWORD *)(runk + 0x7C8) + 1;
                *(BYTE *)(runk + 0x70C) = 0;
            }
        }

        /* Render-gap fix (2026-11-20): native timer sequence replica. The
         * block's old Timer Scale/Position API corrupted Draw state; native
         * 0x417C00 uses 0x457AD0/0x457C60 + product-pos + device-select.
         * Per smasher: AD0(bufA); C60(bufA,float); v[2](bufA,x,y,z);
         * dev-v[7](dev,bufA,0). (bufB==bufA: native reuses one buffer.)
         * STABLE BASELINE (no reflection yet — hunt continues from here). */
        {
            typedef void (__thiscall *T57AD0)(void *);
            typedef DWORD (__thiscall *T57C60)(void *, float);
            T57AD0 fAD0 = (T57AD0)(g_moduleBase + 0x57AD0);
            T57C60 fC60 = (T57C60)(g_moduleBase + 0x57C60);
            /* Native 0x417C00 does Timer_Init(buf) BEFORE AD0 (Ghidra-verified):
             * Timer_Init writes ONLY buf[0] = timer vtable 0x4CF338. AD0 never
             * writes [0], so without init buf[0] is stack garbage and the
             * vtable-driven v[2]/dev-v[7] below guard out — pane finish never
             * draws (panes visible via base, no reflection). */
            typedef void (__thiscall *T57A40)(void *);
            T57A40 fInit = (T57A40)(g_moduleBase + 0x57A40);
            int i;
            for (i = 0; i < 2; i++) {
                /* Presence gate: pane draws only when its SMASHER S1 exists.
                 * No SMASHER => ext pos stays 0 and an unconditional draw
                 * renders the pane at the world origin (user report:
                 * glass tags, no smashers). Per-pane, so one-sided
                 * custom levels keep the other pane. */
                if (!*(BYTE *)((char *)ext + (i ? REND_GLASS_HAVE2 : REND_GLASS_HAVE1))) continue;
                float px = *(float *)((char *)ext + (i ? REND_GLASS_S2_X : REND_GLASS_S1_X));
                float py = *(float *)((char *)ext + (i ? REND_GLASS_S2_Y : REND_GLASS_S1_Y));
                float pz = *(float *)((char *)ext + (i ? REND_GLASS_S2_Z : REND_GLASS_S1_Z));
                float pr = *(float *)((char *)ext + (i ? REND_GLASS_TRANSP2 : REND_GLASS_TRANSP1));
                BYTE fg = *(BYTE *)((char *)ext + (i ? REND_GLASS_FLAG2 : REND_GLASS_FLAG1));
                char bufA[256];
                DWORD prod = 0;
                if (fAD0 && fC60) {
                    /* Native 0x417C00 issues dev-v[7] BEFORE Timer_Init
                     * (Ghidra+objdump verified: 0x417CE4 precedes the 0x457AD0
                     * call): BeginFrame+delegate primes the device, then init
                     * fills the buffer, C60 scales, v[2] positions, and the
                     * second dev-v[7] renders. Skipping the first call left
                     * the finish with no active frame (invisible). */
                    {
                        DWORD dev0 = *(DWORD *)(app + (fg ? 0x588 : 0x584));
                        if (dev0 && !IsBadReadPtr((void *)dev0, 0x20)) {
                            DWORD *dv0 = *(DWORD **)dev0;
                            if (dv0 && !IsBadReadPtr((void *)dv0, 0x20)) {
                                void (__thiscall *d70)(DWORD, DWORD, DWORD) =
                                    (void (__thiscall *)(DWORD, DWORD, DWORD))dv0[7];
                                if (d70) d70(dev0, (DWORD)bufA, 0);
                            }
                        }
                    }
                    if (fInit) fInit(bufA);
                    fAD0(bufA);
                    prod = fC60(bufA, pr);
                    /* v1.1.0: tilted smasher composes Rbase over the
                     * ScaleX(transp) matrix (native 0x417C00 order:
                     * Init -> ScaleX -> SetPos via v[2] -> dev draw).
                     * Identity (euler 0) keeps the exact native path. */
                    { float grx = *(float *)((char *)ext + (i ? REND_GLASS_S2_RX : REND_GLASS_S1_RX));
                      float gry = *(float *)((char *)ext + (i ? REND_GLASS_S2_RY : REND_GLASS_S1_RY));
                      float grz = *(float *)((char *)ext + (i ? REND_GLASS_S2_RZ : REND_GLASS_S1_RZ));
                      if (grx!=0.0f || gry!=0.0f || grz!=0.0f) {
                          float *mG = (float *)(bufA + 4);
                          float savedG[16];
                          int gi2;
                          for (gi2 = 0; gi2 < 16; gi2++) savedG[gi2] = mG[gi2];
                          if (Gm_ComposeBaseMatrix(mG, grx, gry, grz)) {
                              /* R = Rbase * RScaleX: columns of Rbase are
                               * scaled by the ScaleX image columns. The
                               * saved image is (mostly) ScaleX(transp):
                               * col0 *= transpX, others identity-ish.
                               * Compose via basis rotation: rotate each
                               * saved column by Rbase transpose inverse —
                               * simplest exact: R = Rbase * S where
                               * S = saved. Columns: out_col_j =
                               * Rbase * saved_col_j. */
                              float sc0[3] = { savedG[0], savedG[4], savedG[8] };
                              float sc1[3] = { savedG[1], savedG[5], savedG[9] };
                              float sc2[3] = { savedG[2], savedG[6], savedG[10] };
                              float bc0[3] = { mG[0], mG[4], mG[8] };
                              float bc1[3] = { mG[1], mG[5], mG[9] };
                              float bc2[3] = { mG[2], mG[6], mG[10] };
                              float oc0[3], oc1[3], oc2[3];
                              int ci3;
                              for (ci3 = 0; ci3 < 3; ci3++) {
                                  oc0[ci3] = bc0[ci3]*sc0[0] + bc1[ci3]*sc0[1] + bc2[ci3]*sc0[2];
                                  oc1[ci3] = bc0[ci3]*sc1[0] + bc1[ci3]*sc1[1] + bc2[ci3]*sc1[2];
                                  oc2[ci3] = bc0[ci3]*sc2[0] + bc1[ci3]*sc2[1] + bc2[ci3]*sc2[2];
                              }
                              mG[0]=oc0[0]; mG[1]=oc1[0]; mG[2]=oc2[0];
                              mG[4]=oc0[1]; mG[5]=oc1[1]; mG[6]=oc2[1];
                              mG[8]=oc0[2]; mG[9]=oc1[2]; mG[10]=oc2[2];
                          }
                      }
                    }
                }
                if (!IsBadReadPtr(bufA, 0x10)) {
                    DWORD *pv = *(DWORD **)bufA;
                    if (pv && !IsBadReadPtr((void *)pv, 0x10)) {
                        void (__thiscall *p2)(DWORD, float, float, float) =
                            (void (__thiscall *)(DWORD, float, float, float))pv[2];
                        if (p2) p2((DWORD)bufA, px, py, pz);
                    }
                }
                {
                    DWORD dev = *(DWORD *)(app + (fg ? 0x588 : 0x584));
                    if (dev && !IsBadReadPtr((void *)dev, 0x20)) {
                        DWORD *dv = *(DWORD **)dev;
                        if (dv && !IsBadReadPtr((void *)dv, 0x20)) {
                            void (__thiscall *d7)(DWORD, DWORD, DWORD) =
                                (void (__thiscall *)(DWORD, DWORD, DWORD))dv[7];
                            if (d7) d7(dev, (DWORD)bufA, 0);
                        }
                    }
                }
                (void)prod;
            }
        }
        /* Native 0x417C00 tail (Ghidra-verified, was missing): after the pane
         * timer draws it restores RS(0x0E)=1 + 0x70C=1 (+0x7C8 tick). Without
         * this, RS(0x0E)=0 from the head persists into subsequent frames and
         * kills alpha blending for the fin draws (opaque fins, no glass). */
        {
            DWORD runk = (DWORD)unk;
            if (glassHave && runk && !IsBadReadPtr((void *)runk, 0x800) &&
                *(BYTE *)(runk + 0x70C) != glassE70) {
                DWORD dev = *(DWORD *)(runk + 0x154);
                if (dev && !IsBadReadPtr((void *)dev, 0xCC)) {
                    DWORD *dv = *(DWORD **)dev;
                    if (dv && !IsBadReadPtr((void *)dv, 0xD0)) {
                        void (__thiscall *rs)(DWORD, DWORD, DWORD, DWORD) =
                            (void (__thiscall *)(DWORD, DWORD, DWORD, DWORD))dv[50];
                        if (rs) rs(dv, dev, 0x0E, glassE70 ? 1 : 0);
                    }
                }
                *(BYTE *)(runk + 0x70C) = glassE70;
                *(DWORD *)(runk + 0x7C8) = *(DWORD *)(runk + 0x7C8) + 1;
            }
        }
    }

    sky_render:

    /* ── Sky Box (CLOUDSCAPE skybox) — far-clip + CLOUDSCAPE cloud sprite (points 1-3) ──
     * Only active if CLOUDSCAPE S1 / REND_SKY_SPRITE exists. */
    if ((features & REND_SKY_BOX) && !skyPreRan) {
        SkyBoxDraw(board, ext);
    }
    /* ── Sky Pillars (native render tail 0x410FBE-0x41107C, binary-verified) ──
     * Renders the skypillar mesh at each PILLAR S1 position (g_skyPillarPos
     * filled by scene-tails walk — the native +0x4394 hook list can't be
     * used: Setup re-inits it and 0x453810 merges sublists, not items).
     * MASHUP RULE: board+0x436C is cross-family shared (glass positions,
     * wobbly meshes, neon objects) — native gives it one meaning per race,
     * but a mashup level carries several families at once. So the mesh
     * comes from ext+REND_SKY_MESH first (filled by SkySceneTails when
     * PILLARs are present); board+0x436C is only a legacy fallback.
     * Per pillar: Timer_Init, Timer-v[0x8] pose, mesh-v[0x1C]
     * render, Timer_Cleanup. Both v-calls are callee-clean (ret 12 / ret 8)
     * — hand-rolled asm, MinGW __thiscall caller-cleans and would corrupt
     * ESP (verified by objdump of thiscall shape).
     * GATE (fixed 2026-11-26): presence-driven on pmesh + count, NOT on
     * REND_SKY_BOX. Stock Level9 carries 52 PILLAR S1s but no CLOUDSCAPE S1,
     * so the skybox-sprite gate hid every pillar; the 11-21 hybrid
     * retirement (native render no longer runs) made it total. */
    {
        extern float g_skyPillarPos[128 * 3];
        extern int g_skyPillarCount;
        /* SEPARATED: ext-only. board+0x436C is glass pane floats on
         * mashup boards -- never read it as a mesh. */
        DWORD pmesh = *(DWORD *)((char *)ext + REND_SKY_MESH);
        if (pmesh && IsBadReadPtr((void *)pmesh, 8)) pmesh = 0;
        { static int pgOnce = 0; if (!pgOnce) { pgOnce = 1;
          char pg[96]; wsprintfA(pg, "SKY-PILLARS render n=%d mesh=0x%X",
            g_skyPillarCount, pmesh);
          Gm_LogSkip(pg);
          { char av[128]; wsprintfA(av, "SKY-ARR0 xyz=%d,%d,%d",
            (int)g_skyPillarPos[0], (int)g_skyPillarPos[1], (int)g_skyPillarPos[2]);
            Gm_LogSkip(av);
} } }
        if (pmesh && !IsBadReadPtr((void *)pmesh, 8) &&
            g_skyPillarCount > 0 && g_skyPillarCount <= 128) { /* BISECT pillars off */
                DWORD *mVtbl = *(DWORD **)pmesh;
                if (mVtbl && !IsBadReadPtr(mVtbl, 0x20)) {
                    void *fnRender = (void *)mVtbl[7];
                    if (fnRender) {
                        int pi;
                        /* positions come from g_skyPillarPos (scene-tails walk);
                         * no native-list dependency. */
                        for (pi = 0; pi < g_skyPillarCount; pi++) {
/* Distance cull (RE 2026-11-22): native renders all 52 but far ones
                             * hide via fog/distance (7 visible). Render near ones
                             * (dist<500 to pad) at native pose height (surface, flush);
                             * skip far floaters (would crowd the track line). */
                            char timerBuf[256];
                            DWORD *tVtbl;
                            void *fnPose;
                            DWORD px, py, pz;
                            px = *(DWORD *)&g_skyPillarPos[pi * 3 + 0];
                            py = *(DWORD *)&g_skyPillarPos[pi * 3 + 1];
                            pz = *(DWORD *)&g_skyPillarPos[pi * 3 + 2];
/* Full 52, no cull (per user 2026-11-22). */
/* Zero the timer: Timer_Init sets the vtable only, so the matrix at
                             * +0x4 would start as stack garbage and the pose
                             * composes onto it (origin-burst spaghetti on
                             * unlucky stacks). Fresh stacks are zeroed, which
                             * is why the rig looked clean. */
{ int zi; for (zi = 0; zi < 68; zi++) timerBuf[zi] = 0; }

if (!g_TimerInit || !g_TimerCleanup) break;
                            if (g_TimerInit) g_TimerInit(timerBuf);
                            tVtbl = *(DWORD **)timerBuf;
                            if (!tVtbl || IsBadReadPtr(tVtbl, 12)) {
                                                        if (g_TimerCleanup) g_TimerCleanup(timerBuf);
                                continue;
                            }
                            fnPose = (void *)tVtbl[2];
                            if (!fnPose) {
                                if (g_TimerCleanup) g_TimerCleanup(timerBuf);
                                continue;
                            }
                            __asm__ volatile (
                                "pushl %[z]\n\t"
                                "pushl %[y]\n\t"
                                "pushl %[x]\n\t"
                                "movl %[t], %%ecx\n\t"
                                "call *%[f]\n\t"
                                : : [x] "m" (px), [y] "m" (py), [z] "m" (pz),
                                    [t] "r" (timerBuf), [f] "r" (fnPose)
                                : "eax", "ecx", "edx", "memory");
/* Index-base caution (revert 2026-11-26 — the row-20 change wrote the
                             * wrong slots): MAT01's m12/m13/m14 are MATRIX-
                             * relative, but mm[] here is TIMER-relative and
                             * the matrix starts at timer+0x4. So trans-X/Y/Z
                             * = T[13]/T[14]/T[15], i.e. mm[13]=fileX (trans-X)
                             * and mm[14]=fileY (trans-Y); T[15] keeps the
                             * pose's fileZ (trans-Z). The row-20 mm[12..14]
                             * wrote M[11] (rotation row!) + shifted slots =
                             * origin-burst spaghetti. LFL-proven form. */
                            { float *mm = (float *)timerBuf;
                              mm[13] = *(float *)&px;
                              mm[14] = *(float *)&py; }
                            

                            __asm__ volatile (
                                "pushl $0\n\t"
                                "pushl %[t]\n\t"
                                "movl %[m], %%ecx\n\t"
                                "call *%[f]\n\t"
                                : : [t] "r" (timerBuf), [m] "r" (pmesh),
                                    [f] "r" (fnRender)
                                : "eax", "ecx", "edx", "memory");
                            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
                        }
                    }
                }
        }
    }
} // UniversalRenderImpl

/* Naked thunk for UniversalRender — forwards (ECX=board, stack gfx) to
 * UniversalRenderImpl and cleans the 1 stack param (RET 4, __thiscall).
 * Binary-verified 2026-09-12: ALL 15 native renders take (board, gfx) with
 * RET 4 (shared 0x40B420 ends ret $0x4; wrappers pass gfx through), and the
 * main Board dispatch (0x46C9F0) pushes gfx before call [eax+0x60]. Only the
 * 6 wrapper levels {2,5,10,12,13,14} are patched; the other 9 keep native.
 */
__attribute__((naked)) void UniversalRender(void) {
    __asm__ __volatile__(
        "pushl %%ebp\n\t"
        "movl  %%esp, %%ebp\n\t"
        "pushl %%edx\n\t"          /* save EDX (unused but preserved) */
        "pushl 8(%%ebp)\n\t"       /* forward caller's gfx stack arg */
        "pushl %%ecx\n\t"          /* forward board (ECX) */
        "call  _UniversalRenderImpl\n\t"
        "addl  $8, %%esp\n\t"
        "popl  %%edx\n\t"
        "popl  %%ebp\n\t"
        "ret   $4\n\t"             /* __thiscall: callee cleans 4 bytes */
        :: : "eax", "ecx", "memory"
    );
}

/* Adaptive render thunk for the single generic vtable (Warm-Up's table).
 * Slot-24 render has TWO native call sites: 0x46C8C7 (ECX=board only,
 * callee must RET 0) vs 0x46C9F0 (ECX=board + stack gfx, callee RET 4).
 * One fixed convention crashes the other site, so this thunk adapts: it
 * reads its own return address — below 0x46C900 means the plain site.
 * Gfx always comes from board->app->gfx (same device the stack arg carries
 * on the 2-param site), so both paths feed identical input to the impl. */
__attribute__((naked)) void UniversalRenderAdaptive(void) {
    __asm__ __volatile__(
        "pushl %%ebp\n\t"
        "movl %%esp, %%ebp\n\t"
        "pushl %%ecx\n\t"          /* save board */
        "pushl %%edx\n\t"
        "movl 8(%%ebp), %%eax\n\t" /* return address */
        "cmpl $0x46c900, %%eax\n\t"
        "jb   1f\n\t"              /* plain site -> RET 0 path */
        /* 2-param site: fall through, RET 4 path */
        "movl 0x878(%%ecx), %%eax\n\t" /* app (BOARD_APP_PTR) */
        "testl %%eax, %%eax\n\t"
        "jz   3f\n\t"
        "movl 0x174(%%eax), %%eax\n\t" /* gfx */
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"          /* board */
        "call  _UniversalRenderImpl\n\t"
        "addl  $8, %%esp\n\t"
        "popl  %%edx\n\t"
        "popl  %%ecx\n\t"
        "popl  %%ebp\n\t"
        "ret   $4\n\t"
        "1:\n\t"                   /* plain site: same impl, RET 0 */
        "movl 0x878(%%ecx), %%eax\n\t"
        "testl %%eax, %%eax\n\t"
        "jz   2f\n\t"
        "movl 0x174(%%eax), %%eax\n\t"
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"
        "call  _UniversalRenderImpl\n\t"
        "addl  $8, %%esp\n\t"
        "2:\n\t"
        "popl  %%edx\n\t"
        "popl  %%ecx\n\t"
        "popl  %%ebp\n\t"
        "ret\n\t"                  /* RET 0: 1-param call site */
        "3:\n\t"                   /* 2-param site, null app/gfx: pop and RET 4 */
        "popl  %%edx\n\t"
        "popl  %%ecx\n\t"
        "popl  %%ebp\n\t"
        "ret   $4\n\t"
        :: : "eax", "memory"
    );
}

typedef void (__thiscall *BoardUpdate_t)(void *board); /* native slot-1 orig (ECX=board, no stack args) */
static DWORD GetBoardApp(void *board); /* defined in gm_05_create.c */

/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Board_Update — replaces all 15 per-level Board_Update functions
 *
 * Calls Scene_Update first, then dispatches to feature blocks based on
 * the per-level feature flags in g_updateFeatures[].
 * ═══════════════════════════════════════════════════════════════════════════ */

void __fastcall UniversalBoardUpdate(void *board) {
    if (!g_SceneUpdate || !board) return;
    if (IsBadReadPtr(board, 4)) return;
    /* Teardown gate (v34): same dying-board window as render.
     * v39.11: same fix — a board with a live ext is not dying; clear the
     * window instead of freezing updates for every later race. */
    { int lvl0 = GetCurrentLevel(board);
      if (g_inCloseWindow && lvl0 != 0) {
          if (GetBoardExt(board)) g_inCloseWindow = 0;
          else return;
      } }
    /* ENTRY DIAG v1: one-shot per board — maps entry 874 + ext state. */
    { static int ubEB = 0;
      if (board && ubEB != (int)board) { ubEB = (int)board;
        char eb[160]; int e874 = -1; void *eex = GetBoardExt(board);
        DWORD bapp = 0, gapp = 0;
        if (!IsBadReadPtr(board, 0x900)) {
          e874 = *(BYTE *)((char *)board + 0x874);
          bapp = *(DWORD *)((char *)board + BOARD_APP_PTR); }
        if (!IsBadReadPtr((void *)0x005341E0, 4)) gapp = *(DWORD *)0x005341E0;
        wsprintfA(eb, "[update-entry] board=0x%X e874=%d ext=0x%X bapp=0x%X gapp=0x%X\r\n",
            (DWORD)board, e874, (DWORD)eex, bapp, gapp);
        Gm_LogSkip(eb); } }
    /* Stale-pause clear (v1y pattern): restart-from-pause carries 0x874=1
     * onto the fresh board and the game never clears it. One-shot per
     * board, race boards only (ext guard excludes menu shells). */
    { static int s_ubBoard = 0; void *uex = GetBoardExt(board);
      if (!uex) s_ubBoard = 0;
      else if ((int)board != s_ubBoard) { s_ubBoard = (int)board;
          if (!IsBadReadPtr(board, 0x900) && *(BYTE *)((char *)board + 0x874))
              *(BYTE *)((char *)board + 0x874) = 0; } }
    /* Flag registration (gm_09): first update frame has the final S1
     * table; Step-6's copy is still the loader's transient. One-shot. */
    Pennant_LazyInit(board);

    /* Self-healing hammyjudge nodes (board+0x4BB0/4/8): native setup wipes
     * them after S1 creates on replicated boards, and the judge render
     * derefs +0x4BB0 unconditionally. Rebuild when missing; gated on
     * FEAT_EXPERT_JUDGE so boards without judges pay 1 bit-test/frame. */
    { if ((GetBoardFeat(board) & FEAT_EXPERT_JUDGE) && BoardHasOffset(board, 0x4BB8, 4) &&
        g_operatorNew && g_MeshNodeCtor) {
        DWORD appU = GetBoardApp(board);
        if (appU && !IsBadReadPtr((void *)appU, 0x200)) {
            int ji;
            static int s_jbBoard = 0, s_jbFails = 0;
            if ((int)board != s_jbBoard) { s_jbBoard = (int)board; s_jbFails = 0; }
            for (ji = 0; ji < 3; ji++) {
                void **slot = (void **)((char *)board + 0x4BB0 + ji * 4);
                /* ctor-NULL guard: MeshNode_ctor can fail; without the check
                 * jm leaks (game heap, no deleter) and the retry loop leaks
                 * 0x18 every frame. Bounded retries. */
                if ((!*slot || IsBadReadPtr(*slot, 4)) && s_jbFails <= 16) {
                    void *jm = g_operatorNew(0x18);
                    if (jm) { void *jb = g_MeshNodeCtor(jm, *(void **)(appU + 0x174), "meshes\\hammyjudge");
                        if (jb) *slot = jb; else s_jbFails++; }
                }
            }
        }
    }
    }

    /* Retired: native update fast path + native-built Toob replica (no
     * native-built boards exist). Every board runs the shared base update
     * plus the ext-driven additive blocks below. */
    /* Pause gate: native freezes on board+0x874 (ESC); the base sim must
     * freeze too (feature blocks + proximity drivers already gate). */
    if (!IsBadReadPtr((void *)board, 0x900) && *(BYTE *)((char *)board + 0x874)) return;
    if (g_SceneUpdate) g_SceneUpdate(board);

board_additive:
    /* E:BRANCH(B) proximity driver — boards whose dispatcher touches
     * never arrive (native-ctor fast path bypass) still teleport when
     * the ball enters the trigger volume. C3C guard prevents double-fire
     * with the dispatcher path; 0x2CD bit prevents per-frame refire. */
    {
        void *pex = GetBoardExt(board);
        if (pex && *(int *)((char *)pex + OFF_BRANCH_QUAD_VALID) && !*(BYTE *)((char *)board + 0x874)) {
            int bc = 0, *bi = NULL;
            if (!IsBadReadPtr((void *)((char *)board + UNI_BALL_LIST), 0x410)) {
                bc = *(int *)((char *)board + UNI_BALL_COUNT);
                bi = *(int **)((char *)board + UNI_BALL_ARRAY);
            }
            float *qmin = (float *)((char *)pex + OFF_BRANCH_QUAD_MIN);
            float *qmax = (float *)((char *)pex + OFF_BRANCH_QUAD_MAX);
            if (bc >= 1 && bc <= 4 && bi && !IsBadReadPtr(bi, (unsigned)bc * 4)) {
                int k;
                for (k = 0; k < bc; k++) {
                    int b = bi[k];
                    if (!b || IsBadReadPtr((void *)b, 0xD00)) continue;
                    float bx = *(float *)(b + 0x164), by = *(float *)(b + 0x168), bz = *(float *)(b + 0x16C);
                    int inside = (bx > qmin[0]-40 && bx < qmax[0]+40 &&
                                  by > qmin[1]-40 && by < qmax[1]+40 &&
                                  bz > qmin[2]-40 && bz < qmax[2]+40);
                    int was = (*(BYTE *)(b + 0x2CD)) & 1;
                    if (inside && !was && *(BYTE *)(b + 0xC3C) == 0) {
                        FireBranchTeleport(board, (int *)b, "BRANCH(B)", 1);
                        *(BYTE *)(b + 0x2CD) |= 1;
                    } else if (!inside && was) {
                        *(BYTE *)(b + 0x2CD) &= (BYTE)~1;
                    }
                }
            }
        }
    }
    /* Master hammer triggers (E:CALLHAMMER/E:HAMMERCHASE) proximity driver —
     * S6 trigger-volume touches never arrive post-load (only the load-time
     * initial sweep dispatches), so the touch handlers in lf_06 never run:
     * no bonk popup/chase, no sound, bridge never breaks. Per-frame AABB
     * entry test runs the same native calls instead. 0x2CD bits 1/2/4
     * edge-trigger per ball; STATE bits re-arm on exit. Double-fire with
     * the dispatcher path is benign (popup/chase natives are idempotent). */
    {
        typedef void (__fastcall *CreateBonkPopup_t)(int obj);
        typedef void (__fastcall *Hammer_ChaseStart_t)(int obj);
        typedef void (__thiscall *BreakBridge_Break_t)(void *obj, int dir);
        void *pex = GetBoardExt(board);
        if (pex && (*(int *)((char *)pex + OFF_HAMMER_TRIG_VALID)) && !*(BYTE *)((char *)board + 0x874)) {
            DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
            int difficulty = (app && !IsBadReadPtr((void *)app, 0x800)) ? *(int *)(app + APP_DIFFICULTY) : 0;
            if (difficulty != 0) {
                int bc = 0, *bi = NULL;
                if (!IsBadReadPtr((void *)((char *)board + UNI_BALL_LIST), 0x410)) {
                    bc = *(int *)((char *)board + UNI_BALL_COUNT);
                    bi = *(int **)((char *)board + UNI_BALL_ARRAY);
                }
                if (bc >= 1 && bc <= 4 && bi && !IsBadReadPtr(bi, (unsigned)bc * 4)) {
                    int k;
                    for (k = 0; k < bc; k++) {
                        int b = bi[k];
                        if (!b || IsBadReadPtr((void *)b, 0xD00)) continue;
                        float bx = *(float *)(b + 0x164), by = *(float *)(b + 0x168), bz = *(float *)(b + 0x16C);
                        int st = *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE);
                        /* E:CALLHAMMER: bit0 valid, bit0 armed, 0x2CD bit1 edge */
                        if ((*(int *)((char *)pex + OFF_HAMMER_TRIG_VALID)) & 1) {
                            float *qmin = (float *)((char *)pex + OFF_CALLHAMMER_MIN);
                            float *qmax = (float *)((char *)pex + OFF_CALLHAMMER_MAX);
                            /* Row 19c margin: exact-box entry (8u) = face-crossing
                             * order = native touch order. The CALL and CHASE
                             * boxes intersect (file-verified), so the old 40u
                             * fattening merged the two entries (chase edge
                             * fired before/at the popup). 8u keeps ball-speed
                             * robustness (thin axes are 109u+) without
                             * swallowing the call-only corridor. */
                            int inside = (bx > qmin[0]-8 && bx < qmax[0]+8 &&
                                          by > qmin[1]-8 && by < qmax[1]+8 &&
                                          bz > qmin[2]-8 && bz < qmax[2]+8);
                            int was = (*(BYTE *)(b + 0x2CD)) & 2;
                            if (inside && !was && (st & 1)) {
                                /* Canonical bonk slot board+0x540C — mesh
                                 * fallbacks are never bonk objects. */
                                int bonkObj = BoardHasOffset(board, 0x540C, 4) ? *(int *)((char *)board + 0x540C) : 0;
                                /* Row 19: ext fallback (UNI_BONK_SAVE holds the create-time obj). */
                                if (!bonkObj && pex) { void *sv = !IsBadReadPtr((char *)pex + UNI_BONK_SAVE, 4) ? *(void **)((char *)pex + UNI_BONK_SAVE) : NULL; if (sv && !IsBadReadPtr(sv, 0x1100)) bonkObj = (int)sv; }
                                if (bonkObj) ((CreateBonkPopup_t)(g_moduleBase + RVA_CreateBonkPopup))(bonkObj);
                                { char hg[192]; wsprintfA(hg, "HAMMER entry CALLHAMMER bonk=0x%08X popup10FC=%d board=0x%08X has=%d size=0x%X", bonkObj, bonkObj && !IsBadReadPtr((void *)bonkObj, 0x1100) ? *(int *)(bonkObj + 0x10FC) : -1, (DWORD)board, BoardHasOffset(board, 0x540C, 4), (unsigned)BoardRecordedSize(board)); Gm_LogSkip(hg); }
                                *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE) &= (DWORD)~1;
                                *(BYTE *)(b + 0x2CD) |= 2;
                            } else if (!inside && was) {
                                *(BYTE *)(b + 0x2CD) &= (BYTE)~2;
                                *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE) |= 1;
                            }
                        }
                        /* E:HAMMERCHASE (2 quads): bit1/bit2 valid+armed, 0x2CD bit2 edge.
                         * Row 19b sequencing: the chase waits for the popup (bonk
                         * +0x10FC==0). The CALL and CHASE volumes intersect, so
                         * containment alone fires both on entry; native orders by
                         * touch with popup state gating the chase. CURRENT value:
                         * the CALL block above already ran, so a same-frame entry
                         * still fires (native sequential dispatch). A suppressed
                         * edge is consumed (was set): already-inside at popup time
                         * is no fresh touch, so the chase waits for exit +
                         * re-entry. */
                        int popupActive = 0;
                        { int bchk = BoardHasOffset(board, 0x540C, 4) ? *(int *)((char *)board + 0x540C) : 0;
                          if (!bchk && pex) { void *svc = !IsBadReadPtr((char *)pex + UNI_BONK_SAVE, 4) ? *(void **)((char *)pex + UNI_BONK_SAVE) : NULL; if (svc && !IsBadReadPtr(svc, 0x1100)) bchk = (int)svc; }
                          popupActive = (bchk && !IsBadReadPtr((void *)bchk, 0x1100) && *(BYTE *)(bchk + 0x10FC) == 0); }
                        {
                            int qi;
                            for (qi = 0; qi < 2; qi++) {
                                DWORD vbit = (DWORD)(2 << qi);
                                DWORD minOff = (qi == 0) ? OFF_HAMMERCHASE_MIN : OFF_HAMMERCHASE2_MIN;
                                DWORD maxOff = (qi == 0) ? OFF_HAMMERCHASE_MAX : OFF_HAMMERCHASE2_MAX;
                                if (!((*(int *)((char *)pex + OFF_HAMMER_TRIG_VALID)) & (int)vbit)) continue;
                                float *qmin = (float *)((char *)pex + minOff);
                                float *qmax = (float *)((char *)pex + maxOff);
                                /* Row 19c: same 8u exact-box margin as CALL above. */
                                int inside = (bx > qmin[0]-8 && bx < qmax[0]+8 &&
                                              by > qmin[1]-8 && by < qmax[1]+8 &&
                                              bz > qmin[2]-8 && bz < qmax[2]+8);
                                int was = (*(BYTE *)(b + 0x2CD)) & 4;
                                st = *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE);
                                if (inside && !was && (st & (int)vbit) && popupActive) {
                                    /* Canonical bonk slot board+0x540C. */
                                    int b2 = BoardHasOffset(board, 0x540C, 4) ? *(int *)((char *)board + 0x540C) : 0;
                                    /* Row 19: ext fallback (UNI_BONK_SAVE holds the create-time obj). */
                                    if (!b2 && pex) { void *sv2 = !IsBadReadPtr((char *)pex + UNI_BONK_SAVE, 4) ? *(void **)((char *)pex + UNI_BONK_SAVE) : NULL; if (sv2 && !IsBadReadPtr(sv2, 0x1100)) b2 = (int)sv2; }
                                    if (b2) ((Hammer_ChaseStart_t)(g_moduleBase + RVA_Hammer_ChaseStart))(b2);
                                    { char hg[192]; wsprintfA(hg, "HAMMER entry CHASE%d bonk=0x%08X board=0x%08X has=%d size=0x%X", qi, b2, (DWORD)board, BoardHasOffset(board, 0x540C, 4), (unsigned)BoardRecordedSize(board)); Gm_LogSkip(hg); }
                                    *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE) &= (DWORD)~vbit;
                                    *(BYTE *)(b + 0x2CD) |= 4;
                                } else if (inside && !was && (st & (int)vbit) && !popupActive) {
                                    /* Pre-popup entry: consume (already-inside at popup
                                     * time is no fresh touch). One line per entry. */
                                    *(BYTE *)(b + 0x2CD) |= 4;
                                    { char hg[128]; wsprintfA(hg, "HAMMER CHASE%d suppressed pre-popup", qi); Gm_LogSkip(hg); }
                                } else if (!inside && was) {
                                    *(BYTE *)(b + 0x2CD) &= (BYTE)~4;
                                    *(DWORD *)((char *)pex + OFF_HAMMER_TRIG_STATE) |= vbit;
                                }
                            }
                        }
                        /* Stage 2: break the halves once the popup is up.
                         * The BONKPOPUP touch never arrives (same dead
                         * volume-touch path), so when the popup is active
                         * (bonk +0x10FC==0) and the ball reaches the bonk,
                         * run the native break directly (idempotent: halves
                         * latch +0x10FC, skip once broken). */
                        {
                            int bonkObj = BoardHasOffset(board, 0x540C, 4) ? *(int *)((char *)board + 0x540C) : 0;
                            /* Row 19: ext fallback is UNI_BONK_SAVE (the create-time bonk obj).
                             * (Old UNI_BONK_MESH fallback read a mesh pointer as an obj.) */
                            if (!bonkObj) { void *svb = !IsBadReadPtr((char *)pex + UNI_BONK_SAVE, 4) ? *(void **)((char *)pex + UNI_BONK_SAVE) : NULL; if (svb && !IsBadReadPtr(svb, 0x1100)) bonkObj = (int)svb; }
                            /* Popup state is BYTE +0x10FC (native ctor sets 1, popup clears to 0);
                             * the post-popup +0x10FD=1 makes int reads 0x100 — never use int here. */
                            if (bonkObj && !IsBadReadPtr((void *)bonkObj, 0x1108) && *(BYTE *)(bonkObj + 0x10FC) == 0) {
                                float hx = *(float *)(bonkObj + 0x10D4), hy = *(float *)(bonkObj + 0x10D8), hz = *(float *)(bonkObj + 0x10DC);
                                float ddx = bx-hx, ddy = by-hy, ddz = bz-hz;
                                if (ddx*ddx + ddy*ddy + ddz*ddz < 100.0f*100.0f) {
                                    /* Halves trust (touch-crash 0001:00035E7C): board 0x5418/0x541C
                                     * are uninitialized garbage on bonk-only boards (stock Expert
                                     * has a Bonk S1 but no BBRIDGE S1s) and native break has no
                                     * null check — break only mod-built halves (ext identity). */
                                    int h1 = *(int *)((char *)pex + UNI_BBRIDGE1_OBJ);
                                    int h2 = *(int *)((char *)pex + UNI_BBRIDGE2_OBJ);
                                    { char hg[160]; wsprintfA(hg, "HAMMER stage2 break dist=%d h1=0x%08X h2=0x%08X", (int)sqrtf(ddx*ddx + ddy*ddy + ddz*ddz), h1, h2); Gm_LogSkip(hg); }
                                    /* Vtable identity (vtbl A 4D5890 / B 4D58F0): a Bonk obj
                                     * in these slots has neither -> never break it. */
                                    if (h1 && !IsBadReadPtr((void *)h1, 0x1100) && *(BYTE *)(h1 + 0x10FC) == 0 &&
                                        (*(DWORD *)h1 == g_moduleBase + 0xD5890 || *(DWORD *)h1 == g_moduleBase + 0xD58F0)) {
                                        char hb[160]; wsprintfA(hb, "HAMMER stage2 BREAK h1=0x%08X vt=0x%08X", (DWORD)h1, *(DWORD *)h1); Gm_LogSkip(hb);
                                        ((BreakBridge_Break_t)(g_moduleBase + RVA_BreakBridge_break))((void *)h1, 0);
                                    }
                                    if (h2 && !IsBadReadPtr((void *)h2, 0x1100) && *(BYTE *)(h2 + 0x10FC) == 0 &&
                                        (*(DWORD *)h2 == g_moduleBase + 0xD5890 || *(DWORD *)h2 == g_moduleBase + 0xD58F0)) {
                                        char hb2[160]; wsprintfA(hb2, "HAMMER stage2 BREAK h2=0x%08X vt=0x%08X", (DWORD)h2, *(DWORD *)h2); Gm_LogSkip(hb2);
                                        ((BreakBridge_Break_t)(g_moduleBase + RVA_BreakBridge_break))((void *)h2, 1);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    /* Get level and dispatch features */
    int level = GetCurrentLevel(board);
    if (level == 0) return;
    // Pause already handled per-feature, but gate here too
    if (*(BYTE*)((char*)board+0x874)) return;

    /* GEARPOS diag (v13.39): loaded-vs-supposed positions for Impossible gears.
     * Spawn (ImpDiag SPAWN lines) matches the file; gears render misplaced/
     * misoriented on real Windows. Dump each gear obj's runtime anchor +
     * axle + visual pos at ~3s and ~10s after load so S1 coords compare in
     * one file. Join key = obj addr (also in SPAWN lines). wsprintfA has no
     * float support: centi-units via (int)(x*100). Tick only advances on
     * frames where a gear exists (menu frames don't consume the dump). */
    {
        static DWORD gpBoard = 0;
        static int gpTick = 0, gpD1 = 0, gpD2 = 0;
        int gi, gfound = 0;
        int gcnt = 0; int *gitems = NULL;
        if ((DWORD)board != gpBoard) { gpBoard = (DWORD)board; gpTick = 0; gpD1 = 0; gpD2 = 0; }
        gcnt = *(int *)((char *)board + 0x2578 + 4);
        gitems = *(int **)((char *)board + 0x2578 + 0x40C);
        if (gcnt > 0 && gcnt <= 128 && gitems && !IsBadReadPtr(gitems, (unsigned)gcnt * 4)) {
            for (gi = 0; gi < gcnt; gi++) {
                int go = gitems[gi];
                if (!go || IsBadReadPtr((void *)go, 4)) continue;
                if (*(DWORD *)go == 0x4D5AD0) { gfound = 1; break; }
            }
        }
        if (gfound) gpTick++;
        if (gfound && ((gpTick == 180 && !gpD1) || (gpTick == 600 && !gpD2))) {
            char hb[96];
            if (gpTick == 180) gpD1 = 1; else gpD2 = 1;
            wsprintfA(hb, "GEARPOS begin tick=%d", gpTick); ImpDiag(hb);
            for (gi = 0; gi < gcnt; gi++) {
                int go = gitems[gi];
                char ib[192];
                int ax, ay, az, ex, ey, ez, spd, vx, vy, vz, vv;
                int vis;
                if (!go || IsBadReadPtr((void *)go, 0x1514)) continue;
                if (*(DWORD *)go != 0x4D5AD0) continue;
                ax = (int)(*(float *)(go + 0x10D8) * 100.0f);
                ay = (int)(*(float *)(go + 0x10DC) * 100.0f);
                az = (int)(*(float *)(go + 0x10E0) * 100.0f);
                ex = (int)(*(float *)(go + 0x10E4) * 100.0f);
                ey = (int)(*(float *)(go + 0x10E8) * 100.0f);
                ez = (int)(*(float *)(go + 0x10EC) * 100.0f);
                spd = (int)(*(float *)(go + 0x10F4) * 100.0f);
                vis = *(int *)(go + 0x10D4);
                vx = 0; vy = 0; vz = 0; vv = 0;
                if (vis && !IsBadReadPtr((void *)vis, 0x1100)) {
                    vv = *(int *)vis;
                    vx = (int)(*(float *)(vis + 0x10D8) * 100.0f);
                    vy = (int)(*(float *)(vis + 0x10DC) * 100.0f);
                    vz = (int)(*(float *)(vis + 0x10E0) * 100.0f);
                }
                wsprintfA(ib, "GEARPOS obj=0x%X anch=(%d,%d,%d) axle=(%d,%d,%d) spd=%d vis=0x%X(%X) vpos=(%d,%d,%d)",
                    go, ax, ay, az, ex, ey, ez, spd, vis, vv, vx, vy, vz);
                ImpDiag(ib);
            }
            ImpDiag("GEARPOS end");
        }
    }
    DWORD extFeat = GetBoardFeat(board);
    DWORD features = extFeat; // Option B: pure S1-driven, no g_updateFeatures fallback
    if (!features) return;

    /* UPDATE DIAG v1: one-shot per board — proves the update runs past the
     * feat gate (a missing line with live drawers = slot-1 patch or pause). */
    { static int uubDB = 0;
      if (board && uubDB != (int)board) { uubDB = (int)board;
        char ub[128];
        wsprintfA(ub, "[update] board=0x%X feat=0x%X ext=0x%X\r\n",
            (DWORD)board, features, (DWORD)GetBoardExt(board));
        Gm_LogSkip(ub); } }

    static int featDbg = 0;
    /* Bridge animation (presence-routed: runs wherever S1Inventory found
     * drawbridge kinds — mirrors own them on every race now) */
    if (features & FEAT_BRIDGE_ANIM) {
        if (featDbg < 3) DebugLog("  [update] Feature_BridgeAnimation...");
        Feature_BridgeAnimation(board, level);
        if (featDbg < 3) DebugLog("  [update] Feature_BridgeAnimation done");
    }

    /* NOTE 2026-11-19: the old per-frame ball-near-Bonk proximity break
     * (Feature_BridgeBreak) is retired — it shattered the halves early.
     * Breaks now fire only on the native BONKPOPUP touch (lf_06), which is
     * the exact native timing (Master 0x412f80). */
    /* Tipper visuals (presence-routed: runs wherever S1Inventory found
     * TIPPER kinds — mirrors own them on every race now) */
    if (features & FEAT_TIPPER_VIS) {
        Feature_TipperVisual(board, level);
    }
    /* Swirl zones (Dizzy + Master) */
    if (features & FEAT_SWIRL) {
        if (featDbg < 3) DebugLog("  [update] Feature_SwirlZones...");
        Feature_SwirlZones(board, level);
        if (featDbg < 3) DebugLog("  [update] Feature_SwirlZones done");
    }
    /* Secret pose (v1.1.0): tilted secrets only; identity = no-op.
     * Presence = UNI_SECRET_OBJ/drawer-16 (no FEAT bit needed: get-only
     * ext read, returns immediately when no secret exists). */
    Feature_SecretPose(board, level);
    /* Gluebie pose (v1.1.0): tilted gluebies only; identity = no-op. */
    Feature_GluebiePose(board);
    /* Turret pose (v1.1.0): tilted turrets only; identity = baked pose. */
    Feature_TurretPose(board);
    /* Windmill (Tower) */
    if (features & FEAT_WINDMILL) {
        if (featDbg < 3) DebugLog("  [update] Feature_Windmill...");
        Feature_Windmill(board, level);
        if (featDbg < 3) DebugLog("  [update] Feature_Windmill done");
    }

    /* Lifter motion loop (Up/Odd) — native per-frame positional loop replica
     * (plays at each live lifter; silent when the native channel is empty,
     * with a one-line diag per board saying so). Presence-driven: no-ops
     * where no Lifter-kind object exists. */
    { static int llReachB = 0;
      if (board && llReachB != (int)board) { llReachB = (int)board;
        Gm_LogSkip("[update] reached-lifter-call\r\n"); } }
    Feature_LifterLoop(board);

    /* BadBall spawner (Odd) */
    if (features & FEAT_BADBALL) {
        if (featDbg < 3) DebugLog("  [update] Feature_BadBallSpawner...");
        Feature_BadBallSpawner(board, level);
        if (featDbg < 3) DebugLog("  [update] Feature_BadBallSpawner done");
    }
    if (featDbg < 3) featDbg++;
    /* Note: Bumper decay, neon camera, and sky popcylinders are handled in
       UniversalRaceState (slot 19), NOT here. In the original game, these
       are in the RaceState handler, not Board_Update. */
}

/* Naked thunk for vtable slot 1 (Board_Update) */
/* Replaces the original __fastcall Board_Update(board) with UniversalBoardUpdate */
/* Must be callable via vtable indirect call: CALL [vtable+0x4] */
/* We patch each level's vtable[1] to point to UniversalBoardUpdate */

/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Race State (Slot 19) — replaces all 15 per-level RaceState handlers
 *
 * Calls Board_UpdateRaceState first, then dispatches to feature blocks
 * that belong in RaceState (bumper decay, neon camera, sky popcylinders).
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef void (__fastcall *ToobClampZoom_t)(int board);
static ToobClampZoom_t g_ToobClampZoom = NULL;

void __fastcall UniversalRaceState(void *board) {
    if (!g_BoardUpdateRaceState || !board) return;


    /* First-seen board log: reveals native-vs-universal construction paths
     * (a native board here means the ctor dispatch was bypassed). */
    {
        static void *rs_lastBoard = NULL;
        if (board != rs_lastBoard) {
            rs_lastBoard = board;
            char bl[160];
            wsprintfA(bl, "[raceState] first-seen board=%p vt=0x%X level=%d content=%d",
                board, *(DWORD *)board, GetCurrentLevel(board),
                ContentFileId(GetBoardExt(board)));
            DebugLog(bl);
        }
    }
    static int s_rsCount = 0;
    s_rsCount++;
    if (s_rsCount <= 3) {
        char dbg[128];
        wsprintfA(dbg, "  [raceState] #%d calling Board_UpdateRaceState...", s_rsCount);
        DebugLog(dbg);
    }
    { void *sdx = GetBoardExt(board); if (sdx && ContentFileId(sdx) == 13 && (s_rsCount == 1 || s_rsCount % 600 == 0)) { char sd[96]; wsprintfA(sd, "SKYRS tick #%d board=0x%08X", s_rsCount, (DWORD)board); SkyDiag(sd); } }

    /* Single-chain rule (2026-09-12 audit, 2026-11-25 universal cut):
     * every board runs the shared base handler exactly once, then the
     * ext-driven feature blocks below. No native per-level orig runs:
     * 10 of 15 origs already WERE base; Beginner/Toob/Up/Neon/Sky customs
     * audited and absorbed (dead timers / waived clamp / empty-list walk /
     * mod-side followers / universal Sky path). */
    (void)0;

    /* Get level (feature blocks below still take it as context) and run
     * the universal handler. The old per-level orig dispatch is gone —
     * see the universal-racestate note below. Native-ctor fast path
     * (UNI_NATIVE_HANDLERS) is dead code: nativeCtor is always NULL
     * (both assignments are if(0)), so no board ever sets the flag. */
    int level = GetCurrentLevel(board);
    if (level == 0) return;
    /* Pause gate (same as update path): stale-paused boards (v1y) and the
     * ESC menu must not advance the base race state. */
    if (!IsBadReadPtr((void *)board, 0x900) && *(BYTE *)((char *)board + 0x874)) return;
    /* Retired: native RaceState fast path (no native-built boards exist). */
    /* Universal racestate: EVERY board runs the shared base handler plus
     * the ext-driven feature blocks below. No native per-level orig runs
     * anywhere (2026-11-25: Beginner timers / Toob clamp / Up lifter-walk /
     * generic same-slot orig all cut — audited, see LEVEL_GATES_TODO #1).
     * 10 of 15 native origs already WERE base (slot19==0x41B130); the
     * customs: Beginner decayed dead +0x642C timers (mod decays ext instead),
     * Toob added an intro zoom clamp (dropped per user — visual check later),
     * Up walked its +0x436C VAC-face list calling v[0] (vacuum update
     * 0x43D160 — CORRECTION 2026-11-26: not the deleting dtor; v[2] is the
     * dtor. The list was empty under the mod only because no VAC builder
     * existed yet). Faces now build into an ext list (Vac_BuildTubes,
     * presence-only) and Feature_Vacuum drives the same v[0] call shape.
     * Neon/Sky/Tower already owned mod-side. */
    g_BoardUpdateRaceState(board);
    /* Native base advances the shared waver's wave phase (+0x28 += 5.0,
     * 0x46A930 via 0x41B158); the dedicated pennant waver needs the same
     * per-tick advance or PENNANT* renders a frozen pose (gm_09). */
    Pennant_TickWave(board);
    if (s_rsCount <= 4) DebugLog("  [raceState] base call returned");

    DWORD extFeat = GetBoardFeat(board);
    DWORD features = extFeat; // Option B: pure S1-driven, no g_updateFeatures fallback
    if (!features) return;
racestate_features:
    if (*(BYTE*)((char*)board+0x874)) return;
    if (features & FEAT_BUMPER_DECAY)
        Feature_BumperDecay(board, level);

    /* Neon camera follow (Neon) */
    if (features & FEAT_NEON_CAM)
        Feature_NeonCamera(board, level);

    /* Sky popcylinder activator (Sky) */
    if (features & FEAT_SKY_POPCYL)
        Feature_SkyPopcylinder(board, level);

    /* VAC transport tubes (Up): v[0] tick on each ext-list face */
    if (features & FEAT_VACUUM)
        Feature_Vacuum(board, level);
}
