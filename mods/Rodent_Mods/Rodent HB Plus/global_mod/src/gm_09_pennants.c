/* Chapter 9 - per-mesh-name pennant routing (LevelFeatures.c split, new file).
 *
 * Native model (verified in binary): ONE FlagWaver (0x8C) at board+0x3F18 is
 * shared by every FLAG mesh on the level. CreateFlags (0x40C0F0) builds it
 * once (NULL-guarded) and appends each FLAG S1 ref to board+0x2160. The
 * shared renderer walks board+0x2160 and calls FlagRender (0x46B070) per
 * entry, re-reading board+0x3F18 each time. Tower's scene loader tail
 * (0x40D785+) flips that one waver to pennant/125x75, so all Tower flags
 * pennant. There is exactly one pennant write in the whole game.
 *
 * This chapter adds designer control without touching native paths:
 *  - FLAG*    -> native waver (rectangle on every level, Tower included)
 *  - PENNANT* -> dedicated pennant waver (triangle on every level)
 * Native CreateFlags only collects the FLAG prefix, so PENNANT* S1 refs are
 * appended to board+0x2160 here (pointer-deduped). A 5-byte CALL detour at
 * the sole FlagRender call site (0x40B512) routes PENNANT* entries to the
 * dedicated waver. Every fallback keeps the incoming (native) waver, so a
 * missed name lookup degrades to current behavior, never a crash.
 */
void Gm_LogSkip(const char *line); /* gm_11: game-dir global_mod.log "[created] ..." lines */


#define BOARD_FLAG_WAVER  0x3F18  /* single shared FlagWaver* (0x8C obj) */
#define BOARD_FLAG_LIST   0x2160  /* AthenaList of flag S1 refs */
#define FLAGWAVER_SIZE    0x8C
/* UNI_PENNANT_WAVER (0xB9FC ext slot) is defined in lf_00_core.c */

#define RVA_FlagWaver_ctor      0x0006AF30  /* __thiscall(mem, gfx) RET 4 */
#define RVA_FlagRebuild         0x0006A8A0  /* __thiscall(obj) RET 0 */
#define RVA_FlagRender          0x0006B070  /* __thiscall(waver, buf, entry) RET 8 */
#define RVA_FlagRenderCallSite  0x0000B512  /* sole caller: E8 59 FB 05 00 */

typedef void* (__thiscall *FlagWaverCtor_t)(void *mem, void *gfx);
typedef void (__thiscall *FlagRebuild_t)(void *obj);
typedef void (__thiscall *FlagRender_t)(void *waver, void *buf, void *entry);

static FlagWaverCtor_t p_FlagWaverCtor = NULL;
static FlagRebuild_t   p_FlagRebuild = NULL;
static FlagRender_t    p_OrigFlagRender = NULL;
static void *g_pennantBoard = NULL;
static int   g_pennantRace = 0;
static int   g_flagHookInstalled = 0;

static void Pennant_InitPointers(void) {
    if (p_FlagWaverCtor && p_FlagRebuild && p_OrigFlagRender) return;
    if (!g_moduleBase) return;
    p_FlagWaverCtor  = (FlagWaverCtor_t)(g_moduleBase + RVA_FlagWaver_ctor);
    p_FlagRebuild    = (FlagRebuild_t)(g_moduleBase + RVA_FlagRebuild);
    p_OrigFlagRender = (FlagRender_t)(g_moduleBase + RVA_FlagRender);
}

/* Dedicated pennant waver for the active board (NULL = use native). */
static void *Pennant_GetWaver(void) {
    if (!g_pennantBoard || IsBadReadPtr(g_pennantBoard, 0x40)) return NULL;
    void *ext = GetBoardExt(g_pennantBoard);
    if (!ext) return NULL;
    if (IsBadReadPtr((char*)ext + UNI_PENNANT_WAVER, 4)) return NULL;
    void *w = *(void**)((char*)ext + UNI_PENNANT_WAVER);
    if (!w || IsBadReadPtr(w, FLAGWAVER_SIZE)) return NULL;
    return w;
}

