/* Chapter 2 - UniversalBoardCtorLogic + install thunks (LevelFeatures.c lines 1662-2008) */
void Gm_LogSkip(const char *line); /* gm_11: game-dir global_mod.log "[created] ..." lines */
/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Board Constructor — REPLACES all 15 per-level board constructors
 *
 * Called via 15 naked thunks that set g_pendingRaceIndex.
 * Does the same steps every LevelBoard_*_ctor does:
 *   1. Board_ctor(mem, app)
 *   2. Set vtable
 *   3. Set board name (+0x868), race title (+0x29B4)
 *   4. Set +0x870 from app+0x1DC
 *   5. Vec3_Init with per-level color, store at +0x1508
 *   6. LoadRaceData(mem, raceName)
 *   7. Set music name (+0x4344)
 *   8. Load extra meshes (per-level)
 *   9. Set unlock flags (per-level)
 * ═══════════════════════════════════════════════════════════════════════════ */


/* Fail-closed size tracking: bit i = level i+1 alloc patched to 0x7000.
 * g_nativeBoardSize holds the stock operator_new size per slot (captured
 * before rewrite); g_nativeLevelCtors holds the slot's genuine native ctor
 * (RVA; Ghidra-verified: WarmUp 0x41CA40, Master 0x4206D0, + repo table).
 * If a slot's patch misses, mem is native-sized and the universal layout
 * would heap-corrupt — the logic below runs the native ctor instead. */
typedef void (__thiscall *NativeBoardCtor_t)(void *mem, int app);
static DWORD g_sizePatchOk = 0;
static DWORD g_nativeBoardSize[16] = {0};
static DWORD g_sizePushAddr[16] = {0}; /* address of the patched push imm32 */
static const DWORD g_nativeLevelCtors[16] = {
    0,
    0x1CA40, /* 1 WarmUp */
    0x200E0, /* 2 Beginner */
    0x1CB20, /* 3 Intermediate */
    0x1D060, /* 4 Dizzy */
    0x1E340, /* 5 Tower */
    0x20390, /* 6 Up */
    0x24440, /* 7 Neon */
    0x1EA40, /* 8 Expert */
    0x1ED80, /* 9 Odd */
    0x1F4B0, /* 10 Toob */
    0x1F110, /* 11 Wobbly */
    0x24A90, /* 12 Glass */
    0x1F930, /* 13 Sky */
    0x206D0, /* 14 Master */
    0x24C20, /* 15 Impossible */
};

/* Universal board size: every level board allocates 0x7000 bytes (>= the
 * largest native board, Master 0x6498, plus margin). Any content in any slot
 * gets a board big enough for the largest per-level layout (Tower lists at
 * 0x5000, Dizzy fields, etc.) — no OOB writes on file/slot swaps.
 * Runs inside InstallBoardCtorHooks: for each of the 15 ctor CALL sites,
 * scan back for the operator_new CALL and rewrite its preceding push $SIZE.
 * Verification is strict: CALL target must be operator_new exactly, and the
 * 5 bytes before it must be a push imm32 (0x68). */
#define UNI_BOARD_SIZE 0x7000

