/* Chapter 6 - collision config + UniversalDispatchCollision (LevelFeatures.c lines 4418-5674) */
#ifndef GM_DYN_MAXTYPES
#define GM_DYN_MAXTYPES 32 /* mirror of gm_11 (v1.1.0: included later in the shell chain) */
#endif
#ifndef GM_DYN_IDX0_BASE
#define GM_DYN_IDX0_BASE 0xBEE0 /* mirror of gm_11: 16 native families */
#define GM_DYN_IDX0_CUST_BASE 0xBF2C /* v1.1.0: custom families 16..31 (mirror gm_11) */
#endif
static int Gm_DrawerCount(void *ext, int type);
/* v39.8 (wobbly pattern): resolve the touched entity to its drawer index.
 * Candidates mirror the shell's gm_exact_obj: the touch pair (sceneObj /
 * meshObj already captured at the dispatcher head) plus each +0x47C entity.
 * Drawer obj equality may never hold for wheels (drawers store the shared
 * mesh?) — then this returns a pseudo-index only on a vtable-set hit among
 * SAME-FAMILY drawers... intentionally NOT done here: vtable-only matching
 * across instances is the proximity failure again. Exact means pointer
 * equality with a drawer/idx0 obj; anything else returns -1 and the caller
 * falls back to nearest. idx0 hit returns 0. Type must match. */
static int Gm_ExactDrawerIndex(void *ext, int type, int ent) {
    int nd, si;
    if (!ext || ent <= 0 || type < 0 || type >= GM_DYN_MAXTYPES) return -1;
    nd = Gm_DrawerCount(ext, type);
    for (si = 1; si < nd; si++) {
        void *sl = Gm_DynSlotPtr(ext, type, si);
        if (!sl || IsBadReadPtr(sl, 64)) continue;
        if (((int *)sl)[2] == ent) return si;
    }
    { int t0i486 = (type < 16) ? type : (type - 16);
      int t0b486 = (type < 16) ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE;
      if (!IsBadReadPtr((void *)((char *)ext + t0b486 + t0i486 * 16), 16)) {
          DWORD *t0 = (DWORD *)((char *)ext + t0b486);
          if ((int)t0[t0i486 * 4] == ent) return 0;
      } }
    return -1;
}
static void *Gm_DynSlotPtr(void *ext, int type, int idx);
/* ═══════════════════════════════════════════════════════════════════════════
 * Universal DispatchCollision (Slot 29) — merges all 15 per-level handlers
 *
 * Instead of delegating to per-level handlers, this function implements ALL
 * collision event checks from all 15 levels in one place. Each level-specific
 * event is gated by its per-board COLL_FLAG_* bit (S1-driven, set in
 * BuildCollisionFlags). At the end, it calls DispatchCollisionEvents
 * (the global handler) which handles shared events (N:GOAL, N:TARPIT, etc.).
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Toob branch self-diagnosis: RETIRED 2026-11-26 (user asked to drop
 * unneeded logs). No-op stub in the public build; verbose builds
 * route to DebugLog. */
void ToobDiag(const char *line) { if (GM_LOG_VERBOSE) DebugLog(line); else (void)line; }
void Gm_LogSkip(const char *line); /* game-dir global_mod.log "[created] ..." lines (gm_11) */

/* Collision handler function pointer types */
/* Native Sound_PlayChannel (0x4597B0): ECX=channel + pushed float volume
 * (native pushes 0x3F800000), callee cleans 4 (RET 4). A 1-arg thiscall
 * pushes nothing, so the callee's RET 4 shifts ESP+4 on return — every
 * subsequent esp-relative read in the caller is off by 4 (proven Tower
 * crash 0001:00008CD7 at the next flag check after a catapult touch).
 * Always call with (channel, 1.0f). */
typedef void (__thiscall *Sound_PlayChannel_t)(int channel, float volume);
typedef void (__thiscall *Ball_DizzyImmunity_t)(int *ball, long time);
typedef void (__fastcall *Ball_Grow_t)(int ball);
typedef void (__fastcall *Ball_Shrink_t)(int ball);
typedef void (__thiscall *Ball_SetName_t)(int *ball, char *name);
typedef void (__fastcall *Ball_ApplyTrajectory_t)(int ball);
typedef void (__fastcall *Ball_SetTiltedGravity_t)(int ball);
typedef void (__fastcall *Ball_SetFlatGravity_t)(int ball);
typedef void (__fastcall *Rotator_MarkTriggered_t)(int obj);
typedef void (__fastcall *Rotator_PlayCollisionSound_t)(int obj);
typedef void (__fastcall *Rotator_TriggerSound_t)(int obj);
typedef void (__fastcall *Rotator_StartSound_t)(int obj);
typedef void (__thiscall *Rotator_AddBall_t)(void *obj, int ball);
typedef void (__fastcall *CheckArenaUnlock_t)(int board);
typedef void (__fastcall *Catapult_Launch_t)(int obj);
typedef void (__fastcall *Trapdoor_Open_t)(int obj);
typedef void (__fastcall *Trapdoor_Activate_t)(int obj);
typedef void (__fastcall *Saw_AlertActivate_t)(int obj);
typedef void (__fastcall *Saw_Activate_t)(int obj);
typedef void (__fastcall *Bell_Activate_t)(int obj);
typedef void (__fastcall *Judge_Reset_t)(int obj);
typedef void (__thiscall *ScoreDisplay_SetTime_t)(void *obj, long time);
typedef void (__fastcall *CreateBonkPopup_t)(int obj);
typedef void (__fastcall *Hammer_ChaseStart_t)(int obj);
typedef void (__thiscall *Pendulum_PlayCollisionSound_t)(void *obj, int ball);
typedef void (__thiscall *Pendulum_AddIndex_t)(void *obj, int ball);
typedef int (__thiscall *ScoreObject_ctor_t)(void *mem, int board, int timerOffset, const char *label);
/* MWParser tag destructor: native (Odd 0x40EE29) calls vtable[0] as
 * TagDtor(tag, 1) — ECX=tag pointer, flag 1 pushed. A bare (1) call would
 * put 1 in ECX and push nothing (wrong this + stack shift). */
typedef void (__thiscall *MWParser_TagDtor_t)(void *tag, int flags);
typedef void (__fastcall *Timer_Decrement_t)(int obj);
typedef void *__thiscall (*ArenaScoreParticle_ctor_t)(void *mem, int app);
typedef float *(__thiscall *AthenaHashTable_Lookup_t)(void *hashTable, float *out, const char *key, char *found);
typedef int (__thiscall *AthenaList_ContainsValue_t)(void *list, int item);
typedef void (__thiscall *SceneObject_sub1_ctor_t)(void *out);
typedef void (__thiscall *AthenaString_Set_t)(void *obj, const char *str);
typedef void *__thiscall (*MWParser_ReadTag_t)(void *obj);
typedef void (__thiscall *StreamReader_dtor_t)(void *obj);
typedef void (__thiscall *Audio_PlayMusic_t)(void *musicDevice, const char *name);
typedef float (__thiscall *Difficulty_GetTimeModifier_t)(int app, float time);
typedef char *__cdecl (*AthenaString_Format_t)(int obj, const char *fmt);
typedef void (__cdecl *AthenaString_SprintfToBuffer_t)(char *buf, const char *fmt);
/* (Wave_Fn_t typedef lives near top) */
typedef void (__thiscall *Scene_RegisterObject_t)(void *gfx, int playerSlot, int *obj);
typedef void (__thiscall *AthenaList_RemoveByValue_t)(void *list, int item);
typedef void (__fastcall *NeonPlatform_Activate_t)(int obj);
typedef void (__thiscall *SquareWobbly_Activate_t)(void *obj, int ball);
typedef void (__thiscall *Wavy_Activate_t)(void *obj, int ball);
typedef void (__thiscall *Spinner_Activate_t)(void *obj, int ball);
typedef void (__thiscall *Gear_AddBall_t)(void *obj, int ball);
typedef void (__fastcall *NormalGravityReset_t)(int ball);
typedef void (__fastcall *DropLift_Activate_t)(int obj);
typedef int (__thiscall *CPUID_RNG_Fn_t)(void *ptr, int range, int flag);

/* Collision handler function pointers */
static Sound_PlayChannel_t          g_SoundPlayChannel = NULL;
static Ball_DizzyImmunity_t         g_BallDizzyImmunity = NULL;
static Ball_Grow_t                  g_BallGrow = NULL;
static Ball_Shrink_t                g_BallShrink = NULL;
static Ball_SetName_t               g_BallSetName = NULL;
static Ball_ApplyTrajectory_t       g_BallApplyTrajectory = NULL;
static Ball_SetTiltedGravity_t      g_BallSetTiltedGravity = NULL;
static Ball_SetFlatGravity_t        g_BallSetFlatGravity = NULL;
static Rotator_MarkTriggered_t      g_RotatorMarkTriggered = NULL;
static Rotator_PlayCollisionSound_t g_RotatorPlayCollisionSound = NULL;
static Rotator_TriggerSound_t       g_RotatorTriggerSound = NULL;
static Rotator_StartSound_t         g_RotatorStartSound = NULL;
static Rotator_AddBall_t            g_RotatorAddBall = NULL;
static CheckArenaUnlock_t           g_CheckArenaUnlock = NULL;
static Catapult_Launch_t            g_CatapultLaunch = NULL;
static Trapdoor_Open_t              g_TrapdoorOpen = NULL;
static Trapdoor_Activate_t          g_TrapdoorActivate = NULL;
static Saw_AlertActivate_t          g_SawAlertActivate = NULL;
static Saw_Activate_t               g_SawActivate = NULL;
static Bell_Activate_t              g_BellActivate = NULL;
static Judge_Reset_t                g_JudgeReset = NULL;
static ScoreDisplay_SetTime_t       g_ScoreDisplaySetTime = NULL;
static CreateBonkPopup_t            g_CreateBonkPopup = NULL;
static Hammer_ChaseStart_t          g_HammerChaseStart = NULL;
static Pendulum_PlayCollisionSound_t g_PendulumPlayCollisionSound = NULL;
static Pendulum_AddIndex_t          g_PendulumAddIndex = NULL;
static ScoreObject_ctor_t           g_ScoreObjectCtor = NULL;
static Timer_Decrement_t            g_TimerDecrement = NULL;
static ArenaScoreParticle_ctor_t    g_ArenaScoreParticleCtor = NULL;
AthenaHashTable_Lookup_t    g_AthenaHashTableLookup = NULL; /* extern: shared with gm_05 saw-park probe */
static AthenaList_ContainsValue_t  g_AthenaListContainsValue = NULL;
static SceneObject_sub1_ctor_t     g_SceneObjectSub1Ctor = NULL;
static AthenaString_Set_t          g_AthenaStringSet = NULL;
static MWParser_ReadTag_t          g_MWParserReadTag = NULL;
static StreamReader_dtor_t         g_StreamReaderDtor = NULL;
static Audio_PlayMusic_t           g_AudioPlayMusic = NULL;
static Difficulty_GetTimeModifier_t g_DifficultyGetTimeModifier = NULL;
static AthenaString_Format_t       g_AthenaStringFormat = NULL;
static AthenaString_SprintfToBuffer_t g_AthenaStringSprintfToBuffer = NULL;
static Wave_Fn_t                   g_WaveCos = NULL;
/* g_WaveSin forward-declared near top (used by UniversalRenderImpl Tower bob) */
/* (Wave_Fn_t typedef lives near top) */
static Scene_RegisterObject_t      g_SceneRegisterObject = NULL;
static AthenaList_RemoveByValue_t  g_AthenaListRemoveByValue = NULL;
static NeonPlatform_Activate_t     g_NeonPlatformActivate = NULL;
static SquareWobbly_Activate_t     g_SquareWobblyActivate = NULL;
static Wavy_Activate_t             g_WavyActivate = NULL;
static Spinner_Activate_t          g_SpinnerActivate = NULL;
static Gear_AddBall_t              g_GearAddBall = NULL;
static NormalGravityReset_t        g_NormalGravityReset = NULL;
static DropLift_Activate_t         g_DropLiftActivate = NULL;
static CPUID_RNG_Fn_t              g_CPUIDRNG = NULL;