/* Detour for FlagRender: same __thiscall signature, callee cleans 8 bytes.
 * entryPlus2C = S1 entry + 0x2C (render loop pushes esi after +0x2C advance),
 * so the S1 name sits at *(entryPlus2C - 0x2C). Unknown/unreadable -> native. */
/* Pick helper (cdecl): returns pennant waver for PENNANT* entries, else
 * the incoming native waver. Called by the naked detour below so ECX
 * (native waver) can be restored exactly before tail-jumping to orig —
 * a plain __thiscall C body lets the compiler clobber ECX across the
 * Pennant_GetWaver call, and orig FlagRender then reads waver+0xC/+0x10
 * from garbage (Megamix crash 74C2B via mesh-registry descent). */
void *HookFlagRenderPick(void *waver, void *entryPlus2C) {
    void *use = waver;
    if (entryPlus2C) {
        char *base = (char*)entryPlus2C - 0x2C;
        if (!IsBadReadPtr(base, 4)) {
            char *nm = *(char**)base;
            if (nm && !IsBadReadPtr(nm, 8) && my_strnicmp(nm, "PENNANT", 7) == 0) {
                void *pw = Pennant_GetWaver();
                if (pw) use = pw;
            }
        }
    }
    return use;
}
__attribute__((naked)) static void Hook_FlagRender(void) {
    /* Stack at entry: [esp]=ret, [esp+4]=buf, [esp+8]=entryPlus2C.
     * After push eax + push edx: [esp]=edx, [esp+4]=eax, [esp+8]=ret,
     * [esp+12]=buf, [esp+16]=entryPlus2C. (v39.38 read [esp+12]=buf,
     * so Pick always saw the timer buf, never matched PENNANT, and
     * every pennant rendered through the rectangular shared waver.) */
    __asm__ volatile (
        "pushl %%eax\n\t"
        "pushl %%edx\n\t"
        "movl %%ecx, %%eax\n\t"          /* waver */
        "movl 16(%%esp), %%edx\n\t"       /* entryPlus2C (see stack note) */
        "pushl %%edx\n\t"
        "pushl %%eax\n\t"
        "call _HookFlagRenderPick\n\t"
        "addl $8, %%esp\n\t"
        "movl %%eax, %%ecx\n\t"
        "popl %%edx\n\t"
        "popl %%eax\n\t"
        "jmp *_p_OrigFlagRender\n\t"
        ::: "eax", "ecx", "edx", "memory");
}

