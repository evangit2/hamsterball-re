/* Chapter 8 - UniversalConstructor + hooks + DebugLog + vtable patches + PatchThread + DllMain (LevelFeatures.c lines 6105-6930) */
/* Chapter-9 pennants (lf_09_pennants.c, included after this file). */
void Pennant_PostSetup(void *board, void *ext, int raceIndex);
static void InstallFlagRenderHook(void);
static void S1Inventory(void *board, void *ext);
void Gm_LogSkip(const char *line); /* gm_11: game-dir global_mod.log "[created] ..." lines */
/* Cross-chapter DETACH restores (defined in their own chapters). */
void RestoreBoardCtorHooks(void);
void RestoreAllocSizes(void);
void RestoreFlagRenderHook(void);
static void *Gm_EnsureDynamic(void *board, void *ext, void *meshWorld);
static void Gm_WriteSummary(void *board, void *ext);
static void Gm_CabDiag(void *ext); /* gm_11 v39.3 */
static void UniversalConstructor(void *board, int raceIndex) {
    void* ext = EnsureBoardExt(board);
    char buf[256];
    wsprintfA(buf, "UniversalConstructor called: board=%p raceIndex=%d", board, raceIndex);
    DebugLog(buf);
    if (!board || raceIndex < 1 || raceIndex > 15) {
        DebugLog("UniversalConstructor: invalid params");
        return;
    }
    if (!g_operatorNew || !g_LevelMeshWorldCtor || !g_LevelRenderCtor ||
        !g_LevelInitScene) {
        DebugLog("UniversalConstructor: function pointers not resolved");
        return;
    }

    LoadRaceFiles();
    /* Dynamic override (Option 2): decider publishes "race.<n>.pathhash"
     * (FNV-1a of canonical path) on HamsterBus + matching entry in
     * race_override.txt. Hash-gated, so stale notes are ignored. */
    char ovrPathBuf[MAX_PATH];
    const char *ovrPath = NULL;
    {
        extern hbus_t *g_bus;
        if (g_bus) {
            char lname[48]; float fv = 0.0f;
            wsprintfA(lname, "race.%d.pathhash", raceIndex);
            if (hbus_get(g_bus, lname, &fv)) {
                unsigned pub;
                memcpy(&pub, &fv, 4);
                if (pub && Gm_LoadRaceOverride(raceIndex, pub, ovrPathBuf, sizeof(ovrPathBuf))) {
                    char ol[700];
                    wsprintfA(ol, "[raceovr] race=%d override -> '%s' (hash match)", raceIndex, ovrPathBuf);
                    Gm_LogSkip(ol);
                    ovrPath = ovrPathBuf;
                } else {
                    char ol[700];
                    wsprintfA(ol, "[raceovr] race=%d hash published, no matching note (ignored)", raceIndex);
                    Gm_LogSkip(ol);
                }
            }
        }
    }
    /* RaceFiles.txt overrides everything: Race 1..15 -> file. Then LevelData, then g_meshPaths.
     * Bare names like "LoopyRace" resolve to "levels\\LoopyRace\\LoopyRace" if that
     * subfolder file exists, otherwise fallback to "levels\\LoopyRace". */
    const char *rawPath = NULL;
    if (ovrPath) rawPath = ovrPath;
    else {
        if (raceIndex>=1 && raceIndex<=15 && g_raceFiles[raceIndex][0]) rawPath = g_raceFiles[raceIndex];
        if (!rawPath || !*rawPath) rawPath = g_levelData[raceIndex].meshPath;
        if (!rawPath || !*rawPath) rawPath = g_meshPaths[raceIndex];
    }
    if (!rawPath) return;
    char resolved[MAX_PATH]; ResolveRacePath(resolved, rawPath);
    Gm_FallbackVanilla(raceIndex, resolved);
    const char *meshPath = resolved;
    {
        char dbg2[600]; wsprintfA(dbg2, "UniversalConstructor meshPath race=%d raw='%s' resolved='%s'", raceIndex, rawPath, meshPath);
        DebugLog(dbg2);
    }
    /* Content identity (file, never slot): powers all per-file decisions. */
    g_loadingContentId = ContentIdFromPath(resolved);
    if (ext) *(int *)((char *)ext + UNI_CONTENT_FILE) = g_loadingContentId;

    /* Extract level dir for texture/sound/sub-mesh fallback.
     * e.g. "levels\\MyLevel\\MyLevel" -> "levels\\MyLevel\\"
     *      "levels\\level1" -> "levels\\" (no extra dir, fallback is just levels\\) */
    {
        const char *lastSlash = strrchr(resolved, '\\');
        const char *lastSlash2 = strrchr(resolved, '/');
        if (lastSlash2 && (!lastSlash || lastSlash2 > lastSlash)) lastSlash = lastSlash2;
        if (lastSlash) {
            int dirLen = (int)(lastSlash - resolved) + 1; // include slash
            if (dirLen >= MAX_PATH) dirLen = MAX_PATH - 1;
            strncpy(g_levelDir, resolved, dirLen);
            g_levelDir[dirLen] = '\0';
        } else {
            g_levelDir[0] = '\0';
        }
        char dbg3[320]; wsprintfA(dbg3, "g_levelDir set to '%s'", g_levelDir);
        DebugLog(dbg3);
        /* Chapter 12 master UI: arm music override + refresh all slots
         * (menu tables + per-folder LevelFeatures.txt, picks up edits live). */
        { const char *tn = (board && !IsBadReadPtr((char *)board + 0x4344, 4))
              ? *(const char **)((char *)board + 0x4344) : NULL;
          if (!tn || IsBadReadPtr((void *)tn, 1)) tn = g_levelData[raceIndex].musicName;
          Ui_OnLevelDir(g_levelDir, tn); }
        Ui_RefreshAll();
    }

    /* Tower mesh-reuse note (audit 2026-10-24): INERT right now — Tower
     * is back on replication (no NATIVE_CTOR flag), so this never fires.
     * Kept + stepmarks kept: if Tower ever returns to the fast path,
     * calling MeshWorldCtor on an already-parsed level4 spins re-reading
     * the file (game parser not re-entrant for level4) — reuse instead. */

    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app || IsBadReadPtr((void *)app, 0x200)) return;
    void *gfx = *(void **)((char *)app + 0x174);
    if (!gfx) return;

    /* Step 1: MeshWorld. Native-ctor fast-path boards (custom scenes) may
     * already carry a native-built meshWorld — REUSE it (calling the ctor
     * twice hangs on Tower's level4 and double-frees elsewhere). */
    void *meshMem = NULL;
    void *meshWorld = NULL;
    {
        void *preExt = GetBoardExt(board);
        if (preExt && *(int *)((char *)preExt + UNI_NATIVE_CTOR)) {
            void *nativeMW = *(void **)((char *)board + BOARD_MESHWORLD);
            MEMORY_BASIC_INFORMATION mwbi;
            if (nativeMW && VirtualQuery(nativeMW, &mwbi, sizeof(mwbi)) &&
                mwbi.State == MEM_COMMIT)
                meshWorld = nativeMW;
        }
    }
    DebugLog("STEPMARK MeshWorld calling");
    if (!meshWorld) {
        meshMem = g_operatorNew(0x10D0);
        if (!meshMem) return;
        meshWorld = g_LevelMeshWorldCtor(meshMem, gfx, meshPath);
        *(DWORD *)((char *)board + BOARD_MESHWORLD) = (DWORD)meshWorld;
    }
    { char mwdbg[128]; wsprintfA(mwdbg, "STEPMARK MeshWorld done: meshWorld=0x%08X", (DWORD)meshWorld); DebugLog(mwdbg); }

    /* Step 1b: Extension heap allocation (Option B) — S1-driven. */
    {
        void* ext2 = EnsureBoardExt(board);
        (void)ext2;
        // S1 scan now that meshWorld exists — auto-enables feats for file-swapped levels
        if (ext && meshWorld) ScanS1AndAutoEnable(board, ext, meshWorld);
        // Targeted scan: only S1-referenced sub-meshes + main file (not wildcard whole folder)
        if (ext) ScanS1ReferencedMeshesForCollisions(board, ext, meshWorld, meshPath);
        // Build per-board cached collision flags (once, not per-collision)
        if (ext) BuildCollisionFlags(board, ext);
        /* E:BRANCH(B) trigger quad for the proximity driver (needs flags) */
        if (ext) ParseBranchQuad(board, ext, meshWorld, meshPath);
        /* E:ALERTSAW3 presence (S6-driven pipe-saw flag, no S1 needed) */
        if (ext) ParseAlertSaw3Presence(board, ext, meshPath);
        /* Global Mod: grow the cabinet now that S1 counts are known.
         * Gm_EnsureDynamic may REALLOC ext — refresh local + map. */
        if (ext && meshWorld) {
            void *grown = Gm_EnsureDynamic(board, ext, meshWorld);
            if (grown && grown != ext) {
                ext = grown;
                *(DWORD *)((char *)board + BOARD_MESHWORLD) = (DWORD)meshWorld;
            }
        }
        /* Glass triggers (S6-driven N:GLASS + N:TENBONUS1/2, no S1s) */
        if (ext) ParseGlassPresence(board, ext, meshPath);
        /* Glass smasher DAT floats (native create replica — the S1
         * SMASHER mirror never fires, so the pane finish drew at origin). */
        if (ext && meshWorld) FillGlassSmasherDat(board, ext, meshWorld);
        /* Master hammer triggers (E:CALLHAMMER/E:HAMMERCHASE) for the proximity driver */
        if (ext) ParseHammerQuads(board, ext, meshWorld, meshPath);
        /* ParseGravityZones is DORMANT (v13.34): the E:GRAVITY touch path
         * works, so no proximity driver is needed; the per-frame driver
         * only multiplied native calls. Kept for custom files if the touch
         * path ever proves unreliable on some level. */
        DebugLog("STEPMARK S1 scans done");
    }

    /* Step 2: RenderObj (Tower reuses its native meshWorld above; render +
     * init + setup still run — they operate on the reused native mesh). */
    void *renderMem = g_operatorNew(0x10D0);
    void *renderObj = NULL;
    if (renderMem) {
        renderObj = g_LevelRenderCtor(renderMem, meshWorld);
    }
    *(DWORD *)((char *)board + BOARD_RENDEROBJ) = (DWORD)renderObj;
    DebugLog("STEPMARK RenderObj done");

    /* Step 3: InitScene. */
    g_LevelInitScene(board);
    DebugLog("STEPMARK InitScene done");

    /* Step 4: Config-driven features (BEFORE Board_Setup)
     * The original game loads sub-meshes (bridge, tipper, etc.) in the
     * board ctor, BEFORE Board_Setup runs. Board_Setup calls
     * Scene_CreateDynamicObjects -> vtable[33] which reads these mesh
     * pointers. If we load them after Board_Setup, vtable[33] sees NULL
     * pointers and the dynamic objects get no mesh. */
    UniversalPostSetup(board);
    DebugLog("UniversalPostSetup done");

    /* Diagnostic: verify mesh pointers survived post-setup.
     * UNI_BONK_STORE (0x8620) and UNI_SAW2_OBJ (0x862C) are generic mesh
     * slots — they hold different objects per level (Tipper for Dizzy,
     * Bridge for Intermediate/Expert, Spinny for Toob, etc.) */
    {
        DWORD mesh0x8620 = *(DWORD *)((char *)ext + UNI_BONK_STORE);
        DWORD mesh0x862C = *(DWORD *)((char *)ext + UNI_SAW2_OBJ);
        char dbg[256];
        wsprintfA(dbg, "Pre-Board_Setup mesh check: [0x8620]=0x%08X [0x862C]=0x%08X", mesh0x8620, mesh0x862C);
        DebugLog(dbg);
    }

    /* S1 inventory BEFORE setup: one walk of the loaded object database,
     * recording which LFL-mirrorable kinds are present. Presence (not
     * slot, not per-name dispatch) drives all tipper/bridge routing —
     * create runs inside Board_Setup, so this must precede it. */
    S1Inventory(board, ext);

    /* Step 5: Board_Setup via vtable[0x80] */
    DWORD vtable = *(DWORD *)board;
    if (vtable && !IsBadReadPtr((void *)vtable, 0x84)) {
        void (__thiscall *boardSetup)(void *) = *(void (__thiscall **)(void *))((char *)vtable + 0x80);
        if (boardSetup) {
            DebugLog("Calling Board_Setup (vtable+0x80)...");
            boardSetup(board);
            DebugLog("Board_Setup done");
            /* Row 19: canonical bonk slot hunt. Native Master Setup zeroes
             * board+0x540C after vtable33 create on universal boards (Expert
             * setup doesn't). Re-fill from the create-time save so the
             * hammer driver/dispatcher read the true bonk obj. Logged to
             * prove the wipe point: exit-zero + restore-fires = wiped
             * inside Setup; exit-nonzero = wiped later. */
            { int setupSlot = BoardHasOffset(board, 0x540C, 4) ? *(int *)((char *)board + 0x540C) : 0xDEAD;
              void *rExt = GetBoardExt(board);
              void *saved = (rExt && !IsBadReadPtr((char *)rExt + UNI_BONK_SAVE, 4)) ? *(void **)((char *)rExt + UNI_BONK_SAVE) : NULL;
              { char sl[256]; wsprintfA(sl, "SETUP exit bonk540C=0x%08X save=0x%08X board=0x%08X vt=0x%08X m18=0x%08X m1c=0x%08X", setupSlot, (DWORD)saved, (DWORD)board, IsBadReadPtr(board, 4) ? 0 : *(DWORD *)board, BoardHasOffset(board, 0x5418, 4) ? *(DWORD *)((char *)board + 0x5418) : 0, BoardHasOffset(board, 0x541C, 4) ? *(DWORD *)((char *)board + 0x541C) : 0); Gm_LogSkip(sl); }
              if (!setupSlot && saved && !IsBadReadPtr(saved, 0x1100) && BoardHasOffset(board, 0x540C, 4)) {
                  *(void **)((char *)board + 0x540C) = saved;
                  { char rl[128]; wsprintfA(rl, "BONKSLOT restore board=0x%08X obj=0x%08X", (DWORD)board, (DWORD)saved); Gm_LogSkip(rl); }
              } }
            /* Global Mod: true drawer totals (creates ran inside Setup). */
            { void *sumExt = GetBoardExt(board);
              if (sumExt) { Gm_WriteSummary(board, sumExt); Gm_CabDiag(sumExt); } }
            /* Spinner lists repair (crash 0001:00038A4B): board+4380/+4798
             * are live AthenaLists whenever spinners exist (native driver
             * reads them via 40A020). Mashup creates (SAW/SAW2/WINDMILL
             * board mirrors) can stomp the headers after the lazy init.
             * Validate here post-Setup; if stomped, re-init + reseed from
             * the ext spinner lists (every spinner appends there too). */
            if (board && ext && (GetBoardFeat(board) & FEAT_EXPERT_LISTS) && !IsBadReadPtr(board, 0x4C00)) {
                static const DWORD spOffs[2] = {0x4380, 0x4798};
                static const DWORD spExt[2] = {UNI_LIST_1, UNI_LIST_2};
                int spi;
                for (spi = 0; spi < 2; spi++) {
                    BYTE *lst = (BYTE *)board + spOffs[spi];
                    DWORD lvt = *(DWORD *)lst;
                    int lcnt = *(int *)(lst + 4);
                    DWORD litems = *(DWORD *)(lst + 0x40C);
                    int valid = (lvt == g_moduleBase + 0xD875C) && lcnt >= 0 && lcnt <= 64 &&
                        (lcnt == 0 || (litems && !IsBadReadPtr((void *)litems, (unsigned)lcnt * 4)));
                    char sd1[256];
                    wsprintfA(sd1, "SPINLIST off=0x%X vt=0x%08X cnt=%d items=0x%08X valid=%d", spOffs[spi], lvt, lcnt, litems, valid);
                    Gm_LogSkip(sd1);
                    if (!valid && g_AthenaListInit && g_AthenaListAppend) {
                        BYTE *src = (BYTE *)ext + spExt[spi];
                        int scnt = *(int *)(src + 4);
                        DWORD sitems = *(DWORD *)(src + 0x40C);
                        int si, sadded = 0;
                        g_AthenaListInit(lst, 0);
                        if (sitems && scnt > 0 && scnt <= 64 && !IsBadReadPtr((void *)sitems, (unsigned)scnt * 4)) {
                            for (si = 0; si < scnt; si++) {
                                DWORD so = *(DWORD *)(sitems + si * 4);
                                if (so && !IsBadReadPtr((void *)so, 4)) { g_AthenaListAppend(lst, (int)so); sadded++; }
                            }
                        }
                        { char sd2[192]; wsprintfA(sd2, "SPINLIST REPAIRED off=0x%X reseeded=%d (srcCnt=%d)", spOffs[spi], sadded, scnt); Gm_LogSkip(sd2); }
                    }
                }
            }
            if (board && !IsBadReadPtr(board, 0x4C00)) {
                {
                    BYTE *ol = (BYTE *)board + UNI_OBJ_LIST;
                    int ocnt = *(int *)(ol + 4);
                    DWORD oarr = *(DWORD *)(ol + 0x40C);
                    int oi;
                    if (oarr && ocnt > 0 && ocnt <= 512 && !IsBadReadPtr((void *)oarr, (unsigned)ocnt * 4)) {
                        for (oi = 0; oi < ocnt; oi++) {
                            DWORD om = *(DWORD *)(oarr + oi * 4);
                            if (om && !IsBadReadPtr((void *)om, 4) && *(DWORD *)om == g_moduleBase + 0xD51E0) {
                                char sm[256];
                                wsprintfA(sm, "SPINHUNT member obj=0x%08X board10D0=0x%08X f8=0x%08X fc=%d b1114=%d b110D=%d b110C=%d",
                                    om,
                                    IsBadReadPtr((char *)om + 0x10D0, 4) ? 0xDEAD : *(DWORD *)((char *)om + 0x10D0),
                                    IsBadReadPtr((char *)om + 0x10F8, 4) ? 0xDEAD : *(DWORD *)((char *)om + 0x10F8),
                                    IsBadReadPtr((char *)om + 0x10FC, 4) ? -9999 : *(int *)((char *)om + 0x10FC),
                                    IsBadReadPtr((char *)om + 0x1114, 1) ? -1 : *(BYTE *)((char *)om + 0x1114),
                                    IsBadReadPtr((char *)om + 0x110D, 1) ? -1 : *(BYTE *)((char *)om + 0x110D),
                                    IsBadReadPtr((char *)om + 0x110C, 1) ? -1 : *(BYTE *)((char *)om + 0x110C));
                                Gm_LogSkip(sm);
                            }
                        }
                    }
                }
            }
            /* Step 6d: Sky tails (PILLAR hooks + CLOUDSCAPE pos). Runs on
             * every board: SkySceneTails walks the S1 list and only acts
             * on PILLAR-prefixed refs, so files without pillars are a
             * cheap guarded no-op. (Old content==13 gate removed
             * 2026-11-25.) Pre-Setup hooks get wiped by Setup's +0x4394
             * re-init (native setup does the same). */
            if (ext) SkySceneTails(board, ext);
            /* Step 6e-glass: re-fill smasher DAT after Setup. Board_Setup's
             * scene-init (0x41C5B0) runs BEFORE create and the native scene
             * consumes SMASHER S1s itself, so the create-time mirrors in
             * gm_05 (and FillGlassSmasherDat pre-Setup) get wiped/never
             * stick: on-box log shows [glass] REND p1=0,0,z (X/Y zeroed by
             * Setup, Z surviving) — pane 1's tenbonus then checks
             * BoardHasOffset(+0x436C) against a zeroed slot and the
             * TENBONUS1 handler's position gate fails silently (clink
             * only, no flag/score). Re-fill here, post-Setup, exactly
             * like Step 6e's master-UI re-apply. */
            if (ext && meshWorld) FillGlassSmasherDat(board, ext, meshWorld);
            /* Step 6e-glass2: ball-reflect arm (native Glass slot18 tail
             * 0x417721 replica). Balls exist by now (spawned in Setup);
             * arm every ball on board+0x29D4 under the N:GLASS gate. */
            if (ext) GlassBallReflectArm(board, ext);
            /* Step 6e: master-UI re-apply. Proven live (rig mem-read):
             * Setup heap-duplicates the title/boardname and rewrites 0x1508
             * from the slot stock, wiping the ctor-time Ui_ApplyRace writes
             * (live board showed pink + heap title after Setup). Re-apply
             * here so Display Name / times / level color survive Setup. */
            Ui_ApplyRace(board, raceIndex);
        }
    }

    /* Step 6: TarBubble S1 feeds — fully universal, zero race/slot gates.
     /* Tarbubble feed (ext only, generic): the S1 inventory walk below
      * appends every TarBubble S1 to the ext list (UNI_TARBUBBLE_LIST) on
      * replicated boards, whose manual update cannot run the native spawn.
      * Native-built boards are NOT fed (their native update already spawns;
      * feeding both would double-spawn). No native board lists are touched:
      * native consumers are dead code on universal builds. An empty scan
      * still gets an ext dummy so replica walkers never see an empty list. */
     {
         DWORD bvtable = *(DWORD *)board;
         int extFeed = (ext && !*(int *)((char *)ext + UNI_NATIVE_CTOR));
         (void)bvtable;
        {
            int scanCount = 0;
            DWORD meshWorldPtr = *(DWORD *)((char *)board + BOARD_MESHWORLD);
            if (meshWorldPtr && !IsBadReadPtr((void *)meshWorldPtr, 0x500) &&
                g_AthenaListAppend && g_AthenaListGetIterator && g_AthenaListGetSize) {
                DWORD objDb = *(DWORD *)(meshWorldPtr + 0x480);
                if (objDb && !IsBadReadPtr((void *)objDb, 0x20)) {
                    int iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
                    if (iter >= 0) {
                        *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
                        int count = *(int *)(objDb + 0x898);
                        if (count > 0 && count <= 8192) {
                            DWORD *array = *(DWORD **)(objDb + 0xCA0);
                            if (array && !IsBadReadPtr((void *)array, count * 4)) {
                                *(DWORD *)(objDb + 0x89C + iter * 4) = 1;
                                int idx = 0;
                                while (idx < count) {
                                    DWORD *obj = (DWORD *)array[idx];
                                    if (obj && !IsBadReadPtr((void *)obj, 4)) {
                                        char *name = *(char **)obj;
                                        if (name && !IsBadReadPtr(name, 9)) {
                                            if (my_strnicmp(name, "TarBubble", 9) == 0) {
                                                if (extFeed) {
                                                    g_AthenaListAppend(
                                                        (void *)((char *)ext + UNI_TARBUBBLE_LIST),
                                                        (int)obj);
                                                }
                                                scanCount++;
                                            }
                                        }
                                    }
                                    idx++;
                                    *(DWORD *)(objDb + 0x89C + iter * 4) = idx;
                                }
                            }
                        }
                        *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
                    }
                }
            }
            /* No TarBubbles (custom file): dummy entries so FUN_0044fa90
             * reads harmless zeros instead of *(NULL+4). Same layout it
             * reads: +0x00 name ptr, +0x04/0x08/0x0C float X/Y/Z. */
            if (scanCount == 0 && g_AthenaListAppend && g_operatorNew) {
                if (extFeed) {
                    DWORD *edummy = (DWORD *)g_operatorNew(0x10);
                    if (edummy) {
                        memset(edummy, 0, 0x10);
                        static char extDummyName[] = "TarBubble";
                        edummy[0] = (DWORD)extDummyName;
                        g_AthenaListAppend(
                            (void *)((char *)ext + UNI_TARBUBBLE_LIST),
                            (int)edummy);
                        DebugLog("TarBubble scan: empty, added ext dummy entry");
                    }
                }
            }
        }
    }

    /* Step 6b: PENNANT* collection (see lf_09_pennants.c). */
    Pennant_PostSetup(board, ext, raceIndex);

    /* Step 6c: Neon glow followers (see lf_10_neon.c) — S3-gap gated. */
    Neon_PostSetup(board, ext, raceIndex, meshPath);
}

