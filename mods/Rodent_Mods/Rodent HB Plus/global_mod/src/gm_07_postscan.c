/* Chapter 7 - UniversalPostSetup + S1/collision scans (LevelFeatures.c lines 5675-6104) */
void Gm_LogSkip(const char *line); /* gm_11: game-dir global_mod.log "[created] ..." lines */
/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Post-Setup — config-driven feature initialization
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Find an S1 ref point's position by exact name (verbatim 3 floats at
 * entry +0x04/08/0x0C — byte order preserved, never reordered).
 * Mirrors native 0x4605E0 S1-name lookup used by the Odd scene loader
 * (0x40EAA0 tail) to fill the BadBall spawn table. Returns 1 if found. */
static int FindS1Position(void *meshWorld, const char *want, float *out) {
    MEMORY_BASIC_INFORMATION mbi;
    DWORD objDb;
    int iter, count, idx;
    DWORD *array;
    DWORD savedIter;
    if (!meshWorld || !want || !out) return 0;
    if (!VirtualQuery(meshWorld, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb) return 0;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return 0;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    if (iter <0 || iter>255) return 0;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter*4), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    savedIter = *(DWORD*)(objDb + 0x89C + iter*4);
    *(DWORD *)(objDb + 0x89C + iter*4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return 0; }
    count = *(int *)(objDb + 0x898);
    if (count <=0 || count>8192) return 0;
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    array = *(DWORD **)(objDb + 0xCA0);
    if (!array) return 0;
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return 0;
    *(DWORD *)(objDb + 0x89C + iter*4) = 1;
    for (idx=0; idx<count; idx++) {
        DWORD *obj = (DWORD *)array[idx];
        char *name;
        if (!obj) continue;
        if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        name = *(char **)obj;
        if (!name) continue;
        if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        if (my_stricmp(name, want) == 0) {
            if (!VirtualQuery((void*)((char*)obj + 0x04), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) break;
            out[0] = *(float *)((char *)obj + 0x04);
            out[1] = *(float *)((char *)obj + 0x08);
            out[2] = *(float *)((char *)obj + 0x0C);
            *(DWORD*)(objDb + 0x89C + iter*4)=savedIter;
            return 1;
        }
    }
    *(DWORD*)(objDb + 0x89C + iter*4)=savedIter;
    return 0;
}

/* Up VAC transport tubes (native Up scene loader 0x411620 tail,
 * disasm-verified 2026-09-11 via objdump): for each S1 "VAC-IN*" (len-6
 * prefix), suffix is reused verbatim ("-1", "-02" both work); "VAC-OUT*"
 * + "VAC-VEC*" resolved by name; op_new(0x38) + VacFace_ctor. Faces live
 * in an EXT list (UNI_VAC_FACES, driven per-frame by Feature_Vacuum —
 * no native-list dependency since no native orig runs anywhere). Two-pass
 * (collect then build): FindS1Position nests AthenaList iterator use and
 * must not run inside an open walk. Presence-only: builds wherever VAC-IN
 * S1s exist, no slot/content gate. */
static void Vac_BuildTubes(void *board, void *ext) {
    MEMORY_BASIC_INFORMATION mbi;
    DWORD meshWorld, objDb, *array, savedIter;
    int iter, count, idx, built = 0;
    char suffixes[8][44];
    float inPos[8][3];
    int nIn = 0;
    if (!board || !ext) return;
    /* Faces live in the ext VAC list (driven mod-side); the native
     * board+0x436C slot keeps its per-level meanings (Dizzy tipper mesh
     * etc.), so nothing is written there. Presence-only: no slot gate,
     * nIn==0 below no-ops on levels without VAC-IN S1s. */
    if (!g_operatorNew || !g_VacFaceCtor || !g_AthenaListAppend ||
        !g_AthenaListInit || !g_AthenaListGetIterator) return;
    meshWorld = *(DWORD *)((char *)board + BOARD_MESHWORLD);
    if (!meshWorld) return;
    if (!VirtualQuery((void *)meshWorld, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb) return;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    if (iter <0 || iter>255) return;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter*4), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    savedIter = *(DWORD*)(objDb + 0x89C + iter*4);
    *(DWORD *)(objDb + 0x89C + iter*4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    count = *(int *)(objDb + 0x898);
    if (count <=0 || count>8192) return;
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    array = *(DWORD **)(objDb + 0xCA0);
    if (!array) return;
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    *(DWORD *)(objDb + 0x89C + iter*4) = 1;
    /* Pass 1: collect VAC-IN suffixes + entry positions */
    for (idx=0; idx<count && nIn<8; idx++) {
        DWORD *obj = (DWORD *)array[idx];
        char *name;
        int slen, si;
        if (!obj) continue;
        if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        name = *(char **)obj;
        if (!name) continue;
        if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        if (my_strnicmp(name, "VAC-IN", 6) != 0) continue;
        if (!VirtualQuery((void*)((char*)obj + 0x04), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        slen = 0; while (name[6+slen] && slen < 40) slen++;
        for (si=0; si<slen; si++) suffixes[nIn][si] = name[6+si];
        suffixes[nIn][slen] = '\0';
        inPos[nIn][0] = *(float *)((char *)obj + 0x04);
        inPos[nIn][1] = *(float *)((char *)obj + 0x08);
        inPos[nIn][2] = *(float *)((char *)obj + 0x0C);
        nIn++;
    }
    *(DWORD*)(objDb + 0x89C + iter*4)=savedIter;
    if (nIn == 0) return;
    /* Ext list replaces the native board+0x436C list (kept native-meanings
     * intact everywhere). Zero the count; pass 2 fills it. */
    *(int *)((char *)ext + UNI_VAC_COUNT) = 0;
    /* Pass 2: resolve OUT/VEC + build faces */
    for (idx=0; idx<nIn; idx++) {
        char outName[64], vecName[64];
        float outP[3], vecP[3];
        void *mem, *face;
        const char *p1 = "VAC-OUT", *p2 = "VAC-VEC";
        int pi = 0, si = 0;
        while (p1[pi] && pi < 60) { outName[pi] = p1[pi]; pi++; }
        si = 0; while (suffixes[idx][si] && pi < 60) { outName[pi++] = suffixes[idx][si++]; }
        outName[pi] = '\0';
        pi = 0; while (p2[pi] && pi < 60) { vecName[pi] = p2[pi]; pi++; }
        si = 0; while (suffixes[idx][si] && pi < 60) { vecName[pi++] = suffixes[idx][si++]; }
        vecName[pi] = '\0';
        if (!FindS1Position((void *)meshWorld, outName, outP)) continue;
        if (!FindS1Position((void *)meshWorld, vecName, vecP)) continue;
        mem = g_operatorNew(0x38);
        if (!mem) continue;
        face = g_VacFaceCtor(mem, board,
            inPos[idx][0], inPos[idx][1], inPos[idx][2],
            outP[0], outP[1], outP[2], vecP[0], vecP[1], vecP[2]);
        if (!face) continue;
        /* Ctor zeroes only +0x2C (capture) — state +0x30 / timer +0x34 are
         * malloc garbage on a dirty heap (native fresh-page luck = 0).
         * Garbage state exits the update before seek ever runs. Zero to
         * fresh-heap semantics (seek=0). */
        *(DWORD *)((char *)face + 0x30) = 0;
        *(DWORD *)((char *)face + 0x34) = 0;
        { char vd[384];
          wsprintfA(vd, "VACFACE idx=%d face=0x%08X vt=0x%08X board4=0x%08X IN=(%d,%d,%d) P14=(%d,%d,%d) DIR=(%d,%d,%d) DIRbits=%08X,%08X,%08X st30=%d cap2C=0x%08X OUTin=(%d,%d,%d) VECin=(%d,%d,%d)",
            idx, (DWORD)face, *(DWORD *)face, *(DWORD *)((char *)face + 4),
            (int)*(float *)((char *)face + 8), (int)*(float *)((char *)face + 0xC), (int)*(float *)((char *)face + 0x10),
            (int)*(float *)((char *)face + 0x14), (int)*(float *)((char *)face + 0x18), (int)*(float *)((char *)face + 0x1C),
            (int)*(float *)((char *)face + 0x20), (int)*(float *)((char *)face + 0x24), (int)*(float *)((char *)face + 0x28),
            *(DWORD *)((char *)face + 0x20), *(DWORD *)((char *)face + 0x24), *(DWORD *)((char *)face + 0x28),
            *(int *)((char *)face + 0x30), *(DWORD *)((char *)face + 0x2C),
            (int)outP[0],(int)outP[1],(int)outP[2], (int)vecP[0],(int)vecP[1],(int)vecP[2]);
          Gm_LogCreated(vd); }
        {
            int vc = *(int *)((char *)ext + UNI_VAC_COUNT);
            if (vc >= 0 && vc < 8) {
                *(DWORD *)((char *)ext + UNI_VAC_FACES + vc * 4) = (DWORD)face;
                *(int *)((char *)ext + UNI_VAC_COUNT) = vc + 1;
                built++;
            }
        }
    }
    {
        char vdbg[64];
        wsprintfA(vdbg, "VAC: built %d/%d tubes", built, nIn);
        DebugLog(vdbg);
    }
    if (built > 0) OrBoardFeat(board, FEAT_VACUUM);
    {
        char vlg[64];
        wsprintfA(vlg, "VACBUILT: %d/%d faces", built, nIn);
        Gm_LogCreated(vlg);
    }
}

/* Sky magnifier (native Sky loader 0x410900 tail): MAGNIFYER S1 +op_new
 * (0x444) + Magnifier_ctor, stored board+0x47AC; natively gated on
 * difficulty (App+0x23C) != 0. Exactly 1 MAGNIFYER in stock Level9, so
 * first-match == native. Ext slot always written (LFL readers use ext);
 * native slot mirrored when it fits. */
static void Magnifier_Build(void *board, void *ext) {
    float p[3];
    DWORD meshWorld, app, mem, obj;
    if (!board || !ext || !g_operatorNew || !g_MagnifierCtor) return;
    meshWorld = *(DWORD *)((char *)board + BOARD_MESHWORLD);
    if (!meshWorld) return;
    if (!FindS1Position((void *)meshWorld, "MAGNIFYER", p)) {
        /* v39.92: clear stale mirror from a previous race on this reused
         * board block (Sky obj haunted later races: static ghost in
         * Impossible). Ext slot is fresh-zeroed; board mirror is not. */
        if (BoardHasOffset(board, 0x47AC, 4)) *(DWORD *)((char *)board + 0x47AC) = 0;
        return;
    }
    app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x240)) return;
    /* NOTE: no difficulty gate here. Native Sky loader gates on
     * App+0x23C != 0, but under HB+ that field reads 0 on the universal
     * path at postscan time (gated-out build = no magnifier object =
     * nothing to draw). Native Sky render (0x4110AD) ALSO gates on the
     * same field, and the mod's render replica does too -- so on stock
     * Sky the field must be nonzero at render time; if the replica's
     * check passes there, the object must exist when it does. Building
     * unconditionally is safe: the render gate still decides drawing,
     * and collision/update readers null-check the ext slot. */
    (void)app;
    mem = (DWORD)g_operatorNew(0x444);
    if (!mem) return;
    obj = (DWORD)g_MagnifierCtor((void *)mem, board, p[0], p[1], p[2]);
    if (!obj) return;
    *(DWORD *)((char *)ext + UNI_MAGNIFYING_GLASS) = obj;
    if (BoardHasOffset(board, 0x47AC, 4))
        *(DWORD *)((char *)board + 0x47AC) = obj;
    DebugLog("Sky: magnifier built");
}

static void Magnifier_Build(void *board, void *ext);
static void FillGlassSmasherDat(void *board, void *ext, void *meshWorld);
static void SkySceneTails(void *board, void *ext);
static int g_skyFoundPillars = 0;
float g_skyPillarPos[128 * 3];
int g_skyPillarCount = 0;
static void UniversalPostSetup(void *board) {
    void* ext = EnsureBoardExt(board);
    if (!ext) return;
    /* Re-stamp content id: ext may have been reallocated after the ctor stamp. */
    *(int *)((char *)ext + UNI_CONTENT_FILE) = g_loadingContentId;
    int level = GetCurrentLevel(board);
    if (level == 0) return;

    // Option B: LevelFeatures.txt deprecated — no LoadConfig, pure S1-driven
    // Bridge init is now S1-driven via ScanS1AndAutoEnable + lazy S1Ensure in CreateDynamicObjects
    // Do not call InitBridge here; CreateDynamicObjects handles BRIDGE/BUMPERS on demand
    // Keep bumpers S1-driven: scan for N:BUMPER presence
    int hasBumper = (*(BYTE*)((char*)ext + COLL_FLAG_BUMPER));
    if (hasBumper) {
        DWORD meshWorld = *(DWORD *)((char *)board + BOARD_MESHWORLD);
        if (!meshWorld || IsBadReadPtr((void *)meshWorld, 0x430)) return;

        /* Dynamic capacity: collect N:BUMPER1..64, growing the heap slots
         * as needed. Slot index = bumperNum-1 (collision maps name->index).
         * Missing numbers stay empty (presence-gated skips in render). */
        int num, maxSlot = 0;
        BumperFreeEHV2(ext);
        for (num = 0; num < BUMPER_LIT_MAX; num++)
            *(float *)((char *)ext + UNI_BUMPER_LIT + num * 4) = 0.0f;
        for (num = 1; num <= BUMPER_LIT_MAX; num++) {
            char nameBuf[16];
            const char *prefix = "N:BUMPER";
            int p = 0, j;
            void *dest;
            for (j = 0; prefix[j]; j++) nameBuf[p++] = prefix[j];
            { int n = num;
              if (n >= 10) { nameBuf[p++] = '0' + (n / 10); n %= 10; }
              nameBuf[p++] = '0' + n; }
            nameBuf[p] = '\0';

            if (num > BUMPER_NATIVE_COUNT && !BumperGrowEHV2(ext, num - BUMPER_NATIVE_COUNT)) break;
            dest = BumperSlotPtr(ext, num - 1);
            if (!dest) break;

            if (g_AthenaListInit) {
                if (g_AthenaListInit) g_AthenaListInit(dest, 0);
            }
            if (g_CollectByNameFilter) {
                if (g_CollectByNameFilter) g_CollectByNameFilter((void *)meshWorld, nameBuf, dest);
            }
            if (*(int *)((char *)dest + 4) > 0) maxSlot = num;
        }
        *(int *)((char *)ext + UNI_BUMPER_COUNT) = maxSlot;
        { char bc[224]; unsigned bm = 0; int bi2;
          for (bi2 = 0; bi2 < 32; bi2++) { void *sp2 = BumperSlotPtr(ext, bi2);
            if (sp2 && !IsBadReadPtr(sp2, 8) && *(int *)((char *)sp2 + 4) > 0) bm |= (1u << bi2); }
          wsprintfA(bc, "BUMPERCOLL flag=%d count=%d foundMask=0x%08X", hasBumper, maxSlot, bm); Gm_LogSkip(bc); }
    }

    /* Odd BadBall spawn table (native Odd scene loader, Ghidra-verified
     * 2026-09-11 via decomp: flag byte +0x10DC=0, counter +0x4374=200,
     * total +0x4378=0, last +0x43A0=-1, table +0x437C/88/94 = S1 positions
     * of LAUNCH01 / LAUNCH02 / LAUNCH03. CHROMESHADOW resolves to a SEPARATE
     * slot (+0x43A4, consumer unknown — NOT a spawn location).
     * S1-driven, no level hardcode (old level==9/content==9 gate removed
     * 2026-11-26): harvests wherever LAUNCH01-03 exist — stock, only
     * Odd's file carries them. FEAT_BADBALL arms only when at least one
     * slot resolves; empty table (counter inits still run) never fires
     * anything (spawner is feat-gated in the universal update). */
    {
        DWORD oddMW = *(DWORD *)((char *)board + BOARD_MESHWORLD);
        if (oddMW && !IsBadReadPtr((void *)oddMW, 0x430)) {
            const char *bbSlots[3] = { "LAUNCH01", "LAUNCH02", "LAUNCH03" };
            int bi, bfound = 0;
            *(char *)((char *)ext + UNI_BB_FLAG) = 0;
            *(int *)((char *)ext + UNI_BB_COUNTER) = 200;
            *(int *)((char *)ext + UNI_BB_TOTAL) = 0;
            *(int *)((char *)ext + UNI_BB_LAST_IDX) = -1;
            for (bi = 0; bi < 3; bi++) {
                float p[3] = { 0.0f, 0.0f, 0.0f };
                if (FindS1Position((void *)oddMW, bbSlots[bi], p)) {
                    ((float *)((char *)ext + UNI_BB_POS_TABLE))[bi * 3] = p[0];
                    ((float *)((char *)ext + UNI_BB_POS_TABLE))[bi * 3 + 1] = p[1];
                    ((float *)((char *)ext + UNI_BB_POS_TABLE))[bi * 3 + 2] = p[2];
                    bfound++;
                }
            }
            if (bfound > 0)
                OrBoardFeat(board, FEAT_BADBALL);
            {
                char bbdbg[96];
                wsprintfA(bbdbg, "Odd: BB table init %d/3 (dormant, flag=0 per native)", bfound);
                DebugLog(bbdbg);
            }
        }
    }

    /* Up VAC tubes + Sky magnifier (native scene-loader tails, see builders
     * above). Content-gated: no-op on levels without VAC-IN/MAGNIFYER S1s. */
    Vac_BuildTubes(board, ext);
    Magnifier_Build(board, ext);
    /* Glass smasher DAT (native S1-create 0x40AD80 replica at load).
     * The create-time mirror never fires on some paths (native scene
     * consumes the SMASHER S1s itself), leaving pane slots at init zero =
     * degenerate scale-0 pane (one finish never draws). File-direct fill
     * covers both panes unconditionally; identical values when create
     * already filled them. */
    { DWORD fillMW = *(DWORD *)((char *)board + BOARD_MESHWORLD);
      FillGlassSmasherDat(board, ext, (void *)fillMW); }
    /* Sky loader-tail replica (native 0x410900, content-13 only): hooks only
     * (cloudscape lookup disabled 2026-11-16 — 0x4605E0 convention crashed
     * postscan, aborting Sky load). Magnifier NOT replicated here
     * (Magnifier_Build above covers it, mirrored to the native slot). */
    /* Sky scene tails (hooks + cloudpos) run post-Setup (Step 6d, lf_08) —
     * Board_Setup re-inits +0x4394 and would wipe pre-Setup hooks. */
}

/* Sky loader-tail replica (native 0x410900, disasm-verified).
 * Registers PILLAR S1 refs into board+0x4394 via 0x453810 (native 0x410927:
 * strncmp==0 falls through to the hook) and loads
 * the CLOUDSCAPE mesh ref to board+0x4378. Runs once per Sky board. */
/* Sky scene tails (native scene 0x410830/0x4109FE, post-Setup).
 * Board_Setup re-inits +0x4394 (native setup does the same), so hooks set
 * here would be wiped pre-Setup — this runs post-Setup like native scene. */
static void SkySceneTails(void *board, void *ext) {
    MEMORY_BASIC_INFORMATION mbi;
    DWORD meshWorld, objDb, listHdr;
    int iter, count, idx;
    DWORD *array;
    DWORD savedIter;
    (void)ext;
    { void Gm_LogSkip(const char *line); char el[128]; wsprintfA(el, "SKYTAILS enter board=0x%08X mw=0x%08X", (DWORD)board, board ? *(DWORD *)((char *)board + BOARD_MESHWORLD) : 0); Gm_LogSkip(el); }
    { char sdbg[96]; wsprintfA(sdbg, "SKYREPLICA enter board=0x%08X", (DWORD)board); SkyDiag(sdbg); }
    g_skyFoundPillars = 0;
    g_skyPillarCount = 0;
    if (!board) return;
    meshWorld = *(DWORD *)((char *)board + BOARD_MESHWORLD);
    if (!meshWorld) return;
    if (!VirtualQuery(meshWorld, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb) return;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    /* Presence gate (generic path): native board+0x4394 hook registry only
     * exists on native-built Sky boards; every board now builds generic, so
     * the PILLAR S1 presence bit (set at S1 scan) decides instead. */
    { void Gm_LogSkip(const char *line); char hl[128]; wsprintfA(hl, "SKYTAILS objDb=0x%08X", objDb); Gm_LogSkip(hl); }
    if (!(GetBoardFeat(board) & FEAT_SKY_PILLARS)) return;
    (void)listHdr;
    iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    { void Gm_LogSkip(const char *line); char il[96]; wsprintfA(il, "SKYTAILS iter=%d", iter); Gm_LogSkip(il); }
    if (iter <0 || iter>255) return;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter*4), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    savedIter = *(DWORD*)(objDb + 0x89C + iter*4);
    *(DWORD *)(objDb + 0x89C + iter*4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    count = *(int *)(objDb + 0x898);
    { void Gm_LogSkip(const char *line); char cl[96]; wsprintfA(cl, "SKYTAILS count=%d", count); Gm_LogSkip(cl); }
    if (count <=0 || count>8192) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    array = *(DWORD **)(objDb + 0xCA0);
    if (!array) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    *(DWORD *)(objDb + 0x89C + iter*4) = 1;
    {
        /* NOTE: native +0x4394 hooks deliberately NOT replicated — Board_Setup
         * re-inits the list and 0x453810 merges sublists (obj+4/obj+0x40C),
         * not single items, so post-setup S1 objs corrupt it. Positions go
         * to g_skyPillarPos instead; render draws from there. */
        for (idx=0; idx<count; idx++) {
            DWORD *obj = (DWORD *)array[idx];
            char *name;
            /* Native parity: scene walk STOPS at first null (0x4109F2 test +
             * 0x4109F8 jne falls through to exit on null, does not skip).
             * Skipping nulls renders S1s native never sees (wrong places). */
            if (!obj) {
                char ndbg[96]; wsprintfA(ndbg, "SKY-NULLSTOP idx=%d count=%d", idx, count);
                SkyDiag(ndbg); break; }
            if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
            name = *(char **)obj;
            if (!name) continue;
            if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
            /* Native 0x410927-0x410944: hooks PILLAR refs into board+0x4394
             * (strncmp==0 falls through to the hook); non-PILLAR refs go to
             * the MAGNIFYER check or are skipped. Poles == PILLARs. */
            if (my_strnicmp(name, "PILLAR", 6) != 0) continue;
            g_skyFoundPillars++;
            /* Store pos values (native +0x4394 hooks can't work here: Setup
             * re-inits the list and 0x453810 merges sublists, not items).
             * Render loop draws from this array instead. */
            if (g_skyPillarCount < 128 && !IsBadReadPtr(obj, 16)) {
                g_skyPillarPos[g_skyPillarCount * 3 + 0] = *(float *)((char *)obj + 4);
                g_skyPillarPos[g_skyPillarCount * 3 + 1] = *(float *)((char *)obj + 8);
                g_skyPillarPos[g_skyPillarCount * 3 + 2] = *(float *)((char *)obj + 12);
                g_skyPillarCount++;
            }
        }
    }
    *(DWORD *)(objDb + 0x89C + iter*4)=savedIter;
    { char sdbg[96]; wsprintfA(sdbg, "SKYREPLICA hooks done count=%d", count); SkyDiag(sdbg); }
    { char hdbg[96];
      wsprintfA(hdbg, "SKY-PILLARS stored=%d", g_skyPillarCount); SkyDiag(hdbg); }
    { void Gm_LogSkip(const char *line); char sl[96]; wsprintfA(sl, "SKYTAILS stored=%d found=%d", g_skyPillarCount, g_skyFoundPillars); Gm_LogSkip(sl); }
    /* Pillar mesh (native Sky ctor 0x41FA44): meshes\skypillar via
     * MeshNode_ctor (0x471C20) into board+0x436C — the mesh the pillar
     * render reads. Static preload was removed and nothing else fills
     * it, so pmesh is empty and no pillar draws. Fill only when empty:
     * 0x436C is shared (glass pane positions, wobbly meshes), and never
     * stomp a board that uses it — glass takes precedence, native would
     * collide there too. */
    /* SEPARATED (Megamix): pillar mesh lives ONLY in ext REND_SKY_MESH.
     * board+0x436C stays glass/native territory (native Glass delegate
     * reads pane floats there; native Sky render is never called on
     * universal boards -- pillar render is the ext replica in gm_04).
     * No board write, no collision. */
    if (g_skyPillarCount > 0) {
        void *pnd = S1EnsureMeshNode(board, ext, REND_SKY_MESH, "meshes\\skypillar");
        if (pnd) { char ml[96]; wsprintfA(ml, "SKY-PILLARS mesh=0x%X (ext-only)", (unsigned)pnd); Gm_LogSkip(ml); }
    }
    /* CLOUDSCAPE mesh ref (native 0x4109FE-0x410A2C). Re-enabled 2026-11-21
     * with exact native shape (the 2026-11-16 crash was MinGW __thiscall
     * caller-cleanup vs native callee-clean ret $0xC). */
    /* CLOUDSCAPE mesh ref (native 0x4109FE-0x410A2C, binary-verified):
     * fills board+0x4378/7C/80 with the CLOUDSCAPE mesh node position.
     * Without it the cloud sprite draws at (0,0,0) — a near white quad that
     * reads as fog way too close.
     * ROW 28 ROOT CAUSE (objdump 0x4605E0-0x460698): on name-MISS the native
     * fn writes 12 ZERO bytes to outbuf and returns outbuf (non-null), so
     * the old res-guard passed and zeroed +0x4378/7C/80 on every level
     * without a CLOUDSCAPE S1 (all 14 others — Tower's windmill mesh+pos
     * among them). Fully S1-driven: (1) presence check — FEAT_CLOUDSCAPE was set by
     * ScanS1AndAutoEnable only if this board's S1 has a CLOUDSCAPE ref,
     * so boards without clouds skip without even walking S1; (2) dynamic
     * lookup — FindS1Position reads the coords from this level's own S1,
     * no slot gate, no native call (native 0x4605E0 writes 12 zero bytes
     * on name-miss and returns non-null — ROW 28 clobberer, never call
     * it here); miss = no-op. (3) placement — fixed native consumer
     * slots by necessity: the Sky render reads exactly +0x4378/7C/80. */
    if (!(GetBoardFeat(board) & FEAT_CLOUDSCAPE)) return;
    if (!BoardHasOffset(board, 0x4378, 12)) { SkyDiag("SKY-CLOUDPOS nooff"); return; }
    {
        float cp[3];
        if (FindS1Position((void *)meshWorld, "CLOUDSCAPE", cp)) {
            *(float *)((char *)ext + UNI_SKY_CLOUD_X) = cp[0];
            *(float *)((char *)ext + UNI_SKY_CLOUD_Y) = cp[1];
            *(float *)((char *)ext + UNI_SKY_CLOUD_Z) = cp[2];
            *(float *)((char *)board + 0x4378) = cp[0];
            *(float *)((char *)board + 0x437C) = cp[1];
            /* Mashup guard: +4380 is the Expert spinner list header when armed. */
            if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) *(float *)((char *)board + 0x4380) = cp[2];
            { char cpl[128];
              wsprintfA(cpl, "SKY-CLOUDPOS filled x=%d y=%d z=%d",
                (int)cp[0], (int)cp[1], (int)cp[2]);
              Gm_LogSkip(cpl); }
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Universal Scene Constructor — REPLACES vtable[0x48] (Scene_LoadLevel*)
 * ═══════════════════════════════════════════════════════════════════════════ */

/* S1-driven auto-enable — makes any MESHWORLD file-swappable.
 * Scans meshWorld+0x480 S1 refs after Level_MeshWorldCtor and OrBoardFeat for
 * bridge/swirl/windmill so a Dizzy MESHWORLD dropped into WarmUp slot
 * auto-enables its features without LevelData.txt edit. Heap size is
 * fixed 0xC000, so no dynamic sizing needed — just feat bits. */
static void AddS1CollisionToExt(void *board, void *ext, const char *name) {
    if (!board || !ext || !name) return;
    if (name[0]!='N' && name[0]!='E') return;
    if (name[1]!=':') return;
    // dedup
    int count = *(int*)((char*)ext + OFF_COLLISION_COUNT);
    if (count <0 || count >= MAX_S1_COLLISIONS) { if (count>=MAX_S1_COLLISIONS) { DebugLog("AddS1Collision: overflow, dropping"); { char of[160]; wsprintfA(of, "SPAWN-FAIL AddS1Collision overflow dropping '%s'", name ? name : "?"); Gm_LogSkip(of); } } return; }
    char *base = (char*)ext + OFF_COLLISION_NAMES;
    for (int i=0;i<count;i++) if (my_stricmp(base + i*S1_COLLISION_NAME_LEN, name)==0) return;
    my_strncpy(base + count*S1_COLLISION_NAME_LEN, name, S1_COLLISION_NAME_LEN);
    *(int*)((char*)ext + OFF_COLLISION_COUNT) = count+1;
}
static int IsS1CollisionEnabled(void *board, const char *eventName) {
    if (!board || !eventName) return 0;
    void *ext = GetBoardExt(board);
    if (!ext) return 0;
    int count = *(int*)((char*)ext + OFF_COLLISION_COUNT);
    if (count<=0 || count>MAX_S1_COLLISIONS) return 0;
    char *base = (char*)ext + OFF_COLLISION_NAMES;
    // exact match
    for (int i=0;i<count;i++) if (my_stricmp(base + i*S1_COLLISION_NAME_LEN, eventName)==0) return 1;
    // generic prefix match: stored variant vs canonical event (E:BRANCH(A) vs E:BRANCH)
    // covers N:BUMPER1, E:BRANCH(A)/(B), E:SCORE*, N:NEONPLATFORM*, N:SPINNY*, etc.
    // dispatch uses my_strnicmp(name, event, len)==0, so stored "E:BRANCH(A)" must enable canonical "E:BRANCH"
    { int elen=0; while(eventName[elen]) elen++;
      for (int i=0;i<count;i++) if (my_strnicmp(base + i*S1_COLLISION_NAME_LEN, eventName, elen)==0) return 1;
    }
    return 0;
}
static void BuildCollisionFlags(void *board, void *ext) {
    if (!board || !ext) return;
    // Clear flags
    memset((char*)ext + OFF_COLLISION_FLAGS, 0, COLL_FLAG_COUNT);
    // Set each based on IsS1CollisionEnabled (called once per event at load, not per collision)
    if (IsS1CollisionEnabled(board, "N:BUMPER")) *(BYTE*)((char*)ext + COLL_FLAG_BUMPER)=1;
    if (IsS1CollisionEnabled(board, "N:BRIDGE")) *(BYTE*)((char*)ext + COLL_FLAG_BRIDGE)=1;
    if (IsS1CollisionEnabled(board, "N:WATERWHEEL")) *(BYTE*)((char*)ext + COLL_FLAG_WATERWHEEL)=1;
    if (IsS1CollisionEnabled(board, "N:WHEELEMBED")) *(BYTE*)((char*)ext + COLL_FLAG_WHEELEMBED)=1;
    if (IsS1CollisionEnabled(board, "N:SWIRL")) *(BYTE*)((char*)ext + COLL_FLAG_SWIRL)=1;
    if (IsS1CollisionEnabled(board, "E:CATAPULTBOTTOM")) *(BYTE*)((char*)ext + COLL_FLAG_CATAPULTBOTTOM)=1;
    if (IsS1CollisionEnabled(board, "E:OPENSESAME")) *(BYTE*)((char*)ext + COLL_FLAG_OPENSESAME)=1;
    if (IsS1CollisionEnabled(board, "N:TRAPDOOR")) *(BYTE*)((char*)ext + COLL_FLAG_TRAPDOOR)=1;
    if (IsS1CollisionEnabled(board, "E:BITE")) *(BYTE*)((char*)ext + COLL_FLAG_BITE)=1;
    if (IsS1CollisionEnabled(board, "E:MACETRIGGER")) *(BYTE*)((char*)ext + COLL_FLAG_MACETRIGGER)=1;
    if (IsS1CollisionEnabled(board, "N:MACE")) *(BYTE*)((char*)ext + COLL_FLAG_MACE)=1;
    if (IsS1CollisionEnabled(board, "E:HELPINERTIA")) *(BYTE*)((char*)ext + COLL_FLAG_HELPINERTIA)=1;
    if (IsS1CollisionEnabled(board, "E:UNHELPINERTIA")) *(BYTE*)((char*)ext + COLL_FLAG_UNHELPINERTIA)=1;
    if (IsS1CollisionEnabled(board, "E:VACPOPOUT")) *(BYTE*)((char*)ext + COLL_FLAG_VACPOPOUT)=1;
    if (IsS1CollisionEnabled(board, "N:SPEEDCYLINDER")) *(BYTE*)((char*)ext + COLL_FLAG_SPEEDCYLINDER)=1;
    if (IsS1CollisionEnabled(board, "N:EXTRATIME")) *(BYTE*)((char*)ext + COLL_FLAG_EXTRATIME)=1;
    if (IsS1CollisionEnabled(board, "N:NEONPLATFORM")) *(BYTE*)((char*)ext + COLL_FLAG_NEONPLATFORM)=1;
    if (IsS1CollisionEnabled(board, "E:ZOOP")) *(BYTE*)((char*)ext + COLL_FLAG_ZOOP)=1;
    if (IsS1CollisionEnabled(board, "E:LIGHTSOFF")) *(BYTE*)((char*)ext + COLL_FLAG_LIGHTSOFF)=1;
    if (IsS1CollisionEnabled(board, "E:LIGHTSON")) *(BYTE*)((char*)ext + COLL_FLAG_LIGHTSON)=1;
    if (IsS1CollisionEnabled(board, "E:CALLHAMMER")) *(BYTE*)((char*)ext + COLL_FLAG_CALLHAMMER)=1;
    if (IsS1CollisionEnabled(board, "E:HAMMERCHASE")) *(BYTE*)((char*)ext + COLL_FLAG_HAMMERCHASE)=1;
    if (IsS1CollisionEnabled(board, "E:ALERTSAW1")) *(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW1)=1;
    if (IsS1CollisionEnabled(board, "E:ALERTSAW2")) *(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW2)=1;
    if (IsS1CollisionEnabled(board, "E:ALERTSAW3")) *(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW3)=1;
    if (IsS1CollisionEnabled(board, "E:ACTIVATESAW1")) *(BYTE*)((char*)ext + COLL_FLAG_ACTIVATESAW1)=1;
    if (IsS1CollisionEnabled(board, "E:ACTIVATESAW2")) *(BYTE*)((char*)ext + COLL_FLAG_ACTIVATESAW2)=1;
    if (IsS1CollisionEnabled(board, "E:ALERTJUDGES")) *(BYTE*)((char*)ext + COLL_FLAG_ALERTJUDGES)=1;
    if (IsS1CollisionEnabled(board, "E:SCORE")) *(BYTE*)((char*)ext + COLL_FLAG_SCORE)=1;
    if (IsS1CollisionEnabled(board, "E:BELL")) *(BYTE*)((char*)ext + COLL_FLAG_BELL)=1;
    if (IsS1CollisionEnabled(board, "E:GRAVITY")) *(BYTE*)((char*)ext + COLL_FLAG_GRAVITY)=1;
    if (IsS1CollisionEnabled(board, "N:JUMPFIRST")) *(BYTE*)((char*)ext + COLL_FLAG_JUMPFIRST)=1;
    if (IsS1CollisionEnabled(board, "N:JUMPSECOND")) *(BYTE*)((char*)ext + COLL_FLAG_JUMPSECOND)=1;
    if (IsS1CollisionEnabled(board, "E:SHRINK")) *(BYTE*)((char*)ext + COLL_FLAG_SHRINK)=1;
    if (IsS1CollisionEnabled(board, "E:GROWSOUND")) *(BYTE*)((char*)ext + COLL_FLAG_GROWSOUND)=1;
    if (IsS1CollisionEnabled(board, "E:GROW")) *(BYTE*)((char*)ext + COLL_FLAG_GROW)=1;
    if (IsS1CollisionEnabled(board, "E:DROPLIFT")) *(BYTE*)((char*)ext + COLL_FLAG_DROPLIFT)=1;
    if (IsS1CollisionEnabled(board, "E:PIPERANDOM")) *(BYTE*)((char*)ext + COLL_FLAG_PIPERANDOM)=1;
    if (IsS1CollisionEnabled(board, "E:PIPEGROW")) *(BYTE*)((char*)ext + COLL_FLAG_PIPEGROW)=1;
    if (IsS1CollisionEnabled(board, "E:PIPEBRANCH")) *(BYTE*)((char*)ext + COLL_FLAG_PIPEBRANCH)=1;
    if (IsS1CollisionEnabled(board, "E:PIPECHROME")) *(BYTE*)((char*)ext + COLL_FLAG_PIPECHROME)=1;
    if (IsS1CollisionEnabled(board, "E:LIMIT")) *(BYTE*)((char*)ext + COLL_FLAG_LIMIT)=1;
    if (IsS1CollisionEnabled(board, "E:LIMITX")) *(BYTE*)((char*)ext + COLL_FLAG_LIMITX)=1;
    if (IsS1CollisionEnabled(board, "E:LIMITZ")) *(BYTE*)((char*)ext + COLL_FLAG_LIMITZ)=1;
    if (IsS1CollisionEnabled(board, "E:LIMITPIPE1")) *(BYTE*)((char*)ext + COLL_FLAG_LIMITPIPE1)=1;
    if (IsS1CollisionEnabled(board, "E:SWALLOW")) *(BYTE*)((char*)ext + COLL_FLAG_SWALLOW)=1;
    if (IsS1CollisionEnabled(board, "E:LIMITPIPE2")) *(BYTE*)((char*)ext + COLL_FLAG_LIMITPIPE2)=1;
    if (IsS1CollisionEnabled(board, "E:BRANCH")) *(BYTE*)((char*)ext + COLL_FLAG_BRANCH)=1;
    if (IsS1CollisionEnabled(board, "E:ALERTSAW4")) *(BYTE*)((char*)ext + COLL_FLAG_ALERTSAW4)=1;
    if (IsS1CollisionEnabled(board, "N:SPINNY")) *(BYTE*)((char*)ext + COLL_FLAG_SPINNY)=1;
    if (IsS1CollisionEnabled(board, "N:SAWTEETH")) *(BYTE*)((char*)ext + COLL_FLAG_SAWTEETH)=1;
    if (IsS1CollisionEnabled(board, "N:SPINNER")) *(BYTE*)((char*)ext + COLL_FLAG_SPINNER)=1;
    if (IsS1CollisionEnabled(board, "E:LAUNCH")) *(BYTE*)((char*)ext + COLL_FLAG_LAUNCH)=1;
    if (IsS1CollisionEnabled(board, "N:SQUAREWOBBLY")) *(BYTE*)((char*)ext + COLL_FLAG_SQUAREWOBBLY)=1;
    if (IsS1CollisionEnabled(board, "N:WAVY")) *(BYTE*)((char*)ext + COLL_FLAG_WAVY)=1;
    if (IsS1CollisionEnabled(board, "N:GLASS")) *(BYTE*)((char*)ext + COLL_FLAG_GLASS)=1;
    if (IsS1CollisionEnabled(board, "N:TENBONUS1")) *(BYTE*)((char*)ext + COLL_FLAG_TENBONUS1)=1;
    if (IsS1CollisionEnabled(board, "N:TENBONUS2")) *(BYTE*)((char*)ext + COLL_FLAG_TENBONUS2)=1;
    if (IsS1CollisionEnabled(board, "E:PEGS")) *(BYTE*)((char*)ext + COLL_FLAG_PEGS)=1;
    if (IsS1CollisionEnabled(board, "E:TRAPPOP")) *(BYTE*)((char*)ext + COLL_FLAG_TRAPPOP)=1;
    if (IsS1CollisionEnabled(board, "E:NOPEGS")) *(BYTE*)((char*)ext + COLL_FLAG_NOPEGS)=1;
    if (IsS1CollisionEnabled(board, "E:HEATON")) *(BYTE*)((char*)ext + COLL_FLAG_HEATON)=1;
    if (IsS1CollisionEnabled(board, "E:HEATOFF")) *(BYTE*)((char*)ext + COLL_FLAG_HEATOFF)=1;
    if (IsS1CollisionEnabled(board, "N:BOUNCE")) *(BYTE*)((char*)ext + COLL_FLAG_BOUNCE)=1;
    if (IsS1CollisionEnabled(board, "N:ONROTATOR")) *(BYTE*)((char*)ext + COLL_FLAG_ONROTATOR)=1;
    if (IsS1CollisionEnabled(board, "N:ONGEAR")) *(BYTE*)((char*)ext + COLL_FLAG_ONGEAR)=1;
    /* Feature wiring (S1-driven, no level hardcode):
     * N:BUMPER presence => bumper-lit decay (render reads ext+UNI_BUMPER_LIT).
     * Without this FEAT_BUMPER_DECAY never sets and Beginner (native orig
     * skipped in UniversalRaceState) loses decay entirely.
     * (Dead native-Toob second half removed 2026-11-25: UNI_NATIVE_CTOR
     * is always 0. Toob's bumpers come through the file-scan like the rest.) */
    if (*(BYTE*)((char*)ext + COLL_FLAG_BUMPER))
        OrBoardFeat(board, FEAT_BUMPER_DECAY);
    /* Bumper velocity tuning (S1-driven, no level hardcode): optional S1
     * "BUMPER(max,scale)" (N: prefix also accepted) overrides the
     * defaults (base 10.0 max / 4.0 scale — the old Beginner/Toob values;
     * Master's 12.0/5.0 were file-unreachable since its file carries no
     * bumper S1s). Legacy "VELOCITY(max,scale)" still accepted, BUMPER
     * wins. Absent or malformed => defaults. Old level==14 gate removed
     * 2026-11-26. */
    *(float *)((char *)ext + UNI_BUMPER_MAXSPEED) = 10.0f;
    *(float *)((char *)ext + UNI_BUMPER_VELSCALE) = 4.0f;
    *(float *)((char *)ext + UNI_BUMPER_DECAYRATE) = 0.05f;
    {
        int nn = *(int *)((char *)ext + OFF_COLLISION_COUNT);
        char *nbase = (char *)ext + OFF_COLLISION_NAMES;
        int ii;
        float bmx = 0, bsc = 0, vmx = 0, vsc = 0, dcy = 0;
        if (nn > MAX_S1_COLLISIONS) nn = MAX_S1_COLLISIONS;
        for (ii = 0; ii < nn; ii++) {
            char *vnm = nbase + ii * S1_COLLISION_NAME_LEN;
            char *pp;
            float mx = 0, sc = 0, dv;
            int isB = 0, isD = 0;
            if (my_strnicmp(vnm, "N:BUMPER(", 9) == 0) { pp = vnm + 9; isB = 1; }
            else if (my_strnicmp(vnm, "BUMPER(", 7) == 0) { pp = vnm + 7; isB = 1; }
            else if (my_strnicmp(vnm, "N:DECAY(", 8) == 0) { pp = vnm + 8; isD = 1; }
            else if (my_strnicmp(vnm, "DECAY(", 6) == 0) { pp = vnm + 6; isD = 1; }
            else if (my_strnicmp(vnm, "N:VELOCITY(", 11) == 0) pp = vnm + 11;
            else if (my_strnicmp(vnm, "VELOCITY(", 9) == 0) pp = vnm + 9;
            else continue;
            {
                while (*pp >= '0' && *pp <= '9') { mx = mx * 10 + (*pp - '0'); pp++; }
                if (*pp == '.') { pp++; dv = 10; while (*pp >= '0' && *pp <= '9') { mx += (*pp - '0') / dv; dv *= 10; pp++; } }
                if (isD) { if (mx > 0) dcy = mx; }
                else if (*pp == ',') { pp++;
                    while (*pp >= '0' && *pp <= '9') { sc = sc * 10 + (*pp - '0'); pp++; }
                    if (*pp == '.') { pp++; dv = 10; while (*pp >= '0' && *pp <= '9') { sc += (*pp - '0') / dv; dv *= 10; pp++; } }
                    if (mx > 0 && sc > 0) {
                        if (isB) { bmx = mx; bsc = sc; }
                        else { vmx = mx; vsc = sc; }
                    }
                }
            }
        }
        if (bmx > 0 && bsc > 0) {
            *(float *)((char *)ext + UNI_BUMPER_MAXSPEED) = bmx;
            *(float *)((char *)ext + UNI_BUMPER_VELSCALE) = bsc;
        } else if (vmx > 0 && vsc > 0) {
            *(float *)((char *)ext + UNI_BUMPER_MAXSPEED) = vmx;
            *(float *)((char *)ext + UNI_BUMPER_VELSCALE) = vsc;
        }
        if (dcy > 0) {
            *(float *)((char *)ext + UNI_BUMPER_DECAYRATE) = dcy;
        }
    }
    { char dbg[96]; int cnt=0; for(int i=0;i<COLL_FLAG_COUNT;i++) if(*(BYTE*)((char*)ext+OFF_COLLISION_FLAGS+i)) cnt++; wsprintfA(dbg,"BuildCollisionFlags: %d/%d enabled",cnt,COLL_FLAG_COUNT); DebugLog(dbg); }
}

static void ScanS1AndAutoEnable(void *board, void *ext, void *meshWorld) {
    if (!board || !ext || !meshWorld) return;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(meshWorld, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    /* meshWorld+0x480 must be readable */
    DWORD objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb) return;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return;
    /* Validate AthenaList header without IsBad* */
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    int iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    if (iter <0 || iter>255) return;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter*4), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    DWORD savedIter = *(DWORD*)(objDb + 0x89C + iter*4);
    *(DWORD *)(objDb + 0x89C + iter*4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    int count = *(int *)(objDb + 0x898);
    /* Restore the iterator slot on EVERY exit — it was zeroed above. Leaving
     * it 0 corrupts native S1 iteration that runs after us (fix 2026-09-19). */
    if (count <=0 || count>8192) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    DWORD *array = *(DWORD **)(objDb + 0xCA0);
    if (!array) return;
    if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    /* Quick sanity: array should hold count pointers */
    *(DWORD *)(objDb + 0x89C + iter*4) = 1;
    int idx=0;
    // Scan ALL entries (not capped at 64) — large custom levels may have windmill late
    int scan = count;
    for (idx=0; idx<scan; idx++) {
        DWORD *obj = (DWORD *)array[idx];
        if (!obj) continue;
        if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        char *name = *(char **)obj;
        if (!name) continue;
        if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        // name is S1 ref string, e.g. "Levels\\Level3-WaterWheel" or "BRIDGE" etc.
        /* S1REF census (object audit 2026-10-24): log every S1 ref name so
         * the log holds the EXPECTED object set (compare vs CREATE census). */
        {
            char s1dbg[128];
            wsprintfA(s1dbg, "S1REF: '%.80s'", name);
            DebugLog(s1dbg);
        }
        // Phase1 full registry: every S1 prefix auto-enables its feat / ensures mesh
        /* Drawbridge-anim flag is presence-set by S1Inventory (digit suffix
         * = spinner via the kind codec, never a slot check). Deck-deck
         * only: BBRIDGE halves are native-driven via board+0x5418/0x541C
         * and must NOT arm the shared-deck feature (its pivot belongs to
         * the S1 BRIDGE deck mirror, absent here). */
        if (S1KindFor(name) == K_BRIDGE) {
            OrBoardFeat(board, FEAT_BRIDGE_ANIM);
        }
        if (my_strnicmp(name, "WATERWHEEL", 10)==0 || my_strnicmp(name, "WHEELEMBED", 10)==0 || my_strnicmp(name, "SWIRL", 5)==0 || my_strnicmp(name, "TarBubble", 9)==0 || my_strnicmp(name, "GLUEBIE", 7)==0 || my_strnicmp(name, "TIPPER", 6)==0) {
            OrBoardFeat(board, FEAT_SWIRL);
        }
        if (my_strnicmp(name, "WINDMILL", 8)==0 || my_strnicmp(name, "CHOMPER", 7)==0) {
            /* v13.26: ONLY the objects Feature_Windmill actually drives.
             * TURRET/CATAPULT/MACE/DRAWBRIDGE/TRAPDOOR were legacy Tower-family
             * lump-ins — the function reads nothing they own, and arming the
             * feat on Catapult levels fed the windmill fall-through (v13.25).
             * Load-path safety for the whole family lives in BoardMeshOrZero
             * (native-ctor check), not in this bit. */
            OrBoardFeat(board, FEAT_WINDMILL);
        }
        if (my_strnicmp(name, "WOBBLY", 6)==0 || my_strnicmp(name, "WAVY", 4)==0) {
            // Wobbly family — no feat flag but S1 presence proves level intent
        }
        /* Sky activator feat: POPCYLINDER/POPDOOR/CLOUDSCAPE presence only.
         * BONKCYLINDER is the Master class — never armed here (name decides,
         * never race). */
        if (my_strnicmp(name, "POPCYLINDER", 11)==0 || my_strnicmp(name, "POPDOOR", 7)==0 || my_strnicmp(name, "CLOUDSCAPE", 10)==0) {
            OrBoardFeat(board, FEAT_SKY_POPCYL);
        }
        if (my_strnicmp(name, "BONK", 4)==0 || my_strnicmp(name, "FAN", 3)==0 || my_strnicmp(name, "SAWBLADE", 8)==0 || my_strnicmp(name, "BELL", 4)==0 || my_strnicmp(name, "JUDGE", 5)==0 || my_strnicmp(name, "SPINNER", 7)==0 || my_strnicmp(name, "LOOPER", 6)==0 || my_strnicmp(name, "GEAR", 4)==0 || my_strnicmp(name, "PENDULUM", 8)==0 || my_strnicmp(name, "ROTATOR", 7)==0) {
            // Expert/Impossible family — handled via S1Ensure* in CreateDynamicObjects
        }
        if (my_strnicmp(name, "PILLAR", 6)==0) {
            /* Presence bit for SkySceneTails: the pillar walk runs
             * only on boards whose S1 actually has PILLAR refs. */
            OrBoardFeat(board, FEAT_SKY_PILLARS);
        }
        if (my_strnicmp(name, "CLOUDSCAPE", 10)==0) {
            S1EnsureSprite(board, ext, REND_SKY_SPRITE, "textures\\clouds.png");
            /* Presence bit for SkySceneTails: the cloudpos fill runs
             * only on boards whose S1 actually has a CLOUDSCAPE ref. */
            OrBoardFeat(board, FEAT_CLOUDSCAPE);
        }
        // Option B: every N:/E: S1 ref auto-enables its collision event for this board
        if ((name[0]=='N' || name[0]=='E') && name[1]==':') {
            AddS1CollisionToExt(board, ext, name);
        }
        /* Bare BUMPER(max,scale)/VELOCITY(max,scale)/DECAY(rate) S1
         * (no N: prefix) harvests too — the bumper-tuning knobs live in
         * the same table. */
        if (my_strnicmp(name, "VELOCITY(", 9) == 0 ||
            my_strnicmp(name, "BUMPER(", 7) == 0 ||
            my_strnicmp(name, "DECAY(", 6) == 0) {
            AddS1CollisionToExt(board, ext, name);
        }
    }
    *(DWORD*)(objDb + 0x89C + iter*4)=savedIter;
    char dbg[128];
    DWORD feat = GetBoardFeat(board);
    wsprintfA(dbg, "S1 scan: count=%d feat=0x%X", count, feat);
    DebugLog(dbg);
}

/* ── File byte-scan for N:/E: hidden in sub-meshes ──
 * Some N:/E: collision meshes live inside sub-mesh .MESHWORLD/.MESH
 * files (e.g. Level3-WaterWheel) not in the main level S1/S6.
 * User requested: scan ALL mesh/meshworld files in the level folder.
 * Generic extractor: finds N:XXX / E:XXX tokens in raw bytes and
 * AddS1CollisionToExt for this board. Dedup handled by AddS1.
 * Called once per level load, not per frame. */
static int IsCollNameChar(char c) {
    return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c==':'||c=='-'||c=='('||c==')';
}
extern int Gm_ResolveModPath(const char *inPath, char *outPath, int outSize);
static void ScanFileForCollisions(void *board, void *ext, const char *filePath) {
    if (!board || !ext || !filePath || !filePath[0]) return;
    /* Folder-first resolution (same order as loader hook): sub-mesh
     * collision scans must find Levels\<Race>\<file> copies, else
     * flags (CATAPULTBOTTOM etc.) never arm when flat file is absent. */
    char resPath[MAX_PATH];
    const char *openPath = filePath;
    if (Gm_ResolveModPath(filePath, resPath, sizeof(resPath))) openPath = resPath;
    HANDLE h = CreateFileA(openPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h==INVALID_HANDLE_VALUE && openPath != filePath) {
        h = CreateFileA(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (h==INVALID_HANDLE_VALUE) return;
    DWORD fsize = GetFileSize(h, NULL);
    if (fsize==0 || fsize==(DWORD)-1 || fsize>0x500000) { CloseHandle(h); return; }
    char *buf = (char*)HeapAlloc(GetProcessHeap(), 0, fsize);
    if (!buf) { CloseHandle(h); return; }
    DWORD br=0; if (!ReadFile(h, buf, fsize, &br, NULL) || br!=fsize) { HeapFree(GetProcessHeap(),0,buf); CloseHandle(h); return; }
    CloseHandle(h);
    int added=0;
    for (DWORD i=0; i+2 < fsize; ) {
        if ((buf[i]=='N' || buf[i]=='E') && buf[i+1]==':' && IsCollNameChar(buf[i+2])) {
            DWORD j=0;
            while (i+j < fsize && j < 31 && IsCollNameChar(buf[i+j])) j++;
            if (j>=3 && j<=31) {
                char name[32]; int k; for (k=0;k<(int)j && k<31;k++) name[k]=buf[i+k];
                name[k]='\0';
                // validate: at least N:X or E:XX and not just prefix
                if ((name[0]=='N' || name[0]=='E') && name[1]==':' && name[2]) {
                    int before = (int)*(int*)((char*)ext + OFF_COLLISION_COUNT);
                    AddS1CollisionToExt(board, ext, name);
                    int after = (int)*(int*)((char*)ext + OFF_COLLISION_COUNT);
                    if (after>before) added++;
                }
            }
            i += (j?j:1);
        } else i++;
    }
    HeapFree(GetProcessHeap(),0,buf);
    if (added) { char lg[320]; wsprintfA(lg, "FileScan: '%s' +%d N:/E:", filePath, added); DebugLog(lg); }
}

/* E:BRANCH(B) trigger-quad locator (proximity driver for boards whose
 * dispatcher touches never arrive — native-ctor fast path bypass).
 * Byte-scans the level file for the E:BRANCH(B) geom record, reads its
 * strip vrefs, resolves world verts via the live S5 array, stores the
 * AABB in ext. Runs once per level load; per-frame test is a cheap AABB. */
static void ParseBranchQuad(void *board, void *ext, void *meshWorld, const char *meshPath) {
    *(DWORD *)((char *)ext + OFF_BRANCH_QUAD_VALID) = 0;
    if (!board || !ext || !meshWorld || !meshPath || !meshPath[0]) return;
    /* No S1 gate: stock Toob carries E:BRANCH(B) as S6 geometry with no S1,
     * so an S1-derived flag would stay 0 forever. S6 presence IS the feature
     * presence — set COLL_FLAG_BRANCH when the record is found below. */
    /* resolve S5 vertex array: meshWorld+0x480 (objDb) -> +0x440 (verts) */
    DWORD objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb || IsBadReadPtr((void *)objDb, 0x444)) return;
    float *verts = *(float **)(objDb + 0x440);
    if (!verts || IsBadReadPtr(verts, 12)) return;
    /* read file (try as-is, then + .MESHWORLD) */
    char *buf = NULL; DWORD fsize = 0;
    {
        HANDLE h = CreateFileA(meshPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        char withExt[MAX_PATH];
        if (h == INVALID_HANDLE_VALUE && strlen(meshPath) + 10 < MAX_PATH) {
            strcpy(withExt, meshPath); strcat(withExt, ".MESHWORLD");
            h = CreateFileA(withExt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h == INVALID_HANDLE_VALUE) return;
        fsize = GetFileSize(h, NULL);
        if (fsize == 0 || fsize == (DWORD)-1 || fsize > 0x500000) { CloseHandle(h); return; }
        buf = (char *)HeapAlloc(GetProcessHeap(), 0, fsize);
        if (!buf) { CloseHandle(h); return; }
        DWORD br = 0;
        if (!ReadFile(h, buf, fsize, &br, NULL) || br != fsize) { HeapFree(GetProcessHeap(), 0, buf); CloseHandle(h); return; }
        CloseHandle(h);
    }
    /* scan for the E:BRANCH(B) record */
    static const char tag[] = "E:BRANCH(B)";
    DWORD i;
    int found = 0;
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
    for (i = 0; i + 12 < fsize && !found; i++) {
        int k;
        for (k = 0; k < 11; k++) if (buf[i+k] != tag[k]) break;
        if (k != 11 || buf[i+11] != 0) continue;
        /* verify namelen prefix */
        if (i < 4) continue;
        int nlen = *(int *)(buf + i - 4);
        if (nlen != 12) continue;
        DWORD q = i + 12;
        if (q + 80 > fsize) continue;
        q += 72; /* material */
        int has_tex = *(int *)(buf + q); q += 4;
        if (has_tex != 0 && has_tex != 1) continue;
        if (has_tex) {
            if (q + 4 > fsize) continue;
            int sl = *(int *)(buf + q); q += 4;
            if (sl < 1 || sl > 256 || q + (DWORD)sl > fsize) continue;
            q += sl;
        }
        if (q + 4 > fsize) continue;
        int sc = *(int *)(buf + q); q += 4;
        if (sc < 1 || sc > 8) continue;
        if (q + (DWORD)sc * 8 > fsize) continue;
        /* read strips -> verts -> AABB */
        int s, ok = 0;
        for (s = 0; s < sc; s++) {
            int tri = *(int *)(buf + q); int vref = *(int *)(buf + q + 4); q += 8;
            if (tri < 1 || tri > 10000 || vref < 0 || vref > 2000000) break;
            int v;
            for (v = 0; v < tri + 2; v++) {
                float *vp;
                if (IsBadReadPtr(verts + (vref + v) * 8, 32)) break;
                vp = verts + (vref + v) * 8;
                if (vp[0] != vp[0] || vp[1] != vp[1] || vp[2] != vp[2]) break;
                if (vp[0] > 2e6f || vp[0] < -2e6f || vp[1] > 2e6f || vp[1] < -2e6f || vp[2] > 2e6f || vp[2] < -2e6f) break;
                if (vp[0] < mn[0]) mn[0] = vp[0];
                if (vp[1] < mn[1]) mn[1] = vp[1];
                if (vp[2] < mn[2]) mn[2] = vp[2];
                if (vp[0] > mx[0]) mx[0] = vp[0];
                if (vp[1] > mx[1]) mx[1] = vp[1];
                if (vp[2] > mx[2]) mx[2] = vp[2];
                ok++;
            }
        }
        if (ok >= 3 && mx[0]-mn[0] > 1 && mx[1]-mn[1] > 1) {
            float *dmin = (float *)((char *)ext + OFF_BRANCH_QUAD_MIN);
            float *dmax = (float *)((char *)ext + OFF_BRANCH_QUAD_MAX);
            dmin[0]=mn[0]; dmin[1]=mn[1]; dmin[2]=mn[2];
            dmax[0]=mx[0]; dmax[1]=mx[1]; dmax[2]=mx[2];
            *(DWORD *)((char *)ext + OFF_BRANCH_QUAD_VALID) = 1;
            *(BYTE *)((char *)ext + COLL_FLAG_BRANCH) = 1;
            found = 1;
            { char lg[160]; wsprintfA(lg, "BRANCHQUAD min=(%d,%d,%d) max=(%d,%d,%d)",
                (int)mn[0], (int)mn[1], (int)mn[2], (int)mx[0], (int)mx[1], (int)mx[2]); ToobDiag(lg); }
        }
    }
    HeapFree(GetProcessHeap(), 0, buf);
}


/* E:ALERTSAW3 presence (S6-driven, no S1 needed): stock/custom files carry
 * saw triggers as S6 geometry without S1s (same disease as E:BRANCH(B)).
 * Sets COLL_FLAG_ALERTSAW3 when the record exists; absence leaves the
 * S1-derived flag untouched. Tag-only scan (no verts needed). */
static void ParseAlertSaw3Presence(void *board, void *ext, const char *meshPath) {
    if (!board || !ext || !meshPath || !meshPath[0]) return;
    if (*(BYTE *)((char *)ext + COLL_FLAG_ALERTSAW3)) return;
    {
        char withExt[MAX_PATH];
        HANDLE h = CreateFileA(meshPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE && strlen(meshPath) + 10 < MAX_PATH) {
            strcpy(withExt, meshPath); strcat(withExt, ".MESHWORLD");
            h = CreateFileA(withExt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h != INVALID_HANDLE_VALUE) {
            DWORD fsize = GetFileSize(h, NULL);
            if (fsize != 0 && fsize != (DWORD)-1 && fsize <= 0x500000) {
                char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, fsize);
                if (buf) {
                    DWORD br = 0;
                    if (ReadFile(h, buf, fsize, &br, NULL) && br == fsize) {
                        static const char tag[] = "E:ALERTSAW3";
                        DWORD i;
                        for (i = 0; i + 12 < fsize; i++) {
                            int k;
                            for (k = 0; k < 11; k++) if (buf[i+k] != tag[k]) break;
                            if (k == 11 && buf[i+11] == 0) {
                                *(BYTE *)((char *)ext + COLL_FLAG_ALERTSAW3) = 1;
                                { void Gm_LogSkip(const char *line); Gm_LogSkip("ALERTSAW3 presence: flag set (S6 record found)"); }
                                break;
                            }
                        }
                    }
                    HeapFree(GetProcessHeap(), 0, buf);
                }
            }
            CloseHandle(h);
        }
    }
}
/* Ball-reflect arm (native Glass slot18 tail 0x417721 replica).
 * After its Setup call (vtable+0x80), native GlassBoard walks the ball
 * list at board+0x29D4 and sets ball+0x280=1 on every ball. Ball render
 * (0x402CAE/0x402D7A) then enables the ball-reflect RS(57) pass. The
 * universal ctor never runs that tail, so universal balls keep the
 * Ball_ctor default 0 and never reflect (proven live: vanilla balls
 * +0x280=1, HB+ balls +0x280=0, gates fire with 0 in HB+).
 * Gate: ALWAYS (v39.38). The flag only opens the stencil window; the
 * quad is LESS-gated by material marks, so on levels with no
 * reflective-marked materials it can never show. N:GLASS gating was
 * wrong: levels with reflective materials but no N:GLASS (Dizzy
 * swirl disc, tagged reflect=1 in Level3-Swirl) never reflected.
 * No race/slot/content checks. Mirrors the native list walk exactly:
 * AthenaList at board+0x29D4, count at +4, array ptr at +0x40C.
 * Idempotent; also called from UniversalRenderImpl's glass delegate
 * so balls spawned after load (respawn/bad balls) are armed too. */
static void GlassBallReflectArm(void *board, void *ext) {
    BYTE *list;
    DWORD count, arr;
    DWORD i;
    (void)ext;
    if (!board) return;
    if (!BoardHasOffset(board, UNI_BALL_LIST, 4)) return;
    list = (BYTE *)board + UNI_BALL_LIST;
    if (IsBadReadPtr(list, 0x410)) return;
    count = *(DWORD *)(list + 4);
    arr = *(DWORD *)(list + 0x40C);
    if (!arr || IsBadReadPtr((void *)arr, 4)) return;
    if (count > 64) count = 64; /* native boards carry 1-2 balls; cap guards corrupt lists */
    for (i = 0; i < count; i++) {
        DWORD ball = *(DWORD *)(arr + i * 4);
        if (!ball || IsBadReadPtr((void *)ball, BALL_GLASS_REFLECT_OFS + 1)) continue;
        /* Identity check: native tail arms the BALL LIST (objects whose
         * vtable is a ball class: vt[4]=402C10). On mashup boards the
         * +0x29D4 list can hold non-ball objects (spinner repair seeds,
         * badball spawns) whose +0x280 byte is a live field of another
         * class — arming those flips their reflective draw path
         * (scene-draw item+0x861 gate reads +0x280-adjacent state via
         * the shared vtable[4] draw). Require ball identity + diag. */
        { DWORD bvt = *(DWORD *)ball;
          /* Identity = ball draw fn at vtable slot 7 (0x402C10 in all
           * ball classes incl. BadBall 4CF314/4CF3A0 — logged live:
           * player ball vt 4CF314, badballs 4CF3A0; earlier exact-vt
           * list missed them and armed nothing). */
          int isBall = (bvt && !IsBadReadPtr((void *)(bvt + 0x1C), 4) && *(DWORD *)(bvt + 0x1C) == g_moduleBase + 0x2C10);
          { static void *abBoard = NULL; static unsigned abMask = 0;
            if (abBoard != board) { abBoard = board; abMask = 0; }
            if (!(abMask & (1u << (i & 31)))) { abMask |= (1u << (i & 31));
              char ab[256];
              wsprintfA(ab, "BALLARM i=%d ball=0x%08X vt=0x%08X isBall=%d b280pre=%d b324=%d b2FCbits=0x%08X b280post=%d",
                (int)i, ball, bvt, isBall, (int)*(BYTE *)(ball + BALL_GLASS_REFLECT_OFS),
                (int)*(BYTE *)(ball + 0x324), *(DWORD *)(ball + 0x2FC),
                isBall ? 1 : (int)*(BYTE *)(ball + BALL_GLASS_REFLECT_OFS));
              Gm_LogSkip(ab); } }
          if (!isBall) continue;
        }
        *(BYTE *)((char *)(DWORD)ball + BALL_GLASS_REFLECT_OFS) = 1;
    }
}
/* Glass smasher DAT floats (native create 0x40AD80 replica at load).
 * Native S1 create for SMASHER1/2 copies the S1 DAT pos to board+0x436C
 * (+0x4378) and zeroes +0x4384/+0x438C (-90.0f/+0x4388 for smasher2) — the
 * pane render (slot-24) positions the reflective finish from these. The
 * universal S1-SMASHER mirror never fires (the native scene consumes the
 * SMASHER S1s itself via its 2 op_news), so the board kept the init zeros
 * and the finish drew degenerate at the origin: panes visible, no
 * reflection. Fill from the file S1 here (load-time, after init zeroing).
 * REND_GLASS ext offsets filled too (mirror parity). */
static void FillGlassSmasherDat(void *board, void *ext, void *meshWorld) {
    float p[3];
    if (!board || !ext || !meshWorld) return;
    /* SEPARATED: ext-only fill. gm_04 refills native pane slots right
     * before the 0x417C00 delegate (only place native reads them). */
    if (FindS1Position(meshWorld, "SMASHER1", p)) {
        if (ExtHasOffset(ext, REND_GLASS_S1_X, 12)) {
            *(float *)((char *)ext + REND_GLASS_S1_X) = p[0];
            *(float *)((char *)ext + REND_GLASS_S1_Y) = p[1];
            *(float *)((char *)ext + REND_GLASS_S1_Z) = p[2];
        }
        if (ExtHasOffset(ext, REND_GLASS_TRANSP1, 4))
            *(DWORD *)((char *)ext + REND_GLASS_TRANSP1) = 0;
        if (ExtHasOffset(ext, REND_GLASS_FLAG1, 1))
            *(char *)((char *)ext + REND_GLASS_FLAG1) = 0;
    }
    if (FindS1Position(meshWorld, "SMASHER2", p)) {
        if (ExtHasOffset(ext, REND_GLASS_S2_X, 12)) {
            *(float *)((char *)ext + REND_GLASS_S2_X) = p[0];
            *(float *)((char *)ext + REND_GLASS_S2_Y) = p[1];
            *(float *)((char *)ext + REND_GLASS_S2_Z) = p[2];
        }
        if (ExtHasOffset(ext, REND_GLASS_TRANSP2, 4))
            *(DWORD *)((char *)ext + REND_GLASS_TRANSP2) = 0xC2B40000;
        if (ExtHasOffset(ext, REND_GLASS_FLAG2, 1))
            *(char *)((char *)ext + REND_GLASS_FLAG2) = 0;
    }
}
/* Glass triggers presence (S6-driven, no S1 needed): stock Glass carries
 * N:GLASS + N:TENBONUS1/2 as S6 quads with SMASHER1/2 S1s only, so the
 * S1-derived flags stay 0 forever and the smashers never smash (same
 * disease as E:BRANCH(B)). Tag scan sets all three flags. */
static void ParseGlassPresence(void *board, void *ext, const char *meshPath) {
    if (!board || !ext || !meshPath || !meshPath[0]) return;
    if (*(BYTE *)((char *)ext + COLL_FLAG_GLASS) &&
        *(BYTE *)((char *)ext + COLL_FLAG_TENBONUS1) &&
        *(BYTE *)((char *)ext + COLL_FLAG_TENBONUS2)) return;
    {
        char withExt[MAX_PATH];
        HANDLE h = CreateFileA(meshPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE && strlen(meshPath) + 10 < MAX_PATH) {
            strcpy(withExt, meshPath); strcat(withExt, ".MESHWORLD");
            h = CreateFileA(withExt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h != INVALID_HANDLE_VALUE) {
            DWORD fsize = GetFileSize(h, NULL);
            if (fsize != 0 && fsize != (DWORD)-1 && fsize <= 0x500000) {
                char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, fsize);
                if (buf) {
                    DWORD br = 0;
                    if (ReadFile(h, buf, fsize, &br, NULL) && br == fsize) {
                        static const char t1[] = "N:TENBONUS1";
                        static const char t2[] = "N:TENBONUS2";
                        static const char tg[] = "N:GLASS";
                        DWORD i;
                        for (i = 0; i + 12 < fsize; i++) {
                            int k;
                            for (k = 0; k < 11; k++) if (buf[i+k] != t1[k]) break;
                            if (k == 11 && buf[i+11] == 0)
                                *(BYTE *)((char *)ext + COLL_FLAG_TENBONUS1) = 1;
                            for (k = 0; k < 11; k++) if (buf[i+k] != t2[k]) break;
                            if (k == 11 && buf[i+11] == 0)
                                *(BYTE *)((char *)ext + COLL_FLAG_TENBONUS2) = 1;
                            for (k = 0; k < 7; k++) if (buf[i+k] != tg[k]) break;
                            if (k == 7 && buf[i+7] == 0)
                                *(BYTE *)((char *)ext + COLL_FLAG_GLASS) = 1;
                        }
                    }
                    HeapFree(GetProcessHeap(), 0, buf);
                }
            }
            CloseHandle(h);
        }
    }
}
/* Master hammer triggers (E:CALLHAMMER/E:HAMMERCHASE) quad parser for the
 * proximity driver. Same record walk as ParseBranchQuad (S6 geom record ->
 * strips -> vrefs -> live S5 verts -> AABB). The dispatcher touch path for
 * S6 trigger volumes never arrives post-load (only the load-time initial
 * sweep dispatches), so without this the bonk popup/chase never fires and
 * the bridge never breaks. Runs once per level load; per-frame test is a
 * cheap AABB entry check. */
static void ParseOneHammerQuad(void *board, void *ext, float *verts, char *buf, DWORD fsize,
                               const char *tag, int taglen, int nlen, int occur,
                               DWORD minOff, DWORD maxOff, DWORD validBit, const char *diagTag) {
    DWORD i;
    int found = 0, seen = 0;
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
    for (i = 0; i + (DWORD)taglen + 1 < fsize && !found; i++) {
        int k;
        for (k = 0; k < taglen; k++) if (buf[i+k] != tag[k]) break;
        if (k != taglen || buf[i+taglen] != 0) continue;
        if (i < 4) continue;
        int rnlen = *(int *)(buf + i - 4);
        if (rnlen != nlen) continue;
        mn[0]=mn[1]=mn[2]=1e30f; mx[0]=mx[1]=mx[2]=-1e30f; /* per-record reset */
        DWORD q = i + (DWORD)nlen;
        if (q + 80 > fsize) continue;
        q += 72; /* material */
        int has_tex = *(int *)(buf + q); q += 4;
        if (has_tex != 0 && has_tex != 1) continue;
        if (has_tex) {
            if (q + 4 > fsize) continue;
            int sl = *(int *)(buf + q); q += 4;
            if (sl < 1 || sl > 256 || q + (DWORD)sl > fsize) continue;
            q += sl;
        }
        if (q + 4 > fsize) continue;
        int sc = *(int *)(buf + q); q += 4;
        if (sc < 1 || sc > 8) continue;
        if (q + (DWORD)sc * 8 > fsize) continue;
        int s, ok = 0;
        for (s = 0; s < sc; s++) {
            int tri = *(int *)(buf + q); int vref = *(int *)(buf + q + 4); q += 8;
            if (tri < 1 || tri > 10000 || vref < 0 || vref > 2000000) break;
            int v;
            for (v = 0; v < tri + 2; v++) {
                float *vp;
                if (IsBadReadPtr(verts + (vref + v) * 8, 32)) break;
                vp = verts + (vref + v) * 8;
                if (vp[0] != vp[0] || vp[1] != vp[1] || vp[2] != vp[2]) break;
                if (vp[0] > 2e6f || vp[0] < -2e6f || vp[1] > 2e6f || vp[1] < -2e6f || vp[2] > 2e6f || vp[2] < -2e6f) break;
                if (vp[0] < mn[0]) mn[0] = vp[0];
                if (vp[1] < mn[1]) mn[1] = vp[1];
                if (vp[2] < mn[2]) mn[2] = vp[2];
                if (vp[0] > mx[0]) mx[0] = vp[0];
                if (vp[1] > mx[1]) mx[1] = vp[1];
                if (vp[2] > mx[2]) mx[2] = vp[2];
                ok++;
            }
        }
        if (ok >= 3) {
            int dx = (mx[0]-mn[0] > 1), dy = (mx[1]-mn[1] > 1), dz = (mx[2]-mn[2] > 1);
            if (dx+dy+dz < 2) continue; /* need a real plane/volume, any orientation */
            if (seen < occur) { seen++; continue; } /* not the Nth occurrence yet */
            float *dmin = (float *)((char *)ext + minOff);
            float *dmax = (float *)((char *)ext + maxOff);
            dmin[0]=mn[0]; dmin[1]=mn[1]; dmin[2]=mn[2];
            dmax[0]=mx[0]; dmax[1]=mx[1]; dmax[2]=mx[2];
            *(DWORD *)((char *)ext + OFF_HAMMER_TRIG_VALID) |= validBit;
            *(DWORD *)((char *)ext + OFF_HAMMER_TRIG_STATE) |= validBit; /* armed */
            found = 1;
            { char lg[160]; wsprintfA(lg, "%s min=(%d,%d,%d) max=(%d,%d,%d)",
                diagTag, (int)mn[0], (int)mn[1], (int)mn[2], (int)mx[0], (int)mx[1], (int)mx[2]); ToobDiag(lg); }
        }
    }
}
static void ParseHammerQuads(void *board, void *ext, void *meshWorld, const char *meshPath) {
    *(DWORD *)((char *)ext + OFF_HAMMER_TRIG_VALID) = 0;
    *(DWORD *)((char *)ext + OFF_HAMMER_TRIG_STATE) = 0;
    if (!board || !ext || !meshWorld || !meshPath || !meshPath[0]) {
        { void Gm_LogSkip(const char *line); char hg[160];
          wsprintfA(hg, "HAMMERQUADS FAIL args board=%d ext=%d mw=%d path='%s'", board?1:0, ext?1:0, meshWorld?1:0, meshPath?meshPath:"(null)");
          Gm_LogSkip(hg); }
        return;
    }
    /* NO S1-flag gate (fixed 2026-11-26): E:CALLHAMMER/E:HAMMERCHASE live
     * as S6 quads with no S1 refs, so the S1-derived COLL flags are always
     * 0 and the old early-return starved the whole hammer chain (no popup,
     * no chase, bridge never breaks). Presence is proven per-quad below. */
    DWORD objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb || IsBadReadPtr((void *)objDb, 0x444)) { void Gm_LogSkip(const char *line); char hg[300]; wsprintfA(hg, "HAMMERQUADS FAIL objDb=0x%08X path='%s'", (unsigned)objDb, meshPath); Gm_LogSkip(hg); return; }
    float *verts = *(float **)(objDb + 0x440);
    if (!verts || IsBadReadPtr(verts, 12)) { void Gm_LogSkip(const char *line); char hg[300]; wsprintfA(hg, "HAMMERQUADS FAIL verts=0x%08X path='%s'", (unsigned)verts, meshPath); Gm_LogSkip(hg); return; }
    char *buf = NULL; DWORD fsize = 0;
    {
        HANDLE h = CreateFileA(meshPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        char withExt[MAX_PATH];
        if (h == INVALID_HANDLE_VALUE && strlen(meshPath) + 10 < MAX_PATH) {
            strcpy(withExt, meshPath); strcat(withExt, ".MESHWORLD");
            h = CreateFileA(withExt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h == INVALID_HANDLE_VALUE) { void Gm_LogSkip(const char *line); char hg[300]; wsprintfA(hg, "HAMMERQUADS FAIL open '%s' err=%d", meshPath, (int)GetLastError()); Gm_LogSkip(hg); return; }
        fsize = GetFileSize(h, NULL);
        if (fsize == 0 || fsize == (DWORD)-1 || fsize > 0x500000) { void Gm_LogSkip(const char *line); char hg[300]; wsprintfA(hg, "HAMMERQUADS FAIL size=%d '%s'", (int)fsize, meshPath); Gm_LogSkip(hg); CloseHandle(h); return; }
        buf = (char *)HeapAlloc(GetProcessHeap(), 0, fsize);
        if (!buf) { CloseHandle(h); return; }
        DWORD br = 0;
        if (!ReadFile(h, buf, fsize, &br, NULL) || br != fsize) { HeapFree(GetProcessHeap(), 0, buf); CloseHandle(h); return; }
        CloseHandle(h);
    }
    /* Unconditional: presence is proven by the byte-scan itself (S6 quads
     * have no S1 refs, so flag-gating here would skip everything). */
    ParseOneHammerQuad(board, ext, verts, buf, fsize, "E:CALLHAMMER", 12, 13, 0,
                       OFF_CALLHAMMER_MIN, OFF_CALLHAMMER_MAX, 1, "HAMMERQUAD-CALL");
    ParseOneHammerQuad(board, ext, verts, buf, fsize, "E:HAMMERCHASE", 13, 14, 0,
                       OFF_HAMMERCHASE_MIN, OFF_HAMMERCHASE_MAX, 2, "HAMMERQUAD-CHASE");
    ParseOneHammerQuad(board, ext, verts, buf, fsize, "E:HAMMERCHASE", 13, 14, 1,
                       OFF_HAMMERCHASE2_MIN, OFF_HAMMERCHASE2_MAX, 4, "HAMMERQUAD-CHASE2");
    /* Mirror presence into the dispatcher flags (S6-driven, same as
     * BRANCHQUAD/ALERTSAW3): the S1 table never carries these names. */
    { DWORD v = *(DWORD *)((char *)ext + OFF_HAMMER_TRIG_VALID);
      if (v & 1) *(BYTE *)((char *)ext + COLL_FLAG_CALLHAMMER) = 1;
      if (v & 6) *(BYTE *)((char *)ext + COLL_FLAG_HAMMERCHASE) = 1;
      { void Gm_LogSkip(const char *line); char hg[128];
        wsprintfA(hg, "HAMMERQUADS valid=0x%X callham=%d chase=%d", v,
          *(BYTE *)((char *)ext + COLL_FLAG_CALLHAMMER),
          *(BYTE *)((char *)ext + COLL_FLAG_HAMMERCHASE));
        Gm_LogSkip(hg); } }
    HeapFree(GetProcessHeap(), 0, buf);
}
/* Odd gravity zones (E:GRAVITY<TYPE>X</TYPE> volumes, any suffix) for the
 * proximity driver. Same dead-touch disease as the hammer triggers: S6
 * volume touches never arrive post-load, so gravity never flips. Parses
 * every E:GRAVITY* record (up to 16): AABB via strips + live S5, type from
 * the inline <TYPE> tag. Per-frame apply is idempotent (latching, like
 * the native touch), so no edge state needed. */
static void ParseGravityZones(void *board, void *ext, void *meshWorld, const char *meshPath) {
    *(DWORD *)((char *)ext + OFF_GRAV_ZONE_COUNT) = 0;
    if (!board || !ext || !meshWorld || !meshPath || !meshPath[0]) return;
    if (!(*(BYTE *)((char *)ext + COLL_FLAG_GRAVITY))) return;
    DWORD objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb || IsBadReadPtr((void *)objDb, 0x444)) return;
    float *verts = *(float **)(objDb + 0x440);
    if (!verts || IsBadReadPtr(verts, 12)) return;
    char *buf = NULL; DWORD fsize = 0;
    {
        HANDLE h = CreateFileA(meshPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        char withExt[MAX_PATH];
        if (h == INVALID_HANDLE_VALUE && strlen(meshPath) + 10 < MAX_PATH) {
            strcpy(withExt, meshPath); strcat(withExt, ".MESHWORLD");
            h = CreateFileA(withExt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h == INVALID_HANDLE_VALUE) return;
        fsize = GetFileSize(h, NULL);
        if (fsize == 0 || fsize == (DWORD)-1 || fsize > 0x500000) { CloseHandle(h); return; }
        buf = (char *)HeapAlloc(GetProcessHeap(), 0, fsize);
        if (!buf) { CloseHandle(h); return; }
        DWORD br = 0;
        if (!ReadFile(h, buf, fsize, &br, NULL) || br != fsize) { HeapFree(GetProcessHeap(), 0, buf); CloseHandle(h); return; }
        CloseHandle(h);
    }
    {
        static const char prefix[] = "E:GRAVITY";
        DWORD i;
        int count = 0;
        for (i = 0; i + 10 < fsize && count < 16; i++) {
            int k;
            for (k = 0; k < 9; k++) if (buf[i+k] != prefix[k]) break;
            if (k != 9) continue;
            /* record name runs to NUL (bounded, in-file); verify file nlen */
            int nl = 0;
            while (nl < 64 && i + (DWORD)nl < fsize && buf[i+nl]) nl++;
            if (nl < 10 || nl > 63 || i + (DWORD)nl >= fsize || buf[i+nl] != 0) continue;
            if (i < 4) continue;
            if (*(int *)(buf + i - 4) != nl + 1) continue;
            /* type from inline <TYPE> tag */
            int type = -1, t;
            for (t = 9; t + 8 < nl; t++) {
                if (buf[i+t]=='<' && buf[i+t+1]=='T' && buf[i+t+2]=='Y' && buf[i+t+3]=='P' &&
                    buf[i+t+4]=='E' && buf[i+t+5]=='>') {
                    char *tv = buf + i + t + 6;
                    if (tv[0]=='N') type = 0;        /* NORMAL */
                    else if (tv[0]=='X' && tv[1]=='<') type = 1;
                    else if (tv[0]=='Z' && tv[1]=='<') type = 2;
                    break;
                }
            }
            if (type < 0) continue;
            DWORD q = i + (DWORD)(nl + 1);
            if (q + 80 > fsize) continue;
            q += 72; /* material */
            int has_tex = *(int *)(buf + q); q += 4;
            if (has_tex != 0 && has_tex != 1) continue;
            if (has_tex) {
                if (q + 4 > fsize) continue;
                int sl = *(int *)(buf + q); q += 4;
                if (sl < 1 || sl > 256 || q + (DWORD)sl > fsize) continue;
                q += sl;
            }
            if (q + 4 > fsize) continue;
            int sc = *(int *)(buf + q); q += 4;
            if (sc < 1 || sc > 8) continue;
            if (q + (DWORD)sc * 8 > fsize) continue;
            float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
            int s, ok = 0, bad = 0;
            for (s = 0; s < sc && !bad; s++) {
                int tri = *(int *)(buf + q); int vref = *(int *)(buf + q + 4); q += 8;
                if (tri < 1 || tri > 10000 || vref < 0 || vref > 2000000) { bad = 1; break; }
                int v;
                for (v = 0; v < tri + 2; v++) {
                    float *vp;
                    if (IsBadReadPtr(verts + (vref + v) * 8, 32)) { bad = 1; break; }
                    vp = verts + (vref + v) * 8;
                    if (vp[0] != vp[0] || vp[1] != vp[1] || vp[2] != vp[2]) { bad = 1; break; }
                    if (vp[0] > 2e6f || vp[0] < -2e6f || vp[1] > 2e6f || vp[1] < -2e6f || vp[2] > 2e6f || vp[2] < -2e6f) { bad = 1; break; }
                    if (vp[0] < mn[0]) mn[0] = vp[0];
                    if (vp[1] < mn[1]) mn[1] = vp[1];
                    if (vp[2] < mn[2]) mn[2] = vp[2];
                    if (vp[0] > mx[0]) mx[0] = vp[0];
                    if (vp[1] > mx[1]) mx[1] = vp[1];
                    if (vp[2] > mx[2]) mx[2] = vp[2];
                    ok++;
                }
            }
            if (!bad && ok >= 3) {
                int dx = (mx[0]-mn[0] > 1), dy = (mx[1]-mn[1] > 1), dz = (mx[2]-mn[2] > 1);
                if (dx+dy+dz >= 2) {
                    char *slot = (char *)ext + OFF_GRAV_ZONES + count * 28;
                    ((float *)slot)[0]=mn[0]; ((float *)slot)[1]=mn[1]; ((float *)slot)[2]=mn[2];
                    ((float *)slot)[3]=mx[0]; ((float *)slot)[4]=mx[1]; ((float *)slot)[5]=mx[2];
                    *(int *)(slot + 24) = type;
                    count++;
                    { char lg[160]; wsprintfA(lg, "GRAVZONE t=%d min=(%d,%d,%d)",
                        type, (int)mn[0], (int)mn[1], (int)mn[2]); ToobDiag(lg); }
                }
            }
            i += (DWORD)nl; /* skip past this record */
        }
        *(DWORD *)((char *)ext + OFF_GRAV_ZONE_COUNT) = count;
    }
    HeapFree(GetProcessHeap(), 0, buf);
}
// Targeted scan: only scan mesh files actually referenced by S1 (not whole folder wildcard).
// Prevents hitch from scanning 30+ files every level load. Falls back to basePath file.
static void ScanS1ReferencedMeshesForCollisions(void *board, void *ext, void *meshWorld, const char *basePath) {
    if (!board || !ext) return;
    // Always scan the main level file itself
    if (basePath && basePath[0]) {
        ScanFileForCollisions(board, ext, basePath);
        char withExt[MAX_PATH]; strcpy(withExt, basePath);
        int l=strlen(withExt);
        if (l+10 < MAX_PATH && my_strnicmp(withExt+l-10, ".MESHWORLD", 10)!=0 && my_strnicmp(withExt+l-5, ".MESH", 5)!=0) {
            strcat(withExt, ".MESHWORLD");
            ScanFileForCollisions(board, ext, withExt);
        }
    }
    if (!meshWorld) return;
    DWORD objDb = *(DWORD *)((char *)meshWorld + 0x480);
    if (!objDb) return;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)objDb, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return;
    if (!VirtualQuery((void*)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    int iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
    if (iter <0 || iter>255) return;
    if (!VirtualQuery((void*)(objDb + 0x89C + iter*4), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    DWORD savedIter = *(DWORD*)(objDb + 0x89C + iter*4);
    *(DWORD *)(objDb + 0x89C + iter*4) = 0;
    if (!VirtualQuery((void*)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    int count = *(int *)(objDb + 0x898);
    if (count <=0 || count>8192) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    if (!VirtualQuery((void*)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    DWORD *array = *(DWORD **)(objDb + 0xCA0);
    if (!array || !VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) { *(DWORD*)(objDb + 0x89C + iter*4)=savedIter; return; }
    *(DWORD *)(objDb + 0x89C + iter*4) = 1;
    for (int idx=0; idx<count; idx++) {
        DWORD *obj = (DWORD *)array[idx];
        if (!obj || !VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        char *name = *(char **)obj;
        if (!name || !VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) continue;
        // Heuristic: S1 strings that look like file paths (contain slash or known prefix) and not N:/E: themselves
        if (name[0]=='N' && name[1]==':') continue;
        if (name[0]=='E' && name[1]==':') continue;
        int isPath = 0;
        /* Bounded slash scan: S1 names are game-parsed but file-swapped custom
         * levels are the mod's whole use case — never walk past 512 bytes
         * looking for NUL (fix 2026-09-19). */
        for (char *p=name, *e=name+512; p<e && *p; p++) if (*p=='\\' || *p=='/') { isPath=1; break; }
        if (!isPath) {
            if (my_strnicmp(name, "Levels\\", 7)==0) isPath=1;
            if (my_strnicmp(name, "Meshes\\", 7)==0) isPath=1;
            if (my_strnicmp(name, "levels\\", 7)==0) isPath=1;
        }
        if (!isPath) {
            /* Bare S1 names own sub-mesh files carrying N:/E: tokens (vanilla mains
             * contain zero Levels\\ path strings). Fall back to the known owner file. */
            static const char *s_subMeshFallback =
                "CATAPULT\0Levels\\Level4-Catapult\0" "MACE\0Levels\\Level4-Mace\0" "DRAWBRIDGE\0Levels\\Level4-Drawbridge\0" "WINDMILL\0Levels\\Level4-Windmill\0"
                "TRAPDOOR\0Levels\\Level4-Trapdoor1\0" "TURRET\0Levels\\Level4-Turret\0" "CHOMPER\0Meshes\\Chomper\0" "TIPPER\0Levels\\Level3-Tipper\0"
                "GLUEBIE\0Levels\\Level3-Gluebie\0" "SWIRL\0Levels\\Level3-Swirl\0" "WATERWHEEL\0Levels\\Level3-WaterWheel\0" "WHEELEMBED\0Levels\\Level3-WaterWheel\0"
                "SAWBRIDGE\0Levels\\Level2-Bridge\0" "SAW\0Levels\\Level8-Saw\0" "BBRIDGE\0Levels\\Level10-Bridge1\0" "SPINNY\0Levels\\Level8-Spinny\0"
                "SAW\0Levels\\Level8-Saw\0" "FALLOUT\0Levels\\Level8-Fallout\0" "BLOCKDAWG\0Levels\\Level8-BlockDawg1\0" "LIFTER\0Levels\\LevelUp-Lifter\0"
                "DROPPER\0Levels\\LevelUp-Lifter\0" "SPEEDCYLINDER\0Levels\\LevelUp-SpeedCylinder\0" "TIMEBUTTON\0Levels\\LevelUp-Button\0" "NEONPLATFORM\0Levels\\LevelDark-NeonPlatform\0"
                "DFLOOR\0Levels\\LevelDark-DFloor1\0" "TRODE\0Levels\\LevelDark-Trode\0" "POPCYLINDER\0Levels\\Level9-PopCylinder1\0" "BONKCYLINDER\0Levels\\Level9-PopCylinder1\0"
                "CLOUDSCAPE\0Levels\\Level9-PopCylinder1\0" "WOBBLY\0Levels\\Level7-Wobbly1\0" "WAVY\0Levels\\Level7-Wavy1\0" "LOOPER\0Levels\\LevelImpossible-Looper\0"
                "GEAR\0Levels\\LevelImpossible-Gear\0" "BIGGEAR\0Levels\\LevelImpossible-BigGear\0" "ROTATOR\0Levels\\LevelImpossible-Rotator\0" "PENDULUM\0Levels\\LevelImpossible-Pendulum\0"
                "BONK\0Levels\\Level2-Bridge\0" "FAN\0Levels\\Level2-Bridge\0" "BELL\0Levels\\Level2-Bridge\0" "JUDGE\0Levels\\Level2-Bridge\0";
            for (const char *f = s_subMeshFallback; *f; ) {
                int pl = strlen(name) < strlen(f) ? strlen(name) : strlen(f);
                (void)pl;
                size_t pn = 0; while (f[pn]) pn++;
                if (my_strnicmp(name, f, pn) == 0) {
                    const char *mp = f + pn + 1;
                    ScanFileForCollisions(board, ext, mp);
                    { char me[MAX_PATH]; strcpy(me, mp); strcat(me, ".MESHWORLD");
                      ScanFileForCollisions(board, ext, me); }
                    break;
                }
                f += pn + 1; { size_t ml = strlen(f); f += ml + 1; }
            }
            /* TRAPDOOR S1s load Levels\Level4-Trapdoor1/2 (both carry the
             * N:TRAPDOOR trigger plate the Tower version needs). By name,
             * any file, any slot — a TRAPDOOR S1 is the Tower version,
             * so its plates come with it. */
            if (my_strnicmp(name, "TRAPDOOR", 8) == 0) {
                ScanFileForCollisions(board, ext, "Levels\\Level4-Trapdoor1");
                ScanFileForCollisions(board, ext, "Levels\\Level4-Trapdoor1.MESHWORLD");
                ScanFileForCollisions(board, ext, "Levels\\Level4-Trapdoor2");
                ScanFileForCollisions(board, ext, "Levels\\Level4-Trapdoor2.MESHWORLD");
            }
            continue;
        }
        // name is like "Levels\\Level3-WaterWheel" or "Meshes\\Chomper" etc. Scan that file.
        char tryPath[MAX_PATH];
        // If name already contains "levels\", use as-is; else prepend "levels\"
        if (my_strnicmp(name, "levels\\", 7)==0 || my_strnicmp(name, "levels/", 7)==0) {
            /* Bounded: a hostile/hand-made S1 name longer than MAX_PATH must
             * truncate, not smash the stack (fix 2026-09-19). */
            my_strncpy(tryPath, name, MAX_PATH);
        } else {
            // S1 refs are already PascalCase ("Levels\\...", "Meshes\\...") matching disk.
            // Do NOT lowercase: ext4/Wine is case-sensitive. Use name as-is.
            if (0) {
                strcpy(tryPath, "levels\\");
                strcat(tryPath, name+7);
            } else if (0) {
                strcpy(tryPath, "meshes\\");
                strcat(tryPath, name+7);
            } else {
                my_strncpy(tryPath, name, MAX_PATH);
            }
        }
        ScanFileForCollisions(board, ext, tryPath);
        // also try with .MESHWORLD extension if no dot (length-guarded: tryPath
        // may now be truncated to MAX_PATH-1, so appending must not overflow)
        if (!strchr(tryPath, '.') && strlen(tryPath)+10 < MAX_PATH) {
            char withExt2[MAX_PATH]; strcpy(withExt2, tryPath); strcat(withExt2, ".MESHWORLD");
            ScanFileForCollisions(board, ext, withExt2);
            strcpy(withExt2, tryPath); strcat(withExt2, ".MESH");
            ScanFileForCollisions(board, ext, withExt2);
        }
        *(DWORD *)(objDb + 0x89C + iter*4) = idx+1;
    }
    *(DWORD *)(objDb + 0x89C + iter*4)=savedIter; // restore
}

/* DEPRECATED: wildcard folder sweep — replaced by ScanS1ReferencedMeshesForCollisions (targeted)
 * Kept as #if 0 to avoid future hitch; do not re-enable without profiling.
 */
#if 0
static void ScanLevelFolderForCollisions(void *board, void *ext, const char *basePath) {
    if (!board || !ext || !basePath || !basePath[0]) return;
    // extract dir from basePath (up to last slash)
    char dir[MAX_PATH]=""; const char *last=NULL; for (const char *q=basePath; *q; q++) if (*q=='\\' || *q=='/') last=q;
    if (last) { int len=(int)(last - basePath)+1; if (len>=MAX_PATH) len=MAX_PATH-1; strncpy(dir, basePath, len); dir[len]='\0'; }
    else { strcpy(dir, "levels\\"); }
    // also ensure dir ends with slash
    int dlen=strlen(dir); if (dlen && dir[dlen-1]!='\\' && dir[dlen-1]!='/') { if (dlen+1<MAX_PATH){dir[dlen]='\\';dir[dlen+1]='\0';} }
    // helper to scan wildcard in a given dir
    const char *pats[4]={"*.MESHWORLD","*.MESH","*.meshworld","*.mesh"};
    char globalDir[MAX_PATH]="levels\\";
    // scan requested dir
    for (int pi=0; pi<4; pi++) {
        char pat[MAX_PATH]; strcpy(pat, dir); strcat(pat, pats[pi]);
        WIN32_FIND_DATAA fd; HANDLE fh=FindFirstFileA(pat, &fd);
        if (fh==INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.cFileName[0]=='.') continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char full[MAX_PATH]; strcpy(full, dir); strcat(full, fd.cFileName);
            ScanFileForCollisions(board, ext, full);
        } while (FindNextFileA(fh, &fd));
        FindClose(fh);
    }
    // also scan global levels\ — always (secret objects + shared sub-meshes live there)
    if (my_stricmp(dir, globalDir)!=0) /* also scan global Levels folder for shared sub-meshes + secret objects */ {
        for (int pi=0; pi<4; pi++) {
            char pat[MAX_PATH]; strcpy(pat, globalDir); strcat(pat, pats[pi]);
            WIN32_FIND_DATAA fd; HANDLE fh=FindFirstFileA(pat, &fd);
            if (fh==INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.cFileName[0]=='.') continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                char full[MAX_PATH]; strcpy(full, globalDir); strcat(full, fd.cFileName);
                ScanFileForCollisions(board, ext, full);
            } while (FindNextFileA(fh, &fd));
            FindClose(fh);
        }
    }
    // also explicitly scan the basePath file itself (covers bare-name resolves without slash)
    {
        char tryPath[MAX_PATH]; strcpy(tryPath, basePath);
        ScanFileForCollisions(board, ext, tryPath);
        // try with extension
        int tlen=strlen(tryPath);
        if (tlen+10 < MAX_PATH && my_strnicmp(tryPath+tlen-10, ".MESHWORLD", 10)!=0 && my_strnicmp(tryPath+tlen-5, ".MESH", 5)!=0) {
            strcat(tryPath, ".MESHWORLD");
            ScanFileForCollisions(board, ext, tryPath);
        }
    }
    char lg2[96]; int cnt=*(int*)((char*)ext + OFF_COLLISION_COUNT);
    wsprintfA(lg2, "FolderScan done dir='%s' total N:/E:=%d", dir, cnt); DebugLog(lg2);
}
#endif // 0 — ScanLevelFolderForCollisions deprecated