void __cdecl UniversalBoardCtorLogic(void *mem, int app) {
    int raceIndex = g_pendingRaceIndex;
    g_lastAppParam = app;
    char buf[256];
    wsprintfA(buf, "UniversalBoardCtorLogic called: mem=%p app=0x%X raceIndex=%d", mem, app, raceIndex);
    DebugLog(buf);
    if (!mem || raceIndex < 1 || raceIndex > 15) {
        DebugLog("UniversalBoardCtorLogic: invalid params, returning");
        { char fl[160]; wsprintfA(fl, "SPAWN-FAIL UniversalBoardCtorLogic invalid params race=%d mem=0x%08X", raceIndex, (DWORD)mem); Gm_LogSkip(fl); }
        return;
    }
    if (!g_BoardCtor || !g_LoadRaceData) {
        DebugLog("UniversalBoardCtorLogic: function pointers not resolved");
        { char fl[160]; wsprintfA(fl, "SPAWN-FAIL UniversalBoardCtorLogic fn ptrs unresolved race=%d", raceIndex); Gm_LogSkip(fl); }
        return;
    }

    /* Fail closed: if this slot's alloc patch missed, mem is native-sized and
     * every universal layout write past it is heap corruption. Run the slot's
     * genuine native ctor on its native-sized mem (exact vanilla behavior;
     * mod handlers degrade cleanly with no ext). */
    if (!(g_sizePatchOk & (1u << (raceIndex - 1)))) {
        char fb[160];
        wsprintfA(fb, "UniversalBoardCtorLogic: size patch missing slot %d (native %dB) — native ctor fallback", raceIndex, g_nativeBoardSize[raceIndex]);
        DebugLog(fb); Gm_LogSkip(fb);
        ((NativeBoardCtor_t)(g_moduleBase + g_nativeLevelCtors[raceIndex]))(mem, app);
        return;
    }

    { void Pennant_ResetLazy(void); Pennant_ResetLazy(); } /* v39.93 */
    LevelData *ld = &g_levelData[raceIndex];
    /* v39.91 order-table: when a hash-matched override remaps this slot
     * to another stock FILE, identity fields (board name / race title /
     * ctor color / RaceData tag / music track) follow the FILE's row --
     * the "shuffled RaceData entries" semantics. Structural tables
     * (lists/eh/zero/tex/sound/bridge/special/unlock) stay on the SLOT
     * row: universal builds key structure off S1 presence, and the
     * slot-row behavior is census-proven for file swaps. */
    LevelData *ild = ld; /* identity row (== ld unless remapped) */
    {
        extern int Gm_EffectiveContentRace(int, char *, int);
        char effDbg[MAX_PATH]; effDbg[0] = '\0';
        int cid = Gm_EffectiveContentRace(raceIndex, effDbg, sizeof(effDbg));
        { char pl[300]; void Gm_LogSkip(const char *); wsprintfA(pl, "[probe] slot %d cid=%d eff='%s'\r\n", raceIndex, cid, effDbg); Gm_LogSkip(pl); }
        if (cid >= 1 && cid <= 15 && cid != raceIndex) {
            ild = &g_levelData[cid];
            { char il[220]; void Gm_LogSkip(const char *); wsprintfA(il, "[order] slot %d -> content %d (%s / %s / %s) identity row\r\n", raceIndex, cid, ild->boardName, ild->raceTitle, ild->musicName); Gm_LogSkip(il); }
        }
    }

    /* Step 0: Content identity (file, never slot). MUST precede Step 1 —
     * the ctor delegation below reads g_loadingContentId. v39.90: uses the
     * EFFECTIVE path (race_override when hash-matched, else RaceFiles) so
     * randomizer-overridden loads stamp the picked file's identity. */
    {
        char rsl0[MAX_PATH]; rsl0[0] = '\0';
        if (Gm_ResolveEffectiveRacePath(raceIndex, rsl0, sizeof(rsl0)))
            g_loadingContentId = ContentIdFromPath(rsl0);
        else g_loadingContentId = 0;
    }

    /* Step 1: base setup. Single generic Board_ctor for every content in
     * every slot (see dispatch above). Per-content native ctors and the
     * native-ctor fast path were removed: Tower content in Tower's slot
     * crashed in native Tower setup while the identical bytes in Warm-Up's
     * slot (generic build) ran clean. One build path for all. */
    /* GENERIC PATH (all contents, any slot): base Board_ctor only.
     * No per-content init, no native level ctor, no native content vtable.
     * Structure comes from the slot table (Steps 2-9 below); objects come
     * from the S1-driven create; behavior from presence-gated features.
     * Content identity is file data (Step 0 stamp), never a code path. */
    DebugLog("Calling Board_ctor (generic path, all contents)...");
    if (g_BoardCtor) g_BoardCtor(mem, app);
    DebugLog("Board_ctor done");

    /* Ext heap: fresh lifecycle per construction. Drop any stale entry for
     * this address first (heap reuse after quit-to-menu/restart paths that
     * bypass AdvanceRace). Otherwise a new board inherits dead mesh pointers
     * and feat bits -> use-after-free on race open (fix 2026-09-18). */
    FreeBoardExt(mem);
    void *ext = EnsureBoardExt(mem);
    if (!ext) {
        DebugLog("UniversalBoardCtorLogic: EnsureBoardExt failed");
        { char fl[160]; wsprintfA(fl, "SPAWN-FAIL UniversalBoardCtorLogic EnsureBoardExt failed race=%d mem=0x%08X", raceIndex, (DWORD)mem); Gm_LogSkip(fl); }
        return;
    }

    /* Record this board's true alloc size for precise BoardHasOffset checks
     * (VirtualQuery over-estimates game-heap regions). */
    {
        DWORD known = (g_sizePatchOk & (1u << (raceIndex - 1))) ? (DWORD)UNI_BOARD_SIZE : g_nativeBoardSize[raceIndex];
        if (known) { int bi; for (bi = 0; bi < MAX_EXT_MAP; bi++) if (g_extMap[bi].board == mem) { g_extMap[bi].boardSize = known; break; } }
    }

    /* Step 0 (cont.): stamp per-board content id (ext exists from here).
     * v39.90: effective path (override-aware), same as Step 0 above. */
    {
        char rsl[MAX_PATH]; rsl[0] = '\0';
        if (Gm_ResolveEffectiveRacePath(raceIndex, rsl, sizeof(rsl)))
            g_loadingContentId = ContentIdFromPath(rsl);
        else g_loadingContentId = 0;
        *(int *)((char *)ext + UNI_CONTENT_FILE) = g_loadingContentId;
        { char cd[160]; wsprintfA(cd, "ContentId=%d path='%s' mem=0x%08X slot=%d", g_loadingContentId, rsl, (DWORD)mem, raceIndex); DebugLog(cd); }
        /* Native-ctor fast path flag: native-built boards exist (objects/slots).
         * Handler delegation is separate: content-10 runs UNIVERSAL handlers
         * on its native build (universal Toob) — bumper objects come from the
         * native ctor, glow/decay/render from the universal blocks. */
        /* Retired: UNI_NATIVE_CTOR/HANDLERS always 0 (no native builds).
         * Every board runs universal handlers; native origs are never called. */
        /* Sky universal (2026-11-21): the hybrid (native handlers) is retired.
         * The Draw crash was a __thiscall-vs-__stdcall mismatch on the
         * gfx+0x154 sub-object vtable[0x32] SetRenderState call (native
         * pushes this on the stack, callee cleans 12). Fixed to stdcall;
         * render verified clean (6,600+ frames on Wine). Content-13 runs
         * full universal like every other race. The sky_uni_*.txt flags
         * below are inert now (kept for future bisects). */
        /* sky_uni_*.txt force flags REMOVED (generic path): their only
         * consumers were the retired native fast-path branches. */
    }

    /* Step 1b: Zero-fill old per-level data offsets (0x436C-0x6500).
     * The mod moved ehVector, bumper lit, and render data to the unified
     * zone (0x6500+). But per-level RENDER functions (vtable slot 24)
     * still read from the OLD per-level offsets (e.g. Beginner reads
     * board+0x436C for ehVector, board+0x642C for bumper lit).
     * operator_new uses malloc (no zeroing), so these offsets contain
     * garbage. Zeroing them ensures:
     *   - Bumper lit floats = 0.0 → render function skips (no reflective material)
     *   - Mesh slot pointers = NULL → render function does nothing
     * This prevents crashes from garbage pointers being dereferenced.
     *
     * IMPORTANT: Start at 0x436C, NOT 0x4300. Board_ctor writes critical
     * data in 0x4300-0x436B that must be preserved:
     *   0x4340 = 1.0f (scale factor)
     *   0x434C = NULL pointer check
     *   0x4350 = -150.0f (camera offset)
     *   0x4358 = demo timer flag
     *   0x435C = demo timer count (0x9c4 = 2500)
     *   0x4368 = 0 (byte flag)
     * Zeroing these causes crashes in Scene_Update's vtable sub-functions. */
    // Vanilla board stays small; unified data now lives in ext (HEAP_ZERO_MEMORY).
    // Previous memset to 0x6000 overflowed WarmUp (~0x4400) -> heap corruption -> 0x452783 crash.
    // Safe fix: do NOT memset board+0x436C at all. Ext is already zeroed. If a level needs
    // legacy zero at 0x436C (Up lifter list), that is handled in step 9a-extra instead.
    // (Kept as no-op to avoid OOB on small boards.)
    {
        char dbg2[128];
        wsprintfA(dbg2, "memset skipped (OOB fix, board=0x%08X)", (DWORD)mem);
        DebugLog(dbg2);
    }

    /* Step 2: Set vtable. SINGLE generic table (Warm-Up's, slot 1) for every
     * content in every slot: its setup/scene/render are content-agnostic and
     * census-proven across file swaps. Per-content native vtables carried
     * per-level native setup (Tower setup crashed Tower content in its own
     * slot). Board identity still resolves (Warm-Up vtable is a real native
     * table, so S1 routing by name keeps working). */
    *(DWORD *)mem = g_levelVtables[1];
    DebugLog("Vtable set");

    /* Step 3: Set board name and race title (slot table, all contents). */
    *(char **)((char *)mem + UNI_BOARD_NAME) = ild->boardName;
    *(char **)((char *)mem + UNI_RACE_TITLE) = ild->raceTitle;
    DebugLog("Names set");

    /* Step 4: Set +0x870 from app+0x1DC (proven source; all working runs). */
    *(DWORD *)((char *)mem + UNI_BOARD_APPVAL) = *(DWORD *)(app + 0x1DC);
    DebugLog("+0x870 set");

    /* Step 5: Write per-level color directly to board+0x1508 */
    /* Original game uses Vec3_Init+Matrix_Identity, but we write directly
       to avoid calling convention issues. Board+0x1508 is a 4-float RGBA. */
    *(float *)((char *)mem + UNI_COLOR_R) = ild->color[0];
    *(float *)((char *)mem + UNI_COLOR_G) = ild->color[1];
    *(float *)((char *)mem + UNI_COLOR_B) = ild->color[2];
    *(float *)((char *)mem + UNI_COLOR_A) = 1.0f;  /* alpha */
    DebugLog("Color set");

    /* Step 6: LoadRaceData(mem, raceName) */
    DebugLog("Calling LoadRaceData...");
    if (g_LoadRaceData) g_LoadRaceData(mem, ild->raceData);
    DebugLog("LoadRaceData done");

    /* Step 7: Set music name */
    *(char **)((char *)mem + UNI_MUSIC_NAME) = ild->musicName;
    DebugLog("Music set");

    /* Step 7b: Per-level master UI (LevelFeatures.txt in level folder).
     * Overrides display name / times / medals / level color after LoadRaceData. */
    Ui_ApplyRace(mem, raceIndex);

    /* Step 8: Load extra meshes — DEPRECATED Phase1 S1-driven.
     * Static g_levelData[].meshes preload removed. All meshes now lazy-loaded
     * via S1Ensure* inside UniversalCreateDynamicObjects on demand. */
    DebugLog("Step 8: S1-driven meshes (no static preload)");

    /* Step 8b REMOVED (generic path): Dizzy board-offset mirrors ran at ctor
     * time when ext meshes are still NULL (lazy-loaded at create), so they
     * wrote NULLs; native Dizzy consumers are gone with the single vtable.
     * Family drivers use ext slots directly. */

    /* Step 9: Set unlock flags */
    if (ld->unlockFlagOffset) {
        DWORD appVal = *(DWORD *)((char *)mem + BOARD_APP_PTR);
        if (appVal && !IsBadReadPtr((void *)appVal, 0x860)) {
            DWORD diff = *(DWORD *)(appVal + 0x23C);
            if (diff != 0) {
                DWORD gameMode = *(DWORD *)(appVal + 0x220);
                if (gameMode && !IsBadReadPtr((void *)gameMode, 0x20)) {
                    if (*(char *)(gameMode + 0x10) == 0) {
                        *(char *)(appVal + ld->unlockFlagOffset) = 1;
                    }
                }
            }
        }
    }
    DebugLog("Step 9 (unlock flags) done");

    /* Step 9: Per-level structural init (AthenaLists, eh_vector arrays, zero-fills) */

    /* 9a: AthenaList_Init — unified offsets >=0x6500 live in ext */
    if (g_AthenaListInit) {
        int ai;
        for (ai = 0; ai < 8 && ld->athenaListOffsets[ai]; ai++) {
            DWORD off = ld->athenaListOffsets[ai];
            void *dst = (off >= 0x6500) ? (void *)((char *)ext + off) : (void *)((char *)mem + off);
            if (g_AthenaListInit) g_AthenaListInit(dst, 0);
        }
    }
    DebugLog("Step 9a (AthenaList_Init) done");

    /* v13.27: init board+0x2578 (object list) unconditionally. Base
     * Board_ctor does this natively, but universal boards skip it — live
     * reads show 0x4D875C garbage there, so every mirror append to 0x2578
     * went into the void and every 0x2578 scan (tippers, native pump) found
     * nothing. Same class as the 0x5C64/0x436C/0x4378 missing inits. */
    if (g_AthenaListInit) g_AthenaListInit((void *)((char *)mem + 0x2578), 0);

    /* Particle list board+0x3B00: native Board_ctor (0x419030) inits the
     * wrapper at +0x3AFC via 0x46B840, whose inner list is exactly +0x3B00
     * (AthenaList_Init zeroes count/items and stamps vtable 0x4D875C).
     * Universal boards skip that ctor, so +0x3B00 held malloc garbage;
     * the E:LAUNCH particle burst (0x412B30+) appended into it and the
     * next particle walk dereferenced garbage -> ntdll AV on cannon entry.
     * Init unconditionally, same class as +0x2578 above. */
    if (g_AthenaListInit) g_AthenaListInit((void *)((char *)mem + 0x3B00), 0);

    /* Flag list board+0x2160: native Board_ctor inits it (0x41911B, same
     * sequence as +0x2578). Universal boards skip that ctor, so the list
     * held realloc garbage: Pennant_LazyInit appends went to a garbage
     * sublist (+0x414 != 0 took the 4532E0 merge path with a wild array),
     * corrupting the heap; the first base render then walked freed/garbage
     * PREALLOC entries into FlagRender -> mesh registry descent -> crash
     * 74C2B on first frame (Megamix). Init unconditionally, same class. */
    if (g_AthenaListInit) g_AthenaListInit((void *)((char *)mem + 0x2160), 0);

    /* Ball list board+0x29D4: Board_ctor inits it (0x419143, same
     * sequence as +0x2578/+0x2160), and g_BoardCtor DID run above -- but
     * NOTE: so did the re-inits for +0x2578/+0x3B00/+0x2160, i.e. the ctor
     * list was clobbered later (Setup/load path) and had to be re-inited.
     * +0x29D4 was the one long list never re-inited: it stayed garbage,
     * so the spawn-append (453780, fault at +3: mov 0x414(%esi)) faulted
     * the first time the spawner fired (Megamix [odd] ODDARM -> PIPE -> crash
     * 0001:00052783, Update). Re-init unconditionally, same class. */
    if (g_AthenaListInit) g_AthenaListInit((void *)((char *)mem + UNI_BALL_LIST), 0);
    { char bl2[128]; void Gm_LogSkip(const char *l2); wsprintfA(bl2, "BALLLIST init board=0x%08X vt=0x%08X cnt=%d", (DWORD)mem, *(DWORD*)((char*)mem + UNI_BALL_LIST), *(int*)((char*)mem + UNI_BALL_LIST + 4)); Gm_LogSkip(bl2); }

    /* Master pop list board+0x5428: native Master create inits it
     * (BONKCYLINDER path). Universal boards without BONKCYLINDER S1s
     * (Dizzy mashup: POPCYLINDER sky-path only) never init it, so the
     * slot34 delegate's BONKBASH walk (0x412F80) iterated malloc
     * garbage and faulted on the first pop entry (crash 0001:0001203D
     * on hammer death). Init unconditionally, same class as above;
     * the BONKCYLINDER create re-inits is harmless (empty at create). */
    if (g_AthenaListInit && BoardHasOffset(mem, 0x5428, 4)) g_AthenaListInit((void *)((char *)mem + 0x5428), 0);

    /* BBRIDGE halves board+0x5418/0x541C: Master create stores the half
     * objects there (0x412451), and the Master slot-34 delegate (0x412F80)
     * derefs both UNGUARDED on BONKPOPUP. Universal boards never zero
     * them (the Step 1b memset is a no-op and Board_ctor doesn't touch
     * them), so on bonk-only boards they hold realloc garbage — runs
     * 1-2 read 0 by luck, run 3 read 0xC3363931/0xBF0B6BE2 and faulted in
     * the lifter loop's near-ball distance check (crash 0001:00039355,
     * Draw, on level restart). Zero them here; the BBRIDGE create
     * re-fills them via its native mirrors (gm_05). Same class as the
     * list inits above. */
    if (BoardHasOffset(mem, 0x5418, 8)) {
        *(DWORD *)((char *)mem + 0x5418) = 0;
        *(DWORD *)((char *)mem + 0x541C) = 0;
    }

    /* Chrome-ball refusal-gate statics board+0x87C/+0x880/+0x884: the
     * native OddBoard_update (0x451DF0) reads them; Board_ctor zeroes
     * +0x87C/+0x880 and inits +0x884 (0x458E60). Re-assert the same
     * values here (defensive; the 52783 fault was the +0x29D4 append
     * above, not these). Do NOT AthenaListInit +0x884: it is a 16-byte
     * timer object, and AthenaListInit stomps 0x418 bytes over it. */
    *(int *)((char *)mem + 0x87C) = 0;
    *(float *)((char *)mem + 0x880) = 0.0f;
    /* +0x884 timer object (ctor 0x458E60: vtbl 0x4D8E74, flag byte
     * +4 = 0, limit +8 = 0x64, count +0xC = 0). Match native exactly. */
    {
        void *t = (char *)mem + 0x884;
        *(DWORD *)t = g_moduleBase + 0xD8E74;
        *(BYTE *)((char *)t + 4) = 0;
        *(DWORD *)((char *)t + 8) = 0x64;
        *(DWORD *)((char *)t + 0xC) = 0;
    }

    /* 9a-extra REMOVED (generic path): the board+0x436C Up list fed only the
     * native Up RaceState, which never runs (universal handlers own the
     * slot); lifter faces live in the ext VAC list now. */

    /* 9a-extra2/2b/3/4 REMOVED (presence-gated): the old content==4/5/8
     * ctor inits for board+0x4378 (gluebie), +0x4790 (tarbubble),
     * +0x43B8/0x47D0/0x4BE8/0x5000 (Tower 2nd-lists) and +0x4380/0x4798
     * (Expert spinner lists) now happen once at the first family-S1
     * build in create (FEAT_GLUEBIE_LIST / FEAT_TOWER_LISTS /
     * FEAT_EXPERT_LISTS once-guards; the S1 under construction is the
     * presence proof). Identical coverage: every appender runs after
     * its own init, on every content. (+0x4790 had no appenders left
     * under the mod — ext drawers carry tar now — so its init is gone.) */

    /* 9b: eh_vector — lives in ext if offset >=0x6500 */
    if (g_ehVectorCtor && g_ehVectorCtorFn && g_Vec3ListFree &&
        ld->ehVectorOffset && ld->ehVectorCount > 0) {
        void *dst = (ld->ehVectorOffset >= 0x6500) ? (void *)((char *)ext + ld->ehVectorOffset) : (void *)((char *)mem + ld->ehVectorOffset);
        g_ehVectorCtor(dst,
                       ld->ehVectorStride, ld->ehVectorCount,
                       g_ehVectorCtorFn, g_Vec3ListFree);
    }
    DebugLog("Step 9b (ehVector) done");

    /* 9c: Zero-fill — unified offsets go to ext */
    {
        int zi;
        for (zi = 0; zi < 8 && ld->zeroFillOffsets[zi]; zi++) {
            DWORD off = ld->zeroFillOffsets[zi];
            if (off >= 0x6500) *(DWORD *)((char *)ext + off) = 0;
            else *(DWORD *)((char *)mem + off) = 0;
        }
    }
    DebugLog("Step 9c (zero-fills) done");

    /* 9d: Level_AssignTexturesAndScales — mesh ptr may be in ext */
    if (g_LevelAssignTexScales) {
        int ti;
        for (ti = 0; ti < 8 && ld->assignTexOffsets[ti]; ti++) {
            DWORD off = ld->assignTexOffsets[ti];
            DWORD meshPtr = (off >= 0x6500) ? *(DWORD *)((char *)ext + off) : *(DWORD *)((char *)mem + off);
            if (meshPtr && !IsBadReadPtr((void *)meshPtr, 4)) {
                if (g_LevelAssignTexScales) g_LevelAssignTexScales(mem, (void *)meshPtr);
            }
        }
    }
    DebugLog("Step 9d (textures) done");

    /* 9e: Sound channel — unified offset goes to ext. Exact-once per board
     * (single generic path; Dizzy's old per-content pre-grab folded in —
     * ld table already carries board+0x4BDC for Dizzy). */
    if (ld->soundChannelOffset && g_SoundGetNextChannel) {
        DWORD appVal = *(DWORD *)((char *)mem + BOARD_APP_PTR);
        if (appVal && !IsBadReadPtr((void *)appVal, 0x500)) {
            DWORD soundDevice = *(DWORD *)(appVal + 0x490);
            if (soundDevice) {
                int channel = g_SoundGetNextChannel((void *)soundDevice);
                if (ld->soundChannelOffset >= 0x6500) *(int *)((char *)ext + ld->soundChannelOffset) = channel;
                else *(int *)((char *)mem + ld->soundChannelOffset) = channel;
                /* Dizzy wheel-creak reader (gm_03) reads board+0x4BDC on ANY
                 * board with a waterwheel; mirror the grabbed channel there
                 * too so custom loads (ld!=Dizzy row) still have a valid
                 * channel instead of stale slot garbage. */
                if (channel && BoardHasOffset(mem, 0x4BDC, 4)) *(int *)((char *)mem + 0x4BDC) = channel;
                if (channel && g_SceneRenderIfVisible)
                    g_SceneRenderIfVisible(channel, 0.0f);
            }
        }
    }
    DebugLog("Step 9e (sound) done");

    /* 9f: Bridge params — unified goes to ext */
    if (ld->bridgeParamOffset) {
        void *base = (ld->bridgeParamOffset >= 0x6500) ? ext : mem;
        DWORD off = ld->bridgeParamOffset;
        *(DWORD *)((char *)base + off)     = 0x42340000;  /* 45.0f */
        *(DWORD *)((char *)base + off + 4) = 0;
        *(DWORD *)((char *)base + off + 8) = 0x32;
    }
    DebugLog("Step 9f (bridge params) done");

    /* 9g: Special init — unified goes to ext */
    if (ld->specialByteOffset) {
        if (ld->specialByteOffset >= 0x6500) *(BYTE *)((char *)ext + ld->specialByteOffset) = ld->specialByteValue;
        else *(BYTE *)((char *)mem + ld->specialByteOffset) = ld->specialByteValue;
    }
    if (ld->specialDwordOffset) {
        if (ld->specialDwordOffset >= 0x6500) *(DWORD *)((char *)ext + ld->specialDwordOffset) = ld->specialDwordValue;
        else *(DWORD *)((char *)mem + ld->specialDwordOffset) = ld->specialDwordValue;
    }
    DebugLog("Step 9g (special init) done — UniversalBoardCtorLogic complete");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Board Constructor Entry — naked, handles __thiscall convention
 * ECX=mem, [ESP+4]=app, returns board ptr in EAX
 * ═══════════════════════════════════════════════════════════════════════════ */

__attribute__((naked)) void UniversalBoardCtorEntry(void) {
    __asm__ __volatile__(
        "pushl %%ebp\n\t"
        "movl  %%esp, %%ebp\n\t"
        "pushl %%ecx\n\t"          /* save mem */
        "pushl 8(%%ebp)\n\t"       /* app */
        "pushl %%ecx\n\t"          /* mem (from saved) */
        "call  _UniversalBoardCtorLogic\n\t"
        "addl  $8, %%esp\n\t"
        "popl  %%ecx\n\t"          /* restore mem to ECX */
        "movl  %%ecx, %%eax\n\t"   /* return mem in EAX */
        "popl  %%ebp\n\t"
        "ret   $4\n\t"             /* __thiscall: callee cleans 4 bytes */
        :: : "eax", "ecx", "edx", "memory"
    );
}

/* ═══════════════════════════════════════════════════════════════════════════
 * 15 naked thunks — each sets race index then JMPs to UniversalBoardCtorEntry
 * ═══════════════════════════════════════════════════════════════════════════ */

#define DEFINE_LEVEL_THUNK(NUM) \
__attribute__((naked)) static void Thunk_Level##NUM(void) { \
    __asm__ __volatile__( \
        "movl $" #NUM ", _g_pendingRaceIndex\n\t" \
        "jmp _UniversalBoardCtorEntry\n\t" \
    ); \
}