/* S1 inventory: one walk of the loaded MESHWORLD object database at load,
 * recording which LFL-mirrorable kinds are present. Presence (not slot,
 * not per-name dispatch) drives all tipper/bridge routing. S6 hook point
 * reserved (not needed: S1 covers every tipper/bridge ref). */
static void S1Inventory(void *board, void *ext) {
    int mask = 0;
    if (board && ext && !IsBadReadPtr(board, 0x900) && g_AthenaListGetIterator) {
        DWORD meshWorldPtr = *(DWORD *)((char *)board + BOARD_MESHWORLD);
        if (meshWorldPtr && !IsBadReadPtr((void *)meshWorldPtr, 0x500)) {
            DWORD objDb = *(DWORD *)(meshWorldPtr + 0x480);
            if (objDb && !IsBadReadPtr((void *)objDb, 0x20)) {
                int iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
                if (iter >= 0) {
                    *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
                    int count = *(int *)(objDb + 0x898);
                    if (count > 0 && count <= 8192) {
                        DWORD *array = *(DWORD **)(objDb + 0xCA0);
                        if (array && !IsBadReadPtr((void *)array, count * 4)) {
                            *(DWORD *)(objDb + 0x89C + iter * 4) = 1;
                            int idx = 0;
                            while (idx < count) {
                                DWORD *obj = (DWORD *)array[idx];
                                if (obj && !IsBadReadPtr((void *)obj, 4)) {
                                    char *name = *(char **)obj;
                                    if (name && !IsBadReadPtr(name, 8)) {
                                        int k = S1KindFor(name);
                                        if (k == 1) mask |= S1P_TIPPER;
                                        else if (k == 2) mask |= S1P_BRIDGE;
                                        else if (k == 3) mask |= S1P_BRIDGESPIN;
                                        else if (k == 4) mask |= S1P_BBRIDGE;
                                    }
                                }
                                idx++;
                                *(DWORD *)(objDb + 0x89C + iter * 4) = idx;
                            }
                        }
                    }
                    *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
                }
            }
        }
        *(int *)((char *)ext + UNI_S1_PRESENT) = mask;
        /* FEAT bits are owned by the mirrors + postscan registry (ground
         * truth = the S1 that needs them). Inventory sets no FEATs: e.g.
         * BBRIDGE presence must NOT arm the drawbridge-deck feature. */
    }
}

/* Must be non-static for asm reference */
void __cdecl UniversalConstructorLogic(void *board, int raceIndex) {
    UniversalConstructor(board, raceIndex);
}

__attribute__((naked)) static void Hook_UniversalConstructor(void) {
    __asm__ __volatile__(
        "pushl %%ebp\n\t"
        "movl  %%esp, %%ebp\n\t"
        "pushl %%edx\n\t"
        "pushl %%ecx\n\t"

        "movl  0x08(%%esi), %%eax\n\t"
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"

        "call  _UniversalConstructorLogic\n\t"
        "addl  $8, %%esp\n\t"

        "popl  %%ecx\n\t"
        "popl  %%edx\n\t"
        "popl  %%ebp\n\t"

        "jmpl  *_g_ctorTrampoline\n\t"
        :: : "eax", "memory"
    );
}

/* Must be non-static for asm reference */
unsigned char *g_ctorTrampoline = NULL;

static void InstallUniversalConstructorHook(void) {
    DWORD targetAddr = g_moduleBase + 0x000273E0;
    unsigned char *orig = (unsigned char *)targetAddr;

    if (orig[0] != 0xFF || orig[1] != 0x52 || orig[2] != 0x48 ||
        orig[3] != 0x8B || orig[4] != 0x4E || orig[5] != 0x04) return;

    g_ctorTrampoline = VirtualAlloc(NULL, 16,
                        MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_ctorTrampoline) return;

    g_ctorTrampoline[0] = 0x8B;  /* MOV ECX, [ESI+4] */
    g_ctorTrampoline[1] = 0x4E;
    g_ctorTrampoline[2] = 0x04;
    g_ctorTrampoline[3] = 0xE9;  /* JMP back to original+6 */
    *(DWORD *)(g_ctorTrampoline + 4) = (targetAddr + 6) - ((DWORD)g_ctorTrampoline + 8);

    DWORD oldProtect;
    VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect);
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)&Hook_UniversalConstructor - (targetAddr + 5);
    orig[5] = 0x90;
    VirtualProtect(orig, 6, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 6);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Allocation size patch
 * ═══════════════════════════════════════════════════════════════════════════ */

