/* Chapter 11 - Dynamic drawer cabinet (The Global Mod v01, unified v39).
 * S1-driven: count instances per type, index table remembers which drawer
 * each S1 instance lives in. Legacy singletons stay as index-0 aliases so
 * existing feature blocks keep working (step 2 of the v39 migration will
 * point them at the cabinet too).
 *
 * v39 cabinet redesign (RodentRacer design): every drawer instance (idx>=1)
 * gets its own card in ONE heap cabinet with a single growing sequence —
 * no per-family trays, no shared 64-card pools. The cabinet remembers where
 * each card went via a flat index array {type, idx, globalSlot} stored in
 * the same heap block (block header: total, cap). The block grows (x2,
 * HeapReAlloc) whenever a new card doesn't fit; pointers into cards are
 * only ever obtained fresh via Gm_DynSlotPtr, never cached across creates,
 * so the move on grow is invisible. Card stays 64B.
 *
 * v39.7 (this build): the planned next step — the cabinet finally GROWS.
 * Grow = HeapAlloc a NEW block at 2x cap, memcpy header+cards+index, then
 * HeapFree the old block and repoint the ext. Cards beyond `total` in the
 * fresh block are zeroed by the alloc. Fail-closed: if the new alloc fails
 * the old block stays untouched and the create is dropped+logged (same
 * shape as v39.6's FULL). Initial cap is small (256) so stock levels pay
 * one grow at most (32..256 total cards typical; max ~54 same-family).
 * W15 also resolves here (v39.6): the family tag write collided with the
 * drawbridge-deck rider gate at gm_06_collision.c:513 / shell:2299, which
 * tests W15==1. v38 wrote W15=0.0f (bits 0) so the gate never passed
 * (latent bug — the old [15]=1 mark never executed, see gm_05_create.c:1002)
 * but v39's tag (type 11 for every BONK card) made EVERY bridge drawer
 * read as a deck. v39.7 restores W15=0 on write and drops the vestigial
 * gate (both sites): the singleton UNI_BRIDGE_STATE check already covers
 * drawer 0; drawer>=1 decks carry via the bridge anim loop, not this gate.
 */
#define GM_DYN_BASE   0xBD00  /* header inside fixed ext (free: 0xBBC8-0xC000) */
#define GM_DYN_MAGIC  0x474D4459  /* 'GMDY' */
#define GM_DYN_MAXTYPES 32 /* v1.1.0: 16 native + 16 all-custom (SECRET=16) */
#define GM_DYN_PERSLOT 64     /* legacy: initial per-family hint only (v39: cabinet is unified/growing) */
#define GM_DYN_CAB_INIT 256  /* v39.7: small start; cabinet grows x2 on demand */
#define GM_DYN_CAB_MAGIC 0x474D4342 /* 'GMCB' block header tag */
static void Gm_LogCreated(const char *line);
/* v1.1.0 review fix: OVF slots moved OUT of the cursor tail (0xBA74,
 * verified free — VAC_FACES ends 0xBA74, TIPPER_POSES starts 0xBB00).
 * Previously OVF_PTR sat at GM_DYN_BASE+0x60+32*4 == 0xBDE0 ==
 * GM_DYN_IDX0_CUST_BASE: cabinet ptr overwrote SECRET idx0. */
#define GM_DYN_OVF_PTR  0xBA74  /* void* overflow block */
#define GM_DYN_OVF_CAP  0xBA78  /* int slots per family */
/* idx-0 legacy singletons (first-created per family, e.g. WOBBLY1): Gm_CreateSlot
 * writes nothing for idx 0, so drawer scans (1..nd-1) never see them — touching
 * the beginning square platform resolved to the next drawer instead (Wobbly
 * 2026-12-11). Track {obj,x,y,z} per family here: 16 x 16B at 0xBEE0..0xBFE0
 * (verified free: last UNI_ define ends 0xBEE0, EXT_SIZE is 0xC000).
 * Board-scoped automatically (lives in per-board ext, zeroed fresh per board +
 * cleared in Gm_EnsureDynamic). via=5 when a resolver returns one. */
#define GM_DYN_IDX0_BASE 0xBEE0  /* 16 native families x 16B -> 0xBFE0 */
/* v1.1.0: idx0 for custom families 16..31 (SECRET=16). Table at
 * 0xBF2C overlaps UNI_MAGGLASS_MESH (0xBF80) after 84B — only entries
 * 16..20 fit before it. Entries >=21 would stomp MAGGLASS; keep custom
 * families <=20 (SECRET is the only one) or grow the table into the
 * 0xA880 render-data gap in a later revision. See review note. */
#define GM_DYN_IDX0_CUST_BASE 0xBF2C  /* 16 custom families x 16B (entries 16..20 safe) */
/* Drawer slot = 64B (16 words). Word map (family overlays share slots):
 *  W0 mesh  W1 render  W2 obj  W3 x  W4 y  W5 z  W6 rx  W7 ry  W8 rz
 *  W9 s1idx  W10 A  W11 B  W12 C  W13 D  W14 E  W15 spare (0; see v39.7 note)
 * Overlays: WHEEL: A=angle. SWIRL2: A=angle. WINDMILL: A=angle B=speed
 *  C=state D=counter E=decay. CHOMPER: A=cs B=liftY C=state D=counter.
 *  BRIDGE: A=angle C=state D=counter, pivot xyz in W3-5, deck render in W1. */
#define GM_DYN_SLOT_SIZE 64

