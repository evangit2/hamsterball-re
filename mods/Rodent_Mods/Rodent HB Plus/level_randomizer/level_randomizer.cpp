/*
 * level_randomizer.cpp — HamsterBus level-order randomizer (decider side).
 *
 * Implements the global_mod race-override contract (PER-SLOT ORDER
 * TABLE, i.e. "shuffle the RaceData entries"; bus-only since v1.8):
 *   - At startup (Initialize), draw ONE permutation of races 1..15 and
 *     publish it per slot on HamsterBus: race.<slot>.content = content
 *     race id (1..15; 0 = custom/secret pick) +
 *     race.<slot>.pathhash = FNV(canonical path of perm[slot]) +
 *     (carrier present) race.<slot>.path = the full path string via
 *     HamsterBus_SetStr. Race ENTRIES stay 1..15; slot S always loads
 *     race perm[S] (file + identity + UI follow), all session.
 *     Nothing cycles; nothing re-picks per race. No txt handoff:
 *     with the carrier, global_mod reads the string and verifies it
 *     against the hash (custom/secret picks work); without it,
 *     global_mod reconstructs from its race tables + hash (vanilla
 *     only; custom picks are declined, loudly).
 *   - mode (random vs shuffle) and seed are ORTHOGONAL (v1.7):
 *     seed decides WHICH seed (number = deterministic; random/omitted =
 *     fresh each launch); mode decides HOW the order is drawn:
 *     shuffle = true permutation (each race once), random = independent
 *     per-slot draws (repeats allowed, races may be missing). Any seed
 *     value combines with either mode -- e.g. seed=random+mode=random is
 *     fresh chaos; seed=424242+mode=random is a designated chaos seed.
 *     seed=chaos is accepted as a deprecated alias for seed=random +
 *     mode=random.
 *   - seed=61230: perm is the fixed kSpecialSeq table; positions 10..13
 *     (0-based) map to the embedded secret files.
 *   - Publish the chosen race's content id + canonical mesh path hash
 *     on "race.<slot>.content" / "race.<slot>.pathhash" (LEVELs, float
 *     bits = int id / FNV-1a hash).
 *   - global_mod loads it only when the resolved canonical path
 *     hashes to the published value; with no live decider nothing is
 *     published and RaceFiles rules. Inert if global_mod absent.
 *
 * Canonical path table below uses FOLDER display names (levels\Warm-Up,
 * levels\Tower, ...) so folder-first resolution (Levels\<Name>\<Name>
 * before flat levels\<flat>) applies to overridden loads; falls back to
 * the flat path (levels\level1, levelcascade, ...) when the folder file
 * is absent. Extension stripped.
 * FNV-1a: basis 2166136261, prime 16777619, over canonical ASCII bytes.
 *
 * Config (next to this DLL, same search as global_mod):
 *   randomizer.txt — optional. Lines:
 *     seed=<n>          (deterministic: same seed = same race order every
 *                        launch; accepts decimal or 0x hex; =61230 special)
 *     seed=random       (fresh random seed each launch)
 *     (omit seed line / seed= / seed=0 = same as seed=random)
 *     seed=chaos        (DEPRECATED alias: seed=random + mode=random)
 *     mode=shuffle      (true permutation: each race once [default])
 *     mode=random       (independent draws: repeats allowed, races may
 *                        be missing; combines with ANY seed incl. numbers)
 *     enabled=0         (off: publish nothing)
 *   Special seed 61230: fixed sequence, first entries are vanilla races,
 *   later entries progressively become custom (non-vanilla) paths.
 *   Tune kSpecialSeq / kSpecialPaths below; empty path = vanilla race.
 *   Defaults: shuffle from a tick-seeded RNG. Startup only.
 *
 * Log: level_randomizer.log (game dir).
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"
#include "hambus_api.h" /* HamsterBus carrier STR exports (optional) */

#define APP_PTR_VAL    0x005341E0
#define APP_PROFILE    0x220
#define PROFILE_BOARD  0x0C
#define PROFILE_RACE   0x08
#define PROFILE_PRACTICE 0x11

/* Folder-primary canonical paths (must match global_mod Gm_CanonRacePath
 * output verbatim; hash is FNV-1a of this string). Display/folder names
 * so global_mod's ResolveRacePath tries Levels\\<Name>\\<Name> before the
 * flat vanilla file (v39.67 folder-first world). */