static const DWORD g_allocPatchRVAs[15] __attribute__((unused)) = {
    0x00027109, 0x00027136, 0x00027167, 0x00027198, 0x000271C9,
    0x000271FA, 0x0002722B, 0x0002725C, 0x0002728D, 0x000272BE,
    0x000272EF, 0x00027320, 0x00027351, 0x0002737B, 0x000273A5,
};

static void PatchAllocSizes(void) {
    /* Option B: board stays vanilla-sized; union lives in extension heap at board+EXT_PTR.
     * We no longer patch the 15 PUSH sites to UNION_SIZE (0xAB00). Leave them vanilla. */
    DebugLog("PatchAllocSizes: skipped (vanilla board size, ext heap used)");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Install collision hook
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Hook Tournament_AdvanceRace (0x00427080) to free ext on level unload */
/* Non-static: referenced from naked asm below (_g_advanceTrampoline). */
unsigned char* g_advanceTrampoline = NULL;
static void (__thiscall *g_origAdvanceRace)(void *, DWORD);
/* Live ECX (this) stashed by the naked Hook so Logic can invoke the original
 * exactly once with the caller's ECX (single-execution fix 2026-09-18).
 * Non-static: referenced from naked asm above (_g_savedAdvanceECX). */
DWORD g_savedAdvanceECX = 0;
/* Naked ECX-preserving wrapper: 0x427080 is __thiscall with one stack arg.
 * Logic runs the original EXACTLY ONCE via the trampoline using the stashed
 * ECX (single-execution fix 2026-09-18: an earlier revision both called the
 * original inside Logic AND jumped to the trampoline here, running
 * AdvanceRace twice per transition). */
__attribute__((naked)) static void Hook_AdvanceRace(void) {
    __asm__ __volatile__(
        "movl %%ecx, _g_savedAdvanceECX\n\t" /* stash this for Logic */
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl 12(%%esp)\n\t"   /* a1 (ret + 2 pushes above it) */
        "call  _Hook_AdvanceRaceLogic\n\t"
        "addl  $4, %%esp\n\t"
        "popl  %%edx\n\t"
        "popl  %%ecx\n\t"
        "ret   $4\n\t"   /* orig already ran inside Logic; clean a1 */
        :: : "eax", "memory"
    );
}

void __cdecl Hook_AdvanceRaceLogic(DWORD a1) { /* non-static + cdecl: referenced from naked asm above */
    /* Free the outgoing board's ext *before* the call and sweep stales
     * *after* the call. Covers both reuse and free cases.
     * App pointer is at absolute 0x005341E0 (RVA 0x1341E0 from g_moduleBase).
     * NOTE: App+0x178 is ASSUMED to be the current board (binary: AdvanceRace
     * never reads +0x178; App_Ctor treats 0x174-0x184 as zeroed device
     * slots). Only free when the pointer actually owns an ext — a device
     * pointer never matches a map key, so a mistap degrades to sweep-lazy
     * instead of a wrong free. */
    void* curBoard = NULL;
    DWORD appPtrAddr = g_moduleBase ? g_moduleBase + 0x1341E0 : 0x005341E0;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((void*)appPtrAddr, &mbi, sizeof(mbi)) && mbi.State==MEM_COMMIT) {
        DWORD app = *(DWORD*)appPtrAddr;
        if (app && VirtualQuery((void*)app, &mbi, sizeof(mbi)) && mbi.State==MEM_COMMIT) {
            /* App+0x178 is the current board (VirtualQuery above guards the read). */
            curBoard = *(void**)((char*)app + 0x178);
        }
    }
    if (curBoard && GetBoardExt(curBoard)) {
        FreeBoardExt(curBoard);
    }
    /* Chapter 12: drop stale music override; next race arms its own. */
    Ui_ClearMusic();
    if (g_origAdvanceRace) g_origAdvanceRace((void*)g_savedAdvanceECX, a1);
    /* Re-read the CURRENT board after the transition: the fresh board's ext
     * was just created by its ctor. The sweep below must never clear it. */
    void *newBoard = NULL;
    if (VirtualQuery((void*)appPtrAddr, &mbi, sizeof(mbi)) && mbi.State==MEM_COMMIT) {
        DWORD app2 = *(DWORD*)appPtrAddr;
        if (app2 && VirtualQuery((void*)app2, &mbi, sizeof(mbi)) && mbi.State==MEM_COMMIT) {
            newBoard = *(void**)((char*)app2 + 0x178);
        }
    }
    int j;
    for (j=0;j<MAX_EXT_MAP;j++) if (g_extMap[j].ext) {
        void* b = g_extMap[j].board;
        if (b && b == newBoard) continue;
        /* Fix 2026-10-20: the old HeapValidate(GetProcessHeap(),0,b) branch
         * is systematically wrong — game boards are not allocated on the
         * process default heap, so it returns FALSE for LIVE race boards
         * (proven: SweepClear hv=0 on the just-constructed Beginner board,
         * emptying the map on every load and killing all ext-gated dispatch
         * incl. the bumper bounce). A board page that is still committed may
         * be live, reused, or stale-freed; the ctor's FreeBoardExt+Ensure
         * already handles address reuse, so only reclaim truly-dead pages. */
        { MEMORY_BASIC_INFORMATION mb2;
          if (!b || !VirtualQuery(b, &mb2, sizeof(mb2)) || mb2.State!=MEM_COMMIT) {
              Gm_FreeDynamic(g_extMap[j].ext); /* v39 cabinet (ext dies here) */
              HeapFree(GetProcessHeap(),0,g_extMap[j].ext);
              g_extMap[j].ext=NULL; g_extMap[j].extSize=0; g_extMap[j].feat=0; g_extMap[j].board=NULL;
          }
        }
    }
}
static void InstallExtFreeHook(void) {
    DWORD targetAddr = g_moduleBase + 0x00027080;
    unsigned char* orig = (unsigned char*)targetAddr;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State!=MEM_COMMIT) return;
    if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return;
    // RVA 0x27080 prologue varies by build (dump shows 3C AE FD FF at 0x26480 file-off, not 55 8B EC)
    // Don't gate on exact bytes — log and continue
    if (orig[0]!=0x55 || orig[1]!=0x8B || orig[2]!=0xEC) {
        char dbg[64]; wsprintfA(dbg, "InstallExtFreeHook: prologue %02X %02X %02X (continuing)", orig[0], orig[1], orig[2]);
        DebugLog(dbg);
    }
    g_advanceTrampoline = VirtualAlloc(NULL, 32, MEM_COMMIT|MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_advanceTrampoline) return;
    memcpy(g_advanceTrampoline, orig, 6);
    g_advanceTrampoline[6]=0xE9;
    *(DWORD*)(g_advanceTrampoline+7) = (targetAddr+6) - ((DWORD)g_advanceTrampoline+11);
    g_origAdvanceRace = (void (__thiscall *)(void *, DWORD))g_advanceTrampoline;
    DWORD oldProtect;
    VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect);
    orig[0]=0xE9;
    *(DWORD*)(orig+1) = (DWORD)Hook_AdvanceRace - (targetAddr+5);
    orig[5]=0x90;
    VirtualProtect(orig,6, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 6);
    DebugLog("InstallExtFreeHook: hooked Tournament_AdvanceRace");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Catapult fling hook (0x438179: call Ball_SetVec3AtOffset in the slot-11
 * release block). Both native profiles converge here; the stub swaps the
 * native dir for the per-instance CATAPULT(up,fwd) vector (default
 * Tower (12,-12)). Verify-or-skip: 50 E8 A2 A8 FC FF.
 * Stub stack math (after pushfl+pushal): 4(%esp)=saved ESI (the catapult,
 * thiscall this at 0x438179), 36(%esp)= pushed dir ptr. Was 24(%esp) =
 * saved ECX (ball physics body) -> vec-table miss, native Tower vector ran.
 * ═══════════════════════════════════════════════════════════════════════════ */
static unsigned char *g_catFlingTramp __attribute__((used)) = NULL;
void CatapultFlingOverride(void *obj, float *dir); /* gm_00_core.c */
__attribute__((naked)) static void Hook_CatapultFling(void) {
    __asm__ volatile (
        "pushfl\n\t"
        "pushal\n\t"
        "movl 4(%esp), %eax\n\t"
        "movl 36(%esp), %edx\n\t"
        "pushl %edx\n\t"
        "pushl %eax\n\t"
        "call _CatapultFlingOverride\n\t"
        "addl $8, %esp\n\t"
        "popal\n\t"
        "popfl\n\t"
        "movl _g_catFlingTramp, %eax\n\t"
        "jmpl *%eax\n\t"
    );
}
static void InstallCatapultFlingHook(void) {
    DWORD targetAddr = g_moduleBase + 0x00038179;
    unsigned char *orig = (unsigned char *)targetAddr;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return;
    /* Verify: push %eax (0x438178) + call 0x402A20 (0x438179). Skip silently
     * on mismatch (native fallback: +0x1100 profile still set at create). */
    if (orig[-1] != 0x50 || orig[0] != 0xE8 || orig[1] != 0xA2 || orig[2] != 0xA8 ||
        orig[3] != 0xFC || orig[4] != 0xFF) {
        DebugLog("CATFLING hook skipped (bytes mismatch)"); Gm_LogSkip("CATFLING hook skipped (bytes mismatch)");
        return;
    }
    g_catFlingTramp = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_catFlingTramp) return;
    /* Trampoline = call Ball_SetVec3AtOffset + jmp back. The copied E8's
     * rel32 is relative to 0x438179 — recompute it for the trampoline
     * address (copying it verbatim jumps into the wild: Master crash). */
    g_catFlingTramp[0] = 0xE8;
    *(DWORD *)(g_catFlingTramp + 1) = (g_moduleBase + 0x00002A20) - ((DWORD)g_catFlingTramp + 5);
    g_catFlingTramp[5] = 0xE9;
    *(DWORD *)(g_catFlingTramp + 6) = (targetAddr + 5) - ((DWORD)g_catFlingTramp + 10);
    DWORD oldProtect;
    VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)Hook_CatapultFling - (targetAddr + 5);
    VirtualProtect(orig, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 5);
    Gm_LogSkip("CATFLING hook installed");
}

static void InstallHook(void) {
    /* DEPRECATED: SEH trampoline on DispatchCollisionEvents (0x40C5D0) caused
     * stack/exception chain corruption (skill: Manual trampoline detour hooks
     * on SEH functions crash). UniversalDispatchCollision via vtable[29]
     * now solely handles collisions and calls the original directly.
     * Keep trampoline disabled — just set g_OriginalDispatch to the raw
     * function address. */
    g_OriginalDispatch = (DispatchCollisionEvents_t)(g_moduleBase + RVA_DispatchCollisionEvents);
    DebugLog("InstallHook: SEH trampoline disabled, vtable[29] handles collisions");
    (void)g_trampoline;
}

/* BASS proxy exports handled by bass.def - DLL forwarding to bass_real.dll */

/* ═══════════════════════════════════════════════════════════════════════════
 * File fallback hook — if game can't find texture/sound/mesh in its
 * default folder, retry in g_levelDir (the folder containing the main
 * MESHWORLD for this race). Covers:
 *   textures\\foo.png      -> g_levelDir\\foo.png
 *   levels\\Level3-Water  -> g_levelDir\\Level3-Water  (+ .MESHWORLD/.MESH)
 *   sounds\\foo.ogg       -> g_levelDir\\foo.ogg
 * Implemented as IAT patch on kernel32!CreateFileA/W so every file open
 * (D3DX, BASS, MESHWORLD) is covered without per-callsite hooks.
 * ═══════════════════════════════════════════════════════════════════════════ */

static HANDLE (WINAPI *g_origCreateFileA)(LPCSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE) = NULL;
static HANDLE (WINAPI *g_origCreateFileW)(LPCWSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE) = NULL;
static volatile LONG g_inFileHookFallback = 0;


/* Startup-preload fallback: Levels\<RaceFolder>\<file> when the flat
 * Levels\<file> open misses. The App ctor preloads meshworlds by flat
 * path (Levels\Level4-Trapdoor1 -> Level4-Trapdoor1.meshworld) BEFORE
 * any board exists (g_levelDir still empty), so the flat miss is final
 * and pops COULD NOT LOAD. Race-folder names are user-visible titles,
 * matched case-insensitively; file must exist in that folder. */
static const char *const g_raceFolders[] = {
    "Warm-Up", "Beginner", "Intermediate", "Dizzy", "Tower", "Up", "Neon",
    "Expert", "Odd", "Toob", "Wobbly", "Glass", "Sky", "Master", "Impossible"
};
static HANDLE (WINAPI *g_origCreateFileA_early)(LPCSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE);
/* NOTE: defined before Hook_CreateFileA; g_origCreateFileA is set at
 * install. Exists-check goes through the ORIGINAL (recursion through the
 * hook would re-enter with guard=1 and work, but orig is direct). */