/* type ids: each gets its own drawer family */
#define GMD_TIPPER    0
#define GMD_WATER     1
#define GMD_SWIRL     2
#define GMD_GLUEBIE   3
#define GMD_CATAPULT  4
#define GMD_MACE      5
#define GMD_DRAWBRIDGE 6
#define GMD_WINDMILL  7
#define GMD_TRAPDOOR  8
#define GMD_CHOMPER   9
#define GMD_TURRET    10
#define GMD_BONK      11  /* BONK/BRIDGE/SPINNER family */
#define GMD_FANSAW    12  /* FAN/SAWBLADE/BELL/JUDGE family */
#define GMD_WOBBLY    13  /* WOBBLY/WAVY */
#define GMD_POPCYL    14  /* POPCYLINDER/POPDOOR/CLOUDSCAPE */
#define GMD_LIFTER    15  /* LIFTER/SPEEDCYL/TIMEBUTTON/LOOPER/GEAR/PEND/ROT */
#define GMD_SECRET    16  /* v1.1.0: SECRET/SECRETUNLOCK (native all-custom slots 16..31) */

static const char *Gm_TypeName(int t) {
    switch (t) {
        case 0: return "TIPPER";
        case 1: return "WATER";
        case 2: return "SWIRL";
        case 3: return "GLUEBIE";
        case 4: return "CATAPULT";
        case 5: return "MACE";
        case 6: return "DRAWBRIDGE";
        case 7: return "WINDMILL";
        case 8: return "TRAPDOOR";
        case 9: return "CHOMPER";
        case 10: return "TURRET";
        case 11: return "BONK";
        case 12: return "FANSAW";
        case 13: return "WOBBLY";
        case 14: return "POPCYL";
        case 15: return "LIFTER";
        case 16: return "SECRET";
        default: return "?";
    }
}

static int Gm_HasSub(const char *hay, const char *needle) {
    int hl, nl, i;
    if (!hay || !needle || !needle[0]) return 0;
    hl = strlen(hay); nl = strlen(needle);
    if (nl > hl) return 0;
    for (i = 0; i <= hl - nl; i++) {
        if (my_strnicmp(hay + i, needle, nl) == 0) return 1;
    }
    return 0;
}

static int Gm_TypeForName(const char *name) {
    if (!name) return -1;
    /* S1 names are mesh paths (Levels\\Level3-Tipper) or N:/E: refs.
     * Match by substring so both forms route. */
    if (Gm_HasSub(name, "TIPPER")) return GMD_TIPPER;
    if (Gm_HasSub(name, "WATERWHEEL") || Gm_HasSub(name, "WHEELEMBED")) return GMD_WATER;
    if (Gm_HasSub(name, "SWIRL") || Gm_HasSub(name, "TarBubble")) return GMD_SWIRL;
    if (Gm_HasSub(name, "GLUEBIE")) return GMD_GLUEBIE;
    if (Gm_HasSub(name, "CATAPULT")) return GMD_CATAPULT;
    if (Gm_HasSub(name, "MACE")) return GMD_MACE;
    if (Gm_HasSub(name, "DRAWBRIDGE")) return GMD_DRAWBRIDGE;
    if (Gm_HasSub(name, "WINDMILL")) return GMD_WINDMILL;
    if (Gm_HasSub(name, "TRAPDOOR")) return GMD_TRAPDOOR;
    if (Gm_HasSub(name, "CHOMPER")) return GMD_CHOMPER;
    if (Gm_HasSub(name, "TURRET")) return GMD_TURRET;
    if (Gm_HasSub(name, "POPCYLINDER") || Gm_HasSub(name, "POPDOOR") || Gm_HasSub(name, "BONKCYLINDER") || Gm_HasSub(name, "CLOUDSCAPE")) return GMD_POPCYL; /* v39.94: before BONK (substring) */
    if (Gm_HasSub(name, "BONK") || Gm_HasSub(name, "BRIDGE") || Gm_HasSub(name, "SPINNER")) return GMD_BONK;
    if (Gm_HasSub(name, "FAN") || Gm_HasSub(name, "SAW") || Gm_HasSub(name, "BELL") || Gm_HasSub(name, "JUDGE")) return GMD_FANSAW;
    if (Gm_HasSub(name, "WOBBLY") || Gm_HasSub(name, "WAVY")) return GMD_WOBBLY;
    if (Gm_HasSub(name, "LIFTER") || Gm_HasSub(name, "SPEEDCYL") || Gm_HasSub(name, "TIMEBUTTON") || Gm_HasSub(name, "LOOPER") || Gm_HasSub(name, "GEAR") || Gm_HasSub(name, "PENDULUM") || Gm_HasSub(name, "ROTATOR") || Gm_HasSub(name, "BLOCKDAWG") || Gm_HasSub(name, "FALLOUT") || Gm_HasSub(name, "NEONPLATFORM") || Gm_HasSub(name, "DFLOOR") || Gm_HasSub(name, "TRODE") || Gm_HasSub(name, "MAGNIF")) return GMD_LIFTER;
    if (Gm_HasSub(name, "SECRET")) return GMD_SECRET; /* v1.1.0: after LIFTER (no overlap) */
    return -1;
}