DEFINE_LEVEL_THUNK(1)
DEFINE_LEVEL_THUNK(2)
DEFINE_LEVEL_THUNK(3)
DEFINE_LEVEL_THUNK(4)
DEFINE_LEVEL_THUNK(5)
DEFINE_LEVEL_THUNK(6)
DEFINE_LEVEL_THUNK(7)
DEFINE_LEVEL_THUNK(8)
DEFINE_LEVEL_THUNK(9)
DEFINE_LEVEL_THUNK(10)
DEFINE_LEVEL_THUNK(11)
DEFINE_LEVEL_THUNK(12)
DEFINE_LEVEL_THUNK(13)
DEFINE_LEVEL_THUNK(14)
DEFINE_LEVEL_THUNK(15)

/* ═══════════════════════════════════════════════════════════════════════════
 * Patch all 15 CALL LevelBoard_*_ctor instructions
 * ═══════════════════════════════════════════════════════════════════════════ */

static const DWORD g_ctorCallRVAs[15] = {
    0x0002712C,  /* 1=WarmUp */
    0x0002715D,  /* 2=Beginner */
    0x0002718E,  /* 3=Intermediate */
    0x000271BF,  /* 4=Dizzy */
    0x000271F0,  /* 5=Tower */
    0x00027221,  /* 6=Up */
    0x00027252,  /* 7=Neon */
    0x00027283,  /* 8=Expert */
    0x000272B4,  /* 9=Odd */
    0x000272E5,  /* 10=Toob */
    0x00027316,  /* 11=Wobbly */
    0x00027347,  /* 12=Glass */
    0x00027374,  /* 13=Sky */
    0x0002739E,  /* 14=Master */
    0x000273C8,  /* 15=Impossible */
};