static int Gm_FileExistsA(const char *path) {
    HANDLE h;
    if (g_origCreateFileA_early)
        h = g_origCreateFileA_early(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    else
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}
/* Try Levels\<folder>\<base>[.MESHWORLD] for each race folder. Returns
 * 1 and fills trial on hit. base = file name incl. extension as opened
 * (caller appends .MESHWORLD variant separately). */
static int Gm_TryRaceFolder(LPCSTR lpFileName, char *trial, int trialSize) {
    const char *ext = strrchr(lpFileName, '.');
    const char *slash = strrchr(lpFileName, '\\');
    const char *slash2 = strrchr(lpFileName, '/');
    if (slash2 && (!slash || slash2 > slash)) slash = slash2;
    const char *base = slash ? slash + 1 : lpFileName;
    if (!base || !*base) return 0;
    /* Only meshworld-shaped opens: Levels\... with/without extension.
     * (Textures/sounds keep their existing g_levelDir fallback.) */
    if (my_strnicmp(lpFileName, "Levels\\", 7) != 0 &&
        my_strnicmp(lpFileName, "Levels/", 7) != 0 &&
        my_strnicmp(lpFileName, "levels\\", 7) != 0 &&
        my_strnicmp(lpFileName, "levels/", 7) != 0) return 0;
    if (my_strnicmp(base, "lfdebug", 7)==0 || my_strnicmp(base, "LevelFeatures", 13)==0 ||
        my_strnicmp(base, "RaceFiles", 9)==0) return 0;
    Gm_LogSkip("RaceFolderFallback: searching (miss logged next if none hit)"); 
    {
        int fi;
        for (fi = 0; fi < 15; fi++) {
            const char *folder = g_raceFolders[fi];
            int need = 7 + (int)strlen(folder) + 1 + (int)strlen(base) + 1;
            if (need >= trialSize) continue;
            wsprintfA(trial, "Levels\\%s\\%s", folder, base);
            if (!Gm_FileExistsA(trial)) { wsprintfA(trial, "levels\\%s\\%s", folder, base); }
            if (Gm_FileExistsA(trial)) return 1;
            if (!ext) {
                /* loader appends .meshworld itself; also try explicit */
                if (need + 10 < trialSize) {
                    char trial2[MAX_PATH];
                    wsprintfA(trial2, "Levels\\%s\\%s.MESHWORLD", folder, base);
                    if (!Gm_FileExistsA(trial2)) { wsprintfA(trial2, "levels\\%s\\%s.MESHWORLD", folder, base); }
                    if (Gm_FileExistsA(trial2)) { strcpy(trial, trial2); return 1; }
                }
            }
        }
    }
    return 0;
}


/* Resolve a Levels\ path for MOD-side opens (ScanFileForCollisions etc.
 * use CreateFileA directly, bypassing the loader hook). Order matches
 * the loader hook: current race folder, flat, all folders. Returns 1
 * and fills outPath (without forcing extension; caller appends). */
int Gm_ResolveMeshworldPath(const char *inPath, char *outPath, int outSize);
int Gm_ResolveModPath(const char *inPath, char *outPath, int outSize) {
    char buf[MAX_PATH];
    if (!inPath || !Gm_ResolveMeshworldPath(inPath, buf, sizeof(buf))) {
        if (inPath && (int)strlen(inPath) < outSize) strcpy(outPath, inPath);
        return 0;
    }
    if ((int)strlen(buf) >= outSize) return 0;
    strcpy(outPath, buf);
    return 1;
}

static HANDLE WINAPI Hook_CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    if (InterlockedExchange(&g_inFileHookFallback, 1) != 0) {
        return g_origCreateFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }
    /* Chapter 12 master-UI overrides (before stock open):
     * - music\music.mo3 -> current race folder Music.mo3 (in-race only)
     * - tourney-<slot>.png -> that slot folder's copy (menu + race) */
    if (lpFileName && lpFileName[0]) {
        char uiTrial[MAX_PATH];
        int hit = Ui_TryMusic(lpFileName, uiTrial) || Ui_TryMenuPng(lpFileName, uiTrial);
        if (hit) {
            HANDLE hu = g_origCreateFileA(uiTrial, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
            if (hu != INVALID_HANDLE_VALUE) {
                char dbgU[1024]; wsprintfA(dbgU, "UiOverride: '%s' -> '%s' (OK)", lpFileName, uiTrial);
                DebugLog(dbgU);
                InterlockedExchange(&g_inFileHookFallback, 0);
                return hu;
            }
        }
    }
    HANDLE h = g_origCreateFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (h != INVALID_HANDLE_VALUE) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    DWORD err = GetLastError();
    if (!lpFileName) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    /* Startup-preload fallback (before any board/g_levelDir): retry under
     * Levels\<RaceFolder>\. Covers COULD NOT LOAD at App ctor. */
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
        char rfTrial[MAX_PATH];
        if (Gm_TryRaceFolder(lpFileName, rfTrial, sizeof(rfTrial))) {
            HANDLE hr = g_origCreateFileA(rfTrial, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
            if (hr != INVALID_HANDLE_VALUE) {
                char dbgR[1024]; wsprintfA(dbgR, "RaceFolderFallback: '%s' -> '%s' (OK)", lpFileName, rfTrial);
                Gm_LogSkip(dbgR);
                InterlockedExchange(&g_inFileHookFallback, 0);
                return hr;
            }
        }
    }
    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    if (!g_levelDir[0]) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    const char *ext = strrchr(lpFileName, '.');
    const char *slash = strrchr(lpFileName, '\\');
    const char *slash2 = strrchr(lpFileName, '/');
    if (slash2 && (!slash || slash2 > slash)) slash = slash2;
    const char *base = slash ? slash + 1 : lpFileName;
    if (!base || !*base) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    char trial[MAX_PATH];
    int dirLen = strlen(g_levelDir);
    int baseLen = strlen(base);
    if (dirLen + baseLen >= MAX_PATH) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    strcpy(trial, g_levelDir);
    strcat(trial, base);
    if (my_stricmp(trial, lpFileName) == 0) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    if (my_strnicmp(base, "lfdebug", 7)==0 || my_strnicmp(base, "LevelFeatures", 13)==0 || my_strnicmp(base, "RaceFiles", 9)==0) {
        InterlockedExchange(&g_inFileHookFallback, 0);
        return h;
    }
    HANDLE h2 = g_origCreateFileA(trial, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (h2 != INVALID_HANDLE_VALUE) {
        char dbg[1024]; wsprintfA(dbg, "Fallback: '%s' -> '%s' (OK)", lpFileName, trial);
        DebugLog(dbg);
        InterlockedExchange(&g_inFileHookFallback, 0);
        return h2;
    }
    if (!ext) {
        if (dirLen + baseLen + 10 >= MAX_PATH) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
        strcpy(trial, g_levelDir);
        strcat(trial, base);
        strcat(trial, ".MESHWORLD");
        HANDLE h3 = g_origCreateFileA(trial, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
        if (h3 != INVALID_HANDLE_VALUE) {
            char dbg2[1024]; wsprintfA(dbg2, "Fallback (+.MESHWORLD): '%s' -> '%s' (OK)", lpFileName, trial);
            DebugLog(dbg2);
            InterlockedExchange(&g_inFileHookFallback, 0);
            return h3;
        }
    }
    InterlockedExchange(&g_inFileHookFallback, 0);
    return h;
}

static HANDLE WINAPI Hook_CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    if (InterlockedExchange(&g_inFileHookFallback, 1) != 0) return g_origCreateFileW(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    /* Chapter 12 UI overrides (wide path -> ANSI for matching). */
    if (lpFileName) {
        char ansi0[MAX_PATH]; WideCharToMultiByte(CP_ACP, 0, lpFileName, -1, ansi0, MAX_PATH, NULL, NULL);
        ansi0[MAX_PATH-1] = 0;
        {
            char uiTrial[MAX_PATH];
            int hit = Ui_TryMusic(ansi0, uiTrial) || Ui_TryMenuPng(ansi0, uiTrial);
            if (hit) {
                WCHAR trialW0[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, uiTrial, -1, trialW0, MAX_PATH);
                trialW0[MAX_PATH-1] = 0;
                {
                    HANDLE hu = g_origCreateFileW(trialW0, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
                    if (hu != INVALID_HANDLE_VALUE) {
                        char dbgU[640]; wsprintfA(dbgU, "UiOverrideW: '%s' -> '%s' (OK)", ansi0, uiTrial);
                        DebugLog(dbgU);
                        InterlockedExchange(&g_inFileHookFallback, 0);
                        return hu;
                    }
                }
            }
        }
    }
    HANDLE h = g_origCreateFileW(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (h != INVALID_HANDLE_VALUE) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    DWORD err = GetLastError();
    if (!lpFileName) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
        /* Race-folder fallback (wide variant): ANSI match, then reopen wide. */
        char ansiR[MAX_PATH]; WideCharToMultiByte(CP_ACP, 0, lpFileName, -1, ansiR, MAX_PATH, NULL, NULL);
        ansiR[MAX_PATH-1] = 0;
        char rfTrial[MAX_PATH];
        if (Gm_TryRaceFolder(ansiR, rfTrial, sizeof(rfTrial))) {
            WCHAR rfTrialW[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, rfTrial, -1, rfTrialW, MAX_PATH);
            rfTrialW[MAX_PATH-1] = 0;
            HANDLE hr = g_origCreateFileW(rfTrialW, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
            if (hr != INVALID_HANDLE_VALUE) {
                char dbgR[640]; wsprintfA(dbgR, "RaceFolderFallbackW: '%s' -> '%s' (OK)", ansiR, rfTrial);
                Gm_LogSkip(dbgR);
                InterlockedExchange(&g_inFileHookFallback, 0);
                return hr;
            }
        }
    }
    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    if (!g_levelDir[0]) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    char ansi[MAX_PATH]; WideCharToMultiByte(CP_ACP, 0, lpFileName, -1, ansi, MAX_PATH, NULL, NULL);
    ansi[MAX_PATH-1] = 0; /* truncation never leaves unterminated (menu-stage file storm) */
    const char *slash = strrchr(ansi, '\\');
    const char *slash2 = strrchr(ansi, '/');
    if (slash2 && (!slash || slash2 > slash)) slash = slash2;
    const char *base = slash ? slash + 1 : ansi;
    if (!base || !*base) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    char trialAnsi[MAX_PATH];
    int dirLen = strlen(g_levelDir);
    int baseLen = strlen(base);
    if (dirLen + baseLen >= MAX_PATH) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    strcpy(trialAnsi, g_levelDir);
    strcat(trialAnsi, base);
    if (my_stricmp(trialAnsi, ansi)==0) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    if (my_strnicmp(base, "lfdebug", 7)==0) { InterlockedExchange(&g_inFileHookFallback, 0); return h; }
    WCHAR trialW[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, trialAnsi, -1, trialW, MAX_PATH);
    trialW[MAX_PATH-1] = 0; /* truncation never leaves unterminated */
    HANDLE h2 = g_origCreateFileW(trialW, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (h2 != INVALID_HANDLE_VALUE) {
        char dbg[640]; wsprintfA(dbg, "FallbackW: '%s' -> '%s' (OK)", ansi, trialAnsi);
        DebugLog(dbg);
        InterlockedExchange(&g_inFileHookFallback, 0);
        return h2;
    }
    InterlockedExchange(&g_inFileHookFallback, 0);
    return h;
}

static void InstallFileFallbackHook(void) {
    if (g_origCreateFileA) return; // already installed
    HMODULE exe = GetModuleHandleA(NULL);
    if (!exe) exe = (HMODULE)g_moduleBase;
    if (!exe || IsBadReadPtr(exe, 0x100)) return;
    PIMAGE_DOS_HEADER dos = (PIMAGE_DOS_HEADER)exe;
    if (dos->e_magic != 0x5A4D) return;
    PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)((char*)exe + dos->e_lfanew);
    if (IsBadReadPtr(nt, sizeof(IMAGE_NT_HEADERS))) return;
    if (nt->Signature != 0x00004550) return;
    DWORD importRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRVA) return;
    PIMAGE_IMPORT_DESCRIPTOR imp = (PIMAGE_IMPORT_DESCRIPTOR)((char*)exe + importRVA);
    for (; imp->Name; imp++) {
        char *dllName = (char*)exe + imp->Name;
        if (!dllName || IsBadReadPtr(dllName, 8)) continue;
        if (my_stricmp(dllName, "KERNEL32.dll") != 0 && my_stricmp(dllName, "kernel32.dll") != 0) continue;
        PIMAGE_THUNK_DATA thunk = (PIMAGE_THUNK_DATA)((char*)exe + imp->FirstThunk);
        PIMAGE_THUNK_DATA origThunk = (PIMAGE_THUNK_DATA)((char*)exe + imp->OriginalFirstThunk);
        int useOrig = (imp->OriginalFirstThunk != 0);
        for (; thunk->u1.Function; thunk++, origThunk++) {
            PIMAGE_THUNK_DATA nameThunk = useOrig ? origThunk : thunk;
            if (IMAGE_SNAP_BY_ORDINAL(nameThunk->u1.Ordinal)) continue;
            PIMAGE_IMPORT_BY_NAME byName = (PIMAGE_IMPORT_BY_NAME)((char*)exe + nameThunk->u1.AddressOfData);
            if (IsBadReadPtr(byName, 4)) continue;
            char *funcName = (char*)byName->Name;
            if (!funcName || IsBadReadPtr(funcName, 4)) continue;
            DWORD oldProtect;
            if (strcmp(funcName, "CreateFileA")==0) {
                g_origCreateFileA = (void*)thunk->u1.Function;
                if (!g_origCreateFileA_early) g_origCreateFileA_early = g_origCreateFileA;
                VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                thunk->u1.Function = (DWORD)Hook_CreateFileA;
                VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
                Gm_LogSkip("InstallFileFallbackHook: CreateFileA hooked");
            } else if (strcmp(funcName, "CreateFileW")==0) {
                g_origCreateFileW = (void*)thunk->u1.Function;
                VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                thunk->u1.Function = (DWORD)Hook_CreateFileW;
                VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
                Gm_LogSkip("InstallFileFallbackHook: CreateFileW hooked");
            }
        }
    }
    if (!g_origCreateFileA) { DebugLog("InstallFileFallbackHook: CreateFileA not found in IAT"); Gm_LogSkip("InstallFileFallbackHook: CreateFileA not found in IAT"); }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Debug logging
 * ═══════════════════════════════════════════════════════════════════════════ */

void DebugLog(const char *msg) {
    /* Public-build policy: DebugLog lines NEVER reach the public log
     * (the 2026-11-02 per-frame I/O lag). Failures that matter are
     * promoted at their call sites to Gm_LogSkip/Gm_LogCreated (see
     * Gm_LogKeep in the shell). In a verbose build (--verbose) this
     * falls through to the lfdebug.log writer below. */
    if (!GM_LOG_VERBOSE) { (void)msg; return; }
    /* Keep-one-handle: open once per process (append), flush per line.
     * (Per-line open/write/close lost the tail whenever an external
     * scanner/viewer briefly locked the file mid-run - fix 2026-11-02.)
     * Handle is never closed; the OS reclaims it at process exit. */
    static HANDLE hLog = NULL;
    static int logSeq = 0;
    static int logInitTried = 0;
    if (!hLog && !logInitTried) {
        logInitTried = 1;
        char logPath[MAX_PATH];
        if (g_configPath[0]) {
            strcpy(logPath, g_configPath);
            char *p = strrchr(logPath, '\\');
            if (p) { strcpy(p + 1, "lfdebug.log"); }
            else { strcpy(logPath, "lfdebug.log"); }
        } else {
            strcpy(logPath, "lfdebug.log");
        }
        hLog = CreateFileA(logPath, GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hLog == INVALID_HANDLE_VALUE) {
            hLog = NULL;
            char tmp[MAX_PATH], tlog[MAX_PATH];
            DWORD tl = GetTempPathA(MAX_PATH, tmp);
            if (tl > 0 && tl < MAX_PATH - 12) {
                strcpy(tlog, tmp);
                strcat(tlog, "lfdebug.log");
                HANDLE ht = CreateFileA(tlog, GENERIC_WRITE,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                if (ht != INVALID_HANDLE_VALUE) hLog = ht;
            }
        }
        if (hLog) {
            SetFilePointer(hLog, 0, NULL, FILE_END);
            logSeq = 0;
        }
    }
    if (!hLog) return;
    {
        char seq[32]; int sl = 0; int v = ++logSeq; char rev[12]; int rl = 0;
        if (v == 0) { seq[0] = '0'; sl = 1; }
        else { while (v > 0 && rl < 11) { rev[rl++] = '0' + (v % 10); v /= 10; } while (rl > 0) seq[sl++] = rev[--rl]; }
        seq[sl++] = ' '; seq[sl] = 0;
        DWORD written = 0;
        SetFilePointer(hLog, 0, NULL, FILE_END);
        WriteFile(hLog, seq, sl, &written, NULL);
        WriteFile(hLog, msg, strlen(msg), &written, NULL);
        WriteFile(hLog, "\r\n", 2, &written, NULL);
        FlushFileBuffers(hLog);
    }
}

/* Sky-targeted diag: RETIRED 2026-11-26 (user asked to drop unneeded logs).
 * No-op stub in the public build; verbose builds route to DebugLog. */
void SkyDiag(const char *msg) {
    if (GM_LOG_VERBOSE) DebugLog(msg);
    else (void)msg;
}

/* Temporary Impossible gear-spawn diag: RETIRED 2026-11-25 (user asked to
 * drop unneeded logs). No-op stub in the public build; verbose builds
 * route to DebugLog. */
void ImpDiag(const char *msg) {
    if (GM_LOG_VERBOSE) DebugLog(msg);
    else (void)msg;
}

/* Forward declaration for auto-test (unused, kept for future testing) */

/* ═══════════════════════════════════════════════════════════════════════════
 * Vtable patching — replace slots 1, 19, 29, 33 in all 15 level vtables
 * with universal handlers. Saves original pointers for delegation.
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Row 25 diag: Sky-dtor entry probe. Level-close crash 0001:0001FC48 lands
 * in the Sky board destructor (0x41FBC0 via slot0 thunk 0x425140) deleting
 * board+0x4388 — on a "Board (Master)" close. Vtable-slot override from the
 * init thread (approved pattern: data-pointer patch, no SEH-interior cave).
 * Reads only + conditional MessageBox (no file I/O in teardown context).
 * Silent passthrough unless a deleted slot holds a bad pointer. */
static DWORD g_origSkyDtorSlot = 0;

void SkyDtorDiag(void *obj, int flag) {
    /* Row 25: log-only probe (MessageBox removed per user — boxes don't show
     * on their setup). Raw Win32 WriteFile via Gm_LogSkip, same as the
     * per-frame HAMMER lines that already land reliably; no CRT, no heap
     * allocs, balanced stack. Always logs (board destroys are rare). */
    static const DWORD offs[6] = {0x436C, 0x4370, 0x4374, 0x4384, 0x4388, 0x438C};
    DWORD vals[6] = {0,0,0,0,0,0};
    int i, badmask = 0;
    char nm[20]; int k;
    char *np;
    char msg[300];
    if (!obj || IsBadReadPtr(obj, 0x43C0)) return;
    for (i = 0; i < 6; i++) {
        DWORD v = *(DWORD *)((char *)obj + offs[i]);
        vals[i] = v;
        if (v) {
            DWORD vt = 0;
            if (IsBadReadPtr((void *)v, 4)) badmask |= (1 << i);
            else {
                vt = *(DWORD *)v;
                if (vt < 0x400000 || vt >= 0x500000 || IsBadReadPtr((void *)vt, 4)) badmask |= (1 << i);
            }
        }
    }
    np = IsBadReadPtr(obj, 0x86C) ? NULL : *(char **)((char *)obj + 0x868);
    for (k = 0; k < 19; k++) {
        if (!np || IsBadReadPtr(np + k, 1)) break;
        nm[k] = np[k];
        if (!np[k]) break;
    }
    nm[19] = 0;
    wsprintfA(msg, "SKYDTOR obj=0x%08X flag=%d name=%.19s badmask=0x%X 6C=0x%08X 70=0x%08X 74=0x%08X 84=0x%08X 88=0x%08X 8C=0x%08X",
        (DWORD)obj, flag, nm, badmask, vals[0], vals[1], vals[2], vals[3], vals[4], vals[5]);
    Gm_LogSkip(msg);
}

__attribute__((naked)) static void SkyDtorWrapper(void) {
    __asm__ volatile (
        "pushl %ebp\n\t"
        "movl %esp, %ebp\n\t"
        "pushl %edx\n\t"
        "pushl %ecx\n\t"
        "pushl 8(%ebp)\n\t"
        "pushl %ecx\n\t"
        "call _SkyDtorDiag\n\t"
        "addl $8, %esp\n\t"
        "popl %ecx\n\t"
        "popl %edx\n\t"
        "popl %ebp\n\t"
        "movl _g_origSkyDtorSlot, %eax\n\t"
        "jmp *%eax\n\t"
    );
}

/* Slot-20 (ball-update walk 0x41B540) no-op stub for bisect. */
__attribute__((naked)) static void Slot20Stub(void) { __asm__ volatile ("ret\n\t"); }

/* ── Meshworld stream-open path hook (0x45DE30 / 0x46A020) ──────────────
 * The game opens meshworlds via BASS_MusicLoad (thunk 0x4794B6 ->
 * IAT 0x4CF040), called from 0x46A020 with the %s.meshworld-formatted
 * path. CreateFileA hooks never see it (BASS opens internally; bass_real
 * imports no CreateFile at all). Hook the CALL SITE inside 0x46A020:
 *   46A03C push 0; 46A03E push 4; 46A040 push 0; 46A042 push 0;
 *   46A044 push edi(path); 46A045 push 0; 46A047 call 4794B6(BASS_MusicLoad)
 * We detour the call instruction itself: wrapper pushes the folder-
 * resolved path (edi -> stack slot) then calls the original thunk.
 * Resolution order (user spec 2026-12-19):
 *   1. Levels\<CurrentRaceFolder>\<file>   (primary, when a race is active)
 *   2. flat Levels\<file>                  (fallback / startup preloads)
 * Race folder = g_levelDir's last component (set per race in
 * UniversalConstructor); at startup (none) only flat is tried, then all
 * 15 folders as last resort for App-ctor preloads (Trapdoor etc.). */
typedef HANDLE (__stdcall *BassMusicLoad_t)(LPCSTR, DWORD, DWORD, DWORD, DWORD, DWORD);
BassMusicLoad_t g_origBassMusicLoad = NULL;
unsigned char *g_bassLoadTramp = NULL; /* jmp-back trampoline */
static int Gm_LevelFilename(const char *path, char *base, int baseSize) {
    const char *slash = strrchr(path, '\\');
    const char *slash2 = strrchr(path, '/');
    if (slash2 && (!slash || slash2 > slash)) slash = slash2;
    const char *b = slash ? slash + 1 : path;
    if (!b || !*b) return 0;
    if ((int)strlen(b) + 1 > baseSize) return 0;
    strcpy(base, b);
    return 1;
}
static int Gm_PathExistsOrig(const char *path) {
    /* via original CreateFileA captured at IAT install (no hook recursion) */
    HANDLE h;
    if (g_origCreateFileA)
        h = g_origCreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    else
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}
/* Resolve meshworld path -> buffer (in/out). Returns 1 if changed. */
int Gm_ResolveMeshworldPath(const char *inPath, char *outPath, int outSize) {
    char base[MAX_PATH];
    { char el[1024]; wsprintfA(el, "MeshPath enter in='%s' levelDir='%s'", inPath ? inPath : "(null)", g_levelDir); Gm_LogSkip(el); }
    if (!inPath || !Gm_LevelFilename(inPath, base, sizeof(base))) return 0;
    if (my_strnicmp(base, "lfdebug", 7)==0 || my_strnicmp(base, "LevelFeatures", 13)==0 ||
        my_strnicmp(base, "RaceFiles", 9)==0) return 0;
    /* Only Levels\ opens (meshworld streams). Textures/sounds untouched. */
    if (my_strnicmp(inPath, "Levels\\", 7) != 0 && my_strnicmp(inPath, "Levels/", 7) != 0 &&
        my_strnicmp(inPath, "levels\\", 7) != 0 && my_strnicmp(inPath, "levels/", 7) != 0) return 0;
    /* 1) current race folder (g_levelDir = "levels\<Folder>\" when set) */
    if (g_levelDir[0]) {
        const char *ls = strrchr(g_levelDir, '\\');
        const char *ls2 = strrchr(g_levelDir, '/');
        if (ls2 && (!ls || ls2 > ls)) ls = ls2;
        /* g_levelDir ends with slash; folder = component before last slash.
         * levels\Tower\ -> Tower ; levels\ -> (none) */
        if (ls && ls > g_levelDir + 1) {
            char folder[MAX_PATH]; int fl = (int)(ls - g_levelDir);
            /* find start of last component */
            const char *prev = g_levelDir + fl - 1;
            while (prev > g_levelDir && prev[-1] != '\\' && prev[-1] != '/') prev--;
            int fstart = (int)(prev - g_levelDir);
            int flen = fl - fstart;
            if (flen > 0 && flen < (int)sizeof(folder)) {
                memcpy(folder, g_levelDir + fstart, flen); folder[flen] = 0;
                if (my_stricmp(folder, "levels") != 0) {
                    wsprintfA(outPath, "Levels\\%s\\%s", folder, base);
                    if ((int)strlen(outPath) < outSize && Gm_PathExistsOrig(outPath)) {
                        Gm_LogSkip("MeshPath: race-folder hit");
                        return 1;
                    }
                    if ((int)strlen(outPath) + 10 < outSize && !strrchr(base, '.')) {
                        char t2[MAX_PATH]; wsprintfA(t2, "Levels\\%s\\%s.MESHWORLD", folder, base);
                        if (Gm_PathExistsOrig(t2)) { Gm_LogSkip("MeshPath: race-folder hit (+ext)"); return 1; }
                    }
                }
            }
        }
    }
    /* 2) flat (as requested). NOTE: bare paths have no extension here --
     * the loader appends .meshworld AFTER us (wsprintf "%s.meshworld"),
     * so existence must be probed WITH the extension. */
    strcpy(outPath, inPath);
    if (Gm_PathExistsOrig(outPath)) return 0;
    if (!strrchr(base, '.')) {
        char t2[MAX_PATH]; wsprintfA(t2, "%s.MESHWORLD", inPath);
        if (Gm_PathExistsOrig(t2)) return 0; /* leave bare path; loader adds ext */
    }
    { char miss2[1024]; wsprintfA(miss2, "MeshPath flat miss '%s'", inPath); Gm_LogSkip(miss2); }
    /* 3) all race folders (startup preloads: Trapdoor1 etc.) */
    {
        int fi;
        for (fi = 0; fi < 15; fi++) {
            wsprintfA(outPath, "Levels\\%s\\%s", g_raceFolders[fi], base);
            if ((int)strlen(outPath) < outSize && Gm_PathExistsOrig(outPath)) {
                { char rl[1024]; wsprintfA(rl, "MeshPathFallback: '%s' -> '%s' (OK)", inPath, outPath); Gm_LogSkip(rl); }
                return 1;
            }
            if (!strrchr(base, '.')) {
                char t2[MAX_PATH]; wsprintfA(t2, "Levels\\%s\\%s.MESHWORLD", g_raceFolders[fi], base);
                if (Gm_PathExistsOrig(t2)) { { char rl[1024]; wsprintfA(rl, "MeshPathFallback: '%s' -> '%s' (OK)", inPath, outPath); Gm_LogSkip(rl); } return 1; }
            }
            wsprintfA(outPath, "levels\\%s\\%s", g_raceFolders[fi], base);
            if ((int)strlen(outPath) < outSize && Gm_PathExistsOrig(outPath)) {
                { char rl[1024]; wsprintfA(rl, "MeshPathFallback: '%s' -> '%s' (OK)", inPath, outPath); Gm_LogSkip(rl); }
                return 1;
            }
        }
        { char miss[1024]; wsprintfA(miss, "MeshPathFallback MISS: '%s'", inPath); Gm_LogSkip(miss); }
    }
    strcpy(outPath, inPath);
    return 0;
}
/* Naked detour at 0x46A047 (call BASS_MusicLoad thunk). Stack on entry
 * (from 46A020): retaddr, then args pushed: 0,4,0,0,edi(path),0 -- edi is
 * the 2nd-from-last push. Wrapper: resolve path, rebuild args with new
 * path, call original thunk via trampoline jmp-back trick is awkward for
 * a CALL site; instead: call resolver (ecx=edi path), swap edi, then jmp
 * to trampoline which executes the original CALL + returns to 46A04C. */
/* Detour at 0x45DE30 entry: ECX=this, stack arg = path (thiscall, ret 4).
 * Entry stack: [esp]=ret, [esp+4]=path. Wrapper saves regs, resolves,
 * writes resolved path into a stack buffer, replaces the arg slot with
 * the buffer pointer, restores regs, jumps to trampoline (copied
 * prologue + jmp back to 0x45DE30+8). The buffer stays alive because the
 * trampoline+original run before wrapper stack teardown... NO: trampoline
 * jumps INTO original which returns to our caller, not to us. Buffer on
 * wrapper stack would be dead after jmp. So: copy resolved path into a
 * static thread-local-ish buffer (single-threaded loader) instead. */
char g_meshPathBuf[MAX_PATH];
__attribute__((naked)) static void Hook_BassMusicLoadCall(void) {
    __asm__ __volatile__(
        "pushl %%eax\n\t"
        "pushl %%ecx\n\t"
        "pushl %%edx\n\t"
        "pushl %%esi\n\t"
        "pushl %%edi\n\t"
        /* inPath = original arg at [esp+4+20] (5 saves=20) */
        "movl 24(%%esp), %%eax\n\t"
        "movl $_g_meshPathBuf, %%ecx\n\t"
        "pushl $260\n\t"
        "pushl %%ecx\n\t"
        "pushl %%eax\n\t"
        "call _Gm_ResolveMeshworldPath\n\t"
        "addl $12, %%esp\n\t"
        "testl %%eax, %%eax\n\t"
        "jz 1f\n\t"
        /* replace arg slot with buffer pointer */
        "movl $_g_meshPathBuf, %%eax\n\t"
        "movl %%eax, 24(%%esp)\n\t"
        "1:\n\t"
        "popl %%edi\n\t"
        "popl %%esi\n\t"
        "popl %%edx\n\t"
        "popl %%ecx\n\t"
        "popl %%eax\n\t"
        "jmpl *_g_bassLoadTramp\n\t"
        :: : "eax", "ecx", "edx", "esi", "edi", "memory"
    );
}
static void InstallMeshworldPathHook(void) {
    DWORD targetAddr = g_moduleBase + 0x0005DE30; /* 0x45DE30 entry */
    unsigned char *orig = (unsigned char *)targetAddr;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(orig, 8)) return;
    /* Verify: 64 A1 00 00 00 00 (mov eax,fs:[0]) prologue. */
    if (orig[0] != 0x64 || orig[1] != 0xA1) { Gm_LogSkip("MeshPathHook: entry bytes mismatch, skipped"); return; }
    g_bassLoadTramp = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_bassLoadTramp) return;
    memcpy(g_bassLoadTramp, orig, 8);
    g_bassLoadTramp[8] = 0xE9;
    *(DWORD *)(g_bassLoadTramp + 9) = (targetAddr + 8) - ((DWORD)g_bassLoadTramp + 13);
    DWORD oldProtect;
    VirtualProtect(orig, 8, PAGE_EXECUTE_READWRITE, &oldProtect);
    orig[0] = 0xE9;
    *(DWORD *)(orig + 1) = (DWORD)Hook_BassMusicLoadCall - (targetAddr + 5);
    orig[5] = 0x90; orig[6] = 0x90; orig[7] = 0x90;
    VirtualProtect(orig, 8, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), orig, 8);
    Gm_LogSkip("MeshPathHook installed (0x45DE30 entry)");
}
static void RestoreMeshworldPathHook(void) {
    if (!g_moduleBase) return;
    unsigned char *orig = (unsigned char *)(g_moduleBase + 0x0005DE30);
    if (!IsBadReadPtr(orig, 8) && orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)Hook_BassMusicLoadCall) {
            static const unsigned char prologue[8] = {0x64,0xA1,0x00,0x00,0x00,0x00,0x6A,0xFF};
            DWORD oldProtect;
            if (VirtualProtect(orig, 8, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, prologue, 8);
                VirtualProtect(orig, 8, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 8);
            }
        }
    }
    if (g_bassLoadTramp) { VirtualFree(g_bassLoadTramp, 0, MEM_RELEASE); g_bassLoadTramp = NULL; }
    g_origBassMusicLoad = NULL;
}

static DWORD g_origSlot20 = 0;

static void InstallVtablePatches(void) {
    int i;
    for (i = 1; i <= 15; i++) {
        DWORD vtableAddr = g_levelVtables[i];
        if (!vtableAddr) continue;
        { MEMORY_BASIC_INFORMATION mbi; if (!VirtualQuery((void*)vtableAddr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (DWORD)mbi.BaseAddress + mbi.RegionSize < vtableAddr + 0x8C) continue; }

        DWORD oldProtect;

        /* Slot 1 (offset +0x04): Board_Update → UniversalBoardUpdate */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x04);
            if (i >= 1 && i <= 15) g_origUpdate[i] = (void *)*slot;
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *slot = (DWORD)&UniversalBoardUpdate;
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }

        /* Slot 19 (offset +0x4C): RaceState → UniversalRaceState
         * Save original per-level handler — levels 2,6,7 have custom RaceState
         * that iterates per-level data (lifter list, render objs, timers). */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x4C);
            /* Save original before overwriting (index by level 1-15) */
            if (i >= 1 && i <= 15) {
                g_origRaceState[i] = (RaceState_t)*slot;
            }
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *slot = (DWORD)&UniversalRaceState;
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }

        /* Slot 20 (offset +0x50): ball-update walk (0x41B540) — BISECT stub. */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x50);
            if (i >= 1 && i <= 15 && !g_origSlot20) g_origSlot20 = *slot;
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            if (0) *slot = (DWORD)&Slot20Stub; /* BISECT reverted */
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }

        /* Slot 29 (offset +0x74): DispatchCollision → UniversalDispatchCollision
         * Save original for DETACH restore (dispatch still runs natively
         * when the mod unloads; g_OriginalDispatch is our own call target). */