/* Count S1 instances per drawer family. Mirrors ScanS1 walk (objDb+0x894 list). */
static void Gm_CountS1(void *meshWorld, int *counts) {
    int t;
    for (t = 0; t < GM_DYN_MAXTYPES; t++) counts[t] = 0;
    if (!meshWorld) return;
    {
        MEMORY_BASIC_INFORMATION mbi;
        DWORD objDb;
        int iter, count, idx, scan;
        DWORD *array;
        DWORD savedIter;
        if (!VirtualQuery(meshWorld, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
        objDb = *(DWORD *)((char *)meshWorld + 0x480);
        if (!objDb) return;
        if (!VirtualQuery((void *)objDb, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
        if (!g_AthenaListGetIterator || !g_AthenaListGetSize) return;
        if (!VirtualQuery((void *)(objDb + 0x894), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
        iter = g_AthenaListGetIterator((void *)(objDb + 0x894));
        if (iter < 0 || iter > 16) return;
        if (!VirtualQuery((void *)(objDb + 0x89C + iter * 4), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
        savedIter = *(DWORD *)(objDb + 0x89C + iter * 4);
        *(DWORD *)(objDb + 0x89C + iter * 4) = 0;
        if (!VirtualQuery((void *)(objDb + 0x898), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) { *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return; }
        count = *(int *)(objDb + 0x898);
        if (count <= 0 || count > 8192) { *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return; }
        if (!VirtualQuery((void *)(objDb + 0xCA0), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) { *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return; }
        array = *(DWORD **)(objDb + 0xCA0);
        if (!array) { *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return; }
        if (!VirtualQuery(array, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) { *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter; return; }
        *(DWORD *)(objDb + 0x89C + iter * 4) = 1;
        scan = count;
        for (idx = 0; idx < scan; idx++) {
            DWORD *obj = (DWORD *)array[idx];
            char *name;
            int ty;
            if (!obj) continue;
            if (!VirtualQuery(obj, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
            name = *(char **)obj;
            if (!name) continue;
            if (!VirtualQuery(name, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
            ty = Gm_TypeForName(name);
            if (ty >= 0 && ty < GM_DYN_MAXTYPES) {
                counts[ty]++; /* v39: no more 64 clamp — cabinet grows */
            }
        }
        *(DWORD *)(objDb + 0x89C + iter * 4) = savedIter;
    }
}

/* Header lives at ext+GM_DYN_BASE (fixed). Overflow drawers live at ext+0xC000. */
static int *Gm_DynCounts(void *ext) { return (int *)((char *)ext + GM_DYN_BASE + 8); }
static int Gm_DynExtra(void *ext) { return *(int *)((char *)ext + GM_DYN_BASE + 8 + GM_DYN_MAXTYPES * 4); }
/* Unified cabinet block (v39) — replaces the old fixed overflow block.
 * One HeapAlloc per board ext holding: [64B header][cards cap*64B][index cap*12B].
 * Header words: W0 magic, W1 total cards used, W2 capacity (cards+index),
 * W3 slot lookups, W4 slot misses (diag, v39.3),
 * W3.. reserved. Index entry i (creation order): {type, idx, globalSlot}.
 * Grows x2 via HeapReAlloc when full; ext only stores the block pointer
 * (GM_DYN_OVF_PTR), refreshed on every grow. */
#define GM_DYN_CAB_HDR 64
#define GM_DYN_CAB_IDXOFF(cap) (GM_DYN_CAB_HDR + (cap) * GM_DYN_SLOT_SIZE)
#define GM_DYN_CAB_BYTES(cap) (GM_DYN_CAB_IDXOFF(cap) + (cap) * 12)
typedef struct { int type; int idx; int slot; } GmCabIdx;
static int Gm_CabFreeBlock(void *blk); /* v39.7 fwd: grow frees the old block */
static void *Gm_CabBlock(void *ext) {
    void *blk;
    if (!ext) return NULL;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return NULL;
    blk = *(void **)((char *)ext + GM_DYN_OVF_PTR);
    if (!blk) return NULL;
    if (*(DWORD *)blk != GM_DYN_CAB_MAGIC) return NULL; /* stale/foreign ptr */
    return blk;
}
/* Ensure the cabinet holds at least `need` cards. Returns block (may have
 * moved) or NULL on alloc failure (old block left intact). */
static void *Gm_EnsureCabinet(void *ext, int need) {
    void *blk;
    int cap, total;
    if (!ext) return NULL;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return NULL;
    blk = Gm_CabBlock(ext);
    if (!blk) {
        cap = GM_DYN_CAB_INIT;
        while (cap < need) cap *= 2;
        blk = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            (DWORD)GM_DYN_CAB_BYTES(cap));
        if (!blk) return NULL;
        *(DWORD *)blk = GM_DYN_CAB_MAGIC;
        ((int *)blk)[1] = 0;             /* total */
        ((int *)blk)[2] = cap;           /* capacity */
        *(void **)((char *)ext + GM_DYN_OVF_PTR) = blk;
        *(int *)((char *)ext + GM_DYN_OVF_CAP) = cap; /* legacy mirror of cap */
        { char ob[96]; wsprintfA(ob, "DYN: cabinet block=%p cap=%d total=0",
            blk, cap); DebugLog(ob); Gm_LogCreated(ob); }
        return blk;
    }
    cap = ((int *)blk)[2];
    total = ((int *)blk)[1];
    if (need <= cap) return blk; /* fits: caller appends at slot = total < cap */
    /* v39.7: grow x2. Alloc-new + copy + free-old. Safe by the cabinet
     * invariant: card pointers are never cached across creates (callers
     * re-resolve via Gm_DynSlotPtr every use), so the move is invisible.
     * Fail-closed: alloc failure leaves the old block untouched and the
     * create is dropped+logged by the caller. The copy covers exactly
     * header + total cards + total index entries of the OLD block; the
     * rest of the new block stays zeroed (HEAP_ZERO_MEMORY). */
    {
        int ncap = cap * 2;
        void *nb;
        GmCabIdx *oix, *nix;
        while (ncap < need) ncap *= 2;
        nb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            (DWORD)GM_DYN_CAB_BYTES(ncap));
        if (!nb) {
            char gb[128];
            wsprintfA(gb, "DYN: cabinet GROW-FAIL need=%d cap=%d total=%d (v39.7)",
                need, cap, total);
            Gm_LogCreated(gb);
            return NULL;
        }
        memcpy(nb, blk, (size_t)GM_DYN_CAB_IDXOFF(cap) + (size_t)total * 12);
        oix = (GmCabIdx *)((char *)blk + GM_DYN_CAB_IDXOFF(cap));
        nix = (GmCabIdx *)((char *)nb + GM_DYN_CAB_IDXOFF(ncap));
        memcpy(nix, oix, (size_t)total * 12);
        ((int *)nb)[2] = ncap; /* capacity; total/hits/misses copied verbatim */
        *(void **)((char *)ext + GM_DYN_OVF_PTR) = nb;
        *(int *)((char *)ext + GM_DYN_OVF_CAP) = ncap;
        Gm_CabFreeBlock(blk);
        { char gb[160];
          wsprintfA(gb, "DYN: cabinet GROW %d->%d total=%d (v39.7)", cap, ncap, total);
          DebugLog(gb); Gm_LogCreated(gb); }
        return nb;
    }
}
static void *Gm_EnsureOverflow(void *ext) { return Gm_EnsureCabinet(ext, 1); }
/* Free ONE cabinet heap block (v39.2: split from Gm_FreeDynamic).
 * HeapFreeValidated guards the process-heap ownership: on the
 * reload-same-ext path the stale OVF_PTR can point at a block already
 * freed by a sibling teardown (double-free) or at recycled heap memory
 * whose first word no longer reads GMCB. HeapValidate returns FALSE for
 * freed blocks, so a second visit is a no-op. Returns 1 if freed. */
static int Gm_CabFreeBlock(void *blk) {
    if (!blk) return 0;
    if (*(DWORD *)blk != GM_DYN_CAB_MAGIC) return 0;
    if (!HeapValidate(GetProcessHeap(), 0, blk)) return 0;
    HeapFree(GetProcessHeap(), 0, blk);
    return 1;
}
/* Free the cabinet heap block (v39: was leaked on every level load).
 * v39.2: reads the block pointer BEFORE the magic check and NULLs the
 * ext fields unconditionally — the old order bailed on a stale header
 * (ext reused for a board whose GM_DYN header was already re-stamped)
 * and leaked/left a dangling pointer that Gm_CabBlock then trusted
 * only via its own magic check... which recycled heap memory can
 * satisfy by coincidence. HeapValidate in Gm_CabFreeBlock closes that. */
void Gm_FreeDynamic(void *ext) {
    /* v39.10 FIX (user box: every level after the first white-screens):
     * DESTROY the cabinet block here (magic + HeapValidate + HeapFree,
     * Gm_CabFreeBlock). v39.5's "leak but null the fields" left the old
     * cabinet block ALIVE on the process heap while nulling OVF_PTR —
     * the game's operator-new then RECYCLES that block for level-2
     * objects (meshWorld, renders, ...) whose headers overwrite it.
     * On the reload-same-ext path the stale OVF_PTR is dead weight and
     * Gm_EnsureDynamic frees it via here (cursors-zero check) — with
     * the fields already nulled by a prior Gm_FreeDynamic call, nothing
     * guarded the recycled block except Gm_CabBlock's GMCB check, and
     * the LEAKED block itself was free game for the allocator. Freeing
     * the block removes the recycle hazard entirely. Double-free is
     * impossible: OVF_PTR is nulled BEFORE the free, and Gm_CabFreeBlock
     * re-checks magic+HeapValidate. ORDER MATTERS: read+null first,
     * then free — never the reverse (0xBDA0/0xBDA4 writes in the caller
     * must precede any HeapFree of the ext itself). */
    void *blk;
    if (!ext) return;
    blk = *(void **)((char *)ext + GM_DYN_OVF_PTR);
    *(void **)((char *)ext + GM_DYN_OVF_PTR) = NULL;
    *(int *)((char *)ext + GM_DYN_OVF_CAP) = 0;
    if (blk) Gm_CabFreeBlock(blk);
}
static void *Gm_DynSlotPtr(void *ext, int type, int idx) {
    /* idx 0 = legacy singleton (caller uses existing UNI_* slot).
     * idx>=1 = cabinet card remembered by the flat index (v39). */
    void *blk;
    int total, i;
    GmCabIdx *ix;
    if (!ext || type < 0 || type >= GM_DYN_MAXTYPES || idx < 1) return NULL;
    blk = Gm_CabBlock(ext);
    if (!blk) return NULL;
    if (!HeapValidate(GetProcessHeap(), 0, blk)) return NULL; /* freed-but-committed corpse */
    total = ((int *)blk)[1];
    if (total <= 0) return NULL;
    ix = (GmCabIdx *)((char *)blk + GM_DYN_CAB_IDXOFF(((int *)blk)[2]));
    for (i = 0; i < total; i++) {
        if (ix[i].type == type && ix[i].idx == idx) {
            if (ix[i].slot < 0 || ix[i].slot >= ((int *)blk)[2]) { ((int *)blk)[4]++; return NULL; }
            ((int *)blk)[3]++;
            return (void *)((char *)blk + GM_DYN_CAB_HDR +
                (DWORD)(ix[i].slot * GM_DYN_SLOT_SIZE));
        }
    }
    ((int *)blk)[4]++; /* v39.3 diag: miss counter (header W4) */
    return NULL;
}


#define GM_DYN_CURSOR_BASE (GM_DYN_BASE + 0x60)  /* 16 x int create cursors */

/* Double-fire suppression (Up-crash fix 2026-11-25): the same board+type+obj
 * arriving twice in a row (native re-create path) reuses its idx instead of
 * appending a duplicate drawer. Board-scoped so address reuse can't skip a
 * legit first create. NULL objs never suppress (deferred-obj instances). */
static void *g_dynLastBoard[GM_DYN_MAXTYPES] = {0};
static DWORD g_dynLastObj[GM_DYN_MAXTYPES] = {0};
static int g_dynLastIdx[GM_DYN_MAXTYPES] = {0};

/* Created-log: one shared game-dir log with wlog (DebugLog is globally
 * off). Header per level load + one line per successful drawer
 * registration. Lines land in global_mod.log as "[created] ..." so the
 * channel is obvious in the merged file. The shell truncates the file
 * once per launch (init_impl, CREATE_ALWAYS); this writer only appends.
 * Public-build policy (GM_LOG_VERBOSE=0): the keep/drop decision is made
 * by Gm_LogKeep in the shell (single choke point for both writers), so
 * this writer just forwards the composed "[created] ..." line. */
static void Gm_LogCreated(const char *line) {
    char out[1200];
    int n = 0, i, len;
    if (!line || !line[0]) return;
    len = (int)strlen(line);
    if (len > 1100) len = 1100;
    for (i = 0; i < 10; i++) out[n++] = "[created] "[i];
    for (i = 0; i < len; i++) out[n++] = line[i];
    if (len < 2 || line[len - 2] != '\r' || line[len - 1] != '\n') {
        out[n++] = '\r'; out[n++] = '\n';
    }
    if (!Gm_LogKeep(out)) return;
    Gm_LogWrite(out, n);
}

/* Per-create registration: remembers which drawer each S1 instance got.
 * idx 0 = legacy singleton (existing UNI_* slots drive it).
 * idx>=1 = overflow drawer written here. Returns idx, -1 on error. */
extern int g_loadingContentId; /* set per load in UniversalConstructor (gm_00_core.c) */
static const char *Gm_RaceName(int id) {
    switch (id) {
        case 1: return "WARM-UP"; case 2: return "BEGINNER";
        case 3: return "INTERMEDIATE"; case 4: return "DIZZY";
        case 5: return "TOWER"; case 6: return "UP";
        case 7: return "NEON"; case 8: return "EXPERT";
        case 9: return "ODD"; case 10: return "TOOB";
        case 11: return "WOBBLY"; case 12: return "GLASS";
        case 13: return "SKY"; case 14: return "MASTER";
        case 15: return "IMPOSSIBLE"; default: return "?";
    }
}
/* Public skip-log line (mesh-missing etc.): gm_05_create.c fwd-declares this.
 * DebugLog is globally off, so skips would otherwise vanish silently.
 * Lands in the same global_mod.log as the shell's wlog lines. */
void Gm_LogSkip(const char *line) { Gm_LogCreated(line); }
static int Gm_CreateSlot(void *board, void *ext, int type,
    float x, float y, float z, float rx, float ry, float rz, void *obj,
    const char *s1name) {
    int *cursors;
    int idx, *counts;
    void *slot;
    char dbg[160];
    if (!ext || type < 0 || type >= GM_DYN_MAXTYPES) return -1;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return -1;
    /* Ext<->board binding check (Up-crash fix 2026-11-25): hooks fall back
     * to a passed-in ext when GetBoardExt fails closed on a dangling block
     * (freed-but-committed). Writing drawers into a dead ext heap-corrupts
     * and the crash lands pages later in unrelated menu code. Refuse
     * orphan/stale ext — re-resolve from the map, else log + skip. */
    {
        int ei, bound = 0;
        for (ei = 0; ei < MAX_EXT_MAP; ei++)
            if (g_extMap[ei].ext == ext) { bound = (g_extMap[ei].board == board); break; }
        if (!bound) {
            void *live = GetBoardExt(board);
            if (!live || *(DWORD *)((char *)live + GM_DYN_BASE) != GM_DYN_MAGIC) {
                char nb[160];
                wsprintfA(nb, "DYNCREATE: %s REJECTED stale/orphan ext=0x%08X board=0x%08X",
                    Gm_TypeName(type), (DWORD)ext, (DWORD)board);
                DebugLog(nb);
                Gm_LogCreated(nb);
                return -1;
            }
            ext = live;
        }
    }
    /* Same board+type+obj twice in a row = native double-fire: reuse idx. */
    if (obj && g_dynLastBoard[type] == board && g_dynLastObj[type] == (DWORD)obj)
        return g_dynLastIdx[type];
    cursors = (int *)((char *)ext + GM_DYN_CURSOR_BASE);
    counts = Gm_DynCounts(ext);
    idx = cursors[type];
    /* v39: no per-family cap — the unified cabinet grows on demand.
     * (counts[] is now informational only, same as before.) */
    if (idx < 0) idx = 0;
    if (idx < counts[type]) {
        /* valid instance */
    } else {
        /* Unscanned/late S1 (sub-mesh refs the scan missed) — still track. */
    }
    cursors[type] = idx + 1;
    if (idx == 0) {
        /* Legacy singleton owns drawer 0 — nothing extra to write, EXCEPT the
         * idx-0 table (resolvers scan 1..nd-1 and would otherwise never see
         * the first-created instance, e.g. WOBBLY1). */
        { DWORD *t0 = (DWORD *)((char *)ext + (type < 16 ? GM_DYN_IDX0_BASE : GM_DYN_IDX0_CUST_BASE));
          int t0i = (type < 16) ? type : (type - 16);
          t0[t0i * 4] = (DWORD)obj;
          ((float *)t0)[t0i * 4 + 1] = x;
          ((float *)t0)[t0i * 4 + 2] = y;
          ((float *)t0)[t0i * 4 + 3] = z; }
        g_dynLastBoard[type] = board;
        g_dynLastObj[type] = (DWORD)obj;
        g_dynLastIdx[type] = 0;
        { char dbg0[192];
          wsprintfA(dbg0, "DYNCREATE: %s #0 obj=0x%08X pos=%d,%d,%d s1='%.48s'",
            Gm_TypeName(type), (DWORD)obj, (int)x, (int)y, (int)z,
            s1name ? s1name : "?");
          DebugLog(dbg0);
          Gm_LogCreated(dbg0); }
        return 0;
    }
    /* v39: append to the unified cabinet. Ensure capacity for total+1,
     * then remember {type, idx, globalSlot} in the flat index. Slot pointers
     * are never cached across creates (a grow may move the block), so take
     * the address fresh from the (possibly new) block here. */
    {
        void *blk = Gm_CabBlock(ext);
        int total = blk ? ((int *)blk)[1] : 0;
        GmCabIdx *ix;
        if (!Gm_EnsureCabinet(ext, total + 1)) {
            char dp[128];
            wsprintfA(dp, "DYNCREATE: %s #%d DROPPED cabinet-alloc-fail s1='%.48s'",
                Gm_TypeName(type), idx, s1name ? s1name : "?");
            DebugLog(dp);
            Gm_LogCreated(dp);
            cursors[type] = idx; /* roll back: instance not tracked */
            return -1;
        }
        blk = Gm_CabBlock(ext);
        total = ((int *)blk)[1];
        slot = (void *)((char *)blk + GM_DYN_CAB_HDR +
            (DWORD)(total * GM_DYN_SLOT_SIZE));
        ix = (GmCabIdx *)((char *)blk + GM_DYN_CAB_IDXOFF(((int *)blk)[2]));
        ix[total].type = type;
        ix[total].idx = idx;
        ix[total].slot = total;
        ((int *)blk)[1] = total + 1;
    }
    /* 64B word map: 0 mesh,1 render,2 obj,3-5 xyz,6-8 rxyz,9 s1idx,
     * 10-14 state overlays, 15 family type tag (v39) */
    ((DWORD *)slot)[0] = 0;            /* mesh (shared singleton used) */
    ((DWORD *)slot)[1] = 0;            /* render */
    ((DWORD *)slot)[2] = (DWORD)obj;   /* instance object */
    ((float *)slot)[3] = x;
    ((float *)slot)[4] = y;
    ((float *)slot)[5] = z;
    ((float *)slot)[6] = rx;
    ((float *)slot)[7] = ry;
    ((float *)slot)[8] = rz;
    ((int *)slot)[9] = idx;
    ((float *)slot)[10] = 0.0f;
    ((float *)slot)[11] = 0.0f;
    ((float *)slot)[12] = 0.0f;
    ((float *)slot)[13] = 0.0f;
    ((float *)slot)[14] = 0.0f;
    ((float *)slot)[15] = 0.0f; /* v39.7: spare word (v38 semantics; see header) */
    wsprintfA(dbg, "DYNCREATE: %s #%d obj=0x%08X pos=%d,%d,%d s1='%.48s'",
        Gm_TypeName(type), idx, (DWORD)obj, (int)x, (int)y, (int)z,
        s1name ? s1name : "?");
    DebugLog(dbg);
    Gm_LogCreated(dbg);
    g_dynLastBoard[type] = board;
    g_dynLastObj[type] = (DWORD)obj;
    g_dynLastIdx[type] = idx;
    return idx;
}

/* Reset create cursors at level start (create runs fresh per board). */
static void Gm_ResetCursors(void *ext) {
    int t;
    int *cursors;
    if (!ext) return;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return;
    cursors = (int *)((char *)ext + GM_DYN_CURSOR_BASE);
    for (t = 0; t < GM_DYN_MAXTYPES; t++) cursors[t] = 0;
}

static void Gm_SetSlotRender(void *ext, int type, int idx, void *render) {
    void *slot;
    if (!ext || idx < 1) return;
    slot = Gm_DynSlotPtr(ext, type, idx);
    if (slot) ((DWORD *)slot)[1] = (DWORD)render;
}
static void Gm_SetSlotMesh(void *ext, int type, int idx, void *mesh) {
    void *slot;
    if (!ext || idx < 1) return;
    slot = Gm_DynSlotPtr(ext, type, idx);
    if (slot) ((DWORD *)slot)[0] = (DWORD)mesh;
}
/* v39.8: exact touch -> drawer index (defined in gm_06; declared here so
 * the shell's gm_exact_obj family scan and gm_06 share one resolver). */
static int Gm_ExactDrawerIndex(void *ext, int type, int ent);
static int Gm_DrawerCount(void *ext, int type) {
    /* Live truth = create cursors (actual registrations), NOT the Step-1b
     * census (the S1 list fills during Setup, after the census runs). */
    int *cursors;
    if (!ext || type < 0 || type >= GM_DYN_MAXTYPES) return 0;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return 0;
    cursors = (int *)((char *)ext + GM_DYN_CURSOR_BASE);
    return cursors[type];
}
/* End-of-load summary: true drawer totals per family. */
static void Gm_WriteSummary(void *board, void *ext) {
    if (!board || !ext) return;
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) != GM_DYN_MAGIC) return;
    { int *c = (int *)((char *)ext + GM_DYN_CURSOR_BASE);
      char sm[288];
      wsprintfA(sm, "SUMMARY board=%p (TIPPER=%d WATER=%d SWIRL=%d GLUE=%d CAT=%d MACE=%d DRAW=%d WIND=%d TRAP=%d CHOMP=%d TUR=%d BONK=%d FANS=%d WOB=%d POP=%d LIFT=%d)",
        board, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7],
        c[8], c[9], c[10], c[11], c[12], c[13], c[14], c[15]);
      DebugLog(sm);
      Gm_LogCreated(sm); }
}

/* Stamp the cabinet header + S1 census (informational). Drawers allocate
 * on demand via the unified cabinet block — ext never grows/moves, so no
 * stale-pointer class at any hook point. Returns ext unchanged.
 * v39.1: NO pre-free of a previous cabinet here. Teardown is owned by
 * FreeBoardExt (ctor address-reuse path) + the AdvanceRace hook; freeing
 * here risks a double-free when the same ext is re-stamped while live.
 * (v39.0 freed here — user test: only the first level loaded.) */
static void *Gm_EnsureDynamic(void *board, void *ext, void *meshWorld) {
    int counts[32]; /* v1.1.0: GM_DYN_MAXTYPES */
    int t;
    char dbg[256];
    if (!board || !ext || !meshWorld) return ext;
    /* v39.4: reload-same-ext cleanup. If this ext was previously stamped
     * (magic present) and NO creates have been registered yet on this
     * load (all cursors zero), any cabinet pointer still sitting in the
     * ext is dead weight from the previous life of this ext block:
     * free it now (teardown paths already ran or never will for this
     * ext). If cursors are NONZERO, this ext is mid-life (re-entrant
     * stamp during Setup) — freeing would double-free at teardown, so
     * leave the cabinet exactly alone (v39.0 lesson). */
    if (*(DWORD *)((char *)ext + GM_DYN_BASE) == GM_DYN_MAGIC) {
        int *zc = (int *)((char *)ext + GM_DYN_CURSOR_BASE);
        int any = 0, zi;
        for (zi = 0; zi < GM_DYN_MAXTYPES; zi++) if (zc[zi]) { any = 1; break; }
        if (!any && *(void **)((char *)ext + GM_DYN_OVF_PTR))
            Gm_FreeDynamic(ext);
    }
    Gm_CountS1(meshWorld, counts);
    /* Stamp header in fixed region. */
    *(DWORD *)((char *)ext + GM_DYN_BASE) = GM_DYN_MAGIC;
    *(int *)((char *)ext + GM_DYN_BASE + 4) = GM_DYN_MAXTYPES;
    for (t = 0; t < GM_DYN_MAXTYPES; t++) Gm_DynCounts(ext)[t] = counts[t];
    { int zi; DWORD *zt = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
      DWORD *zc2 = (DWORD *)((char *)ext + GM_DYN_IDX0_CUST_BASE);
      for (zi = 0; zi < 16 * 4; zi++) zt[zi] = 0;
      /* v1.1.0 review: cust table at 0xBF2C holds entries 16..20 only
       * (84B to MAGGLASS 0xBF80) — zero 5 entries, never the full 16. */
      for (zi = 0; zi < 5 * 4; zi++) zc2[zi] = 0; }
    { int zi; int *zc = (int *)((char *)ext + GM_DYN_CURSOR_BASE); for (zi = 0; zi < GM_DYN_MAXTYPES; zi++) zc[zi] = 0; }
    *(void **)((char *)ext + GM_DYN_OVF_PTR) = NULL;
    *(int *)((char *)ext + GM_DYN_OVF_CAP) = 0;
    { char sd[128]; wsprintfA(sd, "DYN: stamp board=%p ext=%p (cabinet reset)", board, ext); Gm_LogCreated(sd); }
    wsprintfA(dbg, "DYN: census (TIPPER=%d WATER=%d SWIRL=%d GLUE=%d CAT=%d MACE=%d DRAW=%d WIND=%d TRAP=%d CHOMP=%d TUR=%d BONK=%d FANS=%d WOB=%d POP=%d LIFT=%d) overflow=on-demand",
        counts[0], counts[1], counts[2], counts[3], counts[4], counts[5],
        counts[6], counts[7], counts[8], counts[9], counts[10], counts[11],
        counts[12], counts[13], counts[14], counts[15]);
    DebugLog(dbg);
    { char hdr[288];
      wsprintfA(hdr, "LEVEL board=%p census (TIPPER=%d WATER=%d SWIRL=%d GLUE=%d CAT=%d MACE=%d DRAW=%d WIND=%d TRAP=%d CHOMP=%d TUR=%d BONK=%d FANS=%d WOB=%d POP=%d LIFT=%d)",
        board,
        counts[0], counts[1], counts[2], counts[3], counts[4], counts[5],
        counts[6], counts[7], counts[8], counts[9], counts[10], counts[11],
        counts[12], counts[13], counts[14], counts[15]);
      Gm_LogCreated(hdr); }
    { char rl[64];
      wsprintfA(rl, "RACE content=%d name=%s", g_loadingContentId,
        Gm_RaceName(g_loadingContentId));
      Gm_LogCreated(rl); }
    return ext;
}

/* v39.3: one-line cabinet diag at summary time (total/cap/hits/misses). */
static void Gm_CabDiag(void *ext) {
    void *blk = Gm_CabBlock(ext);
    if (!blk) { Gm_LogCreated("DYN: cabinet NONE at summary"); return; }
    { char cb[160];
      wsprintfA(cb, "DYN: cabinet total=%d cap=%d hits=%d misses=%d",
        ((int *)blk)[1], ((int *)blk)[2], ((int *)blk)[3], ((int *)blk)[4]);
      Gm_LogCreated(cb); }
}

/* Lifter motion loop (Up/Odd) — native lifter slot-11 update plays a
 * positional loop every frame at the live obj +0x10D4, channel App+0x47C,
 * scale 0.25 (binary-verified 0x43D820 tail; no touch needed). The universal
 * board bypasses whatever native setup fills that channel on some contents,
 * so lifters run silent. Replica: same shape per live LIFTER-kind object
 * (vtable 0x4D5770), native channel when live. Safe against double-play:
 * the observed state is silence, i.e. either the channel is null (replica
 * silent too) or the native update is gated (replica is the only voice).
 * One diag line per board names a null channel — then the fix is loading
 * the sound file, next step. */
static void Feature_LifterLoop(void *board)
{
    static int llBoard = 0;
    static int llLastN = 0;
    void *ext;
    DWORD app, ch = 0;
    int nd = 0, si, n = 0;
    int found[16]; int fn = 0, k;
    static unsigned llTick = 0;
    if (!board) return;
    /* PAUSE-GATE DIAG: one-shot per board when the 874 gate skips the loop
     * (stuck-874 kills every post-native block while pre-native diags fire). */
    { static int ll874B = 0;
      if (board && ll874B != (int)board && !IsBadReadPtr(board, 0x900) &&
          *(BYTE *)((char *)board + 0x874)) { ll874B = (int)board;
        Gm_LogSkip("[up] LIFTLOOP paused-gated\r\n"); } }
    if (*(BYTE *)((char *)board + 0x874)) return;
    ext = GetBoardExt(board);
    if (ext) {
        app = *(DWORD *)((char *)board + BOARD_APP_PTR);
        if (app && !IsBadReadPtr((void *)app, 0x500)) ch = *(DWORD *)((char *)app + APP_SOUNDFX_47C);
        nd = Gm_DrawerCount(ext, 15); /* v39: cabinet grows, no 64 clamp */
        for (si = 1; si < nd; si++) {
            void *sl = Gm_DynSlotPtr(ext, 15, si);
            int o;
            if (!sl || IsBadReadPtr(sl, 64)) continue;
            o = ((int *)sl)[2];
            if (!o || IsBadReadPtr((void *)o, 4) || *(int *)o != VTBL_Lifter) continue;
            n++;
            if (fn < 16) found[fn++] = o;
        }
        /* idx-0 singleton in Lifter shape (same call, live pos from the obj). */
        if (!IsBadReadPtr((void *)((char *)ext + GM_DYN_IDX0_BASE + 15 * 16), 16)) {
            DWORD *t0 = (DWORD *)((char *)ext + GM_DYN_IDX0_BASE);
            int o0 = (int)t0[15 * 4];
            if (o0 && !IsBadReadPtr((void *)o0, 4) && *(int *)o0 == VTBL_Lifter) {
                n++;
                if (fn < 16) found[fn++] = o0;
            }
        }
    }
    /* Bail-reason diag: ALWAYS logs one-shot per board while unpaused, even
     * when gated (old position logged only on the play path, so a silent
     * gate left zero trace). ext/s3d/ch/n pin the dead link. */
    if ((int)board != llBoard || (n > 0 && llLastN == 0)) {
        char lb[256];
        llBoard = (int)board; llLastN = n;
        wsprintfA(lb, "[up] LIFTLOOP ext=%d s3d=%d ch=0x%X n=%d\r\n", ext ? 1 : 0, g_SoundPlay3D ? 1 : 0, (unsigned)ch, n);
        Gm_LogSkip(lb);
        /* Channel-chain diag: does ch+4 (sound) exist, is its volume sane,
         * and where is the first lifter? Pins empty-channel vs bad-pos. */
        if (fn > 0 && ch && !IsBadReadPtr((void *)ch, 8)) {
            int o0 = found[0];
            DWORD snd = *(DWORD *)((void *)ch + 4);
            char cb[256];
            int ok = (snd && !IsBadReadPtr((void *)snd, 0x860));
            DWORD volb = 0, flg = 0, rngb = 0;
            DWORD chc = 0, chm = 0, chv = 0;
            int bx = -999, by = -999, bz = -999;
            if (ok) { volb = *(DWORD *)((void *)snd + 0x838); flg = *(DWORD *)((void *)snd + 0x84C); rngb = *(DWORD *)((void *)snd + 0x850); }
            /* RANGE GATE (v31): 0x466750 returns 1.0 if d<Rmin(+0x914),
             * 0.0 if d>Rmax(+0x918), falloff between. Rmin=Rmax=0 =
             * silent everywhere except d=0 (uninitialized/stale sound). */
            if (ok && !IsBadReadPtr((void *)snd, 0x91C)) {
                DWORD rmin = *(DWORD *)((void *)snd + 0x914);
                DWORD rmax = *(DWORD *)((void *)snd + 0x918);
                char rg[128];
                wsprintfA(rg, "[up] RANGES rmin=0x%X rmax=0x%X\r\n", rmin, rmax);
                Gm_LogSkip(rg); }
            /* v33: VOLFLOOR reverted per vanilla-fidelity directive. Native
             * +0x838 is slider-derived at load; LOW-slider silence is
             * authentic engine behavior ("if vanilla is broken, that's
             * okay"). The mod writes nothing to the lifter sound. */
            if (!IsBadReadPtr((void *)ch, 0x420)) {
                chm = *(DWORD *)((void *)ch + 0xC);
                chc = *(DWORD *)((void *)ch + 0x10);
                /* Voice array is ch+0x414 (0x4597B0 does ECX+=8 before the
                 * 0x40C read: [ECX+8+0x40C]); +0x40C raw is a wrong field. */
                chv = *(DWORD *)((void *)ch + 0x414); }
            { void *bl = NULL;
              if (!IsBadReadPtr((void *)((char *)board + UNI_BALL_LIST), 0x410)) {
                int bc = *(int *)((char *)board + UNI_BALL_COUNT);
                int *bi = *(int **)((char *)board + UNI_BALL_ARRAY);
                if (bc >= 1 && bi && !IsBadReadPtr(bi, 4)) bl = (void *)bi[0]; }
              if (bl && !IsBadReadPtr(bl, 0x170)) {
                bx = (int)*(float *)((char *)bl + 0x164);
                by = (int)*(float *)((char *)bl + 0x168);
                bz = (int)*(float *)((char *)bl + 0x16C); } }
            wsprintfA(cb, "[up] LIFTCHAN snd=0x%X volb=0x%X flg=0x%X rngb=0x%X chm=0x%X chc=0x%X chv=0x%X o=0x%X x=%d y=%d z=%d bx=%d by=%d bz=%d\r\n",
                snd, volb, flg, rngb, chm, chc, chv, (unsigned)o0,
                (!IsBadReadPtr((void *)o0, 0x10E0) ? (int)*(float *)((char *)o0 + 0x10D4) : -999),
                (!IsBadReadPtr((void *)o0, 0x10E0) ? (int)*(float *)((char *)o0 + 0x10D8) : -999),
                (!IsBadReadPtr((void *)o0, 0x10E0) ? (int)*(float *)((char *)o0 + 0x10DC) : -999),
                bx, by, bz);
            Gm_LogSkip(cb);
        }
    }
    if (!g_SoundPlay3D || !ext || !ch) return;
    llTick++;
    /* v32: replica plays DELETED. v27 (native-only state-1 pulses) proven
     * audible on MEDIUM; the extras were the "also not when supposed to".
     * Native pulses + VOLFLOOR carry the hum now. Probes retired. */
}