static const char *kCanon[16] = {
    NULL,
    "levels\\Warm-Up", "levels\\Beginner", "levels\\Intermediate",
    "levels\\Dizzy", "levels\\Tower", "levels\\Up",
    "levels\\Neon", "levels\\Expert", "levels\\Odd",
    "levels\\Toob", "levels\\Wobbly", "levels\\Glass",
    "levels\\Sky", "levels\\Master", "levels\\Impossible"
};
/* Flat vanilla fallback names, indexed by race (content identity). */
static const char *kFlat[16] = {
    NULL,
    "level1", "levelcascade", "level2",
    "level3", "level4", "levelup",
    "leveldark", "level5", "level6",
    "level8", "level7", "levelglass",
    "level9", "level10", "levelimpossible"
};
static int file_exists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return (a != (DWORD)-1 && !(a & FILE_ATTRIBUTE_DIRECTORY));
}
/* Return kCanon[race] when its folder file exists, else the flat vanilla
 * path. Exists-checks run at publish time (cheap, per race load). */
static const char *pick_path_for(int race) {
    /* v1.4 fix: probe the DOUBLED folder path (Levels\<Name>\<Name>) --
     * kCanon is levels\<Name>, so appending .MESHWORLD probed
     * levels\<Name>.MESHWORLD (absent) and always fell back to flat. */
    char probe[MAX_PATH];
    wsprintfA(probe, "%s\\%s.MESHWORLD", kCanon[race], kCanon[race] + 7);
    if (file_exists(probe)) return kCanon[race];
    wsprintfA(probe, "%s.MESHWORLD", kCanon[race]);
    if (file_exists(probe)) return kCanon[race];
    static char flatBuf[16][64];
    wsprintfA(flatBuf[race], "levels\\%s", kFlat[race]);
    return flatBuf[race];
}

static void *g_api = NULL;
static hbus_t *g_bus = NULL;
static int g_installed = 0;
static int g_enabled = 1;
static int g_special = 0; /* 1 = seed 61230: fixed special sequence, no RNG */
static int g_seeded = 0; /* 1 = explicit seed= in randomizer.txt (deterministic) */
static int g_modeRandom = 0; /* 1=independent per-slot draws (chaos / legacy mode=random) */
static int g_chaos = 0;        /* 1=seed=chaos (fresh seed + independent draws) */
static unsigned g_rng = 2166136261u;
static int g_perm[15];
static int g_permPos = 15; /* forces shuffle on first pick */
static int g_lastRace = -1;
static int g_lastBoard = 0;
static int g_publishedRace = 0;

static void rlog(const char *s, int n) {
    HANDLE h = CreateFileA("level_randomizer.log", FILE_APPEND_DATA,
        FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(h, s, (DWORD)n, &w, NULL); CloseHandle(h); }
}
static int rlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static unsigned fnv1a(const char *s) {
    unsigned h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
}
static unsigned rnd32(void) {
    /* xorshift32 */
    unsigned x = g_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g_rng = x ? x : 2166136261u;
    return g_rng;
}
static int valid_ptr(int p) { return p != 0 && p >= 0x10000; }
static int get_app_raw(void) {
    int app;
    if (IsBadReadPtr((void *)APP_PTR_VAL, 4)) return 0;
    app = *(int *)APP_PTR_VAL;
    if (!valid_ptr(app) || IsBadReadPtr((void *)app, 0x600)) return 0;
    return app;
}
static int profile_int(int app, int off) {
    int prof;
    if (!app || IsBadReadPtr((void *)(app + APP_PROFILE), 4)) return 0;
    prof = *(int *)((char *)app + APP_PROFILE);
    if (!valid_ptr(prof) || IsBadReadPtr((void *)(prof + 0x18), 1)) return 0;
    if (IsBadReadPtr((void *)(prof + off), 4)) return 0;
    return *(int *)((char *)prof + off);
}
/* Seed 61230 special sequence (fixed order, no RNG).
 * Shape: first entries are vanilla races; later entries progressively
 * become custom (non-vanilla) paths. kSpecialSeq[i] is a race index whose
 * CANONICAL path is used UNLESS kSpecialPaths[i] is non-empty, in which
 * case that custom path is used instead. Fill the tail paths in when the
 * custom levels are decided (e.g. "levels\\Tower\\CustomTower"); leave ""
 * for vanilla. Table repeats every 15 picks. */
static const int kSpecialSeq[15] = { 5, 4, 1, 13, 12, 7, 10, 2, 15, 11, 9, 6, 8, 3, 14 };
/* GENERATED secret payloads (byte arrays). Regenerate with
 * tools/gen_secret.py equivalent (glass_work/secret_gen/gen_secret.py). */