#ifdef GM_HBPLUS
        /* HB+ frame: slot 29 stays native. The HB+ loader owns collision
         * reports (decision 2026-12-06); features react to loader events
         * per-family later instead of swallowing the dispatcher. */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x74);
            if (i >= 1 && i <= 15) g_origDispatch[i] = (void *)*slot;
        }
#else
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x74);
            if (i >= 1 && i <= 15) g_origDispatch[i] = (void *)*slot;
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *slot = (DWORD)&UniversalDispatchCollision;
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }
#endif

        /* Slot 33 (offset +0x84): CreateDynamicObjects → UniversalCreateDynamicObjects
         * Save original per level — the native-ctor fast path (UNI_NATIVE_CTOR)
         * delegates to it so native-built boards get native objects. */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x84);
            if (i >= 1 && i <= 15) {
                g_origCreate[i] = (CreateDynamic_t)*slot;
            }
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *slot = (DWORD)&UniversalCreateDynamicObjects;
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }

        /* Slot 34 (offset +0x88): object-touch routing → UniversalSlot34Touch.
         * Row 27: native slot 34 is per-class (Master 0x412F80 = BONKPOPUP/
         * BONKBASH; most classes no-op). Master file in another slot broke
         * nothing because the slot's no-op ran. Presence-gated inside. */
        {
            DWORD *slot = (DWORD *)(vtableAddr + 0x88);
            if (i >= 1 && i <= 15) {
                g_origSlot34[i] = (Slot34Touch_t)*slot;
            }
            VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
            *slot = (DWORD)&UniversalSlot34Touch;
            VirtualProtect(slot, 4, oldProtect, &oldProtect);
            FlushInstructionCache(GetCurrentProcess(), slot, 4);
        }

        /* Slot 24 (offset +0x60): Per-level render — per-level RET convention.
         * Two call sites: 0x0046C8C7 (1-param RET 0) vs 0x0046C9F0 (2-param RET 4).
         * Only the 6 levels that use 2-param render (2,5,10,12,13,14) are patched, plus table 1 (generic, adaptive thunk). */
        {
            int is_two_param = (i==2 || i==5 || i==10 || i==12 || i==13 || i==14);
            if (is_two_param) {
                DWORD *slot = (DWORD *)(vtableAddr + 0x60);
                if (i >= 1 && i <= 15) {
                    g_origRender[i] = (Render_t)*slot;
                }
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)&UniversalRender;
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            } else if (i == 1) {
                /* Table 1 is the single generic board table: route through
                 * the adaptive thunk (caller-detected RET 0/4). */
                DWORD *slot = (DWORD *)(vtableAddr + 0x60);
                g_origRender[i] = (Render_t)*slot;
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)&UniversalRenderAdaptive;
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
    }
    DebugLog("Vtable slots [1,19,29,33,34] patched (slot 24: 2,5,10,12,13,14 + adaptive 1)");
    /* Row 25 diag: Sky-dtor entry probe (vtable 0x4D0FC8 slot0). Verify-or-skip
     * + self-heal-safe: only patch when the slot still holds the stock thunk. */
    {
        DWORD *slot = (DWORD *)0x4D0FC8;
        if (!IsBadReadPtr(slot, 4) && *slot == (DWORD)0x425140 && !g_origSkyDtorSlot) {
            DWORD oldProtect;
            g_origSkyDtorSlot = *slot;
            if (VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *slot = (DWORD)&SkyDtorWrapper;
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
                Gm_LogSkip("SKYDTOR probe installed");
            } else g_origSkyDtorSlot = 0;
        }
    }
}