static void InstallFlagRenderHook(void) {
    if (g_flagHookInstalled) return;
    if (!g_moduleBase) return;
    Pennant_InitPointers();
    unsigned char *site = (unsigned char*)(g_moduleBase + RVA_FlagRenderCallSite);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(site, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (site[0] != 0xE8 || site[1] != 0x59 || site[2] != 0xFB ||
        site[3] != 0x05 || site[4] != 0x00) {
        DebugLog("InstallFlagRenderHook: unexpected bytes, skipping"); Gm_LogSkip("InstallFlagRenderHook: unexpected bytes, skipping");
        return;
    }
    DWORD old;
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    site[0] = 0xE8;
    *(DWORD*)(site + 1) = (DWORD)((char*)&Hook_FlagRender - (char*)(site + 5));
    VirtualProtect(site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    g_flagHookInstalled = 1;
    DebugLog("InstallFlagRenderHook: FlagRender routed via Hook_FlagRender");
}

/* DETACH restore: put back E8 59 FB 05 00 (sole caller) if it's still ours. */
void RestoreFlagRenderHook(void) {
    if (!g_flagHookInstalled) return;
    if (!g_moduleBase) return;
    g_flagHookInstalled = 0;
    unsigned char *site = (unsigned char*)(g_moduleBase + RVA_FlagRenderCallSite);
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(site, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return;
    if (IsBadReadPtr(site, 5)) return;
    if (site[0] != 0xE8) return;
    {
        DWORD cur = (DWORD)site + 5 + *(DWORD*)(site + 1);
        if (cur != (DWORD)(char*)&Hook_FlagRender) return;
    }
    {
        DWORD old;
        if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return;
        site[0] = 0xE8; site[1] = 0x59; site[2] = 0xFB; site[3] = 0x05; site[4] = 0x00;
        VirtualProtect(site, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), site, 5);
    }
}

/* True if obj is already listed in board+0x2160 (avoids double-render). */
static int Pennant_InList(void *board, void *obj) {
    if (IsBadReadPtr((char*)board + BOARD_FLAG_LIST, 0x410)) return 0;
    int cnt = *(int*)((char*)board + BOARD_FLAG_LIST + 4);
    void **arr = *(void***)((char*)board + BOARD_FLAG_LIST + 0x40C);
    if (cnt < 0 || cnt > 1024 || !arr || IsBadReadPtr(arr, 4)) return 0;
    int i;
    for (i = 0; i < cnt; i++) {
        void *it = NULL;
        if (!IsBadReadPtr(&arr[i], 4)) it = arr[i];
        if (it && it == obj) return 1;
    }
    return 0;
}

/* S1 flag walk shared by Setup-time detection and first-frame registration.
 * doAppend=0: count only (transient table — never store pointers).
 * doAppend=1: append finals to board+0x2160 + SMALLFLAG x0.5 (stable table).
 * Native rules: FLAG = len-4 prefix, SMALLFLAG = len-9 scale on +0x1C/20/24,
 * PENNANT = len-7 prefix. Tower's tail flip is never replicated: the mesh
 * name is the only switch. */
static void Pennant_Walk(void *board, int doAppend, int *pFlag, int *pPenn) {
    DWORD meshWorld = 0;
    int flagCount = 0, pennCount = 0;
    if (!board || !g_AthenaListAppend || !g_AthenaListGetIterator) goto done;
    if (IsBadReadPtr((char*)board + BOARD_MESHWORLD, 4)) goto done;
    meshWorld = *(DWORD*)((char*)board + BOARD_MESHWORLD);
    if (!meshWorld || IsBadReadPtr((void*)meshWorld, 0x500)) goto done;
    {
        DWORD objDb = *(DWORD*)(meshWorld + 0x480);
        if (objDb && !IsBadReadPtr((void*)objDb, 0x20)) {
            int iter = g_AthenaListGetIterator((void*)(objDb + 0x894));
            *(DWORD*)(objDb + 0x89C + iter * 4) = 0;
            int count = *(int*)(objDb + 0x898);
            if (count > 0) {
                DWORD *array = *(DWORD**)(objDb + 0xCA0);
                if (array && !IsBadReadPtr((void*)array, count * 4)) {
                    *(DWORD*)(objDb + 0x89C + iter * 4) = 1;
                    int idx = 0;
                    while (idx < count) {
                        DWORD *obj = (DWORD*)array[idx];
                        if (obj && !IsBadReadPtr((void*)obj, 4)) {
                            char *name = *(char**)obj;
                            if (name && !IsBadReadPtr(name, 8)) {
                                /* SMALLFLAG first: it starts with 'S', so the FLAG
                                 * prefix test below can never match it and the
                                 * old inner SMALLFLAG block was dead code.
                                 * Small flags ride the shared waver at half
                                 * size (native SMALLFLAG x0.5). */
                                if (my_strnicmp(name, "SMALLFLAG", 9) == 0) {
                                    if (!doAppend || !Pennant_InList(board, (void*)obj)) {
                                        if (doAppend)
                                            g_AthenaListAppend(
                                                (void*)((char*)board + BOARD_FLAG_LIST),
                                                (int)obj);
                                        flagCount++;
                                    }
                                    if (doAppend && !IsBadReadPtr((char*)obj + 0x24, 4)) {
                                        *(float*)((char*)obj + 0x1C) *= 0.5f;
                                        *(float*)((char*)obj + 0x20) *= 0.5f;
                                        *(float*)((char*)obj + 0x24) *= 0.5f;
                                    }
                                } else if (my_strnicmp(name, "PENNANT", 7) == 0) {
                                    if (!doAppend || !Pennant_InList(board, (void*)obj)) {
                                        if (doAppend)
                                            g_AthenaListAppend(
                                                (void*)((char*)board + BOARD_FLAG_LIST),
                                                (int)obj);
                                        pennCount++;
                                    }
                                } else if (my_strnicmp(name, "FLAG", 4) == 0) {
                                    if (!doAppend || !Pennant_InList(board, (void*)obj)) {
                                        if (doAppend)
                                            g_AthenaListAppend(
                                                (void*)((char*)board + BOARD_FLAG_LIST),
                                                (int)obj);
                                        flagCount++;
                                    }
                                }
                            }
                        }
                        idx++;
                        *(DWORD*)(objDb + 0x89C + iter * 4) = idx;
                    }
                }
            }
        }
    }
done:
    if (pFlag) *pFlag = flagCount;
    if (pPenn) *pPenn = pennCount;
}

/* Build wavers Setup-time (native CreateFlags builds its own at Setup too;
 * frame-1 builds come out hollow — Rebuild/ctor need Setup-time state).
 * Shared (board+0x3F18): for FLAG* (or PENNANT*, which also ride it until
 * routed), NULL-guarded like native 0x40C196. Dedicated (ext slot): tower
 * tail recipe (+0x80=1, 125x75, FlagRebuild), NULL-guarded. gfx = app+0x174. */
static void Pennant_BuildWavers(void *board, void *ext, int wantShared, int wantPennant) {
    if (!board || !p_FlagWaverCtor || !g_operatorNew) return;
    Pennant_InitPointers();
    if (wantShared && !IsBadReadPtr((char*)board + BOARD_FLAG_WAVER, 4)) {
        void *cur = *(void**)((char*)board + BOARD_FLAG_WAVER);
        int bad = 0;
        if (cur) {
            if (IsBadReadPtr(cur, FLAGWAVER_SIZE)) bad = 1;
            else if (*(DWORD *)cur != (g_moduleBase + 0xD9344)) bad = 1;
            else if (*(int *)((char *)cur + 8) != 10) bad = 1;
            else if (*(DWORD *)((char *)cur + 0x10) != 0x42C80000) bad = 1;
            else if (*(DWORD *)((char *)cur + 0x14) != 0x42960000) bad = 1;
            else if (*(BYTE *)((char *)cur + 0x80) > 1) bad = 1;
        }
        if (bad) *(void**)((char*)board + BOARD_FLAG_WAVER) = NULL;
        if (*(void**)((char*)board + BOARD_FLAG_WAVER) == NULL) {
            DWORD app = 0;
            if (!IsBadReadPtr((char*)board + BOARD_APP_PTR, 4))
                app = *(DWORD*)((char*)board + BOARD_APP_PTR);
            void *gfx = NULL;
            if (app && !IsBadReadPtr((void*)app, 0x200))
                gfx = *(void**)((char*)app + 0x174);
            if (gfx) {
                void *mem = g_operatorNew(0x5000);
                void *w = NULL;
                if (mem) { unsigned char *z = (unsigned char *)mem; int zi; for (zi = 0; zi < 0x5000; zi++) z[zi] = 0; }
                if (mem) w = (void*)p_FlagWaverCtor(mem, gfx);
                if (w && !IsBadReadPtr(w, FLAGWAVER_SIZE)) {
                    *(void**)((char*)board + BOARD_FLAG_WAVER) = w;
                    DebugLog("Pennant: Setup-time shared waver built");
                }
            }
        }
    }
    if (wantPennant && ext && p_FlagRebuild &&
        !IsBadReadPtr((char*)ext + UNI_PENNANT_WAVER, 4) &&
        (*(void**)((char*)ext + UNI_PENNANT_WAVER) == NULL ||
         IsBadReadPtr(*(void**)((char*)ext + UNI_PENNANT_WAVER), FLAGWAVER_SIZE))) {
        DWORD app = 0;
        if (!IsBadReadPtr((char*)board + BOARD_APP_PTR, 4))
            app = *(DWORD*)((char*)board + BOARD_APP_PTR);
        void *gfx = NULL;
        if (app && !IsBadReadPtr((void*)app, 0x200))
            gfx = *(void**)((char*)app + 0x174);
        if (gfx) {
            void *mem = g_operatorNew(0x5000);
            void *w = NULL;
            if (mem) { unsigned char *z = (unsigned char *)mem; int zi; for (zi = 0; zi < 0x5000; zi++) z[zi] = 0; }
            if (mem) w = (void*)p_FlagWaverCtor(mem, gfx);
            if (w && !IsBadReadPtr(w, FLAGWAVER_SIZE)) {
                *(BYTE*)((char*)w + 0x80) = 1;
                *(DWORD*)((char*)w + 0x10) = 0x42FA0000;
                *(DWORD*)((char*)w + 0x14) = 0x42960000;
                p_FlagRebuild(w);
                *(void**)((char*)ext + UNI_PENNANT_WAVER) = w;
                DebugLog("Pennant: Setup-time dedicated waver built");
            }
        }
    }
}

/* Post-Board_Setup: detect (transient table — names valid, pointers not)
 * and build wavers NOW, Setup-time, like native CreateFlags does. Entries
 * are registered later (first frame, final table). */
void Pennant_PostSetup(void *board, void *ext, int raceIndex) {
    int flagCount = 0, pennCount = 0;
    g_pennantBoard = board;
    g_pennantRace = raceIndex;
    (void)raceIndex;  /* names decide shapes; no per-race exceptions */
    Pennant_InitPointers();
    /* (1) No Tower exception: FLAG* stays rectangular even on Tower race 5.
     * (The native scene-loader tail pennanted the shared waver; we
     * deliberately do not replicate it — the mesh name is the only switch.) */
    if (!board || !ext) return;
    Pennant_Walk(board, 0, &flagCount, &pennCount);
    Pennant_BuildWavers(board, ext, (flagCount > 0 || pennCount > 0), (pennCount > 0));
}

/* One-shot per (board, ext): walk the FINAL S1 table, register flags.
 * Called from UniversalBoardUpdate's head. Pointers here are final (vanilla
 * renders from this same table all race), so entries stay valid. */
static void *g_lazyBoard = NULL;
static void *g_lazyExt = NULL;
static int g_lazyEpoch = -1;
/* v39.93: unconditional re-arm per board construction (gm02 calls this).
 * Epoch alone is not reliable: some loaders never fire scene_end /
 * level_start per race, freezing g_epoch for the whole session. */
void Pennant_ResetLazy(void) { g_lazyBoard = NULL; g_lazyExt = NULL; g_lazyEpoch = -1; g_pennantBoard = NULL; }
void Pennant_LazyInit(void *board) {
    void *ext;
    int flagCount = 0, pennCount = 0;
    if (!board) return;
    ext = GetBoardExt(board);
    if (!ext) return;
    /* v39.92: key on (board, ext, epoch). Tournament AdvanceRace reuses
     * the SAME board+ext addresses every race; ptr-only keying skipped
     * Walk+BuildWavers for races 3+ (Tower pennants never registered).
     * Epoch bumps on scene_end/level_start (proven firing on user loader). */
    if (board == g_lazyBoard && ext == g_lazyExt && g_epoch == g_lazyEpoch) return;
    g_lazyBoard = board;
    g_lazyExt = ext;
    g_lazyEpoch = g_epoch;
    g_pennantBoard = board;  /* hook reads the render board's ext */
    Pennant_Walk(board, 1, &flagCount, &pennCount);
    /* Shared waver build/validate must also run here: PostSetup's transient
     * walk can miss flags (empty loader table), leaving board+0x3F18 as
     * reused-heap garbage on boards where native CreateFlags never ran.
     * First-frame final table is authoritative. */
    Pennant_BuildWavers(board, ext, (flagCount > 0 || pennCount > 0), (pennCount > 0));
    { char lg[160]; wsprintfA(lg, "FLAGS ready flag=%d penn=%d b2160cnt=%d b2160arr=0x%X waver3F18=0x%X penWaver=0x%X born=(%d,%d)",
        flagCount, pennCount,
        (!IsBadReadPtr((char*)board + BOARD_FLAG_LIST + 4, 4)) ? *(int*)((char*)board + BOARD_FLAG_LIST + 4) : -1,
        (!IsBadReadPtr((char*)board + BOARD_FLAG_LIST + 0x40C, 4)) ? *(unsigned*)((char*)board + BOARD_FLAG_LIST + 0x40C) : 0,
        (!IsBadReadPtr((char*)board + BOARD_FLAG_WAVER, 4)) ? *(unsigned*)((char*)board + BOARD_FLAG_WAVER) : 0,
        (!IsBadReadPtr((char*)ext + UNI_PENNANT_WAVER, 4)) ? *(unsigned*)((char*)ext + UNI_PENNANT_WAVER) : 0,
        flagCount + pennCount, pennCount); /* born=(total,pennant) for eyeball */
      Gm_LogSkip(lg); }
    Pennant_TickWave(board); /* pennant waver waves too (see def below) */
    /* Tower-tail neutralize (path-independent): the shared waver is FLAG*
     * territory — always rectangle. If native Tower setup ran (any ctor
     * path) it pennanted board+0x3F18 (+0x80==1); replace with a fresh
     * ctor-built waver, which is rectangle by construction. Names decide
     * shapes; no per-race exceptions. */
    if (!IsBadReadPtr((char*)board + BOARD_FLAG_WAVER, 4)) {
        void *sw = *(void**)((char*)board + BOARD_FLAG_WAVER);
        if (sw && !IsBadReadPtr(sw, FLAGWAVER_SIZE) && *(BYTE*)((char*)sw + 0x80) == 1) {
            DWORD app = 0;
            void *gfx = NULL;
            if (!IsBadReadPtr((char*)board + BOARD_APP_PTR, 4))
                app = *(DWORD*)((char*)board + BOARD_APP_PTR);
            if (app && !IsBadReadPtr((void*)app, 0x200))
                gfx = *(void**)((char*)app + 0x174);
            if (gfx && p_FlagWaverCtor && g_operatorNew) {
                void *mem = g_operatorNew(FLAGWAVER_SIZE);
                void *w = NULL;
                if (mem) w = (void*)p_FlagWaverCtor(mem, gfx);
                if (w && !IsBadReadPtr(w, FLAGWAVER_SIZE)) {
                    *(void**)((char*)board + BOARD_FLAG_WAVER) = w;
                    { char nl[80]; wsprintfA(nl, "Pennant: Tower tail neutralized (rect restored)");
                      Gm_LogSkip(nl); }
                }
            }
        }
    }
}

/* Per-tick wave advance for the dedicated pennant waver. Native advances
 * ONLY the shared waver (board+0x3F18): Board_UpdateRaceState (0x41B130)
 * calls 0x46A930 (phase+0x28 += 5.0) on it once per tick. The detour-routed
 * pennant waver never got that call, so its phase stayed frozen and
 * PENNANT* held a static wavy pose while FLAG* waved. Called from
 * UniversalRaceState right after g_BoardUpdateRaceState (same gating). */
void Pennant_TickWave(void *board) {
    void *pw;
    if (!board || IsBadReadPtr(board, 0x40)) return;
    pw = Pennant_GetWaver();
    if (!pw) return;
    *(float *)((char *)pw + 0x28) += 5.0f;
}
/* --gc-sections keeps only sections reachable from roots; UniversalRaceState
 * lives in gm_04's vtable-referenced section chain but the linker still
 * collected TickWave (no reloc root into it). Pin it via a used data ref. */
static void *g_pennantTickRef __attribute__((used)) = (void *)Pennant_TickWave;
