/*
 * bus_stabilizer.cpp — HamsterBus seed listener (HB+ v3, MinGW, nocrt).
 *
 * Handshake (simple, no racing): the randomizer publishes its seed
 * ("race.seed") + order table, then flips "race.ready" to 1 LAST.
 * This mod polls: ready==0 (or absent) -> keep listening. ready==1 ->
 * read the seed; 61230 -> materialise the embedded secret levels and
 * overwrite the order table with the special list (one publish).
 * Anything else -> stand down for good this launch.
 *
 * Authority: the randomizer's board-change republish would stomp a
 * one-shot overwrite, so ownership flips with the hijack — once this
 * mod has hijacked, it RE-ASSERTS the special table on its own
 * board-change (its publish_special is the insurance), and the
 * randomizer's republish loses to it within a frame. The ready bit
 * stays 1 (it means "table complete", whoever owns it now).
 *
 * Without this mod, seed=61230 behaves as a plain deterministic
 * shuffle seed (randomizer v1.9+): no secrets, no special list.
 *
 * Requires: hamsterbus.dll (STR channel) for custom picks; the
 * content+hash path alone covers vanilla slots. Log:
 * bus_stabilizer.log next to the DLL.
 */
#include "nocrt.h"
#include "HamsterballAPI.h"
#include "hbplus_api.h"
#include "hambus.h"
#include "hambus_api.h"

#define APP_PTR_VAL    0x005341E0
#define APP_PROFILE    0x220
#define PROFILE_BOARD  0x0C

static void *g_api = NULL;
static hbus_t *g_bus = NULL;
static int g_installed = 0;
static char g_logPath[MAX_PATH] = "";
static bus_str_set_fn g_busSetStr = NULL;

/* Fixed special sequence (moved from level_randomizer, seed 61230). */
static const int kSpecialSeq[15] = { 5, 4, 1, 13, 12, 7, 10, 2, 15, 11, 9, 6, 8, 3, 14 };
#include "secret_levels.inc"
static const char *kSecretPaths[4] = {
    "levels\\secret\\secret-a", "levels\\secret\\secret-b",
    "levels\\secret\\secret-c", "levels\\secret\\secret-d"
};
static const unsigned char *kSecretData[4] = { kSecretA, kSecretB, kSecretC, kSecretD };
static const unsigned kSecretLen[4] = { sizeof(kSecretA), sizeof(kSecretB), sizeof(kSecretC), sizeof(kSecretD) };
/* Folder/flat canonical tables (same spellings the randomizer uses). */
static const char *kCanon[16] = {
    NULL,
    "levels\\Warm-Up", "levels\\Beginner", "levels\\Intermediate",
    "levels\\Dizzy", "levels\\Tower", "levels\\Up",
    "levels\\Neon", "levels\\Expert", "levels\\Odd",
    "levels\\Toob", "levels\\Wobbly", "levels\\Glass",
    "levels\\Sky", "levels\\Master", "levels\\Impossible"
};
static const char *kFlat[16] = {
    NULL,
    "level1", "levelcascade", "level2",
    "level3", "level4", "levelup",
    "leveldark", "level5", "level6",
    "level8", "level7", "levelglass",
    "level9", "level10", "levelimpossible"
};