static DWORD WINAPI PatchThread(LPVOID param) {
    { char boot[64]; wsprintfA(boot, "=== PatchThread started pid=%u ===", (unsigned)GetCurrentProcessId()); DebugLog(boot); }
#ifdef GM_HBPLUS
    /* HB+: no thread, no wait — installed lazily from game_update, and the
     * loader wakes mods well before any board exists. */
#else
    Sleep(1000); // 1s: early enough to beat first level load (~3-4s), late enough for BASS init
#endif
    DebugLog("Sleep done, resolving module base");
    g_moduleBase = (DWORD)GetModuleHandleA("Hamsterball.exe");
    if (!g_moduleBase) g_moduleBase = 0x00400000;

    g_operatorNew = (operator_new_t)(g_moduleBase + RVA_operator_new);
    g_LevelMeshWorldCtor = (Level_MeshWorldCtor_t)(g_moduleBase + RVA_Level_MeshWorldCtor);
    g_GlassDrawbridgeFn = (void *)(g_moduleBase + 0x0005DE30);
    g_GlassBridgeCtor = (GlassBridgeCtor_t)(g_moduleBase + 0x000384A0); /* 0x4384A0 */
    g_MeshDbCtorFn = (void *)(g_moduleBase + 0x000706E0);
    g_LevelRenderCtor = (Level_RenderCtor_t)(g_moduleBase + RVA_Level_RenderCtor);
    g_LevelInitScene = (Level_InitScene_t)(g_moduleBase + RVA_Level_InitScene);
    g_SoundPlay3D = (Sound_Play3D_t)(g_moduleBase + RVA_Sound_Play3D);
    g_CollectByNameFilter = (Scene_CollectByNameFilter_t)(g_moduleBase + RVA_Scene_CollectByNameFilter);
    g_AthenaListInit = (AthenaList_Init_t)(g_moduleBase + RVA_AthenaList_Init);
    g_BoardCtor = (Board_ctor_t)(g_moduleBase + RVA_Board_ctor);
    g_LoadRaceData = (LoadRaceData_t)(g_moduleBase + RVA_LoadRaceData);
    g_Vec3Init = (Vec3_Init_t)(g_moduleBase + RVA_Vec3_Init);
    g_MatrixIdentity = (Matrix_Identity_t)(g_moduleBase + RVA_Matrix_Identity);
    g_MeshNodeCtor = (MeshNode_ctor_t)(g_moduleBase + RVA_MeshNode_ctor);
    g_SpriteCtor = (Sprite_ctor_t)(g_moduleBase + RVA_Sprite_ctor);
    g_TipperVisualAttach = (TipperVisual_Attach_t)(g_moduleBase + RVA_TipperVisual_Attach);
    g_LevelAssignTex = (Level_AssignTex_t)(g_moduleBase + RVA_Level_AssignTexAndScales);
    g_SoundGetNextChannel = (Sound_GetNextChannel_t)(g_moduleBase + RVA_Sound_GetNextChannel);
    g_SceneRenderIfVisible = (Scene_RenderIfVisible_t)(g_moduleBase + RVA_Scene_RenderIfVisible);
    g_AthenaListAppend = (AthenaList_Append_t)(g_moduleBase + RVA_AthenaList_Append);
    g_AthenaListGetSize = (AthenaList_GetSize_t)(g_moduleBase + RVA_AthenaList_GetSize);
    g_AthenaListGetIterator = (AthenaList_GetIterator_t)(g_moduleBase + RVA_AthenaList_GetIterator);
    g_ehVectorCtor = (eh_vector_ctor_t)(g_moduleBase + RVA_eh_vector_ctor);
    g_ehVectorCtorFn = (void *)(g_moduleBase + RVA_FUN_0040a870);
    g_Vec3ListFree = (void *)(g_moduleBase + RVA_Vec3List_Free);
    g_LevelAssignTexScales = (Level_AssignTexScales_t)(g_moduleBase + RVA_Level_AssignTexScales);

    /* Resolve CreateDynamicObjects ctors */
    g_TipperCtor = (Ctor3_t)(g_moduleBase + RVA_Tipper_ctor);
    g_TipperVisualCtor = (TipperVisual_ctor_t)(g_moduleBase + RVA_TipperVisual_ctor);
    g_TipperUpdate = (TipperUpdate_t)(g_moduleBase + RVA_Tipper_Update);
    g_GluebieCtor = (Ctor3_t)(g_moduleBase + RVA_Gluebie_ctor);
    g_CatapultCtor = (Ctor3_t)(g_moduleBase + RVA_Catapult_ctor);
    g_MaceCtor = (Ctor3_t)(g_moduleBase + RVA_Mace_ctor);
    g_MaceTowerCtor = (Ctor3_t)(g_moduleBase + 0x00038750);
    g_TowerBoardCtor = (void *__thiscall (*)(void *, int))(g_moduleBase + 0x0001E340);
    g_TowerRender = (void *__thiscall (*)(void *, int))(g_moduleBase + 0x0000DFA0);
    g_GlassLevelCtor = (Ctor3_t)(g_moduleBase + RVA_Glass_Level_ctor);
    g_TrapdoorCtor = (Ctor2_t)(g_moduleBase + RVA_Trapdoor_ctor);
    g_StandsCtor = (Stands_ctor_t)(g_moduleBase + RVA_Stands_ctor);
    g_BonkCtor = (Ctor4f_t)(g_moduleBase + RVA_Bonk_ctor);
    g_FanCtor = (Ctor5f_t)(g_moduleBase + RVA_Fan_ctor);
    g_SawBladeCtor = (Ctor4f_t)(g_moduleBase + RVA_SawBlade_ctor);
    g_SawBladeSetVariant = (SawBlade_SetVariant_t)(g_moduleBase + RVA_SawBlade_SetVariant);
    g_SpinnerLevelCtor = (Ctor5f_t)(g_moduleBase + RVA_Spinner_Level_ctor);
    g_SecretCtor = (Ctor5f_t)(g_moduleBase + RVA_Secret_ctor);
    g_JudgeLevelCtor = (Ctor4f_t)(g_moduleBase + RVA_Judge_Level_ctor);
    g_BellCtor = (Ctor4f_t)(g_moduleBase + RVA_Bell_ctor);
    g_OddLifterCtor = (Ctor4f_t)(g_moduleBase + RVA_Odd_Lifter_ctor);
    g_LifterCtor = (Ctor_Lifter_t)(g_moduleBase + RVA_Lifter_ctor);
    g_SpeedCylinderCtor = (Ctor_SpeedCyl_t)(g_moduleBase + RVA_SpeedCylinder_ctor);
    g_TimeButtonCtor = (Ctor3f_t)(g_moduleBase + RVA_TimeButton_ctor);
    g_RotatorImpossibleCtor = (Ctor3f_t)(g_moduleBase + RVA_Rotator_ctor_Impossible);
    g_SawCtor = (Ctor6f_t)(g_moduleBase + RVA_Saw_ctor);
    g_Saw2Ctor = (Ctor6f_t)(g_moduleBase + RVA_Saw2_ctor);
    g_FalloutCtor = (Ctor3f_t)(g_moduleBase + RVA_Fallout_ctor);
    g_BlockdawgCtor = (Ctor6f_t)(g_moduleBase + RVA_Blockdawg_ctor);
    g_GameLevelCtor = (Ctor3f_t)(g_moduleBase + RVA_GameLevel_ctor);
    g_WavyCtor = (Ctor_Str_t)(g_moduleBase + RVA_Wavy_ctor);
    g_WavyConfigure = (Wavy_Configure_t)(g_moduleBase + RVA_Wavy_Configure);
    g_NeonPlatformCtor = (Ctor3f_t)(g_moduleBase + RVA_NeonPlatform_ctor);
    g_ArenaStandsCtor = (Ctor3f_t)(g_moduleBase + RVA_ArenaStands_ctor);
    g_PopcylinderCtor = (Ctor3f_t)(g_moduleBase + RVA_Popcylinder_ctor);
    g_PopCylinderCtor = (Ctor3f_t)(g_moduleBase + RVA_PopCylinder_ctor);
    g_RotatorCtor = (Ctor_Rotator_t)(g_moduleBase + RVA_Rotator_ctor);
    g_LooperCtor = (Ctor3f_t)(g_moduleBase + RVA_Looper_ctor);
    g_GearCtor = (Ctor7f_t)(g_moduleBase + RVA_Gear_ctor);
    g_PendulumCtor = (Ctor3f_t)(g_moduleBase + RVA_Pendulum_ctor);
    g_BreakBridgeCtor = (Ctor3f_t)(g_moduleBase + RVA_BreakBridge_ctor);
    g_BreakBridgeBreak = (BreakBridge_Break_t)(g_moduleBase + RVA_BreakBridge_break);
    g_LevelFindObjectByName = (Level_FindObjectByName_t)(g_moduleBase + RVA_Level_FindObjectByName);
    g_SoundInitChannels = (Sound_InitChannels_t)(g_moduleBase + RVA_Sound_InitChannels);

    /* Resolve Board_Update function pointers */
    g_SceneUpdate = (Scene_Update_t)(g_moduleBase + RVA_Scene_Update);
    g_BoardUpdateRaceState = (Board_UpdateRaceState_t)(g_moduleBase + RVA_Board_UpdateRaceState);
    g_RenderDynamicObjects = (Level_RenderDynamicObjects_t)(g_moduleBase + RVA_Level_RenderDynamicObjects);
    g_GraphicsSetProjection = (Graphics_SetProjection_t)(g_moduleBase + RVA_Graphics_SetProjection);
    g_GraphicsSetCullMode2 = (Graphics_SetCullMode2_t)(g_moduleBase + RVA_Graphics_SetCullMode2);
    g_SpriteRenderQuad = (Sprite_RenderQuad_t)(g_moduleBase + RVA_Sprite_RenderQuad);
    g_RenderContextInit = (RenderContext_Init_t)(g_moduleBase + RVA_RenderContext_Init);
    g_Matrix4Identity = (Matrix4_Identity_t)(g_moduleBase + RVA_Matrix4_Identity);
    g_GfxScaleZ = (Gfx_ScaleFn_t)(g_moduleBase + RVA_Gfx_ScaleZ);
    g_GfxScaleY = (Gfx_ScaleFn_t)(g_moduleBase + RVA_Gfx_ScaleY);
    g_GfxScaleX = (Gfx_ScaleFn_t)(g_moduleBase + RVA_Gfx_ScaleX);
    g_GfxSetPosition = (Gfx_SetPosition_t)(g_moduleBase + RVA_Gfx_SetPosition);
    g_TimerInit = (Timer_Init_t)(g_moduleBase + RVA_Timer_Init);
    g_TimerCleanup = (Timer_Cleanup_t)(g_moduleBase + RVA_Timer_Cleanup);
    g_MatrixTransformVec3 = (Matrix_TransformVec3_t)(g_moduleBase + RVA_Matrix_TransformVec3);
    g_Matrix44Zero = (Matrix44_Zero_t)(g_moduleBase + RVA_Matrix44_Zero);
    g_SceneForEachBallSetVelocity = (Scene_ForEachBall_SetVelocity_t)(g_moduleBase + RVA_Scene_ForEachBall_SetVel);
    /* g_AthenaListGetIterator, g_AthenaListGetSize, g_AthenaListAppend already
     * resolved above — removed redundant re-resolution. */
    g_CreateTarBubble = (FUN_0044fa90_t)(g_moduleBase + RVA_FUN_0044fa90);
    g_CreateSplashParticle = (FUN_0044fb50_t)(g_moduleBase + RVA_FUN_0044fb50);
    g_RemoveBall = (FUN_00405190_t)(g_moduleBase + RVA_FUN_00405190);
    g_RNG = (CPUID_RNG_t)(g_moduleBase + RVA_CPUID_RNG);
    g_RNG_raw = (DWORD)(g_moduleBase + RVA_CPUID_RNG);
    g_BadBallCtor = (BadBall_ctor_t)(g_moduleBase + RVA_BadBall_ctor);
    g_BadBallSpawnCtor = (BadBall_ctor_t)(g_moduleBase + RVA_BadBallSpawn_ctor);
    g_VacFaceCtor = (VacFace_ctor_t)(g_moduleBase + RVA_VacFace_ctor);
    g_MagnifierCtor = (Magnifier_ctor_t)(g_moduleBase + RVA_Magnifier_ctor);
    g_BallSetTrajectory = (Ball_SetTrajectory_t)(g_moduleBase + RVA_Ball_SetTrajectory);
    g_BoardTrajectoryBuf = (Board_TrajectoryBuf_t)(g_moduleBase + RVA_Board_TrajectoryBuf);
    g_BallSetVec3AtOffset = (Ball_SetVec3AtOffset_t)(g_moduleBase + RVA_Ball_SetVec3AtOffset);
    g_Vec3NormalizeAndScale = (Vec3_NormalizeAndScale_t)(g_moduleBase + RVA_Vec3_NormalizeAndScale);
    g_Vec3CopyUpd = (Vec3_Copy_t)(g_moduleBase + RVA_Vec3_Copy_Upd);
    g_SoundCalcDistAtten = (Sound_CalcDistAtten_t)(g_moduleBase + RVA_Sound_CalcDistAtten);
    g_SoundPlay3DAtPos = (Sound_Play3DAtPos_t)(g_moduleBase + RVA_Sound_Play3DAtPos);
    g_SceneSetRaceActive = (Scene_SetRaceActive_t)(g_moduleBase + RVA_Scene_SetRaceActive);
    g_SceneAddObject = (Scene_AddObject_t)(g_moduleBase + RVA_Scene_AddObject);

    /* Option B: Feature flags now per-board via ScanS1AndAutoEnable/OrBoardFeat
     * (legacy root LevelFeatures.txt tables removed — S1-driven only). */

    /* Resolve collision handler function pointers */
    g_SoundPlayChannel = (Sound_PlayChannel_t)(g_moduleBase + RVA_Sound_PlayChannel);
    g_BallDizzyImmunity = (Ball_DizzyImmunity_t)(g_moduleBase + RVA_Ball_DizzyImmunity);
    g_BallGrow = (Ball_Grow_t)(g_moduleBase + RVA_Ball_Grow);
    g_BallShrink = (Ball_Shrink_t)(g_moduleBase + RVA_Ball_Shrink);
    g_BallSetName = (Ball_SetName_t)(g_moduleBase + RVA_Ball_SetName);
    g_BallApplyTrajectory = (Ball_ApplyTrajectory_t)(g_moduleBase + RVA_Ball_ApplyTrajectory);
    g_BallSetTiltedGravity = (Ball_SetTiltedGravity_t)(g_moduleBase + RVA_Ball_SetTiltedGravity);
    g_BallSetFlatGravity = (Ball_SetFlatGravity_t)(g_moduleBase + RVA_Ball_SetFlatGravity);
    g_RotatorMarkTriggered = (Rotator_MarkTriggered_t)(g_moduleBase + RVA_Rotator_MarkTriggered);
    g_RotatorPlayCollisionSound = (Rotator_PlayCollisionSound_t)(g_moduleBase + RVA_Rotator_PlayCollisionSound);
    g_RotatorTriggerSound = (Rotator_TriggerSound_t)(g_moduleBase + RVA_Rotator_TriggerSound);
    g_RotatorStartSound = (Rotator_StartSound_t)(g_moduleBase + RVA_Rotator_StartSound);
    g_RotatorAddBall = (Rotator_AddBall_t)(g_moduleBase + RVA_Rotator_AddBall);
    g_CheckArenaUnlock = (CheckArenaUnlock_t)(g_moduleBase + RVA_CheckArenaUnlock);
    g_CatapultLaunch = (Catapult_Launch_t)(g_moduleBase + RVA_Catapult_Launch);
    g_TrapdoorOpen = (Trapdoor_Open_t)(g_moduleBase + RVA_Trapdoor_Open);
    g_TrapdoorActivate = (Trapdoor_Activate_t)(g_moduleBase + RVA_Trapdoor_Activate);
    g_SawAlertActivate = (Saw_AlertActivate_t)(g_moduleBase + RVA_Saw_AlertActivate);
    g_SawActivate = (Saw_Activate_t)(g_moduleBase + RVA_Saw_Activate);
    g_BellActivate = (Bell_Activate_t)(g_moduleBase + RVA_Bell_Activate);
    g_JudgeReset = (Judge_Reset_t)(g_moduleBase + RVA_Judge_Reset);
    g_ScoreDisplaySetTime = (ScoreDisplay_SetTime_t)(g_moduleBase + RVA_ScoreDisplay_SetTime);
    g_CreateBonkPopup = (CreateBonkPopup_t)(g_moduleBase + RVA_CreateBonkPopup);
    g_HammerChaseStart = (Hammer_ChaseStart_t)(g_moduleBase + RVA_Hammer_ChaseStart);
    g_PendulumPlayCollisionSound = (Pendulum_PlayCollisionSound_t)(g_moduleBase + RVA_Pendulum_PlayCollisionSound);
    g_PendulumAddIndex = (Pendulum_AddIndex_t)(g_moduleBase + RVA_Pendulum_AddIndex);
    g_ScoreObjectCtor = (ScoreObject_ctor_t)(g_moduleBase + RVA_ScoreObject_ctor);
    g_TimerDecrement = (Timer_Decrement_t)(g_moduleBase + RVA_Timer_Decrement);
    g_ToobClampZoom = (ToobClampZoom_t)(g_moduleBase + RVA_ToobClampZoom);
    g_ArenaScoreParticleCtor = (ArenaScoreParticle_ctor_t)(g_moduleBase + RVA_ArenaScoreParticle_ctor);
    g_AthenaHashTableLookup = (AthenaHashTable_Lookup_t)(g_moduleBase + RVA_AthenaHashTable_Lookup);
    g_AthenaListContainsValue = (AthenaList_ContainsValue_t)(g_moduleBase + RVA_AthenaList_ContainsValue);
    g_SceneObjectSub1Ctor = (SceneObject_sub1_ctor_t)(g_moduleBase + RVA_SceneObject_sub1_ctor);
    g_AthenaStringSet = (AthenaString_Set_t)(g_moduleBase + RVA_AthenaString_Set);
    g_MWParserReadTag = (MWParser_ReadTag_t)(g_moduleBase + RVA_MWParser_ReadTag);
    g_StreamReaderDtor = (StreamReader_dtor_t)(g_moduleBase + RVA_StreamReader_dtor);
    g_AudioPlayMusic = (Audio_PlayMusic_t)(g_moduleBase + RVA_Audio_PlayMusic);
    g_DifficultyGetTimeModifier = (Difficulty_GetTimeModifier_t)(g_moduleBase + RVA_Difficulty_GetTimeModifier);
    g_AthenaStringFormat = (AthenaString_Format_t)(g_moduleBase + RVA_AthenaString_Format);
    g_AthenaStringSprintfToBuffer = (AthenaString_SprintfToBuffer_t)(g_moduleBase + RVA_AthenaString_SprintfToBuffer);
    g_WaveCos = (Wave_Fn_t)(g_moduleBase + RVA_Wave_Cos);
    g_WaveSin = (Wave_Fn_t)(g_moduleBase + RVA_Wave_Sin);
    g_SceneRegisterObject = (Scene_RegisterObject_t)(g_moduleBase + RVA_Scene_RegisterObject);
    g_AthenaListRemoveByValue = (AthenaList_RemoveByValue_t)(g_moduleBase + RVA_AthenaList_RemoveByValue);
    g_NeonPlatformActivate = (NeonPlatform_Activate_t)(g_moduleBase + RVA_NeonPlatform_Activate);
    g_SquareWobblyActivate = (SquareWobbly_Activate_t)(g_moduleBase + RVA_SquareWobbly_Activate);
    g_WavyActivate = (Wavy_Activate_t)(g_moduleBase + RVA_Wavy_Activate);
    g_SpinnerActivate = (Spinner_Activate_t)(g_moduleBase + RVA_Spinner_Activate);
    g_GearAddBall = (Gear_AddBall_t)(g_moduleBase + RVA_Gear_AddBall);
    g_NormalGravityReset = (NormalGravityReset_t)(g_moduleBase + RVA_NormalGravityReset);
    g_DropLiftActivate = (DropLift_Activate_t)(g_moduleBase + RVA_DropLift_Activate);
    g_CPUIDRNG = (CPUID_RNG_Fn_t)(g_moduleBase + RVA_CPUID_RNG_Fn);

    DebugLog("Function pointers resolved");

    /* DIAG probe removed v13.8b (crashed on load for user; in-race diag kept). */

    GetConfigPath();
    {
        char dbg_cp[320];
        wsprintfA(dbg_cp, "GetConfigPath done: path='%s'", g_configPath[0] ? g_configPath : "(empty)");
        DebugLog(dbg_cp);
        char dbg_rf[320]; wsprintfA(dbg_rf, "RaceFiles path='%s'", g_raceFilesPath[0] ? g_raceFilesPath : "(empty)");
        DebugLog(dbg_rf);
    }
    // RaceFiles.txt: generate defaults if missing, then load
    {
        HANDLE hRf = CreateFileA(g_raceFilesPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hRf==INVALID_HANDLE_VALUE) {
            InitRaceFilesDefaults();
            GenerateRaceFiles();
            DebugLog("GenerateRaceFiles done (defaults)");
        } else CloseHandle(hRf);
    }
    LoadRaceFiles();
    DebugLog("LoadRaceFiles done");
    /* Chapter 12 master UI: preload per-folder LevelFeatures.txt + patch
     * menu name/description tables so TT/tourney lists show customs pre-race. */
    Ui_RefreshAll();
    DebugLog("Ui_RefreshAll done");
    // Option B: legacy root LevelFeatures.txt removed — S1-driven only.

    /* LevelData.txt — DEPRECATED Phase1: removed. g_levelData[] stays as
     * in-memory defaults only; spawns are S1-driven via ScanS1AndAutoEnable + S1Ensure*. */
    DebugLog("LevelData.txt deprecated — using in-memory defaults + S1 scan");

    InstallExtFreeHook();
    DebugLog("InstallExtFreeHook done");
    PatchAllocSizes();
    DebugLog("PatchAllocSizes done");
    InstallFileFallbackHook();
    Gm_LogSkip("InstallFileFallbackHook done");
    InstallMeshworldPathHook();
    InstallBoardCtorHooks();
    DebugLog("InstallBoardCtorHooks done");
    InstallUniversalConstructorHook();
    DebugLog("InstallUniversalConstructorHook done");
    InstallVtablePatches();
    DebugLog("InstallVtablePatches done");
    InstallHook();
    DebugLog("InstallHook done");
    InstallCatapultFlingHook();
    DebugLog("InstallCatapultFlingHook done");
    InstallFlagRenderHook();
    DebugLog("InstallFlagRenderHook done");
    /* Chapter 12: banner line/title color hooks (ready/set/go banner). */
    Ui_InstallBannerHooks();
    DebugLog("Ui_InstallBannerHooks done");
    DebugLog("=== PatchThread complete ===\n");
    return 0;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * DETACH cleanup — restore every patch so an unload leaves a vanilla game.
 * Verify-before-write everywhere: only touch sites that still point at us.
 * No logging here (file I/O at detach is unsafe); failures are silent skips.
 * ═══════════════════════════════════════════════════════════════════════════ */
static void RestoreVtablePatches(void) {
    int i;
    for (i = 1; i <= 15; i++) {
        DWORD vtableAddr = g_levelVtables[i];
        if (!vtableAddr) continue;
        { MEMORY_BASIC_INFORMATION mbi; if (!VirtualQuery((void*)vtableAddr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (DWORD)mbi.BaseAddress + mbi.RegionSize < vtableAddr + 0x8C) continue; }
        DWORD oldProtect;
        /* slot 1 */ {
            DWORD *slot = (DWORD *)(vtableAddr + 0x04);
            if (g_origUpdate[i] && *slot == (DWORD)&UniversalBoardUpdate) {
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)g_origUpdate[i];
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
        /* slot 19 */ {
            DWORD *slot = (DWORD *)(vtableAddr + 0x4C);
            if (g_origRaceState[i] && *slot == (DWORD)&UniversalRaceState) {
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)g_origRaceState[i];
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
        /* slot 29 */ {
            DWORD *slot = (DWORD *)(vtableAddr + 0x74);
            if (g_origDispatch[i] && *slot == (DWORD)&UniversalDispatchCollision) {
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)g_origDispatch[i];
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
        /* slot 33 */ {
            DWORD *slot = (DWORD *)(vtableAddr + 0x84);
            if (g_origCreate[i] && *slot == (DWORD)&UniversalCreateDynamicObjects) {
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)g_origCreate[i];
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
        /* slot 24 (6 patched levels + generic table 1) */ {
            int is_two_param = (i==2 || i==5 || i==10 || i==12 || i==13 || i==14);
            if (is_two_param) {
                DWORD *slot = (DWORD *)(vtableAddr + 0x60);
                if (g_origRender[i] && *slot == (DWORD)&UniversalRender) {
                    VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                    *slot = (DWORD)g_origRender[i];
                    VirtualProtect(slot, 4, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), slot, 4);
                } else if (i == 1 && g_origRender[i] && *slot == (DWORD)&UniversalRenderAdaptive) {
                    VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                    *slot = (DWORD)g_origRender[i];
                    VirtualProtect(slot, 4, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), slot, 4);
                }
            }
        }
        /* slot 34 (all 15) */ {
            DWORD *slot = (DWORD *)(vtableAddr + 0x88);
            if (g_origSlot34[i] && *slot == (DWORD)&UniversalSlot34Touch) {
                VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                *slot = (DWORD)g_origSlot34[i];
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
        }
    }
    /* Row 25 diag: restore Sky-dtor probe (verify-before-write). */
    {
        DWORD *slot = (DWORD *)0x4D0FC8;
        if (g_origSkyDtorSlot && !IsBadReadPtr(slot, 4) && *slot == (DWORD)&SkyDtorWrapper) {
            DWORD oldProtect;
            if (VirtualProtect(slot, 4, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *slot = g_origSkyDtorSlot;
                VirtualProtect(slot, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), slot, 4);
            }
            g_origSkyDtorSlot = 0;
        }
    }
}

static void RestoreAdvanceRaceHook(void) {
    if (!g_moduleBase) return;
    unsigned char *orig = (unsigned char *)(g_moduleBase + 0x00027080);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) goto freetrap;
    if (IsBadReadPtr(orig, 5)) goto freetrap;
    if (orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)&Hook_AdvanceRace) {
            /* Known prologue (binary-verified): mov eax,fs:[0]. */
            static const unsigned char prologue[6] = {0x64,0xA1,0x00,0x00,0x00,0x00};
            DWORD oldProtect;
            if (VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, prologue, 6);
                VirtualProtect(orig, 6, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 6);
            }
        }
    }
freetrap:
    if (g_advanceTrampoline) { VirtualFree(g_advanceTrampoline, 0, MEM_RELEASE); g_advanceTrampoline = NULL; }
    g_origAdvanceRace = NULL;
}

static void RestoreCtorHook(void) {
    if (!g_moduleBase) return;
    unsigned char *orig = (unsigned char *)(g_moduleBase + 0x000273E0);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(orig, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) goto freetrap;
    if (IsBadReadPtr(orig, 6)) goto freetrap;
    if (orig[0] == 0xE9) {
        DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
        if (cur == (DWORD)&Hook_UniversalConstructor) {
            /* Known bytes (install-verified): FF 52 48 8B 4E 04. */
            static const unsigned char orig6[6] = {0xFF,0x52,0x48,0x8B,0x4E,0x04};
            DWORD oldProtect;
            if (VirtualProtect(orig, 6, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                memcpy(orig, orig6, 6);
                VirtualProtect(orig, 6, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), orig, 6);
            }
        }
    }
freetrap:
    if (g_ctorTrampoline) { VirtualFree(g_ctorTrampoline, 0, MEM_RELEASE); g_ctorTrampoline = NULL; }
}

static void RestoreFileFallbackHook(void) {
    HMODULE exe = GetModuleHandleA(NULL);
    if (!exe || IsBadReadPtr(exe, 0x100)) return;
    PIMAGE_DOS_HEADER dos = (PIMAGE_DOS_HEADER)exe;
    if (dos->e_magic != 0x5A4D) return;
    PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)((char*)exe + dos->e_lfanew);
    if (IsBadReadPtr(nt, sizeof(IMAGE_NT_HEADERS))) return;
    if (nt->Signature != 0x00004550) return;
    DWORD importRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRVA) return;
    PIMAGE_IMPORT_DESCRIPTOR imp = (PIMAGE_IMPORT_DESCRIPTOR)((char*)exe + importRVA);
    for (; imp->Name; imp++) {
        char *dllName = (char*)exe + imp->Name;
        if (!dllName || IsBadReadPtr(dllName, 8)) continue;
        if (my_stricmp(dllName, "KERNEL32.dll") != 0 && my_stricmp(dllName, "kernel32.dll") != 0) continue;
        PIMAGE_THUNK_DATA thunk = (PIMAGE_THUNK_DATA)((char*)exe + imp->FirstThunk);
        PIMAGE_THUNK_DATA origThunk = (PIMAGE_THUNK_DATA)((char*)exe + imp->OriginalFirstThunk);
        int useOrig = (imp->OriginalFirstThunk != 0);
        for (; thunk->u1.Function; thunk++, origThunk++) {
            PIMAGE_THUNK_DATA nameThunk = useOrig ? origThunk : thunk;
            if (IMAGE_SNAP_BY_ORDINAL(nameThunk->u1.Ordinal)) continue;
            PIMAGE_IMPORT_BY_NAME byName = (PIMAGE_IMPORT_BY_NAME)((char*)exe + nameThunk->u1.AddressOfData);
            if (IsBadReadPtr(byName, 4)) continue;
            char *funcName = (char*)byName->Name;
            if (!funcName || IsBadReadPtr(funcName, 4)) continue;
            DWORD oldProtect;
            if (strcmp(funcName, "CreateFileA")==0 && g_origCreateFileA &&
                thunk->u1.Function == (DWORD)Hook_CreateFileA) {
                VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                thunk->u1.Function = (DWORD)g_origCreateFileA;
                VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
            } else if (strcmp(funcName, "CreateFileW")==0 && g_origCreateFileW &&
                thunk->u1.Function == (DWORD)Hook_CreateFileW) {
                VirtualProtect(&thunk->u1.Function, 4, PAGE_EXECUTE_READWRITE, &oldProtect);
                thunk->u1.Function = (DWORD)g_origCreateFileW;
                VirtualProtect(&thunk->u1.Function, 4, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, 4);
            }
        }
    }
    g_origCreateFileA = NULL;
    g_origCreateFileW = NULL;
}