/* ═══════════════════════════════════════════════════════════════════════════
 * The merged UniversalDispatchCollision — handles ALL collision events from
 * all 15 levels, then calls DispatchCollisionEvents for global events.
 * ═══════════════════════════════════════════════════════════════════════════ */

/* E:BRANCH teleport driver — shared by the dispatcher touch path and the
 * per-frame proximity path (native-ctor boards bypass dispatcher touches).
 * Collects <branch>-POSxx/VECTORxx pairs, RNG-picks one, arms C3C/C40 and
 * the phys launch velocity. Guarded by callers (C3C==0, prev-outside). */
static void FireBranchTeleport(void *board, int *ball, const char *branchName, int isBranchB) {
    if (!g_AthenaHashTableLookup || !g_Vec3NormalizeAndScale ||
        !g_AthenaListInit || !g_AthenaListAppend || !g_AthenaListGetSize ||
        !g_operatorNew)
        return;
    void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
    if (!ht) return;
    /* Local AthenaList for position+vector pairs */
    char listBuf[0x420]; /* AthenaList struct */
    g_AthenaListInit(listBuf, 0);

    /* Collect up to 5 POS/VECTOR pairs from hash table */
    int i;
    for (i = 1; i <= 5; i++) {
        char posKey[64], vecKey[64];
        /* Bounded: branchName comes from the touched S1 name (authorable,
         * unbounded); gm_sprintf is unbounded, so truncate first.
         * "BRANCH(B)-VECTOR05" is the longest real key (18 chars). */
        int blen = branchName ? (int)strlen(branchName) : 0;
        if (blen > 48) blen = 48;
        { char bn[49]; int bi; for (bi = 0; bi < blen; bi++) bn[bi] = branchName[bi]; bn[blen] = 0;
          sprintf(posKey, "%s-POS%.2d", bn, i);
          sprintf(vecKey, "%s-VECTOR%.2d", bn, i); }

        float pos[3] = {0,0,0};
        float vec[3] = {0,0,0};
        char found1 = 0, found2 = 0;

        if (g_AthenaHashTableLookup) g_AthenaHashTableLookup(ht, pos, posKey, &found1);
        if (!found1) break;
        if (g_AthenaHashTableLookup) g_AthenaHashTableLookup(ht, vec, vecKey, &found2);
        if (!found2) break;

        /* Allocate 0x18 bytes: pos[3] + vec[3] */
        float *entry = (float *)g_operatorNew(0x18);
        if (entry) {
            entry[0] = pos[0]; entry[1] = pos[1]; entry[2] = pos[2];
            entry[3] = vec[0]; entry[4] = vec[1]; entry[5] = vec[2];
            if (g_AthenaListAppend) g_AthenaListAppend(listBuf, (int)entry);
        }
    }

    /* Pick a random entry and compute direction */
    int count = g_AthenaListGetSize(listBuf);
    if (count > 0) {
        int rngIdx = RNG_call((void *)0x4F7360, 0, count, 0);
        if (rngIdx < 0) rngIdx = 0;
        if (rngIdx >= count) rngIdx = 0;

        /* Get the entry at rngIdx — direct bounded index
         * (the old stateful-iterator walk is the Tower-crash
         * shape; a fresh local list needs no cursor). */
        float *entry = NULL;
        if (count >= 1 && rngIdx >= 0 && rngIdx < count) {
            int *items = *(int **)(listBuf + 0x40C);
            if (items && !IsBadReadPtr(items + rngIdx, 4))
                entry = (float *)items[rngIdx];
        }

        if (entry) {
            /* direction = vec - pos */
            float dx = entry[3] - entry[0];
            float dy = entry[4] - entry[1];
            float dz = entry[5] - entry[2];
            float dir[3] = {dx, dy, dz};
            if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 1.0f);

            /* Double the direction */
            dx = dir[0] + dir[0];
            dy = dir[1] + dir[1];
            dz = dir[2] + dir[2];

            /* Set trajectory target = entry pos */
            *(BYTE *)((char *)ball + 0xC3C) = 1;
            *(float *)((char *)ball + 0xC40) = entry[0];
            *(float *)((char *)ball + 0xC44) = entry[1] + *(float *)((char *)ball + 0x284) + 1.0f;
            *(float *)((char *)ball + 0xC48) = entry[2];

            /* For (B) branches, double direction again (4x total) */
            if (isBranchB) {
                dx += dx; dy += dy; dz += dz;
            }

            { char dl[192]; wsprintfA(dl, "BRANCH count=%d idx=%d dest=(%d,%d,%d) C3C=%d", count, rngIdx,
                (int)entry[0], (int)(entry[1] + *(float *)((char *)ball + 0x284) + 1.0f),
                (int)entry[2], (int)*(BYTE *)((char *)ball + 0xC3C)); ToobDiag(dl); }
            /* Set ball velocity */
            int phys = ball[0x69];
            if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                *(float *)(phys + 0xCA4) = dx;
                *(float *)(phys + 0xCA8) = dy;
                *(float *)(phys + 0xCAC) = dz;
            }
        }
    }

    /* Free all allocated entries */
    {
        /* Bounded indexed free (no iterator cursor). */
        typedef void (__cdecl *free_fn)(void *);
        static free_fn g_free = NULL;
        if (!g_free) g_free = (free_fn)(g_moduleBase + 0x000BA74D);
        if (g_free) {
            int n = g_AthenaListGetSize(listBuf);
            int *items = *(int **)(listBuf + 0x40C);
            if (n >= 1 && n <= 64 && items && !IsBadReadPtr(items, (unsigned)n * 4)) {
                int fi;
                for (fi = 0; fi < n; fi++) {
                    void *p = (void *)items[fi];
                    if (p && !IsBadReadPtr(p, 4)) g_free(p);
                }
            }
        }
    }
    /* Vec3List_Free cleans up the AthenaList itself */
    {
        typedef void (__thiscall *Vec3List_Free_t)(void *list);
        Vec3List_Free_t freeFn = (Vec3List_Free_t)g_Vec3ListFree;
        if (freeFn) freeFn(listBuf);
    }
}

/* Universal object-touch routing (board vtable +0x88, slot 34).
 * Native per-class slot 34: Master's (0x412F80) handles BONKPOPUP (breaks the
 * halves at 0x5418/0x541C + sound) and BONKBASH (bonk consumes the 0x5428
 * popcylinders); most classes are no-ops. Master-file-in-another-slot broke
 * nothing because the slot's no-op ran — same file, different class table.
 * Presence gate (never filename/slot): run Master's handler only when this
 * board actually carries Master touch objects (halves / bonk / inited pop
 * list); otherwise run the slot's own orig (preserves native behavior). */
void __thiscall UniversalSlot34Touch(void *board, void *touched) {
    void *ext = GetBoardExt(board);
    int hasMasterTouch = 0;
    /* v39.94 split gate: BONKBASH (popcylinder consumption) must run
     * whenever this board carries BONKCYLINDERs + a bonk -- the native
     * delegate's BONKBASH half only needs board+0x5428 (real list iff
     * FEAT_POP_LISTS) and board+0x540C (bonk). It does NOT need the
     * BBRIDGE halves (those are only derefed by the BONKPOPUP half).
     * Requiring halves + pop-list together (pre-v39.94) left custom
     * Expert (bonk + BONKCYLINDERs, no BBRIDGE S1s) with inert cylinders:
     * creates all succeeded, touch delegate never ran.
     * BONKPOPUP still requires both halves (native derefs unguarded). */
    if (ext && (GetBoardFeat(board) & FEAT_POP_LISTS) &&
        BoardHasOffset(board, 0x540C, 4) && *(void **)((char *)board + 0x540C) &&
        touched && !IsBadReadPtr((void *)touched, 8) &&
        strstr((const char *)touched, "BONKBASH")) {
        ((Slot34Touch_t)(g_moduleBase + RVA_MasterSlot34Touch))(board, touched);
        return;
    }
    if (ext && !IsBadReadPtr((char *)ext + UNI_BBRIDGE1_OBJ, 8)) {
        /* Break needs BOTH halves: native 0x412F80 derefs 0x5418/0x541C with
         * no null check (touch-crash 0001:00035E7C on bonk-only boards —
         * stock Expert has a Bonk S1 but no BBRIDGE S1s, leaving those slots
         * uninitialized garbage). Bonk alone never arms the Master delegate.
         * Halves alone must NOT arm it either (v39.40): the delegate's
         * BONKBASH half walks board+0x5428, which is only a real list
         * when BONKCYLINDER creates init it (FEAT_POP_LISTS). Boards with
         * halves but no BONKCYLINDERs (Dizzy mashup) faulted in that walk
         * (crash 0001:0001203D). The ctor now inits 0x5428 empty as a
         * backstop; the BONKPOPUP break stays covered by the gm_06 touch
         * handler + gm_04 stage2 (both ext-identity guarded). */
        if ((GetBoardFeat(board) & FEAT_POP_LISTS) &&
            *(void **)((char *)ext + UNI_BBRIDGE1_OBJ) && *(void **)((char *)ext + UNI_BBRIDGE2_OBJ))
            hasMasterTouch = 1;
    }
    if (hasMasterTouch) {
        ((Slot34Touch_t)(g_moduleBase + RVA_MasterSlot34Touch))(board, touched);
        return;
    }
    { int lvl = GetCurrentLevel(board);
      if (lvl >= 1 && lvl <= 15 && g_origSlot34[lvl])
          ((Slot34Touch_t)g_origSlot34[lvl])(board, touched); }
}

