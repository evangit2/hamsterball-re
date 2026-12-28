/* Chapter 5 - S1Ensure helpers + UniversalCreateDynamicObjects
 * (Global Mod: Gm_CreateSlot fwd decl — defined in gm_11_dynamic.c) */
static int Gm_CreateSlot(void *board, void *ext, int type, float x, float y, float z, float rx, float ry, float rz, void *obj, const char *s1name);
void Gm_LogSkip(const char *line);
static void Gm_SetSlotRender(void *ext, int type, int idx, void *render);
static void *Gm_DynSlotPtr(void *ext, int type, int idx);
static int *Gm_DynCounts(void *ext); /* gm_11: census counts [type] (idx0-slot gate) */
static void Gm_LogCreated(const char *line);
/* ═══════════════════════════════════════════════════════════════════════════
 /* Universal CreateDynamicObjects (Slot 33) — replaces all 15 per-level handlers
  *
  * Matches S1 object names and calls the appropriate ctor directly
  * (no delegation to originals — the originals only know their own level's
  * names). This enables cross-level object injection: any object from any
  * level can be used on any other level, driven by the loaded file's S1 refs.
  * ═══════════════════════════════════════════════════════════════════════════ */

/* Board app pointer with fallback: native per-level ctors leave board+0x878
 * as 0 at runtime, so create-time loaders use the app captured in Logic. */
static DWORD GetBoardApp(void *board) {
    extern int g_lastAppParam;
    DWORD app = *(DWORD *)((char *)board + BOARD_APP_PTR);
    if (!app) app = (DWORD)g_lastAppParam;
    return app;
}

/* Board object-slot validation. IsBadReadPtr alone is unreliable: malloc
 * garbage that happens to be mapped passes it (Tower +0x4378 = 0x03000000
 * hung Stands_ctor in a 4-billion-iteration clone loop, 2026-10-22).
 * Real game objects have a vtable in the exe image; garbage does not.
 * Tower content (no native ctor) never trusts board slots — ext owns them. */
/* Ship-shape feature gates (Expert slot-1 stabilization 2026-11-01):
 * - EXPERT_FANS_ON = 0 (deferred): LFL fans update + render fine in
 *   isolation, but crash post-Scene_Update render when combined with the
 *   full Expert set ( combinatorial, still open; needs Windows RE ).
 * - EXPERT_MIRRORS_ON = 0 (deferred): mirroring LFL objs into WarmUp
 *   board slots (+0x436C/+0x4370/+0x4374/+0x4FD4) crashes shared-code
 *   readers that expect WarmUp's occupants; WarmUp's values are safe.
 * All other Expert classes build unconditionally (presence-gated inits). */
static int g_enableExpertFans = 1;
static int g_enableExpertMirrors = 0;
static int BoardMeshOrZero(void *board, DWORD slotOff) {
    /* v13.26: universal (replicated) boards never ran the native static
     * preload, so their slots hold allocator garbage that can pass
     * IsBadReadPtr — always ext-load there (CATAPULT pattern). Keyed on the
     * native-ctor flag, not on FEAT_WINDMILL (which is now armed only by
     * actual WINDMILL/CHOMPER S1s). Native-built boards keep trusting
     * their preloads. The old content==5 gate missed file-swapped Tower
     * (content reads 1), trusting Warm-Up-replicated garbage. */
    { void *be = GetBoardExt(board);
      if (!be || !*(int *)((char *)be + UNI_NATIVE_CTOR)) return 0; }
    int v = *(int *)((char *)board + slotOff);
    if (!v || IsBadReadPtr((void *)v, 4)) return 0;
    { int vt = *(int *)v;
      if (vt < 0x400000 || vt >= 0x500000) return 0; }
    return v;
}

static void* S1EnsureMeshWorld(void* board, void* ext, DWORD offset, const char* path) {
    void* cur = *(void**)((char*)ext + offset);
    if (cur) return cur;
    DWORD app = GetBoardApp(board);
    if (!app || IsBadReadPtr((void*)app, 0x200)) return NULL;
    void* gfx = *(void**)((char*)app + 0x174);
    if (!gfx || !g_operatorNew || !g_LevelMeshWorldCtor) return NULL;
    void* mem = g_operatorNew(0x10D0);
    if (!mem) return NULL;
    void* mw = g_LevelMeshWorldCtor(mem, gfx, path);
    if (mw) *(void**)((char*)ext + offset) = mw;
    return mw;
}
static void* S1EnsureRender(void* board, void* ext, DWORD renderOff, DWORD meshOff) {
    void* cur = *(void**)((char*)ext + renderOff);
    if (cur) return cur;
    void* mesh = *(void**)((char*)ext + meshOff);
    if (!mesh || !g_operatorNew || !g_LevelRenderCtor) return NULL;
    void* mem = g_operatorNew(0x10D0);
    if (!mem) return NULL;
    void* robj = g_LevelRenderCtor(mem, mesh);
    if (robj) *(void**)((char*)ext + renderOff) = robj;
    return robj;
}
void* S1EnsureMeshNodeShim(void* board, void* ext, DWORD offset, const char* path);
static void* S1EnsureMeshNode(void* board, void* ext, DWORD offset, const char* path) {
    void* cur = *(void**)((char*)ext + offset);
    if (cur) return cur;
    DWORD app = GetBoardApp(board);
    if (!app || IsBadReadPtr((void*)app, 0x200)) return NULL;
    void* gfx = *(void**)((char*)app + 0x174);
    if (!gfx || !g_operatorNew || !g_MeshNodeCtor) return NULL;
    void* mem = g_operatorNew(0x18);
    if (!mem) return NULL;
    void* node = g_MeshNodeCtor(mem, gfx, path);
    if (node) *(void**)((char*)ext + offset) = node;
    return node;
}
void* S1EnsureMeshNodeShim(void* board, void* ext, DWORD offset, const char* path) {
    return S1EnsureMeshNode(board, ext, offset, path);
}
static void* S1EnsureSprite(void* board, void* ext, DWORD offset, const char* path) {
    void* cur = *(void**)((char*)ext + offset);
    if (cur) return cur;
    DWORD app = GetBoardApp(board);
    if (!app || IsBadReadPtr((void*)app, 0x200)) return NULL;
    void* gfx = *(void**)((char*)app + 0x174);
    if (!gfx || !g_operatorNew || !g_SpriteCtor) return NULL;
    void* mem = g_operatorNew(0x110);
    if (!mem) return NULL;
    void* spr = g_SpriteCtor(mem, gfx, path);
    if (spr) *(void**)((char*)ext + offset) = spr;
    return spr;
}

extern float *(__thiscall *g_AthenaHashTableLookup)(void *hashTable, float *out, const char *key, char *found);
/* Saw park helper: native SawBladeSetVariant (0x434AB0) hash-lookups
 * "SAW1-BREAK"/"SAW2-BREAK" in board+0x8AC and derefs the result with
 * no NULL check - missing ref = crash at creation. Probe first via
 * g_AthenaHashTableLookup (found byte); if present call native variant,
 * else park boundary 100000 units ahead on travel axis + set break
 * triggered flag (+0x110C=1) so Update never fires the NULL break call.
 * Saw1: dir=1 travels -Z (break when pos.z < bound.z) -> bound.z = z-100000.
 * Saw2: dir=2 travels +X (break when pos.x > bound.x) -> bound.x = x+100000,
 * plus native +0x10EC=-45.0f (0xC2B40000) that SetVariant(2) also sets. */
static void Gm_SawParkIfNoBreak(void *board, void *obj, int variant, float x, float y, float z) {
    float bk[3]; char fnd = 0; int has = 0;
    void *ht = *(void **)((char *)board + BOARD_MESHWORLD);
    if (g_SawBladeSetVariant) {
        if (ht && g_AthenaHashTableLookup) {
            g_AthenaHashTableLookup(ht, bk, variant == 1 ? "SAW1-BREAK" : "SAW2-BREAK", &fnd);
            has = (fnd != 0);
        }
        if (has) { g_SawBladeSetVariant(obj, variant); return; }
        *(int *)((char *)obj + 0x10F8) = variant;
        if (variant == 2) *(int *)((char *)obj + 0x10EC) = 0xC2B40000;
        *(float *)((char *)obj + 0x1100) = (variant == 2) ? x + 100000.0f : x;
        *(float *)((char *)obj + 0x1104) = y;
        *(float *)((char *)obj + 0x1108) = (variant == 2) ? z : z - 100000.0f;
        *(unsigned char *)((char *)obj + 0x110C) = 1;
        { char lg[160]; wsprintfA(lg, "[saw] SAW%d-BREAK missing: parked boundary (no bridge break)", variant); Gm_LogSkip(lg); }
    }
}