/* Catapult-fling hook (0x438179: E8 A2 A8 FC FF -> E9 Hook_CatapultFling).
 * Verify-ours-before-write, same discipline as the other restores.
 * Found missing from RestoreAllHooks (v38 audit): after FreeLibrary the
 * E9 would jump into unmapped DLL memory. */
static void RestoreCatapultFlingHook(void) {
    if (!g_moduleBase || !g_catFlingTramp) return;
    {
        DWORD targetAddr = g_moduleBase + 0x00038179;
        unsigned char *orig = (unsigned char *)targetAddr;
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(orig, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
            !IsBadReadPtr(orig, 5) && orig[0] == 0xE9) {
            DWORD cur = (DWORD)orig + 5 + *(DWORD *)(orig + 1);
            if (cur == (DWORD)&Hook_CatapultFling) {
                /* Stock bytes at 0x438179 (install-verified): E8 A2 A8 FC FF */
                static const unsigned char stock[5] = {0xE8,0xA2,0xA8,0xFC,0xFF};
                DWORD oldProtect;
                if (VirtualProtect(orig, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
                    memcpy(orig, stock, 5);
                    VirtualProtect(orig, 5, oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), orig, 5);
                }
            }
        }
    }
    VirtualFree(g_catFlingTramp, 0, MEM_RELEASE);
    g_catFlingTramp = NULL;
}