void __thiscall UniversalDispatchCollision(void *board, int *ball, int *collPair) {

    if (!board || !ball || !collPair) goto call_global;
    void* ext = GetBoardExt(board);
    /* Get-only: an ext-less board is mid-teardown (ext freed on race close).
     * Resurrecting one here would bind zombie state to a dying board. */
    if (!ext) goto call_global;
    int level = GetCurrentLevel(board);
    /* Retired: native per-content slot-29 handler (no native-built boards
     * exist; every touch runs the universal dispatcher below). */
    if (level == 0 || level > 15) goto call_global;

    DWORD *cp = (DWORD *)collPair;
    char *name = NULL;
    DWORD meshBuf = cp[1]; /* collPair[1] = mesh buffer */
    /* (Dead native-Toob bumper fixup removed 2026-11-25: it required
     * UNI_NATIVE_CTOR=1, always 0 — every board is replica-built and
     * bumper touches arrive with N:BUMPERn names from the S6 meshes.) */
    if (meshBuf && !IsBadReadPtr((void *)meshBuf, 0x868)) {
        name = *(char **)(meshBuf + 0x864);
        if (!name || IsBadReadPtr(name, 4)) name = NULL;
    }
    if (!name) goto call_global;

    /* Name hardening (Tower 0xA8EA/0xAA4A crash): the gate below runs
     * 60+ prefix compares + hash lookups on this pointer. A dangling or
     * short name (readable first 4 bytes, garbage after) can pass a gate
     * on recycled heap bytes and crash deep inside a block. Require the
     * full 64-byte probe + NUL termination; anything less runs native
     * collision only. A BADNAME line in last_touch.txt proves the touch
     * that preceded a crash was garbage, not a real trigger. */
    {
        int nn = 0;
        if (IsBadReadPtr(name, 64)) nn = -1;
        else { while (nn < 63 && name[nn]) nn++; if (nn >= 63) nn = -1; }
        if (nn < 0) {
            memcpy(g_touchName, "BADNAME", 8);
            g_touchDirty = 1;
            goto call_global;
        }
    }

    /* Crash-forensics (diag): record the last touched trigger name. The
     * tiny file is rewritten only when the name CHANGES (resting on a
     * plane costs one write, never per-frame I/O). After a crash this
     * file names the exact touch that preceded it. */
    {
        static char s_lastTouch[64] = {0};
        if (!IsBadReadPtr(name, 64) && my_stricmp(name, s_lastTouch) != 0) {
            size_t nl = 0; while (nl < 63 && name[nl]) nl++;
            memcpy(s_lastTouch, name, nl); s_lastTouch[nl] = 0;
            /* No file I/O here (Tower crash forensics): record to a global,
             * UniversalBoardUpdate flushes it to last_touch.txt on a clean
             * stack. Pure memcpy in the hot path cannot fault. */
            memcpy(g_touchName, s_lastTouch, 64);
            g_touchDirty = 1;
        }
    }

    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    int difficulty = (app && !IsBadReadPtr((void *)app, 0x800)) ? *(int *)(app + APP_DIFFICULTY) : 0;
    DWORD sceneObj = cp[0]; /* *collPair = scene object pointer */
    DWORD meshObj = (sceneObj && !IsBadReadPtr((void *)sceneObj, 0x500)) ? *(DWORD *)(sceneObj + 0x47C) : 0;
    /* Gross-garbage guard (Tower garbage-name class): a stale sceneObj can
     * yield a non-null but unmapped meshObj that passes every null check
     * below and AVs on +0x10E4. Entity objects here are all >> 0x500. */
    if (meshObj && IsBadReadPtr((void *)meshObj, 0x500)) meshObj = 0;

    /* ── Beginner/Toob/Master: N:BUMPER ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BUMPER)) && my_strnicmp(name, "N:BUMPER", 8) == 0) {
        float px = *(float *)((char *)ball + 0x164);
        float py = *(float *)((char *)ball + 0x168);
        float pz = *(float *)((char *)ball + 0x16C);
        if (g_SoundPlay3D && app) {
            DWORD snd = *(DWORD *)(app + 0x448);
            if (snd) g_SoundPlay3D((void *)snd, px, py, pz, 1.0f);
        }
        /* Bumper-hit velocity (S1-driven, no level hardcode): scale+max
         * come from ext, fed by the optional BUMPER(max,scale) S1 at
         * load (defaults 4.0/10.0 — the old base values, Ghidra-verified
         * _DAT_004cf41c/_DAT_004cf9f8; Master's 5.0/12.0 were unreachable
         * by file content). Old level==14 gate removed 2026-11-26. */
        float velScale = *(float *)((char *)ext + UNI_BUMPER_VELSCALE);
        float maxSpeed = *(float *)((char *)ext + UNI_BUMPER_MAXSPEED);
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            float vx = *(float *)(phys + 0xCA4);
            float vz = *(float *)(phys + 0xCAC);
            float vy = 0.0f;
            vx *= velScale; vz *= velScale;
            float speedSq = vx*vx + vz*vz;
            if (speedSq < 25.0f) {
                if (speedSq > 0.0001f) {
                    float s = 5.0f / sqrtf(speedSq);
                    vx *= s; vz *= s;
                }
            }
            speedSq = vx*vx + vz*vz;
            if (speedSq > maxSpeed * maxSpeed) {
                float s = maxSpeed / sqrtf(speedSq);
                vx *= s; vz *= s;
            }
            *(float *)(phys + 0xCA4) = vx;
            *(float *)(phys + 0xCA8) = vy;
            *(float *)(phys + 0xCAC) = vz;
        }
        long bumperNum = atol(name + 8);
        // Orig writes slot 0 (atol("")=0 -> board+0x6428) but slot 0 is never decayed
        // (decay covers 0x642C+) nor rendered (render reads 0..7 of lit 1..8); no vanilla
        // file uses bare N:BUMPER, so skipping the write is behavior-preserving.
        // Dynamic capacity: accept 1..BUMPER_LIT_MAX (single- or multi-digit).
        if (bumperNum < 1 || bumperNum > BUMPER_LIT_MAX) goto call_global;
        /* Toob-native bumper counter (Ghidra-verified 0x410020):
         * board+0x6448+num*4 = 1.0 (content-driven, works in any slot).
         * Native table holds 8 — only mirror slots 1-8. */
        if (bumperNum <= BUMPER_NATIVE_COUNT && BoardHasOffset(board, 0x6448 + bumperNum * 4, 4))
            *(float *)((char *)board + 0x6448 + bumperNum * 4) = 1.0f;
        DWORD litBase = UNI_BUMPER_LIT;
        // BUMPER_LIT is unified -> ext ; adjust for 1-based naming: lit index = bumperNum-1
        *(DWORD *)((char *)ext + (bumperNum-1) * 4 + litBase) = 0x3F800000;
    }

    /* ── Intermediate: N:BRIDGE ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BRIDGE)) && my_stricmp(name, "N:BRIDGE") == 0) {
        /* v39.7: W15 deck-gate removed (was dead in v38 — W15 maps 0 and
         * the [15]=1 mark never executed; the v39 family tag made it
         * spuriously true). Singleton state covers drawer 0. */
        int deckGo = (*(int *)((char *)ext + UNI_BRIDGE_STATE) == 3);
        if (deckGo) {
            *(BYTE *)((char *)ball + 0x778) = 1;
        }
        /* Original Intermediate handler returns for N:BRIDGE regardless of
         * state — does NOT call DispatchCollisionEvents. Since N:BRIDGE is
         * not a global event, skipping call_global is equivalent. */
        return;
    }

    /* ── Dizzy: N:WATERWHEEL ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_WATERWHEEL)) && my_strnicmp(name, "N:WATERWHEEL", 12) == 0) {
        *(BYTE *)((char *)ball + 0x778) = 1;
        /* v1.1.3 parity with the shell path: record the touched wheel's
         * drawer idx on the ball (+0x77A); -1 = unresolved => no carry
         * (v1.1.4 trust-the-game: no nearest fallback in gm_03). */
        { int wex6 = -1, di6;
          if (sceneObj) { di6 = Gm_ExactDrawerIndex(ext, 1, (int)sceneObj); if (di6 >= 0) wex6 = di6; }
          if (wex6 < 0 && meshObj) { di6 = Gm_ExactDrawerIndex(ext, 1, (int)meshObj); if (di6 >= 0) wex6 = di6; }
          if (wex6 < 0 && meshObj && !IsBadReadPtr((void *)meshObj, 0x480)) { di6 = Gm_ExactDrawerIndex(ext, 1, *(int *)((char *)meshObj + 0x47C)); if (di6 >= 0) wex6 = di6; }
          *(signed char *)((char *)ball + BALL_WHEEL_IDX_OFS) = (signed char)wex6;
        }
        return; /* Dizzy returns early */
    }

    /* ── Dizzy: N:WHEELEMBED ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_WHEELEMBED)) && my_stricmp(name, "N:WHEELEMBED") == 0) {
        /* v39.9 EXACT-ONLY (wobbly pattern, verified on-box via=3 on
         * v39.8): resolve THIS touch's wheel by pointer identity
         * (sceneObj/meshObj/+0x47C vs wheel drawers). No exact = no
         * reposition — vanilla parity, no proximity fallback. via: 3=exact,
         * 0=singleton (named), -1=no exact (skip). */
        float cx = *(float *)((char *)ext + UNI_WHEELEMBED_X);
        float cy = *(float *)((char *)ext + UNI_WHEELEMBED_Y);
        float cz = *(float *)((char *)ext + UNI_WHEELEMBED_Z);
        int wvia = 0;
        {
            int cands[4]; int nc6 = 0, ci6;
            if (sceneObj) cands[nc6++] = (int)sceneObj;
            if (meshObj) cands[nc6++] = (int)meshObj;
            if (sceneObj && !IsBadReadPtr((void *)sceneObj, 0x480)) {
                int e6 = *(int *)((char *)sceneObj + 0x47C);
                if (e6 && e6 != (int)sceneObj && e6 != (int)meshObj) cands[nc6++] = e6;
            }
            if (meshObj && !IsBadReadPtr((void *)meshObj, 0x480)) {
                int e6 = *(int *)((char *)meshObj + 0x47C);
                if (e6 && e6 != (int)sceneObj && e6 != (int)meshObj) cands[nc6++] = e6;
            }
            for (ci6 = 0; ci6 < nc6 && !wvia; ci6++) {
                int di6 = Gm_ExactDrawerIndex(ext, 1, cands[ci6]);
                if (di6 > 0) {
                    void *sl6 = Gm_DynSlotPtr(ext, 1, di6);
                    if (sl6) {
                        cx = ((float *)sl6)[3];
                        cy = ((float *)sl6)[4];
                        cz = ((float *)sl6)[5];
                        wvia = 3;
                    }
                } else if (di6 == 0) {
                    DWORD *t0 = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                    cx = ((float *)t0)[1 * 4 + 1];
                    cy = ((float *)t0)[1 * 4 + 2];
                    cz = ((float *)t0)[1 * 4 + 3];
                    wvia = 3;
                }
            }
            if (!wvia) {
                /* v39.9: no exact wheel named — skip reposition entirely
                 * (vanilla parity); goto emb_skip prints the via=-1 probe. */
                wvia = -1;
                goto emb_skip;
            }
        }
        float dx = *(float *)((char *)ball + 0x164) - cx;
        float dy = *(float *)((char *)ball + 0x168) - cy;
        float dz = *(float *)((char *)ball + 0x16C) - cz;
        /* Transform via ScaleY(-5.0) + Matrix_TransformVec3 — matrix composes
         * into the fresh timerBuf, rel updated in place (native Dizzy
         * rider pattern; the old code scaled gfx and transformed through
         * a garbage matrix into a discarded buffer). */
        if (g_TimerInit && g_TimerCleanup && g_GfxScaleY && g_MatrixTransformVec3 && g_GfxSetPosition && app) {
            void *gfx = *(void **)(app + 0x174);
            if (gfx) {
            char timerBuf[68];
            if (g_TimerInit) g_TimerInit(timerBuf);
            if (g_GfxScaleY) g_GfxScaleY(timerBuf, -5.0f);
            { float rel[3] = { dx, dy, dz };
              /* Matrix rows live at timer+4, behind the vtable word: native
               * passes timer+4 (0x40D5DB-40D5E5: 2nd push = S+0x18, timer at
               * S+0x14). timerBuf+0 reads the vtable pointer as m00 = garbage
               * transform = fling/center-poof on paddle contact. */
              g_MatrixTransformVec3((float *)(timerBuf + 4), rel);
              dx = rel[0]; dy = rel[1]; dz = rel[2]; }
            dx += cx;
            dy += cy;
            dz += cz;
            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
            }
        }
        *(BYTE *)((char *)ball + 0xC3C) = 1;
        *(float *)((char *)ball + 0xC40) = dx;
        *(float *)((char *)ball + 0xC44) = dy;
        *(float *)((char *)ball + 0xC48) = dz;
        *(int *)((char *)ball + 0x808) = 0x32;
        /* PROBE v13 (paddle-underside center-poof): log ball/center/dest.
         * Rotation preserves |rel|, so dest~=center with a big rel means
         * the matrix is still off; rel~=0 means the trigger volume fired
         * with the ball already at the hub. Every 120th touch + always
         * when rel > 300 (rim contact). */
        { static int embc = 0;
          float rlx = *(float *)((char *)ball + 0x164) - cx;
          float rly = *(float *)((char *)ball + 0x168) - cy;
          float rlz = *(float *)((char *)ball + 0x16C) - cz;
          float rl2 = rlx*rlx + rly*rly + rlz*rlz;
          embc++;
          if (embc <= 8 || (embc % 120) == 0 || rl2 > 90000.0f) {
              char elb[160]; int eln;
              eln = wsprintfA(elb, "[diz] EMBED via=%d b=%d,%d,%d c=%d,%d,%d d=%d,%d,%d rl2=%d\r\n", wvia,
                  (int)*(float *)((char *)ball + 0x164), (int)*(float *)((char *)ball + 0x168), (int)*(float *)((char *)ball + 0x16C),
                  (int)cx, (int)cy, (int)cz, (int)dx, (int)dy, (int)dz, (int)rl2);
              wlog(elb, eln);
          }
        }
        goto emb_done;
emb_skip: ;
          /* via=-1 probe (throttled): proves the skip actually happened. */
          static int embSkip = 0;
          embSkip++;
          if (embSkip <= 8 || (embSkip % 120) == 0) {
              char elb[96]; int eln;
              eln = wsprintfA(elb, "[diz] EMBED via=-1 skip (no exact wheel)\r\n");
              wlog(elb, eln);
          }