static void *g_thunkPtrs[16] = {
    NULL,
    Thunk_Level1, Thunk_Level2, Thunk_Level3, Thunk_Level4,
    Thunk_Level5, Thunk_Level6, Thunk_Level7, Thunk_Level8,
    Thunk_Level9, Thunk_Level10, Thunk_Level11, Thunk_Level12,
    Thunk_Level13, Thunk_Level14, Thunk_Level15,
};

/* Size-patch install per ctor CALL site below (tracking tables live above,
 * before UniversalBoardCtorLogic). */

static void InstallUniversalBoardSize(void) {
    DWORD newAddr = g_moduleBase + RVA_operator_new;
    int i;
    for (i = 0; i < 15; i++) {
        unsigned char *call = (unsigned char *)(g_moduleBase + g_ctorCallRVAs[i]);
        int back;
        if (IsBadReadPtr(call, 5)) continue;
        if (call[0] != 0xE8) continue;
        for (back = 6; back <= 48; back++) {
            unsigned char *c = call - back;
            if (IsBadReadPtr(c, 5)) break;
            if (c[0] != 0xE8) continue;
            if ((DWORD)(c + 5 + *(int *)(c + 1)) != newAddr) continue;
            /* c = CALL operator_new; preceding 5 bytes must be push imm32 */
            if (c[-5] != 0x68) continue;
            g_nativeBoardSize[i + 1] = *(DWORD *)(c - 4);   /* stock size */
            g_sizePushAddr[i + 1] = (DWORD)(c - 4);
            { DWORD oldProtect;
              VirtualProtect(c - 5, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
              *(DWORD *)(c - 4) = UNI_BOARD_SIZE;
              VirtualProtect(c - 5, 5, oldProtect, &oldProtect);
              FlushInstructionCache(GetCurrentProcess(), c - 5, 5); }
            g_sizePatchOk |= (1u << i);
            break;
        }
    }
    DebugLog("Universal board size installed (0x7000 x15)");
}

static void InstallBoardCtorHooks(void) {
    int i;
    InstallUniversalBoardSize();
    for (i = 0; i < 15; i++) {
        unsigned char *site = (unsigned char *)(g_moduleBase + g_ctorCallRVAs[i]);
        if (IsBadReadPtr(site, 5)) continue;
        if (site[0] != 0xE8) continue;  /* verify CALL opcode */

        DWORD target = (DWORD)g_thunkPtrs[i + 1];
        DWORD rel32 = target - ((DWORD)site + 5);

        DWORD oldProtect;
        VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
        *(DWORD *)(site + 1) = rel32;
        VirtualProtect(site, 5, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), site, 5);
    }
}