#include "secret_levels.inc"
static const char *kSpecialPaths[15] = {
    "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""
};
/* Secret slot -> payload/path. Positions 10..13 (0-based) of the 61230
 * sequence map to secrets A..D. Paths are where the DLL writes them. */
static const unsigned char *kSecretData[4] = { kSecretA, kSecretB, kSecretC, kSecretD };
static const unsigned kSecretLen[4] = { sizeof(kSecretA), sizeof(kSecretB), sizeof(kSecretC), sizeof(kSecretD) };
static const char *kSecretPaths[4] = {
    "levels\\secret\\secret-a", "levels\\secret\\secret-b",
    "levels\\secret\\secret-c", "levels\\secret\\secret-d"
};
/* v1.4 order table: g_order[slot] = race whose path slot loads.
 * Built ONCE per session (startup); tick never advances it. */
static int g_order[16]; /* 1..15 */
static int g_orderBuilt = 0;
static void build_order(void) {
    int i, slot;
    if (g_orderBuilt) return;
    g_orderBuilt = 1;
    if (g_special) {
        for (slot = 1; slot <= 15; slot++) g_order[slot] = kSpecialSeq[slot - 1];
        return;
    }
    if (g_modeRandom) {
        for (slot = 1; slot <= 15; slot++) g_order[slot] = 1 + (int)(rnd32() % 15u);
        return;
    }
    for (i = 0; i < 15; i++) g_perm[i] = i + 1;
    for (i = 14; i > 0; i--) {
        int j = (int)(rnd32() % (unsigned)(i + 1));
        int t = g_perm[i]; g_perm[i] = g_perm[j]; g_perm[j] = t;
    }
    for (slot = 1; slot <= 15; slot++) g_order[slot] = g_perm[slot - 1];
}
/* Effective path for a slot under the order table (secret slot override
 * in special mode; else folder/flat path of g_order[slot]). */
static const char *order_path_for(int slot) {
    if (slot < 1 || slot > 15) return kCanon[1];
    if (g_special) {
        int idx = slot - 1;
        if (kSpecialPaths[idx] && kSpecialPaths[idx][0]) return kSpecialPaths[idx];
    }
    return pick_path_for(g_order[slot]);
}
/* Module dir of THIS dll (Mods\\ when installed properly). GetModuleFileName
 * on this function's address. Returns 1 if dirOut holds "<dir>\\". */
static int module_dir(char *dirOut, int n) {
    HMODULE hSelf = NULL;
    char full[MAX_PATH];
    char *last = NULL, *q;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&module_dir, &hSelf);
    if (!hSelf) return 0;
    if (!GetModuleFileNameA(hSelf, full, MAX_PATH)) return 0;
    for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
    if (!last) return 0;
    { int len = (int)(last - full) + 1; if (len >= n) return 0;
      memcpy(dirOut, full, (size_t)len); dirOut[len] = 0; }
    return 1;
}
static void publish(int slot) {
    const char *canon = pick_path_for(slot);
    unsigned h = fnv1a(canon);
    float fv; memcpy(&fv, &h, 4);
    char lname[48];
    wsprintfA(lname, "race.%d.pathhash", slot);
    hbus_set(g_bus, lname, fv);
    { unsigned cb = (unsigned)slot; float cv; memcpy(&cv, &cb, 4); wsprintfA(lname, "race.%d.content", slot); hbus_set(g_bus, lname, cv); }
    g_publishedRace = slot;
    { char lg[300]; int m = wsprintfA(lg, "[rand] publish race.%d -> %s (hash 0x%08X)\r\n", slot, canon, h); rlog(lg, m); }
}
static int game_dir(char *out, int n) {
    char full[MAX_PATH];
    char *p;
    if (!GetModuleFileNameA(NULL, full, MAX_PATH)) return 0;
    p = full;
    /* find last backslash */
    { char *last = 0; char *q = full; while (*q) { if (*q == '\\' || *q == '/') last = q; q++; } p = last; }
    if (!p) return 0;
    { int len = (int)(p - full) + 1; if (len >= n) return 0; memcpy(out, full, len); out[len] = 0; }
    return 1;
}
static int write_file_bytes(const char *path, const unsigned char *data, unsigned len) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD w = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    WriteFile(h, data, len, &w, NULL);
    CloseHandle(h);
    return w == len;
}
/* Materialise secret levels for seed 61230: write embedded payloads to
 * Levels\Secret\<name>.MESHWORLD (creating folders). Also deletes stale
 * .cached siblings so the loader re-parses the fresh bytes. Returns count. */