emb_done: ;
        return; /* Dizzy returns early */
    }

    /* ── Dizzy: N:SWIRL ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SWIRL)) && my_stricmp(name, "N:SWIRL") == 0) {
        *(BYTE *)((char *)ball + 0x779) = 1;
        /* v1.1.3 parity: exact swirl drawer idx on the ball (+0x77B).
         * Unresolved = -1 => no carry (v1.1.4). */
        { int sex6 = -1, di6;
          if (sceneObj) { di6 = Gm_ExactDrawerIndex(ext, 2, (int)sceneObj); if (di6 >= 0) sex6 = di6; }
          if (sex6 < 0 && meshObj) { di6 = Gm_ExactDrawerIndex(ext, 2, (int)meshObj); if (di6 >= 0) sex6 = di6; }
          if (sex6 < 0 && meshObj && !IsBadReadPtr((void *)meshObj, 0x480)) { di6 = Gm_ExactDrawerIndex(ext, 2, *(int *)((char *)meshObj + 0x47C)); if (di6 >= 0) sex6 = di6; }
          *(signed char *)((char *)ball + BALL_SWIRL_IDX_OFS) = (signed char)sex6;
        }
        return; /* Dizzy returns early */
    }

    /* ── Tower/Master: E:CATAPULTBOTTOM ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_CATAPULTBOTTOM)) && my_stricmp(name, "E:CATAPULTBOTTOM") == 0) {
        if (*(int *)((char *)ball + 0x808) < 1) {
            *(int *)((char *)ball + 0x808) = 1000;
            DWORD catList = UNI_CATAPULT_LIST;
            DWORD catCount = UNI_CATAPULT_COUNT;
            DWORD catData = UNI_CATAPULT_DATA;
            /* Safe walk (no iterator scratch — see E:MACETRIGGER note). */
            int count = *(int *)((char *)ext + catCount);
            int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + catData) : NULL;
            if (data && !IsBadReadPtr(data, count * 4)) {
                int ci;
                for (ci = 0; ci < count; ci++) {
                    int item = data[ci];
                    if (!item || IsBadReadPtr((void *)item, 0x10F0)) continue;
                    if (*(int *)(item + 0x10D4) == sceneObj) {
                        *(int **)(item + 0x10EC) = ball;
                        if (g_CatapultLaunch) g_CatapultLaunch(item);
                        /* Dynamic fling power: CATAPULT<n> suffix stashed at
                         * create. Launch always resets 0x10F4 to 50, so
                         * re-apply ours right after (native update flings
                         * with whatever 0x10F4 holds). No suffix = native. */
                        { int pw = CatapultGetPower((void*)item); if (pw > 0) *(int*)(item + 0x10F4) = 50 * pw / 100; }
                        if (g_SoundPlayChannel && app) {
                            int ch = *(int *)(app + 0x464);
                            if (ch) g_SoundPlayChannel(ch, 1.0f);
                        }
                    }
                }
            }
        }
    }

    /* ── Tower: E:OPENSESAME ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_OPENSESAME)) && my_stricmp(name, "E:OPENSESAME") == 0) {
        /* v1.1.6 (user #1): open ONLY the trapdoor touched (identity via
         * sceneObj/meshObj/+0x47C, family 8). Was: every drawbridge. */
        if (g_TrapdoorOpen) {
            int exo6 = -1, di6;
            if (sceneObj) { di6 = Gm_ExactDrawerIndex(ext, 8, (int)sceneObj); if (di6 >= 0) exo6 = di6; }
            if (exo6 < 0 && meshObj) { di6 = Gm_ExactDrawerIndex(ext, 8, (int)meshObj); if (di6 >= 0) exo6 = di6; }
            if (exo6 < 0 && meshObj && !IsBadReadPtr((void *)meshObj, 0x480)) { di6 = Gm_ExactDrawerIndex(ext, 8, *(int *)((char *)meshObj + 0x47C)); if (di6 >= 0) exo6 = di6; }
            if (exo6 >= 0) {
                int superb = 0;
                if (exo6 == 0) {
                    DWORD *t0b = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                    superb = (int)t0b[8 * 4];
                } else {
                    void *sl6 = Gm_DynSlotPtr(ext, 8, exo6);
                    if (sl6 && !IsBadReadPtr(sl6, 64)) superb = ((int *)sl6)[2];
                }
                if (superb && !IsBadReadPtr((void *)superb, 0x1100)) g_TrapdoorOpen(superb);
            }
        }
    }

    /* ── Tower: N:TRAPDOOR ── (safe walk, no iterator scratch) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_TRAPDOOR)) && my_stricmp(name, "N:TRAPDOOR") == 0) {
        int count = *(int *)((char *)ext + UNI_TRAPDOOR_COUNT);
        int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_TRAPDOOR_DATA) : NULL;
        if (data && !IsBadReadPtr(data, count * 4)) {
            int ti;
            for (ti = 0; ti < count; ti++) {
                int item = data[ti];
                if (!item || IsBadReadPtr((void *)item, 0x10E0)) continue;
                if (*(int *)(item + 0x10D4) == sceneObj || *(int *)(item + 0x10DC) == sceneObj) {
                    if (g_TrapdoorActivate) g_TrapdoorActivate(item);
                }
            }
        }
    }

    /* ── Tower: E:BITE — exact native parity (0x40DE76/0x40DE7C): force
     * the bite NOW by snapping the jaw to full-open in state 0 (25.0 in
     * state 0 immediately trips the close transition = snap shut). The
     * old ext-slot writes drove nothing (no reader) = touch never bit. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BITE)) && my_stricmp(name, "E:BITE") == 0) {
        if (BoardHasOffset(board, 0x43A8, 4)) *(int *)((char *)board + 0x43A8) = 0;
        if (BoardHasOffset(board, 0x43A0, 4)) *(float *)((char *)board + 0x43A0) = 25.0f;
    }

    /* ── Tower: E:MACETRIGGER ──
     * Activate every mace (f0 = 1). Native does the same via call_global;
     * this covers file-swapped/custom levels. No iterator scratch: the old
     * GetIterator index is stateful and unbounded (OOB write crash on some
     * machines), and nothing ever reads those slots back. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_MACETRIGGER)) && my_stricmp(name, "E:MACETRIGGER") == 0) {
        int count = *(int *)((char *)ext + UNI_MACE_COUNT);
        int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
        if (data && !IsBadReadPtr(data, count * 4)) {
            int mi;
            for (mi = 0; mi < count; mi++) {
                int mitem = data[mi];
                if (mitem && !IsBadReadPtr((void *)mitem, 0x10F4))
                    *(BYTE *)(mitem + 0x10F0) = 1;
            }
        }
    }

    /* ── Tower: N:MACE ── (same iterator-scratch removal as E:MACETRIGGER) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_MACE)) && my_stricmp(name, "N:MACE") == 0) {
        int count = *(int *)((char *)ext + UNI_MACE_COUNT);
        int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_MACE_DATA) : NULL;
        if (data && !IsBadReadPtr(data, count * 4)) {
            int mi;
            for (mi = 0; mi < count; mi++) {
                int item = data[mi];
                if (!item || IsBadReadPtr((void *)item, 0x10F8)) continue;
                if (*(int *)(item + 0x10D4) == sceneObj &&
                    *(int *)(item + 0x10E8) != 0x42A00000 &&
                    *(int *)(item + 0x10F4) == 0) {
                    /* Call ball vtable[+0x20] (break) */
                    DWORD *vtbl = *(DWORD **)ball;
                    if (vtbl) {
                        void (__thiscall *fn)(int *) = (void (__thiscall *)(int *))vtbl[8];
                        if (fn) fn(ball);
                    }
                }
            }
        }
    }

    /* ── Up/Impossible: E:HELPINERTIA ──
     * Was gated on ball+0x768 only on Impossible; now universal. The
     * 0x768 check (live-ball gate, same as SquareWobbly/Wavy/Rotator/Gear
     * below) is ball-state logic, not level logic. (Old level!=15 half
     * removed 2026-11-26.) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_HELPINERTIA)) && my_stricmp(name, "E:HELPINERTIA") == 0) {
        if (*(char *)((char *)ball + 0x768))
            ball[0xA9] = 0x40200000;
    }

    /* ── Up/Impossible: E:UNHELPINERTIA ──
     * Same un-gating as HELPINERTIA above. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_UNHELPINERTIA)) && my_stricmp(name, "E:UNHELPINERTIA") == 0) {
        if (*(char *)((char *)ball + 0x768))
            ball[0xA9] = 0x40A00000;
    }

    /* ── Up: E:VACPOPOUT ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_VACPOPOUT)) && my_stricmp(name, "E:VACPOPOUT") == 0) {
        ball[0xA1] = 0x41D00000;
        if (g_SoundPlay3D && app) {
            DWORD snd = *(DWORD *)(app + 0x468);
            if (snd) g_SoundPlay3D((void *)snd, *(float *)((char *)ball + 0x164), *(float *)((char *)ball + 0x168), *(float *)((char *)ball + 0x16C), 1.0f);
        }
    }

    /* ── Up: N:SPEEDCYLINDER ──
     * Kind-gated (Up 2026-12-12): family-15 drawers mix 11 kinds; driving a
     * non-SpeedCylinder mispositions the sound (GameLevel-layout objects keep
     * a mesh ptr at +0x10D4) and Pendulum_PlayCollisionSound's +0x1508/+0x808
     * writes run past smaller heaps (0x10F4 Lifter, 0x10E8 TimeButton). */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SPEEDCYLINDER)) && my_stricmp(name, "N:SPEEDCYLINDER") == 0) {
        if (g_PendulumPlayCollisionSound && meshObj &&
            !IsBadReadPtr((void *)meshObj, 4) && *(int *)meshObj == VTBL_SpeedCylinder)
            g_PendulumPlayCollisionSound((void *)meshObj, (int)ball);
    }

    /* ── Up: N:EXTRATIME ── vanilla = UpRaceCollisionEvents 0x411AF2:
     * touch -> Rotator_TriggerSound(linked obj: sink 20 + flags + sound)
     * -> +500 + popup. meshObj is *(sceneObj+0x47C); when the pair arrives
     * empty, fall back to the S1-anchored nearest (proven = DYNCREATE obj). */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_EXTRATIME)) && my_stricmp(name, "N:EXTRATIME") == 0) {
        if (meshObj && *(char *)(meshObj + 0x10E4) == 0) {
            if (g_RotatorTriggerSound) g_RotatorTriggerSound(meshObj);
            if (app) {
                int gameMode = *(int *)(app + 0x220);
                /* Score slots are app+pidx*0xA0 (4 HUD slots); badballs carry
                 * [6]=-1 — never write a foreign slot. */
                int pidxA = ball[6];
                if (gameMode && pidxA >= 0 && pidxA <= 3 && *(char *)(gameMode + 0x10) == 0 && *(char *)(gameMode + 0x11) == 0) {
                    *(DWORD *)(pidxA*0xA0 + 0x5EC + app) = 500;
                    if (g_operatorNew && g_ScoreObjectCtor && g_TimerDecrement && g_AthenaListAppend) {
                        void *mem = g_operatorNew(0x30);
                        if (mem) {
                            int so = g_ScoreObjectCtor(mem, (int)board, pidxA*0xA0 + 0x5CC + app, "EXTRA TIME:");
                            if (g_TimerDecrement) g_TimerDecrement(so);
                            if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
                        }
                    }
                }
            }
        }
    }

    /* ── Neon: N:NEONPLATFORM ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_NEONPLATFORM)) && my_strnicmp(name, "N:NEONPLATFORM", 14) == 0) {
        if (g_NeonPlatformActivate && meshObj) g_NeonPlatformActivate(meshObj);
    }

    /* ── Neon: E:ZOOP ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ZOOP)) && my_strnicmp(name, "E:ZOOP", 6) == 0) {
        if (*(int *)((char *)ball + 0x7F0) == 0) {
            if (g_SoundPlay3D && app) {
                DWORD snd = *(DWORD *)(app + 0x524);
                if (snd) g_SoundPlay3D((void *)snd, *(float *)((char *)ball + 0x164), *(float *)((char *)ball + 0x168), *(float *)((char *)ball + 0x16C), 1.0f);
            }
            *(int *)((char *)ball + 0x7F0) = 100;
        }
    }

    /* ── Neon: E:LIGHTSOFF (S3-gap gated, board+0x436C[playerIdx]) ── */
    if (Neon_IsActive(board) && (*(BYTE*)((char*)ext + COLL_FLAG_LIGHTSOFF)) && my_strnicmp(name, "E:LIGHTSOFF", 10) == 0) {
        if (*(int *)((char *)ball + 0x7B4) == 0) {
            if (g_SoundPlay3D && app) {
                DWORD snd = *(DWORD *)(app + 0x528);
                if (snd) g_SoundPlay3D((void *)snd, *(float *)((char *)ball + 0x164), *(float *)((char *)ball + 0x168), *(float *)((char *)ball + 0x16C), 1.0f);
            }
            /* Call vtable[+0x10](0) on player's follower light */
            DWORD *renderObj = NULL;
            int neon_pidx = ball[6];
            if (neon_pidx < 0) neon_pidx = 0;
            if (neon_pidx > 1) neon_pidx = 1;
            { DWORD extOff = (neon_pidx == 1) ? UNI_NEON_LIGHT_P2 : UNI_NEON_LIGHT_P1;
              DWORD cand = *(DWORD *)((char *)ext + extOff);
              if (cand && !IsBadReadPtr((void *)cand, 4)) renderObj = (DWORD *)cand;
              else if (BoardHasOffset(board, 0x436C + (DWORD)neon_pidx * 4, 4))
                renderObj = *(DWORD **)((char *)board + 0x436C + (DWORD)neon_pidx * 4); }
            if (renderObj) {
                DWORD *vtbl = *(DWORD **)renderObj;
                if (vtbl) {
                    void (__thiscall *fn)(DWORD, int) = (void (__thiscall *)(DWORD, int))vtbl[4];
                    if (fn) fn((DWORD)renderObj, 0);
                }
                if (g_SceneRegisterObject && app) {
                    void *gfx = *(void **)(app + 0x174);
                    if (gfx) g_SceneRegisterObject(gfx, neon_pidx, (int *)renderObj);
                }
            }
            if (*(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) == 0 && g_AthenaListAppend && *(int *)((char *)ext + UNI_NEON_DARK_COUNT)) {
                if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_OBJ_LIST), *(int *)((char *)ext + UNI_NEON_DARK_COUNT));
            }
            *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) += 1;
            *(int *)((char *)ball + 0x7B4) = 100;
        }
    }

    /* ── Neon: E:LIGHTSON (S3-gap gated, board+0x436C[playerIdx]) ── */
    if (Neon_IsActive(board) && (*(BYTE*)((char*)ext + COLL_FLAG_LIGHTSON)) && my_strnicmp(name, "E:LIGHTSON", 10) == 0) {
        if (*(int *)((char *)ball + 0x7B8) == 0) {
            if (g_SoundPlay3D && app) {
                DWORD snd = *(DWORD *)(app + 0x528);
                if (snd) g_SoundPlay3D((void *)snd, *(float *)((char *)ball + 0x164), *(float *)((char *)ball + 0x168), *(float *)((char *)ball + 0x16C), 1.0f);
            }
            DWORD *renderObj = NULL;
            int neon_pidx = ball[6];
            if (neon_pidx < 0) neon_pidx = 0;
            if (neon_pidx > 1) neon_pidx = 1;
            { DWORD extOff2 = (neon_pidx == 1) ? UNI_NEON_LIGHT_P2 : UNI_NEON_LIGHT_P1;
              DWORD cand2 = *(DWORD *)((char *)ext + extOff2);
              if (cand2 && !IsBadReadPtr((void *)cand2, 4)) renderObj = (DWORD *)cand2;
              else if (BoardHasOffset(board, 0x436C + (DWORD)neon_pidx * 4, 4))
                renderObj = *(DWORD **)((char *)board + 0x436C + (DWORD)neon_pidx * 4); }
            if (renderObj) {
                DWORD *vtbl = *(DWORD **)renderObj;
                if (vtbl) {
                    void (__thiscall *fn)(DWORD, int) = (void (__thiscall *)(DWORD, int))vtbl[4];
                    if (fn) fn((DWORD)renderObj, 1);
                }
                if (g_SceneRegisterObject && app) {
                    void *gfx = *(void **)(app + 0x174);
                    if (gfx) g_SceneRegisterObject(gfx, neon_pidx, (int *)renderObj);
                }
            }
            *(int *)((char *)ball + 0x7B8) = 100;
            int n = *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) - 1;
            *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) = n;
            if (n < 1 && g_AthenaListRemoveByValue) {
                *(int *)((char *)ext + UNI_NEON_LIGHT_COUNT) = 0;
                if (g_AthenaListRemoveByValue) g_AthenaListRemoveByValue((void *)((char *)board + UNI_OBJ_LIST), *(int *)((char *)ext + UNI_NEON_DARK_COUNT));
                DWORD trapObj = *(DWORD *)((char *)ext + UNI_NEON_DARK_COUNT);
                if (trapObj) {
                    *(DWORD *)(trapObj + 0x10DC) = 2;
                    *(DWORD *)(trapObj + 0x10E0) = 0;
                }
            }
        }
    }

    /* ── Expert/Master: E:CALLHAMMER ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_CALLHAMMER)) && my_stricmp(name, "E:CALLHAMMER") == 0) {
        if (difficulty != 0 && g_CreateBonkPopup) {
            void *be = GetBoardExt(board); if (!be) be = ext;
            /* Canonical bonk slot board+0x540C (filled by BONK create on
            * any level with a Bonk S1). Board slot ONLY — ext
            * UNI_BONK_MESH/STORE hold MeshNodes/meshworlds, never bonk
            * objects; feeding those to natives corrupts heap
            * (0001:00037B87). Skip when the slot is empty. */
            int bonkObj = BoardHasOffset(board, 0x540C, 4) ? *(int*)((char*)board + 0x540C) : 0;
            if (bonkObj) g_CreateBonkPopup(bonkObj);
        }
    }

    /* ── Expert/Master: E:HAMMERCHASE ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_HAMMERCHASE)) && my_stricmp(name, "E:HAMMERCHASE") == 0) {
        if (difficulty != 0 && g_HammerChaseStart) {
            /* Canonical bonk slot board+0x540C (same heap guard). */
            int bonkObj2 = BoardHasOffset(board, 0x540C, 4) ? *(int*)((char*)board + 0x540C) : 0;
            if (bonkObj2) g_HammerChaseStart(bonkObj2);
        }
    }

    /* ── Master: BONKPOPUP breaks the halves (native 0x412f80) ──
     * Native matches the bare name (strcmp-style, no E: prefix) and calls
     * the BreakBridge break on board+0x5418 (arg 0) + board+0x541C (arg 1).
     * Stock Level10 carries no BONKPOPUP S6 event — the popup spawned by
     * E:CALLHAMMER carries the name at runtime. This replaces the old
     * proximity-to-Bonk break (90u radius fired early); the popup touch is
     * the native-correct timing. Ext slots are fallback where the board
     * does not extend to the native slots. */
    if (my_stricmp(name, "BONKPOPUP") == 0 || my_stricmp(name, "E:BONKPOPUP") == 0) {
        { char pp[160]; wsprintfA(pp, "BONKPOPUP touch diff=%d brk=0x%08X", difficulty, (DWORD)g_BreakBridgeBreak); Gm_LogSkip(pp); }
        if (difficulty != 0 && g_BreakBridgeBreak) {
            void *be3 = GetBoardExt(board); if (!be3) be3 = ext;
            /* Halves trust (touch-crash 0001:00035E7C): board 0x5418/0x541C are
             * uninitialized garbage on bonk-only boards and native break has
             * no null check — break only mod-built halves (ext identity). */
            int h1 = be3 ? *(int*)((char*)be3 + UNI_BBRIDGE1_OBJ) : 0;
            int h2 = be3 ? *(int*)((char*)be3 + UNI_BBRIDGE2_OBJ) : 0;
            { char pq[192]; wsprintfA(pq, "BONKPOPUP break h1=0x%08X h2=0x%08X", h1, h2); Gm_LogSkip(pq); }
            if (h1 && !IsBadReadPtr((void *)h1, 0x1100) &&
                (*(DWORD *)h1 == g_moduleBase + 0xD5890 || *(DWORD *)h1 == g_moduleBase + 0xD58F0)) g_BreakBridgeBreak((void *)h1, 0);
            if (h2 && !IsBadReadPtr((void *)h2, 0x1100) &&
                (*(DWORD *)h2 == g_moduleBase + 0xD5890 || *(DWORD *)h2 == g_moduleBase + 0xD58F0)) g_BreakBridgeBreak((void *)h2, 1);
        }
    }

    /* ── Expert: E:ALERTSAW1 ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW1)) && my_stricmp(name, "E:ALERTSAW1") == 0) {
        if (difficulty != 0 && g_SawAlertActivate) {
            int saw1 = *(int *)((char *)ext + UNI_SAWBLADE1_OBJ);
            if (!saw1) saw1 = *(int *)((char *)ext + UNI_SAW1_OBJ);
            if (saw1) g_SawAlertActivate(saw1);
        }
    }

    /* ── Expert: E:ALERTSAW2 ── (narrow veto: skip only when the Toob pipe
     * saw owns this level AND no Expert saw exists — legacy files that used
     * ALERTSAW2 for the pipe saw. With both saws present, ALERTSAW2 drives
     * the Expert saw and ALERTSAW3 drives the pipe; sharing one name could
     * never run both (SawAlertActivate on the wrong object = crash). */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW2)) && my_stricmp(name, "E:ALERTSAW2") == 0) {
        { char dl[160]; wsprintfA(dl, "ALERTSAW2 blade=%d saw2=%d toob2=%d", (int)*(int *)((char *)ext + UNI_SAWBLADE2_OBJ),
            (int)*(int *)((char *)ext + UNI_SAW2_OBJ), (int)*(int *)((char *)ext + UNI_SAW2_TOOB_OBJ)); ToobDiag(dl); }
        int toobSaw = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
        int expertSaw = *(int *)((char *)ext + UNI_SAWBLADE2_OBJ);
        if (!expertSaw) expertSaw = *(int *)((char *)ext + UNI_SAW2_OBJ);
        if (difficulty != 0 && g_SawAlertActivate && (!toobSaw || expertSaw)) {
            if (expertSaw) g_SawAlertActivate(expertSaw);
        }
    }

    /* ── Toob pipe saw: E:ALERTSAW3 only ── ALERTSAW2 is the Expert saw's
     * name; the old content-10 ALERTSAW2 alias is gone (one name can never
     * drive both saws). Rename the trigger in the file. Object comes from
     * the post-Setup native-slot fill (board+0x4384, validated). */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW3)) && my_stricmp(name, "E:ALERTSAW3") == 0) {
        if (difficulty != 0) {
            int saw2Obj = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
            /* DIAG 2026-11-26 (throttled 1s, effect never gated): proves the
             * touch reached dispatch with WHAT name bytes. b11=09 means the
             * tab is back; saw=0 means the pipe-saw object never spawned. */
            { static DWORD s_lastAS3Log = 0; DWORD tick = GetTickCount();
              if (tick - s_lastAS3Log > 1000) { s_lastAS3Log = tick;
                const unsigned char *nm = (const unsigned char *)name;
                char lg[192]; wsprintfA(lg, "ALERTSAW3 touch diff=%d flag=%d saw=0x%08X b10=%02X b11=%02X b12=%02X name=%s",
                    difficulty, *(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW3), saw2Obj, nm[10], nm[11], nm[12], name);
                Gm_LogSkip(lg); } }
            if (saw2Obj && !IsBadReadPtr((void *)saw2Obj, 0x1110)) *(BYTE *)(saw2Obj + 0x110C) = 1;
        }
    }

    /* ── Expert: E:ACTIVATESAW1 (fallback to B8F4 dedup) ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ACTIVATESAW1)) && my_stricmp(name, "E:ACTIVATESAW1") == 0) {
        if (difficulty != 0 && g_SawActivate) {
            int saw1 = *(int *)((char *)ext + UNI_SAWBLADE1_OBJ);
            if (!saw1) saw1 = *(int *)((char *)ext + UNI_SAW1_OBJ);
            if (saw1) g_SawActivate(saw1);
        }
    }

    /* ── Expert: E:ACTIVATESAW2 ── (same narrow veto as ALERTSAW2 above) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ACTIVATESAW2)) && my_stricmp(name, "E:ACTIVATESAW2") == 0) {
        int toobSawA = *(int *)((char *)ext + UNI_SAW2_TOOB_OBJ);
        int expertSawA = *(int *)((char *)ext + UNI_SAWBLADE2_OBJ);
        if (!expertSawA) expertSawA = *(int *)((char *)ext + UNI_SAW2_OBJ);
        if (difficulty != 0 && g_SawActivate && (!toobSawA || expertSawA)) {
            if (expertSawA) g_SawActivate(expertSawA);
        }
    }

    /* ── Expert: E:ALERTJUDGES ── (safe walk, no iterator scratch) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ALERTJUDGES)) && my_stricmp(name, "E:ALERTJUDGES") == 0) {
        int count = *(int *)((char *)ext + UNI_JUDGE_COUNT);
        int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_JUDGE_DATA) : NULL;
        if (data && !IsBadReadPtr(data, count * 4)) {
            int ji;
            for (ji = 0; ji < count; ji++) {
                int item = data[ji];
                if (!item || IsBadReadPtr((void *)item, 4)) continue;
                if (g_JudgeReset) g_JudgeReset(item);
            }
        }
    }

    /* ── Expert: E:SCORE ── (safe walk, no iterator scratch) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SCORE)) && my_strnicmp(name, "E:SCORE", 7) == 0) {
        int count = *(int *)((char *)ext + UNI_JUDGE_COUNT);
        int *data = (count >= 1 && count < 64) ? *(int **)((char *)ext + UNI_JUDGE_DATA) : NULL;
        if (data && !IsBadReadPtr(data, count * 4)) {
            int ji;
            for (ji = 0; ji < count; ji++) {
                void *item = (void *)data[ji];
                if (!item || IsBadReadPtr(item, 4)) continue;
                long score = atol(name + 7);
                if (g_ScoreDisplaySetTime) g_ScoreDisplaySetTime(item, score);
            }
        }
    }

    /* ── Expert: E:JUMP is identical to the global E:JUMP in DispatchCollisionEvents.
     *   No level-specific handler needed — the global handler at the end handles it. ── */

    /* ── Expert: E:BELL ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BELL)) && my_strnicmp(name, "E:BELL", 6) == 0) {
        /* v1.1.5 trust-the-game: ring the TOUCHED bell only (was:
         * singleton + every drawer). sceneObj/meshObj name it. */
        { int belo6 = -1, di6;
          if (sceneObj) { di6 = Gm_ExactDrawerIndex(ext, 12, (int)sceneObj); if (di6 >= 0) belo6 = di6; }
          if (belo6 < 0 && meshObj) { di6 = Gm_ExactDrawerIndex(ext, 12, (int)meshObj); if (di6 >= 0) belo6 = di6; }
          if (belo6 >= 0 && g_BellActivate) {
              int bo6 = 0;
              if (belo6 == 0) {
                  DWORD *t0b = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
                  bo6 = (int)t0b[12 * 4];
              } else {
                  void *sl6 = Gm_DynSlotPtr(ext, 12, belo6);
                  if (sl6 && !IsBadReadPtr(sl6, 64)) bo6 = ((int *)sl6)[2];
              }
              if (bo6 && !IsBadReadPtr((void *)bo6, 4)) g_BellActivate((void *)bo6);
          }
        }
        if (app) {
            int gameMode = *(int *)(app + 0x220);
            int pidxB = ball[6];
            if (gameMode && pidxB >= 0 && pidxB <= 3 && *(char *)(gameMode + 0x10) == 0 && *(char *)(gameMode + 0x11) == 0) {
                *(DWORD *)(pidxB*0xA0 + 0x5EC + app) = 500;
                if (g_operatorNew && g_ScoreObjectCtor && g_TimerDecrement && g_AthenaListAppend) {
                    void *mem = g_operatorNew(0x30);
                    if (mem) {
                        int so = g_ScoreObjectCtor(mem, (int)board, pidxB*0xA0 + 0x5CC + app, "EXTRA TIME:");
                        if (g_TimerDecrement) g_TimerDecrement(so);
                        if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
                    }
                }
            }
        }
    }

    /* ── Odd: E:GRAVITY ── (direct tag parse; the SceneObject/MWParser
     * round-trip per touch is suspected in the repeated-flip crash, so the
     * type is read straight from the event name: E:GRAVITY<TYPE>X</TYPE>*.
     * Same native fns, same latching semantics, zero parser objects.) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_GRAVITY)) && my_strnicmp(name, "E:GRAVITY", 9) == 0) {
        const char *tp = name;
        int gtype = -1, scanned = 0;
        while (scanned < 64 && *tp) {
            if (tp[0]=='<' && tp[1]=='T' && tp[2]=='Y' && tp[3]=='P' && tp[4]=='E' && tp[5]=='>') {
                char c0 = tp[6], c1 = tp[7];
                if (c0=='N') gtype = 0;                 /* NORMAL */
                else if (c0=='X' && c1=='<') gtype = 1;
                else if (c0=='Z' && c1=='<') gtype = 2;
                break;
            }
            tp++; scanned++;
        }
        if (gtype == 0 && g_NormalGravityReset) g_NormalGravityReset((int)ball);
        else if (gtype == 1 && g_BallSetTiltedGravity) g_BallSetTiltedGravity((int)ball);
        else if (gtype == 2 && g_BallSetFlatGravity) g_BallSetFlatGravity((int)ball);
    }

    /* ── Odd: N:JUMPFIRST / N:JUMPSECOND ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_JUMPFIRST)) && my_stricmp(name, "N:JUMPFIRST") == 0) {
        /* Uses AthenaHashTable_Lookup for "JUMPPIPE1" */
        float pos[3] = {0,0,0};
        if (g_AthenaHashTableLookup && app) {
            void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
            if (ht) g_AthenaHashTableLookup(ht, pos, "JUMPPIPE1", NULL);
        }
        *(BYTE *)((char *)ball + 0xC3C) = 1;
        *(float *)((char *)ball + 0xC40) = pos[0];
        *(float *)((char *)ball + 0xC44) = pos[1];
        *(float *)((char *)ball + 0xC48) = pos[2];
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            *(float *)(phys + 0xCA4) = 0.0f;
            *(DWORD *)(phys + 0xCA8) = 0x41800000;
            *(DWORD *)(phys + 0xCAC) = 0;
        }
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_JUMPSECOND)) && my_stricmp(name, "N:JUMPSECOND") == 0) {
        float pos[3] = {0,0,0};
        if (g_AthenaHashTableLookup && app) {
            void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
            if (ht) g_AthenaHashTableLookup(ht, pos, "JUMPPIPE2", NULL);
        }
        *(BYTE *)((char *)ball + 0xC3C) = 1;
        *(float *)((char *)ball + 0xC40) = pos[0];
        *(float *)((char *)ball + 0xC44) = pos[1];
        *(float *)((char *)ball + 0xC48) = pos[2];
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            *(float *)(phys + 0xCA4) = 0.0f;
            *(DWORD *)(phys + 0xCA8) = 0x41800000;
            *(DWORD *)(phys + 0xCAC) = 0;
        }
    }

    /* ── Odd: E:SHRINK ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SHRINK)) && my_stricmp(name, "E:SHRINK") == 0) {
        if (g_BallShrink) g_BallShrink((int)ball);
        float pos[3] = {0,0,0};
        if (g_AthenaHashTableLookup) {
            void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
            if (ht) g_AthenaHashTableLookup(ht, pos, "SHRINKCENTER", NULL);
        }
        *(BYTE *)((char *)ball + 0xC3C) = 1;
        *(float *)((char *)ball + 0xC40) = pos[0];
        *(float *)((char *)ball + 0xC44) = pos[1];
        *(float *)((char *)ball + 0xC48) = pos[2];
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            *(float *)(phys + 0xCA4) = 0.0f;
            *(DWORD *)(phys + 0xCA8) = 0xBF800000;
            *(DWORD *)(phys + 0xCAC) = 0;
        }
    }

    /* ── Odd: E:GROWSOUND ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_GROWSOUND)) && my_stricmp(name, "E:GROWSOUND") == 0) {
        if (*(int *)((char *)ball + 0x7F8) == 0) {
            if (g_SoundPlayChannel && app) {
                int ch = *(int *)(app + 0x4D8);
                if (ch) g_SoundPlayChannel(ch, 1.0f);
            }
        }
        *(int *)((char *)ball + 0x7F8) = 100;
    }

    /* ── Odd: E:GROW ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_GROW)) && my_stricmp(name, "E:GROW") == 0) {
        if (g_BallGrow) g_BallGrow((int)ball);
    }

    /* ── Odd: E:DROPLIFT — null-guarded: no DROPPER/bare-LIFTER S1 built
     * means UNI_BONK_STORE is 0 (invisible lifter); calling the native
     * activate on 0/garbage = touch crash. Skip instead. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_DROPLIFT)) && my_stricmp(name, "E:DROPLIFT") == 0) {
        int droper = *(int *)((char *)ext + UNI_BONK_STORE);
        if (droper && !IsBadReadPtr((void *)droper, 4) && g_DropLiftActivate)
            g_DropLiftActivate(droper);
    }

    /* ── Odd: E:PIPERANDOM split into three planes ──
     * Legacy E:PIPERANDOM runs all three parts (stock Odd unchanged);
     * each new plane runs its part only (presence-gated, absent = no-op). */
    int isPipeRandom = (*(BYTE*)((char*)ext + COLL_FLAG_PIPERANDOM)) && my_stricmp(name, "E:PIPERANDOM") == 0;
    int isPipeGrow = (*(BYTE*)((char*)ext + COLL_FLAG_PIPEGROW)) && my_stricmp(name, "E:PIPEGROW") == 0;
    int isPipeChrome = (*(BYTE*)((char*)ext + COLL_FLAG_PIPECHROME)) && my_stricmp(name, "E:PIPECHROME") == 0;
    int isPipeBranch = (*(BYTE*)((char*)ext + COLL_FLAG_PIPEBRANCH)) && my_stricmp(name, "E:PIPEBRANCH") == 0;
    if (isPipeRandom || isPipeGrow || isPipeChrome || isPipeBranch) {
      if (isPipeRandom || isPipeGrow) {
        if (g_BallGrow) g_BallGrow((int)ball);
        if (difficulty != 0) *(BYTE *)((char *)ext + UNI_SAW1_OBJ) = 1;
        /* Popout pop plays on the grow, not the branch (author call). */
            if (g_SoundPlay3D && app) {
                DWORD snd = *(DWORD *)(app + 0x468);
                if (snd) g_SoundPlay3D((void *)snd, *(float *)((char *)ball + 0x164), *(float *)((char *)ball + 0x168), *(float *)((char *)ball + 0x16C), 1.0f);
            }
      }
      if (isPipeRandom || isPipeChrome) {
        /* Chrome-ball arming — native OddBoard_CollisionHandler E:PIPERANDOM
         * (Ghidra-verified 2026-09-11): difficulty != 0 -> board+0x4370 = 1,
         * and board+0x4370 IS the Odd BadBall spawn flag (dword-idx 0x10DC
         * in the decomp = byte 0x4370). S1-driven, no level hardcode (old
         * level==9 half removed 2026-11-26): the feat means the file
         * carried LAUNCH01-03 (table filled at load), so the mirror lands
         * on a board that owns the spawner — never a foreign native slot.
         * Same write lands on SAW1's slot in other levels (offset reuse)
         * — hence both slots are written here. */
        if (difficulty != 0 && (GetBoardFeat(board) & FEAT_BADBALL)) {
            *(char *)((char *)ext + BRD_BB_FLAG) = 1;
            /* ODD-FIX2: log the arming moment. */
            { char al[64]; wsprintfA(al, "ODDARM diff=%d", difficulty); Gm_LogSkip(al); }
            /* Native OddBoard_CollisionHandler arms board+0x4370;
             * native slot1 (0x41EE80) reads it. Mirror byte-exact. */
            if (BoardHasOffset(board, 0x4370, 1)) *(BYTE *)((char *)board + 0x4370) = 1;
        }
        }
        if (isPipeRandom || isPipeBranch) {
        /* Random pipe selection */
        if (g_CPUIDRNG && g_AthenaHashTableLookup) {
            /* Native inits a stack list, feeds it to the hash lookup, and
             * frees it after (leak-free). Replicate the lifecycle. */
            char listBuf[0x410];
            if (g_AthenaListInit) g_AthenaListInit(listBuf, 0);
            void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
            int rng = RNG_call((void *)0x4F7360, 0, 2, 0);
            float pos[3] = {0,0,0};
            if (rng == 0) {
                /* PIPERANDOM1: set byte 4 flag (checked by E:LIMITPIPE1) */
                const char *key = "PIPERANDOM1";
                if (ht) g_AthenaHashTableLookup(ht, pos, key, NULL);
                *(BYTE *)((char *)ball + 4) = 1;
            } else {
                /* PIPERANDOM2: set byte 5 flag (checked by E:LIMITPIPE2) */
                const char *key = "PIPERANDOM2";
                if (ht) g_AthenaHashTableLookup(ht, pos, key, NULL);
                *(BYTE *)((char *)ball + 5) = 1;
            }
            *(BYTE *)((char *)ball + 0xC3C) = 1;
            *(float *)((char *)ball + 0xC40) = pos[0];
            *(float *)((char *)ball + 0xC44) = pos[1];
            *(float *)((char *)ball + 0xC48) = pos[2];
            int phys = ball[0x69];
            if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                *(DWORD *)(phys + 0xCA4) = 0;
                *(DWORD *)(phys + 0xCA8) = 0;
                *(DWORD *)(phys + 0xCAC) = 0;
            }
            /* Free the lookup list (native Vec3List_Free — ECX-only). */
            if (g_Vec3ListFree) ((void (__thiscall *)(void *))g_Vec3ListFree)((void *)listBuf);
        }
        }
    }

    /* ── Odd: E:LIMIT / E:LIMITX / E:LIMITZ / E:LIMITPIPE1 / E:LIMITPIPE2 / E:SWALLOW ── */
    /* Odd's E:LIMIT checks ball+0x1D2 (axis selector) */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LIMIT)) && my_stricmp(name, "E:LIMIT") == 0) {
        /* Odd's version: only activates if ball+0x1D2 == 0 */
        if (*(int *)((char *)ball + 0x748) == 0) {
            *(BYTE *)((char *)ball + 0x768) = 0;
            *(BYTE *)((char *)ball + 0x2E9) = 1;
        }
        /* Sky's version: removes from heat list if difficulty != 0 */
        if (difficulty != 0 && g_AthenaListRemoveByValue) {
            DWORD mgObj = *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS);
            if (mgObj) g_AthenaListRemoveByValue((void *)(mgObj + 0x2C), (int)ball);
        }
        /* Native Odd (0x40F206+) returns via its epilogue for E:LIMIT
         * touches and NEVER calls global DispatchCollisionEvents, while
         * the global E:LIMIT handler (0x40C74B) kills UNGATED
         * (ball+0x768=0, +0x2E9=1, no gravity check). Falling through to
         * call_global re-armed the plane in the wrong gravity — the
         * reported wrong-gravity kill. UNIVERSAL presence rule (no
         * content/slot IDs anywhere): boards that HAVE gravity planes
         * (COLL_FLAG_GRAVITY, same flag that gates the handler above)
         * own this touch — suppress global. All other boards (Sky with
         * its magnifier, plain levels, customs without gravity) fall
         * through to the legacy global behavior exactly as before. */
        if (*(BYTE*)((char*)ext + COLL_FLAG_GRAVITY)) return;
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LIMITX)) && my_stricmp(name, "E:LIMITX") == 0) {
        if (*(int *)((char *)ball + 0x748) == 1) {
            *(BYTE *)((char *)ball + 0x768) = 0;
            *(BYTE *)((char *)ball + 0x2E9) = 1;
        }
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LIMITZ)) && my_stricmp(name, "E:LIMITZ") == 0) {
        if (*(int *)((char *)ball + 0x748) == 2) {
            *(BYTE *)((char *)ball + 0x768) = 0;
            *(BYTE *)((char *)ball + 0x2E9) = 1;
        }
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LIMITPIPE1)) && my_stricmp(name, "E:LIMITPIPE1") == 0) {
        if ((char)ball[1] != 0) {
            *(BYTE *)((char *)ball + 0x768) = 0;
            *(BYTE *)((char *)ball + 0x2E9) = 1;
        }
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SWALLOW)) && my_stricmp(name, "E:SWALLOW") == 0) {
        *(BYTE *)((char *)ball + 0x2E8) = 1;
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LIMITPIPE2)) && my_stricmp(name, "E:LIMITPIPE2") == 0) {
        /* VERIFIED via Ghidra decompilation of OddBoard_CollisionHandler (0x0040ED30):
         * Original: cVar1 = *(char *)((int)param_2 + 5);  — byte offset 5, NOT int* index.
         * This is correct as-is. E:LIMITPIPE1 uses (char)param_2[1] = byte 4 (int* arithmetic).
         * Both offsets match the original game exactly. */
        if (*(char *)((char *)ball + 5) != 0) {
            *(BYTE *)((char *)ball + 0x768) = 0;
            *(BYTE *)((char *)ball + 0x2E9) = 1;
        }
    }

    /* ── Toob: E:BRANCH (pipe branching system) — teleport only.
     * Exact (A)/(B) match: the prefix form also caught E:ALERTSAW4.
     * Saw-arming lives solely on E:ALERTSAW4 below; (A) no longer arms
     * (stock Toob ships no SAW plane, so stock behavior is unchanged). */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BRANCH)) && (my_stricmp(name, "E:BRANCH(A)") == 0 || my_stricmp(name, "E:BRANCH(B)") == 0)) {
        { char dl[160]; wsprintfA(dl, "TOUCH name=%s ball=(%d,%d,%d) diff=%d", name,
            (int)*(float *)((char *)ball + 0x164), (int)*(float *)((char *)ball + 0x168),
            (int)*(float *)((char *)ball + 0x16C), difficulty); ToobDiag(dl); }
        /* Native (A)-arm (Ghidra-verified 0x410020): tourney-gated, sets the
         * SAW obj (board+0x4380) +0x110C=1. Native slot first (mirrored at
         * create), ext fallback. */
        /* No saw-arm here: arming lives solely on E:ALERTSAW4. */
        /* Native teleports on BOTH (A) and (B) touches (0x410020: the suffix
         * compare only selects the (A) saw-arm above; both suffixes fall
         * into the shared POS/VECTOR teleport, keyed by the touched name).
         * Shared driver with the proximity path; no-op when C3C armed. */
        if (*(BYTE *)((char *)ball + 0xC3C) == 0) {
            char *branchName = name + 2; /* skip "E:" prefix */
            int isBranchB = (my_stricmp(name + 8, "(B)") == 0);
            FireBranchTeleport(board, ball, branchName, isBranchB);
        }
    }

    /* ── E:ALERTSAW4 — saw-arm only (no teleport). The (A) arm, split out
     * so authors can arm the saw without riding the branch. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW4)) && my_stricmp(name, "E:ALERTSAW4") == 0) {
        if (difficulty != 0) {
            int sawObj = *(int *)((char *)ext + UNI_SAW_TOOB_OBJ);
            if (!sawObj && !(GetBoardFeat(board) & FEAT_EXPERT_LISTS))
                sawObj = BoardHasOffset(board, 0x4380, 4) ? *(int *)((char *)board + 0x4380) : 0;
            if (sawObj) *(BYTE *)(sawObj + 0x110C) = 1;
        }
    }

    /* ── Toob: N:SPINNY ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SPINNY)) && my_strnicmp(name, "N:SPINNY", 8) == 0) {
        if (g_RotatorAddBall && meshObj) g_RotatorAddBall((void *)meshObj, (int)ball);
    }

    /* ── Toob: N:SAWTEETH ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SAWTEETH)) && my_strnicmp(name, "N:SAWTEETH", 10) == 0) {
        if (meshObj && IsBadReadPtr((void *)meshObj, 0x110C)) meshObj = 0;
        { char dl[160]; wsprintfA(dl, "SAWTEETH meshObj=%d m10F4=%d b7DC=%d",
            (int)meshObj, meshObj ? *(int *)(meshObj + 0x10F4) : -999,
            *(int *)((char *)ball + 0x7DC)); ToobDiag(dl); }
        if (meshObj && *(int *)(meshObj + 0x10F4) == 0 && *(int *)((char *)ball + 0x7DC) < 1) {
            *(int *)((char *)ball + 0x7DC) = 0x32;
            float vx = *(float *)(meshObj + 0x1100);
            float vy = *(float *)(meshObj + 0x1104);
            float vz = *(float *)(meshObj + 0x1108);
            float dir[3] = {vx, vy, vz};
            if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 3.0f);
            int phys = ball[0x69];
            if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                *(float *)(phys + 0xCA4) = dir[0];
                *(float *)(phys + 0xCA8) = dir[1];
                *(float *)(phys + 0xCAC) = dir[2];
            }
            if (g_BallApplyTrajectory) g_BallApplyTrajectory((int)ball);
        }
    }

    /* ── Master: N:SPINNER ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SPINNER)) && my_strnicmp(name, "N:SPINNER", 9) == 0) {
        if (g_SpinnerActivate && meshObj) g_SpinnerActivate((void *)meshObj, (int)ball);
    }

    /* ── Master: E:LAUNCH ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_LAUNCH)) && my_stricmp(name, "E:LAUNCH") == 0) {
        float launchPos[3] = {0,0,0};
        if (g_AthenaHashTableLookup) {
            void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
            if (ht) g_AthenaHashTableLookup(ht, launchPos, "LAUNCHPOINT", NULL);
        }
        *(float *)((char *)ball + 0x164) = launchPos[0];
        *(float *)((char *)ball + 0x168) = launchPos[1];
        *(float *)((char *)ball + 0x16C) = launchPos[2];
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
            *(float *)(phys + 0xCA4) = 0.0f;
            *(DWORD *)(phys + 0xCA8) = 0x42200000;
            *(DWORD *)(phys + 0xCAC) = 0;
        }
        ball[200] = 0x19;
        ball[0xA7] = 0x3B03126F;
        ball[0xA8] = 5;
        *(int *)((char *)ball + 0x808) = 0x32;
        if (g_BallDizzyImmunity) g_BallDizzyImmunity(ball, 200);
        if (g_SoundPlay3D && app) {
            DWORD snd = *(DWORD *)(app + 0x500);
            if (snd) g_SoundPlay3D((void *)snd, launchPos[0], launchPos[1], launchPos[2], 1.0f);
        }
        /* Create explosion particles */
        if (g_operatorNew && g_ArenaScoreParticleCtor && g_AthenaListAppend && g_WaveCos && g_WaveSin && g_CPUIDRNG) {
            float explodePos[3] = {0,0,0};
            if (g_AthenaHashTableLookup) {
                void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
                if (ht) g_AthenaHashTableLookup(ht, explodePos, "EXPLODEHELPER", NULL);
            }
            int p;
            for (p = 0; p < 0x168; p += 5) {
                void *mem = g_operatorNew(0x28);
                if (!mem) break;
                DWORD *particle = (DWORD *)g_ArenaScoreParticleCtor(mem, app);
                if (!particle) continue;
                float angle = (float)p;
                float cosV = g_WaveCos((void *)0x4F7188, angle);
                float sinV = g_WaveSin((void *)0x4F7188, angle);
                *(float *)(particle + 2) = sinV * 0.375f + explodePos[0];
                *(float *)(particle + 3) = explodePos[1] + 0.4f;
                *(float *)(particle + 4) = cosV * 0.375f + explodePos[2];
                cosV = g_WaveCos((void *)0x4F7188, angle);
                sinV = g_WaveSin((void *)0x4F7188, angle);
                *(float *)(particle + 5) = sinV * 0.1f;
                *(DWORD *)(particle + 6) = 0;
                *(float *)(particle + 7) = cosV * 0.1f;
                int speedDiv = RNG_call((void *)0x4F7360, 0, 0x14, 0) + 0x14;
                float scale = 0.00390625f / (float)speedDiv;
                *(float *)(particle + 5) *= scale;
                *(float *)(particle + 6) *= scale;
                *(float *)(particle + 7) *= scale;
                if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_PARTICLE_LIST), (int)particle);
            }
        }
    }

    /* ── Wobbly: N:SQUAREWOBBLY ──
     * Kind-gated (Wobbly 2026-12-11): family-13 meshObj can be either kind;
     * SquareWobblyActivate on a Wavy object corrupts its rider list. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_SQUAREWOBBLY)) && my_strnicmp(name, "N:SQUAREWOBBLY", 14) == 0) {
        if (*(char *)((char *)ball + 0x768) && g_SquareWobblyActivate && meshObj &&
            !IsBadReadPtr((void *)meshObj, 4) && *(int *)meshObj == VTBL_GameLevel)
            g_SquareWobblyActivate((void *)meshObj, (int)ball);
    }

    /* ── Wobbly: N:WAVY ──
     * Kind-gated (Wobbly 2026-12-11): WavyActivate on a Wobbly object
     * writes +0x1AA64, 100KB past its heap block -> crash 0001:00039EFF. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_WAVY)) && my_strnicmp(name, "N:WAVY", 6) == 0) {
        if (*(char *)((char *)ball + 0x768) && g_WavyActivate && meshObj &&
            !IsBadReadPtr((void *)meshObj, 4) && *(int *)meshObj == VTBL_Wavy)
            g_WavyActivate((void *)meshObj, (int)ball);
    }

    /* ── Glass: N:GLASS ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_GLASS)) && my_strnicmp(name, "N:GLASS", 7) == 0) {
        *(int *)((char *)ball + 0xC5C) = 0xF;
    }

    /* ── Glass: N:TENBONUS1 / N:TENBONUS2 ──
     * Native-exact trigger (0x417760/0x41791D/0x4179E1/0x417B37, re-verified
     * 2026-12-11): the DC-opcode fcompl reads 8-byte DOUBLE consts, not
     * 4-byte floats — [0x4D0178]=3.75, [0x4CF4F8]=2.0 (raw bytes prove it).
     * mag>=3.75: smash + score, once-per-race flags +0x438C/+0x438D.
     * 2.0<=mag<3.75: clink only (0x4D0 sound, no flag, no score).
     * mag<2.0/NaN/unreadable: nothing. Sound channels are asymmetric in
     * the binary: smash = App+0x52C both panes, clink = App+0x4D0.
     * Positions from native board slots (+0x436C/70 ch +0x436C for TB1;
     * +0x4380/7C ch +0x4378 for TB2); ext copies kept for render. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_TENBONUS1)) && my_strnicmp(name, "N:TENBONUS1", 11) == 0) {
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0) &&
            BoardHasOffset(board, 0x436C, 16)) {
            float vx1 = *(float *)(phys + 0xCA4), vy1 = *(float *)(phys + 0xCA8), vz1 = *(float *)(phys + 0xCAC);
            float mag1 = sqrtf(vx1*vx1 + vy1*vy1 + vz1*vz1);
            if (mag1 >= 3.75f) {
            if (*(BYTE *)((char *)ext + REND_GLASS_FLAG1) == 0) {
                *(BYTE *)((char *)board + 0x438C) = 1;
                *(BYTE *)((char *)ext + REND_GLASS_FLAG1) = 1;
                if (g_SoundPlay3D && app) {
                    DWORD snd = *(DWORD *)(app + 0x52C);
                    float tpx = *(float *)((char *)ext + REND_GLASS_S1_X), tpy = *(float *)((char *)ext + REND_GLASS_S1_Y), tpz = *(float *)((char *)ext + REND_GLASS_S1_Z);
                    if (snd) g_SoundPlay3D((void *)snd, tpx, tpy, tpz, 1.0f);
                }
                if (app) {
                    int gameMode = *(int *)(app + 0x220);
                    int pidxC = ball[6];
                    if (gameMode && pidxC >= 0 && pidxC <= 3 && *(char *)(gameMode + 0x10) == 0 && *(char *)(gameMode + 0x11) == 0) {
                        *(DWORD *)(pidxC*0xA0 + 0x5EC + app) = 1000;
                        if (g_operatorNew && g_ScoreObjectCtor && g_TimerDecrement && g_AthenaListAppend) {
                            void *mem = g_operatorNew(0x30);
                            if (mem) {
                                int so = g_ScoreObjectCtor(mem, (int)board, pidxC*0xA0 + 0x5CC + app, "EXTRA TIME:");
                                if (g_TimerDecrement) g_TimerDecrement(so);
                                if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
                            }
                        }
                    }
                }
            }
            else if (mag1 >= 2.0f) {
                /* Clink: ting only, no flag, no score (native 0x41791D path). */
                if (*(char *)((char *)board + 0x438C) == 0) {
                    if (g_SoundPlay3D && app) {
                        DWORD snd = *(DWORD *)(app + 0x4D0);
                        float tpx = *(float *)((char *)ext + REND_GLASS_S1_X), tpy = *(float *)((char *)ext + REND_GLASS_S1_Y), tpz = *(float *)((char *)ext + REND_GLASS_S1_Z);
                            if (snd) g_SoundPlay3D((void *)snd, tpx, tpy, tpz, 1.0f);
                    }
                }
            }
            }
        }
    }
    if ((*(BYTE*)((char*)ext + COLL_FLAG_TENBONUS2)) && my_strnicmp(name, "N:TENBONUS2", 11) == 0) {
        int phys = ball[0x69];
        if (phys && !IsBadReadPtr((void *)phys, 0xCB0) &&
            BoardHasOffset(board, 0x4378, 16)) {
            float vx2 = *(float *)(phys + 0xCA4), vy2 = *(float *)(phys + 0xCA8), vz2 = *(float *)(phys + 0xCAC);
            float mag2 = sqrtf(vx2*vx2 + vy2*vy2 + vz2*vz2);
            if (mag2 >= 3.75f) {
            if (*(BYTE *)((char *)ext + REND_GLASS_FLAG2) == 0) {
                *(BYTE *)((char *)board + 0x438D) = 1;
                *(BYTE *)((char *)ext + REND_GLASS_FLAG2) = 1;
                if (g_SoundPlay3D && app) {
                    /* Both panes play the GlassBonus smash (0x52C). Native
                     * TB2 uses 0x4D0 (whose head is "ting"), but the smash
                     * effect is the GlassBonus crash — user-confirmed. */
                    DWORD snd = *(DWORD *)(app + 0x52C);
                    float tpx = *(float *)((char *)ext + REND_GLASS_S2_X), tpy = *(float *)((char *)ext + REND_GLASS_S2_Y), tpz = *(float *)((char *)ext + REND_GLASS_S2_Z);
                    if (snd) g_SoundPlay3D((void *)snd, tpx, tpy, tpz, 1.0f);
                }
                if (app) {
                    int gameMode = *(int *)(app + 0x220);
                    int pidxD = ball[6];
                    if (gameMode && pidxD >= 0 && pidxD <= 3 && *(char *)(gameMode + 0x10) == 0 && *(char *)(gameMode + 0x11) == 0) {
                        *(DWORD *)(pidxD*0xA0 + 0x5EC + app) = 1000;
                        if (g_operatorNew && g_ScoreObjectCtor && g_TimerDecrement && g_AthenaListAppend) {
                            void *mem = g_operatorNew(0x30);
                            if (mem) {
                                int so = g_ScoreObjectCtor(mem, (int)board, pidxD*0xA0 + 0x5CC + app, "EXTRA TIME:");
                                if (g_TimerDecrement) g_TimerDecrement(so);
                                if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)board + UNI_SCORE_LIST), so);
                            }
                        }
                    }
                }
            }
            else if (mag2 >= 2.0f) {
                /* Clink: ting only, no flag, no score (native 0x417B37 path). */
                if (*(char *)((char *)board + 0x438D) == 0) {
                    if (g_SoundPlay3D && app) {
                        DWORD snd = *(DWORD *)(app + 0x4D0);
                        float tpx = *(float *)((char *)ext + REND_GLASS_S2_X), tpy = *(float *)((char *)ext + REND_GLASS_S2_Y), tpz = *(float *)((char *)ext + REND_GLASS_S2_Z);
                            if (snd) g_SoundPlay3D((void *)snd, tpx, tpy, tpz, 1.0f);
                    }
                }
            }
            }
        }
    }

    /* ── Sky: E:PEGS ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_PEGS)) && my_stricmp(name, "E:PEGS") == 0) {
        if (*(int *)((char *)ball + 0x788) == 0) {
            *(int *)((char *)ext + UNI_PEG_COUNT) += 1;
            *(int *)((char *)ball + 0x788) = 1;
        }
    }

    /* ── Sky: E:TRAPPOP ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_TRAPPOP)) && my_stricmp(name, "E:TRAPPOP") == 0) {
        if (difficulty != 0 && g_RotatorStartSound) {
            int trapObj = *(int *)((char *)ext + UNI_NEON_TRAPDOOR);
            if (trapObj) g_RotatorStartSound(trapObj);
        }
    }

    /* ── Sky: E:NOPEGS ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_NOPEGS)) && my_stricmp(name, "E:NOPEGS") == 0) {
        if (*(int *)((char *)ball + 0x78C) == 0) {
            *(int *)((char *)ext + UNI_PEG_COUNT) -= 1;
            *(int *)((char *)ball + 0x78C) = 1;
        }
    }

    /* ── Sky: E:HEATON ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_HEATON)) && my_stricmp(name, "E:HEATON") == 0) {
        if (difficulty != 0 && g_AthenaListContainsValue && g_PendulumAddIndex) {
            DWORD mgObj = *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS);
            if (mgObj) {
                if (!g_AthenaListContainsValue((void *)(mgObj + 0x2C), (int)ball))
                    g_PendulumAddIndex((void *)mgObj, (int)ball);
            }
        }
    }

    /* ── Sky: E:HEATOFF ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_HEATOFF)) && my_stricmp(name, "E:HEATOFF") == 0) {
        if (difficulty != 0 && g_AthenaListRemoveByValue) {
            DWORD mgObj = *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS);
            if (mgObj) g_AthenaListRemoveByValue((void *)(mgObj + 0x2C), (int)ball);
        }
    }

    /* ── Impossible: N:BOUNCE ── */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_BOUNCE)) && my_strnicmp(name, "N:BOUNCE", 8) == 0) {
        if (*(char *)((char *)ball + 0x768)) {
            int phys = ball[0x69];
            if (phys && !IsBadReadPtr((void *)phys, 0xCB0)) {
                float vx = *(float *)(phys + 0xCA4) * 2.0f;
                float vz = *(float *)(phys + 0xCAC) * 2.0f;
                float vy = 0.0f;
                float speed = sqrtf(vx*vx + vz*vz);
                /* NOTE: NormalizeAndScale(vec, s) rewrites vec in place —
                 * the old code passed a compound-literal temp and kept the
                 * stale vx/vy/vz, so the clamp never applied. */
                if (speed < 1.25f) {
                    float dir[3] = {vx, vy, vz};
                    if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 1.25f);
                    vx = dir[0]; vy = dir[1]; vz = dir[2];
                }
                speed = sqrtf(vx*vx + vy*vy + vz*vz);
                if (speed > 3.0f) {
                    float dir[3] = {vx, vy, vz};
                    if (g_Vec3NormalizeAndScale) g_Vec3NormalizeAndScale(dir, 3.0f);
                    vx = dir[0]; vy = dir[1]; vz = dir[2];
                }
                *(float *)(phys + 0xCA4) = vx;
                *(float *)(phys + 0xCA8) = vy;
                *(float *)(phys + 0xCAC) = vz;
            }
        }
    }

    /* ── Impossible: N:ONROTATOR ──
     * Original gates on (char)ball[0x768] != 0. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ONROTATOR)) && my_strnicmp(name, "N:ONROTATOR", 11) == 0) {
        if (*(char *)((char *)ball + 0x768) && g_RotatorAddBall && meshObj)
            g_RotatorAddBall((void *)meshObj, (int)ball);
    }

    /* ── Impossible: N:ONGEAR ──
     * Original gates on (char)ball[0x768] != 0. */
    if ((*(BYTE*)((char*)ext + COLL_FLAG_ONGEAR)) && my_strnicmp(name, "N:ONGEAR", 8) == 0) {
        if (*(char *)((char *)ball + 0x768) && g_GearAddBall && meshObj)
            g_GearAddBall((void *)meshObj, (int)ball);
    }

call_global:
    /* Call the original DispatchCollisionEvents (via trampoline) for global events */
    if (g_OriginalDispatch) g_OriginalDispatch(board, ball, collPair);
}