static void RestoreAllHooks(void) {
    RestoreCatapultFlingHook();
    Ui_RestoreBannerHooks();
    RestoreVtablePatches();
    RestoreAdvanceRaceHook();
    RestoreCtorHook();
    RestoreFileFallbackHook();
    RestoreMeshworldPathHook();
    RestoreFlagRenderHook();
    RestoreBoardCtorHooks();
    RestoreAllocSizes();
    /* Drop ext bindings (heap dies with the process; tidy for FreeLibrary). */
    { int i; for (i = 0; i < MAX_EXT_MAP; i++) {
        if (g_extMap[i].ext) {
            Gm_FreeDynamic(g_extMap[i].ext); /* v39 cabinet */
            if (HeapValidate(GetProcessHeap(), 0, g_extMap[i].ext))
                HeapFree(GetProcessHeap(), 0, g_extMap[i].ext);
        }
        g_extMap[i].board = NULL; g_extMap[i].ext = NULL;
        g_extMap[i].feat = 0; g_extMap[i].extSize = 0; g_extMap[i].boardSize = 0;
    } }
}

BOOL WINAPI Gm_BassDllMainUnused(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        CreateThread(NULL, 0, PatchThread, NULL, 0, NULL);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        RestoreAllHooks();
    }
    return TRUE;
}