/* DETACH restores (verify-before-write: only touch sites we own). */
void RestoreBoardCtorHooks(void) {
    int i;
    if (!g_moduleBase) return;
    for (i = 0; i < 15; i++) {
        unsigned char *site = (unsigned char *)(g_moduleBase + g_ctorCallRVAs[i]);
        if (IsBadReadPtr(site, 5)) continue;
        if (site[0] != 0xE8) continue;
        /* Only restore sites pointing at our thunks. */
        {
            DWORD cur = (DWORD)site + 5 + *(DWORD *)(site + 1);
            if (cur != (DWORD)g_thunkPtrs[i + 1]) continue;
        }
        {
            DWORD native = g_moduleBase + g_nativeLevelCtors[i + 1];
            DWORD rel32 = native - ((DWORD)site + 5);
            DWORD oldProtect;
            VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
            *(DWORD *)(site + 1) = rel32;
            VirtualProtect(site, 5, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), site, 5);
        }
    }
}

void RestoreAllocSizes(void) {
    int i;
    for (i = 1; i <= 15; i++) {
        if (!(g_sizePatchOk & (1u << (i - 1)))) continue;
        unsigned char *p = (unsigned char *)g_sizePushAddr[i];
        if (!p || IsBadReadPtr(p, 4)) continue;
        if (*(DWORD *)p != (DWORD)UNI_BOARD_SIZE) continue; /* not ours */
        {
            DWORD oldProtect;
            VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *(DWORD *)p = g_nativeBoardSize[i];
            VirtualProtect(p, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), p, 4);
        }
        g_sizePatchOk &= ~(1u << (i - 1));
    }
}