static int materialise_secrets(void) {
    char dir[MAX_PATH]; char path[MAX_PATH];
    int i, made = 0;
    if (!game_dir(dir, sizeof(dir))) return 0;
    wsprintfA(path, "%sLevels\\Secret", dir);
    CreateDirectoryA(path, NULL); /* fails harmlessly if exists */
    for (i = 0; i < 4; i++) {
        /* kSecretPaths[i] = levels\secret\secret-x (no ext) */
        const char *rel = kSecretPaths[i] + 7; /* strip "levels\" */
        char full[MAX_PATH]; char cached[MAX_PATH];
        wsprintfA(full, "%sLevels\\%s.MESHWORLD", dir, rel);
        wsprintfA(cached, "%sLevels\\%s.cached", dir, rel);
        /* skip rewrite if already correct size (idempotent, keeps mtime) */
        { HANDLE hx = CreateFileA(full, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
          DWORD sz = (hx != INVALID_HANDLE_VALUE) ? GetFileSize(hx, NULL) : (DWORD)-1;
          if (hx != INVALID_HANDLE_VALUE) CloseHandle(hx);
          if (sz == kSecretLen[i]) { made++; continue; } }
        DeleteFileA(cached);
        if (write_file_bytes(full, kSecretData[i], kSecretLen[i])) {
            made++;
            { char lg[300]; int m = wsprintfA(lg, "[rand] secret written '%s' (%u bytes)\r\n", full, kSecretLen[i]); rlog(lg, m); }
        } else {
            { char lg[300]; int m = wsprintfA(lg, "[rand] secret WRITE FAILED '%s'\r\n", full); rlog(lg, m); }
        }
    }
    return made;
}

static void load_config(void) {
    HANDLE h = INVALID_HANDLE_VALUE;
    { static const char *spots[3] = { "randomizer.txt", "Mods\\randomizer.txt", NULL };
      char modPath[MAX_PATH]; char modDir[MAX_PATH]; int i;
      if (module_dir(modDir, sizeof(modDir))) { wsprintfA(modPath, "%srandomizer.txt", modDir); spots[2] = modPath; }
      for (i = 0; i < 3 && h == INVALID_HANDLE_VALUE; i++) {
          if (!spots[i]) continue;
          h = CreateFileA(spots[i], GENERIC_READ, FILE_SHARE_READ, NULL,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
      } }
    char buf[4096]; DWORD fsize, br = 0;
    if (h == INVALID_HANDLE_VALUE) {
        /* v1.6: first run -- create a default randomizer.txt next to this
         * DLL (seed=random, i.e. fresh permutation every launch) so the
         * config exists for editing. Read-only on later launches. */
        char defPath[MAX_PATH]; char modDir2[MAX_PATH];
        if (module_dir(modDir2, sizeof(modDir2))) {
            wsprintfA(defPath, "%srandomizer.txt", modDir2);
            h = CreateFileA(defPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                static const char defCfg[] =
                    "# randomizer.txt -- level_randomizer config (auto-created v1.6)\r\n"
                    "# seed=<n>      deterministic order (61230 = special sequence)\r\n"
                    "# seed=random   fresh seed each launch, each race once [default]\r\n"
                    "# mode=random + any seed = independent draws (repeats ok)\r\n"
                    "seed=random\r\nmode=shuffle\r\nenabled=1\r\n";
                DWORD w = 0; WriteFile(h, defCfg, (DWORD)(sizeof(defCfg) - 1), &w, NULL);
                CloseHandle(h);
                rlog("[rand] created default randomizer.txt (seed=random)\r\n", 53);
            }
        }
        return;
    }
    fsize = GetFileSize(h, NULL);
    if (fsize == 0 || fsize == (DWORD)-1 || fsize > sizeof(buf) - 1) { CloseHandle(h); return; }
    if (!ReadFile(h, buf, fsize, &br, NULL)) { CloseHandle(h); return; }
    CloseHandle(h);
    buf[br] = 0;
    {
        char *p = buf;
        while (*p) {
            char *eol = p; char save;
            while (*eol && *eol != '\n' && *eol != '\r') eol++;
            save = *eol; *eol = 0;
            if (p[0] == 's' && p[1] == 'e' && p[2] == 'e' && p[3] == 'd') {
                char *q = p + 4; while (*q && *q != '=') q++;
                /* each seed line fully re-decides the word modes */
                g_chaos = 0;
                if (*q == '=') {
                    unsigned v = 0; int any = 0; q++;
                    while (*q == ' ' || *q == '\t') q++;
                    /* Word values (v1.5): seed=random -> fresh-seed
                     * permutation; seed=chaos -> fresh seed + independent
                     * draws. Case-insensitive prefix match is enough
                     * (values are single words in practice). */
                    if ((q[0]=='r'||q[0]=='R') && (q[1]=='a'||q[1]=='A') && (q[2]=='n'||q[2]=='N')) {
                        /* random: leave g_seeded=0 -> tick-mix in init (existing path) */
                    } else if ((q[0]=='c'||q[0]=='C') && (q[1]=='h'||q[1]=='H') && (q[2]=='a'||q[2]=='A')) {
                        /* v1.7: deprecated alias for seed=random+mode=random */
                        g_chaos = 1; g_modeRandom = 1;
                    }
                    if (q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) {
                        q += 2;
                        while ((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F')) {
                            int d = (*q <= '9') ? *q - '0' : ((*q >= 'a') ? *q - 'a' + 10 : *q - 'A' + 10);
                            v = v * 16u + (unsigned)d; any = 1; q++;
                        }
                    } else {
                        while (*q >= '0' && *q <= '9') { v = v * 10u + (unsigned)(*q - '0'); any = 1; q++; }
                    }
                    if (any && v) { g_rng = v; g_seeded = 1; g_chaos = 0; if (v == 61230u) g_special = 1; }
                }
            } else if (p[0] == 'm') {
                g_modeRandom = (p[4] == 'r' || p[5] == 'r' || p[6] == 'r'); /* shuffle clears, random sets */
                if (!g_modeRandom) g_chaos = 0; /* explicit mode=shuffle overrides seed=chaos alias */
            } else if (p[0] == 'e') {
                char *q = p; while (*q && *q != '=') q++;
                if (*q == '=') g_enabled = (q[1] != '0');
            }
            *eol = save; p = eol + 1;
            if (save == '\r' && *p == '\n') p++;
        }
    }
}
static __thiscall void sc_dtor(void *t, int) { (void)t; }
static const char *__thiscall get_name(void *) { return "Level Randomizer"; }
static const char *__thiscall get_author(void *) { return "RodentRacer"; }
static int __thiscall get_ver(void *) { return HAMSTERBALL_API_VERSION; }
static const char *__thiscall get_contrib(void *) { return "Hamsterbot"; }
/* Randomizer v1.4: publish the per-slot order table (bus content+hash per slot). Called at startup; tick re-publishes the SAME table on
 * board change (sticky-note insurance only -- no advance, no re-pick). */
/* Carrier STR publish (optional): resolve hamsterbus.dll exports lazily.
 * With the carrier present, global_mod reads the full path string and
 * custom/secret picks work; without it, content+hash still covers all
 * vanilla picks. Retried on every publish (init order isn't fixed). */
static bus_str_set_fn g_busSetStr = NULL;
static void try_resolve_bus(void)
{
    HMODULE h;
    bus_version_fn ver;
    if (g_busSetStr) return;
    h = GetModuleHandleA("hamsterbus.dll");
    if (!h) return;
    ver = (bus_version_fn)GetProcAddress(h, "HamsterBus_Version");
    if (ver && ver() >= 2)
        g_busSetStr = (bus_str_set_fn)GetProcAddress(h, "HamsterBus_SetStr");
}
static void publish_str(int slot, const char* path)
{
    char lname[48];
    try_resolve_bus();
    if (!g_busSetStr || !path) return;
    wsprintfA(lname, "race.%d.path", slot);
    g_busSetStr(lname, path);
}

static void publish_order(const char *why) {
    int slot;
    build_order();
    if (!g_bus || !g_enabled) return;
    try_resolve_bus();
    for (slot = 1; slot <= 15; slot++) {
        const char *path = order_path_for(slot);
        unsigned h = fnv1a(path);
        float fv; char lname[48];
        int cid = g_special ? 0 : g_order[slot];
        memcpy(&fv, &h, 4);
        wsprintfA(lname, "race.%d.pathhash", slot);
        hbus_set(g_bus, lname, fv);
        { unsigned cb = (unsigned)cid; float cv; memcpy(&cv, &cb, 4);
          wsprintfA(lname, "race.%d.content", slot);
          hbus_set(g_bus, lname, cv); }
        publish_str(slot, path);
    }
    { char lg[900]; int m = 0, slot2;
      m += wsprintfA(lg + m, "[rand] order published (%s):", why);
      for (slot2 = 1; slot2 <= 15; slot2++) m += wsprintfA(lg + m, " %d->%d", slot2, g_order[slot2]);
      m += wsprintfA(lg + m, "\r\n");
      rlog(lg, m); }
}
static void __thiscall init_impl(void *t, void *api) {
    *(void **)((char *)t + 4) = api;
    g_api = api;
    g_bus = hbus_init();
    rlog("[BUS] log=level_randomizer.log randomizer HB+ v1.8\r\n", 52);
    { char b[96]; int n = wsprintfA(b, "[BUS] init bus=0x%08X\r\n", (unsigned)g_bus); rlog(b, n); }
    load_config();
    if (g_special) {
        int made = materialise_secrets();
        { char b[200]; int n = wsprintfA(b, "[rand] seed 61230: secret levels materialised=%d/4\r\n", made); rlog(b, n); }
        /* Point tail slots at the written files (progressively special). */
        kSpecialPaths[10] = kSecretPaths[0];
        kSpecialPaths[11] = kSecretPaths[1];
        kSpecialPaths[12] = kSecretPaths[2];
        kSpecialPaths[13] = kSecretPaths[3];
    }
    if (!g_seeded) g_rng ^= (unsigned)GetTickCount(); /* only unseeded runs vary per launch */
    { char b[220]; int n = wsprintfA(b, "[rand] config enabled=%d mode=%s seed=0x%08X (%s)\r\n",
        g_enabled, g_special ? "special-61230" : (g_chaos ? "chaos" : (g_modeRandom ? "random" : "shuffle")), g_rng,
        g_special ? "special sequence" : (g_seeded ? "deterministic" : "tick-mixed")); rlog(b, n); }
    /* v1.4: publish the whole order table NOW (race 1 included). */
    publish_order("startup");
}
static void tick(void *t) {
    int app, race, board;
    (void)t;
    if (!g_api || !g_bus || !g_enabled) return;
    app = get_app_raw();
    if (!app) return;
    race = profile_int(app, PROFILE_RACE);
    board = profile_int(app, PROFILE_BOARD);
    if (race < 1 || race > 15 || !board) return;
    /* New race load (board changed). Arm the NEXT pick under every slot:
     * whichever race the menu picks next, hash+note match and that load
     * is redirected to the pick. First load of a session: no publish yet
     * has happened before the constructor reads it, so it uses RaceFiles.
     * Subsequent loads follow the shuffled cycle. */
    if (board == g_lastBoard) return;
    g_lastBoard = board; g_lastRace = race;
    /* board changed: re-publish same table below (insurance) */
    publish_order("board-change");
}
static void __thiscall game_update_impl(void *t) { tick(t); }
static void __thiscall noop1(void *, void *) {} /* onBallUpdate(Ball*): MUST take the arg (ret $4) or the loader stack leaks 4B/call -> crash in native Update */
static void __thiscall noop2(void *, void *, float *) {}
static void __thiscall noop3(void *, const char *, bool) {}
static void __thiscall noop4(void *, const char *, float) {}
static void __thiscall noop5(void *, const char *, const char *) {}
static void __thiscall noop6(void *, void *, char *) {}
static void __thiscall noop7(void *) {}
static void __thiscall noop8(void *, void *, void *) {}
static void __thiscall scene_end_impl(void *) { g_lastBoard = 0; g_lastRace = -1; }
static void __thiscall level_start_impl(void *) { g_lastBoard = 0; g_lastRace = -1; }
static void *g_vtable[17] = {
    (void *)sc_dtor, (void *)get_name, (void *)get_author, (void *)get_ver,
    (void *)get_contrib, (void *)init_impl, (void *)noop1, (void *)noop2,
    (void *)noop3, (void *)noop4, (void *)noop5, (void *)game_update_impl,
    (void *)noop6, (void *)noop7, (void *)noop8, (void *)scene_end_impl,
    (void *)level_start_impl
};
extern "C" __declspec(dllexport) HamsterballAPI *CreateModInstance(void) {
    void *obj = nc_malloc(8);
    if (!obj) return NULL;
    *(void **)obj = g_vtable;
    *(void **)((char *)obj + 4) = NULL;
    return (HamsterballAPI *)obj;
}