void __thiscall UniversalCreateDynamicObjectsImpl(void *board, char *name, void *out1, void *out2, int *s1data) {
    /* OUT-PARAM RULE (binary-verified 2026-11-10, objdump Tower 0x40D7C0):
     * mirror the native create's tail stores verbatim. Tower sets out-params
     * for CATAPULT/MACE/DRAWBRIDGE (out1=obj, out2=obj+0x10D4) and WINDMILL
     * (out1=board+0x437C mesh, out2=render); only CHOMPER leaves them zero.
     * Zeroing a native-set out-param drops the object from CD4 =
     * invisible-but-audible (Up lifters, Tower windmill). */
    if (!name || !out1 || !out2 || !s1data) return;
    int level = GetCurrentLevel(board);
    if (level == 0 || level > 15) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
    void* ext = EnsureBoardExt(board);
    if (!ext) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
    /* Single classification per S1: all downstream routing uses KIND
     * (delegate bypass, mirrors), never raw name compares. */
    int skind = S1KindFor(name);
    if (my_stricmp(name, "SAW") == 0 || my_stricmp(name, "SAW2") == 0) {
        char md[128]; wsprintfA(md, "SAWSEE name=%s level=%d", name, level); ToobDiag(md);
    }

    /* Retired: native create fast path (no native-built boards exist; every
     * S1 builds through the mirrors below, presence-routed by name/kind). */

    {
        char dbg[256];
        wsprintfA(dbg, "CreateDynamicObjects: level=%d name='%.64s' board=0x%08X s1data=0x%08X", level, name, (DWORD)board, (DWORD)s1data);
        DebugLog(dbg);
    }

    DWORD app = GetBoardApp(board);
    int difficulty = (app && !IsBadReadPtr((void*)app, 0x500)) ? *(int *)(app + APP_DIFFICULTY) : 0;
    int meshWorld = *(int *)((char *)board + BOARD_MESHWORLD);

    /* Extract position from S1 data: +4=X, +8=Y, +0xC=Z, +0x10=X2, +0x14=Y2, +0x18=Z2 */
    float x = *(float *)(s1data + 1);
    float y = *(float *)(s1data + 2);
    float z = *(float *)(s1data + 3);
    float x2 = *(float *)(s1data + 4);
    float y2 = *(float *)(s1data + 5);
    float z2 = *(float *)(s1data + 6);
    float fparam = *(float *)(s1data + 5);  /* same as y2 for some ctors */
    /* S1X2 diag (v13.40): log the raw triple2 + next 3 dwords as ints to
     * identify the runtime S1 layout at +0x10 (NaN axle mystery). */
    {
        char xb[160];
        wsprintfA(xb, "S1X2 %s s1=%d,%d,%d n1=%d n2=%d n3=%d",
            name, *(int *)(s1data + 4), *(int *)(s1data + 5),
            *(int *)(s1data + 6), *(int *)(s1data + 7),
            *(int *)(s1data + 8), *(int *)(s1data + 9));
        ImpDiag(xb);
    }

    void *obj = NULL;
    int renderOut = 0;

    /* ── SECRET / SECRETUNLOCK (shared CreateSecretObjects, Ghidra-verified 2026-09-11) ──
     * Native order: SECRETUNLOCK (12-char match) first, then SECRET (6-char).
     * Gate: difficulty != 0 && App+0x234 == 0 && profile(App+0x220)+0x11 == 0.
     * Mesh: App+0x580 for UNLOCK, App+0x57c for SECRET.
     * Secret_ctor(mem, board, x,y,z, mesh), size 0x10EC; appends to board+0xCD4,
     * meshdb+0x1C, board+0x8B0+0x18 (render at obj+0x10E0), board+0x2578.
     * Returns 0,0 (native per-level create ignores SECRET S1s; shared fn owns them). */
    if (my_strnicmp(name, "SECRETUNLOCK", 12) == 0 || my_strnicmp(name, "SECRET", 6) == 0) {
        int isUnlock = (my_strnicmp(name, "SECRETUNLOCK", 12) == 0);
        if (difficulty != 0 && app && !IsBadReadPtr((void*)app, 0x600) && g_SecretCtor &&
            g_operatorNew && g_AthenaListAppend && *(char *)(app + 0x234) == 0) {
            DWORD profile = *(DWORD *)(app + 0x220);
            if (profile && !IsBadReadPtr((void*)profile, 0x20) && *(char *)(profile + 0x11) == 0) {
                void *seMesh = *(void **)((char *)app + (isUnlock ? 0x580 : 0x57C));
                if (seMesh) {
                    void *seMem = g_operatorNew(0x10EC);
                    if (seMem) {
                        float meshBits;
                        memcpy(&meshBits, &seMesh, 4);
                        void *sobj = g_SecretCtor(seMem, (int)board, x, y, z, meshBits);
                        if (sobj) {
                            void *seRend = *(void **)((char *)sobj + 0x10E0);
                            if (ext) {
                                int sidx = Gm_CreateSlot(board, ext, 16, x, y, z, x2, y2, z2, sobj, name);
                                if (sidx == 0) {
                                    *(void **)((char *)ext + UNI_SECRET_OBJ) = sobj;
                                    *(void **)((char *)ext + UNI_SECRET_RENDER) = seRend;
                                    *(float *)((char *)ext + UNI_SECRET_ROT_X) = x2;
                                    *(float *)((char *)ext + UNI_SECRET_ROT_Y) = y2;
                                    *(float *)((char *)ext + UNI_SECRET_ROT_Z) = z2;
                                    *(float *)((char *)ext + UNI_SECRET_ANGLE) = 0.0f;
                                    *(int *)((char *)ext + UNI_SECRET_FLAG) = 0;
                                } else if (sidx > 0) {
                                    Gm_SetSlotRender(ext, 16, sidx, seRend);
                                }
                            }
                            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0xCD4), (int)sobj);
                            if (meshWorld && !IsBadReadPtr((void*)meshWorld, 0x500)) {
                                DWORD mdb = *(DWORD *)((char *)meshWorld + 0x480);
                                if (mdb && !IsBadReadPtr((void*)mdb, 0x30))
                                    g_AthenaListAppend((void*)(mdb + 0x1C), (int)sobj);
                            }
                            DWORD b8b0 = *(DWORD *)((char *)board + 0x8B0);
                            if (b8b0 && !IsBadReadPtr((void*)b8b0, 0x30))
                                g_AthenaListAppend((void*)(b8b0 + 0x18), ((DWORD*)sobj)[0x438]);
                            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)sobj);
                        }
                    }
                }
            }
        }
        *(int*)out1 = 0; *(int*)out2 = 0;
        return;
    }

    /* ── TIPPER (any race carrying TIPPER S1s) ── */
    // S1 ensure for swapped files

    if (skind == K_TIPPER && difficulty != 0) {
        S1EnsureMeshWorld(board, ext, UNI_TIPPER_MESH, "Levels\\Level3-Tipper");
        S1EnsureRender(board, ext, UNI_TIPPER_RENDER, UNI_TIPPER_MESH);
        int meshOff = UNI_TIPPER_MESH;
        int renderOff = UNI_TIPPER_RENDER;
        int meshVal = *(int*)((char*)ext + meshOff);
        if (!meshVal) { DebugLog("TIPPER: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "TIPPER", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        {
            char dbg[256];
            wsprintfA(dbg, "TIPPER: meshOff=0x%X meshVal=0x%X renderOff=0x%X renderVal=0x%X level=%d rot=%d,%d,%d",
                      meshOff, meshVal, renderOff, *(int*)((char*)ext + renderOff), level, (int)x2,(int)y2,(int)z2);
            DebugLog(dbg);
        }
        /* The RenderCtor product's +0x434 node is NULL, so the bridge-style
         * [0x16]/[0x15] trampoline draw no-ops on it. Share the mesh's node
         * (MeshWorldCtor inits it) so the render actually draws. */
        {
            DWORD rObj = *(DWORD *)((char *)ext + UNI_TIPPER_RENDER);
            DWORD mObj = *(DWORD *)((char *)ext + UNI_TIPPER_MESH);
            if (rObj && mObj && !IsBadReadPtr((void *)rObj, 0x440) && !IsBadReadPtr((void *)mObj, 0x440)) {
                DWORD mNode = *(DWORD *)((char *)mObj + 0x434);
                DWORD rNode = *(DWORD *)((char *)rObj + 0x434);
                if (mNode && !rNode && !IsBadReadPtr((void *)mNode, 4))
                    *(DWORD *)((char *)rObj + 0x434) = mNode;
            }
        }
        void *mem = g_operatorNew(0x1104);
        if (mem) {
            /* Mirror into the native mesh slot first (native Dizzy create
             * reads board+0x436C as the Tipper_ctor mesh arg). */
            if (BoardHasOffset(board, 0x436C, 4)) {
                int natM = *(int *)((char *)board + 0x436C);
                if (!natM || IsBadReadPtr((void *)natM, 4))
                    *(int *)((char *)board + 0x436C) = meshVal;
            }
            obj = g_TipperCtor(mem, (int)board, meshVal);
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x436], &x, 4); memcpy(&o[0x437], &y, 4); memcpy(&o[0x438], &z, 4);
            memcpy(&o[0x439], &x2, 4); memcpy(&o[0x43A], &y2, 4); memcpy(&o[0x43B], &z2, 4);
            /* REVIEW FIX: ext mirror is singleton-only (type-0 census
             * gate); per-obj euler already in o[0x439..B] above. */
            if (ext && !(Gm_DynCounts(ext) && Gm_DynCounts(ext)[0] > 0)) {
                *(float*)((char*)ext + UNI_TIPPER_ROT_X) = x2;
                *(float*)((char*)ext + UNI_TIPPER_ROT_Y) = y2;
                *(float*)((char*)ext + UNI_TIPPER_ROT_Z) = z2;
            }
            void *vmem = g_operatorNew(0x10D0);
            if (vmem) {
                /* NATIVE-EXACT (2026-11-03): Dizzy_CreateDynamicObjects passes
                 * board+0x4370 (the Level3-Tipper RENDER) to TipperVisual_ctor,
                 * not the mesh. The render carries the tree/S6 arrangement the
                 * clone + collision expect; mesh-sourced visses render but stay
                 * hollow (ball passes through). Fall back to mesh only if the
                 * render is missing. */
                DWORD rVal = *(DWORD *)((char *)ext + UNI_TIPPER_RENDER);
                void *visSrc = (rVal && !IsBadReadPtr((void *)rVal, 0x440))
                    ? (void *)rVal : meshVal;
                if (BoardHasOffset(board, 0x4370, 4)) {
                    int natR = *(int *)((char *)board + 0x4370);
                    if ((!natR || IsBadReadPtr((void *)natR, 4)) && visSrc == (void *)rVal)
                        *(int *)((char *)board + 0x4370) = (int)rVal;
                }
                void *vis = g_TipperVisualCtor(vmem, visSrc);
                o[0x435] = (DWORD)vis;
                if (g_TipperVisualAttach) g_TipperVisualAttach(vis, (void*)obj);
                /* ENGINE REGISTRATION PULLED (tip18): appending vis to
                 * board+0x8B0+0x18 lets the base render draw it, but the vis
                 * as built (trees cloned from the minimal Level3-Tipper)
                 * crashes the engine renderer. Do NOT re-enable without a
                 * drawable vis. */
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Store pose for the mesh draw (no 0x2578 walk at draw time). */
            if (ext) {
                int pn = *(int *)((char *)ext + UNI_TIPPER_POSE_N);
                if (pn >= 0 && pn < 8) {
                    float *pp = (float *)((char *)ext + UNI_TIPPER_POSES + pn * 16);
                    pp[0] = x; pp[1] = y; pp[2] = z; pp[3] = y2;
                    *(int *)((char *)ext + UNI_TIPPER_POSE_N) = pn + 1;
                }
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 0, x, y, z, x2, y2, z2, obj, name);
        OrBoardFeat(board, FEAT_TIPPER_VIS);
        OrBoardFeat(board, FEAT_SWIRL);
        /* NATIVE BUGFIX: Dizzy_CreateDynamicObjects leaves out1/out2
         * UNTOUCHED for TIPPER (gluebie returns obj). The S1 dispatcher
         * appends out1 to the scene-drawn list; untouched = never drawn =
         * invisible planks (vanilla quirk). Return obj like gluebie does.
         * (No double-append: out1 goes to the scene list, not 0x2578.) */
        *(int*)out1 = (int)obj; *(int*)out2 = 0;
        return;
    }


    /* ── WATERWHEEL (Dizzy) ── */
    if (my_strnicmp(name, "WATERWHEEL", 10) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_MESH_0, "Levels\\Level3-WaterWheel");
        S1EnsureRender(board, ext, UNI_MESH_1, UNI_MESH_0);
        /* REVIEW FIX (two wheels, different rotations): singleton
         * mirrors are drawer-0-only. Later wheels keep their own
         * drawer [3..8] (step3a-multi + exact embed resolve per-wheel);
         * only the census-count slot gate decides: runs before
         * Gm_CreateSlot below, counts[type]>0 means drawer 0 exists.
         * Census is S1-count based; unscanned late S1s (counts==0 for
         * a second create before any scan) fall back to overwrite —
         * same as pre-fix behavior, no worse. */
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[1] > 0)) {
            *(float *)((char *)ext + UNI_WHEELEMBED_X) = x;
            *(float *)((char *)ext + UNI_WHEELEMBED_Y) = y;
            *(float *)((char *)ext + UNI_WHEELEMBED_Z) = z;
            *(float*)((char*)ext + UNI_WATER_ROT_X) = x2;
            *(float*)((char*)ext + UNI_WATER_ROT_Y) = y2;
            *(float*)((char*)ext + UNI_WATER_ROT_Z) = z2;
        }
        /* Native slots retired (Phase B 2026-11-26, Dizzy-verified): the
         * mod reads ext mirrors everywhere; nothing native consumes the
         * board slots. */
        if (!obj) { obj = *(void **)((char *)ext + UNI_MESH_0); renderOut = *(int *)((char *)ext + UNI_MESH_1); }
        *(DWORD *)((char *)ext + UNI_JUDGE_LIST) = 0;
        OrBoardFeat(board, FEAT_SWIRL);
        {
            char dbg[256];
            wsprintfA(dbg, "WATERWHEEL: pos=%d,%d,%d rot=%d,%d,%d feat SWIRL auto-enabled", (int)x,(int)y,(int)z,(int)x2,(int)y2,(int)z2);
            DebugLog(dbg);
        }
        if (ext) Gm_CreateSlot(board, ext, 1, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── SWIRL (Dizzy) ── */
    if (my_strnicmp(name, "SWIRL", 5) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_MESH_6, "Levels\\Level3-Swirl");
        S1EnsureRender(board, ext, UNI_MESH_7, UNI_MESH_6);
        /* Original: obj = board+0x4BC4 (Swirl mesh), renderOut = board+0x4BC8 (render obj)
         * Mod: Swirl mesh at UNI_MESH_6 (0x85F8), render at UNI_MESH_7 (0x85FC) */
        /* Store swirl position for step3b mesh rotation.
         * REVIEW FIX: singleton mirrors are drawer-0-only (see
         * WATERWHEEL note above); type-2 census slot gates. */
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[2] > 0)) {
            *(float *)((char *)ext + UNI_MESH_15) = x;
            *(float *)((char *)ext + UNI_MESH_12) = y;
            *(float *)((char *)ext + UNI_MESH_13) = z;
            *(float *)((char *)ext + UNI_SWIRL_ROT_X) = x2;
            *(float *)((char *)ext + UNI_SWIRL_ROT_Y) = y2;
            *(float *)((char *)ext + UNI_SWIRL_ROT_Z) = z2;
        }
        /* Native slots retired (Phase B 2026-11-26, Dizzy-verified) —
         * outs come from the ext mirrors (same values the mirrors held). */
        obj = *(void **)((char *)ext + UNI_MESH_6);
        renderOut = *(int *)((char *)ext + UNI_MESH_7);
        OrBoardFeat(board, FEAT_SWIRL);
        // Mirror for legacy OFF_* readers (alias, same addr) — use outer ext, no shadow.
        if (ext && !(Gm_DynCounts(ext) && Gm_DynCounts(ext)[2] > 0)) { *(void**)((char*)ext+OFF_SWIRL_MESH)=obj; *(int*)((char*)ext+OFF_SWIRL_RENDER)=renderOut; *(float*)((char*)ext+OFF_SWIRL_POS_X)=x; *(float*)((char*)ext+OFF_SWIRL_POS_Y)=y; *(float*)((char*)ext+OFF_SWIRL_POS_Z)=z; }
        /* NOTE: Feature_SwirlZones walks the type-3 gluebie drawers
         * (same objects the native board+0x4378 list holds on Dizzy).
         * Ext zones were misplaced (SWIRL S1 pos, not gluebie pos) and
         * are retired. */
        if (ext) Gm_CreateSlot(board, ext, 2, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── GLUEBIE (Dizzy) ── */
    if (my_strnicmp(name, "GLUEBIE", 7) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_GLUEBIE_MESH, "Levels\\Level3-Gluebie");
        if (difficulty == 0) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
        int meshOff = UNI_GLUEBIE_MESH;
        int meshVal = *(int*)((char*)ext + meshOff);
        if (!meshVal) { DebugLog("GLUEBIE: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "GLUEBIE", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Mirror into the native mesh slot (native Dizzy ctor +0x4374;
         * native create reads it as the Gluebie_ctor mesh arg). */
        if (BoardHasOffset(board, 0x4374, 4)) {
            int natM = *(int *)((char *)board + 0x4374);
            if (!natM || IsBadReadPtr((void *)natM, 4))
                *(int *)((char *)board + 0x4374) = meshVal;
        }
        void *mem = g_operatorNew(0x110C);
        if (mem) {
            obj = g_GluebieCtor(mem, (int)board, meshVal);
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x435], &x, 4); memcpy(&o[0x436], &y, 4); memcpy(&o[0x437], &z, 4);
            /* 0x1100 deliberately untouched (native heap behavior parity). */
            /* Prox slow-field center (0x10E0/0x10E4/0x10E8): ctor and
             * create never write it (verified: no 0x10E0+ stores in
             * either), so the Dizzy prox reads stale heap. The visual
             * uses 0x10D4/D8/DC (create triple, proven by correct
             * placement), so these three are free: seed (x,y,z). */
            memcpy((char *)obj + 0x10E0, &x, 4);
            memcpy((char *)obj + 0x10E4, &y, 4);
            memcpy((char *)obj + 0x10E8, &z, 4);
            /* v1.1.0: S1 euler -> obj tail (0x10EC/F0/F4; ctor leaves
             * +0x10F0 as blob phase — tilted gluebies get the manual pose
             * in Feature_GluebiePose, identity keeps ctor phase). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x10EC, &x2, 4);
                memcpy((char *)obj + 0x10F0, &y2, 4);
                memcpy((char *)obj + 0x10F4, &z2, 4);
                /* REVIEW FIX: ext mirror singleton-only (type-3 gate). */
                if (ext && !(Gm_DynCounts(ext) && Gm_DynCounts(ext)[3] > 0)) {
                    *(float *)((char *)ext + UNI_GLUEBIE_ROT_X) = x2;
                    *(float *)((char *)ext + UNI_GLUEBIE_ROT_Y) = y2;
                    *(float *)((char *)ext + UNI_GLUEBIE_ROT_Z) = z2;
                }
            }
            /* Original appends to board+0x4378 (Gluebie list) + board+0x2578 (obj list).
             * UNI_MESH_3 (0x85EC) is a mesh SLOT, not an AthenaList — appending to it
             * clobbers mesh pointers at 0x8620-0x862C via the iter array. */
            g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* board+0x4378 is the native Dizzy gluebie list. Init + append
             * iff no live object owns the slot: Glass smasher X, DFLOOR/
             * mace/spinner/blockdawg mirrors and Master live objects share
             * this offset on other families (their files carry no GLUEBIE
             * S1s, so the slot stays theirs). The GLUEBIE S1 under
             * construction is itself the tar-content proof — no level or
             * content IDs. (Mod proximity walks the ext drawers, so
             * skipping here only drops the vestigial native mirror.) */
            {
                int slotLive = 0;
                if (BoardHasOffset(board, 0x4378, 4)) {
                    int sv = *(int *)((char *)board + 0x4378);
                    if (sv && !IsBadReadPtr((void *)sv, 16)) slotLive = 1;
                }
                if (!slotLive) {
                    if (!(GetBoardFeat(board) & FEAT_GLUEBIE_LIST) && g_AthenaListInit && BoardHasOffset(board, 0x4378, 4)) {
                        if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4378), 0);
                        OrBoardFeat(board, FEAT_GLUEBIE_LIST);
                    }
                    if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x4378), (int)obj);
                }
            }
            /* Gluebie-only boards (custom levels with GLUEBIE but no
             * TIPPER/WATERWHEEL/SWIRL S1) never got FEAT_SWIRL — the slow
             * never ran at all. Gluebies ARE the zones; enable it here. */
            OrBoardFeat(board, FEAT_SWIRL);
            if (ext) { int gi = Gm_CreateSlot(board, ext, 3, x, y, z, x2, y2, z2, obj, name);
                /* Drawer 0 (legacy singleton) has no overflow slot — mirror
                 * its obj so the drawer-driven zone walk sees every gluebie
                 * (bells pattern: UNI_BELL_OBJ + drawers 1+). */
                if (gi == 0 && obj) *(int *)((char *)ext + UNI_GLUEBIE_OBJ) = (int)obj; }
        }
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* Tower bisect neuter REMOVED 2026-10-21 — drawbridge fixed, all live. */
    /* ── CATAPULT (Tower) ──
     * Native: Catapult_ctor(new(0x1108), board, board+0x436C mesh). Mirror
     * our mesh into the native slot (preload gap, same as WINDMILL). */
    if (my_strnicmp(name, "CATAPULT", 8) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_CATAPULT_MESH, "Levels\\Level4-Catapult");
        int meshOff = UNI_CATAPULT_MESH;
        int meshVal = *(int*)((char*)ext + meshOff);
        /* Mirror only a real mesh into a real board (preload never runs under
         * mod; a NULL mirror would clobber the native slot). */
        if (meshVal && BoardHasOffset(board, 0x436C, 4))
            *(int *)((char *)board + 0x436C) = meshVal;
        if (!meshVal) { DebugLog("CATAPULT: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "CATAPULT", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1108);
        if (mem) {
            obj = g_CatapultCtor(mem, (int)board, meshVal);
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x436], &x, 4); memcpy(&o[0x437], &y, 4); memcpy(&o[0x438], &z, 4);
            /* Catapult ctor never inits +10EC (angle), +10F0..F3 (target
             * float incl pad), +10F4 (counter) — native relies on zeroed
             * malloc pages. On a dirty reused heap the shared slot35 update
             * (4342C0) sees angle!=target and poses +10D8 (a Vec3 here, not
             * a ptr) -> crash 0001:00033414. Zero to fresh-heap semantics. */
            if (obj && !IsBadReadPtr((char *)obj + 0x10F8, 0xC)) {
                *(DWORD *)((char *)obj + 0x10EC) = 0;
                *(DWORD *)((char *)obj + 0x10F0) = 0;
                *(DWORD *)((char *)obj + 0x10F4) = 0;
            }
            /* Per-instance fling vector: CATAPULT(up,fwd), e.g.
             * CATAPULT(24.4,-11.2). Bare CATAPULT = Tower default (12,-12).
             * Applied directly at release via the 0x438179 hook. */
            { float vup = 12.0f, vfwd = -12.0f;
              if (name[8] == '(' && !CatapultParseVec(name, &vup, &vfwd)) {
                  Gm_LogSkip("CATAPULT vec parse failed, default (12,-12)");
                  vup = 12.0f; vfwd = -12.0f;
              }
              CatapultSetVec(obj, vup, vfwd);
              /* v1.1.0: S1 euler tilt (fling rotates by Rbase in the
               * 0x438179 override; identity = no-op). Also mirrored to
               * obj tail for the pose pump (+0x1108/0x110C free: ctor
               * writes +0x1104=17.0 only). */
              if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                  CatapultSetRot(obj, x2, y2, z2);
              }
              { char cv[96]; wsprintfA(cv, "CATAPULT vec obj=0x%08X up=%d fwd=%d", (DWORD)obj, (int)(vup * 100.0f), (int)(vfwd * 100.0f)); Gm_LogSkip(cv); } }
            /* Fling profile: obj+0x1100 left at the ctor default 0 (Tower).
             * Master launch behavior is carried by the S1 vector
             * (CATAPULT(34.38,-23.20) in the Master file), not by the
             * native profile byte — matches the original Global Mod. */
            /* Dynamic fling power: CATAPULT<n> S1 suffix = percent of the
             * native 50 (e.g. CATAPULT150 = 75). Stashed here, applied after
             * Launch in E:CATAPULTBOTTOM (Launch always resets 0x10F4 to 50).
             * No suffix = native behavior untouched. */
            { long pct = atol(name + 8); if (pct > 0 && pct <= 1000) CatapultSetPower(obj, (int)pct); }
            int listOff = UNI_CATAPULT_LIST;
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)ext + listOff), (int)obj);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Tower 2nd-lists (0x43B8/0x47D0/0x4BE8/0x5000): init once at the
             * first family S1 build (catapult/mace/drawbridge/trapdoor are
             * the only appenders) — the S1 under construction is the
             * presence proof, no content ID. */
            if (!(GetBoardFeat(board) & FEAT_TOWER_LISTS) && g_AthenaListInit && BoardHasOffset(board, 0x5000, 4)) {
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x43B8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x47D0), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4BE8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x5000), 0);
                OrBoardFeat(board, FEAT_TOWER_LISTS);
            }
            g_AthenaListAppend((void*)((char*)board + 0x43B8), (int)obj); /* native 2nd list (inited Step 9a-extra3) */
            renderOut = o[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 4, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── MACE (Tower) ──
     * Native: Mace_ctor(new(0x110C), board, board+0x4378 mesh). Mirror
     * our mesh into the native slot (preload gap, same as WINDMILL). */
    if (my_strnicmp(name, "MACE", 4) == 0 && difficulty != 0) {
        /* Tower native ctor fills board+0x4378 itself - use it when valid,
         * else fall back to ext load+mirror (other levels / no delegation). */
        int meshVal = BoardMeshOrZero(board, 0x4378);
        if (!meshVal) {
            S1EnsureMeshWorld(board, ext, UNI_MACE_MESH, "Levels\\Level4-Mace");
            meshVal = *(int*)((char*)ext + UNI_MACE_MESH);
            /* Mirror only a real mesh into a real board. */
            if (meshVal && BoardHasOffset(board, 0x4378, 4))
                *(int *)((char *)board + 0x4378) = meshVal;
        }
        if (!meshVal) { DebugLog("MACE: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "MACE", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* YellowLink chain mesh (native Tower ctor +0x4374, MeshNode 0x18).
         * Set whenever MACE S1s are built (presence, not content): the native
         * Tower board ctor provides it, replicated boards don't — and file-
         * swapped Tower skipped it (content!=5), leaving Warm-Up garbage at
         * +0x4374 for native mace code to deref. Shared Meshes asset, safe. */
        if (BoardHasOffset(board, 0x4374, 4)) {
            /* Native Tower (0x41E52A): +0x4374 = MeshNode(Meshes\\YellowLink,
             * 0x471C20) — the chain-link mesh the mace class draws (native
             * 0x438750 bases its render on this board slot). DRAWBRIDGE does
             * NOT share it: native beam draw (0x43F30B) reads +0x4374 as the
             * beam width (float 20.0) and resolves the mesh from the bridge
             * object itself via 0x475AA0 -- no pointer duty. The v39.3x
             * "never load when drawbridge exists" gate left the slot
             * empty/garbage on Tower (drawbridge count>0) = no chains
             * rendered. Load unconditionally; seed when the slot is
             * empty/absent (never clobber a live object). */
            int yExt = *(int *)((char *)ext + UNI_YELLOWLINK_MESH);
            if (!yExt || IsBadReadPtr((void *)yExt, 4)) {
                S1EnsureMeshNode(board, ext, UNI_YELLOWLINK_MESH, "Meshes\\YellowLink");
                yExt = *(int *)((char *)ext + UNI_YELLOWLINK_MESH);
            }
            { void *cur4374 = *(void **)((char *)board + 0x4374);
              /* Tower-after-Megamix crash (0001:00074C37 in 0x471C20):
               * +0x4374 held pane-Z float bits that passed IsBadReadPtr.
               * But native Tower setup ALSO writes 200 (0xC8) there
               * (0x40EC1A) -- an int counter, not a pointer -- and the
               * drawbridge beam reads it as width 20.0f. So: seed ONLY
               * when the slot is NULL or unreadable; a readable value
               * (counter/width/pointer) is native state, leave it.
               * The chain mesh itself lives in ext UNI_YELLOWLINK_MESH;
               * mace slot11 (0x43F3C0) builds the chain transforms from
               * the mace object, not this slot. */
              if (yExt && (!cur4374 || IsBadReadPtr(cur4374, 4)))
                *(int *)((char *)board + 0x4374) = yExt; }
        }
        void *mem = g_operatorNew(0x110C);
        if (mem) {
            /* MACE S1s are Tower maces: always the Tower class ctor
             * (0x438750). Content-keying misrouted file-swapped Tower to the
             * generic ctor (0x437CB0), building malformed objects. */
            if (g_MaceTowerCtor) obj = g_MaceTowerCtor(mem, (int)board, meshVal);
            else obj = g_MaceCtor(mem, (int)board, meshVal);
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x436], &x, 4); memcpy(&o[0x437], &y, 4); memcpy(&o[0x438], &z, 4);
            /* v1.1.0: S1 euler x/y -> obj tail +0x1100/+0x1104 (ctor-free;
             * alloc 0x110C ends at +0x110B, bake flag byte at +0x1108
             * untouched). z2 rides drawer slot [8] only — pose pump
             * reads z2 from the drawer/ext mirror, x2/y2 from obj. */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1100, &x2, 4);
                memcpy((char *)obj + 0x1104, &y2, 4);
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            if (!(GetBoardFeat(board) & FEAT_TOWER_LISTS) && g_AthenaListInit && BoardHasOffset(board, 0x5000, 4)) {
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x43B8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x47D0), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4BE8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x5000), 0);
                OrBoardFeat(board, FEAT_TOWER_LISTS);
            }
            g_AthenaListAppend((void*)((char*)board + 0x5000), (int)obj); /* native 2nd list (inited Step 9a-extra3) */
            g_AthenaListAppend((void*)((char*)ext + UNI_MACE_LIST), (int)obj);
            if (g_AthenaListGetSize((void*)((char*)board + 0x5000)) == 1) {
                o[0x43A] = 0x42A00000; o[0x43D] = 1; o[0x43E] = 0x32;
            }
            /* Mod-built maces have no sound channel (+0x10FC = ctor garbage):
             * the native update would call 0x458EE0 with a wild channel
             * every frame. Gate both sound paths off (silent maces on
             * replicated boards) until a valid channel can be wired. */
            o[0x43E] = 0; o[0x43F] = 0;
            renderOut = o[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 5, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── DRAWBRIDGE (Tower) ──
     * Native: Glass_Level_ctor(new(0x113C), board, board+0x4370 mesh);
     * pos → obj+0x436/7/8; lists board+0x2578 + board+0x4BE8; out=(obj,obj[0x435]).
     * The board+0x4370 slot holds preload garbage under the mod — mirror our
     * mesh into it (same fix as WINDMILL/TURRET). */
    if (my_strnicmp(name, "DRAWBRIDGE", 10) == 0) {
        /* Delegation test DISABLED 2026-10-22: native 0x40D7C0 call suspected
         * in Tower wild-EIP crashes (per-call side effects?). Our own Glass
         * ctor path instead (native-parity per comments below). */
        /* Tower native ctor fills board+0x4370 itself - use when valid. */
        int dExt = BoardMeshOrZero(board, 0x4370);
        if (!dExt) {
            S1EnsureMeshWorld(board, ext, UNI_DRAWBRIDGE_MESH, "Levels\\Level4-Drawbridge");
            dExt = *(int*)((char*)ext + UNI_DRAWBRIDGE_MESH);
            if (dExt && BoardHasOffset(board, 0x4370, 4))
                *(int *)((char *)board + 0x4370) = dExt;
        }
#if 1 /* delegation off 2026-10-22, own Glass path */
        int meshVal = dExt;
        if (!meshVal) { DebugLog("DRAWBRIDGE: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "DRAWBRIDGE", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Native passes board+0x4370 (the plain Drawbridge MeshWorld)
         * as the ctor's 3rd arg (40D987). The ctor (4384A0) copies its
         * +0x480/+0x8/+0x430 into the bridge wrapper and builds the beam
         * from it. Pass the plain MeshWorld (dExt). */
        void *mem = g_operatorNew(0x113C);
        if (mem) {
            obj = g_GlassBridgeCtor(mem, (int)board, (void*)meshVal);
            if (obj && !IsBadReadPtr(obj, 0x1138)) {
                /* Native finder copies the S1 vec (ebx+4) into obj+0x10D8
                 * immediately after the ctor (40D9B1) -- obj+0x10D8, NOT
                 * +0x1108. slot11 (43F080) reads +0x10D8 as its pivot and
                 * builds +0x1108/+0x1114 from +0x10F0/+0x10FC. Writing
                 * +0x1108 instead left +0x10D8 garbage -> slot11 pivot
                 * garbage -> beam degenerate -> wined3d crash ~40s.
                 * slot11 copies +0x10F0->+0x1108 / +0x10FC->+0x1114 then
                 * transforms via 401D60 with the global matrix -- leave
                 * the ctor's lookup results in place (do NOT seed). */
                memcpy((char *)obj + 0x10D8, &x, 4);
                memcpy((char *)obj + 0x10DC, &y, 4);
                memcpy((char *)obj + 0x10E0, &z, 4);
                /* v1.1.0: S1 euler x/y -> obj tail +0x10F8/+0x10FC (slot11
                 * reads/writes +0x10E4/E8 angle, +0x10F0/F4 swing, and
                 * copies +0x10F0->+0x1108 / +0x10FC->+0x1114 brackets —
                 * +0x10FC IS live bracket data, so DO NOT store there).
                 * Free verified: +0x10E4 is angle, +0x10E8 last-drawn,
                 * +0x10EC counter. Only +0x10F8 is untouched by ctor and
                 * slot11. Store x2 at +0x10F8; y2/z2 ride drawer [7]/[8]
                 * (pose pump reads them there). */
                if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                    memcpy((char *)obj + 0x10F8, &x2, 4);
                }
                /* board+0x4374 is NOT a pointer for drawbridge: native
                 * slot18 (0x43F30B) reads it as the beam width float
                 * (20.0) passed to 0x475AA0, which resolves the beam
                 * mesh from this object. Writing dExt there (v39.3x)
                 * made the width a wild float AND stomped the
                 * YellowLink MeshNode. Leave the slot alone. */
            }
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x436], &x, 4); memcpy(&o[0x437], &y, 4); memcpy(&o[0x438], &z, 4);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            if (!(GetBoardFeat(board) & FEAT_TOWER_LISTS) && g_AthenaListInit && BoardHasOffset(board, 0x5000, 4)) {
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x43B8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x47D0), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4BE8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x5000), 0);
                OrBoardFeat(board, FEAT_TOWER_LISTS);
            }
            /* Native 2nd list: required by the update loop (empty list =
             * update crash). Setup kill earlier was the garbage mesh, not this. */
            g_AthenaListAppend((void*)((char*)board + 0x4BE8), (int)obj);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)ext + UNI_DRAWBRIDGE_LIST), (int)obj);
            renderOut = o[0x435];
        }
        if (ext) { int ddi = Gm_CreateSlot(board, ext, 6, x, y, z, x2, y2, z2, obj, name);
            if (ddi > 0) { void *dds = Gm_DynSlotPtr(ext, 6, ddi); if (dds) ((DWORD *)dds)[1] = (DWORD)renderOut; } }
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
#endif
    }

    /* ── WINDMILL (Tower) ──
     * Native (Tower_CreateDynamicObjects, Ghidra 2026-10-21): mesh =
     * pre-loaded board+0x437c (no fresh load), render = Level_RenderCtor,
     * pos → board+0x4380/84/88, RNG(0x168) → board+0x438c, out=(mesh,render). */
    if (my_strnicmp(name, "WINDMILL", 8) == 0) {
        /* BLANK-WORLD BISECT: windmill re-enabled (turret still skipped). */
        /* Native Tower ctor owns +0x437C (mesh) — use it when valid.
         * Native create returns (mesh, render) so the S1 dispatcher registers
         * the mesh in CD4 (objdump 0x40DA30/0x40DCA3: out1=edi mesh). */
        int natMesh = BoardMeshOrZero(board, 0x437C);
        if (natMesh) {
            /* Native preload present (native-ctor boards): build the fresh
             * render from it like native does, don't early-return. */
            int extMeshHad = *(int *)((char *)ext + UNI_WINDMILL_MESH);
            if (!extMeshHad)
                *(int *)((char *)ext + UNI_WINDMILL_MESH) = natMesh;
        }
        /* Native board+0x437C is filled by the static preload our Step 8
         * replaced — under the mod it holds garbage (0xFE...). Mirror our
         * loaded mesh into the native slot so game code sees a valid mesh. */
        S1EnsureMeshWorld(board, ext, UNI_WINDMILL_MESH, "Levels\\Level4-Windmill");
        int extMesh = *(int *)((char *)ext + UNI_WINDMILL_MESH);
        /* Mirror only a real mesh (native preload never runs under the mod,
         * but a NULL mirror would clobber a valid native slot). */
        if (extMesh && BoardHasOffset(board, 0x437C, 4))
            *(int *)((char *)board + 0x437C) = extMesh;
        int mesh = extMesh;
        if (!mesh) { DebugLog("WINDMILL: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "WINDMILL", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x10D0);
        if (mem) {
            void *render = g_LevelRenderCtor(mem, (void*)mesh);
            if (g_TipperVisualAttach) g_TipperVisualAttach(render, (void*)mesh);
            renderOut = (int)render;
            /* Store render obj in dedicated render offset for REND_WINDMILL */
            *(DWORD *)((char *)ext + REND_TOWER_WINDMILL) = (DWORD)render;
        }
        /* Native board slots first (game update reads these), ext mirrors for our driver.
         * Mashup guard: never stomp the Expert spinner list header. */
        /* REVIEW FIX: singleton pos/rot + board slots are drawer-0-only
         * (type-7 census gate; drawers carry their own pos/euler). */
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[7] > 0)) {
            if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
                *(float *)((char *)board + 0x4380) = x;
                *(float *)((char *)board + 0x4384) = y;
                *(float *)((char *)board + 0x4388) = z;
            }
            *(float *)((char *)ext + UNI_WINDMILL_X) = x;
            *(float *)((char *)ext + UNI_WINDMILL_Y) = y;
            *(float *)((char *)ext + UNI_WINDMILL_Z) = z;
            *(float *)((char *)ext + UNI_WINDMILL_ROT_X) = x2;
            *(float *)((char *)ext + UNI_WINDMILL_ROT_Y) = y2;
            *(float *)((char *)ext + UNI_WINDMILL_ROT_Z) = z2;
        }
        if (g_RNG) {
            float ra = (float)RNG_call((void*)0x4F7360, 0, 0x168, 0);
            *(float *)((char *)board + 0x438C) = ra;
            *(float *)((char *)ext + UNI_WINDMILL_ANGLE) = ra;
        }
        /* Native returns (mesh, render): out1=mesh for CD4 registration,
         * out2=fresh render (objdump 0x40DA30 mov ebp + 0x40DCA3 stores).
         * Zeroing out1 dropped the windmill from CD4 = absent. */
        if (ext) Gm_CreateSlot(board, ext, 7, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = mesh; *(int*)out2 = renderOut;
        return;
    }

    /* ── TRAPDOOR (Tower version, by name — always) ──
     * A TRAPDOOR S1 builds the Tower trapdoor, in any file, any slot.
     * Sky's door needs the POPDOOR S1 spelling (see POPDOOR branch) —
     * no inference from neighboring S1s, per explicit design rule. */
    if (my_strnicmp(name, "TRAPDOOR", 8) == 0) {
        void *mem = g_operatorNew(0x10F8);
        if (mem) {
            obj = g_TrapdoorCtor(mem, (int)board);
            { DWORD *oo = (DWORD *)obj; char td[256];
              DWORD tapp = GetBoardApp(board);
              wsprintfA(td, "TRAPDOOR ctor obj=0x%08X vt=0x%08X subD4=0x%08X subD8=0x%08X subDC=0x%08X app594=0x%08X app598=0x%08X app59C=0x%08X app5A0=0x%08X",
                (DWORD)obj,
                obj && !IsBadReadPtr(obj, 4) ? *(DWORD *)obj : 0,
                obj && !IsBadReadPtr((char *)obj + 0x10D4, 4) ? *(DWORD *)((char *)obj + 0x10D4) : 0xDEAD,
                obj && !IsBadReadPtr((char *)obj + 0x10D8, 4) ? *(DWORD *)((char *)obj + 0x10D8) : 0xDEAD,
                obj && !IsBadReadPtr((char *)obj + 0x10DC, 4) ? *(DWORD *)((char *)obj + 0x10DC) : 0xDEAD,
                tapp && !IsBadReadPtr((char *)tapp + 0x594, 4) ? *(DWORD *)((char *)tapp + 0x594) : 0xDEAD,
                tapp && !IsBadReadPtr((char *)tapp + 0x598, 4) ? *(DWORD *)((char *)tapp + 0x598) : 0xDEAD,
                tapp && !IsBadReadPtr((char *)tapp + 0x59C, 4) ? *(DWORD *)((char *)tapp + 0x59C) : 0xDEAD,
                tapp && !IsBadReadPtr((char *)tapp + 0x5A0, 4) ? *(DWORD *)((char *)tapp + 0x5A0) : 0xDEAD);
              Gm_LogSkip(td);
              (void)oo; }
            DWORD *o = (DWORD *)obj;
            memcpy(&o[0x438], &x, 4); memcpy(&o[0x439], &y, 4); memcpy(&o[0x43A], &z, 4);
            /* v1.1.0: S1 euler -> obj rot slots (mirror Tipper layout
             * o[0x439..0x43B] = x2/y2/z2). Native slot11 (0x43F080) reads
             * +0x10E4 as the door angle (0=closed..90=open): tilted doors
             * start posed at the Y-turn so the plank rests tilted; the
             * X/Z components orient the swing plane via the manual pose
             * draw (Feature_TipperVisual pump stands down for tilted
             * doors — see gm_03). Identity leaves every slot 0 (native). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy(&o[0x43B], &x2, 4); memcpy(&o[0x43C], &y2, 4); memcpy(&o[0x43D], &z2, 4);
                *(float *)((char *)obj + 0x10E4) = y2;
                *(float *)((char *)obj + 0x10E8) = y2;
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            if (!(GetBoardFeat(board) & FEAT_TOWER_LISTS) && g_AthenaListInit && BoardHasOffset(board, 0x5000, 4)) {
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x43B8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x47D0), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4BE8), 0);
                if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x5000), 0);
                OrBoardFeat(board, FEAT_TOWER_LISTS);
            }
            g_AthenaListAppend((void*)((char*)board + 0x47D0), (int)obj); /* native 2nd list (inited Step 9a-extra3) */
            g_AthenaListAppend((void*)((char*)ext + UNI_TRAPDOOR_LIST), (int)obj);
            renderOut = o[0x435];
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_TRAPDOOR_MESH_LIST), o[0x436]);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_TRAPDOOR_RENDER_LIST), o[0x437]);
            if (meshWorld) {
                int mw = *(int *)(meshWorld + 0x480);
                if (mw) g_AthenaListAppend((void*)(mw + 0x1C), o[0x436]);
                int ro = *(int *)((char *)board + BOARD_RENDEROBJ);
                if (ro) g_AthenaListAppend((void*)(ro + 0x18), o[0x437]);
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 8, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── CHOMPER (Tower) ── */
    if (my_strnicmp(name, "CHOMPER", 7) == 0) {
        /* Load Chomper mesh if not already loaded */
        S1EnsureMeshNode(board, ext, UNI_CHOMPER_MESH, "Meshes\\Chomper");
        void *chomperMesh = *(void **)((char *)ext + UNI_CHOMPER_MESH);
        if (chomperMesh) *(DWORD *)((char *)ext + REND_TOWER_CHOMPER) = (DWORD)chomperMesh;
        /* Mirror the MeshNode into the native render slot — the clean-room
         * Tower render draws board+0x4390 via vtbl[7] (native 0x40DFA0).
         * Unconditional (TURRET precedent): universal boards never ran the
         * native preload, so the slot is always allocator garbage — a
         * mapped-garbage conditional skip leaves a wild mesh pointer. */
        if (chomperMesh && BoardHasOffset(board, 0x4390, 4))
            *(DWORD *)((char *)board + 0x4390) = (DWORD)chomperMesh;
        /* Native writes board+0x4394/98/9c (game reads these); ext mirrors for our driver.
         * REVIEW FIX: singleton-only (type-9 census gate; drawers carry own pos). */
        float adj = *(float *)(g_moduleBase + 0xCF370);
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[9] > 0)) {
            *(float *)((char *)board + 0x4394) = x;
            *(float *)((char *)board + 0x4398) = y - adj;
            *(float *)((char *)board + 0x439C) = z;
            *(float *)((char *)ext + REND_TOWER_CHOMP_X) = x;
            *(float *)((char *)ext + REND_TOWER_CHOMP_Y) = y - adj;
            *(float *)((char *)ext + REND_TOWER_CHOMP_Z) = z;
        }
        /* v1.1.0: singleton euler mirror (drawers carry slots [6..8]).
         * REVIEW FIX: drawer-0-only (type-9 census gate, as above). */
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[9] > 0)) {
            *(float *)((char *)ext + UNI_CHOMPER_ROT_X) = x2;
            *(float *)((char *)ext + UNI_CHOMPER_ROT_Y) = y2;
            *(float *)((char *)ext + UNI_CHOMPER_ROT_Z) = z2;
        }
        /* Native Tower load/reset (0x40EB57) NaN-arms the jaw: state 0 maps
         * NaN (or <0) to 0.25 and the jaw regrows from there. Base ctor
         * leaves 0x43A0 = 0.0, and 0x0 * 1.2 stays 0 — without this arm
         * the jaw is stuck shut from frame 1 (never bites). */
        if (BoardHasOffset(board, 0x43A0, 4)) *(int *)((char *)board + 0x43A0) = -1;
        if (ext) Gm_CreateSlot(board, ext, 9, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = 0; *(int*)out2 = 0;
        return;
    }

    /* ── TURRET tower (Tower) — not a gun, it's a tower ──
     * Native (Tower_CreateDynamicObjects, Ghidra 2026-10-21):
     *   Stands_ctor(new(0x10D0), board+0x43b4 mesh); Timer_Init(stack);
     *   timer vtbl[2] thiscall (x,y,z by value); Stands vtbl[0x15] thiscall
     *   (ECX=stands, one ptr arg, RET4 — NOT fastcall); Level_RenderCtor;
     *   TipperVisual_Attach; Timer_Cleanup(stack); out=(stands,render). */
    if (my_strnicmp(name, "TURRET", 6) == 0) {
        /* Same preload gap as WINDMILL: board+0x43B4 holds garbage under
         * the mod. Mirror our loaded mesh into the native slot. */
        S1EnsureMeshWorld(board, ext, UNI_TURRET_MESH, "Levels\\Level4-Turret");
        int tExt = *(int *)((char *)ext + UNI_TURRET_MESH);
        /* Mirror only a real mesh into a real board. */
        if (tExt && BoardHasOffset(board, 0x43B4, 4))
            *(int *)((char *)board + 0x43B4) = tExt;
        void *meshPtr = (void *)tExt;
        if (!meshPtr) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x10D0);
        if (mem) {
            int stands = (int)(DWORD)g_StandsCtor(mem, (int)(DWORD)meshPtr);
            char timerBuf[256];
            if (g_TimerInit) g_TimerInit(timerBuf);
            /* Copy position from S1 data to stack struct (matching original) */
            float pos[3];
            pos[0] = x; pos[1] = y; pos[2] = z;
            /* Call TIMER vtable[2] (Gfx_SetPosition) with 3 floats by value */
            DWORD *timerVtbl = *(DWORD **)timerBuf;
            if (timerVtbl) {
                void (__thiscall *timerSetPos)(void*, float, float, float) = (void (__thiscall *)(void*, float, float, float))timerVtbl[2];
                if (timerSetPos) timerSetPos(timerBuf, pos[0], pos[1], pos[2]);
            }
            /* STANDS vtbl[0x15] (slot 21): native thiscall (ECX=stands, one
             * ptr arg, RET4). The old __fastcall here imbalanced the stack
             * and killed Tower setup. */
            DWORD *standsVtbl = *(DWORD **)stands;
            if (standsVtbl) {
                void (__thiscall *fn54)(DWORD, float *) = (void (__thiscall *)(DWORD, float *))standsVtbl[0x15];
                if (fn54) fn54((DWORD)stands, pos);
            }
            void *rmem = g_operatorNew(0x10D0);
            if (rmem) {
                void *render = g_LevelRenderCtor(rmem, (void*)stands);
                if (g_TipperVisualAttach) g_TipperVisualAttach(render, (void*)stands);
                obj = (void*)stands;
                renderOut = (int)render;
                *(DWORD *)((char *)ext + REND_TOWER_TURRET) = (DWORD)render;
                /* v1.1.0: S1 euler mirror (singleton; drawers carry [6..8]).
                 * Render pose is reposed per-frame by Feature_TurretPose
                 * (native draw has no turret-block pose; stand object is
                 * static after create — verified slot11 = ret 0). */
                /* v1.1.5: singleton mirror drawer-0-only (type-10 census
                 * gate, same as WATERWHEEL/WINDMILL class). Second tilted
                 * turret keeps its tilt in its drawer; unposed first-
                 * frame draws of later turrets fall back to baked pose. */
                if (ext && !(Gm_DynCounts(ext) && Gm_DynCounts(ext)[10] > 0)) {
                    *(float *)((char *)ext + UNI_TURRET_ROT_X) = x2;
                    *(float *)((char *)ext + UNI_TURRET_ROT_Y) = y2;
                    *(float *)((char *)ext + UNI_TURRET_ROT_Z) = z2;
                }
            }
            if (g_TimerCleanup) g_TimerCleanup(timerBuf);
        }
        if (ext) Gm_CreateSlot(board, ext, 10, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── BONK (Expert) ──
     * BONKCYLINDER excluded: it starts with BONK but is the Master-race
     * popcylinder (handled in the POPCYLINDER branch below). */
    if (my_strnicmp(name, "BONK", 4) == 0 && my_strnicmp(name, "BONKCYLINDER", 12) != 0 && my_strnicmp(name, "BBRIDGE", 7) != 0 && difficulty != 0) {
        void *mem = g_operatorNew(0x1200);
        if (mem) {
            obj = g_BonkCtor(mem, (int)board, x, y, z);
            /* v1.1.0: S1 euler -> obj tail +0x1140/44/48 (past slot11's
             * +0x1138/3C state; alloc 0x1200). Pose pump stands tilted
             * bonks down from native slot11 (world-axis bob). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1140, &x2, 4);
                memcpy((char *)obj + 0x1144, &y2, 4);
                memcpy((char *)obj + 0x1148, &z2, 4);
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Single canonical bonk slot: board+0x540C (native Master
             * create fills it unconditionally at 0x4123C7; Expert's 0x436C
             * copy was the per-race duplicate — removed, all readers use
             * 0x540C now). Guarded: only fires where the board extends. */
            if (BoardHasOffset(board, 0x540C, 4)) *(void **)((char *)board + 0x540C) = obj;
            /* Bonk obj for the breakable-bridge feature: ext slot, set on
             * any level with a Bonk S1 (presence, never slot/content). */
            { void *bExt2 = GetBoardExt(board); if (bExt2) *(void **)((char *)bExt2 + UNI_BONK_SAVE) = obj; }
            DWORD *o = (DWORD *)obj;
            renderOut = o[0x43E];
            { char bg[192]; wsprintfA(bg, "BONK create s1=%.16s obj=0x%08X visual=0x%08X fc=%d board=0x%08X has=%d size=0x%X", name, (DWORD)obj, renderOut, o ? (int)*(int *)((char *)obj + 0x10FC) : -1, (DWORD)board, BoardHasOffset(board, 0x540C, 4), (unsigned)BoardRecordedSize(board)); Gm_LogSkip(bg); }
            int storeOff = UNI_BONK_MESH;
            void* bExt = GetBoardExt(board); if(!bExt) bExt=EnsureBoardExt(board);
            if(bExt) *(void **)((char *)bExt + storeOff) = obj;
        }
        if (ext) Gm_CreateSlot(board, ext, 11, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── FAN (Expert) ── */
    if (my_strnicmp(name, "FAN", 3) == 0 && difficulty != 0) {
        /* Ship state: fans deferred because full-set Expert crashes are
         * still open. Keep the native-shape creation path intact. */
        if (!g_enableExpertFans) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1188);
        if (mem) {
            obj = g_FanCtor(mem, (int)board, x, y, z, fparam);
            /* v1.1.0: S1 euler x/z -> obj tail +0x1118/+0x111C (ctor writes
             * +0x10E0 yaw, +0x10E8 0.5, +0x10EE flag, +0x10F0 500.0,
             * +0x10FC/+0x10F8 zero; +0x1118 free). y rides drawer [7]
             * (fparam yaw already in ctor). Pose pump reads all three. */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1118, &x2, 4);
                memcpy((char *)obj + 0x111C, &z2, 4);
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            if (strstr(name, "SLOW")) ((DWORD*)obj)[0x43B] = 1;
            if (strstr(name, "SUPER")) *(char*)((char*)obj + 0x10ED) = 1;
            if (strstr(name, "UP") && g_SoundInitChannels) g_SoundInitChannels(obj, 1);
        }
        /* Native FAN out2 = 0 (local_14 untouched by the FAN branch). */
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = 0;
        return;
    }

    
    /* ── SAWBLADE (Expert) ── */
    if (my_strnicmp(name, "SAWBLADE", 8) == 0 && difficulty != 0) {
        void *mem = g_operatorNew(0x111C);
        if (mem) {
            obj = g_SawBladeCtor(mem, (int)board, x, y, z);
            /* v1.1.0: S1 euler -> obj tail +0x1118/+0x111C/+0x1120 (ctor
             * writes +0x10F0 spin, +0x1110 500.0, flags +0x110C/D/14/18 —
             * +0x1118 is the ctor's zeroed dword ONLY if slot11 leaves
             * it; verified ctor zero at +0x1118, slot11 uses +0x1110
             * size + +0x111C? No: slot11 (0x439BB0) reads spin +0x10F0.
             * +0x1118/1C/20 untouched by ctor — safe storage). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1118, &x2, 4);
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Native stores the saw obj in board+0x4370 ("1") / +0x4374 ("2")
             * (Expert slot33 0x40E487/0x40E4A8) - the saw update reads its slot. */
            if (strstr(name, "1")) { Gm_SawParkIfNoBreak(board, obj, 1, x, y, z); *(void **)((char *)ext + UNI_SAWBLADE1_OBJ) = obj; if (g_enableExpertMirrors) *(void **)((char *)board + 0x4370) = obj; }
            if (strstr(name, "2")) { Gm_SawParkIfNoBreak(board, obj, 2, x, y, z); *(void **)((char *)ext + UNI_SAWBLADE2_OBJ) = obj; if (g_enableExpertMirrors) *(void **)((char *)board + 0x4374) = obj; }
        }
        /* Native SAWBLADE out2 = 0 (local_14 untouched by the SAW branch). */
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = 0;
        return;
    }

    /* ── SAWBRIDGE (Expert cut-away spinner) — renamed from BRIDGE (level==8) ──
     * S1: SAWBRIDGE1 / SAWBRIDGE2 (+ NEG) — was BRIDGE1/2 on Expert
     * BRIDGE (drawbridge) is now Intermediate/Master only, level-gate removed */
    if (my_strnicmp(name, "SAWBRIDGE", 9) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_BONK_STORE, "Levels\\Level5-Bridge");
        void* brMesh = *(void**)((char*)ext + UNI_BONK_STORE);
        /* Native Spinner_Level_ctor reads its mesh from board+0x4378
         * (preload gap under mod - mirror ours in, Tower pattern). */
        if (brMesh) *(void**)((char*)board + 0x4378) = brMesh;
        void* brRender = *(void**)((char*)ext + UNI_SAW1_OBJ);
        if (!brRender && brMesh) {
            void* mem = g_operatorNew(0x10D0);
            if (mem) {
                void* robj = g_LevelRenderCtor(mem, brMesh);
                if (robj) {
                    if (g_TipperVisualAttach) g_TipperVisualAttach(robj, brMesh);
                    *(void**)((char*)ext + UNI_SAW1_OBJ) = robj;
                }
            }
        }
        /* Spinner_Level_ctor */
        void *mem = g_operatorNew(0x10FC);
        if (mem) {
            obj = g_SpinnerLevelCtor(mem, (int)board, x, y, z, fparam);
            /* v1.1.0: S1 euler x/z -> obj tail +0x1100/+0x1104 (ctor writes
             * +0x10E0 speed, +0x10F0 100, +0x10F8 1.0; slot11 uses
             * +0x1110/14). y rides drawer [7] (fparam yaw already in ctor). */
            DWORD *o = (DWORD *)obj;
            renderOut = o[0x43D];
            if (x2!=0.0f || z2!=0.0f) {
            }
            if (strstr(name, "1")) g_AthenaListAppend((void*)((char*)ext + UNI_LIST_1), (int)obj);
            if (strstr(name, "2")) g_AthenaListAppend((void*)((char*)ext + UNI_LIST_2), (int)obj);
            if (strstr(name, "NEG")) o[0x43E] = 0xBF800000;
        }
        /* Native appends the spinner to board+0x4380 ("1") / board+0x4798 ("2")
         * (Expert slot33 0x40E549/0x40E567, substring test) - never 0x2578.
         * The native list driver (still running) picks it up from there.
         /* Init lazily here (not ctor): native Board_Setup overwrites these
         * slots after the ctor hook runs, so ctor-time init is wiped. */
                if (obj && !(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
                       if (g_AthenaListInit) { g_AthenaListInit((void*)((char*)board + 0x4380), 0); g_AthenaListInit((void*)((char*)board + 0x4798), 0); }
            OrBoardFeat(board, FEAT_EXPERT_LISTS);
                   }
                if (obj && strstr(name, "1")) g_AthenaListAppend((void*)((char*)board + 0x4380), (int)obj);
        if (obj && strstr(name, "2")) g_AthenaListAppend((void*)((char*)board + 0x4798), (int)obj);
        /* Native Expert create stores out1=obj for spinners (0x40E686:
         * mov [eax],edi; the "appends-only" reading was wrong — it missed
         * the shared tail). The S1 dispatcher appends out1 to CD4 (the
         * drawn list); out2=render follows the mod's working convention
         * (native stores a stale frame slot the dispatcher tolerates). */
        if (obj) { *(int*)out1 = (int)obj; *(int*)out2 = renderOut; }
        else { *(int*)out1 = 0; *(int*)out2 = 0; }
        return;
    }

    /* ── BRIDGE (Intermediate/Master drawbridge, position-only) ──
     * S1: BRIDGE / BRIDGE(NOCOLLIDE) — SAWBRIDGE is Expert spinner, handled above
     * Expert file uses BRIDGE1/BRIDGE2 (digit suffix) but expects
     * Spinner_Level_ctor. Presence-routed on the NAME (digit = spinner),
     * never on slot: GetCurrentLevel reads 1 for file-swapped levels,
     * which misrouted Expert spinners into the drawbridge path (out1=NULL,
     * shared render, no 0x4380/0x4798 lists -> load crash). */
    if (skind == K_BRIDGE || skind == K_BRIDGESPIN) {
        char brc6 = name[6];
        if (brc6 >= '0' && brc6 <= '9') {
                       /* Expert BRIDGEn spinner — same path as SAWBRIDGE */
            S1EnsureMeshWorld(board, ext, UNI_BONK_STORE, "Levels\\Level5-Bridge");
            void* brMesh2 = *(void**)((char*)ext + UNI_BONK_STORE);
            /* Native Spinner_Level_ctor reads its mesh from board+0x4378
             * (preload gap under mod - mirror ours in, Tower pattern).
             * CTOR-REQUIRED: never diag-skipped (faults inside create). */
            if (brMesh2) *(void**)((char*)board + 0x4378) = brMesh2;
            void* brRender2 = *(void**)((char*)ext + UNI_SAW1_OBJ);
            if (!brRender2 && brMesh2) {
                void* mem = g_operatorNew(0x10D0);
                if (mem) {
                    void* robj = g_LevelRenderCtor(mem, brMesh2);
                    if (robj) {
                        if (g_TipperVisualAttach) g_TipperVisualAttach(robj, brMesh2);
                        *(void**)((char*)ext + UNI_SAW1_OBJ) = robj;
                    }
                }
            }
            void *mem = g_operatorNew(0x10FC);
            if (mem) {
                obj = g_SpinnerLevelCtor(mem, (int)board, x, y, z, fparam);
            /* v1.1.0: S1 euler x/z -> obj tail +0x1100/+0x1104 (ctor writes
             * +0x10E0 speed, +0x10F0 100, +0x10F8 1.0; slot11 uses
             * +0x1110/14). y rides drawer [7] (fparam yaw already in ctor). */
                               DWORD *o = (DWORD *)obj;
                renderOut = o[0x43D];
                /* Vanilla BRIDGE has no 1/2 suffix — append to LIST_1 by default */
                if (x2!=0.0f || z2!=0.0f) {
                }
                if (strstr(name, "2")) g_AthenaListAppend((void*)((char*)ext + UNI_LIST_2), (int)obj);
                else g_AthenaListAppend((void*)((char*)ext + UNI_LIST_1), (int)obj);
                if (strstr(name, "NEG")) o[0x43E] = 0xBF800000;
            }
            /* Native appends the spinner to board+0x4380 ("1") / board+0x4798 ("2")
             * (Expert slot33 0x40E549/0x40E567, substring test) - never 0x2578.
             * The native list driver (still running) picks it up from there.
             /* Init lazily here (not ctor): native Board_Setup overwrites these
             * slots after the ctor hook runs, so ctor-time init is wiped. */
                    if (obj && !(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
                if (g_AthenaListInit) { g_AthenaListInit((void*)((char*)board + 0x4380), 0); g_AthenaListInit((void*)((char*)board + 0x4798), 0); }
                OrBoardFeat(board, FEAT_EXPERT_LISTS);
            }
                        if (obj && strstr(name, "2")) g_AthenaListAppend((void*)((char*)board + 0x4798), (int)obj);
            else if (obj) g_AthenaListAppend((void*)((char*)board + 0x4380), (int)obj);
            /* Native stores out1=obj for spinners (0x40E686) — see SAWBRIDGE. */
            if (obj) { *(int*)out1 = (int)obj; *(int*)out2 = renderOut; }
            else { *(int*)out1 = 0; *(int*)out2 = 0; }
            return;
        }
        S1EnsureMeshWorld(board, ext, UNI_BONK_STORE, "Levels\\Level2-Bridge");
        void* brMesh = *(void**)((char*)ext + UNI_BONK_STORE);
        void* brRender = *(void**)((char*)ext + UNI_SAW1_OBJ);
        if (!brRender && brMesh) {
            void* mem = g_operatorNew(0x10D0);
            if (mem) {
                void* robj = g_LevelRenderCtor(mem, brMesh);
                if (robj) {
                    if (g_TipperVisualAttach) g_TipperVisualAttach(robj, brMesh);
                    *(void**)((char*)ext + UNI_SAW1_OBJ) = robj;
                }
            }
        }
        /* Intermediate/Master: position only — store pivot, no level check.
         * REVIEW FIX: pivot/angle state is board-singleton by design
         * (one animating bridge per race); a second BRIDGE S1 keeps the
         * first hinge by NOT overwriting (type-11 census gate on the
         * ROT mirror only — pivot mirrors stay last-write pre-existing
         * behavior for native parity, drawers carry per-bridge data). */
        if (!(ext && Gm_DynCounts(ext) && Gm_DynCounts(ext)[11] > 0)) {
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_X) = x;
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_Y) = y;
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_Z) = z;
            *(float *)((char *)ext + UNI_BRIDGE_ROT_X) = x2;
            *(float *)((char *)ext + UNI_BRIDGE_ROT_Y) = y2;
            *(float *)((char *)ext + UNI_BRIDGE_ROT_Z) = z2;
        } else {
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_X) = x;
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_Y) = y;
            *(float *)((char *)ext + BRD_BRIDGE_PIVOT_Z) = z;
        }
        /* Native parity (Intermediate_CreateDynamicObjects 0x40A550,
         * LevelBoard_Intermediate_ctor 0x41CB20): S1 xyz lives at
         * board+0x4374/78/7C, angle/state/counter at board+0x4380/84/88
         * (45.0/0/50). The TipperVisual + game lists read BOARD fields.
         * Init ext angle/state/counter once (InitBridge is dead code, ext
         * starts zeroed = bridge would start flat instead of raised 45).
         * Master exclusion: its ctor built live objects at 0x4374/0x4378 —
         * overwriting them orphans the natives and feeds float-bits to
         * the scene tail as pointers (junk at the origin). */
        /* Pointer-slot guard (Megamix): +0x4374 holds the drawbridge beam
         * mesh pointer on tower-family boards. Writing bridge xyz floats
         * there made it wild (wined3d crash ~40s). Skip the mirror when
         * +0x4374 already points at a live object (presence, not slot). */
        {
            void *p4374 = BoardHasOffset(board, 0x4374, 4) ? *(void **)((char *)board + 0x4374) : NULL;
            int owns4374 = (p4374 && !IsBadReadPtr(p4374, 16));
            if (BoardHasOffset(board, 0x4374, 12) && !owns4374 && !NativeOwnsBoardFields(board)) {
                *(float *)((char *)board + 0x4374) = x;
                *(float *)((char *)board + 0x4378) = y;
                *(float *)((char *)board + 0x437C) = z;
            }
        }
        if (*(float *)((char *)ext + UNI_BRIDGE_ANGLE) == 0.0f &&
            *(int *)((char *)ext + UNI_BRIDGE_STATE) == 0 &&
            *(int *)((char *)ext + UNI_BRIDGE_COUNTER) == 0) {
            *(float *)((char *)ext + UNI_BRIDGE_ANGLE) = 45.0f;
            *(int *)((char *)ext + UNI_BRIDGE_STATE) = 0;
            *(int *)((char *)ext + UNI_BRIDGE_COUNTER) = 50;
        }
        if (BoardHasOffset(board, 0x4380, 12) && !NativeOwnsBoardFields(board) && !(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
            *(float *)((char *)board + 0x4380) = *(float *)((char *)ext + UNI_BRIDGE_ANGLE);
            *(int *)((char *)board + 0x4384) = *(int *)((char *)ext + UNI_BRIDGE_STATE);
            *(int *)((char *)board + 0x4388) = *(int *)((char *)ext + UNI_BRIDGE_COUNTER);
        }
        /* Fix 2026-10-21: arm N:BRIDGE here, at creation time. The S1-name
         * table (BuildCollisionFlags, postscan) can never enable it:
         * Intermediate's bridge S1 is named 'BRIDGE' (no N: prefix) while
         * N:BRIDGE exists only as an S6 event — and postscan runs before
         * this lazy creation anyway. Without the flag the rider mark
         * (ball+0x778) never fires and the bridge tilts but carries nothing. */
        if (brMesh) *(BYTE*)((char*)ext + COLL_FLAG_BRIDGE) = 1;
        OrBoardFeat(board, FEAT_BRIDGE_ANIM);
        /* Native parity (0x40A550 + Scene_CreateDynamicObjects 0x40C430):
         * native out1 is board+0x436C which the Master ctor leaves NULL
         * (xor-zeroed, never written) — out1 NULL, out2 = render. The
         * v13.17 set out1 = 0 for native parity, but the scene
         * dispatcher (0x40C4A0) skips out2 registration when out1 is NULL,
         * which made the deck invisible. out1 = mesh (non-NULL) so the
         * shared render reaches the render lists; it is posed every frame
         * by Feature_BridgeAnimation at the S1 pivot. */
        obj = brMesh;
        if (!strstr(name, "(NOCOLLIDE)"))
            renderOut = *(int *)((char *)ext + UNI_SAW1_OBJ);
        else
            renderOut = 0;
        /* Single call: a second identical call dedups to idx 0 inside
         * Gm_CreateSlot (same board+type+obj) and never builds drawer 1,
         * so the old [15]=1 mark never executed. */
        if (ext) Gm_CreateSlot(board, ext, 11, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── JUDGE (Expert) ── */
    if (my_strnicmp(name, "JUDGE", 5) == 0) {
        void *mem = g_operatorNew(0x1100);
        if (mem) {
            obj = g_JudgeLevelCtor(mem, (int)board, x, y, z);
            /* v1.1.0: euler drawer-only (ctor fills +0x10E0/E4/F4/F8/FC). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)ext + UNI_JUDGE_LIST), (int)obj);
            /* Native appends judges to board+0x4BBC (the live judge list,
             * walked by native scene code). Mirror it — ext-only judges
             * are never driven. */
            if (BoardHasOffset(board, 0x4BBC, 4) && g_AthenaListAppend) {
                /* Per-list init (order-independent): the spinner branch may
                 * have inited 4380/4798 first and set FEAT_EXPERT_LISTS —
                 * that must NOT mark 4BBC done. Track 4BBC with its own bit,
                 * else JUDGE appends to an uninit list (heap corruption). */
                if (g_AthenaListInit) {
                    if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS)) {
                        if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4380), 0);
                        if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4798), 0);
                        OrBoardFeat(board, FEAT_EXPERT_LISTS);
                    }
                    if (!(GetBoardFeat(board) & FEAT_EXPERT_JUDGE)) {
                        if (g_AthenaListInit) g_AthenaListInit((void*)((char*)board + 0x4BBC), 0);
                        OrBoardFeat(board, FEAT_EXPERT_JUDGE);
                    }
                }
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x4BBC), (int)obj);
                /* Native parity: the judge ctor (0x43A150) leaves obj+0x10F4=1
                 * (down/hidden); the E:ALERTJUDGES plane-time Judge_Reset
                 * (0x434C40) sets 0 (up). Do NOT stomp it here — zeroing it
                 * at load spawns judges already-up. Dedup-append obj to
                 * board+0x2578 (out-params stay NULL by design; without this
                 * 0x2578 link judges never update or draw). */
                {
                    void *ul = (void *)((char *)board + UNI_OBJ_LIST);
                    int un = *(int *)((char *)ul + 4);
                    int *ui = *(int **)((char *)ul + 0x40C);
                    int uk, ufound = 0;
                    if (un > 0 && un <= 4096 && ui && !IsBadReadPtr(ui, (unsigned)un * 4)) {
                        for (uk = 0; uk < un; uk++) if (ui[uk] == (int)obj) { ufound = 1; break; }
                    }
                    if (!ufound) g_AthenaListAppend(ul, (int)obj);
                }
            }
        }
        /* Judges draw via CD4 like every other out1=obj family (tippers
         * prove the path). Old (judge,0)-crash note retired 2026-11-26:
         * re-test loads Expert clean — the crash belonged to an older
         * board state (pre-0x4BBC-init). Native parity: out1=judge. */
        /* Native judge render derefs board+0x4BB0/4/8 (three hammyjudge
         * MeshNodes, built only by content-gated Expert setup). Build them
         * lazily on JUDGE presence so custom levels with judges render. */
        if (BoardHasOffset(board, 0x4BB8, 4) && g_operatorNew && g_MeshNodeCtor) {
            DWORD app = GetBoardApp(board);
            int ji;
            for (ji = 0; ji < 3 && app && !IsBadReadPtr((void *)app, 0x200); ji++) {
                void **slot = (void **)((char *)board + 0x4BB0 + ji * 4);
                if (!*slot || IsBadReadPtr(*slot, 4)) {
                    void *jm = g_operatorNew(0x18);
                    if (jm) *slot = g_MeshNodeCtor(jm, *(void **)(app + 0x174), "meshes\\hammyjudge");
                }
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = 0;
        { char jb[128]; wsprintfA(jb, "SPAWN %s x=%d y=%d z=%d obj=0x%X", name, (int)x, (int)y, (int)z, (int)obj); ImpDiag(jb); }
        return;
    }

    /* ── BELL (Expert) ── */
    if (my_strnicmp(name, "BELL", 4) == 0) {
        void *mem = g_operatorNew(0x10E8);
        if (mem) {
            obj = g_BellCtor(mem, (int)board, x, y, z);
            /* v1.1.0: euler drawer-only (ctor alloc 0x10E8 ends at flags). */
            *(void **)((char *)ext + UNI_BELL_OBJ) = obj;
            /* Native stores the bell at board+0x4FD4. Expert slot-1 mirrors
             * stay off until the shared-code occupant issue is root-caused. */
            if (g_enableExpertMirrors && BoardHasOffset(board, 0x4FD4, 4)) *(void **)((char *)board + 0x4FD4) = obj;
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
        }
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── DROPPER (Odd single lifer) — pure name-driven, no level gate ──
     * S1: DROPPER* — Odd's file carries DROPPER (renamed from bare LIFTER).
     * Without this, E:DROPLIFT fires g_DropLiftActivate(0) = touch crash. */
    {
        int isDropper = (my_strnicmp(name, "DROPPER", 7) == 0);
        if (isDropper) {
        void *mem = g_operatorNew(0x10FC);
        if (mem) {
            obj = g_OddLifterCtor(mem, (int)board, x, y, z);
            /* v1.1.0: euler drawer-only (pose pump reads type-12 slots). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Native Odd create stores the lifter at board+0x436C (read by
             * E:DROPLIFT 0x435170). Mirror it (preload-gap pattern). */
            if (BoardHasOffset(board, 0x436C, 4)) *(void **)((char *)board + 0x436C) = obj;
            *(void **)((char *)ext + UNI_BONK_STORE) = obj;
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        { char db[128]; wsprintfA(db, "SPAWN %s x=%d y=%d z=%d obj=0x%X", name, (int)x, (int)y, (int)z, (int)obj); ImpDiag(db); }
        return;
        }
    }

    /* ── LIFTER (Up tubes) ──
     * S1: LIFTER2, LIFTER3... or bare LIFTER (= default 150). Digits
     * optional: bare LIFTER is the Up tube-lifter with num=150 (native
     * ctor 0x43698f writes 0x96 when num==0 — verified in disasm).
     * LIFTERFOO (non-digit suffix) never builds. Odd's dropper is
     * DROPPER, routed above — no level gate anywhere. */
    if (my_strnicmp(name, "LIFTER", 6) == 0 && (name[6] == 0 || (name[6] >= '0' && name[6] <= '9'))) {
        S1EnsureMeshWorld(board, ext, UNI_LIFTER_MESH, "Levels\\LevelUp-Lifter");
        long num = (name[6] == 0) ? 150 : atol(name + 6);
        int meshVal = *(int*)((char*)ext + UNI_LIFTER_MESH);
        if (!meshVal) { DebugLog("LIFTER: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "LIFTER", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Mirror into the native mesh slot (native Up ctor +0x4784). Native
         * Up create reads this slot as the Lifter_ctor mesh arg. */
        if (BoardHasOffset(board, 0x4784, 4)) {
            int natM = *(int *)((char *)board + 0x4784);
            if (!natM || IsBadReadPtr((void *)natM, 4))
                *(int *)((char *)board + 0x4784) = meshVal;
        }
        void *mem = g_operatorNew(0x10F4);
        if (mem) {
            obj = g_LifterCtor(mem, (int)board, x, y, z, meshVal, num);
            /* v1.1.0: euler drawer-only (pose pump reads type-15 slots). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* NO dual-append to board+0x436C: native Up create appends
             * lifters ONLY to 0x2578 — the 0x436C list stays empty natively.
             * Up RaceState (0x420660) calls vtable[0] (deleting dtor
             * 0x43D400!) on each 0x436C member with a garbage flag, so
             * appending live lifters there deletes them and crashes.
             * Lifters are driven via the shared 0x2578 walk (vtable[11]). */
        }
        /* Native Up create stores out1=obj, out2=[obj+0x10E0] for lifters
         * (0x41197D-0x411987: mov [eax],edi / mov [ecx],ebx with
         * ebx=[obj+0x10E0]; the "no-store" reading was wrong). The S1
         * dispatcher appends out1 to CD4 (the drawn list) — zeroing out1
         * is what made lifters invisible-but-audible. Mirror native. */
        /* Drawer belongs on the success path (every other branch slots
         * with a live obj); the old else-branch built a NULL-obj drawer
         * on alloc failure and never slotted live lifters. */
        if (obj) { if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = *(int*)((char*)obj + 0x10E0); }
        else { *(int*)out1 = 0; *(int*)out2 = 0; }
        return;
    }

    /* ── SPINNY (Toob) ── */
    if (my_strnicmp(name, "SPINNY", 6) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_SPINNY_MESH, "Levels\\Level8-Spinny");
        int meshVal = *(int*)((char*)ext + UNI_SPINNY_MESH);
        if (!meshVal) { DebugLog("SPINNY: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "SPINNY", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1508);
        if (mem) {
            obj = g_RotatorImpossibleCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (pose pump reads type-15/11 slots). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 11, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── SAW (Toob) ── */
    if (my_stricmp(name, "SAW") == 0 || my_stricmp(name, "SAW2") == 0) {
        char md[128]; wsprintfA(md, "SAWSEE name=%s diff=%d", name, difficulty); ToobDiag(md);
    }
    if (my_stricmp(name, "SAW") == 0 && difficulty != 0) {
        int pathObj = meshWorld ? g_LevelFindObjectByName(meshWorld, "SAWPATH") : 0;
        S1EnsureMeshWorld(board, ext, UNI_SAW_MESH, "Levels\\Level8-Saw");
        int meshVal = *(int*)((char*)ext + UNI_SAW_MESH);
        if (!meshVal) { DebugLog("SAW: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "SAW", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1110);
        if (mem) {
            obj = g_SawCtor(mem, (int)board, x, y, z, meshVal, pathObj);
            /* v1.1.0: S1 euler -> obj tail +0x1110/14/18 (ctor writes
             * +0x110C flag only there). NOTE: path (SAWPATH) is NOT
             * rotated — a tilted saw still travels the axis-aligned
             * path; only the blade pose tilts (pose pump). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Native stores the saw at board+0x4380 (read by E:BRANCH).
             * Mirror it (preload-gap pattern) — NEVER when the Expert
             * spinner lists are armed: +4380 is then a live AthenaList
             * header (mashup stomp -> crash 0001:00038A4B). Ext holds it. */
            if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS) && BoardHasOffset(board, 0x4380, 4)) *(void **)((char *)board + 0x4380) = obj;
            *(void **)((char *)ext + UNI_SAW_TOOB_OBJ) = obj;
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── SAW2 (Toob) ── */
    if (my_stricmp(name, "SAW2") == 0 && difficulty != 0) {
        int pathObj = meshWorld ? g_LevelFindObjectByName(meshWorld, "SMALLSAWPATH") : 0;
        S1EnsureMeshWorld(board, ext, UNI_SAW_MESH, "Levels\\Level8-Saw");
        int meshVal = *(int*)((char*)ext + UNI_SAW_MESH);
        if (!meshVal) { DebugLog("SAW2: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "SAW2", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1118);
        if (mem) {
            obj = g_Saw2Ctor(mem, (int)board, x, y, z, meshVal, pathObj);
            /* v1.1.0: S1 euler -> obj tail +0x1118/1C/20 (Saw2 ctor writes
             * +0x1110 flag, +0x1114 1.0 — +0x1118 free). Path not rotated
             * (same limit as SAW). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
            }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Native stores saw2 at board+0x4384 (read by E:ALERTSAW2).
             * Guarded like SAW: +4384 is the spinner list1 count when armed. */
            if (!(GetBoardFeat(board) & FEAT_EXPERT_LISTS) && BoardHasOffset(board, 0x4384, 4)) *(void **)((char *)board + 0x4384) = obj;
            *(void **)((char *)ext + UNI_SAW2_TOOB_OBJ) = obj;
            { char sl[96]; wsprintfA(sl, "SAW2 pipe obj stored=0x%08X diff=%d", (DWORD)obj, difficulty); Gm_LogSkip(sl); }
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 12, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── FALLOUT1 (Toob) ── */
    if (my_strnicmp(name, "FALLOUT1", 8) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_FALLOUT_MESH, "Levels\\Level8-Fallout");
        int meshVal = *(int*)((char*)ext + UNI_FALLOUT_MESH);
        if (!meshVal) { DebugLog("FALLOUT1: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "FALLOUT1", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x10E8);
        if (mem) {
            obj = g_FalloutCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: S1 euler -> obj tail beyond 0x10E4 (ctor writes
             * +0x10E4=0 only; alloc 0x10E8 ends +0x10E7 — tail slots
             * +0x10E8/Ec/F0 are past alloc edge: use drawer-only
             * storage (pose pump reads drawer [6..8]). No obj write. */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            /* Native stores the fallout at board+0x4388. */
            if (BoardHasOffset(board, 0x4388, 4)) *(void **)((char *)board + 0x4388) = obj;
            *(void **)((char *)ext + UNI_FALLOUT_OBJ) = obj;
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── BLOCKDAWG1/2/3 (Toob) ──
     * Native mesh mapping (Ghidra-verified 0x40FB30): dawg1 AND dawg2 both
     * ride the Blockdawg1 mesh (+0x4378); dawg3 rides Blockdawg2 (+0x437C).
     * Native stores NOTHING to board (append 0x2578 only); dawg3 gets
     * +0x1152=1 and is the only branch that sets out params. */
    if (my_strnicmp(name, "BLOCKDAWG", 9) == 0 && difficulty != 0 && name[9] >= '1' && name[9] <= '3') {
        int dawgNum = name[9] - '0';
        int meshOff = (dawgNum==3) ? UNI_BLOCKDAWG3_MESH : UNI_BLOCKDAWG1_MESH;
        { const char *_bdPath = (dawgNum==3) ? "Levels\\Level8-BlockDawg2" : "Levels\\Level8-BlockDawg1"; S1EnsureMeshWorld(board, ext, meshOff, _bdPath); }
        void* bExt2 = GetBoardExt(board); if (!bExt2) bExt2 = ext;
        int meshVal = bExt2 ? *(int*)((char*)bExt2 + meshOff) : *(int*)((char*)ext + meshOff);
        if (!meshVal) { DebugLog("BLOCKDAWG: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "BLOCKDAWG", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        char pathName[] = "DAWGPATH0";
        pathName[8] = '0' + dawgNum;
        int pathObj = meshWorld ? g_LevelFindObjectByName(meshWorld, pathName) : 0;
        void *mem = g_operatorNew(0x1154);
        if (mem) {
            obj = g_BlockdawgCtor(mem, (int)board, x, y, z, meshVal, pathObj);
            /* v1.1.0: S1 euler is drawer-only (ctor fills +0x1138..54;
             * alloc 0x1154). Pose pump reads drawer [6..8]. Path travel
             * (DAWGPATH) unrotated — same limit as SAW. */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x435];
            if (dawgNum == 3) *(char*)((char*)obj + 0x1152) = 1;
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── WOBBLY1-7 (Wobbly) ── */
    if (my_strnicmp(name, "WOBBLY", 6) == 0 && name[6] >= '1' && name[6] <= '7') {
        /* DIAG2 CLOSED: mirrors exonerated (blank persisted with mirrors off;
         * exact-native constants were the fix). Mirrors back ON (native). */
        static int wdiag2 = 0;
        int wNum = name[6] - '0';
        int meshOff = UNI_WOBBLY_BASE + (wNum-1) * 4;
        { const char *_wPath = (wNum==1) ? "Levels\\Level7-Wobbly1" : (wNum==2) ? "Levels\\Level7-Wobbly2" : (wNum==3) ? "Levels\\Level7-Wobbly3" : (wNum==4) ? "Levels\\Level7-Wobbly4" : (wNum==5) ? "Levels\\Level7-Wobbly5" : (wNum==6) ? "Levels\\Level7-Wobbly6" : "Levels\\Level7-Wobbly7"; S1EnsureMeshWorld(board, ext, meshOff, _wPath); }
        void* wExt = GetBoardExt(board); if (!wExt) wExt = ext;
        int meshVal = wExt ? *(int*)((char*)wExt + meshOff) : *(int*)((char*)ext + meshOff);
        if (!meshVal) { DebugLog("WOBBLY: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "WOBBLY", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1524);
        if (mem) {
            obj = g_GameLevelCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: S1 euler -> obj tail +0x1510/14/18 (ctor writes
             * +0x1520 sound chan; slot11 0x43A700 uses +0x10E8/EC amps,
             * +0x10F0/F4 phases, +0x1100 period, +0x1104/05 flags). */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1510, &x2, 4);
                memcpy((char *)obj + 0x1514, &y2, 4);
                memcpy((char *)obj + 0x1518, &z2, 4);
            }
            DWORD *o = (DWORD *)obj;
            renderOut = o[0x435];
            /* Per-wobbly constants — EXACT native replica (Wobbly_CreateDynamicObjects
             * 0x40F420): write ONLY what native writes per WOBBLYn. Extra zero-writes
             * clobber ctor-set values (e.g. WOBBLY1's 0x43A/0x440) and poisoned the
             * platform update (blank render + READY hang via slot 1). */
            if (wNum == 2) { o[0x43A] = 0x41000000; o[0x440] = 0x42C80000; *(char*)((char*)obj + 0x1105) = 1; }
            else if (wNum == 3) { o[0x43B] = 0x41C80000; o[0x440] = 0x43160000; *(char*)((char*)obj + 0x1104) = 1; }
            else if (wNum == 4) { o[0x43A] = 0x41700000; o[0x440] = 0x432F0000; *(char*)((char*)obj + 0x1105) = 1; }
            else if (wNum == 5) { o[0x43A] = 0x41700000; o[0x440] = 0x431B0000; *(char*)((char*)obj + 0x1105) = 1; }
            else if (wNum == 6) { o[0x43A] = 0x41200000; o[0x43B] = 0x41200000; o[0x440] = 0x43160000; }
            else if (wNum == 7) { o[0x43A] = 0x41A00000; o[0x440] = 0x42C80000; *(char*)((char*)obj + 0x1105) = 1; }
            /* WOBBLY1: native sets nothing beyond GameLevel_ctor. */
            /* Native ctor slot feeds GameLevel_ctor — mirror it.
             * DIAG2: skip mirrors (poison suspect), objects still built. */
            if (!wdiag2 && BoardHasOffset(board, 0x436C + (wNum-1) * 4, 4))
                *(void **)((char *)board + 0x436C + (wNum-1) * 4) = (void *)meshVal;
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
        }
        if (ext) Gm_CreateSlot(board, ext, 13, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── WAVY1 (Wobbly) ── */
    if (my_strnicmp(name, "WAVY1", 5) == 0) {
        /* DIAG4: WAVY back on (WOBBLYs skipped). */
        /* app can be 0 from GetBoardApp (menu-shell boards) — guard it. */
        int gfx = (app && !IsBadReadPtr((void *)app, 0x500)) ? *(int *)(app + 0x174) : 0;
        if (gfx) *(char *)(gfx + 2000) = 1;
        void *mem = g_operatorNew(0x1AE7C);
        if (mem) {
            obj = g_WavyCtor(mem, (int)board, x, y, z, "Levels\\Level7-Wavy1");
            /* v1.1.0: S1 euler -> obj tail +0x1AA70/74/78 (ctor builds
             * EH vectors at +0x1104/+0xDDB4/+0x1AA64; +0x1AA70 free).
             * Wavy alloc is 0x1AE7C — tail is inside. */
            if (x2!=0.0f || y2!=0.0f || z2!=0.0f) {
                memcpy((char *)obj + 0x1AA70, &x2, 4);
                memcpy((char *)obj + 0x1AA74, &y2, 4);
                memcpy((char *)obj + 0x1AA78, &z2, 4);
            }
            if (g_WavyConfigure) g_WavyConfigure(obj, 0x1C, 0x41A00000, 0x40000000, 0xC0400000);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (gfx) *(char *)(gfx + 2000) = 0;
        if (ext) Gm_CreateSlot(board, ext, 13, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── NEONPLATFORM (Neon) ── */
    if (my_strnicmp(name, "NEONPLATFORM", 12) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_SAW2_OBJ, "Levels\\LevelDark-NeonPlatform");
        int meshVal = *(int*)((char*)ext + UNI_SAW2_OBJ);
        if (!meshVal) { DebugLog("NEONPLATFORM: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "NEONPLATFORM", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Native ctor slot board+0x4374 feeds NeonPlatform_ctor. Mirror it. */
        if (BoardHasOffset(board, 0x4374, 4)) *(void **)((char *)board + 0x4374) = (void *)meshVal;
        void *mem = g_operatorNew(0x10EC);
        if (mem) {
            obj = g_NeonPlatformCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (ctor alloc 0x10EC ends +0x10E4 flag). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x435];
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── DFLOOR1-4 (Neon) ── */
    if (my_strnicmp(name, "DFLOOR", 6) == 0 && name[6] >= '1' && name[6] <= '4') {
        int dNum = name[6] - '0';
        int meshOff = UNI_DFLOOR_BASE + (dNum-1) * 4;
        { const char *_dfPath = (dNum==1) ? "Levels\\LevelDark-DFloor1" : (dNum==2) ? "Levels\\LevelDark-DFloor2" : (dNum==3) ? "Levels\\LevelDark-DFloor3" : "Levels\\LevelDark-DFloor4"; S1EnsureMeshWorld(board, ext, meshOff, _dfPath); }
        void *dExt = GetBoardExt(board); if (!dExt) dExt = ext;
        int meshVal = dExt ? *(int*)((char*)dExt + meshOff) : *(int*)((char*)ext + meshOff);
        if (!meshVal) { DebugLog("DFLOOR: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "DFLOOR", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x1104);
        if (mem) {
            obj = g_ArenaStandsCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (DFLOOR/TRODE share ArenaStands;
             * ctor tail +0x1100 flag byte — no free float triple). */
            DWORD *o = (DWORD *)obj;
            renderOut = o[0x43A];
            /* Native ctor slots +0x4378/7C/80/84 feed the DFLOOR ctors.
             * Mirror them (preload-gap pattern). */
            if (BoardHasOffset(board, 0x4378 + (dNum-1) * 4, 4))
                *(void **)((char *)board + 0x4378 + (dNum-1) * 4) = (void *)meshVal;
            if (dNum == 4) {
                *(void **)((char *)ext + UNI_NEON_DARK_COUNT) = obj;
                /* Native stores DFLOOR4 obj at board+0x438C (re-appended by
                 * E:LIGHTSOFF when the dark counter cycles). Mirror it. */
                if (BoardHasOffset(board, 0x438C, 4)) *(void **)((char *)board + 0x438C) = obj;
                o[0x437] = 2;
                if (obj) {
                    *(DWORD *)((char *)obj + 0x10E0) = 0;
                }
            } else {
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── TRODE (Neon) ── */
    if (my_strnicmp(name, "TRODE", 5) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_TRODE_MESH, "Levels\\LevelDark-Trode");
        int meshVal = *(int*)((char*)ext + UNI_TRODE_MESH);
        if (!meshVal) { DebugLog("TRODE: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "TRODE", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Native ctor slot board+0x4388 feeds the Trode ctor. Mirror it. */
        if (BoardHasOffset(board, 0x4388, 4)) *(void **)((char *)board + 0x4388) = (void *)meshVal;
        void *mem = g_operatorNew(0x1104);
        if (mem) {
            obj = g_ArenaStandsCtor(mem, (int)board, x, y, z, meshVal);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x43A];
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── POPCYLINDER (Sky) / BONKCYLINDER (Master rename) ── */
    if (my_strnicmp(name, "POPCYLINDER", 11) == 0 || my_strnicmp(name, "BONKCYLINDER", 12) == 0) {
        /* BONKCYLINDER = the Master-race popcylinder under its own name
         * (adjusted Master file carries these instead of POPCYLINDER S1s).
         * The name alone selects the Master class — unambiguous anywhere,
         * so no content gate. POPCYLINDER always means Sky class (same S1
         * name, two native classes; the rename is the disambiguator).
         * (Old content-14 half of the gate removed 2026-11-26.) */
        int isBonkCyl = (my_strnicmp(name, "BONKCYLINDER", 12) == 0);
        /* Master content (14) uses a different native class: Master create
         * (0x4124E7+) calls PopCylinder_ctor (0x36ee0, 0x10E8), feeds it the
         * native mesh slot 0x5420, and appends BOTH 0x2578 and 0x5428. The
         * Sky path below (0x363f0) is a virtually different object — it
         * never appears on Master. Safe: Master content always builds
         * universal (0x7000), never native-ctor, so the 0x5420/0x5428
         * slots are ours to use. */
        if (isBonkCyl) {
            long rawB = atol(name + 12);
            long idxB = (rawB <= 0) ? 0 : rawB - 1;
            if (idxB < 0) idxB = 0; if (idxB > 15) idxB = 15;
            int meshVal = BoardMeshOrZero(board, 0x5420);
            if (!meshVal) {
                S1EnsureMeshWorld(board, ext, UNI_POPCYL_MESH_BASE, "Levels\\Level9-PopCylinder1");
                void* pExtM = GetBoardExt(board); if (!pExtM) pExtM = ext;
                meshVal = pExtM ? *(int*)((char*)pExtM + UNI_POPCYL_MESH_BASE) : *(int*)((char*)ext + UNI_POPCYL_MESH_BASE);
            }
            if (!meshVal) { DebugLog("POPCYLINDER: mesh pointer is NULL, skipping"); { char sl[96]; wsprintfA(sl, "SKIP %s mesh missing (BONKCYL path)", name); Gm_LogSkip(sl); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
            if (!(GetBoardFeat(board) & FEAT_POP_LISTS)) {
                if (g_AthenaListInit && BoardHasOffset(board, 0x5428, 4)) g_AthenaListInit((void*)((char*)board + 0x5428), 0);
                OrBoardFeat(board, FEAT_POP_LISTS);
            }
            void *mem = g_operatorNew(0x10E8);
            if (mem) {
                obj = g_PopCylinderCtor(mem, (int)board, x, y, z, meshVal);
                /* v1.1.0: euler drawer-only (Master popcyl alloc 0x10E8). */
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
                if (BoardHasOffset(board, 0x5428, 4))
                    g_AthenaListAppend((void*)((char*)board + 0x5428), (int)obj);
                /* Master class only: appends above are its complete
                 * registration (0x2578 + 0x5428). Do NOT bank into the Sky
                 * activator — BONKCYLINDER is never driven by the Sky RNG
                 * routine (no ticking/whoosh); touch pops it via the
                 * native BONKBASH path (slot 34). Name decides, never race. */
                (void)idxB;
                /* Native out2 = *(obj+0x10E0) (0x41254B), not the o[0x438]
                 * render slot the Sky class uses. */
                if (obj && !IsBadReadPtr(obj, 0x10E4)) renderOut = *(int*)((char*)obj + 0x10E0);
            }
            if (ext) Gm_CreateSlot(board, ext, 14, x, y, z, x2, y2, z2, obj, name);
            *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
            return;
        }
        /* Native Sky create (0x410AF0): bare prefix (len 11) + atoi
         * suffix -> idx = n-1 (0..15). Mesh selection is PATH-BANKED
         * (user-reported, never re-derive): Path A idx 0-3,8-11 loads
         * slot 0x4384 (PopCylinder1, white) for odd suffix 1,3,5,9,11,13
         * and slot 0x4388 (PopCylinder2, blue) for even; Path B idx
         * 4-7,12-15 uses the REVERSED slot (0x4388 for odd, 0x4384 for
         * even). Mesh material is baked in the file (Pop1 diffuse white
         * (1,1,1), Pop2 diffuse sky-blue (0.58,0.93,1.0)) -- code only
         * picks the file. NOTE: Path A odd path resolves the mesh via
         * 0x402BF0/board+0x10E2 (packed slot table), NOT 0x4384/88
         * directly; the slot decode is unconfirmed, tracked separately
         * (this change intentionally preserves the proven mapping). */
        long raw = atol(name + 11);
        long idx = (raw <= 0) ? 0 : raw - 1;
        if (idx >= 0 && idx < 16) {
            int isPathB = ((idx>=4 && idx<=7) || (idx>=12 && idx<=15)) ? 1 : 0;
            int meshIdx = ((raw & 1) ? 0 : 1) ^ isPathB;
            int meshOff = UNI_POPCYL_MESH_BASE + meshIdx * 4;
            { const char *_pcPath = (meshIdx==0) ? "Levels\\Level9-PopCylinder1" : "Levels\\Level9-PopCylinder2"; S1EnsureMeshWorld(board, ext, meshOff, _pcPath); }
            void* pExt = GetBoardExt(board); if (!pExt) pExt = ext;
            int meshVal = pExt ? *(int*)((char*)pExt + meshOff) : *(int*)((char*)ext + meshOff);
            if (!meshVal) { DebugLog("POPCYLINDER: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "POPCYLINDER", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
            void *mem = g_operatorNew(0x10F4);
            if (mem) {
                /* Colour lives in the mesh file, picked per instance by
                 * the path-bank parity above: PopCylinder1 = white,
                 * PopCylinder2 = blue. The ctor (0x4363F0) takes the mesh
                 * pointer; there is no per-instance colour write. */
                obj = g_PopcylinderCtor(mem, (int)board, x, y, z, meshVal);
                /* v1.1.0: euler drawer-only (Sky popcyl alloc 0x10F4;
                 * ctor fills +0x10E0/E4/E8/EC). */
                *(void **)((char *)ext + UNI_SKY_POPCYL_BASE + idx * 4) = obj;
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
                renderOut = ((DWORD*)obj)[0x438];
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 14, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── POPDOOR (Sky Rotator) — pure name-driven, no level gate ──
     * S1 vanilla name was TRAPDOOR (Sky_CreateDynamicObjects 0x410AD0
     * line 79); renamed POPDOOR so Tower's TRAPDOOR (line 640, its
     * native name) needs no gate either. Same rename shape as DROPPER
     * (#5) and BONKCYLINDER (#6). (Old TRAPDOOR-on-13 half removed
     * 2026-11-26 — Sky's file carries POPDOOR after the rename.) */
    if (my_strnicmp(name, "POPDOOR", 7) == 0) {
        float dat = *(float *)(g_moduleBase + 0xCF44C);
        S1EnsureMeshWorld(board, ext, UNI_SKY_TRAPDOOR, "Levels\\Level9-TrapDoor");
        int meshVal = *(int*)((char*)ext + UNI_SKY_TRAPDOOR);
        if (!meshVal) { DebugLog("POPDOOR: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "POPDOOR", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        void *mem = g_operatorNew(0x10F4);
        if (mem) {
            obj = g_RotatorCtor(mem, (int)board, x, y, z, dat - fparam, meshVal);
            /* v1.1.0: euler drawer-only (dat-fparam yaw already in ctor). */
            *(void **)((char *)ext + UNI_NEON_TRAPDOOR) = obj;
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)ext + UNI_TRAPDOOR_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x43C];
        }
        if (ext) Gm_CreateSlot(board, ext, 14, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── SPEEDCYLINDER (Up) ── */
    if (my_strnicmp(name, "SPEEDCYLINDER", 13) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_SPEEDCYLINDER_MESH, "Levels\\LevelUp-SpeedCylinder");
        int meshVal = *(int*)((char*)ext + UNI_SPEEDCYLINDER_MESH);
        if (!meshVal) { DebugLog("SPEEDCYLINDER: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "SPEEDCYLINDER", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Mirror into the native mesh slot (native Up ctor +0x4788). */
        if (BoardHasOffset(board, 0x4788, 4)) {
            int natM = *(int *)((char *)board + 0x4788);
            if (!natM || IsBadReadPtr((void *)natM, 4))
                *(int *)((char *)board + 0x4788) = meshVal;
        }
        void *mem = g_operatorNew(0x150C);
        if (mem) {
            /* numArg is (int)(360.0 - s1_y2): native does FLD [0x4CF44C]
             * (=360.0) / FSUB [s1data+0x14] / __ftol2 (Up create 0x41189B).
             * fparam here is the same s1data+0x14 float. */
            int numArg = (int)(360.0f - fparam);
            obj = g_SpeedCylinderCtor(mem, (int)board, x, y, z, numArg, meshVal);
            /* v1.1.0: euler drawer-only [6..8]; numArg yaw already in ctor
             * (+0x10E4). Pose pump composes Rbase*Rspin. */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x438];
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── TIMEBUTTON (Up) ── */
    if (my_strnicmp(name, "TIMEBUTTON", 10) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_TIMEBUTTON_MESH, "Levels\\LevelUp-Button");
        int meshVal = *(int*)((char*)ext + UNI_TIMEBUTTON_MESH);
        if (!meshVal) { DebugLog("TIMEBUTTON: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "TIMEBUTTON", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        /* Mirror into the native mesh slot (native Up ctor +0x478C). */
        if (BoardHasOffset(board, 0x478C, 4)) {
            int natM = *(int *)((char *)board + 0x478C);
            if (!natM || IsBadReadPtr((void *)natM, 4))
                *(int *)((char *)board + 0x478C) = meshVal;
        }
        void *mem = g_operatorNew(0x10E8);
        if (mem) {
            obj = g_TimeButtonCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (ctor alloc 0x10E8 ends +0x10E5 flags). */
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            renderOut = ((DWORD*)obj)[0x438];
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── LOOPER (Impossible) ── */
    if (my_strnicmp(name, "LOOPER", 6) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_LOOPER_MESH, "Levels\\LevelImpossible-Looper");
        int meshVal = *(int*)((char*)ext + UNI_LOOPER_MESH);
        if (!meshVal) { DebugLog("LOOPER: mesh pointer is NULL, skipping"); *(int*)out1 = 0; *(int*)out2 = 0; { char sl[96]; wsprintfA(sl, "SKIP %s mesh Levels\\LevelImpossible-Looper missing", name); Gm_LogSkip(sl); } return; }
        void *mem = g_operatorNew(0x1500);
        if (mem) {
            obj = g_LooperCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (pose pump reads type-15 slots). */
            /* ctor-NULL guard: a failed ctor returns NULL; the old code
             * appended + deref'd [0x435] unconditionally (AV) and left
             * out-params stale on alloc failure. */
            if (obj) {
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)obj);
                if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
                { char ib[128]; wsprintfA(ib, "SPAWN %s x=%d y=%d z=%d mesh=0x%X obj=0x%X", name, (int)x, (int)y, (int)z, meshVal, (int)obj); ImpDiag(ib); }
            }
        }
        *(int*)out1 = (int)obj; *(int*)out2 = obj ? (int)((DWORD*)obj)[0x435] : 0;
        return;
    }

    /* ── GEAR (Impossible) ── */
    if (my_strnicmp(name, "GEAR", 4) == 0 && my_strnicmp(name, "BIGGEAR", 7) != 0) {
        S1EnsureMeshWorld(board, ext, UNI_GEAR_MESH, "Levels\\LevelImpossible-Gear");
        int meshVal = *(int*)((char*)ext + UNI_GEAR_MESH);
        if (!meshVal) { DebugLog("GEAR: mesh pointer is NULL, skipping"); *(int*)out1 = 0; *(int*)out2 = 0; { char sl[96]; wsprintfA(sl, "SKIP %s mesh Levels\\LevelImpossible-Gear missing", name); Gm_LogSkip(sl); } return; }
        void *mem = g_operatorNew(0x1514);
        if (mem) {
            /* ImpDiag BEFORE the append: on-box logs die at GEAR07 (after
             * SPAWN never prints) — the fault sits in the append or the
             * next create entry. Pre-append line pins which. */
            obj = g_GearCtor(mem, (int)board, x, y, z, x2, y2, z2, meshVal);
            /* ctor-NULL guard (same as LOOPER). */
            if (obj) {
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)obj);
                if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
                { char ib[128]; wsprintfA(ib, "SPAWN %s x=%d y=%d z=%d mesh=0x%X obj=0x%X", name, (int)x, (int)y, (int)z, meshVal, (int)obj); Gm_LogSkip(ib); }
            }
        }
        *(int*)out1 = (int)obj; *(int*)out2 = obj ? (int)((DWORD*)obj)[0x435] : 0;
        return;
    }

    /* ── BIGGEAR (Impossible) ──
     * Native passes RAW SCRATCH (board+0x4374: op_new'd 0x10D0, never
     * initialized) as the ctor's last arg — NOT a mesh holder. The ctor
     * chain only reads [arg+4] into gear+4/sub+4; a real holder plants
     * gfx there where vanilla has 0/garbage, misplacing the gear
     * (climbable teeth, misoriented render). One shared scratch per
     * board, exactly like native. Small GEARs keep their file holder:
     * native passes the BigGear holder there whose +4 is also gfx, so
     * both worlds already agree. */
    if (my_strnicmp(name, "BIGGEAR", 7) == 0) {
        /* v39.15 FIX (Impossible dies at first BIGGEAR, rig+on-box):
         * the raw-scratch ctor arg faults in Gear_ctor's chain (scratch
         * sub-object at +4 is uninitialized malloc garbage; ctor derefs
         * it). Native passes raw scratch too — but native's scratch is
         * board+0x4374, a slot Board_ctor zeroed and native code fills;
         * our malloc'd block is garbage-filled. Feed the file mesh
         * holder instead (same as small GEAR): guaranteed initialized.
         * Teeth/render parity note in the old comment below still holds
         * for the +4-gfx question; survival first. */
        S1EnsureMeshWorld(board, ext, UNI_BIGGEAR_MESH, "Levels\\LevelImpossible-BigGear");
        int scratchVal = 0;
        if (ext) scratchVal = *(int*)((char*)ext + UNI_BIGGEAR_MESH);
        if (!scratchVal) { DebugLog("BIGGEAR: mesh missing, skipping"); *(int*)out1 = 0; *(int*)out2 = 0; { char sl[96]; wsprintfA(sl, "SKIP %s mesh Levels\\LevelImpossible-BigGear missing", name); Gm_LogSkip(sl); } return; }
        void *mem = g_operatorNew(0x1514);
        if (mem) {
            obj = g_GearCtor(mem, (int)board, x, y, z, x2, y2, z2, scratchVal);
            /* ctor-NULL guard (same as LOOPER). */
            if (obj) {
                DWORD *o = (DWORD *)obj;
                o[0x43D] = 0x3F000000;
                /* Native Impossible create (0x4181E8) arms TOUCH biggears with
                 * movb $1,+0x1510 — the exact byte Gear_AddBall (0x43E9C0)
                 * gates on. HB+ wrote +0x544 (dec 1348), a different field,
                 * so +0x1510 stayed 0, AddBall always early-outed, rider lists
                 * stayed empty and 0x43E600 never carried the ball: no ride
                 * physics on large gears. Name-only gate (TOUCH substring),
                 * same strings the native 0x4BAC20 scan tests. */
                if (strstr(name, "TOUCH")) *(char*)((char*)obj + 0x1510) = 1;
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)obj);
                if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
                { char ib[128]; wsprintfA(ib, "SPAWN %s x=%d y=%d z=%d mesh=0x%X obj=0x%X", name, (int)x, (int)y, (int)z, scratchVal, (int)obj); Gm_LogSkip(ib); }
            }
        }
        *(int*)out1 = (int)obj; *(int*)out2 = obj ? (int)((DWORD*)obj)[0x435] : 0;
        return;
    }

    /* ── ROTATOR (Impossible) ── */
    if (my_strnicmp(name, "ROTATOR", 7) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_ROTATOR_MESH, "Levels\\LevelImpossible-Rotator");
        int meshVal = *(int*)((char*)ext + UNI_ROTATOR_MESH);
        if (!meshVal) { DebugLog("ROTATOR: mesh pointer is NULL, skipping"); *(int*)out1 = 0; *(int*)out2 = 0; { char sl[96]; wsprintfA(sl, "SKIP %s mesh Levels\\LevelImpossible-Rotator missing", name); Gm_LogSkip(sl); } return; }
        void *mem = g_operatorNew(0x1508);
        if (mem) {
            obj = g_RotatorImpossibleCtor(mem, (int)board, x, y, z, meshVal);
            /* ctor-NULL guard (same as LOOPER). */
            if (obj) {
                DWORD *o = (DWORD *)obj;
                o[0x43A] = 0x3F800000;
                if (g_RNG && RNG_call((void*)0x4F7360, 0, 2, 0) == 0)
                    o[0x43A] = 0xBF800000;
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)obj);
                if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
                { char ib[128]; wsprintfA(ib, "SPAWN %s x=%d y=%d z=%d mesh=0x%X obj=0x%X", name, (int)x, (int)y, (int)z, meshVal, (int)obj); Gm_LogSkip(ib); }
            }
        }
        *(int*)out1 = (int)obj; *(int*)out2 = obj ? (int)((DWORD*)obj)[0x435] : 0;
        return;
    }

    /* ── PENDULUM (Impossible) ── */
    if (my_strnicmp(name, "PENDULUM", 8) == 0) {
        S1EnsureMeshWorld(board, ext, UNI_PENDULUM_MESH, "Levels\\LevelImpossible-Pendulum");
        int meshVal = *(int*)((char*)ext + UNI_PENDULUM_MESH);
        if (!meshVal) { DebugLog("PENDULUM: mesh pointer is NULL, skipping"); *(int*)out1 = 0; *(int*)out2 = 0; { char sl[96]; wsprintfA(sl, "SKIP %s mesh Levels\\LevelImpossible-Pendulum missing", name); Gm_LogSkip(sl); } return; }
        void *mem = g_operatorNew(0x1504);
        if (mem) {
            obj = g_PendulumCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (pose pump reads type-15 slots). */
            /* ctor-NULL guard (same as LOOPER). */
            if (obj) {
                if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + 0x2578), (int)obj);
                renderOut = ((DWORD*)obj)[0x435];
                { char ib[128]; wsprintfA(ib, "SPAWN %s x=%d y=%d z=%d mesh=0x%X obj=0x%X", name, (int)x, (int)y, (int)z, meshVal, (int)obj); ImpDiag(ib); }
            }
        }
        if (ext) Gm_CreateSlot(board, ext, 15, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── BBRIDGE1/2 (any race carrying BBRIDGE S1s) ── */
    if (skind == K_BBRIDGE) {
        /* Breakable bridge halves — generic presence-driven path (no slot,
         * content, or native-board checks: any level with BBRIDGE1/2 S1s
         * gets working halves). Mesh: prefer the native board mesh slots
         * (0x5410/0x5414, where Master create reads them), file mesh into
         * ext otherwise. Objs: ext slots + native 0x5418/0x541C mirrors
         * (the native BONKPOPUP break reads them there). Restored
         * 2026-11-19: v13.22 dropped both mirrors and the custom proximity
         * break fired early instead. Listed in UNI_OBJ_LIST so the scene
         * renders them. */
        int bNum = name[7] - '0';
        int meshOff = (bNum == 1) ? UNI_BBRIDGE1_MESH : UNI_BBRIDGE2_MESH;
        int storeOff = (bNum == 1) ? UNI_BBRIDGE1_OBJ : UNI_BBRIDGE2_OBJ;
        int natMeshOff = (bNum == 1) ? 0x5410 : 0x5414;
        int natObjOff = (bNum == 1) ? 0x5418 : 0x541C;
        int meshVal = BoardMeshOrZero(board, natMeshOff);
        if (!meshVal) {
            S1EnsureMeshWorld(board, ext, meshOff, (bNum == 1) ? "Levels\\Level10-Bridge1" : "Levels\\Level10-Bridge2");
            void* bbExt2 = GetBoardExt(board); if (!bbExt2) bbExt2 = ext;
            meshVal = bbExt2 ? *(int*)((char*)bbExt2 + meshOff) : *(int*)((char*)ext + meshOff);
        }
        if (!meshVal) { DebugLog("BBRIDGE: mesh pointer is NULL, skipping"); { char sf[160]; wsprintfA(sf, "SPAWN-FAIL %s s1='%s'", "BBRIDGE", name ? name : "?"); Gm_LogSkip(sf); } *(int*)out1 = 0; *(int*)out2 = 0; return; }
        { char bg[192]; wsprintfA(bg, "BBRIDGE create s1=%.16s mesh=0x%08X meshvt=0x%08X mesh480=0x%08X", name, (DWORD)meshVal,
            IsBadReadPtr((void *)meshVal, 4) ? 0 : *(DWORD *)meshVal,
            IsBadReadPtr((char *)meshVal + 0x480, 4) ? 0 : *(DWORD *)((char *)meshVal + 0x480)); Gm_LogSkip(bg); }
        void *mem = g_operatorNew(0x1100);
        if (mem) {
            obj = g_BreakBridgeCtor(mem, (int)board, x, y, z, meshVal);
            /* v1.1.0: euler drawer-only (ctor fills +0x10E0/FC/F4/E4;
             * alloc 0x1100). Pose pump reads type-11 slots. */
            { char bg2[192]; wsprintfA(bg2, "BBRIDGE ctor s1=%.16s obj=0x%08X vt=0x%08X board10D0=0x%08X mesh480=0x%08X", name, (DWORD)obj,
                obj && !IsBadReadPtr(obj, 4) ? *(DWORD *)obj : 0,
                obj && !IsBadReadPtr((char *)obj + 0x10D0, 4) ? *(DWORD *)((char *)obj + 0x10D0) : 0,
                obj && !IsBadReadPtr((char *)obj + 0x480, 4) ? *(DWORD *)((char *)obj + 0x480) : 0); Gm_LogSkip(bg2); }
            /* ctor-NULL guard (same as LOOPER). */
            if (!obj) { *(int*)out1 = 0; *(int*)out2 = 0; return; }
            if (g_AthenaListAppend) g_AthenaListAppend((void*)((char*)board + UNI_OBJ_LIST), (int)obj);
            void* bbExt = GetBoardExt(board); if(!bbExt) bbExt=ext;
            if(bbExt) *(void **)((char *)bbExt + storeOff) = obj;
            /* Native drive reads board+0x5418/0x541C (Master create stores
             * EDI there) — mirror it so the native break path finds ours. */
            if (BoardHasOffset(board, natObjOff, 4)) *(void **)((char *)board + natObjOff) = obj;
            renderOut = ((DWORD*)obj)[0x438];
        }
        if (ext) Gm_CreateSlot(board, ext, 11, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = (int)obj; *(int*)out2 = renderOut;
        return;
    }

    /* ── SMASHER1/2 (Glass) ──
     * Writes position floats to dedicated REND_GLASS_* offsets.
     * Original game stores 3 floats (X,Y,Z) at board+0x436C/0x4370/0x4374.
     * Render block passes them to Timer vtable[0x08](timer, X, Y, Z). */
    if (my_strnicmp(name, "SMASHER1", 8) == 0) {
        *(float *)((char *)ext + REND_GLASS_S1_X) = x;
        *(float *)((char *)ext + REND_GLASS_S1_Y) = y;
        *(float *)((char *)ext + REND_GLASS_S1_Z) = z;
        /* v1.1.0: S1 euler mirror (render composes Rbase). */
        *(float *)((char *)ext + REND_GLASS_S1_RX) = x2;
        *(float *)((char *)ext + REND_GLASS_S1_RY) = y2;
        *(float *)((char *)ext + REND_GLASS_S1_RZ) = z2;
        *(DWORD *)((char *)ext + REND_GLASS_TRANSP1) = 0;
        *(char *)((char *)ext + REND_GLASS_FLAG1) = 0;
        *(char *)((char *)ext + REND_GLASS_HAVE1) = 1;
        /* SEPARATED: no board write at create. Ext mirrors are the
         * glass source; gm_04 refills the native pane slots right
         * before the 0x417C00 delegate each frame (native reads them
         * only there). Writing here collided with pillar/neon/mesh
         * slots on mashups (Megamix crash 0001:57EEA). */
        /* Symmetric drawer with SMASHER2 (type 14, obj=NULL): keeps pane
         * order 1,2 = index 0,1 for any future type-14 walk. */
        if (ext) Gm_CreateSlot(board, ext, 14, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = 0; *(int*)out2 = 0;
        return;
    }
    if (my_strnicmp(name, "SMASHER2", 8) == 0) {
        *(float *)((char *)ext + REND_GLASS_S2_X) = x;
        *(float *)((char *)ext + REND_GLASS_S2_Y) = y;
        *(float *)((char *)ext + REND_GLASS_S2_Z) = z;
        /* v1.1.0: S1 euler mirror. */
        *(float *)((char *)ext + REND_GLASS_S2_RX) = x2;
        *(float *)((char *)ext + REND_GLASS_S2_RY) = y2;
        *(float *)((char *)ext + REND_GLASS_S2_RZ) = z2;
        *(DWORD *)((char *)ext + REND_GLASS_TRANSP2) = 0xC2B40000; /* -90.0f */
        *(char *)((char *)ext + REND_GLASS_FLAG2) = 0;
        *(char *)((char *)ext + REND_GLASS_HAVE2) = 1;
        /* SEPARATED: no board write at create (see SMASHER1). */
        if (ext) Gm_CreateSlot(board, ext, 14, x, y, z, x2, y2, z2, obj, name);
        *(int*)out1 = 0; *(int*)out2 = 0;
        return;
    }

    /* ── TARBUBBLE (Dizzy) ──
     * S1: TARBUBBLE — DizzyBoard_Update uses board+0x11E4 list.
     * Mod stores into ext+UNI_TARBUBBLE_LIST so Feature_SwirlZones can spawn bubbles. */
    if (my_strnicmp(name, "TARBUBBLE", 9) == 0) {
        void *entry = g_operatorNew(0x20);
        if (entry) {
            memset(entry, 0, 0x20);
            *(float *)((char *)entry + 0x04) = x;
            *(float *)((char *)entry + 0x08) = y;
            *(float *)((char *)entry + 0x0C) = z;
            if (g_AthenaListAppend) g_AthenaListAppend((void *)((char *)ext + UNI_TARBUBBLE_LIST), (int)entry);
        }
        *(int*)out1 = 0; *(int*)out2 = 0;
        return;
    }

    /* v1.3.0 level mods: custom S1 create-refs. A loaded level DLL
     * may claim any name global_mod doesn't own (builtins returned
     * above). First claim wins; out-params already set by the DLL. */
    if (GmLevel_Create(board, ext, name, s1data, out1, out2)) return;

    /* Unknown object — no-op, but label it (entry log at fn top already
     * printed the full name; this marks the fallthrough as a deliberate
     * skip so future S1 additions are diagnosable, not silent). */
    {
        char udbg[96];
        int ulen = 0;
        while (name[ulen] && ulen < 48) ulen++;
        {
            int ui;
            char *dst = udbg;
            const char *prefix = "CreateDynamicObjects: unknown S1 '";
            while (*prefix) *dst++ = *prefix++;
            for (ui = 0; ui < ulen; ui++) *dst++ = name[ui];
            *dst++ = '\''; *dst++ = '\0';
        }
        DebugLog(udbg);
    }
    /* Unknown S1: log only (no drawer — never a game object). */
    if (ext) { char unk[128];
        wsprintfA(unk, "UNKNOWN S1 '%.48s' pos=%d,%d,%d", name, (int)x, (int)y, (int)z);
        DebugLog(unk);
        Gm_LogCreated(unk); }
        *(int*)out1 = 0; *(int*)out2 = 0;
}

/* CENSUS wrapper (object audit 2026-10-24): every CreateDynamicObjects
 * call on every board funnels through here, so the log holds a complete
 * per-race object census (EXPECTED = S1REF lines, ACTUAL = these lines).
 * vtable slot 33 points at this wrapper; it delegates to the Impl above
 * (fast-path native orig or our mirrors) then logs name + out params. */
void __thiscall UniversalCreateDynamicObjects(void *board, char *name, void *out1, void *out2, int *s1data) {
    if (!name || !out1 || !out2 || !s1data) return;
    UniversalCreateDynamicObjectsImpl(board, name, out1, out2, s1data);
    /* SAW out-param capture (ToobDiag channel — DebugLog is off): the
     * native scene routes out2 (render) to the render lists, but the
     * scene is skipped on the fast path, so out2 is dropped and the
     * blades never draw. Log out1/out2 once per load to confirm. */
    if ((name[0] == 'S' || name[0] == 's') && (my_stricmp(name, "SAW") == 0 || my_stricmp(name, "SAW2") == 0)) {
        char sawdbg[160];
        wsprintfA(sawdbg, "SAWCREATE name=%s out1=0x%08X out2=0x%08X", name, *(DWORD *)out1, *(DWORD *)out2);
        ToobDiag(sawdbg);
    }
    /* Spinner-vt hunt (crash 0001:00038A4B in 439A30 via spinner slot35):
     * log any created obj carrying the spinner vtable + bridge-ish names. */
    {
        DWORD o1 = *(DWORD *)out1;
        if (o1 && !IsBadReadPtr((void *)o1, 4)) {
            DWORD ovt = *(DWORD *)o1;
            if (ovt == g_moduleBase + 0xD51E0 || strstr(name, "BRIDGE") || strstr(name, "bridge")) {
                char spdbg[192];
                wsprintfA(spdbg, "SPINHUNT name=%.32s out1=0x%08X vt=0x%08X f8=0x%08X fc=%d",
                    name, o1, ovt,
                    (!IsBadReadPtr((char *)o1 + 0x10F8, 4)) ? *(DWORD *)((char *)o1 + 0x10F8) : 0xDEAD,
                    (!IsBadReadPtr((char *)o1 + 0x10FC, 4)) ? *(int *)((char *)o1 + 0x10FC) : -9999);
                Gm_LogSkip(spdbg);
            }
        }
    }
    {
        void *censext = GetBoardExt(board);
        int cslot = censext ? ContentFileId(censext) : 0;
        int clevel = GetCurrentLevel(board);
        char censdbg[256];
        wsprintfA(censdbg, "CREATE census: name='%.48s' slot=%d content=%d out1=0x%08X out2=0x%08X",
            name, clevel, cslot, *(DWORD *)out1, *(DWORD *)out2);
        DebugLog(censdbg);
        if (cslot == 13) SkyDiag(censdbg);
    }
}