static void slog(const char *s, int n) {
    HANDLE h = CreateFileA(g_logPath[0] ? g_logPath : "bus_stabilizer.log",
        FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(h, s, (DWORD)n, &w, NULL); CloseHandle(h); }
}
static int slen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static unsigned fnv1a(const char *s) {
    unsigned h = 2166136261u;
    while (s && *s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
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
    if (!valid_ptr(prof) || IsBadReadPtr((void *)(prof + off), 4)) return 0;
    return *(int *)((char *)prof + off);
}
static int file_exists(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return (a != (DWORD)-1 && !(a & FILE_ATTRIBUTE_DIRECTORY));
}
static void dll_dir_plus(char *out, int n, const char *leaf) {
    HMODULE hSelf = NULL;
    char full[MAX_PATH];
    char *last = NULL, *q;
    int i = 0;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&dll_dir_plus, &hSelf);
    if (!hSelf || !GetModuleFileNameA(hSelf, full, MAX_PATH)) { /* fall through */ }
    else {
        for (q = full; *q; q++) if (*q == '\\' || *q == '/') last = q;
        if (last) {
            while (full[i] && &full[i] <= last && i < n - 1) { out[i] = full[i]; i++; }
            { int j = 0; while (leaf[j] && i < n - 1) out[i++] = leaf[j++]; out[i] = 0; }
            return;
        }
    }
    { int j = 0; while (leaf[j] && j < n - 1) { out[j] = leaf[j]; j++; } out[j] = 0; }
}
static int game_dir(char *out, int n) {
    char full[MAX_PATH];
    if (!GetModuleFileNameA(NULL, full, MAX_PATH)) return 0;
    { char *last = 0; char *q = full; while (*q) { if (*q == '\\' || *q == '/') last = q; q++; }
      if (!last) return 0;
      { int len = (int)(last - full) + 1; if (len >= n) return 0;
        memcpy(out, full, (size_t)len); out[len] = 0; } }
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
/* Write embedded secret payloads to Levels\Secret\<name>.MESHWORLD. */
static int materialise_secrets(void) {
    char dir[MAX_PATH]; char path[MAX_PATH];
    int i, made = 0;
    if (!game_dir(dir, sizeof(dir))) return 0;
    wsprintfA(path, "%sLevels\\Secret", dir);
    CreateDirectoryA(path, NULL);
    for (i = 0; i < 4; i++) {
        const char *rel = kSecretPaths[i] + 7; /* strip "levels\" */
        char full[MAX_PATH]; char cached[MAX_PATH];
        wsprintfA(full, "%sLevels\\%s.MESHWORLD", dir, rel);
        wsprintfA(cached, "%sLevels\\%s.cached", dir, rel);
        { HANDLE hx = CreateFileA(full, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
          DWORD sz = (hx != INVALID_HANDLE_VALUE) ? GetFileSize(hx, NULL) : (DWORD)-1;
          if (hx != INVALID_HANDLE_VALUE) CloseHandle(hx);
          if (sz == kSecretLen[i]) { made++; continue; } }
        DeleteFileA(cached);
        if (write_file_bytes(full, kSecretData[i], kSecretLen[i])) {
            made++;
            { char lg[300]; int m = wsprintfA(lg, "[stab] secret written '%s' (%u bytes)\r\n", full, kSecretLen[i]); slog(lg, m); }
        } else {
            { char lg[300]; int m = wsprintfA(lg, "[stab] secret WRITE FAILED '%s'\r\n", full); slog(lg, m); }
        }
    }
    return made;
}
/* Canonical path for a content race (folder if present, else flat) —
 * same spellings the randomizer publishes. */
static const char *pick_path_for(int race) {
    char probe[MAX_PATH];
    if (race < 1 || race > 15) return kCanon[1];
    wsprintfA(probe, "%s\\%s.MESHWORLD", kCanon[race], kCanon[race] + 7);
    if (file_exists(probe)) return kCanon[race];
    wsprintfA(probe, "%s.MESHWORLD", kCanon[race]);
    if (file_exists(probe)) return kCanon[race];
    static char flatBuf[16][64];
    wsprintfA(flatBuf[race], "levels\\%s", kFlat[race]);
    return flatBuf[race];
}
/* Slot path under the special table: secret override at 10..13 (0-based
 * idx 10..13), else canonical of kSpecialSeq[slot]. */
static const char *special_path_for(int slot) {
    int idx = slot - 1;
    if (idx >= 10 && idx <= 13) return kSecretPaths[idx - 10];
    return pick_path_for(kSpecialSeq[idx]);
}
static void try_resolve_bus(void) {
    HMODULE h;
    bus_version_fn ver;
    if (g_busSetStr) return;
    h = GetModuleHandleA("hamsterbus.dll");
    if (!h) return;
    ver = (bus_version_fn)GetProcAddress(h, "HamsterBus_Version");
    if (ver && ver() >= 2)
        g_busSetStr = (bus_str_set_fn)GetProcAddress(h, "HamsterBus_SetStr");
}
static void publish_special(void) {
    int slot;
    if (!g_bus) return;
    try_resolve_bus();
    for (slot = 1; slot <= 15; slot++) {
        const char *path = special_path_for(slot);
        unsigned hh = fnv1a(path);
        float fv; char lname[48];
        memcpy(&fv, &hh, 4);
        wsprintfA(lname, "race.%d.pathhash", slot);
        hbus_set(g_bus, lname, fv);
        { unsigned cb = (slot >= 11 && slot <= 14) ? 0u : (unsigned)kSpecialSeq[slot - 1];
          float cv; memcpy(&cv, &cb, 4);
          wsprintfA(lname, "race.%d.content", slot);
          hbus_set(g_bus, lname, cv); }
        if (g_busSetStr) {
            wsprintfA(lname, "race.%d.path", slot);
            g_busSetStr(lname, path);
        }
    }
}

static int g_done = 0;      /* handshake decided (hijack or stand down) */
static int g_hijacked = 0;
static int g_lastBoard = 0;

static void __thiscall game_update_impl(void *t) {
    float fv = 0.0f;
    (void)t;
    if (!g_api || !g_bus) return;
    if (!g_installed) {
        g_installed = 1;
        slog("[stab] installed (seed listener)\r\n", 34);
    }
    if (!g_done) {
        unsigned seed;
        /* Handshake bit: 0/absent = randomizer still publishing, keep
         * listening. 1 = seed + table complete, decide once. */
        if (!hbus_get(g_bus, "race.ready", &fv) || fv == 0.0f) return;
        if (!hbus_get(g_bus, "race.seed", &fv)) return;
        { unsigned bits; memcpy(&bits, &fv, 4); seed = bits; }
        g_done = 1;
        g_hijacked = (seed == 61230u);
        { char lg[160]; int n = wsprintfA(lg, "[stab] ready seed=%u %s\r\n", seed,
            g_hijacked ? "HIJACK (overwriting table with special list)" : "normal (standing down)"); slog(lg, n); }
        if (g_hijacked) {
            int made = materialise_secrets();
            { char b[200]; int n = wsprintfA(b, "[stab] secret levels materialised=%d/4\r\n", made); slog(b, n); }
            publish_special();
            { int app = get_app_raw(); g_lastBoard = app ? profile_int(app, PROFILE_BOARD) : 0; }
        }
        return;
    }
    if (g_hijacked) {
        /* Ownership: re-assert the special table every frame while a
         * race is live. The randomizer re-publishes its own table on
         * board change; re-asserting every frame wins within one frame
         * regardless of tick order (45 small notes, no I/O). */
        int app = get_app_raw();
        int board = 0;
        if (app) board = profile_int(app, PROFILE_BOARD);
        if (board) {
            g_lastBoard = board;
            if (!IsBadReadPtr((void *)board, 0x875) &&
                !*(unsigned char *)((char *)board + 0x874))
                publish_special();
        }
    }
}

static void __thiscall sc_dtor(void *t, int) { (void)t; }
static const char *__thiscall get_name(void *) { return "Bus Stabilizer"; }
static const char *__thiscall get_author(void *) { return "RodentRacer"; }
static int __thiscall get_ver(void *) { return HAMSTERBALL_API_VERSION; }
static const char *__thiscall get_contrib(void *) { return "Hamsterbot"; }
static void __thiscall init_impl(void *t, void *api) {
    *(void **)((char *)t + 4) = api;
    g_api = api;
    g_bus = hbus_init();
    dll_dir_plus(g_logPath, sizeof(g_logPath), "bus_stabilizer.log");
    { char b[160]; int n = wsprintfA(b, "[BUS] log=bus_stabilizer.log stabilizer HB-v1 bus=0x%08X\r\n", (unsigned)g_bus); slog(b, n); }
    try_resolve_bus();
}
static void __thiscall noop1(void *, void *) {}
static void __thiscall noop2(void *, void *, float *) {}
static void __thiscall noop3(void *, const char *, bool) {}
static void __thiscall noop4(void *, const char *, float) {}
static void __thiscall noop5(void *, const char *, const char *) {}
static void __thiscall noop6(void *, void *, char *) {}
static void __thiscall noop7(void *) {}
static void __thiscall noop8(void *, void *) {}
static void *__thiscall scene_end_impl(void *) { return NULL; }
static void *__thiscall level_start_impl(void *) { /* game_update re-pins */ return NULL; }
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
